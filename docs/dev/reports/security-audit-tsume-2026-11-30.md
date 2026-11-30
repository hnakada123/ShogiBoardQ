# セキュリティ監査: 詰将棋（2026-11-30）

「詰将棋に関するソースコードのセキュリティ監査」の依頼で、詰将棋にかかわるコードを監査した。

- 対象のコミットは 6416439f（詰将棋の探索・生成・永続化・UI の作り替え）。本文の行番号はこの時点のもの。
- 対象の範囲（約2.1万行）
  - `src/analysis/tsume*`・`dualtsumesearchrunner`・`matesearchposition`
  - `src/dialogs/tsume*`・`src/views/tsume*`・`src/models/tsumereplylistmodel`・`src/ui/controllers/tsumesearchcontroller`
  - `src/engine/mateoracle`・`matequeryloop`（とこれらが使う `usienginesession`・`usiprotocolhandler` の変更）
  - `src/headless/tsumeverificationrunner`・`matesearchrunner`、`src/cli/clicommands_tsume.cpp`
  - `src/kifu/positioncollectionfile`、MCP の `generate_tsume`・`verify_tsume`
  - 局面集・途中保存・種局面・除外のファイル、進捗とキャッシュの SQLite
  - 詰将棋が使う Hayanagi の部分（`set_sfen`・合法手生成・`TsumeSearch`）
- 想定した攻撃者
  - A: 細工した局面集・種局面ファイル・除外ファイル・途中保存（チェックポイント）の作者。利用者が開くか CLI に渡す
  - C: プロンプトインジェクションで操られた AI エージェント（MCP の制限モード・自動化 API）
  - D: 同じマシンの別ユーザー
  - 利用者が登録した USI エンジンは信頼する側に置いた（不正な出力への強さは Info として扱った）
- 「確認」の欄の意味
  - 「再現＋」: 区画の担当が実行で再現し、主担当がもう一度実行して同じ結果を確かめた
  - 「再現」: 区画の担当が実行で再現した（主担当はコードを読んで経路を確かめた）
  - 「コード」: 経路を読んで確かめた
  - 「疑い」: 経路を確かめきれていない
- 使った手段
  - HEAD で作り直した ASan+UBSan 版と Release 版の CLI・静的ライブラリ
  - 区画ごとの試験用プログラム（`_GLIBCXX_ASSERTIONS` も付けた）と、内蔵の判定器・局面演算への変異ファズ（約1.6万局面）、対局画面の流れのファズ（問題の切り替え・破棄・再判定・ヒント・応手の一覧・コピー）
  - 受けた行をすべて記録する偽の USI エンジン、Hayanagi、試験用の `mock_tsume_engine`・`mock_retro_engine`
  - 設定・データ・キャッシュは `SHOGIBOARDQ_*_HOME` で実験用のフォルダに向けた
- 監査ではソースを変更していない。

> **修正の進み具合**: 2026-11-30 に全項目を直した。ShogiBoardQ の修正は e4ab11f6 で main へ push し、I15 の Hayanagi 本体の修正は Hayanagi の c130460 で push して、サブモジュールの参照を更新した。T7 の残り（保存先を確かめてから書くまでの間）も、その後の修正で無くした。各項目の内容と確かめた範囲は「7. 修正の記録」にある。
>
> **この文書の置き場所**: リポジトリは公開で、`docs/` は GitHub Pages で公開される。そのため、直すまでは git 管理外に置き、修正を push してから `docs/dev/` に移した。公開にあたり、手元のパスと実験の記録を除いた。

## 全体の評価

**High・Medium はなかった。任意コード実行に届く経路、USI コマンドを差し込む経路、解放後の使用は見つからなかった。** MCP の制限モードから届く問題もなかった（`generate_tsume`・`verify_tsume` にはファイルの引数がなく、grow-tsume は MCP に出しておらず、制限モードでは詰将棋の画面を開けない）。

指摘は Low 11件と Info 17件で、問題の型は次の3つだった。

1. **逆算生成（grow-tsume と生成ダイアログの逆算モード）が、種局面・除外・途中保存の中身を、ほかの入口ほど確かめない。**
   - 局面集・棋譜の入口は `SfenValidator`・`BoundedFile`・行数の上限で守られている。逆算生成の入力は、手順の長さ・行数・途中保存の値をほとんど確かめない。
   - そのため、1行のファイルで落ちる（T1）、GUI が固まる（T2・T3・T4）、エンジンに聞かずに「厳密証明済み」の問題が出力される（T5）。
   - 処理の多くは GUI ではメインスレッドで同期的に走り、取り消せない。
2. **今回の作り替えで入った問題が4つある。** 途中保存の乱数の状態をそのまま戻す（T4）、局面集の読み込み結果をモーダルの最中に適用する（T8）、読み込み中に閉じると待つ（T10）、「K*」の駒打ちの範囲の確かめが消えた（I1）。
3. **局面集の2つの読み手が、同じ SFEN を違うように読む。** 問題一覧は受け付けるが対局が断る局面があり、前の問題の盤のまま次の問題を名乗る（T9）。CLAUDE.md の「同じ操作の入口」の型である。

確かめて健全だったもの（6章）のうち、主なものは次のとおり。

- エンジンへ送る局面は、どの入口も型付きの値に読み直してから作り直す。`sendCommand` は CR・LF を含む行を送らない。
- 盤に指す手は、どの経路でも合法手として確かめてから指す（同梱の検証済み問題集・キャッシュ・エンジンの手順も `validMateLine` で確かめ直す）。
- 証明数探索の再帰は256段で止まり、1段約0.6KiB。macOS の副スレッドの既定 512KiB にも収まる。
- 非同期の結果は依頼番号と QPointer で守られ、ASan のファズで解放後の使用は出なかった。

---

## 1. 指摘一覧

| # | 深刻度 | 指摘 | 攻撃者 | 確認 | 新旧 |
|---|---|---|---|---|---|
| T1 | Low | 種局面の長い手順1行で、スタックを使い切って落ちる | A | 再現＋ | 既存 |
| T2 | Low | 除外・途中保存の長い手順で、類似作のキーが手数の2乗の時間とメモリを使う | A | 再現＋ | 2026-11-27 から |
| T3 | Low | 種局面・除外ファイルの行数に上限がなく、GUI のメインスレッドで処理する | A | 再現 | 既存 |
| T4 | Low | 途中保存の乱数の状態が縮退していると、生成が無限ループで止まる（SIGTERM にも応じない） | A | 再現＋ | **作り替えで新規** |
| T5 | Low | 途中保存の中身を確かめずに戻し、エンジンに聞かずに「厳密証明済み」の問題が出る。出力に任意の行を差し込める | A | 再現＋ | 既存 |
| T6 | Low | 途中保存の読み込みに大きさの上限がなく、GUI では通常のファイルかを確かめない | A | 再現 | 既存 |
| T7 | Low | 途中保存の書き出しがシンボリックリンクをたどる | D | 再現（競合はコード） | 既存 |
| T8 | Low | 局面集の読み込み結果がモーダル・対局の最中に適用され、別の局面集の履歴を消す | なし（A が窓を広げる） | 再現 | **作り替えで新規** |
| T9 | Low | 問題一覧が受け付ける SFEN を対局が断り、前の問題の盤のまま次の問題を名乗る | A | 再現 | 既存 |
| T10 | Low | 大きな局面集でメモリが約17〜24倍になり、読み込み中に閉じると GUI が34秒止まる | A | 再現 | V25 の残り＋**待つ点は新規** |
| T11 | Low | 途中保存の found_positions のリッチテキストがツールチップで解釈される | A | 再現 | 既存 |
| I1 | Info | 余詰リペアで「K*」の駒打ちだと持ち駒の配列の範囲外を読む | A | 再現 | **作り替えで新規（退行）** |
| I2 | Info | 途中保存の整数で符号付き整数があふれる（UBSan） | A | 再現 | 既存 |
| I3 | Info | エンジンの詰み手順を確かめずに長さだけをキャッシュに入れ、不要駒の判定の根拠にする | エンジン | コード | 一部新規 |
| I4 | Info | verify-tsume・generate-tsume が最短手数の確認に要るエンジンのオプションを指定しない | C | 疑い | 既存 |
| I5 | Info | `step_timeout_ms` が 100〜199 のとき `std::clamp` の前提が崩れる | A（CLI） | 再現（式だけ） | 既存 |
| I6 | Info | エンジンの出力の1行に上限がない | エンジン | 再現 | 既存 |
| I7 | Info | CLI の終了時にエンジンへ quit が届かない | — | 再現 | 既存 |
| I8 | Info | 共有の厳密キャッシュ（20万件）が満杯になると、以後の証明がすべて判定不能になる | — | コード | 既存 |
| I9 | Info | CLI の stdin の制御行に上限がない | 親プロセス | コード | 既存 |
| I10 | Info | 解析キャッシュの DB の不詰・手順なしの詰みの行を確かめずに信じる | D（キャッシュに書ける者） | 再現 | 既存 |
| I11 | Info | `BoundedFile::read` は stat の後に open する | A | コード | 既存 |
| I12 | Info | data・cache のフォルダと SQLite のファイルがほかのユーザーに読める | D | 再現 | 既存 |
| I13 | Info | 非制限の自動化で、生成ダイアログの途中保存・種局面・除外の欄に任意のパスを入れられる | C（非制限） | コード | 既存（V26 と同型） |
| I14 | Info | 出力のヘッダにエンジン名をそのまま書く | — | コード | 既存 |
| I15 | Info | Hayanagi の `has_evasion` が、手番でない側に王手がかかった局面で `ctz(0)` を呼ぶ（届く経路なし） | — | 再現（単体） | 既存 |
| I16 | Info | ワーカーの例外（bad_alloc など）が GUI のスロットで投げ直されて terminate になる | — | コード | 既存 |
| I17 | Info | 「応手の一覧」を閉じた直後に局面が替わると、窓がないまま応手の調査が続く | — | 再現 | **作り替えで新規** |

（前回までの Info の `generate_tsume` に全体の時間の上限がない点は変わっていない。PlainText の規則の不揃いは T11 と 5章に書いた。）

---

## 2. Low の詳細

### T1 種局面の長い手順1行で、スタックを使い切って落ちる

- 場所
  - `src/analysis/tsumelinemetrics.cpp:119-184`（`analyzeLine` が手順を長さの上限なく指していく）
  - 呼び出し元: `src/analysis/tsumeretrogradebeam.cpp:243`（`addSeedLine`）、`:227` → `tsumeretrogradeops.cpp:570`（除外行）
  - 落ちる場所: Hayanagi の `Position::HistoryNode` の `shared_ptr` の連鎖を再帰で解放するところ
- 経路: `TsumeRetrogradeGenerator::start` → `initializeFreshSeeds` → `addSeedLine` → `analyzeLine`。呼び出し元のスレッドで同期して走るので、GUI ではメインスレッドで落ちる。目標手数との比較は、手順を全部指した後に行う。
- 再現: 合法な王手の千日手 60万手（3MB の1行）を `grow-tsume --seed-file` に渡すと約1秒で SIGSEGV（終了コード 139）。主担当も同じ結果を得た。
- 測定: 1手あたり約20バイト（-O3）。スタック 8MiB で約50万手、1MiB で約6万手で落ちる。Windows のメインスレッド（1MiB）では数百KB の行で落ちる見込み（MSVC の段の大きさは未測定）。
- 修正案
  - `addSeedLine`・`addExcludeLine`・途中保存の手順は、語の数を `TsumeGeneratorLimits::kMaxTargetMoves` 以下に絞ってから `analyzeLine` に渡す。
  - 局面を進めるのに履歴を伸ばさない `make_move` を使う。
  - Hayanagi の `HistoryNode` の解放を反復にする（エンジン本体の同じ問題も直る）。

### T2 除外・途中保存の長い手順で、類似作のキーが手数の2乗の時間とメモリを使う

- 場所: `src/analysis/tsumelinemetrics.cpp:287-308`（`diversityKeys`。n 手の手順から n−3 個のキーを作り、どのキーも手順全体を文字列にする）。呼び出し元は `tsumeretrogradebeam.cpp:212-230`（`addExcludeLine`）・`:597-601`（`addFound`）、`clicommands_tsume.cpp:258`（stdin の `exclude`）、`tsumegeneratorrunner.cpp:73`（GUI）。
- 合法でなければならないのは最初の2手だけで、残りは USI の書式に合っていればよい。「類似作を除外する」は既定で有効。
- 測定

  | 手数 n | 行の大きさ | 時間 | 最大メモリ |
  |---|---|---|---|
  | 2001 | 10KB | 3.4秒 | 151MB |
  | 4001 | 20KB | 13.6秒 | 496MB（主担当も同じ値） |
  | 8001 | 40KB | 56秒 | 2.08GB |

  約160KB の1行で 30GB 前後になり、メモリ不足で落ちる見込み。GUI ではメインスレッドで走り、取り消せない。
- 修正案: T1 と同じく手順を上限で切る。中央のキーを位置ごとのハッシュなどで作り、O(n) にする。

### T3 種局面・除外ファイルの行数に上限がなく、GUI のメインスレッドで処理する

- 場所: `tsumeretrogradegenerator.cpp:122-145`（`readInputLines`）・`:185-187`・`:223-227`、`tsumegeneratorrunner.cpp:59-85`（GUI スレッドで同期して読む）
- ファイルの大きさは `BoundedFile` で 256MiB までだが、行数には局面集の `kMaxLines` のような上限がない。
- 測定
  - 短い行の 32MB で 1.0GB 使う（256MiB なら約 8GB の見込み）。
  - 正しい「SFEN moves 手順」の除外行は1行約 270µs。20MB（15.8万行）で 43秒、256MiB なら約9分 GUI が止まる。
- 修正案: 局面集と同じ行数の上限をかけ、1行の長さにも上限を付ける。種・除外の登録はワーカースレッドで行うか、分けて少しずつ行う。

### T4 途中保存の乱数の状態が縮退していると、生成が無限ループで止まる

- 場所: `src/analysis/tsumeretrogradebeam.cpp:667-674`（`rngStream >> m_rng` で生の状態を確かめずに戻す）、`:325`（`uniform_int_distribution<int>(0, 99)`）
- 今回の作り替えで入った。以前は種と回数から作り直していた。
- 流れ
  - 途中保存の `rng.state` を「0 を312個と 312」にして再開する。
  - mt19937_64 は 0 だけを返すようになり、libstdc++ の一様分布は範囲が2の冪でないと棄却のループから抜けない。
  - `expandNextBatch()` の中で回り続ける。
- 再現: 乱数の状態をそう書き換えた途中保存で `grow-tsume --resume`。CPU 99% で回り続け、`stop` にも SIGTERM にも応じず、SIGKILL でしか止まらなかった（主担当も確かめた）。止まっている場所は gdb で `expandNextBatch()` の中と確かめた。GUI では同じコードがメインスレッドの QTimer で走るのでアプリが固まる（コードで確認）。
- 修正案: 生の状態は戻さず種と回数から作る方式に戻す。戻すなら、縮退した状態（x[0] の上位33ビットと x[1..311] がすべて 0）を捨てて種から作り直す。

### T5 途中保存の中身を確かめずに戻し、エンジンに聞かずに「厳密証明済み」の問題が出る

- 場所
  - `src/analysis/tsumecertificationpipeline.cpp:415-468`（`fromJson` は `trim_probe` 段の `base_sfen`・`base_pv`・`trim_positions` をそのまま信じる）、`:347-350`（`trim_positions` が空ならすぐ Certified）
  - `src/analysis/tsumeretrogradegenerator.cpp:658-672`（`finishCertifier` は確かめずに知らせる）
  - `src/analysis/tsumecollectionwriter.cpp:12-16`（`line`・`Appender::append` は改行を確かめない）
  - `tsumeretrogradebeam.cpp:107-116, 714-717`（`found_positions` をそのまま `addFound`）
  - `tsumematecache.cpp:104-114`（`strict_cache`・`verified_cache` の詰み・不詰をそのまま入れる）
- 再現
  - `active_certifier` を `{"stage":"trim_probe","base_sfen":"4k4/9/... b - 1\nposition startpos moves 7g7f","base_pv":["NOT-A-MOVE"],"trim_positions":[]}` にして再開すると、エンジンへの問い合わせ0回で `position` イベントが出て、出力ファイルに `position startpos moves 7g7f moves NOT-A-MOVE` の行が足された（主担当も出力とコードを確かめた）。
  - `strict_cache` に不詰を入れておけば余詰を隠せる。
- 影響: 生成した問題集の正しさと、出力ファイルの行の構成。メモリ安全には届かない。途中保存は普通は利用者自身のファイルなので、人から受け取ったときに限られる。
- 修正案
  - 再開時に `base_sfen` を `SfenValidator`・`normalizeProblemSfen` で、`base_pv` を `validateMateLine`（長さは目標手数）で確かめ直す。`trim_positions` はファイルから読まず `onePieceRemovedSfens(base_sfen)` で作り直す。
  - `found_positions` も同じく確かめ、合わないものは捨てる。キャッシュは手数の範囲を確かめるか、途中保存からは読まない。
  - 出力の行（`Appender`・「全コピー」「ファイル保存」）は CR・LF を含む SFEN と手順を断る。

### T6 途中保存の読み込みに大きさの上限がなく、GUI では通常のファイルかを確かめない

- 場所: `src/analysis/tsumeretrogradecheckpoint.cpp:64-70`（`QFile::readAll`）。GUI では `TsumeRetrogradeGenerator::start` の中でメインスレッドが読む。
- 再現: `/dev/zero` へのシンボリックリンク（tar・zip で渡せる）を GUI の「途中保存から再開」に指定すると、際限なく読み、ulimit 3GB の下では 2.1GB で abort した。FIFO なら open で GUI が止まる。CLI は `InputPath` でリンクと特殊なファイルを断るが、巨大な通常のファイルは全部読む。
- 修正案: `BoundedFile::read`（例: 64MiB）に替え、通常のファイルだけを読む。

### T7 途中保存の書き出しがシンボリックリンクをたどる

- 場所: `tsumeretrogradecheckpoint.cpp:40-58`（`QSaveFile`）、`clicommands_tsume.cpp:317-345`（CLI は開始時に1度だけ確かめる）。GUI は確かめない。
- 流れ: 利用者が `/tmp` のような共有のフォルダにまだ無い途中保存のファイルを指定して始める → 別のユーザーが最初の保存（約30秒後）までにリンクを置く → `QSaveFile` はリンク先のフォルダで rename するので、被害者のファイルが JSON で置き換わる。`fs.protected_symlinks` では防げないと考えられる。
- 確認: リンクをたどることは再現（既存のリンク先・無いリンク先の両方に書いた）。競合はコードで確かめた。前回監査の S15 と同じ型の残り。
- 修正案: 保存のたびにリンクかを確かめて断る。または開いたフォルダの fd から `openat(O_NOFOLLOW)` で書く。

### T8 局面集の読み込み結果がモーダル・対局の最中に適用され、別の局面集の履歴を消す

- 場所: `src/dialogs/tsumecollectiondialog.cpp`
  - `:347-369`: `loadFileAsync`・`onAsyncFileLoaded` は、対局中（`m_playing`）でもモーダルの最中でも結果を適用する
  - `:416-429`: `resetProgress` は確認のダイアログを閉じた後に、対象の局面集を確かめ直さない
  - `:511-555`: `startProblem`・`playProblemAt`
- 今回の作り替えで入った（読み込みを非同期にした）。
- シナリオ
  - (a) A を読んだ状態で B を開く（読み込み中）→「この局面集の履歴を初期化…」を押す（確認の文は「A.sfen」）→ 確認の間に B を読み終える →「初期化する」で B の履歴が消える。実測で B の第1問の挑戦回数が 2 から 0 になった。
  - (b) B の読み込み中に A のカードで対局を始める → 対局中に一覧が B に替わる →「次の問題」で B の問題が出る。対局の後の `forgetResults(m_played)` が A の添字で B の結果を消す。
- 確認: 再現（15万行の局面集をファイル選択で開き、読み込みの間に確認・対局を開く試験用プログラム）。押されたボタンを click の最中に破棄しても、Qt の QPointer の guard で ASan は何も出さなかった。
- 修正案: 対局中・モーダル中の読み込み結果は保留し、対局の後で適用する。読み込み中は初期化を断るか、確認の後に読み込みの世代と `filePath` を照らし直す（CLAUDE.md の「モーダルをまたいだら確かめ直す」の型）。

### T9 問題一覧が受け付ける SFEN を対局が断り、前の問題の盤のまま次の問題を名乗る

- 原因
  - core の SFEN の読み（`src/core/shogiposition.cpp:111-115`）は持ち駒の数に `QChar::isDigit`・`digitValue` を使うので、全角の「２」などの Unicode の数字と「0P」「01P」を受け付ける。
  - Hayanagi の `set_sfen`（`Hayanagi/src/position.cpp:583-586`）は ASCII の数字だけを数え、0 で始まる数を断る。
  - SFEN だけの行の `resolvedSfen` は正規化しない元の文字のまま（`src/kifu/positioncollectionfile.cpp:137`）。
  - `TsumeGameSession::start` は false を返す（`src/analysis/tsumegamesession.cpp:103-108`）が、`TsumePlayCoordinator::restartProblem` はその戻り値を見ない（`src/dialogs/tsumeplaycoordinator.cpp:65`）。
- シナリオ: 細工した局面集で第1問を指している途中に「次の問題」で細工した第2問へ移ると、見出しは「第2問 — 詰み手数を確認しています…」になるが、盤とセッションは第1問のまま指せる。最初に開いた問題がこれなら、平手の盤のまま進まない。
- 確認: 再現。主担当もコードで確かめた。
- 修正案
  - `resolvedSfen` には検査で正規化した SFEN を使う。
  - core の SFEN の読みで、持ち駒の数を ASCII の数字に限り、0枚を断る（棋譜・局面の読みとの共通の規則として直す）。
  - `start()` が失敗したら問題を不正として見せ、セッションを空に戻す。

### T10 大きな局面集でメモリが約17〜24倍になり、読み込み中に閉じると GUI が34秒止まる

- 測定
  - 255MiB（8,900行、各行に参考手順6,000手）で、読み込みのピーク RSS 4.4GiB、ワーカーで31秒（Release）。参考手順を問題ごとに `QStringList` で持つ（`tsumecollection.cpp:139-140`）。
  - 「SFEN moves 7g7f …」の1行で 256MiB にすると最大 RSS 6.2GB・15秒（`src/core/usiposition.cpp:74,104` の分割）。
  - 読み込み中に一覧を閉じると、`~TsumeCollectionDialog` の `m_loadWatcher.waitForFinished()`（`tsumecollectiondialog.cpp:92`）が GUI スレッドを 33.9秒止めた。`readFile` には中止の手段がない。この待ちは今回の作り替えで入った。
  - 一度読めた巨大なファイルは「前回のファイル」として開くたびに自動で読まれる。続けて開くと前の読み込みも止まらずに並行して走る。
- 確認: 再現。
- 修正案
  - 停止の旗を `readFile` まで渡し、`done` と破棄で止める。破棄で待たない（ラムダは `path` を値で持つだけ）。
  - 1行の語の数・参考手順の手数に上限を付ける。参考手順は、同梱の検証済み問題集と照合するとき以外は手数だけを持つ。

### T11 途中保存の found_positions のリッチテキストがツールチップで解釈される

- 場所: `src/dialogs/tsumeshogigeneratordialog.cpp:211`（`itemSfen->setToolTip(sfen)` が `plainToolTip` を通らない）
- 再現: sfen に `<img src="ローカルの画像">` や `<a href=…>` を入れた途中保存で再開すると、ツールチップがリッチテキストとして解釈され、ローカルの画像が読み込まれる。
- 修正案: T5 の確かめで正しい SFEN だけを戻し、ツールチップは `plainToolTip` で包む（CLAUDE.md の規則）。

---

## 3. Info の詳細

- **I1 「K*」の駒打ちで持ち駒の配列の範囲外を読む（作り替えの退行）**: `src/analysis/tsumepositionedits.cpp:240,262-263`。余詰の手が「K*5e」だと `piece_from_letter('K')` が王を返し、`hand_count(Black, King)` が `hands_[0][8]`（要素は8つ）を読む。作り替えの前は `kind >= 1 && kind <= 7` で弾いていた。読むのは同じオブジェクトの中（値は常に0）で、書き込みはない。`_GLIBCXX_ASSERTIONS` を付けたビルド（Arch の makepkg の既定）では abort する。途中保存の `repair_queue[].cook_move` から届き、エンジンの手からは届かない。試験用プログラムで再現した。修正: 王を断り、途中保存の手は `UsiMove::parse` で確かめる。
- **I2 途中保存の整数のあふれ**: `strict_cache` の手数 2147483647 で `tsumeshogiverifier.cpp:155` の `2 + longest` があふれる（UBSan で再現）。`tsumeretrogradebeam.cpp:354` の `plies*10 - attempts*15` も同じ。Hayanagi の `set_sfen` は手数 2147483647 を受け付け、`make_move` であふれる（core の検査は断るので、届くのは途中保存の生の SFEN だけ）。修正: 読み込みで手数を 1〜`kMaxTargetMoves` の奇数に限る。
- **I3 エンジンの詰み手順を確かめずに長さだけをキャッシュに入れる**: `tsumecertificationpipeline.cpp:182-192`（`recordCache`）、`tsumeretrogradegenerator.cpp:381-391`。検査器はキャッシュの値を確かめずに使い（`tsumeshogiverifier.cpp:301-304`）、厳密モードの TrimProbe は長さの違う Mate の答えを「その駒は要る」の根拠にする（`tsumecertificationpipeline.cpp:356-362`）。誤った答えを返すエンジンで「不要な駒なし」の保証が崩れうる。ランダム生成で CheckLength の答えをキャッシュする経路は作り替えで増えた。修正: キャッシュに入れる前に `validateMateLine` を通す。
- **I4 verify-tsume・generate-tsume がエンジンのオプションを指定しない**: `src/headless/tsumeverificationrunner.cpp:53`、`src/analysis/tsumeshogigenerator.cpp:72-83` は `requiredOptions()` を指定せずに起動する（GUI の判定と grow-tsume は GenerateAllLegalMoves=true・PostSearchLevel=MinLength などを指定する。`tsumemateengineclient.cpp:98-105`）。KomoringHeights を既定の設定で登録していると、不成の手を探さず、誤った不詰から余詰を見落として `unique` と答えうる。MCP から呼べる。本物の KomoringHeights では未確認。修正: 両方で `requiredOptions` を指定し、`canVerifyShortestMate` を通らないエンジンは断るか、結果にその旨を付ける。
- **I5 `std::clamp` の前提**: `tsumeretrogradegenerator.cpp:593`。CLI の `step_timeout_ms` は 100 から受け付けるので、100〜199 で下限が上限を超える。`_GLIBCXX_ASSERTIONS` のビルドでは abort する（式だけを取り出した試験用プログラムで終了コード 134）。GUI は秒単位なので届かない。修正: `std::clamp(step / 2, std::min(200, step), step)`。
- **I6 エンジンの出力の1行に上限がない**: `src/engine/engineprocessmanager.cpp:74-75`。改行のない 200MB の行で CLI が 400MB 使った。`mate` は手順を確かめずに出力し、MCP 側の asyncio の1行 64KiB の上限でジョブが失敗する（コード）。修正: 1行の長さ（例 1MiB）と手順の手数に上限を置く。
- **I7 CLI の終了時に quit が届かない**: `engineprocessmanager.cpp:161-219`。`"quit\n"` を書いた送信が、イベントループに戻らずに破棄され、エンジンは SIGKILL で終わる。終了時に状態を保存するエンジンはそれを失う。
- **I8 厳密キャッシュが満杯になると判定不能が続く**: `tsumeshogiverifier.cpp:305-309`、`tsumeretrogradegenerator.cpp:26, 313`。古い件を捨てず、途中保存からも戻されるので、長時間の生成が知らせなしに何も見つけなくなる。
- **I9 CLI の stdin に上限がない**: `src/cli/clistopwatcher.cpp:94`（改行が来ないとバッファが増え続ける）、`clicommands_tsume.cpp:258-264`（seed・exclude の行がたまる）。書けるのは親プロセスだけ。
- **I10 解析キャッシュの DB の行を信じる**: `tsumeevaluationcache.cpp:111-138`。不詰の行と、手順のない詰みの行（手順を求めない照会では 2147483647 手のような奇数も）を確かめずに使う（再現）。手順のある行は `validMateLine` で確かめ、不正な手順の行は捨てる。影響は答えを誤るだけで、書けるのはキャッシュのフォルダに書ける者だけ。
- **I11 `BoundedFile::read` の TOCTOU**: stat の後に open するので、その間に FIFO へすり替えると open で止まる。種・除外は GUI スレッドで読む。`O_NONBLOCK` で開いて fstat すれば防げる。棋譜など `BoundedFile` のほかの使い手にも共通。
- **I12 フォルダとファイルの権限**: data・cache のフォルダは 0755、`tsume_progress.sqlite`・`tsume_cache.sqlite` は 0644（umask 022）。ホームがほかのユーザーに見えると挑戦の履歴が読める。P2P の `P2pOwnerFile` のように所有者だけにするかを検討する。
- **I13 非制限の自動化とパスの欄**: 生成ダイアログの `FilePickerRow` の欄に `automationForbidden` が付いていない。途中保存は `QSaveFile` で置き換え、無いフォルダも作るので「任意のパスに JSON を書く」手段になる。非制限モードは文書でファイルの制限を保証しないので Info。V26 でエンジンの「置き場所の欄」に印を付けた方針とそろえるとよい。制限モードでは詰将棋の画面を開けず、利用者が開いていてもできるのは盤のクリックと閉じることだけ。
- **I14 出力のヘッダのエンジン名**: `clicommands_tsume.cpp:516` と生成の書き出しのヘッダはエンジン名をそのまま書く。エンジンは信頼する側なので、改行で行を足せても Info。
- **I15 Hayanagi の `has_evasion` の `ctz(0)`**: `Hayanagi/src/position.cpp:1548`。手番でない側に王手がかかった局面で歩を打つ手を生成すると、空の checkers に `__builtin_ctzll` を呼び、範囲外を読む（試験用プログラムで再現）。問題一覧・対局・生成器・検査器はこの局面を断るので、届く経路は見つからなかった。`TsumeAnalysisService::startNext` は `set_sfen` しか確かめないので、多重防御として `isDefenderKingInCheck` をかけるとよい。
- **I16 ワーカーの例外**: 証明数探索の表を確保できない（`bad_alloc`）かスレッドを作れない（`system_error`）と、QtConcurrent が例外を QFuture に入れ、`DualTsumeSearchRunner` の `watcher->result()` が GUI のスロットで投げ直して terminate になる。資源を使い切ったときだけ。
- **I17 応手の一覧の調査が窓の後も続く**: `src/dialogs/tsumeplaydialog.cpp:676-683`（窓が無ければ止めずに戻る）、`:654`。閉じた直後、`deleteLater` までの間に局面が替わると調査を再開する。44 応手の局面で窓の破棄後 14.5秒調べ続け、共有の判定器を占めた。修正: 窓が無い・見えないときは `survey()->cancel()` する。

---

## 4. 修正の優先順位の案

1. **T4・I1**（作り替えで入った）: 乱数の状態の戻し方、「K*」の範囲。小さな修正で済む。
2. **T1・T2・T3**（逆算生成の入力の長さ）: `addSeedLine`・`addExcludeLine`・`addFound` の入口で手順を `kMaxTargetMoves` 以下に切り、行数に上限を置けば、まとめて直る。ワーカースレッドへ移すのはその後でよい。
3. **T5・T6・T11・I2**（途中保存の確かめ）: 再開の入口で、局面・手順・数値をすべて確かめ直す1つの関数を置く。`BoundedFile` で読む。
4. **T8・T10・I17**（局面集の非同期の読み込み）: 読み込みの取り消しと、適用を対局・モーダルの後に回す。
5. **T9**: core の SFEN の持ち駒の数の規則（棋譜・局面の入口と共通）と、`restartProblem` の戻り値。
6. **T7・I12**: 所有者だけが読み書きできる保存（P2P の `P2pOwnerFile` の方式）にそろえる。
7. 残りの Info。I4 は MCP から届くので、Info の中では先に見る。

---

## 5. PlainText・ツールチップの規則の不揃い（実害なし）

- `src/views/tsumeproblemcard.cpp:54` の `setToolTip(sfen)`: 検査済みの SFEN には `<` が入らないので実害はない。
- `tsumecollectiondialog.cpp:301` の最終挑戦日時のツールチップ: 値は自分の DB から。
- `tsumeplaydialog` の履歴の表示と `tsumecollectiondialog` の `m_notice`: AutoText の QLabel に SQLite のエラー文を出す。
- どれも `plainToolTip`・PlainText にそろえるとよい（T11 と一緒に直せる）。

---

## 6. 確かめて健全だったもの

- **USI コマンドの差し込み**: エンジンへ送る局面は、verify-tsume・mate の SFEN と moves、seed_sfen・seed_file・exclude_file、stdin の seed・exclude、途中保存の候補の局面のどれも `UsiPosition::parse` で読み直してから作る。`sendCommand` は CR・LF を含む行を送らない。`\n`・`\r`・`\t`・U+2028・U+0085・`\v`・NUL を試し、偽エンジンの記録に残ったのは決まった形の行だけだった。`hash_mb`・`threads` は範囲を確かめた整数。
- **盤に指す手**: 対局の `play` は合法手かつ王手だけを受ける。`knownReply` は合法手の中からだけ選ぶ。同梱の検証済み問題集はファイル全体の SHA-256 を同梱の監査記録と照らし、読むたびに `validMateLine` で確かめ直す。キャッシュ・エンジンの手順も確かめ、未検証の参考手順は手数の表示にしか使わない。棋譜の書き出しは `MoveRecord::play` で指す。
- **エンジンの不正な答え**: 意味のない手順、NUL を含む bestmove、30〜200万語の手順、`checkmate timeout`、いつも同じ手順のどれも判定不能になった。判定不能・タイムアウトが不詰や「唯一解」として扱われることはない。出力する手順は検査器が内蔵の手生成から作る。
- **エンジンのプロセス**: 再起動の繰り返しは生存確認の1手詰で止まる。手放したプロセスは4秒以内に SIGKILL される。MCP は CLI を新しいセッションで起動し、強制終了ではプロセスグループごと終わらせる。
- **MCP の上限**: 2026-11-09 から変わっていない。ジョブ4件・即時のコマンド4件、`verify_tsume` は50秒以下、`generate_tsume` の発見数と状態の一覧は100件以下。時間の換算（`verify_budget_seconds*1000LL` は qint64、`timeout-ms` の旧名）も正しい。
- **再帰とスタック**: df-pn の深さは `kMaxDepth=256` で止まる。1段約0.57KiB（-O3）・0.8KiB（-O0）で、256段で約170〜230KiB。macOS の副スレッド 512KiB、Windows の 1MiB に2〜3倍の余裕がある。実際に到達した最大の深さは76。反復深化は63手まで。
- **探索のメモリ**: 証明数探索の表の上限は計約106MiB（実測の最大 RSS 133MiB、4300万局面）。どの表も一杯のときに捨てるか置き換え、空きのない線形探査にはならない。
- **停止**: 停止の旗は証明数探索が1024局面ごと、反復深化が1局面ごとに見る。旗から戻るまで1ms以下、時間の上限の超過は5ms以下。GUI の判定時間は 100ms〜600秒に絞られ、無制限は渡らない。対局・問題一覧・ヒント・応手の一覧で探索をメインスレッドで動かすものはない（T1〜T4 の生成器の開始だけが例外）。
- **スレッドの寿命**: タスクは局面を値で、停止の旗を shared_ptr で持つ。捨てた watcher は `deleteLater` でつなぎ、`this` を捕まえない。サービスの知らせは QPointer で守る。終了時はプールを待つ。共有置換表は atomic と xor で検査する。ASan のファズ（対局の流れ 21シード、内蔵の判定器・局面演算 約1.6万局面）で解放後の使用・データ競合は出なかった。
- **モーダル**: 「正解です」の知らせは遅延削除で送り手を守る。棋譜の保存はファイル選択の前に棋譜を作る。
- **SQLite**: SQL はすべて prepare とバインド（IN の `?` は件数から作る）。接続名は UUID、WAL と busy_timeout で複数のアプリが同時に使える。キャッシュは 64MiB まで。
- **局面集・種・除外**: `BoundedFile`（通常のファイル、256MiB まで）で読む。詰将棋の局面集はワーカースレッドで読み、行数の上限をかける。
- **CLI のパス**: 入力・出力とも絶対パス・通常のファイル・リンクを断る。途中保存と出力が同じファイルなら断る。一時ファイルや共有の一時フォルダは使っていない。
- **局面演算**: `finalizeSingleKingPosition` が駒の数・二歩・行き所のない駒・玉の数を最後に確かめる。`set_hand_count` は18以下。王を取る手は生成しない。`set_sfen` は玉3枚・持駒の「99P」・段の長さの過不足・不正な手番などを断り、受け付ける不正な局面（行き所のない駒・二歩・両玉など）でも探索と局面演算は異常なく動いた（I15 の局面だけが例外）。

---

## 7. 修正の記録（2026-11-30）

2026-11-30 に、報告書の4章の順で直し、1つのコミット e4ab11f6 で main へ push した。I15 の Hayanagi 本体は、その後に Hayanagi の c130460 で直し、サブモジュールの参照を更新した。

| # | 直したこと | 確かめたこと |
|---|---|---|
| T4 | 途中保存の乱数の状態は、周期の外（0 だけを返す状態）なら戻さず、種と回数から作り直す（`restoreRngState`。2巡分を捨てた後の1巡分がすべて 0 かで見分ける） | 試験 `checkpointRejectsDegenerateRngState`。監査の再現の入力で再開しても回り続けず、`stop` で止まる |
| I1 | 余詰の手の駒打ちが王なら、打つ駒として扱わない（持ち駒の配列の外を読まない） | 試験 `cookRepairsIgnoreKingDrop` |
| T1 | `analyzeLine`・`diversityKeys`・`sliceToTargetLength` は 301手（`kMaxTargetMoves`）より長い手順を扱わない。種局面は目標手数より長い手順を指さない | 60万手の種局面で落ちず、生成を続けて `stop` で止まる（最大 107MB） |
| T2 | 類似作の core のキーを、伏せた手順の文字列でなく、前後からの累積のハッシュの組（128ビット）で作る（手順の長さに比例）。`removeParentOf` は層が無ければ手順を指さない | 試験 `diversityKeysMaskOneMiddleMoveInLinearSize`（1手違いだけが一致する）。8001手の除外の1行が 56秒・2.08GB → 1.0秒・62MB |
| T3 | 種局面・除外のファイルは、局面の行 20万行・手順の手の合計 100万手を超えたら読まずに失敗にする。種局面・除外は `driveNext()` で 30ms ずつ取り込む（段階 `loading`）。取り込み終えるまで途中保存を書かない | 試験 `readInputLinesLimitsLinesAndMoves` |
| T5 | 途中保存から戻す局面は `canonicalProblemSfen` で読めるものだけを書き直した形で、手は USI の手、手数・回数は範囲内に。採択局面は目標手数の正しい詰み手順だけ。進行中の証明の不要駒の検査は、基の局面と手順を確かめ、候補を作り直して続ける。出口（`finishCertifier`）でも詰み手順を確かめる。出力ファイルは1項目1行 | 試験 `checkpointRestoreRejectsUnverifiedCertifierState`・`checkpointRestoreDropsInvalidBeamState`・`writerKeepsEachItemOnOneLine`。監査の再現の入力（偽の「認証済み」）で再開しても採択されず、出力ファイルに何も書かれない。実際に生成した途中保存からの再開の試験（GUI 部品・CLI）も通る |
| T6 | 途中保存は `BoundedFile`（通常のファイル、256MiB まで）で読む | コード |
| T11 | 結果の表の SFEN と途中保存の場所のツールチップを `plainToolTip` で包む。T5 で正しい SFEN だけを戻す | コード |
| I2 | 途中保存の整数を範囲に収める（小数から整数への変換も範囲を見てから）。詰みのキャッシュは手数 1〜301 の詰みだけを覚える | 試験 `checkpointRestoreDropsInvalidBeamState` |
| T8 | 局面集の読み込み結果は、対局中と、ほかのダイアログ（確認・ファイル選択・対局）が開いている間は当てはめず、閉じてから当てはめる | 監査の再現用プログラムを直した版にリンクして、確認・対局の両方で、B の履歴が消えないこと（挑戦2回のまま）を確かめた |
| T10 | 読み込みに停止の旗を渡し、閉じる・別のファイルを開くときに止める（破棄で待たない）。参考手順は局面集全体で 200万手までだけを持ち、position コマンドの手は指した後に捨てる（`QList::clear()` は容量を手放さないので空の一覧を入れる）。読み終えた文は持ち続けない | 255MiB の局面集で、閉じるときの待ち 33.9秒 → 6ms、読み込みのピーク 4.4GiB → 939MiB（大半はファイルのバイト列と文字列）。試験 `referenceMovesAreKeptUpToTheLimit` |
| I17 | 「応手の一覧」を閉じたら調査を止め、窓を手放す | コード（GUI 試験 `tst_tsume_play_gui` は通る） |
| T9 | core の SFEN の持ち駒の枚数を ASCII の数字に限り、0 から始まる枚数を断る（Hayanagi と同じ規則）。局面集の SFEN の行は正規化した SFEN を渡す。判定器が読めない問題は、前の問題を続けずに Failed にし、問題の局面を見せる | 試験 `handCountsAreAsciiDigitsNotStartingWithZero`、`tst_tsume_play` の追加の検査 |
| T7 | 途中保存の保存のたびに、保存先がシンボリックリンクなら断る。Unix では `QSaveFile` をやめ、同じフォルダに一時ファイルを `O_EXCL`・`O_NOFOLLOW` で作って書き、`renameat` で名前を置き換える（`TsumeRetrogradeCheckpoint::writeFile`。確かめた後に置かれたリンクもたどらない。後から追加の修正） | 試験 `checkpointWriteDoesNotFollowLinks`（保存先にリンクがあっても、リンク先を書き換えずに名前を置き換える。前の権限を引き継ぎ、一時ファイルを残さない）。`QSaveFile` は同じ条件でリンク先を書き換えることを確かめた |
| I12 | データ・キャッシュのフォルダを所有者だけ（0700）、`tsume_progress.sqlite`・`tsume_cache.sqlite`（と -wal・-shm）を 0600 にする（`AppPaths::ensurePrivateDirectory`・`restrictToOwner`） | コード |
| I3 | 証明の CheckBase・TrimProbe のエンジンの詰みの答えは、手順が正しいときだけ使い（正しくなければ判定不能）、キャッシュに入れる。逆算生成の厳密キャッシュも同じ | コード・既存の試験 |
| I4 | CLI の verify-tsume・generate-tsume も、GUI の判定と同じエンジンのオプション（`requiredOptions()`）を送る（エンジンが報告したものだけ） | 既存の試験（本物の KomoringHeights では未確認） |
| I5 | `std::clamp` の下限を上限以下にする | コード |
| I6 | エンジンの出力の1行を 1MiB までにし、超えた行は行の終わりまで読み捨てる | 既存の試験 |
| I7 | CLI の終了前に、手放したエンジンが quit を受け取って終わるのを2秒まで待つ（`EngineProcessManager::waitForRetiredProcesses`） | 既存の試験（MCP の試験を含む） |
| I8 | 詰みのキャッシュが一杯になったら古い登録から捨てる（`TsumeMateCache` は登録の順を持つ。写しを禁止）。検査器は一杯でも問い合わせを続ける | 既存の試験 |
| I9 | CLI の stdin の制御の1行を 1MiB までにする（Unix・Windows とも） | コード（Windows はビルドしていない） |
| I10 | 解析キャッシュから読む詰みの手数を 9999手までにする | コード |
| I11 | `BoundedFile::read` は Unix で `O_NONBLOCK` で開いてから `fstat` で通常のファイルかを確かめる | 既存の試験 |
| I13 | `FilePickerRow` の欄と「参照」ボタンに `automationForbidden` を付ける | コード |
| I14 | 出力ファイルは1項目1行（T5 と同じ） | 試験 `writerKeepsEachItemOnOneLine` |
| I15 | 内蔵の判定のサービス（`TsumeAnalysisService::startNext`）は、玉方に王手がかかった局面を内蔵の探索に渡さない。Hayanagi の `has_evasion` は、王手がかかっていなければ true を返す（Hayanagi c130460。打ち歩詰めの判定が、王手の線を塞ぐ歩を打った後の、王手のかかっていない局面で呼んでいた） | Hayanagi の試験に局面を足した（王手の線を塞ぐ `P*1c` が合法手に入る）。Hayanagi の試験は、通常のビルドと ASan+UBSan+`_GLIBCXX_ASSERTIONS` のビルドで全件通る。監査の再現用プログラムで UB・abort が出ない |
| I16 | 探索・候補の生成・局面集の読み込みの非同期の処理で、例外を結論の無い結果・読めない結果に変える | コード |
| 5章 | 問題カードの SFEN と最終挑戦日時のツールチップを `plainToolTip`、データベースのエラー文を出すラベルを PlainText にする | コード |

- 翻訳: 新しい文5つを日本語・英語・簡体字・繁体字に入れた（未翻訳 0）。
- 文書: `docs/dev/tsumeshogi-generator.md`（取り込みの段階・入力の上限・途中保存の確かめ）、`docs/dev/tsume-play.md`（CLI のエンジンのオプション）。
- ASan+UBSan: 直した版で ASan+UBSan 版を作り直し、監査のときのファズを回し直した。内蔵探索と局面演算（6つの種で計 1.44万局面）、対局の流れ（4つの種で各 1500手順。問題の切り替え・画面とサービスの破棄・応手の一覧・変化・コピー）とも報告なし。
- 試験: CTest 160件すべて通る（構造の上限・層の依存・翻訳・MCP の試験を含む）。`tests/gui` の `tst_tsume_collection_gui`（22件）・`tst_tsume_play_gui`（38件）・`tst_tsumeshogi_generator_gui`（8件）・`tst_tsume_search_dialog`（9件）も通る。
- 残り
  - 途中保存の厳密キャッシュの詰み・不詰と、進行中の証明の「検証済み」の段階は、形を確かめるだけで中身は信じる（人から受け取った途中保存では、唯一解の主張は崩れうる。出力する手順が正しい詰み手順であることは確かめる）。
  - 一度だけ、`tst_tsumeshogi_retrograde` の全体の実行で `endToEndGrowAndResumeWithMockEngine` の再開が 68秒かかって制限（60秒）を超えた。その後の全体の実行4回（CTest を含む）・単独の実行8回は通った（単独は 1.4秒）。時間で区切る処理を含むので、負荷で遅れることがある。

