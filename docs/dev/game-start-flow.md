# 対局ダイアログから対局開始までのフロー

対局の開始処理は、開始の計画を値として作って検証してから、棋譜・対局者の表示・対局（時計を含む）の順に適用する。部品の生成と配線は [MainWindowComposer](composition-root.md) と 6 モジュールが起動時に行う。メニュー項目は `MatchModule::wireMenuActions()`（`src/app/modules/matchmodule.cpp`）が、ローカル対局の開始・待った・再開を `LocalGameUiController`（`src/ui/controllers/localgameuicontroller.cpp`）のスロットへ、投了・中断・即指し・入玉宣言を全対局で共通の `MatchRecordSession`（`src/ui/controllers/matchrecordsession.cpp`）のスロットへつなぎ、司令塔の終局・中断と連続対局のシグナルは `MatchModule::wireInternal()` と `MainWindowComposer::wireCrossModule()`（`src/app/mainwindowcomposer.cpp`）がつなぐ。開始後の指し手と終局の流れは [対局開始から投了までのフロー](game-play-to-resignation-flow.md) を参照。

## 開始要求

メニュー「対局」→「対局」は `LocalGameUiController::startGameFromDialog()` を呼ぶ。棋譜または直前の対局の開始局面が平手でない（局面編集した・棋譜の局面図から始めた）なら、ダイアログで「現在の局面」を選ばせる（`StartGameDialog::forceCurrentPositionSelection()`）。現在の局面以外から始めるときは、未保存の棋譜を捨ててよいかを `KifuFileController::confirmDiscardUnsaved()` で確かめる。ダイアログの値と表示中の手を `GameStartRequest` にまとめ、`GameStartOptionsBuilder::plan()`（`src/game/gamestartoptionsbuilder.cpp`）で開始の計画 `GameStartPlan` を作る。計画を作る間は棋譜も対局の状態も書き換えない。開始できなければ、理由を `NotificationPresenter::warning` で知らせる（題名は「対局開始」）。

`GameStartRequest` は次を渡す。

| 値 | 用途 |
|---|---|
| `dialogData` | 対局者2人（`PlayerChoice`。人間かエンジンか・名前・エンジン・時間）、開始局面の手合割（`startingHandicap`。`nullptr` なら現在の局面）、最大手数、自動保存、連続対局など（`StartGameDialogData`、`src/game/startgamedialogdata.h`） |
| `recordLine` | 表示中の手順の開始局面・指し手・現在手数（`KifuNavigationState::currentRecordLine()` の `RecordLine`） |
| `startNodeId` | 分岐ツリーで表示中のノードのID |
| `bottomSide` | 盤の手前に表示している側（`ShogiView::flipMode()` から求める）。人間を手前に表示するときの判定に使う |

`recordLine` の手順は、同じ局面へ到達する別の手順と区別する。過去の対局をSFENで検索したり、SFEN末尾の手数から棋譜を切り詰めたりしない。棋譜を持たない単独局面は、開始局面だけで指し手0件の手順になる。

`GameStartPlan` は次を持つ。

| 値 | 内容 |
|---|---|
| `options` | `MatchStartOptions`（対局者 `MatchPlayers`・手順 `recordLine`（`currentPly` の局面から始める）・時間の決まり `time`（`MatchTimeSettings`）・エンジンのパス・最大手数・自動保存） |
| `preparation` | 開始前に棋譜をどう整えるか（`GameStartPreparation`） |
| `flipBoard` | 「人を手前に表示する」で盤を反転するか |
| `consecutiveGames`, `switchTurnEachGame` | 連続対局の局数と、1局ごとに手番を入れ替えるか |

## 検証と適用の順序

1. `GameStartOptionsBuilder::plan()` が現在局面またはプリセットから開始する手順を決定する。現在局面では `recordLine.currentPly` までを取り（`RecordLine::upTo()`）、後続の手を除く。プリセットでは、ダイアログで選んだ手合割（`StartGameDialogData::startingHandicap`。`Handicaps::kAll` の1つ）の局面だけの手順にする。現在局面から始めるかは `startsFromCurrentPosition()`（`startingHandicap` が `nullptr`）で決まる。
2. 開始局面を検証する（`GameStartOptionsBuilder::validatePosition()`：先手・後手の玉が盤上に1枚ずつで、`PositionValidator` の検査（駒の数・駒台の玉・手番でない側への王手）を通る）。不正なら計画を作らず、棋譜・時計・エンジンに触れずに理由を返す。
3. 同じ `plan()` が `buildStartOptions()` で `MatchStartOptions`（時間の決まりは `buildTimeSettings()`）を作り、`options.recordLine` に決定した手順を入れる。開始局面は手順だけが持つ（`recordLine.lastSfen()`）。`preparation.mode` は `GameStartPreparation::Mode::NewGame` か `CurrentPosition` のいずれかで、表示用のSFENから推測しない。`flipBoard` は `needsHumanAtBottomFlip()` が決める。
4. 計画ができたら `LocalGameUiController::startGame()` が次の順に1つの関数で適用する。まず `MatchRecordSession::beginRecordFrom(preparation, start)` を呼ぶ。通信対局・P2P対局の `MatchRecordSession::beginRecord()`（`MatchRecordSink`。司令塔の共通の土台 `LiveMatchDriver::beginMatch()` が呼ぶ）も、新しい棋譜の `preparation` を作って同じ関数を通るので、対局の棋譜を始める手順はここだけにある。はじめに `SessionResetCoordinator::prepareGameStart()`（`src/ui/controllers/sessionresetcoordinator.cpp`）で棋譜を開始局面に整え、ライブ対局のセッションを始める（`LiveGameSession::startFromNode()`。表示中の手が開始局面になる）。新規ならツリーを開始局面で作り直し、現在局面なら指定ノードまでの手順を残す。終局ノードが選択されていれば親を起点とし、末尾の中断ノードは取り除く。指定ノードが無ければ、同じ局面を探し直さずに何も始めない。新規なら、入力中の対局情報を確定してから（`PendingDocumentEditors::commitAll()`）文書を置き換え（`KifuDocument::startNew()`。利用者が入力した対局情報は残す）、ツリーから作られない表示（思考情報・検討・解析結果と評価値グラフ）は、文書の置き換え（`KifuDocument::replaced`）を受けた `EngineDisplayPresenter::clearAll()`・`EvaluationGraphPresenter::clear()` が消す。現在局面からなら、`EngineDisplayPresenter::clearAll()` を直接呼び、評価値グラフはその手数までに切る（`EvaluationGraphPresenter::trimToPly()`）。
5. 続けて `beginRecordFrom()` が、棋譜の文書に対局を記録する（`KifuDocument::beginMatch()`。新しい棋譜なら先に入力中の対局情報を確定する。通信対局・P2P対局では、相手が知らせた対局者名と持ち時間）。文書は対局者を記録し、対局情報を対局日・開始日時（今）・対局者・手合割・持ち時間で作り直す（持ち時間と日時は対局情報のほかには持たない）（棋戦・場所・備考など利用者が入力した項目は残す）。作り直した対局情報は `headerReset` で対局情報欄と盤の対局者名に届く。読み込んだ棋譜の途中から続ける対局（`continuesRecord`。ライブ対局が棋譜の途中のノードから始まる）では、棋譜の対局情報を残して対局者名だけを書き換え、対局者と日時を分岐の最初の手のメモにする（`MatchRecordSession::noteContinuedMatch()`）。盤の対局者名は、文書の知らせ（`playersChanged`・`headerReset`）と動作状態の変化を受けた `PlayerInfoPresenter` が出す。思考タブの2つ目のエンジン欄と評価値グラフの系列名は、`KifuDocument::beginMatch()` が出す `playersChanged` を受けた `EngineDisplayPresenter` が合わせる（通信ログの見出しは枠に入ったエンジンの名前）。最後に、引数で受けた終局したときの自動保存の指定（`MatchStartOptions::autoSave`。`MatchAutoSave`。ローカル対局は拡張子 `kifu`）を覚えておく。司令塔が終局で（`LiveMatchDriver::finishMatch()` から）呼ぶ `MatchRecordSession::finishRecord()` が `MatchAutoSave::isActive()` なら `KifuFileController::autoSaveKifu(dir, extension)` で保存する（中断は保存しない）。
6. 盤の反転が要るなら `MainWindowAppearanceController::flipBoard()` を呼び、ダイアログからの開始なら連続対局の1局目として `ConsecutiveGameSeries::beginSeries()` に計画を渡す。
7. `MatchCoordinator::start()` に確定した `MatchStartOptions` を渡す。司令塔は前の中断した対局を捨て、手順を `recordLine.currentPly` までに切り、終局の状態を消して `MatchSessionState::begin()` で設定を持つ。続けて対局の共通の土台 `LiveMatchDriver::beginMatch()`（`src/game/livematchdriver.cpp`。時計の扱いは `ClockMode::Authoritative`）が、対局の手順（`MatchCoordinator::record()`）を作り、盤を開始局面にし（`GameBoard::newGame()`）、時計を一度だけ設定し（`options.time` の時間の決まり・時間切れの扱いと、盤の手番）、動作状態を対局中にする（`AppActivityState::begin()` で受け取ったリースを終局まで持つ。メニューとボタンは `UiStatePolicyManager` がこの変化を受けて切り替える。ローカル対局は棋譜の受け手の `beginRecord()` を呼ばない。棋譜は手順 4・5 で整えてある）。最後に対局者（`MatchPlayers`）から Strategy を作って開始する（`createStrategy()`。エンジンの生成と起動。初期化は非同期）。時計はまだ動かさない。
8. `TimeDisplayPresenter::showClock()` で時計の表示を合わせ（対局中は `TimeDisplayPresenter` が `ShogiClock::timeUpdated` を直接受ける）、中断した対局を捨てる（`LocalGameUiController::discardInterruptedGame()`）。終局の知らせで対局者を下手・上手と呼ぶかは、司令塔がそのつど棋譜の受け手 `MatchRecordSink::usesHandicapNames()`（`LiveMatchDriver::recordSink()` 経由、実体は `MatchRecordSession` → `KifuDocument::usesHandicapNames()`）から読む（`MatchCoordinator` は `KifuDocument` へ直接依存しない）。
9. `MatchCoordinator::beginPlay()` が時計を始動し、初手がエンジンの手番なら思考を始める（`GameModeStrategy::startInitialMoveIfNeeded()`）。初手のエンジンが初期化中なら、準備完了後に思考を始め、それまで時計を止めておく（`MatchStrategyHost::setWaitingForEngines()`）。初手が人間なら、相手エンジンの初期化を待たずに計時する。

## 対局中と再開

`MatchSessionState`（`src/game/matchcoordinator.h`）は対局設定（対局者・最大手数・自動保存）と終局の情報（`end()`）を所有する（エンジンの先読みの局面は `UsiMatchHandler` だけが持つ）。終局の情報の変更は `finish()`（終局済みなら false）と `clearEnd()` を通し、フィールドへのポインタを他の部品へ渡さない。終局の行を書いて棋譜を確定したかは `LiveMatchDriver` が持つ（`isRecordFinished()`。`finishMatch()` は2回目からは何もしない）。

Strategy は `MatchStrategyHost`（`src/game/gamemodestrategy.h`。司令塔が private に実装する）を通してエンジンの枠・持ち時間の出どころ（対局時計）・盤の手番・終局したかを読み、一手の確定とエンジンへの思考の依頼を司令塔に頼む。司令塔のメンバーには直接触れない。エンジンに探索させる局面（`UsiPosition`）は、その時点の対局の手順（`MatchCoordinator::record()`。正本は `LiveMatchDriver`）から `RecordLine::usiPosition()` で生成する（`LiveMatchDriver::usiPosition()`）。人間対エンジン、エンジン同士、待ったの後で同じ生成経路を使う。

### 中断と再開

中断（`MatchCoordinator::handleBreakOff()`）は、`captureInterruptedGame()` で開始の設定・対局の手順・時計のスナップショットを `InterruptedGameState` に保存してから終局を記録し、`gameInterrupted` を出す。`LocalGameUiController::onGameInterrupted()` は中断の行のノードを `MatchCoordinator::attachInterruptedRecord()` で `InterruptedGameState::terminalNodeId` に覚えさせ、「対局再開」を使えるようにする（司令塔の `resumeAvailabilityChanged` を受けた `UiStatePolicyManager::refreshResumeAvailability()` が `canResumeInterruptedGame()` に問い合わせる）。棋譜を変えたとき（`KifuBranchTree` の構造の変更の知らせ `nodeAppended`・`childrenReordered`・`subtreeRemoved`・`reset`）、別の対局を始めたとき、局面編集を始めたとき（`MainWindowActions::beginPositionEditing()`）、「新規」にしたときは、中断した対局を捨てる。

再開（`LocalGameUiController::resumeInterruptedGame()`）は、棋譜を `MatchRecordSession::resumeRecord()` で続きから書けるようにする。`LiveGameSession::resumeFromTerminal()` が、中断の行の親ノードへ表示中の手を戻し（`KifuNavigationState::resetToNode()`）、ライブ対局のセッションを破棄して中断の行を除いてから、そのノードでセッションを開始し直し、続けて終了日時を消す（`KifuDocument::clearMatchEnd()`）。中断の行がもう無ければ、棋譜を変えずに再開をやめる。そのあと、`MatchCoordinator::resumeInterruptedGame()` が `LiveMatchDriver::beginMatch()` で手順・盤・時計を復元して（盤は `newGame()` でなく局面を置くだけ、時計は `restoreClock`）Strategy を作り直し（「同」表記の基準は復元した手順の最後の手から導く）、続く `MatchCoordinator::beginPlay()` が時計の始動と初手の要求を行う。以前の `position` 文字列の履歴は保持しない。先読みの局面はエンジンの `UsiMatchHandler` だけが持ち、Strategy の `start()` がエンジンを作り直すので残らない。復元した確定手順から新しい探索を始める。時計は保存時の値（時間の決まりと時間切れの扱いを含む）を復元し、通常開始の設定適用は通さない。

### 連続対局

エンジン同士の連続対局の次局は、終局の後処理（`gameEndProcessed` → `LocalGameUiController::onGameEndProcessed()` → `ConsecutiveGameSeries::startNextGame()`）から少し遅らせて準備する。`ConsecutiveGameSeries`（`src/game/consecutivegameseries.cpp`）は1局目の計画を元に、開始手順を空にし（同じ開始局面の `GameStartPreparation::Mode::NewGame`）、盤の反転を外した計画を控えておく。手番を入れ替える設定ならエンジン名・エンジンのパス・持ち時間を入れ替え（`MatchStartOptions::swapSides()`）、`nextGameReady` で渡す。`LocalGameUiController::startNextGame()` は `startGame()` を連続対局の局数を数え直さずに呼ぶ。計画の `preparation` が `NewGame` なので、手順 4 の `SessionResetCoordinator::prepareGameStart()` が独立した棋譜として同じ開始局面で棋譜を作り直す。時間設定は通常の開始と同じく一度だけ適用する。

## 回帰テスト

- `tst_game_start_options`: 選択した分岐とSFEN手数の異なる開始局面を、実際のUSI通信経路で検証する。開始設定と対局者名、人を手前に表示するための反転も検証する。
- `tst_game_start_flow`: 不正な開始要求で計画が作られず状態が変わらないこと、時計設定が一度だけ実行されること、ダイアログからの対局者と時間設定の読み取りを検証する。
- `tst_preset_gamestart_cleanup`, `tst_positionedit_gamestart`: 新規・現在局面・局面編集・中断からの開始を検証する。
- `tst_app_game_session`, `tst_wiring_contracts`: 合成ルートで組み立てた `MatchRecordSession`・`LocalGameUiController` と配線で、開始・終局時の棋譜、ライブセッション、時計、UI状態を検証する。
- `tst_matchcoordinator`, `tst_match_end`: 司令塔の開始・着手の記録・終局の記録と知らせ・待った・中断を検証する。
- `tst_livematchdriver`: 3つの司令塔が共通に使う `LiveMatchDriver` の開始・着手の確定・終局（2回目は何もしない）・待ったを検証する。
- `tst_gamestrategy`, `tst_undo_flow`, `tst_background_tasks`: 着手確定、待った、中断時のプロセス終了を検証する。

これらは本体の `shogiboardq_static` をリンクする。本体クラスのメソッドを空実装に差し替えるテスト用シンボル定義は使用しない。外部エンジンとの通信にはテスト用のUSIプロセスを用いる。
