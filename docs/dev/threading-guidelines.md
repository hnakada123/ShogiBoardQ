# スレッド安全ガイドライン

ShogiBoardQ のマルチスレッド化における設計方針と実装ルールを定める。

## 1. スレッドモデル

```
メインスレッド (GUI)
├── QWidget / QGraphicsScene / QAbstractItemModel 操作
├── シグナル/スロット配線・ユーザー操作の受付
└── QProcessによる非同期の子プロセス通信（USIエンジン・外部詰将棋エンジン・P2P対局の通信プロセス。
    started / readyRead / finished とタイマー）

ワーカースレッド (QtConcurrent)
├── 棋譜ファイルの読み込み・形式解析（KifuLoader）
├── 定跡ファイルの読み書き・マージ・棋譜からの取り込み（JosekiBookSession）
├── CPU集約処理（Shidare の内蔵詰将棋探索 TsumeDefenseSearch・TsumeSolutionSearch・TsumeLocalSolver、詰将棋の候補生成・接ぎ木、逆算生成の途中経過の保存）
└── P2P対局のプレイヤー鍵の暗号化・復号（P2pIdentityStore。Argon2id）

内蔵の証明数探索の常駐スレッド (std::thread。Shidare の shogi::TsumeParallelDfpnSearch の中だけ)
```

- ワーカースレッドはメインスレッドから起動し、結果を `QFutureWatcher` の知らせで返す
- ワーカースレッド同士の直接通信は行わない（例外は、1つの探索を分け合う Shidare の `shogi::TsumeParallelDfpnSearch` の常駐スレッドどうし。11節）
- 子プロセスとの通信はワーカースレッドで行わない（`QProcess` はすべてメインスレッドで作り、イベントで読み書きする）

## 2. UIアクセスルール

以下のクラスは**メインスレッドでのみ**操作すること:

- `QWidget` およびそのサブクラス
- `QAbstractItemModel` およびそのサブクラス
- `QGraphicsItem` / `QGraphicsScene`
- `QAction`, `QMenu`, `QToolBar`

ワーカースレッドからUIを更新する場合は、シグナル/スロット（`Qt::QueuedConnection`）を使用する。

## 3. QProcess ルール

`QProcess` は**生成したスレッドでのみ**操作すること。

- `QProcess` を別スレッドに `moveToThread()` してはならない
- メインスレッドで生成した `QProcess` をワーカーから操作してはならない
- 今の `QProcess` の持ち主（`EngineProcessManager`・`PeerProcess`）はどれもメインスレッドで作り、待機型の API（`waitForReadyRead` など）を使わずにシグナルとタイマーで進める（10節）

## 4. スレッド間通信

### 推奨パターン

1. **シグナル/スロット** (`Qt::QueuedConnection`)
   - スレッド境界をまたぐ場合は `Qt::QueuedConnection` を明示する
   - 引数は値渡し（暗黙的共有型を含む）

2. **QtConcurrent + QFutureWatcher**
   - 単発の非同期処理に使用
   - `QFutureWatcher::finished` シグナルでメインスレッドに結果を返す

### 禁止パターン

- `QMetaObject::invokeMethod` でのスレッド間呼び出し（デバッグ困難）。例外は、ワーカーの中で動く処理の途中経過の知らせ（`TsumeGeneratorRunner` の接ぎ木の進み具合・見つけた局面）で、`QPointer` と世代の番号を添えて `Qt::QueuedConnection` でメインスレッドへ送り、受ける側が古い世代を捨てる
- 共有ポインタ経由でのミュータブル状態共有（キャンセル用atomicを除く）
- `std::thread` の直接使用（Qt のイベントループと統合できない）。例外は Shidare の `shogi::TsumeParallelDfpnSearch` の常駐スレッドで、Qt のオブジェクトに触れず、呼び出したワーカーの中で結果を返す

## 5. データ受け渡し

ワーカースレッドには**値オブジェクト（コピー）のみ**渡す。

```cpp
// Good: 値（入力の文字列・キャンセルフラグ）を渡し、結果も値（KifuLoadResult）で受け取る
// （KifuLoader::startLoad）
m_loadWatcher->setFuture(QtConcurrent::run([input, text, cancel]() {
    return text ? KifuLoadParser::parseText(input, cancel)
                : KifuLoadParser::parseFile(input, std::nullopt, cancel);
}));

// Bad: ポインタや参照を渡す
void loadInWorker(KifuDocument* document);  // 禁止
```

- `QString`, `QList`, `QMap` 等の暗黙的共有型はコピーコストが低い
- 結果もシグナル経由で値として返す
- 通常の共有ミュータブル状態は禁止。キャンセルフラグと探索スレッド予算のatomic、Shidare の `shogi::TsumeParallelDfpnSearch` の中で常駐スレッドどうしが分け合う表（排他とatomicで守る）のみ例外とする。

## 6. stale結果の破棄

古くなった結果は、結果を受ける側が「今待っているジョブの結果か」で捨てる。ジョブごとに `QFutureWatcher` を作って持ち、
完了の知らせの送り主が今のワーカーでなければ何もしない。止めたジョブは、止めるよう知らせたら終わるのを待たずに
ワーカーとの接続を切り、終わったら自分で消えるようにする（ワーカーは値だけを持つので待たなくてよい）。

```cpp
// 止める（詰将棋の TsumeDefenseSearch::cancel()・TsumeSolutionSearch::cancel()）
if (m_stop) m_stop->store(true, std::memory_order_relaxed);
m_stop.reset();
discardWatcher(m_watcher, this);   // 接続を切り、終わっていれば消し、まだなら終わったら自分で消える

// 結果を受ける（TsumeDefenseSearch::onSearchFinished / TsumeSolutionSearch::onSearchFinished）
void onSearchFinished()
{
    QFutureWatcher<Result>* watcher = m_watcher;
    if (!watcher || sender() != watcher) return;   // 止めたジョブの結果は捨てる
    m_watcher = nullptr;
    m_stop.reset();
    const Result result = watcher->result();
    watcher->deleteLater();
    emit finished(result);   // 最新の結果を処理
}
```

ワーカーの数だけ監視器を持つ部品（`P2pIdentityStore`）や、知らせの途中経過を受ける部品（`TsumeGeneratorRunner`）は、
監視器の代わりに世代の番号を結果に入れて、今の世代でない結果を捨てる。

## 7. キャンセル

ワーカースレッド内で定期的にキャンセルフラグをチェックする。

```cpp
CancelFlag cancel = makeCancelFlag();

// ワーカー内
for (int i = 0; i < total; ++i) {
    if (cancel->load())
        return;  // キャンセルされた
    // 処理を続行
}

// キャンセル要求
cancel->store(true);
```

- `CancelFlag` は `std::shared_ptr<std::atomic_bool>` のエイリアス（`src/common/threadtypes.h`。作るのは `makeCancelFlag()`、読むのは `isCanceled()`）
- ワーカーとリクエスト側で共有する

## 8. connect() ルール

スレッド間接続でも**ラムダ禁止**（CLAUDE.md 準拠）。

```cpp
// Good: メンバ関数ポインタ + 明示的接続タイプ
connect(worker, &Worker::resultReady,
        this, &Controller::onResultReady,
        Qt::QueuedConnection);

// Bad: ラムダ使用
connect(worker, &Worker::resultReady,
        [this](const Result& r) { ... });
```

## 9. 既存パターンとの整合

マルチスレッド化しても以下の既存パターンを維持する:

- **部品の生成**: `MainWindowComposer` が起動時にメインスレッドで全部作る（[composition-root.md](composition-root.md)）。ワーカーから部品を作らない
- **Deps/Hooks/Refs パターン**: 依存注入構造体は変更なし
- **所有権ルール**: QObject は parent ownership、非QObject は `std::unique_ptr`

ワーカーで使用するオブジェクトは、ワーカー起動前にメインスレッドで準備する。

## 10. 棋譜読み込みとUSIの非同期経路

- GUIのファイル選択・貼り付けは `KifuLoader::loadFileAsync/loadTextAsync` を使う。
- `KifuLoadParser` は入力とキャンセルフラグだけを受け取り、値（`KifuLoadResult`）として結果を返す。分岐ツリーの作り直しは `KifuLoader` がGUIスレッドで `KifuDocument::replaceWithRecord()` を呼んで行い（ツリーを組むのは `KifuBranchTreeBuilder`）、棋譜欄・盤などの表示はツリーの変更を受けて各部品がGUIスレッドで合わせる。
- 読み込みの置換・中止では旧watcherを切り離し、古い結果を反映しない。貼り付けたテキストは一時ファイルを作らず、テキストのまま解析する。変換器内部の解析中は強制停止せず、処理の境界でキャンセルを確認する。
- 通常のGUI対局・解析とCLI解析ジョブは非同期USI初期化を使う。`usiok` と `readyok` はそれぞれタイマーで監視し、初期化完了まで探索要求を保留する。
- 対局の着手は `Usi::matchMoveReady`（`UsiMatchHandler::moveReady`）で適用する。先読み不一致時は `UsiEngineSession::search` に頼み直し、`stop` の応答を回収（結果は捨てる）してから新しい `go` を送る。即指しの `stop` と要求のキャンセルは区別する（`UsiEngineSession::stop()` と `cancelSearch()`）。
- 終了は `quit → terminate → kill` をタイマーで進める（`EngineProcessManager::stopProcessAsync()`。呼び出し元を破棄した後もイベント駆動で完了させる）。応答を待ってイベントループを止める待機型APIは使用しない。

## 11. 内蔵詰将棋探索のスレッド予算

Shidare（`shidare_tsume`）の既存の並列探索を使い、OpenMPは追加しない。
`shogi::TsumeThreadBudget`（`TsumeThreadBudget`）は同時実行中の探索間で追加スレッドを共有する。追加分の上限は
`clamp(idealThreadCount / 2, 1, 4) - 1` 本で、各探索の呼出元ワーカー1本は別に存在する。
候補選別は外部エンジンとの同時実行を考慮して1探索あたり最大2本、局面評価・解答対局は最大4本とする。
証明数探索（df-pn）は、アプリ全体で1つの常駐プール `shogi::shared_tsume_dfpn_pool()`（`TsumeParallelDfpnSearch`。`clamp(idealThreadCount / 2, 1, 4)` 本の `std::thread`）を共有する。
別の探索がプールを使っていれば、待たずに再利用可能な単一ソルバスロット（最大2基）へ即座にフォールバックする。
反復深化と並列 df-pn を同時に動かす `shogi::solve_tsume` / `shogi::solve_tsume_defense` は、`TsumeComputeScheduler` の共有 `QThreadPool`（`taskPool()`）から非同期に呼び出す。
対局・検討などで使う外部USIエンジン自身のThreads設定は変更しない。例外は詰将棋の判定・生成・検証で使う詰みエンジンで、最短手数の確認に要るオプションと一緒に Threads=1 を送る（KomoringHeights 1.1.0 は複数スレッドだと同じ局面への答えがぶれるため。`TsumeMateEngineClient::requiredOptions()`。CLI の verify-tsume・generate-tsume も同じ）。

### 動作確認と計測

`tests/tst_background_tasks.cpp` で6形式の読み込み、古い結果の破棄、遅延したUSI初期化、
先読み切り替え、キャンセル、異常終了、探索結果・手数の一致を検証する。
GUIテストでは読み込み中のウィンドウ破棄、即指し、CSA、連続対局も確認する。

2026-09-29の開発環境で、同じHayanagiに対し `Hayanagi/tests/bench_tsume.py` を各2回実行した参考値
（最小時間、1スレッド対4スレッド）:

| 局面 | 1スレッド | 4スレッド |
|---|---:|---:|
| mate5-2 | 4.6 ms | 3.4 ms |
| defense6 | 3.8 ms | 2.7 ms |
| nomate5 | 211.6 ms | 76.4 ms |

8局面すべてで判定と手数が一致した。非常に短い探索では起動費用により遅くなる場合もあり、
全局面での高速化を保証するものではない。GUI全体の性能とは別の探索単体の計測である。
