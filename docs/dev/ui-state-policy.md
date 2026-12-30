# UI状態ポリシーマネージャ（UiStatePolicyManager）

本ドキュメントでは、アプリケーションの各動作状態におけるUI要素の有効/無効/表示/非表示の制御ルールを説明する。

## 概要

規則は次の3つの部品に分かれている。

1. `AppCapabilities`（`src/ui/policy/appcapabilities.h`）: 動作状態（`AppActivityState::Activity`）と対局の文脈（`AppCapabilities::Context`）から、アプリ全体の「できること」（`canResign`・`canBrowseRecord`・盤の手の行き先 `boardInput` など）を1度に求める純粋な値の型（`AppCapabilities::compute()` は `constexpr`）。規則はここにだけ書く
2. `OperationPolicy`（`src/ui/policy/operationpolicy.{h,cpp}`）: 合成ルートが渡した動作状態・対局の窓口（`GameChannels`）・ライブ対局のセッション（`LiveGameSession`）から文脈を作り、`capabilities()` で今の `AppCapabilities` を返す。盤の手の行き先 `boardInput()`・棋譜を移ってよいか `canBrowseRecord()`・変えてよいか `canEditRecord()`・保存してよいか `canSaveRecord()`・置き換えてよいか `canReplaceRecord()` もこれを読む
3. `UiStatePolicyManager`（`src/ui/policy/uistatepolicymanager.{h,cpp}`）: `OperationPolicy::capabilities()` の各フラグを、メニュー項目とウィジェットの有効/無効/非表示に写すだけの部品。判定は持たず、「どの UI 要素をどの能力に対応づけ、できないときに無効にするか隠すか」の表だけを持つ

依存は `AppCapabilities` → `OperationPolicy` → `UiStatePolicyManager` の一方向で、`OperationPolicy` は `UiStatePolicyManager` を知らない。単体テストは `tst_app_capabilities`（`compute()` の表）。

## 動作状態（AppActivityState）

状態は `AppActivityState::Activity`（`src/common/appactivitystate.h`）で、値は合成ルートが持つ `AppActivityState` に1つだけ置く
（`UiStatePolicyManager::Activity` はこの列挙の別名）。状態を変えるのは、`AppActivityState::begin(動作, 持ち主)` が返す
`ActivityLease` を持つ部品だけである。リースを手放す（`reset()`・破棄）と待機中に戻るが、別の部品が別の動作を始めた後
（取り上げられた後）は何もしない。取り上げられた持ち主には `revoked(owner)` が次のイベントループで届き、受けた部品は
自分の処理を終える（検討・詰み探索・棋譜解析は止め、局面編集は編集した局面で編集を終える）。
`UiStatePolicyManager` は `AppActivityState::changed` を受けて全UI要素にポリシーを適用し直すので、
状態を変える側は `UiStatePolicyManager` を知らなくてよい。

ローカル対局・CSA通信対局・P2P対局の対局中のリースは、それぞれの司令塔が値のメンバとして持つ共通の土台 `LiveMatchDriver`（`src/game/livematchdriver.cpp`）が持つ（`beginMatch()` で取り、`finishMatch()`・`releaseActivity()` で手放す）。

| 状態 | 説明 | この状態にする部品 |
|---|---|---|
| **Idle** | 待機状態（起動直後・各モード終了後） | 動作を終えた部品がリースを手放したとき |
| **DuringGame** | 対局中 | `MatchCoordinator::start()`・`resumeInterruptedGame()`（`LiveMatchDriver::beginMatch()`） |
| **DuringAnalysis** | 棋譜解析中 | `KifuAnalysisSession::start()`（画面は `KifuAnalysisController`） |
| **DuringCsaGame** | CSA通信対局の対局中 | `CsaGameCoordinator::onGameStarted()`（サーバーの START を受け、`LiveMatchDriver::beginMatch()` で棋譜を作った後） |
| **DuringTsumeSearch** | 詰み探索中 | `AnalysisSession::start()`（詰み探索のとき） |
| **DuringConsideration** | 検討中 | `AnalysisSession::start()`（検討のとき） |
| **DuringPositionEdit** | 局面編集中 | `PositionEditSession::begin()`（待機中だけ始める） |
| **DuringCsaConnection** | CSA通信対局のサーバーに接続している間のうち、対局していない間（最初の対局を待つ間・連続対局の局と局の間） | `CsaGameCoordinator::updateActivity()`（接続の段階が変わるたびに `publishGameState()` から呼ぶ。通信対局を続ける間（`sessionContinues()`）は `LiveMatchDriver::ensureActivity()`、終われば `releaseActivity()`） |
| **DuringP2pConnection** | P2P対局の通信プロセスを動かしている間のうち、対局していない間（招待・交渉） | `P2pLobbyService::holdConnectionActivity()`（通信プロセスを始めたときと、対局を終えたとき） |
| **DuringP2pGame** | P2P対局の対局中（開始署名がそろってから、終局の記録まで） | `P2pGameCoordinator::startMatch()`（`LiveMatchDriver::beginMatch()`） |

## 状態遷移図

```
Idle ──MatchCoordinator::start() / resumeInterruptedGame()────────► DuringGame
     ◄─MatchCoordinator::endGame() → LiveMatchDriver::finishMatch()（終局・中断・エンジンエラー）

Idle ──KifuAnalysisSession::start()──────────────────────────────► DuringAnalysis
     ◄─KifuAnalysisSession::finishRun()（完了・中止・エンジンエラー・エンジンの枠をほかの処理が取った（engineRevoked））

Idle ──CsaGameCoordinator::updateActivity()（ログインして接続を続ける）──► DuringCsaConnection
DuringCsaConnection ──CsaGameCoordinator::onGameStarted()（棋譜を作った後）──► DuringCsaGame
DuringCsaGame ──CsaGameCoordinator::endGame() → LiveMatchDriver::finishMatch()（棋譜を確定した後。リースは手放さない）
              → publishGameState() → updateActivity() ──► DuringCsaConnection（次の対局を続けるとき）／ Idle（終わるとき）
DuringCsaConnection / DuringCsaGame ──CsaGameCoordinator::stopGame()──► Idle

Idle ──AnalysisSession::start()（詰み探索）────────────────────────► DuringTsumeSearch
     ◄─AnalysisSession::stop()（探索完了・中止・エンジンエラー・エンジンの枠をほかの処理が取った（engineRevoked））

Idle ──AnalysisSession::start()（検討）────────────────────────────► DuringConsideration
     ◄─AnalysisSession::stop()（検討中止・エンジンエラー・エンジンの枠をほかの処理が取った（engineRevoked））

Idle ──PositionEditSession::begin()──────────────────────────────► DuringPositionEdit
     ◄─PositionEditSession::finish()

Idle ──P2pLobbyService::holdConnectionActivity()──────────────────► DuringP2pConnection
DuringP2pConnection ──P2pGameCoordinator::startMatch()────────────► DuringP2pGame
DuringP2pGame ──P2pGameCoordinator::finishMatchRuntime() → LiveMatchDriver::finishMatch()──► Idle
              → P2pLobbyService::onGameReleased() → holdConnectionActivity() ──► DuringP2pConnection
DuringP2pConnection ──P2pLobbyService::end()・通信プロセスの停止──► Idle
```

CSA通信対局のリースは、ローカル対局の `MatchCoordinator` と同じく司令塔の `CsaGameCoordinator` が（`LiveMatchDriver` で）持つ。待機ダイアログの
キャンセル（`CsaGameUiController::onWaitingCancelled()`）・対局が始まらなかったとき・「新規」は、司令塔の `stopGame()` が Idle に戻す。

## 対局の文脈（AppCapabilities::Context）

動作状態だけでは決まらない条件は、`OperationPolicy::capabilities()` が呼ばれるたびに次から作る（テストでは `OperationPolicy::Deps::contextOverride` で差し替える）。

| 文脈 | 出どころ | 使う能力 |
|---|---|---|
| `activeChannelHasHuman` | `GameChannels::activeHasHumanPlayer()`（今の対局に人間が参加しているか） | ローカル対局の投了・待った・入玉宣言 |
| `canResumeGame` | `GameChannels::canResumeGame()`（ローカル対局の窓口が `MatchCoordinator::canResumeInterruptedGame()` に聞く。中断した対局の状態は司令塔の `InterruptedGameState` だけが持つ） | 再開 |
| `activeChannelUsesEngine` | `GameChannels::activeUsesEnginePlayer()`（自分の手をエンジンが指しているか） | P2P対局の「すぐ指させる」 |
| `activeChannelHumanToMove` | 今の窓口の `GameChannel::isHumanToMove()` | 盤の手の行き先（`BoardInput::Game`） |
| `liveSessionActive` | `LiveGameSession::isActive()`（対局の棋譜を書いている間） | 棋譜を変えてよいか（`canEditRecord`） |

## ポリシー（Policy）

| ポリシー | 動作 |
|---|---|
| **Enabled (E)** | 表示＋有効（クリック可能） |
| **Disabled (D)** | 表示＋無効（グレーアウト） |
| **Hidden (H)** | 非表示 |

## 状態テーブル（有効/無効マトリクス）

表は `uistatepolicymanager.cpp` のコンパイル時の表 `kProjections` で、UI要素（`UiStatePolicyManager::UiElement`）ごとに対応する `AppCapabilities` のフラグと、
できないときに無効にする（`Off::Disable`）か隠す（`Off::Hide`）かを宣言している。メニュー項目との対応は `kActions`（1つの要素が複数の項目をまとめることがある）。
下の表の値は `AppCapabilities::compute()` から求めたもので、文脈で変わる欄は記号で示す:
**H** は人間が参加しているときだけ E（`activeChannelHasHuman`）、**R** は再開できるときだけ E（`canResumeGame`）、
**U** は自分の手をエンジンが指しているときだけ E（`activeChannelUsesEngine`）、**L** は対局の棋譜を書いていないときだけ E（`liveSessionActive` が false）。
局面編集の項目（`Off::Hide`）の **H** は非表示を表す。

### ファイルメニュー

| UI要素 | 能力 | 待機 | 対局 | 解析 | CSA対局 | 詰み探索 | 検討 | 局面編集 | CSA接続 | P2P接続 | P2P対局 |
|---|---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| 新規 | `canStartNewGame` | E | D | D | D | D | D | D | E | D | D |
| 開く・最近開いた棋譜 | `canReplaceRecord` | E | D | D | D | D | D | D | D | D | D |
| 棋譜ライブラリ（見る・探す。棋譜を開けるのは `canReplaceRecord` のときだけ） | `canBrowseRecord` | E | D | E | D | E | E | D | E | E | D |
| 上書き保存・名前を付けて保存 | `canSaveRecord` | E | D | D | D | E | E | D | E | E | D |
| 盤面画像保存・評価値グラフ画像保存 | `canExportImage` | E | E | E | E | E | E | E | E | E | E |
| 終了 | `canQuit` | E | E | E | E | E | E | E | E | E | E |

### 編集メニュー

| UI要素 | 能力 | 待機 | 対局 | 解析 | CSA対局 | 詰み探索 | 検討 | 局面編集 | CSA接続 | P2P接続 | P2P対局 |
|---|---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| 棋譜コピー（KIF/KI2/CSA/JKF/USI全て/USEN） | `canCopyKifu` | E | D | D | D | E | E | D | E | E | D |
| 局面コピー（USI現在の指し手まで/SFEN/BOD） | `canCopyPosition` | E | E | E | E | E | E | E | E | E | E |
| 棋譜貼り付け・局面集ビューア | `canReplaceRecord` | E | D | D | D | D | D | D | D | D | D |
| 盤面画像コピー・評価値グラフ画像コピー | `canExportImage` | E | E | E | E | E | E | E | E | E | E |
| 局面編集開始 | `canStartPositionEdit` | E | H | H | H | H | H | H | H | H | H |
| 局面編集終了・平手初期配置・詰将棋初期配置・全ての駒を駒箱へ・手番変更 | `isPositionEditing` | H | H | H | H | H | H | E | H | H | H |

### 対局メニュー

| UI要素 | 能力 | 待機 | 対局 | 解析 | CSA対局 | 詰み探索 | 検討 | 局面編集 | CSA接続 | P2P接続 | P2P対局 |
|---|---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| 対局 | `canStartLocalGame` | E | D | D | D | D | D | D | D | D | D |
| CSA通信対局 | `canStartCsaGame` | E | D | D | D | D | D | D | D | D | D |
| P2P対局 | `canOpenP2pWindow` | E | D | D | D | D | D | D | D | E | E |
| 投了 | `canResign` | D | H | D | E | D | D | D | D | D | E |
| 待った | `canUndoMove` | D | H | D | D | D | D | D | D | D | D |
| すぐ指させる | `canMakeImmediateMove` | D | E | D | E | D | D | D | D | D | U |
| 中断 | `canBreakOff` | D | E | D | E | D | D | D | E | D | E |
| 再開 | `canResumeGame` | R | D | D | D | D | D | D | D | D | D |
| 棋譜解析 | `canStartKifuAnalysis` | E | D | D | D | D | D | D | D | D | D |
| 棋譜解析中止 | `canCancelKifuAnalysis` | D | D | E | D | D | D | D | D | D | D |
| 詰み探索 | `canStartTsumeSearch` | E | D | D | D | D | D | D | D | D | D |
| 詰み探索中止 | `canStopTsumeSearch` | D | D | D | D | E | D | D | D | D | D |
| 詰将棋対局 | `canOpenTsumePlay` | E | D | D | D | D | D | D | D | D | D |
| 詰将棋局面生成 | `canOpenTsumeshogiGenerator` | E | D | D | D | D | D | D | D | D | D |
| 定跡学習・過去の悪手の復習 | `canOpenJosekiStudy` | E | D | D | D | D | D | D | D | D | D |
| 持将棋点数 | `canShowJishogiScore` | E | E | E | E | E | E | E | E | E | E |
| 入玉宣言 | `canDeclareNyugyoku` | D | H | D | E | D | D | D | D | D | D |

### 設定メニュー

| UI要素 | 能力 | 待機 | 対局 | 解析 | CSA対局 | 詰み探索 | 検討 | 局面編集 | CSA接続 | P2P接続 | P2P対局 |
|---|---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| エンジン設定 | `canEditEngineSettings` | E | D | D | D | D | E | D | D | D | D |
| 設定を初期値に戻す | `canResetSettings` | E | D | D | D | D | D | D | D | D | D |

### ウィジェット

| UI要素 | 能力 | 待機 | 対局 | 解析 | CSA対局 | 詰み探索 | 検討 | 局面編集 | CSA接続 | P2P接続 | P2P対局 |
|---|---|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|:---:|
| 棋譜を移る操作（局面送り・棋譜欄・分岐ツリー・評価値グラフ・定跡を外れた手） | `canBrowseRecord` | E | D | E | D | E | E | D | E | E | D |
| 検討ドック「検討開始」ボタン | `canStartConsideration` | E | D | E | D | E | E | D | D | D | D |
| 定跡ウィンドウ「棋譜に展開...」ボタン | `canEditRecord` | L | D | D | D | L | L | D | D | D | D |

**補足**:
- 「P2P対局」の項目は、P2P対局を含まないビルド（`ENABLE_P2P_PLAY=OFF`）ではいつも隠す（`policyFor()`）
- 棋譜を移る操作は1つの UI 要素（`WidgetNavigation`）で、棋譜欄と分岐候補欄の行のクリック（分岐候補欄の右クリックの編集も）を `RecordPane::setNavigationEnabled()`（`Deps::recordPane`）、評価値グラフを `EvaluationChartWidget::setNavigationEnabled()`（`Deps::evalChart`）、分岐ツリーのクリックとキー操作を `BranchTreeView::setClickEnabled()`（`Deps::branchTree`）、定跡ウィンドウの「定跡を外れた手」を `JosekiWindow::setDeviationEnabled()`（`Deps::joseki`）で切り替える。局面送りの QAction は、`UiStatePolicyManager::navigationEnabledChanged` を合成ルートが `KifuNavigationController::setStepActionsEnabled()` に結んで切り替える
  部品を止めるだけでは表に載っていない入口（自動化 API など）を止められないので、`OperationPolicy::canBrowseRecord()`・`canEditRecord()` が同じ `AppCapabilities` から求め、`KifuNavigationController` の移る前の確認・分岐の編集・定跡の展開・`kifu.goto` もそれを見る
  棋譜欄と評価値グラフのボタンは `KifuNavigationController::bindButtons()` で同じ QAction に結ばれ、有効・無効も QAction に従う
- 定跡ウィンドウの「棋譜に展開...」は別の要素（`WidgetJosekiExpand`。`JosekiWindow::setExpandEnabled()`）で、棋譜を変えてよいとき（`canEditRecord`）だけ有効
- 盤面クリック（指し手入力）は表に含めない。駒をつまめるかは盤で指した手の行き先（`BoardInputRoute`。主画面は `BoardMoveController`）が `OperationPolicy::boardInput()`（`AppCapabilities::boardInput`）で決める: 局面編集中は `Edit`、待機中は棋譜を変えてよければ `Variation`（変化として記録）、対局中（ローカル・CSA・P2P）は今の窓口が人間の手番と答えれば `Game`、それ以外は `None`（解析中・詰み探索中・検討中・接続中は受け付けない）
- 「検討開始」ボタンは `ConsiderationPanel::setStartConsiderationEnabled()`（`Deps::consideration`）で制御（検討中は同ボタンが「検討中止」として動作するため有効のまま）
- 「表示メニュー」は全状態で常に有効のため省略
- 表のほかの表示の規則（定跡手などの助言を出してよいか `allowsMoveAdvice`、対局の矢印 `showsMatchArrows`、盤の対局者名に対局者を使うか `usesActiveMatchNames`、エンジン欄の手番の印を外すか `clearsEngineSideBadges`）も `AppCapabilities` に置く

## 状態変化の伝わり方

```
各部品 ──begin()／リースの reset()──► AppActivityState
                              │ changed                     │ revoked(owner)（次のイベントループ）
                              ▼                             ▼
                 UiStatePolicyManager::refreshActivity()   取り上げられた持ち主が自分の処理を終える
                   → OperationPolicy::capabilities() を1回求め、全UI要素に policyFor() を適用

MatchCoordinator::resumeAvailabilityChanged ──► refreshResumeAvailability()（「再開」だけ能力を求め直して適用し直す）
```

## エンジンエラー時の復旧パス

エンジンのクラッシュ（セグフォルト等）やプロセスエラー発生時、各モードは以下の経路で Idle に遷移する:

```
【対局中】
  Usi::errorOccurred → MatchEngineSeat::errorOccurred
    → MatchCoordinator::handleEngineError() → handleBreakOff() → endGame()
    → LiveMatchDriver::finishMatch() が動作状態のリースを手放す（Idle） → gameEnded（LocalGameUiController::onGameEnded()）

【棋譜解析中】
  UsiEngineSession::errorOccurred → EngineAnalysisRunner::fail() → errorOccurred
    → KifuAnalysisSession::onRunnerError() → finishRun() → リースを手放す（Idle）→ finished(false)・errorOccurred
    → KifuAnalysisController::onFinished()（結果の表）・onEngineError()（エラーを表示する）

【詰み探索中】
  Usi::errorOccurred → AnalysisSession::onEngineError()
    → stop() → リースを手放す（Idle） → tsumeSearchModeEnded

【検討中】
  Usi::errorOccurred → AnalysisSession::onEngineError()
    → stop() → リースを手放す（Idle） → considerationModeEnded
```

**注意**: CSA通信対局は `CsaGameCoordinator`（エンジンのエラーは `CsaEnginePlayer::errorOccurred`（`MatchEngineSeat::errorOccurred` の中継）→ `onEngineError()`）と `CsaGameUiController` が独自にエラー管理するため、`MatchCoordinator::handleEngineError()` では対象外。P2P対局のエンジンの異常も `P2pGameCoordinator` が中断（結果未確定）として扱う。

## 設計上の注意点

- **規則は AppCapabilities だけに書く**: 新しい条件は `AppCapabilities` のフラグと `compute()` に足し、`UiStatePolicyManager` には判定を書かない。動作状態だけで決まらない条件は `Context` に足し、`OperationPolicy::capabilities()` で埋める
- **テーブル駆動**: UI要素を足すときは `UiElement` に値を足し、`kProjections` に同じ順で能力のフラグと `Off` を、メニュー項目なら `kActions` に対応する `QAction` を足す。`kProjections` が全要素を宣言順に並べていることは `static_assert` で確かめる
- **依存の注入**: `MainWindowComposer` がコンストラクタの `Deps` で依存オブジェクトを渡す（[composition-root.md](composition-root.md)）。`Deps::activity` は必須で、`Deps::policy` を渡さないと文脈を空にして `AppCapabilities::compute(動作状態)` で求める（テスト用）
- **表示メニュー**: 全状態で常に有効のため、テーブルには含めていない
- **盤面クリック**: `UiStatePolicyManager` は盤を触らない。`BoardInteractionController` はクリックのたびに `BoardInputRoute::acceptsInput()` に問い合わせる。動作状態による判定は `BoardMoveController`（`OperationPolicy::boardInput()` を使う）が行う
- **終了処理**: `OperationPolicy::disable()` の後は、すべての能力を false として答える（終了処理の後に届いた盤のクリックなどを受け付けない）
