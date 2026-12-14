# 対局開始から投了までのフロー

本ドキュメントでは、対局が開始された後の指し手の流れ（人間の着手、エンジンの着手、時計管理）から、投了などによる終局までの一連のフローを説明する。対局が始まるまでの流れは [対局ダイアログから対局開始までのフロー](game-start-flow.md) を参照。対象はローカル対局（人間同士・人間対エンジン・エンジン同士）で、CSA 通信対局は経路が分かれる所だけを記す。

先手・後手はすべて `Turn`（`Turn::Black`／`Turn::White`、`src/core/shogitypes.h`）で表す。誰が指すかは `MatchPlayers`（`src/core/matchplayers.h`）で表す。手番は盤（`ShogiBoard`）だけが持つ（`ShogiBoard::currentPlayer()`。司令塔は `MatchCoordinator::sideToMove()` で読む）。部品は起動時に `MainWindowComposer`（`src/app/mainwindowcomposer.cpp`）と 6 つのドメインモジュール（`src/app/modules/`）が全部作って配線する（[composition-root.md](composition-root.md)）。対局の司令塔 `MatchCoordinator`（`src/game/matchcoordinator.cpp`）は `MatchModule`（`src/app/modules/matchmodule.cpp`）が一度だけ作り、対局ごとに使い回す。司令塔は子ハンドラもフック（コールバックの構造体）も持たない。一手の確定・終局の判定・待った・中断と再開を自分で行い、評価値・終局は表示にシグナルで知らせる（時計の時間は `ShogiClock` が自分で知らせる）。盤・対局の手順・時計・棋譜の受け手・動作状態（`AppActivityState` の対局中・待機）をそろえて動かす部分は、通信対局（`CsaGameCoordinator`）・P2P対局（`P2pGameCoordinator`）の司令塔と共通の土台 `LiveMatchDriver`（`src/game/livematchdriver.cpp`）にまとめ、司令塔が値のメンバとして持つ。棋譜の行は `LiveMatchDriver` が `MatchRecordSink`（`src/game/matchrecordsink.h`）へ書き込む。シグナルの受け先は `MatchModule::wireInternal()` と `MainWindowComposer::wireCrossModule()` がつなぎ、主な受け先はローカル対局の画面操作 `LocalGameUiController`（`src/ui/controllers/localgameuicontroller.cpp`）である。`MatchRecordSink` の実装は全対局で共通の `MatchRecordSession`（`src/ui/controllers/matchrecordsession.cpp`）で、投了・中断・即指し・入玉宣言のメニューもこれが受ける。

盤・棋譜欄・指し手のハイライトは、司令塔が直接は動かさない。棋譜に行を書くと表示中の手（`KifuNavigationState`）が最新の手に移り、その変化を受けた部品（`BoardSyncPresenter`・`KifuDisplayPresenter` など）が自分で表示を合わせる（4.2）。

## 全体フロー図

```
対局開始（MatchCoordinator::start → LiveMatchDriver::beginMatch → beginPlay: 時計開始 → 初手がエンジンなら思考を依頼）
    │
    ▼
┌────────────────────────────────────────────────────────────┐
│ 対局ループ                                                 │
│                                                            │
│  ┌────────────────────────────────────────────────┐        │
│  │ 人間の手番                                     │        │
│  │  1. 盤のクリック（駒選択→移動先）              │        │
│  │  2. moveFromClick()（クリックを UsiMove に）   │        │
│  │  3. GameChannel::playMove()                    │        │
│  │     → MatchCoordinator::playHumanMove()        │        │
│  │       （applyMove() で盤面更新）               │        │
│  │     → Strategy → completeMove()                │        │
│  └────────────────────────┬───────────────────────┘        │
│                           │                                │
│                           ▼                                │
│  ┌────────────────────────────────────────────────┐        │
│  │ エンジンの手番                                 │        │
│  │  1. position + go を送る（非同期）             │        │
│  │  2. bestmove 受信 → Usi::matchMoveReady        │        │
│  │  3. applyEngineMove()（合法手判定・盤面更新）  │        │
│  │     → completeMove()                           │        │
│  └────────────────────────┬───────────────────────┘        │
│                           │                                │
│                           ▼                                │
│  盤に指すと盤の手番が相手に移る（ShogiBoard::turnChanged） │
│  completeMove(): LiveMatchDriver::commitLocalMove() で     │
│                  時計の確定・棋譜追記（表示が最新の手へ）  │
│                  → 千日手 → 最大手数を判定                 │
│  時計の tick ごとに残り時間を判定 → 時間切れ負け           │
│  対局ループに戻る                                          │
└────────────────────────────────────────────────────────────┘
    │
    │ 投了 / 中断 / 時間切れ / 千日手 / 持将棋 / 入玉宣言 / 反則
    ▼
┌────────────────────────────────────────────────────────────┐
│ 終局処理（MatchCoordinator::endGame                        │
│           → LiveMatchDriver::finishMatch）                 │
│  1. 時計を止め、エンジンへ gameover を送る                 │
│     （MatchEngineSeat::finishMatch）                       │
│  2. 棋譜に終局行（「▲投了」など）を書き、棋譜を確定して    │
│     自動保存し（設定時。finishRecord）、動作状態を待機に   │
│     戻して gameEnded を出す                                │
│  3. 知らせ方（Notice）に応じて、結果の知らせ               │
│     （gameOverMessage）、gameEndProcessed（エンジン同士の  │
│     連続対局なら次局へ）、中断なら gameInterrupted         │
└────────────────────────────────────────────────────────────┘
```

---

## 1. 人間の着手フロー

### 1.1 盤面クリック → 駒選択

**ファイル:** `src/board/boardinteractioncontroller.cpp`

```
ユーザーが盤面をクリック
    ↓
ShogiView::clicked(QPoint)          （BoardModule::wireInternal() が接続）
    ↓
BoardInteractionController::onLeftClick(pt)
```

`onLeftClick()` の処理:

1. 受け付けの確認: 盤で指した手の行き先（`BoardInputRoute`、`src/board/boardinputroute.h`）の `acceptsInput()` が false なら無視する。主画面の行き先は `BoardMoveController` で、`BoardMoveController` のコンストラクタが `setInputRoute(this)` で登録する。受け付けるかは盤の手の行き先 `OperationPolicy::boardInput()`（`src/ui/policy/operationpolicy.cpp`。規則は `AppCapabilities::compute()`、`src/ui/policy/appcapabilities.h`）が `None` でないかで決める。局面編集中は `Edit`、待機中は棋譜を変えてよければ（`canEditRecord`）`Variation`、対局中（ローカル・通信・P2P）は今の対局の窓口が人間の手番と答えれば（`GameChannel::isHumanToMove()`。ローカル対局は `MatchCoordinator::canAcceptMove()` かつ `isHumanSide(盤の手番)`、通信対局は人間が指していて自分の手番）`Game`。解析中・詰み探索中・検討中は `None` で受け付けない。
2. 1回目のクリック（駒選択）: 持ち駒のない駒台のマスは無視する。`ShogiView::startDrag()` でドラッグを始め、`selectPieceAndHighlight()` で駒を選ぶ。選んだマスを `BoardHighlightLayer::Selection` の層に、合法な移動先（`EngineMoveValidator` で判定）を `LegalDestinations` の層に出す（メニューで表示を切り替えられる）。相手の駒台や空きマスは選ばない。`m_waitingSecondClick = true` に設定する。
3. 2回目のクリック（移動先指定）: 同じマスならキャンセルする。別のマスなら行き先の `BoardInputRoute::submit(from, to)` に渡し、行き先から戻ってから `ShogiView::endDrag()` でドラッグを終える（行き先が成り・不成を尋ねている間もドラッグ状態を保つ）。

右クリック（`onRightClick()`）は、2回目のクリック待ちなら選択を取り消す。局面編集中なら行き先の `BoardInputRoute::cycle(square)` に渡す（`BoardMoveController` が `PositionEditSession::cycleEditPiece()` で駒の成・不成・先後を巡らせる）。盤の手番が替わったとき（`ShogiBoard::turnChanged`。`BoardInteractionController` のコンストラクタが接続）と動作状態が変わったとき（`AppActivityState::changed`。`BoardMoveController` が接続）も、つまんでいた駒の選択を取り消す（`cancelPendingClick()`）。

### 1.2 指し手のルーティング

```
BoardInputRoute::submit(from, to)
    ↓  （主画面の行き先は BoardMoveController）
BoardMoveController::playMove(from, to)        （src/ui/controllers/boardmovecontroller.cpp）
    ↓  局面編集以外は BoardInteractionController::moveFromClick() で UsiMove にする（成り・不成もここで決まる）
BoardMoveController::playUsiMove(move)
    ↓  対局中（BoardInput::Game）
GameChannels::active()->playMove(move)          （src/game/gamechannel.h。対局の種類で分岐しない）
    ├─ ローカル対局: LocalGameChannel → MatchCoordinator::playHumanMove(move)   … Played / Rejected
    └─ 通信対局・P2P対局: CsaGameChannel → CsaGameCoordinator::sendHumanMove(move) など … Sent / Rejected
```

`BoardMoveController::playMove()` は、盤の手の行き先（`OperationPolicy::boardInput()`。`AppCapabilities::BoardInput`）で処理を分ける。クリックは1回だけ `UsiMove` にし、その後は `playUsiMove()` が扱う。定跡ウィンドウで選んだ手は成り・不成まで決まっているので、`JosekiWindowController` が `playUsiMove()` を直接呼ぶ（盤の座標に戻さない）。

- 局面編集中（`BoardInput::Edit`）なら `PositionEditSession::applyEditMove()` に渡して終わる。
- 指せない（`BoardInput::None`）か、クリックが手にならなければ、`onMoveApplied(from, to, false)` で選択を取り消して終わる。
- 対局していない待機中（`BoardInput::Variation`）なら、指した手を表示中の手の次の手（変化）として記録して終わる（`BranchTreeEditController::recordMove()`。盤の手も定跡の手も同じ）。
- 対局中（`BoardInput::Game`）なら、今の対局の窓口（`GameChannels::active()`）の `GameChannel::playMove(move)` に渡す。ローカル対局の `LocalGameChannel` は `MatchCoordinator::playHumanMove(move)` を呼ぶ。司令塔は、手を受け付け（`canAcceptMove()`：終局しておらず棋譜に書ける）、盤の手番が人間（`isHumanSide()`）のときだけ、`GameBoard::applyMove(move, lastMoveDestination())` で合法手か確かめて指し、指した手（`RecordEntry`）を Strategy の `onHumanMove(played)` に渡す（2章）。考慮時間の確定・棋譜への追記・千日手と最大手数の判定・エンジンへの手番渡しは司令塔が行う。不合法なら盤は変えずに `Rejected` を返す。
- 通信対局・P2P対局の窓口は、合法手か確かめて相手・サーバーへ送り（通信対局は `CsaGameCoordinator::sendHumanMove()`）、`Sent` を返す。盤は確認を受けてから変えるので、ここでは指さず、`BoardInteractionController::showSentMove(move)` で表示だけを指した後にする。
- 結果（`Played`・`Rejected`）は `BoardInteractionController::onMoveApplied()` に渡して選択のハイライトを更新する（1.4）。

### 1.3 指し手の検証と盤面更新

**ファイル:** `src/board/boardinteractioncontroller.cpp`（クリックを手にする）、`src/game/gameboard.cpp`（指す）、`src/kifu/model/moverecord.h`（棋譜の1行）

```cpp
std::optional<UsiMove> BoardInteractionController::moveFromClick(const QPoint& from, const QPoint& to) const;
std::optional<RecordEntry> GameBoard::applyMove(const UsiMove& move, BoardSquare previousTo);
```

盤のクリック（表示の座標）は、盤の操作の `moveFromClick()` が盤を変えずに `UsiMove` にする（合法手の判定と成り・不成の決定）。詰将棋を解く画面（`TsumePlayDialog`）も同じ関数を使う。指すのは対局の盤 `GameBoard` の `applyMove()` で、指し手どおりの成り・不成が合法か（`isLegal()`）を確かめてから `commitMove()` で盤に指す。エンジンの手（2.2）・定跡の手も同じ `applyMove()` を通る。指した手は棋譜の1行（`RecordEntry`）として返し、対局の手順への追加は司令塔が行う。

#### 処理ステップ

| ステップ | 処理内容 |
|---|---|
| 入力検証 | 移動元が盤上の駒か、手番の側の駒台の駒（玉は打てない。並びは `BoardCoordinates`）かを確認する。座標は `BoardCoordinates::usiMoveFromSquares()` で `UsiMove` にする |
| 合法手判定 | `EngineMoveValidator::legalStatus()` で、成り・不成それぞれが合法かを調べる |
| 成り判定 | 下の「成り判定の詳細」のとおり。どちらも不合法なら `nullopt` を返し、盤は変えない |
| ドラッグ終了 | 行き先の `submit()` から戻った後に、盤の操作が `ShogiView::endDrag()` を呼ぶ |
| 棋譜の行と盤面更新 | `commitMove()` が盤の局面の写しで `MoveRecord::play(局面, move, previousTo)` を呼び、指した手の行（`RecordEntry`）を作る（棋譜の読み込みの `KifLineBuilder::addMove()` と同じ関数。棋譜文字列は `KifMoveText::format()` の日本語表記で、例: `"▲７六歩(77)"`。呼び出し側が渡した直前の手の移動先 `previousTo` と同じマスなら「同」。対局では `MatchCoordinator::lastMoveDestination()`（`LiveMatchDriver::lastMoveDestination()`））。指した後の局面を `ShogiBoard::replacePosition()` で盤に渡し、変わったマス・駒台・手番だけを知らせる（SFEN の手数も1つ進む。手番が替わると `ShogiBoard::turnChanged` が出る。3.5） |

駒を置いた知らせ `piecePlaced`（駒音）はここでは出さない。司令塔が一手を確定し終えてから `LiveMatchDriver::notifyPiecePlaced()` で出す（4.4）。

#### 成り判定の詳細

```
moveFromClick() の成り・不成
    ├─ 成りだけ合法（行き所のない駒など）→ 成る
    ├─ 不成だけ合法 → 成らない
    ├─ 両方合法
    │    └─ 盤の操作を作るときに渡した成りの選び方で対局者に選ばせる
    │         主画面: PromoteDialog::ask(主画面)
    │         詰将棋を解く画面: PromoteDialog::ask()
    └─ どちらも不合法 → nullopt
```

主画面の成りの選び方は `MainWindowComposer::createBoard()` が盤の操作（`BoardInteractionController`）を作るときに `PromoteDialog::ask` を渡す。エンジンの手と定跡の手は成り・不成が決まった `UsiMove` で届くので、`moveFromClick()` を通らず、`applyMove()` が指し手どおりの成り・不成が合法かだけを確かめる。

### 1.4 着手後のハイライト更新

**ファイル:** `src/board/boardinteractioncontroller.cpp`

```
BoardInteractionController::onMoveApplied(from, to, success)
```

- 成功時: 直前の手の移動元（`BoardHighlightLayer::LastMoveFrom`）と移動先（`LastMoveTo`）を出し、選択（`Selection`）を消す。色は層ごとに `ShogiViewHighlighting` が決める。
- 失敗時（不合法手）: 選択とドラッグ状態を取り消す。

一手を確定して棋譜に書くと（人間の手もエンジンの手も）、表示中の手がその手に移り、`BoardSyncPresenter::syncToCurrentNode()`（`src/ui/presenters/boardsyncpresenter.cpp`）が `BoardInteractionController::showMoveHighlights()` でその手の移動元・移動先を示す（4.2）。

---

## 2. 対局モード別の着手後処理

人間の着手の後処理とエンジンの着手は、対局モードごとの Strategy（`src/game/`）が手番を進め、一手の確定は司令塔が行う。

```
MatchCoordinator::playHumanMove(move)          （GameBoard::applyMove() で指した後）
    ↓
GameModeStrategy::onHumanMove(played)          （対局モードの Strategy）
    ↓
MatchStrategyHost::completeHumanMove(played)   （司令塔 → completeMove()、2.1）
```

Strategy は対局開始時（と再開時）に `MatchCoordinator::createStrategy()` が `MatchStartOptions::players`（`MatchPlayers`）から作り、エンジンの席の投了・宣言勝ち・エラーのシグナルを司令塔につないでから、すぐに `start()` を呼ぶ。

| 対局者 | Strategy | エンジンの枠 |
|---|---|---|
| 先手・後手ともエンジン（`engineVsEngine()`） | `EngineVsEngineStrategy`（先手・後手のパスと名前） | 先手 E1、後手 E2 |
| 片方がエンジン（`hasEngine()`） | `HumanVsEngineStrategy`（エンジンの手番 `m_engineSide` は `isEngine(Turn::Black)` なら先手、でなければ後手。パスは `MatchStartOptions::engine(side).path`） | E1 |
| どちらも人間 | `HumanVsHumanStrategy` | なし |

Strategy は `MatchStrategyHost`（`src/game/gamemodestrategy.h`。`MatchCoordinator` が private に実装する）を通して、エンジンの枠（`engines()`）・持ち時間の出どころ（`timeSource()`。対局時計の `ClockTimeSource`）・盤の手番（`sideToMove()`）・終局したか（`isGameOver()`）を読み、一手の確定（`completeHumanMove()`・`applyEngineMove()`）、エンジンへの思考の依頼（`requestEngineMove(side)`）、エンジンの初期化を待つ間の時計の停止（`setWaitingForEngines()`）を司令塔に頼む。Strategy は手番ごとに誰が指すかだけを決める。

対局で指すエンジンは、Strategy が持つ `MatchEngineSeat`（`src/game/matchengineseat.cpp`）1台ずつで扱う（`GameModeStrategy::engineSeat(side)`。司令塔の `engineSeatFor(side)` もここから引く）。`MatchEngineSeat::start(Params)` は `EngineSlots`（`src/engine/engineslots.cpp`）の枠（E1・E2。思考情報と通信ログの表示先）からエンジンを借り（`acquire(owner, slot, name)` が返す move-only の `EngineLease`）、通信ログの見出しと持ち時間の出どころ（`Usi::setMatchTimeSource()`）を渡し、`Usi` のシグナルを自分のシグナルにつないでから `Usi::startEngine()` で起動する。エンジンの初期化・指し手・投了・入玉宣言勝ち・エラーは `MatchEngineSeat` のシグナル（`initialized`・`moveReady`・`resigned`・`declaredWin`・`errorOccurred`）で届く。ほかの持ち主が同じ枠を取った・`destroyEngines()` で全部の枠を破棄したとき（`engineRevoked(owner)`）も `errorOccurred` で知らせる。`EngineSlots` は合成ルートが作り、司令塔（`MatchCoordinator::Deps::engines`）・検討・詰み探索（`AnalysisSession`）・棋譜解析・通信対局が共有する。枠の部品はリース・取り上げの知らせ・表示の消去だけを受け持ち、手番や時計は知らない。人間対エンジンでは、エンジンは手番によらず E1 に置く。

エンジンへの思考依頼は非同期である。依頼した関数はすぐに戻り、指し手は `UsiMatchHandler::moveReady` → `Usi::matchMoveReady(const UsiMatchMove&)` → `MatchEngineSeat::moveReady` で Strategy の `onEngineMoveReady()` に届く。人間が先に指した後でもエンジンが初期化中なら、Strategy は初期化を待つ間時計を止め（`setWaitingForEngines(true)`）、`initialized` を受けてから思考を頼む。`UsiMatchMove`（`src/engine/usimatchhandler.h`）は、指した側・指し手・考えた時間・最善の読み筋の評価値を持つ。先読みの局面は `UsiMatchHandler` だけが持ち、`UsiMatchMove` には載せない。

### 2.1 一手の確定: MatchCoordinator::completeMove()

人間の手（`completeHumanMove()`）もエンジンの手（`applyEngineMove()`）も、盤に指した後はこの関数で一手を確定する。時計・対局の手順・棋譜への書き込みは共通の土台 `LiveMatchDriver::commitLocalMove()`（`src/game/livematchdriver.cpp`）が行う。

```
MatchCoordinator::completeMove(played, engineScore, measuredElapsedMs)
    ├─ 終局済みなら false
    ├─ LiveMatchDriver::commitLocalMove(played, measuredElapsedMs)   … 棋譜を確定済みなら nullopt（false を返す）
    │   ├─ エンジンの手なら clock->setMeasuredConsiderationTime(mover, measuredElapsedMs)（3.1）
    │   ├─ 時計（通知は QSignalBlocker で止め、最後にまとめて知らせる）
    │   │      clock->commitMove(mover)                 … 考慮時間を合計に足し、秒読み・加算を適用（3.3）
    │   │      played.time = clock->recordTime(mover)   … 棋譜に書く消費時間
    │   │      clock->setConsiderationTimeMs(mover, 0)
    │   │      clock->setCurrentPlayer(sideToMove())   … 時計の手番を盤の手番に合わせる（3.5）
    │   ├─ 対局の手順に足す: m_record.entries.append(played)
    │   ├─ 棋譜に書く: m_sink->appendRecord(played)    … MatchRecordSession → LiveGameSession（4.2）
    │   │      表示中の手が最新の手に移り、盤・ハイライト・棋譜欄が合う
    │   └─ clock->notifyTimeUpdated()                 → ShogiClock::timeUpdated → TimeDisplayPresenter（3.6）
    ├─ エンジンの手なら emit engineMovePlayed(mover, ply, score) → EvaluationGraphPresenter::plotEngineScore()
    ├─ LiveMatchDriver::notifyPiecePlaced(mover, ply) → GameBoard::piecePlaced（4.4）
    ├─ 千日手チェック: checkAndHandleSennichite() → 成立なら false（8.4）
    └─ 最大手数チェック: maxMoves > 0 && 手数 >= maxMoves → handleMaxMoves()、false（8.3）
```

戻り値は対局が続くか（`true`）である。手数（`currentPly()`）は対局の手順（`RecordLine`）の手の数で、途中局面から始めた対局ではそれまでの手も数える。

### 2.2 人間 vs エンジン（HvE）: HumanVsEngineStrategy

**ファイル:** `src/game/humanvsenginestrategy.cpp`

人間が指した後、エンジンに思考を依頼し、届いた指し手を司令塔に指させる。

Strategy は作られたときにエンジンの席 `MatchEngineSeat`（`m_seat`）を作り、席の `initialized` と `moveReady` を自分のスロットにつなぐ。`start()` は前の対局のエンジンを破棄し（`EngineSlots::destroyEngines()`）、席の `MatchEngineSeat::start()` に枠 1（E1）・エンジンの手番・パス・名前・持ち時間の出どころ（`MatchStrategyHost::timeSource()`）を渡して起動する。起動の失敗は `start()` から戻った後に `MatchEngineSeat::errorOccurred` で届く。

#### 人間の着手後: onHumanMove()

```
HumanVsEngineStrategy::onHumanMove(played)
    ├─ (1) 一手を確定: host.completeHumanMove(played)（2.1）→ false（終局）なら return
    └─ (2) 盤の手番がエンジンなら requestEngineMoveWhenReady()
           ├─ エンジンが初期化中なら m_moveWanted = true、host.setWaitingForEngines(true) で時計を止めて待つ
           │      （MatchEngineSeat::initialized → onEngineInitialized() が時計を再開して思考を頼む）
           └─ そうでなければ思考を依頼（非同期）
                  m_waitingForMove = true
                  host.requestEngineMove(m_engineSide)
```

`MatchCoordinator::requestEngineMove(side)` は、探索させる局面（`UsiPosition`）を確定済みの対局の手順から作り（`LiveMatchDriver::usiPosition()`。作れなければエンジンのエラーとして中断する）、`engineSeatFor(side)->requestMove(position)`（→ `Usi::requestMatchMove()`）を呼ぶ。定跡を使う対局者（`MatchStartOptions::engine(side).joseki`）で、条件に合う定跡手があれば（`JosekiMovePicker::pick()`）、探索させずに `MatchEngineSeat::requestBookMove()` で定跡手を指させる（1秒置いてから指す。持ち時間が足りなければ短くする）。局面に至った直前の手（`UsiPosition::lastMove()`）がエンジン側に届き、読み筋の「同」表記と盤の強調に使われる（エンジンに直前の手を別に知らせる呼び出しは無い）。先読みの当たり・外れは `UsiMatchHandler` が自分の持つ先読みの局面と比べて判断する。思考時間はエンジンにつないだ時間の出どころ（`MatchTimeSource`。ローカル対局は対局時計の `ClockTimeSource`）から、思考を始める時点で求める（3.4）。

#### USI通信の詳細

思考の依頼と bestmove の受け取りは `src/engine/usi.cpp`、`src/engine/usimatchhandler.cpp`、`src/engine/usienginesession.cpp`、`src/engine/usiprotocolmachine.cpp` にある。`UsiEngineSession` はプロセスと1つのタイマー（段階の期限）を持ち、送る行・タイマー・知らせはすべて USI の状態機械 `UsiProtocolMachine`（`std::variant` の排他的な状態）が返す効果（`UsiEffects`）のとおりに行う。

1. `Usi::requestMatchMove(position)`: `UsiMatchHandler::requestMove()` を呼ぶ。
2. `UsiMatchHandler::requestMove()`: 前の依頼と先読みの局面（`m_ponder`）をいったん捨てる（`cancelAsync()`）。エンジンが初期化中なら、依頼を覚えて（`PendingInit::Move`）初期化の完了（`UsiEngineSession::ready` → `onSessionReady()`）の後で頼み直す。探索する手番は `position.sideToMove()` で求める。時間の出どころが時間切れを返せば（`MatchSearchTiming::expired`）何もしない。頼まれた局面が先読みの局面と値として等しく、`UsiEngineSession::sendPonderHit()` が通れば `ponderhit` で続ける。そうでなければ `startAsyncSearch()` を呼ぶ（外れた先読みは、探索の部品が `stop` で止めて結果を捨ててから探し直す）。
3. `UsiMatchHandler::startAsyncSearch()`: 応答待ちのタイマー（時間切れのある対局では今の手に使える残り時間）を始め、探索の依頼（`UsiSearchRequest`）を `UsiEngineSession::search()` に渡す。`go` の時間は送る直前に決める（`goAtStart`。`UsiGoTimeCalculator::compute()`、3.4。先読みを止める間に時間が切れたら送らない）。セッションは `position` と `go` を送る。
4. bestmove 受信: `UsiProtocolMachine::handleBestMove()` が行を `UsiBestMove` にし、考慮時間（`go` または `ponderhit` からの経過）と最善の読み筋の評価値を添えて `bestMoveReceived` を出させる（取り消した探索の結果は捨てて知らせない）。`UsiMatchHandler::onBestMoveReceived()` は、依頼した手の結果だけを扱い（先読みの結果は使わない）、`resign`・`win` なら探索した手番を添えて `resigned`・`declaredWin` を出す（5.4、8.5）。通常の手なら `MatchTimeSource::finishTurn()`（ローカル対局は `ClockTimeSource` が `ShogiClock::finishTurn()`）で手番の時間を精算し（時間切れならここで止める）、指し手・考慮時間・評価値を `UsiMatchMove` にまとめる。指し手を局面に指せれば（`UsiPosition::withMove()`）、予想手があれば予想手まで指した局面を先読みの局面にして先読み（`go ponder`）を始める。指せない手（反則）なら先読みはしない。どちらも `moveReady` を出し（`Usi::matchMoveReady` に中継）、指せない手は対局の側が反則手として扱う。

#### エンジンの指し手: onEngineMoveReady()

```
MatchEngineSeat::moveReady(move)（Usi::matchMoveReady の中継）
    ↓
HumanVsEngineStrategy::onEngineMoveReady(move)
    ├─ (1) 待っていた手か確かめる（m_waitingForMove、move.side がエンジンの手番、終局していない）
    └─ (2) host.applyEngineMove(move)

MatchCoordinator::applyEngineMove(move)
    ├─ 終局済み・棋譜に書けないなら false（canAcceptMove()）
    ├─ gameBoard->applyMove(move.move, lastMoveDestination())（合法手か確かめて指す。「同」の基準は手順の最後の手の移動先）
    │      └─ 反則手: handleEngineIllegalMove(move.side) → false（8.6）
    └─ completeMove(played, move.score, move.elapsedMs)（2.1。エンジンの考慮時間の時計への受け渡しと、評価値グラフへの追記を含む）
```

#### エンジンが先に指す場合

エンジンが先に指すとき（エンジンが先手のときと、駒落ちでエンジンが上手のとき）は、対局開始の最後に `LocalGameUiController::startGame()` が呼ぶ `MatchCoordinator::beginPlay()` が時計を動かし、Strategy の `startInitialMoveIfNeeded()` を呼ぶ。

```
MatchCoordinator::beginPlay()
    ├─ エンジンの初期化を待っていなければ clock->startClock()
    └─ HumanVsEngineStrategy::startInitialMoveIfNeeded()
           ├─ 終局済み・思考待ち・エンジンの手番でないなら return
           └─ requestEngineMoveWhenReady()
                  ├─ エンジンが初期化中なら host.setWaitingForEngines(true) で時計を止めて待つ
                  │      → MatchEngineSeat::initialized → onEngineInitialized() が
                  │        setWaitingForEngines(false) で時計を再開して requestEngineMove() を呼ぶ
                  └─ requestEngineMove() → host.requestEngineMove(m_engineSide)
```

指し手は同じく `onEngineMoveReady()` に届く。人間の初手は、相手エンジンの初期化中も計時を続ける。

### 2.3 人間 vs 人間（HvH）: HumanVsHumanStrategy::onHumanMove()

**ファイル:** `src/game/humanvshumanstrategy.cpp`

```cpp
void HumanVsHumanStrategy::onHumanMove(const RecordEntry& played)
{
    m_host.completeHumanMove(played);
}
```

HvHはエンジン通信がないため、一手を確定するだけである（2.1。秒読み/フィッシャー加算の適用、棋譜への追記、千日手・最大手数の判定）。考慮時間は、人間対エンジンの人間の手と同じく対局時計が数える（3.1）。

`start()` はログを出すだけである。

### 2.4 エンジン vs エンジン（EvE）: EngineVsEngineStrategy

**ファイル:** `src/game/enginevsenginestrategy.cpp`

EvEの対局は、エンジンの指し手を受けるたびに `QTimer::singleShot(0, ...)` で次の手番を予約するループで進行する。

```
EngineVsEngineStrategy（作るとき）
    └─ 先手・後手の席 MatchEngineSeat（m_black・m_white）を作り、両方の initialized → kickNextTurn、
       moveReady → onEngineMoveReady を接続

EngineVsEngineStrategy::start()
    ├─ 前のエンジンを破棄し（destroyEngines()）、m_black を枠 1（先手）、m_white を枠 2（後手）で
    │  MatchEngineSeat::start() により起動する
    └─ kickNextTurn()（エンジンはまだ初期化中なので、待つ状態にして戻る）

kickNextTurn()            ← beginPlay() の startInitialMoveIfNeeded() からも呼ばれる
    ├─ (1) 思考待ち・終局済み・エンジンがそろっていないなら何もしない
    ├─ (2) どちらかのエンジンが初期化中なら setWaitingForEngines(true) で時計を止めて待つ
    │      （MatchEngineSeat::initialized で再び呼ばれ、setWaitingForEngines(false) で時計を再開する）
    └─ (3) 手番のエンジンに思考を依頼（非同期）
           m_waitingForMove = true
           host.requestEngineMove(host.sideToMove())

onEngineMoveReady(move)   ← MatchEngineSeat::moveReady（Usi::matchMoveReady の中継）
    ├─ (1) 思考待ちで、終局しておらず、move.side が盤の手番か確かめる
    ├─ (2) host.applyEngineMove(move)（2.2）
    │      └─ false（反則手・千日手・最大手数・終局）なら return
    └─ (3) 次のターンをスケジュール
           QTimer::singleShot(0, this, &EngineVsEngineStrategy::kickNextTurn)
```

`QTimer::singleShot(0, ...)` により、Qtのイベントループに制御を返してから次のターンを始める。思考の依頼も非同期なので、エンジンが考えている間も UI は止まらない。探索させる局面（`UsiPosition`）は人間対エンジンと同じく、司令塔が対局の手順から作る。相手エンジンの読み筋の「同」の基準も、その局面の直前の手（`lastMove()`）から決まる。時計は `setWaitingForEngines()` が止め・動かすが、`beginPlay()` より前（対局の準備中）は動かさない。

---

## 3. 時計管理

**ファイル:** `src/core/shogiclock.cpp`

`ShogiClock` は先手・後手の状態（残り時間・考慮時間・総考慮時間・秒読みに入っているか）を `SideState` にまとめて持ち、API はすべて `Turn` で受ける。50ms ごとの tick（`updateClock()`）で、時計の手番の側の残り時間と考慮時間を進める。時計は合成ルート（`MainWindowComposer::createBoard()`）が作り、司令塔（`MatchCoordinator::Deps::clock`・`CsaGameCoordinator::Deps::clock`・`P2pGameCoordinator::Deps::clock`。各司令塔の `LiveMatchDriver` が持つ）と `TimeDisplayPresenter` に渡す。ローカル対局の時計は時間切れの判定と消費時間の確定の正本（`LiveMatchDriver::ClockMode::Authoritative`）で、通信対局・P2P対局では相手・サーバーの残り時間を写す表示用（`ClockMode::Mirror`）である。司令塔はこの時計を読む時間の出どころ `ClockTimeSource`（`src/engine/matchtimesource.h`）を持ち（`MatchStrategyHost::timeSource()`）、`MatchEngineSeat::start()` が対局のエンジンに `Usi::setMatchTimeSource()` でつなぐ。対局を始めるときは `MatchCoordinator::start()` から呼ぶ `LiveMatchDriver::beginMatch()` が `MatchStartOptions::time` の持ち時間の決まり・時間切れの扱いと開始局面の手番を時計に入れ、棋譜の文書（`KifuDocument::beginMatch()`）が対局情報に持ち時間と開始日時を書く（終了日時は `recordMatchEnd()`。対局情報のほかには持たない）。持ち時間の決まりと表示の仕様は [時間設定の仕様](game-time-control-spec.md) を参照。

### 3.1 時間計測の仕組み

対局モードごとに異なる方法で考慮時間を計測する。

| モード | 計測方法 | 計測開始 | 計測終了 |
|---|---|---|---|
| HvH・HvE（人間） | 時計自身の計時（tick で時計の手番の側の考慮時間に足す） | 時計の手番が人間に移ったとき（`ShogiClock::setCurrentPlayer()`） | 一手を確定したとき（`LiveMatchDriver::commitLocalMove()` の `commitMove()`） |
| HvE（エンジン）・EvE | `UsiMatchMove::elapsedMs`（`UsiProtocolMachine` が go または ponderhit からの経過を測る） | go（または ponderhit）送信時 | bestmove受信時 → `MatchCoordinator::applyEngineMove()` が `completeMove()` に渡し、`LiveMatchDriver::commitLocalMove()` が `setMeasuredConsiderationTime()` |

`setMeasuredConsiderationTime()` は、中断した対局を再開した手番では、中断前に使っていた考慮時間を足して確定する。

### 3.2 タイマー管理

Strategy は考慮時間を測らない（人間の手は対局時計、エンジンの手は USI の状態機械が測る）。終局（`LiveMatchDriver::finishMatch()`）では時計を終局状態にして止め（`ShogiClock::markGameOver()`・`stopClock()`）、待った（`LiveMatchDriver::undoPlies()`）では時計も `ShogiClock::undoPlies()` で戻す。エンジンの初期化を待つ間は、司令塔の `setWaitingForEngines(true)` が時計を止める。

### 3.3 秒読み/フィッシャー加算の適用

各着手後に、司令塔の `completeMove()` が指した側の `Turn` で `ShogiClock::commitMove()` を呼ぶ:

```cpp
void ShogiClock::commitMove(Turn player)
{
    SideState& s = side(player);
    // 累積へ加算した現在手の時間を、時計表示で二重に数えない。
    if (m_currentPlayer == player) m_currentConsiderationCommitted = true;
    s.totalConsiderationMs += s.considerationMs;
    updateShownConsideration(player);

    // 終局後は秒読み/加算は行わず、表示更新のみ
    if (m_gameOver) {
        emit timeUpdated();
        return;
    }

    const TimeControlSide& r = rules(player);
    if (r.byoyomiMs > 0) {
        // 残り0以下 or 既に秒読み中なら秒読み時間に戻す
        if (s.remainingMs <= 0 || s.byoyomiApplied) {
            s.remainingMs = r.byoyomiMs;
            s.byoyomiApplied = true;
        }
    } else if (r.incrementMs > 0 && s.remainingMs > 0) {
        // 次の手番の分の加算（使い切った後は加算しない）
        s.remainingMs += r.incrementMs;
    }

    // 着手を確定した状態を、次の手番の開始状態として「待った」用に残す。
    pushHistory();
    emit timeUpdated();
}
```

棋譜の行に書く消費時間は、確定した後に `recordTime(player)`（`RecordTime`）で読む。

### 3.4 USI goコマンドの時間パラメータ計算

**ファイル:** `src/engine/usigotime.cpp` - `UsiGoTimeCalculator::compute()`

対局の種類（人間対エンジン、エンジン同士、CSA通信対局、P2P対局）によらず、この計算だけで `go` の時間を求める。入力（`UsiGoTimeInput`）は時間の決まり（`TimeControl`）と先後の残り時間である。エンジンとの対局のやり取り（`UsiMatchHandler`）は、エンジンにつないだ時間の出どころ `MatchTimeSource`（`src/engine/matchtimesource.h`）だけから時間を読む。思考を始める時点で `snapshot(side, pondering)` が `MatchSearchTiming`（`input`・応答を待つ期限 `timeoutMs`・時間切れ `expired`）を返す。人間対エンジン・エンジン同士では `ClockTimeSource` が対局時計（3章の冒頭）の残り時間を読む（`UsiGoTimeCalculator::fromClock()`）。CSA通信対局では自分の手を指すエンジンの部品 `CsaEnginePlayer`（`src/network/csaengineplayer.cpp`）が `MatchTimeSource` を実装し、`CsaGameProgress::engineTiming(pondering, elapsedThisTurnMs, marginMs)` がサーバーの残り時間から作る `UsiGoTimeInput` を返す（表示用の時計は読まない。P2P対局は `P2pEnginePlayer` が同じ役割）。時計のない場合とテストは `FixedTimeSource` が決まった値を返す。

```
UsiGoTime compute() の返り値:
    btime      = 先手の残り時間（ms）
    wtime      = 後手の残り時間（ms）
    byoyomi    = 秒読み（ms）
    binc       = 先手フィッシャー加算（ms）
    winc       = 後手フィッシャー加算（ms）
    useByoyomi = byoyomi を送るか（false なら binc/winc を送る）
```

**秒読みモード**の場合:
- 秒読み期間に入っている側の `btime`/`wtime` は0になる（時計の持ち時間の残りが0のため）
- `byoyomi` には、手番側の秒読みの残り（stop 待ちや局面の準備で使った分を引いた値）を使う

**フィッシャーモード**の場合:
- `btime`/`wtime` には、時計の残り時間から次に使う加算分を引いた値を設定する（将棋所の USI 仕様どおり、`btime + binc` が今回の手に使える時間）。先読み（`go ponder`）では自分の加算がまだ適用されていないので、自分の残り時間はそのまま送る
- `binc`/`winc` に加算時間を設定

どちらの方式でも、手番側の予算から余裕（最大250ms）を引く。秒読みから先に引き、加算方式で `btime` が足りなければ手番側の `binc` を減らす（詳細は [時間設定の仕様](game-time-control-spec.md) の「エンジンへの時間指定」）。

### 3.5 盤の手番と時計の手番

手番の正本は盤（`ShogiBoard`）である。盤に指すと（`GameBoard::commitMove()` が指した後の局面を `ShogiBoard::replacePosition()` で渡す）手番が相手に移り、`ShogiBoard::turnChanged` が出る。手番の表示は盤の手番をそのまま示す。

```
ShogiBoard::replacePosition(指した後の局面)    （GameBoard::commitMove() の中）
    ↓ 前の局面と手番が違えば
ShogiBoard::turnChanged(Turn)
    ├─ ShogiView::clearPendingPosition()                 … 確認待ちの手の表示をやめる（ShogiView::setBoard() が接続）
    ├─ BoardChromeWidget::setActiveSide(Turn)             … 対局者名の手番の印（ShogiView::setBoard() が接続）
    └─ BoardInteractionController::cancelPendingClick()  … つまんでいた駒の選択を取り消す
```

時計は、どちらの側の時間を減らすかを自分で持つ（`ShogiClock` の手番）。一手を確定するときに `LiveMatchDriver::commitLocalMove()` が `ShogiClock::setCurrentPlayer(sideToMove())` で時計の手番を盤の手番に合わせる（2.1）。対局の開始時は `LiveMatchDriver::beginMatch()` が開始局面の手番を、中断した対局の再開時は同じ関数の中の `ShogiClock::restoreSnapshot()` が中断したときの手番を時計に入れる。`ShogiClock::setCurrentPlayer()` は、前回の tick からの経過時間を前の手番の側に精算してから手番を切り替え、新しい手番の側の考慮時間を0から数え直す（同じ手番なら何もしない）。

エンジンの bestmove を受け取ったときは、`UsiMatchHandler::onBestMoveReceived()` が `MatchTimeSource::finishTurn()`（`ClockTimeSource` は `ShogiClock::finishTurn()`）で時計を精算し、手番が切り替わるまでエンジンの側の時間を減らさない。

### 3.6 時計のUI更新

```
ShogiClock::timeUpdated()
    ↓  （TimeDisplayPresenter のコンストラクタが接続。司令塔は中継しない）
TimeDisplayPresenter::showClock()            … 時計の今の残り時間と手番を読む
    ↓
TimeDisplayPresenter::showTimes(blackMs, whiteMs, sideToMove)
```

`ShogiClock::timeUpdated()` は、tick で表示する秒が変わったときと、`commitMove()`・`startClock()`・`stopClock()` などで状態が変わったときに出る。`LiveMatchDriver::commitLocalMove()` は時計の通知を止めてまとめて値を変えた後、`ShogiClock::notifyTimeUpdated()` で今の値の `timeUpdated` を1回出す（2.1）。CSA通信対局・P2P対局でも、相手・サーバーの残り時間を写した同じ時計（`LiveMatchDriver::syncMirrorClock()`）を同じ経路で表示する。

`TimeDisplayPresenter::showTimes()`（`src/ui/presenters/timedisplaypresenter.cpp`）の処理:
- 先手・後手の時計の文字列を盤の対局者欄に設定する（`ShogiView::chrome()->card(Turn)` で取る側ごとの `PlayerCard::setClockText()`）。制限ありは残り時間 `HH:MM:SS`（秒は切り上げ）、無制限は「消費 HH:MM:SS」
- 手番の側の残り時間と秒読みから警告の段階を決め、`BoardChromeWidget::setUrgency()` に設定する。警告の段階は時計から決める。手番の印は盤の手番が決める（3.5）ので、ここでは変えない

---

## 4. 棋譜記録

### 4.1 対局の手順（RecordLine）

対局の手順は、司令塔が持つ共通の土台 `LiveMatchDriver` の `RecordLine m_record`（`src/kifu/model/recordline.h`。`MatchCoordinator::record()` で読める）が正本である。開始局面（`startSfen`）と、指した手の行（`RecordEntry`）の並びで、各行はその手の後の局面の SFEN を持つ。終局の行は含めない。

```
startSfen  "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1"  (開始局面)
entries[0] "▲７六歩(77)"  sfen = "lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL w - 2"
entries[1] ...
```

- `MatchCoordinator::start()` が `MatchStartOptions::recordLine` の `currentPly` までに切り、`LiveMatchDriver::beginMatch()` が手順にする（後続の手は捨てる）。
- `LiveMatchDriver::commitLocalMove()` が確定した手を末尾に足す。行の SFEN は `GameBoard::commitMove()`（`MoveRecord::play()`）が指した後の局面から作る（`Position::apply()` が SFEN の手数を1つ進める）。
- エンジンに探索させる局面は `LiveMatchDriver::usiPosition()`（`m_record.usiPosition(currentPly())`）、次の手の「同」表記の基準は `lastMoveDestination()`（`m_record.destinationOf(currentPly())`）、千日手の判定は `record().sfens()` から作る。待った（`undoTwoPlies()`）は `LiveMatchDriver::undoPlies(2)` で盤・手順・時計・棋譜の末尾の2手を取り除き、両方のエンジンの席に `MatchEngineSeat::forgetPonder()` で先読みの局面を捨てさせる。

対局の設定・対局者・最大手数・終局の情報は `MatchSessionState`（`src/game/matchcoordinator.h`）が持つ。棋譜を確定したか（終局行を書いたか）と動作状態のリースは `LiveMatchDriver` が持つ。先読みの局面はエンジンの `UsiMatchHandler` だけが持つ。

### 4.2 棋譜行の追記

司令塔の `LiveMatchDriver` は確定した行を `MatchRecordSink` に書き込む。受け手は全対局で共通の `MatchRecordSession`（`src/app/matchrecordsession.cpp`。`MainWindowComposer::createSessions()` が `GameChannels::setRecordSinkAll()` で、`LocalGameChannel::setRecordSink()` → `MatchCoordinator::setRecordSink()` → `LiveMatchDriver::setRecordSink()` に設定）で、ライブ対局のセッション（`LiveGameSession`、`src/kifu/livegamesession.cpp`）を通して分岐ツリーに追記する。追記すると表示中の手（`KifuNavigationState`）が足した行に移り、`KifuNavigationState::changed` を受けた部品がそれぞれ表示を合わせる。

```
LiveMatchDriver::commitLocalMove() / finishMatch()
    ↓ m_sink->appendRecord(entry)
MatchRecordSession::appendRecord(entry)          （src/app/matchrecordsession.cpp）
    ├─ 棋譜の途中から続けた対局では、消費時間の累計を続ける（LiveGameSession::continuedTime()）
    │   （未保存の印は付けない。ツリーにノードを足すと revision が進み、KifuDocument::isModified() が true になる）
    ├─ LiveGameSession::appendRecord(entry)
    │      ├─ 分岐ツリーに子ノードを足す（同じ手の子があれば使い回す）
    │      └─ 表示中の手を足したノードに移す（KifuNavigationState::setCurrentNode()）
    │            ↓ KifuNavigationState::changed
    │            ├─ KifuDisplayPresenter::refresh()          … 棋譜欄・分岐候補欄・分岐ツリーに足した行を出し、カーソルを合わせる
    │            ├─ BoardSyncPresenter::syncToCurrentNode()  … 盤は対局の盤がもう指しているので入れ替えず、指し手をハイライトする
    │            ├─ EvaluationGraphPresenter::showCurrentPly()
    │            └─ JosekiWindowController::updateJosekiWindow() など
    └─ 指し手の行なら emit gameMoveRecorded(指す前の SFEN, USI の手)
           └─ JosekiRegistrationController::recordBoardMove()  … 「盤の手を登録」がオンなら定跡に登録する
```

終局行を書いた後は `LiveGameSession::canAddMove()` が false になり、`MatchRecordSession::canAppendRecord()` も false を返す。司令塔は棋譜に書けないときは手を指さない（`canAcceptMove()`・`applyEngineMove()`）。通信対局・P2P対局の行も、それぞれの司令塔（`CsaGameCoordinator`・`P2pGameCoordinator`）の `LiveMatchDriver` が同じ `MatchRecordSink`（`MatchRecordSession`）に書く。

### 4.3 対局の状態の持ち主

| データ | 持ち主 |
|---|---|
| 対局の手順（開始局面・指した手・各手の後の局面） | `LiveMatchDriver::m_record`（`RecordLine`。`MatchCoordinator::record()` で読む） |
| 棋譜を確定したか・動作状態のリース | `LiveMatchDriver`（`isRecordFinished()`・`ActivityLease`） |
| 対局の設定・対局者・最大手数・終局の情報 | `MatchSessionState` |
| 先読みの局面 | `UsiMatchHandler`（エンジンごと） |
| 盤と手番 | `ShogiBoard`（`GameBoard` が持つ） |
| 残り時間・考慮時間・時計の手番 | `ShogiClock` |
| 対局者・持ち時間と対局の開始・終了日時（対局情報・棋譜用） | `KifuDocument`（対局者は `players()`、持ち時間と日時は対局情報 `header()`） |
| 中断した対局（再開用） | `MatchCoordinator::m_interruptedGame`（`InterruptedGameState`） |
| 棋譜の正本（分岐ツリー） | `KifuBranchTree`（`LiveGameSession` が対局の手を足す） |
| 表示中の手 | `KifuNavigationState` |

対局の手順は分岐ツリーの写しではない。対局の開始時に、表示中の手順（`KifuNavigationState::currentRecordLine()`）から作る（[対局開始フロー](game-start-flow.md)）。

### 4.4 駒を置いた知らせ（piecePlaced）

`completeMove()` は棋譜に書いて表示を合わせた後に `LiveMatchDriver::notifyPiecePlaced(mover, ply)`（→ `GameBoard::notifyPiecePlaced()`）を呼ぶ。

```
GameBoard::piecePlaced(mover, ply)
    └─ PieceSoundPlayer::playMoveSound()   … 駒音（MainWindowComposer::connectBoard() が接続）
```

定跡ウィンドウは、表示中の手の変化（`KifuNavigationState::changed`）で `JosekiWindowController::updateJosekiWindow()` が更新する（4.2）。通信対局・P2P対局では、相手の手とエンジンの手は確認を受けて盤に指した後に（`LiveMatchDriver::commitMirrorMove()`）、人間が盤で指した自分の手は相手・サーバーへ送ったとき（駒を置いた時点。盤の表示もこの時点で指した後になる。`LiveMatchDriver::notifyMoveSent()`）に `notifyPiecePlaced()` を呼ぶ（1手につき1回）。評価値グラフは、エンジンの手のたびに司令塔が出す `engineMovePlayed(side, ply, score)` を `EvaluationGraphPresenter::plotEngineScore()` が受けて、その手の評価値（`UsiMatchMove::score`。指した側から見た最善の読み筋の評価値）を足す（人間対エンジン・エンジン同士で同じ）。

---

## 5. 投了フロー

### 5.1 投了の発動

**ファイル:** `src/app/menuactionswiring.cpp`

```cpp
QObject::connect(ui->actionResign, &QAction::triggered, recordSession, &MatchRecordSession::resign);
```

ユーザーがメニュー「対局」→「投了」をクリックすると発動する。確認ダイアログは表示されない（即座に投了処理が実行される）。投了のメニューが有効になるのは、人間が参加する対局（人間同士・人間対エンジン）の対局中と、CSA 通信対局中・P2P対局中だけである（`AppCapabilities::canResign`。`UiStatePolicyManager` がメニューに写す。ローカル対局で人間が参加するかは、`OperationPolicy` が今の窓口に聞く `GameChannels::activeHasHumanPlayer()`）。

### 5.2 投了のルーティング

```
MatchRecordSession::resign()                    （src/app/matchrecordsession.cpp）
    ↓ GameChannels::active()->canResign()               … 受け付けなければ知らせて終わる（ローカル対局は手番の人間だけ、通信対局は自分の手番）
    ↓ GameChannels::active()->resign()                  … 対局の種類で分岐しない（GameChannel、src/game/gamechannel.h）
    ├─ CSA通信対局中（DuringCsaGame）: CsaGameChannel::resign() → CsaGameCoordinator::onResign()
    ├─ P2P対局中（DuringP2pGame）:    P2pGameChannel::resign() → P2pGameCoordinator::resign()
    └─ ローカル対局中（DuringGame）:  LocalGameChannel::resign()
           ↓
       MatchCoordinator::handleResign()          （src/game/matchcoordinator.cpp）
```

対局していなければ `GameChannels::active()` は nullptr で、何もしない。中断（`breakOff()` → `GameChannel::breakOff()`）・すぐ指させる（`makeEngineMoveNow()` → `GameChannel::moveNow()`）・入玉宣言（8.5）も同じ窓口を通る。

### 5.3 MatchCoordinator::handleResign()

**ファイル:** `src/game/matchcoordinator.cpp`

投了処理の中核メソッド。

```cpp
void MatchCoordinator::handleResign()
{
    if (isGameOver()) return;
    endGame({Cause::Resignation, sideToMove()}, Notice::Announce);
}
```

#### 処理ステップ

1. 終局済みチェック: 終局済みなら何もしない。
2. 敗者の決定: 投了の敗者は盤の手番の側（`sideToMove()`）。エンジンの手番の投了は `MatchRecordSession::resign()` の `canResign()` が断るので、利用者の操作でエンジンの投了にはならない。
3. 終局: `endGame(info, Notice::Announce)`（6.1）。時計の停止、エンジンへの終了通知（下表）、終局行の追記、棋譜の確定、待機への切り替え、`gameEnded`、結果の知らせまで行う。

#### エンジンへの終了通知

**ファイル:** `src/game/matchcoordinator.cpp`、`src/game/matchengineseat.cpp`、`src/game/matchending.cpp`

すべての終局処理（`endGame()`）は、`LiveMatchDriver::finishMatch()` が時計を止めた直後（終局行を書く前）のフック `beforeAppendEnding` で、Strategy の `engineSeat(side)` ごとに `MatchEngineSeat::finishMatch(info, side)` を呼ぶ。結果は枠ではなく、エンジンが指している手番と終局の原因から `MatchEnding::engineResult()` が決め（通信対局・P2P対局と同じ対応）、`MatchEngineSeat::finish(GameOverResult)` で知らせる。

| 終局の原因 | 通知内容 |
|---|---|
| 勝ち負けのある終局（投了・時間切れ・反則負け・入玉宣言勝ち・連続王手の千日手） | 負けた側（`GameEndInfo::loser`）を指すエンジンに `"gameover lose"`、相手を指すエンジンに `"gameover win"` |
| 勝ち負けのない終局（`MatchEnding::isDraw()`。中断・持将棋・最大手数・千日手） | すべてのエンジンに `"gameover draw"` |

人間同士ではエンジンが無いので何も送らない。人間対エンジンではエンジンは E1 にあり、その手番で勝ち負けを決める。`finish()` はまずエンジンの知らせの接続を外し（終局の後に届く投了の bestmove などを受けない）、`Usi::finishGame(result)` で終局の手順をまとめて行う。対局のやり取りの待ちを取り消し（`UsiMatchHandler::cancelAsync()`。遅れて届いた bestmove で着手・先読みを再開させない）、状態機械 `UsiProtocolMachine::finishGame()` が、探索中なら `stop` を送って結果を捨て、`gameover` を送り、プロセスを止める（`quit` を送り、応答しなければ強制終了する。思考情報の表示は残す）。エンジンは枠に残す。通信対局（`CsaEnginePlayer`）・P2P対局（`P2pEnginePlayer`）の終局も同じ `MatchEngineSeat::finishMatch()` を使う。

### 5.4 エンジン投了: handleEngineResign(Turn side)

**ファイル:** `src/engine/usimatchhandler.cpp`、`src/game/matchengineseat.cpp`、`src/game/matchcoordinator.cpp`

エンジンが `bestmove resign` を返した場合の処理。

```
USIエンジンが "bestmove resign" を送信
    ↓
UsiProtocolMachine::handleBestMove() が UsiBestMove（special = Resign）にし、UsiEngineSession が bestMoveReceived を出す
    （取り消した探索に遅れて届いた結果は知らせない）
    ↓
UsiMatchHandler::onBestMoveReceived()
    （手番の探索の結果だけを扱う。外れた先読みの結果は使わない）
    ↓  emit resigned(探索した手番)   … 時計を精算する前に知らせる
Usi::resigned(side)
    ↓  （MatchEngineSeat::start() が接続）
MatchEngineSeat::resigned(side)
    ↓  （MatchCoordinator が Strategy を作ったときに engineSeat(side) ごとに接続）
MatchCoordinator::handleEngineResign(side)   ← side はエンジンの手番（Turn）
    └─ endGame({Resignation, side}, Notice::Announce)
           投了したエンジンに "gameover lose"（エンジン同士なら相手に "gameover win"）、どちらも quit
```

- 手番は `UsiMatchHandler` が探索した局面（`position`）から求める。人間対エンジンではエンジンが後手でも E1 に入るが、知らせはエンジンの手番で出る。
- 入玉宣言勝ちの `bestmove win` も同じく `UsiMatchHandler` の `declaredWin(side)` → `Usi::declaredWin` → `MatchEngineSeat::declaredWin(side)` → `MatchCoordinator::handleEngineWin(side)` に届く（8.5）。
- 中断の後に届く `bestmove resign` は、`endGame()` の `MatchEngineSeat::finish()` が接続を外した後なので受けない（8.2）。
- エンジンが「すぐ指させる」に応えるときは、`MatchRecordSession::makeEngineMoveNow()` → `GameChannel::moveNow()` → `MatchCoordinator::forceImmediateMove()` → `MatchEngineSeat::moveNow()`（`Usi::requestImmediateMove()`。定跡手を待っていればすぐ指させ、探索中なら `stop` を送る）。

`resign`・`win` の bestmove は `Usi::matchMoveReady` では知らせない（`UsiMatchHandler::onBestMoveReceived()` が特殊な指し手を先に処理する）。

---

## 6. 終局状態管理

### 6.1 endGame()

**ファイル:** `src/game/matchcoordinator.cpp`、`src/game/livematchdriver.cpp`

終局の入口で、すべての終局処理（中断を含む）が呼ぶ。時計・エンジン・終局行・棋譜の確定・動作状態は共通の土台 `LiveMatchDriver::finishMatch()` が決まった順で行う（通信対局・P2P対局の司令塔も同じ関数を使う）。

```cpp
void MatchCoordinator::endGame(const GameEndInfo& info, Notice notice)
{
    if (!m_session.finish(info)) {
        qCDebug(lcGame) << "endGame() ignored: already over";
        return;
    }
    m_playing = false;
    m_waitingForEngines = false;

    LiveMatchDriver::EndingParams ending;
    ending.info = info;
    ending.sideToMove = sideToMove();
    ending.autoSave = (info.cause != Cause::BreakOff);
    ending.markClockGameOver = true;
    ending.commitClockForEnding = true;
    ending.requireCanAppendForEnding = true;
    ending.releaseActivity = true;
    ending.beforeAppendEnding = [this, &info]() {
        for (const Turn side : {Turn::Black, Turn::White}) {
            if (MatchEngineSeat* seat = engineSeatFor(side)) seat->finishMatch(info, side);
        }
    };
    m_driver.finishMatch(ending);
    emit gameEnded(info);

    switch (notice) {
    case Notice::Announce:
        emit gameOverMessage(tr("対局終了"), resultMessage(info));
        [[fallthrough]];
    case Notice::Declaration:
        emit gameEndProcessed(info);
        break;
    case Notice::Interrupt:
        if (m_interruptedGame) emit gameInterrupted();
        break;
    }
}
```

`LiveMatchDriver::finishMatch(ending)` は次の順に行い、2回目からは何もしない（`isRecordFinished()`）。

1. 時計を終局状態にして止める（`ShogiClock::markGameOver()`・`stopClock()`。終局の行の時間を確定しても、秒読み・加算はしない）
2. `beforeAppendEnding`: 対局のエンジンに終局を知らせて終える（5.3）
3. 終局行を書く（6.3。`requireCanAppendForEnding` なので、棋譜に書けるときだけ）
4. `beforeFinishRecord`（ローカル対局では使わない）
5. 棋譜の受け手の `finishRecord(autoSave)`: 終局の行を書いた棋譜を確定して終了日時を記録し、自動保存する（中断は保存しない。連続対局の次局が始まる前に書き出す。7.3）
6. 動作状態のリースを手放す（待機に戻る。7.2）

`notice` は終局の後の知らせ方である。

| `Notice` | 使う終局 | 終局後に出すシグナル |
|---|---|---|
| `Announce` | 投了・時間切れ・反則手・千日手・連続王手の千日手・最大手数 | `gameOverMessage` → `gameEndProcessed` |
| `Declaration` | 入玉宣言（人間・エンジン） | `gameEndProcessed` |
| `Interrupt` | 中断（利用者の操作・エンジンのエラー） | 再開用の状態があれば `gameInterrupted` |

`MatchSessionState::finish()` は終局済みなら `false` を返し、そうでなければ終局の情報（`end()`）を持つ。終局の情報はこのクラスの操作（`finish()`・`clearEnd()`）でだけ変える。

終局の型は `src/game/matchending.h` にある（`MatchCoordinator::Cause`・`GameEndInfo` はその using エイリアス）:

```cpp
struct MatchGameEndInfo {
    MatchCause  cause = MatchCause::Resignation;  ///< 終局原因
    Turn        loser = Turn::Black;              ///< 敗者（勝ち負けのない終局では使わない）
};
```

敗者は `MatchSessionState::end()->loser`（`Turn`）で持つ。

#### 発行されるシグナル

受信先は `MainWindowComposer::connectGame()` がつなぐ。発行の順は表の上から下である。棋譜の確定（`MatchRecordSink::finishRecord()`）と、動作状態を待機にしたこと（`AppActivityState::changed`）は、`gameEnded` より前に済んでいる（7.2・7.3）。

| シグナル | 受信先 | 処理内容 |
|---|---|---|
| `gameEnded` | `LocalGameUiController::onGameEnded()` | 中断なら連続対局の設定を戻す（7.3） |
| `gameOverMessage` | `LocalGameUiController::showGameOverMessage()` | 結果のダイアログ（`NotificationPresenter::replaceInformation`。エンジン同士の連続対局で次の局が残っていれば閉じるのを待たず（`Wait::No`）、前の局の知らせは閉じる。最後の局と連続対局でない対局は閉じるまで待つ） |
| `gameEndProcessed` | `LocalGameUiController::onGameEndProcessed()` | エンジン同士の連続対局なら次局へ（7.4） |
| `gameInterrupted` | `LocalGameUiController::onGameInterrupted()` | 中断の行を `attachInterruptedRecord()` で中断した対局に結びつけ、「対局再開」を使えるようにする（8.2） |

### 6.2 結果の知らせ: resultMessage()

**ファイル:** `src/game/matchcoordinator.cpp`

`Notice::Announce` の終局では、`endGame()` が `resultMessage()` の文で `gameOverMessage(tr("対局終了"), …)` を出す。中断（8.2）は結果を知らせず、自動保存もしない。入玉宣言（8.5）は `gameEndProcessed` だけを出し、結果は宣言の判定結果のダイアログで知らせる。自動保存はどの終局でも、`LiveMatchDriver::finishMatch()` が呼ぶ棋譜の受け手の `MatchRecordSession::finishRecord()` が行う（中断を除く）。

駒落ちで対局情報の見出しが下手・上手のとき（`usesHandicapNames()`。司令塔が `MatchCoordinator::Deps::document` の `KifuDocument::usesHandicapNames()` を読む）は、先手・後手の代わりに下手・上手と呼ぶ。

| 終局原因 | メッセージ |
|---|---|
| `Resignation` | 「%1の投了。%2の勝ちです。」（%1 は敗者、%2 は勝者） |
| `Timeout` | 「%1の時間切れ。%2の勝ちです。」 |
| `MaxMoves` | 「最大手数に達しました。持将棋です。」 |
| `IllegalMove` | 「%1の反則負け。%2の勝ちです。」 |
| `Sennichite` | 「千日手が成立しました。」 |
| `OuteSennichite` | 「%1の連続王手の千日手。%2の勝ちです。」 |
| `Jishogi`・`NyugyokuWin`・`BreakOff`・`Checkmate`・`AgreedDraw` | （ローカル対局の `Notice::Announce` では使わない。既定の文は「対局が終了しました。」。`Checkmate`・`AgreedDraw` は P2P対局の原因） |

### 6.3 棋譜への終局手追記: LiveMatchDriver::finishMatch()

棋譜欄に終局手（「投了」「時間切れ」等）を1行だけ追記する。`endGame()` が呼ぶ `LiveMatchDriver::finishMatch()` の中で行う。

#### 終局手の棋譜表記

終局行は `RecordEntry::ending(terminal, mover, time)` で作り、表記は印（▲/△）と終局語の表（`TerminalTypes::label()`、`src/core/terminaltype.cpp`）から作る。終局語と印の側は `MatchEnding::endingOf(info, 手番)`（`src/game/matchending.cpp`）が決める。原因から終局語を `MatchEnding::terminalOf()` で決め（最大手数は持将棋、連続王手の千日手は王手をかけていた側の反則負け）、印の側を `RecordEntry::endingSide()` で決めて、`RecordEntry::forSideToMove()` で勝敗を変えずに手番側の行にそろえる（手番でない側の反則負けは手番側の反則勝ち。棋譜の形式は終局の行を手番側の行としてしか書けない。棋譜の読み込み・CSA通信対局の `CsaGameProgress::endRecord()` と同じ規則）。

| 終局原因 | `TerminalType` | 棋譜表記例 | 印（▲/△）の側 |
|---|---|---|---|
| 投了 (Resignation) | `Resign` | `"▲投了"` / `"△投了"` | 敗者 |
| 時間切れ (Timeout) | `Timeout` | `"▲時間切れ"` / `"△時間切れ"` | 敗者 |
| 反則負け (IllegalMove) | `IllegalLoss` | `"▲反則負け"` / `"△反則負け"` | 敗者（敗者が手番でなければ、手番側の `IllegalWin`） |
| 中断 (BreakOff) | `Interrupt` | `"▲中断"` / `"△中断"` | 中断したときの手番の側 |
| 入玉勝ち (NyugyokuWin) | `DeclarationWin` | `"▲入玉勝ち"` / `"△入玉勝ち"` | 勝者（宣言した側） |
| 持将棋 (Jishogi)・最大手数 (MaxMoves) | `Impasse` | `"▲持将棋"` / `"△持将棋"` | 終局した局面の手番の側 |
| 千日手 (Sennichite) | `Repetition` | `"▲千日手"` / `"△千日手"` | 終局した局面の手番の側 |
| 連続王手の千日手 (OuteSennichite) | `IllegalLoss`／`IllegalWin` | `"▲反則負け"` / `"△反則勝ち"` など | 終局した局面の手番の側。王手を続けた側の反則負け（`IllegalLoss`）を手番側にそろえるので、王手を続けた側が手番なら「反則負け」、相手が手番なら「反則勝ち」 |

`▲` = 先手、`△` = 後手。

#### 二重追記防止と消費時間

```cpp
// LiveMatchDriver::finishMatch() の終局行の部分（params.explicitEndingEntry が無いとき）
const RecordEntry::Ending ending = MatchEnding::endingOf(params.info, params.sideToMove);
RecordEntry entry;
if (params.commitClockForEnding && m_clock) {
    m_clock->commitMove(ending.side);
    entry = RecordEntry::ending(ending.terminal, ending.side, m_clock->recordTime(ending.side));
} else {
    entry = RecordEntry::ending(ending.terminal, ending.side);
}
if (m_sink && (!params.requireCanAppendForEnding || m_sink->canAppendRecord())) {
    m_sink->appendRecord(entry);
}
```

`endGame()` は終局済みなら何もせず、`finishMatch()` も棋譜を確定済みなら何もしないので、終局行は1対局で1回だけ書く。通信対局はサーバーの結果から作った行（`CsaGameProgress::endRecord()`）を `explicitEndingEntry` で渡す。

終局行の考慮時間は、その行を行った側（入玉宣言勝ちでは宣言した勝者、千日手・持将棋・最大手数・中断では手番の側、連続王手の千日手では手番側にそろえた行の側、それ以外は敗者）のものである。ローカル対局は `commitClockForEnding` で、時計は `finishMatch()` が終局状態にして止めてあるので、`commitMove()` は秒読み・加算をせずにその側の考慮時間を確定し、`recordTime()` を棋譜の行に書く。

---

## 7. 終局後のUI状態遷移

`endGame()` の処理と、そのシグナルは次の順に表示へ届く。

### 7.1 表示中の手（終局行）

`LiveMatchDriver::finishMatch()` が終局行を書くと、表示中の手が終局行に移る（4.2）。`KifuNavigationState::changed` を受けて、`KifuDisplayPresenter` が棋譜欄のカーソルを最終行（終局行）に合わせ、`BoardSyncPresenter` が盤のハイライトを消す（終局行は盤を変える手ではないので `BoardInteractionController::clearAllHighlights()`）。盤の局面は終局した局面のまま変わらない。

### 7.2 棋譜を確定して動作状態を待機に戻す

`LiveMatchDriver::finishMatch()` は終局行を書いた後で棋譜の受け手の `finishRecord()` を呼んで棋譜を確定し（7.3）、それから動作状態のリース（`ActivityLease`）を手放して `AppActivityState` を `Idle` にする。`UiStatePolicyManager` が `AppActivityState::changed` を受けて（private の `refreshActivity()`）、メニュー・ツールバー・棋譜欄の移動ボタン・分岐ツリーのクリック・盤のクリックを待機の状態にする（できる操作の規則は `AppCapabilities`）。待機中に盤で指した手は棋譜の変化として記録する（1.2）。時計は `finishMatch()` が止めている。

### 7.3 MatchRecordSession::finishRecord() と LocalGameUiController::onGameEnded()

**ファイル:** `src/app/matchrecordsession.cpp`、`src/app/localgameuicontroller.cpp`

```
MatchCoordinator::endGame() → LiveMatchDriver::finishMatch()
    └─ MatchRecordSink::finishRecord(autoSave = 中断でない)   … MatchRecordSession::finishRecord()。
       │   通信対局・P2P対局の終局も、それぞれの司令塔の LiveMatchDriver::finishMatch() が同じ関数を呼ぶ
           ├─ (1) ライブ対局のセッションを確定する（LiveGameSession::commit()）。中断も確定する
           │      （再開は中断の行を除いて記録し直す。待つ間も変化の手・分岐の編集・評価値グラフの追従ができる）
           ├─ (2) 終局時刻を記録し、対局情報に反映（終局行を書いた後で行う）
           │      KifuDocument::recordMatchEnd()
           │        └─ 対局情報の終了日時（今）を書く（未保存に数えない。棋譜の途中から続けた対局では書かない）
           │             → emit headerValueSet → GameInfoPane::updateGameInfoValue()
           └─ (3) autoSave で自動保存の指定が有効なら（MatchAutoSave::isActive()）
                  KifuFileController::autoSaveKifu(dir, extension)   … 連続対局の次局・通信対局の次の対局より前に書き出す

LocalGameUiController::onGameEnded(info)   … gameEnded（待機に戻した後）
    └─ 中断なら連続対局の設定を戻す（ConsecutiveGameSeries::reset()）
```

自動保存の指定（`MatchAutoSave`: `enabled`・`dir`・`extension`）は、対局の開始時に `MatchRecordSession` が覚える。ローカル対局は `LocalGameUiController::startGame()` が `MatchRecordSession::beginMatchRecord()` に渡す `MatchStartOptions::autoSave`（対局ダイアログの設定。拡張子は `kifu`）、通信対局は司令塔が `LiveMatchDriver::beginMatch()` から `beginRecord()` に渡す `MatchRecordStart::autoSave`（接続ダイアログで選んだ保存先と形式）である。

### 7.4 LocalGameUiController::onGameEndProcessed()

結果の知らせの後に呼ばれる（中断では出ない。自動保存は 7.3 で済んでいる）。エンジン同士の対局（`MatchCoordinator::players().engineVsEngine()`）で、連続対局の残りがあれば（`ConsecutiveGameSeries::shouldStartNextGame()`）`ConsecutiveGameSeries::startNextGame()` で次局を予約する。次局は今の終局処理を抜けてから `ConsecutiveGameSeries::nextGameReady` → `LocalGameUiController::startNextGame()` で始まる（[対局開始フロー](game-start-flow.md) の連続対局）。

---

## 8. その他の終局条件

### 8.1 時間切れ: handlePlayerTimeOut()

**ファイル:** `src/game/matchcoordinator.cpp`

```cpp
void MatchCoordinator::handlePlayerTimeOut(Turn player)
{
    if (isGameOver()) return;
    endGame({Cause::Timeout, player}, Notice::Announce);
}
```

時計の残り時間が0になると、`ShogiClock::playerTimeOut(Turn)`（引数は時間が切れた側）から呼ばれる。

```
ShogiClock::updateClock()（50ms ごとの tick）
    ↓ chargeElapsed(): 時計の手番の側の残り時間を減らし、秒読みがあれば秒読みに入る
    ↓ 残りが0で、時間切れを負けにする設定のとき
ShogiClock::declareTimeout(player)
    ├─ 時計を終局状態にし、tick を止める
    └─ emit playerTimeOut(player)
    ↓  （MatchCoordinator のコンストラクタが接続）
MatchCoordinator::handlePlayerTimeOut(Turn player)
    └─ endGame({Timeout, player}, Notice::Announce)
           ├─ 時計を止める
           ├─ 時間が切れた側に "gameover lose"、相手に "gameover win" → quit
           ├─ 終局行 "▲時間切れ" / "△時間切れ"
           └─ 「%1の時間切れ。%2の勝ちです。」
```

時間切れの判定は、持ち時間に制限があり、時間切れを負けにする設定（`ShogiClock::setLoseOnTimeout(true)`）のときだけ行う（`ShogiClock::enforcesTimeout()`）。

### 8.2 中断: handleBreakOff()

**ファイル:** `src/game/matchcoordinator.cpp`

ユーザーがメニュー「対局」→「中断」をクリックした場合（`MatchRecordSession::breakOff()` → `LocalGameChannel::breakOff()`）と、エンジンのエラー（8.7）で呼ばれる。CSA通信対局では `MatchRecordSession::breakOff()` が窓口（`CsaGameChannel::breakOff()`）経由で、対局中なら `CsaGameCoordinator::requestChudan()` に渡す（局と局の間なら `stopGame()` でログアウトする）。

```cpp
void MatchCoordinator::handleBreakOff()
{
    if (isGameOver()) return;
    captureInterruptedGame();
    // 時計の精算時に時間切れが確定した場合、中断に上書きしない。
    if (isGameOver()) return;
    endGame({Cause::BreakOff, sideToMove()}, Notice::Interrupt);
}
```

中断の後に届く `bestmove resign` は、終局の知らせ（`MatchEngineSeat::finish()`）が接続を外した後なので受けない。`quit` に応答しない場合も強制終了まで進める。中断後の思考表示は残す。

```
MatchCoordinator::handleBreakOff()
    ├─ (1) 終局済みチェック
    │
    ├─ (2) 再開用に対局の状態を保存（captureInterruptedGame()）
    │      ShogiClock::pauseAndSnapshot() で時計を止めて状態を写し、開始の設定・対局の手順を
    │      InterruptedGameState に入れる（「同」表記の基準は再開後も手順の最後の手から導く）
    │
    ├─ (3) 時計を止めたときの精算で時間切れが確定していれば return
    │
    └─ (4) endGame({BreakOff, 手番の側}, Notice::Interrupt)
           ├─ 時計を終局状態にして止める
           ├─ MatchEngineSeat::finishMatch() → finish(Draw): 知らせの接続を外し、エンジンへ "gameover draw" と quit
           ├─ 終局行 "▲中断" / "△中断" を追記し、棋譜を確定し（自動保存はしない）、待機に戻して gameEnded
           └─ 再開用の状態があれば emit gameInterrupted()
                  → LocalGameUiController::onGameInterrupted() が中断の行を MatchCoordinator::attachInterruptedRecord() で結びつけ、
                    resumeAvailabilityChanged → UiStatePolicyManager::refreshResumeAvailability() で「対局再開」を使えるようにする
```

中断は結果のダイアログを出さず、自動保存もしない。ライブ対局のセッションは中断でも `MatchRecordSession::finishRecord(false)` が確定する。再開（`LocalGameUiController::resumeInterruptedGame()`）は中断の行を除いて（`LiveGameSession::discard()`・`KifuBranchTree::removeLeaf()`）から、`MatchCoordinator::resumeInterruptedGame()` で保存した手順と時計で続ける（[対局開始フロー](game-start-flow.md) の「中断と再開」）。

### 8.3 最大手数到達（持将棋）: handleMaxMoves()

**ファイル:** `src/game/matchcoordinator.cpp`

`completeMove()` が一手を確定するたびに、最大手数（`MatchSessionState::maxMoves()`、0 なら無制限）を対局の手順の手数（`currentPly()`）と比べ、達していれば呼ぶ。対局モードによらず同じ判定である。

```
MatchCoordinator::handleMaxMoves()
    ├─ 終局済みチェック
    └─ endGame({MaxMoves, Turn::Black}, Notice::Announce)
           ├─ エンジンへ "gameover draw" + quit
           ├─ 手番の側で "▲持将棋" / "△持将棋"（MatchEnding::terminalOf() が最大手数を持将棋と書く）
           └─ 「最大手数に達しました。持将棋です。」
```

引き分けなので、`loser` の値は結果メッセージにも終局行の印にも使わない。原因を入玉宣言の持将棋（`Jishogi`）と分けて `MaxMoves` にしている（通信対局の最大手数 `#MAX_MOVES` と同じ原因）。

### 8.4 千日手: checkAndHandleSennichite()

**ファイル:** `src/game/matchcoordinator.cpp`、`src/game/sennichitedetector.cpp`

`completeMove()` が一手を棋譜に追記してから呼ぶ。判定の詳細は [千日手検出機能](sennichite-detection.md) を参照。

```
MatchCoordinator::checkAndHandleSennichite()
    ├─ 終局済み、または対局の手順が3手未満（局面が4つ未満）なら false
    └─ SennichiteDetector::check(m_driver.record().sfens())
           ├─ None                   → false（対局を続ける）
           ├─ Draw                   → endGame({Sennichite, Turn::Black}, Announce)、引き分け
           ├─ ContinuousCheckByBlack → endGame({OuteSennichite, Turn::Black}, Announce)
           └─ ContinuousCheckByWhite → endGame({OuteSennichite, Turn::White}, Announce)
       成立したら true
```

| 原因 | GameEndInfo | エンジンへの通知 | 終局行 |
|---|---|---|---|
| 千日手 | `{Sennichite, Turn::Black}` | `"gameover draw"` + quit | 手番の側で `"▲千日手"` |
| 連続王手の千日手 | `{OuteSennichite, 王手を続けた側}` | 王手を続けた側に `"gameover lose"`、相手に `"gameover win"`、どちらも quit | 手番の側で `"▲反則負け"`／`"▲反則勝ち"` |

### 8.5 入玉宣言: handleNyugyokuDeclaration()

**ファイル:** `src/game/matchcoordinator.cpp`

```cpp
void handleNyugyokuDeclaration(Turn declarer, bool success, bool isDraw);
```

宣言の入口は2つある。

```
人間の宣言: メニュー「入玉宣言」
    ↓
MatchRecordSession::declareNyugyoku()             （src/app/matchrecordsession.cpp）
    ↓
NyugyokuDeclarationHandler::handleDeclaration(GameChannels::active())   （src/ui/controllers/nyugyokudeclarationhandler.cpp）
    ├─ 対局中でなければ（窓口が nullptr）警告、手番の人間でなければ（GameChannel::isHumanToMove()）案内して終わる
    ├─ 宣言を受け付ける対局か（GameChannel::acceptsDeclaration()。ローカル対局は対局の条件の持将棋ルール MatchStartOptions::jishogiRule が 24点法・27点法のときだけ。通信対局は常に）
    ├─ 確認ダイアログ（宣言する側の呼び名は KifuDocument::usesHandicapNames() で下手・上手にもなる）
    ├─ GameChannel::declareNyugyoku()
    │     ├─ ローカル対局: LocalGameChannel → MatchCoordinator::declareNyugyoku(手番の側)
    │     │      ├─ NyugyokuJudgement::judgeDeclaration() で盤面から宣言条件と点数を対局の持将棋ルールで判定
    │     │      ├─ handleNyugyokuDeclaration(declarer, success, isDraw) で終局
    │     │      └─ 判定結果を返す
    │     └─ CSA通信対局: CsaGameChannel → CsaGameCoordinator::declareWin()（成否はサーバーが判定。nullopt を返す）
    └─ 判定結果が返れば結果ダイアログを表示

エンジンの宣言: "bestmove win"
    ↓
UsiMatchHandler::declaredWin(side) → Usi::declaredWin → MatchEngineSeat::declaredWin(side)
    ↓
MatchCoordinator::handleEngineWin(side)
    ├─ MatchCoordinator::declareNyugyoku(side)（人間の宣言と同じ。持将棋ルールが「なし」なら27点法で判定して説明に書く）
    ├─ handleNyugyokuDeclaration(side, success, isDraw)
    └─ 判定結果を gameOverMessage で知らせる
```

入玉宣言には3つの結果がある:

| 結果 | Cause | 敗者 | エンジンへの通知 |
|---|---|---|---|
| 引き分け（持将棋） | `Jishogi` | 宣言者（引き分け） | すべてに `"gameover draw"` |
| 宣言成功（勝ち） | `NyugyokuWin` | 宣言者の相手 | 宣言者の相手に `"gameover lose"` |
| 宣言失敗（反則負け） | `IllegalMove` | 宣言者 | 宣言者に `"gameover lose"` |

`handleNyugyokuDeclaration()` は、判定結果から上の表の GameEndInfo を決めて、`endGame(info, Notice::Declaration)` を呼ぶ。エンジンへの通知は GameEndInfo から `MatchEnding::engineResult()` が決める（5.3）。`endGame()` が時計の停止・gameover の通知・終局行の記録・棋譜の確定と自動保存（`MatchRecordSession::finishRecord()`）・待機への切り替え・`gameEnded` を行い、`gameEndProcessed` を出す。結果ダイアログは呼び出し側が出すので、`resultMessage()` の知らせは出さない。

### 8.6 エンジンの反則手: handleEngineIllegalMove()

エンジンの指し手が `GameBoard::applyMove()` で不合法と判定されると、`MatchCoordinator::applyEngineMove()` は盤に指さずに `handleEngineIllegalMove(エンジンの手番)` を呼ぶ（2.2）。

```
MatchCoordinator::handleEngineIllegalMove(Turn side)
    ├─ 終局済みチェック
    └─ endGame({IllegalMove, side}, Notice::Announce)
           ├─ 投了と同じく勝ち負けを知らせる
           ├─ "▲反則負け" / "△反則負け"
           └─ 「%1の反則負け。%2の勝ちです。」
```

### 8.7 エンジンのエラー（中断として扱う）

エンジンの異常終了・起動の失敗・bestmove の応答待ちの期限切れは、対局を中断として終える。

```
Usi::errorOccurred(message)
    （UsiMatchHandler::timedOut を受けた Usi::onMatchTimeout() の "Timeout waiting for bestmove." もここに出る。
      時計の時間切れで終局していれば timedOut は出さない）
    ↓  （MatchEngineSeat::start() が接続。ほかの持ち主が枠を取ったとき（engineRevoked）も同じ知らせを出す）
MatchEngineSeat::errorOccurred
    ↓  （MatchCoordinator が Strategy を作ったときに接続。起動の失敗は開始の処理から戻った後に届くので、そのまま中断してよい）
MatchCoordinator::handleEngineError(msg)
    ├─ 終局済み・Strategy が無いなら何もしない
    ├─ 両方の席のエンジンの今の処理を取り消す（MatchEngineSeat::cancelThinking() → Usi::cancelCurrentOperation()）
    └─ エンジンを使う対局なら
           handleBreakOff()（8.2）
           emit gameOverMessage("対局中断", "エンジンエラー: <msg>")
```

検討・詰み探索のエンジンのエラーは、使う側（`AnalysisSession`）が直接受け取る。

---

## 9. 終局原因一覧

| 原因 | Cause列挙値 | 発動契機 | 棋譜表記 |
|---|---|---|---|
| 投了 | `Resignation` | ユーザーの投了操作 / エンジンの `bestmove resign` | `"▲投了"` |
| 時間切れ | `Timeout` | 時計の残り時間が0 | `"▲時間切れ"` |
| 中断 | `BreakOff` | ユーザーの中断操作 / エンジンのエラー | `"▲中断"` |
| 持将棋 | `Jishogi` | 入玉宣言の引き分け | `"▲持将棋"` |
| 最大手数 | `MaxMoves` | 最大手数到達 | `"▲持将棋"` |
| 入玉宣言勝ち | `NyugyokuWin` | 入玉宣言の成功（人間の宣言 / エンジンの `bestmove win`） | `"▲入玉勝ち"` |
| 反則負け | `IllegalMove` | 入玉宣言の失敗 / エンジンの反則手 | `"▲反則負け"` |
| 千日手 | `Sennichite` | 同一局面の4回目の出現 | `"▲千日手"` |
| 連続王手の千日手 | `OuteSennichite` | 同一局面の4回目の出現で、一方の手がすべて王手 | `"▲反則負け"` / `"▲反則勝ち"` |

`Cause` は `MatchCoordinator::Cause`（`src/game/matchending.h` の `MatchCause`）。ほかに P2P対局だけで使う `Checkmate`（詰み）・`AgreedDraw`（合意の引き分け）がある。棋譜表記の印の側は 6.3 を参照。

---

## 10. シグナルチェーンまとめ

### 投了時の完全なシグナルフロー

```
ユーザー: メニュー「投了」クリック
    ↓
actionResign::triggered
    ↓
MatchRecordSession::resign()
    ↓ GameChannels::active()（ローカル対局なら LocalGameChannel）->resign()
MatchCoordinator::handleResign()
    └─ endGame({Resignation, 手番の側}, Notice::Announce)
        ├─ MatchSessionState::finish(info)
        ├─ LiveMatchDriver::finishMatch(ending)
        │   ├─ 時計を終局状態にして止める
        │   ├─ beforeAppendEnding: MatchEngineSeat::finishMatch(info, side)
        │   │                                              // HvE: E1 に "gameover win/lose" + quit
        │   ├─ MatchEnding::endingOf() で終局行を作り、投了した側の考慮時間を確定
        │   ├─ MatchRecordSink::appendRecord("▲投了")      ──→ (A)
        │   ├─ MatchRecordSink::finishRecord(true)        ──→ (C)
        │   └─ 動作状態のリースを手放す（Idle に）        ──→ (B)
        ├─ emit gameEnded(info)                            … LocalGameUiController::onGameEnded()（中断でなければ何もしない）
        ├─ emit gameOverMessage("対局終了", "先手の投了。後手の勝ちです。")
        │                                    ──→ LocalGameUiController::showGameOverMessage()
        └─ emit gameEndProcessed(info)                     ──→ (D)

(A) MatchRecordSession::appendRecord(entry)
    └─ LiveGameSession::appendRecord() → 分岐ツリーに終局ノード、表示中の手を終局ノードへ
        └─ KifuNavigationState::changed
            ├─ KifuDisplayPresenter::refresh()          // 棋譜欄に「▲投了」の行を出してカーソルを合わせる
            └─ BoardSyncPresenter::syncToCurrentNode()  // 盤のハイライトを消す

(B) AppActivityState::changed
    └─ UiStatePolicyManager::refreshActivity()  // メニュー・ボタン・盤のクリックを待機の状態に

(C) MatchRecordSession::finishRecord(true)
    ├─ LiveGameSession::commit()
    ├─ KifuDocument::recordMatchEnd()  // 終局時刻を記録し、対局情報に反映
    └─ KifuFileController::autoSaveKifu(dir, extension)  // 自動保存の指定が有効なとき

(D) LocalGameUiController::onGameEndProcessed(info)
    └─ エンジン同士の連続対局なら次局を予約（投了のメニューはエンジン同士では使えない）

対局終了 → 待機（棋譜閲覧）に戻る
```

---

## 11. 関連ファイル一覧

| コンポーネント | ヘッダ | 実装 |
|---|---|---|
| 盤面操作コントローラ | `src/board/boardinteractioncontroller.h` | `src/board/boardinteractioncontroller.cpp` |
| 盤で指した手の振り分け | `src/ui/controllers/boardmovecontroller.h` | `src/ui/controllers/boardmovecontroller.cpp` |
| 部品の生成と配線（司令塔のシグナルの接続） | `src/app/mainwindowcomposer.h` | `src/app/mainwindowcomposer_create.cpp`, `src/app/mainwindowcomposer_wire.cpp` |
| 盤で指した手の行き先（インターフェース） | `src/board/boardinputroute.h` | - |
| 盤を人間が操作できるかの判定 | `src/ui/policy/operationpolicy.h` | `src/ui/policy/operationpolicy.cpp` |
| 動作状態からできる操作（盤の手の行き先・投了できるかなど） | `src/ui/policy/appcapabilities.h` | - |
| 盤（局面と手番） | `src/core/shogiboard.h` | `src/core/shogiboard.cpp` |
| ゲームコントローラ | `src/game/gameboard.h` | `src/game/gameboard.cpp` |
| 対局司令塔（一手の確定・終局・待った・中断と再開） | `src/game/matchcoordinator.h` | `src/game/matchcoordinator.cpp` |
| 対局の共通の土台（盤・手順・時計・棋譜の受け手・動作状態。ローカル・通信・P2P） | `src/game/livematchdriver.h` | `src/game/livematchdriver.cpp` |
| 対局の設定・終局の情報（MatchSessionState） | `src/game/matchcoordinator.h` | - |
| 棋譜の受け手のインターフェース | `src/game/matchrecordsink.h` | - |
| 対局相手の窓口（投了・中断・即指し・入玉宣言）とその組 | `src/game/gamechannel.h`、`src/game/gamechannels.h`、`src/network/csagamechannel.h` | `src/game/gamechannel.cpp`、`src/game/gamechannels.cpp`、`src/network/csagamechannel.cpp` |
| 終局した棋譜の自動保存の指定 | `src/game/matchautosave.h` | - |
| 終局の型・終局行とエンジンへの gameover の対応 | `src/game/matchending.h` | `src/game/matchending.cpp` |
| 対局者 | `src/core/matchplayers.h` | - |
| Strategy の基底・司令塔への操作（MatchStrategyHost） | `src/game/gamemodestrategy.h` | - |
| 人間対エンジン | `src/game/humanvsenginestrategy.h` | `src/game/humanvsenginestrategy.cpp` |
| 人間同士 | `src/game/humanvshumanstrategy.h` | `src/game/humanvshumanstrategy.cpp` |
| エンジン同士 | `src/game/enginevsenginestrategy.h` | `src/game/enginevsenginestrategy.cpp` |
| 対局で指すエンジン1台（枠のリース・知らせ・終局の通知） | `src/game/matchengineseat.h` | `src/game/matchengineseat.cpp` |
| エンジンの枠 | `src/engine/engineslots.h` | `src/engine/engineslots.cpp` |
| 千日手の判定 | `src/game/sennichitedetector.h` | `src/game/sennichitedetector.cpp` |
| 入玉宣言の判定 | `src/game/nyugyokujudgement.h` | `src/game/nyugyokujudgement.cpp` |
| 中断した対局の状態 | `src/game/matchcoordinator.h` | - |
| 連続対局 | `src/game/consecutivegameseries.h` | `src/game/consecutivegameseries.cpp` |
| 棋譜の受け手（全対局で共通）と投了・中断・即指し・入玉宣言のメニュー | `src/app/matchrecordsession.h` | `src/app/matchrecordsession.cpp` |
| ローカル対局の開始・待った・再開・終局後の処理（結果の知らせ・連続対局） | `src/app/localgameuicontroller.h` | `src/app/localgameuicontroller.cpp` |
| ライブ対局のセッション | `src/kifu/livegamesession.h` | `src/kifu/livegamesession.cpp` |
| 表示中の手 | `src/kifu/kifunavigationstate.h` | `src/kifu/kifunavigationstate.cpp` |
| 対局の手順・棋譜の1行 | `src/kifu/model/recordline.h`、`src/kifu/model/recordentry.h` | - |
| 盤を表示中の手に合わせる・指し手のハイライト | `src/ui/presenters/boardsyncpresenter.h` | `src/ui/presenters/boardsyncpresenter.cpp` |
| 棋譜欄・分岐の表示 | `src/ui/presenters/kifudisplaypresenter.h` | `src/ui/presenters/kifudisplaypresenter.cpp` |
| 将棋時計 | `src/core/shogiclock.h` | `src/core/shogiclock.cpp` |
| 棋譜の文書（対局情報・対局者・持ち時間・上書き保存先） | `src/kifu/kifudocument.h` | `src/kifu/kifudocument.cpp` |
| 持ち時間を時計に入れる（対局の開始） | `src/game/livematchdriver.h` | `src/game/livematchdriver.cpp` |
| 時計の表示 | `src/ui/presenters/timedisplaypresenter.h` | `src/ui/presenters/timedisplaypresenter.cpp` |
| 対局者名・時計・手番の印の表示 | `src/views/boardchromewidget.h` | `src/views/boardchromewidget.cpp` |
| 対局者1人のカード（手番の札・名前・時計） | `src/views/playercard.h` | `src/views/playercard.cpp` |
| USIエンジン | `src/engine/usi.h` | `src/engine/usi.cpp` |
| 対局の思考依頼・bestmove の受け取り（UsiMatchMove） | `src/engine/usimatchhandler.h` | `src/engine/usimatchhandler.cpp` |
| エンジンの思考に使う時間の出どころ（対局時計・固定の値） | `src/engine/matchtimesource.h` | `src/engine/matchtimesource.cpp` |
| 通信対局のエンジンの手（サーバーの残り時間の出どころ） | `src/network/csaengineplayer.h` | `src/network/csaengineplayer.cpp` |
| エンジンの起動・初期化・探索の切り替え（効果の実行） | `src/engine/usienginesession.h` | `src/engine/usienginesession.cpp` |
| USIプロトコルの状態機械（bestmove の解釈・考慮時間の計測） | `src/engine/usiprotocolmachine.h` | `src/engine/usiprotocolmachine.cpp` |
| go の時間の計算 | `src/engine/usigotime.h` | `src/engine/usigotime.cpp` |
| メニューの配線 | `src/app/menuactionswiring.h` | `src/app/menuactionswiring.cpp` |
| 動作状態ごとのメニュー・盤のクリックの有効/無効 | `src/ui/policy/uistatepolicymanager.h` | `src/ui/policy/uistatepolicymanager.cpp` |
| 利用者の入玉宣言（確認・宣言・結果の表示） | `src/ui/controllers/nyugyokudeclarationhandler.h` | `src/ui/controllers/nyugyokudeclarationhandler.cpp` |
