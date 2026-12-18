# 合成ルート（MainWindowComposer）

## 概要

アプリの部品は `MainWindowComposer`（`src/app/mainwindowcomposer.cpp`）が起動時に **2 層 DAG** として依存順に全部作る。
第 1 層は共有ドメイン基盤 `AppCoreServices`（`src/app/modules/appcoreservices.{h,cpp}`：`AppActivityState`・`EngineSlots`・`KifuDocument`・`KifuNavigationState`・`LiveGameSession`・`GameBoard`・`ShogiClock`・`GameChannels`・`OperationPolicy`・`PendingDocumentEditors` 等）、第 2 層は 6 つのドメインモジュール（`src/app/modules/` の `RecordModule`・`BoardModule`・`MatchModule`・`AnalysisModule`・`JosekiModule`・`ShellModule`）である。
各モジュールは単一コンストラクタで自身の非ウィジェット部品を `std::unique_ptr` で所有し（C++ の逆順破棄 LIFO により安全な破棄順を保証）、モジュール内部の配線とメニュー項目の接続を自己完結させる。
部品どうしで共有する動作状態は `AppActivityState`（`src/common/appactivitystate.h`）に1つだけ置く。`MainWindow` は `.ui` と閉じるときの確認・終了処理だけを持つ。

2026-10-15 に従来のレジストリ構成（`MainWindowServiceRegistry`・`MainWindowFoundationRegistry`・`KifuSubRegistry` と約50個の `ensure*`）を合成ルートへ置き換え、2026-12-10 に単一の `MainWindowComponents` 構造体・`mainwindowcomposer_create.cpp`・`mainwindowcomposer_wire.cpp`・`MenuActionsWiring` を現行の 6 モジュール構成へ分割した。また `MainWindowActions`・`DebugScreenshotShortcut`・`BoardSyncController`・`UsiCommandController`・`TsumeSearchUiController`・`LocalGameUiController`・`MatchRecordSession`・`MatchCommandController`・`SessionResetCoordinator` は `src/ui/controllers/` へ整理し、`app` ↔ `app/modules` の循環とモジュール内の実行時 UI 制御を無くしている。`MainWindowActionPolicy`（`src/ui/policy/mainwindowactionpolicy.{h,cpp}`）は `Ui::MainWindow` の全 74 `QAction` の自動化 API 許可/拒否ポリシーを起動時に一括適用する。

## 置き換えた理由

レジストリ構成では、部品を初めて使うときに作っていた（`ensure*`）。作る順番が実行時に決まるため、次の仕組みが積み重なっていた。

- 生成前の部品を指せるよう、依存を `std::function<X*()>` のゲッターで渡す（52個）
- 依存を後から差し替えるための `refresh*Deps()` と `updateDeps()` の再呼び出し（33回）
- MainWindow の非公開メンバを外から書き換えるための `friend`（3クラスから約1,000か所）
- 状態のフィールドを `PlayMode*` や `QString*` で40以上のヘッダーへ配る

起動の最後には全部品をまとめて作る処理（`assembleRuntimeServices`）があり、遅延生成は実際には使われていなかった。

## 起動の手順

`MainWindowComposer::compose()` が次の順に呼ぶ。

| 段階 | 実装箇所 | 内容 |
|---|---|---|
| UI 構築・アクションポリシー適用 | `MainWindowComposer::compose()`（`src/app/mainwindowcomposer.cpp`） | `m_ui.setupUi(&m_window)`・`MainWindowActionPolicy::apply(m_ui)`・`setDockNestingEnabled(true)` を実行 |
| 2 層 DAG 構築とドック接続 | `MainWindowComposer::buildModules()`（`src/app/mainwindowcomposer.cpp`） | Layer 1 `AppCoreServices` を生成後、Layer 2 の `RecordModule` → `BoardModule` → `MatchModule` → `AnalysisModule` → `JosekiModule` → `ShellModule` を各モジュールの単一コンストラクタで依存順に構築。生成済みドックを `JosekiModule::attachDocks()`・`AnalysisModule::attachResultsDock()` へ渡す |
| 内部・メニュー・モジュール間配線 | `MainWindowComposer::wireModules()`（`src/app/mainwindowcomposer.cpp`） | 各モジュールの `wireInternal()`・`wireMenuActions(m_ui)` を実行し、`wireUiPolicyProjections()`（`UiStatePolicyManager::syncWidgetPolicies()` で全投影の初期値を一括同期）と `wireCrossModule()`（モジュールをまたぐシグナル接続のみ）を完了する |
| 初期表示 | `RecordModule::initializeDisplay()` → `ShellModule::finalizeUi()` | 盤・棋譜欄・対局者名を表示し、ウィンドウの大きさとドックの配置を復元する |

自動化 API のサーバーは `mainwindowcomposer_automation.cpp` の `startAutomationServer()` が作り、`ShellModule::setAutomationServer()` に所有権を渡す。

依存は各部品のコンストラクタに `Deps` で渡すので、部品は依存する部品より後に作る（作った後に `set*` で注入しない。例外は下の「例外」）。
部品どうしのシグナルは全部作ってからつなぐので、シグナルでつながるだけの部品どうしは作る順を気にしなくてよい。

## 規則

1. 新しい部品は該当するドメインモジュール（`src/app/modules/*module.{h,cpp}`）のメンバ（非ウィジェットは `std::unique_ptr`）に足し、起動時に1回だけ作る。構成モジュールは「生成・所有・配線」のみを担い、実行時 UI 制御は `src/ui/controllers/` へ置く。`src/app/modules/` は `src/app/` 直下のヘッダへ逆依存しない（`tests/tst_layer_dependencies.cpp` で強制）。
   `BoardModule` の `ShogiView` への盤ポインタ接続は RAII ガード `ShogiViewBoardGuard` で自動的に解除し、`~BoardModule() = default;` を維持する。
2. 依存は部品のポインタで渡す。`std::function<X*()>` のゲッターや `ensure*` コールバックは使わない。
3. 動作状態は `AppActivityState` に置く。部品のメンバに状態のコピーを持たない（例: アプリが何をしているかは `AppActivityState::activity()` だけ）。
   状態を変えるのは `AppActivityState::begin()` が返す `ActivityLease` を持つ部品だけで、終えられるのも持ち主だけ
   （別の部品が別の動作を始めると、前の持ち主に `revoked(owner)` が届き、受けた部品は自分の処理を終える）。
   棋譜に付く状態は棋譜の文書 `KifuDocument` が持つ（最後に始めた対局の対局者は `KifuDocument::players()`、
   上書き保存先は `KifuDocument::filePath()` だけ）。
4. `std::function` は、上位へ問い合わせ・操作を委ねる「フック」にだけ使う（例: `KifuNavigationController::Guards::canBrowse`、
   未確定の入力を確定する `PendingDocumentEditors::add()` の commit・hasPending）。部品の取得には使わない。フックには部品の関数をそのまま結び
   （`std::bind`）、合成ルートに判断を書かない（判断が要るなら、それを持つ部品の関数にする。例:
   `OperationPolicy::canBrowseRecord()`・`MatchCoordinator::hasHumanPlayer()`）。司令塔（`MatchCoordinator`・
   `CsaGameCoordinator`）はフックを持たず、シグナルと `MatchRecordSink`（対局の棋譜の受け手。実体は `MatchRecordSession`）で
   知らせる。棋譜を作ってから動作状態を対局中にし、終局では棋譜を確定してから待機に戻すのも司令塔で、シグナルを
   つないだ順には頼らない。
5. 層の境界をまたぐときだけ関数で受け取る。例: `AutomationContext` は widgets 層の
   メニューウィンドウ（`MenuWindow`）を触れないので、お気に入りの取得・設定を関数で受け取る。
6. テストは `MainWindow::composer()` の `core()` および各モジュールアクセサ（`record()`・`board()`・`match()`・`analysis()`・`joseki()`・`shell()`）と `activity()` で部品と動作状態を読む。`#define private public` は使わない。

`tests/tst_structural_kpi.cpp` の `appLayerHasNoLazyEnsure` と `testsDoNotRedefinePrivate` が 2 と 6 を確かめる。

## 例外

- 司令塔（`MatchCoordinator`・`CsaGameCoordinator`、P2P対局を含むビルドでは `P2pGameCoordinator` も）は `AppCoreServices` で先に作るため、棋譜の受け手（`MatchRecordSession`）だけは `MatchModule` のコンストラクタで `GameChannels::setRecordSinkAll()` によってすべての司令塔へ渡す（破棄時は `MatchModule::~MatchModule()` が単独で `nullptr` に戻す）。
- P2P対局（`ENABLE_P2P_PLAY`）の通信プロセス・プレイヤー鍵・保存先を持つ `P2pLobbyService` と、そのウィンドウは、
  利用者が「P2P対局」を開いたときに `P2pGameUiController` が作る（使わない利用者の PC で通信プロセスを動かさない）。
  `--automation` で起動したときは `startAutomationServer()` が `P2pGameUiController::disableForAutomation()` を呼び、作らない。
- 複数の部品が足す口（未確定の入力の確定。合成ルートが持つ `PendingDocumentEditors` に、対局情報欄とコメント欄を
  `RecordModule::wireInternal()` で `add()`×2）と、ドックの表 `DockRegistry` が作ったドックを受け取る部品（`MenuWindowController::attachDock()`・
  `JosekiWindowController::attachDock()`・`JosekiTreeWindowController::attachDock()`）は、相手ができあがってから渡す。棋譜を移る前の確認
  （`KifuNavigationController::Guards`）と保存済みレイアウトのメニュー（`DockLayoutManager` のコンストラクタ）は、作るときに渡す。
- `AutomationServer` は `--automation` 指定時だけ `startAutomationServer()` で作り、`ShellModule` が所有する。
