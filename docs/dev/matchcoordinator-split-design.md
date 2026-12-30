# MatchCoordinator 設計書（ISSUE-010）

> **2026-10-15 追記（統合）:** この文書は以前、司令塔を子ハンドラ（`GameEndHandler`・`GameStartOrchestrator`・`MatchTimekeeper`・`MatchUndoHandler`・`MatchTurnHandler`・`EngineGameOverNotifier`）とフック（`MatchCoordinatorHooks`・`StrategyContext`）に分ける設計を記していた。これらは `MatchCoordinator` 本体と `MatchSessionState`・`MatchStrategyHost` に統合し、上位層へのフックはシグナルと `MatchRecordSink` に置き換えた。司令塔を作って配線していた `MatchCoordinatorWiring` も削除した。分割当時の設計と変更履歴は git の履歴を参照。以下は現在の構成である。

## 1. 現状サマリ

`MatchCoordinator`（`src/game/matchcoordinator.cpp`）はローカル対局（人間・エンジン）の司令塔である。一手の確定（千日手・最大手数の判定）、終局の判定、待った、中断と再開を受け持つ。手番ごとに誰が指すかは対局者の組（`MatchPlayers`）別の Strategy が決める。CSA 通信対局（`CsaGameCoordinator`）と P2P対局（`P2pGameCoordinator`）はこのクラスを使わない。

対局の手順・盤と時計への反映・棋譜の受け手への書き込み・動作状態のリース・何度呼んでも1回だけの終局は、3つの司令塔（`MatchCoordinator`・`CsaGameCoordinator`・`P2pGameCoordinator`）が値メンバとして持つ共通の手順 `LiveMatchDriver`（`src/game/livematchdriver.cpp`）にある。`MatchCoordinator` はそれを `m_driver` に持ち、ローカル対局の規則（Strategy・千日手・最大手数・入玉宣言・中断と再開）だけを足す。終局の原因から終局の行とエンジンへの gameover を決めるのは `MatchEnding`（`src/game/matchending.h`。3つの司令塔で共通）。

| ファイル | 行数 | 内容 |
|---------|------|------|
| `src/game/matchcoordinator.h` | 254 | 司令塔のクラス・`Deps`・シグナルと、司令塔だけが使う型（対局の条件と終局の持ち主 `MatchSessionState`、中断した対局の状態 `InterruptedGameState`） |
| `src/game/matchcoordinator.cpp` | 492 | 開始・着手・終局・待った・中断と再開 |
| `src/game/livematchdriver.h` / `.cpp` | 168 / 228 | 3つの司令塔で共通の対局の手順 `LiveMatchDriver`（開始 `beginMatch()`・一手の確定 `commitLocalMove()`・`commitMirrorMove()`・駒音 `notifyPiecePlaced()`・待った `undoPlies()`・終局 `finishMatch()`） |
| `src/game/matchending.h` | 53 | 終局の原因 `MatchCause`・`MatchGameEndInfo` と、原因から終局の行・エンジンへの gameover への対応 `MatchEnding` |
| `src/game/gamemodestrategy.h` | 74 | `MatchStrategyHost`（Strategy が司令塔に頼む操作）と `GameModeStrategy` |
| `src/game/matchrecordsink.h` | 51 | 棋譜の受け手のインターフェースと、新しい棋譜の値 `MatchRecordStart` |
| `src/game/startoptions.h` | 80 | `MatchStartOptions`・`GameStartPreparation`・`MatchTimeSettings` |

行数は目安。

---

## 2. 依存と生成

```cpp
struct Deps {
    GameBoard* gameBoard = nullptr;             ///< 対局の盤（必須、非所有）
    ShogiClock* clock = nullptr;                ///< 対局の時計（必須、非所有）
    AppActivityState* activity = nullptr;       ///< アプリの動作状態（必須、非所有）
    EngineSlots* engines = nullptr;  ///< エンジンの枠 E1・E2（必須、非所有。検討と共有する）
    /// 棋譜の文書（終局の知らせ・入玉宣言で対局者を下手・上手と呼ぶかを対局情報から決める。非所有）
    const KifuDocument* document = nullptr;
};
```

- 司令塔は `MatchModule` コンストラクタ（`src/app/modules/matchmodule.cpp`）が起動時に一度だけ作り、作り直さない。時計 `ShogiClock`（`BoardModule` 所有）とエンジンの枠 `EngineSlots`（`MainWindowComposer` 所有）も起動時に作り、エンジンの枠は検討・詰み探索（`AnalysisSession`）と共有する。同じコンストラクタが、司令塔を包む対局相手の窓口 `LocalGameChannel` を作って、通信対局・P2P対局の窓口と一緒に `GameChannels` に入れる。
- 盤・時計・動作状態は、コンストラクタで値メンバの `LiveMatchDriver` に渡す。コンストラクタは時計の `ShogiClock::playerTimeOut` を自分の `handlePlayerTimeOut()` につなぐ。エンジンの投了・入玉宣言勝ち・エラー（`MatchEngineSeat::resigned`・`declaredWin`・`errorOccurred`。起動の失敗は開始の処理から戻った後に届くので、エラーも直接つなぐ）は、Strategy を作ったときに `engineSeat(side)` ごとにつなぐ。対局のエンジンが持ち時間を読む `ClockTimeSource` も司令塔が持つ（`MatchStrategyHost::timeSource()`）。時計の `timeUpdated` は受けない（表示は `TimeDisplayPresenter` が時計から直接受ける）。
- 棋譜の受け手は `MatchModule::setupUi()` が `GameChannels::setRecordSinkAll(MatchRecordSession)` で、3つの窓口の司令塔に同じものを渡す（ローカル対局は `LocalGameChannel` が `MatchCoordinator::setRecordSink()` を呼び、`LiveMatchDriver` に置く）。司令塔のシグナルの受け先は `MatchModule::wireInternal()` と `MainWindowComposer::wireCrossModule()` がつなぐ（6章）。
- 司令塔は Hooks（コールバックの構造体）を持たない。手番のコピーも持たず、手番は盤の手番（`sideToMove()` が読む `ShogiBoard::currentPlayer()`）だけを使う。

---

## 3. 責務

| 区分 | メソッド |
|------|---------|
| 開始・再開 | `start()`（盤・手順・対局者・時計の決まり・Strategy を準備。時計はまだ動かさない。盤・時計・動作状態は `LiveMatchDriver::beginMatch()`）、`beginPlay()`（時計を動かし、初手がエンジンなら思考を始める）、`resumeInterruptedGame()`、`discardInterruptedGame()`、`attachInterruptedRecord(nodeId)`（棋譜に書いた中断の行を中断した対局に結びつける）、private の `createStrategy()`・`captureInterruptedGame()` |
| 着手 | `canAcceptMove()`、`playHumanMove(move)`（人間の手番の手を合法手か確かめて盤に指し、Strategy の `onHumanMove()` へ渡す）、`forceImmediateMove()`、private の `completeMove()`（一手の確定。`LiveMatchDriver::commitLocalMove()` で時計・手順・棋譜に反映し、駒音を知らせてから千日手・最大手数を判定する） |
| 待った | `undoTwoPlies()`（`LiveMatchDriver::undoPlies(2)` で盤・手順・時計・棋譜を戻し、エンジンの先読みを `MatchEngineSeat::forgetPonder()` で捨てさせる） |
| 終局 | `handleResign()`、`handleBreakOff()`、`handlePlayerTimeOut()`、`declareNyugyoku(declarer)`（入玉宣言を盤面から対局の持将棋ルール `options().jishogiRule` で判定して終局し、判定結果を返す。人間の宣言とエンジンの宣言で共通）、`handleNyugyokuDeclaration()`、`clearGameEnd()`、`abandon()`（「新規」で Strategy・共通の手順・終局状態を消す）。private の `handleEngineResign()`・`handleEngineWin()`・`handleEngineIllegalMove()`・`handleEngineError()`・`checkAndHandleSennichite()`・`handleMaxMoves()`、終局の `endGame()`・`resultMessage()` |
| 読み取り | `record()`・`currentPly()`（どちらも `LiveMatchDriver` の手順）、`options()`、`players()`、`isHumanSide()`、`hasHumanPlayer()`、`hasEnginePlayer()`、`sideToMove()`、`gameEnd()`、`isGameOver()`、`interruptedGame()`、`canResumeInterruptedGame()`、`usesHandicapNames()` |

時計は司令塔が公開しない。一手の確定では `LiveMatchDriver::commitLocalMove()` が時計の通知を止めて値を変えた後に `ShogiClock::notifyTimeUpdated()` を呼ぶ。

終局処理はどれも `endGame()` を通る。`MatchSessionState::finish()` で終局状態を確定した後、`LiveMatchDriver::finishMatch()` が、時計の停止 → エンジンへの通知（`beforeAppendEnding` で、Strategy の `engineSeat(side)` ごとに `MatchEngineSeat::finishMatch()`）→ 終局行の追記（`MatchEnding::endingOf()`）→ 棋譜の確定（`MatchRecordSink::finishRecord()`）→ 動作状態のリースを手放す、の順に進め、司令塔に戻って `gameEnded` → 知らせ（結果の `gameOverMessage`・`gameEndProcessed`）を出す。棋譜の確定と自動保存は受け手の `MatchRecordSession::finishRecord()` が行う（中断は保存しない。通信対局・P2P対局の司令塔も終局で同じ `LiveMatchDriver::finishMatch()` を通る）。知らせ方は `Notice` で選び、中断（`Interrupt`）は `gameInterrupted` だけを出し、入玉宣言（`Declaration`）は結果を呼び出し側のダイアログで知らせる。流れの詳細は [対局開始から投了までのフロー](game-play-to-resignation-flow.md) を参照。

---

## 4. 状態の持ち主

| 状態 | 持ち主 |
|------|-------|
| 対局の手順（開始局面と指した手の行。終局の行は含めない） | `LiveMatchDriver m_driver` の `record()`（`RecordLine`） |
| 動作状態のリース（対局中） | `LiveMatchDriver m_driver`（`beginMatch()` で取り、`finishMatch()`・`reset()` で手放す） |
| 開始の設定・対局者・最大手数・終局状態 | `MatchSessionState m_session` |
| 対局モードの Strategy | `std::unique_ptr<GameModeStrategy> m_strategy` |
| 中断した対局（再開用。棋譜に書いた中断の行 `terminalNodeId` を含む） | `std::unique_ptr<InterruptedGameState> m_interruptedGame` |
| 盤と手番 | `GameBoard`（Deps。`LiveMatchDriver` に渡す） |
| 時計 | `ShogiClock`（Deps。合成ルートが所有し、`LiveMatchDriver` に渡す。ローカル対局は `ClockMode::Authoritative`） |
| エンジン | `EngineSlots`（Deps。合成ルートが所有） |

`MatchSessionState` は対局上の操作だけを公開し、フィールドへの可変ポインタを渡さない。

| 操作 | 内容 |
|------|------|
| `begin(options)` | 開始の設定を持ち（開始の手順は `LiveMatchDriver` が持つのでここには残さない）、終局状態を消す |
| `started()` | 一度でも対局を始めたか |
| `finish(info)` | 終局を記録する（終局済みなら `false`） |
| `end()`・`clearEnd()` | 終局の情報を読む・消す |

開始手順は `MatchStartOptions::recordLine` で受け取り、`currentPly` までを対局の手順にする。過去対局の検索、USI position 文字列の履歴、独立した現在手数カウンターは無い。エンジンに探索させる局面（`UsiPosition`）は `RecordLine::usiPosition()` で対局の手順から作り、待ったと中断再開も同じ手順を使う。次の手の「同」表記の基準も手順から導く（`lastMoveDestination()` = `LiveMatchDriver::lastMoveDestination()`）。

エンジンの先読みの局面は司令塔では持たず、エンジンの `UsiMatchHandler` だけが持つ。待った（`undoTwoPlies()`）では両方のエンジンの席に `MatchEngineSeat::forgetPonder()` を呼んで捨てさせる。

---

## 5. Strategy と MatchStrategyHost

対局モードごとの Strategy（`GameModeStrategy`）は `createStrategy()` が `MatchStartOptions::players`（`MatchPlayers`）から作る。

| 対局者 | Strategy |
|--------|----------|
| 先手・後手ともエンジン | `EngineVsEngineStrategy`（先手 E1、後手 E2） |
| 一方がエンジン | `HumanVsEngineStrategy`（エンジンは手番によらず E1） |
| どちらも人間 | `HumanVsHumanStrategy` |

Strategy は手番ごとに誰が指すかだけを決め、一手の確定とエンジンへの思考の依頼は `MatchStrategyHost`（`src/game/gamemodestrategy.h`）を通して司令塔に頼む。司令塔はこのインターフェースを private に継承して実装し、`strategyHost()` で渡す（テストからも一手を確定するときに使う）。対局で指すエンジン1台は `MatchEngineSeat`（`src/game/matchengineseat.cpp`）で、Strategy が持ち、`engineSeat(side)` で司令塔に見せる。

| `MatchStrategyHost` | 内容 |
|------|------|
| `engines()`・`timeSource()` | エンジンの枠（`MatchEngineSeat` はここから借りる）と、エンジンが持ち時間を読む出どころ（対局時計の `ClockTimeSource`） |
| `isGameOver()`・`sideToMove()` | 終局状態・盤の手番を読む |
| `requestEngineMove(side)` | 手番のエンジンに、対局の手順から作った局面（`RecordLine::usiPosition()`）で思考させる（定跡を使う対局者なら定跡手を選んで `requestBookMove`。先読みの当たり・外れはエンジンの側が判断する） |
| `setWaitingForEngines(waiting)` | エンジンの初期化を待つ間は時計を止める |
| `applyEngineMove(move)` | エンジンの手（`UsiMatchMove`）を合法手か確かめて指し、一手を確定する（反則手・局面に指せない手は反則負け） |
| `completeHumanMove(played)` | 盤で指した人間の手で一手を確定する |

人間の考慮時間は、人間対エンジン・人間同士とも対局時計が測るので、Strategy は時計やタイマーを持たない（以前の `recordConsiderationTime()`・`armTurnTimerIfNeeded()`・`disarmTurnTimer()` は無い）。

---

## 6. 上位層への知らせ（シグナルと MatchRecordSink）

評価値・待った・終局・再開できるかの変化はシグナルで知らせる（時計の表示は `TimeDisplayPresenter` が `ShogiClock::timeUpdated` を直接受ける）。盤・手番の表示は、棋譜の受け手に行を書くと表示中の手が最新の手になり、各部品が自分で合わせる。駒音は盤の `GameBoard::piecePlaced`（`LiveMatchDriver::notifyPiecePlaced()` が1手に1回出す）を `PieceSoundPlayer` が受ける。受け先は `MatchModule::wireInternal()` と `MainWindowComposer::wireCrossModule()` がつなぐ。

| シグナル | 受け先 |
|---------|-------|
| `movesUndone(ply)` | `EvaluationGraphPresenter::trimToPly()` |
| `engineMovePlayed(side, ply, score)` | `EvaluationGraphPresenter::plotEngineScore()` |
| `gameEnded(info)` | `LocalGameUiController::onGameEnded()` |
| `gameOverMessage(title, message)` | `LocalGameUiController::showGameOverMessage()`（エンジンの異常による中断と、エンジンの入玉宣言の判定の説明。連続対局の途中の局は待たない） |
| `gameEndProcessed(info)` | `LocalGameUiController::onGameEndProcessed()`（棋譜欄の上の結果の帯と、連続対局の次局） |
| `gameInterrupted()` | `LocalGameUiController::onGameInterrupted()` |
| `resumeAvailabilityChanged()` | `UiStatePolicyManager::refreshResumeAvailability()` |

棋譜の行は `MatchRecordSink`（`src/game/matchrecordsink.h`）に書き込む。

| `MatchRecordSink` | 内容 |
|------|------|
| `beginRecord(start)` | 司令塔が始める対局の新しい棋譜を作る（`MatchRecordStart`：開始局面・対局者・持ち時間・自動保存・対局情報に足す項目。通信対局・P2P対局が使う。ローカル対局の棋譜は `LocalGameUiController::startGame()` が `SessionResetCoordinator::prepareGameStart()` と `MatchRecordSession::beginMatchRecord()` で作る） |
| `canAppendRecord()` | 行を追記できるか（対局のセッションが終わっていれば `false`。司令塔はその手を指さない） |
| `appendRecord(entry)` | 確定した手・終局の行を追記する |
| `canUndoRecords(count)`・`undoRecords(count)` | 待ったで末尾の行を取り消す |
| `finishRecord(autoSave)` | 終局の行の後で棋譜を確定し、終了日時を記録して、`autoSave` なら自動保存する |

実装は `MatchRecordSession`（`src/ui/controllers/matchrecordsession.cpp`）で、ライブ対局のセッション（`LiveGameSession`）を通して分岐ツリーに書く。通信対局の司令塔（`CsaGameCoordinator`）と P2P対局の司令塔（`P2pGameCoordinator`）も同じ受け手を受け取り、`LiveMatchDriver::beginMatch()` が `beginRecord()` と再開局面の手の `appendRecord()` を、着手（`commitMirrorMove()`）と終局（`finishMatch()`）が `appendRecord()`・`finishRecord()` を呼ぶ。

シグナル以外に司令塔を直接呼ぶ部品は、`LocalGameUiController`（開始と中断・再開・待った。`start()`・`beginPlay()`・`resumeInterruptedGame()`・`attachInterruptedRecord()`・`discardInterruptedGame()`・`undoTwoPlies()`）と、`LocalGameChannel`（`src/game/gamechannel.cpp`。対局相手の窓口 `GameChannel` のローカル対局の実装で、`GameChannels` が持つ。人間の着手 `playHumanMove()`・投了・中断・すぐ指させる・人間の入玉宣言 `declareNyugyoku()`・「新規」の `abandon()`、人間が参加しているか・人間の手番か・再開できるかの読み取り）だけである。盤の手（`BoardMoveController`）・操作の可否（`OperationPolicy`・`UiStatePolicyManager`）・投了などのメニュー（`MatchRecordSession`）は、今の窓口（`GameChannels::active()`）を通して頼み、司令塔を知らない。時間切れは司令塔が `ShogiClock::playerTimeOut` を直接受ける。

---

## 7. 以前の分割との対応

| 以前 | 現在 |
|------|------|
| `GameEndHandler` | 司令塔の終局処理（`endGame()`・`resultMessage()` など）と、共通の手順 `LiveMatchDriver::finishMatch()`（終局の行は `MatchEnding::endingOf()`） |
| `GameStartOrchestrator` | `MatchCoordinator::start()`・`createStrategy()`。開始オプションの組み立ては `GameStartOptionsBuilder`、開始の順序は `LocalGameUiController::startGame()` |
| `MatchTimekeeper` | 時間の決まりと残り時間は `ShogiClock`、表示は `TimeDisplayPresenter`（`ShogiClock::timeUpdated` を直接受ける）、エンジンが読む時間は `ClockTimeSource`（`MatchTimeSource`）、`go` の時間は `UsiGoTimeCalculator` |
| `MatchUndoHandler` | `MatchCoordinator::undoTwoPlies()`・`LiveMatchDriver::undoPlies()` と `MatchRecordSink::undoRecords()`、表示は `movesUndone` |
| `MatchTurnHandler` | `MatchCoordinator::createStrategy()`・`playHumanMove()`・`beginPlay()`・`handleEngineError()` |
| `EngineGameOverNotifier` | `MatchEngineSeat::finishMatch()`（`endGame()` が手番ごとに呼ぶ） |
| `StrategyContext`（`MatchStrategyContext`） | `MatchStrategyHost` |
| `MatchCoordinatorHooks`（UI・Time・Engine・Game）・`UndoHooks` | 6章のシグナルと `MatchRecordSink` |
| `MatchCoordinatorWiring` | `MatchModule`（コンストラクタ・`setupUi()`・`wireInternal()`）と `MainWindowComposer::wireCrossModule()` |
| `AnalysisSessionHandler` | `AnalysisSession`（`src/analysis/analysissession.cpp`。合成ルートが作り、司令塔とはエンジンの枠だけを共有する） |
| `PlayMode` | 誰が指すかは `MatchPlayers`、何をしているかは `AppActivityState::Activity` |
| `GameSession`（2026-10 時点の棋譜の受け手と対局の開始） | 棋譜の受け手と全対局共通の窓口の操作は `MatchRecordSession`、ローカル対局の開始・終局の知らせ・連続対局・中断と再開は `LocalGameUiController` |

---

## 8. 関連文書

- [対局ダイアログから対局開始までのフロー](game-start-flow.md): 開始の順序、中断と再開、連続対局、回帰テスト
- [対局開始から投了までのフロー](game-play-to-resignation-flow.md): 一手の確定、時計、終局処理
- [composition-root.md](composition-root.md): 合成ルートでの生成と配線
- [時間設定の仕様](game-time-control-spec.md): 時間の決まりの持ち方と `go` の時間
