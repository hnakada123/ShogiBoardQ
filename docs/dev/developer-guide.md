<!-- chapter-0-start -->
# ShogiBoardQ 開発者向けソースコード解説マニュアル

## 本マニュアルについて

**対象読者**: ShogiBoardQプロジェクトに新規参加する開発者

**前提知識**:
- C++17 の基本的な文法（`std::function`、構造化束縛、`std::optional` 等）
- Qt 6 の基礎（シグナル/スロット、`QWidget`、`QObject` の親子関係）
- CMake によるビルド経験
- 将棋のルールについては第2章で解説するため、事前知識は不要

**関連ドキュメント**:
- [CLAUDE.md](../../CLAUDE.md) — プロジェクトの開発ガイドライン（ビルド手順、アーキテクチャ概要、コーディング規約）
- [commenting-style-guide.md](commenting-style-guide.md) — コメント記述のスタイルガイド

---

## 目次

| 章 | タイトル | 概要 |
|----|---------|------|
| [第0章](#shogiboardq-開発者向けソースコード解説マニュアル) | 表紙・目次 | 本ページ |
| [第1章](#第1章-プロジェクト概要とビルド手順) | プロジェクト概要とビルド手順 | 機能紹介、ビルド方法、ディレクトリ構造 |
| [第2章](#第2章-将棋のドメイン知識) | 将棋のドメイン知識 | SFEN、USI記法、駒表現、座標系 |
| [第3章](#第3章-アーキテクチャ全体図) | アーキテクチャ全体図 | レイヤー構造、データフロー、MainWindowの位置づけ |
| [第4章](#第4章-設計パターンとコーディング規約) | 設計パターンとコーディング規約 | Deps/Hooks/Refs、合成ルート、シグナルと MatchRecordSink、クラス名の役割、コード規約 |
| [第5章](#第5章-core層純粋なゲームロジック) | core層：純粋なゲームロジック | Position・ShogiBoard、UsiMove・ShogiMove・UsiPosition、EngineMoveValidator、ShogiClock、MatchPlayers |
| [第6章](#第6章-game層対局管理) | game層：対局管理 | MatchCoordinator・LiveMatchDriver、対局者ごとの Strategy、GameBoard、MatchRecordSession・LocalGameUiController、ConsecutiveGameSeries |
| [第7章](#第7章-engine層usiエンジン連携) | engine層：USIエンジン連携 | Usi、UsiEngineSession・UsiProtocolMachine、UsiLineParser、EngineSlots、思考情報の整形 |
| [第8章](#第8章-kifu層棋譜管理) | kifu層：棋譜管理 | 分岐ツリー、棋譜モデル、KifuFormat、フォーマット変換 |
| [第9章](#第9章-analysis層解析機能) | analysis層：解析機能 | 検討・棋譜解析・詰将棋探索の3モード、詰将棋（src/tsume）との関係 |
| [第10章](#第10章-ui層プレゼンテーション) | UI層：プレゼンテーション | Presenters/Controllers/Coordinators |
| [第11章](#第11章-viewswidgetsdialogs層qt-ui部品) | views/widgets/dialogs層：Qt UI部品 | ShogiView描画、ThinkingPanel などのウィジェット、ダイアログ |
| [第12章](#第12章-network層とservices層) | network層とservices層 | CSA通信、設定の宣言（Setting<T>）、駒音・外観などのサービス |
| [第13章](#第13章-棋譜ナビゲーションとboard層) | 棋譜ナビゲーションとboard層 | 棋譜ナビゲーション、盤面操作 |
| [第14章](#第14章-mainwindowの役割と構造) | MainWindowの役割と構造 | MainWindowComposer・部品の一覧・動作状態、起動手順 |
| [第15章](#第15章-機能フロー詳解) | 機能フロー詳解 | 5大ユースケースのシーケンス図 |
| [第16章](#第16章-国際化i18nと翻訳) | 国際化（i18n）と翻訳 | Qt Linguist、LanguageController |
| [第17章](#第17章-新機能の追加ガイド) | 新機能の追加ガイド | 実践チュートリアル |
| [第18章](#第18章-用語集索引) | 用語集・索引 | 将棋用語日英対応、クラス名逆引き |

---

## 改訂履歴

| 日付 | 内容 |
|------|------|
| 2026-02-08 | 初版作成（第0章・第1章） |
| 2026-02-08 | 第2章「将棋のドメイン知識」作成 |
| 2026-02-08 | 第3章「アーキテクチャ全体図」作成 |
| 2026-02-08 | 第4章「設計パターンとコーディング規約」作成 |
| 2026-02-08 | 第5章「core層：純粋なゲームロジック」作成 |
| 2026-02-08 | 第6章「game層：対局管理」作成 |
| 2026-02-08 | 第7章「engine層：USIエンジン連携」作成 |
| 2026-02-08 | 第8章「kifu層：棋譜管理」作成 |
| 2026-02-08 | 第9章「analysis層：解析機能」作成 |
| 2026-02-08 | 第10章「UI層：プレゼンテーション」作成 |
| 2026-02-08 | 第11章「views/widgets/dialogs層：Qt UI部品」作成 |
| 2026-02-08 | 第12章「network層とservices層」作成 |
| 2026-02-08 | 第13章「navigation層とboard層」作成 |
| 2026-02-08 | 第14章「MainWindowの役割と構造」作成 |
| 2026-02-08 | 第15章「機能フロー詳解」作成 |
| 2026-02-08 | 第16章「国際化（i18n）と翻訳」作成 |
| 2026-02-08 | 第17章「新機能の追加ガイド」作成 |
| 2026-02-08 | 第18章「用語集・索引」作成 |
| 2026-10-13 | 配線層の整理に合わせて第1章・第4章・第6章・第8章・第14章・第18章を更新（司令塔と棋譜読み込み担当は一度だけ作る。`MainWindowCompositionRoot` などの中継層を削除し、生成はレジストリに集約） |
| 2026-10-13 | 設定の保存を宣言の表（`Setting<T>`）に移したのに合わせて第1章・第7章・第9章・第11章・第12章・第16章・第17章・第18章を更新（設定項目はドメイン別ヘッダーに1行で宣言し、getter/setter の組を書かない。§12.5・§16.6・§17.5 を書き直し） |
| 2026-10-13 | 盤（`ShogiBoard`）が駒を `Piece`、駒台を `QMap<Piece, int>` で持つのに合わせて §2.1〜§2.3・§5.2 を更新（`QChar` の盤と、削除した関数・手数のメンバーの記述を除く。駒台の0枚の表を共有することと、SFEN の盤の欄で内部の成駒の文字を読まないことを追記） |
| 2026-10-14 | 合法手判定が `EngineMoveValidator`（内部は `fmv*`）になっているのに合わせて、`FastMoveValidator` の記述を直し、§2.2 の後半・§5.4・§6.6 を書き直し（§6.6 は今の `validateAndMove()`・`applyMove()`・`commitMove()` の流れとシグナル） |
| 2026-10-14 | §15.2 指し手実行フローの図・役割の表・補足を今の流れに書き直し（着手要求は `BoardSetupController` が振り分け、盤の再描画は `ShogiBoard` のシグナル、棋譜の追記は `GameRecordUpdateService`。存在しない `boardChanged` シグナル・違法手の「エラー通知」・`decidePromotion()` などを削除） |
| 2026-10-14 | 盤の着手の流れの記述を今のコードに合わせて更新（§3.5 のデータフロー概要、§6.2 の司令塔の責務の表、§6.7 の `TurnManager` の変換メソッド・`TurnSyncBridge` の接続・手番切替の図、§6.8 の PromotionFlow の呼ばれ方とソースの場所、§10.3 の BoardSetupController の処理フロー、§10.6 の UI層全体のデータフロー。存在しない `engineMoveOnce()`・`onHumanMove_HvE()`・`decidePromotion()`・`setMandatoryPromotionFlag()`・`squareClicked`・`TurnManager::setFromGc()` などを削除） |
| 2026-10-14 | 対局者（先手・後手）を `Turn` にまとめたのに合わせて §4・§5.5・§6.2・§6.7・§6.9・§10 を更新（`MatchPlayer`（P1/P2）を削除。時計の API は `Turn` で受け、時間切れは `playerTimeOut(Turn)` の1つのシグナル。エンジンの投了・勝ち宣言・反則はエンジンの手番で受ける。`TurnManager::toClockPlayer()` を削除） |
| 2026-10-14 | 先後を `bool` で持っていたもの（`engineIsP1`・`loserIsP1`・`lastLoserIsP1`・`bottomIsP1`・`appendEvalP1/P2`・`p1turn`）を `Turn` にしたのに合わせて §4・§6.2・§6.3・§10 を更新（§6.2 の `configureAndStart()` の流れと §6.3 の図を、Strategy を作る今の流れに書き直し。盤の反転で時計の表示を描き直す `TimeDisplayPresenter::refresh()` を追記） |
| 2026-10-14 | 使われていなかった時間切れの投了シグナル（`ShogiClock::resignationTriggered`）と、編集開始の局面の候補の `resumeSfenStr` を削除したのに合わせて §5.5・§13 を更新 |
| 2026-10-14 | 司令塔と `GameStartCoordinator` のシグナルを受け手へ直接つなぐようにしたのに合わせて §6.2（シグナルの接続先の表、UI・Game のフックをシグナルにしない理由）・§6.9・§6.10・§6.11・§14.4 を更新 |
| 2026-10-14 | 古い記述を今のコードに合わせて更新（§1.2・§1.4・§17.1 のソースの列挙、§1.6 の規模の表、§4.1 の ConsiderationWiring の例、§4.4・§10.4 の UiActionsWiring の例、§13.6 の局面編集の API、§14.2 のメンバーの表、§14.5.1 を TestAutomationHelper から自動化 API に、§14.6 のスロット構造、§14.7 の行数、第16章を4言語と `ApplicationTranslations` に、§17.3 をレジストリへの追加手順に） |
| 2026-10-14 | §1.5 のディレクトリの木を今の構成に合わせて更新（プロジェクトルートに `Hayanagi/`・`mcp/`・`data/`・`packaging/` など、`src/` に `automation/`・`cli/` と主要なファイルを追加。存在しない `enginesettingscoordinator`・`navigationpresenter`・`recordpresenter`・`gamelayoutbuilder`・`branchrowdelegate` を削除） |
| 2026-10-14 | `prestartcleanuphandler.h` を `src/app/`、`promotionflow.h` を `src/ui/coordinators/` に移し、ヘッダーとソースを同じディレクトリにしたのに合わせて §1.5・§6.1・§6.5・§6.8 を更新。§1.8 のテスト構成を今の `tests/` に合わせて書き直し（存在しない `fakes/`・`tst_prestartcleanuphandler.cpp` などを削除） |
| 2026-10-15 | レジストリ構成（`MainWindowServiceRegistry`・`MainWindowFoundationRegistry`・`KifuSubRegistry` と `ensure*()`、`MainWindowLifecyclePipeline`、`MainWindowSignalRouter`、`MainWindowMatchAdapter`、`TurnSyncBridge`、`mainwindowstate.h` など）を合成ルート（`MainWindowComposer`・`MainWindowComponents`・`AppState`・`MainWindowActions`）に置き換えたのに合わせて更新。§1.5・§1.6、§3.3、§4.2（合成ルートでの組み立てに書き直し）、§4.3、§6.2〜§6.4（司令塔はコンストラクタで子の部品を全部作る、手番のコピー `m_cur` の削除、開始は `GameStartCoordinator::finishStart()` に集約）、§6.7（`TurnStateSyncService`）、§6.9（判定は `PlayModePolicyService`）、§8.7・§8.9、§10、§13、第14章（MainWindow・部品の一覧・共有状態・起動の手順・`MainWindowActions` に書き直し）、§15.1・§15.2、§16.5、§17.3〜§17.8、第18章 |
| 2026-10-15 | 対局・検討・棋譜の構造の整理に合わせて全章を更新。§3.4・§5.6 を `PlayMode` から動作状態（`AppActivityState`）と対局者（`MatchPlayers`）に、§4.3 を司令塔のシグナルと `MatchRecordSink` に、§6.9 を `GameSession` に、§9.5 を `ConsiderationUiController` に、§12.7 を `PlayerInfoPresenter` に、§13.8 を `SfenReplay` に書き直し。§3.1・§3.2 を `tests/tst_layer_dependencies.cpp` の層の順に、§2.1・§2.4・§5.3・§5.4 を `UsiMove`（1始まりの `BoardSquare`）で持つ `ShogiMove` と今の `EngineMoveValidator` の API に、§1.5・§1.6 と第18章を移動したファイル（棋譜・解析の UI フローは `src/ui/coordinators/` など）に合わせて更新 |
| 2026-10-15 | 今のコードに合わせて更新。§13.8 の `SfenReplay::buildSfenRecord()`・`buildGameMoves()` をテスト用の `TestReplay`（`tests/test_replay.h`）に、詰将棋の局面生成が `Usi` ではなく `UsiEngineSession` と `UsiProtocolHandler` を使うのに合わせて §7.1・§7.5・§9.7 を直し、削除した `MatchCoordinator::hasStarted()`・`KifuNavigationController::boardUpdateRequired` の記述を除く。§1.8 のテストの数、§7.3〜§7.8（シャットダウン状態、`SearchPhase::StoppingPonder`、info のバッファと評価値、思考の表の列）、§8.5 のコメントの流れ、§8.10 のカーソルを動かす部品、§10.3 の持将棋の点数ダイアログ、§11.2・§11.5（ドックへの配置、デリゲート、ElideLabel の既定、AppToolTipFilter の装着先）、§12.5 の INI の例を更新 |
| 2026-10-16 | クラス構成の整理に合わせて全章を更新（手番は `ShogiBoard` だけが持ち、`TurnManager`・`TurnStateSyncService` を削除。対局開始は `GameSession`＋`GameStartOptionsBuilder`、開始前の棋譜の準備は `SessionResetCoordinator`、メニューの接続は `MenuActionsWiring`。棋譜の表示は `KifuDisplayPresenter`・`BoardSyncPresenter`、読み込みは `KifuLoader`＋`KifuLoadParser`（変換器はテキスト版だけ）。思考の表は `ThinkingTableView`、対局情報は `GameInfoPane`＋`GameInfoEditModel`、USI の受信行は `UsiLineParser`、形式は `KifuFormat` に一本化） |
| 2026-10-16 | 局面の値 `Position`（`shogiposition.h`）とエンジンに探索させる局面 `UsiPosition`（`usiposition.h`）を足したのに合わせて §1.5・§2.1〜§2.4・§5.1・§5.2（`Position` と `ShogiBoard` に書き直し）・§5.4・§6.2・§6.6・§7.4〜§7.7・§8・§9.3〜§9.7・§10.6・§12.3・§13.6・§13.8・第15章・第18章を更新（`Piece` は種類＋後手なら16、`piecerules.h`、`RecordLine::usiPosition()`、先読みの局面は `UsiMatchHandler` だけが持つ、「同」の基準は呼び出し側が手順から渡す） |
| 2026-10-16 | 棋譜の読み込みの作り直しに合わせて §1.5・§2.5・§5.1・§5.2・§5.8・§8.1・§8.2・§8.4・§8.5・§8.7・§8.11・§13.8・§13.9・§15.3・§18.3・§18.4 を更新（形式ごとの変換器は `parse()` を1つだけ持ち `KifuParseOutcome` を返す、KIF・KI2 は `KifTextParser`・`KifMoveGrammar` を共有、手順は全形式で `KifLineBuilder` が組み立てる、読めない手の扱いは `ParseOptions`・`ParseReport`、手順の型は `RecordLine` だけ（`KifLine`・`KifDisplayItem` を削除）、`KifuBranchTree::exportLine()`、ノードの setter を削除して `record()` を直接変える、`SfenReplay` は `applyLenient()`・`positionAfter()` だけ） |
| 2026-10-16 | 棋譜の文書 `KifuDocument`（`kifudocument.h`）と形式ごとの書き出しの表 `KifuExport`（`kifuexport.h`）に合わせて §1.5・§3.4・§3.5・§4.4・§4.5・§6.1・§6.3・§6.5・§6.9・§8.1・§8.2・§8.4・§8.5・§8.7〜§8.9・§9.6・§10.2〜§10.5・§12.4・§12.7・§14.2・§14.3・§14.5・§14.7・§15.1・§15.3・§18 を更新（`GameRecordModel`・`KifuExportController` を削除。対局情報・対局者・持ち時間・上書き保存先は文書が持ち、`AppState` は動作状態だけ。未保存は保存した時点との比較で求める。`MatchTimeRecord` を `src/kifu/` に移した） |
| 2026-10-16 | エンジンの表示の持ち主を `EngineDisplayPresenter` に1つにしたのに合わせて §1.5・§3.3・§4.1・§4.2・§4.4・§4.5・§6.5・§6.9・§7.1・§7.6・§7.10・§8.5・§9.1・§9.2・§9.4〜§9.6・§10.2〜§10.4・§11.2・§12.7・§14.4・§14.7・§15.1・§15.4・第18章を更新（探索状況は `EngineSearchStatus` で info 1行ごとに1回送り、書式は `EngineInfoWidget` が決める。`EngineStatusModel` は状況＋`statusChanged` と `logLineAppended`。評価値グラフの点は `EvaluationSeries` に置き、書き手は `EvaluationGraphPresenter` だけ。検討タブは `ConsiderationSettings` を正本として持ち、実行の状態 `RunState` は `EngineDisplayPresenter` が `AnalysisSession` の知らせから設定する。検討中かどうかの正本は `AnalysisSession::isConsidering()`。`ConsiderationUiController` は操作を伝えるだけ、`PlayerInfoPresenter` は盤の対局者名だけ、`SessionResetCoordinator` は表示の消去を `EngineDisplayPresenter::clearAll()` に任せる） |
| 2026-10-16 | 盤の入力・局面編集・ハイライトの整理（監査 R7）に合わせて §1.5・§3.4・§3.5・§3.6・§4.2・§4.4・§4.5・§5.4・§6.1・§6.6・§6.8・§6.9・§10・§11.1・§12.3・§13.5・§13.6・§13.9・§14.2・§14.3・§14.6・§15.2・§18 を更新（盤で指した手の行き先 `BoardInputRoute`、`BoardInteractionController` の `Mode`・`moveRequested`・手番のコールバックの削除、`PositionEditController`・`PositionEditCoordinator` を `PositionEditSession` に統合、`OperationPolicy` を `src/ui/controllers/` へ移動、ハイライトを層 `BoardHighlightLayer` ごとの値に、`setForcedPromotion()` の削除と定跡の手の `playUsiMove()`） |
| 2026-10-16 | 思考の表と棋譜解析の結果の表の行を値で持つようにしたのに合わせて §1.5・§7.8・§7.10・§9.6・§9.8・§9.9・§10.2・§11.2・§18.3・§18.4 を更新（`AbstractListModel`・`KifuAnalysisResultsDisplay` を削除。行は `ShogiInfoRecord`・`KifuAnalysisRow` の値、表の部品は `PvTableView`、指し手の書体の規則は `MoveFont`） |
| 2026-10-16 | 局面送りと編集のボタンを `QAction` の組で共有したのに合わせて §1.5・§11.2・§13.1・§18.3・§18.4 を更新（`KifuNavigationController` が局面送りの6つの `QAction`（`Step`・`action()`）を持ち、棋譜欄と評価値グラフのボタンを `bindButtons()` で結ぶ。`connectButtons()`・`RecordPane::setArrowButtonsEnabled()`・`setNavigationEnabled()`・`arrowButtonsEnabledChanged`・`EvaluationChartWidget::setNavigationEnabled()` を削除し、`UiStatePolicyManager` は `setStepActionsEnabled()` と `RecordPane::setKifuViewEnabled()` で切り替える。元に戻す〜貼り付けは標準ショートカット付きの `EditActions`（`src/widgets/`）にし、コメント欄と対局情報で使う） |
| 2026-10-16 | 駒のセットの表とドックの表（監査 R10-1・R10-2）に合わせて §1.5・§4.4・§9.8・§10.4・§10.5・§11.2・§12.5・§14.2・§14.5.2・§14.6・§14.7・§17.4・§18.3・§18.4 を更新（駒のセットの表 `PieceStyleCatalog`・外観の値 `AppearanceState` を足し、`AppSettings::availablePieceStyles()`・`BoardColorPresets::pieceStyleName()` を削除。ドックは `DockRegistry`（`ui/coordinators/dockregistry.h`）の表から作り・置き・状態を保存し、`DockCreationService`・`DockUiCoordinator`・`DockWidgets`・`DockLayoutManager::DockType`／`registerDock()` を削除。ドックの状態は全12個を `DockSettings::DockState` で保存。メニューウィンドウ・定跡ウィンドウはコントローラのコンストラクタで作る） |
| 2026-10-16 | CLI・自動化 API・MCP の引数を1つの表から扱うようにしたのに合わせて §1.3・§1.5・§1.8・§14.5.1・第18章を更新（引数の表の部品 `ParamSpec`・`OperationSpec`（`paramspec.h`）、自動化 API の表 `AutomationMethodSpecs`（`AutomationDispatcher` が呼ぶ前に検査し既定値を補う）、CLI の表 `CliCommandSpecs`（オプションの登録・使い方の文・JSON への変換）、表を JSON Schema で出す `shogiboardq-cli describe`） |
| 2026-10-16 | エラーの分類を1つの表にしたのに合わせて §1.3・§1.5・§14.5.1・第18章を更新（分類 `ErrorKind` と語（slug）・JSON-RPC のコードの表 `ErrorKinds`（`errorkinds.h`）を CLI の `CliOutput::fail()`・`failEvent()` と `AutomationError` で共有し、JSON-RPC のエラーに `error.data.slug` を付ける。場所と上限・分類を出す `shogiboardq-cli environment`） |
| 2026-10-16 | 設定の宣言の型（`BoundedSetting`・`StructSetting`・`ListSetting`・`StructListSetting`）と、使われていない API の削除（監査 3章・4章）に合わせて §1.5・§10・§11・§12.5・§17.5・第18章を更新（駒音・詰将棋・列幅・CSA の接続先の履歴の設定を宣言にし、`JishogiScoreDialogController` を `JishogiScoreDialog::showFor()` に、`ElideLabel` を省略表示だけに、`fitBoardToWidget()` の記述を `resizeEvent()` に直す） |
| 2026-10-16 | 局面集ファイルの1行の規則 `PositionCollectionFile`・最近使ったファイルの `RecentFileList`／`RecentFilesMenu`（監査 3章）と、棋譜の書き出しの共有部品 `KifuNodeReplay`・`UsenCodec`・`UsiPosition::commandFor()`・`KifExporter::appendHeaderLines()` に合わせて §1.5・§2.5・§8.9・§8.11・第18章を更新（`UsenToSfenConverter::decodeUsenMoves()`・`decodeUsenMovesStrict()` は `UsenCodec::decodeMoves()` に移した） |
| 2026-10-16 | 読み筋盤の値 `PvLine`、詰将棋を解く画面の状態の表と記録の移動、自動化 API の UI 操作の予約（監査 3章）に合わせて §1.5・§3.5・§6.1・§6.8・§10.5・§11.3・§14.5.1・第18章を更新（`PvBoardController` を削除し、読み筋の値 `PvLine`（`pvline.h`）と表示する手数を持つ `BoardViewerWidget` に。1関数だけの `PromotionFlow` を `PromoteDialog::ask()` にまとめて削除し、§6.8 を書き直し。`TsumePlayDialog` の `Mode` と `controlStates()` の表、挑戦・正答の記録は `TsumeGameSession`。応答の後の UI 操作は `AutomationInteractions::queue()` で予約して `ui.interaction` で結果を引き、マウス入力は `AutomationInput`、部品の読み書きは `AutomationWidgetAdapters` の表） |
| 2026-10-16 | `KifuPresentation` を kifu へ移し、`src/common` の見た目の部品を新しい層 `src/style` に分けたのに合わせて §1.5・§1.6・§3.1・§3.2・§11.2・§16.4・§17.1・第18章を更新（`KifuPresentation` は `src/kifu/kifupresentation.h`。日本語の指し手は `KifMoveText`、段の漢数字は `ShogiNotation`、英語表記で移動元を付けるかは KI2 と同じ判定（`Ki2MoveNotation::annotate()` の `sources`）。表示言語と表記の設定は services の `NotationStyle`（`notationstyle.h`）に置き、`ApplicationTranslations` が設定する。`applicationfonts`・`applicationstyle`・`applicationrendering`・`buttonstyles`・`tablestyles`・`movefont` は `src/style/`（analysis・network・navigation と models の間の層）、`tablemodelutils` は widgets、`jishogicalculator` は core、`tsumepositionutil.h` は analysis へ移動。`TsumePositionUtil::buildPositionWithMoves()` を削除） |
| 2026-10-16 | 定跡のデータを値型 `JosekiBook` にし、定跡手を局面の合法手から選ぶようにしたのに合わせて §1.5・§11.3・第18章を更新（`JosekiRepository`・`josekiioresult.h` を削除。`JosekiBook`（`src/kifu/josekibook.h`）は局面のキー `JosekiBook::positionKey()` から `JosekiPosition`（登録したときの SFEN・定跡手）を引く map 1つで、最後の定跡手を消すと局面も消える。読み書きは `JosekiBookFile::load()`・`save()`、マージで登録した印は `JosekiMoveKey`（`QSet`）。`JosekiMoveInputWidget` は局面の合法手を棋譜の表記で並べた一覧、`JosekiMoveDialog` の受け渡しは `setEntry()`・`entry()`。テストは `tst_joseki_book`） |
| 2026-10-16 | エンジンの起動の失敗を非同期だけで知らせ、枠のエンジンをリースで持つようにしたのに合わせて §3.4・§6.1・§6.2・§6.3・§6.9・§7.2・§7.5・§7.9・§9.3・§9.4・§9.6・§9.10・§12.3・§14.3・§15.4・第18章を更新（`UsiEngineSession::startAsync()`・`probeAsync()`・`Usi::startEngine()`・`MateOracle::start()` などは値を返さず、失敗は戻った後に `errorOccurred` で届く。`EngineLifecycleManager::createEngine()`・`destroyEngine()` を `acquire()` と move-only の `EngineLease` に置き換え、枠を取り上げた前の持ち主には `engineRevoked` で知らせる。`AnalysisSession::stop()` は自分のエンジンだけを手放し、「新規」は `GameSession::Deps::engines` の `destroyEngines(false)` で全部止める） |
| 2026-10-16 | 分岐ツリーの変更の知らせを型付きにし、図を `BranchTreeView`・`BranchNodeItem` に作り直したのに合わせて §1.5・§1.8・§3.5・§4.4・§4.5・§6.9・§8.2・§8.3・§8.6・§8.7・§10.2〜§10.4・§11.1・§11.2・§11.5・§13.1・§13.3・§16.2・第18章を更新（`KifuBranchTree::treeChanged` を `nodeAppended`・`childrenReordered`・`subtreeRemoved`・`reset` に分け、一括更新は知らせを遅らせて順に出す。`*Quiet` の関数・`newestNode()` を削除し、`addMove`・`addTerminalMove`・`findByPlyOnMainLine`・`findBySfen` はテスト用の `TestTree`（`tests/branchtree_test_util.h`）に移した。ノードは子を `std::unique_ptr` で所有する。`BranchTreeManager` を削除し、図はツリーの知らせを自分で受けて、外とはノード ID でやり取りする（`KifuNavigationController::selectBranchTreeNode(nodeId)`・`BranchTreeEditController::onNodeContextMenuAboutToShow(nodeId, menu)`）） |
| 2026-10-16 | 盤の位置を値の型 `BoardGeometry` に、対局者カードを `PlayerCard` にしたのに合わせて §1.5・§11.1・§11.5・§12.6・第18章を更新（`ShogiViewLayout`（`shogiviewlayout.h/.cpp`）を削除し、盤・マス・駒台のセル・座標の文字・カードの位置を `BoardGeometry::Params` から1度だけ計算してウィジェット座標で持つ。ShogiView は `boardGeometry()` で返し、`rebuildGeometry()` で作り直す。`calculateSquareRectangleBasedOnBoardState()`・`cachedFieldRect()`・マスの矩形のキャッシュ・`setFieldSize()`（`fieldSize` は読み出し専用）・`updateBoardSize()`・`setStandGapCols()` を削除。`BoardChromeWidget` は `setBoardLayout()` を `setBoardGeometry()` に置き換え、名前・時計・札の関数（`setBlackPlayerName()`・`setBlackClockText()`・`blackNameLabel()`・`turnBadge()`・`visibleCardRect()` など）を `card(Turn)` が返す `PlayerCard` の `setName()`・`setClockText()`・`nameLabel()`・`clockLabel()`・`turnBadge()` に移した） |
| 2026-10-23 | 動作状態に持ち主を付けた（監査 R1）のに合わせて §1.5・§3.4・§4.2・§6.2・第14章を更新（`AppState` を廃止して合成ルートが `AppActivityState` を持ち、部品は `AppActivityState*` を受け取る。状態を変えるのは `begin()` が返す `ActivityLease` を持つ部品だけで、別の部品が別の動作を始めると前の持ち主に `revoked` が届く。局面編集は待機中だけ始め、取り上げられたら編集した局面で編集を終える） |
| 2026-10-23 | 定跡の状態の持ち主を整理した（監査 R2）のに合わせて §1.5・§10.3・§11.3・第18章を更新（定跡の表示・「盤の手を登録」は `JosekiWindowController` の `QAction`、「盤に定跡手を表示」はメニューの `QAction` を正本にし、定跡ウィンドウ・盤の矢印（`CandidateArrowPresenter`）・盤の手の登録（`JosekiRegistrationController::recordBoardMove`）はそれを読む。前回のファイルと履歴の復元・遅延読込は `JosekiBookSession`（`restore`・`startDeferredLoad`・`lastFilePath`）が持ち、定跡を変える関数は `canEdit()` でなければ何もしない。棋譜からのマージは表示中の手順・棋譜ファイルの本譜（`RecordLine`）を `JosekiMergeDialog` に渡し、`importMoves` で登録して保存しない。「登録済」は定跡に手があるか。`JosekiMergeEntries`・`KifuMergeEntry`・`JosekiMoveKey`・マージの印を削除） |
| 2026-10-23 | 棋譜の表記を値から作るようにした（監査 R3 の段階1）のに合わせて §9.6・第18章を更新（`KifuPresentation::entryLabel(RecordEntry, 指す前の局面)`・`numberedLabel`・`bookLabel` を足し、表示の文字列から手数・分岐の印・終局語を正規表現で読み戻す `label`・`status` を削除。`RecordEntry::displayText` は棋譜の表記だけにし、棋譜解析は表示の文字列を書き戻さない（結果の行は棋譜の表記・分岐の有無・定跡かを値で持ち、表のモデルが表示のたびに作る）。分岐ツリーの図の色は `RecordEntry::mover` で決める） |
| 2026-10-23 | 読み筋を値 `PvText`（`src/core/pvtext.h`）で受け渡すようにした（監査 R3 の段階2）のに合わせて §1.5・§3.1・§7.6〜7.8・§9.6・§9.9・第18章を更新（`PvText::play` が局面の上で1回だけ指し、表記は `KifuPresentation::pv`・`pvMove` が作る。思考の表の行・棋譜解析の結果・読み筋盤・詰将棋の正解手順は同じ値を使い、`PvNotationFormatter`・`TsumeshogiKanjiBuilder` と、文字列の `pv(sfen, usi, 漢字)`・`PvBoardDialog::setKanjiPv` を削除。思考の表と棋譜解析の結果の表の表示の覚え方は `NotationTextCache` 1つにした） |
| 2026-10-23 | 局面の検査を core の `PositionValidator`（`src/core/positionvalidator.h`）に集めた（監査 R4 の段階2）のに合わせて §1.5・§6.4・第18章を更新（駒の数・駒台の玉・玉の重複と有無・手番でない側への王手を1か所で見る。`SfenValidationService` は結果を値と JSON にするだけ、合法手だけを指すのは `EngineMoveValidator::applyIfLegal`、対局の開始は `GameStartOptionsBuilder::validatePosition`（旧 `validateKings`）。詰将棋問題一覧の局面の識別子・読み込みの検査・詰み手順の確認（`TsumeCollection::positionId`・`parse`・`validMateLine`）も core で行い、Hayanagi は詰み探索だけに使う。CLI の `resolvePosition` は手を1回だけ指す。USI の指し手の正規表現2つは `UsiMove::isExact` にした） |
| 2026-10-23 | 入力中の編集の確定と未保存の判定を文書に一本化した（監査 R6）のに合わせて §4・§10・§11・第18章を更新（対局情報欄の「対局情報更新」ボタン・`GameInfoPane::applyChanges`・`gameInfoUpdated`・`GameInfoEditModel` の反映済みの内容（`m_applied`・`markApplied`・`isDirty`）を削除。盤の対局者名は `KifuDocument::headerEdited` で合わせる。`KifuDocument::Hooks` は `commitPendingEdits`・`hasPendingEdits` の2つにし、合成ルートが対局情報欄とコメント欄をまとめて登録する。対局情報を読むだけ（`header()`）では入力中のセルを確定しない） |
| 2026-10-23 | 文書の置き換えを1つの知らせにした（監査 R7）のに合わせて §6・§9・§10・§14・第18章を更新（`KifuDocument::replaced` を受けて評価値グラフ・エンジンの表示が自分で消える。`SessionResetCoordinator::clearBeforeKifuLoad`・`KifuFileController::Deps::clearUiBeforeKifuLoad`・局面編集の開始で評価値グラフを消す配線を削除。連続対局の次局と通信対局の開始も `prepareGameStart()` を通る） |
| 2026-10-23 | 対局で指すエンジン1台を `MatchEngineSeat`（`src/game/matchengineseat.h`）にまとめた（監査 R8 の前半）のに合わせて §1・§6・§7・§12・第18章を更新（人間対エンジン・エンジン同士の Strategy と通信対局が共有し、終局の知らせは `finish()` の1通り。`EngineLifecycleManager` はリース・取り上げの知らせ・表示の消去だけにし、手番・時計・投了などの中継（`engineFor`・`startEngine`・`notifyGameOver`・`disconnectArbiterSignals`・`engineResigned`・`engineDeclaredWin`・`engineError`・`slotFor`）を削除。`CsaEngineController` を削除。対局時計の `ClockTimeSource` は司令塔が持つ。人間が先に指した後もエンジンの初期化を待つ間は時計を止める） |
| 2026-10-23 | 探索の切り替えを `UsiEngineSession::search` にまとめた（監査 R8 の後半・U5）のに合わせて §7・§9 を更新（最後の依頼だけを行い、探索中なら stop で止めて結果と info を捨ててから始める。空の局面は受け付けない。`UsiMatchHandler` の先読み停止待ち（`PonderStop`）と `AnalysisSession` の `StoppingSearch`・`RestartQueued`・再開のタイマーを削除。`stop()` は最後の依頼に効き、`cancelSearch()` を足した。`RecordLine::usiPosition`・`ConsiderationPositionResolver::resolve` は `std::optional` を返す） |
| 2026-10-23 | CLI・自動化 API・MCP が共有する GUI 非依存の部品を `src/headless/` に分けた（監査 R9 の段階1）のに合わせて §1.5・§14・第18章を更新（引数の表・エラーの分類・変換・エンジンの実行器。core〜analysis だけを使う規則を層の検査に足した。JSON-RPC のコードは `errorkinds.h` に移した。書き出し先の検査を `OutputPath::check` 1つにし、出力先がディレクトリのときは CLI も `invalid_argument`。`Failure` に対処 `hint` を足した） |
| 2026-10-23 | CLI の引数名を MCP のツールに揃え、MCP のスキーマを C++ の表から作るようにした（監査 R9 の段階2）のに合わせて §14・第18章を更新（`convert-kifu` の `input_path`・`output_path`、`render-board` の `output_path`、`generate-tsume` の `max_attack_pieces`・`max_defend_pieces`・`add_remaining_to_defender_hand`・`allow_final_move_alternatives`、`verify-tsume` の `timeout_seconds`。旧名は `ParamSpec::alias`・`aliasFlag` で受け付ける。既定値が true の真偽値は `--no-<名前>`。全引数を `--params-json` で渡せる。指し手は `ParamSpec::pattern` で検査。MCP は `specs.json`（`describe` の出力）からスキーマを作り、`--params-json` で渡す） |
| 2026-10-23 | CLI に棋譜全体の解析 `analyze-kifu` を足した（監査 R9 の段階3）のに合わせて §14・第18章を更新（`EngineAnalysisRunner` は局面の列を1つのエンジンで順に解析する。MCP の `analyze_kifu` は1つのジョブ） |
| 2026-10-23 | ダイアログの大きさの保存を `DialogFontScale::Options::size` に揃え、`SettingsFormBinding` に小数・ラジオの組・2択を足した（監査 R10 の1つ目）のに合わせて §11・§13 を更新（15のダイアログのデストラクタ・`done`・`closeEvent` の保存を消した。詰将棋を解く画面・問題一覧の大きさは構造体の設定から `TsumeshogiSettings::playDialogSize`・`collectionDialogSize` に分けた（キーは同じ）。CSA 通信対局・定跡の展開・登録・マージのダイアログの入力欄は表で読み書きする。文字の欄は前後の空白を除いて保存し、コンボは範囲外の位置を端に寄せる） |
| 2026-10-23 | 画面部品の名残を直した（監査 R10 の2〜4つ目）のに合わせて §11・§13・第18章を更新（エンジン登録の画面の一覧はハンドラの一覧（正本）を `enginesChanged` で作り直す。盤の18色の設定のキー・表示名・ボタン名・透明・分類は `BoardColors::fields()` の表1つにし、`settingskeys.h` の色のキー・配色ダイアログの18行・外観の見本の「4番目以降」を消した。棋譜欄は `RecordPaneAppearanceManager` を廃し、見た目の値 `RecordPane::Appearance` と `applyAppearance()` の1か所にした（列は `KifuRecordListModel::Column`。モデルの付け替えの Connection の名残を消した）） |
| 2026-10-23 | 通信ログのパネルと評価値グラフの設定を整理した（監査 R10 の5・6つ目）のに合わせて §11・§13・第18章を更新（USI・CSA の通信ログは共通の基底 `LogPanel`（`src/widgets/logpanel.h`）にし、CSA の通信ログにも折り返し・最新へを足した（`NetworkSettings::csaLogWrapLines`）。`EvaluationChartConfigurator` を廃し、設定の値 `EvaluationChartSettings`（`AnalysisSettings::evalChart`。キーは同じ）・軸の計算 `EvaluationChartRange`・ダイアログ `EvaluationChartSettingsDialog`（dialogs。`DialogLauncher` が開く）に分けた。`EvaluationChartWidget` の使われていない get/set 11本・2つのシグナル・中身のない `setFloating` を消した） |
| 2026-10-23 | 棋譜解析で解析した手順をノード ID で覚えるようにした（監査 U3）のに合わせて §9・§10・§11・§18 を更新（`AnalysisRequest::lineEndNodeId`、`KifuNavigationController::goToPlyOnLine()`（`goToLine()` を置き換え）、`KifuBranchTree::nodeOnLine()`、`EvaluationSeries::analysisLineEnd()`・`analysisLineName()`。解析の後に分岐を足す・本譜にする・並べ替えても、結果の行とグラフの点は解析した手順へ移る）。読み筋盤を開く処理は `PvBoardController::showPvBoard()` 1つにし（対局者名は対局情報）、`AnalysisResultHandler` は `KifuAnalysisRowPresenter` に改名して表の行を作るだけにした（候補手の「同　」は `KifMoveText` で作る）） |
| 2026-10-23 | 盤の手の行き先の規則を `OperationPolicy::boardInput()`（`BoardInput{None, Edit, Variation, Game, CsaServer}`）の1か所にした（監査3章・U7）のに合わせて §6・§15 を更新（`BoardMoveController` の2つの switch と `canPlayInGame` をやめ、待機中の手もクリックを `UsiMove` にしてから `BranchTreeEditController::recordMove()` で記録する。`recordBoardMove(QPoint&, QPoint&)`・`canRecordBoardMove()`（`canEdit()` と同じ）を削除。終了処理は `OperationPolicy` を破棄せず `disable()` にする） |
| 2026-10-23 | 対局者ごとの値を手番で引く形にした（監査3章）のに合わせて §3・§5・§6 を更新（`MatchPlayers` の6欄を `std::array<MatchPlayers::Seat, 2>`（`seat(Turn)`）に、`MatchStartOptions` の `enginePath1/2`・`josekiOptions[2]` を `std::array<EngineSeat, 2>`（`engine(Turn)`。パスと定跡の条件）にした。連続対局の手番の入れ替えは `MatchStartOptions::swapSides()`・`TimeControl::swapSides()` の2つ） |
| 2026-10-23 | 入玉宣言の判定を core にまとめた（監査3章）のに合わせて第18章を更新（`JishogiCalculator::judge()` が `Rule{Points24, Points27}` で `Verdict{NotDeclarable, ShortOfPoints, Draw, Win}` を返し、点数の閾値は `winningPoints()`・`requiredPoints()` だけで決める。`result24`・`result27`（core で訳語を返していた）を削除。`NyugyokuJudgement` は文言だけを作り、持将棋ルールは `std::optional<JishogiCalculator::Rule>`（「なし」は nullopt）で受ける） |
| 2026-10-23 | 時間の型の名残を消した（監査3章）のに合わせて §7・§12 を更新（`UsiTimingParams`（`UsiGoTimeInput` の一部の写し）を削除し、`FixedTimeSource` と `CsaGameProgress::engineTiming()` は `UsiGoTimeInput` を直接使う。通信対局の `snapshot()` は `FixedTimeSource` を変換に使わない） |
| 2026-10-23 | 人間の考慮時間は対局時計の値を正本にした（監査3章）のに合わせて §6 を更新（人間対人間だけが `QElapsedTimer` で測って時計を上書きしていたのをやめ、`MatchStrategyHost::recordConsiderationTime`・`GameModeStrategy::armTurnTimerIfNeeded`・`disarmTurnTimer` を削除した。待ったは時計の `undo()` だけで戻す） |
| 2026-10-23 | 局面編集の規則を対局の盤から分けた（監査3章）のに合わせて §6・§13 を更新（`ShogiGameController::editPosition`・`switchPiecePromotionStatusOnRightClick` と game の `PieceMoveRules` を削除し、board の `PositionEditRules`（`apply()`・`canMove()`）にした。必成は `ShogiBoard` が `PieceRules::isDeadSquare` で行うので `shouldAutoPromote` と `updateBoardAndPieceStand` の `promote` 引数を消した。右クリックの成・不成は盤の `promoteOrDemotePiece()` を直接呼ぶ） |
| 2026-10-23 | 対局中に要る値だけを持つようにした（監査3章）のに合わせて §6 を更新（`MatchGameOverState`（テストだけが読む `hasLast`・`moveAppended`・`when`）を廃し、`MatchCoordinator::gameEnd()`（`std::optional<GameEndInfo>`）にした。`clearGameOverState()` は `clearGameEnd()` に改名。`MatchSessionState` は開始の手順を持たず、書くだけだった `MatchStartOptions::resumeFromBreakOff` を削除。再開は中断までの手順の最後の局面から盤を作る） |
| 2026-10-23 | 登録エンジンの扱いを1つにした（監査3章）のに合わせて §7・§11・第18章を更新（`EngineEntry` と一覧の検索を値型 `RegisteredEngines`（`src/services/registeredengines.h`。`load()`・`findByName()`・`findByPath()`・`indexOfName()`・`indexOfPath()`）にし、`EngineSelectionSettings` は機能ごとの選択の保存だけにした（`loadEngines`・`indexOfName`・`indexOfPath`・`pathForName`・`nameForPath` を削除。`EngineSelectionSettings` と `EngineProfileStore` が include し合わない）。エンジンが報告したオプションは `UsiLineParser::parseOption()` が直接 `EngineOption` にし、`UsiOptionDeclaration` を削除した） |
| 2026-10-23 | 「成れた手か」の判定と KI2 の表記を1つにした（監査3章）のに合わせて §5・§8 を更新（`KifMoveText::couldPromote` は `PieceRules::couldPromote` を使い、`Ki2MoveNotation::Annotation::canPromote` を削除した。`Ki2MoveNotation::format` は `KifMoveText::format`（`Notes::withoutSource`・`dropMarkFromModifier`）で文字列を作る） |
| 2026-10-23 | USEN の符号を `UsiMove` で受け渡すようにした（監査3章）のに合わせて §8 を更新（`UsenCodec::encodeMove(UsiMove)`・`decodeMove()` は `std::optional<UsiMove>`、手順は `decodeLines()` が "~" で1回だけ分けて `UsenLine` の列にする。`decodeMoves`・`UsenDecodeResult`・`UsenToSfenConverter::parseUsenString`（"~0." で組み直していた）を削除） |
| 2026-10-23 | `ShogiBoard` の公開を絞った（監査3章）のに合わせて §5 を更新（局面を変えるのは置き換え・指し手・局面編集の3つの操作だけにし、駒台の増減・駒の移動の部品を非公開にした。src から呼ばれず局面を変えても知らせない `flipSides()` を削除） |
| 2026-10-23 | CSA の文字コードの判別をほかの形式と同じにした（監査3章）のに合わせて §8 を更新（宣言の無い CSA は `KifReader::decodeAuto()`（BOM・UTF-8・CP932・EUC-JP）で判別する。旧名の `KifReader::readLinesAuto` を削除） |
| 2026-10-23 | 盤の拡大・縮小を1つの操作と1つの知らせにした（監査3章）のに合わせて §11 を更新（Ctrl+ホイールは `ShogiView::wheelEvent()` だけで扱い、`MainWindowAppearanceController`・`BoardViewerWidget` の横取りの `eventFilter` をやめた。`enlargeBoard`・`reduceBoard` の `emitSignal` 引数と `BoardViewerWidget::boardResized` を削除し、拡大・縮小は常に `fieldSizeChanged`。`boardTransformAboutToChange` は変えた後の `boardTransformed` にした） |
| 2026-10-23 | 駒箱の位置を `BoardGeometry` で求めるようにした（監査3章）のに合わせて §11 を更新（`BoardGeometry::pieceBox(cardHeight, areaHeight)`。`ShogiView::pieceBoxRect()` は対局者カードの位置・表示状態を読まない） |
| 2026-10-23 | 詰将棋問題一覧のプレビュー（`TsumePositionPreview`）を盤と同じ部品で描くようにした（監査3章・U8）。局面は core の `Position`、配置は `BoardGeometry`、木肌は `BoardStaticLayer`（駒台の木目の設定も効く）、持ち駒は `PiecePainter::drawStack` |
| 2026-10-23 | 詰将棋問題一覧のプレビューの持ち駒を読みやすくした。`BoardGeometry::Params` に駒台の大きさ（`standColumns`・`standRows`。盤は2列4段）を足し、プレビューは幅1.8マス・7段の駒台に持っている駒だけを1列に並べて枚数を駒の横に書く（無ければ「なし」）。周りはカードの地のまま、マスは24px |
| 2026-10-23 | 詰みの評価値の表記を1つにした。models の `ScoreText`（`mateIn(手数)` は「3手詰」、`mateUnknown()` は「詰み」）を思考の表・検討の表・棋譜解析の結果の表・評価値グラフが使う（`ShogiEngineThinkingModel::mateScoreText` を削除）。評価値グラフのツールチップは「先手勝ち・3手詰」「先手勝ち・詰み」 |
| 2026-10-23 | 解析結果の表と検討タブの名残を直した（監査3章）のに合わせて §9・§11 を更新（`AnalysisResultsPanel` は解析の進みを `RunState{Idle, Running, Stopped, Completed}` 1つで持ち、`setStopButtonEnabled`・`showAnalysisComplete` を `finishAnalysis(completed)` にした（中止を書いてから完了で上書きしない）。検討タブの中身は QWidget のパネルなので `ConsiderationTabManager` を `ConsiderationPanel`（`considerationpanel.h`）に改名し、呼ばれない `setSettings` を削除。検討時間と候補手の数の範囲と既定値は `AnalysisSettings::considerationByoyomiSec`・`considerationMultiPV`（`BoundedSetting`）の1か所。指し手の書体の判定は `MoveFont::font` に寄せた（分岐ツリー・エンジン情報・盤の段・詰将棋のプレビュー）） |
| 2026-10-23 | 定跡の予想応手の番兵をやめた（監査3章）のに合わせて §8・§11 を更新（`JosekiMove::nextMove` は `std::optional<QString>`（無ければ nullopt。ファイルの "none" は読み書きでだけ扱う）、予想応手を変えない更新は `JosekiBook::updateMove(..., NextMoveUpdate::Keep)`。定跡の表の手は `KifuPresentation::move` で書き、指した後の局面は行を入れ替えたときに1回だけ求める） |
| 2026-10-23 | ダイアログに置いていた規則を移した（監査3章）のに合わせて §9・§11・§12 を更新（CSA のパスワード欄の組み立ては `CsaClient::loginPassword()`、接続履歴は `RecentList<T>`（`RecentFileList` はその文字列版）。詰将棋問題一覧の判定エンジンは名前でなく、登録時に報告したオプションで `TsumeMateEngine::canVerifyShortestMate()` が決める。`KifuAnalysisDialog` は範囲と思考時間を `options()`（`AnalysisRequest::Options`）で返し、`initPosition`・`startPly`・`endPly`・`byoyomiSec` を削除） |
| 2026-10-23 | 棋譜ファイルの選択を形式の表から作るようにした（監査3章）のに合わせて §8・§11 を更新（`KifuFormats::readableSuffixes()`・`isReadableFile()`、開くダイアログの絞り込みは widgets の `KifuFileFilter::forOpening()`。棋譜を開く・定跡に棋譜から登録する・定跡の一括取り込みの3つで同じ絞り込み） |
| 2026-10-23 | 盤の対局者名を1つの経路で決めるようにした（監査3章）のに合わせて §3・§6・§8・§10 を更新（`PlayerInfoPresenter` は文書と動作状態の知らせを自分で受けて `refresh()` で求め直す。`showPlayers`・`showMatchPlayers`・`syncBoardNamesWithGameInfo`、`GameSession::Deps::playerInfo`、合成ルートの2つの接続を削除） |
| 2026-10-23 | 合成ルートから判断を除いた（監査3章）のに合わせて §6・§8・§10・§14 を更新（`MainWindowComposer::isHumanTurnNow`・`showConsiderationArrows`・`commitPendingEdits`・`hasPendingEdits` とラムダ2つを削除。定跡ウィンドウは `OperationPolicy*`、矢印は `const ConsiderationSettings*` を受け、文書は `addPendingEditor()` で画面ごとのフックを、棋譜の移動は `addLeaveGuard()` で部品ごとの確認を受ける。待った・投了を出すかは `MatchCoordinator::hasHumanPlayer()`） |
| 2026-10-23 | CLI・自動化 API の操作の表と実装を1つにした（監査3章・U9）のに合わせて §14 を更新（CLI は (名前, 実装, 出力の種類) を1行で登録し、`CliCommands::run()` が引数を検査してから検査済みの JSON をコマンドに渡す（`CliArgs::parse` を削除）。`AutomationInteractions::queue()` は予約の時点でも `check` を走らせ、メソッドの予約前の同じ検査を消した。`dock.configure` は操作名を `DockOperation` にしてから振り分ける。指し手の JSON は `headless/recordjson` の `RecordJson::entry`・`moves` で CLI の `convert-kifu` と `kifu.get` が共有する。`kifu.get` の `format=moves` の `total_plies` もほかの形式と同じく終局の行を1手に数える） |
| 2026-10-23 | 通信対局の状態を1つの正本にした（監査3章）のに合わせて §12 を更新（`CsaGameCoordinator::GameState` は持たずに、接続の段階を `CsaClient::ConnectionState` から、対局中・終局後・失敗を司令塔の段階 `Phase` から求める（`setGameState` を削除）。接続を始められなかったときは接続中のまま残らず `Error`。`m_playerType`・`m_thinkingMarginMs`（開始の設定の写し）と手番の写し `m_turnSide` を削除し、手番は `CsaGameProgress::sideToMove()` で求める） |
| 2026-10-23 | 設定の名残を片づけた（監査3章）のに合わせて §4・§19 を更新（範囲のある設定は `BoundedSetting` で宣言し、読む側の `qBound` と画面ごとの範囲の定数を消した。`Setting`・`SettingField` はキーの写しを持ち、グループ名だけ違う組は宣言を返す関数から作る。`UiNotificationService` は `ui/presenters/` の `NotificationPresenter`、`ScreenshotService`・`DebugScreenshotShortcut` は `ui/controllers/` へ移し、`AppSettings::loadWindowSize`・`saveWindowAndBoard` を削除） |
| 2026-10-23 | 名前を役割に合わせた（監査3章）のに合わせて §6・§8・§10・§15・§17・§19 を更新（`KifuLoadCoordinator` を kifu の `KifuLoader` に、`KifuSaveCoordinator` を dialogs の `KifuSaveDialogs` にし、`AboutCoordinator` を削除。未保存の確認は棋譜と定跡で `UnsavedChangesPrompt::ask()`。`LanguageController` は言語の `QActionGroup` の data で言語を受ける） |
| 2026-10-23 | 小さな修正と使われていないコードの削除（監査4章）に合わせて §6・§8・§9・§12・§14 を更新（`NotationUtils`・`ConsiderationPositionResolver`（`KifuNavigationState::currentUsiPosition()` に）・`CliPosition`・`ShogiGameController::validateAndMove`・`MatchCoordinator::clock`・`ErrorBus::postError` などを削除。矢印の寸法は `ArrowMetrics`、定跡の取り込みの勝敗は `RecordEntry::winner()`、手番の印は `ShogiNotation::isTurnMark`。詰将棋のワーカーは止めるときに待たない。棋譜解析の表の詰みは「3手詰」） |
| 2026-10-23 | 監査4章で残した名残を片づけたのに合わせて §8・§9・§16・第18章を更新（中身が1行だけの `KifToSfenConverter`・`Ki2ToSfenConverter` を削除し、KIF・KI2 は `KifTextParser::parseKif()`・`parseKi2()`。テストだけが使っていた `ShogiEngineThinkingModel::appendRow`・`MenuButtonWidget::dragStarted` を削除。QObject でないクラス・名前空間の文言は `Q_DECLARE_TR_FUNCTIONS`・`QCoreApplication::translate` で自分の文脈にした（§16.8）。詰将棋の生成は終わるときに件数の内訳をログに出す） |
| 2026-10-29 | 置き場所と名前を責務に合わせた（監査 2026-10-29 の4章）のに合わせて §1.5・§1.6・§3.1・§3.2・§6・§8・§10・§13・§14・第18章・付録を更新（navigation 層をなくして `KifuNavigationController` を `ui/controllers/` へ。`ui/coordinators/` には `CsaGameUiController`・`CommentController` だけを残し、`KifuFileController`・`DialogLauncher` は `ui/controllers/`、`UiStatePolicyManager`・`OperationPolicy` は `ui/policy/`、`DockRegistry`・`DockLayoutManager` は `ui/docks/` へ。エンジンの枠を engine の `EngineSlots` に改名。SFEN の検査を core の `SfenValidator`（JSON は headless の `SfenValidationJson`）に、局面集ファイルを kifu に。盤面画像 `BoardImageRenderer` を cli へ、自動化 API の接続先を headless の `AutomationEndpoint` へ。自動化 API のメソッドを名前空間ごとのファイルに分け直した。`MenuWindow` を widgets へ移し、独立ウィンドウの名残（`menuWindowSize` など）を消した。`KifReader`→`KifuTextDecoder`、`JkfMoveParser`→`JkfCodec`、`BoardImageExporter`→`WidgetImageExporter`（`ui/controllers/`）、`startgamedatabridge.h`→`startgamedialogdata.h`。司令塔だけが使う型を `matchcoordinator.h` にまとめた） |
| 2026-10-30 | 通信対局の流れをローカル対局と同じ仕組みにした（監査 2026-10-29 の T1）のに合わせて §1.5・§1.6・§6.1〜§6.5・§6.7・§6.9・§8.5・§8.9・§10.2・§10.4・§10.5・§12.1・§12.3・§12.4・§12.8・§14.4・§15.1・§15.5・付録を更新（`CsaGameCoordinator` も `setRecordSink()` で棋譜の受け手 `GameSession` を受け取り、開始で `MatchRecordSink::beginRecord()`、着手と終局で `appendRecord()`、終局で `finishRecord()` を呼ぶ。動作状態 `DuringCsaGame` も司令塔が持ち、シグナル `recordEntryReady` と `GameSession` の `onCsa*` をなくした。ローカル対局の終局も `MatchCoordinator` が `finishRecord()` を呼ぶ。評価値・エラー・通信ログ・盤の手の接続を `CsaGameUiController` から合成ルートの `connectGame()` へ移した。時間の決まりを `MatchStartOptions::time` に入れ、`MatchCoordinator::start()` が盤の手番で時計に入れる（`TimeControlUtil`・`matchtimesettings.h`・`MatchStartOptions::sfenStart` を削除）） |
| 2026-10-30 | 棋譜解析の実行と局面の列の実行器を1つにした（監査 2026-10-29 の T2）のに合わせて §1.5・§7.5・§7.7・§7.11・§9.1〜§9.3・§9.6・§9.7・§9.10・§10.3・付録を更新（棋譜解析の実行は analysis の `KifuAnalysisSession`（エンジンと動作状態のリース）に移し、`KifuAnalysisController` は画面だけにした。GUI の棋譜解析と CLI の analyze・analyze-kifu は analysis の `EngineAnalysisRunner`（借りた `UsiEngineSession` を使う。候補手の数と bestmove を待つ上限は依頼で決める）を共有し、送る局面は `RecordLine::usiPositions()` で作る。`AnalysisJob` を消し、`EngineAnalysisRunner` を headless から analysis へ移した。検討中の局面送りも開始局面からの手順にし、詰み探索の手番合わせは `MateSearchPosition`（`Position` で合わせる）にして `TsumePositionUtil` を消した） |
| 2026-10-30 | 盤と指し手の部品の責務を分けた（監査 2026-10-29 の T3）のに合わせて §1.5・§1.6・§3.1・§3.2・§3.3・§3.5・§4.1・§4.2・§4.5・§5.2・§5.4・§6.1〜§6.3・§6.6〜§6.9・§6.11・§7.1・§8.9・§8.11・§10.2〜§10.4・§10.6・§12.3・§12.6・§12.8・§13.5・§13.6・§14.2〜§14.4・§15.2・§15.5・§18.3・§18.4 を更新（`ShogiGameController` を `GameBoard` に改名し、盤のクリックを手にする処理と成りの尋ね方を board の `BoardInteractionController::moveFromClick()`・`setPromotionChooser()` へ移して詰将棋を解く画面と共有した（`prepareMove`・`endDragSignal` を削除。ドラッグは盤の操作が行き先から戻った後に終える）。盤と手番だけを使う部品は `ShogiBoard` を受け取る。棋譜の1行の組み立てを kifu の `MoveRecord::play()` に1つにして棋譜の読み込みと対局の着手で使う。局面編集の操作を board の `PositionEditRules`（`Position` を変える関数 `moved`・`cycled`・`cleared`）へ移し、`ShogiBoard` は局面の包みと、変わった所だけを知らせる `replacePosition()` だけにした（`applyUsiMove`・`updateBoardAndPieceStand`・`promoteOrDemotePiece`・`resetGameBoard`・`setPieceAt` を削除）） |
| 2026-10-30 | 対局情報の規則に持ち主を置いた（監査 2026-10-29 の T4）のに合わせて §1.5・§3.4・§5.6・§5.7・§8.9・§10.2・第18章を更新（`KifuExportMetadataBuilder` をやめ、対局者の見出し・手合割の値は kifu の `GameInfo`（`playerKey`・`playerSide`・`playerName`・`usesHandicapNames`・`handicapLabel`・`isHandicap`）に。平手・駒落ちの判定は core の `Handicaps::of`・`ofStart`・`isHirate` にまとめ、`SfenUtils::isHirateStart`・`Handicaps::bySfen`・`byBoard` を削除。「無制限」は `TimeControlText` が書き、読む（`kUnlimited`・`Parsed::unlimited`）。対局情報の見出しは `GameInfoKeys` に `QT_TRANSLATE_NOOP` で持ち、`KifuPresentation::infoKey` はその表 `kTranslated` を引く。書き出しの文脈 `KifuExportMetadata` から対局者 `players` を外し、CSA の `N+`・`N-` も対局情報だけから書く） |
| 2026-10-30 | 定跡ウィンドウをドックのパネルにした（監査 2026-10-29 の T5）のに合わせて §1.5・§10.3・§11.3・第18章を更新（`JosekiWindow`・`JosekiTableView` は widgets、`JosekiTableModel` は models、`JosekiFileController`・`JosekiEditController`・`JosekiMergeController` は ui/controllers へ。ウィンドウは操作を意図のシグナルで知らせるだけにし、受けてダイアログを出すのは新しい `JosekiBookController`（3つのコントローラを持ち、ドロップの振り分け・閉じるときの確認・ドックの題名の未保存の印も受け持つ。「現在の棋譜から」は表示中の手順を直接渡す）。「棋譜に展開...」の条件のダイアログは `JosekiWindowController` が出す。履歴・前回のファイル・自動読込の保存は `JosekiBookSession`（`restoreSaved`・`autoLoadEnabled`）。`josekiWindowSize` を削除し、列幅は利用者がドラッグしたときに保存する。導いた予想応手は表のモデルが作る） |
| 2026-10-30 | 盤の矢印を出すかの正本を1つにした（監査 2026-10-29 の T6）のに合わせて §1.5・§7.4・§7.5・§7.7・§9.5・§10.2〜§10.4・§11.2・§12.5・§14.2・§15.4・付録を更新（手番側・先読み側・検討・定跡手の4つの切り替えは ui の `BoardArrowActions` の checkable な `QAction`（設定の復元と保存もここ。検討の矢印も `AnalysisSettings::considerationArrowsVisible` に保存する）。思考ドック・検討タブ・定跡ウィンドウのチェックと「表示」メニューはそれに結び、`CandidateArrowPresenter` はそれだけを読む。対局の矢印は E1・E2 の思考の表の最新の最善の読み筋から作り、探索中か・先読みかはプロトコルの状態（`isSearching()`・`searchKind()`）、先読みの予想手は読み筋の局面に至った手で決める。`UsiProtocolHandler::SearchCandidate`・`Usi::searchCandidate`・`searchCandidateChanged`・`ConsiderationSettings::showArrows`・`ThinkingPanel::arrowSettingsChanged` を削除） |
| 2026-10-30 | 外観と駒音の置き場所と外観の持ち主を整理した（監査 2026-10-29 の T7）のに合わせて §1.5・§1.6・§12.5・付録を更新（外観の部品 `BoardAppearance`・`AppearanceState`・`PieceImageProvider`・`PieceStyleCatalog`・`BoardAppearanceCatalog`・`BoardColorPresets`・`BoardColors`・`BoardVisuals` を services・common から style へ移し、外観の設定は style の `AppearanceSettings` にした。駒のセット・配色・見た目の持ち主は `BoardAppearance` 1つ（`state()`・`apply()`・`pieceStyleChanged`）で、`PieceImageProvider` は駒の画像の解決とキャッシュだけ。駒音の `PieceSoundPlayer`・`PieceSoundProcessor` は ui/presenters へ移し、駒音の設定ダイアログは値をシグナルで知らせるだけにした。外観のテーマのコンボ（`BoardColorPresets::themes()`）をやめ、「墨と榧」「琥珀」はおすすめの組み合わせ「標準・墨と榧」「標準・琥珀」にした（26種類。見本を6つ足した）。外観ダイアログは `BoardAppearanceDialog` に改名し、見本の描画を `BoardAppearanceSamples` に出した） |
| 2026-10-30 | 棋譜の保存の経路と保存形式の表を1つにした（監査 2026-10-29 の T8）のに合わせて §1.5・§8.1・§8.8・§8.9・§8.12・付録を更新（`KifuIoService` を `KifuSaveFile` にまとめた。拡張子の表 `KifuFormats::saveTargets()` が形式・文字コード `KifuEncoding`・保存の見出しを持ち、保存ダイアログの絞り込みは `KifuFileFilter::forSaving()`・`pathForSaving()` で表から作る。書き出しの文脈 `KifuExportMetadata::encoding` で先頭行の文字コードの宣言を書き、保存のときに文字列を置き換えない。`KifuSaveFile::write` は行を作る関数 `(format, encoding)` を受け、Shift_JIS への変換は1回だけ。CLI・自動化 API の形式の選択肢は `KifuFormats::savableNames()`。定跡ファイルの拡張子と絞り込みは `JosekiBookFile::hasBookSuffix`・`withBookSuffix`・`fileFilter`） |
| 2026-10-30 | 画面の流れの持ち主をそろえた（監査 2026-10-29 の M1〜M4）のに合わせて §4.4・§6.5・§6.9・§10.4・§10.5・§13.6・§14.3・§14.5・§14.6・§15.5・§16.5・第18章を更新（ui・app の知らせは静的な `NotificationPresenter::information`・`warning`・`critical` で出す（`Wait::No` で待たない）。結果を使う部品が自分でダイアログを開く（CSA 通信対局は `CsaGameUiController::openGameDialog()`、局面集は `KifuFileController::openSfenCollection()`、メニューウィンドウは `MenuWindowController::toggleWindow()`）。「新規」の止める手順は `MainWindowActions::startNewRecord()` に移し、`GameSession` は対局の後始末 `abandonGame()` だけを持つ。メニューの項目の接続は排他の組と保存したレイアウトの一覧を除いて `MenuActionsWiring` に集め、チェックできる項目は設定を持つ部品の値から始める（`DockLayoutManager::wireMenuActions()`・`PositionEditSession::EditActions` を消した） |
| 2026-10-30 | エンジンと設定の規則の置き場所をそろえた（監査 2026-10-29 の M5・M6・M10・M17）のに合わせて §1.5・§7.9・§9.5・§10.4・§11.2・§11.3・§12.5・第18章を更新（エンジンの登録は登録一覧を `RegisteredEngines` で持ち、検索 `findByPath`・登録名の規則 `uniqueName`・パスの正規化 `canonicalPath` を共有する。エンジンの設定ダイアログは `ChangeEngineSettingsDialog::showFor()` で開く。検討の条件の値 `ConsiderationSettings` を services の `analysissettings.h` に移し、`AnalysisSettings::consideration`（`StructSetting`）で保存する。対局開始の時間の換算と以前の版の開始局面の番号は `gamesettings.cpp` の `Player::time()`・`setTime()`・`startingPosition()`・`setStartingPosition()`） |
| 2026-10-30 | ウィジェットの共通の部品を足した（監査 2026-10-29 の M7・M8・M16・M18）のに合わせて §1.5・§7.8・§9.8・§11.2・§11.5・§12.5・§13.1・§14.5・第18章を更新（局面送りの6つのボタンは widgets の `StepButtons` が作り、説明は `KifuNavigationController::bindButtons(const StepButtons*)` が `QAction` の文から付ける。列幅は表の見出しに付けた `ColumnWidthMemory` が、利用者がドラッグした列だけを覚えて保存する（0 は自動、正の値は利用者の幅。保存した幅を最小値として扱わない。保存は `ListSetting<int>` にそろえ、棋譜解析の結果と対局情報の以前の版の形は初めて読むときに移す）。`TableHeaderView` はマウスの操作の処理の中で変わった列だけを利用者の操作として知らせる。ドックのパネルの小さなボタンの大きさは `PanelButton::setup()`、A-/A+ は `FontSizeControl` が決める。コメント欄の未更新の確認は `CommentController` が `UnsavedChangesPrompt`（保存・破棄・キャンセル）で出す） |
| 2026-10-30 | 盤の大きさと ShogiView の残りの持ち主を整えた（監査 2026-10-29 の M9・M11）のに合わせて §11.1・§13.6 を更新（マスの幅の範囲は core の `BoardSquareSize` に置き、`AppSettings::squareSize`・`GameSettings::sfenCollectionSquareSize` は `BoundedSetting`。`ShogiView` はコンストラクタで設定を読まず、本体の盤の大きさは `MainWindowAppearanceController` が読み、変わるたびに保存する。読み筋盤は本体の盤の今の大きさで開く（`PvBoardDialog::setSquareSize()`）。矢印の型は `ShogiViewHighlighting::Arrow` に移し、`ShogiView::setArrows()`・`arrows()` の転送を消した。駒箱の先後の正本は `PositionEditSession`） |
| 2026-10-30 | 通信対局と局面の文字列の規則の置き場所を整えた（監査 2026-10-29 の M12〜M15）のに合わせて §1.5・§2.3・§5.7・§7.7・§8.2・§8.11・§10.2・§10.5・§12.2・§15.5・第18章を更新（Game_Summary は値 `CsaGameSummary`（持時間は `CsaGameSummary::Time`）と読み取り器 `CsaGameSummaryReader`、`csaclient_parser.cpp`・`_commands.cpp` は `csaclient.cpp` に戻した。ログインの規則は `CsaLogin`、結果の表示名は `CsaGameUiController::resultText`・`causeText`。評価値の向きの直しは `UsiScore::blackView`・`viewedBy`。position コマンド・局面の文字列の語の分け方は `UsiPosition::split` だけで、`SfenUtils::normalizeStart`・`normalizePositionLikeSfen` は `UsiPosition::sfenOf` に、`UsiToSfenConverter::parseUsiPositionString` は消した） |
| 2026-10-30 | 名残と小さな修正（監査 2026-10-29 の5章）に合わせて §1.5・§7.9・§8.2・§8.5・§12.5・§13.8・第18章を更新（ノードの行 `KifuBranchNode::record()` は読むだけにし、書き換えはツリー・組み立て・文書だけ。`KifuBranchTree::setComment`・`hasBranch`、`RecordLine::displayTexts`、`SfenReplay::applyLenient` の公開、`settingsservice.h`・`enginesettingsconstants.h` を消した。登録エンジンの保存形式のキーは `EngineProfileStore` の中、オプションの型の語は `EngineOption::kType*`、キーのエスケープは `SettingsCommon::escapeKey`） |
| 2026-11-01 | ShogiHome との棋譜の相互読み込みの検証で直した点に合わせて `KifLineBuilder` の表を更新（持ち駒にない駒・駒のあるマスへの駒打ちは全形式で反則の記録として指し、`lastIrregularity()`・`warnIrregularity()` で警告する。CSA も `Lenient`） |
| 2026-11-02 | 棋譜を移って・変えてよいかの規則を1つにした（監査 2026-11-01 T2）のに合わせて §3.4・§6.9・§13.1・§14.3 を更新（`OperationPolicy::canBrowseRecord()`（`UiStatePolicyManager` の表の `WidgetNavigation` の行）・`canEditRecord()` を足し、`KifuNavigationController` の移る前の確認・`BranchTreeEditController::canEdit()`・定跡の展開・自動化 API の `kifu.goto` がそれを使う。検討中・詰み探索中も分岐の編集はできる。`PositionEditSession::allowsLeavingMove()` を削除し、`RecordPane::setKifuViewEnabled()` は分岐候補欄も止める `setNavigationEnabled()` にした。棋譜解析の結果の行・グラフの解析の点は確認を通す `selectPlyOnLine()`） |
| 2026-11-02 | 定跡手のダイアログの指し手の一覧を画面の表記にした（監査 2026-11-01 F22）のに合わせて第11章・クラスの一覧を更新（`JosekiMoveInputWidget` は `KifuPresentation::move(Position, UsiMove, Options)` で表記を作り、英語表記なら英語の手を並べる。日本語表記の一覧に「不成」は付けない（定跡ウィンドウの表・棋譜欄と同じ）） |
| 2026-11-02 | 棋譜解析ダイアログと結果ドックの文字の大きさの設定を分けた（監査 2026-11-01 F23）のに合わせて §9.8 を更新（結果ドックは `kifuAnalysisResultsFontSize`（以前の版と同じ `KifuAnalysis/fontSize` で、保存してある値を引き継ぐ）、ダイアログは新しい `kifuAnalysisDialogFontSize`（`KifuAnalysis/dialogFontSize`）） |
| 2026-11-02 | 局面集ファイルの読み方を1つにした（監査 2026-11-01 F25・M2）。`PositionCollectionFile::readFile`（通常のファイルだけを上限まで読み、読めない理由を訳した文で返す）と `fileFilter`（`*.txt *.sfen *.usi`）を、局面集ビューア（`SfenCollectionDialog`）と詰将棋問題一覧（`TsumeCollectionSession::load`）が使う |
| 2026-11-02 | 対局者名の大きさを全部の盤で1つにした（監査 2026-11-01 F27）。マスの高さに対する比は `BoardChromeWidget::kNameFontScale`（0.30）だけで、`ShogiView::setNameFontScale`・`BoardChromeWidget::setNameFontScale` は消した（外観ダイアログの見本と CLI の render-board は 0.36 で描いていた） |
| 2026-11-03 | 元に戻す〜貼り付けのボタンの見た目を1つにした（監査 2026-11-01 F28）のに合わせてクラスの一覧の `EditActions` を更新（`EditActions::createButton()` が `PanelButton::setup` の既定の見た目と大きさを付け、コメント欄と対局情報で同じ灰色のボタンにする。コメント欄は `ButtonStyles::undoRedo`（橙）・`editOperation`（緑）を付けていた） |
| 2026-11-03 | A- で自動の列幅が縮むようにした（監査 2026-11-01 F29）のに合わせて §9.8 を更新（棋譜解析の結果の表は全行を測り直すときに今の幅を下限にしない。定跡ウィンドウの自動の幅は見本の文字が収まる幅で、下限は作ったときの幅 `JosekiTableView::minimumColumnWidth`。どちらも以前は今の幅を下限にしていたので、A+ で広げた幅が A- で戻らなかった） |
| 2026-11-03 | 通信ログのパネルの設定の変更を、同じ設定を使うパネルに伝えるようにした（監査 2026-11-01 F30）のに合わせて第18章を更新（CSA 通信ログのドックと待機ダイアログのログは、片方で変えた文字の大きさと折り返しにもう片方も合わせる。以前はどちらも作るときに1回だけ設定を読み、ドックは次の起動まで古い値のままで、その後の A+ で古い値から計算して保存し直していた） |
| 2026-11-03 | 終局の原因からの対応をローカル対局と通信対局で1つにした（監査 2026-11-01 F15）のに合わせて第5章の内部型定義を更新（`MatchCause`・`MatchGameEndInfo` を `src/game/matchending.h` に移し、`MatchCause::MaxMoves` を足した。終局語とエンジンへの gameover は `MatchEnding` だけで決め、通信対局は `CsaGameProgress::endInfo()` でサーバーの結果を原因に直す。最大手数は持将棋と書き（通信対局は「最大手数到達」と書いていた）、最大手数・中断・知らない原因の終局でも通信対局のエンジンに `gameover draw` を送る（今までは送らなかった）。`MatchCoordinator::handleMaxMovesJishogi()` は `handleMaxMoves()`、`endGame()` の `engineLoser` 引数は消した） |
| 2026-11-03 | 時計の残りから USI の btime/wtime への換算を1つにした（監査 2026-11-01 F14）のに合わせて §7.4・§12.3 を更新（`UsiGoTimeCalculator::fromClock()` と `UsiClockSide` を足し、`ClockTimeSource::snapshot()` と `CsaGameProgress::engineTiming(pondering, elapsedThisTurnMs, marginMs)` が使う。通信対局の先読みの go ponder は、自分の残りから今の手の消費を引き、加算は引かない（以前は今の手の消費を引かず加算を引いていた）。手番側の経過時間は先読みでないときも引く） |
| 2026-11-03 | 通信対局の開始でその対局の通信ログとエンジン名を消さないようにした（監査 2026-11-01 F12）のに合わせて §4.5・§6.5・§10.2 を更新（文書の置き換えで呼ぶ `EngineDisplayPresenter::clearAll()` は通信ログを消さず、結んでいるエンジンの名前も残す（`EngineStatusModel::clearStatus()`）。通信ログは対局を始めるとき（`GameSession::gameStarting`・`CsaGameUiController::gameStarting`）に `clearEngineLogs()` で消す。通信対局の評価値グラフの自分の系列名は `CsaGameCoordinator::matchEngineStarted` → `showMatchEngine()`。新規・棋譜の読み込みでは通信ログを消さなくなった） |
| 2026-11-03 | 盤の人間の手をローカル対局と通信対局で同じ入口にした（監査 2026-11-01 T3 の5つ目）のに合わせて §3.4・§3.5・§6.2・§6.6・§6.7・§6.9・§10.3・§10.4・§10.6・§12.3・§14.6・§15.2・§15.5 を更新（`GameChannel::playMove(UsiMove)`（`MoveResult`: `Rejected`・`Played`・`Sent`）を足し、`BoardMoveController` は対局中の窓口（`setActiveChannel()` で受け取る `GameChannels::active()`）へ渡すだけにした。ローカル対局は `MatchCoordinator::playHumanMove(UsiMove)` がエンジンの手と同じく合法手を確かめて盤に指し、通信対局は `CsaGameCoordinator::sendHumanMove()`（旧 `onHumanMove` スロット）が合法手を確かめてサーバーへ送る。`BoardInput::CsaServer` は `Game` にまとめ、`BoardMoveController::csaMoveRequested`・`MatchCoordinator::onHumanMove(RecordEntry)` を消し、`lastMoveDestination()` は非公開にした） |
| 2026-11-03 | 通信対局の接続中を動作状態にした（監査 2026-11-01 F13）のに合わせて §3.4・§12.3・§14.2 を更新（`AppActivityState::Activity::DuringCsaConnection` を足し、`CsaGameCoordinator` が接続してから通信対局を続ける間（`sessionContinues()`）持つ。対局の間は `DuringCsaGame`。局と局の間は棋譜を見る・保存・コピーだけで、開く・貼り付け・対局開始・局面編集・棋譜解析・詰み探索・詰将棋生成・検討・エンジン設定・棋譜の編集はできない。「新規」と「中断」（`CsaGameChannel::breakOff()` → `stopGame()`）でログアウトする。自動化 API の `ui_state` は `csa_connected`、`play_mode` は `csa_network`） |
| 2026-11-03 | `CsaGameCoordinator` の1局の進行に入らない仕事を切り出した（監査 2026-11-01 M6）のに合わせて §12.3 を更新（対局条件の受け入れの判断とログの文は `CsaGameSummary::unsupportedReason()`・`conditionLines()`、裁定の待ちは `CsaVerdictWait`、対局数と再接続は `CsaGameSeries`。LOGIN のパスワードを伏せるのは `CsaClient` だけにし、「すぐ指させる」はローカル対局と同じ `Usi::requestImmediateMove()` にした。使っていない `username()`・`gameSummary()`・`completedGames()`・`gameLimit()` を消した） |
| 2026-11-03 | 読むファイルの検査を CLI と自動化 API で1つにした（監査 2026-11-01 F8）のに合わせて §1.5 のファイルの一覧を更新（headless に `InputPath::check`（絶対パス・存在・通常のファイル）を置き、CLI の `convert-kifu`・`analyze-kifu` の `input_path`（`KifuConversionService`）と `kifu.load` が使う。CLI も相対パスを断り、ディレクトリは `parse_error` でなく `invalid_argument` にした。MCP の `paths.py` と同じ分類） |
| 2026-11-03 | 保存形式で失うものを形式の表から決めるようにした（監査 2026-11-01 F20）のに合わせて §8.8・§8.9 を更新（`KifuExport::capabilities()`（変化・消費時間・コメント・しおり）・`writesTerminal()`・`lossIn()` を置き、`KifuSaveDialogs::saveViaDialog` は形式ごとの switch の代わりに `lossOf` の失うものを並べて確認する（USEN・USI のコメント・しおり、変化の消費時間、CSA・USI の書けない終局も聞く）。`RecordContents` は消した。コピーの知らせも同じ表で、含まないものを出す。消費時間のない形式を読んだ手の 0 秒の時間は `RecordTime::isRecorded()` で数えない） |
| 2026-11-03 | CLI の詰み探索の局面を GUI にそろえた（監査 2026-11-01 F16）のに合わせて §9.7 を更新（CLI の `mate` は指し手の無い局面に `MateSearchPosition::attackerToMove()` をかけ、攻方の玉の無い詰将棋の局面を、SFEN の手番によらず攻方の手番で調べる） |
| 2026-11-03 | 詰将棋生成の条件の範囲を GUI と CLI で1つにした（監査 2026-11-01 F17）のに合わせて §9.11 を更新（範囲は `TsumeshogiSettings::GeneratorLimits`、設定は `BoundedSetting`。CLI の `generate-tsume` は GUI と同じ範囲と既定値（手数 1〜99、件数 1〜10000・既定 10、時間 1〜300 秒、守り駒 0〜10。件数の 0 = 無制限は GUI だけ）。MCP の `generate_tsume` は件数を 100 までに絞る。奇数の規則は `GeneratorLimits::isTargetMoves`・`oddTargetMoves` だけ） |
| 2026-11-03 | 通信対局の自動保存の形式の一覧を保存の表から作るようにした（監査 2026-11-01 F21・U6）のに合わせて §6.2 を更新（`CsaGameDialog` は `KifuFormats::saveTargets()` の8形式を「名前を付けて保存」と同じ見出し（`KifuFileFilter::saveLabel()`）で並べる。形式の既定は `MatchAutoSave::extension` の `kifu` だけで、ローカル対局と通信対局で同じ。`NetworkSettings::csaAutoSaveFormat` は選んだことがなければ空） |
| 2026-11-03 | 局面を受け付ける規則を1つにした（監査 2026-11-01 U1）のに合わせて §8.2・§10.5 を更新（棋譜の開始局面の規則 `KifuLoadParser::startPositionProblem()` を公開し、`KifuLoader::loadPositionFromSfen()` と自動化 API の `position.set` も使う。`position.set` は GUI の局面の貼り付けと同じく、玉の無い図・手番でない側に王手がかかった図を受け付ける。局面集・詰将棋問題一覧は `SfenValidator` のまま） |
| 2026-11-03 | 棋譜解析の1局面の評価値を GUI と CLI で1つにした（監査 2026-11-01 U3）のに合わせて §9.3・§9.6 を更新（`PlyAnalysis::score`（手番側から見た値）を `blackScore`（先手から見た値）にし、`PlyAnalysisCollector` が解析した局面の手番で直す。GUI の `KifuAnalysisRowPresenter` は SFEN の手番の字を読まず、CLI の `analyze-kifu` は最後に読み筋のあった info（`latestLines()`）でなくこの値を使う） |
| 2026-11-03 | 保存できる形式の定義を保存の表1つにした（監査 2026-11-01 T5）（`KifuFormats::savableNames()` は保存の表から作り、並びは表の順。使っていない `isSavable()` を消した。CLI の `environment` に `kifu_save_suffixes` を足し、MCP の `save_kifu` はアプリの `kifu.save` と同じく `.sfen` を断る） |
| 2026-11-03 | 詰みの問い合わせを `MateOracle` の1系統にした（監査 2026-11-01 M1・U2）のに合わせて §7.1・§9.7 を更新（`MateOracle` は接続を持つか借りる。GUI の詰み探索 `AnalysisSession` は `Usi::session()` を借りた `MateOracle` で問い合わせ、`Usi::startMateSearch()`・`Usi::searchTimedOut` を消した。go mate に bestmove で答えるエンジンの答えは `MateOracle` が `Unknown` にし、CLI の `mate`・`verify-tsume`・詰将棋生成も待ち続けない） |
| 2026-11-03 | 定跡手の表記を1つの関数にした（監査 2026-11-01 M3）（定跡ウィンドウの表・定跡手のダイアログの一覧とラベル・定跡に登録した知らせと右クリックのメニュー・定跡を外れた手は、どれも `JosekiTableModel::moveText` で作る。一覧の合法手は局面を読み直さない `moveText(Position, UsiMove)`） |
| 2026-11-03 | position の文字列の語の分け方を `UsiPosition::split` だけにした（監査 2026-11-01 M4）（`UsiPosition::Words` に前に position を書いたか `positionCommand`・startpos で書いたか `startpos` を足した。局面集ファイルの行 `PositionCollectionFile::parseLine` はこれで分け、手数の欄と `moves` を省いた行も読む。USI 形式の棋譜のファイルの対象の行は split と `Position::fromSfen` で選び、仮の SFEN を組み立てて盤の欄を確かめる判定を消した） |
| 2026-11-03 | 棋譜ファイルの読み込みの経路を1本にした（監査 2026-11-01 M5）のに合わせて §8 と付録を更新（CSA の変換器のファイルの読み込み `CsaToSfenConverter::readFileText()` と `KifuLoadParser::readFileText()` を消し、`KifuLoadParser::parseFile()` は形式によらず `KifuTextDecoder::readAllTextAuto()` で読む。文字コードの宣言（KIF・KI2 の `#KIF … encoding=`、CSA の `'CSA encoding=`・`'encoding=`）は `KifuTextDecoder::decodeAuto()` が BOM の次に見て、宣言どおりに読めるときだけ従う） |
| 2026-11-03 | 持将棋ルールを対局の条件に入れた（監査 2026-11-01 M7）のに合わせて §10.3 を更新（対局ダイアログの持将棋ルールは `StartGameDialogData::jishogiRule` から `MatchStartOptions::jishogiRule` に入り、入玉宣言は人間もエンジンも `MatchCoordinator::declareNyugyoku(declarer)` が `NyugyokuJudgement::judgeDeclaration()` で判定する（「なし」なら27点法で判定して説明に書く）。`NyugyokuJudgement::configuredRule()`・`ruleFromSetting()`・`judgeEngineDeclaration()` を消し、`GameChannel::judgesDeclaration()` を宣言を受け付けるかの `acceptsDeclaration()` にした。game は持将棋ルールの設定を読まない） |
| 2026-11-03 | 棋譜の文書の対局の時間の記録 `MatchTimeRecord` を消した（監査 2026-11-01 M8）のに合わせて §1.5・§8.5・§10.2・付録を更新（持ち時間と開始・終了の日時は対局情報にだけ書く。`KifuDocument::timeRecord()` を消し、棋譜の途中から続けた対局のメモ `GameSession::noteContinuedMatch()` は持ち時間を引数で受け取る） |
| 2026-11-03 | 入玉宣言の駒の数と点数を core の1か所にした（監査 2026-11-01 M9）のに合わせて第18章を更新（`JishogiCalculator` に敵陣に要る駒の数 `kRequiredPiecesInCamp`・`hasEnoughPiecesInCamp()` と駒の点数 `kMajorPiecePoints`・`kMinorPiecePoints` を置き、持将棋の点数のダイアログと `NyugyokuJudgement` の説明文の数はこれと `winningPoints()`・`requiredPoints()` から入れる） |
| 2026-11-03 | 1組の駒の枚数と敵陣の表を1つにした（監査 2026-11-01 M10）のに合わせて第1章・第2章・第5章を更新（`PieceRules::kSetCounts`・`setCount()` を駒箱 `Position::pieceBox()`・`PositionValidator`・`TsumeshogiPositionGenerator` が使う。詰将棋の候補局面の生成は自前の駒種・成れるかの表・行き所のない段の判定をやめ、`PieceKind`・`isPromotable`・`PieceRules::isDeadSquare` を使う。持将棋の敵陣は `PieceRules::inPromotionZone`） |
| 2026-11-03 | パネルのチェックと切り替えの `QAction` の結び付けを1つにした（監査 2026-11-01 M11）のに合わせて §1.5・§11.2・§11.3・第18章を更新（widgets に `ActionBinding::bindCheckable()` を置き、思考ドック（`ThinkingPanel`）・検討タブ（`ConsiderationPanel`）・定跡ウィンドウ（`JosekiWindow`）のチェックはそれで結ぶ。QAction は必須にし、渡されなければパネルが作る分岐と、テストのためだけの引数なしのコンストラクタを消した） |
| 2026-11-03 | 外から来た文字列のツールチップの書き方を1つにした（監査 2026-11-01 M12）のに合わせて §1.5・§11.5.3・第18章を更新（style に `plainToolTip()` を置き、棋譜欄のコメント・対局情報・定跡ウィンドウ・思考の表の読み筋・分岐ツリー・メニューウィンドウのボタンと、エスケープせずに入れていたエンジンを選ぶコンボ・エンジン情報欄・`ElideLabel`（エンジン名・対局者名）はこれで出す。空白と改行もそのまま出す（`white-space:pre-wrap`。以前の `<br/>` に替える書き方は連続した空白を詰めていた）。`GlobalToolTip` はラベルを `Qt::PlainText` にし、エスケープした文字（「&amp;」など）を見せないようにした。自動化 API の部品の一覧の `tooltip` は、見える文字 `shownToolTipText()` で返す） |
| 2026-11-03 | 対局情報の表に出す文字をモデルの1か所で作るようにした（監査 2026-11-01 M13）のに合わせて §11.2・第18章を更新（`GameInfoEditModel::PresentedTextRole` を足し、表のデリゲートは項目名・内容の表記を自分で作らずにこれを描く。項目名の列幅もこれで測る。以前はモデルの `presentedText`（読み上げ・ツールチップ・列幅）とデリゲート（描画）が同じ処理を別々に持っていた） |
| 2026-11-03 | 局面編集の右クリックの巡回も行き先を通すようにした（監査 2026-11-01 M14）のに合わせて §1.5・§10.3・§13.5・§13.6・第18章を更新（`BoardInputRoute::cycle(square)` を足し、`BoardInteractionController::onRightClick()` は局面編集中なら盤を変えずに行き先へ渡す。主画面の `BoardMoveController::cycle()` が `PositionEditSession::cycleEditPiece()` に渡し、詰将棋を解く画面は何もしない。`togglePiecePromotionOnClick()` を消した） |
| 2026-11-03 | 盤の対局者名の決め方を1つにした（監査 2026-11-01 M15）のに合わせて §8.5・§10.2・§10.3・§12.7 を更新（`PlayerInfoPresenter::boardName(document, activity, side)` を足し、本体の盤と読み筋盤（`PvBoardController::showPvBoard()`。`Deps` に `activity` を足した）がこれを使う。読み筋盤は対局中も対局情報の名前を出していたので、棋譜に先手・後手の行が無いまま途中から続けた対局などで本体の盤と名前が違った。「先手」「後手」の補いは `PvBoardDialog::setPlayerNames()` からも消した） |
| 2026-11-03 | ui・app の知らせを NotificationPresenter の直接の呼び出しにそろえた（監査 2026-11-01 M16）のに合わせて §4.6・§9.4・§9.6・§9.7・§10.3・§15 を更新（検討・詰み探索・棋譜解析・棋譜の自動保存・対局開始の知らせは `ErrorBus` を通さず、題名付きの `NotificationPresenter::warning`・`critical` で出す。`ErrorBus` を使うのは core（`ShogiBoard::setSfen()`）だけで、`tst_structural_kpi` が ui・app から流していないかを検査する。定跡ウィンドウの `showMoveFailed()` と「着手」のメッセージボックスを消し、指せるかの確かめと知らせは `JosekiWindowController` が行う） |
| 2026-11-03 | 棋譜解析・詰み探索のダイアログの入力欄を設定の表で読み書きするようにした（監査 2026-11-01 M17・P5）のに合わせて §9.6・§9.7・§11.2・§11.3 を更新（`KifuAnalysisDialog` は思考時間と範囲のラジオの組、`TsumeShogiSearchDialog` は探索の制限時間の欄とラジオの組を `SettingsFormBinding` で読み書きする。開始・終了手数は `setMaxPly` の後で戻すので手で読み書きする。詰み探索のダイアログは制限時間を `timeLimitMs()`（ms。0 は無制限）の1つで返し、`byoyomiSec()`・`unlimitedTimeFlag()` を削除。欄の名前は `timeLimitSec`・`limitedTimeRadioButton`。棋譜解析のダイアログは `processEngineSettings` を `accept()` の上書きにし、直接呼んでも範囲と思考時間を決めて保存する（エンジンが無ければ閉じない）。`EngineSelector`・`KifuAnalysisDialog`・`CsaGameDialog`・`TsumeshogiGeneratorDialog` の `using Engine = EngineEntry` を消した。§11.2 の `SettingsFormBinding` の表に小数・2択・ラジオの組を足した） |
| 2026-11-03 | SFEN の手番を文字列で読む写しを消した（監査 2026-11-01 M18）のに合わせて §5.7 を更新（盤の矢印の駒打ちの駒の色は `Position::fromSfenLike()` の手番、定跡の登録（`JosekiRegistrationController`）は `SfenUtils::sideToMove()` で読む。テストからしか使われていなかった `turnToSfen`・`sfenToTurn`（`shogitypes.h`）と `SfenUtils::kHirateBoardSfen`・`hirateBoardSfen()` を削除） |
| 2026-11-03 | `ShogiView` の同じ仕事の入口を1組にした（監査 2026-11-01 M19）のに合わせて §11.1.4 を更新（`applyBoardAndRender` を消し、別の盤を渡したときの描き直しは `setBoard` が行う。`configureFixedSizing` を消し、範囲の外を端に寄せるのは `setSquareSize` が行う。起動時の合成ルートの空振りの呼び出しと、外観の見本が反転・局面を替えるたびの呼び出しも消した） |
| 2026-11-03 | 盤を使う表示の部品を views に移した（監査 2026-11-01 P1）のに合わせて §1.5・§3.1・§3.2・§11.1.2・第17章・第18章を更新（`BoardViewerWidget`・`TsumePositionPreview` を widgets から views へ移し、層の順を「widgets → views」にした（views は widgets の `ElideLabel`・`GlobalToolTip` を使い、widgets は views を使わない。`tst_layer_dependencies` の widgets の行に views を足した）。筋・段の文字の描き方は `BoardStaticLayer::drawCoordinates()` の1つにし、`ShogiView::drawRanksAndFiles` とプレビューの写しを消した） |
| 2026-11-03 | 棋譜ファイルの絞り込みを kifu に移した（監査 2026-11-01 P2）のに合わせて §1.5・§8.8 を更新（`KifuFileFilter` は QtWidgets を使わず、kifu の拡張子の表（`KifuFormats::saveTargets()`）が翻訳の文脈に指定しているので、widgets から kifu へ移した。使う側（dialogs の `KifuSaveDialogs`・`CsaGameDialog`・`JosekiImportDialog`、ui の `KifuFileController`・`JosekiMergeController`）は include を変えずにそのまま使う） |
| 2026-11-03 | headless の部品の説明を直し、棋譜解析の依頼の名前を変えた（監査 2026-11-01 P3・P4）のに合わせて §1.5・§9.3・§9.6・第18章・付録を更新（`KifuConversionService`・`EngineCatalog`・`MateSearchRunner`・`TsumeVerificationRunner`・`SfenValidationJson` は今は CLI だけが使う（自動化 API にはエンジンを受け取るメソッドがない）。core〜analysis だけを使う部品なので headless に置いたまま、「自動化 API と共有」の記述を直した。棋譜解析の依頼 `AnalysisRequest` を `KifuAnalysisRequest` に改名（検討の `AnalysisOptions` と紛らわしかった）） |
| 2026-11-03 | 設定のキーの定数を使う .cpp に入れた（監査 2026-11-01 P6）のに合わせて §1.5・第12章（関数として書く項目）・第17章を更新（`settingskeys.h` を消した。列幅の配列のキーは `analysissettings.cpp`、名前を付けたドックのレイアウトのグループは `docksettings.cpp` の無名名前空間の定数、機能ごとのエンジンの選択のキーは `engineselectionsettings.cpp` の各関数の中の文字にした。テストは `EngineSelectionSettings::csaGameSelection()` などの宣言から読む） |
| 2026-11-03 | 以前の版の値の引き継ぎを設定の関数に移した（監査 2026-11-01 P7）のに合わせて第12章（関数として書く項目）・§1.5 を更新（思考の表と定跡ウィンドウの列の数が変わった列幅は `AnalysisSettings::thinkingViewColumnWidths()`・`JosekiSettings::josekiWindowColumnWidths()`（列の番号は設定の側の定数で、表の部品が `static_assert` で照らす）、持将棋の点数ダイアログの小さい保存サイズは `GameSettings::jishogiScoreDialogSize()`（最小の大きさ `kJishogiScoreDialogMinimumSize`）、詰将棋生成の偶数の目標手数は `TsumeshogiSettings::upgradeLegacyGeneratorTargetMoves()`、問題一覧の以前の版のファイルは `TsumeshogiSettings::lastCollectionFile()`。解く画面の設定の使われていない `lastFile`・`problemIndex` を消した。`josekisettings.cpp`・`tsumeshogisettings.cpp` を足した） |
| 2026-11-04 | エンジン同士の連続対局の途中の局で終局の知らせを待たないようにした（監査 2026-11-01 U4）のに合わせて §4.3・§6.2・§10.5 を更新（`MatchCoordinator::gameOverMessage` は `GameSession::showGameOverMessage` につなぎ、次の局が残っていれば `NotificationPresenter::Wait::No` で出して次の局へ進め、前の局の知らせは閉じる。`NotificationPresenter::information()` は待たずに出したメッセージボックスを返す） |
| 2026-11-04 | USEN に千日手を `j` で書かないようにした（監査 2026-11-01 U7）のに合わせて §8.9 を更新（USEN の仕様に千日手の符号は無く、作者の実装は `j` を宣言勝ちとして読むので、千日手・連続王手の千日手は書けない終局にした（`TerminalCodes::usen` が空。保存の確認で知らせる）。`j` は持将棋だけで、読むと持将棋（引き分け）） |
| 2026-11-04 | 呼び出しが0の部分を消した（監査 2026-11-01 5章）のに合わせて §8.11 を更新（`PieceSoundPlayer` の3つのシグナル、`Usi::search(UsiSearchRequest)`、`MatchEngineSeat::side()`、`MatchStrategyHost::currentPly()`、`EngineRegistrationHandler::progressUpdated`、`TsumeGameSession::legalMoves()`、`KifLineBuilder::lastIrregularity()`、`ParseReport::options()`、通信対局のエンジンを名前で登録一覧から引く分岐を削除） |
| 2026-11-04 | 届かない分岐を消した（監査 2026-11-01 5章）のに合わせて §1.5・§5.1・§10.3・付録を更新（読み筋盤の盤の差分から直前の手を求める経路（`sfendiffutils.h`・`PvBoardDialog::setPrevSfenForHighlight`・`PvLine::setArrival` の第2引数・`showPvBoard` の `prevSfen`）、`JosekiWindow::setCurrentSfen` の入力の整え、定跡の取り込みの開始局面が空のときの分岐を削除。`KifuFileController::loadKifuText` も読み込みの後始末 `finishLoad` を通す） |
| 2026-11-04 | 規則と式の写しを1つにした（監査 2026-11-01 5章）のに合わせて §5.7・第18章を更新（局面を比べるキーの1行の転送 `JosekiBook::positionKey`・`SennichiteDetector::positionKey` などを消して `SfenUtils::normalizeSfenKey` を直接呼ぶ。分岐ツリーのノードの表記は `KifuPresentation::nodeLabel(node)` の1つ（棋譜欄・分岐候補欄・分岐ツリー・手順の削除の確認）。開始局面の正規化は `GameStartOptionsBuilder::canonicalizeSfen` が `UsiPosition::sfenOf` で行い、`MatchCoordinator::start` は SFEN を受け取る。棋譜解析の候補手の数は検討と同じく探索の頼み（`UsiSearchRequest::options`）に載せる。検討の候補手の数の上限は `ConsiderationSettings::kMaxMultiPV`。詰将棋の挑戦状況の表記は `TsumeProgressStore::Progress::text()` の1つ。`JishogiCalculator::isSentePiece`・`isGotePiece` を消した） |
| 2026-11-04 | 既定値の写し・二重の保存・転送だけの関数を片付けた（監査 2026-11-01 5章）のに合わせて §3.5・§5.4・§6.1・§6.6・§6.8・§10.5・§13.5・§14.3・§15.2 を更新（成りの選び方は盤の操作 `BoardInteractionController` を作るときに渡し、`setPromotionChooser`・`DialogLauncher::choosePromotion` を消した。`DockLayoutManager::resetToDefault`・`saveDockStates` を消して `DockRegistry` を直接呼ぶ。棋譜の貼り付け・持将棋の点数・CSA の通信ログの窓の既定の大きさ、先読みの既定、おすすめ配色の4色は宣言・値の型から読む（`BoardColors::setBoardPalette`）。詰将棋問題一覧と生成のダイアログは閉じたとき（`done`）に1回だけ保存し、定跡の取り込みは取り込みを始めたときだけ保存する） |
| 2026-11-04 | テストからしか使われない公開の口を整理した（監査 2026-11-01 5章）のに合わせて §13.6 を更新（外から呼ぶ所の無い `PositionEditRules::cycled`・`cleared`・`canMove` を .cpp の中へ。中だけで使う `CandidateArrowPresenter::considerationActive`・`CommentEditorPanel::setCommentHtml`・`convertUrlsToLinks`・`ShogiViewHighlighting::arrowsPaintRect` を非公開に。定跡ウィンドウだけが使う `FontSizeHelper::applyTo` を消し（`fontsizehelper.h` は `dialogutils.h` を include しない）、接続の無い `MenuWindow::favoritesChanged` を消した。テストだけが使う `RecordTime::fromText` はテストの補助 `recordtime_test_util.h` へ移した。`RecordPane` の列の切り替えは private slots にし、GUI テストは列のボタンで切り替える） |
| 2026-11-04 | 古い説明・コメントを直した（監査 2026-11-01 5章）。このガイドの本文の変更は無い（CLAUDE.md の `UnsavedChangesPrompt` の層・`dialogfontscale`・`MenuActionsWiring` の例外・`environment` の出力、composition-root.md の規則5・6と後から渡す例外、mcp-server.md のツールとメソッドの表・古い名前、versioning.md の MCP の版、src のコメントを直した。MCP サーバーの版は `mcp/shogiboardq_mcp/__init__.py` の1か所にした） |
| 2026-11-06 | 思考タブの情報欄を1行の帯にし、先手・後手の項目と列を揃えたのに合わせて §11.2 の該当の表（`ThinkingPanel`・`EngineInfoWidget`）と §12.5 の設定の説明を更新（`EngineInfoWidget` は表をやめ、項目の幅は書体だけで決める。手番の印は `EngineDisplayPresenter` が決める。思考の表の列幅は `AnalysisSettings::ThinkingTable::Match` の1つにし、`engineInfoColumnWidths` は廃止。定跡手の探索手の表記は `KifuPresentation::bookMove`） |
| 2026-11-07 | 定跡ウィンドウの「詳細」をやめて局面の行に SFEN とコピーを置き、定跡手ダイアログに盤を付けたのに合わせて §11.3 の該当の表と第18章を更新（`JosekiMoveBoard`、`JosekiWindow::m_sfenLabel`。`JosekiSettings::josekiWindowSfenDetailVisible` は削除） |
| 2026-11-14 | 切り離したドックを盤の横へドラッグで戻せるようにしたのに合わせて §10.5 を更新（「ドックのドラッグと主画面の横幅」を追加。`DockDragTracker` がドラッグの始まりと終わりを求め、`DockRegistry::dockDragStarted`・`dockDragFinished` で知らせる。`MainWindowAppearanceController` はドラッグの間は横幅を固定し直さず、浮動のドックをつかんだら先に広げる） |
| 2026-11-15 | 切り離したドックを下段・上端へもドラッグで入れられるようにし、ドラッグの間の扱いを改めたのに合わせて §10.5 の「ドックのドラッグと主画面の大きさ」を更新（ドラッグの間はウィンドウの大きさを変えず、盤の領域を縮めてよいことにしてドロップ先を出す。つかんだときにウィンドウを広げるのはやめた: Wayland でドロップ先がカーソルとずれる。Wayland では、ドラッグの間、OS のドラッグ＆ドロップの知らせをメインウィンドウだけに受けさせる（分岐ツリー・評価値グラフの上でもドッキングできる）。高さは、配置に足りないときだけ必要な高さにする。`updateWindowWidth()` は `updateWindowSize()` に、`kMaxWidthCorrections` は `kMaxSizeCorrections` に改名） |
| 2026-11-28 | 詰み局面からの逆算・盤面編集による長手数詰将棋生成（`TsumeRetrogradeGenerator`・`TsumeRetrogradeOps`・`TsumeStrictCertifier`・CLI `grow-tsume`・GUI の逆算モード／除外ファイル／チェックポイント再開復元）と 15〜31手詰問題集（各1000題・計9000題、`validation_long_20261127.json`）を追加したのに合わせて §1.4・§7.5・§9.11・付録を更新（`GeneratorLimits::kMaxTargetMoves` は 301 手に拡張） |
| 2026-11-28 | 長手数詰将棋の逆算生成の部品を責務ごとに分けたのに合わせて §1.4・§9.11・付録を更新（1ファイル1000行の上限 `tst_structural_kpi` を超えていた3ファイルの切り出し。`TsumeRetrogradeGenerator` は問い合わせの答えで何をするかの順番だけを持ち、探索の状態と候補の供給・途中保存は `TsumeRetrogradeBeam`、エンジンとの接続は `TsumeMateQueryLink`、内蔵探索の事前ふるい分けは `TsumeLocalScreen`、軽量初手余詰チェックは `TsumeFirstMoveCheck`、チェックポイントファイルの形式は `TsumeRetrogradeCheckpoint`。`TsumeRetrogradeOps` は逆算だけにし、盤面変異と余詰リペアは `TsumePositionEdits`、手順の評価と類似キーは `TsumeLineMetrics`、盤の値と規則は `TsumeEditBoard`。生成ダイアログの上段の欄は `TsumeshogiGeneratorSettingsPanel`。秒読み音声の合図の種類は services の `ByoyomiSoundCue` にし、設定ダイアログが ui の `ByoyomiSoundPlayer` を include しないようにした） |
| 2026-11-28 | 詰将棋の逆算生成が、詰みの問い合わせに答えないエンジンで再起動を繰り返し続けたのを直したのに合わせて §9.11 を更新（`TsumeMateQueryLink` は、答えのない期限切れが5回続いたら再起動の後に1手詰の局面で生きているかを確かめ、それにも答えなければ `unresponsive` を知らせて生成を中止する。厳密証明の探索が期限までに終わらないだけの期限切れでは中止しない） |
| 2026-11-28 | 長手数の詰将棋対局で、正解手順を外れた誤った手を内蔵の判定が判定時間内に決められなかったのを直したのに合わせて §1.4 を更新（内蔵の判定を `TsumeGameSession` から `TsumeDefenseSearch` に分け、Hayanagi の手数つきの探索と、何手かけても詰まないことを確かめる証明数探索 `TsumeProofNumberSearch`（df-pn）を同時に動かす。設計と実測は `docs/dev/tsume-play.md` の「内蔵の判定: 手数つきの探索と証明数探索」） |
| 2026-11-28 | 詰将棋対局の証明数探索が、詰みの手数といちばん長く粘る応手も確かめるようにしたのに合わせて §1.4 を更新（`TsumeProofNumberSearch::solve` に手数の上限を足し、「手数内に詰む・手数内に詰まない・何手かけても詰まない」を判定する。`TsumeDefenseSearch` は証明数探索の詰みの結論も使うので、手順の分かっていない長手数の問題と、手順を外れた別解・残りの手数より長い詰みも判定できる） |
| 2026-11-28 | 詰将棋の開始局面の内蔵の判定に証明数探索を使うようにしたのに合わせて §1.4 を更新（内蔵の判定を `TsumePositionAnalyzer` から `TsumeSolutionSearch` に分け、反復深化の探索と証明数探索を同時に動かして先に出た結論を使う。`TsumeProofNumberSearch` は、攻方の手番の局面でも最短の手数を確かめ（2手短い手数では詰まないことを確かめる）、`solveLine` で詰みまでの手順をたどる。検証済みの記録に無い長手数の問題集も、31手までなら判定時間内に手数が決まる） |
| 2026-11-29 | 詰将棋対局の内蔵の判定から31手の上限を外したのに合わせて §1.4 を更新（`TsumePositionAnalyzer::kBuiltInMaxPlies` を消し、`TsumeSolutionSearch` は手数を限らずに調べる。証明数探索が確かめられる詰みは255手まで。反復深化の探索が調べるのは63手まで（`tsumesearchlimits.h`）で、それより長い手数を頼んだときの「手数内に詰まない」は、開始局面の判定でも `TsumeDefenseSearch` でも結論にしない。判定エンジンの項目は「Hayanagi（内蔵）」） |
| 2026-11-29 | 詰将棋の証明数探索が、詰みの結論を証明駒で使い回すようにしたのに合わせて §1.4 を更新（`TsumeProofNumberSearch` は、詰みの結論を盤の鍵と「証明に要る攻め方の持ち駒」で覚え、盤が同じで持ち駒がそれ以上ある局面に使う。玉方の合駒の駒の種類で局面が増える問題が速くなり、同梱の 15000 問の開始局面はすべて5秒以内に決まる。合駒は安い駒から調べる） |
| 2026-11-29 | 詰将棋の証明数探索で、攻め方の最後の王手の後の局面をその場で確かめるようにしたのに合わせて §1.4 を更新（`TsumeProofNumberSearch::judgeAfterLastCheck`。王手の後の局面を1つずつ訪ねて局面ごとの結論を覚えていたため、駒の多い実戦の局面では結論の表が埋まり、時間があっても判定できない局面があった。表を引く前に、鍵が表にあるかの印を見る） |
| 2026-11-29 | 詰将棋の証明数探索で、局面ごとの結論（不詰）の表が一杯になっても打ち切らずに続けるようにしたのに合わせて §1.4 を更新（`TsumeProofNumberSearch::obtainVerdict`。調べた局面の数 `Verdict::work` の少ない結論から半分捨てる。駒の多い実戦の局面で、判定時間を増やせば判定できるようになった） |
| 2026-11-29 | 詰将棋の証明数探索の局面ごとの結論の表の上限を、作るときに指定できるようにしたのに合わせて §1.4 を更新（`TsumeProofNumberSearch::TableLimits`。既定は今までの大きさ。`Result::discardedVerdicts` が捨てた結論の数を返す。`tst_tsume_solution_search` が表を最小にして、捨てて続けても結論が変わらないことを確かめる） |
| 2026-11-30 | 棋譜解析の結果ドックを分かりやすくしたのに合わせて §9.8・§9.9 を更新（列を 指し手・判定・損失（指した側から見て）・形勢（先手から見た評価値と形勢の棒）・エンジンの最善手・盤面・読み筋 に組み替え、判定は ?!・?・?? の記号でなく緩手・疑問手・悪手・最善手・定跡の札で出す（`KifuAnalysisRow::verdict()`・`effectiveLoss()`・`mateSwing()`）。先手・後手のまとめ `KifuAnalysisSummaryView`、表に出す手の絞り込み `KifuAnalysisFilter`、選んだ手の説明 `KifuAnalysisDetailView`、判定の基準と用語 `KifuAnalysisHelpDialog` を足した。列を組み替える前の列幅の保存は指し手と候補手の幅だけを引き継ぐ。下段のドックで主画面を高くしないよう、状態の説明を操作の列に置き、見出しを1行にし、表の最小の高さを見出しと2行にし、説明は高さが足りなければ畳む） |
| 2026-12-04 | 33〜41手詰問題集（各1000題・計5000題、`validation_long_20261203.json`）を追加してアプリと配布物に同梱し、詰将棋の検査・生成・詰将棋対局の判定で詰み探索エンジンを1スレッドで動かすようにしたのに合わせて、ディレクトリ構成（プロジェクトルート）の問題集の題数を更新（`TsumeMateEngineClient::requiredOptions()` に `Threads=1` を足した。KomoringHeights 1.1.0 は、複数スレッドのまま同じ接続で問い合わせを続けると同じ局面への答えが変わる。経緯と実測は tsume-play.md・tsumeshogi-collection-generation.md 第10節） |
| 2026-12-07 | 2026-12-06 の作り替え（クラスの分割・移動と層の整理）に合わせて第1章〜第18章を更新。`GameSession` を棋譜の受け手と今の窓口への操作の `MatchRecordSession` とローカル対局の画面操作の `LocalGameUiController` に分け、盤・時計・棋譜・動作状態の共通の手順を3つの司令塔が値メンバで持つ `LiveMatchDriver` に、対局の窓口の組を `GameChannels` にした（§6・§14・§15）。`UsiProtocolHandler` を純粋な状態機械 `UsiProtocolMachine` と効果を実行する `UsiEngineSession` に分けた（§7）。`CsaClient` を `LineSocketTransport`（ソケット）と `CsaProtocolSession`（Sans-I/O の状態機械）の窓口にし、通信対局の自分のエンジンを `CsaEnginePlayer` に切り出した（§12・§15）。詰将棋を `src/tsume/`（`solver/`・`play/`・`gen/`）に移し、`TsumeCertificationPipeline`・`TsumeMateEngineClient`・`TsumeLocalSolver`・`TsumeRetrogradeScreener`・`TsumeAnalysisService` に合わせた（§9.11・§18）。未確定の画面の入力の確定を `KifuDocument::Hooks` から `PendingDocumentEditors` に、棋譜を移る前の確認を `KifuNavigationController::Guards` に、UI の規則の文脈を `AppCapabilities` に、以前の版の設定の引き継ぎを `SettingsMigrator`・`AppearanceSettings::migrateLegacy`・`UiSettingsMigrator` に、定跡の操作を `JosekiBookController` に、画像の書き出しを `ImageExportController`・`ImageFileWriter` に、部品の一覧を6つのサブシステム（`m_c.record` など）にしたのに合わせた（§8・§10・§12.5・§13・§14・§17）。駒音・秒読みの `src/audio/`、CLI の実行器の `src/cli/`、`src/kifu/model/`・`src/kifu/joseki/` への移動を、ディレクトリ構成・層の規則・第18章の表に反映。同梱の詰将棋問題集を 3〜61手詰の30ファイル・計30,000題にした（43〜61手詰も配布物に入れ、検証記録 `validation_long_20261204.json`・`validation_long_20261206.json` を `resources/tsumeshogi.qrc` でアプリに内蔵）のに合わせて、ディレクトリ構成の題数を更新 |
| 2026-12-10 | 責務分離監査（Phase 1〜3）に合わせて第1章のビルド構成・ディレクトリ構成・テスト構成を更新。`MainWindowComposer` を6ドメインモジュール（`src/app/modules/`）へ分割し、実行時コントローラを `src/ui/controllers/` へ整理。P2P プロトコル/IPC 定数を `protocol/schema.json` 単一正本生成に統一し、`peer` クレートを `core`/`player`/`service` 3層 DAG へ分離。さらに `src/kifu/text/`・`src/views/render/`（`sbq_board_render` として独立させ `shogiboardq-cli` を `sbq_views`/`sbq_widgets` 非依存化）・`src/network/{csa,p2p/{peer,storage,match,lobby}}/`・`src/widgets/panels/`・`src/dialogs/{engine,joseki,kifu,match,p2p,settings,tsume}/`・`src/audio/config/`・`src/tsume/common/` へ階層整理し、ドメイン固有設定・UI 契約ヘッダと起動時マイグレータ（`src/app/appsettingsmigration.{h,cpp}`）を各所有層へ分散。`sbq_core` の `src/` ルート PUBLIC include を撤去し、`tests/CMakeLists.txt` を層別静的ライブラリ直接リンクへ近代化 |
| 2026-12-18 | 棋譜解析の結果の表の読み筋の列を、その手を指す前の局面の読み筋（先頭が「最善手（指す前）」の列の手）にしたのに合わせて §9.6・§9.8・§9.9 を更新（見出しは「読み筋（指す前）」。行の値 `KifuAnalysisRow` は変えず、表のモデルが直前の行の読み筋を出す `KifuAnalysisListModel::bestLineRow()`・`bestLineText()`。「盤面」のボタン・選んだ手の説明の「最善の進行」・右クリックの「読み筋の最初の手を定跡に登録」も同じ行の読み筋を使う。行の局面（指した後）からの読み筋は、選んだ手の説明の「実戦の進行」に出す） |
| 2026-12-21 | 簡体字中国語の画面の指し手の表記を中国語（簡体字）表記にしたのに合わせて第16章を更新（`NotationStyle::Notation::SimplifiedChinese`。「言語に合わせる」の簡体字中国語の画面で、日本語表記と同じ形の指し手の駒名を簡体字にする `KifuPresentation::kanji()`。棋譜欄・思考の表の読み筋・棋譜解析・定跡・分岐ツリー・詰将棋の画面で共通。繁体字中国語の画面は日本語表記のまま。対局開始ダイアログの人間の名前の既定値（"You" の訳）は保存せず、どの言語で保存した既定値も今の言語の訳で出す） |
| 2026-12-21 | 繁体字中国語の画面の指し手の表記も中国語（繁体字）表記にしたのに合わせて第16章を更新（`NotationStyle::Notation::TraditionalChinese`。「言語に合わせる」の繁体字中国語の画面で「歩」を「步」にする。飛・銀・馬・龍は繁体字と同じ字なので変えない） |
| 2026-12-25 | 2026-12-10 以後の作り替えに残っていた古い記述を今のコードに合わせて、第1章〜第18章を更新。合成ルートは共有の土台 `AppCoreServices` と6つのドメインモジュールの `wireInternal()`・`wireMenuActions()` と `wireCrossModule()` で説明する（§4.2〜§4.4・§10.1・§10.4・§14.2〜§14.7。`MenuActionsWiring`・`MainWindowComponents` は無い）。クラスの改名（`BoardSyncController`・`TsumeSearchUiController`・`MatchCommandController`・`NetworkEnginePlayer`・`AsyncMateQueryDriver`）、USI の停止待ちの状態の型（§7）、主画面の大きさを固定しないドックの配置（§10.5）、終局の3段階（§6・§12・§15）を直し、定跡学習の部品を §1.5・§10.3・§18 に足した |
| 2026-12-25 | 定跡ウィンドウ `JosekiWindow` から、操作列 `JosekiToolBar`・局面の行 `JosekiPositionBar`・状態表示 `JosekiStatusBar` を分けたのに合わせて §1.3・§11.3・第18章を更新（画面は変えていない。`josekiwindow_ui.cpp` は無くした） |
| 2026-12-25 | 定跡ツリーのパネル `JosekiTreeWindow` から、操作列 `JosekiTreeToolBar`・局面送り `JosekiTreeNavigationBar`・パンくず `JosekiTreeBreadcrumbBar`・ミニ盤面の枠 `JosekiTreePreviewPane` を分けたのに合わせて第1章・第11章・第18章を更新（画面は変えていない） |
| 2026-12-25 | 定跡ツリーの図 `JosekiTreeView` から、行の並びと折りたたみ `JosekiTreeRows`・図形の寸法と描画 `JosekiTreeDiagram`・検索 `JosekiTreeSearch` を分けたのに合わせて第11章・第18章を更新（画面は変えていない） |
| 2026-12-25 | 棋譜解析の結果のパネル `AnalysisResultsPanel` から、操作列と解析の進み `KifuAnalysisControlBar`・絞り込みの帯 `KifuAnalysisFilterBar`・結果の表 `KifuAnalysisTableView`・表と説明の境目 `KifuAnalysisSplitter` を分けたのに合わせて §1.3・§9.8・§11・第18章を更新（画面は変えていない） |
| 2026-12-26 | メニューウィンドウのボタン `MenuButtonWidget` から、見た目と大きさ `MenuButtonFace`・お気に入りのドラッグ `MenuFavoriteDrag` を分けたのに合わせて第11章・第18章を更新（画面は変えていない） |
| 2026-12-26 | 定跡学習の画面 `JosekiStudyDialog` から、上段の帯 `JosekiStudyTopBar`・盤 `JosekiStudyBoard`・右側 `JosekiStudySidePanel` を分けたのに合わせて第18章と [joseki-study.md](joseki-study.md) を更新（画面は変えていない） |
| 2026-12-30 | エンジンの読み筋を棋譜の変化として足せるようにしたのに合わせて第1章・第10章・§14.2・§14.5.3・第18章・付録を更新（`PvVariationController`。思考・検討の表と棋譜解析の結果の表の右クリックの「読み筋を棋譜に追加」。`AnalysisModule` が `RecordModule` の `BranchTreeEditController` を受け取って作る。表示中の手が同じまま棋譜に手を足したときに書きかけのコメントが消えていたのも直した: `CommentController::onNavigationChanged()`） |
| 2026-12-30 | 棋譜解析の結果を棋譜のコメントに残し、開いたときに結果の表と評価値グラフに戻すようにしたのに合わせて第1章・§9.6・§9.8・第10章・§14.2・第18章・付録と [kifu-analysis-judgment.md](kifu-analysis-judgment.md) を更新（コメントの行と値の対応 `AnalysisComment`、書き込む・消す・戻す `KifuAnalysisCommentController`、棋譜を読み込み終えた知らせ `KifuDocument::recordOpened()`） |
| 2026-12-31 | 画面の使い勝手の見直しに合わせて第1章・§6.4・§6.5・§9.8・§10.5・§11・§13.6・第18章・付録を更新（終局の結果をダイアログでなく棋譜欄の上の帯 `GameResultPanel` に出す（`GameResultPresenter`・`LocalGameResultText`）、強さの提案 `StrengthAdvisor`、エンジンが指すまでの間 `EngineMoveDelay`、対局中に形勢と読みを隠す `ThinkingConcealPresenter`、内蔵エンジンの最初の設定 `BuiltinEngineDefaults`、棋譜解析の判定を指した側の勝率の下がり幅にする（`UsiScore::winRatePercent()`）・グラフの判定の印 `EvaluationSeries::MoveMark`・解析中も棋譜を移れる、低い画面の配置 `DockRegistry::Arrangement::Compact` とウィンドウに収まる盤の大きさ、過去の悪手の復習帳 `MistakeDeck`・`MistakeReviewController`、詰将棋の問題一覧の部品（`TsumeCollectionHomeBar` など。[tsume-play.md](tsume-play.md)）、「最近開いた棋譜」`RecentKifuController`、ショートカットの一覧 `ShortcutListDialog`、画面の配色 `AppTheme::shade()`・`AppTheme::icon()`） |
| 2026-12-31 | 責務の分け方の監査に合わせて §6・§14・第18章を更新（対局の棋譜を始める・続ける・やめるのは `MatchRecordSession` の `beginRecordFrom()`・`resumeRecord()`・`abandonRecord()` だけにし、`LocalGameUiController` はライブ対局のセッションに触れない。P2P対局のエンジンは `P2pGameCoordinator` が `NetworkEnginePlayer` を直接持つ） |
| 2027-01-01 | 責務の分け方の監査（棋譜・設定・対局が失われる経路）に合わせて §1.5・§3.4・§8.8・§8.9・第18章を更新（保存は始めたときの写し `KifuRecordSnapshot` から書く、別の棋譜に替わったかの `KifuDocument::generation()`、通信対局の局と局の間はコメント・しおりを書けない `AppCapabilities::canAnnotateRecord`、形式で失うものに対局情報を足した `KifuExport::Loss::gameInfo`） |
| 2027-01-01 | 主画面の盤の大きさを、盤の右下の角のドラッグで変えるようにしたのに合わせて第1章・§10.5・§11.1・第18章を更新（つまみ `BoardResizeGrip` を足し、メニューとツールバーの「将棋盤の拡大」「将棋盤の縮小」と Ctrl++・Ctrl+- を廃止。主画面の大きさを変えても盤の大きさは変わらず、画面に入らないときだけ小さくする `fitBoardToScreen()`） |

<!-- chapter-0-end -->

---

<!-- chapter-1-start -->
## 第1章 プロジェクト概要とビルド手順

### 1.1 ShogiBoardQとは

ShogiBoardQは、Qt 6とC++17で構築された将棋盤アプリケーションである。以下の主要機能を持つ。

| 機能カテゴリ | 内容 |
|-------------|------|
| **対局** | 人間 vs エンジン、エンジン vs エンジン、人間同士の対局。連続対局にも対応 |
| **棋譜管理** | KIF/KI2/CSA/JKF/USEN/USI形式の読み込み・保存、分岐棋譜の管理 |
| **エンジン解析** | USI対応エンジンによる局面検討、棋譜解析、詰将棋探索 |
| **CSA通信対局** | CSAプロトコルによるネットワーク対局 |
| **局面編集** | 任意の局面をGUIで作成、SFEN文字列からの読み込み |
| **盤面画像出力** | 現在の局面を画像ファイルとしてエクスポート |
| **定跡管理** | 定跡データの閲覧、結合、移動 |
| **自動化** | 自動化 API（`--automation`）と `shogiboardq-cli`。`mcp/` の MCP サーバーから操作できる |
| **国際化** | 日本語・英語・簡体字中国語・繁体字中国語の4言語対応（メニューで切り替え、再起動で反映） |

### 1.2 技術スタック

| 項目 | バージョン/仕様 |
|------|---------------|
| C++規格 | C++17（必須） |
| GUIフレームワーク | Qt 6（Qt 5 非対応） |
| Qt モジュール | Widgets, Charts, Network, LinguistTools |
| ビルドシステム | CMake 3.16以上 |
| エンジン通信 | USI（Universal Shogi Interface）プロトコル |
| ネットワーク対局 | CSA（Computer Shogi Association）プロトコル |

### 1.3 ビルド手順

#### 前提条件

- CMake 3.16 以上
- Qt 6 の開発パッケージ（Widgets, Charts, Network, LinguistTools）
- C++17 対応コンパイラ（GCC, Clang）

#### 基本ビルド

```bash
# 構成
cmake -B build -S .

# ビルド
cmake --build build

# Ninja使用（高速）
cmake -B build -S . -G Ninja
ninja -C build

# 実行
./build/ShogiBoardQ

# GUI を起動しない JSON 出力のコマンド（mcp/ の MCP サーバーが使う）
./build/shogiboardq-cli version
# CLI の全コマンドと自動化 API の全メソッドの引数（範囲・既定値）を JSON Schema で出す
./build/shogiboardq-cli describe
# 自動化 API の既定のソケット・エンドポイントファイル・設定ファイルの場所、1メッセージの上限、エラーの分類を出す
./build/shogiboardq-cli environment
```

#### 静的解析付きビルド

```bash
# clang-tidy（未使用コード検出）
cmake -B build -S . -DENABLE_CLANG_TIDY=ON
cmake --build build

# cppcheck（未使用関数検出）
cmake -B build -S . -DENABLE_CPPCHECK=ON
cmake --build build
```

clang-tidyは以下のチェックを実行する:
- `clang-diagnostic-unused-*` — 未使用の警告
- `misc-unused-*` — 未使用コードの検出
- `clang-analyzer-deadcode.*` — デッドコード解析
- `readability-redundant-*` — 冗長なコードの検出

cppcheckは `--enable=warning,unusedFunction` で未使用関数を検出する。

#### テストビルド

```bash
cmake -B build -S . -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build
```

#### 翻訳ファイルの更新

`tr()` でラップされた文字列を追加・変更した後に、`.ts` を更新して `.qm` を作り直す:

```bash
cmake --build build --target update_translations
cmake --build build --target translations
```

新規の `unfinished` の訳を埋めたら、`resources/translations/baseline-unfinished.txt` も更新する（[第16章](#第16章-国際化i18nと翻訳)）。

### 1.4 CMakeビルド構成の概要

`CMakeLists.txt` の主要な設定:

```cmake
# Qt自動処理（.ui, MOC, リソース）
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# ソースファイルはディレクトリ別に列挙する（一覧の更新: ./scripts/update-sources.sh）
set(SRC_APP
    src/app/applicationlogging.cpp
    src/app/applicationlogging.h
    # ...
)
# ... SRC_COMMON から SRC_CLI まで、ディレクトリごとに1つ（全23。詰将棋は SRC_TSUME_SOLVER・_PLAY・_GEN の3つ）
# P2P対局の部品は SRC_P2P_PROTOCOL・SRC_P2P_NETWORK・SRC_P2P_GUI・SRC_P2P_CLI（ENABLE_P2P_PLAY のときだけ中身を入れる）

# 層別の静的ライブラリ。各ターゲットは自分の層の include ディレクトリだけを PUBLIC にし、下の層へ一方向にリンクする
qt_add_library(sbq_core STATIC ${SRC_COMMON} ${SRC_CORE} ${SRC_SERVICES} ${SRC_KIFU} ${SRC_ENGINE} ${SRC_GAME})
qt_add_library(sbq_analysis STATIC ${SRC_ANALYSIS})           # → sbq_core
qt_add_library(sbq_tsume_solver STATIC ${SRC_TSUME_SOLVER})   # → sbq_core・shidare_tsume
qt_add_library(sbq_tsume_play STATIC ${SRC_TSUME_PLAY})       # → sbq_tsume_solver・Qt6::Sql
qt_add_library(sbq_tsume_gen STATIC ${SRC_TSUME_GEN})         # → sbq_tsume_solver
# ほかに sbq_p2p_protocol・sbq_headless・sbq_network・sbq_style・sbq_widgets（models と widgets）・sbq_audio・sbq_board_render・sbq_views
qt_add_library(sbq_gui STATIC ${SRC_BOARD} ${SRC_DIALOGS} ${SRC_UI} ${SRC_AUTOMATION} ${SRC_APP} ${SRC_P2P_GUI} ${UI_FILES})
add_library(shogiboardq_static INTERFACE)                     # 互換用の集約エイリアス（= sbq_gui）

qt_add_executable(ShogiBoardQ src/app/main.cpp resources/shogiboardq.qrc ...)   # → sbq_gui
qt_add_executable(shogiboardq-cli ${SRC_CLI} ${SRC_P2P_CLI} resources/shogiboardq.qrc)  # → sbq_core〜sbq_board_render（sbq_widgets・sbq_views・sbq_gui 非依存）
```

ソースファイルは `GLOB` で集めず、`CMakeLists.txt` に列挙している。新しいファイルを追加したら、ディレクトリに対応する `SRC_*` に `.cpp` と `.h` を書き足す（`scripts/update-sources.sh` がディレクトリ別の一覧を出力する）。`.ui` ファイルは `UI_FILES` に足す。`SRC_*` はどれか1つの層別ライブラリ（`sbq_*`）に入る。各ライブラリは自分の層の include ディレクトリだけを公開し（`src/` ルートの包括公開は行わない）、下の層のライブラリだけにリンクするので、層の規則（[3.2節](#32-層間の依存ルール)）の一方向の依存を CMake でも強制する。テストのソースは `tests/CMakeLists.txt` に別に列挙し、`add_shogi_test` の既定（`sbq_style` = `sbq_core` + `Qt6::Widgets`）に加えて必要な最小層ライブラリ（`sbq_analysis`・`sbq_tsume_*`・`sbq_headless`・`sbq_network`・`sbq_widgets`・`sbq_audio`・`sbq_gui` 等）を直接リンクする。

**コンパイラ警告**: 以下の警告オプションが有効化されている:

```
-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
-Wnon-virtual-dtor -Woverloaded-virtual -Wformat=2 -Wimplicit-fallthrough
-Wunused -Wunused-function -Wunused-variable -Wunused-parameter
```

### 1.5 ディレクトリ構造

主なファイルとディレクトリだけを載せる。ソースの全体は `CMakeLists.txt` の `SRC_*`（[1.4節](#14-cmakeビルド構成の概要)）、規模は [1.6節](#16-コード規模) を参照。

#### プロジェクトルート

```
ShogiBoardQ/
├── CMakeLists.txt          # トップレベルビルド構成（ソースは SRC_* に列挙）
├── CMakePresets.json       # CMake のプリセット
├── CLAUDE.md               # 開発ガイドライン（AGENTS.md は他の AI 向けの同様の文書）
├── README.md               # プロジェクト概要
├── LICENSE                 # ライセンス
├── .clang-tidy             # 静的解析設定
├── .github/                # CI（workflows/）、Issue・PR のテンプレート
├── cmake/                  # CMake の補助ファイル
├── Shidare/                # USI エンジン兼詰将棋探索コア（git submodule。shidare 実行ファイルと shidare_tsume 静的ライブラリ）
├── src/                    # ソースコード（後述）
├── tests/                  # テストコード（tst_*.cpp と、外部エンジンの mock_*.cpp）
│   ├── fixtures/           #   テスト用の棋譜など
│   └── gui/                #   GUI シナリオ・GUI フロー・エンジン終了のハーネス（xvfb-run の上で実行）
├── mcp/                    # MCP サーバー（Python。shogiboardq-cli と自動化 API を使う）
├── resources/              # リソースファイル
│   ├── shogiboardq.qrc     # Qt リソース定義ファイル
│   ├── tsumeshogi.qrc      # 同梱の詰将棋問題集の検査結果のリソース定義
│   ├── icons/              # アプリケーションアイコン
│   ├── images/
│   │   ├── actions/        # メニュー/ツールバーアイコン
│   │   └── pieces/         # 駒画像
│   ├── sounds/             # 駒音
│   ├── licenses/           # 同梱するライセンス文書
│   ├── platform/           # プラットフォーム固有ファイル（app.rc・.desktop）
│   ├── translations/       # 翻訳ファイル（4言語の .ts と、未翻訳数のベースライン）
│   └── include-baseline.txt # include 数の上限（scripts/check-include-counts.sh）
├── data/tsumeshogi/        # 詰将棋問題集（3〜61手詰・各1000題、計30,000題。すべて配布物に同梱）と検査結果
├── docs/                   # 公開サイト（index.html・guide/・en/・zh-cn/・zh-tw/）と開発文書（dev/）
├── packaging/arch/         # Arch Linux のパッケージ定義
├── scripts/                # ビルド・配布・検査のスクリプト
└── build/                  # ビルド出力（git管理外）
```

#### ソースコード（`src/`）

ヘッダファイル（`.h`）は対応するソースファイル（`.cpp`）と同じディレクトリに配置される。`foo.cpp/.h` は `foo.cpp` と `foo.h`、`foo*.cpp` は `foo.cpp` と `foo_*.cpp` に分割したファイルを表す。
1つのクラスは原則1つの `.cpp` に書く。複数のファイルに分けているのは、段階ごとに分けた合成ルート（`mainwindowcomposer_*.cpp`）、コマンド群ごとに分けた `automationcommands_*.cpp`・`clicommands_*.cpp`、画面の組み立てを分けた `tsumeplaydialog_ui.cpp`・`tsumecollectiondialog_ui.cpp`、OS ごとに分けた `peerconfinement_posix.cpp`・`peerconfinement_win.cpp` である。
ディレクトリの並びは層の順（[3.1節](#31-レイヤー構造)）で、下の層は上の層をインクルードしない。

```
src/
├── app/                            # アプリケーションエントリーポイントと合成ルート
│   ├── main.cpp                    #   エントリーポイント
│   ├── applicationlogging.cpp/.h   #   ログの出力先と書式
│   ├── appsettingsmigration.cpp/.h #   起動時の全層設定マイグレーション統合ファサード
│   ├── mainwindow.cpp/.h/.ui       #   メインウィンドウ（.ui と閉じるときの確認・終了処理だけ）
│   ├── mainwindowcomposer*.cpp/.h  #   合成ルート。6つのドメインモジュールを依存順に生成・結線（automation 起動含む）
│   └── modules/                    #   6つのドメインモジュール（record・board・match・analysis・joseki・shell。非ウィジェット部品を std::unique_ptr で所有し、app/ 直下へ逆依存しない）
│
├── core/                           # 純粋なゲームロジック（Qt GUI非依存）
│   ├── shogitypes.h                #   手番（Turn）と駒（Piece。種類＋後手なら16。並びは fmv と同じ）
│   ├── piecerules.h                #   1組の駒の枚数・行き所のない駒・成れる段・持ち駒の並びの規則
│   ├── positionvalidator.cpp/.h    #   局面として成り立つかの検査（駒の数・玉・手番でない側への王手）と王手・合法手の数
│   ├── pvtext.cpp/.h               #   局面の上で指した読み筋の値（PvText。表記は KifuPresentation::pv）
│   ├── shogiposition.cpp/.h        #   局面の値（Position）。SFEN の読み書きと指し手の適用はここだけ
│   ├── shogiboard.cpp/.h           #   表示・局面編集に使う盤（Position を1つ持ち、変更をシグナルで知らせる）
│   ├── usiposition.cpp/.h          #   エンジンに探索させる局面（UsiPosition。開始局面・指し手の列・直前の手）
│   ├── usimove.h                   #   USI と1対1に対応する指し手（UsiMove）とマス（BoardSquare）
│   ├── shogimove.h                 #   指した手の記録（UsiMove と、動かした駒・取った駒）
│   ├── usiscore.h                  #   USI の評価値（score cp / score mate）
│   ├── boardcoordinates.h          #   盤面表示の座標と USI の指し手の対応
│   ├── boardconstants.h            #   盤の座標・サイズの定数（駒台は筋10・11、駒箱は筋12）
│   ├── boardlocation.h             #   盤面上の位置（盤・先手駒台・後手駒台・駒箱）を表す値（BoardLocation）
│   ├── enginemovevalidator.cpp/.h  #   合法手判定（fmv::Converter を境界に fmv*.cpp/.h のビットボードを使う）
│   ├── fmv*.cpp/.h                 #   合法手生成の内部（局面・ビットボード・利き・手の生成）
│   ├── shogiclock.cpp/.h           #   対局時計
│   ├── timecontrol.h               #   持ち時間の決まり（持ち時間・秒読み・加算・遅延）
│   ├── recordtime.h                #   棋譜の一手の消費時間と累計
│   ├── matchplayers.h              #   対局者（先手・後手を人間とエンジンのどちらが指すかと、その名前）
│   ├── handicaps.h                 #   手合割の表（名前・JKF の preset・開始局面）
│   ├── jishogicalculator.cpp/.h    #   持将棋の点数計算・判定
│   ├── terminaltype.cpp/.h         #   終局手の種類と、棋譜に書く終局語の対応
│   ├── shoginotation.h             #   棋譜の表記（筋・段・駒の名前・CSA の駒種）
│   ├── sfenutils.h                 #   SFEN文字列操作
│   ├── sfenvalidator.cpp/.h        #   SFEN の検査（SfenValidator。手番・手数の欄と PositionValidator の結果と、読めた局面を値で返す）
│   └── legalmovestatus.h           #   合法手判定の状態
│
├── game/                           # 対局管理（GUI に依存しない）
│   ├── matchcoordinator.cpp/.h     #   対局の司令塔（開始・着手・終局・待った・中断と再開）。手順は record()、対局者は players()。司令塔だけが使う型（終局の型・対局の設定と終局状態 MatchSessionState・中断した対局の状態）も持つ
│   ├── livematchdriver.cpp/.h      #   ローカル・CSA・P2P の3つの司令塔が値で持つ対局の共通ドライバ（盤・手順・時計・棋譜の受け手・動作状態のリースを規定の順で動かす）
│   ├── matchending.cpp/.h          #   終局の原因 MatchCause と、原因から棋譜の終局の行・エンジンへの gameover への対応（MatchEnding）
│   ├── matchrecordsink.h           #   対局の棋譜の受け手（司令塔が新しい棋譜を作らせ、確定した行を書き込み、終局で確定させる先。ローカル・CSA・P2P で共通）
│   ├── gamechannel.cpp/.h          #   対局相手の窓口 GameChannel（投了・中断・即指し・入玉宣言を対局の種類によらず同じ操作に）とローカル対局の実装 LocalGameChannel
│   ├── gamechannels.cpp/.h         #   窓口の組 GameChannels（ローカル・CSA・P2P の窓口を持ち、今の窓口 active() を動作状態から決める。棋譜の受け手は setRecordSinkAll() で全部に渡す）
│   ├── matchautosave.h             #   終局した棋譜の自動保存の指定 MatchAutoSave（ローカル対局・通信対局で同じ）
│   ├── gamemodestrategy.h          #   対局者の組別の Strategy と、Strategy が司令塔に頼む操作（MatchStrategyHost）
│   ├── humanvshumanstrategy.cpp/.h #   人間対人間の進め方
│   ├── humanvsenginestrategy.cpp/.h #  人間対エンジンの進め方
│   ├── enginevsenginestrategy.cpp/.h # エンジン同士の進め方
│   ├── matchengineseat.cpp/.h      #   対局で指すエンジン1台（枠のリース・持ち時間の出どころ・知らせ・終局の手順。Strategy と通信対局・P2P対局のエンジンの部品が持つ）
│   ├── startoptions.h              #   対局開始の設定（MatchStartOptions。手順・時間の決まり MatchTimeSettings・対局者など）
│   ├── startgamedialogdata.h       #   対局開始ダイアログで選んだ値（対局者1人の選択 PlayerChoice と対局の条件 StartGameDialogData）
│   ├── sennichitedetector.cpp/.h   #   千日手の検出
│   ├── nyugyokujudgement.cpp/.h    #   入玉宣言の判定（人間の宣言とエンジンの bestmove win で共通）
│   ├── gameboard.cpp/.h            #   対局の盤（指し手の検証と盤への適用、指した手を棋譜の1行に）
│   ├── gamestartoptionsbuilder.cpp/.h # 対局開始ダイアログの値の解釈（時間・対局者）
│   ├── timecontrolvalidator.cpp/.h #   対局開始前の時間設定の検証
│   ├── consecutivegameseries.cpp/.h # エンジン同士の連続対局（局数・手番の入れ替え・次局の計画）
│   └── p2p/                        #   P2P対局のソケットも GUI も使わない部分（決定的CBOR・署名・交渉と対局の状態機械・証跡。docs/dev/p2p-game-spec.md）
│
├── kifu/                           # 棋譜管理（GUI に依存しない）。model ← text ← formats ← kifu の直下、model ← text ← joseki の向きにだけ依存する（formats と joseki は互いに使わない）
│   ├── kifudocument.cpp/.h         #   開いている棋譜の文書（分岐ツリー・対局情報・対局の記録・上書き保存先）
│   ├── kifubranchtreebuilder.cpp/.h #  分岐ツリー構築
│   ├── analysiscomment.cpp/.h      #   棋譜のコメントに書く、1局面の解析結果（「#評価値=…」の行と値の対応）
│   ├── livegamesession.cpp/.h      #   対局中の記録セッション
│   ├── kifunavigationstate.cpp/.h  #   表示中のノード（changed() を出す）
│   ├── kifuformat.cpp/.h           #   棋譜の形式（読み込み・保存・変換で共通の KifuFormat）と判定、拡張子の表（形式・文字コード・保存の見出し）
│   ├── kifuformatregistry.cpp/.h   #   形式ごとの読み込み・書き出し・終局を書けるかの表（KifuFormatRegistry::codecFor）
│   ├── kifufilefilter.cpp/.h       #   棋譜を開く・保存するダイアログの絞り込み（拡張子の表から作る。保存の見出し・拡張子の補い）
│   ├── kifuloadparser.cpp/.h       #   棋譜の読み込み口（文字コードの判別と形式ごとの変換器への振り分け）
│   ├── kifuloader.cpp/.h           #   棋譜ファイル・貼り付け・局面を読み（KifuLoadParser をワーカーで）、文書を置き換える
│   ├── kifusavefile.cpp/.h         #   保存形式と文字コード（拡張子から）・ファイルへの書き出し・既定のファイル名
│   ├── kifuexport.cpp/.h           #   形式ごとの書き出しの表（KifuExport::lines。GUI と CLI で共通）
│   ├── kifurecordsnapshot.cpp/.h   #   保存を始めたときの棋譜の写し（分岐ツリーと対局情報）
│   ├── kifupresentation.cpp/.h     #   画面に出す棋譜の表記（指し手・読み筋・終局語。表示言語と表記の設定 NotationStyle に合わせる）
│   ├── positioncollectionfile.cpp/.h # 局面集ファイル（1行1局面）の規則（局面集ビューアと詰将棋問題一覧で共有）
│   ├── model/                      #   文書・分岐ツリー・手順の値型（text・formats・joseki が使う土台）
│   │   ├── kifubranchnode.cpp/.h       # 分岐ノード
│   │   ├── kifubranchtree.cpp/.h       # 分岐ツリー（棋譜の正本）
│   │   ├── recordentry.h               # 棋譜の1行（指した手か終局）
│   │   ├── moverecord.h                # 指す前の局面と指し手から棋譜の1行を作る（MoveRecord::play。棋譜の読み込みと対局の着手で共通）
│   │   ├── recordline.h                # 1本の手順の値（RecordLine）
│   │   ├── kifmovetext.h               # KIF 形式の指し手の文字列（KifMoveText）
│   │   ├── kifparsetypes.h             # 棋譜の読み込み結果の型（KifParseResult・KifuParseOutcome・ParseOptions）
│   │   ├── kifuencoding.h              # 棋譜ファイルの文字コードの区分（KifuEncoding）
│   │   ├── kifuexportmetadata.h        # 書き出しの文脈（対局情報と開始局面）
│   │   ├── gameinfo.cpp/.h             # 対局情報の規則（GameInfo。対局者の見出し・手合割の値）
│   │   └── gameinfokeys.h              # 対局情報の見出しの語（画面で訳す見出しの表 kTranslated）
│   ├── text/                       #   文字コード変換・テキスト書式（model のみに依存）
│   │   ├── gamedatetext.cpp/.h         # 対局情報の日付・日時の読み取り（GameDateText。棋譜ライブラリの対局日と CSA への書き出しで共通）
│   │   ├── kifutextdecoder.cpp/.h      # 棋譜・局面のテキストの文字コードの判別（KifuTextDecoder。全形式の読み込みで共通）
│   │   ├── shiftjiscodec.cpp/.h        # Shift_JIS（CP932）の変換
│   │   └── timecontroltext.cpp/.h      # 対局情報の持ち時間の書式（TimeControlText）
│   ├── joseki/                     #   定跡（設定・オプション含む）
│   │   ├── josekibook.cpp/.h           # 定跡のデータの値型 JosekiBook（局面のキーから局面の登録を引く表）と、読み書きの入口 JosekiBookFile::load/save（ワーカースレッドから呼べる）
│   │   ├── yaneuraoubookcodec.cpp/.h   # やねうら王定跡形式（YANEURAOU-DB2016）のバイト列の読み書き（YaneuraouBookCodec）
│   │   ├── josekibooksession.cpp/.h    # 開いている定跡ファイル（JosekiBook の値・変更状態・読み書き・履歴と前回のファイルの遅延読込。変えられないとき canEdit() は変更を受け付けない）
│   │   ├── josekiplayoptions.h         # 対局でエンジンの代わりに定跡手を指す条件（JosekiPlayOptions）
│   │   ├── josekisettings.cpp/.h       # 定跡ウィンドウ・取り込みの設定の宣言と引き継ぎ
│   │   ├── josekitypes.h               # 定跡手の値型 JosekiMove
│   │   ├── josekilines.cpp/.h          # 定跡を棋譜の変化に展開する・手順が定跡を外れた手を探す（JosekiLines）
│   │   ├── josekiimport.cpp/.h         # 複数の棋譜ファイルから定跡に登録する手を集める（JosekiImport）
│   │   ├── josekimovepicker.cpp/.h     # 対局で指す定跡手を選ぶ（JosekiMovePicker）
│   │   └── study/                      # 定跡学習の教材・出題・進捗（エンジンと画面に依存しない）
│   │       ├── josekicoursetypes.h, josekicoursetext.cpp/.h # 教材の型と上限・文の言語と翻訳キー
│   │       ├── josekicourseparser.cpp/.h, josekicoursecatalog.cpp/.h, josekicoursepackstorage.cpp/.h # 検査つきの読み込み・同梱と利用者のコースの探索・取り込みと書き出し
│   │       ├── josekicourselibrary.cpp/.h  # コースごとの学習の状況と絞り込みの規則（JosekiCourseLibrary）
│   │       ├── josekistudysource.h, josekibookstudysource.cpp/.h, josekireview.cpp/.h # 出題の元（コース・開いている定跡ファイル・復習）
│   │       ├── josekistudysession.cpp/.h, josekirefutationreplay.cpp/.h # 解説とドリルの状態機械・反撃の再生
│   │       ├── josekistudyprogressrepository.cpp/.h # 進捗と復習の期限（joseki_study.sqlite）
│   │       └── josekiopeningdetector.cpp/.h # 棋譜の手順から戦型・囲いを判定する
│   └── formats/                    #   形式ごとの変換器（テキストを読む。ファイルは KifuLoadParser が読んで渡す）
│       ├── kiftextparser.cpp/.h        #   KIF・KI2 の読み取り（parseKif・parseKi2。行の分類・変化の区切り・開始局面を共有）
│       ├── csatosfenconverter.cpp/.h   #   CSA の parse()（jkf・usen・usi の *tosfenconverter も形式ごとに parse() を1つ持つ）
│       ├── kifmovegrammar.cpp/.h       #   KIF・KI2 の指し手の文法（KIF の手は KI2 の手＋移動元）
│       ├── kiflinebuilder.cpp/.h       #   1本の手順の組み立て（全形式で共通。指しながら RecordEntry を作る）
│       ├── kiflexer.cpp/.h             #   KIF の字句解析（手数・消費時間・BOD。ki2lexer・csalexer も同様）
│       ├── ki2movenotation.cpp/.h      #   KI2 の指し手から移動元を決める
│       ├── jkfcodec.cpp/.h             #   JKF の値の符号表（preset と開始局面・指し手・時間・修飾語。読み込みと書き出しで共通）
│       ├── kifexporter.cpp/.h          #   KIF の書き出し（ki2・csa・jkf・usen・usi の *exporter も同様。KIF・KI2 の先頭は appendHeaderLines で共有）
│       ├── kifunodereplay.cpp/.h       #   分岐ツリーのノードを指す前の局面と一緒にたどる（KifuNodeReplay。KI2・JKF の書き出しで共有）
│       ├── usencodec.cpp/.h            #   USEN の符号表（指し手の3文字・開始局面・手順の符号化と復号。読み込みと書き出しで共有）
│       ├── csaformatter.cpp/.h, jkfformatter.cpp/.h # CSA・JKF の文字列生成
│       ├── terminalcodes.cpp/.h        #   棋譜形式ごとの終局の符号（読みと書きで同じ表）
│       ├── parsecommon.cpp/.h          # 変換器で共有する補助（行の判定・対局情報・時間の文字列）
│       ├── sfencsapositionconverter.cpp/.h # SFEN と CSA の局面表記の変換
│       ├── kifuexportcommon.cpp/.h     #   エクスポータで共通の文字列処理
│       └── bodtextgenerator.cpp/.h     #   BOD（局面図）の文字列
│
├── engine/                         # USIエンジン連携（対局の仕組みに依存しない）
│   ├── usi.cpp/.h                  #   GUI から使うエンジン1台の窓口（対局・検討の要求と、session()・thinking()・process() の窓口）
│   ├── engineslots.cpp/.h          #   エンジンの枠 E1・E2（EngineSlots。リース・取り上げの知らせ・表示の消去。対局・検討・棋譜解析・CSA 通信対局で共有）
│   ├── usienginesession.cpp/.h     #   エンジン1台への接続（プロセス・状態機械・1つのタイマー。起動と初期化・探索・ソフト復旧・終了）。GUI と CLI の実行器が共有する
│   ├── usiprotocolmachine.cpp/.h   #   USI の純粋な状態機械（UsiProtocolMachine。std::variant の状態と、送る行・タイマー・知らせの効果の列を返す）
│   ├── usimatchhandler.cpp/.h      #   対局・解析での USI のやり取り（position/go/bestmove）
│   ├── usilineparser.cpp/.h        #   受信行（info・bestmove・checkmate・option・id）を型付きの値にする
│   ├── usiinfo.h, usimessages.h    #   info 行と、option・bestmove・checkmate の値型
│   ├── usigotime.cpp/.h            #   go の時間の計算
│   ├── matchtimesource.cpp/.h      #   エンジンの思考に使う時間の出どころ（MatchTimeSource。対局時計の ClockTimeSource・固定の FixedTimeSource）
│   ├── enginemovedelay.h           #   人間と指すエンジンが、指すまでに置く間（EngineMoveDelay）
│   ├── builtinenginedefaults.cpp/.h #  内蔵エンジンの最初の設定（スレッド数・ハッシュ）
│   ├── engineprocessmanager.cpp/.h #   エンジンプロセス管理
│   ├── engineregistrationhandler.cpp/.h # エンジン登録（ワーカースレッドでの起動・USI オプションの解析・設定の保存）
│   ├── thinkinginfoformatter.cpp/.h #  info 行を思考の表・情報欄に出す値に整える
│   ├── thinkinginforow.h           #   思考の表・検討の表の1行分の表示データ
│   ├── enginesearchstatus.h        #   探索状況（探索中の手・深さ・ノード数・NPS・ハッシュ使用率）の値。info 1行ごとに1回送る
│   └── mateoracle.cpp/.h           #   詰みの問い合わせ（go mate）の部品 MateOracle と答え MateAnswer
│
├── analysis/                       # 検討・詰み探索・棋譜解析（GUI に依存しない。詰将棋の部品は tsume/）
│   ├── analysissession.cpp/.h      #   検討・詰み探索のセッション（1つのエンジンで局面を調べる）
│   ├── analysisoptions.h           #   検討・詰み探索の開始オプション
│   ├── kifuanalysissession.cpp/.h  #   棋譜解析の実行（エンジン・動作状態のリースと局面の列の解析。画面は KifuAnalysisController）
│   ├── engineanalysisrunner.cpp/.h #   局面の列を1つのエンジンで順に解析する実行器と1局面の結果（PlyAnalysis・PlyAnalysisCollector）。GUI の棋譜解析と CLI の analyze・analyze-kifu で共通
│   ├── josekistudycoordinator.cpp/.h, josekideviationanalyzer.cpp/.h # 定跡学習の進行と、定跡外の手の短い解析
│   └── matesearchposition.h        #   詰み探索に送る局面（途中局面は手順、開始局面は Position で攻方の手番に）
│
├── tsume/                          # 詰将棋（GUI に依存しない）。common ← solver ← play、common ← solver ← gen の向きにだけ依存する（play と gen は互いに使わない）
│   ├── common/                     #   詰将棋の共通制限値・設定（tsumegeneratorlimits.h・tsumeshogisettings.cpp/.h）
│   ├── solver/                     #   探索と検証の共通の土台（探索コア本体は Shidare の shidare_tsume に集約）
│   │   ├── tsumecomputescheduler.cpp/.h # 非同期タスクプール（QThreadPool）と Shidare 共有並列 df-pn プール管理
│   │   ├── tsumedefensesearch.cpp/.h   # 詰将棋対局の内蔵の判定（Shidare の solve_tsume_defense の Qt 非同期ラッパ）
│   │   ├── tsumesolutionsearch.cpp/.h  # 詰将棋の開始局面の内蔵の判定（Shidare の solve_tsume の Qt 非同期ラッパ）
│   │   ├── tsumeevaluation.h           # 詰みの判定結果（詰み・不詰・不明と手数・読み筋）
│   │   ├── tsumelocalsolver.cpp/.h     # 内蔵の詰み探索を使い回す候補の選別・読み筋の取り出し・余詰の検出（TsumeLocalSolver）
│   │   ├── tsumemateengineclient.cpp/.h # 詰み探索エンジン1台との接続（MateOracle の起動・問い合わせ・期限切れの後のソフト復旧と再起動。内蔵の証明数探索でも答えられる）
│   │   ├── tsumematecache.cpp/.h       # 手数を除いた局面のキーで引く詰みの判定結果の共有キャッシュ
│   │   ├── tsumecertificationpipeline.cpp/.h # 候補局面の4段階の認証（手数の確認 → 唯一解の検査 → 1枚の除去 → 除いた局面の検査。引き出し型 MateQuerySource）
│   │   ├── tsumeverificationjob.cpp/.h # 総予算つきの唯一解の検査（生成と CLI の余詰検査で共通）
│   │   ├── tsumeimmunefilter.cpp/.h    # 局所的に合流する余詰の検出と、見つけた余詰の型の覚え
│   │   ├── tsumeshogiverifier.cpp/.h   # 生成用の唯一解の検査（主手順の攻め手が一意か・余詰・駒余り。TsumeshogiVerifier）
│   │   └── tsumepositionops.cpp/.h, tsumethreadbudget.h # 局面の基本操作（検証・1手詰・1枚の除去）と、内蔵の探索が使う追加のスレッドの割り当て
│   ├── play/                       #   詰将棋対局・問題集・記録
│   │   ├── tsumeanalysisservice.cpp/.h # 詰将棋の局面の判定を共有するサービス（外部エンジン1台と内蔵の探索1つ・優先度つきの待ち行列・キャッシュ。呼び出し元ごとの窓口は TsumeAnalysisService::Slot）
│   │   ├── tsumeevaluationcache.cpp/.h, tsumesqlitedb.cpp/.h # 判定結果のキャッシュ（SQLite・メモリ・同梱の検査結果）と SQLite の接続
│   │   ├── tsumecollection.cpp/.h      # 詰将棋問題集のファイルの読み込みと検証（1行の規則は PositionCollectionFile）
│   │   ├── tsumebundledcollections.cpp/.h # 付属の問題集の場所と手数ごとの一覧
│   │   ├── tsumecollectionsession.cpp/.h # 開いている詰将棋の局面集（問題・挑戦状況・絞り込み・手数の判定）
│   │   ├── tsumeprogressrepository.cpp/.h # 詰将棋問題集の挑戦・正答の記録（tsume_progress.sqlite）
│   │   ├── tsumegamesession.cpp/.h     # 詰将棋対局（応手の判定。挑戦・正答の記録も付ける）
│   │   ├── tsumeplaycoordinator.cpp/.h # 詰将棋を解く画面の対局・手順の再生・応手の一覧・ヒントをまとめる
│   │   ├── tsumelinereplay.cpp/.h, tsumereplysurvey.cpp/.h, tsumereplybatchevaluator.cpp/.h # 手順の再生と玉方の別の応手、応手の一覧
│   │   └── tsumehint.cpp/.h, tsumekifuexport.cpp/.h # ヒントと、調べた手順の棋譜
│   └── gen/                        #   詰将棋の局面の生成
│       ├── tsumeshogigenerator.cpp/.h  # 詰将棋局面の自動生成・ランダム配置（候補の待ち行列・問い合わせの中継・結果の集計）
│       ├── tsumeshogipositiongenerator.cpp/.h # ランダムな候補局面の生成
│       ├── tsumeretrogradegenerator.cpp/.h # 詰将棋局面の自動生成・逆算/編集（GUI と CLI grow-tsume で共通）
│       ├── tsumeretrogradebeam.cpp/.h, tsumeretrogradebeamserializer.cpp/.h # 逆算生成の探索の状態（手数の層ごとのビーム・待ち行列・既出の記録・統計）と、チェックポイントへの書き出し・復元
│       ├── tsumeretrogradecheckpoint.cpp/.h # 逆算生成のチェックポイントファイルの形式（版・条件の照合）と原子的な保存
│       ├── tsumeretrogradescreener.cpp/.h # 逆算の成長の間の事前の選別（TsumeLocalSolver を使う）
│       ├── tsumeretrogradeportfolio.cpp/.h, tsumeretrogradesettings.h # 逆算生成の親の選び方と、設定・進み具合の値
│       ├── tsumeretrogradeops.cpp/.h   # 詰み上がり生成・1手/2手逆算・接尾辞切り出し（純粋局面演算）
│       ├── tsumepositionedits.cpp/.h   # 複合盤面変異・標的型余詰リペア（純粋局面演算）
│       ├── tsumeeditboard.cpp/.h, tsumeedittypes.h, tsumeeditrandom.h # 候補局面を組み立てる盤と、受け渡しの値・乱数の選び方
│       ├── tsumefirstmovecheck.cpp/.h  # 成長中の候補の軽い初手余詰の検査（引き出し型）
│       ├── tsumelinemetrics.cpp/.h     # 局面と詰み手順の評価（長手数評価・系統キー・類似キー算出）
│       ├── tsumeexonsplicer.cpp/.h, tsumesplicerunner.cpp/.h # 手順の接合による長手数の生成と、その実行
│       ├── tsumegeneratorrunner.cpp/.h # ランダム生成・逆算/編集・手順の接合の3つの生成器を同じ形で動かす
│       ├── tsumelineio.cpp/.h          # 生成の入力ファイル（SFEN・読み筋つき）の読み込み
│       ├── tsumecollectionwriter.cpp/.h # 詰将棋局面の一覧の書き出し
│       └── tsumeshogiexportheaderbuilder.cpp/.h # 生成した局面のファイルに付けるコメントの見出し
│
├── network/                        # 通信対局（csa/ と p2p/ は相互非依存、共有の networkengineplayer・networksettings を直下に置く）
│   ├── networkengineplayer.cpp/.h  #   CSA・P2P 通信対局で共通の自手エンジン制御
│   ├── networksettings.h           #   CSA・P2P 通信設定の宣言と旧キー引き継ぎ（NetworkSettings::migrateLegacy）
│   ├── csa/                        #   CSA 通信対局（csaclient・linesockettransport・csaprotocolsession・csatypes・csagamecoordinator・csagamechannel・csagameprogress・csagamesummary*・csalogin・csagameseries・csaverdictwait・csamoveconverter）
│   └── p2p/                        #   P2P 通信層（{peer, storage} ← match ← lobby の非循環 DAG）
│       ├── peer/                   #     通信プロセス起動・サンドボックス閉じ込め・IPC（peerprocess・peerconfinement*・peeripc*・p2ptransport）
│       ├── storage/                #     プレイヤー鍵・記録・証跡・既知相手・プロフィール保管
│       ├── match/                  #     P2P 対局司令塔・チャネル・時計監視（p2pgamecoordinator・p2pgamechannel・p2pclockmonitor）
│       └── lobby/                  #     ロビー・プレゼンス・ビルド使用期限（p2plobbyservice・p2pfriendpresence・p2pbuildexpiry）
│
├── style/                          # ウィジェットの書体・見た目・UI 共通契約（QWidget に依存する。analysis・network の上、models の下の層）
│   ├── applicationfonts.cpp/.h     #   表示言語に応じた書体
│   ├── applicationstyle.cpp/.h, applicationrendering.cpp/.h # アプリ全体のスタイルと描画の設定
│   ├── movefont.h                  #   指し手・読み筋の書体の規則（表のモデルの FontRole と KifuMoveDelegate で共通）
│   ├── apptheme.cpp/.h, tablestyles.h # 共通テーマ（色のトークン・全体のスタイルシート・役割のプロパティ）と表のスタイルシート
│   ├── themecolors.cpp/.h, themeicons.cpp/.h # 画面の配色（明るい・暗い）と、色・線画のアイコンの読み替え（AppTheme::shade・themed・icon）
│   ├── automationmeta.h, branchtreeitemroles.h # 自動化 API とウィジェット・ダイアログ間で共有するプロパティ・ItemDataRole 契約ヘッダ
│   ├── imagefilewriter.cpp/.h      #   画像のファイルへの書き出し（形式・品質・エラーの文。盤・評価値グラフの画像の保存で共通）
│   ├── screenshotservice.cpp/.h    #   スクリーンショットの PNG 保存（自動化 API とデバッグ用のショートカット）
│   ├── plaintooltip.cpp/.h         #   外から来た文字列を文字のまま出すツールチップ（plainToolTip。models・widgets で共通）
│   ├── boardappearance.cpp/.h      #   対局画面の外観（駒のセット・配色・見た目）の持ち主（state()・apply()・変更の知らせ）
│   ├── appearancestate.h           #   外観をまとめた値 AppearanceState
│   ├── appearancesettings.cpp/.h   #   外観と外観ダイアログの設定の宣言の表（AppearanceSettings）
│   ├── boardcolors.h, boardvisuals.h #  盤の配色（設定のキーと表示名の表）と質感の値
│   ├── boardappearancecatalog.cpp/.h #  盤・駒台・対局者情報・背景の見本と、おすすめの組み合わせ（Combination）
│   ├── boardcolorpresets.cpp/.h    #   盤・駒台・背景のおすすめ配色（「詳細」の配色のコンボ）
│   ├── piecestylecatalog.cpp/.h    #   駒のセットの表 PieceStyleCatalog（ID・分類・表示名・画像の場所）
│   └── pieceimageprovider.cpp/.h   #   駒の画像の解決とキャッシュ（駒のセットは BoardAppearance）
│
├── models/                         # Qtモデルと表示用データ（services 非依存）
│   ├── kifurecordlistmodel.cpp/.h  #   棋譜欄のモデル（行は分岐ツリーのノード）
│   ├── kifubranchlistmodel.cpp/.h  #   分岐候補欄のモデル
│   ├── kifuanalysislistmodel.cpp/.h # 棋譜解析の結果の表のモデル（行は KifuAnalysisRow の値）
│   ├── kifuanalysisrow.h           #   棋譜解析の結果の表の1行（作った後は変えない値）
│   ├── shogienginethinkingmodel.cpp/.h # 思考の表のモデル（行は ShogiInfoRecord の値）
│   ├── shogiinforecord.cpp/.h      #   思考の表の1行（エンジンの info 1件）
│   ├── enginestatusmodel.cpp/.h      #   エンジン1台の情報欄（エンジン名・探索状況・予想手）と通信ログの行の知らせ
│   ├── evaluationseries.cpp/.h     #   評価値グラフの点（先手から見た評価値の列が2本・系列名・解析した手順の番号）
│   ├── josekitablemodel.cpp/.h     #   定跡ウィンドウの表のモデル（データは kifu/joseki/josekibooksession。予想応手の無い手には導いた応手を出す）
│   ├── kifuanalysisfilter.h        #   棋譜解析の結果の表に出す手の絞り込み
│   ├── notationtextcache.h, scoretext.cpp/.h # 表記の設定ごとの表示の文字列の覚えと、詰みの評価値の表記
│   ├── tsumereplylistmodel.cpp/.h  #   詰将棋対局の「応手の一覧」の表
│   └── gameinfoeditmodel.cpp/.h    #   対局情報の表の中身と編集の履歴
│
├── views/                          # 盤の描画と入力（render/ ← views/ 直下）
│   ├── render/                     #   ステートレス盤面描画コア（sbq_board_render。sbq_widgets 非依存、CLI render-board と GUI で共有）
│   │   ├── boardgeometry.cpp/.h        # 盤・マス・駒台のセル・座標の文字・対局者カードの位置（ウィジェット座標）
│   │   ├── boardoverlays.h             # 盤面ハイライト層・矢印値型（BoardArrow）
│   │   ├── boardrenderer.cpp/.h        # 盤面描画パイプライン
│   │   ├── boardstaticlayer.cpp/.h     # 局面によらない部分（背景・盤の木肌と縁・影・罫線・星・駒台の木肌）の画像
│   │   ├── boardsurfacepainter.cpp/.h  # 盤・駒台の木肌と縁の描画
│   │   └── piecepainter.cpp/.h         # 駒の描画（倍率と影、持駒の重ね描き）
│   ├── shogiview.cpp/.h            #   将棋盤描画ビュー（状態・入力・描画・クリック位置からマスへの変換）
│   ├── boardchromewidget.cpp/.h    #   盤に重ねる対局者カード（先手・後手の PlayerCard）・編集終了ボタン・駒箱の先後切り替え
│   ├── boardresizegrip.cpp/.h      #   主画面の盤の右下の角に置く、大きさを変えるつまみ
│   ├── playercard.cpp/.h           #   対局者1人のカード（手番の札・名前・時計を子に持ち、place() で並べる）
│   ├── shogiviewhighlighting.cpp/.h #  ハイライト・矢印
│   └── boardviewerwidget.cpp/.h    #   盤と縮小・拡大・回転・局面送り（読み筋・局面集・詰将棋・外観の見本で共通）
│
├── widgets/                        # 汎用カスタムウィジェット部品（直下は widgets/panels/・models/ 非依存）とドック固有パネル（panels/）
│   ├── panels/                     #   MainWindow ドック固有パネル（recordpane・thinkingpanel・pvtableview・thinkingtableview・engineinfowidget・considerationpanel・analysisresultspanel・kifuanalysis*・gameinfopane・josekiwindow・josekitoolbar・josekipositionbar・josekistatusbar・josekitableview・josekitree*・branchtreeview・branchnodeitem・branchtreelayout・evaluationchartwidget・evaluationchartview・evaluationchartrange・logpanel・usilogpanel・csalogpanel・commenteditorpanel・gameresultpanel・menuwindow・menubuttonwidget・tableheaderview・incrementaltableview・recordhighlightdelegate 等）
│   ├── appdialog.cpp/.h, dialogutils.cpp/.h, dialogfontscale.cpp/.h, appnotice.cpp/.h, unsavedchangesprompt.cpp/.h # ダイアログ共通基盤
│   ├── fontsizehelper.cpp/.h, fontsizecontrol.cpp/.h, panelbutton.cpp/.h, stepbuttons.cpp/.h, toolbarwidth.h # パネル・文字サイズ共通部品
│   ├── editactions.cpp/.h, actionbinding.cpp/.h, columnwidthmemory.cpp/.h, recentfilesmenu.cpp/.h, settingsformbinding.cpp/.h # 操作・履歴・設定バインディング
│   ├── engineselector.cpp/.h, timecontroleditor.cpp/.h, timecontrolpanel.cpp/.h, filepickerrow.cpp/.h, paginationbar.cpp/.h, pvmovestrip.cpp/.h, soundequalizerbox.cpp/.h # 再利用可能フォーム部品
│   ├── itemtext*.cpp/.h, kifumovedelegate.h, pvtextdelegate.h, tablebuttondelegate.h, tablemodelutils.h, numericrightaligncommadelegate.h # 表描画・デリゲート汎用部品
│   └── concealcover.cpp/.h, collapsiblegroupbox.cpp/.h, elidelabel.cpp/.h, flowlayout.cpp/.h, globaltooltip.cpp/.h, apptooltipfilter.cpp/.h, wrappedlabel.cpp/.h, longlongspinbox.cpp/.h, countspinbox.cpp/.h # 汎用小部品
│
├── board/                          # 盤面編集・操作
│   ├── boardinteractioncontroller.cpp/.h # 盤のクリックを移動元・移動先にして行き先へ渡し、ハイライトを出す
│   ├── boardinputroute.h           #   盤で指した手の行き先（BoardInputRoute: つまめるか・局面編集中か・着手・編集中の右クリック）
│   ├── positioneditsession.cpp/.h  #   局面編集（開始・終了・編集メニュー・編集中の着手）
│   └── positioneditrules.cpp/.h    #   局面編集の規則（駒の移動・成・不成・先後の巡回・盤を空にする。Position を変える関数）
│
├── dialogs/                        # ダイアログ実装（直下は共通 promotedialog・versiondialog のみ、機能別 7 サブディレクトリに分類。各 .ui は同名 .cpp と同ディレクトリ）
│   ├── promotedialog.cpp/.h/.ui    #   成/不成選択ダイアログ（主画面と詰将棋画面で共通）
│   ├── versiondialog.cpp/.h/.ui    #   バージョン情報ダイアログ
│   ├── engine/                     #   エンジン登録・設定変更・オプション説明・enginedialogsettings.h
│   ├── joseki/                     #   定跡手編集・定跡結合・定跡取り込み・定跡利用オプション、定跡学習（コース一覧 josekicoursedialog・josekicoursedetailpane、学習画面 josekistudydialog・josekistudytopbar・josekistudyboard・josekistudysidepanel・josekistudypanels・josekidrillstrip・josekistudystatuspresenter）
│   ├── kifu/                       #   棋譜保存・棋譜貼り付け・棋譜解析・過去の悪手の復習・読み筋盤・SFEN局面集
│   ├── match/                      #   対局開始・対局者設定・CSA接続/待機・持将棋点数
│   ├── p2p/                        #   P2P対局ウィンドウ・各タブパネル・確認・鍵管理ダイアログ
│   ├── settings/                   #   外観・書体・駒音・秒読み音声・評価値グラフ設定・ショートカットの一覧のダイアログ
│   └── tsume/                      #   詰み探索・詰将棋対局・問題集・カード/プレビュー・局面生成ダイアログ
│
├── audio/                          # 音（Qt Multimedia の依存をここに閉じ込める。core・common・services だけを使う）
│   ├── config/                     #   音声値型・設定キー（soundsettings.h・piecesoundtone.h・byoyomisoundcue.h。再生器実体非依存で dialogs からも参照可）
│   ├── piecesoundplayer.cpp/.h     #   駒音の再生（piecesoundprocessor が音質の加工）
│   └── byoyomisoundplayer.cpp/.h   #   対局時計の秒読み・カウントダウンの音声
│
├── ui/                             # UI層（policy ← presenters ← controllers の向きにだけ依存する）
│   ├── presenters/                 #   表示への反映
│   │   ├── kifudisplaypresenter.cpp/.h # 棋譜欄・分岐候補欄・分岐ツリーに、表示中の手と手順を映す
│   │   ├── playerinfopresenter.cpp/.h  # 盤の対局者名の表示
│   │   ├── josekiopeningpresenter.cpp/.h # 戦型・囲いのステータスバーの表示
│   │   ├── timedisplaypresenter.cpp/.h # 時計の表示
│   │   ├── evaluationgraphpresenter.cpp/.h # 評価値グラフの点（EvaluationSeries）の書き手
│   │   ├── boardarrowactions.cpp/.h        # 盤の矢印を出すかの4つの切り替え（QAction）とその保存
│   │   ├── candidatearrowpresenter.cpp/.h  # 盤の矢印（検討・対局のエンジンの読みと定跡手）
│   │   ├── gameresultpresenter.cpp/.h      # 終局の結果の帯（棋譜欄の上）を出す・消す
│   │   ├── thinkingconcealpresenter.cpp/.h # 対局中に形勢と読みを隠す
│   │   ├── enginedisplaypresenter.cpp/.h   # エンジンの表示の持ち主（枠 E1・E2 とモデルの結び・検討の表示・2つ目のエンジン欄・系列名・消去）
│   │   ├── usimodelbinding.cpp/.h      # エンジン1台とモデルを結ぶ
│   │   ├── notificationpresenter.cpp/.h # エラー・情報の知らせのダイアログ
│   │   └── kifuanalysisrowpresenter.cpp/.h # 棋譜解析の1局面の結果を結果の表の1行にする
│   ├── controllers/                #   利用者操作の処理（実行時対局/解析/ファイル/画面操作と uisettingsmigrator）
│   │   ├── boardmovecontroller.cpp/.h      # 主画面の BoardInputRoute。盤で指した手を動作状態に応じて処理する
│   │   ├── boardsynccontroller.cpp/.h      # 表示中の手の局面に盤を合わせ、指し手のハイライトを示す
│   │   ├── mainwindowactions.cpp/.h        # 新規・局面編集の開始/終了などモジュール横断操作
│   │   ├── matchrecordsession.cpp/.h       # 全対局共通の棋譜の受け手
│   │   ├── localgameuicontroller.cpp/.h, matchcommandcontroller.cpp/.h, sessionresetcoordinator.cpp/.h # ローカル対局操作・投了/中断コマンド・セッションリセット
│   │   ├── localgameresulttext.cpp/.h      # 終局の結果の帯の見出しと説明の文
│   │   ├── mainwindowappearancecontroller.cpp/.h # 盤の拡大・縮小・反転とウィンドウの外観
│   │   ├── considerationuicontroller.cpp/.h # 検討タブの操作を検討のセッションへ伝える
│   │   ├── kifuanalysiscontroller.cpp/.h   # 棋譜解析の開始・中止と進行の表示
│   │   ├── kifuanalysiscommentcontroller.cpp/.h # 棋譜解析の結果を棋譜のコメントに書き込む・消す・結果の表に戻す
│   │   ├── mistakequestions.cpp/.h, mistakereviewcontroller.cpp/.h # 解析の結果の行を悪手の問題にする変換と、過去の悪手の復習
│   │   ├── tsumesearchuicontroller.cpp/.h  # 詰み探索の開始・中止・画面進行
│   │   ├── branchtreeeditcontroller.cpp/.h # 分岐ツリーの編集と盤上の変化の記録
│   │   ├── commentcontroller.cpp/.h        # 表示中の手のコメント・しおりの表示と編集（別の手へ移る前の未更新のコメントの確認）
│   │   ├── josekiwindowcontroller.cpp/.h   # 定跡ウィンドウの表示・更新・着手・棋譜への展開
│   │   ├── josekibookcontroller.cpp/.h     # 定跡ウィンドウからの定跡の操作（ファイルの開く・新規・保存・履歴、定跡手の追加・編集・削除、マージ、ドロップ、閉じるときの確認）
│   │   ├── josekiregistrationcontroller.cpp/.h # 思考の表・棋譜解析の結果の表の右クリックと盤で指した手から、定跡に手を登録する
│   │   ├── menuwindowcontroller.cpp/.h     # メニューウィンドウの表示
│   │   ├── languagecontroller.cpp/.h       # 言語・棋譜表記の切替
│   │   ├── colorschemecontroller.cpp/.h    # 「画面の配色」のメニュー
│   │   ├── pvboardcontroller.cpp/.h        # 読み筋のクリック
│   │   ├── pvvariationcontroller.cpp/.h    # 思考・検討の表と棋譜解析の結果の表の右クリックから、読み筋を棋譜の変化として足す
│   │   ├── usicommandcontroller.cpp/.h     # USIコマンドの送信
│   │   ├── imageexportcontroller.cpp/.h    # 盤・評価値グラフの画像のクリップボードへのコピーと、形式を選んだファイルへの保存
│   │   ├── kifufilecontroller.cpp/.h       # 棋譜の文書とファイル（開く・保存・上書き・自動保存・貼り付け）と局面集ビューア
│   │   ├── recentkifucontroller.cpp/.h     # 「最近開いた棋譜」のメニュー
│   │   ├── kifuclipboardcontroller.cpp/.h  # 棋譜・局面のクリップボードへのコピー
│   │   ├── pendingdocumenteditors.h        # 未確定の画面の入力（対局情報欄・コメント欄）をまとめて確定・問い合わせる（PendingDocumentEditors）
│   │   ├── dialoglauncher.cpp/.h           # メニューから開くダイアログの起動
│   │   ├── kifunavigationcontroller.cpp/.h # 棋譜ナビゲーション（局面送りの6つの QAction・分岐）
│   │   ├── csagameuicontroller.cpp/.h      # 通信対局の画面（接続ダイアログ・待機ダイアログ・結果・ステータスバー・盤の反転）
│   │   ├── p2pgameuicontroller.cpp/.h, p2poffercontroller.cpp/.h, p2precordscontroller.cpp/.h # P2P対局の画面・申し出・記録操作
│   │   ├── settingsresetcontroller.cpp/.h, uisettingsmigrator.cpp/.h # 設定の初期化と UI 列幅等の旧設定引き継ぎ
│   │   ├── josekistudyuicontroller.cpp/.h, josekicoursepackcontroller.cpp/.h # 定跡学習を開く操作・「コース管理」（取り込み・書き出し・削除）
│   │   └── debugscreenshotshortcut.cpp/.h  # F12 でスクリーンショットを撮る（デバッグビルド専用）
│   ├── policy/                     #   動作状態からの規則
│   │   ├── appcapabilities.h            # 動作状態と対局の文脈から決まる、アプリ全体の機能の可否と表示の規則の表（AppCapabilities）
│   │   ├── uistatepolicymanager.cpp/.h  # 動作状態ごとのメニュー・ボタンの有効/無効（AppCapabilities の表から決める）
│   │   └── operationpolicy.cpp/.h       # 盤の手の行き先・棋譜を移って・変えてよいか・人間が指せる手番か・対局が進行中か
│   └── docks/                      #   ドック（docksettings も所有層に同梱）
│       ├── dockregistry.cpp/.h          # ドックの表（DockSpec）から作成・規定の配置・状態の保存と復元
│       ├── floatingdockwidget.cpp/.h    # 浮動時に独立したウィンドウにし、個別の固定のチェックを出すドック
│       ├── docklayoutmanager.cpp/.h     # 名前付きレイアウト・起動時のレイアウト・ドックの固定
│       └── docksettings.cpp/.h          # ドックの配置・名前付きレイアウトの設定
│
├── services/                       # クロスカッティングサービス（ドメイン固有設定は各所有層へ分散済み）
│   ├── setting.h                   #   設定1項目の宣言（Setting<T>: キーと既定値。範囲付き・構造体・配列の BoundedSetting・StructSetting・ListSetting・StructListSetting）
│   ├── settingscommon.cpp/.h, settingsstore.cpp/.h # 設定ファイルのパスと共有ストレージ
│   ├── appsettings.h, gamesettings.cpp/.h, analysissettings.cpp/.h # コア設定（音声・定跡・詰将棋・通信・ドック・エンジンダイアログ設定は各所有層に配置）
│   ├── boardsquaresize.h           #   盤のマスの幅の範囲（盤の描画・設定・CLI 盤面画像で共有）
│   ├── soundequalizer.h            #   3バンドEQ設定値型（audio と widgets の共有契約）
│   ├── engineprofilestore.cpp/.h   #   登録エンジンの設定（一覧・USIオプション・先読みの設定）の保存形式を知る唯一の場所
│   ├── engineoption.h, engineentry.h # USIオプション・登録エンジンの値型
│   ├── registeredengines.cpp/.h, builtinengines.cpp/.h # 登録エンジンと内蔵エンジンの解決
│   ├── engineselectionsettings.cpp/.h   #   機能ごとに選んだエンジンの保存
│   ├── strengthadvisor.cpp/.h      #   段級位のエンジンとの勝敗の記録と、次に勧める強さ
│   ├── apppaths.h, appidentity.h   #   アプリ名と設定・データ・キャッシュの置き場所
│   ├── applicationtranslations.cpp/.h # 起動時の言語と翻訳の読み込み
│   ├── notationstyle.cpp/.h        #   表示言語と棋譜の表記の設定（NotationStyle。ApplicationTranslations が決め、KifuPresentation が読む）
│   ├── settingsmigrator.cpp/.h     #   コア設定の以前の版の形式からの引き継ぎ（全層統合は app/appsettingsmigration）
│   └── settingsnotifier.cpp/.h     #   設定の変更をアプリの中の受け手に知らせる
│
├── common/                         # 共有の土台（ログ・エラー通知・共有状態など。GUI・詰将棋固有定数は上位所有層へ隔離）
│   ├── appactivitystate.cpp/.h     #   アプリがいま何をしているか（AppActivityState）と持ち主のリース（ActivityLease）
│   ├── logcategories.cpp/.h        #   ログカテゴリ
│   ├── errorbus.cpp/.h             #   エラー通知バス
│   ├── recentfilelist.h            #   最近使ったファイルの一覧（新しい順・重複なし・上限つき。定跡・局面集・「最近開いた棋譜」で共通）
│   ├── asynctaskrunner.h           #   世代番号・協調キャンセル・例外の封じ込めつきの単発のバックグラウンド実行
│   ├── boundedcache.h, boundedfile.h #  上限つきのキャッシュと、上限つきでファイルを読む BoundedFile::read
│   ├── executabledirectory.cpp/.h  #   実行ファイルの実体のフォルダ（翻訳・ライセンス文書・P2P対局の通信プロセスの置き場所）
│   ├── systemspec.cpp/.h           #   CPU コア数・搭載メモリなどの実行環境検出
│   └── threadtypes.h               #   スレッド間で使う共通型（ジョブの世代番号・キャンセルフラグ）
│
├── automation/                     # 自動化 API（--automation）
│   ├── automationserver.cpp/.h     #   QLocalServer で改行区切りの JSON-RPC 2.0 を待ち受け
│   ├── automationdispatcher.cpp/.h #   JSON-RPC の解析とメソッド表（GUI 非依存）。呼ぶ前に引数を表で検査し既定値を補う
│   ├── automationcommands*.cpp     #   メソッド。x.y は automationcommands_x.cpp（名前空間ごとに1ファイル）、登録の一覧は automationcommands.cpp
│   ├── automationactionpolicy.cpp/.h # 実行してよい QAction の許可リスト
│   ├── automationwidgets.cpp/.h    #   ウィンドウ列挙・部品の検索・操作可否の検査・内容の列挙
│   ├── automationwidgetadapters.cpp/.h # 部品の型ごとの読み（widget.text）と書き（widget.setValue）の表
│   ├── automationinteractions.cpp/.h # 応答の後に行う UI 操作の予約・実行直前の再検査・結果の記録（ui.interaction）と遅延呼び出し AutomationDeferredCall
│   ├── automationselectorregistry.cpp/.h # 部品の識別子（@widget-N）の表
│   └── automationinput.cpp/.h      #   通常のマウス入力（sendClick・sendDrag）
│
├── headless/                       # CLI・自動化 API・MCP が共有する GUI 非依存の部品（core・common・services・kifu・game を使う。engine・analysis・tsume・network・game/p2p は使わない）
│   ├── errorkinds.cpp/.h           #   エラーの分類 ErrorKind と語（slug）・JSON-RPC のコードの表、分類つきの失敗 Failure
│   ├── paramspec.cpp/.h            #   引数の表の部品 ParamSpec・OperationSpec（JSON Schema の出力と検査）
│   ├── automationmethodspecs.cpp/.h #  自動化 API の全メソッドの引数の表 AutomationMethodSpecs（CLI の describe も出す）
│   ├── automationendpoint.cpp/.h   #   自動化 API の接続先（既定のソケット・エンドポイントファイル・1メッセージの上限。サーバーと CLI の environment で共通）
│   ├── outputpath.cpp/.h           #   書き出し先の事前検査 OutputPath::check（CLI の出力先と kifu.save で共通）
│   ├── inputpath.cpp/.h            #   読むファイルの事前検査 InputPath::check（CLI の入力と kifu.load で共通）
│   ├── kifuconversionservice.cpp/.h #  棋譜の形式変換
│   └── recordjson.cpp/.h           #   棋譜の行の JSON（CLI の convert-kifu と自動化 API の kifu.get で共通）
│
└── cli/                            # shogiboardq-cli（GUI を起動しない JSON 出力コマンド。mcp/ が使う）
    ├── main.cpp                    #   エントリーポイント
    ├── clicommands*.cpp/.h         #   各コマンド（コマンド群ごとに _basic・_engine・_tsume・_splice・_p2p に分ける。describe は引数の表を JSON Schema で、environment は場所・上限・エラーの分類を出す）
    ├── clicommandspecs.cpp/.h      #   全コマンドの引数の表 CliCommandSpecs（オプションの登録・使い方の文・JSON への変換と検査）
    ├── cliargs.cpp/.h              #   表で読んだ引数の解釈（parse()・局面 resolvePosition()・エンジン resolveEngine()）
    ├── clioutput.cpp/.h            #   JSON 出力（失敗は fail(Failure)・fail(ErrorKind, ...)・failEvent(ErrorKind, ...)）
    ├── cliasyncjobloop.h           #   非同期のコマンドで共通のイベントループ・停止の監視・終了コード
    ├── enginecatalog.cpp/.h        #   登録エンジンの名前解決
    ├── sfenvalidationjson.cpp/.h   #   SFEN の検査結果の JSON（validate-sfen）
    ├── matesearchrunner.cpp/.h     #   登録エンジンで詰み探索（MateOracle の1回の問い合わせ）
    ├── tsumeverificationrunner.cpp/.h # 余詰の検査（TsumeVerificationJob を AsyncMateQueryDriver で回す）
    ├── matchverificationservice.cpp/.h # P2P対局の証跡ファイルの検証（verify-match）
    ├── boardimagerenderer.cpp/.h   #   SFEN から盤面画像を描画（render-board。views/render のステートレス描画コア sbq_board_render を使う。cli で views/render を使うのはこれだけ）
    └── clistopwatcher.cpp/.h       #   長時間コマンドの停止要求の監視
```

### 1.6 コード規模

`src/` 配下の `.cpp` と `.h` の数と行数（概数。2026-12-07 時点）。

| ディレクトリ | ファイル数 | 行数 | 概要 |
|-------------|-----------|------|------|
| `app/` | 21 | 2,780 | メインウィンドウ、エントリーポイント、合成ルート、棋譜の受け手（`MatchRecordSession`）とローカル対局の画面（`LocalGameUiController`） |
| `core/` | 52 | 5,960 | 純粋ゲームロジック |
| `game/` | 35 | 3,180 | 対局管理（3つの司令塔の共通ドライバ `LiveMatchDriver` を含む） |
| `game/p2p/` | 32 | 5,710 | P2P対局のソケットも GUI も使わない部分 |
| `kifu/` | 26 | 3,200 | 棋譜管理（model・joseki・formats を除く） |
| `kifu/model/` | 20 | 2,430 | 文書・分岐ツリー・手順の値型 |
| `kifu/joseki/` | 13 | 2,600 | 定跡 |
| `kifu/formats/` | 54 | 5,990 | フォーマット変換器 |
| `engine/` | 30 | 4,850 | USIエンジン連携 |
| `analysis/` | 8 | 990 | 検討・詰み探索・棋譜解析 |
| `tsume/solver/` | 32 | 6,780 | 詰将棋の探索と検証の土台 |
| `tsume/play/` | 26 | 4,510 | 詰将棋対局・問題集・記録 |
| `tsume/gen/` | 41 | 8,830 | 詰将棋の局面の生成 |
| `network/` | 27 | 4,290 | CSA通信対局 |
| `network/p2p/` | 36 | 7,330 | P2P対局の通信プロセスとの IPC・鍵・記録・司令塔 |
| `style/` | 29 | 2,360 | ウィジェットの書体と見た目（スタイル・テーマ・表のスタイルシート・外観） |
| `audio/` | 6 | 1,000 | 駒音・秒読みの音声 |
| `board/` | 7 | 920 | 盤面操作 |
| `ui/presenters/` | 22 | 1,920 | 表示への反映 |
| `ui/controllers/` | 51 | 6,070 | 利用者操作の処理（棋譜の読み書き・ナビゲーション・ダイアログの起動を含む） |
| `ui/policy/` | 5 | 670 | 動作状態からの規則（機能の可否の表・メニューとボタンの有効/無効・盤の手の行き先） |
| `ui/docks/` | 6 | 930 | ドックの表とレイアウト |
| `ui/`（直下） | 2 | 140 | スクリーンショットの保存 |
| `views/` | 24 | 4,260 | 将棋盤描画 |
| `widgets/` | 125 | 17,500 | カスタムウィジェット |
| `dialogs/` | 110 | 18,010 | ダイアログ（P2P対局のウィンドウを含む） |
| `models/` | 27 | 2,640 | Qtモデル・表示用データ |
| `services/` | 36 | 2,870 | 横断サービス・設定の宣言 |
| `common/` | 16 | 950 | 共有の土台（ログ・エラー通知・共有状態・非同期実行） |
| `headless/` | 16 | 1,180 | CLI・自動化 API・MCP が共有する GUI 非依存の部品 |
| `automation/` | 33 | 3,590 | 自動化 API |
| `cli/` | 28 | 3,380 | `shogiboardq-cli` |
| **合計** | **996** | **約137,800** | |

### 1.7 リソース構成

```
resources/
├── shogiboardq.qrc             # Qtリソース定義（画像・翻訳のバンドル）
├── tsumeshogi.qrc              # 同梱の詰将棋問題集の検査結果のリソース定義
├── icons/
│   ├── shogiboardq.icns        # macOS用アイコン
│   ├── shogiboardq.ico         # Windows用アイコン
│   └── shogiboardq.png         # 汎用アイコン（linux/・windows/ にサイズ別）
├── images/
│   ├── actions/                # ツールバー・メニューのアクションアイコン
│   └── pieces/                 # 駒画像（先手/後手、各駒種）
├── sounds/                     # 駒音
├── licenses/                   # 同梱するライセンス文書
├── platform/                   # プラットフォーム固有ファイル（app.rc・.desktop など）
└── translations/
    ├── ShogiBoardQ_ja_JP.ts    # 日本語翻訳ソース
    ├── ShogiBoardQ_en.ts       # 英語翻訳ソース
    ├── ShogiBoardQ_zh_CN.ts    # 簡体字中国語翻訳ソース
    ├── ShogiBoardQ_zh_TW.ts    # 繁体字中国語翻訳ソース
    └── baseline-unfinished.txt # 未翻訳数のベースライン（CI が増加を検査）
```

### 1.8 テスト構成

```
tests/
├── CMakeLists.txt                  # テスト用ビルド構成（add_shogi_test で1本ずつ登録する）
├── tst_*.cpp                       # 単体テスト。add_shogi_test 既定（sbq_style）に加えて必要な最小層ライブラリ（sbq_*）へ直接リンクする
├── mock_usi_match.cpp              # 本体のUSI通信経路で使うテスト用エンジン
├── tst_layer_dependencies.cpp      # 層の依存規則の検査（3.2節）
├── tst_structural_kpi.cpp          # ファイルの行数の上限などの構造の検査
├── kifu_test_helper.h ほか          # テスト共通の補助（test_replay.h は手順から局面列・指し手列を作る TestReplay、branchtree_test_util.h は分岐ツリーに手を足す・探す TestTree）
├── mock_*.cpp                      # テスト用の偽エンジン（USI・詰み探索）
├── test_*.py                       # scripts/ の Python スクリプトのテスト
├── fixtures/                       # テスト用の棋譜（KIF・KI2・CSA・JKF・USEN・USI）と局面集
├── tsumeshogi_stubs/               # 詰将棋の生成器のテスト用のスタブ（usienginesession.h）
└── gui/                            # GUI シナリオ・GUI フロー・エンジン終了のハーネス
```

`tst_*.cpp` は154本で、`add_shogi_test` で1本ずつ登録する。ほかに、MCP サーバーの Python テスト `tst_mcp_python`、詰将棋の検査の Python テストなども `ctest` に登録する。実行方法は次のとおり。

- 単体テスト: `ctest --test-dir build -j8 -E tst_mcp_python`
- MCP サーバーのテスト: `python3 -m pytest -q mcp/tests`（`mcp/tests/`）
- GUI のテスト: `python3 tests/gui/prepare.py` でビルドしてから、`xvfb-run` の上で `tests/gui/run.py` などを実行する（`tests/gui/README.md`）

### 1.9 開発環境

- **IDE**: Qt Creator を使用
- **ビルドジェネレータ**: Ninja 推奨（Makeより高速）
- **compile_commands.json**: `CMAKE_EXPORT_COMPILE_COMMANDS=ON` で自動生成（clang-tidy、IDE連携に利用）

<!-- chapter-1-end -->

---

<!-- chapter-2-start -->
## 第2章 将棋のドメイン知識

本章では、ShogiBoardQの開発に必要な将棋のデータ表現を解説する。将棋のルール自体の説明は省略し、コード上の座標系・文字列フォーマット・駒表現に焦点を当てる。

### 2.1 盤面座標系

将棋盤は9×9の81マスで構成される。座標は**筋**（file, 縦列）と**段**（rank, 横行）で表現される。

#### 筋と段の番号

```
  9   8   7   6   5   4   3   2   1    ← 筋（file）: 右から左へ 1〜9
┌───┬───┬───┬───┬───┬───┬───┬───┬───┐
│   │   │   │   │   │   │   │   │   │ 一段（rank 1）
├───┼───┼───┼───┼───┼───┼───┼───┼───┤
│   │   │   │   │   │   │   │   │   │ 二段（rank 2）
├───┼───┼───┼───┼───┼───┼───┼───┼───┤
│   │   │   │   │   │   │   │   │   │ 三段（rank 3）
├───┼───┼───┼───┼───┼───┼───┼───┼───┤
│   │   │   │   │   │   │   │   │   │ ...
├───┼───┼───┼───┼───┼───┼───┼───┼───┤
│   │   │   │   │   │   │   │   │   │ 九段（rank 9）
└───┴───┴───┴───┴───┴───┴───┴───┴───┘
```

- **筋（file）**: 1〜9。盤を先手側から見て**右から左**へ番号が増える
- **段（rank）**: 1〜9。盤を先手側から見て**上から下**へ番号が増える
- 先手の陣地は7〜9段目、後手の陣地は1〜3段目

#### 座標表記の変換

日本語の棋譜表記では筋を全角数字、段を漢数字で表す。`src/core/shoginotation.h`（`ShogiNotation` 名前空間、ヘッダーだけ）に変換関数がある。

```cpp
// src/core/shoginotation.h

// 筋番号（1〜9）→ 全角数字（"１"〜"９"。範囲外は空文字列）
inline QString fileZenkaku(int file)
{
    if (file < 1 || file > 9) return {};
    return QString(QChar(u'０' + file));
}

// 段番号（1〜9）→ 漢数字（"一"〜"九"。範囲外は空文字列）
inline QString rankKanji(int rank)
{
    static const char16_t kanji[] = {u'一', u'二', u'三', u'四', u'五', u'六', u'七', u'八', u'九'};
    if (rank < 1 || rank > 9) return {};
    return QString(QChar(kanji[rank - 1]));
}
```

例: 7筋六段 → `"７六"` (7筋=`"７"`, 6段=`"六"`)

#### 内部インデックスとの対応

コード内部の指し手は、USI と1対1に対応する `UsiMove`（`src/core/usimove.h`）で持つ。マスは `BoardSquare` で、筋・段とも **1〜9**（0 は「なし」）である。
指した手の記録 `ShogiMove`（`src/core/shogimove.h`）は、`UsiMove` に動かした駒と取った駒を添えたものである。

```cpp
// src/core/usimove.h
struct BoardSquare { int file = 0; int rank = 0; };   // 1〜9。0 は「なし」

struct UsiMove {
    BoardSquare from;          // 移動元（駒打ちでは無効）
    BoardSquare to;            // 移動先
    Piece drop = Piece::None;  // 駒打ちの駒（先手の生駒で表す。盤上の移動では None）
    bool promote = false;      // 成る
};

// src/core/shogimove.h
struct ShogiMove {
    UsiMove move;                       // 指し手（成り・駒打ちを含む）
    Piece movingPiece = Piece::None;    // 動かした駒（指す側の色の、成る前の駒）
    Piece capturedPiece = Piece::None;  // 取った駒（なければ None）
};
```

| 表記系 | 筋の範囲 | 段の範囲 | 用途 |
|--------|---------|---------|------|
| 外部（SFEN/USI/棋譜） | 1〜9 | 1〜9（USIでは a〜i） | ファイルI/O、エンジン通信 |
| 指し手（`UsiMove`・`BoardSquare`） | 1〜9 | 1〜9 | 対局・棋譜・エンジンの指し手 |
| 盤面表示の座標（`QPoint`） | 1〜9、駒台は10=先手・11=後手、駒箱は12 | 1〜9（駒台・駒箱は駒の並び） | 盤のクリック・ハイライト（`BoardCoordinates`） |

盤面表示の座標と指し手の対応は `BoardCoordinates`（`src/core/boardcoordinates.h`）にまとめてある。
`usiMoveFromSquares(from, to, promote)` がクリックした2つのマスを `UsiMove` にし、`fromSquare(move, mover)`・`toSquare(move)` が逆向きに表示座標を返す（駒打ちの移動元は指す側の駒台）。
合法手判定の内部（`fmv`）だけは0始まりのマス番号を使い、`UsiMove` との変換は `fmvconverter.cpp` で行う。

局面の値 `Position` の盤面データは1次元配列 `std::array<Piece, 81> m_squares` で保持される（`squares()` で読める。合法手生成の `fmv::EnginePosition::board` も同じ並び）。

```cpp
// src/core/shogiposition.h — インデックス計算
static constexpr int indexOf(BoardSquare square)
{
    return square.isValid() ? (square.rank - 1) * kFiles + (square.file - 1) : -1;
}
```

| マス | file（筋） | rank（段） | 配列インデックス |
|------|-----------|-----------|---------------|
| 9一 | 9 | 1 | (1-1)*9 + (9-1) = 8 |
| 1一 | 1 | 1 | (1-1)*9 + (1-1) = 0 |
| 5五 | 5 | 5 | (5-1)*9 + (5-1) = 40 |
| 1九 | 1 | 9 | (9-1)*9 + (1-1) = 72 |

> **注意**: SFEN文字列の盤面パートは9一（左上）から1一（右上）へ左から右に読む。つまり筋が**9→1**の降順で並ぶ。`Position::fromSfen()` が盤の欄を読むときも、各段を9筋から1筋へ読む。

### 2.2 駒の表現方法

#### SFEN駒文字

駒は1文字のアルファベットで表現される。**大文字=先手（Black）**、**小文字=後手（White）**。

| 駒名 | 日本語 | 先手 | 後手 | 最大枚数 |
|------|--------|------|------|---------|
| 歩兵 | Pawn | `P` | `p` | 各9枚 |
| 香車 | Lance | `L` | `l` | 各2枚 |
| 桂馬 | Knight | `N` | `n` | 各2枚 |
| 銀将 | Silver | `S` | `s` | 各2枚 |
| 金将 | Gold | `G` | `g` | 各2枚 |
| 角行 | Bishop | `B` | `b` | 各1枚 |
| 飛車 | Rook | `R` | `r` | 各1枚 |
| 玉将 | King | `K` | `k` | 各1枚 |

#### 成駒の表現

SFEN標準では成駒を `+` 接頭辞で表す。コード内部では、駒を列挙型 `Piece`（`src/core/shogitypes.h`）で持ち、成駒もそれぞれ1つの値にする。
`Piece` の値は「駒の種類 `PieceKind` の値 ＋ 後手なら 16」で、空きマスは `Piece::None`（`0xFF`）である。
`PieceKind` の並び（歩・香・桂・銀・金・角・飛・玉、続いてと・成香・成桂・成銀・馬・龍）は合法手生成の `fmv::PieceType` と同じ。

| 成駒名 | 日本語 | SFEN標準 | `Piece`（先手） | `Piece`（後手） | `PieceKind` |
|--------|--------|---------|----------------|----------------|---------|
| と金 | Promoted Pawn | `+P` / `+p` | `BlackPromotedPawn` | `WhitePromotedPawn` | `ProPawn` |
| 成香 | Promoted Lance | `+L` / `+l` | `BlackPromotedLance` | `WhitePromotedLance` | `ProLance` |
| 成桂 | Promoted Knight | `+N` / `+n` | `BlackPromotedKnight` | `WhitePromotedKnight` | `ProKnight` |
| 成銀 | Promoted Silver | `+S` / `+s` | `BlackPromotedSilver` | `WhitePromotedSilver` | `ProSilver` |
| 馬 | Horse (Promoted Bishop) | `+B` / `+b` | `BlackHorse` | `WhiteHorse` | `Horse` |
| 龍 | Dragon (Promoted Rook) | `+R` / `+r` | `BlackDragon` | `WhiteDragon` | `Dragon` |

> **金将と玉将には成駒がない。**

`promote()`・`demote()`（成駒と元の駒）、`toBlack()`・`toWhite()`・`flipSide()`（先後）、`pieceKind()`・`pieceSide()`・`makePiece()` は値の計算だけの `constexpr` 関数である。
取った駒を持ち駒にした駒は `capturedToHand()`（相手の色の生駒）で求める。

SFEN の文字との変換は次の3つで行う。

| 関数 | 変換 |
|------|------|
| `charToPiece(ch)` | SFEN の駒の文字（`PLNSGBRK`。大文字は先手、小文字は後手）を生駒にする。それ以外は `None` |
| `pieceLetter(p)` | 駒の SFEN の文字（成駒は元の駒の文字。`None` は空白） |
| `pieceSfen(p)` | 駒の SFEN の表記（成駒は `+P` の形。`None` は空） |

SFEN の盤の欄は `Position::fromSfen()`（`src/core/shogiposition.cpp`）が読む。`+` の次の駒を `promote()` で成駒にし、
成れない駒（金・玉）や駒でない文字に `+` が付いているとき、行き所のない段に駒があるとき（`PieceRules::isDeadSquare()`）は、不正な SFEN として読まない。
書き出しは `Position::boardSfen()` が `pieceSfen()` で行う。

1組の駒の枚数（`PieceRules::setCount()`・`kSetCounts`。駒箱 `Position::pieceBox()`・局面の駒の数の上限 `PositionValidator`・詰将棋の候補局面 `TsumeshogiPositionGenerator` で共通）・行き所のない段・成れる段（`PieceRules::inPromotionZone()`。持将棋の敵陣 `JishogiCalculator` も）・成ることもできた手（`couldPromote()`。KIF・KI2 の「不成」、JKF の `promote: false`、英語表記の「=」。`KifMoveText::couldPromote` も KI2 の注記もこれを使う）・持ち駒を書き出す順（`kHandOrder`）は `src/core/piecerules.h` に1か所でまとめる。

#### 駒台（持ち駒）

持ち駒は `Position` が先後それぞれ生駒8種（玉を含む。局面編集で玉も駒台に置ける）の枚数の配列で持つ。
`handCount()`・`setHandCount()`・`addToHand()`・`takeFromHand()` は駒の色を持ち主とし、成駒は元の駒として数える。
盤上・両者の持ち駒にない駒（駒箱）は `pieceBox()` が標準の40枚との差で求める。

駒を取ったとき、成駒は元の駒に変換して相手の持ち駒に加える（`Position::apply()` の中で `capturedToHand()` を使う）。

#### 合法手判定の中の駒種

合法手判定（`EngineMoveValidator`、5.4 節）は、局面（`Position`）を受け取り、内部の局面（`fmv::EnginePosition`）に変換して判定する（`fmv::Converter::toEnginePosition()`）。内部でも先後・駒種・駒はアプリと同じ型（`src/core/shogitypes.h` の `Turn`・`PieceKind`・`Piece`）を使い、別の型を持たない（`fmv` に固有なのは指し手 `fmv::Move` とマスの番号 `fmv::Square` などだけ。`src/core/fmvtypes.h`）。

```cpp
// src/core/shogitypes.h
enum class Turn : std::uint8_t { Black = 0, White = 1 };

/// 駒の種類（色を持たない）
enum class PieceKind : std::uint8_t {
    Pawn = 0, Lance, Knight, Silver, Gold, Bishop, Rook, King,
    ProPawn, ProLance, ProKnight, ProSilver, Horse, Dragon,
};
inline constexpr int kPieceKindCount = 14;   // 駒の種類の数
inline constexpr int kDropKindCount = 7;     // 持ち駒として打てる生駒（歩〜飛）
```

- **盤**: `Position::squares()` の `Piece` の値をそのまま `EnginePosition::board` に写し（符号は同じ。`pieceKind()`・`pieceSide()` で種類と色を取り出す）、先後と駒種ごとのビットボード（`pieceOcc[2][kPieceKindCount]`。先後の添字は `turnIndex(Turn)`）と玉の位置を作り直す。マスの並びは `Position` と同じ（添字 = (段-1)×9 + (筋-1)）。
- **持駒**: 先後と打てる駒種（`PieceKind` の歩〜飛）ごとの枚数（`hand[2]`。要素数 `kDropKindCount`）にする。駒台の玉は数えない。

### 2.3 SFEN文字列フォーマット

SFEN（Shogi Forsyth-Edwards Notation）は局面を1行の文字列で表現するフォーマットである。チェスのFEN記法を将棋向けに拡張したもの。

#### 構造

SFEN文字列は**スペース区切り**の4つのフィールドからなる。

```
<盤面> <手番> <持ち駒> <手数>
```

**例**: 初期配置

```
lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1
```

| フィールド | 値 | 説明 |
|-----------|-----|------|
| 盤面 | `lnsgkgsnl/1r5b1/...` | 駒配置（後述） |
| 手番 | `b` | `b`=先手（Black）、`w`=後手（White） |
| 持ち駒 | `-` | `-`=なし、それ以外は駒文字＋枚数 |
| 手数 | `1` | 次の手の番号（1以上の正整数） |

```cpp
// src/core/usiposition.h — 局面の文字列の SFEN（"position"・"sfen" の接頭辞を除き、"startpos" は平手にする）
UsiPosition::sfenOf(u"startpos")
// → "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1"
```

#### 盤面フィールド

盤面は `/` で9段に区切られ、各段は9一（左上、筋9）から1一（右上、筋1）へ**左から右**に読む（筋は9→1の順）。

- アルファベット文字: 駒（大文字=先手、小文字=後手）
- 数字（1〜9）: 連続する空マスの数
- `+`: 直後の駒文字が成駒であることを示す（`+P` = と金）。成れる駒（歩・香・桂・銀・角・飛）にだけ付けられる

```
lnsgkgsnl    ← 1段目: 後手の 香桂銀金玉金銀桂香
/1r5b1/      ← 2段目: 空1 飛 空5 角 空1
ppppppppp    ← 3段目: 後手の歩×9
/9/9/9/      ← 4〜6段目: 全て空
PPPPPPPPP    ← 7段目: 先手の歩×9
/1B5R1/      ← 8段目: 空1 角 空5 飛 空1
LNSGKGSNL    ← 9段目: 先手の 香桂銀金玉金銀桂香
```

SFEN の読み書きは局面の値 `Position`（`src/core/shogiposition.h`）だけが行う。
`Position::fromSfen()` は欄が4つでない、手番が `b`・`w` でない、手数が1以上の整数でない SFEN を読まない（読めなければ `nullopt` を返し、`error` に理由を入れる）。
`assignSfen()` は読めたときだけ局面を置き換える。`startpos`・`sfen ...`・`position ...` の形と手数を省いた3つの欄も受け付けて局面にするのは `SfenUtils::positionFromSfenLike()`（`src/core/sfenutils.h`。`moves` 以降は指して進める。`UsiPosition::parse()` で読み、語の分け方は `UsiPosition::split()` だけが決める。8.2節）で、`Position` 自身は4つの欄の SFEN だけを読む。
手数は `Position::moveNumber()` に残り、`Position::apply()` で1つ進む。

| メソッド | 返す値 |
|----------|--------|
| `toSfen()` | 4つの欄をそろえた SFEN |
| `toSfen(side, moveNumber)` | 手番と手数だけを替えた SFEN |
| `boardSfen()` / `handsSfen()` | 盤の欄 / 持ち駒の欄 |
| `positionKey()` | 局面を比べるキー（`盤 手番 持ち駒`。手数を含めない。`SfenUtils::normalizeSfenKey()` もこれを使う） |

#### 持ち駒フィールド

持ち駒がない場合は `-`。ある場合は枚数＋駒文字を連結する（1枚の場合は数字を省略）。

| 持ち駒文字列 | 意味 |
|-------------|------|
| `-` | 持ち駒なし |
| `P` | 先手の歩1枚 |
| `2P` | 先手の歩2枚 |
| `RB2S3P2p` | 先手: 飛1 角1 銀2 歩3、後手: 歩2 |
| `10P` | 先手の歩10枚（2桁にも対応） |

出力は先手の駒をすべて書いてから後手の駒を書く。どちらも `R B G S N L P`（飛・角・金・銀・桂・香・歩）の順。

```cpp
// src/core/shogiposition.cpp — Position::handsSfen()
QString text;
for (const Turn side : {Turn::Black, Turn::White}) {
    for (const PieceKind kind : PieceRules::kHandOrder) {
        const Piece piece = makePiece(side, kind);
        const int count = handCount(piece);
        if (count <= 0) continue;
        if (count > 1) text += QString::number(count);
        text += pieceLetter(piece);
    }
}
return text.isEmpty() ? QStringLiteral("-") : text;
```

### 2.4 USI指し手表記

USI（Universal Shogi Interface）プロトコルで使用される指し手表記。座標は **筋=1〜9**（数字）、**段=a〜i**（アルファベット）で表す。

#### 座標系

| 段（rank） | 1段 | 2段 | 3段 | 4段 | 5段 | 6段 | 7段 | 8段 | 9段 |
|-----------|-----|-----|-----|-----|-----|-----|-----|-----|-----|
| USI表記 | a | b | c | d | e | f | g | h | i |

#### 指し手の3パターン

| 種類 | 書式 | 例 | 意味 |
|------|------|-----|------|
| 通常移動 | `<from_file><from_rank><to_file><to_rank>` | `7g7f` | 7七(7g)の駒を7六(7f)へ |
| 成り | `<from><to>+` | `8h2b+` | 8八(8h)から2二(2b)へ移動し成る |
| 駒打ち | `<PIECE>*<to_file><to_rank>` | `P*5e` | 歩を5五(5e)に打つ |

- 駒打ちの駒文字は常に**大文字**（先手・後手問わず）
- 駒打ちでは `UsiMove::drop` に打つ駒（先手の生駒）が入り、`from` は使わない

指し手は `UsiMove`（USI と1対1の値）で持つので、USI 文字列との変換は `UsiMove::parse()`（`fromString()` は読めなければ無効な指し手を返す）と `UsiMove::toString()` だけで行う。`ShogiMove` は `move` メンバーに `UsiMove` を持つ（`shogiMove.move.toString()`）。

```cpp
// src/core/usimove.h — UsiMove::toString()
QString UsiMove::toString() const
{
    if (!isValid()) return {};
    if (isDrop()) return pieceLetter(drop) + QStringLiteral("*") + UsiNotation::squareText(to);
    QString text = UsiNotation::squareText(from) + UsiNotation::squareText(to);
    if (promote) text += QLatin1Char('+');
    return text;
}
```

#### 変換の具体例

| 指し手 | 日本語表記 | USI表記 | ShogiMove の値 |
|--------|-----------|---------|---------------|
| ７六歩 | ▲７六歩 | `7g7f` | move.from=(7,7) move.to=(7,6) movingPiece=`BlackPawn` |
| ８八角成 | △８八角成 | `2b8h+` | move.from=(2,2) move.to=(8,8) move.promote=true movingPiece=`WhiteBishop` |
| 歩打ち５五 | ▲５五歩打 | `P*5e` | move.drop=`BlackPawn` move.to=(5,5) movingPiece=`BlackPawn` |

> **注意**: `BoardSquare` の筋・段は USI と同じ1始まりなので、変換で ±1 しない。段の 'a'〜'i' への変換は `UsiNotation::squareText()` が行う。

### 2.5 棋譜フォーマットの比較

ShogiBoardQは6種類の棋譜フォーマットを読み込める（局面だけのSFEN・BODテキストも貼り付けで読める）。いずれも内部的にSFEN＋USI指し手列に変換される。変換器は `src/kifu/formats/` に配置されている。

#### 各フォーマットの概要

| フォーマット | 正式名称 | 種別 | 主な用途 |
|-------------|---------|------|---------|
| **KIF** | KIF（棋譜ファイル） | テキスト（日本語） | プロ棋譜、一般的な棋譜保存 |
| **KI2** | KI2（棋譜ファイル簡略版） | テキスト（日本語） | 書籍・雑誌向け簡略表記 |
| **CSA** | CSA（コンピュータ将棋協会） | テキスト（機械向け） | コンピュータ将棋大会 |
| **JKF** | JSON Kifu Format | JSON | Webアプリ、現代的なツール |
| **USEN** | URL Safe sfen-Extended Notation | Base36エンコード | Shogi Playground等のURL共有 |
| **USI** | Universal Shogi Interface | テキスト（プロトコル） | エンジン通信、解析記録 |

#### 指し手表記の比較

同じ指し手「先手が7七の歩を7六に進める」を各フォーマットで表すと:

| フォーマット | 表記例 | 特徴 |
|-------------|--------|------|
| KIF | `▲７六歩(77)` | 移動元を括弧内に記載 |
| KI2 | `▲７六歩` | 移動元なし（盤面から推定が必要） |
| CSA | `+7776FU` | `+`=先手、座標4桁、駒種2文字 |
| JKF | `{"to":{"x":7,"y":6},"piece":"FU"}` | JSON形式 |
| USEN | 3文字のBase36コード | `code = (from*81+to)*2 + promo` |
| USI | `7g7f` | 座標4文字（筋=数字、段=a-i） |

#### 詳細比較表

| 特性 | KIF | KI2 | CSA | JKF | USEN | USI |
|------|-----|-----|-----|-----|------|-----|
| **可読性** | 高（日本語） | 高（日本語） | 中 | 中（JSON） | 低 | 中 |
| **移動元情報** | あり | **なし** | あり | あり | あり | あり |
| **対局情報** | あり | あり | あり | あり | **なし** | **なし** |
| **時間情報** | あり | あり | あり | あり | **なし** | **なし** |
| **コメント** | あり | あり | あり | あり | **なし** | **なし** |
| **分岐** | あり | あり | なし | あり | あり | あり |
| **文字エンコーディング** | Shift-JIS/UTF-8 | Shift-JIS/UTF-8 | Shift-JIS/UTF-8 | UTF-8 | ASCII | ASCII |
| **パース難易度** | 中 | **高** | 中 | 中 | **高** | 低 |
| **拡張子** | `.kif` | `.ki2` | `.csa` | `.jkf` | (URL) | (なし) |
| **変換器** | `kiftextparser`（`parseKif`） | `kiftextparser`（`parseKi2`） | `csatosfenconverter` | `jkftosfenconverter` | `usentosfenconverter` | `usitosfenconverter` |

#### 各フォーマットの特記事項

**KIF**: 最も広く使われる棋譜フォーマット。移動先は全角数字＋漢数字（`７六`）、移動元は括弧内に半角数字（`(77)`）で記す。同じマスへの移動は「同」と表記する。コメントは `*` で始まる行。ヘッダにはKIFフォーマット固有の情報（対局日、棋戦名、対局者名等）を含む。

**KI2**: KIFの簡略版。移動元座標が省略されるため、パーサは現在の盤面を追跡し合法手から移動元を決める（`KifMoveGrammar::parseMoveText()` → `Ki2MoveNotation::resolveMove()`）。KIF と KI2 は同じ読み取り（`KifTextParser`）で読み、KIF の手は「KI2 の手＋移動元 `(xy)`」として同じ文法で読む。複数の駒が同じマスに移動できる場合は「右」「左」「上」「引」「寄」「直」等の修飾語で区別する。

**CSA**: コンピュータ将棋大会の標準フォーマット。駒は2文字コード（`FU`=歩, `KY`=香, `KE`=桂, `GI`=銀, `KI`=金, `KA`=角, `HI`=飛, `OU`=玉, `TO`=と, `NY`=成香, `NK`=成桂, `NG`=成銀, `UM`=馬, `RY`=龍）。初期配置は `PI` 行または `P1`〜`P9` 行で記述。終了コードは `%TORYO`（投了）、`%SENNICHITE`（千日手）等。ネットワーク対局（CSAプロトコル）でも使用される。

**JKF**: JSON形式の現代的フォーマット。駒台（handicap）プリセット名 `HIRATE`（平手）、`KY`（香落ち）等をサポート。分岐もJSON配列で自然に表現できる。仕様は [json-kifu-format](https://github.com/na2hiro/json-kifu-format) を参照。

**USEN**: URLに埋め込み可能な超コンパクトフォーマット。指し手をBase36で3文字にエンコードする。計算式: `code = (from_sq * 81 + to_sq) * 2 + (promotion ? 1 : 0)`。マス番号は `(rank-1)*9 + (file-1)` で0〜80。駒打ちは `from_sq = 81 + 駒種番号`。バージョンプレフィックス `~0.` または `~.` で始まる。

**USI**: エンジン通信プロトコルの指し手部分をそのまま棋譜として保存する形式。`position startpos moves 2g2f 3c3d 7g7f` または `position sfen <SFEN> moves ...` の形式。終了コードは `resign`、`win`、`draw` 等。

#### 変換器の共通API

形式ごとの変換器（KIF・KI2 は `KifTextParser`、ほかは `*ToSfenConverter`）はテキストを読むだけで、ファイルは読まない。ファイルは `KifuLoadParser`（`src/kifu/kifuloadparser.h`）が1回読み（文字コードは形式によらず `KifuTextDecoder::readAllTextAuto()` の1つの規則で、BOM → 先頭のコメントの行の宣言（KIF・KI2 の `#KIF version=2.0 encoding=…`、CSA の `'CSA encoding=…`。宣言どおりに読めるときだけ従う）→ UTF-8・CP932・EUC-JP の判別の順に決める）、形式を `KifuFormats::detectFile()`・`detect()`（`src/kifu/kifuformat.h`）で判定して、形式ごとの変換器に渡す。形式を表す列挙型は `KifuFormat` の1つで、読み込み・保存・変換で共通に使う。

変換器は形式ごとに1つの関数 `parse(text, options)`（`static`）だけを持つ。1回の解析で、棋譜（本譜 `mainline` と変化 `variations` の `KifParseResult`）・開始局面・手合割の名前・対局情報・警告をまとめて `KifuParseOutcome`（`src/kifu/model/kifparsetypes.h`）に入れて返す。

| 形式 | 関数 |
|------|------|
| KIF・KI2 | `KifTextParser::parseKif()`・`parseKi2()`（どちらも `KifTextParser::parse(text, Dialect::Kif / Dialect::Ki2, options)` を呼ぶ） |
| CSA | `CsaToSfenConverter::parse()`（手合割の名前も CSA の変換器が決める） |
| JKF | `JkfToSfenConverter::parse()`（JSON は1回だけ解析する） |
| USEN | `UsenToSfenConverter::parse()`（指し手の3文字・開始局面・手順の復号は `UsenCodec`（`usencodec.h`）。書き出しの `UsenExporter` と同じ符号表） |
| USI・SFEN | `UsiToSfenConverter::parse()`（指し手のない局面だけのテキストは `positionOnly` に入れる） |
| BOD | `KifTextParser::parseBod()`（局面図だけのテキスト。局面を `positionOnly` に入れる） |

どの形式も、手順は `KifLineBuilder`（`src/kifu/formats/kiflinebuilder.h`）で組み立てる（8.11）。読めない手・指せない手・パスの扱いは `ParseOptions` の1か所で決める（既定は `UnreadableMove::TruncateLine`）。

呼び出し側は変換器を直接呼ばず、`KifuLoadParser` の次の関数を使う。

| 関数 | 説明 |
|------|------|
| `parseFile(path, format, cancel)` | ファイルを1回読み、`parseContent()` に渡す。形式を省くとファイルから判定する |
| `parseText(content, cancel)` | 貼り付けたテキストの形式を判定して読む |
| `parseContent(content, format, cancel, sourceName)` | 形式が決まっているテキストを読み、`KifuLoadResult`（形式・初期局面・対局情報・`KifParseResult`）を返す。形式ごとの `parse()` は形式ごとの読み書きの表（`KifuFormatRegistry::codecFor(format).parser`。`src/kifu/kifuformatregistry.h`）で選び、結果の `KifuParseOutcome` を `KifuLoadResult` に写す |

### 2.6 座標変換の早見表

開発中に頻出する座標変換をまとめる。

| 変換 | 方法 | コード例 |
|------|------|---------|
| `BoardSquare` → USIのマス | `UsiNotation::squareText(square)` | (7,6) → `"7f"` |
| USIのマス → `BoardSquare` | `UsiNotation::parseSquare(text)` | `"7f"` → (7,6) |
| 筋(1-9) → 日本語筋 | `ShogiNotation::fileZenkaku(file)` | → `"１"`〜`"９"` |
| 段(1-9) → 日本語段 | `ShogiNotation::rankKanji(rank)` | → `"一"`〜`"九"` |
| 全角数字 → 数値 | `ShogiNotation::fileFromZenkaku(ch)` | `"１"` → `1` |
| 漢数字 → 数値 | `ShogiNotation::rankFromKanji(ch)` | `"一"` → `1` |
| USI文字列 ⇔ `UsiMove` | `UsiMove::parse(text)` / `move.toString()` | `"7g7f"` |
| `ShogiMove` → USI | `shogiMove.move.toString()` | → `"7g7f"` |
| 表示座標 → `UsiMove` | `BoardCoordinates::usiMoveFromSquares(from, to, promote)` | 駒台は筋10・11 |
| file,rank → 配列index | `(rank-1)*9 + (file-1)` | 1-indexed入力 |

<!-- chapter-2-end -->

---

<!-- chapter-3-start -->
## 第3章 アーキテクチャ全体図

本章では、ShogiBoardQのレイヤー構造、各層の責務、MainWindowの位置づけ、動作状態と対局者による動作分岐、およびデータフローの全体像を解説する。

### 3.1 レイヤー構造

ShogiBoardQ はディレクトリごとに層を作る。下の層は上の層をインクルードしない。下から順に次のとおりで、同じ段に並ぶディレクトリどうしもインクルードしない（`analysis/`・`tsume/`・`network/` は互いを参照しない）。`views/`（盤の描画と、盤を使う表示の部品）は `widgets/` の `ElideLabel`・`GlobalToolTip` を使い、`widgets/` は `views/` を使わない。

```mermaid
graph BT
    CORE["core/ ・ common/<br/>ルール・盤・指し手・共有の土台"]
    SVC["services/<br/>設定・登録エンジン・表記"]
    KIFU["kifu/<br/>棋譜（分岐ツリー・形式変換）"]
    ENGINE["engine/<br/>USIエンジン連携"]
    GAME["game/<br/>対局管理"]
    MID["analysis/ ・ tsume/ ・ network/<br/>解析・詰将棋・CSA通信対局"]
    AUDIO["audio/<br/>駒音・秒読みの音声"]
    STYLE["style/<br/>ウィジェットの書体・見た目"]
    MODELS["models/<br/>Qtモデル・表示用データ"]
    WIDGETS["widgets/<br/>部品"]
    VIEW["views/<br/>盤の描画"]
    BOARD["board/<br/>盤面操作"]
    DLG["dialogs/<br/>ダイアログ"]
    UI["ui/<br/>presenters / controllers<br/>policy / docks"]
    APP["app/<br/>MainWindow・合成ルート"]

    SVC --> CORE
    KIFU --> SVC
    ENGINE --> KIFU
    GAME --> ENGINE
    MID --> GAME
    STYLE --> MID
    MODELS --> STYLE
    WIDGETS --> MODELS
    VIEW --> WIDGETS
    BOARD --> VIEW
    DLG --> BOARD
    UI --> DLG
    APP --> UI
    AUDIO --> SVC
    UI --> AUDIO
```

矢印は「上の層が下の層を使ってよい」向きを表す（下の層すべてを使える。ただし `style/` が使えるのは `core/`・`common/`・`services/` だけで、`kifu/`〜`network/` は参照しない。`widgets/` は `game/` を、`board/` は `kifu/` を、`dialogs/` は `tsume/solver/` を参照しない）。`audio/`（Qt Multimedia を使う駒音・秒読みの音声）は `core/`・`common/`・`services/` だけを使う横の層で、`audio/` を使ってよいのは `ui/`・`app/` だけである。`automation/`（自動化 API）と `cli/`（`shogiboardq-cli`）は外側の入口で、`automation/` は `app/`・`dialogs/`・`widgets/`・`audio/` を、`cli/` は GUI の層と `automation/` を参照しない（`cli/` の盤面画像 `boardimagerenderer.cpp` だけは、盤を描くために `views/` の `ShogiView` を使う。検査の表に例外として書いてある）。CLI と自動化 API が共有する部品は `headless/` に置き、`core/`・`common/`・`services/`・`kifu/`・`game/` だけを使う（`engine/`・`analysis/`・`tsume/`・`network/`・`game/p2p/` は使わない）。

ディレクトリの中にも向きを決めたものがある。`kifu/` は `model/` ← `formats/` ← 直下、`model/` ← `joseki/` の向きで（`formats/` と `joseki/` は互いを参照しない）、`tsume/` は `solver/` ← `play/`、`solver/` ← `gen/` の向きで（`play/` と `gen/` は互いを参照しない）、`ui/` は `policy/` ← `presenters/` ← `controllers/` の向き（`policy/` は `network/` も参照しない）である。

#### 各レイヤーの責務

| 層 | ディレクトリ | 責務 |
|---------|------------|------|
| **土台** | `core/`, `common/` | 将棋のルール・盤面・駒・指し手（Qt GUI非依存）と、ログ・エラー通知・動作状態（`AppActivityState`・`ActivityLease`）などの共有部品 |
| **サービス** | `services/` | 設定の宣言と保存・登録エンジン・表記と翻訳の設定など、層を横断して使う GUI 非依存の機能 |
| **ドメイン** | `kifu/`, `engine/`, `game/`, `analysis/`, `tsume/`, `network/` | 棋譜・エンジン通信・対局進行・解析・詰将棋・通信対局のロジック。`engine/` は `game/` を知らない（`Usi` は `GameBoard` を持たない） |
| **見た目** | `style/` | QWidget に依存する書体・アプリ全体のスタイル・共通テーマと表のスタイルシート（`ApplicationFonts`・`ApplicationStyle`・`AppTheme`・`TableStyles`・`MoveFont`）と、対局画面の外観（`BoardAppearance`・`AppearanceSettings`・`PieceImageProvider`・`PieceStyleCatalog`・`BoardAppearanceCatalog`） |
| **音** | `audio/` | 駒音（`PieceSoundPlayer`・`PieceSoundProcessor`）と秒読みの音声（`ByoyomiSoundPlayer`）。Qt Multimedia の依存をここに閉じ込める |
| **表示部品** | `models/`, `widgets/`, `views/`, `board/`, `dialogs/` | Qt のモデル・ウィジェット・盤の描画（`ShogiView` と、盤を使う `BoardViewerWidget`・`TsumePositionPreview`）・盤面操作・ダイアログ |
| **UI の組み立て** | `ui/`, `app/` | 表示への反映（Presenter）・利用者操作の処理（Controller：`LocalGameUiController`・`MatchRecordSession`・`SessionResetCoordinator`・`MainWindowActions` 等）・動作状態からの規則（`policy/`）・ドック（`docks/`）と、`MainWindow`・合成ルート（`MainWindowComposer`）・6 ドメインモジュール（`app/modules/`） |

### 3.2 層間の依存ルール

依存は**上の層→下の層**の一方向だけ許す。`tests/tst_layer_dependencies.cpp` が `src/` の `#include "..."` を読み、層ごとに禁止したディレクトリのヘッダー（パスを付けない `#include "foo.h"` も、ファイル名で探す）を含めていないかを確かめる。

| 参照元（依存する側） | 参照してはいけない層 |
|-------------------|------------|
| `common/` | `core/`・`services/` より上の全部 |
| `core/` | `services/` より上の全部 |
| `services/` | `kifu/` より上の全部と `audio/` |
| `audio/` | `core/`・`common/`・`services/` 以外の全部 |
| `kifu/` | `engine/` より上の全部と `audio/`（`model/` は `formats/`・`joseki/`・直下を、`formats/` は `joseki/`・直下を、`joseki/` は `formats/` を参照しない） |
| `engine/` | `game/` より上の全部と `audio/`、`kifupresentation.h`（画面の表記） |
| `game/` | `analysis/`・`tsume/`・`network/` より上の全部と `audio/`、`kifupresentation.h`（`game/p2p/` も同じ） |
| `analysis/` | `tsume/`・`network/` と、`style/` より上の全部と `audio/` |
| `tsume/` | `analysis/`・`network/` と、`style/` より上の全部と `audio/`（`solver/` は `play/`・`gen/` を、`play/` と `gen/` は互いを参照しない） |
| `network/` | `analysis/`・`tsume/` と、`style/` より上の全部と `audio/` |
| `style/` | `kifu/`〜`network/` と、`models/` より上の全部と `audio/` |
| `models/` | `widgets/`・`views/`・`board/` より上の全部と `audio/` |
| `widgets/` | `game/`・`audio/`・`views/`・`board/`・`dialogs/`・`ui/`・`app/` |
| `views/` | `audio/`・`board/`・`dialogs/`・`ui/`・`app/` |
| `board/` | `kifu/`・`audio/`・`dialogs/`・`ui/`・`app/` |
| `dialogs/` | `tsume/solver/`・`audio/`・`ui/`・`app/` |
| `ui/` | `app/`（`policy/` は `presenters/`・`controllers/`・`docks/`・`network/` を、`presenters/` は `controllers/`・`docks/` を、`docks/` は `controllers/`・`dialogs/` を参照しない） |
| `app/modules/` | `app/` 直下のヘッダ（合成ルートへの逆依存を禁止） |

**同じ向きの依存の例**:

- `analysis/` → `engine/`: 解析機能がUSIエンジンを利用する
- `network/` → `engine/`: CSA通信対局がUSIエンジンを利用する
- `tsume/` → `engine/`: 詰将棋の判定・生成が詰み探索エンジン（`MateOracle`）を利用する
- `ui/controllers/` → `kifu/`: 棋譜ナビゲーション（`KifuNavigationController`）が表示中の手（`KifuNavigationState`）を動かす

**禁止される依存の例**:

- `core/` → `game/`: 土台の層が対局管理のクラスを参照してはならない
- `engine/` → `game/`: エンジン連携は対局の盤（`GameBoard`）を知らない。対局の局面（position の文字列）・時間の条件・時計は呼び出し側が渡す
- `kifu/` → `engine/`: 棋譜はエンジンを知らない
- `game/` → `ui/`: 対局管理がUI部品を直接操作してはならない。司令塔はシグナルで知らせ、棋譜の行は `MatchRecordSink` に書く（[4.3節](#43-シグナルと-stdfunction-コールバック)）

> **合成ルート**: `MainWindowComposer` は最上位の `app/` にあるので、全ての層の部品を作って結べる（3.3節参照）。

### 3.3 MainWindow と合成ルート（MainWindowComposer）

MainWindow（`src/app/mainwindow.h/.cpp`）は約50行で、`.ui` と閉じるときの確認・終了処理だけを持つ。
各レイヤーの部品を作って結ぶのは合成ルートの `MainWindowComposer`（`src/app/mainwindowcomposer*.cpp`）である。
詳しい規則は [composition-root.md](composition-root.md) を参照。

```mermaid
graph LR
    MW["MainWindow<br/>(.ui・終了確認)"] --> COMP["MainWindowComposer<br/>(合成ルート)"]
    COMP --> MODS["6 ドメインモジュール<br/>(Record/Board/Match/Analysis/Joseki/Shell)"]
    COMP --> STATE["AppActivityState<br/>(動作状態)"]

    MENU["メニュー/ツールバー"] --> MODS
    MODS --> LGU["LocalGameUiController<br/>(ローカル対局の開始・終局・再開)"]
    MODS --> MRS["MatchRecordSession<br/>(対局の棋譜・投了などの窓口への操作)"]
    MODS --> KFC["KifuFileController<br/>(棋譜の読み書き)"]
    MODS --> DL["DialogLauncher<br/>(ダイアログ)"]
    MODS --> ACT["MainWindowActions<br/>(新規・局面編集・終了)"]

    BOARD["盤のクリック"] --> BIC["BoardInteractionController"]
    BIC --> BMC["BoardMoveController<br/>(動作状態ごとの着手処理)"]
    BMC --> MC["MatchCoordinator<br/>(対局司令塔)"]
    LGU --> MC
    MC -.->|MatchRecordSink| MRS

    MODS -.-> SV["ShogiView<br/>(盤面描画)"]
    MODS -.-> RP["RecordPane<br/>(棋譜欄)"]
    MODS -.-> EC["EvaluationChartWidget<br/>(評価値グラフ)"]
    MODS -.-> TP["ThinkingPanel<br/>(思考ドック)"]

    MC --> LMD["LiveMatchDriver<br/>(盤・時計・棋譜・動作状態)"]
    LMD --> SGC["GameBoard"]
    MC --> USI["Usi (エンジン)"]
```

#### 設計原則

1. **MainWindow にロジックを書かない**: MainWindow は `MainWindowComposer` を作って `compose()` を呼ぶだけである
2. **部品は起動時に全部作る**: `MainWindowComposer::compose()` が 6 モジュールを依存順に1回だけ作り、それから依存を結ぶ。遅延生成（`ensure*()`）はない
3. **状態は1か所**: 動作状態は `AppActivityState`（`src/common/appactivitystate.h`）だけに置き、部品は `AppActivityState*` を受け取る。変えるのは `begin()` が返す `ActivityLease` を持つ部品だけ。棋譜に付く状態（対局者・上書き保存先など）は棋譜の文書 `KifuDocument` が持つ
4. **操作の受け口**: メニュー・ツールバーの項目は各モジュールの `wireMenuActions()` が処理する部品のスロットへつなぐ。1つの部品では済まない操作（新規・局面編集の開始・終了）は `MainWindowActions` が受ける。盤で指した手は `BoardMoveController`、棋譜欄・分岐の操作は `KifuNavigationController` が受ける

#### 合成ルートが作る主要コンポーネント

| カテゴリ | コンポーネント | 役割 |
|---------|-------------|------|
| **対局進行** | `MatchCoordinator` | ローカル対局の司令塔（一手の確定、勝敗判定、待った、中断と再開）。手順は `record()`、対局者は `players()`。盤・時計・棋譜・動作状態を進める共通の手順は値メンバの `LiveMatchDriver`（通信対局・P2P対局の司令塔も同じものを持つ） |
| **対局の棋譜** | `MatchRecordSession` | ローカル・CSA・P2P の各司令塔が書く棋譜の受け手（`MatchRecordSink`）と、投了・中断・即指し・入玉宣言を今の窓口（`GameChannels::active()`）へ送る操作 |
| **ローカル対局の画面** | `LocalGameUiController` | ローカル対局の開始ダイアログ・開始・待った・再開・終局の知らせ・連続対局の次局 |
| **対局開始** | `GameStartOptionsBuilder`（game/） | 対局開始ダイアログの値の解釈。ダイアログは `LocalGameUiController` が開く |
| **棋譜と表示のリセット** | `SessionResetCoordinator` | 対局の開始前・新規・局面編集・棋譜の読み込み前に、棋譜と表示を作り直す |
| **検討・詰み探索** | `AnalysisSession` | 1つのエンジンで局面を調べるセッション |
| **エンジンの表示** | `EngineDisplayPresenter` | 枠 E1・E2 のエンジンとモデルの結び、検討の表示、2つ目のエンジン欄と評価値グラフの系列名、表示の消去を1か所で受け持つ |
| **棋譜読込** | `KifuLoader` | 棋譜ファイル・貼り付け・局面を読み、分岐ツリーを作り直す（読み込みの実体は `KifuLoadParser`） |
| **棋譜の表示** | `KifuNavigationState`・`KifuDisplayPresenter`・`BoardModule::syncToCurrentNode()` | 表示中の手を1か所で持ち、変わるたびに棋譜欄・分岐・盤が自分で合わせる |
| **対局の盤** | `GameBoard` | 合法手チェックと指し手の適用、棋譜の1行（手番は盤の `ShogiBoard`、クリックの解釈と成り判定は盤の操作 `BoardInteractionController`） |
| **盤面操作** | `BoardInteractionController`・`BoardMoveController` | マウスクリック→駒選択→移動の変換と、動作状態に応じた着手の処理 |
| **モジュール別配線** | `src/app/modules/*Module` | 各ドメインモジュールの部品所有・内部配線・メニュー項目の接続 |
| **プレゼンター** | `*Presenter` 群 | モデル・状態から表示への反映 |
| **コントローラ** | `*Controller` 群 | 利用者操作の処理 |
| **流れの調整** | `SessionResetCoordinator` など | 複数の部品にまたがる流れ |

### 3.4 動作状態と対局者（AppActivityState / MatchPlayers）

アプリの振る舞いは、「いま何をしているか」（動作状態）と「対局の先手・後手を誰が指すか」（対局者）の2つで決まる。この2つは別の型に分けて持つ。

| 何を表すか | 型 | 置き場 |
|-----------|-----|-------|
| アプリがいま何をしているか | `AppActivityState::Activity`（`src/common/appactivitystate.h`） | 合成ルートが持つ `AppActivityState`（変えるのはリース `ActivityLease` の持ち主だけ） |
| 対局の先手・後手を人間とエンジンのどちらが指すかと、その名前 | `MatchPlayers`（`src/core/matchplayers.h`） | 対局中の正本は `MatchCoordinator::players()`。棋譜の文書の `KifuDocument::players()` は最後に始めた対局の対局者（棋譜を置き換えると空になる） |

#### 動作状態（Activity）の値

| 値 | 意味 |
|------------|------|
| `Idle` | 待機中。棋譜の閲覧・編集、盤上の着手は変化として記録 |
| `DuringGame` | ローカル対局中（人間対人間・人間対エンジン・エンジン対エンジン） |
| `DuringAnalysis` | 棋譜解析中 |
| `DuringConsideration` | 検討中 |
| `DuringTsumeSearch` | 詰み探索中 |
| `DuringCsaGame` | CSA通信対局中（対局している間） |
| `DuringPositionEdit` | 局面編集中 |
| `DuringCsaConnection` | CSA通信対局の接続中で、対局していない間（ログインして最初の対局を待つ間・連続対局の局と局の間）。棋譜を見る・保存するだけ |
| `DuringP2pConnection` | P2P対局の通信プロセスを動かしている間のうち、対局していない間 |
| `DuringP2pGame` | P2P対局中 |

`AppActivityState` は `QObject` で、値が変わると `changed()` を出す。値を変えられるのは `begin(動作, 持ち主)` が返す move-only の `ActivityLease` を持つ部品だけで、対局の司令塔（`MatchCoordinator` が `DuringGame`。リースは値メンバの `LiveMatchDriver` が司令塔を持ち主として取る）、検討・詰み探索のセッション（`AnalysisSession`）、棋譜解析（`KifuAnalysisSession` が `DuringAnalysis`）、通信対局（`CsaGameCoordinator` が、接続してからログアウト・失敗・予定の対局数を終えるまで `DuringCsaConnection`、対局の間は `DuringCsaGame`。同じ持ち主がリースを取り直すので、局と局の間に待機中を通らない）、P2P対局（`P2pLobbyService` が `DuringP2pConnection`、`P2pGameCoordinator` が `DuringP2pGame`）、局面編集（`PositionEditSession` が `DuringPositionEdit`）である。終局・中止でリースを手放すと `Idle` に戻る。別の部品が別の動作を始めた後は、前の持ち主がリースを手放しても状態は変わらず、前の持ち主には `revoked(owner)` が次のイベントループで届く（検討・詰み探索・棋譜解析は止め、局面編集は編集した局面で編集を終える）。`UiStatePolicyManager` は `changed()` を受けて、メニュー・ボタンの有効/無効を更新する。

#### 対局者（MatchPlayers）

`MatchPlayers` は先手・後手それぞれについて（`seat(Turn)` が返す `MatchPlayers::Seat`）、エンジンが指すか（`engine`）と、人間の名前・エンジンの名前を持つ値型である。駒落ちでは先手が下手、後手が上手になる。

| メソッド | 説明 |
|---------|------|
| `isEngine(side)` / `isHuman(side)` | その手番をエンジン／人間が指すか |
| `hasEngine()` / `hasHuman()` | エンジン／人間が1人でもいるか |
| `engineVsEngine()` / `humanVsHuman()` | エンジン同士／人間同士か |
| `name(side)` | その手番を指す側の名前（エンジンならエンジンの名前） |

対局の条件は `MatchStartOptions::players` で司令塔に渡す。平手か駒落ちかは対局者に持たず、開始局面から判定する（`GameInfo::isHandicap()`）。対局者として表示するのはローカル対局中（`DuringGame`）だけで、`PlayerInfoPresenter` が動作状態を見て `KifuDocument::players()` を出すか決める（検討・解析・通信対局のエンジンは対局者ではない）。

#### 動作状態と対局者による動作分岐

**1. 盤面操作の制御**（`OperationPolicy::boardInput()`、`src/ui/policy/operationpolicy.h`。規則は `AppCapabilities::compute()`（`src/ui/policy/appcapabilities.h`）の1か所）

| 状態 | 盤の手の行き先（`OperationPolicy::BoardInput`） |
|------|------------|
| `DuringPositionEdit` | `Edit`（駒の配置を変える） |
| `Idle`（終局後を含む） | 棋譜を変えてよければ `Variation`（棋譜の変化として記録。`OperationPolicy::canEditRecord()`） |
| `DuringGame` | 窓口の `LocalGameChannel::isHumanToMove()` が真のとき（手を受け付け（`MatchCoordinator::canAcceptMove()`）、手番の側を人間が指す（`isHumanSide()`））だけ `Game`。エンジン同士では不可 |
| `DuringCsaGame` | 対局中（`GameState::InGame`）で自分が人間、自分の手番（`isHumanPlayer()` と `isMyTurn()`）のときだけ `Game`（ローカル対局と同じく対局相手の窓口 `GameChannel::playMove()` へ渡し、通信対局の窓口がサーバーへ送る） |
| `DuringP2pGame` | 自分の手を人間が指していて自分の手番（`P2pGameCoordinator::isHumanToMove()`）のときだけ `Game`（窓口が相手へ送る） |
| 解析・検討・詰み探索・終了処理の後（`disable()`） | `None`（指せない） |

**棋譜を移って・変えてよいか**（`OperationPolicy::canBrowseRecord()`・`canEditRecord()`）

棋譜を移る・変える入口（局面送りのボタン・棋譜欄・分岐候補欄・分岐ツリー・評価値グラフ・定跡ウィンドウの「定跡を外れた手」と「棋譜に展開...」・棋譜解析の結果の行・自動化 API の `kifu.goto`）は、すべてこの2つの関数で決める。

| 状態 | 移ってよいか（`canBrowseRecord`） | 変えてよいか（`canEditRecord`。分岐の削除・本譜にする・並べ替え・定跡の展開） |
|------|------|------|
| `Idle`・`DuringConsideration`・`DuringTsumeSearch` | 可 | 可（対局の棋譜を書いていなければ。検討は表示中の局面が変われば送り直す） |
| `DuringCsaConnection`・`DuringP2pConnection` | 可 | 不可（棋譜は次の対局で置き換わる） |
| `DuringAnalysis` | 可（解析は始めたときの手順の写しで行う。盤と棋譜欄は、「解析を追う」がオンの間だけ解析中の局面を追い、利用者が移るとオフになる） | 不可 |
| `DuringGame`・`DuringCsaGame`・`DuringP2pGame`・`DuringPositionEdit` | 不可 | 不可 |

コメント・しおりを書いてよいかは `canAnnotateRecord()` で、`DuringCsaConnection`（局と局の間）だけ不可にする。次の局が始まると、確認なしに新しい棋譜になって、書いたものが消えるため（対局の間は書ける。対局情報の棋戦・場所・備考は次の局の棋譜に引き継ぐので書ける）。`UiStatePolicyManager::recordAnnotationEnabledChanged` を、合成ルートがコメント欄（`CommentEditorPanel::setEditingEnabled`。書きかけの本文は、書けなくする前に確定する）と棋譜欄のしおりのボタン（`RecordPane::setBookmarkEditEnabled`）につなぐ。しおりのダイアログを開いている間に局が終わることもあるので、`CommentController` は閉じた後に確かめ直す。

どれも `AppCapabilities` の値（`canBrowseRecord`・`canEditRecord`・`canAnnotateRecord`）で、`UiStatePolicyManager` の `WidgetNavigation` の行もこの値を映す（別に持たない）。盤で指した手を記録するのは待機中だけ（上の表）。

**2. エンジンの使用**

エンジンは `EngineSlots` の2つの枠（E1・E2。思考情報と通信ログの表示先）に置き、対局・検討・棋譜解析・CSA 通信対局で共有する（同時には動かない）。

| 用途 | E1 | E2 |
|------|----|----|
| 人間対人間 | 不使用 | 不使用 |
| 人間対エンジン | 対局用（エンジンが後手でも E1） | 不使用 |
| エンジン対エンジン | 先手（下手）のエンジン | 後手（上手）のエンジン |
| 検討・詰み探索（`AnalysisSession`） | 解析用 | — |
| 棋譜解析（`KifuAnalysisSession`） | 解析用 | — |
| CSA 通信対局（`NetworkEnginePlayer` の `MatchEngineSeat`） | 対局用 | — |
| P2P対局でエンジンが指すとき（`P2pGameCoordinator` が持つ `NetworkEnginePlayer` の `MatchEngineSeat`） | 対局用 | — |

どの用途も、エンジンは `EngineSlots::acquire(owner, slot, name)` で枠に作り、使う側は返された move-only の `EngineLease` を持っている間だけエンジンを使う（`engine()`。手放す `reset()`・破棄で枠を空け、持ち主には知らせない）。ほかの持ち主が同じ枠を取った・`destroyEngines()` で全部の枠を破棄したときは、前の持ち主に `engineRevoked(owner)` で知らせ、そのリースは空になる（枠に入っているかは `holds(engine)`）。リースを持つのは `AnalysisSession`・`KifuAnalysisSession`・`MatchEngineSeat`（対局で指すエンジン。`HumanVsEngineStrategy`・`EngineVsEngineStrategy`・`NetworkEnginePlayer` が持つ）。枠の部品は手番や時計を知らず、エンジンの知らせも中継しない。思考情報と通信ログの表示は `EngineDisplayPresenter` が枠のエンジンに結ぶ。

**3. メニュー・ボタンの有効/無効**

`AppCapabilities::compute()`（`src/ui/policy/appcapabilities.h`）が、動作状態と対局の文脈（`AppCapabilities::Context`。進行中の対局に人間がいるか・再開できるか・対局の棋譜を書いているかなど）から機能の可否をまとめて求める（`constexpr` の純粋な関数）。`UiStatePolicyManager`（`src/ui/policy/uistatepolicymanager.cpp`）は、UI 要素ごとに `AppCapabilities` のどの値を使い、不可のときに無効にするか隠すかを決めた投影の表（`kProjections`）を持ち、動作状態が変わる（`AppActivityState::changed()`）たびに、文脈を入れた値（`OperationPolicy::capabilities()`）を表に従ってメニュー・ボタンに映す。

| 状態 | 棋譜ナビゲーション | 対局開始メニュー | 棋譜読込 |
|----------|-----------------|----------------|---------|
| `Idle` | 有効 | 有効 | 有効 |
| `DuringGame`・`DuringCsaGame` | **無効** | **無効** | **無効** |
| `DuringCsaConnection` | 有効（見るだけ。保存・コピーもできる） | **無効** | **無効**（「新規」と「中断」は通信対局をやめる（ログアウト）ので押せる。検討・棋譜解析・エンジン設定は次の対局でエンジンを使うので無効） |
| `DuringConsideration`・`DuringTsumeSearch` | 有効（検討は局面移動で再解析） | **無効** | **無効** |
| `DuringAnalysis` | **無効**（自動進行中） | **無効** | **無効** |

待った・投了・入玉宣言は、ローカル対局では人間が参加するときだけ有効にする（`AppCapabilities::Context::activeChannelHasHuman`。`OperationPolicy` が `GameChannels::activeHasHumanPlayer()` から入れる）。

**4. 動作状態の遷移**

```
Idle ──→ DuringGame ──→ 終局・中断 ──→ Idle
Idle ──→ DuringCsaConnection（接続・ログイン）──→ DuringCsaGame ──→ 終局 ──→ DuringCsaConnection（次の対局を待つ）…
      └─ ログアウト・失敗・予定の対局数を終える・「中断」「新規」──→ Idle
Idle ──→ DuringConsideration / DuringTsumeSearch / DuringAnalysis ──→ 終了 ──→ Idle
Idle ──→ DuringPositionEdit ──→ 編集終了 ──→ Idle
```

自動化 API の `app.state` が返す `play_mode` の文字列は、動作状態と対局者から作る（`playModeName()`、`src/automation/automationcommands_app.cpp`）。

### 3.5 データフロー概要

以下は、ユーザーが盤面上で駒を動かしてから表示が更新されるまでの主要なデータフローである。

```mermaid
sequenceDiagram
    participant User as ユーザー
    participant SV as ShogiView<br/>(盤面描画)
    participant BIC as BoardInteraction<br/>Controller
    participant BMC as BoardMove<br/>Controller
    participant SGC as GameBoard<br/>(対局の盤)
    participant SB as ShogiBoard<br/>(盤面状態)
    participant MC as MatchCoordinator<br/>(司令塔・LiveMatchDriver)
    participant GS as MatchRecordSession<br/>(MatchRecordSink)
    participant LGS as LiveGameSession<br/>(分岐ツリー)
    participant USI as Usi<br/>(エンジン)
    participant DISP as KifuDisplay<br/>Presenter ほか

    User->>SV: マウスクリック<br/>(駒選択→移動先)
    SV->>BIC: clicked(QPoint)
    BIC->>BIC: 駒の選択と合法な移動先の表示<br/>(EngineMoveValidator)
    BIC->>BMC: submit(from, to)<br/>(BoardInputRoute)
    BMC->>BIC: moveFromClick()<br/>(DuringGame の場合)
    BIC->>BIC: 合法手判定・成り/不成の選択<br/>(EngineMoveValidator・PromoteDialog)
    BIC-->>BMC: UsiMove
    BMC->>MC: playHumanMove(UsiMove)<br/>(playUsiMove → GameChannel::playMove)
    MC->>SGC: applyMove(UsiMove, 直前の手の移動先)
    SGC->>SB: replacePosition(指した後の局面)
    SB-->>SV: dataChanged / standChanged<br/>(変わったマスを再描画)
    SGC-->>MC: RecordEntry
    MC-->>BMC: Played
    BMC->>BIC: onMoveApplied()<br/>(移動元・移動先のハイライト)
    MC->>GS: appendRecord()
    GS->>LGS: appendRecord()
    LGS-->>DISP: 表示中の手が変わる<br/>(KifuNavigationState::changed)

    MC->>USI: position + go<br/>(エンジンへ送信)
    USI-->>MC: bestmove<br/>(エンジンの応手)
    MC->>SGC: applyMove(UsiMove)
    SGC->>SB: replacePosition(指した後の局面)
    MC->>GS: appendRecord()
```

#### フロー解説

1. **ユーザー操作**: `ShogiView` がマウスクリックを受け、`clicked` シグナルで `BoardInteractionController` に盤の座標を通知する。駒をつまめるかは行き先（`BoardInputRoute::acceptsInput()`）に聞く。1回目のクリックで駒を選び、設定により `EngineMoveValidator` で合法な移動先を光らせる
2. **着手要求**: 2回目のクリックで、移動元・移動先を行き先の `BoardInputRoute::submit()` に渡す。主画面の行き先 `BoardMoveController` が、動作状態（`AppActivityState`）に応じて処理を分ける。行き先は `OperationPolicy::boardInput()` の1か所で決まる。局面編集中は `PositionEditSession::applyEditMove()`、それ以外はクリックを盤の操作の `BoardInteractionController::moveFromClick()` で `UsiMove` にしてから、待機中は棋譜の変化として `BranchTreeEditController::recordMove()`、対局中は対局相手の窓口（`GameChannel::playMove()`。窓口は `GameChannels::active()`）へ渡す。通信対局・P2P対局の窓口は相手・サーバーへ送り（盤は確認を受けてから動かす。それまでは `BoardInteractionController::showSentMove()` で、表示だけを指した後にする）、ローカル対局は次のとおり
3. **合法手判定と適用**: ローカル対局では、`MatchCoordinator::isHumanSide()` が真の手番のときだけ `BoardInteractionController::moveFromClick()` が `EngineMoveValidator` で合法手かを判定し、クリックを `UsiMove` にする（詰将棋を解く画面も同じ関数）。成り・不成の両方が合法なら成りの選び方（盤の操作を作るときに合成ルートが渡す `PromoteDialog::ask()`）に従う。ローカル対局の窓口から `MatchCoordinator::playHumanMove(UsiMove)` が呼ばれ、エンジンの手と同じく司令塔が対局の盤 `GameBoard::applyMove()` で指し（合法手の確認はここだけ。棋譜の1行は `MoveRecord::play()` が作り、盤には `ShogiBoard::replacePosition()` で変わった所だけを知らせる）、結果は棋譜の1行（`RecordEntry`）で返る
4. **一手の確定**: `MatchCoordinator::playHumanMove()` が指した手を対局者の組ごとの Strategy に渡すと、Strategy を通して `completeMove()` が、値メンバの `LiveMatchDriver::commitLocalMove()` で時計・考慮時間を確定し、行を `MatchRecordSink`（`MatchRecordSession::appendRecord()`）に書く。`MatchRecordSession` はライブ対局のセッション（`LiveGameSession`）経由で分岐ツリー（`KifuBranchTree`）に追記する
5. **表示の同期**:
   - `ShogiView`: `ShogiBoard` の `dataChanged`／`standChanged`／`turnChanged` シグナルで、変わったマスと駒台、手番の表示を更新する。移動元・移動先のハイライトは `BoardInteractionController` が付ける
   - 棋譜欄・分岐・盤・コメント・評価値グラフなど: 分岐ツリーが変わると `KifuNavigationState` が表示中の手を最新の手に進めて `changed()` を出し、`KifuDisplayPresenter`（棋譜欄・分岐候補欄・分岐ツリー）、`BoardSyncController`（盤・ハイライト）などが各自で合わせる
   - `piecePlaced` シグナルでは、駒音を鳴らす（`PieceSoundPlayer`）
6. **エンジン応答**: 対エンジンの対局では、`MatchCoordinator` がエンジンに `position` + `go` を送り（`requestEngineMove()`）、`bestmove` を `GameBoard::applyMove()` で指して一手を確定する。評価値グラフは `engineMovePlayed` シグナルで `EvaluationGraphPresenter::plotEngineScore()` が更新する

#### 棋譜読み込みのデータフロー

```mermaid
sequenceDiagram
    participant User as ユーザー
    participant KFC as KifuFile<br/>Controller
    participant KLC as KifuLoader
    participant KLP as KifuLoadParser<br/>+ 変換器
    participant TREE as KifuBranchTree
    participant NAV as KifuNavigation<br/>State
    participant VIEW as KifuDisplayPresenter<br/>BoardSyncController ほか

    User->>KFC: ファイル選択<br/>(chooseAndLoadKifuFile)
    KFC->>KLC: loadFileAsync(path)
    KLC->>KLP: parseFile(path)<br/>(文字コードと形式の判別)
    KLP-->>KLC: KifuLoadResult<br/>(初期局面 + 本譜・変化 + 対局情報)
    KLC->>TREE: KifuDocument::replaceWithRecord()<br/>→ KifuBranchTreeBuilder::<br/>buildFromKifParseResult()
    KLC-->>KFC: loadFinished(success)
    TREE-->>NAV: reset
    NAV-->>VIEW: changed()<br/>(開始局面へ戻る)
```

棋譜ファイルは6種類のフォーマット（KIF/KI2/CSA/JKF/USEN/USI）のいずれかを `KifuFormats::detectFile()` が自動判別し、`KifuLoadParser` が文字コードを判別して読んで、対応する変換器（`*ToSfenConverter`）で内部表現（SFEN + 指し手列、本譜と変化）に統一変換する。ファイルの読み込みと変換はワーカースレッドで行い、結果の値（`KifuLoadResult`）だけをメインスレッドに渡す。`KifuLoader` が受け取った結果で棋譜の文書（`KifuDocument`。分岐ツリーと対局情報）を置き換えると、表示中の手は開始局面へ戻り、棋譜欄・盤・コメントは `KifuNavigationState::changed()` を受けて各自で合わせる。対局情報は文書の `headerReset` で対局情報ドックへ届く。

### 3.6 アーキテクチャの設計判断

#### なぜMainWindowを薄くするのか

Qt Widgetsアプリケーションでは、`QMainWindow` がメニューバー、ツールバー、ドックウィジェット、セントラルウィジェットの所有者であるため、UI操作の起点が自然とMainWindowに集中する。ShogiBoardQでは、部品の生成と配線を合成ルート（`MainWindowComposer`）に移し、以下の戦略で複雑さを管理している:

- **Presenter クラス**: 状態から表示への反映を分離（`KifuDisplayPresenter`, `PlayerInfoPresenter`, `EngineDisplayPresenter` 等）
- **Controller クラス**: 利用者操作の処理を分離（`BoardMoveController`, `KifuAnalysisController`, `ConsiderationUiController` 等）
- **Coordinator クラス**: 複数コンポーネントにまたがる流れを調整（`SessionResetCoordinator`, `CsaGameUiController` 等）
- **ドメインモジュール**: 部品を所有し、モジュール内のシグナルとメニュー・ツールバーの項目を自分でつなぐ（`src/app/modules/`）
- **合成ルート**: `MainWindowComposer` が起動時に部品を全部作ってから結ぶ（[composition-root.md](composition-root.md)）

これらのパターンの詳細は[第4章](#第4章-設計パターンとコーディング規約)で解説する。

#### コア層の独立性

`core/` ディレクトリのコードは Qt GUI（`QWidget`, `QGraphicsView` 等）に依存せず、純粋なC++とQtのユーティリティクラス（`QString`, `QPoint`, `QMap` 等）のみを使用する。これにより:

- ゲームロジックの単体テストが容易になる
- UI変更がルールエンジンに影響しない
- 将来的にCLI版やWebバックエンドへの再利用が可能になる

<!-- chapter-3-end -->

---

<!-- chapter-4-start -->
## 第4章 設計パターンとコーディング規約

本章では、ShogiBoardQ全体で繰り返し使われる設計パターンと、守るべきコーディング規約を解説する。新規コードを書く際はこれらのパターンに従うこと。

### 4.1 Deps構造体パターン

#### 目的

クラスが必要とする外部オブジェクト（依存）を1つの構造体にまとめ、コンストラクタで一括注入する。これにより以下の利点が得られる:

- **依存の明示化**: クラスが何に依存しているかがヘッダの `Deps` 定義を見るだけで分かる
- **合成ルートでの組み立て**: `MainWindowComposer` が、依存する部品を先に作ってから、各部品の `Deps` を組んで渡す
- **テスト容易性**: テスト時にモックやスタブを `Deps` 経由で注入できる

#### 基本構造

```cpp
class SomeClass : public QObject {
    Q_OBJECT
public:
    struct Deps {
        ObjectA* objA = nullptr;     ///< 説明（非所有）
        ObjectB* objB = nullptr;     ///< 説明（非所有）
        AppActivityState* activity = nullptr;   ///< 動作状態（非所有）
    };

    explicit SomeClass(const Deps& deps, QObject* parent = nullptr);

private:
    Deps m_deps;
};
```

**要点**:
- `Deps` はクラス内の `public` セクションに定義する
- 全フィールドに `nullptr` または適切なデフォルト値を設定する
- ポインタは全て**非所有**（`Deps` を受け取る側は所有権を持たない）
- `///<` でフィールドの説明を付ける
- 依存は作るときに全部渡す。作ったあとで依存を差し替える `updateDeps()` のような関数は置かない

#### 実例: ConsiderationUiController

```cpp
// src/ui/controllers/considerationuicontroller.h

class ConsiderationUiController : public QObject {
    Q_OBJECT
public:
    struct Deps {
        QWidget* parentWidget = nullptr;                             ///< エンジン設定ダイアログの親
        ConsiderationPanel* considerationPanel = nullptr;  ///< 検討タブ（必須、非所有）
        AnalysisSession* session = nullptr;                          ///< 検討のセッション（必須、非所有）
        const KifuNavigationState* navState = nullptr;               ///< 検討する局面（表示中の手）
    };

    explicit ConsiderationUiController(const Deps& deps, QObject* parent = nullptr);
    // ...
};
```

> **注目**: 動作状態が要る部品は `AppActivityState*` を受け取る。`QString*` のような値のフィールドへのポインタは渡さず、状態のコピーも部品に持たない。読むだけの依存は `const KifuNavigationState*` のように `const` で受け取る。

#### QObject でない部品の Deps

`OperationPolicy` のように QObject でない部品も `Deps` を `const` で保持する。依存が無いものは「操作できない」「対局していない」と答える。

```cpp
// src/ui/policy/operationpolicy.h

class OperationPolicy
{
public:
    struct Deps {
        const AppActivityState* activity = nullptr;
        const ShogiBoard* board = nullptr;
        const MatchCoordinator* match = nullptr;
        const CsaGameCoordinator* csaGame = nullptr;     ///< 通信対局の司令塔
        /// 対局していないとき、盤上の着手を棋譜の変化として記録できるか
        const BranchTreeEditController* branchEdit = nullptr;
    };

    explicit OperationPolicy(const Deps& deps) : m_deps(deps) {}
    // ...
private:
    const Deps m_deps;
};
```

#### 実例: MatchCoordinator::Deps

司令塔の `Deps` は依存する部品のポインタだけを持つ。上の層への知らせはシグナルで出し、棋譜の行は `setRecordSink()` で渡された `MatchRecordSink` に書く（[4.3節](#43-シグナルと-stdfunction-コールバック)）。

```cpp
// src/game/matchcoordinator.h

struct Deps {
    GameBoard* gameBoard = nullptr;             ///< 対局の盤（必須、非所有）
    ShogiClock* clock = nullptr;                ///< 対局の時計（必須、非所有）
    AppActivityState* activity = nullptr;       ///< アプリの動作状態（必須、非所有）
    EngineSlots* engines = nullptr;  ///< エンジンの枠 E1・E2（必須、非所有。検討と共有する）
};
```

### 4.2 合成ルートでの組み立て

#### 目的

アプリの部品は、合成ルートの `MainWindowComposer`（`src/app/mainwindowcomposer*.cpp`）が起動時に全部作る。部品を初めて使うときに作る遅延生成（`ensure*()`）は使わない。これにより:

- **作る順番が1か所で決まる**: `MainWindowComposer::compose()` を読めば、何がどの順で作られるか分かる
- **依存をポインタで渡せる**: 依存する部品を先に作り、そのポインタを `Deps` に入れて渡す。生成前の部品を指すための `std::function<X*()>` のゲッターや、後から依存を差し替える関数が要らない
- **シグナルは全部作ってからつなぐ**: シグナルでつながるだけの部品どうしは、作る順を気にしなくてよい

置き換えの経緯と規則の全文は [composition-root.md](composition-root.md) を参照。

#### 起動の3段階

`MainWindowComposer::compose()` は次の順に呼ぶ。

| 段階 | メソッド | ファイル |
|---|---|---|
| 1. 生成 | `buildModules()`（共有の土台 `AppCoreServices` → `RecordModule` → `BoardModule` → `AnalysisModule` → `MatchModule` → `JosekiModule` → `ShellModule`。どれもコンストラクタだけで作り終え、ドックは `ShellModule` が作る） | `mainwindowcomposer.cpp` + `app/modules/*.cpp` |
| 2. 接続 | `wireModules()`（各モジュールの `wireInternal()` → 各モジュールの `wireMenuActions()` → `wireUiPolicyProjections()` → `wireCrossModule()`） | `mainwindowcomposer.cpp` + `app/modules/*module.cpp` |
| 3. 初期表示 | `RecordModule::initializeDisplay()` → `ShellModule::finalizeUi()` | `app/modules/*module.cpp` |

`--automation` 指定時だけ、`startAutomationServer()`（`mainwindowcomposer_automation.cpp`）が自動化 API のサーバーを作り、`ShellModule` へ所有権を渡す。

部品は、複数のモジュールが使う共有の土台 `AppCoreServices`（棋譜の文書・盤・時計・エンジンの枠・3つの司令塔・`GameChannels`・`OperationPolicy`・定跡のセッション）と 6 つのドメインモジュール（`src/app/modules/*module.h`）に `std::unique_ptr`（ウィジェットは `MainWindow` を親にする）として持つ。動作状態 `AppActivityState`（`src/common/appactivitystate.h`）は `AppCoreServices` の値メンバである。土台とモジュールは `MainWindowComposer` が所有する。

#### 規則

1. 新しい部品は該当するドメインモジュール（`RecordModule`・`BoardModule`・`MatchModule`・`AnalysisModule`・`JosekiModule`・`ShellModule`）にメンバを足し、起動時に1回だけ作る（2つ以上のモジュールが使う GUI に依存しない部品は `AppCoreServices`）。非ウィジェットは `std::unique_ptr`（宣言の逆順 LIFO で破棄）、ウィジェットは `MainWindow` を親にして `QPointer` で保持する。
2. 依存は部品のポインタで渡す。`std::function<X*()>` のゲッターや `ensure*` コールバックは使わない。
3. 動作状態は `AppActivityState` に置き、部品は `&core.activity()`（`AppActivityState*`）を受け取る。値のフィールドへのポインタは渡さず、部品のメンバに状態のコピーを持たない。状態を変える部品は `begin()` で `ActivityLease` を受け取る。
4. `std::function` は、上位へ問い合わせ・操作を委ねるコールバックにだけ使う（[4.3節](#43-シグナルと-stdfunction-コールバック)）。
5. テストは `MainWindow::composer()` のモジュールアクセサ（`record()`・`board()`・`match()`・`analysis()`・`joseki()`・`shell()`）と `activity()` で部品と動作状態を読む。

`tests/tst_structural_kpi.cpp` の `appLayerHasNoLazyEnsure` が app 層に `ensure*` がないことを、`testsDoNotRedefinePrivate` がテストで `#define private public` を使っていないことを確かめる。

#### 例: 依存する部品を先に作って渡す

エンジンの枠 `EngineSlots` は `AppCoreServices` が最初に作り、同じ枠を司令塔と検討のセッションの `Deps` に入れる。

```cpp
// src/app/modules/appcoreservices.cpp（抜粋）
MatchCoordinator::Deps md;
md.gameBoard = m_gameBoard.get();
md.clock = m_clock.get();
md.activity = &m_activity;
md.engines = m_engines.get();
m_coordinator = std::make_unique<MatchCoordinator>(md);

// src/app/modules/analysismodule.cpp（createControllers、抜粋）
AnalysisSession::Deps sd;
sd.engines = engines;
sd.activity = activity;
sd.navState = navState;
m_analysisSession = std::make_unique<AnalysisSession>(sd);
```

#### 例外

- 3つの司令塔（`MatchCoordinator`・`CsaGameCoordinator`・`P2pGameCoordinator`）は手順の受け手の `MatchRecordSession` より先に作るので、受け手だけは `MatchModule` のコンストラクタで `GameChannels::setRecordSinkAll()` によって渡す（各窓口が自分の司令塔の `setRecordSink()` を呼ぶ）。
- `AutomationServer` は `--automation` 指定時だけ `MainWindowComposer::startAutomationServer()` で作る。

#### 部品の中で持つ下位部品

部品が自分の中に持つ下位の部品は、部品自身が作ってよい。たとえば `ThinkingPanel`（思考ドックの中身）は2つのエンジン欄 `EngineInfoWidget` と思考の表 `ThinkingTableView` をコンストラクタで作る。`AnalysisModule` は `ThinkingPanel` を `EngineDisplayPresenter` の `Deps` に渡し、エンジン欄は `EngineDisplayPresenter` が `info1()`・`info2()` で読む:

```cpp
// src/widgets/panels/thinkingpanel.cpp

m_info1 = new EngineInfoWidget(this);
m_view1 = new ThinkingTableView(AnalysisSettings::ThinkingTable::Match, this);
```

```cpp
// src/app/modules/analysismodule.cpp（createControllers）
ed.thinkingPanel = m_thinkingPanel;
```

app 層（`src/app/`）には `ensure*` の形の遅延生成を置かない。

### 4.3 シグナルと std::function コールバック

#### 目的

下の層（`game/`・`analysis/` 等）のクラスが上の層（画面・棋譜欄・ダイアログ）に何かをさせたいとき、UI のクラスを直接参照しない。上の層への知らせ方は次の3つを使い分ける。これにより:

- **層間の依存ルールを維持**: 下の層が上の層のヘッダーを含めない（[3.2節](#32-層間の依存ルール)）
- **柔軟な差し替え**: テストでは受け手を差し替えられる
- **責務の分離**: 「何が起きたか」は下の層が決め、「どう表示するか」は上の層が決める

| 方法 | 使う場面 | 例 |
|------|---------|-----|
| **シグナル** | 起きたことを知らせる（受け手は何人でもよい） | `MatchCoordinator::gameEnded`・`engineMovePlayed`・`resumeAvailabilityChanged`、`ShogiClock::timeUpdated`、`AnalysisSession::considerationModeEnded` |
| **インターフェイス** | 下の層が上の層へ書き込む・頼む操作の組 | `MatchRecordSink`（司令塔 → 棋譜）、`MatchStrategyHost`（Strategy → 司令塔）、`GameChannel`（利用者の操作 → ローカル対局・通信対局）、`MatchTimeSource`（エンジン → 持ち時間の出どころ） |
| **`std::function`** | 上の層の判断を聞く・1つの操作を委ねる | `KifuNavigationController::Guards::canBrowse`・`leaveGuards`、`PendingDocumentEditors::add()` の確定と問い合わせ、成りの選び方（`BoardInteractionController` に渡す `PromoteDialog::ask`） |

#### 実例: MatchCoordinator のシグナルと MatchRecordSink

司令塔（`MatchCoordinator`）はフックの構造体を持たない。評価値・終局・再開できるかの変化はシグナルで知らせ、確定した棋譜の行は `MatchRecordSink`（`src/game/matchrecordsink.h`）へ書く。時計の表示は司令塔を通さず、`TimeDisplayPresenter` が `ShogiClock::timeUpdated` を直接受ける。

```cpp
// src/game/matchrecordsink.h
class MatchRecordSink {
public:
    /// 新しい対局の棋譜を始める
    virtual void beginRecord(const MatchRecordStart& start) = 0;
    /// 行を追記できるか（対局中のセッションが終わっていれば false。司令塔はその手を指さない）
    virtual bool canAppendRecord() const = 0;
    virtual void appendRecord(const RecordEntry& entry) = 0;
    /// 末尾の count 行を取り消せるか
    virtual bool canUndoRecords(int count) const = 0;
    virtual void undoRecords(int count) = 0;
    /// 終局で棋譜を確定する（autoSave なら自動保存する）
    virtual void finishRecord(bool autoSave) = 0;
protected:
    ~MatchRecordSink() = default;
};
```

受け手は対局の棋譜の UI 側の `MatchRecordSession`（`src/ui/controllers/matchrecordsession.h`）で、`MatchModule` のコンストラクタが `GameChannels::setRecordSinkAll(m_recordSession.get())` で、ローカル・CSA・P2P の3つの司令塔にまとめて渡す。司令塔は受け手を値メンバの `LiveMatchDriver` に持たせ、行はドライバが書く。シグナルの受け手は `MatchModule::wireInternal()` と `MainWindowComposer::wireCrossModule()` がつなぐ（終局の知らせはローカル対局の画面 `LocalGameUiController` が受ける）。

```cpp
// src/app/mainwindowcomposer.cpp（wireCrossModule、抜粋）
connect(channels, &GameChannels::engineMovePlayed, m_analysis->evalGraph(), &EvaluationGraphPresenter::plotEngineScore);
connect(m_match->coordinator(), &MatchCoordinator::movesUndone, m_analysis->evalGraph(), &EvaluationGraphPresenter::trimToPly);
connect(m_match->coordinator(), &MatchCoordinator::resumeAvailabilityChanged,
        m_shell->uiStatePolicy(), &UiStatePolicyManager::refreshResumeAvailability);

// src/app/modules/matchmodule.cpp（wireInternal、抜粋）
connect(match, &MatchCoordinator::gameEnded, localUi, &LocalGameUiController::onGameEnded);
connect(match, &MatchCoordinator::gameOverMessage, localUi, &LocalGameUiController::showGameOverMessage);
```

#### 実例: std::function で上の層の操作を委ねる

`std::function` は `Deps`（またはコンストラクタに渡す値の構造体）のメンバーにして、各モジュールが `std::bind` かラムダで組む。

```cpp
// src/app/modules/recordmodule.cpp（コンストラクタ、抜粋）
// 利用者の操作で棋譜を移る前の確認をコンストラクタに渡す
KifuNavigationController::Guards navGuards;
navGuards.canBrowse = std::bind(&OperationPolicy::canBrowseRecord, policy);
navGuards.leaveGuards.append(std::bind(&CommentController::confirmLeaveEditingMove, m_commentController.get()));
m_kifuNavController = std::make_unique<KifuNavigationController>(navState, std::move(navGuards));
```

文書（`KifuDocument`）は UI の未確定の入力を知らない。対局情報欄のセル・コメント欄の未更新の本文は、合成ルートが UI 層の `PendingDocumentEditors`（`src/ui/controllers/pendingdocumenteditors.h`）に確定と問い合わせの関数を登録し（`add()`）、保存・書き出し・対局の開始の前に使う側が `commitAll()`・`hasPendingEdits()` を呼ぶ。

#### コールバックと Deps の使い分け

| 構造体のメンバー | 格納するもの | 特徴 |
|--------|------------|------|
| **部品のポインタ** | 依存オブジェクト（非所有） | 参照を保持するだけ。作るときに渡す |
| **`std::function`** | 上の層への問い合わせ・操作 | 下の層から上の層のクラスを参照せずに呼べる |

`MatchCoordinator::Deps` は部品のポインタだけを持つ（[4.1節](#41-deps構造体パターン)）。上の層へのコールバックが要るのは、層をまたいで1つの問い合わせ・操作を委ねるときだけである。

### 4.4 ドメインモジュールの接続

#### 目的

シグナル/スロット接続のコードは MainWindow に集中しがちである。接続は、部品を持つドメインモジュール（`src/app/modules/`）と合成ルートの決まった関数に分けて書き、MainWindow には置かない。接続の関数は `connect()` だけを行い、表示や処理は持たない（命名の使い分けは [4.5節](#45-mvpパターン-presentercontrollercoordinator-の使い分け)）。

#### 接続の置き場所

| 関数 | ファイル | つなぐもの |
|-------|---------|------|
| 部品のコンストラクタ | 各部品 | 部品が `Deps` で受け取った相手のシグナル → 自分のスロット |
| `wireInternal()` | `app/modules/*module.cpp` | 同じモジュールの部品どうし（共有の土台 `AppCoreServices` の部品のシグナルも） |
| `wireMenuActions(ui)` | `app/modules/*module.cpp` | メニュー・ツールバーの `QAction` → そのモジュールの部品のスロット |
| `wireUiPolicyProjections()` | `app/mainwindowcomposer.cpp` | 動作状態からの規則（`UiStatePolicyManager`）→ 各パネルのボタンの有効・無効 |
| `wireCrossModule()` | `app/mainwindowcomposer.cpp` | モジュールをまたぐ接続だけ |

チェックできる項目（合法手の表示・ツールバー・駒音・秒読み・移動元）は、設定を持つ部品の今の値（`BoardInteractionController::legalMovesVisible()`・`MainWindowAppearanceController::isToolBarVisible()`・`PieceSoundPlayer::isEnabled()`・`ByoyomiSoundPlayer::isEnabled()`・`LanguageController::notationOrigin()`）から始め、変えたらその部品に渡す（保存は部品が行う。モジュールの補助関数 `bindCheck()`）。モジュールがつながない項目は、排他の組（言語・指し手の表記。組と選択の印を持つ `LanguageController`）、項目を作る部品のメニュー（保存したレイアウトの一覧。`DockLayoutManager` を作るときにコンストラクタへメニューを渡す）、矢印の切り替え（`BoardArrowActions`）が正本の「盤に定跡手を表示」である。

#### 実例: モジュール内の接続とメニュー

```cpp
// src/app/modules/recordmodule.cpp（抜粋）

void RecordModule::wireInternal(QStatusBar* statusBar)
{
    KifuNavigationController* nav = m_kifuNavController.get();
    nav->bindButtons(m_recordPane->stepButtons());
    connect(m_recordPane, &RecordPane::mainRowChanged, nav, &KifuNavigationController::selectRecordRow);
    connect(m_recordPane, &RecordPane::branchRowActivated, nav, &KifuNavigationController::selectBranchCandidateRow);
    connect(m_branchTreeView, &BranchTreeView::nodeActivated, nav, &KifuNavigationController::selectBranchTreeNode);
    // ...
}

void RecordModule::wireMenuActions(Ui::MainWindow& ui)
{
    KifuFileController* files = m_kifuFileController.get();
    connect(ui.actionOpenKifuFile, &QAction::triggered, files, &KifuFileController::chooseAndLoadKifuFile);
    connect(ui.actionSaveAs, &QAction::triggered, files, &KifuFileController::saveKifuToFile);
    // ...
}
```

#### 実例: モジュールをまたぐ接続

評価値グラフ（`AnalysisModule`）のクリックで棋譜（`RecordModule`）を移る、対局（`MatchModule`）の評価値をグラフに足す、のような接続だけを `MainWindowComposer::wireCrossModule()` に書く（例は [4.3節](#43-シグナルと-stdfunction-コールバック)）。合成ルートは部品をモジュールのアクセサ（`m_match->coordinator()` など）で読み、判断は持たない。

### 4.5 MVPパターン: Presenter/Controller/Coordinator の使い分け

ShogiBoardQの `ui/` ディレクトリには3種類のクラスが存在する。それぞれの責務と命名規則を以下にまとめる。

#### 役割の比較

| 種類 | 命名規則 | 責務 | 例 |
|------|---------|------|-----|
| **Presenter** | `*Presenter` | **Model→View の表示更新**。データを受け取り、ウィジェットの表示を更新する | `KifuDisplayPresenter`, `PlayerInfoPresenter` |
| **Controller** | `*Controller` | **ユーザー操作のハンドリング**。UIイベントを受け取り、適切なアクションを実行する | `ConsiderationUiController`, `LanguageController` |
| **Coordinator** | `*Coordinator` | **複数コンポーネントの調整**。複数のウィジェットやコントローラにまたがる操作を司る | `SessionResetCoordinator`, `CommentController` |

#### データフローの方向

```
  ユーザー操作 ──→ Controller ──→ ドメイン層
                                      │
                                      ↓
              View ←── Presenter ←── Model/データ変更
                                      │
                                      ↓
                   Coordinator ──→ 複数ウィジェット同期
```

#### Presenter の実例

**KifuDisplayPresenter** — 表示中の手と手順を、棋譜欄・分岐候補欄・分岐ツリーに映す。状態の写しは持たず、毎回 `KifuNavigationState` から作る:

```cpp
// src/ui/presenters/kifudisplaypresenter.h

class KifuDisplayPresenter : public QObject {
    Q_OBJECT
public:
    struct Deps {
        KifuNavigationState* navState = nullptr;      ///< 表示中の手（必須）
        LiveGameSession* liveSession = nullptr;       ///< 対局中の手順（必須）
        KifuRecordListModel* recordModel = nullptr;   ///< 棋譜欄（必須）
        KifuBranchListModel* branchModel = nullptr;   ///< 分岐候補欄（必須）
        QTableView* recordView = nullptr;             ///< 棋譜欄の表（選択と表示位置を合わせる）
        BranchTreeView* treeView = nullptr;           ///< 分岐ツリーの図
    };

    explicit KifuDisplayPresenter(const Deps& deps, QObject* parent = nullptr);

public slots:
    /// 表示中の手・手順・ツリーに合わせて描き直す
    void refresh();
};
```

**PlayerInfoPresenter** — 盤の対局者名を出す（対局者と対局情報は棋譜の文書 `KifuDocument` が持ち、このクラスは読むだけ。エンジンの表示は `EngineDisplayPresenter`）:

```cpp
// src/ui/presenters/playerinfopresenter.h（抜粋）

class PlayerInfoPresenter : public QObject {
    Q_OBJECT
public:
    struct Deps {
        const KifuDocument* document = nullptr;      ///< 対局者と対局情報（必須、非所有）
        const AppActivityState* activity = nullptr;  ///< 対局中か（必須、非所有）
        ShogiView* shogiView = nullptr;
    };

    /// 盤に出す side の対局者名（対局中は対局者、対局していなければ対局情報の名前。どちらも空なら
    /// 「先手」「後手」）。読み筋盤（PvBoardController）も使う
    static QString boardName(const KifuDocument& document, const AppActivityState& activity, Turn side);

private slots:
    /// 対局中なら対局者（KifuDocument::players()）の名前を、対局していなければ対局情報の名前を盤に出す。
    /// 文書の playersChanged・headerReset・headerEdited・headerValueSet と動作状態の changed を自分で受ける
    void refresh();
};
```

**EngineDisplayPresenter** — エンジンの表示の持ち主。枠 E1・E2 のエンジンを思考の表・情報欄・通信ログのモデルと結び（`UsiModelBinding`）、検討タブの実行の状態（`ConsiderationPanel::setRunState()`）・情報欄・検討の表への読み筋を検討のセッション（`AnalysisSession`）の知らせだけから決める。2つ目のエンジン欄と評価値グラフの系列名は文書の対局者（`KifuDocument::playersChanged`）から、検討・詰み探索ではそのエンジン（`AnalysisSession::engineNamesChanged`）から、通信対局・P2P対局は司令塔が知らせる自分のエンジン（`CsaGameCoordinator::matchEngineStarted`・`P2pGameCoordinator::matchEngineStarted` → `showMatchEngine()`。棋譜の対局者はサーバー・相手の伝えた名前）から決める。棋譜を作り直すときの表示の消去は `clearAll()`（文書の置き換えで呼ぶ。棋譜に結び付く表示だけを消し、通信ログと、結んでいるエンジンの名前は残す）、前の対局の通信ログ（USI・CSA）の消去は `clearEngineLogs()`（対局を始めるときに司令塔が出し、3つの窓口をまとめた `GameChannels::engineStarting` で呼ぶ。通信対局はログインとエンジンの起動の後に START で棋譜を作り直すので、棋譜の作り直しでは消さない）:

```cpp
// src/ui/presenters/enginedisplaypresenter.h（抜粋）

class EngineDisplayPresenter : public QObject {
    Q_OBJECT
public:
    struct Deps {
        EngineSlots* engines = nullptr;        ///< エンジンの枠（必須）
        AnalysisSession* analysis = nullptr;              ///< 検討・詰み探索のセッション
        const KifuDocument* document = nullptr;           ///< 対局者（2つ目のエンジン欄・系列名）
        // ... 通信ログ・思考の表（E1/E2）・検討の表・棋譜解析の結果・思考ドック・検討ドック・評価値グラフ・ログ窓
    };

    /// 前の対局・検討・解析の、棋譜に結び付くエンジンの表示を消す（思考情報・検討・解析結果。
    /// 結んでいないエンジンの名前も消す）。通信ログは消さない
    void clearAll();
    /// 前の対局の通信ログ（USI・CSA）を消す（対局を始めるとき）
    void clearEngineLogs();
    /// 通信対局の自分のエンジンの名前を評価値グラフの系列名にする
    void showMatchEngine(Turn side, const QString& engineName);
};
```

#### Controller の実例

**BoardSyncController** — 表示中の手（`KifuNavigationState`）が変わるたびに、盤をその局面に合わせ、指し手のハイライトを示す:

```cpp
// src/ui/controllers/boardsynccontroller.h

class BoardSyncController : public QObject {
    Q_OBJECT
public:
    struct Deps {
        KifuNavigationState* navState = nullptr;               ///< 表示中の手（必須）
        ShogiBoard* board = nullptr;                           ///< 盤（必須）
        BoardInteractionController* boardController = nullptr; ///< ハイライトとクリック待ち（必須）
    };

    explicit BoardSyncController(const Deps& deps, QObject* parent = nullptr);

public slots:
    /// 盤・手のハイライト・手番の表示を表示中の手に合わせる
    void syncToCurrentNode();
};
```

**ConsiderationUiController** — 検討タブの開始・中止・エンジン変更の操作を検討のセッションへ伝える
**LanguageController** — 言語切替操作を処理
**BoardMoveController** — 主画面の盤で指した手の行き先（`BoardInputRoute`）。動作状態に応じて受け付けるかと処理を決める

#### Coordinator の実例

**KifuLoader** — 棋譜ファイル・貼り付け・局面を読み、棋譜の文書（`KifuDocument`）を置き換える
**CommentController** — 表示中の手のコメントをコメント欄に出し、編集をその手のノードに書く

#### 命名ガイドライン

| やりたいこと | 使うべきクラス種 | 命名例 |
|-------------|---------------|--------|
| データをウィジェットに反映したい | Presenter | `FooPresenter` |
| ユーザー操作に反応したい | Controller | `FooController` |
| 複数コンポーネントを同期したい | Coordinator | `FooCoordinator` |
| シグナル/スロット接続を整理したい | ドメインモジュールの接続の関数（新しいクラスは作らない） | `wireInternal()`・`wireMenuActions()` |

### 4.6 ErrorBus: グローバルエラー通知

#### 仕組み

`ErrorBus` はシングルトンパターンのイベントバスで、アプリケーション内のどこからでもエラーを発行し、購読者に一斉配信する。

```cpp
// src/common/errorbus.h

class ErrorBus final : public QObject {
    Q_OBJECT
public:
    static ErrorBus& instance();

    /// 深刻度付きメッセージを発行する（messagePosted を出す）
    void postMessage(ErrorBus::ErrorLevel level, const QString& message);

signals:
    /// 深刻度付きメッセージが発行された（→ NotificationPresenter::displayMessage）
    void messagePosted(ErrorBus::ErrorLevel level, const QString& message);

private:
    explicit ErrorBus(QObject* parent = nullptr) : QObject(parent) {}
    Q_DISABLE_COPY_MOVE(ErrorBus)
};
```

```cpp
// src/common/errorbus.cpp

ErrorBus& ErrorBus::instance() {
    static ErrorBus inst;
    return inst;
}
```

#### 使い方

**エラーの発行**（ui より下の層。今は core の `ShogiBoard::setSfen()` だけ）:

```cpp
ErrorBus::instance().postMessage(ErrorBus::ErrorLevel::Error, error);
```

ui・app の部品は `ErrorBus` に流さず、`NotificationPresenter::information`・`warning`・`critical` を題名付きで直接呼ぶ（`ErrorBus` を通すと題名が「Warning」などの決まった語になる。`tst_structural_kpi` の `uiAndAppUseNotificationPresenter` が検査する）。

**エラーの受信**（`ShellModule::wireInternal()` で接続）:

```cpp
connect(&ErrorBus::instance(), &ErrorBus::messagePosted,
        m_c.shell.notifications, &NotificationPresenter::displayMessage);
```

#### 設計上のポイント

- ui より下の層（core など）が、UIに依存せずにエラーを通知できる
- `NotificationPresenter` が `messagePosted` シグナルを受けて、深刻度に応じた表示を行う
- `Q_DISABLE_COPY_MOVE` でコピー/ムーブを禁止し、シングルトンの一意性を保証する

### 4.7 コーディング規約

#### コンパイラ警告

全てのソースコードは以下の警告オプション付きでコンパイルされる:

```
-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
-Wnon-virtual-dtor -Woverloaded-virtual -Wformat=2 -Wimplicit-fallthrough
-Wunused -Wunused-function -Wunused-variable -Wunused-parameter
```

**警告をエラーとして扱わないが、0警告を目標とする。**

#### connect() でのラムダ禁止

本プロジェクトでは `connect()` 文でのラムダ式使用を禁止している。

```cpp
// 正しい: メンバ関数ポインタ構文
connect(sender, &Sender::signal, receiver, &Receiver::slot);

// 禁止: ラムダ式
connect(sender, &Sender::signal, [this]() { /* ... */ });
```

**理由**:
- ラムダ内で `this` をキャプチャした場合、`sender` より先に `receiver` が破棄されるとダングリングポインタになる
- メンバ関数ポインタ構文では、`receiver` が破棄されると Qt が自動的に接続を切断する
- コードの追跡性（どこに接続されているかの `grep` による検索）が向上する
- デバッガでのスタックトレースが読みやすくなる

> **例外**: `Deps` 構造体内の `std::function` コールバック（[4.3節](#43-シグナルと-stdfunction-コールバック)）に渡すラムダはこのルールの対象外である。ラムダ禁止はあくまでも `connect()` に限定される。

#### std::as_const() の使用

Qt コンテナ（`QList`, `QMap` 等）を range-for ループで走査する際、暗黙的なデタッチ（コピー）を防ぐために `std::as_const()` を使用する:

```cpp
// 正しい: デタッチ防止
for (const auto& item : std::as_const(list)) { /* ... */ }

// 警告: clazy-range-loop-detach
for (const auto& item : list) { /* ... */ }
```

**理由**: Qt のコンテナは暗黙共有（implicit sharing）を採用しており、非const参照で走査するとコピーオンライトが発生する場合がある。`std::as_const()` で const 参照を強制することで、不要なコピーを確実に防止する。

#### シグナル・スロットの宣言（clazy）

clazy の level0・level1 の警告を出さないように書く。

- `signals:` / `public slots:` の引数型は、MOC が正規化できるよう完全修飾する。ネスト型は `ClassName::NestedType` と書く（例: `void gameEnded(const MatchCoordinator::GameEndInfo& info);`）。Qt6 では `QVector` は `QList` に正規化されるので `QList` を使う
- `const` メソッドや、引数なしで値を返す getter を `signals:` / `public slots:` に置かない。`connect()` で使わないメソッドは `public:` に置く

#### 静的解析

`.clang-tidy` で以下のチェックが有効化されている:

| チェック | 検出対象 |
|---------|---------|
| `clang-diagnostic-unused-*` | 未使用の警告 |
| `misc-unused-*` | 未使用コードの検出 |
| `clang-analyzer-deadcode.*` | デッドコード解析 |
| `readability-redundant-*` | 冗長なコードの検出 |
| `modernize-*` | C++ の新しい書き方への置き換え（一部を除く） |

cppcheck は `-DENABLE_CPPCHECK=ON` で有効になり、`warning,style,performance,portability` を検査する。未使用関数の検査（`unusedFunction`）は誤検出が多いので、`-DENABLE_CPPCHECK_UNUSED_FUNCTION=ON` を足したときだけ行う。

### 4.8 コメントスタイル

コメントの記述方針の詳細は [commenting-style-guide.md](commenting-style-guide.md) を参照。以下に要点を要約する。

#### 基本方針

| 項目 | 規約 |
|------|------|
| **言語** | 日本語 |
| **記法** | Doxygen 形式（`/** */`, `///`, `///<`） |
| **記述場所** | ヘッダファイル（`.h`）。`.cpp` には実装上の補足のみ |
| **原則** | **Why（なぜ）を書く。What（何）はコードが語る** |

#### 記法の使い分け

| 記法 | 用途 |
|------|------|
| `/** ... */` | クラス、メソッド、構造体のDoxygen複数行ドキュメント |
| `///` | 1行で収まるDoxygenドキュメント |
| `///<` | enum値・メンバ変数の行末コメント |
| `// ---` | セクション区切り内の小見出し |

#### 書かないコメント

- `// コンストラクタ`、`// デストラクタ` — 見れば分かる
- `// getter` / `// setter` — 命名規約から自明
- 変更履歴・日付コメント — Git で管理する
- コメントアウトしたコード — 削除して Git に任せる

#### 適用タグ

スタイルガイドを適用したファイルには以下のタグを付ける:

```cpp
/// @todo remove コメントスタイルガイド適用済み
```

リリース時に一括検出・除去する:
```bash
grep -rn "@todo remove コメントスタイルガイド適用済み" src/
```

詳細は [commenting-style-guide.md](commenting-style-guide.md) を参照。

<!-- chapter-4-end -->

---

<!-- chapter-5-start -->
## 第5章 core層：純粋なゲームロジック

core層（`src/core/`）は将棋のルールと盤面状態を表現する純粋なゲームロジック層である。Qt の GUI モジュール（`QtWidgets` 等）に依存せず、`QObject`・`QString`・`QVector` 等の QtCore モジュールのみを使用する。

### 5.1 core層の設計思想

#### GUI非依存の意義

core層が GUI に依存しないことで、以下のメリットが得られる。

| メリット | 説明 |
|---------|------|
| **テスタビリティ** | ウィンドウ生成なしで盤面操作・合法手判定をテストできる |
| **再利用性** | CLI ツール、別の GUI フレームワーク、エンジン内部などに転用可能 |
| **コンパイル高速化** | GUI ヘッダへの依存がないため、変更時の再コンパイル範囲が限定される |
| **関心の分離** | 「ルール」と「表示」が明確に分かれ、どちらかの変更が他方に波及しない |

#### ファイル構成

```
src/core/
├── shogitypes.h              手番（Turn）と駒（Piece）
├── piecerules.h              駒の規則（1組の駒の枚数・行き所のない駒・成れる段・持ち駒の並び）
├── shogiposition.h / .cpp    局面の値（Position。SFEN の読み書きと指し手の適用）
├── shogiboard.h / .cpp       表示・局面編集に使う盤（Position を1つ持ち、変更を知らせる）
├── usiposition.h / .cpp      エンジンに探索させる局面（UsiPosition）
├── usimove.h                 USI と1対1の指し手の値（UsiMove / BoardSquare）
├── shogimove.h / .cpp        指した手の記録（UsiMove と、動かした駒・取った駒）
├── boardcoordinates.h        盤面表示の座標（駒台は筋10・11）と指し手の対応
├── boardlocation.h           盤面上の位置（盤・先手駒台・後手駒台・駒箱）の値（BoardLocation）
├── boardconstants.h          盤の座標・サイズの定数
├── boardsquaresize.h         盤のマスの幅の範囲（BoardSquareSize）
├── enginemovevalidator.h / .cpp 合法手判定の入口
├── fmv*.h / .cpp             合法手判定の内部（局面・利き・指し手の生成）
├── legalmovestatus.h         合法手存在状態
├── positionvalidator.h / .cpp 局面として成り立つかの検査（PositionValidator）
├── sfenvalidator.h / .cpp    SFEN の検査（SfenValidator）
├── pvtext.h / .cpp           局面の上で指した読み筋（PvText）
├── jishogicalculator.h / .cpp 持将棋の点数計算・判定
├── josekiplayoptions.h       対局でエンジンの代わりに定跡手を指す条件（対局者ごと）
├── shogiclock.h / .cpp       対局時計
├── timecontrol.h             持ち時間の決まり
├── matchplayers.h            対局者（先手・後手を人間とエンジンのどちらが指すかと名前）
├── handicaps.h               手合割の表（名前・JKF の preset・開始局面）
├── recordtime.h              棋譜の一手の消費時間と累計
├── usiscore.h / .cpp         USI の評価値（score cp / score mate）
├── terminaltype.h / .cpp     終局手の種類と終局語
├── sfenutils.h               SFEN文字列ユーティリティ（startpos・position の形も読む positionFromSfenLike）
└── shoginotation.h           棋譜の表記（筋・段・駒の名前・CSA の駒種）
```

### 5.2 Position と ShogiBoard — 局面の値と表示の盤

局面そのもの（盤・持ち駒・手番・手数）は QObject ではない値の型 `Position` が持つ。SFEN の読み書きと指し手の適用はここだけで行う。
`ShogiBoard` は画面に出す盤で、`Position` を1つ持ち（`position()`）、変更をシグナルで知らせる包みである。
1手の再生（`Position::sfenAfter()`）・棋譜の変換器（`KifLineBuilder`）と書き出し・読み筋（`PvText::play`）・合法手判定（`EngineMoveValidator::load()`）など、
計算のための一時的な局面は `Position` で持ち、`ShogiBoard` は作らない。

**ソース**: `src/core/shogiposition.h`、`src/core/shogiposition.cpp`（SFEN の読み書き・持ち駒・指し手の適用）、
`src/core/shogiboard.h`、`src/core/shogiboard.cpp`（表示の座標での読み出し・局面編集・変更の通知）

#### データ構造

```
Position
├── m_squares    : std::array<Piece, 81>  81マス。index = (rank - 1) * 9 + (file - 1)
│                                         （file・rank は1〜9。index 0 が1一、80 が9九）
├── m_hands      : std::array<int, 16>    持ち駒。[先手8種, 後手8種]（PieceKind の歩〜玉の順）
├── m_sideToMove : Turn                   手番（Turn::Black / Turn::White）
└── m_moveNumber : int                    次に指す手の手数（SFEN の4つ目の欄）

ShogiBoard（QObject）
└── m_position   : Position               表示している局面
```

**盤 `m_squares`** の各マスの駒は列挙型 `Piece`（`src/core/shogitypes.h`）で表す。
先手の駒は `Piece::BlackPawn` など、後手の駒は `Piece::WhitePawn` など、成駒は `Piece::BlackPromotedPawn`（と金）や
`Piece::BlackHorse`（馬）などの別の値で、空きマスは `Piece::None` である。値は「種類＋後手なら 16」で、合法手生成の盤も同じ値を使う（2.2節）。

**持ち駒 `m_hands`** は、局面編集で玉も駒台に置けるため、玉を含む先後16種の枚数を持つ。

**手番 `m_sideToMove`** は `Turn` である。`Position::apply()` が手番を相手に渡し、手数を1つ進める。

#### Position の主要メソッド

| カテゴリ | メソッド | 説明 |
|---------|---------|------|
| **SFEN** | `fromSfen(sfen, error)` | SFEN を読む（static。読めなければ `nullopt`） |
| | `assignSfen(sfen, error)` | 読めたらこの局面を置き換えて true |
| | `toSfen()` / `toSfen(side, moveNumber)` | SFEN を返す（後者は手番と手数だけを替える） |
| | `boardSfen()` / `handsSfen()` | 盤の欄 / 持ち駒の欄 |
| | `positionKey()` | 局面を比べるキー（手数を含めない） |
| | `hirate()` | 平手の開始局面（static） |
| **盤** | `pieceAt(square)` / `setPieceAt(square, piece)` | マスの駒（盤外は `None`）／置き換え（持ち駒は増減しない） |
| | `squares()` | 81マスの配列への const 参照 |
| | `countOnBoard(piece)` | 盤上の駒の数 |
| **持ち駒** | `handCount(piece)` / `setHandCount(piece, n)` | 枚数（駒の色が持ち主。成駒は元の駒として数える） |
| | `addToHand(piece, n)` / `takeFromHand(piece)` | 増やす／1枚減らす（なければ false） |
| | `handsEmpty()` / `pieceBox()` | 持ち駒がないか／盤上・持ち駒にない駒（駒箱） |
| **手番・手数** | `sideToMove()` / `setSideToMove(side)` | 手番 |
| | `moveNumber()` / `setMoveNumber(n)` | 次に指す手の手数 |
| **指し手** | `describe(move)` | 手番側の手として、動かす駒・取る駒を添えた `ShogiMove` |
| | `apply(move, rule)` | 手番側の手を指す（合法手かは確かめない）。取った駒は持ち駒に加え、行き所のない段へ動いた歩・香・桂は成る |
| | `applyAs(move, mover, rule)` | 手番を `mover` にしてから指す |
| | `after(move, rule)` | 指した後の局面（指せなければ `nullopt`） |

`DropRule` は駒打ちの扱いで、`RequireHand`（持ち駒にあり、空いたマスへだけ打てる）と `Lenient`（棋譜の読み込み用。持ち駒が合わなくても、駒のあるマスでも打つ）がある。

#### ShogiBoard の主要メソッド

| カテゴリ | メソッド | 説明 |
|---------|---------|------|
| **局面** | `position()` / `setPosition(position)` | 今の局面／丸ごと置き換える（`boardReset` で知らせる） |
| | `replacePosition(next)` | 局面を `next` にし、変わったマス（`dataChanged`）・駒台（`standChanged`）・手番（`turnChanged`）だけを知らせる。対局の着手（`GameBoard`）と局面編集の操作（`PositionEditRules`）が次の局面を `Position` で作って渡す |
| | `setSfen(sfenStr)` | SFEN文字列から盤面全体を復元する（不正なら盤面を変えず、ErrorBus に通知する） |
| | `trySetSfen(sfenStr, error)` | 同上。不正なら盤面を変えずに false を返す（通知しない） |
| | `toSfen()` | 局面全体（盤・手番・持駒・手数）の SFEN を返す |
| **盤面参照** | `pieceAt(square)` | 盤上のマスの駒を返す（盤外のマスは `Piece::None`） |
| | `pieceAt(BoardLocation)` | 盤・駒台・駒箱の位置の駒を返す（`BoardCoordinates::pieceAt()`） |
| | `isPieceAvailable(BoardLocation)` | 駒台・駒箱のその駒が1枚以上あるか（`BoardCoordinates::isAvailable()`。盤上は常に true） |
| | `pieceStandCount(piece)` | 指定駒の駒台の枚数 |
| | `pieceBox()` | 盤上・両駒台にない駒（駒箱）を数える |
| | `currentPlayer()` / `setCurrentPlayer(turn)` | 手番を返す／手番だけを変える（局面編集の手番変更など） |
| | `moveNumber()` / `setMoveNumber(n)` | 次に指す手の手数 |
`ShogiBoard` は局面の包みと変更の知らせだけを受け持ち、局面を変える規則は持たない。着手は `GameBoard`（`MoveRecord::play()`）が、局面編集の操作（駒の移動・右クリックの成・不成・先後の巡回・盤を空にする）は board の `PositionEditRules`（13章）が、どれも次の局面を `Position` で作り、`replacePosition()`（盤を空にするときは `setPosition()`）で渡す。

#### シグナル

| シグナル | 接続先 | 用途 |
|---------|-------|------|
| `boardReset()` | ShogiView・BoardInteractionController | 盤面全体の再描画を要求する（`setPosition`・`setSfen` など） |
| `dataChanged(c, r)` | ShogiView・BoardInteractionController | 特定マスの再描画を要求する |
| `standChanged(piece)` | ShogiView | 駒台のその駒のセルの再描画を要求する |
| `turnChanged(turn)` | BoardChromeWidget（`setActiveSide`）・BoardInteractionController | 手番が変わった（指した・手番だけを変えた）。盤の手番表示と、操作中の選択の取り消しに使う。手番は盤だけが持つ |

#### setSfen() の処理フロー

```
setSfen("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1")
  └── trySetSfen()                 … 不正なら盤面を変えずに false（setSfen は ErrorBus に通知する）
        │
        ├── Position::fromSfen()   … 盤・手番・持駒・手数の4欄を読む
        │                            （成駒の "+"、各段9マス、行き所のない歩・香・桂を確かめる）
        └── setPosition()          … 局面を置き換え、emit boardReset()（盤面描画の全体更新）
```

### 5.3 ShogiMove — 指し手データ構造

`ShogiMove` は指した1手の記録である。指し手そのもの（移動元・移動先・成り・打つ駒）は `UsiMove` で持ち、指す前の局面で決まる「動かした駒」「取った駒」を添える。棋譜の1行（`RecordEntry`、`src/kifu/model/recordentry.h`）や手順（`RecordLine`）がこれを持つ。

**ソース**: `src/core/shogimove.h`、`src/core/usimove.h`

#### フィールド

| フィールド | 型 | 説明 |
|-----------|-----|------|
| `move` | `UsiMove` | 指し手（成り・駒打ちを含む） |
| `movingPiece` | `Piece` | 動かした駒（指す側の色の、成る前の駒） |
| `capturedPiece` | `Piece` | 取った駒（なければ `Piece::None`） |

`UsiMove` のフィールドは次のとおり（[2.1節](#21-盤面座標系)）。

| フィールド | 型 | 説明 |
|-----------|-----|------|
| `from` | `BoardSquare` | 移動元（筋・段とも1〜9。駒打ちでは無効） |
| `to` | `BoardSquare` | 移動先 |
| `drop` | `Piece` | 駒打ちの駒（先手の生駒で表す。盤上の移動では `None`） |
| `promote` | `bool` | 成る |

#### 主なメソッド

| メソッド | 説明 |
|---------|------|
| `ShogiMove::isValid()` | 指し手が正しく、動かした駒があるか |
| `ShogiMove::isDrop()` / `isPromotion()` | 駒打ちか／成るか（`move` に問い合わせる） |
| `ShogiMove::mover()` | 指した側（動かした駒の色） |
| `UsiMove::parse(text)` / `fromString(text)` | USI 文字列を読む（読めなければ `nullopt`／無効な指し手） |
| `UsiMove::toString()` | USI 文字列にする（`"7g7f"`・`"8h2b+"`・`"P*5e"`） |
| `UsiMove::dropPieceFor(mover)` | 駒打ちの駒を指す側の色にする |

#### USI文字列との変換

| 指し手の種類 | USI表記例 | `move.from` | `move.to` | その他 |
|-------------|----------|------------|----------|------|
| 盤上移動（不成） | `7g7f` | (7, 7) | (7, 6) | |
| 盤上移動（成り） | `8h2b+` | (8, 8) | (2, 2) | `promote = true` |
| 駒打ち | `P*3d` | （無効） | (3, 4) | `drop = BlackPawn` |

筋・段は USI と同じ1始まりなので、`UsiMove::toString()` は段を a〜i にするだけである。盤のクリック座標（駒台は筋10・11）との変換は `BoardCoordinates`（`src/core/boardcoordinates.h`）が受け持つ。

### 5.4 EngineMoveValidator — 合法手判定

`EngineMoveValidator` は、局面の値（`Position`）から内部の局面を作り、指し手が合法かどうかの判定、合法手の一覧、王手の数を求めるクラスである。王手の放置、二歩、打ち歩詰め、行き所のない駒を考慮する。メンバーを持たないので、使う場所でそのつど作る。

**ソース**: `src/core/enginemovevalidator.h`, `src/core/enginemovevalidator.cpp`（入口）、`src/core/fmv*.h/.cpp`（内部。名前空間 `fmv`）

| ファイル | 内容 |
|---------|------|
| `fmvtypes.h` | 先後・駒種・持駒の種類（2.2 節）、指し手 `fmv::Move`、指し手の一覧 `fmv::MoveList`（最大600手） |
| `fmvbitboard81.h/.cpp` | 81マスのビットボード `Bitboard81`（`uint64_t` 2つ） |
| `fmvposition.h/.cpp` | 内部の局面 `EnginePosition`（マスの駒・ビットボード・玉の位置・持駒）と、指す・戻す（`doMove()`／`undoMove()`） |
| `fmvattacks.h/.cpp` | コンパイル時に作る利きの表と、マスに利いている駒の判定 |
| `fmvconverter.h/.cpp` | `Position`・`UsiMove` を内部の型にする変換と、内部の指し手から `UsiMove` への変換 |
| `fmvlegalcore.h/.cpp`, `fmvmovegeneration.cpp` | 合法性の判定（`LegalCore`）と、指し手の生成 |
| `fmvlegalcore_internal.h` | 成れる駒・敵陣・行き所のない駒・二歩の判定（敵陣・行き所のない段は `piecerules.h` の規則を使う） |

#### 主要API

同じ局面で何度も判定するときは、局面を `load()` で `Context` に一度だけ読み込んでから使う。盤の操作で駒の移動先を光らせる `BoardInteractionController::refreshLegalMoveHighlights()` は、1つの `Context` で81マスを判定している。1回だけ判定するときは、局面（`Position`。表示の盤なら `board->position()`）を渡す省略形を使う（中で毎回 `Context` を作る）。

| メソッド | 戻り値 | 説明 |
|---------|--------|------|
| `load(position, turn)`<br/>`load(position)` | `Context` | 局面と手番（省くと局面の手番）を `Context` に読み込む |
| `legalStatus(ctx, move)`<br/>`legalStatus(position, turn, move)` | `LegalMoveStatus` | 指し手（`UsiMove`。成りの指定は見ない）を成る場合と成らない場合のそれぞれで判定する |
| `isLegal(ctx, move)` | `bool` | 指し手（成りの指定を含む）が合法か |
| `legalMoves(ctx)`<br/>`legalMoves(position, turn)` | `QList<UsiMove>` | 合法手の一覧。成り・不成のどちらも指せる手は両方を入れる |
| `pseudoLegalMoves(ctx)`<br/>`pseudoLegalMoves(position, turn)` | `QList<UsiMove>` | 駒の動きだけで決めた指し手の一覧（自玉の安全・二歩・打ち歩詰め・行き所のない駒は見ない）。反則手を書いた棋譜を読み書きするときの候補にする |
| `legalMoveCount(ctx)` | `int` | 合法手の数 |
| `checkCount(ctx)` | `int` | 手番の側の玉にかかっている王手の数（0=王手なし、2=両王手） |
| `isInCheck(position, turn)` | `bool` | 手番の側の玉に王手がかかっているか |

指し手は `UsiMove`（筋・段は1始まり、駒打ちは `drop` に先手の生駒）で渡す。動かす駒・取る駒は `Context` の局面から決まる。

#### LegalMoveStatus

`legalStatus()` の戻り値は `LegalMoveStatus` 構造体で、「成り」と「不成」それぞれの合法性を表す。

```cpp
// src/core/legalmovestatus.h
struct LegalMoveStatus {
    bool nonPromotingMoveExists;  // 不成での合法手が存在するか
    bool promotingMoveExists;     // 成りでの合法手が存在するか
};
```

盤のクリックを手にする盤の操作の `BoardInteractionController::moveFromClick()` は、両方が `true` なら対局者に成るかどうかを選ばせ（コンストラクタで渡された成りの選び方の関数）、成りだけが `true` なら成り、どちらも `false` なら着手を受け付けない。成り・不成まで決まった手（エンジン・定跡の手。`applyMove()`・`isLegal()`）は、指し手の成り・不成の側が `true` かを確かめる。

#### 判定の手順

```
legalStatus(ctx, move)
  │
  ├── [1] Converter::toEngineMove()
  │     UsiMove を内部の指し手（fmv::Move）にする。座標が盤外、移動元が手番の駒でない、
  │     持っていない駒を打つ、といった手はここで不合法。
  │     成れる駒で、移動元か移動先が敵陣なら「成る手もある」と記録する
  │
  ├── [2] 局面を写す（ctx.pos は書き換えない）
  │
  └── [3] LegalCore::checkMoveVariants()（成る手もあるとき）／ checkMove()
        手を1つだけ確かめる（checkMoveVariants は、成らないと行き所のない駒になる手なら
        成る手を、それ以外なら成らない手を代表にする）
        ├── isPseudoLegal()   駒の動き・移動先の自駒・二歩・行き所のない駒・成れるか
        ├── doMove()          写した局面で指す
        ├── leavesOwnKingInCheck()  自玉に相手の駒が利いていれば不合法（王手の放置・ピン）
        ├── isPawnDropMate()  歩を打って王手し、相手に合法手がなければ打ち歩詰め
        └── undoMove()        局面を戻す
```

成る場合と成らない場合で、駒のあるマスも自玉の位置も変わらないので、自玉の安全の確認は1回で両方に使える。代表の手が合法なら、成れる位置かどうかで `promotingMoveExists` を決める。

合法手の一覧（`legalMoves()`）は、王手されていれば玉の移動・王手した駒を取る手・合駒だけを、されていなければ全ての駒の移動と駒打ちを候補にして、候補ごとに上の [3] と同じく指して戻して確かめる。

#### 利きの計算

利きの表（各マスからの歩・桂・銀・金・玉の利き、馬・龍の1マスの利き、飛・角・香の筋、2マスの間のマス）は `constexpr` 関数でコンパイル時に作る。飛・角・香・馬・龍の利きは、筋の上にある駒と「2マスの間のマス」の表から、間に駒がないかで判定する。と金・成香・成桂・成銀は金と同じ利きを使う。

| 判定 | 関数 | 内容 |
|-----|------|------|
| マスに利いている駒 | `attackersTo()` | 指定の側の駒のうち、そのマスに利いている駒のビットボード（王手の数に使う） |
| マスに利きがあるか | `isSquareAttacked()` | 利いている駒を1枚見つけたところで終える（自玉の安全の確認に使う） |
| 駒が動けるか | `pieceAttacksSquare()` | 駒種・移動元・移動先と、間の駒から、その駒が移動先へ動けるか |

#### 主な合法性チェック

| チェック項目 | 実装箇所 | 説明 |
|-------------|---------|------|
| **王手の放置・ピン** | `LegalCore::leavesOwnKingInCheck()` | 指したあとの局面で自玉に相手の駒が利いていれば不合法 |
| **二歩** | `detail::hasPawnOnFile()` | 同じ筋に自分の歩（成っていない歩）があれば歩を打てない |
| **打ち歩詰め** | `LegalCore::isPawnDropMate()` | 歩を打って玉の正面から王手し、相手に合法手がなければ不合法 |
| **行き所のない駒** | `detail::isDeadSquare()`（中は `PieceRules::isDeadSquare()`） | 歩・香は1段目、桂は1〜2段目（後手は逆）へ成らずに動けず、打てない |

### 5.5 ShogiClock — 対局時計

`ShogiClock` は対局中の時間管理を行う。持ち時間制・秒読み制・フィッシャー制の3モードに対応し、着手ごとの考慮時間の記録と「待った」による巻き戻しも提供する。時間の決まり（`TimeControl`）と残り時間の両方を時計が持ち、エンジンへの `go` の時間も時計の値から求める（[時間設定の仕様](game-time-control-spec.md) の「時間の決まりの持ち方」）。

**ソース**: `src/core/timecontrol.h`, `src/core/shogiclock.h`, `src/core/shogiclock.cpp`

#### 時間の決まり（TimeControl）

```cpp
struct TimeControlSide {          // 片方の対局者の決まり（ms）
    qint64 mainMs = 0;            // 持ち時間
    qint64 byoyomiMs = 0;         // 秒読み
    qint64 incrementMs = 0;       // 1手ごとの加算
    qint64 delayMs = 0;           // CSA の Delay（通信対局だけ）
};
struct TimeControl {
    TimeControlSide black, white;
    bool isUnlimited() const;     // 双方とも全項目0
    bool usesByoyomi() const;
    TimeControl normalized() const;  // 秒読みと加算の排他（秒読み優先）
};
```

対局ダイアログの値も、CSA の対局条件（`Game_Summary`）も、この値にしてから `ShogiClock::setTimeControl()` に渡す。

#### 3つの時間制モード

| モード | 設定条件 | 動作 |
|--------|---------|------|
| **持ち時間制** | `mainMs > 0`, `byoyomiMs = 0`, `incrementMs = 0` | 持ち時間を消費し、0になった時点で時間切れ負け |
| **秒読み制** | `byoyomiMs > 0` | 持ち時間消費後、毎手 byoyomi 秒の秒読みに移行。秒読み内に着手すればリセット |
| **フィッシャー制** | `incrementMs > 0` | 開始時と着手確定時に加算される。持ち時間が0以下で時間切れ |

秒読みとフィッシャーは排他的であり、`normalized()` が両方の指定を秒読みだけにする。

#### 主なAPI（player は `Turn::Black`／`Turn::White`）

| API | 用途 |
|-----|------|
| `setTimeControl(tc)` | 対局の時間を設定する。初手の加算を与え、持ち時間0の秒読みは秒読みに入った状態で始める。「待った」用の履歴を開始状態から積み直す |
| `setRemainingTimes(blackMs, whiteMs)` | 決まりと履歴を保ったまま、残り時間だけを合わせる（CSA通信対局の着手ごとの同期） |
| `commitMove(player)` | 着手を確定する。消費時間を総消費へ加え、秒読みの再設定または加算を行い、次の手番の開始状態を履歴に積む |
| `remainingMs(player)` / `byoyomiMs(player)` / `incrementMs(player)` | 残り時間と決まりの問い合わせ |
| `timeString(player)` / `recordTime(player)` | 時計の表記／棋譜に書く1手の消費時間と累計（`RecordTime`） |
| `pauseAndSnapshot()` / `restoreSnapshot()` | 中断・再開用に状態（決まり・残り時間・履歴）を保存・復元する |
| `notifyTimeUpdated()` | 今の値で `timeUpdated` を出す（司令塔が着手の確定で通知を止めてまとめて値を変えた後に、表示を合わせる） |

#### 時間管理の仕組み

```
startClock()
  │
  ├── QTimer (50ms間隔) → updateClock() を定期呼び出し
  │
  └── QElapsedTimer でモノトニック時刻を計測
        │
        updateClock()
          ├── delta = 現在時刻 - m_lastTickMs
          ├── 手番側の remainingMs -= delta、considerationMs += delta
          ├── 残り時間 ≤ 0 なら
          │     ├── 秒読みあり → 秒読みへ移行（byoyomiApplied = true）
          │     └── 秒読みなし → emit playerTimeOut(手番の側) → 時間切れ処理
          └── emit timeUpdated()              (表示更新通知)
```

`QTimer`（50ms刻み）と `QElapsedTimer`（モノトニッククロック）を組み合わせることで、システム時刻変更の影響を受けない精密な時間計測を実現している。先後の状態は `SideState`（残り時間・考慮時間・総消費時間・秒読み突入・表示用の秒）の2要素の配列で持ち、先後で同じ処理を書き分けない。

#### 着手確定時の処理

```
commitMove(player)
  │
  ├── 考慮時間を確定: totalConsiderationMs += considerationMs
  │
  ├── 秒読みモード → remainingMs = byoyomiMs   (秒読みリセット)
  ├── フィッシャーモード → remainingMs += incrementMs  (加算。使い切った後は加算しない)
  │
  └── pushHistory()  ← 次の手番の開始状態を「待った」用に積む
```

考慮時間は、次にその対局者の手番が始まるとき（`setCurrentPlayer()`）に0へ戻す。

#### undo（待った）

`ShogiClock` は手番の開始状態を `QList<HistoryEntry>` に積んでおり、`undo()` で末尾の2つ（自分と相手の1手ずつ）を取り除いて、新しい末尾の状態に戻す。各要素は先後の `SideState`（残り時間・直近手の考慮時間・総消費時間・秒読み突入・表示用の秒）を持つ。履歴は中断・再開の保存（`Snapshot`）にも含める。

#### シグナル

| シグナル | 接続先 | 用途 |
|---------|-------|------|
| `timeUpdated()` | `TimeDisplayPresenter::showClock()`（司令塔は中継しない。通信対局の表示用の時計も同じ） | 残り時間の表示更新 |
| `playerTimeOut(Turn)` | `MatchCoordinator::handlePlayerTimeOut()` | 時間切れ通知（引数は時間が切れた側） |

### 5.6 MatchPlayers — 対局者

`MatchPlayers` は、対局の先手・後手を人間とエンジンのどちらが指すかと、その名前を持つ値型である（`Q_DECLARE_METATYPE` 済みで、シグナルの引数にできる）。アプリが「いま何をしているか」は別の `AppActivityState`（`src/common/appactivitystate.h`）が持つ（[3.4節](#34-動作状態と対局者appactivitystate--matchplayers)）。

**ソース**: `src/core/matchplayers.h`（ヘッダオンリー）

```cpp
struct MatchPlayers {
    struct Seat {
        bool engine = false;   ///< エンジンが指す
        QString humanName;     ///< 人間の名前
        QString engineName;    ///< エンジンの名前
        QString name() const;  ///< 指す側の名前（エンジンならエンジンの名前）
    };
    std::array<Seat, 2> seats;   ///< [0] が先手（下手）、[1] が後手（上手）

    Seat& seat(Turn side);       // 1人分の値は手番で引く
    bool isEngine(Turn side) const;
    bool isHuman(Turn side) const;
    bool hasEngine() const;        // どちらかがエンジン
    bool hasHuman() const;         // どちらかが人間
    bool engineVsEngine() const;
    bool humanVsHuman() const;
    QString name(Turn side) const; // 指す側の名前（エンジンならエンジンの名前）
    void swapSides();              // 先手と後手を入れ替える（連続対局）
};
```

対局開始ダイアログで選んだ人間の名前とエンジンの名前を両方持ち、手番ごとに指す側の名前を `name()` で返す。駒落ちでは先手が下手、後手が上手である。平手か駒落ちかは持たず、開始局面から判定する（`GameInfo::isHandicap()`）。

対局の条件として `MatchStartOptions::players` で司令塔に渡し、司令塔は `MatchCoordinator::players()`・`isHumanSide(Turn)` で返す。手番の側がエンジンかどうかで、エンジンに思考させるか、盤の操作を受け付けるか（`OperationPolicy`）を決める。

### 5.7 SfenUtils / ShogiNotation / KifMoveText — ユーティリティ

#### SfenUtils

**ソース**: `src/core/sfenutils.h`（ヘッダオンリー）

SFEN 文字列の小さな関数群。平手のSFEN（`hirateSfen()`）、SFEN の手番（`sideToMove()`）、局面を比べるキー（`normalizeSfenKey()`。読めれば `Position::positionKey()` で、持ち駒は標準の並びになる）がある。定跡・千日手の判定・盤の矢印は、局面を比べるキーを自分で作らずにこの関数を直接呼ぶ。
SFEN の手番を文字列で読むのは `sideToMove()` だけで（読み筋盤の直前の手・定跡の登録の評価値の向きと手番の絞り込み）、ほかの部品は手番の欄を自分で切り出さない。局面として読めるかも確かめたいとき（盤の矢印の駒打ちの駒の色）は `SfenUtils::positionFromSfenLike()` で読んで `sideToMove()` を使う。
"startpos"・"position sfen ..." のような局面の文字列を SFEN にするのは `UsiPosition::sfenOf()`（8.2節。position コマンドと同じ語の分け方 `UsiPosition::split()` を使う）。

#### ShogiNotation

**ソース**: `src/core/shoginotation.h`（ヘッダオンリー）

棋譜の表記の対応表をまとめた名前空間である。対局の棋譜・読み筋・局面図・棋譜の読み書き・通信対局で同じ表を使う。

| 関数 | 説明 |
|------|------|
| `fileZenkaku(file)` | 筋番号（1〜9）→ 全角数字（"１"〜"９"） |
| `rankKanji(rank)` | 段番号（1〜9）→ 漢数字（"一"〜"九"） |
| `fileFromZenkaku(ch)` | 全角数字 → 1-9（それ以外は0） |
| `rankFromKanji(ch)` | 漢数字 → 1-9（それ以外は0） |
| `movePieceName(piece)` | 指し手の表記に使う駒の名前（成香・成桂・成銀は2文字） |
| `boardPieceName(piece)` | 局面図（BOD）の1文字の駒の名前（杏・圭・全） |
| `pieceFromName(name)` | 駒の名前（別表記も読む）→ 先手の駒 |
| `csaPieceCode(piece)` / `pieceFromCsaCode(code, side)` | CSA の駒種との相互変換 |

#### KifMoveText

**ソース**: `src/kifu/model/kifmovetext.h`（ヘッダオンリー）

`KifMoveText::format(mover, moving, move, previousTo)` が「▲７六歩(77)」「△同　銀(31)」「▲５五角打」の形の指し手を作る。`previousTo` が移動先と同じなら「同　」と書く。対局の棋譜・棋譜の読み込み・通信対局・定跡・詰将棋の読み筋で同じ書式を使う。

USI 形式への指し手変換は `UsiMove::toString()`（`src/core/usimove.h`）が行う。`ShogiMove` は `move` メンバーに `UsiMove` を持つ（5.3 を参照）。

### 5.8 core層の他層との関係

core層は他の全層から参照されるが、core層自身は他層を参照しない。

```
             ┌──────────┐
             │  UI 層   │
             │ views/   │
             │ widgets/ │
             └────┬─────┘
                  │ uses
    ┌─────────┐   │   ┌───────────┐
    │ game 層 │───┼───│ engine 層 │
    └────┬────┘   │   └─────┬─────┘
         │        │         │
         ▼        ▼         ▼
    ┌─────────────────────────────┐
    │         core 層             │
    │  Position  ShogiBoard       │
    │  UsiPosition  ShogiMove     │
    │  EngineMoveValidator        │
    │  ShogiClock  MatchPlayers   │
    │  ShogiNotation  PvText      │
    └─────────────────────────────┘
         ↑ 依存なし（QtCore のみ）
```

| 参照元 | 使用するcore部品 | 用途 |
|--------|-----------------|------|
| **game層** | ShogiBoard, Position, ShogiMove, EngineMoveValidator, ShogiClock, MatchPlayers | 対局進行・合法手判定・時間管理・対局者 |
| **engine層** | UsiMove, UsiPosition, Position, ShogiClock | USI の指し手・探索させる局面・読み筋の漢字化・対局時計からの go の時間 |
| **kifu層** | Position, UsiPosition, ShogiMove, KifMoveText | 棋譜の読み込み（`KifLineBuilder`）・書き出しで局面を進める（`RecordLine::usiPosition()` がエンジンに送る局面を作る） |
| **analysis層・tsume層** | Position, UsiPosition, UsiMove, EngineMoveValidator | 局面の解析・詰将棋の判定と生成 |
| **UI層** | ShogiBoard, ShogiClock | 盤面描画データの取得・時間表示 |
| **board層** | ShogiBoard, EngineMoveValidator | 盤面編集・インタラクション |

<!-- chapter-5-end -->

---

<!-- chapter-6-start -->
## 第6章 game層：対局管理

game層（`src/game/`）は対局のライフサイクル全体を管理する層である。開始の計画の組み立てから、指し手の実行、手番ごとの進め方、終局判定、連続対局まで、対局に関わるフローをこの層のクラス群が担う。棋譜と表示の作り直し・時計表示・メニューの状態などの UI の後始末は、app 層の `LocalGameUiController`（ローカル対局の開始・終局の手順）と `MatchRecordSession`（対局の棋譜の受け手。6.9節）が行う。

### 6.1 game層の全体像

```
app 層・ui 層
  LocalGameUiController（ローカル対局の開始ダイアログ・開始の手順・待った・再開・終局の知らせ・連続対局の次局）
    ├── SessionResetCoordinator（対局の開始前に棋譜と表示を整える）
    └── 司令塔の知らせの受け手（終局・中断・連続対局の次局）
  MatchRecordSession（棋譜の受け手 MatchRecordSink。投了・中断・すぐ指させる・入玉宣言を今の窓口へ送る）
  BoardMoveController（盤で指した手の行き先）── OperationPolicy（盤を人間が操作できる手番か）
         │ 操作（開始・投了・中断・待った…）        ▲ シグナル・棋譜の行
         ▼                                           │
game 層
  GameStartOptionsBuilder（ダイアログの値 → 開始の計画 GameStartPlan）
  GameChannels（ローカル・CSA・P2P の窓口 GameChannel の組。active() が今の窓口）
  MatchCoordinator（司令塔。対局の手順 RecordLine・終局・待った・中断と再開）
    ├── LiveMatchDriver（盤・時計・棋譜・動作状態を進める共通の手順。CSA・P2P の司令塔も持つ）
    │     ├── GameBoard（盤・合法手・棋譜の1行。成/不成の選択は盤の操作 BoardInteractionController::moveFromClick()）
    │     └── ShogiClock（対局時計）
    ├── GameModeStrategy（HumanVsHuman / HumanVsEngine / EngineVsEngine）
    │     └── MatchEngineSeat（対局で指すエンジン1台）── EngineSlots（エンジンの枠 E1・E2。検討と共有）── Usi × 最大2
    └── MatchSessionState（開始の設定・対局者・終局状態）
  ConsecutiveGameSeries（連続対局）
```

| クラス | ソース | 責務 |
|--------|--------|------|
| **MatchCoordinator** | `matchcoordinator.h/.cpp` | 対局の司令塔。一手の確定（時計・棋譜・千日手・最大手数）、終局の判定と記録、待った、中断と再開を受け持つ。対局の手順（`RecordLine`）・盤・時計・動作状態のリースは値メンバの `LiveMatchDriver` が持つ |
| **LiveMatchDriver** | `livematchdriver.h/.cpp` | ローカル・CSA・P2P の3つの司令塔が値メンバとして持つ、対局の共通の手順。開始（`beginMatch(StartParams)`: 盤・時計の決まり・棋譜の開始・動作状態のリース）、送った手の時計の停止と駒音（`notifyMoveSent`）、確定した手の盤・手順・棋譜・時計への反映（`commitLocalMove`・`commitMirrorMove`）、待った（`undoPlies`）、何度呼んでも1回だけの終局（`finishMatch`）。時計は自分で測る（`ClockMode::Authoritative`。ローカル対局）か、サーバー・相手の時間に合わせる（`Mirror`。CSA・P2P）。通信のやり取りと Strategy は持たない |
| **GameModeStrategy** | `gamemodestrategy.h`、`humanvshumanstrategy`・`humanvsenginestrategy`・`enginevsenginestrategy` の `.h/.cpp` | 対局モード別に、手番ごとに誰が指すかを決める。司令塔への依頼は `MatchStrategyHost` を通す |
| **MatchSessionState** | `matchcoordinator.h` | 開始の設定（`MatchStartOptions`）・対局者（`MatchPlayers`）・終局状態を持つ（エンジンの先読みの局面は `UsiMatchHandler` だけが持つ） |
| **EngineSlots** | `engine/engineslots.h/.cpp` | エンジンの枠 E1・E2 の生成・破棄（対局・検討・棋譜解析・CSA 通信対局で共有）。使う側には `acquire()` で move-only の `EngineLease` を渡し、枠をほかの持ち主に取られた前の持ち主には `engineRevoked` で知らせる |
| **MatchEngineSeat** | `matchengineseat.h/.cpp` | 対局で指すエンジン1台。枠からエンジンを借り、持ち時間の出どころを渡して起動し、初期化・指し手・投了・入玉宣言勝ち・エラーを自分のシグナルで知らせる。終局は `finish(GameOverResult)` で、ローカル対局・通信対局・P2P対局で同じ手順（通信対局・P2P対局は、共通の `NetworkEnginePlayer` が持つ） |
| **GameChannels・GameChannel** | `gamechannels.h/.cpp`・`gamechannel.h/.cpp` | 対局相手の窓口（ローカルの `LocalGameChannel`、CSA の `CsaGameChannel`、P2P の `P2pGameChannel`）と、その組。`active()` が進行中の対局の窓口で、盤の手・投了・中断・入玉宣言はここへ送る。`setRecordSinkAll()` で3つの司令塔に棋譜の受け手を渡す |
| **GameBoard** | `gameboard.h/.cpp` | 対局の盤を持ち、指し手の合法性の検証と適用を行い、指した手を棋譜の1行（`MoveRecord::play()`）にする（「同」の基準は呼び出し側が手順から渡す） |
| **GameStartOptionsBuilder** | `gamestartoptionsbuilder.h/.cpp` | 対局開始ダイアログの値と表示中の手順から、開始の計画（`GameStartPlan`）を作る。状態を持たない |
| **ConsecutiveGameSeries** | `consecutivegameseries.h/.cpp` | エンジン同士の連続対局の局数と、次局の計画 |
| **MatchRecordSession** | `app/matchrecordsession.h/.cpp` | 対局の棋譜の受け手（`MatchRecordSink`）と、投了・中断・すぐ指させる・入玉宣言を今の窓口へ送る操作。UI の部品を扱うので `app/` に置く |
| **LocalGameUiController** | `app/localgameuicontroller.h/.cpp` | ローカル対局の開始ダイアログ・開始の手順・待った・再開・終局の知らせ・連続対局の次局 |
| **SessionResetCoordinator** | `app/sessionresetcoordinator.h/.cpp` | 対局の開始前・新規・局面編集・棋譜の読み込み前に、棋譜と表示を作り直す（UI の部品を扱うので `app/` に置く） |
| **OperationPolicy** | `ui/policy/operationpolicy.h/.cpp` | 盤を人間が操作できる手番か・対局が進行中かの判定（`BoardMoveController` と定跡ウィンドウが使う。規則は `AppCapabilities`。ui は app を include できないので `ui/policy/` に置く） |
| **PromoteDialog::ask()** | `dialogs/promotedialog.h/.cpp` | 成り/不成の選択ダイアログを出して答えを返す（主画面と詰将棋を解く画面の盤の操作 `BoardInteractionController` に、作るときに成りの選び方として渡す。ダイアログなので `dialogs/` に置く） |

手番は独立したクラスでは持たず、盤（`ShogiBoard`）だけが持つ（6.7節）。

ほかに、終局の型（`matchcoordinator.h` の `MatchCause`・`MatchGameEndInfo`）、開始の設定（`startoptions.h` の `MatchStartOptions`・`GameStartPreparation`・時間の決まり `MatchTimeSettings`）、棋譜の受け手のインターフェース（`matchrecordsink.h` の `MatchRecordSink`・`MatchRecordStart`）、中断した対局の状態（`matchcoordinator.h` の `InterruptedGameState`）、対局開始ダイアログの値の入れ物（`startgamedialogdata.h`）、千日手の検出（`sennichitedetector`）、入玉宣言の判定（`nyugyokujudgement`）、持ち時間の検証（`timecontrolvalidator`）がある。持ち時間を時計に入れるのは司令塔の `start()` が呼ぶ `LiveMatchDriver::beginMatch()` である。

### 6.2 MatchCoordinator — 司令塔

`MatchCoordinator` はローカル対局（人間・エンジン）の司令塔であり、game層の中核を成す。合成ルートが起動時（`AppCoreServices` のコンストラクタ）に一度だけ作り、作り直さない（[14.4節](#144-起動の手順)）。通信対局（CSA）はこのクラスを使わない（12.3節の `CsaGameCoordinator`）。

**ソース**: `src/game/matchcoordinator.h`, `src/game/matchcoordinator.cpp`

#### 司令塔の責務

| 責務 | 内容 |
|------|------|
| **対局開始** | `start()` で対局の手順・対局者・Strategy を用意し（盤・時計・動作状態は `LiveMatchDriver::beginMatch()`。時計はまだ動かさない）、`beginPlay()` で時計を動かして初手がエンジンなら思考を始める |
| **手番管理** | 手番は盤（`ShogiBoard::currentPlayer()`。司令塔は `sideToMove()` で読む）だけを正とし、司令塔はコピーを持たない |
| **指し手進行** | 人間の着手（`playHumanMove(UsiMove)`。盤の手は `LocalGameChannel::playMove()` から届く）は、エンジンの手と同じく司令塔が合法手を確かめて盤に指し、Strategy に渡す。一手の確定（時計・棋譜・千日手・最大手数）は Strategy から `MatchStrategyHost` 経由で呼ばれる `completeHumanMove()`・`applyEngineMove()` が行う |
| **エンジン** | エンジンの枠は `EngineSlots`（Deps の `engines`）が持つ。思考の依頼は `requestEngineMove(side)` で、手番の Strategy の `MatchEngineSeat` を通してエンジンに頼む |
| **終局判定** | 投了・時間切れ・中断・入玉宣言・千日手・連続王手の千日手・最大手数・反則の各終局を処理し、終局の行を棋譜に書く |
| **棋譜記録** | 確定した行（指し手・終局）を `LiveMatchDriver` が `MatchRecordSink` に書く。受け手は `MatchRecordSession` |
| **待った** | `undoTwoPlies()` で自分と相手の手を1つずつ取り消す（人間の手番のときだけ） |
| **中断と再開** | 中断した対局の手順と時計を `InterruptedGameState` に残し、棋譜に書いた中断の行を `attachInterruptedRecord(nodeId)` で結びつける（`canResumeInterruptedGame()`、変われば `resumeAvailabilityChanged`）。`resumeInterruptedGame()` で再開する |

検討・詰み探索は司令塔ではなく `AnalysisSession`（`src/analysis/analysissession.h`、第9章）が受け持つ。エンジンの枠（`EngineSlots`）は検討と共有する。

#### 内部型定義

終局原因 `MatchCause`・終局情報 `MatchGameEndInfo` は `src/game/matchending.h`、終局状態は `src/game/matchcoordinator.h` にあり、`MatchCoordinator::Cause` などはその別名である。対局者（先手・後手）は、盤や対局の進行と同じ `Turn`（`Turn::Black`／`Turn::White`）で表す。

```cpp
// 終局原因（ローカル対局と通信対局で共通。通信対局はサーバーの結果をこの原因に直す）
enum class MatchCause : int {
    Resignation    = 0,  // 投了
    Timeout        = 1,  // 時間切れ
    BreakOff       = 2,  // 中断（通信対局はサーバーの中断・切断と、知らない終局の知らせ）
    Jishogi        = 3,  // 持将棋（入玉宣言の点数による引き分け）
    NyugyokuWin    = 4,  // 入玉宣言勝ち
    IllegalMove    = 5,  // 反則負け（入玉宣言失敗など）
    Sennichite     = 6,  // 千日手（引き分け）
    OuteSennichite = 7,  // 連続王手の千日手（反則負け）
    MaxMoves       = 8,  // 最大手数到達（棋譜には持将棋と書く）
};
```

原因から棋譜の終局の行とエンジンへの gameover を決める対応は `MatchEnding`（同じヘッダー）だけにある。ローカル対局の `MatchCoordinator::endGame()` と通信対局の `CsaGameCoordinator`（`CsaGameProgress::endInfo()` でサーバーの結果を原因に直す）が同じ関数を使う。

| 関数 | 決めること |
|------|-----------|
| `terminalOf(cause)` | 終局語。最大手数は持将棋（どの形式にも書け、ほかのアプリでも読める）、連続王手の千日手は王手をかけていた側の反則負け |
| `endingOf(info, sideToMove)` | 終局の行の終局語と側（`RecordEntry::forSideToMove` で手番側の行にそろえる） |
| `isDraw(cause)`・`engineResult(info, side)` | 勝ち負けのない終局（中断・持将棋・最大手数・千日手）はエンジンに `gameover draw`、それ以外は負けた側に lose・勝った側に win |

エンジンの投了・入玉宣言は `MatchEngineSeat` の `resigned(Turn)`・`declaredWin(Turn)` で、エンジンの手番として届く（司令塔が Strategy の `engineSeat(side)` ごとにつなぐ）。人間対エンジンでは、エンジンが後手でもエンジンは1つ目の枠（E1）に入る。エンジン同士では先手が E1、後手が E2 である。枠は思考情報・通信ログの表示先の区別で、投了などの判定は枠ではなくエンジンの手番で行う。

**StartOptions**（`MatchStartOptions`、`src/game/startoptions.h`）— 対局開始のための設定:

| フィールド | 説明 |
|-----------|------|
| `players` | 対局者（`MatchPlayers`。先手・後手を人間とエンジンのどちらが指すかと、その名前。[5.6節](#56-matchplayers--対局者)） |
| `recordLine` | 開始する手順と手数（現在の局面から始めるとき、その局面までの手順）。対局は `currentPly` の局面から始める（開始局面は手順だけが持つ） |
| `time` | 時間の決まり（`MatchTimeSettings`: 持ち時間の決まり `rules` と時間切れを負けとするか `loseOnTimeout`）。司令塔の `start()` が開始の局面の手番で時計に入れる |
| `engines` | 先手（下手）・後手（上手）のエンジンの設定 `EngineSeat{path, joseki}`（実行パスと定跡を使う条件。`engine(Turn)` で引く。人間の側は使わない） |
| `josekiBook` | 対局で使う定跡（対局を始めたときに開いていた定跡の写し。`usesJoseki()` のときだけ写す） |
| `maxMoves` | 最大手数（0＝無制限） |
| `autoSave` | 終局した棋譜の自動保存（`MatchAutoSave`: `enabled`・`dir`・`extension`。形式の既定は `kifu`（UTF-8 の KIF）で、ローカル対局は既定のまま、通信対局はダイアログで「名前を付けて保存」と同じ表（`KifuFormats::saveTargets()`。見出しは `KifuFileFilter::saveLabel()`）から選ぶ。保存は `MatchRecordSession::finishRecord()` が行う） |

対局のモード（人間対人間・人間対エンジン・エンジン同士）は列挙型では持たず、`players` の `isEngine(Turn)` で決まる。連続対局で手番を入れ替えるときは `swapSides()` が対局者・エンジンの設定・持ち時間の決まり（`TimeControl::swapSides()`）を入れ替える。

**GameEndInfo** — 終局情報:

```cpp
struct GameEndInfo {
    MatchCause cause = MatchCause::Resignation;   // 終局原因
    Turn  loser = Turn::Black;          // 敗者
};
```

**終局の情報** — `MatchCoordinator::gameEnd()` が `std::optional<GameEndInfo>` を返す（終局していなければ nullopt。`isGameOver()` はその有無）。

対局の条件（対局者・エンジン・開始局面・最大手数・自動保存・定跡）と終局の情報は `MatchSessionState`（`src/game/matchcoordinator.h`）が持ち、司令塔は `options()`・`players()`・`gameEnd()` で読ませる。開始の手順（`MatchStartOptions::recordLine`）は対局の手順 `record()` になるので、`MatchSessionState::begin()` は持たない（再開した後に古い手順が残らない）。終局は `finish()`（終局済みなら何もしない。終局の行の二重追記もこれで防ぐ）、次の対局の前は `clearEnd()`（司令塔の `clearGameEnd()`）を通す。

#### シグナルと MatchRecordSink — 上位層への知らせ

司令塔は UI の部品を知らない。評価値・終局の知らせはシグナルで出し（時計の表示は `TimeDisplayPresenter` が `ShogiClock::timeUpdated` を直接受ける）、棋譜の行は `MatchRecordSink`（`src/game/matchrecordsink.h`）に書く。盤・棋譜欄・手番の表示は、棋譜の行が書かれて表示中の手が変わると各部品が自分で合わせるので、司令塔は盤を描き直す知らせを出さない。コールバック（`std::function`）の注入は使わない。

```cpp
// src/game/matchrecordsink.h
class MatchRecordSink {
public:
    virtual void beginRecord(const MatchRecordStart& start) = 0;  // 新しい対局の棋譜を始める（CSA・P2P の司令塔が呼ぶ）
    virtual bool canAppendRecord() const = 0;            // 行を追記できるか（できなければ司令塔はその手を指さない）
    virtual void appendRecord(const RecordEntry& entry) = 0;
    virtual bool canUndoRecords(int count) const = 0;    // 末尾の count 行を取り消せるか
    virtual void undoRecords(int count) = 0;
    virtual void finishRecord(bool autoSave) = 0;        // 終局で棋譜を確定する
};
```

受け手は `MatchRecordSession` で、`MatchModule`（`src/app/modules/matchmodule.cpp`）が作った直後に `GameChannels::setRecordSinkAll()` で3つの司令塔に渡す（司令塔は値メンバの `LiveMatchDriver` に持たせる）。`MatchRecordSession` は行をライブ対局のセッション（`LiveGameSession`、分岐ツリー）に追記する。ローカル対局の棋譜は `LocalGameUiController::startGame()` が `MatchRecordSession::beginRecordFrom()` で始め、CSA・P2P の対局は司令塔が `LiveMatchDriver::beginMatch()` の中で `beginRecord()` を呼ぶ（中で同じ `beginRecordFrom()` を通る）。

Strategy から司令塔への依頼は `MatchStrategyHost`（`src/game/gamemodestrategy.h`）を通す。司令塔はこのインターフェースを private に実装し、`strategyHost()` で Strategy に渡す。

| `MatchStrategyHost` のメソッド | 内容 |
|-------------------------------|------|
| `engines()` | エンジンの枠（`EngineSlots`） |
| `isGameOver()` / `sideToMove()` / `currentPly()` | 終局したか・盤の手番・対局の手順の手数 |
| `requestEngineMove(side)` | 手番のエンジンに、いまの局面で思考させる |
| `setWaitingForEngines(waiting)` | エンジンの初期化を待つ間は時計を止める（待ち終えたら、対局中なら動かす） |
| `applyEngineMove(move)` | エンジンの手を盤に指して一手を確定する（反則手ならそのエンジンの負け。指せない手もここで反則手として扱う） |
| `completeHumanMove(played)` | 盤で指した人間の手で一手を確定する |

#### Deps — 依存オブジェクト

```cpp
struct Deps {
    GameBoard* gameBoard = nullptr;             // 対局の盤（必須、非所有）
    ShogiClock* clock = nullptr;                // 対局の時計（必須、非所有）
    AppActivityState* activity = nullptr;       // アプリの動作状態（必須、非所有）
    const KifuDocument* document = nullptr;     // 開いている棋譜（入玉宣言の知らせで下手・上手と呼ぶか。非所有）
    EngineSlots* engines = nullptr;  // エンジンの枠 E1・E2（必須、非所有。検討と共有する）
};
```

すべてのポインタは非所有（non-owning）であり、寿命は合成ルート（`MainWindowComposer`）側で管理される。`gameBoard`・`clock`・`activity` は値メンバの `LiveMatchDriver` に渡す。`activity` は合成ルートの `AppActivityState` を指し、`start()` と `resumeInterruptedGame()` で `LiveMatchDriver` が司令塔を持ち主として `begin(DuringGame)` のリースを受け取り、終局（`endGame()` が呼ぶ `LiveMatchDriver::completeFinish()`）で手放して `Idle` に戻す（[3.4節](#34-動作状態と対局者appactivitystate--matchplayers)）。

#### start() / beginPlay() — 対局の準備と開始

`start()` は `StartOptions` を受け取り、対局の手順・対局者・時計の決まり・Strategy を用意する。Strategy は `players` から選ぶ。

```
start(opt)
  │
  ├── 1. 中断した対局を捨てる。opt.recordLine を currentPly までにする（その最後の局面から始める）
  ├── 2. 終局状態をクリアし、MatchSessionState::begin(opt)
  ├── 3. LiveMatchDriver::beginMatch(StartParams)   … 対局の手順を設定し、gameBoard->newGame(手順の最後の局面) で
  │        盤を開始局面に、時間の決まり（TimeControl::normalized()）・時間切れの扱いを時計に入れて
  │        時計の手番を盤の手番にし（まだ動かさない）、AppActivityState を DuringGame にする
  │
  └── 4. createStrategy(opt)
        ├── 両方エンジン    → EngineVsEngineStrategy（先手 E1・engine(Black).path、後手 E2・engine(White).path）
        ├── 片方がエンジン  → HumanVsEngineStrategy(エンジンの手番 side, engine(side).path)
        └── 両方人間        → HumanVsHumanStrategy
        → strategy->start()

beginPlay()
  ├── エンジンの初期化待ちでなければ clock->startClock()
  └── strategy->startInitialMoveIfNeeded()   … 初手がエンジンの手番なら思考を始める
```

各 Strategy の `start()` の処理内容:

| Strategy | 処理内容 |
|---------|---------|
| `HumanVsHumanStrategy` | 何も準備しない。人間の手を `completeHumanMove()` で確定するだけ（人間の考慮時間は人間対エンジンと同じく対局時計が測る） |
| `HumanVsEngineStrategy` | 前のエンジンを破棄→持っている `MatchEngineSeat` に E1 の枠・エンジンの手番・パス・名前・持ち時間の出どころ（`MatchEngineSeat::Params`）を渡して起動する（`MatchEngineSeat::start()`。枠のリースは席が持つ。初期化は非同期で、起動の失敗は戻った後に `MatchEngineSeat::errorOccurred` で届く）。初手がエンジンで初期化中なら、`setWaitingForEngines(true)` で時計を止めて待つ |
| `EngineVsEngineStrategy` | E1（先手）・E2（後手）の `MatchEngineSeat`（`m_black`・`m_white`。枠のリースは席が持つ）でエンジンを起動→両方の初期化が済んでいれば、手番の側のエンジンに思考を依頼（初期化中なら時計を止めて待つ） |

#### 主要シグナル

接続先は、ローカル対局の画面の処理（`LocalGameUiController`）を `MatchModule::wireInternal()`（`src/app/modules/matchmodule.cpp`）が、評価値グラフ・エンジンの表示・メニューの状態を `MainWindowComposer::wireCrossModule()` が直接つなぐ。評価値と自分のエンジンの知らせは、3つの窓口をまとめた `GameChannels` のシグナルで受ける。

| シグナル | 接続先 | 用途 |
|---------|-------|------|
| `engineMovePlayed(Turn, int, UsiScore)` | EvaluationGraphPresenter::plotEngineScore | エンジンの手の後、その手番のエンジンの評価値をグラフに足す |
| `movesUndone(int)` | EvaluationGraphPresenter::trimToPly | 待ったの後に評価値グラフを戻した手数までにする |
| `gameEnded(GameEndInfo)` | LocalGameUiController::onGameEnded | 終局（終局の行を書いた棋譜を `MatchRecordSink::finishRecord()` で確定し、動作状態を待機にした後）。中断なら連続対局をやめる |
| `gameOverMessage(title, message)` | LocalGameUiController::showGameOverMessage | エンジンの異常による中断と、エンジンの入玉宣言の判定の説明のダイアログ（エンジン同士の連続対局で次の局が残っていれば閉じるのを待たず、前の局の知らせは閉じる）。終局の結果は `gameEndProcessed` で帯に出す |
| `gameEndProcessed(GameEndInfo)` | LocalGameUiController::onGameEndProcessed | 終局の後処理（知らせ）の完了。エンジン同士の連続対局の次局はここから |
| `gameInterrupted()` | LocalGameUiController::onGameInterrupted | 中断の行のノードを `attachInterruptedRecord()` で中断した対局に結びつける |
| `resumeAvailabilityChanged()` | UiStatePolicyManager::refreshResumeAvailability | 「対局再開」の有効・無効を問い合わせ直す（`canResumeInterruptedGame()`） |

盤・手番・指した手のハイライト・棋譜欄は、司令塔のシグナルではなく、盤の手番変化（`ShogiBoard::turnChanged`）と表示中の手の変化（`KifuNavigationState`）を受けた各部品が合わせる（6.7節）。検討の終了（`considerationModeEnded`）は司令塔ではなく `AnalysisSession` のシグナルである。

### 6.3 対局開始シーケンス

対局開始は `LocalGameUiController::startGameFromDialog()`（ダイアログ）→ `GameStartOptionsBuilder::plan()`（計画）→ `LocalGameUiController::startGame()`（適用）の順に進行する。計画を作る間は棋譜も対局の状態も書き換えない。詳しい手順は [対局開始フロー](game-start-flow.md) を参照。

```mermaid
sequenceDiagram
    participant GS as LocalGameUiController
    participant RS as MatchRecordSession
    participant GSB as GameStartOptionsBuilder
    participant SRC as SessionResetCoordinator
    participant DOC as KifuDocument
    participant MC as MatchCoordinator
    participant GC as GameBoard
    participant Clock as ShogiClock
    participant USI as Usi (Engine)

    GS->>GS: startGameFromDialog()<br/>（StartGameDialog、表示中の手順を GameStartRequest に）
    GS->>GSB: plan(request, &error)
    GSB-->>GS: GameStartPlan（開始局面の玉を検証済み）
    GS->>GS: startGame(plan, beginSeries=true)
    GS->>RS: beginRecordFrom(plan.preparation, 対局者・持ち時間・自動保存)
    RS->>SRC: prepareGameStart(preparation)
    Note over SRC: 分岐ツリーを開始局面に整え、<br/>ログ・思考情報・評価値グラフを消し、<br/>LiveGameSession::startFromNode(node)
    RS->>DOC: beginMatch(players, time, continuesRecord)
    Note over DOC: 対局者・持ち時間・開始日時を記録し、<br/>対局情報を作り直す（headerReset）
    Note over GS: 盤の対局者名は PlayerInfoPresenter が<br/>文書と動作状態の知らせで出す
    GS->>GS: 盤の反転, ConsecutiveGameSeries::beginSeries(plan)
    GS->>MC: start(plan.options)

    MC->>MC: clearGameEnd(), MatchSessionState::begin()
    Note over MC: LiveMatchDriver::beginMatch(StartParams)
    MC->>GC: newGame(手順の最後の局面)
    MC->>Clock: setTimeControl・setLoseOnTimeout・setCurrentPlayer<br/>（時間の決まり・時間切れの扱い・盤の手番）

    alt 両方人間
        MC->>MC: HumanVsHumanStrategy::start()
    else 人間対エンジン
        MC->>USI: HumanVsEngineStrategy::start()<br/>acquire(this, 1, エンジンの手番) → startEngine()
    else エンジン同士
        MC->>USI: EngineVsEngineStrategy::start()<br/>E1・E2 を起動
    end

    GS->>GS: 時計表示, discardInterruptedGame()
    GS->>MC: beginPlay()
    MC->>Clock: startClock()
    Note over MC: 初手がエンジン手番なら思考を依頼
```

対局の開始は、対局ダイアログからの開始（`startGameFromDialog()` → `startGame(plan, true)`）・連続対局の次局（`startNextGame(plan)` → `startGame(plan, false)`）のどちらも `LocalGameUiController::startGame()` を通る。中断した対局の再開だけは `LocalGameUiController::resumeInterruptedGame()` から `MatchCoordinator::resumeInterruptedGame()` → `beginPlay()` へ進む（6.9節）。`startGame()` は「棋譜を整えて記録を始める（`MatchRecordSession::beginRecordFrom()`） → `MatchCoordinator::start()`（通信ログを消す知らせ `engineStarting` を出し、時計の決まりもここで入れる） → `beginPlay()`」の順に1つの関数で行う。

### 6.4 GameStartOptionsBuilder — 対局開始の計画

`GameStartOptionsBuilder` は対局開始ダイアログの値と表示中の手順から、対局の開始の計画を作る。状態を持たず、棋譜・時計・エンジンには触れない。

**ソース**: `src/game/gamestartoptionsbuilder.h`, `src/game/gamestartoptionsbuilder.cpp`

#### 責務

- ダイアログの値（`StartGameDialogData`）と表示中の手順から開始の手順を決める（現在の局面からならその手数までの手順、手合割ならそのプリセットの局面だけの手順）
- 開始局面（両方の玉が盤上に1枚ずつあり、`PositionValidator` の検査を通るか）を検証する（`validatePosition()`）
- 対局者・時間の決まり・開始前の棋譜の整え方・盤の反転・連続対局の設定を、値としてまとめる

#### 主要な型定義

**GameStartRequest** — 対局を始める操作の入力:

| フィールド | 説明 |
|-----------|------|
| `dialogData` | 対局開始ダイアログから取り出した値（`StartGameDialogData`、`src/game/startgamedialogdata.h`） |
| `recordLine` | 表示中の手順（`KifuNavigationState::currentRecordLine()`）。現在の局面から始めるときは `currentPly` までを使う |
| `startNodeId` | 分岐ツリー上の表示中のノード |
| `bottomSide` | 盤の手前に表示している側（「人を手前に表示する」の判定用） |

**StartGameDialogData** — 対局開始ダイアログで選んだ対局の条件（`src/game/startgamedialogdata.h`）:

| フィールド | 説明 |
|-----------|------|
| `players` | 対局者2人（`std::array<PlayerChoice, 2>`。[0] が先手／下手、[1] が後手／上手） |
| `isLoseOnTimeout` | 時間切れを負けにするか |
| `startingHandicap` | 開始局面の手合割（`Handicaps::kAll` の1つ）。`nullptr` なら表示中の局面から始める（`startsFromCurrentPosition()`） |
| `maxMoves`・`autoSaveKifu`・`kifuSaveDir`・`isShowHumanInFront`・`consecutiveGames`・`isSwitchTurnEachGame` | 最大手数・自動保存・人を手前に表示・連続対局 |

`PlayerChoice` は対局者1人の選択で、`kind`（`Human`・`Engine`）、人間の名前 `humanName`、エンジン `engine`（`EngineEntry`）、時間 `time`（`TimeControlSide`）を持つ。人間とエンジンの印を別々に持たないので、両方に印がある組み合わせは表せない。どちらかがエンジンかは `hasEngine()` で見る。

**GameStartPlan** — 対局の開始の計画:

```cpp
struct GameStartPlan {
    MatchStartOptions options;          // 対局者・開始局面・手順・時間の決まり
    GameStartPreparation preparation;   // 開始前に棋譜をどう整えるか
    bool flipBoard = false;             // 「人を手前に表示する」で盤を反転する
    int consecutiveGames = 1;           // 連続対局の局数
    bool switchTurnEachGame = false;    // 1局ごとに手番を入れ替える
};
```

**MatchTimeSettings** — 時間の決まり（`src/game/startoptions.h`。`MatchStartOptions::time`）:

```cpp
struct MatchTimeSettings {
    TimeControl rules;          // 先後の決まり（src/core/timecontrol.h、5.5 を参照）
    bool loseOnTimeout = true;  // 時間切れを負けにするか
};
```

**GameStartPreparation**（`src/game/startoptions.h`）は開始前の棋譜の整え方で、`mode`（`NewGame`・`CurrentPosition`）、ルートの局面（`rootSfen`）、現在の局面から始めるときの開始ノード（`startNodeId`）を持つ。表示中の文字列から開始の方法を推測しない。

#### API

| メソッド | 説明 |
|---------|------|
| `plan(request, &error)` | 開始の計画を作る。不正な開始局面や開始できない条件では `std::nullopt` を返し、`error` に利用者に見せる理由を入れる |
| `validatePosition(sfen, &whyNot)` | 通常の対局に使える局面か（先手・後手の玉が盤上に1枚ずつで、駒の数・駒台の玉・手番でない側への王手の検査（`PositionValidator`）を通る） |
| `buildStartOptions(dlg)` | ダイアログの設定から `MatchStartOptions` を作る（対局者は `playersFromDialog()`、時間の決まりは `buildTimeSettings()`。手順は `plan()` が入れる） |
| `buildTimeSettings(data)` | ダイアログの設定から `MatchTimeSettings` を作る。秒読みとフィッシャー加算が両方あれば秒読みを使う |
| `needsHumanAtBottomFlip(dlg, bottomSide)` | 「人を手前に表示する」で盤を反転するか（人間対エンジンで、人間の側が手前でないとき） |

「現在の局面から開始」かどうかは、`StartGameDialogData::startsFromCurrentPosition()`（`startingHandicap` が `nullptr`）で決まる。手合割なら、その局面は `startingHandicap->sfen`（`Handicaps::kAll` の1つ）である。現在の局面なら `preparation.mode` は `CurrentPosition` で、表示中の手順と選択ノードを渡す。手順が空なら、表示中の局面（なければ棋譜の開始局面）を開始局面にする。プリセットなら `NewGame` で、`startNodeId` は -1 になる。

計画を適用する `LocalGameUiController::startGame()` は6.3節の順に動く。時間の決まりは `MatchCoordinator::start()` が呼ぶ `LiveMatchDriver::beginMatch()` が時計に適用する。このとき `TimeControl::normalized()` が、秒読みとフィッシャー加算が同時に指定されていたら秒読みを優先して加算を0にする。

### 6.5 SessionResetCoordinator — 棋譜と表示の作り直し

`SessionResetCoordinator`（app 層）は、対局の開始前・新規・局面編集・棋譜の読み込み前に、棋譜（棋譜の文書 `KifuDocument`）とエンジン・解析の表示を作り直す処理を1か所にまとめる。棋譜の作り直しは文書の置き換え（`KifuDocument::startNew()`）で、対局情報・対局の記録・上書き保存先も一緒に消える。棋譜欄・分岐・盤・コメントは、ツリーと表示中の手が変わると各部品が自分で合わせるので、ここでは触らない。ここで消すのは、ツリーから作られない表示（評価値グラフと、通信ログ・思考情報・検討・解析結果などのエンジンの表示）だけである。エンジンの表示の消去は持ち主の `EngineDisplayPresenter::clearAll()` に任せる。`Deps` は `document`・`liveSession`・`kifuLoader`・`evalGraph`・`engineDisplay`・`pendingEditors`（対局の開始前に未確定の対局情報を確定する `PendingDocumentEditors`）の6つ。

**ソース**: `src/ui/controllers/sessionresetcoordinator.h`, `src/ui/controllers/sessionresetcoordinator.cpp`

#### 呼び出し方

| メソッド | 呼び出し元 | 内容 |
|---------|-----------|------|
| `prepareGameStart(preparation)` | `LocalGameUiController::startGame()`・`MatchRecordSession::beginRecord()` | 対局を始める局面に棋譜を整え、ライブ対局を始める。始めたノードを返す |
| `resetToNewRecord(sfen)` | 「新規」（`MainWindowActions::startNewRecord()`）、局面編集 | 読み込み途中の棋譜を捨て、ライブ対局を破棄して、局面 `sfen` だけの新しい棋譜にする（`KifuDocument::startNew()`） |

評価値グラフとエンジンの表示（思考情報・検討・解析結果。`EngineDisplayPresenter::clearAll()`）は、文書の置き換え（`KifuDocument::replaced`。新規・読み込み・局面の反映・新しい棋譜での対局の開始）を受けて自分で消える。通信ログ（USI・CSA）は消さず、対局を始めるとき（`GameChannels::engineStarting` → `EngineDisplayPresenter::clearEngineLogs()`）に消す。結んでいるエンジンの名前も残す（`EngineStatusModel::clearStatus()`）。`SessionResetCoordinator` が表示に触るのは、文書を置き換えずに現在局面から対局を続けるとき（評価値グラフを開始の手数で切り詰める）だけ。連続対局の次局（`LocalGameUiController::startNextGame()`）と通信対局・P2P対局の開始（司令塔が呼ぶ `MatchRecordSession::beginRecord()`）も `prepareGameStart()` を通る。

#### prepareGameStart() の処理フロー

```
prepareGameStart(preparation)
  │
  ├── 開始ノードを決める
  │     ├── CurrentPosition → 分岐ツリーの startNodeId のノード
  │     │                     （startNodeId があるのにノードが無ければ、別の分岐や同じSFENを探し直さず nullptr を返して何もしない）
  │     ├── 終局の行（投了など）を選んでいたら直前の手を開始ノードにする。
  │     │   末尾の「中断」の行は、子が無ければ取り除く
  │     └── NewGame → KifuDocument::startNew(rootSfen) で新しい棋譜にし、ルートを開始ノードにする
  │                   （前の棋譜の対局情報・対局の記録・上書き保存先は残さない）
  │    （始まっていたライブ対局のセッションは先に破棄する）
  │
  ├── EngineDisplayPresenter::clearAll()
  │     情報欄（結んでいるエンジンの名前は残す）・思考の表・検討・棋譜解析の表の初期化、思考ドック・検討タブの
  │     エンジン名のクリア、検討タブの実行の状態を Idle に（通信ログは対局を始めるときに clearEngineLogs で消す）
  │
  ├── 評価値グラフ
  │     ├── 現在の局面から → 開始ノードの手数までにする（trimToPly）
  │     └── 新規対局      → 全消去
  │
  └── LiveGameSession::startFromNode(node)
        ライブ対局のセッションを開始する。表示中の手が開始ノードになる
```

対局の手順（`RecordLine`）はここでは作らない。`LocalGameUiController::startGameFromDialog()` が表示中の手順（`KifuNavigationState::currentRecordLine()`）を `GameStartRequest::recordLine` に入れ、`GameStartOptionsBuilder::plan()` がその手数までを `MatchStartOptions::recordLine` にする（[対局開始フロー](game-start-flow.md)）。

### 6.6 GameBoard — 対局の盤

`GameBoard` は対局で使う盤（`ShogiBoard`）を持ち、`EngineMoveValidator` で指し手を確かめて盤に指す。指した手は棋譜の1行（`RecordEntry`）として返し、対局の手順への追加は呼び出し側（司令塔・通信対局・変化の記録）が行う。盤のクリックを手にする処理と成り・不成の尋ね方は、盤の操作（board の `BoardInteractionController::moveFromClick()`。13章）が持ち、主画面と詰将棋を解く画面で共通にする。盤と手番だけを使う部品（`BoardSyncController`・`AutomationContext`・`TsumePlayDialog`）は `GameBoard` ではなく `ShogiBoard` を受け取る（局面編集の `PositionEditSession` は、編集する表示の盤 `ShogiView::board()` を使う）。

**ソース**: `src/game/gameboard.h`, `src/game/gameboard.cpp`

#### 指し手実行フロー

人間の着手（盤のクリック）は盤の操作の `moveFromClick()` で `UsiMove` にしてから `applyMove()`、成り・不成まで決まった手（エンジンの手・定跡ウィンドウの手）は `applyMove()`、通信対局でサーバーが知らせた手では `applyRecordedMove()` が呼ばれる。どれも最後に `commitMove()` で指す。

「同」表記の基準（局面に至った手の移動先。開始局面は無効なマス）は、このクラスでは持たず、手順を持つ呼び出し側が指すたびに `previousTo` で渡す。
対局は `MatchCoordinator` の非公開の `lastMoveDestination()`（`LiveMatchDriver::lastMoveDestination()` が手順の `destinationOf(currentPly())` を返す。`playHumanMove()` と `applyEngineMove()` が渡す）、
対局は手順の直前の手の移動先 `LiveMatchDriver::lastMoveDestination()`、分岐の編集（`BranchTreeEditController`）は親ノードの手の移動先を渡す。

```
BoardInteractionController::moveFromClick(from, to)（盤を変えない。13章）
  ├── 1. クリックした2マス（表示の座標。駒台は筋 10・11）を UsiMove にする
  │     盤外・相手の駒台・玉・空きマスからの手は受け付けない（駒台の並びは BoardCoordinates）
  ├── 2. EngineMoveValidator::legalStatus() で成り・不成それぞれを判定
  └── 3. 成るかどうかを決める
        ├── 両方とも合法 → 作るときに渡した成りの選び方（成りダイアログ）で決める
        ├── 成りだけ合法（行き所のない駒）→ 成る
        └── どちらも不合法 → nullopt

GameBoard::applyMove(move, previousTo)
  ├── isLegal() で、指し手の成り・不成の側が合法かを確かめる（反則手は盤を変えずに nullopt）
  └── commitMove()

GameBoard::commitMove(move, previousTo)
  ├── MoveRecord::play(盤の局面の写し, move, previousTo)   棋譜の1行（棋譜の読み込みの KifLineBuilder と同じ関数）
  │     ├── Position::describe() で動かす駒・取る駒、Position::apply() で指す（手番を相手に渡し、手数を1つ進める）
  │     └── KifMoveText::format(手番, 動かした駒, move, previousTo)   棋譜の文字列（previousTo と同じマスなら「同」）
  └── ShogiBoard::replacePosition(指した後の局面)   変わったマス・駒台・手番だけを知らせる（turnChanged が出る）
```

駒を置いた知らせ（`piecePlaced`。駒音）は `commitMove()` では出さない。対局の司令塔が、1手につき1回だけ `notifyPiecePlaced(mover, ply)` で出す。盤に指した手（ローカル対局の `MatchCoordinator::completeMove()`、通信対局の `CsaGameCoordinator`・P2P対局の `P2pGameCoordinator` が受けた相手の手とエンジンの手）は、盤・手順・棋譜・時計を更新し終えてから出す。通信対局・P2P対局で人間が盤で指した手は、相手・サーバーへ送ったとき（`CsaGameCoordinator::sendHumanMove()`・`P2pGameCoordinator::playMove()`）に出し、確認を受けて盤に指したときはもう出さない（盤の表示も送った時点で指した後になる。`BoardInteractionController::showSentMove()`）。

#### 主要なシグナル

| シグナル | 接続先 | 用途 |
|---------|-------|------|
| `piecePlaced(Turn, int)` | PieceSoundPlayer::playMoveSound | 駒を置いた知らせ。ローカル対局・通信対局・P2P対局のどれもこの知らせを使う |

駒のドラッグ表示は、盤の操作が行き先の `submit()` から戻った後に `ShogiView::endDrag()` で終える（成り・不成を尋ねている間は保つ）。手番の変更の知らせは `GameBoard` ではなく、盤の `ShogiBoard::turnChanged` が出す（6.7節）。

### 6.7 手番管理 — 手番は ShogiBoard だけが持つ

手番は `ShogiBoard`（`src/core/shogiboard.h`）だけが持つ（`ShogiBoard::currentPlayer()`）。`GameBoard`・`MatchCoordinator`・`AppActivityState` は手番のコピーを持たず、司令塔は `sideToMove()` で盤の手番を読む。手番の表現を変換したり、手番を各部品へ配ったりする専用のクラスは無い。

| 操作 | 内容 |
|------|------|
| 局面を入れ替える | `GameBoard::newGame(sfen)`・`ShogiBoard::setSfen()` で、SFEN の手番が盤の手番になる |
| 一手を指す | `GameBoard::commitMove()` が `Position::apply()` で相手の手番にした局面を `ShogiBoard::replacePosition()` で渡す（手数も1つ進む） |
| 手番を直接変える | `ShogiBoard::setCurrentPlayer()`（局面編集の手番変更・検討する局面の手番） |

手番が変わると盤が `ShogiBoard::turnChanged(Turn)` を出し、これを受けた部品がそれぞれ自分の表示や状態を合わせる。

```
ShogiBoard::turnChanged(Turn)
  ├──▶ BoardChromeWidget::setActiveSide(Turn)             … 盤の手番表示（ShogiView が接続）
  └──▶ BoardInteractionController::cancelPendingClick()   … 1回目のクリックを取り消す
```

時計の手番は、司令塔の `completeMove()` が呼ぶ `LiveMatchDriver::commitLocalMove()` が一手を確定するたびに `ShogiClock::setCurrentPlayer(sideToMove())` で盤に合わせる。対局の開始時は `MatchCoordinator::start()` が呼ぶ `LiveMatchDriver::beginMatch()` が開始局面の手番を時計に設定する。

#### 人間/エンジンの手番切替

人間とエンジンの手番切替は、`MatchCoordinator` が対局者（`MatchPlayers`）から作る Strategy（`HumanVsHumanStrategy`・`HumanVsEngineStrategy`・`EngineVsEngineStrategy`）が制御する。一手の確定は司令塔の `completeMove()` にまとまっている。

```
                         対局中の指し手進行
                              │
                   ┌──────────┴──────────┐
                   │                     │
              人間の着手              エンジンの着手
                   │                     │
  BoardMoveController::playMove         Usi::matchMoveReady → MatchEngineSeat::moveReady
     → BIC::moveFromClick()              → Strategy::onEngineMoveReady()
     → playUsiMove() → GameChannel::playMove()  → MatchStrategyHost::applyEngineMove()
     → MatchCoordinator::playHumanMove()    → GameBoard::applyMove()
     → GameBoard::applyMove()
     → Strategy::onHumanMove()
     → MatchStrategyHost::completeHumanMove()
                   └──────────┬──────────┘
                              │
              MatchCoordinator::completeMove() → LiveMatchDriver::commitLocalMove()
                ├── 時計の確定（commitMove・考慮時間のクリア・手番を盤に合わせる）
                ├── 棋譜の行（MatchRecordSink::appendRecord）→ 表示中の手が最新の手になり、
                │     盤・ハイライト・棋譜欄を各部品が合わせる
                ├── ShogiClock::notifyTimeUpdated()（時計の表示）/ engineMovePlayed（エンジンの手のとき）
                ├── GC::notifyPiecePlaced() → piecePlaced
                └── 千日手・最大手数の判定
                              │
             次の手番は誰か？（Strategy が判定）
                              │
                   ┌──────────┴──────────┐
                   │                     │
              人間の手番            エンジンの手番
                   │                     │
          盤面クリック待ち      requestEngineMove(side)
          （HvH は考慮時間を計測） → MatchEngineSeat → Usi::requestMatchMove()（position + go）
                                 bestmove（Usi::matchMoveReady）待ち
```

EvE ではエンジンの手を確定した後、`QTimer::singleShot(0, ...)` で次の手番の思考を依頼する。

### 6.8 PromoteDialog::ask() — 成り/不成の選択

成り/不成の問い合わせは `PromoteDialog::ask(parent)` 1つで行う。主画面の盤と詰将棋を解く画面（`TsumePlayDialog`）で共通である。

**ソース**: `src/dialogs/promotedialog.h`, `src/dialogs/promotedialog.cpp`

```cpp
class PromoteDialog : public QDialog {
public:
    /// 成るかを尋ねる（成る: true、成らない・閉じた: false）。主画面の盤と詰将棋を解く画面で共通
    static bool ask(QWidget* parent);
};
```

`PromoteDialog`（「成る」「成らない」のボタン）を出し、`QDialog::Accepted`（成る）なら `true`、それ以外（成らない・閉じた）なら `false` を返す。

盤の操作の `BoardInteractionController::moveFromClick()` が、成り・不成の両方とも合法な手で成りの選び方の関数（コンストラクタで渡す）を呼ぶ（6.6 節）。主画面は合成ルートが `std::bind(&PromoteDialog::ask, 主画面)` を、詰将棋を解く画面は自分を親にした `PromoteDialog::ask()` を渡す。以下の場合はダイアログを表示しない:

- **行き所のない駒**: 成りだけが合法な手（歩・香が1段目、桂が1〜2段目へ動く手。後手は逆）は成る
- **成り・不成の決まった手**: 定跡ウィンドウの手は成り・不成まで決まった `UsiMove` なので、`BoardMoveController::playUsiMove()` が `moveFromClick()` を通さずに指す

### 6.9 MatchRecordSession・LocalGameUiController — 対局の流れの UI 側

対局の流れの UI 側は、`src/ui/controllers/` の3つのクラスに分かれる（2026-12-06 までは1つの `GameSession` だった）。

- `MatchRecordSession` は、ローカル・CSA・P2P のどの対局でも使う部分を受け持つ。対局の棋譜の受け手（`MatchRecordSink`）で、3つの司令塔の棋譜を開始から終局・自動保存まで同じ1本の流れ（開始は `beginRecord()`・`beginRecordFrom()`、中断した対局の続きは `resumeRecord()`、行は `appendRecord()`、終局は `finishRecord()`）で扱う。
- `MatchCommandController` は、利用者の投了・中断・すぐ指させる・入玉宣言と「新規」の後始末を、今の窓口（`GameChannels::active()` の `GameChannel`）へ送り、対局の種類で分岐しない。
- `LocalGameUiController` は、ローカル対局だけの部分を受け持つ。対局開始のダイアログ・開始の手順・待った・中断した対局の再開・終局の知らせ・連続対局の次局で、司令塔（`MatchCoordinator`）の終局・中断の知らせを受けて後処理をする。

どの司令塔も、棋譜を作ってから動作状態を対局中にし、終局では棋譜を確定してから待機に戻す。盤・棋譜欄・分岐ツリー・手番の表示は、棋譜（分岐ツリー）と表示中の手が変わると各部品が自分で合わせるので、どのクラスも表示を直接更新しない。

**ソース**: `src/ui/controllers/matchrecordsession.h/.cpp`、`src/ui/controllers/localgameuicontroller.h/.cpp`

#### 責務

| クラス | 責務 | 内容 |
|------|------|------|
| `MatchCommandController` | **利用者の操作（全対局）** | `resign()`・`breakOff()`・`makeEngineMoveNow()`・`declareNyugyoku()`。`GameChannels::active()`（動作状態が `DuringCsaGame`・`DuringCsaConnection` なら `CsaGameChannel`、`DuringGame` なら `LocalGameChannel`、`DuringP2pGame` なら `P2pGameChannel`、それ以外は nullptr）に頼む。入玉宣言は確認のダイアログの後に `GameChannel::declareNyugyoku()` へ渡す（10.3節） |
| `MatchRecordSession` | **棋譜の受け手** | `MatchRecordSink` の `beginRecord()`・`canAppendRecord()`・`appendRecord()`・`canUndoRecords()`・`undoRecords()`・`finishRecord()`。行は `LiveGameSession` に追記し、指し手の行なら `gameMoveRecorded(sfen, usiMove)` を出す（「盤の手を登録」の定跡の登録が受ける）。合成ルートが `GameChannels::setRecordSinkAll()` で3つの司令塔に渡す |
| `MatchRecordSession` | **棋譜の開始** | `beginRecordFrom(preparation, start)`（`SessionResetCoordinator::prepareGameStart()` で棋譜を開始局面に整えてライブ対局を始め（新しい棋譜なら前の表示は文書の置き換えで消える）、未確定の画面の入力を確定し（`PendingDocumentEditors::commitAll()`）、棋譜の文書に対局者を記録し、持ち時間・開始日時を書いた対局情報を作る `KifuDocument::beginMatch()`、続ける対局なら分岐の最初の手のメモ、自動保存の指定を覚える）。通信対局・P2P対局の司令塔が対局の開始で呼ぶ `beginRecord(MatchRecordStart)` は、新しい棋譜の `preparation` を作って同じ関数を呼ぶ。中断した対局の再開は `resumeRecord(terminalNodeId)`（中断の行を消して続きから書く。`LiveGameSession::resumeFromTerminal()`）、始めた記録をやめるのは `abandonRecord()`。再開局面の既存手順は `LiveMatchDriver::beginMatch()` が、着手・終局の行は司令塔が `appendRecord()` で書く |
| `MatchRecordSession` | **終局** | 司令塔が終局の行の後で呼ぶ `finishRecord(autoSave)`（ライブ対局のセッションの確定（中断も。再開は中断の行を除いて記録し直す）、終局時刻の記録 `KifuDocument::recordMatchEnd()`、`autoSave` で `MatchAutoSave::isActive()` なら `KifuFileController::autoSaveKifu(dir, extension)`） |
| `MatchCommandController` | **後始末** | 「新規」の `abandonChannels()`（`GameChannels::abandonAll()` で通信対局・ローカル対局・P2P対局を止める） |
| `LocalGameUiController` | **対局の開始** | `startGameFromDialog()`（ダイアログ → `GameStartOptionsBuilder::plan()`。定跡を使う対局なら開いている定跡の写しを入れる）と `startGame(plan, beginSeries)`（`MatchRecordSession::beginRecordFrom()` で棋譜を整えて記録を始める → `MatchCoordinator::start()`（時計の決まりもここで入る）→ 時計の表示 → `beginPlay()`）。連続対局の次局は `startNextGame(plan)` |
| `LocalGameUiController` | **待った・終局後処理** | `undoTwoMoves()`、`onGameEnded()`（中断なら連続対局をやめる）・`showGameOverMessage()`・`onGameEndProcessed()`（強さの提案・結果の帯・連続対局の次局の予約）・`rematch()`・`playSuggestedStrength()` |
| `LocalGameUiController` | **中断と再開・後始末** | `onGameInterrupted()`・`discardInterruptedGame()`・`resumeInterruptedGame()`。「新規」の `abandonLocalGame()`（連続対局と中断した対局を捨てる） |

「新規」（`MainWindowActions::startNewRecord()`）は、検討を止め、`MatchCommandController::abandonChannels()`・`LocalGameUiController::abandonLocalGame()` を呼び、対局・棋譜解析のエンジンを `EngineSlots::destroyEngines(false)` で止めてから、平手の新しい棋譜にする（`SessionResetCoordinator::resetToNewRecord()`）。

#### シグナル接続

`MatchModule::wireInternal()` が司令塔のシグナルを `LocalGameUiController` へつなぐ。棋譜の確定はシグナルではなく、司令塔（の `LiveMatchDriver::completeFinish()`）が受け手の `MatchRecordSession` を呼ぶ。

```
MatchCoordinator::endGame()（終局の行を書いた後）
    └──▶ MatchRecordSink::finishRecord(autoSave = 中断でない) = MatchRecordSession::finishRecord()
            ├── ライブ対局のセッションを確定（LiveGameSession::commit。中断も確定する）
            ├── 終局時刻を記録して対局情報に反映（KifuDocument::recordMatchEnd）
            └── 自動保存（MatchAutoSave::isActive() なら KifuFileController::autoSaveKifu。中断は保存しない）

MatchCoordinator::gameEnded（棋譜を確定し、待機に戻した後）
    └──▶ LocalGameUiController::onGameEnded()
            └── 中断なら連続対局を打ち切る（ConsecutiveGameSeries::reset）

MatchCoordinator::gameEndProcessed（終局の知らせのあと）
    └──▶ LocalGameUiController::onGameEndProcessed()
            └── 中断以外で、エンジン同士の対局に次局があれば ConsecutiveGameSeries::startNextGame()

MatchCoordinator::gameInterrupted
    └──▶ LocalGameUiController::onGameInterrupted()
            └── 中断の行のノードを MatchCoordinator::attachInterruptedRecord() で中断した対局に結びつける
                  （resumeAvailabilityChanged → UiStatePolicyManager::refreshResumeAvailability で「対局再開」が有効になる）
```

終局の行（「投了」など）は司令塔が `MatchRecordSink::appendRecord()` で書くので、受け手で終局の行を組み立て直さない。動作状態を待機に戻すのは司令塔の `endGame()`（`LiveMatchDriver::completeFinish()`）で、メニュー・ボタンの切替は `UiStatePolicyManager` が動作状態の変化を受けて行う。

#### 依存（Deps）

どちらもコールバックを持たず、`Deps` 構造体で部品のポインタを受け取る（`MatchModule` のコンストラクタが作るときに渡す）。

| クラス | フィールド | 用途 |
|------|-----------|------|
| `MatchCommandController` | `channels` / `document` / `parentWidget` | 対局相手の窓口の組（`GameChannels`。投了・中断・すぐ指させる・入玉宣言・「新規」の後始末の送り先）・駒落ちの呼び方の判定・投了と入玉宣言のダイアログの親 |
| `MatchRecordSession` | `reset` / `liveSession` / `document` | 棋譜と表示の作り直し（`beginRecord()`）・対局の手順の書き先（分岐ツリー）・棋譜の文書（対局者・持ち時間・開始と終了の日時・対局情報） |
| | `kifuFileController` / `pendingEditors` | 終局の自動保存・未確定の画面の入力（`PendingDocumentEditors`） |
| `LocalGameUiController` | `match` / `recordSession` / `consecutive` / `reset` | 対局の司令塔・棋譜の受け手・連続対局・棋譜と表示の作り直し |
| | `navState` / `liveSession` / `document` | 表示中の手（現在局面からの開始・再開）・対局の手順の書き先・棋譜の文書 |
| | `timePresenter` / `kifuFileController` / `shogiView` / `appearance` / `josekiBook` | 時計の表示・未保存の棋譜の確認・手前に表示している側・「人を手前に表示する」の盤の反転・対局で使う定跡（開いている定跡） |

3つの窓口（`LocalGameChannel`（司令塔）・`CsaGameChannel`（通信対局の司令塔）・`P2pGameChannel`（P2P対局の司令塔））は、`AppCoreServices` が `GameChannels` に入れて作り、`MatchCommandController` と `OperationPolicy` に渡す。

#### 中断と再開

中断は司令塔の `handleBreakOff()` が `captureInterruptedGame()` で手順・時計を `InterruptedGameState` に保存してから終局として記録し、`gameInterrupted` を出す。`LocalGameUiController::onGameInterrupted()` は中断の行のノードを `MatchCoordinator::attachInterruptedRecord(nodeId)` で `InterruptedGameState::terminalNodeId` に覚えさせる。中断した対局の状態はこの1か所にあり、「対局再開」の有効・無効は `AppCapabilities::Context::canResumeGame`（`OperationPolicy` が `GameChannels::canResumeGame()` から入れる。ローカル対局は `MatchCoordinator::canResumeInterruptedGame()`）で決まる（`resumeAvailabilityChanged` → `UiStatePolicyManager::refreshResumeAvailability()`）。棋譜を変えたとき（`KifuBranchTree` の `nodeAppended`・`childrenReordered`・`subtreeRemoved`・`reset`）、別の対局を始めたとき（`startGame()`）、「新規」にしたときは `discardInterruptedGame()` で捨てる。

`LocalGameUiController::resumeInterruptedGame()` は、中断の行の親ノードへ表示中の手を戻し（`KifuNavigationState::resetToNode()`）、ライブ対局のセッションを破棄して中断の行を除いてから、そのノードでセッションを開始し直す。終局時刻を消したあと（`KifuDocument::clearMatchEnd()`）、`MatchCoordinator::resumeInterruptedGame()` が手順・盤・時計を復元して（`LiveMatchDriver::beginMatch()` に時計の控え `restoreClock` を渡す。「同」表記の基準は手順の最後の手から導く） Strategy を作り直し、続く `MatchCoordinator::beginPlay()` が時計の始動と初手の要求を行う。

#### 人間/エンジンの判定（OperationPolicy / MatchPlayers）

どちらの手番を人間が指すかは、対局者 `MatchPlayers`（`src/core/matchplayers.h`）の `isHuman(Turn)`・`isEngine(Turn)` で決まる。司令塔の `MatchCoordinator::isHumanSide(Turn)` は、対局を一度でも始めていればその対局の `players().isHuman(side)` を返す。

盤で指した手の行き先の規則は `AppCapabilities::compute()`（`src/ui/policy/appcapabilities.h`）の1か所にあり、`OperationPolicy`（`src/ui/policy/operationpolicy.h`）の `boardInput()` がそれを読む（棋譜を移って・変えてよいかの `canBrowseRecord()`・`canEditRecord()` も同じ）。`OperationPolicy` は動作状態（`AppActivityState`）と、窓口の組（`GameChannels`）から読んだ対局の文脈（`AppCapabilities::Context`）を `compute()` に渡すだけで、対局の種類で分岐しない。人間の手番かは今の窓口の `GameChannel::isHumanToMove()` が答える（ローカル対局は司令塔の `canAcceptMove()` と `isHumanSide()`、通信対局は対局中・自分が人間・自分の手番、P2P対局は `P2pGameCoordinator::isHumanToMove()`）。

```cpp
// src/ui/policy/operationpolicy.cpp（抜粋）
AppCapabilities OperationPolicy::capabilities() const
{
    if (m_disabled || !m_deps.activity) return {};
    AppCapabilities::Context ctx;
    if (m_deps.channels) {
        ctx.activeChannelHasHuman = m_deps.channels->activeHasHumanPlayer();
        ctx.canResumeGame = m_deps.channels->canResumeGame();
        ctx.activeChannelUsesEngine = m_deps.channels->activeUsesEnginePlayer();
        const GameChannel* channel = m_deps.channels->active();
        ctx.activeChannelHumanToMove = channel && channel->isHumanToMove();
    }
    ctx.liveSessionActive = m_deps.liveSession && m_deps.liveSession->isActive();
    return AppCapabilities::compute(m_deps.activity->activity(), ctx);
}

// src/ui/policy/appcapabilities.h（compute の盤の手の行き先の部分）
if (editing) {
    c.boardInput = BoardInput::Edit;
} else if (idle) {
    c.boardInput = c.canEditRecord ? BoardInput::Variation : BoardInput::None;
} else if (playingLocal || playingCsa || playingP2p) {
    c.boardInput = ctx.activeChannelHumanToMove ? BoardInput::Game : BoardInput::None;
} else {
    c.boardInput = BoardInput::None;
}
```

`isHumanTurnNow()` は行き先が `Variation`・`Game` のどちらかか、`isGameActivelyInProgress()` は今の窓口の `GameChannel::isInProgress()`（ローカル対局なら終局前か、通信対局なら `CsaGameCoordinator::GameState::InGame` か）を返す。盤のクリックでは、盤で指した手の行き先 `BoardMoveController` が `acceptsInput()`（行き先が `None` でないか）・`isEditing()`（`Edit` か）で使う（`BoardInteractionController` はつまむたびに行き先に聞く）。定跡ウィンドウ（`JosekiWindowController::Deps::operationPolicy`）と矢印（`CandidateArrowPresenter::Deps::operationPolicy`）はこの `OperationPolicy` を型付きで受ける。終了処理では `disable()` で何も受け付けなくする（盤の操作が参照し続けるので破棄はしない）。

### 6.10 ConsecutiveGameSeries — 連続対局制御

`ConsecutiveGameSeries` はエンジン同士（EvE）の連続対局の局数と、次局の開始の計画を管理する。次局を始めるのは受け手の `LocalGameUiController` である。

**ソース**: `src/game/consecutivegameseries.h`, `src/game/consecutivegameseries.cpp`

#### 仕組み

```
LocalGameUiController::startGame(plan, beginSeries=true) … ダイアログからの開始のとき
    └──▶ ConsecutiveGameSeries::beginSeries(plan)
            ・合計局数 plan.consecutiveGames、残り局数 = 合計 − 1、局目 = 1
            ・次局の元の計画を覚える（手順を空にして開始局面から、NewGame、盤の反転なし）

MatchCoordinator::gameEndProcessed（終局表示・自動保存のあと）
    └──▶ LocalGameUiController::onGameEndProcessed()
            └──▶ エンジン同士で shouldStartNextGame() ? → startNextGame()

startNextGame()
  └── 100ms のタイマー → launchPreparedNextGame()
        ├── 残り局数を減らし、局目を増やす
        ├── switchTurnEachGame → MatchStartOptions::swapSides()（対局者・エンジンのパスと定跡の条件）と
        │                        TimeControl::swapSides()（持ち時間の決まり）で先後を入れ替え
        └── emit nextGameReady(GameStartPlan)
              └──▶ LocalGameUiController::startNextGame(plan)
                      └── startGame(plan, beginSeries=false)   … 局数は数え直さない。計画の NewGame で
                                                                 prepareGameStart() が独立した棋譜を作り直す
```

次局の計画は、1局目の計画（`GameStartPlan`）を `beginSeries()` で控えておいて再利用する。時間の決まりも計画に含まれるので、通常の開始と同じく時計へ一度だけ適用する。手番入れ替え（`switchTurnEachGame`）が有効な場合、エンジンと一緒に持ち時間も入れ替え、エンジンごとに時間差を付けた対局でも各エンジンが同じ持ち時間で指し続けるようにする。

次局開始前に 100ms の遅延を入れるのは、いまの終局処理・エンジン応答の処理を抜けてから次局を初期化するためである。

| メソッド | 説明 |
|---------|------|
| `beginSeries(firstGame)` | 連続対局の1局目を始めた（局数・手番の入れ替えと、次局の元にする計画を覚える） |
| `shouldStartNextGame()` | 残り対局数 > 0 なら true |
| `startNextGame()` | 次局の準備を予約する（準備ができたら `nextGameReady`） |
| `currentGameNumber()` / `totalGames()` | 現在の対局番号（1始まり）・合計対局数 |
| `reset()` | 全状態をリセット（中断・「新規」のとき） |

### 6.11 game層のクラス間関係まとめ

```
┌──────────────────────────────────────────────────────────────────────┐
│                                                                      │
│  合成ルート (MainWindowComposer)                                     │
│    │ 起動時に全部作り、依存を渡し、シグナルをつなぐ                    │
│    │                                                                  │
│    ├── LocalGameUiController（app 層。ローカル対局の開始・終局）       │
│    │     ├── startGameFromDialog() ──▶ GameStartOptionsBuilder::plan() │
│    │     ├── startGame(plan) ──▶ MatchRecordSession::beginRecordFrom() │
│    │     │                  ──▶ MatchCoordinator.start() / beginPlay() │
│    │     └── 司令塔のシグナル（gameEnded など）を受ける               │
│    │                                                                  │
│    ├── MatchRecordSession（app 層。棋譜の受け手・窓口への操作）        │
│    │                                                                  │
│    ├── MatchCoordinator  (司令塔)                                     │
│    │     ├── LiveMatchDriver (盤・時計・棋譜・動作状態の共通の手順)    │
│    │     │     ├── GameBoard (盤面/ルール。手番は盤が持つ)             │
│    │     │     ├── ShogiClock (時計)                                  │
│    │     │     └── MatchRecordSink（= MatchRecordSession）へ棋譜の行を書く │
│    │     ├── GameModeStrategy (対局モード別の手番の進め方)             │
│    │     │     └── MatchEngineSeat ── EngineSlots ── Usi × 2 (エンジン) │
│    │     └── MatchSessionState (開始の設定・対局者・終局状態)          │
│    │                                                                  │
│    ├── GameChannels（ローカル・CSA・P2P の窓口）                      │
│    ├── OperationPolicy (盤を人間が操作できるか。規則は AppCapabilities) │
│    │                                                                  │
│    └── ConsecutiveGameSeries (連続対局)                               │
│          └── nextGameReady ──▶ LocalGameUiController::startNextGame   │
│                                                                      │
│  棋譜の行が書かれる → 表示中の手が変わる → 盤・棋譜欄・分岐を各部品が合わせる │
│  盤の手番が変わる（ShogiBoard::turnChanged）→ 手番表示を合わせる       │
│                                                                      │
└──────────────────────────────────────────────────────────────────────┘
```

<!-- chapter-6-end -->

---

<!-- chapter-7-start -->
## 第7章 engine層：USIエンジン連携

engine層は、外部の USI（Universal Shogi Interface）対応エンジンとのプロセス間通信を担当する。エンジンの起動・終了、USIプロトコルのコマンド送受信、受信行の型付けと思考情報の整形、およびエンジン設定の管理を包括的に扱う。

### 7.1 3層アーキテクチャ

engine層は **単一責任原則（SRP）** に基づき、プロセス・プロトコル・表示の整形を別のクラスに分ける。プロセスとプロトコル処理は `UsiEngineSession`（GUI と自動化・CLI で共用する接続）が束ね、`Usi` はそれと `ThinkingInfoFormatter`・`UsiMatchHandler` を持つ。プロトコルの状態遷移は、QObject・タイマー・プロセスを持たない値の状態機械 `UsiProtocolMachine` だけが決め、`UsiEngineSession` はその返す効果（送るコマンド・タイマー・知らせ）を実行するだけである。engine層は game層を知らない（`Usi` は `GameBoard` を持たず、対局の持ち時間は engine 層の `MatchTimeSource`（`src/engine/matchtimesource.h`）を `setMatchTimeSource()` で受け取って読むだけ。ローカル対局は対局時計の `ClockTimeSource`、通信対局とP2P対局は、司令塔が渡した関数で残り時間を求める `CallbackTimeSource`（`NetworkEnginePlayer` が持つ）、時計のない場合は `FixedTimeSource`）。また表示のモデルにも触れない。思考の表・情報欄・通信ログのモデルへの反映は、ui層の `UsiModelBinding` が `Usi` の窓口のシグナルを受けて行う（7.10節）。

```
┌─────────────────────────────────────────────────────┐
│                   Usi（窓口）                         │
│  対局・検討の要求、シグナル中継                        │
│                                                     │
│  m_session（UsiEngineSession。QObject の親で所有）   │
│    ├── EngineProcessManager（QObject の親で所有）     │
│    ├── UsiProtocolMachine（値メンバ）                │
│    └── m_phaseTimer（ただ1つのタイマー）             │
│  m_matchHandler（UsiMatchHandler）                  │
│  m_formatter（ThinkingInfoFormatter）               │
│  いずれも QObject の親で所有                         │
├─────────────────────────────────────────────────────┤
│         ▲ シグナル/スロット接続 ▼                      │
├──────────┬──────────────────┬────────────────────────┤
│EngineProcess│UsiEngineSession│ThinkingInfo           │
│Manager      │＋UsiProtocol   │Formatter              │
│             │  Machine       │                       │
│QProcess管理 │状態遷移（純粋）│info の表示用の整形     │
│起動/終了    │効果の実行      │読み筋漢字変換         │
│1行ずつ送受信│受信行の型付け  │探索状況の値           │
└──────────┴──────────────────┴────────────────────────┘
```

#### 各クラスの責務

| クラス | ソース | 責務 |
|--------|--------|------|
| `EngineProcessManager` | `src/engine/engineprocessmanager.h/.cpp` | QProcess の起動・終了と、標準出力/エラーの1行ずつの受信、コマンドの送信 |
| `UsiProtocolMachine` | `src/engine/usiprotocolmachine.h/.cpp` | エンジン1台の純粋な状態機械。状態は `std::variant` の `UsiState` 1つで持ち、型付きのイベント（`beginStartup`・`onProcessStarted`・`onLineReceived`・`requestSearch`・`stop`・`onPhaseTimerFired` など）を受けて状態を決め、実行する効果の列 `UsiEffects`（送るコマンド・タイマーの更新・知らせ）を返す。受信行は `UsiLineParser` で型付きの値にする |
| `UsiLineParser` | `src/engine/usilineparser.h/.cpp` | 受信行（info・bestmove・checkmate・option・id）を型付きの値にする関数群。アプリの中でエンジンの受信行を読む場所はここだけ |
| `ThinkingInfoFormatter` | `src/engine/thinkinginfoformatter.h/.cpp` | 解析済みの info（`UsiInfo`）を思考の表の行（`ThinkingInfoRow`）と情報欄の探索状況（`EngineSearchStatus`）にする。漢字読み筋の生成を含む。表示する側には触れない |
| `UsiEngineSession` | `src/engine/usienginesession.h/.cpp` | プロセスと状態機械を束ね、状態機械の返す効果を順に実行して（`executeEffects()`）シグナルで知らせる。起動・初期化（usi〜readyok）・探索の依頼・終局の手順（`finishGame()`）・終了を行う。GUI の `Usi` と自動化・CLI が共用する。詰みの問い合わせ（`MateOracle`）は、CLI・詰将棋の検査と生成ではこれを1つ持ち、GUI の詰み探索では `Usi` のものを借りる |
| `MateOracle` | `src/engine/mateoracle.h/.cpp` | 詰みの問い合わせ（go mate）の部品（GUI の詰み探索・CLI・詰将棋で1つ。go mate に bestmove で答えたエンジンの答えは `Unknown`）。`UsiEngineSession` を持つか借り、`ask(position, limitMs)`（打ち切りは `UsiSearchRequest::mate`）・`askWithin(position, deadlineMs)`（`go mate infinite` を期限まで待ち、stop は送らない）に `answered(MateAnswer)`・`timedOut` で答える。詰将棋の局面生成・詰み判定（`TsumeMateEngineClient`）・CLI の詰み探索と余詰検査が使う |
| `AsyncMateQueryDriver` | `src/tsume/solver/asyncmatebackend.h/.cpp` | 引き出し型の問い合わせ元 `MateQuerySource`（`matequeryloop.h`。`nextQuery()`・`submit()`・`isDone()`）を、外部エンジンか内蔵の証明数探索の答え `IAsyncMateBackend` で最後まで回す（tsume 層。同期版は `matebackend.h` の `SyncMateQueryDriver`） |
| `UsiMatchHandler` | `src/engine/usimatchhandler.h/.cpp` | 対局の position/go/bestmove、先読み（ponder）、定跡手、持ち時間の間に bestmove が届かないときの通知 |

#### シグナル伝搬の流れ

```
エンジンプロセス (stdout)
    │
    ▼
EngineProcessManager::onReadyReadStdout()
    │ emit dataReceived(line)
    ├──────────────────────────────────────┐
    ▼                                      ▼
UsiEngineSession::onDataReceived()      UsiModelBinding::onLineReceived()
    │ UsiProtocolMachine::onLineReceived() │ （通信ログの行「◀ E1: ...」を知らせる）
    │ が状態を進め、効果の列を返す          ▼
    │ → executeEffects()                EngineStatusModel::enqueueLogLine() → logLinesAppended
    │
    ├─ "bestmove" → UsiLineParser::parseBestMove()
    │              UsiEffectEmitBestMove → emit bestMoveReceived(UsiBestMove)
    ├─ "checkmate"→ UsiLineParser::parseCheckmate()
    │              UsiEffectEmitCheckmate → emit checkmateReceived(UsiCheckmate)
    ├─ "info"   → UsiLineParser::parseInfo()
    │              UsiEffectEmitInfo → emit infoReceived(UsiInfo)
    │                   ▼
    │              ThinkingInfoFormatter::onInfoReceived()
    │                   │ (50msバッファリング後)
    │                   ▼
    │              processInfo(UsiInfo)
    │                   │ emit thinkingInfoUpdated(ThinkingInfoRow)
    │                   │ emit searchStatusUpdated(EngineSearchStatus)（情報欄の値。info 1行に1回）
    │                   ▼
    │              UsiModelBinding
    │                   ├─ ShogiEngineThinkingModel::enqueuePrependRow()
    │                   ├─ ShogiEngineThinkingModel::enqueueMultipvUpdate()
    │                   └─ EngineStatusModel::enqueueStatusUpdate()
    │
    ├─ "readyok" → handleReadyOk()  → UsiEffectEmitReady → emit ready()
    └─ "usiok"   → handleUsiOk()    → setoption・isready を送る
```

### 7.2 USIプロトコルの状態遷移

USI プロトコルは、エンジンの起動から対局終了までの一連の状態遷移を定義する。状態は `UsiProtocolMachine` の `UsiState`（`std::variant`）で、同時に2つの状態にはならない。以下に主要な状態遷移を示す（括弧の中は状態の型）。

```mermaid
stateDiagram-v2
    [*] --> Idle
    Idle --> StartingProcess : beginStartup()
    StartingProcess --> Handshaking : onProcessStarted()\nusi 送信
    StartingProcess --> LaunchFailed : 起動の失敗\nonLaunchFailed()

    Handshaking --> Handshaking : usiok受信\nsetoption → isready 送信
    Handshaking --> Ready : readyok受信\n（usinewgame と保留の操作を送る）

    Ready --> Searching : UsiEffectStartQueuedSearch\n→ startSearch()\nposition + go
    Searching --> Ready : bestmove / checkmate 受信
    Searching --> Searching : info行受信\n（思考情報更新）
    Searching --> Searching : sendPonderHit()\n（先読みが的中。本探索に切り替え）
    Searching --> Stopping : stop() / cancelSearch()\n次の探索の依頼
    Stopping --> Ready : bestmove / checkmate 受信
    Ready --> Syncing : recoverAfterTimeout()
    Syncing --> Ready : readyok受信

    LaunchFailed --> Failed : deliverLaunchFailure()\n（次のイベントループで errorOccurred）
    Handshaking --> Failed : タイムアウト\nonPhaseTimerFired()
    Stopping --> Failed : 次の探索・取りやめの stop に\n答えない（StopTimeout）
    Ready --> Idle : quit() / finishGame()\n（プロセス終了）
    Failed --> Idle : quit()
```

探索の種類は `UsiSearchMode`（`Main`・`Ponder`・`Mate`）で区別する（`Searching`・`Stopping` の中だけで意味を持ち、`searchMode()` で読む）。先読み（`go ponder`）は `UsiSearchMode::Ponder` で、`sendPonderHit()` が `Main` に切り替える。詰み探索（`go mate`）は `UsiSearchMode::Mate` で、結果は bestmove ではなく checkmate で届く。停止待ちは止めた理由ごとに状態の型が分かれる（`UsiStateStoppingUser`＝結果を知らせる、`UsiStateStoppingForNext`＝結果を捨てて次の探索を始める、`UsiStateStoppingCancel`＝結果を捨てて待機に戻る、`UsiStateStoppingRecover`＝結果を捨てて復旧の `Syncing` に進む。上の図では `Stopping` にまとめた）。待つ時間は、どの状態でもただ1つのタイマー（`UsiEffectArmTimer`。`UsiEngineSession::m_phaseTimer`）で数える。

#### 非同期初期化シーケンス

`Usi::startEngine(path, name)` は値を返さない。起動の失敗（パスが空・実行できない・起動できない）は、必ずこの呼び出しから戻った後のイベントループで `errorOccurred` として届く（`UsiEngineSession::startAsync()` が同期では決して知らせない。状態機械は失敗を `UsiStateLaunchFailed` に置き、`UsiEffectScheduleLaunchFailure` で次のイベントループに知らせる。知らせる前に `quit()`・次の起動をしたら、その失敗は知らせない）。このため使う側は起動の途中の再入（`startEngine()` の中でエラーの処理が走ること）に備えなくてよい。`MateOracle::start()`・`EngineAnalysisRunner::start()`・`MateSearchRunner::start()` も同じく値を返さない（`TsumeVerificationRunner::start()` は SFEN が詰将棋の局面でないときだけ false を返す）。
中では `UsiEngineSession::startAsync()` が、そのエンジンの保存した設定を `UsiProtocolMachine::setLaunchOptions(EngineProfileStore::launchOptions(name))` で渡し、
`UsiProtocolMachine::beginStartup()` の後に `EngineProcessManager::startProcessAsync()` で起動する。`processStarted` の後、`UsiProtocolMachine::onProcessStarted()` が `usi` を送らせ、
`usi` → `usiok` → `setoption` → `isready` → `readyok` → `usinewgame` の順に進める。
各応答はQtシグナルで受信し、起動と usiok にはそれぞれ既定5秒、readyok には既定30秒のタイマーを設ける（エンジンは isready で評価関数を読み、大きな置換表を用意するため。`UsiEngineSession::setInitializationTimeoutMs()` を呼ぶと、3つとも同じ値にする）。
成功は `UsiEffectEmitReady` → `UsiEngineSession::ready` → `Usi::engineInitialized`、失敗は `UsiEngineSession::errorOccurred` → `Usi::errorOccurred` で通知する。
初期化中の要求（setoption・USI コンソールの入力・探索の依頼）は、起動待ち・初期化中の状態が持つ保留（`UsiInitPending`）に入り、readyok の後に順に送る。探索の依頼は最後の1つだけを覚えて、その後で始める。
キャンセル（`cancelCurrentOperation()`）時は保留要求とタイマーを破棄し、遅れて届いた結果も知らせない（初期化中ならプロセスも止める）。

#### 探索の切り替え（UsiEngineSession::search）

探索は最後に頼まれたものだけを行う。エンジンに探索を重ねて頼まない（position・go を探索中に送らない）。

- 局面が空の依頼は受け付けない（`search()` が false を返し、何も送らない。局面を送らない go は前の局面を探索してしまうため）。局面を作れない呼び出し元（`RecordLine::usiPosition()`・`KifuNavigationState::currentUsiPosition()` は `std::optional` を返す）がそれぞれ失敗として扱う。
- 探索中に次を頼まれたら、`UsiProtocolMachine::requestSearch()` が stop を送らせて `UsiStateStoppingForNext` にし（停止待ちなら送らない）、その結果と info は知らせずに捨てる。結果が届いて待機に戻ったら（`searchEnded`）、覚えている最後の依頼を始める（`UsiEffectStartQueuedSearch`）。stop に `UsiSearchRequest::kStopReplyMs` 答えなければ `errorOccurred`。
- 依頼のオプション（`UsiSearchRequest::options`。検討の候補手の数など）は、前の探索を止めた後、position の前に送る。go の時間を送るときに決める依頼（`UsiEngineSession::searchDeferred(resolver)`。対局では停止を待つ間も時計が進むので、始める直前に依頼の中身を作らせる）もある。
- `stop()` は最後に頼んだ探索をできるだけ早く終わらせ、結果は届く（まだ始めていなければ、始めてすぐ stop を送る）。`cancelSearch()` は取りやめ、結果は知らせない。

検討のやり直し（`AnalysisSession`）・先読みの外れ（`UsiMatchHandler`）・詰みの問い合わせ（`MateOracle`）は、どれもこの入口に頼み直すだけで、止めて待つ状態を自分では持たない。
エンジンの登録には、起動して usi〜usiok だけ行う `probeAsync()` を使う（7.9節。失敗の知らせ方は `startAsync()` と同じ）。

### 7.3 EngineProcessManager — プロセス管理

**ソース**: `src/engine/engineprocessmanager.h`, `src/engine/engineprocessmanager.cpp`

QProcess を直接管理し、USI プロトコルの詳細を知らない純粋なプロセス管理クラスである。

#### プロセスの終了

`stopProcessAsync()` は、プロセスの所有権を内部クラス `RetiringEngineProcess` に引き渡し、`quit` を書く。以後このプロセスの出力は受け取らない（シグナルを切り離す）。応答がなければ3秒後に `terminate`、さらに1秒後に `kill` を、イベント駆動で進める。`EngineProcessManager` が先に破棄されても、プロセスは回収される。手放す前にプロセスが終わったとき（予期しない終了）だけ、残りの出力を流して `processExited` を発行する。

#### 主要メソッド

| メソッド | 説明 |
|---------|------|
| `startProcessAsync(engineFile)` | ファイル検証後に起動要求を出す。完了は `processStarted` で通知 |
| `stopProcessAsync()` | プロセスを手放して quit を書き、応答がなければ terminate・kill まで進める |
| `sendCommand(command)` | コマンド文字列を UTF-8 で書き込み、`commandSent` シグナルを発行 |
| `setLogIdentity(engineTag, sideTag, engineName)` | ログ出力用の識別情報を設定（例: `[E1/black] YaneuraOu`。対局のエンジンは手番を `black`／`white` で付ける） |

#### 標準出力の読み取り

`onReadyReadStdout()` はチャンク単位（最大64行）で標準出力を読み取る。1チャンクの処理後、未読データが残っていれば `QTimer::singleShot(0, ...)` でイベントループ経由で再スケジュールし、UI の応答性を維持する。

```
onReadyReadStdout()
  │
  ├── 行ごとに読み取り（最大 kMaxLinesPerChunk = 64。空行は飛ばす）
  │     └── 1行ごとに dataReceived シグナルを発行
  │           （受信側が破棄されたら、そこで読み取りをやめる）
  │
  └── 未読データあり → scheduleMoreReading()
```

標準エラーは `onReadyReadStderr()` が1行ずつ `stderrReceived` で知らせる。

### 7.4 UsiProtocolMachine と UsiEngineSession — プロトコル処理

**ソース**: `src/engine/usiprotocolmachine.h`, `src/engine/usiprotocolmachine.cpp`, `src/engine/usienginesession.h`, `src/engine/usienginesession.cpp`

`UsiProtocolMachine` はエンジン1台の純粋な状態機械である。QObject・QTimer・QProcess を持たず、型付きのイベントを受けて状態を決め、実行する効果の列を返す。`UsiEngineSession`（QObject）は状態機械・`EngineProcessManager`・ただ1つのタイマー `m_phaseTimer` を持ち、プロセスとタイマーの知らせを状態機械のイベントにして渡し、返った効果を順に実行する（`executeEffects()`）。効果の列は、状態とタイマーを決めてから知らせを積む順に並ぶので（state-first / emit-last）、シグナルの受け手が同じ接続に次の依頼をしても、状態は確定している。

#### 状態と効果

```cpp
// 状態（どれか1つ。状態ごとに要るものだけを持つ）
using UsiState = std::variant<
    UsiStateIdle,            // プロセスがない（終了した・終了させた）
    UsiStateLaunchFailed,    // 起動に失敗し、次のイベントループで知らせるのを待つ
    UsiStateStartingProcess, // プロセスの起動を待っている（初期化後に送る保留 UsiInitPending を持つ）
    UsiStateHandshaking,     // usi〜usiok〜setoption〜isready〜readyok（Step: WaitingUsiOk / WaitingReadyOk）
    UsiStateReady,           // 探索していない
    UsiStateSyncing,         // isready を送り readyok を待つ（ソフト復旧）
    UsiStateSearching,       // go を送り、結果（bestmove・checkmate）を待っている
    UsiStateStoppingUser,    // stop を送り、結果を待っている（結果は知らせる）
    UsiStateStoppingForNext, // 同じ（結果を捨てて、次の探索を始める）
    UsiStateStoppingCancel,  // 同じ（結果を捨てて、待機に戻る）
    UsiStateStoppingRecover, // 同じ（結果を捨てて、復旧の Syncing に進む）
    UsiStateFailed>;         // 失敗した（UsiErrorKind と文）

enum class UsiSearchMode { Main, Ponder, Mate };   // Searching / Stopping の探索の種類

// 効果（UsiEngineSession が実行する）
using UsiEffect = std::variant<
    UsiEffectSendCommand,          // 1行送る
    UsiEffectStopProcess,          // プロセスを止める
    UsiEffectArmTimer,             // ただ1つのタイマーを掛け直す（0 以下で止める）
    UsiEffectEmitBestMove, UsiEffectEmitCheckmate, UsiEffectEmitInfo, /* … ほかの知らせ … */
    UsiEffectStartQueuedSearch>;   // 覚えている探索を始める（時間を後で決める依頼は、ここで中身を作らせる）
```

`UsiEngineSession::search(request)` は `requestSearch()` に渡し、待機中ならすぐ、初期化中・停止待ちなら後で `UsiEffectStartQueuedSearch` を受けて始める（局面が空なら何も送らず false）。始めるとき `UsiProtocolMachine::startSearch()` が、`go` の種類（`UsiGo::Kind`）から `UsiSearchMode` を決めて `Searching` に入る。`sendPonderHit()` は `Ponder` → `Main` に切り替える（予想手が的中した場合）。`stop()` は `Searching` から `UsiStateStoppingUser` にする。bestmove・checkmate の受信で `Ready` に戻り、結果の知らせの後に `searchEnded` を出す。`cancelSearch()`・`cancelCurrentOperation()`・次の探索の依頼は、`UsiStateStoppingCancel`・`UsiStateStoppingForNext` にして、遅れて届く結果と info を捨てる（探索の世代の番号は持たず、停止待ちの状態の理由で決める）。対局の終局は `finishGame(result)` が、探索中なら stop → `gameover <result>` → プロセスの停止を1回の遷移で行う。

#### 主要コマンド送信メソッド

go に載せる内容は `UsiGo`（`src/engine/usigotime.h`）で表す。時計から `UsiGoTime`（btime・wtime・byoyomi・binc・winc）を求める計算は `UsiGoTimeCalculator::compute()` にある。対局の時計の残り（1人分ずつ `UsiClockSide`: 残り・加算を足してあるか・まだ引いていない経過時間）から USI の btime/wtime の意味（その側の次の手番の加算を含まない残り）への換算は `UsiGoTimeCalculator::fromClock()` だけで、ローカル対局の `ClockTimeSource`、通信対局の `CsaGameProgress::engineTiming()`、P2P対局の `P2pEngineTiming::snapshot()` が使う。加算を足してある残りは加算を、まだ引いていない経過時間はその時間を引く。先読みする側の残りに足してある加算は指し終えた手番の分なので引かない。

| メソッド（`UsiEngineSession`） | 生成されるコマンド |
|---------|------------------|
| `startAsync(path, name)` / `probeAsync(path)` | 起動後に `usi`、usiok の後に保存した `setoption` と `isready`、readyok の後に `usinewgame`（`probeAsync` は usiok まで） |
| `search(request)` | 依頼のオプションの `setoption`、`position.command()` に続けて `go.command()`（局面が空なら送らない） |
| └ `UsiGo::clock(time)` | `go btime X wtime Y byoyomi Z` / `go btime X wtime Y binc A winc B` |
| └ `UsiGo::ponder(time)` | `go ponder btime X wtime Y ...` |
| └ `UsiGo::infinite()` | `go infinite`（検討・棋譜解析） |
| └ `UsiGo::mate(timeMs)` | `go mate X` / `go mate infinite`（0 以下） |
| `stop()` / `cancelSearch()` | `stop`（`Searching` のときだけ。停止待ちの間はもう一度は送らない） |
| `sendPonderHit()` | `ponderhit`（先読み中のときだけ） |
| `recoverAfterTimeoutAsync()` | 探索中なら `stop`、続けて `isready`（プロセスを止めずに復旧する。成否は `recoveryFinished(bool)`） |
| `sendGameOver(result)` / `finishGame(result)` | `gameover win` / `gameover lose` / `gameover draw`（`finishGame` は探索中なら先に `stop`、後でプロセスを止める） |
| `sendSetOption(name, value)` | `setoption name X value Y`（初期化中なら readyok の後に送る） |
| `sendConsoleCommand(command)` | 利用者が USI コンソールに入力した文字列をそのまま送る |

終了の `quit` は、`UsiEngineSession::quit()`（状態機械の `UsiEffectStopProcess`）→ `EngineProcessManager::stopProcessAsync()` が書く（7.3節）。

#### レスポンス処理（UsiProtocolMachine::onLineReceived）

```
onLineReceived(line, nowMs)
  │
  ├── bestmove 行 → handleBestMove()
  │     ├── 結果を捨てる停止待ち（StoppingForNext・StoppingCancel・StoppingRecover）→ 破棄して
  │     │     Ready（Recovering は Syncing）へ。searchEnded だけ出し、覚えている次の探索を始める
  │     ├── UsiLineParser::parseBestMove() が失敗 → Failed・errorOccurred
  │     └── 探索の文脈を添えて Ready へ、emit bestMoveReceived(UsiBestMove) → searchEnded
  │           （elapsedMs・最後の評価値 score・baseSfen・pondering・stopped。
  │            resign / win / draw は special に入る）
  │
  ├── checkmate 行 → handleCheckmate()
  │     └── 捨てる停止待ちでなければ emit checkmateReceived(UsiCheckmate)
  │           （Result は Mate / NoMate / NotImplemented / Unknown、手順は pv）
  │
  ├── info 行 → UsiLineParser::parseInfo() → handleInfo()
  │     ├── 捨てる停止待ちの info → 破棄
  │     └── 最善の読み筋（multipv 1）の評価値を覚える → emit infoReceived(UsiInfo)
  │
  ├── "readyok" → handleReadyOk()
  ├── "usiok"   → handleUsiOk()
  │
  ├── "option name ..." → UsiLineParser::parseOption()（報告されたオプションを記録）
  ├── "id name ..."     → UsiLineParser::parseIdName()
  └── "id author ..."   → UsiLineParser::parseIdAuthor()
```

#### 応答待ちとキャンセル

同期の `waitFor*` APIは設けず、応答シグナルとタイマーで進行する。
初期化は `UsiEngineSession::ready`、対局の着手は `Usi::matchMoveReady` で通知する。
`UsiMatchHandler` は本探索・定跡手の待ちを管理し、先読みの局面（`m_ponder`。`ponderPosition()` で読める）はこの部品だけが持つ。探索は `UsiEngineSession::search()` に頼む。
手番の探索を頼まれたとき、頼まれた局面と先読みの局面が値として等しければ（`UsiPosition` の比較）`ponderhit` で続け、外れた場合は
次の探索を頼むだけで、`UsiEngineSession` が先読みを stop で回収し、その結果を捨ててから `go` を送る（go の時間は送るときの残り時間で決める）。定跡手を指すときは `cancelSearch()` で先読みを止める。待ったで局面が戻ったときは `forgetPonder()` で先読みの局面を捨てる（`MatchCoordinator::undoTwoPlies()` が両方のエンジンの席 `MatchEngineSeat::forgetPonder()` に呼ぶ）。
bestmove の手が局面に指せないときも `moveReady` は出し（先読みはしない）、対局の側が反則手として扱う。
持ち時間は時間の出どころ（`setTimeSource(MatchTimeSource*)`。無ければ時間の決まりのない対局として扱う）だけから読む。思考を始めるときに `MatchTimeSource::snapshot(side, pondering)` が返す `MatchSearchTiming`（`input`（`UsiGoTimeInput`）・`timeoutMs`・`expired`。`UsiMatchHandler::SearchTiming` はその別名）で `go` を送り、その手に使える残り時間を期限に使う。無制限対局には30分の安全上限を設ける（`timeoutMs`）。bestmove を受けたら `MatchTimeSource::finishTurn()` で手番の時間を精算する（時間切れなら false）。
`cancelCurrentOperation()` は保留中の要求を捨て、探索中なら `UsiStateStoppingCancel` で止めて、取消済みの結果の採用を防ぐ。

#### 経過時間の計測

`UsiEngineSession` は起動時から進む `QElapsedTimer m_clock` の時刻を状態機械のイベントに渡す。状態機械は探索を始めたとき（先読みが当たったときは `ponderhit` を送ったとき）の時刻を `UsiActiveSearch::startTimeMs` に覚え、`bestmove` 受信までの経過時間を `UsiBestMove::elapsedMs` に入れる。この値は時間制御で消費時間として使用される。

### 7.5 Usi クラス — 窓口

**ソース**: `src/engine/usi.h`, `src/engine/usi.cpp`

`Usi` クラスは GUI からエンジン1台を使う窓口である。対局（`HumanVsEngineStrategy`・`EngineVsEngineStrategy`）・通信対局とP2P対局（`NetworkEnginePlayer`）は `MatchEngineSeat` 経由で（エンジンは `EngineSlots` が作る）、検討・詰み探索（`AnalysisSession`）は直接使い、棋譜解析（`KifuAnalysisSession`）は CLI と共通の局面の列の実行器 `EngineAnalysisRunner` に `session()`（`UsiEngineSession`）を貸す（思考情報・通信ログの表示は `Usi` が結んだまま）。思考タブを使わない詰みの問い合わせ（詰将棋の局面生成 `TsumeshogiGenerator`・`TsumeRetrogradeGenerator`、詰み判定 `TsumeMateEngineClient`、CLI の `MateSearchRunner`・`TsumeVerificationRunner`）は `Usi` を使わず、`MateOracle`（`UsiEngineSession` を持つ）で頼む。`Usi` は内部のコンポーネント（7.1節の表）を持ち、要求の受け付けとシグナルの中継を行う。思考の表・通信ログのモデルには触れない。

#### コンストラクタと依存関係

```cpp
explicit Usi(QObject* parent = nullptr);
```

コンストラクタで `UsiEngineSession`（`EngineProcessManager`・`UsiProtocolMachine` を持つ）・`UsiMatchHandler`・`ThinkingInfoFormatter` を作り、`connect()` でシグナルを接続する。対局の持ち時間の出どころは `setMatchTimeSource(MatchTimeSource*)` で後から渡す（非所有。`MatchEngineSeat::start()` が `MatchEngineSeat::Params::timeSource` を渡す: ローカル対局では司令塔の対局時計の `ClockTimeSource`、通信対局・P2P対局では `NetworkEnginePlayer` が持つ `CallbackTimeSource`）。ログの識別（`E1`・`E2` と手番）は `setLogIdentity()` で設定する。

表示する側は、次の3つの窓口からシグナルを受ける。

| メソッド | 返す部品 | 知らせる内容 |
|---------|---------|-------------|
| `thinking()` | `ThinkingInfoFormatter` | 整えた思考の行・情報欄の値 |
| `process()` | `EngineProcessManager` | 送受信した行（通信ログ） |
| `session()` | `UsiEngineSession` | bestmove・checkmate・info・探索の始まりと終わり。起動・探索の依頼の口でもある（検討・棋譜解析・詰み探索が使う） |

#### 主なメソッド

| メソッド | 用途 |
|---------|------|
| `startEngine(path, name)` | エンジンを起動して初期化を始める（値は返さない。完了は `engineInitialized`、失敗は戻った後に `errorOccurred`） |
| `requestMatchMove(position)` | 対局の思考を依頼する（`position` は `UsiPosition`。時間は `setMatchTimeSource()` で渡した出どころから読む。先読みの当たり・外れは `UsiMatchHandler` が判断する。指し手は `matchMoveReady`） |
| `requestBookMove(position, move, delayMs, …)` | 対局の手番で定跡手を指す（探索させず、`delayMs` 後に `matchMoveReady`） |
| `forgetPonder()` | 先読みの局面を捨てる（待ったなどで局面が戻ったとき） |
| `requestImmediateMove()` | 対局中の「すぐ指させる」（定跡手を待っていればすぐ指す。準備中に頼まれた探索は始めてすぐ stop を送る） |
| `finishGame(result)` | 対局の終局の手順（探索中なら stop → `gameover` → quit。思考情報は残す。`MatchEngineSeat::finish()` が呼ぶ） |
| `startConsideration(position, byoyomiMs, multiPV)` | 検討。MultiPV を送って position + go infinite、時間が来たら stop（局面が空なら何もせず false） |
| `sendConsoleCommand(command)` | USI コンソールの入力をそのまま送る。任意の文字列を送れるのはこれだけ（setoption は `UsiEngineSession::sendSetOption(name, value)`） |
| `quit(clearThinking)` | プロセスを止める |
| `cancelCurrentOperation()` | 保留中の要求と取消済みの結果を捨てる |

探索1回の依頼（棋譜解析の1局面など）と停止は、`Usi` の窓口ではなく `session()` の `UsiEngineSession::search(UsiSearchRequest)`・`stop()` で行う（`EngineAnalysisRunner`）。詰み探索（`go mate`）も `session()` を借りた `MateOracle`（9.11）で行う。探索中に頼むと、前の探索を止めて結果を捨ててから始める（7.2節「探索の切り替え」）。

#### コンストラクタの接続構造

```
UsiEngineSession → Usi
  ├── ready             → engineInitialized
  └── errorOccurred     → onSessionError  → プロセスを片付け、emit errorOccurred

UsiEngineSession → ThinkingInfoFormatter
  ├── positionChanged        → setSearchPosition（読み筋を日本語にする局面と、そこに至った直前の手）
  ├── searchStarted          → requestClearThinkingInfo
  ├── infoReceived           → onInfoReceived
  ├── searchResultsDiscarded → discardPendingInfo（打ち切った探索の info を表示しない）
  ├── checkmateReceived      → presentCheckmate
  └── bestMoveReceived       → flushInfoBuffer（bestmove の直前の info を先に行にする）

UsiMatchHandler → ThinkingInfoFormatter
  └── bookMovePresented → presentBookMove（情報欄の「探索手」に定跡手と採択率）

UsiMatchHandler → Usi
  ├── moveReady         → matchMoveReady
  ├── resigned          → resigned(Turn)
  ├── declaredWin       → declaredWin(Turn)
  ├── timedOut          → onMatchTimeout  → emit errorOccurred
  └── errorOccurred     → onSessionError
```

通信ログのための `commandSent`・`dataReceived`・`stderrReceived` は、`Usi` を経由せず `process()` から直接 `UsiModelBinding` に届く。bestmove・info・checkmate も `session()` のシグナルを直接受ける（`Usi` が再発行しない）。盤の対局の矢印（`CandidateArrowPresenter`）は思考の表の行から作り、エンジンには探索中か（`Usi::isSearching()`）・先読みか（`Usi::isPondering()`）だけを聞き、探索の終わりは `session()` の `searchEnded` で受ける。

#### 主要シグナル一覧

| シグナル | 用途 | 主な接続先 |
|---------|------|----------|
| `engineInitialized()` | 初期化（usi〜readyok）の完了 | MatchEngineSeat（→ 対局の Strategy・NetworkEnginePlayer）。棋譜解析の実行器は `UsiEngineSession::ready` を受ける |
| `matchMoveReady(UsiMatchMove)` | 対局の思考で指し手が決まった（指した側・指し手・考えた時間・評価値） | MatchEngineSeat::moveReady（→ HumanVsEngineStrategy・EngineVsEngineStrategy・NetworkEnginePlayer） |
| `resigned(Turn)` | 対局の探索に投了で答えた | MatchEngineSeat（→ MatchCoordinator・NetworkEnginePlayer） |
| `declaredWin(Turn)` | 対局の探索に入玉宣言勝ちで答えた | MatchEngineSeat（→ MatchCoordinator・NetworkEnginePlayer） |
| `errorOccurred(message)` | エンジンエラー | MatchEngineSeat（対局のエンジン。→ MatchCoordinator・NetworkEnginePlayer）、AnalysisSession。棋譜解析の実行器は `UsiEngineSession::errorOccurred` を受ける |

検討・棋譜解析・詰み探索の結果は、`session()` の `bestMoveReceived(UsiBestMove)`・`checkmateReceived(UsiCheckmate)`・`infoReceived(UsiInfo)` で受ける（`AnalysisSession`・`EngineAnalysisRunner`）。`thinking()` の `thinkingInfoUpdated(ThinkingInfoRow)` は思考の表への表示に使い、棋譜解析の結果（読み筋の漢字表記を含む）はこれに頼らない。

### 7.6 ThinkingInfoFormatter — 思考情報の整形

**ソース**: `src/engine/thinkinginfoformatter.h`, `src/engine/thinkinginfoformatter.cpp`

解析済みの info（`UsiInfo`）を、思考の表の1行（`ThinkingInfoRow`）と情報欄の探索状況（`EngineSearchStatus`。探索中の手・深さ・ノード数・NPS・ハッシュ使用率）にしてシグナルで知らせる。探索状況は数値のまま info 1行ごとに1回 `searchStatusUpdated` で送り、書式（3桁区切り・百分率）は表示する側（`EngineInfoWidget`）が決める。表示する側のモデルやウィジェットには触れず、翻訳する文字列も作らない（評価値の「3手詰」などの文字列は表のモデルが作る）。

#### info のバッファリング

高頻度で到着する info を 50ms 間隔でバッチ処理し、GUI の更新頻度を抑える。

```
onInfoReceived(info)                     ← UsiEngineSession::infoReceived から呼ばれる
  │
  ├── m_infoBuffer に追加
  │
  └── フラッシュ未予約なら
        QTimer::singleShot(50ms, flushInfoBuffer)

flushInfoBuffer()
  │
  ├── バッファを swap で取り出し
  └── 各 info に対して processInfo() を実行
```

`requestClearThinkingInfo()`（探索の開始時に `searchStarted` から呼ばれる）はバッファに残った info も捨てる。bestmove の直前に届いた info は、`bestMoveReceived` に接続した `flushInfoBuffer()` が bestmove を受け取る側より先に行にする。

#### processInfo() の処理フロー

```
processInfo(info)
  │
  ├── 1. PvText::play(探索の局面, info.pv, 直前の手の移動先) で読み筋を局面の上で指す
  │     （探索の局面と直前の手は setSearchPosition で設定済み。表記は表示する側が作る）
  │
  ├── 2. 探索手（currmove、無ければ読み筋の最初の手）の表示を作る
  │
  ├── 3. EngineSearchStatus を作って searchStatusUpdated を発行
  │     （UsiModelBinding が EngineStatusModel::enqueueStatusUpdate() で前の値に重ねる）
  │     ├── searchedMove → 探索手（表記の設定に合わせた表示。手ごとに作った表示を覚えておく）
  │     ├── depth・seldepth → 深さ
  │     ├── nodes・nps   → ノード数・NPS
  │     └── hashfull     → ハッシュ使用率（パーミル。無ければ -1）
  │     info に含まれなかった項目は -1・空で、受け手は前の値を残す（EngineSearchStatus::merge）
  │
  └── 4. ThinkingInfoRow を作って thinkingInfoUpdated を発行
        ├── 時間・深さ・ノード数・評価値が無く、表に出す読み筋（PvText::isDisplayable）も無ければ発行しない
        └── 評価値は UsiScore のまま渡す（手番側から見た値。文字列にはしない）
```

`checkmateReceived` は `presentCheckmate(result)` にもつながっている。詰みの結果なら、バッファを先に処理してから、詰み手順を score mate の info として `processInfo()` に通し、info を出さないエンジンでも詰み手順を思考タブに残す。

評価値の最後の値は `UsiProtocolMachine` が探索ごとに覚え（multipv 1 の値。`UsiActiveSearch::bestScore`）、`UsiBestMove::score` に入れて知らせる。評価値グラフの `EvaluationGraphPresenter` や通信対局の `CsaGameCoordinator`（`UsiMatchMove::score`）は、これを使う。

#### 通信ログの整形

送信・受信・エラーの各ログは、`UsiModelBinding` がエンジンタグ付きのフォーマットで整形して `EngineStatusModel::enqueueLogLine()` に渡す。モデルは短い間だけ行をまとめ、`logLinesAppended` で `UsiLogPanel` に知らせる。

```
▶ E1: position startpos moves 7g7f     （送信：▶）
◀ E1: info depth 15 score cp 120 ...   （受信：◀）
⚠ E1: warning: ...                     （エラー：⚠）
```

### 7.7 UsiLineParser と PvText — 受信行の解析と読み筋の値

**ソース**: `src/engine/usiinfo.h`, `src/engine/usimessages.h`, `src/core/usiscore.h`, `src/engine/usilineparser.h/.cpp`, `src/core/pvtext.h/.cpp`

エンジンの受信行の解釈はアプリ全体で `UsiLineParser`（名前空間の関数群）の1か所にまとめる。`UsiProtocolMachine` が受信時に1回だけ解析し、`UsiEngineSession` が型付きの値でシグナルを出す。思考タブ（`ThinkingInfoFormatter`）、棋譜解析と CLI の局面の列の実行器（`EngineAnalysisRunner`・`PlyAnalysisCollector`）、
最善の読み筋の評価値（`UsiProtocolMachine` の `handleInfo()`）は、どれもこの値を使う。
値型は盤面や GUI に依存しない。

| 関数 | 行 | 値 |
|------|-----|-----|
| `parseInfo()` | `info ...` | `UsiInfo` |
| `parseOption()` | `option name <name> type <type> ...` | `EngineOption`（`services/engineoption.h`。値は既定値。登録・保存・設定ダイアログと同じ型） |
| `parseIdName()` / `parseIdAuthor()` | `id name ...` / `id author ...` | `QString` |
| `parseBestMove()` | `bestmove <move> [ponder <move>]` | `UsiBestMove` |
| `parseCheckmate()` | `checkmate <pv...>` / `nomate` / `notimplemented` / `timeout` / `unknown` | `UsiCheckmate` |

別の種類の行には `std::nullopt` を返す。

#### UsiInfo の項目

`UsiInfo` は CLI・MCP サーバー向けの JSON（`toJson()`）も持つ。

| サブコマンド | 項目 | 未指定のとき |
|-------------|------|-------------|
| `depth` / `seldepth` | `depth` / `seldepth` | -1 |
| `multipv` | `multipv` | 1 |
| `time` / `nodes` / `nps` | `timeMs` / `nodes` / `nps` | -1 |
| `hashfull` | `hashfull`（千分率） | -1 |
| `score cp` / `score mate` | `score`（`UsiScore`: `kind` = Cp/Mate、`value`、`bound` = None/Lower/Upper、`mateCountKnown`、`mateWin`） | `kind` = None |
| `currmove` | `currmove` | 空 |
| `pv` | `pv`（USI 形式の指し手の `QStringList`。行末まで） | 空 |
| `string` | `string`（行末までの本文。中の `pv` などは読まない） | 空 |

`score mate +` / `score mate -` のように手数を省く場合は `value` = 0、`mateCountKnown` = false、勝ち負けは `mateWin`（`+` が true）に入る（表示の文字は models の `ScoreText`）。
数でない値や知らない語は飛ばす。先頭の語が `info` でない行は `std::nullopt` になる。

`UsiScore` は評価値の値型で、表示用の文字列は作らない。エンジンが出す手番側から見た値を先手から見た値にするのは `blackView(Turn 見ている側)` だけで（評価値グラフの点・棋譜解析の結果の表・CLI の analyze-kifu の `score_cp_black`）、先手から見た値を局面の手番側から見た値に戻すのは `viewedBy(Turn)`（定跡への登録）。相手側から見た値は `negated()` で得る。詰みを数に直す必要があるときは、使う側が自分の目的に合わせて決める（定跡への登録は `JosekiBookSession::valueOf()` の ±(32000−手数)）。

#### UsiBestMove と UsiCheckmate

`UsiBestMove`（`move`・`ponder`・`special`）は解析器が入れる。`baseSfen`・`elapsedMs`・`score`・`pondering`・`stopped` という探索の文脈は `UsiProtocolMachine` が入れる。`resign`・`win`・`draw` は `move` に入り、`special`（`SpecialMove`）でも判別できる（`isMove()` は通常の指し手のとき true）。`UsiCheckmate` は `result`（`Mate`・`NoMate`・`NotImplemented`・`Unknown`）・`pv`・`stopped` を持つ。詰みの答えとしての解釈は `MateAnswer::fromCheckmate()`（`src/engine/mateoracle.h`）の1か所で行い、`stopped` の付いた応答（打ち切った探索の途中の結果かもしれない）は `Unknown` にする。

#### PvText — 読み筋の値

読み筋は、局面の上で指した値 `PvText`（`src/core/pvtext.h`）で受け渡す。思考の表の行（`ThinkingInfoRow::pv`）・棋譜解析の結果（`PlyAnalysis::pv`・`KifuAnalysisRow::pv`）・読み筋盤（`PvLine`・`PvBoardDialog`）・詰将棋の正解手順の表示が同じ値を使う。
`PvText::play(開始局面, USI の語, 開始局面に至った手の移動先)` が1回だけ作り、表記は表示するときに `KifuPresentation::pv(pv, fullOrigin)`（1手は `pvMove(pv, ply)`）がその時の表記の設定で作る。
評価値は文字列にせず、`UsiScore` のまま `ThinkingInfoRow` に載せる。表示の文字列（`"120++"`、`"3手詰"`）は表のモデル（`ShogiEngineThinkingModel::scoreDisplay()`）が作る（lowerbound は "++"、upperbound は "--"）。

```
入力: "7g7f 3c3d 8h2b+ 3a2b B*4e"（平手）

PvText::play:
  各語について:
    1. UsiMove::parse() で指し手を読む
    2. 盤の上で動かす駒を決める（駒打ちは指す側の持駒）。
       指す側の駒でない・持っていない・行き先が自分の駒なら、そこで止め、そこから後の語は rest() に残す
    3. 指した手を Step{move, mover, moving} として足し、局面を進める（取った駒は持ち駒に加わる）

KifuPresentation::pv（日本語表記）:
  KifMoveText::append() で続けて書く（手番の印は指した側から。「同」は詰めて書く）
  出力: "▲７六歩(77)△３四歩(33)▲２二角成(88)△同銀(31)▲４五角打"
```

- 初手が開始局面に至った手（探索の局面の `UsiPosition::lastMove()`。先読み中は予想した相手の手）と同じマスへ行くなら「同」と書く。
- 末尾の `(57.54%)` のような指し手でない語（`annotation()`）はそのまま付ける。`resign`・`win`（`declaration()`）は手番の印と終局語（表示言語に合わせる）にする。
- 局面と合わない手の手前までが指せた手（`steps()`・`usiMoves()`・`firstMove()`）で、候補手の矢印・定跡への登録・読み筋盤はこれを使う。1手も指せず終局の宣言も無い読み筋は表に出さない（`isDisplayable()`）。そのときの表記はエンジンが送った語のまま。

### 7.8 ShogiEngineThinkingModel — 思考情報テーブルモデル

**ソース**: `src/models/shogienginethinkingmodel.h`, `src/models/shogienginethinkingmodel.cpp`

`QAbstractTableModel` の派生で、行は `ShogiInfoRecord` の値（`QList<ShogiInfoRecord>`）で持つ。思考タブ・検討タブの `ThinkingTableView`（`src/widgets/panels/thinkingtableview.h`）にバインドされる。指定行は `recordAt(row)` で読む（返すポインタは行を足す・消すまで有効）。

#### 列構成（6列）

列は `ShogiEngineThinkingModel::Column`（`TimeColumn`・`DepthColumn`・`NodesColumn`・`ScoreColumn`・`BoardColumn`・`PvColumn`）で表す。

| 列番号 | ヘッダ | データソース | 備考 |
|--------|--------|-------------|------|
| 0 | 時間(ms) | `ShogiInfoRecord::timeMs()` | info の `time`（ミリ秒。数で返す） |
| 1 | 深さ | `ShogiInfoRecord::depth()` | info の `depth`（seldepth は付けない） |
| 2 | ノード数 | `ShogiInfoRecord::nodes()` | info の `nodes` |
| 3 | 評価値 | `ShogiInfoRecord::score()` | `scoreDisplay()`。cp値（"++"/"--" 付きもある）または「N手詰」 |
| 4 | 盤面 | 固定文字列「表示」（自動化 API と読み上げの名前。ツールチップは「読み筋を盤面で表示します。」） | ビューが `TableButtonDelegate`（`Face::BoardIcon`）で、盤の印のボタンとして描く（文字は描かない） |
| 5 | 読み筋 | `ShogiInfoRecord::displayPv()` | 表記の設定に合わせた読み筋（ツールチップは移動元付きの全文） |

モデルは列0〜3を数で返し、ビューが `NumericRightAlignCommaDelegate` で3桁区切り・右寄せに描く（`ThinkingTableView` の基底の読み筋の表 `PvTableView` が設定する）。列幅は利用者がドラッグした列だけを保存する（`ColumnWidthMemory`。保存していない列は見出しと数値の見本が収まる幅で、保存した幅を最小値として扱わない）。depth/seldepth の形の深さは、表ではなく `EngineStatusModel` 側の欄（7.6節の手順3）に出る。

列4（盤面）をクリックする（選んで Enter でもよい）と、`PvBoardController::onPvRowClicked(model, row)` が読み筋の盤面ダイアログ（`PvBoardDialog`）を開く。行の読み筋（`PvText`）の指せた手で局面をたどる（開始局面が無ければ、表示中の局面の上でエンジンが送った語を指し直す）。

#### 2つの更新モード

| モード | メソッド | 用途 |
|--------|---------|------|
| 通常モード | `enqueuePrependRow(row, maxRows)` | 思考タブ：新しい情報を先頭に追加（時系列の逆順表示）。先頭と同じ内容なら足さず、`maxRows`（`UsiModelBinding` は 500）を超えた古い行は消す |
| MultiPVモード | `enqueueMultipvUpdate(row, maxMultiPV)`（すぐ反映するのは `updateByMultipv()`） | 検討タブ：multipv 番号に基づいて行を更新/挿入 |

どちらも、表に出す読み筋の無い行（`PvText::isDisplayable()` が偽）は `UsiModelBinding::onThinkingRow()` が表に出さない（詰み探索の中間結果など）。ほかに `trimToMaxRows()`・`clear()` を持つ。

#### updateByMultipv() のロジック

```
updateByMultipv(row, maxMultiPV)
  │
  ├── multipv が範囲外（< 1 or > maxMultiPV）→ 破棄
  │
  ├── 同じ multipv 値の既存行を検索（findRowByMultipv）
  │     ├── 見つかった → 同じ内容なら何もしない。違えば行を上書き（dataChanged シグナル）
  │     └── 見つからない → multipv 順にソートした位置に挿入
  │
  └── 行数が maxMultiPV を超えたら末尾から削除
```

#### ShogiInfoRecord — 思考情報レコード

**ソース**: `src/models/shogiinforecord.h`, `src/models/shogiinforecord.cpp`

1行分の思考情報を保持する値クラスである（QObject ではない）。値は `ThinkingInfoRow`（`src/engine/thinkinginforow.h`）のまま持ち、表示する文字列は表のモデルが作る。読み筋の表示だけは、表記の設定ごとに作った文字列を覚えておく（英語表記では局面をたどって作るので重い）。覚えるのは `NotationTextCache`（`src/models/notationtextcache.h`。棋譜解析の結果の表と共通）で、`KifuPresentation::revision()`（表記の設定を変えるたびに増える番号）が変わったら作り直す。

`ThinkingInfoRow` の項目:

| フィールド | 型 | 説明 |
|-----------|-----|------|
| `timeMs` | qint64 | 経過時間（ms）。無ければ -1 |
| `depth` | int | 探索深さ。無ければ -1 |
| `nodes` | qint64 | ノード数。無ければ -1 |
| `score` | UsiScore | 評価値（手番側から見た値） |
| `pv` | PvText | 読み筋（開始局面 `baseSfen()`・指せた手・指せなかった語） |
| `lastUsiMove` | QString | 開始局面に至った最後の指し手（ハイライト用） |
| `multipv` | int | MultiPV 番号（1〜。1 が最善） |

`ShogiInfoRecord` はこれに `row()`・`displayPv(fullOrigin)`・`hasSameContent(row)` などの取り出し口を付けたものである。

### 7.9 エンジン登録・設定（EngineRegistrationDialog / EngineRegistrationHandler）

エンジン設定ダイアログは、メニューから `DialogLauncher::displayEngineSettingsDialog()` が `EngineRegistrationDialog` をモーダル表示する。

#### EngineRegistrationDialog — エンジン登録ダイアログ

**ソース**: `src/dialogs/engine/engineregistrationdialog.h/.cpp`（画面）、`src/engine/engineregistrationhandler.h/.cpp`（登録の処理）

エンジンの追加・削除・並べ替え・設定変更を行うダイアログ。登録の処理は `EngineRegistrationHandler` に任せ、エンジンとの通信は `UsiEngineSession::probeAsync()`（起動して usi〜usiok だけ行う）で非同期に行う。

画面は左に「登録済みエンジン」の一覧（`engineListWidget`。行は登録名と、その下に小さく作者。実行ファイルが無ければ右に注意の印）と「追加…」・並べ替え（`moveUpButton`・`moveDownButton`）、右に選んだエンジンの白地のカード（`detailStack`。名前・作者・実行ファイルの場所と「場所をコピー」・実行ファイルの有無・「思考設定を開く…」（`configureEngineButton`。行のダブルクリックでも開く）・「登録を削除」（`removeEngineButton`））を置く。登録が無いとき・選んでいないときは、カードに追加のしかたの案内（`emptyPage`）を出す。

- **並べ替え**: `EngineRegistrationHandler::moveEngine` が一覧の順だけを保存する。各画面のエンジンの一覧（`EngineSelector`・対局者の欄）はこの順に並ぶ。選択は登録名で覚えているので、並べ替えても各画面で選んだエンジンは変わらない
- **実行ファイルが見つからない**: 実行できるファイルかは `EngineRegistrationHandler::isRunnableFile`（登録の検査と共通）。無ければ詳細に注意の囲み（`missingBanner`）を出し、「場所を指定し直す…」（`relocateButton`）で選んだファイルを `relocateEngine` が登録し直す（名前・作者・思考設定はそのまま。実行できないファイルと、別の登録と同じ実行ファイルは断る）
- **ドロップ**: 実行ファイルを1つだけダイアログにドロップすると、「追加…」と同じく `startRegistration` で登録する
- **自動化 API**: 「追加…」と「場所を指定し直す…」は、次に起動するプログラムを決めるので `AutomationMeta::Access::Forbidden`（セキュリティ監査 S8）

以下のフローでエンジンを登録する。

```
エンジン追加フロー:
  │
  ├── 1. EngineRegistrationDialog::addEngineFromFileSelection()
  │     └── ファイル選択ダイアログで実行ファイルを選択（同じ実行ファイルの登録は
  │           engines().findByPath() で断る。パスは RegisteredEngines::canonicalPath で正規化して比べる）
  │
  ├── 2. EngineRegistrationHandler::startRegistration(filePath)
  │     └── m_probe（UsiEngineSession）の probeAsync() でエンジンを起動する
  │           （起動できなければ、戻った後に errorOccurred → onProbeError で失敗を出す）
  │
  ├── 3. 起動して usi を送る（UsiProtocolMachine が usiok まで進める。
  │     │     登録中は registrationInProgressChanged(true) でダイアログの操作を止める）
  │     └── ready → onProbeReady()
  │           └── 報告された id name・id author・option 行を UsiEngineSession の reported*() から取り出し、
  │               プロセスを止めて registerEngine() へ（id name が無ければ失敗）
  │
  ├── 4. collectValidatedOptions()
  │     └── 接続が解析した option の報告を確かめ、EngineOption リストを構築
  │
  ├── 5. EngineProfileStore::saveEngines()
  │     └── 登録一覧（RegisteredEngines）に足して保存（登録名は RegisteredEngines::uniqueName。
  │           同じ id name があれば「名前 (2)」のように番号を付ける）
  │
  └── 6. EngineProfileStore::saveOptions()
        └── オプション値を保存し、engineRegistered を出す
```

起動できない・応答がないときは `errorOccurred` を出す（`onProbeError()`）。

#### EngineOption 構造体

**ソース**: `src/services/engineoption.h`

```cpp
struct EngineOption {
    QString name;          // オプション名
    QString type;          // 型: spin, check, combo, button, filename, string
    QString defaultValue;  // デフォルト値
    QString min;           // 最小値（spin型）
    QString max;           // 最大値（spin型）
    QString currentValue;  // 現在の値
    QStringList valueList; // 選択肢（combo型）
};
```

USI プロトコルの `option` コマンドで報告される情報を格納する。型に応じてダイアログ上で適切な入力ウィジェット（スピンボックス、チェックボックス、コンボボックス等）が生成される。

#### 設定の永続化

登録ハンドラは登録一覧を `RegisteredEngines` の値で持ち（`engines()`）、検索（`findByPath`）と登録名の規則（`uniqueName`）は GUI・CLI・自動化 API と同じ関数を使う。登録したエンジンの設定ダイアログは `ChangeEngineSettingsDialog::showFor(engine, parent)` で開く（エンジンを選ぶ部品 `EngineSelector` の「設定」を受けるダイアログ・検討タブも同じ）。

エンジン情報とオプション値は `QSettings`（INI ファイル）に配列で保存される。配列やグループを開いたまま読み書きするため、ほかの設定のような宣言の表（§12.5）は使わない。この保存形式を知るのは `EngineProfileStore`（`src/services/engineprofilestore.h`）だけで、登録ダイアログ（`EngineRegistrationHandler`）・設定ダイアログ（`EngineSettingsOptionHandler`）・エンジンの起動（`UsiEngineSession`）はその関数（`saveEngines()`・`loadOptions()`・`saveOptions()`・`removeEngine()`・`launchOptions()` など）を使い、設定ファイルを開かない。登録一覧を読むときは `RegisteredEngines::load()` を使う。

```
[Engines]
1\name=YaneuraOu
1\path=/path/to/yaneuraou
1\author=...

[EngineOptions]       ← エンジンごとの設定（EngineOptions/<エスケープした名前>）
YaneuraOu\1\name=Threads
YaneuraOu\1\value=4
YaneuraOu\1\type=spin
YaneuraOu\2\name=Hash
YaneuraOu\2\value=256
YaneuraOu\2\type=spin
YaneuraOu\3\name=USI_Ponder
YaneuraOu\3\value=true
YaneuraOu\3\type=check
```

保存形式のキーとグループ名は `EngineProfileStore` の中だけにある（グループ名はエンジン名を `SettingsCommon::escapeKey()` で `%`・`/`・`\` をエスケープして作る）。オプションの型を表す語（`spin`・`check` など）は `EngineOption::kTypeSpin` などで、USI の受信行の解釈・設定ダイアログ・保存で共有する。combo の選択肢（`valueList`）は JSON の配列で保存する（以前の版の空白区切りも読める）。以前の版のエンジン名の最上位グループは、起動時に `EngineProfileStore::migrateLegacyOptionGroups()` が移す。

起動時は `EngineProfileStore::launchOptions()` がこの設定から送るオプション（`LaunchOptions`。button 型は値が `on` のものだけ）を作り、`UsiEngineSession::setLaunchOptions()`（状態機械の `UsiProtocolMachine::setLaunchOptions()`）に渡す。`UsiProtocolMachine` は設定ファイルを開かず、渡された値から `setoption` コマンド群を構築する。エンジンが報告していないオプションは送らない。`USI_Ponder` だけはここでは送らず、GUI の先読み設定（`EngineProfileStore::loadPonder()`。エンジンごとのグループの `gui/ponderEnabled` など）から初期化時に一度だけ送る（通知を省略する設定で、エンジンも報告していなければ送らない）。

### 7.10 EngineStatusModel と UsiModelBinding — 情報欄・通信ログ

**ソース**: `src/models/enginestatusmodel.h/.cpp`, `src/ui/presenters/usimodelbinding.h/.cpp`

`EngineStatusModel` はエンジン1台の情報欄の値（エンジン名・探索状況・予想手）を持ち、通信ログの行を知らせるモデルである。探索状況は `EngineSearchStatus`（`src/engine/enginesearchstatus.h`）の数値のまま持ち、書式（3桁区切り・百分率）は表示する側の `EngineInfoWidget` が決める。探索状況と通信ログの行は、短い間に届いた分をまとめて1回で知らせる（`flushPending()`。通信ログは `logLinesAppended` で `UsiLogPanel` へ）。

#### 値とシグナル

| 値・操作 | シグナル | 説明 |
|-----------|------------|------|
| `engineName()` / `setEngineName()` | `engineNameChanged` | エンジン名 |
| `status()` / `enqueueStatusUpdate()`・`setStatus()` | `statusChanged` | 探索状況（探索中の手・深さ・ノード数・NPS・ハッシュ使用率）。`enqueueStatusUpdate()` は info に含まれた項目だけを前の値に重ねる（`EngineSearchStatus::merge`） |
| `predictedMove()` / `setPredictedMove()` | `statusChanged` | 予想手（相手の手の予想。表記済み） |
| `enqueueLogLine(line)` | `logLinesAppended(lines)` | 通信ログの行（まとめて知らせる） |

#### UsiModelBinding — エンジンとモデルを結ぶ

`UsiModelBinding`（`ui/presenters`）はエンジン1台（`Usi`）を親にして作り、エンジンのシグナルを受けて表示のモデルを更新する。`Models` 構造体で `EngineStatusModel`（情報欄と通信ログ）と思考の表の `ShogiEngineThinkingModel` を渡し、検討の表は `setConsideration(model, maxMultiPV)` で後から足す。

| 受けるシグナル | 反映先 |
|----------------|--------|
| `ThinkingInfoFormatter::thinkingInfoUpdated` | 思考の表 `enqueuePrependRow()`、検討の表 `enqueueMultipvUpdate()` |
| `ThinkingInfoFormatter::clearThinkingInfoRequested` | 思考の表 `clear()` |
| `ThinkingInfoFormatter::searchStatusUpdated` | `EngineStatusModel::enqueueStatusUpdate()` |
| `EngineProcessManager::commandSent`・`dataReceived`・`stderrReceived` | `enqueueLogLine()`（`▶`・`◀`・`⚠` とエンジンタグを付ける） |
| `UsiEngineSession::bestMoveReceived` | 予想手の表示（指した後の局面の表記で `setPredictedMove()`） |

#### 更新の流れ

```
ThinkingInfoFormatter           UsiModelBinding              EngineStatusModel
  │                                │                            │
  │ emit searchStatusUpdated(...)  │                            │
  │ ─────────────────────────────▶ │                            │
  │                                │ enqueueStatusUpdate(status)│
  │                                │ ──────────────────────────▶│
  │                                │                            │ emit statusChanged()
  │                                │                            │ ──────────▶ EngineInfoWidget が書式を付けて表示
```

各 setter は値が実際に変わった場合だけシグナルを出す（変更検出パターン）。`clear()` はエンジン名・探索状況・予想手を消し、表示の消去（`EngineDisplayPresenter`）で使う。

`enqueueLogLine()` は通信ログの1行を受け取る。`UsiModelBinding` が送受信コマンドにエンジンタグ（`▶ E1:`, `◀ E1:`）を付与した文字列を渡す。

### 7.11 クラス関係図

```
                ┌─────────────────────────────────────┐
                │ MatchEngineSeat（対局の Strategy・  │
                │ NetworkEnginePlayer）、             │
                │ AnalysisSession、EngineAnalysisRunner│
                └─────────────────┬───────────────────┘
                                  │ シグナル/スロット
                                  ▼
┌───────────────────────────────────────────────────────┐
│                     Usi（窓口）                         │
│                                                       │
│  ┌──────── UsiEngineSession ────────┐ ┌─────────┐     │
│  │┌───────────────┐ ┌──────────────┐│ │Thinking │     │
│  ││EngineProcess  │ │UsiProtocol   ││ │Info     │     │
│  ││Manager        │ │Machine       ││ │Formatter│     │
│  ││  QProcess     │ │  UsiState    ││ │         │     │
│  ││  1行送受信    │ │  UsiLine-    ││ │ 50ms    │     │
│  ││               │ │  Parser      ││ │ バッファ│     │
│  │└──────┬────────┘ └──────┬───────┘│ └────┬────┘     │
│  └───────┼─────────────────┼────────┘      │          │
│          │   UsiMatchHandler（対局の position/go/bestmove）│
└──────────┼─────────────────┼───────────────┼──────────┘
           │                 │               │
           ▼                 │               ▼
    エンジンプロセス           │       ┌───────────────┐
   （標準入出力）              │       │PvText（core） │
                             │       │               │
                             │       │ 読み筋を局面の │
                             │       │ 上で1回指す    │
                             │       └───────────────┘
                             │
             process()/thinking()/session() のシグナル
                             ▼
                  ┌─────────────────────┐
                  │ UsiModelBinding     │（ui/presenters）
                  └──────────┬──────────┘
                    ┌────────┴──────────┐
                    ▼                   ▼
        ┌──────────────────┐    ┌──────────────────────┐
        │EngineStatusModel   │    │ShogiEngineThinking   │
        │                  │    │Model                 │
        │ Q_PROPERTY       │    │                      │
        │ バインディング     │    │ 思考タブTableView    │
        │ → EngineInfo     │    │ 検討タブTableView    │
        │   Widget         │    │ (MultiPV対応)        │
        └──────────────────┘    └──────────────────────┘
```

<!-- chapter-7-end -->

---

<!-- chapter-8-start -->
## 第8章 kifu層：棋譜管理

kifu層（`src/kifu/`）は、棋譜の分岐管理・ナビゲーション状態・形式の変換・ファイルの読み書きを担当するレイヤーである。棋譜の「1局の記録全体」を扱い、棋譜の1行（`RecordEntry`：core層の `ShogiMove`・局面SFEN・消費時間・終局・コメント）を組み合わせて分岐ツリーという上位構造を構築する。

棋譜の読み込み（`KifuLoader`）は kifu 層にある。読み込み・保存・書き出しの画面側の流れ（`KifuFileController`）は `src/ui/controllers/`、保存で利用者に聞くダイアログ（`KifuSaveDialogs`）は `src/dialogs/` にある。kifu層はダイアログやウィジェットを知らない（層の規則）ため上の層に置いているが、棋譜の話題なので本章で扱う。

### 8.1 全体構成

```
┌─────────────────────────────────────────────────────────────────┐
│                     kifu 層（src/kifu/）                         │
│                                                                 │
│  ┌─────────────────────┐   ┌─────────────────────────────┐      │
│  │  KifuBranchTree     │   │  KifuDocument               │      │
│  │  ┌───────────────┐  │   │  開いている棋譜の文書：       │      │
│  │  │KifuBranchNode │  │   │  対局情報・対局の記録・       │      │
│  │  │ ply,          │  │   │  上書き保存先・未保存の判定   │      │
│  │  │ RecordEntry   │  │   └──────────┬──────────────────┘      │
│  │  └───────────────┘  │              │ 参照                    │
│  └──────────┬──────────┘              │                         │
│             │ 構築                     │                         │
│  ┌──────────┴──────────┐   ┌──────────┴──────────────────┐      │
│  │KifuBranchTreeBuilder│   │  KifuNavigationState        │      │
│  │buildFromKifParse... │   │  現在位置追跡、分岐記憶      │      │
│  └─────────────────────┘   └─────────────────────────────┘      │
│                                                                 │
│  ┌─────────────────────┐   ┌─────────────────────────────┐      │
│  │KifuLoadParser       │   │  LiveGameSession            │      │
│  │  形式判定・文字コード │   │  対局中の手の分岐ツリーへの記録│      │
│  │  判別・変換器へ振分け │   │  commit/discard パターン    │      │
│  └─────────────────────┘   └─────────────────────────────┘      │
│                                                                 │
│  ┌─────────────────────┐   ┌─────────────────────────────┐      │
│  │KifuSaveFile                                              │      │
│  │  保存形式と文字コード（拡張子の表から）・書込・既定ファイル名 │      │
│  └──────────────────────────────────────────────────────────┘      │
│                                                                 │
│  ┌─────────────────────┐   ┌─────────────────────────────┐      │
│  │KifuFormat           │   │  KifuExport                 │      │
│  │  棋譜の形式（enum）と │   │  形式ごとの書き出しの表       │      │
│  │  判定（KifuFormats） │   │  （KIF/KI2/CSA/JKF/USEN/USI）│      │
│  └─────────────────────┘   └─────────────────────────────┘      │
│                                                                 │
│  ┌─────────────────────────────────────────────────────────┐    │
│  │ formats/  フォーマット変換器（テキストを読む）             │    │
│  │  KifTextParser::parseKif, parseKi2,                     │    │
│  │  CsaToSfenConverter, JkfToSfenConverter,                │    │
│  │  UsenToSfenConverter, UsiToSfenConverter                │    │
│  │  共通: KifTextParser（KIF・KI2）, KifLineBuilder        │    │
│  │  書き出し: KifExporter, Ki2Exporter, CsaExporter ほか    │    │
│  └─────────────────────────────────────────────────────────┘    │
└─────────────────────────────────────────────────────────────────┘

画面側の流れ（KifuFileController は src/ui/controllers/）:
  KifuFileController ─┬→ KifuLoader（kifu）─→ KifuLoadParser（kifu。パース）
                      │                         → KifuDocument を置き換える（分岐ツリーの作り直し。表示は
                      │                           KifuNavigationState::changed を受けた部品が合わせる）
                      ├→ KifuExport（kifu。形式ごとの行）
                      ├→ KifuSaveDialogs（dialogs。保存ダイアログ）→ KifuSaveFile（kifu）
                      ├→ KifuDocument::markSaved（保存した時点・上書き保存先）
                      └→ クリップボードへのコピー
```

### 8.2 KifuBranchTree / KifuBranchNode — 分岐ツリー

**ソース**: `src/kifu/model/kifubranchtree.h/.cpp`, `src/kifu/model/kifubranchnode.h/.cpp`

棋譜の分岐構造をツリーで表現するデータモデルである。UIとは独立しており、純粋なデータ層として機能する。

#### ノードが保持する情報

| フィールド | 型 | 説明 |
|-----------|-----|------|
| `m_nodeId` | `int` | ツリー内で一意のID（`QHash` で O(1) 検索可能） |
| `m_ply` | `int` | 手数（0=開始局面、1以降=指し手） |
| `m_record` | `RecordEntry` | この行（指した手か終局）。表示テキスト・この手の後の局面SFEN・`ShogiMove`・消費時間（`RecordTime`）・終局の種類と側・コメント・しおりを持つ |
| `m_parent` | `KifuBranchNode*` | 親ノードへのポインタ（非所有） |
| `m_children` | `std::vector<std::unique_ptr<KifuBranchNode>>` | 子ノード（所有。先頭ほど本譜側）。外からは `children()`（`QList` の写し）・`childCount()`・`childAt(index)`・`indexOfChild(child)` で読む |

`displayText()`・`sfen()`・`move()`・`comment()`・`bookmark()`・`timeText()`・`terminalType()`・`terminalSide()` などのアクセサは `m_record` を読む。項目ごとの setter は持たず、公開する `record()` は読むだけ（const）である。行を書き換えられるのは friend の `KifuBranchTree`（開始局面の局面）・`KifuBranchTreeBuilder`（読み込んだ棋譜の開始局面のコメント・しおり）・`KifuDocument`（コメント・しおりの編集。版を上げて `commentChanged`・`bookmarkChanged` を出す）だけで、ほかの部品は `addRecord()` に渡す `RecordEntry` に値を入れて足す（対局を途中から続けたときの最初の手のコメントも、`LiveGameSession` が足す前の行に入れる）。テストは `tests/branchtree_test_util.h` の `TestTree::record(node)` で書き換える。
`RecordEntry`（`src/kifu/model/recordentry.h`）は棋譜の1行の値で、対局（`MatchCoordinator`）・通信対局・棋譜の読み込みから分岐ツリーへ渡す共通の形である。
指した手の行は `RecordEntry::played()`、終局の行は `RecordEntry::ending()` で作る。

#### 所有権モデル

`KifuBranchTree` がルートを `std::unique_ptr<KifuBranchNode>` で所有し、各ノードが子を `std::unique_ptr` で所有する。`parent` は非所有の参照、`m_nodeById`（`QHash<int, KifuBranchNode*>`）は ID から引くための非所有の索引である。ノードのデストラクタは子孫を再帰せずに順に解放するので、長い手順でもスタックを使い切らない。

木の形（親子・兄弟の並び・手数・ID）を変えられるのは `KifuBranchTree`（`KifuBranchNode` の friend。`appendChild`・`takeChild`・`moveChild`）だけで、ノードは形を変える公開の関数を持たない。行の中身（コメント・しおり）を変えるのは上のとおり `KifuDocument` だけである。

#### ツリー構造図

以下は、本譜から2つの分岐が派生した棋譜の例である。

```mermaid
graph TD
    R["Root<br/>ply=0<br/>開始局面"]
    M1["ply=1<br/>▲７六歩"]
    M2["ply=2<br/>△３四歩"]
    M3["ply=3<br/>▲２六歩"]
    M4["ply=4<br/>△８四歩"]
    M5["..."]
    MT["△投了<br/>terminal"]

    B3a["ply=3<br/>▲６六歩<br/><i>分岐1</i>"]
    B4a["ply=4<br/>△８四歩"]
    B5a["..."]

    B2b["ply=2<br/>△８四歩<br/><i>分岐2</i>"]
    B3b["ply=3<br/>▲２六歩"]
    B4b["..."]

    R --> M1
    M1 --> M2
    M2 --> M3
    M3 --> M4
    M4 --> M5
    M5 --> MT

    M2 -->|"子[1]"| B3a
    B3a --> B4a
    B4a --> B5a

    M1 -->|"子[1]"| B2b
    B2b --> B3b
    B3b --> B4b

    style R fill:#e8f5e9
    style B3a fill:#fff3e0
    style B2b fill:#fff3e0
    style MT fill:#ffebee
```

**本譜**はルートから各ノードの `children[0]`（最初の子）を辿った経路である。`children[1]` 以降が分岐を表す。`isMainLine()` は「親の最初の子であるか」で判定する。

#### TerminalType — 終局手の種類

**ソース**: `src/core/terminaltype.h/.cpp`

```cpp
enum class TerminalType {
    None,           // 通常の指し手
    Resign,         // 投了
    Checkmate,      // 詰み
    Repetition,     // 千日手
    PerpetualCheck, // 王手千日手
    Impasse,        // 持将棋
    Timeout,        // 時間切れ
    IllegalWin,     // 反則勝ち
    IllegalLoss,    // 反則負け
    Forfeit,        // 不戦敗
    Interrupt,      // 中断
    NoCheckmate,    // 不詰（詰将棋用）
    DeclarationWin, // 入玉宣言勝ち
    Draw,           // 引き分け
    MaxMoves,       // 最大手数到達
    Error,          // エラー
    ForfeitWin      // 不戦勝
};
```

終局手ノードは `isTerminal() == true` であり、盤面を変えない（局面SFENは直前の局面、`ShogiMove` は無効）。
終局の種類と終局語（「投了」など）の対応は名前空間 `TerminalTypes` の表1つにまとめている。
`label()` が棋譜に書く語、`displayLabel()` が表示言語に訳した語を返し、`fromWord()`・`findWord()` が語（「切れ負け」などの別表記を含む）から種類を判定する。

#### BranchLine — ライン情報

```cpp
struct BranchLine {
    int lineIndex = 0;                      // 0=本譜、1以降=分岐
    KifuBranchNode* leaf = nullptr;         // 終端のノード（手がなければルート）
    int branchPly = 0;                      // 分岐開始手数（本譜は0）
    KifuBranchNode* branchPoint = nullptr;  // 分岐点のノード（本譜は nullptr）

    QList<KifuBranchNode*> nodes() const;            // ルートから終端まで（呼ぶたびに作る）
    QList<KifuBranchNode*> nodesFrom(int fromPly) const;  // fromPly 手目から終端まで
    int length() const;                               // ルートから終端までのノードの数
};
```

ラインはノードの列を持たず、終端から親をたどって作る（手順ごとに列を持つと手数×変化の数のメモリになる）。変化の手だけが要るときは `nodesFrom(branchPly)` を使う。

`allLines()` で全ラインを取得でき、`exportLine(lineIndex)`（末尾の終局の行と開始局面のコメント・しおりを含む `RecordLine`。書き出し・CLI 用）/ `sfenListForLine(lineIndex)` でライン単位のデータ抽出が可能。

#### RecordLine — 手順の値

**ソース**: `src/kifu/model/recordline.h`（ヘッダオンリー）

1本の手順（開始局面と、指した手の行の並び）を表す値。末尾に終局行（投了など）を1つ持てる（`moveCount()` は終局行を数えない）。棋譜の読み込みで作る本譜・変化（8.4 の `KifParseResult`）、分岐ツリーで表示中の手順のスナップショット（検討・詰み探索・棋譜解析・定跡のマージ・読み筋の表示・書き出しに渡す）、対局中の手順（司令塔の `MatchCoordinator::record()`、通信対局の `CsaGameCoordinator::record()`）のすべてに使う。局面列や指し手列を別々の一覧から探さずに、この値から取る。手順の型はこれ1つで、読み込み用の別の型は無い。

```cpp
struct RecordLine {
    QString startSfen;          // 開始局面（完全な SFEN）
    int startPly = 1;           // 最初の手の手数（変化は分岐した手の手数）
    QString openingComment;     // 開始局面のコメント（本譜だけ）
    QString openingBookmark;    // 開始局面のしおり（本譜だけ）
    QList<RecordEntry> entries; // entries[i] は i+1 手目（指した手と、その手の後の局面）。末尾は終局行のことがある
    int currentPly = 0;         // 表示中の手数（0 は開始局面）

    bool isEmpty() const;                         // 開始局面が無いか
    bool endsWithTerminal() const;                // 終局行で終わるか
    const RecordEntry* terminal() const;          // 終局行（なければ nullptr）
    int moveCount() const;                        // 指した手の数（終局行は数えない）
    QString sfenAt(int ply) const;                // ply 手目の後の局面（0 は開始局面）
    QString lastSfen() const;                     // 最後の局面
    QStringList sfens() const;                    // 開始局面と各手の後の局面
    QList<ShogiMove> moves() const;               // 各手
    UsiMove usiMove(int ply) const;               // ply 手目の指し手
    QStringList usiMoves(int upToPly = -1) const; // upToPly 手目までの USI の指し手
    BoardSquare destinationOf(int ply) const;     // ply 手目の移動先
    RecordLine upTo(int ply) const;               // ply 手目までの手順（終局行は含めない）
    UsiPosition usiPosition(int ply) const;       // ply 手目の後の局面を、開始局面からの手順としてエンジンに送る値
};
```

`usiPosition(ply)` は開始局面と ply 手目までの手を `UsiPosition::fromMoves()` で `UsiPosition`（`src/core/usiposition.h`）にする（手順が無い・指せない手があれば空）。
`UsiPosition` は開始局面・指し手の列（position コマンドの moves）・指した後の局面（`position()`）・局面に至った直前の手（`lastMove()`）を持つ値で、
`command()` が平手なら `position startpos moves ...`、それ以外は `position sfen ... moves ...` を返す。kifu 層の `RecordLine` が作るので、engine 層ではなく core 層に置く。

position コマンド・局面の文字列の読み方は `UsiPosition::split(text)` だけが決める。返す `Words` は開始局面 `start`（`startpos` は平手の SFEN。ほかは書かれた SFEN の3つか4つの欄）と、その後の語 `moves`（指し手として読めるかは確かめない）。`position`・`sfen`・`moves` は省け、`position`・`sfen`・`startpos`・`moves` は大文字と小文字を区別しない。手数の欄は数字だけのときに限り、省かれていれば `Words::completeStart()` が手数 1 を補う。これを使うのは次の4つである。

| 使う側 | 読み方 |
|-------|-------|
| `UsiPosition::parse()`（`SfenUtils::positionFromSfenLike()` も） | 開始局面を読み、後の語を指し手として順に指す。読めない・指せなければ `nullopt` |
| `UsiPosition::sfenOf()` | 開始局面の SFEN だけを返す（指し手を含む・分けられない文字列はそのまま）。SFEN の検査（`SfenValidator`）・定跡の手数・対局の開始局面などが使う |
| `UsiToSfenConverter::parse()` | 棋譜の USI 形式。後の語のうち終局のコード（`resign` など）で止め、指し手として読めない語は警告して飛ばす |
| `KifuLoader::loadPositionFromSfen()` | `parse()` で局面を確かめ、棋譜の開始局面と同じ規則（`KifuLoadParser::startPositionProblem()`）に合えば開始局面にする（読めない・合わなければ棋譜を置き換えない） |

| 取り出し方 | 中身 |
|---------|------|
| `KifuNavigationState::currentRecordLine()` | 表示中の手順（選んでいる分岐。対局中はライブの手も含む） |
| `KifuBranchTree::mainRecordLine()` | 本譜の手順 |
| `KifuBranchTree::toRecordLine(nodes, currentPly)` | 任意のノード列（static） |
| `KifuBranchTree::exportLine(lineIndex)` | ライン（終局行と開始局面のコメント・しおりを含む。書き出し・CLI 用。CLI の棋譜変換の本譜は `exportLine(0)`） |
| `MatchCoordinator::record()` | ローカル対局で指した手順 |
| `CsaGameCoordinator::record()` | 通信対局で指した手順（`LiveMatchDriver::record()`） |

棋譜の正本は分岐ツリーとそのカーソル（8.10）である。対局を始めるときは表示中の手順を `MatchStartOptions::recordLine` で司令塔に渡し、司令塔はその `currentPly` までを対局の手順にする（[指し手データ・棋譜データ構造](move-and-record-data-structures.md) の 4.4）。

#### KifuBranchTree の主要API

| カテゴリ | メソッド | 説明 |
|---------|---------|------|
| 構築 | `clear()` / `setRootSfen(sfen)` | ツリーを空にする／開始局面だけのツリーに作り直す（`reset`） |
| 構築 | `addRecord(parent, entry)` | 棋譜の1行（指した手か終局）のノードを parent の子の末尾に追加（`nodeAppended`）。本体のコードが手を足す唯一の入口（取り込み・対局・盤上の変化） |
| 構築 | `removeLeaf(node)` | 葉ノードの削除（葉に限った `removeSubtree()`。`subtreeRemoved`） |
| 構築 | `beginBatchUpdate()` / `endBatchUpdate()` | 一括更新の間は変更の知らせを遅らせ、最も外側の `endBatchUpdate()` で順に出す（作り直しを含めば `reset` 1回） |
| 検索 | `nodeAt(nodeId)` | IDで O(1) 検索 |
| 検索 | `findMatchingChild(parent, entry)` | 同じ手の子ノード（指し直しで再利用する） |
| ライン | `mainLine()` | 本譜のノード列を取得 |
| ライン | `pathToNode(node)` | ルートから指定ノードまでの経路 |
| ライン | `allLines()` | 全 `BranchLine` のリスト |
| ライン | `mainRecordLine()` | 本譜の手順（`RecordLine`、終局行を除く） |
| ライン | `toRecordLine(nodes, currentPly)` | ノード列を `RecordLine` にする（static） |
| ライン | `exportLine(lineIndex)` | ラインを `RecordLine` にする（終局行と開始局面のコメント・しおりを含む） |
| 分岐の編集 | `moveChild(child, index)` / `promoteToMainLine(node)` / `removeSubtree(node)` | 分岐の並べ替え・本譜にする・削除（`childrenReordered`・`subtreeRemoved`。利用者の操作と、待ったの後の並べ替え（`LiveGameSession`）） |
| 変更の版 | `revision()` | 構造変更のたびに増える値。棋譜の文書（`KifuDocument`）が保存した時点と比べて未保存かを決め、表示中の手（`KifuNavigationState`）が同じ構造をもう知らせたかを見るのに使う |

#### シグナル

| シグナル | 発火タイミング |
|---------|--------------|
| `nodeAppended(int parentId, int nodeId)` | 手 nodeId を parentId の子の末尾に足した（`addRecord`） |
| `childrenReordered(int parentId)` | parentId の子の並びを変えた（`moveChild`。`promoteToMainLine` では並びを変えた親のうち最もルートに近いもの。ライン番号が変わる） |
| `subtreeRemoved(int parentId, int nodeId)` | parentId の子 nodeId とその子孫を消した（`removeSubtree`・`removeLeaf`） |
| `reset()` | ツリーを作り直した（`clear`・`setRootSfen`、作り直しを含む一括更新） |

構造の変更はどれも、変わった所をノード ID で知らせる（ノード ID は同じツリーの寿命中は使い回さない）。知らせを出さない変更の関数は無い。一括更新の中の変更は `endBatchUpdate()` まで遅らせて起きた順に出し、作り直しを含むときは `reset()` を1回だけ出す。手の表記・コメント・しおりの変更は構造の変更ではなく、棋譜の文書（`KifuDocument::commentChanged` など）が知らせる。

受け手は必要なシグナルだけをつなぐ。表示中の手（`KifuNavigationState`）は4つすべてを受けて、手が消えていれば開始局面へ戻り、`changed()` を出す。分岐ツリーの図（`BranchTreeView`）は、`nodeAppended` で手順の末尾に1手足しただけならその手だけを描き足し、ほか（新しい変化・並べ替え・削除・作り直し）は作り直す。棋譜欄の分岐の印は `KifuDisplayPresenter` が4つを受けて描き直す。`LiveGameSession` は `subtreeRemoved`・`reset` だけを受けて、対局を始めた手が消えたら記録をやめる。`LocalGameUiController` は4つを受けて、中断した対局を再開できなくする（`discardInterruptedGame()`）。

テストで指し手を直接足す・本譜の N 手目や局面で手を探すときは、`tests/branchtree_test_util.h` の `TestTree::addMove()`・`addTerminalMove()`・`findByPlyOnMainLine()`・`findBySfen()` を使う（本体の `KifuBranchTree` には無い）。

### 8.3 KifuBranchTreeBuilder — ツリー構築

**ソース**: `src/kifu/kifubranchtreebuilder.h/.cpp`

フォーマット変換器のパース結果（`KifParseResult`）から `KifuBranchTree` を構築する静的ビルダークラスである。コンストラクタは private で、全メソッドが static。

#### 構築フロー

```
buildFromKifParseResult(tree, result, startSfen)
  │
  ├── 各変化の分岐元を検証                … variation.parentVariation が先に書かれた手順で、
  │                                       result.branchPoint(...) がその手順の分岐の手の前まで届くこと
  │                                       （不正なら false を返し、既存のツリーを変えない）
  ├── tree->beginBatchUpdate()
  ├── tree->clear()、tree->setRootSfen(startSfen)
  ├── addKifLineToTree(tree, mainline, {root})
  │     └── 本譜の各行を addRecord() で追加（開始局面のコメント・しおりはルートへ）
  ├── for each variation:
  │     ├── 分岐元の手順（本譜か先に追加した変化）の経路の先頭 startPly 個を取る
  │     │     （最後のノードが分岐点）
  │     └── addKifLineToTree(tree, variation.line, 経路)
  └── tree->endBatchUpdate()            … 作り直しを含むので reset を1回だけ発火
```

変化の親子関係はパース時に `KifVariation::parentVariation`（-1 は本譜、それ以外は先に定義された変化の番号）として持つため、ビルダーは手数や局面から分岐点を探し直さない。

### 8.4 KifParseTypes — 読み込み結果の型

**ソース**: `src/kifu/model/kifparsetypes.h`

フォーマット変換器が棋譜をパースした結果を格納する構造体群。手順は `RecordLine`（8.2。棋譜の1行 `RecordEntry` の並び）で持ち、局面列・指し手列・表示の表記は必要なときに行から作る。変化は分岐元（`KifBranchPoint`）と一緒に `addVariation()` で足す。棋譜の1行を文字列で持つ別の型は無い（棋譜欄の行そのものは、分岐ツリーのノードを行とする `KifuRecordListModel` が持つ）。

#### KifParseResult / KifVariation / KifBranchPoint

```cpp
struct KifVariation {
    int startPly = 1;            // 変化開始手数（「変化：65手」なら 65）
    RecordLine line;             // 変化の手順（line.startPly == startPly）
    int parentVariation = -1;    // 分岐元の手順。-1 は本譜、それ以外は variations の先行要素
};

struct KifBranchPoint {
    int parentVariation = -1;              // 分岐元の手順。-1 は本譜
    int startPly = 1;                      // 変化の最初の手の手数
    QString sfen;                          // 変化の最初の手を指す前の局面
    std::optional<UsiMove> previousMove;   // その局面に至った手（「同」の解決用。開始局面なら nullopt）
};

struct KifParseResult {
    RecordLine mainline;             // 本譜
    QList<KifVariation> variations;  // 変化リスト（書かれた順）

    const RecordLine& lineAt(int variation) const;                            // 手順（-1 は本譜）
    std::optional<KifBranchPoint> branchPoint(int parent, int startPly) const; // 手順 parent の startPly 手目の前の分岐元
    std::optional<KifBranchPoint> latestBranchPoint(int startPly) const;      // 「変化：N手」の分岐元（KIF・KI2・USEN）
    int firstPlyOf(int variation) const;                                      // 手順の最初の手の手数
    void addVariation(const KifBranchPoint& from, RecordLine line);           // 変化を足す
};
```

本譜の開始局面のコメント・しおりは `RecordLine::openingComment`・`openingBookmark` に入る。

#### KifuParseOutcome — 1回の解析の結果

形式ごとの `parse()` が返す値。棋譜・開始局面・手合割の名前・対局情報・警告を同じ解析で作る。`KifuLoadParser::parseContent()` がこれを `KifuLoadResult` に写す。

```cpp
struct KifuParseOutcome {
    bool success = false;
    KifParseResult record;
    QString initialSfen;               // 開始局面（record.mainline.startSfen と同じ）
    QList<KifGameInfoItem> gameInfo;   // 対局情報（書かれた順）
    QString warning;                   // 警告（失敗したときは理由）
    QString positionOnly;              // 指し手のない局面だけの棋譜（USI・SFEN・BOD）の局面
};
```

#### ParseOptions / ParseReport — 読めない手の扱い

読めない手（表記が解釈できない・局面に合わない）・指せない手・パスをどう扱うかは、全形式で `ParseOptions` の1か所で決める。

| `ParseOptions::UnreadableMove` | 動き |
|------|------|
| `TruncateLine`（既定） | その手の手前で手順を打ち切り、警告に「何手目まで読んだか」を書いて読み込みを続ける |
| `FailRecord` | 棋譜全体を読めなかったことにする |

変換器は読み込み中に `ParseReport` を持ち、警告は `warn()`、読めない手は `rejectMove(ply, reason)`、パスは `rejectPass(format, ply)`、棋譜全体の失敗は `fail()` で記録する。`rejectMove()` は方針に従って、打ち切るなら警告に `truncationNotice(ply)`（`The record was read up to move N.`）を足して `true`、棋譜全体を失敗にしたなら `false` を返す。

#### KifGameInfoItem — 対局情報の1項目

**ソース**: `src/kifu/model/kifparsetypes.h`

棋譜ヘッダーの1項目（`key` 例: `"開始日時"`、`value` 例: `"2025/03/02 09:00"`）。形式ごとの `parse()` が `KifuParseOutcome::gameInfo` に入れ、棋譜の文書の対局情報（8.5）と棋譜出力（8.9 の `KifuExportMetadata::gameInfoItems`）で使う。

### 8.5 KifuDocument — 開いている棋譜の文書

**ソース**: `src/kifu/kifudocument.h/.cpp`

開いている棋譜の文書（`QObject`）。書き出しと保存に使う情報をまとめて持つ。

| 持つもの | 内容 |
|---------|------|
| 分岐ツリー | 棋譜の正本（`tree()`）。オブジェクトは合成ルートが作って持ち、文書は非所有のポインタで受け取って中身を置き換える |
| 対局情報 | ヘッダー（`header()`。`QList<KifGameInfoItem>`）。対局情報欄（`GameInfoPane`）はこれを編集する画面 |
| 対局者 | 最後に始めた対局の対局者（`players()`。`MatchPlayers`）。対局の持ち時間と開始・終了の日時は対局情報にだけ書き、別には持たない |
| ファイルの紐づけ | 上書き保存先（`filePath()`）と、保存した時点の状態 |

合成ルートは、共有の土台 `AppCoreServices` で起動時に1つ作る（分岐ツリーは文書が持つ）。

#### 置き換えの操作

新規・読み込み・局面の反映は、文書の中身を丸ごと置き換える。置き換えると前の棋譜の対局者・持ち時間・上書き保存先は消え、置き換えた内容を変更なしとする。前の対局の情報が読み込んだ棋譜に混ざることはない。

| メソッド | 使う場面 | 対局情報 |
|---------|---------|---------|
| `startNew(sfen, keepHeader = false)` | 新規・局面編集・連続対局の次局・通信対局の開始（`SessionResetCoordinator::resetToNewRecord()`） | 既定の項目（`defaultHeader()`。対局者は「先手」「後手」）。`keepHeader` なら今の対局情報を残す（通信対局の開始） |
| `replaceWithRecord(record, startSfen, header)` | 棋譜の読み込み（`KifuLoader`）。分岐元が不正ならツリーを変えずに false | 読んだ対局情報 |
| `replaceWithPosition(sfen)` | SFEN・BOD・指し手のない USI の読み込み、局面集から反映した局面 | 空 |

置き換えるたびに `headerReset(items, beforeMatchStart)` と `playersChanged()` を出す。

#### 対局の記録

| メソッド | 呼ぶ側 | 内容 |
|---------|-------|------|
| `beginMatch(players, timeControl, continuesRecord)` | `MatchRecordSession::beginRecordFrom()`（ローカル対局の `LocalGameUiController::startGame()`・司令塔が呼ぶ `beginRecord()`） | 対局者を記録する。対局情報を対局日・開始日時（今）・対局者・手合割・持ち時間で作り直す（棋戦・場所・備考など利用者が入力した項目は残す）。読み込んだ棋譜の途中から続ける対局（`continuesRecord`）では、棋譜の対局情報を残して対局者名だけを書き換える |
| `recordMatchEnd()` | `MatchRecordSession::finishRecord()`（ローカル対局・通信対局・P2P対局の司令塔が終局で呼ぶ） | 終了日時（今）を対局情報に書く |
| `clearMatchEnd()` | `LocalGameUiController::resumeInterruptedGame()` | 終了日時を消す（中断した対局を再開した） |

対局が書く値（終了日時・続けた対局の対局者名）は `headerValueSet(key, value)` で知らせ、保存した時点の内容にも書くので未保存に数えない。利用者が対局情報を編集していなければ、`beginMatch()` で作り直した対局情報も変更に数えない。

#### 対局情報

- 画面で入力中の編集（対局情報欄のセル・コメント欄の未更新の本文）は、文書ではなく ui 層の `PendingDocumentEditors`（`src/ui/controllers/pendingdocumenteditors.h`。合成ルートが値メンバ `m_pendingEditors` として持つ）が受け持つ（kifu 層から ui 層へのフックを持たない）。合成ルートが `add(owner, commit, hasPending)` で `GameInfoPane`（`commitPendingEditor`・`hasPendingEditor`）と `CommentController`（`commitPendingComment`・`hasPendingComment`）を1つずつ足す。保存・書き出し・コピー・対局の開始の前に `commitAll()` で確定し（`KifuFileController`・`KifuClipboardController`・`MatchRecordSession`・`SessionResetCoordinator`）、未保存かの確認（`KifuFileController::hasUnsavedChanges()`）は `isModified()` に `hasPendingEdits()` を合わせる。`isModified()` と `header()` は文書の値だけを読み、未確定の編集を確定しない
- `editHeader(items)` は利用者が対局情報欄で編集した内容を受け取る（`GameInfoPane::gameInfoEdited` から）
- `headerPlayerName(side)` は対局情報の対局者名（先手・後手。駒落ちは下手・上手。なければ省略名）。対局していないときの盤と読み筋盤の対局者名（`PlayerInfoPresenter::boardName()`）と棋譜解析の対局者名（`KifuAnalysisController`）に使う
- `usesHandicapNames()` は対局者を下手・上手と呼ぶか（駒落ちで、対局情報の見出しが下手・上手のとき）。司令塔の終局の知らせと入玉宣言の判定（`MatchCoordinator::usesHandicapNames()`）・利用者の入玉宣言の確認（`MatchCommandController`。どの対局でも共通）・BOD のコピーが使う

#### 未保存の判定

`isModified()` は変更のたびに印を付けず、次のどれかで未保存とする。

1. ツリーの `revision()` が、保存（読み込み）した時点と違う（対局の手・待機中に盤で指した変化・分岐の編集はツリーを変える）
2. コメント・しおりの変更の回数が、保存した時点と違う
3. 対局情報が、保存した時点と違う
4. ファイルにない内容を読み込んだ（`markUnsavedContent()`。貼り付けた棋譜・自動化 API で反映した局面）

`markSaved(path)` は保存したとき・ファイルから読み込んだときに呼び、今の内容を保存した時点にして `saved()` を出す。保存形式を拡張子で決められるファイル（`KifuSaveFile::hasKnownSaveExtension()`）だけを上書き保存先にする（それ以外は「上書き保存」で名前を付けて保存へ誘導する）。

#### コメント・しおり

```
CommentController::onCommentUpdated(moveIndex, comment)  ← コメント欄（CommentEditorPanel）の更新
  │   コメント欄が編集しているのは表示中の手（KifuNavigationState::currentNode()）
  ▼
KifuDocument::setComment(node, comment)
  │
  ├── 内容が変わらなければ何もしない
  ├── ノードの行のコメントを書き換える（ノードの行を書き換えられるのは文書とツリーだけ）
  └── コメントの変更の回数を増やして（未保存になる）commentChanged(nodeId, comment)
        ├── KifuRecordListModel::refreshNode（合成ルートが接続）… 棋譜欄の該当行を更新
        └── CommentController::showCurrentComment … コメント欄の本文と手数を更新
```

しおり（`setBookmark()` → `bookmarkChanged`）も同じ流れで、棋譜欄の該当行を更新する。

#### シグナルと画面とのつなぎ

`RecordModule::wireInternal()`（`src/app/modules/recordmodule.cpp`）がつなぐ。対局情報欄（`GameInfoPane`）は文書の対局情報を編集する画面で、対局情報を自分では作らない。

| シグナル | つなぎ先 | 内容 |
|---------|---------|------|
| `headerReset(items, beforeMatchStart)` | `GameInfoPane::setGameInfo`・`PlayerInfoPresenter`（盤の対局者名） | 対局情報を置き換えた（`beforeMatchStart` なら対局を始める前の案内を出す） |
| `headerValueSet(key, value)` | `GameInfoPane::updateGameInfoValue` | 対局情報に自動で値を書いた（終了日時など） |
| `headerEdited()` | `PlayerInfoPresenter`（盤の対局者名） | 対局情報欄で対局情報を書き換えた（対局していなければ盤の対局者名を合わせる） |
| `playersChanged()` | `EngineDisplayPresenter`（自分でつなぐ。2つ目のエンジン欄・評価値グラフの系列名） | 対局者が変わった（対局の開始・棋譜の置き換え） |
| `commentChanged(nodeId, comment)` / `bookmarkChanged(nodeId, bookmark)` | `KifuRecordListModel::refreshNode`（コメントは `CommentController::showCurrentComment` も） | ノードのコメント・しおりが変わった |

逆向きに、`GameInfoPane::gameInfoEdited(items)` → `KifuDocument::editHeader` をつなぐ（表が変わるたびに文書へ入るので、未保存かは文書だけで決まる）。入力中の編集は ui 層の `PendingDocumentEditors`（`commitAll()`・`hasPendingEdits()`）に合成ルートが登録し、対局情報欄の入力中のセルとコメント欄の未更新の本文を、保存・書き出し・対局の開始の前に確定し、未保存に数える。

### 8.6 LiveGameSession — ライブ対局セッション

**ソース**: `src/kifu/livegamesession.h/.cpp`

進行中の対局（ローカル・通信）の手順を、分岐ツリーへ即時に書き、表示中の手（`KifuNavigationState`）を最新の手へ動かすセッション管理クラス。途中局面からの対局開始にも対応する。表示（棋譜欄・分岐・盤）は `KifuNavigationState::changed()` を受けた部品が合わせる。

#### commit/discard パターン

```
  startFromNode(branchPoint)          startFromRoot()
        │                                   │
        ▼                                   ▼
   ┌────────────────────────────────────────────┐
   │           m_active = true                  │
   │  ┌──────────────────────────────┐          │
   │  │ appendRecord(entry)          │ ← 繰返し │
   │  │ （終局の行も同じ経路）         │          │
   │  │ undoMoves(count)  … 待った    │          │
   │  └──────────────────────────────┘          │
   └────────────┬──────────────────┬────────────┘
                │                  │
         commit()             discard()
                │                  │
                ▼                  ▼
   ┌─────────────────┐  ┌──────────────────┐
   │対局を終える       │  │対局をやめる       │
   │足した手はツリーに │  │足した手はツリーに │
   │残る              │  │残る              │
   └─────────────────┘  └──────────────────┘
```

どちらもセッションの状態を戻して `activeChanged()` を出す。手は `appendRecord()` の時点でツリーに入っているので、`commit()` と `discard()` の違いは、`commit()` が最後の手のノードを返すことだけである。

#### 動作の詳細

1. **`startFromNode(branchPoint)`**: 途中局面から対局を開始。`branchPoint` が分岐の起点となる（`nullptr` なら開始局面。終局の行からは始められない。`canStartFrom()` で確かめる）
2. **`startFromRoot()`**: 開始局面から新規対局を開始
3. **`appendRecord(entry)`**: 棋譜の1行（`RecordEntry`）を履歴（`m_entries`）に記録しつつ、`KifuBranchTree::addRecord()` でツリーにも即座にノードを追加し、表示中の手をその行へ動かす（ツリーの更新とセッションの更新がそろってから通知が出るよう、一括更新で囲む）。同じ手の子が既にあれば `findMatchingChild()` で再利用し、重複した分岐を作らない。対局中は `MatchRecordSink` を実装する `MatchRecordSession::appendRecord()` から呼ばれる（ローカル対局・通信対局・P2P対局とも）
4. **終局の行**: 終局の `RecordEntry` を追加すると、以後 `canAddMove()` は `false` を返す
5. **`commit()`**: 対局を終える。最後の手のノードを返す（手が無ければ `nullptr`）
6. **`discard()`**: 対局をやめる。足した手はツリーに残る

#### 待った（undoMoves）

`undoMoves(count)` はセッションの履歴と現在位置（`m_liveParent`）を巻き戻すだけで、ツリーのノードは削除しない。取り消した手順は分岐として残る。
このセッションで追加した手順を取り消した場合は、その先頭ノードを `m_undoneNodeIds` に記録する。次に指した手（新規ノード・既存ノードの再利用・終局手のいずれも）が記録済みの兄弟より後ろにあれば、`appendRecord()` の一括更新の中で `KifuBranchTree::moveChild()` で前へ移す（`childrenReordered` は一括更新の終わりに届く）。
これにより、実際に指した手順が本譜側、取り消した手順が分岐側に並ぶ。以前の棋譜から再利用した手を取り消した場合は記録せず、以前の本譜の並びを保つ。
`canUndoMoves()` は対局開始位置（分岐起点・ルート）より前へは戻さない。

#### 途中局面からの分岐

`startFromNode(branchPoint)` で始めると、手順は分岐起点の子として追加される。起点の手数は `anchorPly()` が返す。棋譜の途中から続けた対局の情報は `setFirstMoveNote()` で、新しく作った最初の手のコメントに残す。消費時間の累計は `continuedTime()` で、棋譜上で同じ側が直前に指した手の累計に続ける。

#### 主要シグナル

| シグナル | 発火タイミング |
|---------|--------------|
| `activeChanged()` | 対局を始めた・終えた時 |

手の追加は、ツリーの `nodeAppended`（待ったの後の並べ替えでは `childrenReordered` も）と、表示中の手の `KifuNavigationState::changed()` で表示に伝わる。セッション自身は `subtreeRemoved`・`reset` だけを受け、対局を始めた手（`m_anchorNodeId`）がツリーから消えたら `discard()` する。

### 8.7 KifuLoader — 棋譜読み込みフロー

**ソース**: `src/kifu/kifuloader.h/.cpp`, `src/kifu/kifuloadparser.h/.cpp`, `src/kifu/kifuformat.h/.cpp`

棋譜ファイル・貼り付けたテキスト・SFEN の局面を読み、棋譜の文書（`KifuDocument`）を置き換える読み込み器（kifu 層。GUI に依存しない）。6つのファイル形式（KIF・KI2・CSA・JKF・USI・USEN）と、テキスト貼り付けによる自動判定読み込みに対応する。読む処理（`KifuLoadParser`）はワーカースレッドで行い、結果をメインスレッドで文書に載せる。コンストラクタで文書を受け取る（`KifuLoader(KifuDocument*)`）。

起動時に合成ルート（`MainWindowComposer`）が一度だけ作り（親は MainWindow）、以後のすべての読み込みに使う。`KifuFileController` は `Deps::loader` でポインタを受け取る。読み込み中に次の読み込みを始めると、前の読み込みは `KifuLoader` 自身が打ち切る（`CancelFlag`）。

#### 読み込みフロー

```
ユーザーがファイルを開く
  │
  ▼
loadFileAsync(filePath) / loadTextAsync(content)     ← KifuFileController から
  │   （同期版の loadFile / loadText / loadPositionFromSfen は自動化 API・テスト用。同じ applyLoadResult() を通る）
  ▼
KifuLoadParser::parseFile() / parseText()             ← 別スレッド（QtConcurrent::run）
  │   parseFile: ファイルを1回だけ読み（KifuTextDecoder::readAllTextAuto。文字コードは形式によらず BOM → 先頭の宣言 → 判別）、形式を KifuFormats::detectFile() で決める
  │   parseText: 形式を KifuFormats::detect() で判定
  │   → どちらも parseContent(content, format) が形式ごとの parse() を表（KifuFormatRegistry::codecFor()）から選んで呼ぶ
  │     （KIF・KI2 は KifTextParser、BOD は KifTextParser::parseBod()。結果の KifuParseOutcome を写す）
  │   → KifuLoadResult { format, startKind, gameInfo, record: KifParseResult（本譜 + 変化）, positionOnly, ... }
  ▼
onLoadFinished() → applyLoadResult(result)            ← メインスレッド
  │
  ├── 失敗 → errorOccurred(result.error)
  ├── positionOnly あり（SFEN・BOD・指し手のない USI）→ loadPositionFromSfen()
  │     └── KifuDocument::replaceWithPosition(sfen)（対局情報は空）
  └── applyRecord(result)
        ├── 指し手も局面図も無ければ errorOccurred
        └── KifuDocument::replaceWithRecord(record, initialSfen, gameInfo)
              ├── KifuBranchTreeBuilder::buildFromKifParseResult() でツリーを作り直す（変化の親子を先に検証）
              │     （beginBatchUpdate()/endBatchUpdate() で囲み、作り直しを含むので reset を1回だけ出す）
              └── 対局情報を読んだものにし、前の対局者・持ち時間・上書き保存先を消す（headerReset）
```

読み込みの結果は `loadFinished(bool)` で知らせる。上書き保存先と未保存の状態は `KifuFileController::finishLoad()` が決める（8.9）。

棋譜の正本は分岐ツリーで、読み込みは文書（分岐ツリーと対局情報）を作り直す。ツリーが変わると、表示中の手（`KifuNavigationState`）が開始局面へ戻って `changed()` を出し、棋譜欄・分岐候補・分岐ツリー・盤・コメント欄などは、それを受けて表示を作り直す（8.10）。対局情報は文書の `headerReset` で対局情報欄（`GameInfoPane::setGameInfo`）と盤の対局者名（`PlayerInfoPresenter`）に届く。対局の手順は、対局開始時に表示中の手順（`RecordLine`）から司令塔が作る（[対局開始フロー](game-start-flow.md)）。

#### テキスト貼り付け

`loadTextAsync(content)` / `loadText(content)` は `KifuLoadParser::parseText()` で、`KifuFormats::detect()`（`src/kifu/kifuformat.h`）により形式を自動判定し、適切な変換器にディスパッチする。SFEN・BOD は局面だけを読み込む（`positionOnly`）。

#### 分岐マーカー表示

棋譜欄の `KifuRecordListModel`（分岐ツリーのノードを行とするモデル。行は `setPath()` で表示中の手順のノード列に合わせる）が、行のノードに兄弟があるかで分岐の印を出す（`isBranchRow()`）。手順の行は `KifuDisplayPresenter` が `KifuNavigationState::changed()` を受けて合わせ、分岐の印はツリーの構造の変更（`nodeAppended`・`childrenReordered`・`subtreeRemoved`・`reset`）を受けて描き直す（`refreshBranchMarks()`）。

### 8.8 KifuSaveDialogs / KifuSaveFile — 保存

**ソース**: `src/dialogs/kifu/kifusavedialogs.h/.cpp`（ダイアログ）、`src/kifu/kifusavefile.h/.cpp`（保存形式と文字コードの判定・書き込み・既定のファイル名）、`src/kifu/kifufilefilter.h/.cpp`（保存ダイアログの絞り込み）

保存は、ダイアログを出す部分（dialogs 層）と、ファイルに書く部分（kifu 層）に分かれている。ファイルに書く部分はダイアログを出さないので、GUI・自動化 API・CLI で共通に使う。

#### KifuSaveDialogs

棋譜の保存ダイアログと未保存の確認を担当する、静的な関数だけのクラス（翻訳の文脈は `KifuSaveDialogs`）。未保存の確認の見た目（「保存」「破棄」「キャンセル」）は定跡の未保存の確認と同じ `UnsavedChangesPrompt::ask()`（widgets）で出す。

| 関数 | 説明 |
|------|------|
| `saveViaDialog(parent, generateLines, defaultFileName, lossOf, outError)` | 保存ダイアログを出し、KIF（UTF-8 `.kifu`・Shift_JIS `.kif`）・KI2（`.ki2u`・`.ki2`）・CSA・JKF・USEN・USI のどれかで保存する。絞り込みは拡張子の表から作る（`KifuFileFilter::forSaving()`。拡張子を書かなければ選んだ絞り込みの拡張子を付ける `pathForSaving()`）。形式と文字コードは選んだパスの拡張子で決まり、決まってから `generateLines(format, encoding)` でその形式の行だけを作る。選んだ形式で失うもの（`lossOf(format)`。`KifuFileController` は写しの `KifuRecordSnapshot::lossIn` を渡す）があれば、失うものを並べて続けるか確認する |
| `lostItemsText(loss)` / `formatName(format)` | 失うものの一覧の文（「分岐、消費時間、コメント、しおり、終局理由（詰み）、対局情報（棋戦・備考）」。対局情報の見出しは8つまでで、残りは件数）と、知らせに書く形式の名前（"KI2" など）。保存の確認とコピーの知らせで共通 |
| `overwriteExisting(parent, path, generateLines, outError)` | 既存ファイルへの上書き保存（行の作り方は `saveViaDialog` と同じ） |
| `confirmDiscardUnsaved(parent, isDirty, save)` | 未保存の変更があるとき、保存・破棄・キャンセルを確認する（`isDirty` には `KifuDocument::isModified()` を渡す） |

`saveViaDialog` は保存に成功した場合にファイルパスを返し、キャンセルまたはエラーの場合は空文字を返す。最後に保存したフォルダは `GameSettings::lastKifuSaveDirectory` に記録する。

#### KifuSaveFile

保存形式と文字コードの判定・ファイルへの書き出し・既定のファイル名を担当する名前空間（ダイアログを出さない。GUI・自動化 API・CLI で共通）。形式と文字コードは、保存先の拡張子から形式の表（`KifuFormats::saveTargets()`）で決める。

- **`saveFormatForPath(path)`** / **`encodingForPath(path)`**: 拡張子から `KifuFormat`（Kif / Ki2 / Csa / Jkf / Usen / Usi。未知の拡張子は Kif）と文字コード `KifuEncoding`（`.kif`・`.ki2` は Shift_JIS、ほかは UTF-8）を決める
- **`hasKnownSaveExtension(path)`** / **`knownSaveExtensionsText()`**: 保存形式として認識できる拡張子か、その一覧の文（自動化 API の知らせに使う）
- **`write(path, generateLines, outError, allowUtf8)`**: 拡張子の形式と文字コードで `generateLines(format, encoding)` に行を作らせて書く（行の先頭の文字コードの宣言は、書き出しが渡された文字コードで書く。書いた後に置き換えない）。Shift_JIS への変換は1回だけ行い、表せない文字があれば `allowUtf8` に聞き、許されれば UTF-8 で行を作り直して書く
- **`writeLines(path, lines, encoding, outError)`**: 文字コードを指定して、作った行を書く（CLI の `convert-kifu --output-path`。形式は `--output-format` で、文字コードは出力先の拡張子で決めて変換に渡す）
- **`makeDefaultSaveFileName(blackName, whiteName, now, extension)`**: 対局者名と日時から既定のファイル名（`日時_先手_vs_後手.拡張子`。名前が無ければ `日時_Session.拡張子`）を作る。GUI では対局情報の対局者名（`KifuDocument::headerPlayerName()`。駒落ちは下手・上手）を渡すので、読み込んだ・貼り付けた棋譜も対局者名の付いた名前になる。対局した棋譜は対局情報に対局者が入る
- **`charactersNotInShiftJis(text)`**: Shift_JIS で表せない文字を返す

### 8.9 KifuExport / KifuFileController — 書き出しとファイルの操作

**ソース**: `src/kifu/kifuexport.h/.cpp`、`src/kifu/model/kifuexportmetadata.h`、`src/kifu/model/gameinfo.h/.cpp`、`src/ui/controllers/kifufilecontroller.h/.cpp`

#### KifuExport — 形式ごとの書き出しの表

棋譜を形式ごとの行にする名前空間（kifu 層）。書き出しは「分岐ツリーと書き出しの文脈から行を返す関数」を形式ごとに並べた表で選ぶ。GUI の保存・コピー（`KifuFileController`）、自動化 API の `kifu.get`、CLI の変換（`KifuConversionService`）が同じ表を使う。

| 関数 | 説明 |
|------|------|
| `metadataOf(document)` | 文書の書き出しの文脈（`KifuExportMetadata`：対局情報・開始局面・文字コード） |
| `lines(tree, metadata, format)` | `format` の行。表の関数を呼ぶ。KIF・KI2・CSA の先頭行の文字コードの宣言は `metadata.encoding` |
| `lines(document, format, encoding)` | 文書を `format` の行にする（`encoding` は既定で UTF-8。保存では保存先の文字コードを渡す） |
| `capabilities(format)` / `writesVariations(format)` / `writesTerminal(format, type)` | 形式の書き出しが書けるもの（`Capabilities`（`KifuFormats::ExportCapabilities` の別名）：変化・消費時間・コメント・しおり）と、終局の行を書けるか（CSA・USI・USEN は符号の表 `TerminalCodes`、KIF・KI2・JKF は全部。USEN は投了 `r`・時間切れ `t`・中断 `p`・持将棋 `j` だけで、千日手・連続王手の千日手・反則は書けない）。形式ごとに書けるものの知識はここだけ |
| `lossIn(tree, gameInfo, format)` / `lossIn(document, format)` | 棋譜を `format` で書くと失うもの（`Loss`）。対局情報は、値のある項目のうち形式に書く場所のないもの（各 Exporter の `lostGameInfo`。書き出しと同じ表で決める）。変化を書けない形式は本譜だけを見る。消費時間は `RecordTime::isRecorded()`（0 秒は消費時間のない形式を読んだ手の埋め草なので数えない）。保存の確認（`KifuSaveDialogs::saveViaDialog`）とコピーの知らせ（`KifuClipboardController::copyRecord`）・CLI と自動化 API の `lost` が使う |

表の関数は各 Exporter（`src/kifu/formats/`）の `static QStringList exportLines(const KifuBranchTree&, const KifuExportMetadata&)`。

| Exporter | 形式 | 分岐 | 消費時間 | コメント | しおり | 備考 |
|---------|------|------|---------|---------|-------|------|
| `KifExporter` | KIF | あり | あり | あり | あり | 日本将棋連盟標準形式。SFEN・BOD を指定したときもこれ（棋譜を書けないため） |
| `Ki2Exporter` | KI2 | あり | なし | あり | あり | 移動元座標省略形式 |
| `CsaExporter` | CSA | なし | あり | あり | なし | コンピュータ将棋協会形式。本譜のみ |
| `JkfExporter` | JKF | あり | あり | あり | なし | JSON棋譜フォーマット |
| `UsenExporter` | USEN | あり | なし | なし | なし | URLセーフ短縮形式 |
| `UsiExporter` | USI | なし | なし | なし | なし | position コマンド文字列。本譜のみ（`KifuBranchTree::mainRecordLine().usiMoves()`）。文字列は `UsiPosition::commandFor(startSfen, moves)`（`UsiPosition::command()` と共有） |

分岐・消費時間・コメント・しおりの列は `KifuExport::capabilities()` の表と同じ（`tst_kifu_conversion_service` の `capabilitiesMatchWhatTheExportersWrite` が、書いて読み直して確かめる）。

形式をまたいで共有する部品:

| 部品 | 使う側 | 内容 |
|------|--------|------|
| `KifExporter::appendHeaderLines(ctx, out, HeaderOptions)` | KIF・KI2 | 先頭（文字コード宣言・対局情報・平手でない開始局面の盤面図）。KI2 は `HeaderOptions::consumedTime = false` で消費時間を書かない。戻り値は駒落ちの呼び方（下手・上手）で書くか |
| `KifuNodeReplay`（`kifunodereplay.h`） | KI2・JKF | 手順のノードを指す前の局面と一緒にたどる。`board()`・`mover()`・`previousTo()`（「同」の判定）を読んで書き、`advance(node)` で進める。指せない手はノードの SFEN から局面を取り直す。変化は `branchFrom(parent)` の写しでたどる |
| `UsenCodec`（`usencodec.h`） | USEN の読み込み・書き出し | 指し手の3文字と `UsiMove`（`encodeMove`・`decodeMove`）・開始局面（`encodePosition`・`decodePosition`）・手順（`decodeLine`・`decodeLines`。"~" で1回だけ分けて、本譜と変化を `UsenLine{offset, moves, terminal}` にする） |
| `UsiPosition::commandFor(startSfen, moves)` | USI | 開始局面が空か平手なら `position startpos`、それ以外は `position sfen ...` |

#### KifuExportMetadata — 書き出しの文脈

UIウィジェットへの参照を含まない値。対局情報は書かれたとおりに書き、日時・持ち時間・対局者を作り出さない（CSA の `N+`・`N-`・`$START_TIME`・`$TIME` も対局情報の対局者・開始日時・持ち時間から書く。対局の記録からは足さない）。

```cpp
struct KifuExportMetadata {
    QList<KifGameInfoItem> gameInfoItems;  // 対局情報
    QString startSfen;                     // 開始局面SFEN
};
```

GUI では `KifuExport::metadataOf()` が書き出すたびに文書（対局情報・分岐ツリーの開始局面）から組み立てる。CLI の変換は読み込んだ棋譜の対局情報と開始局面から作る。

#### GameInfo — 対局情報の規則

対局情報は KIF の見出し（`GameInfoKeys`）と値の並びで、ファイルに書く語のまま持つ（画面では `KifuPresentation::infoKey`・`infoValue` が訳す）。見出しの判定と手合割の値は名前空間 `GameInfo`（`gameinfo.h`）だけで決め、棋譜の文書・書き出し（KIF・KI2・CSA）・対局情報の表（`GameInfoEditModel`）・対局（`MatchRecordSession`）・自動化 API が使う。

| 関数 | 説明 |
|------|------|
| `handicapLabel(startSfen)` | 手合割の値。平手・駒落ちの初期配置（`Handicaps::ofStart`。盤・持ち駒・手番で決め、手数は見ない）は手合割の名前、それ以外は「その他」 |
| `isHandicap(startSfen)` | 駒落ちの初期配置か（平手・その他は false） |
| `playerKey(side, handicapNames)` | 対局者の見出し（先手・後手、駒落ちは下手・上手） |
| `playerSide(key)` | 見出しが対局者（先手・後手・下手・上手）なら、その側 |
| `playerName(header, side)` | 対局者名（先手・後手か下手・上手、なければ省略名） |
| `usesHandicapNames(header, startSfen)` | 下手・上手と呼ぶか（見出しの呼び方に合わせ、見出しに対局者がなければ開始局面の手合割） |

持ち時間の値は `TimeControlText`（`timecontroltext.h`）が書き、読む（`mm:ss+秒`・`mm:ss+秒秒加算`・先後で違えば「先手 … / 後手 …」。時間制限のない対局は `kUnlimited`（「無制限」）で、`parse()` は `Parsed::unlimited` を立てる。CSA は `$TIME` を書かない）。平手かどうかは core の `Handicaps::isHirate(position)`・`isHirate(startSfen)` で判定する（USI の `position startpos` にするかだけは、手数1の平手と同じかで決める）。

#### KifuFileController — 開く・保存・貼り付け・コピー

開いている棋譜の文書（`KifuDocument`）とファイルをつなぐ ui 層のクラス。読み込み（ファイル・貼り付け・局面）と保存（名前を付けて・上書き・自動）と、棋譜・局面のクリップボードへのコピーを受け持つ。メニュー項目は `RecordModule::wireMenuActions()` がつなぐ（クリップボードへのコピーは `KifuClipboardController`）。

```cpp
struct Deps {
    QWidget* parentWidget;                          // ダイアログの親（必須）
    KifuDocument* document;                         // 開いている棋譜（必須）
    KifuLoader* loader;           // 読み込み（全部の読み込みで1つを使い回す。必須）
    const ShogiBoard* board;                         // 盤（局面のコピー。必須）
    const KifuNavigationState* navState;            // 表示中の手（局面のコピー・現在の手までのコピー。必須）
    const AppActivityState* activity;               // 動作状態（棋譜を置き換えてよいかの判定。必須）
};
```

対局者・上書き保存先・開始局面は値を写さず、そのつど文書から読む。既定の保存ファイル名は文書の対局者（`KifuDocument::players()`）と日時から作る。

| カテゴリ | メソッド | 説明 |
|---------|---------|------|
| 読み込み | `chooseAndLoadKifuFile()` | ファイルを選び、未保存の確認をしてから非同期に読む（進捗ダイアログ） |
| 読み込み | `pasteKifuFromClipboard()` / `onKifuPasteImportRequested(content)` | 貼り付けダイアログを開く／取り込む |
| 読み込み | `onSfenCollectionPositionSelected(sfen)` | SFEN局面集で選んだ局面を反映する |
| 読み込み | `loadKifuFile(path)` / `loadKifuText(content)` / `applySfenPosition(sfen)` | 自動化 API 用（ダイアログなし・同期） |
| 保存 | `saveKifuToFile()` | 名前を付けて保存（`KifuSaveDialogs::saveViaDialog()`） |
| 保存 | `overwriteKifuFile()` | 上書き保存（上書き保存先が無ければ名前を付けて保存） |
| 保存 | `autoSaveKifu(dir, extension)` | 対局の終局時の自動保存（ローカル対局・通信対局とも、司令塔が終局で呼ぶ `MatchRecordSession::finishRecord()` から。同じ名前があれば連番を付ける） |
| 保存 | `saveKifuToPath(path, errorText)` | ダイアログを出さずに保存（自動化 API 用） |
| 確認 | `confirmDiscardUnsaved()` / `hasUnsavedChanges()` | 未保存の確認（`KifuDocument::isModified()`） |
| 出力 | `exportLines(format)` | `KifuExport::lines(*document, format)`（ファイルに書かない） |
| クリップボード | `copyKifToClipboard()` / `copyKi2ToClipboard()` / `copyCsaToClipboard()` / `copyJkfToClipboard()` / `copyUsenToClipboard()` / `copyUsiToClipboard()` | 棋譜全体を各形式でコピー（CSA・USI は本譜のみ） |
| クリップボード | `copyUsiCurrentToClipboard()` | USI形式（表示中の手順の現在の手まで）でコピー |
| クリップボード | `copySfenToClipboard()` / `copyBodToClipboard()` | 盤の局面を SFEN・BOD でコピー（BOD の下手・上手は `KifuDocument::usesHandicapNames()`） |

保存は、始めたときの棋譜の写し `KifuRecordSnapshot`（`src/kifu/kifurecordsnapshot.h/.cpp`。分岐ツリーの写し `KifuBranchTree::clone()` と対局情報。`lines()`・`lossIn()`）から書く。保存先・失うものの確認を出している間もイベントは進み、通信対局の次の局が始まると文書は新しい対局の棋譜に替わるため。替わったかは、置き換えのたびに増える `KifuDocument::generation()` を比べて決め、替わっていれば、保存した印を新しい棋譜に付けない（保存したことだけを知らせる）。

別の棋譜に替える入口（開く・貼り付け・局面集・最近開いた棋譜）は `prepareToReplaceRecord()` を通り、確認の前と後の2回、替えてよい状態か（`OperationPolicy::canReplaceRecord()`）を確かめる。`confirmDiscardUnsaved()` は、確認の間に別の棋譜に替わっていれば、答えによらず false を返す（「破棄」は前の棋譜についての答えで、始まったばかりの対局を捨ててよいという意味ではない）。

保存の形式はどれも拡張子で決める（`KifuSaveFile::saveFormatForPath()`）。保存に成功すると `KifuDocument::markSaved(path)` で今の内容を保存した時点にする。

読み込みの後始末（上書き保存先と未保存の状態）は、ダイアログからの非同期の読み込み（`KifuLoader::loadFinished` → `onAsyncLoadFinished()`）も自動化 API の同期の読み込みも、1つの関数 `finishLoad(success, source, path)` で行う。読み込んだものの出どころ（`Source`）で後始末が決まる。

| `Source` | 読み込んだもの | 後始末 |
|---------|-------------|-------|
| `File` | 棋譜ファイル | `markSaved(path)`（上書き保存先にし、変更なしとする） |
| `Text` | 貼り付けた棋譜 | `markUnsavedContent()`（未保存。上書き保存先なし） |
| `Position` | 自動化 API で反映した局面 | `markUnsavedContent()` |
| `Collection` | 局面集から反映した局面 | 何もしない（局面集に残っているので変更なし。上書き保存先なし） |

自動化 API のテキストの読み込み（`loadKifuText()`）は `finishLoad()` を通らず、`markUnsavedContent()` だけを直接呼ぶ（貼り付けダイアログとステータスバーの知らせは出さない）。

ステータスバーに出す知らせは `statusMessage(message, timeout)` で通知し、合成ルートが `QStatusBar::showMessage` につなぐ。

### 8.10 KifuNavigationState — ナビゲーション状態

**ソース**: `src/kifu/kifunavigationstate.h/.cpp`

`KifuBranchTree` 上の現在位置（棋譜のカーソル）と、分岐点での選択履歴を管理するクラス。表示中の手数は `currentPly()` だけが持ち、MainWindow は手数の変数を持たない。現在の手・手数・手順（ライン）・分岐候補は、すべてノード ID から導き、写しを持たない。変わるたびに `changed()` を1回出す。

#### 状態管理

```
KifuNavigationState
  │
  ├── m_currentNodeId        … 現在表示中のノードID（参照時に解決）
  └── m_selectedChildIds     … QHash<parentNodeId, childNodeId>
                               分岐点ごとに最後に選んだ子を記憶
```

#### 表示中の手順

選んだ子を記憶した経路（`selectedPath()`）が表示中の手順になる。記憶はノード ID で持つので、兄弟を並べ替えても選択した手順を辿り、分岐点より前に戻っても維持される。現在の行番号（`currentLineIndex()`）はこの経路から表示のたびに求める。`resetToNode(node)` / `goToRoot()` で選択記憶を消去して移る。

#### 分岐選択の記憶

```
手順例:
  1. 3手目で2番目の子（分岐）を選択
     → setCurrentNode(node) が開始局面から node までの経路を記憶する
  2. 1手目に戻る（setCurrentNode）
     → 戻った先より先の選択は残る
  3. 「進む」で3手目に到達
     → nextNode(node) が、選んだ子（なければ最初の子）を返す
     → 自動的に同じ分岐を選択
```

`setCurrentNode(node, lineEnd)` は `lineEnd`（`node` の子孫）までの経路を記憶し、分岐の手順を指定して移るときに使う。

#### 主要メソッド

| カテゴリ | メソッド | 説明 |
|---------|---------|------|
| 位置 | `currentNode()` | 現在のノードを取得 |
| 位置 | `currentPly()` | 現在の手数（表示中の手数）を取得 |
| 位置 | `currentSfen()` | 現在位置のSFENを取得（終局の行は直前の局面） |
| 手順 | `selectedPath()` | 開始局面から、選んだ子をたどった手順の終わりまで |
| 手順 | `currentLineIndex()` | 表示中の手順の番号（`allLines()` の添字） |
| 手順 | `isOnMainLine()` | 表示中の手順が本譜か |
| 手順 | `currentRecordLine()` | 表示中の手順（`RecordLine`。8.2 を参照） |
| 手順 | `nextNode(node)` | `node` の次に進む手（選んだ子。なければ最初の子） |
| 分岐 | `branchCandidatesAtCurrent()` | 表示中の手と同じ親を持つ手（分岐候補） |
| 分岐 | `offersBackToMainLine()` | 分岐候補欄に「本譜へ戻る」を出すか |
| 変更 | `setCurrentNode(node)` / `setCurrentNode(node, lineEnd)` | 移って経路を記憶する |
| 変更 | `resetToNode(node)` / `goToRoot()` | 選択を忘れて移る |

`KifuNavigationState` は変わったときだけ `changed()` を1回出す（ツリーを作り直して表示中の手が無くなったときは開始局面へ戻る）。カーソルを動かすのは `KifuNavigationController`（`ui/controllers/`。ボタン・棋譜欄・分岐候補欄・分岐ツリー・評価値グラフからの移動。`goToPly()`・`goToNode()`・`goToPlyOnLine()` など）、`LiveGameSession`（対局中の最新手への追従）、`LocalGameUiController`（中断した対局の再開）、`BranchTreeEditController`（分岐の編集）などである。表示の更新は `changed()` を受けた部品が自分で行う。`KifuDisplayPresenter`（棋譜欄・分岐候補欄・分岐ツリー）、`BoardSyncController`（盤と手番）、`CommentController`（コメント欄）、`EvaluationGraphPresenter`（評価値グラフ）、`AnalysisSession`（検討の追従）、`JosekiWindowController`（定跡ウィンドウ）が接続している。

### 8.11 フォーマット変換器一覧

`src/kifu/formats/` に配置された変換器群は、各棋譜フォーマットのテキストを統一的なインターフェースで読み込む。変換器は**テキストを読むだけ**で、ファイルは `KifuLoadParser` が文字コードを判別して読んで渡す。

| クラス | 入力形式 | 概要 | 分岐対応 |
|--------|---------|------|---------|
| `KifTextParser::parseKif` | KIF (.kif, .kifu) | 日本将棋連盟標準形式。移動元座標付き指し手、消費時間、コメント、BOD盤面図を解析（`KifTextParser` で読む） | あり |
| `KifTextParser::parseKi2` | KI2 (.ki2) | 移動元座標省略形式。盤面状態を追跡し「右」「左」「直」等の修飾語から移動元を推測（`KifTextParser` で読む） | あり |
| `CsaToSfenConverter` | CSA (.csa) | コンピュータ将棋協会形式。PI/P1..P9による初期局面、`+`/`-` による指し手、`$` による対局情報を解析 | なし |
| `JkfToSfenConverter` | JKF (.jkf) | JSON棋譜フォーマット。`header` / `initial` / `moves` の3セクション構造。分岐は `forks` 配列で表現 | あり |
| `UsenToSfenConverter` | USEN (.usen) | URLセーフ短縮形式。base36エンコードされた指し手列（3文字=1手。符号表は `UsenCodec`）。`~(startPly).` で分岐区切り | あり |
| `UsiToSfenConverter` | USI (.usi) | USI position コマンド文字列。`startpos moves ...` または `sfen ... moves ...` 形式（語の分け方は `UsiPosition::split()`） | なし |

終局語は `TerminalCodes`（`formats/terminalcodes.h`）、手合割の名前と開始局面は `Handicaps`（`core/handicaps.h`）の表を共有する。

#### 共通API

変換器は形式ごとに1つの関数だけを持つ（いずれも `static`）:

```cpp
// 本譜＋全変化・開始局面・手合割の名前・対局情報・警告を1回の解析で作る
static KifuParseOutcome parse(QStringView text, const ParseOptions& options = {});
```

`KifuLoadParser::parseContent()` は形式ごとの読み書きの表（`KifuFormatRegistry::codecFor(format)`。形式ごとに読む関数 `parser`・書き出す関数 `exporter`・終局の行を書けるか `writesTerminal` の組 `Codec`）でこの `parse()` を選び、結果（8.4 の `KifuParseOutcome`）を `KifuLoadResult` に写す（貼り付けも同じ経路で、一時ファイルは作らない）。BOD（局面図だけのテキスト）は `KifTextParser::parseBod()` が読む。そのほかに公開している関数は、USEN の開始局面を読む `UsenToSfenConverter::initialSfenOf()` だけである（USEN の符号の復号は `UsenCodec::decodeLines()`・`decodePosition()` が受け持つ）。USEN は対局情報を持たない。指し手のない USI・SFEN は `UsiToSfenConverter::parse()` が局面を `positionOnly` に入れる。CSA の手合割の名前（「平手」「局面指定」）も CSA の変換器が決める。

形式ごとの部品:

| 形式 | 読む部品 |
|------|---------|
| KIF・KI2 | `KifTextParser`（行の分類・変化の区切り・コメント・しおり・開始局面）、`KifMoveGrammar`（指し手の文法）、`KifLexer`（手数と消費時間の字句・BOD の局面図）、`Ki2Lexer`（KI2 の指し手の行・「まで…」の結果の行） |
| CSA | `CsaLexer`（`parseStartPos(lines, idx, Position&)` で開始局面、`parseMoveLine(line, mover, position, detail)` で指し手を `std::optional<UsiMove>` にする。盤は変えない） |
| JKF | `JkfCodec`（`toUsiMove()`・`notesOf()`・`timeOf()`） |

#### KifLineBuilder — 1本の手順の組み立て（全形式で共通）

**ソース**: `src/kifu/formats/kiflinebuilder.h/.cpp`

各形式のパーサは、読んだ順に次の関数を呼ぶだけにする。手を指したその場で局面（`Position`）を進めて `RecordEntry` を作るので、表示の指し手と USI の指し手を別々に積んで突き合わせることはない。手番・「同」の基準（直前の手）・両者の累計の消費時間はこの部品が持つ。

| 関数 | 内容 |
|------|------|
| `addMove(move, time, notes, rule)` | 手番側の手を指して1行足す（行は `MoveRecord::play()`。対局の着手 `GameBoard` と同じ関数）。指せなければ（移動元が空・打つ駒がない）何も変えずに `false`。打つ駒が持ち駒にない手・駒のあるマスへ打つ手は、反則の記録として既定で指す（`Position::DropRule::Lenient`。全形式） |
| `addTerminal(type, side, time)` | 終局の行を足す（表記は終局語の表から作る） |
| `appendComment(text)` / `appendBookmark(text)` | 最後の行にコメント・しおりを足す。手がまだなければ本譜は開始局面（`RecordLine::openingComment`・`openingBookmark`）、変化は最初の手のもの |
| `timeFor(side, elapsedMs, totalMs)` | 1手の消費時間から累計を足した `RecordTime` を作る（CSA の T 行・JKF の time） |
| `setLastTime(time)` | 最後の行の消費時間を置き換える（指し手の後に消費時間を書く形式） |
| `stop()` | 手順を打ち切る（読めない手の後。以降の手は足さない） |
| `lastError()` / `cannotRestore(format, ply)` | 指せなかった理由と、全形式で同じ文面の警告（`"KIF: Cannot restore move 3: Source square is empty: 7g7e"`） |
| `warnIrregularity(report, format, ply)` | 直前の `addMove` で指した反則の駒打ちを `ParseReport` の警告にする（`"KIF: Move 3 is an illegal drop: The dropped piece is not in hand: B*5e"`。手順は打ち切らない。各形式の読み込みが `addMove` の後に呼ぶ） |
| `take()` | 組み立てた `RecordLine` |

棋譜欄の表記は、取り込んだ原文を写さず、いつも指し手と直前の手から `KifMoveText::format()` で作る。棋譜に書かれていた相対位置の修飾語・「不成」は `KifMoveText::Notes` で渡して残す。CSA・JKF の消費時間は `RecordTime::fromMilliseconds()` で作り、文字列を経由しない。

#### KIF・KI2 の共通の読み取り（KifTextParser）

**ソース**: `src/kifu/formats/kiftextparser.h/.cpp`、`src/kifu/formats/kifmovegrammar.h/.cpp`

`KifTextParser::parse(text, Dialect::Kif / Dialect::Ki2, options)` が両形式を読む。行の分類（ヘッダ・局面図・コメント `*`・しおり `&`）、「変化：N手」での区切り（分岐元は `KifParseResult::latestBranchPoint()`）、開始局面（BOD の局面図、なければ手合割と手番の行）、指し手の文法は共通である。行の形も、手数で始まる KIF の行と、手番の印で始まる KI2 の行をどちらの形式でも読む。形式（`Dialect`）で違うのは、KI2 の「まで77手で先手の勝ち」の結果の行を読むか、対局情報の終わり（最初の指し手の行）の見分け方、警告の見出し（`KIF:`・`KI2:`）だけである。

指し手の文字列は `KifMoveGrammar::parseMoveText()` で `MoveText`（移動先・「同」・駒・修飾語・成／不成・打・移動元 `from`）に分ける。KIF の手は「KI2 の手＋移動元の `(xy)`」なので同じ文法で読む。`Ki2MoveNotation::resolveMove()` は、移動元か「打」が書いてあればそのとおりの手にし（反則手を書いた棋譜も読めるよう、局面とは照らさない）、どちらもなければ次の「KI2形式の移動元推測」で決める。

#### KI2形式の移動元推測

移動元の書かれていない手（KI2形式）は、局面を値（`Position`）で追い、各指し手で以下の処理を行う:

1. `KifMoveGrammar::parseMoveText()` で移動先（「同」）・駒・修飾語（「右」「左」「上」「引」「寄」「直」）・成／不成・打を分ける
2. `Ki2MoveNotation::resolve()` で、局面の合法手（`EngineMoveValidator::legalMoves()`）のうち同じ駒が移動先へ動く手を修飾語で1つに絞る。
   ピンされた駒は合法手に入らないので候補にならない。合法手で決まらない手（二歩・王手放置などの反則手を書いた棋譜）だけは、
   駒の動きだけで決めた手（`EngineMoveValidator::pseudoLegalMoves()`）から選ぶ
3. 決まった `UsiMove` を `KifLineBuilder::addMove()` で局面に適用し、棋譜の1行を作る

書き出し（`Ki2Exporter`）は、分岐ツリーのノードの手（`ShogiMove::move` の `UsiMove`）と局面（`KifuNodeReplay` でたどる指す前の局面）から `Ki2MoveNotation::format()` で
KI2 の文字列を作る。本譜と変化の指し手の行は同じループ（`appendKi2Moves`）で書く。修飾語は日本将棋連盟の棋譜の表記方法に合わせる（動作の上・引・寄を優先し、区別できなければ右・左。
金・銀が真っ直ぐ上がるときは直。飛・角・竜・馬は直を使わない。3枚以上は「左上」のように位置・動作の順）。

### 8.12 補助クラス

#### KifuFormat

**ソース**: `src/kifu/kifuformat.h/.cpp`

棋譜の形式を表す enum `KifuFormat`（Kif / Ki2 / Csa / Jkf / Usi / Usen / Sfen / Bod）。読み込み・保存・変換で共通の1つの enum を使う。名前空間 `KifuFormats` が判定を受け持つ。

| 関数 | 説明 |
|------|------|
| `detect(content)` | テキストの内容から形式を判定する（分からなければ Kif） |
| `detectFile(filePath)` | ファイルの形式。拡張子で決まらないときは内容から判定する |
| `fromPath(path)` | 拡張子から形式を求める |
| `fromName(name)` / `name(format)` | 形式の名前（`"kif"` など。CLI・自動化 API の引数）との変換 |
| `savableNames()` | 棋譜ファイルとして保存できる形式の名前の一覧（CLI の `input_format`・`output_format` と自動化 API の `kifu.get` の選択肢。MCP は `specs.json` の選択肢で受ける） |
| `saveTargets()` / `saveTargetForPath(path)` | 保存できる拡張子の表（拡張子・形式・文字コード `KifuEncoding`・保存ダイアログの見出し。並びは保存ダイアログの順で、UTF-8 の `.kifu` が先頭）と、保存先の拡張子の行 |
| `readableSuffixes(format)` / `writableSuffixes()` | 開ける拡張子（JKF の `.json` を含む）・変換で書く拡張子。開くダイアログの絞り込み（`KifuFileFilter::forOpening()`）もこの表から作る |

拡張子・形式・文字コード・保存の見出しは `kifuformat.cpp` の1つの表（`kExtensions`）に書く。拡張子を足すときは表に1行足す。

棋譜の読み込み（`KifuLoadParser`・`KifuFileController`）と棋譜の変換（`KifuConversionService`）で使う。

#### KifuTextDecoder

**ソース**: `src/kifu/text/kifutextdecoder.h/.cpp`

棋譜ファイルの文字コードを決めて読み込む名前空間（判別の `decodeAuto()`、`readAllTextAuto()`・`splitLines()`）。文字コードは形式によらず、BOM → 先頭のコメントの行の宣言（KIF・KI2 の `#KIF version=2.0 encoding=Shift_JIS`、CSA の `'CSA encoding=UTF-8`・`'encoding=…`。値は UTF-8 と Shift_JIS だけを読み、宣言どおりに読めるときだけ従う）→ UTF-8・CP932・EUC-JP の判別の順で決める。`KifuLoadParser::parseFile()` と形式の判定 `KifuFormats::detectFile()` が全形式で使う。Shift_JIS の変換は `ShiftJisCodec`（`src/kifu/text/shiftjiscodec.h`）が受け持つ。

#### ShogiInfoRecord

**ソース**: `src/models/shogiinforecord.h/.cpp`

USIエンジンの思考情報（時間・深さ・ノード数・評価値・読み筋）を1レコードとして保持する値クラス。kifu層ではなく models 層にあり、7.8節で説明している。

<!-- chapter-8-end -->

---

<!-- chapter-9-start -->
## 第9章 analysis層：解析機能

analysis層（`src/analysis/`）は、USIエンジンを用いた局面・棋譜の解析機能を提供するレイヤーである。**検討（Consideration）**・**棋譜解析（KifuAnalysis）**・**詰将棋探索（TsumeSearch）** の3つのモードを持ち、それぞれ異なるユースケースに対応する。

analysis層にはダイアログを知らない部分（`AnalysisSession`・`KifuAnalysisSession`・局面の列の実行器 `EngineAnalysisRunner`・詰将棋の生成など）を置く。ダイアログを出してモードを始める部分は `src/ui/controllers/` の `ConsiderationUiController`（検討タブの操作）・`KifuAnalysisController`（棋譜解析）・`TsumeSearchUiController`（詰み探索）、1局面の結果を表の1行にする部分（`KifuAnalysisRowPresenter`）は `src/ui/presenters/`、結果のドックの中身（`AnalysisResultsPanel`）は `src/widgets/`、結果のモデル（`KifuAnalysisListModel`）は `src/models/` にある。

### 9.1 3モードの比較

| 項目 | 検討（Consideration） | 棋譜解析（KifuAnalysis） | 詰将棋探索（TsumeSearch） |
|------|----------------------|------------------------|--------------------------|
| **目的** | 現在の1局面をリアルタイムで深く分析する | 棋譜の指定範囲を1手ずつ自動解析し、各手の評価値と候補手を算出する | 現在の局面から詰み手順を探索する |
| **動作状態**（`AppActivityState::Activity`） | `DuringConsideration` | `DuringAnalysis` | `DuringTsumeSearch` |
| **USIコマンド** | `go infinite`（時間指定があればタイマーで `stop`） | `go infinite` + タイマーで `stop`（1手あたり固定時間） | `go mate <time>` / `go mate infinite` |
| **エンジン管理** | `AnalysisSession`（エンジンの枠 E1 を対局と共有） | `KifuAnalysisSession`（枠 E1。局面の列は `EngineAnalysisRunner` が解析する。CLI の analyze-kifu と共通） | `AnalysisSession`（検討と同じ） |
| **結果表示** | 検討タブにリアルタイム表示、盤面に矢印オーバーレイ | 結果一覧テーブル（ドックウィジェット）、評価値グラフ | 詰みの有無のメッセージ（思考情報は E1 の表示にも出る） |
| **送る局面** | 表示中の局面（開始局面からの手順。`KifuNavigationState::currentUsiPosition()`） | 範囲の各局面（開始局面からの手順。`RecordLine::usiPositions()`） | 途中局面は開始局面からの手順、開始局面は攻方の手番（`MateSearchPosition::forLine()`） |
| **MultiPV** | 対応（複数候補手を同時表示、検討中に変更可） | 送らない（エンジン設定で MultiPV を2以上にしていても、結果は最善の読み筋（multipv 1）で決める） | 非対応（1手順のみ） |
| **開始・操作** | `ConsiderationUiController` | `KifuAnalysisController` + `KifuAnalysisSession` | `TsumeSearchUiController` |
| **結果の表示部品** | `ConsiderationPanel`（`EngineDisplayPresenter` が状態を設定）・`CandidateArrowPresenter` | `AnalysisResultsPanel` | なし（結果はメッセージで知らせる） |

### 9.2 全体構成

```
┌─────────────────────────────────────────────────────────────────────────┐
│  ui/controllers・ui/presenters・widgets                                  │
│                                                                         │
│  ConsiderationUiController   検討タブの操作（開始・中止・条件の変更）    │
│  EngineDisplayPresenter      検討タブの実行の状態・情報欄・検討の表      │
│  TsumeSearchUiController       詰み探索の条件ダイアログと開始              │
│        │                                                                │
│        └── AnalysisSession::start(AnalysisOptions)                       │
│                                                                         │
│  KifuAnalysisController      棋譜解析の条件ダイアログ・進み具合の表示    │
│        ├── KifuAnalysisRowPresenter 1局面の結果を表の1行に（ui/presenters）│
│        └── AnalysisResultsPanel   結果ドックの中身（widgets/）           │
│        │ start / stop と知らせ                                          │
├────────┼────────────────────────────────────────────────────────────────┤
│  analysis 層（src/analysis/）                                           │
│        ▼                                                                │
│  KifuAnalysisSession              AnalysisSession                       │
│   棋譜解析の実行（リース2つ）      検討・詰み探索のセッション            │
│   └ EngineAnalysisRunner           開始・停止・やり直しの状態遷移        │
│     局面の列の実行器（CLI と共通）  エンジンは E1 の枠に作る             │
│     └ PlyAnalysisCollector             │                                │
│        │                               │                                │
│        └── 使うエンジン（Usi。実行器は session() を借りる） ┘           │
│                                                                         │
│  game 層の EngineSlots（枠 E1・E2）がエンジンを持つ           │
│  models/ の KifuAnalysisListModel … 解析結果の8列テーブルモデル          │
└─────────────────────────────────────────────────────────────────────────┘
```

### 9.3 KifuAnalysisSession と EngineAnalysisRunner — 棋譜解析の実行

**ソース**: `src/analysis/kifuanalysissession.h/.cpp`（棋譜解析の実行）、`src/analysis/engineanalysisrunner.h/.cpp`（局面の列の実行器。CLI と共通）

棋譜解析の実行は、検討・詰み探索の `AnalysisSession` と同じく、画面を知らない analysis 層の `KifuAnalysisSession` が受け持つ。`AnalysisModule` が起動時に1つ作り、`KifuAnalysisController`（9.6）が条件ダイアログの値で `start()` を呼び、知らせを画面に反映する。

`KifuAnalysisSession` が持つもの:
- 枠 E1 のエンジンのリース（`EngineLease`。思考情報・通信ログは E1 の表示に出る。テストでは `Deps::engine` で渡したエンジンを使う）
- 動作状態「棋譜解析中」のリース（`ActivityLease`）
- 解析1回の依頼（`request()`）と、局面の列の実行器（`EngineAnalysisRunner`）

ほかの処理がエンジンの枠や動作状態を取ったら（`engineRevoked`・`AppActivityState::revoked`）、自分で解析をやめる。

#### KifuAnalysisRequest 構造体

```cpp
struct KifuAnalysisRequest {
    struct Options {
        int startPly = 0;       ///< 解析を始める手数（0以上）
        int endPly = -1;        ///< 解析を終える手数（-1 は末尾まで）
        int movetimeMs = 1000;  ///< 1局面の思考時間（ms）
    };
    RecordLine line;
    Options options;
    QString enginePath;
    QString engineName;
    int lineEndNodeId = -1;   // 解析する手順の末尾の手（ノード ID）。-1 は棋譜を移さない
    QSet<int> branchPlies;
};
```

解析した手順は末尾の手のノード ID で覚える（`allLines()` の番号は分岐を足す・本譜にする・並べ替えると変わる）。結果の行・グラフの点から棋譜を移すときは `KifuNavigationController::goToPlyOnLine(lineEndNodeId, ply)`（`KifuBranchTree::nodeOnLine()` で末尾から ply 手目までさかのぼる）を使い、手順が消えていれば移らない。

`start()` は範囲を手順の手数に収め（終わりの -1 は末尾まで）、送る局面を `RecordLine::usiPositions(startPly, endPly)` で作る。手順を1度だけたどり、開始局面からの手順で送る（`position startpos moves ...`。千日手の判断材料をエンジンに渡す）。手順をたどれない（指せない手がある）棋譜だけ、各局面を局面だけで送り、読めない局面は飛ばす。CLI の `analyze-kifu` も同じ関数で局面を作るので、同じ棋譜には同じ局面を送る。

#### 局面の列の実行器 EngineAnalysisRunner

GUI の棋譜解析と CLI の `analyze`・`analyze-kifu` が共有する実行器である。借りた `UsiEngineSession`（GUI は枠のエンジンの `Usi::session()`、CLI は自分で作ったもの）を1回だけ起動し、局面を順に解析する。

```
start(Request) → UsiEngineSession::startAsync(path, name)（起動できなければ、戻った後に errorOccurred）
  ▼ UsiEngineSession::ready
onSessionReady()
  ├── multiPv > 0 なら setoption name MultiPV（0 は送らない）
  └── analyzeFrom(0)
        ├── 読めない局面（nullopt）は飛ばす
        ├── PlyAnalysisCollector::begin(ply, position)
        ├── emit positionStarted(ply)
        └── UsiEngineSession::search(UsiSearchRequest)
              position + go infinite を送り、thinkMs 経過後に stop を送る（replyTimeoutMs 待っても bestmove が来なければ
              UsiEngineSession::searchTimedOut → onNoResponse() → errorOccurred(ReplyTimeout, …)）
  ▼ UsiEngineSession::infoReceived
onInfo() → PlyAnalysisCollector::addInfo(info)、読み筋の行は lineUpdated と latestLines()
  ▼ UsiEngineSession::bestMoveReceived
onBestMove()
  ├── emit positionFinished(PlyAnalysisCollector::finish(bestMove), bestMove)
  ├── 止めると頼まれていた → エンジンを終えて finished(true)
  ├── 次の局面あり → analyzeFrom(添字 + 1)
  └── 全部終えた → エンジンを終えて finished(false)
```

止め方は2つある。`stop()` は解析中の局面の bestmove を待ってその結果を返してから終える（CLI の stdin の stop）。`cancel()` は待たずにエンジンを終える（棋譜解析の「解析中止」・枠や動作状態を取られたとき）。stop の後に `replyTimeoutMs` を過ぎても bestmove が来なければ、エンジンを終えて `errorOccurred(ErrorKind::ReplyTimeout, 文)` を出す（失敗の種類は `EngineAnalysisRunner::ErrorKind`：`EngineError`・`ReplyTimeout`・`NoPosition`。文は CLI 向けの英語なので、棋譜解析は `KifuAnalysisSession::onRunnerError()` が `ReplyTimeout` を訳した文に替える）。依頼で決める値は次のとおり。

| 値 | 棋譜解析（GUI） | CLI の analyze・analyze-kifu |
|---|---|---|
| `multiPv`（候補手の数） | 0（送らず、エンジンの設定のまま。結果は最善の読み筋で決める） | 引数 `multipv`（既定 1） |
| `replyTimeoutMs`（stop の後に bestmove を待つ上限） | `kDefaultReplyTimeoutMs`（10秒。それまでの結果は残し、訳した理由を出す） | `kDefaultReplyTimeoutMs`（10秒） |

#### PlyAnalysis と PlyAnalysisCollector

1局面の結果 `PlyAnalysis` は bestmove の時点で1回だけ作る。

| フィールド | 内容 |
|---|---|
| `ply` | 手数 |
| `blackScore` | 評価値を先手から見た値（`UsiBestMove::score` を、解析した局面の手番で `UsiScore::blackView()` に直す。定跡は None）。GUI の結果の表・評価値グラフと CLI の `analyze-kifu` の `score_cp_black`・`score_mate_black` が同じ値を使う |
| `pv` | 最善の読み筋（`PvText`。解析した局面の上で指した手と、指せなかった語） |
| `book` | info が1つも届かずに bestmove が届いた（定跡） |

`PlyAnalysisCollector`（Qt のイベントループを知らない）は、1局面の info のうち最善の読み筋（multipv 1）の最後の行を覚え、`finish(bestMove)` で `PlyAnalysis` にする。エンジン設定で MultiPV を2以上にしていても、結果は最善の読み筋で決める。読み筋は探索した局面の上でここで指す（`PvText::play`）ので、思考情報の表示（`ThinkingInfoFormatter`）の接続の順序に頼らない。info 行の解釈は `UsiLineParser`（第7章）が行い、このクラスは行を読み直さない。

#### KifuAnalysisSession のシグナル

| シグナル | 発火タイミング | 受け手 |
|---------|--------------|------|
| `plyStarted(ply)` | 局面の解析を始めた | `KifuAnalysisController::onPlyStarted`（前の局面の評価値をグラフに足し、解析中の手へ棋譜欄を移す） |
| `plyAnalyzed(PlyAnalysis)` | bestmove を受けた | `KifuAnalysisController::onPlyAnalyzed`（`KifuAnalysisRowPresenter::append()` で表に1行足す） |
| `finished(completed)` | 解析を終えた（`completed`: 範囲の全局面を解析した。止めた・エラーなら false）。思考情報の表示を消してエンジンを終え、動作状態を待機に戻した後 | `KifuAnalysisController::onFinished` |
| `errorOccurred(message)` | エンジンのエラーで解析をやめた（`finished(false)` の後） | `KifuAnalysisController::onEngineError` |

### 9.4 検討モードの開始と AnalysisSession

**ソース**: `src/ui/controllers/considerationuicontroller.h/.cpp`（開始）、`src/analysis/analysissession.h/.cpp`（セッション）、`src/analysis/analysisoptions.h`

検討モード（Consideration）は局面の列の実行器を使わず、検討のセッション `AnalysisSession` が1つのエンジンで局面を調べる。棋譜解析との大きな違いである。
検討タブの開始/中止のボタン（検討していないとき）→ `ConsiderationPanel::startConsiderationRequested` → `ConsiderationUiController::startConsideration()` の順に呼ばれ、ここで検討タブの設定（`ConsiderationPanel::settings()`。`ConsiderationSettings`）から `AnalysisOptions` を作って `AnalysisSession::start()` に渡す（タブのシグナルは `ConsiderationUiController` が自分でつなぐ）。

#### 検討モードの開始フロー

```
ConsiderationUiController::startConsideration()
  │
  ├── 1. バリデーション
  │     ├── session / navState / 検討タブが無い → return
  │     ├── エンジンの破棄中（AnalysisSession::isShutdownInProgress） → 無視
  │     └── 検討タブの設定（settings().engineName）でエンジンが選ばれていない → NotificationPresenter でエラー通知して return
  │
  ├── 2. エンジンパス取得
  │     └── RegisteredEngines::load() の登録一覧から
  │         検討タブで選んだ名前でエントリを引く（見つからない・パスが空ならエラー）
  │
  ├── 3. 検討する局面の決定
  │     └── KifuNavigationState::currentUsiPosition()
  │           表示中の手順（currentRecordLine()）から
  │           検討する局面（UsiPosition。直前の手を含む）を決める
  │
  ├── 4. 秒読み設定
  │     └── ConsiderationSettings::byoyomiMs()（無制限なら 0、そうでなければ秒 × 1000）
  │
  └── 5. AnalysisSession::start(AnalysisOptions)
        検討タブ・思考タブの表示は、探索が始まったとき（considerationSearchStarted）に
        EngineDisplayPresenter が切り替える
```

#### AnalysisOptions 構造体

```cpp
struct AnalysisOptions {
    enum class Mode { Consideration, Tsume };

    Mode     mode = Mode::Consideration;
    QString  enginePath;                ///< エンジン実行ファイル
    QString  engineName;                ///< 表示用エンジン名
    UsiPosition position;               ///< 探索する局面（そこに至った直前の手は読み筋の「同」の判定に使う）
    int      byoyomiMs = 0;             ///< 0=無制限、>0=ms
    int      multiPV   = 1;             ///< MultiPV（候補手の数）
};
```

#### 検討モードと対局エンジンの関係

検討のセッション `AnalysisSession` は、対局の司令塔と同じエンジンの枠（`EngineSlots` の E1）にエンジンを作り、そのリース（`EngineLease`）を持つ（`acquire(this, 1, name)`。対局と検討は同時には動かない）。開始すると動作状態を `DuringConsideration`（詰み探索は `DuringTsumeSearch`）にし、`Usi::startEngine()` でエンジンを起動してから（起動の失敗は戻った後に `onEngineError` で届くので、開始中の状態や失敗の覚え書きは持たない）、検討なら `Usi::startConsideration()`（position・MultiPV の setoption・`go infinite`、時間指定があればタイマーで `stop`）で探索を始める。詰み探索はエンジンの `Usi::session()` を借りた `MateOracle` を作り、`MateOracle::start()` で起動して `ask()` で問い合わせる（答えは `MateOracle::answered`・`timedOut`）。
探索が終わると次の局面を待つ（`considerationWaitingStarted`）。局面や候補手の数が変わると探索をやり直し（`updatePosition()`・`updateMultiPV()`。やり直しの前に `considerationResultsCleared` で検討の表を消す）、`stop()` で自分のリースだけを手放して `considerationModeEnded` を出す（検討・詰み探索をしていなければ何もしない。ほかの処理のエンジンには触れない）。ほかの処理（棋譜解析・対局など）が枠を取ったときは `EngineSlots::engineRevoked` を受けて（`onEngineRevoked()`）同じく `stop()` で終える。検討中に表示中の手が変わったときは、`AnalysisSession` 自身が `KifuNavigationState::changed` を受けて `followDisplayedPosition()` で検討をやり直す（9.5 参照）。

### 9.5 ConsiderationUiController — 検討モードのUI制御

**ソース**: `src/ui/controllers/considerationuicontroller.h`, `src/ui/controllers/considerationuicontroller.cpp`, `src/widgets/panels/considerationpanel.h`, `src/services/analysissettings.h`（`ConsiderationSettings`）, `src/ui/presenters/enginedisplaypresenter.h`

検討タブ（`ConsiderationPanel`）の操作を検討のセッション（`AnalysisSession`）へ伝えるだけのコントローラである。検討の表示（ボタン・経過時間・情報欄・検討の表）と矢印には触れない。`AnalysisModule` が起動時に1つだけ作る。

検討の状態は次の3か所に分けて持つ。

| 何を | 正本 | 説明 |
|------|------|------|
| 検討の条件（エンジン・時間・候補手の数） | `ConsiderationPanel::settings()`（`ConsiderationSettings`。値の型と範囲は services の `analysissettings.h`） | 利用者が変えると保存して `settingsChanged` を出す。時間と候補手の数は `AnalysisSettings::consideration`（`StructSetting`。キーは以前の版と同じ `Consideration/*`）、エンジンは `EngineSelector::saveSelection()` で保存する。ウィジェットはこの値を出すだけ |
| 検討の矢印を出すか | `BoardArrowActions::consideration()`（checkable な `QAction`） | 検討タブの「矢印表示」のチェックはこれに結ぶだけ。変わるたびに `AnalysisSettings::considerationArrowsVisible` に保存する。検討の条件ではないので、変えても検討をやり直さない |
| 検討中かどうか | `AnalysisSession::isConsidering()` | 表示・矢印・コントローラはここだけを見る |
| 検討タブの実行の状態 | `ConsiderationPanel::RunState`（`Idle`・`Running`・`Waiting`） | `EngineDisplayPresenter` がセッションの知らせから `setRunState()` で設定する |

#### UI状態遷移

```
（開始/中止のボタン。RunState が Idle なら startConsiderationRequested、それ以外は stopConsiderationRequested）

startConsiderationRequested → ConsiderationUiController::startConsideration()
  │ settings() から AnalysisOptions を作り AnalysisSession::start(AnalysisOptions)
  ▼
AnalysisSession::considerationSearchStarted → EngineDisplayPresenter
  │ E1 の読み筋を検討の表へ（UsiModelBinding::setConsideration）、検討タブと思考タブの情報欄に E1 のモデル、
  │ setRunState(Running)（ボタンは「検討中止」、経過時間を数え直す）
  │
  ├── （ユーザーが棋譜ナビゲーション）
  │     └── KifuNavigationState::changed → AnalysisSession::followDisplayedPosition()
  │           updatePosition() で検討する局面を切り替え
  │
  ├── （ユーザーが検討の条件を変更） settingsChanged → ConsiderationUiController::onSettingsChanged()
  │     ├── エンジンが変わった → 中止して新しいエンジンで始め直す
  │     └── 候補手の数が変わった → AnalysisSession::updateMultiPV()
  │
  ├── considerationWaitingStarted → setRunState(Waiting)   … 時間切れで次の局面を待つ（経過時間を止める）
  │
  └── stopConsiderationRequested → AnalysisSession::stop()
        considerationModeEnded → EngineDisplayPresenter が setRunState(Idle)（ボタンを「検討開始」に戻す）
```

#### 矢印表示のロジック

盤の矢印は `CandidateArrowPresenter`（`src/ui/presenters/candidatearrowpresenter.h/.cpp`。合成ルートが盤に対して1つ作る）が描く。検討中かどうかは `AnalysisSession::isConsidering()` から、検討の読み筋は `Deps::consideration`（検討の表のモデル）から、対局の読み筋は `Deps::thinking`（枠 E1・E2 の思考の表）から読む。どの矢印を出すかは `Deps::arrows`（`BoardArrowActions`。手番側・先読み側・検討・定跡手の4つの checkable な `QAction`）だけを読む。思考ドック・検討タブ・定跡ウィンドウのチェックと「表示」メニューの「盤に定跡手を表示」はこの `QAction` に結ぶだけで、設定の復元と保存も `BoardArrowActions` が行う。検討の開始・終了、表の変化、切り替えの `toggled`、エンジンの探索の終わり（`searchEnded`）で描き直す。

```
CandidateArrowPresenter::refresh()
  │
  ├── 検討中でない → エンジンが指す対局の最中で、手番側の切り替えがオンなら、E1・E2 のそれぞれについて
  │     ├── エンジンが探索中でなければ飛ばす（待ったで戻した局面の前の探索など、思考の表に残った行は使わない）
  │     ├── 思考の表の最新の最善の読み筋（multipv 1 で最初の手を指せた行。表は新しい行が先頭）を取る
  │     ├── 行の基準局面が盤の局面 → 手番側（赤の実線）
  │     └── 先読み中（Usi::isPondering()）で、盤の局面に行の局面に至った手（予想した相手の手）を指すと
  │           行の基準局面になる → 先読み側（青の破線。先読み側の切り替えがオンのとき）。説明「先読み：▲７六歩を想定」を出す
  │           （予想が当たれば ponderhit を待たずに、基準局面が盤の局面になって手番側に変わる）
  │
  └── 検討中で矢印表示が有効
        │
        └── 検討モデル（ShogiEngineThinkingModel）の各行をイテレーション
              │
              ├── 行の基準局面が盤の局面と違う行は飛ばす
              ├── 読み筋（USI）の最初の指し手を読む
              │
              └── arrowForMove(move, baseSfen, priority) で Arrow を作る（priority は multipv）
                    ├── multipv 1: QColor(255, 0, 0, 200)   — 最善手（濃い赤）
                    └── multipv 2+: QColor(255, 100, 100, 150) — 次善手以降（薄い赤）
```

#### 棋譜ナビゲーション中の検討位置更新

ユーザーが棋譜欄・ナビゲーションボタン・分岐ツリーで局面を移ると、表示中のノードを持つ `KifuNavigationState` が `changed()` を出す。`AnalysisSession` はこれを `followDisplayedPosition()` で受け、検討中なら表示中のノードの SFEN と、局面に至った手（実際の指し手のとき）から `UsiPosition::fromSfen(node->sfen(), lastMove)` を作って `updatePosition()` を呼ぶ。同じ局面（`UsiPosition` の値の比較）なら何もせず、違えば検討の表を消して探索をやり直す。やり直しのたびに `considerationSearchStarted` が出て、`EngineDisplayPresenter` が検討タブを `Running` にし直すので経過時間が数え直される。
検討の開始時は `KifuNavigationState::currentUsiPosition()` が表示中の手順（`currentRecordLine()`）から検討する局面（`UsiPosition`。読み筋の「同」の判定に使う直前の手を含む。ツリーが空なら平手）を決める。

### 9.6 KifuAnalysisController — 棋譜解析の全体フロー

**ソース**: `src/ui/controllers/kifuanalysiscontroller.h/.cpp`、`src/analysis/kifuanalysissession.h/.cpp`（解析の実行）、`src/ui/presenters/kifuanalysisrowpresenter.h/.cpp`（結果の表の1行）

棋譜解析の画面を受け持つコントローラである。条件ダイアログを出して解析の実行（`KifuAnalysisSession`。9.3）に始めさせ、その知らせを結果のモデル・評価値グラフ・棋譜欄に反映し、完了を結果の表に知らせる。エンジンと動作状態「棋譜解析中」は実行が持つ（検討の `ConsiderationUiController` と `AnalysisSession` と同じ形）。評価値グラフの点は、局面の結果を受けたときではなく次の局面の解析を始めたとき（`plyStarted`）か解析を終えたときに足す（`m_pendingPlot`）。`AnalysisModule` が起動時に1つ作り、`wireMenuActions()` でメニュー「棋譜解析」を `showDialogAndStart()` へ、「解析中止」を `stop()` へつなぐ。

- **`KifuAnalysisSession`**（analysis 層）: 解析の依頼（`KifuAnalysisRequest`：手順 `RecordLine`・範囲と思考時間 `KifuAnalysisRequest::Options`・エンジンのパスと名前）と、枠 E1 のエンジン・動作状態のリース、局面の列の実行器を持つ（9.3）
- **`KifuAnalysisRowPresenter`**（ui/presenters）: 1局面の結果（`PlyAnalysis`）を `append()` で結果の表の1行にし、先手から見た評価値（`PlyAnalysis::blackScore`。向きは直さない）を返す（評価値グラフの点に使う）。候補手は前の行の読み筋の最初の手で、前の行の局面に至った手と同じマスへの手は `KifMoveText::format` が「同　」と書く

#### Deps 構造体（主要メンバー）

| メンバー | 型 | 必須 | 説明 |
|---------|-----|------|------|
| `parentWidget` | `QWidget*` | — | 条件ダイアログの親 |
| `session` | `KifuAnalysisSession*` | 必須 | 解析の実行（コンストラクタで知らせをつなぐ） |
| `analysisModel` | `KifuAnalysisListModel*` | 必須 | 結果蓄積用モデル |
| `resultsPanel` | `AnalysisResultsPanel*` | 任意 | 結果の表（無ければ自分で作る）。初めて解析するときに `setModel(analysisModel)` で1度だけモデルを結ぶ |
| `resultsDock` | `QDockWidget*` | 任意 | 結果の表のドック。解析を始めたときに表示して前に出す |
| `navState` | `const KifuNavigationState*` | — | 解析する手順（表示中の手順）とその末尾の手（`KifuAnalysisController::LineInfo::lineEndNodeId`）、分岐がある手（同じく `branchPlies`。結果の表で棋譜欄と同じ印を付ける） |
| `pvBoards` | `PvBoardController*` | — | 結果の行のダブルクリックで読み筋盤を開く（`showPvBoard()`。対局者名・盤の向きは思考の表と同じ規則） |
| `navController` | `KifuNavigationController*` | — | 解析中・結果の行を選んだ手へ棋譜を移す（`goToPlyOnLine`） |
| `evalGraph` | `EvaluationGraphPresenter*` | — | 評価値グラフの点（解析した局面の評価値を足す） |

エラーは `NotificationPresenter::warning`（題名は「棋譜解析」）で知らせる（コールバックは持たない）。評価値グラフの解析の点のクリック（`EvaluationChartWidget::analysisPlyClicked`）は、`MainWindowComposer::wireCrossModule()` が `KifuNavigationController::selectPlyOnLine` に直接つなぎ、棋譜が移ると `syncResultSelection()` が結果の行を合わせる。

#### 棋譜解析の全体シーケンス

```
showDialogAndStart()
  │
  ├── 1. KifuAnalysisDialog を表示（モーダル）
  │     ├── エンジン選択（EngineSelector。選んだエンジンは dialog.engine()）
  │     ├── 解析範囲（開始手〜終了手。手数の上限は line.moveCount()）
  │     ├── 1手あたりの思考時間
  │     └── 「解析開始」（accept）で範囲と思考時間を dialog.options() に決め、エンジンの選択と一緒に保存する
  │           （思考時間と範囲のラジオの組は SettingsFormBinding、開始・終了手数は setMaxPly の後で戻すので手で読み書きする）
  │
  └── 2. requestFromDialog(dialog) → KifuAnalysisRequest を組み立てて start(request)
        │
        ├── 解析範囲を手順の手数に収める、前回の解析を止めて結果・評価値グラフをクリア
        ├── resultsDock を表示して前に出す、resultsPanel->beginAnalysis()
        ├── KifuAnalysisRowPresenter を作る（参照: モデル・実行が持つ依頼の手順・分岐がある手）
        └── KifuAnalysisSession::start(request)
              ├── 枠 E1 に Usi を作ってリースを持ち（acquire(this, 1, ...)）、動作状態を DuringAnalysis にする
              └── EngineAnalysisRunner::start() → UsiEngineSession::startAsync(path, name)
              │   （起動の失敗は戻った後に errorOccurred → onEngineError で届く。同期の失敗の分岐はない）
              ▼ （以下、局面の列の実行器の解析サイクル。9.3 参照。知らせは KifuAnalysisSession が中継する）
              ┌─────────────────────────────────────────┐
              │ plyStarted(ply) → onPlyStarted()         │
              │   前の局面の評価値（m_pendingPlot）を    │
              │   評価値グラフへ足し、                   │
              │   解析中の手へ棋譜欄・盤を移す           │
              ├─────────────────────────────────────────┤
              │ plyAnalyzed(PlyAnalysis)                 │
              │   → onPlyAnalyzed()                      │
              │   KifuAnalysisRowPresenter::append()     │
              │   → KifuAnalysisListModel に1行追加      │
              │   先手から見た評価値を m_pendingPlot へ  │
              └─────────────────────────────────────────┘
              （startPly〜endPly まで繰り返し）
              │
              ▼
        onFinished(completed)   … 実行が動作状態を Idle に戻した後
          └── 最後の評価値をグラフへ足し、停止ボタン無効化、
              正常完了なら完了表示、表示中の手の結果の行を選ぶ
```

#### KifuAnalysisCommentController — 結果を棋譜に残す

**ソース**: `src/ui/controllers/kifuanalysiscommentcontroller.h/.cpp`、`src/kifu/analysiscomment.h/.cpp`（コメントの行と値）

結果のパネルの「棋譜に残す…」（`analysisRecordButton`）のメニューから、結果の表の行を各手のコメントに書き込む・消す。棋譜を開いたときは、書き込まれていた結果を表と評価値グラフに戻す。

- **行の形**: 1局面の結果の値 `AnalysisComment` が決める。1項目1行の「#項目=値」（判定・最善手・評価値または詰み・読み筋・深さ・エンジン）で、解析の行かどうかも「#項目=」だけで見分ける。評価値・詰み・読み筋・深さ・エンジンは ShogiHome が書く形と同じで、互いに読める。読み筋の最初の手は「同」と書かずにマスを書く（ShogiHome は直前の手なしで読む）。棋譜ファイルの中身なので、表示言語によらず日本語で書く
- **書き込む** `writeToRecord()`: 書きかけのコメントを確定してから（`PendingDocumentEditors::commitAll()`）、解析した手順の手（`KifuAnalysisController::lineEndNodeId()` と手数で引く）のコメントの、前に書き込んだ結果だけを替える（`AnalysisComment::appendedTo()`）。利用者が書いた文は変えない。棋譜は未保存になる
- **消す** `removeFromRecord()`: 変化を含む棋譜全体から、解析の行だけを除く（確認あり）
- **戻す** `showRecordedResults()`: `KifuDocument::recordOpened()` を受けて、本譜のコメントから `PlyAnalysis` の列を作り、`KifuAnalysisController::showStoredResults()` に渡す。解析したときと同じ `KifuAnalysisRowPresenter` を通すので、判定・損失・候補手はコメントの文からではなく、並んだ局面の評価値と読み筋から決め直す。途中に結果の無い局面があれば評価値の無い行を入れ、行の番号と手数の対応を保つ。棋譜は変えず、ドックも前に出さない（ステータスバーで知らせる）
- **知らせの順番**: 前の棋譜の結果・グラフの線の名前は `replaced()` と `playersChanged()` で消えるので、それより後に出る `recordOpened()` で戻す
- **読む値の制限**: ほかの人の棋譜のコメントを読むので、読み筋は合法手だけを 512 手まで指し、書かれた駒・手番が局面と違う手の手前で止める（棋譜の指し手の読み込みと同じ規則）

#### append() — 1局面の結果を表に足す

`KifuAnalysisRowPresenter::append(const PlyAnalysis&)` は `plyAnalyzed` のたびに呼ばれ、1局面の結果を `KifuAnalysisRow`（`src/models/kifuanalysisrow.h`）の値にして `KifuAnalysisListModel::appendRow()` で足し、先手から見た評価値を返す（定跡・評価値なしは None）。返した評価値は `KifuAnalysisController` が覚えておき、次の局面の解析を始めたときに評価値グラフへ足す。

| 処理 | 説明 |
|------|------|
| 定跡手判定 | `PlyAnalysis::book`（info を1件も受け取らずに `bestmove` が来た）なら評価値なし・読み筋なしにし、行の `book` を立てる（表は、読み筋の欄に出す読み筋（指す前の局面の読み筋）が無ければ、表示言語の「（定跡）」を出す） |
| 評価値符号反転 | 局面の手番が後手（SFEN の手番が `w`。局面がなければ奇数手）の場合、エンジンの評価値（`PlyAnalysis::score`。手番側から見た値）の符号を反転して先手基準に統一 |
| 詰み表示 | 評価値が詰みなら `UsiScore` が持つ。表示の `"mate N"` 形式への変換は `KifuAnalysisListModel::evaluationText` |
| 読み筋 | `PlyAnalysis::pv`（`PvText`）をそのまま行に入れる（その行の局面＝指した後の局面からの読み筋）。表記は表のモデルが表示のたびに作り、読み筋盤面ダイアログにも同じ値を渡す。表の読み筋の列には、次の行（次の手）がこの読み筋を出す（9.9節の `bestLineRow`） |
| 候補手抽出 | 前行の読み筋の最初の指し手を候補手として設定（前行の局面がこの手の前の局面と同じときだけ） |
| 「同」表記 | 候補手の移動先が直前の手の移動先と同じなら「同　」と書く |
| 評価値差 | 直前の数値の評価値との差分を計算（比較できなければ `-`） |

#### PV盤面ダイアログ

結果テーブルの「盤面」列（列5）をクリックすると、`AnalysisResultsPanel` が、その行の読み筋の列に出している読み筋を持つ行（`KifuAnalysisListModel::bestLineRow()`。指す前の局面を解析した直前の行）を `boardRequested` で知らせ、`KifuAnalysisController::onResultRowDoubleClicked()` が、知らされた行の読み筋と、その局面に至った手で `PvBoardController::showPvBoard()` から `PvBoardDialog`（`src/dialogs/`）を開く（思考・検討の表と同じ開き方。読み筋の列に読み筋の無い行は開かない）。このダイアログは、その局面のSFENから読み筋の指し手を順に再生できるミニ盤面ビューアである。

### 9.7 TsumeSearchUiController — 詰将棋探索

**ソース**: `src/ui/controllers/tsumesearchuicontroller.h`, `src/ui/controllers/tsumesearchuicontroller.cpp`

詰将棋探索モードのコントローラである。現在の局面を `go mate` コマンドで解析し、詰み手順を探索する。探索そのものは検討と同じ `AnalysisSession` が行う。メニュー「詰み探索」は `AnalysisModule::wireMenuActions()` が `startTsumeSearch()` へつなぐ。

#### 探索開始フロー

```
startTsumeSearch()
  │
  ├── 1. 探索する局面（UsiPosition）の構築
  │     └── positionForMate()
  │           ├── 途中局面（line.currentPly > 0）→ line.usiPosition(ply)
  │           │     └── 送るのは "position startpos moves 7g7f 3c3d ..." 形式
  │           └── 開始局面・手順なし → MateSearchPosition::attackerToMove(Position) を UsiPosition に
  │                 └── 送るのは "position sfen ..." 形式（玉の有無から攻方を決めて手番を合わせる）
  │           空なら NotificationPresenter で警告して return
  │
  ├── 2. TsumeShogiSearchDialog を表示（モーダル）
  │     ├── エンジン選択（EngineSelector。選んだエンジンは dialog.engine()）
  │     └── 探索の制限時間（dialog.timeLimitMs()。ms で、「時間無制限」なら 0。秒の欄とラジオの組は SettingsFormBinding で
  │           設定と結び、「探索開始」で保存する）
  │
  └── 3. ダイアログを閉じてから、次のイベントループで AnalysisSession::start(AnalysisOptions)
              ├── mode = AnalysisOptions::Mode::Tsume
              ├── enginePath, engineName
              ├── position    ← 構築した局面
              └── byoyomiMs   ← dialog.timeLimitMs()（0 = 無制限）
```

`AnalysisSession` は枠のエンジンの接続（`Usi::session()`）を借りた `MateOracle`（9.11。CLI の詰み探索・詰将棋の検査と生成と同じ部品）を作り、`MateOracle::start()` で起動して `ask(position, ms)` で問い合わせ、答え（`answered(MateAnswer)`。下表）か `timedOut` を受けると `stop()` で問い合わせの部品を消してエンジンを破棄し、`messageRequested` で結果を知らせる（`MainWindowComposer` が `NotificationPresenter::showInformation` につなぐ）。

#### USIコマンドの違い

通常の解析が `go infinite` + タイマーで `stop` を送信するのに対し、詰将棋探索は `go mate <time>`（時間指定なしは `go mate infinite`）を使用する。エンジンは以下の応答を返し、`UsiEngineSession::checkmateReceived` が `UsiCheckmate` として `MateOracle` に渡す。答えの解釈は `MateAnswer::fromCheckmate()` だけで行う（stop の後の応答は `Unknown`）。思考情報・通信ログは、借りた接続のまま E1 の表示に出る。

| 応答 | 意味 | `UsiCheckmate::Result` | `MateAnswer::Kind` |
|------|------|------------------------|--------------------|
| `checkmate <moves>` | 詰み発見、手順を返す | `Mate` | `Mate` |
| `checkmate nomate` | 不詰（詰みなし） | `NoMate` | `NoMate` |
| `checkmate notimplemented` | go mate 未対応 | `NotImplemented` | `Unsupported` |
| `checkmate timeout` など | 時間内に判定できない | `Unknown` | `Unknown` |
| `bestmove ...`（go mate に対応していないエンジン） | 詰みを判定していない | （`checkmate` ではない） | `Unknown`（`MateOracle` が待つのをやめる） |

#### 探索する局面の構築戦略

`TsumeSearchUiController::Deps` は `parentWidget`・`navState`（`KifuNavigationState`。表示中の手順と局面）・`analysisSession`（`AnalysisSession`）を持つ。`positionForMate()` は `MateSearchPosition::forLine(line, currentSfen)`（`src/analysis/matesearchposition.h`）で、次の2つの方式から選ぶ。

1. **moves形式（途中局面）**: `line.currentPly > 0` のとき、`RecordLine::usiPosition(ply)` で開始局面からの指し手列の局面にする（送るのは `"position startpos moves 7g7f 3c3d ..."`、平手以外の開始局面は `"position sfen ... moves ..."`）。エンジンが局面の履歴情報（千日手判定等）を利用できる。

2. **SFEN形式（開始局面）**: 開始局面（詰将棋の問題など）や手順が無いときは、1つの局面（`line.startSfen`、手順が無ければ `navState->currentSfen()`）を `Position` に読み、`MateSearchPosition::attackerToMove()` が玉の有無から攻方を決めて手番にし、手数を1にする（玉が片方だけなら、その玉のない側が攻方。両方あれば手番のまま）。文字列を組み立てて読み直さない。CLI の `mate`（MCP の `search_mate`）も、指し手（`--moves`）の無い局面に同じ `attackerToMove()` をかける。

### 9.8 AnalysisResultsPanel — 解析結果の表示

**ソース**: `src/widgets/panels/analysisresultspanel.h`, `src/widgets/panels/analysisresultspanel.cpp`（操作列は `kifuanalysiscontrolbar`、まとめは `kifuanalysissummaryview`、絞り込みの帯は `kifuanalysisfilterbar`、結果の表は `kifuanalysistableview`、表と説明の境目は `kifuanalysissplitter`、選んだ手の説明は `kifuanalysisdetailview`、判定・損失・形勢の列の描き方は `kifuanalysisdelegates`、配色と判定の札は `kifuanalysisstyle`、判定の基準と用語は dialogs の `kifuanalysishelpdialog`）

棋譜解析結果を表示するドックの中身である。`QWidget` の派生で、部品はコンストラクタで作る。パネルが受け持つのは、部品を並べること、選んだ行と絞り込みを部品の間で受け渡すこと（自動スクロールも）、文字の大きさだけで、部品の中身・有効と無効・文は、操作列・まとめ・絞り込みの帯・結果の表・境目・選んだ手の説明のクラスがそれぞれ持つ。合成ルートが作った `AnalysisResultsPanel` を、`DockRegistry`（`ui/docks/dockregistry.h`）がそのままドックに入れる。結果のモデルは `setModel(KifuAnalysisListModel*)` で1度だけ結ぶ（同じモデルなら何もしない）。自分の入ったドックは知らず、表示もしない。解析を始めたときにドックを出して前に出すのは `KifuAnalysisController` である。「判定の基準」とまとめの「?」は `helpRequested` を出し、`KifuAnalysisController::showHelp()` が `KifuAnalysisHelpDialog`（モーダルでない。評価値・形勢のものさし・損失の例・判定の札・まとめの数値の説明。基準の数値は `KifuAnalysisRow`・`KifuAnalysisListModel` の定数から作る）を開く。

#### UIコンポーネント構成

```
QDockWidget
  └── AnalysisResultsPanel（QWidget）
        └── QVBoxLayout
              ├── KifuAnalysisControlBar（1行。下段のドックの高さを食わない）
              │     ├── QPushButton "解析中止"・QCheckBox "解析を追う"（解析している間だけ。ほかは "棋譜に残す..."・"復習ドリル..."）
              │     ├── ElideLabel   (エンジン名)
              │     ├── QLabel       (状態の説明)
              │     ├── QProgressBar (解析の進捗。狭いときは縮め、入らなければ隠す)
              │     ├── QPushButton "判定の基準"（helpRequested。狭いときは隠す。まとめの「?」と同じ）
              │     ├── QPushButton "A-"  (フォント縮小)
              │     └── QPushButton "A+"  (フォント拡大)
              ├── KifuAnalysisSummaryView（先手・後手の一致率・平均損失・判定の数の札と、損失の大きかった手2つ）
              ├── KifuAnalysisFilterBar（絞り込みの帯。表示する手: すべての手／判定のついた手／最善手と違う手、手番: 両方／先手／後手、絞り込み中の札と解除）
              └── KifuAnalysisSplitter（QSplitter。縦。境目は AnalysisSettings::kifuAnalysisSplitterState に保存）
                    ├── KifuAnalysisTableView（読み筋の表 PvTableView の派生）
                    │     ├── QualityColumn: KifuAnalysisVerdictDelegate（判定の札）
                    │     ├── LossColumn: KifuAnalysisLossDelegate（損失の棒と勝率の下がり幅）
                    │     ├── EvaluationColumn: KifuAnalysisBalanceDelegate（中央から有利な側へ伸びる棒・形勢の言葉・評価値）
                    │     ├── BoardColumn: TableButtonDelegate（盤の印のボタン。Face::BoardIcon）
                    │     └── PvColumn: PvTextDelegate（読み筋）
                    └── QScrollArea → KifuAnalysisDetailView（選んだ手の説明。畳める）
```

横の最小の幅は、部品ごとに `minimumSizeHint()` で「これだけは読めるようにする」幅に決める（値や解析の状態が替わっても変えない。変えると、そのたびに主画面の配置がやり直しになる）。それより広い所では、`resizeEvent()` で幅に合わせて部品を減らす: 操作列は棒と「判定の基準」、まとめは損失の大きかった手 → 棒 → 手数、絞り込みの帯は見出し（札は2段目へ）、選んだ手の説明は補足 → 「盤面で見る」の文字 → 評価値の順に隠し、ボタンと判定の札の文字は切らない（確かめるテストは `tst_kifu_analysis_panel` の `narrowDockKeepsTextReadable`、`tst_analysis_comment` の `statusStaysReadableInNarrowDock`）。高さも、下段のドック（既定の主画面 980 の高さ）に入るよう抑える: 表の最小の高さは見出しと2行、選んだ手の説明はスクロールする領域に入れて最小の高さを持たせない（`QSplitter` は畳んだ子の最小の高さも数えるので、縦を `QSizePolicy::Ignored` にする）。境目を保存していない間は `KifuAnalysisSplitter::fit()` が、表に見出しと4行が入るときだけ説明に要る高さを渡し、入らなければ説明を畳む（境目を動かすと保存し、以後はその配分）。確かめるテストは `tst_kifu_analysis_panel` の `collapsedDetailDoesNotRaiseMinimumHeight`・`detailFollowsAvailableHeight`。

#### 表に出す手の絞り込み

条件は models の `KifuAnalysisFilter`（どの手か `Moves{All, Judged, NotBest, Quality}` × 手番 `Side{Both, Black, White}`）。表との間に `KifuAnalysisFilterProxyModel` を挟んで絞り込み、外とやり取りする行の番号はいつも元のモデルの行にする（`rowSelected`・`boardRequested`・`selectRow` の番号は、表の `sourceRow()`・`indexOfRow()` でパネルが読み替える）。帯（`KifuAnalysisFilterBar`）は条件を替える操作を `filterRequested` で知らせるだけで、パネルが表の条件を替え、出している手の数と一緒に `setFilter()` で帯へ返す。まとめの判定の数の札を押すとその手番のその判定だけ（`KifuAnalysisFilter::onlyQuality`）、損失の大きかった手を押すと、隠れていれば絞り込みを解いてその行を選ぶ（選んだ行は `rowSelected` で知らせ、棋譜がその手へ移る）。行を足したときは足した行だけに条件を当てる。

#### 選んだ手の説明

`KifuAnalysisDetailView` は、表の現在の行（解析中は最後に確定した行）について、指す前と指した後の評価値と形勢、指した側の勝率の下がり幅と判定の理由（「先手の勝率が 53.5% 下がりました → 悪手（勝率が 20% 以上下がった）」・詰み逃し・最善手と同じ手）、実戦の進行（指した手＋その行の読み筋）と最善の進行（表の読み筋の列と同じ、直前の行の読み筋 `bestLineRow()`。先頭がその行の候補手）を出す。「盤面で見る」は、実戦の進行はその行、最善の進行は直前の行を `boardRequested` で知らせる（読み筋盤は表の「盤面」と同じく `KifuAnalysisController` が開く）。

#### 解析中の動作制御

| 状態 | 行の選択 | 自動スクロール | 「盤面」ボタン | 停止ボタン |
|------|------------|--------------|--------------|----------|
| 解析中（`RunState::Running`） | 知らせない | 最後に確定した行を選んで見せる | 確定した読み筋は開ける | 有効 |
| 解析を終えた（`Stopped`・`Completed`）・解析前（`Idle`） | `rowSelected` で知らせる | なし | 開ける | 無効 |

表の選択モードは常に `SingleSelection` である。解析中は、行が足されるたびに `onRowsInserted()` が最後に確定した行を選んでスクロールする。解析中は選択の変更（`onCurrentRowChanged()`）を `rowSelected` で知らせない（選んだ手の説明は更新する）。棋譜は解析の進み具合に合わせて `KifuAnalysisController` が移す。解析の進みは `RunState{Idle, Running, Stopped, Completed, Stored}` 1つで操作列（`KifuAnalysisControlBar`）が持ち、パネルの `beginAnalysis()` で解析中、`finishAnalysis(completed)` で中止か完了、`showStoredResults()` で棋譜に残した結果の表示にする（進み具合の文・中止ボタンもこの値で決まる）。

#### 列幅の自動調整

列幅は表（`KifuAnalysisTableView`）が決める。`reflowColumns()` は間隔0の単発タイマー（`m_reflowTimer`）で遅延実行され、モデル変更のバーストに対して効率的にリフロー処理を行う。各列に最小幅（指し手 140, 判定 70, 損失 100, 形勢 190, 最善手 120, 盤面 40）を設定し、利用者が調整した列幅は保つ。文字の大きさを変えた・結果を置き換えた・並べ替えたときは全行を測り直し、内容に合わせて縮みもする（A+ で広げた幅を下限にしない）。行を足した・変えただけなら、その行だけを測って今の幅から広げる。

#### フォントサイズの永続化

A-/A+ ボタンで8pt〜24ptの範囲でフォントサイズを調整でき（表と選んだ手の説明）、変更のたびに `AnalysisSettings::kifuAnalysisResultsFontSize`（`KifuAnalysis/fontSize`）へ保存される。棋譜解析ダイアログの文字の大きさは別の `kifuAnalysisDialogFontSize`（`KifuAnalysis/dialogFontSize`）で、片方の A-/A+ はもう片方に移らない（以前の版は1つのキーを共有していたので、保存してある値は結果ドックが引き継ぐ）。大きさは `FontSizeHelper` が持ち、ボタンは `FontSizeControl` で結ぶ。未保存のときは 10pt から始め、範囲外の保存値は 8〜24 に収める。列幅は、利用者がドラッグした列だけを `ColumnWidthMemory` が `AnalysisSettings::kifuAnalysisColumnWidths()`（`ListSetting<int>`。以前の版の1つの値の保存は初めて読むときに配列に移し、列を組み替える前の8列・7列の保存は指し手と候補手の幅だけを今の列へ移す）に保存し、表を作るときに戻す（0 の列は内容に合わせる）。判定の基準と用語のダイアログの大きさと文字の大きさは `kifuAnalysisHelpDialogSize`・`kifuAnalysisHelpDialogFontSize`（`DialogFontScale`）。ドックの位置・大きさ・浮動・表示は、ほかのドックと同じく `DockRegistry::saveStates()` が `DockSettings::setDockState()` で保存し（グループは `KifuAnalysisResultsDock`）、起動時に `DockRegistry::createAll()` が `DockSettings::dockState()` から戻す。

### 9.9 KifuAnalysisListModel — 解析結果テーブルモデル

**ソース**: `src/models/kifuanalysislistmodel.h`, `src/models/kifuanalysislistmodel.cpp`

`QAbstractTableModel` の派生の7列テーブルモデルである。解析結果の各行を `KifuAnalysisRow` の値で持ち（1行が、その手を指した後の局面の解析結果）、`appendRow()` で末尾に足し、`clear()` で消す。`row(int)` は指定行を返す（範囲外は nullptr。行を足す・消すまで有効）。手・候補手・読み筋の表示は表記の設定に合わせてモデルが作り、`KifuPresentation::revision()` が変わるまで覚えておく（選んだ手の説明・まとめも `moveText`・`candidateText`・`pvText` で同じ表記を使う）。

読み筋の列には、行の局面（指した後）の読み筋ではなく、その手を指す前の局面の読み筋を出す。先頭の手が「最善手（指す前）」の列の手になり、最善手とその後の進行を同じ行で読める。その読み筋を持つ行は `bestLineRow(row)`（直前の行がその局面の解析結果で、読み筋があるときだけ直前の行。開始局面・解析範囲の先頭・直前の局面が定跡の行は -1）で、読み筋の列の文字（`bestLineText`）・「盤面」のボタン（`AnalysisResultsPanel` が `boardRequested` でその行を知らせる）・選んだ手の説明の「最善の進行」・右クリックの「読み筋の最初の手を定跡に登録」（`JosekiRegistrationController::onAnalysisRowContextMenu`）がこれを使う。行の局面からの読み筋（`pvText(row)`）は、選んだ手の説明の「実戦の進行」に出す。判定・損失・形勢の列は、文字（DisplayRole）のほかに描き分けに使う値を独自の役割（`VerdictRole`・`LossRole`・`BalanceRole`・`JudgementRole`）で返す。

#### 列定義

列は `KifuAnalysisListModel::Column` で表す（パネルも列番号を直接書かずにこの enum を使う）。見出しの括弧の中に何から見た値か（どの局面の値か）を書く（2行にすると下段のドックで表の行が減るので1行）。

| 列（`Column`） | ヘッダー（日本語） | ヘッダー（英語） | 文字（DisplayRole） |
|----|------------------|-----------------|-------------|
| 0 `MoveColumn` | 指し手 | Move | 手数と `move`（表記の設定に合わせる） |
| 1 `QualityColumn` | 判定 | Quality | `verdictName(verdict())`（緩手・疑問手・悪手・最善手・定跡） |
| 2 `LossColumn` | 損失（指した側） | Loss (mover's view) | `lossText()`（指した側の勝率の下がり幅 `winRateLoss()`。「53.5%」、詰み逃し・詰まされる、比べられなければ `-`） |
| 3 `EvaluationColumn` | 形勢（先手から見た評価値） | Position (Black's score) | `evaluationText()`（符号付きの3桁区切り。詰みは「3手詰」）。形勢の言葉は `JudgementRole` |
| 4 `CandidateColumn` | 最善手（指す前） | Best move (before) | `candidateMove`（最善手と同じ手は「指し手と同じ」） |
| 5 `BoardColumn` | 盤面 | Board | 読み筋の列に盤で見られる読み筋のある行だけ「盤面」（ボタンには盤の印を描く） |
| 6 `PvColumn` | 読み筋（指す前） | PV (before the move) | `bestLineText()`（指す前の局面の読み筋 `bestLineRow(row)` の `pv`。表記の設定に合わせる。無ければ、定跡の手は「（定跡）」、ほかは空） |

#### 判定と損失

`KifuAnalysisRow::evaluate()` が1行の判定と損失をまとめて決める（`verdict()`・`moveQuality()`・`winRateLoss()`・`mateSwing()` はその値）。`verdict()` は、開始局面は `None`、定跡は `Book`、候補手と同じ手は `Best`、それ以外は `moveQuality()`（指した側の勝率の下がり幅が 5% 以上で緩手、10% 以上で疑問手、20% 以上で悪手。境目は `kInaccuracyLoss`・`kMistakeLoss`・`kBlunderLoss`）である。規則そのものは kifu/model の `MoveJudgement::judge()` にあり、結果の表・評価値グラフ・コメント・過去の悪手の復習帳が同じ判定を使う。勝率は `UsiScore::winRatePercent()`（評価値グラフの「勝率」と同じ式。詰みは 100% か 0%）で求める。評価値の点数で決めると、勝敗の決まった後の大きな揺れがすべて悪手になるので、勝率で決める。詰みが絡む手（`mateSwing()`: 勝ちの詰みを逃した・詰まされる局面にした）は、勝率が動かなくても緩手にする。評価値が上がった手と候補手と同じ手の損失は 0 で、平均損失にも同じ値を使う。損失の大きかった手は `largestLosses(count)`（判定の重い順、同じ判定なら損失の大きい順）。基準の考え方は [kifu-analysis-judgment.md](kifu-analysis-judgment.md)。

#### 一致判定

実際の指し手と候補手が同じかは、表記の文字列ではなく、指し手の USI（`lastUsiMove`）と候補手の USI（`candidateUsi`）が等しく、かつ指す前の局面（`beforeSfen`）と候補手の局面（`candidateSfen`）が同じかで判定する（`KifuAnalysisRow::matchesCandidate()`）。一致していれば判定の列に「最善手」の札、最善手の列に「指し手と同じ」が表示される。

#### judgementText() — 形勢判断

先手から見た評価値（`UsiScore`）から形勢判断の文字列を生成する静的メソッド。段階の境目は `kAdvantageLimits`（100・300・600・1000）、段階の言葉は `advantageName(level)` の1か所で、判定の基準と用語のダイアログのものさしと表もこれを使う。

```
|score| <= 100  → "互角"             （Even）
|score| <= 300  → "[side]：やや有利"  （Slight）
|score| <= 600  → "[side]：有利"     （Better）
|score| <= 1000 → "[side]：優勢"     （Superior）
|score| > 1000  → "[side]：勝勢"     （Winning）
詰み            → "先手勝ち" / "後手勝ち"（Black wins / White wins）
```

`[side]` は "先手" または "後手" であり、評価値の符号で判定する（正=先手有利、負=後手有利）。評価値がない（定跡・未取得）ときは空文字列を返す。形勢の棒の長さは `balance()`（評価値 ÷ `kBalanceFullScale`（1000。勝勢の境目）を −1〜1 に収める。詰みは端まで）。

#### KifuAnalysisRow — 結果の1行

**ソース**: `src/models/kifuanalysisrow.h`

1局面の解析結果を持つ構造体（QObject ではない）。`KifuAnalysisRowPresenter` が作り、作った後は変えない。表示する文字列（表記の設定に合わせた手・読み筋、「3手詰」・形勢・判定の名前）は表のモデルが作る。

| フィールド | 型 | 説明 |
|-----------|-----|------|
| `move` | `QString` | 指した手（棋譜の表記 `RecordEntry::displayText`。手数・分岐の印は表が付ける） |
| `branch` | `bool` | 指した手に分岐がある（棋譜欄と同じ印を付ける） |
| `book` | `bool` | 定跡（読み筋の代わりに「（定跡）」を出す） |
| `lastUsiMove` | `QString` | 指した手（USI。読み筋の盤で強調する） |
| `beforeSfen` / `sfen` | `QString` | 指す前の局面・指した後の局面（読み筋の始まり） |
| `evaluation` / `previousEvaluation` | `UsiScore` | 先手から見た評価値と、直前の解析局面の評価値（定跡・未取得は None） |
| `pv` | `PvText` | 読み筋（表記は表のモデルが作る。PvBoardDialog にもこの値を渡す） |
| `candidateMove` / `candidateUsi` / `candidateSfen` | `QString` | 候補手（直前の行の読み筋の最初の手）の漢字表記・USI・指す局面 |

### 9.10 エンジン管理の違い：AnalysisSession 経由 vs 直接 Usi

analysis層の機能は、エンジンの使い方が2つに分かれている。

```
検討モード / 詰将棋探索
  │
  └── ConsiderationUiController / TsumeSearchUiController
        → AnalysisSession::start(AnalysisOptions)
                          │
                          └── EngineSlots の枠 E1 に Usi を作って起動
                              go infinite / go mate を送信

棋譜解析モード
  │
  └── KifuAnalysisController → KifuAnalysisSession → EngineAnalysisRunner
        │
        ├── 枠 E1 に作った Usi の session() を実行器に貸す（リースは KifuAnalysisSession が持つ）
        ├── 局面ごとに UsiEngineSession::search（position + go infinite、思考時間で stop）を頼む
        └── 独自の position/go infinite/stop サイクルを実行（CLI の analyze-kifu と同じ実行器）
```

**検討・詰将棋探索**: `AnalysisSession` が、対局の司令塔（`MatchCoordinator`）と共有するエンジンの枠（`EngineSlots` の E1）でエンジンを管理する。対局と同じ枠を使うため、エンジンの起動・初期化・シャットダウンが統一されており、思考情報・通信ログも E1 のモデルに出る。対局と検討は同時には動かない（`AnalysisSession` は始めるときに枠のエンジンを破棄し、ほかの持ち主には `engineRevoked` で知らせる。自分の枠をほかの処理に取られたら `engineRevoked` を受けてセッションを終える）。

**棋譜解析**: 複数局面を逐次解析する必要があり、局面の列の実行器 `EngineAnalysisRunner`（CLI と共通）が独自の position/go/stop サイクルを制御する。エンジンは `KifuAnalysisSession` が枠 E1 に作ってリースを持ち（`acquire(this, 1, ...)`）、その `session()` を実行器に貸す（テストでは `Deps::engine` で注入できる）。検討・対局などに枠を取られたら `engineRevoked` を受けて（`onEngineRevoked()`）解析を止める。実行器は解析が終わるとエンジンを終わらせ、`KifuAnalysisSession` が `Usi::quit()` で思考情報の表示も消す。思考情報・通信ログの表示は枠 E1 の持ち主が結ぶ。

### 9.11 詰みの問い合わせ（MateOracle）と詰将棋の生成

**ソース**: `src/engine/mateoracle.h/.cpp`、`src/tsume/solver/matequeryloop.h/.cpp`、`src/tsume/solver/tsumecertificationpipeline.h/.cpp`、`src/tsume/solver/tsumeverificationjob.h/.cpp`、`src/tsume/solver/tsumemateengineclient.h/.cpp`、`src/tsume/solver/tsumelocalsolver.h/.cpp`、`src/tsume/gen/tsumeshogigenerator.h/.cpp`、`src/tsume/gen/tsumeretrogradegenerator.h/.cpp`、`src/tsume/gen/tsumeretrogradebeam.h/.cpp`、`src/tsume/gen/tsumeretrogradescreener.h/.cpp`、`src/tsume/gen/tsumeretrogradeops.h/.cpp`

詰将棋の部品は analysis 層から独立した tsume 層（`src/tsume/`）にあり、共通の探索・検証の `solver/`、詰将棋対局・問題一覧の `play/`、局面生成の `gen/` に分かれる（`play/` と `gen/` は `solver/` だけを使い、互いに参照しない。1.5節）。

思考の表に出さない詰みの問い合わせは `MateOracle`（エンジン1台。`UsiEngineSession` を持つ）に頼み、答えを `MateAnswer`（`Mate`・`NoMate`・`Unknown`・`Unsupported` と手順）で受ける。打ち切りの方針（制限時間＋5秒で stop を送り、その後3秒答えなければ `timedOut`）は `UsiSearchRequest::mate()` の1か所で決める。

| 使う部品 | 問い合わせ方 |
|---|---|
| `MateSearchRunner`（CLI の詰み探索。`src/cli/`） | `ask()` を1回。答えの種類は `kindName()` で `mate`・`nomate`・`unknown`・`notimplemented` にする |
| `TsumeVerificationRunner`（CLI の余詰検査。`src/cli/`） | `TsumeVerificationJob`（`OnTimeout::RetryLonger`。答えの出ない問い合わせが残れば、時間の残る限り上限を延ばして調べ直す）を `AsyncMateQueryDriver` で回す（詰みエンジンの設定は `TsumeMateEngineClient::requiredOptions()`） |
| `TsumeshogiGenerator`（詰将棋の生成・ランダム配置） | 候補ごとに `TsumeCertificationPipeline`（`Policy::candidate()`）を `AsyncMateQueryDriver` で回す（内蔵の証明数探索を使うときは `TsumeMateEngineClient`）。生成器は候補の待ち行列・問い合わせの中継・結果の集計（重複の除外・上限・進捗）だけを行う。条件の範囲・既定値・目標手数の奇数の規則は services の `TsumeshogiSettings::GeneratorLimits`（手数 1〜301 の奇数など）と設定の宣言（`BoundedSetting`）だけで決め、生成ダイアログの欄・CLI の `generate-tsume` の引数・`Settings::normalized()`（`start()` が渡された条件を収める）が使う |
| `TsumeRetrogradeGenerator`（詰将棋の生成・逆算/編集） | エンジンとの接続は `TsumeMateEngineClient`（`MateOracle` を持ち、期限までに答えなければまず `MateOracle::recoverAfterTimeout()` でプロセスを残したまま立て直し、だめなら起動し直す。答えのない期限切れが続いたら1手詰の局面で生きているかを確かめ、答えなければ生成を中止する）。成長フェーズは内蔵探索の事前選別（`TsumeRetrogradeScreener::screen()`。探索は `TsumeLocalSolver`）と `ask()`・成長キャッシュ（`m_fastCache`）で進め、目標手数到達後の厳密証明（`TsumeCertificationPipeline`。`certifierPolicy()` の `Policy::strict()`）は置換表をリセットしたうえで `go mate infinite` を期限まで待つ問い合わせ（自然終了のみ確定）と厳密キャッシュ（`m_strictCache`。`TsumeMateCache`）を使う。GUI の逆算・編集モードと CLI の `grow-tsume` が共用し、チェックポイントの原子的保存・再開や除外ファイルに対応する |
| `TsumeAnalysisService`（詰将棋対局・問題一覧の判定。`src/tsume/play/`） | 外部エンジン1台の `TsumeMateEngineClient` と内蔵探索を共有し、`TsumeMateEngineClient::ask()` で `go mate infinite` を期限まで待つ（stop は送らない） |

`TsumeCertificationPipeline`（手数の確認 → 唯一解の検査 → 駒の除去 → 除いた局面の検査 → 採択／棄却の4段階。ランダム生成の候補と逆算の厳密証明の違いは `Policy`（`candidate()`・`strict()`・`localStrict()`）で決め、最終手一意・駒余り禁止・全1枚除去・JSON チェックポイント保存/復元も持つ）と `TsumeVerificationJob`（総予算と1回の上限つきの唯一解の検査）は引き出し型の問い合わせ元 `MateQuerySource`（`nextQuery()`・`submit(answer, elapsedMs)`・`isDone()`）で、Qt のイベントループもエンジンも知らない。テスト（`tests/tst_tsumeshogi_verification.cpp`・`tests/tst_tsumeshogi_retrograde.cpp`）は代用エンジンの答えで直接進める。アルゴリズムと採択条件の詳細は [詰将棋局面自動生成機能](tsumeshogi-generator.md) を参照。

<!-- chapter-9-end -->

---

<!-- chapter-10-start -->
## 第10章 UI層：プレゼンテーション

`src/ui/` 配下には、MainWindow からビジネスロジックを分離するためのクラス群が、表示への反映（`presenters/`）・利用者操作の処理（`controllers/`）・動作状態からの規則（`policy/`）・ドック（`docks/`）のディレクトリに分けて配置されている。本章ではそれぞれの役割分担と、各クラスの責務を解説する。シグナルの接続は、部品を持つドメインモジュール（`src/app/modules/`）の `wireInternal()`・`wireMenuActions()` と、合成ルート `MainWindowComposer` の `wireCrossModule()` が受け持つ（10.4 節）。

### 10.1 3カテゴリと接続の役割分担

UI層は **Presenters**（データ→表示変換）、**Controllers**（UIイベント処理）、**Coordinators**（複数オブジェクト間の調整。専用のディレクトリは持たず、`controllers/`・`policy/`・`docks/` と下の層にある）の3カテゴリで構成され、シグナル/スロットの接続は app 層のドメインモジュールと合成ルートがまとめて行う。

```mermaid
graph TB
    subgraph UI層
        direction TB

        subgraph Presenters["Presenters（11種）"]
            direction LR
            P1[KifuDisplayPresenter]
            P2[PlayerInfoPresenter]
            P3[TimeDisplayPresenter]
            P4[EngineDisplayPresenter]
            P5["... 他7種"]
        end

        subgraph Controllers["Controllers（41種）"]
            direction LR
            C1[BoardMoveController]
            C2[BoardSyncController]
            C3[KifuAnalysisController]
            C4[PvBoardController]
            C5["... 他37種"]
        end

        subgraph Wiring["接続（app 層）"]
            direction LR
            W1["各モジュールの wireInternal()<br/>wireMenuActions()"]
            W2["MainWindowComposer::<br/>wireCrossModule()"]
        end

        subgraph Coordinators["Coordinators（複数オブジェクトの調整）"]
            direction LR
            Co1[DialogLauncher]
            Co2[KifuLoader]
            Co3[CsaGameUiController]
            Co4[UiStatePolicyManager]
            Co5["... DockRegistry など"]
        end
    end

    Model["Model層\n(MatchCoordinator, AnalysisSession,\nKifuDocument 等)"]
    View["View層\n(ShogiView, RecordPane,\nThinkingPanel 等)"]
    MW["MainWindowComposer"]

    Model -->|データ変更| Presenters
    Presenters -->|表示更新| View
    View -->|ユーザー操作| Controllers
    Controllers -->|状態変更| Model
    Wiring -.->|connect()| Presenters
    Wiring -.->|connect()| Controllers
    MW -->|起動時に生成| Wiring
    MW -->|起動時に生成| Coordinators
    Coordinators -->|複数オブジェクト調整| Presenters
    Coordinators -->|複数オブジェクト調整| Controllers
```

数は `src/ui/presenters/`・`src/ui/controllers/` のヘッダーの数である（Presenters には盤の矢印の切り替え `BoardArrowActions` と知らせの出し手 `NotificationPresenter`、Controllers には未確定の編集の確定 `PendingDocumentEditors` などの補助を含む）。

#### 各カテゴリの責務

| カテゴリ | 責務 | 方向 | 典型的なパターン |
|---------|------|------|----------------|
| **Presenters** | Model のデータを View に反映する | Model → View | `syncToCurrentNode()`, `refresh()` |
| **Controllers** | UI イベントを受け取り、Model の状態を変更する | View → Model | `playMove()`, `onPvRowClicked()` |
| **接続** | シグナル/スロット接続をまとめて行う | 横断的 | `wireInternal()`, `wireMenuActions()`, `wireCrossModule()` |
| **Coordinators** | 複数オブジェクト間の複雑な調整を行う | 横断的 | `startGame()`, `loadFileAsync()` |

### 10.2 Presenters — データの表示変換

Presenters は「Model → View」の単方向データフローを担当する。Model 側のデータ変更を受け取り、対応する View ウィジェットに反映する。

#### 一覧

ソースはすべて `src/ui/presenters/` にある。

| Presenter | ソース | 責務 |
|-----------|--------|------|
| `KifuDisplayPresenter` | `kifudisplaypresenter.h` | 棋譜欄・分岐候補欄・分岐ツリーに、表示中の手と手順を映す |
| `PlayerInfoPresenter` | `playerinfopresenter.h` | 盤の対局者名を出す（対局中は対局者、対局していなければ対局情報の名前） |
| `JosekiOpeningPresenter` | `josekiopeningpresenter.h` | 表示中の手順の戦型・囲いをステータスバーに出す（押されたコースは `courseRequested` で知らせ、`JosekiStudyUiController` が開く） |
| `TimeDisplayPresenter` | `timedisplaypresenter.h` | 対局時計の表示。残り時間の表示と、秒読み時の緊急表示を行う |
| `EvaluationGraphPresenter` | `evaluationgraphpresenter.h` | 評価値グラフの点（`EvaluationSeries`）を持つ唯一の書き手。対局・通信対局・棋譜解析の評価値と、表示中の手数を評価値グラフに出す |
| `CandidateArrowPresenter` | `candidatearrowpresenter.h` | 対局と検討のエンジンの読み（思考の表・検討の表から）と定跡手の矢印を盤に描く。どれを出すかは `BoardArrowActions` の `QAction` だけを読む（第9章） |
| `EngineDisplayPresenter` | `enginedisplaypresenter.h` | エンジンの表示の持ち主。枠 E1・E2 のエンジンとモデルの結び、検討の表示（実行の状態・情報欄・検討の表）、2つ目のエンジン欄と評価値グラフの系列名、表示の消去（`clearAll()`） |
| `UsiModelBinding` | `usimodelbinding.h` | エンジン1台（`Usi`）の思考情報・情報欄の値・通信ログを、表示のモデルへ反映する。エンジンを親にして作り、エンジンと一緒に破棄される |
| `KifuAnalysisRowPresenter` | `kifuanalysisrowpresenter.h` | 棋譜解析の1局面の結果を結果の表の1行にする（第9章） |
| `BoardArrowActions` | `boardarrowactions.h` | 盤の矢印を出すかの4つの checkable な `QAction`（手番側・先読み側・検討・定跡手）。設定から戻し、変わるたびに保存する |
| `NotificationPresenter` | `notificationpresenter.h` | ui・app の知らせ（情報・警告・エラー）の唯一の出し手（10.5 節） |

棋譜解析結果のドックの中身（`AnalysisResultsPanel`）、思考タブの表（`ThinkingTableView`）とその基底の読み筋の表（`PvTableView`）・`ThinkingPanel` は、部品として `src/widgets/` にある。

#### KifuDisplayPresenter — 棋譜リスト表示

**ソース**: `src/ui/presenters/kifudisplaypresenter.h`, `src/ui/presenters/kifudisplaypresenter.cpp`

棋譜欄（`KifuRecordListModel`）・分岐候補欄（`KifuBranchListModel`）・分岐ツリーの図（`BranchTreeView`）を、表示中の手（`KifuNavigationState`）に合わせるプレゼンターである。状態の写しは持たず、毎回 `KifuNavigationState` から作る。`KifuNavigationState::changed` と `LiveGameSession::activeChanged` を `refresh()` につなぐ。分岐ツリーの図にはコンストラクタで1度だけ `setTree(tree)` でツリーを渡し、図はツリーの変更を自分で受けて描き直す（このクラスは表示中の手を伝えるだけ）。ツリーの構造の変更は棋譜欄の分岐の印（`refreshBranchMarks()`）にもつなぐ。

| メソッド | 説明 |
|---------|------|
| `refresh()` | 棋譜欄の手順（対局中は対局の最新の手まで、それ以外は選んでいる手順の終わりまで）、分岐候補欄の候補と選択を合わせ、分岐ツリーの図に表示中の手を `setCurrentNode(nodeId)` で伝える |

```
選択変更のデータフロー:

ユーザーが棋譜リストの行をクリック
  → RecordPane::mainRowChanged
     → KifuNavigationController::selectRecordRow(row)
        → 移る前の確認を通し、KifuNavigationState の表示中の手を動かす
           → KifuNavigationState::changed
              ├── KifuDisplayPresenter::refresh()  … 棋譜欄・分岐候補欄・分岐ツリー
              ├── BoardSyncController::syncToCurrentNode()  … 盤とハイライト
              ├── CommentController::showCurrentComment()  … コメント表示
              └── EvaluationGraphPresenter::showCurrentPly()  … 評価値グラフの縦線
```

ナビゲーションの操作（ボタン・分岐候補・分岐ツリー・評価値グラフ）は `KifuNavigationController` が受け、表示の更新は行わない。確認でやめたときは `navigationRejected()` を出し、`KifuDisplayPresenter::refresh()` がクリックした行の強調を表示中の手に戻す。

#### PlayerInfoPresenter — 対局者名

**ソース**: `src/ui/presenters/playerinfopresenter.h`, `src/ui/presenters/playerinfopresenter.cpp`

盤の対局者名を出すプレゼンターである（表示だけ）。対局者（`MatchPlayers`、[5.6節](#56-matchplayers--対局者)）と対局情報は棋譜の文書（`KifuDocument`、8.5節）が持ち、このクラスは読むだけで書き換えない。盤の対局者名は、対局中は対局者、対局していなければ対局情報の名前（どちらも空なら「先手」「後手」）にする。名前の決め方は静的関数 `boardName(document, activity, side)` の1つで、読み筋盤（`PvBoardController::showPvBoard()`）も同じ名前を出す。エンジンの表示（通信ログの見出し・2つ目のエンジン欄・検討タブ・評価値グラフの系列名）は `EngineDisplayPresenter` が受け持つ。

`Deps` は `document`（`const KifuDocument*`）・`activity`（`const AppActivityState*`。対局中か）・`shogiView` の3つ。

公開の関数は `boardName()` だけ。文書の知らせ（`playersChanged`・`headerReset`・`headerEdited`・`headerValueSet`）と動作状態の `changed` を自分でつなぎ、そのたびに `refresh()` で求め直す（対局中なら文書の対局者 `KifuDocument::players()`、対局していなければ対局情報の名前 `KifuDocument::headerPlayerName()`）。ほかの部品は盤の名前を書き込まない。

対局情報（開始日時・対局者・手合割・持ち時間・終了日時）を作るのは文書（`KifuDocument::beginMatch()`・`recordMatchEnd()`）で、手合割は開始局面から `GameInfo::handicapLabel()` で求め、駒落ちなら対局情報の見出しを下手・上手にする。対局情報欄（`GameInfoPane`）は合成ルートが作り、文書の対局情報を編集する画面としてつなぐ（8.5節）。エンジン名をどこに出すかは 12.7 節を参照。

#### TimeDisplayPresenter — 対局時計

**ソース**: `src/ui/presenters/timedisplaypresenter.h`, `src/ui/presenters/timedisplaypresenter.cpp`

対局時計の表示を管理するプレゼンターである。コンストラクタで時計の `ShogiClock::timeUpdated` を自分の `showClock()` に直接つなぎ、残り時間のフォーマットと表示を行う（司令塔は中継しない）。ローカル対局は対局の時計、通信対局はサーバーの残り時間を写した表示用の同じ時計で、どちらも同じ時計を見る。時計そのもの（`ShogiClock`）は合成ルートが作り、持ち時間の決まりは対局の司令塔（ローカル対局は `MatchCoordinator::start()` の `applyTimeSettings()`、12.8 節。通信対局は `CsaGameCoordinator`）が入れる。対局情報と棋譜に書く持ち時間・開始終了日時は、棋譜の文書が対局情報に書く（`KifuDocument::beginMatch()`・`recordMatchEnd()`）。

| 処理 | 説明 |
|------|------|
| **時間フォーマット** | ミリ秒を `HH:MM:SS` 形式に変換して `ShogiView` の時計欄（`chrome()`）に表示。無制限対局では「消費 …」と累積消費時間を表示 |
| **秒読み緊急表示** | 手番側の残り時間から緊急度を求め（`urgencyFor()`）、`chrome()->setUrgency()` で表示を変える |

手番の強調は盤のビューが盤の手番から決めるので、このクラスは扱わない。

```
ShogiClock::timeUpdated()（tick・状態の変化・ShogiClock::notifyTimeUpdated()）
  → TimeDisplayPresenter::showClock()（時計の今の残り時間と手番を読む）
  → showTimes(blackMs, whiteMs, sideToMove)
     → fmt_hhmmss() で時間文字列に変換（最後の値と手番を覚えておく）
     → updateUrgencyStyles() で秒読み緊急表示
     → ShogiView に反映

盤を反転したとき（MainWindowAppearanceController::flipBoard）
  → TimeDisplayPresenter::refresh() で、覚えておいた値と手番で描き直す
```

#### EvaluationGraphPresenter — 評価値グラフ

**ソース**: `src/ui/presenters/evaluationgraphpresenter.h`, `src/ui/presenters/evaluationgraphpresenter.cpp`

評価値グラフの点（`EvaluationSeries`、`src/models/evaluationseries.h`）を持ち、点を足す・消す・系列の名前を付けるのはこのクラスだけである。グラフ（`EvaluationChartWidget`）は `setSeries()` で渡された点を描くだけで、点の追加・削除・名前の変化はモデルのシグナル（`scoreAdded`・`scoresTrimmed`・`labelsChanged`）で受ける。棋譜をたどるときは縦線を表示中の手数に合わせる。

`EvaluationSeries` は評価値を先手から見た値で持つ（系列は2本）。エンジンの評価値はそれを出した側から見た値なので、先手から見た値への直しは core の `UsiScore::blackView()` で行う（棋譜解析の結果の表・CLI と同じ）。棋譜解析の点なら、解析した手順の末尾の手のノード ID（`analysisLineEnd()`）と見出しに出す手順の名前（`analysisLineName()`。「本譜」「分岐 N」）、悪手・疑問手の印（`moveMarks()`。`MoveMark` は点の上に描く「24手目 △１三角 疑問手」の文と、勝率の下がり幅。文字が重なる所では下がり幅の大きい手の文を残す）も持つ。

| メソッド | 説明 |
|---------|------|
| `plotEngineScore(side, ply, score)` | エンジンが指した手の評価値を足す（3つの対局をまとめた `GameChannels::engineMovePlayed` からつなぐ）。先手の手は1つ目の系列、後手の手は2つ目の系列に置く。`score` は指した側から見た値で、先手から見た値への直しは `EvaluationSeries` が行う |
| `beginAnalysis(engineName, lineEndNodeId)` | 棋譜解析を始める（点を消し、1つ目の系列名を解析のエンジン名にし、解析する手順（末尾の手）とその名前を付ける。`KifuAnalysisController` から）。分岐ツリーの形が変わるたび（`nodeAppended`・`childrenReordered`・`subtreeRemoved`・`reset`）に手順の名前を付け直す |
| `plotAnalysisScore(ply, blackScore)` | 棋譜解析の ply 手目の評価値（先手から見た値）を1つ目の系列に足す |
| `showCurrentPly()` | 縦線を表示中の手の手数に合わせる（`KifuNavigationState::changed` から）。対局中の手は評価値の点を足すときに描くので動かさない |
| `trimToPly(maxPly)` | 指定手数より後の点を消す（待った・途中局面からの再開。`MatchCoordinator::movesUndone` から） |
| `clear()` | グラフを空にする（局面編集の開始時など） |
| `setEngine1Name()` / `setEngine2Name()` | 系列名（凡例のエンジン名。`EngineDisplayPresenter` が設定する） |
| `series()` | グラフの点（グラフ・テストが読む） |

グラフの横軸の長さは、表示中の手順の行数（終局行を含む）- 1 と現在の手数の大きいほうから求める。

#### EngineDisplayPresenter と UsiModelBinding — エンジンの表示

エンジンは表示のモデルに触れない。`EngineDisplayPresenter`（`enginedisplaypresenter.h`）が、エンジンの枠（`EngineSlots`）にエンジンが入るたびに `UsiModelBinding` を作り、エンジンのシグナルを思考の表（先頭に足す）・検討の表（multipv の行を更新する）・情報欄と通信ログ（`EngineStatusModel`）へ反映する。検討の間は E1 のエンジンの読み筋を検討の表にも出す（候補手の数は `AnalysisSession` に合わせる）。

`EngineDisplayPresenter` はエンジンの表示の持ち主で、ほかの部品はエンジンの表示を直接変えない。

| 表示 | 決め方 |
|------|--------|
| 思考の表・情報欄・通信ログ（E1・E2） | 枠にエンジンが入るたびに `UsiModelBinding` で結ぶ（`EngineSlots::enginesChanged`）。枠の表示の消去の要求（`displayClearRequested`）で通信ログ・情報欄・思考の表を消す |
| 検討タブ（実行の状態・情報欄・検討の表） | `AnalysisSession` の知らせだけから決める。`considerationSearchStarted` で E1 の読み筋を検討の表へ出し、検討タブと思考タブの情報欄を E1 のモデルにして `setRunState(Running)`、`considerationWaitingStarted` で `Waiting`、`considerationModeEnded` で `Idle`、`considerationResultsCleared` で検討の表を消す。検討中かどうかの正本は `AnalysisSession::isConsidering()` |
| 2つ目のエンジン欄・評価値グラフの系列名 | 対局では文書の対局者（`KifuDocument::playersChanged`）から決める（2つ目のエンジン欄はエンジン同士の対局だけ、系列名は先手・後手のエンジン名）。検討・詰み探索では `AnalysisSession::engineNamesChanged` から（2つ目のエンジン欄を隠し、1つ目の系列名・検討タブ・思考タブのエンジン名をそのエンジンにする） |
| 表示の消去 | `clearAll()` が情報欄（結んでいるエンジンの名前は残す）・思考の表・検討の表・棋譜解析の結果・エンジン名の代わりの表示を消し、検討タブを `Idle` に戻す（文書の置き換えで呼ぶ）。USI/CSA の通信ログ窓は `clearEngineLogs()` が対局を始めるときに消す |

### 10.3 Controllers — UIイベント処理

Controllers は「View → Model」方向のイベント処理を担当する。ユーザー操作やUIイベントを受け取り、対応するModel層の状態を変更する。多くは `QObject` を継承し、`Deps` 構造体で依存を受け取る。

#### 一覧

ソースはすべて `src/ui/controllers/` にある。

| Controller | ソース | 責務 | 主な操作対象 |
|-----------|--------|------|------------|
| `BoardMoveController` | `boardmovecontroller.h` | 盤上で指した手を、動作状態に合わせて処理する（局面編集・棋譜の変化の記録・通信対局・対局） | `BoardInteractionController`, `GameBoard`, `MatchCoordinator` |
| `BoardSyncController` | `boardsynccontroller.h` | 盤面表示の同期。表示中の手の局面を盤に合わせ、その手をハイライトする | `KifuNavigationState`, `ShogiBoard`, `BoardInteractionController` |
| `ConsiderationUiController` | `considerationuicontroller.h` | 検討タブの操作（開始・中止・エンジン設定・条件の変更）を検討のセッションへ伝える。表示には触れない | `ConsiderationPanel`, `AnalysisSession` |
| `KifuAnalysisController` | `kifuanalysiscontroller.h` | 棋譜解析の条件ダイアログ、解析の進み具合の表示、結果の行の選択（第9章） | `KifuAnalysisSession`, `AnalysisResultsPanel`, `EvaluationGraphPresenter` |
| `KifuAnalysisCommentController` | `kifuanalysiscommentcontroller.h` | 棋譜解析の結果を棋譜のコメントに書き込む・消す、開いた棋譜のコメントから結果の表に戻す（§9.6） | `KifuAnalysisController`, `KifuDocument`, `OperationPolicy` |
| `TsumeSearchUiController` | `tsumesearchuicontroller.h` | 詰み探索の条件ダイアログと探索の開始（第9章） | `AnalysisSession` |
| `LanguageController` | `languagecontroller.h` | 表示言語・棋譜表記の切り替えと再起動の案内 | `QAction`（言語・表記メニュー） |
| `PvBoardController` | `pvboardcontroller.h` | 読み筋行クリック時のPV盤面ダイアログ表示（棋譜解析の結果の行も `showPvBoard()` で開く） | `ShogiEngineThinkingModel`, `PvBoardDialog` |
| `PvVariationController` | `pvvariationcontroller.h` | 思考・検討の表と棋譜解析の結果の表の右クリックから、読み筋を棋譜の変化として足す | `BranchTreeEditController`, `KifuNavigationState`, `KifuAnalysisListModel` |
| `UsiCommandController` | `usicommandcontroller.h` | 手動USIコマンドの送信 | `EngineSlots`, `UsiLogPanel` |
| `MatchCommandController` | `matchcommandcontroller.h` | 投了・中断・すぐ指させる・入玉宣言（確認・宣言・結果の表示）を、どの対局でも同じ手順で今の窓口へ送る | `GameChannels`, `KifuDocument` |
| `JosekiWindowController` | `josekiwindowcontroller.h` | 定跡ウィンドウの生成・更新と、定跡手から着手への変換・棋譜への展開 | `JosekiWindow`, `KifuNavigationState`, `BoardMoveController` |
| `JosekiBookController` | `josekibookcontroller.h` | 定跡ウィンドウからの定跡の操作（ファイル・定跡手・マージ・ドロップ・閉じるときの確認） | `JosekiWindow`, `JosekiBookSession`, `KifuNavigationState` |
| `MenuWindowController` | `menuwindowcontroller.h` | メニューバーの項目を集めてメニューウィンドウを作る | `MenuWindow`, `QMenuBar` |
| `BranchTreeEditController` | `branchtreeeditcontroller.h` | 分岐ツリーの右クリックメニューからの分岐の編集と、対局外の盤上の着手の記録 | `KifuBranchTree`, `BranchTreeView` |
| `ImageExportController` | `imageexportcontroller.h` | 盤と評価値グラフの画像のコピー・保存 | `ShogiView`, `EvaluationChartWidget` |
| `MainWindowAppearanceController` | `mainwindowappearancecontroller.h` | 盤を中央に置き、盤の拡大・縮小・反転とツールバーを受け持つ | `ShogiView`, `TimeDisplayPresenter` |
| `SettingsResetController` | `settingsresetcontroller.h` | 全設定の初期化と終了確認 | `SettingsCommon` |
| `JosekiTreeWindowController` | `josekitreewindowcontroller.h` | 定跡ツリーのウィンドウ（構築は `JosekiTreeBuildCoordinator`、開閉と選択の状態は `JosekiTreeBrowseState`） | `JosekiTreeWindow`, `JosekiBookSession` |
| `JosekiRegistrationController` | `josekiregistrationcontroller.h` | 読み筋の最初の手・盤で指した手・対局で指された手の定跡への登録 | `JosekiBookSession` |
| `JosekiStudyUiController` | `josekistudyuicontroller.h` | 定跡学習（コース一覧・学習画面）を開く操作、学習中の局面を主画面の対局と検討へ渡す処理 | `JosekiCourseDialog`, `JosekiStudyDialog` |
| `JosekiCoursePackController` | `josekicoursepackcontroller.h` | 定跡学習の「コース管理」（取り込み・書き出し・削除・フォルダを開く） | `JosekiCoursePackStorage` |

#### BoardMoveController — 盤面操作

**ソース**: `src/ui/controllers/boardmovecontroller.h`, `src/ui/controllers/boardmovecontroller.cpp`

主画面の盤で指した手の行き先（`BoardInputRoute`、`src/board/boardinputroute.h`）。`BoardInteractionController`（`src/board/` 配下の低レベル盤面操作クラス）が決めた移動元・移動先を、今の動作状態（`AppActivityState`）に合わせて処理する。コンストラクタで `BoardInteractionController::setInputRoute(this)` により行き先になり、`AppActivityState::changed` を `BoardInteractionController::cancelPendingClick()` につなぐ（動作状態が変わったら、つまんでいた駒を戻す）。盤のクリック（`ShogiView::clicked`・`rightClicked`）を `BoardInteractionController` につなぐのは `BoardModule::wireInternal()` である。

| `BoardInputRoute` の関数 | `BoardMoveController` での中身 |
|---|---|
| `acceptsInput()` | `OperationPolicy::boardInput()` が `None` でないか |
| `isEditing()` | `OperationPolicy::boardInput()` が `Edit` か（動作状態が `DuringPositionEdit` か） |
| `submit(from, to)` | `playMove(from, to)` |
| `cycle(square)` | 局面編集中（`OperationPolicy::boardInput()` が `Edit`）なら `PositionEditSession::cycleEditPiece(square)` |

主な処理フロー:

```
playMove(from, to)                  ← submit()（盤の操作）から
  ├── Edit → PositionEditSession::applyEditMove()
  ├── None → 受け付けない
  └── Variation・Game
       → BoardInteractionController::moveFromClick() で UsiMove にする（成り・不成の選択もここ）
       → playUsiMove(move)

playUsiMove(move)                   ← playMove()、JosekiWindowController（定跡手）から
  ├── Variation → BranchTreeEditController::recordMove()
  │     （指した手を表示中の手の次の手＝変化として棋譜に記録する）
  └── Game（対局で人間の手番。ローカル・通信）
       → 対局中の窓口（GameChannels::active()）の GameChannel::playMove(move)
       ├── LocalGameChannel → MatchCoordinator::playHumanMove(move): 合法手なら GameBoard::applyMove で指し、Strategy へ
       │     （考慮時間の確定・棋譜への追記・千日手と最大手数の判定・エンジンへの手番渡しは司令塔が行う）。Played
       ├── CsaGameChannel → CsaGameCoordinator::sendHumanMove(move): 合法手ならサーバーへ送る
       │     （通信対局は確認を受けてから確定するので、盤は動かさない）。Sent
       ├── P2pGameChannel → P2pGameCoordinator::playMove(move): 合法手なら署名して相手へ送る
       │     （相手の承認を受けてから確定するので、盤は動かさない）。Sent
       ├── Played・Rejected → BoardInteractionController::onMoveApplied() でハイライトを更新（盤で指したときだけ ok）
       └── Sent → BoardInteractionController::showSentMove(): 盤は変えずに、表示だけを指した後にする
             （ShogiView::showPendingPosition。駒を移動先に出し、直前の手として示す）
```

どの場合も、手を受け付けたかを戻り値で返す。盤で指した手・受け付けなかった手は、`onMoveApplied()` で盤の操作（つまんだ駒の表示）を戻す。通信対局・P2P対局で送った手（`Sent`）は、確認が届くまでの間につまんだ駒を移動元へ戻すと、確認が届いたときに駒が移動元から移動先へ跳んで見えるので、`showSentMove()` で指した後の表示にしておく。表示は盤の局面が変わったとき（確認を受けて指した）にやめ、確認が届かないまま終わったとき（終局・切断。`cancelPendingClick()`）は駒と直前の手の表示を元に戻す。対局者カードの手番の印も、この表示の局面の手番にする。駒音と時計も駒を置いた時点に合わせる: 司令塔が送ったときに `GameBoard::notifyPiecePlaced()` で駒音を知らせ、表示の時計の自分の側を止める（相手の時計は確認を受けてから進める）。クリックは1回だけ `UsiMove` にし、その後の処理は `playUsiMove()` にまとまっている。定跡ウィンドウの手（`JosekiWindowController`）は成り・不成まで決まっているので `playUsiMove()` を直接呼び（盤の座標を経由しない。局面編集中は指さない）、盤で指した手と同じに扱われる。

#### BoardSyncController — 盤面同期

**ソース**: `src/ui/controllers/boardsynccontroller.h`, `src/ui/controllers/boardsynccontroller.cpp`

表示中の手が変わるたびに、盤をその局面に合わせ、直前の手をハイライトするクラスである。`Deps` は `navState`・`board`・`boardController`。`KifuNavigationState::changed` を `syncToCurrentNode()` につなぐのは `BoardModule::wireInternal()` である。局面は棋譜の正本（分岐ツリー）の表示中のノードが持つ。対局中も、対局の手順は `LiveGameSession` が分岐ツリーに積んでいくので同じ経路で描ける。

| メソッド | 説明 |
|---------|------|
| `syncToCurrentNode()` | 表示中のノードの局面が盤の局面と違うときだけ `ShogiBoard::setSfen()` で入れ替える（対局中は対局の盤が先に最新の手を指しているので入れ替えない）。選びかけた駒の選択を取り消し、ノードが実際の指し手ならその移動元・移動先をハイライトし、そうでなければ（開始局面・終局行）ハイライトを消す |

手番の表示は盤のビューが盤の手番（`ShogiBoard::turnChanged`）から作るので、このクラスは手番を扱わない。

```
データフロー:

KifuNavigationState::changed
  → BoardSyncController::syncToCurrentNode()
       ├── node->sfen() → ShogiBoard::setSfen()   （違うときだけ）
       ├── BoardInteractionController::cancelPendingClick()
       └── ノードの指し手（ShogiMove）から移動元/移動先を求める
             （BoardCoordinates::fromSquare()・toSquare()。駒打ちは駒台のマスが移動元）
             → BoardInteractionController::showMoveHighlights(from, to)
```

#### PvBoardController — 読み筋クリック処理

**ソース**: `src/ui/controllers/pvboardcontroller.h`, `src/ui/controllers/pvboardcontroller.cpp`

`ThinkingPanel`（思考タブ）や検討タブの読み筋（PV）行の「盤面」ボタンを押した際の処理を担当する。読み筋盤を開く処理 `showPvBoard(pv, lastUsiMove)` は棋譜解析の結果の行（`KifuAnalysisController`）も使い、対局者名と盤の向きの規則をここ1か所で決める（対局者名は本体の盤と同じ `PlayerInfoPresenter::boardName()`。そのため `Deps` に文書 `document` と動作状態 `activity` を持つ。盤の向きと大きさは本体の盤 `shogiView` から写す）。クリックされた行から読み筋データを取得し、`PvBoardDialog`（ミニ盤面ビューア）を表示する。`ThinkingPanel::pvRowClicked`・`ConsiderationPanel::pvRowClicked` を `onPvRowClicked()` につなぐのは `AnalysisModule::wireInternal()` である。

```
onPvRowClicked(ShogiEngineThinkingModel* model, row)
  ├── model->recordAt(row) の ShogiInfoRecord から読み筋（USI の手順と漢字表記）を取得
  ├── 読み筋の起点の局面 SFEN を決める
  │     record->baseSfen()、無ければ KifuNavigationState の表示中の局面、それも無ければ平手
  ├── 起点の局面に至った手をハイライトに使う（record->lastUsiMove()。空なら、起点の局面が表示中の手順
  │     （RecordLine）の何手目かを探し、RecordLine::usiMove(ply)）
  └── showPvBoard(pv, lastUsiMove)
       ├── 先手/後手名を決める（対局情報の名前 KifuDocument::headerPlayerName()。対局を始めると対局者の名前が入る。
       │     名前が無ければ「先手」「後手」）、盤の向きを本体の盤に合わせる
       └── PvBoardDialog を作成・表示
       └── ダイアログ閉じた時 → pvDialogClosed(model) シグナル（表の選択を外す）
```

`Deps` は表示中の手順を読む `KifuNavigationState`、対局者名を読む棋譜の文書 `KifuDocument`（`const`）、盤の反転状態を読む `ShogiView` へのポインタを持つ。

#### PvVariationController — 読み筋を棋譜の変化として足す

**ソース**: `src/ui/controllers/pvvariationcontroller.h`, `src/ui/controllers/pvvariationcontroller.cpp`

思考の表・検討の表・棋譜解析の結果の表の行の右クリックに「読み筋を棋譜に追加（N手）」（`addPvToRecord`）を足し、選ばれたら読み筋を分岐ツリーに足す。棋譜解析の結果の表では、行に出している読み筋（指す前の局面の読み筋。`KifuAnalysisListModel::bestLineRow()`）を足す。

- **足す所**: 読み筋の開始局面（`PvText::baseSfen()`）と同じ局面の手を、表示中の手・表示中の手順・棋譜全体の順に探す。千日手の手順でもエンジンが読んだ手に足すよう、手数も同じ手を先に探し、無ければ局面だけで探す（開始局面の詰み探索は手数を1にして送るため）
- **足す手**: `PvText` は合法手かを確かめていないので、合法手だけを `MoveRecord::play()` で棋譜の行にし、指せない手の手前で止める。棋譜にある手はたどるだけで（`KifuBranchTree::findMatchingChild()`）、その先の手だけを足す。消費時間は、盤で指して足した手と同じく空欄
- **変えないもの**: 表示中の手。検討中に足しても探索はやり直されない。書きかけのコメントも残る（`CommentController::onNavigationChanged()`）
- **足せないとき**: 棋譜を変えられない間（`BranchTreeEditController::canEdit()`）・棋譜にない局面の読み筋・全部の手が棋譜にある読み筋では項目を押せなくし、理由（`Plan::Refusal`）をツールチップに出す

メニューを開いた時点の読み筋を覚え（思考の表は探索中に行が入れ替わる）、足す所は選ばれたときに探し直す。結果はステータスバーに出す。

#### その他のControllers

| Controller | 説明 |
|-----------|------|
| `ConsiderationUiController` | 検討タブの操作（開始 `startConsideration()`・中止・エンジン変更・エンジン設定・候補手の数）を検討のセッション（`AnalysisSession`）へ伝える。検討タブの表示（ボタン・経過時間）は `EngineDisplayPresenter`、盤の候補手の矢印は `CandidateArrowPresenter` が受け持つ（第9章） |
| `KifuAnalysisController`・`TsumeSearchUiController` | 棋譜解析と詰み探索の条件ダイアログを出して始める（第9章）。メニューの項目は `AnalysisModule::wireMenuActions()` がつなぐ |
| `LanguageController` | 言語メニュー（システム・日本語・英語・簡体字・繁体字）と棋譜表記のメニューを処理し、言語を変えたら再起動を案内する |
| `UsiCommandController` | `UsiLogPanel` の手動コマンド入力欄からのUSIコマンドを、エンジンの枠（`EngineSlots` の E1・E2）のエンジンに送る。エンジン未起動時は通信ログにエラーを表示する |
| `MatchCommandController` | 投了・中断・すぐ指させると、「新規」の窓口の後始末を、今の窓口 `GameChannels::active()` へ送る。利用者の入玉宣言は `declareNyugyoku()` で行う。対局中でなければ警告、人間の手番でなければ案内を出す。窓口が宣言を受け付けるか（`acceptsDeclaration()`。ローカル対局は対局の条件の持将棋ルール `MatchStartOptions::jishogiRule` が選ばれているときだけ）を確かめる。確認（宣言する側は `KifuDocument::usesHandicapNames()` で下手・上手とも呼ぶ）の後で `GameChannel::declareNyugyoku()` で宣言し、判定結果が返れば（ローカル対局は `MatchCoordinator::declareNyugyoku(declarer)` が盤面から対局の持将棋ルールで判定して終局する）ダイアログで知らせる。通信対局はサーバーが判定して終局を知らせる |
| `JosekiWindowController` | 定跡ウィンドウ（`JosekiWindow`）を作ってドックに載せ、ドックが前面にある間だけ局面に合わせて更新する。定跡手を選ぶと（定跡ウィンドウの `josekiMoveSelected`）、人間が今指せるかを確かめ、USI 文字列を `UsiMove::parse()` で `UsiMove` にし、成りの選択を出さずに `BoardMoveController::playUsiMove()` で指す。指せないとき（表を作った後で終局・手番交代した・読めない手・合法でない手）は自分で `NotificationPresenter` で知らせる（定跡ウィンドウはメッセージボックスを出さない）。人間の手番かどうかは `OperationPolicy` に聞き、その判定を定跡ウィンドウに渡す（`setHumanCanPlayProvider`。表の「着手」のボタンを出すかに使い、押したときに指せなくなっていればボタンを消す）。「棋譜に展開...」では条件のダイアログ（`JosekiExpandDialog`）を出して展開する。定跡の表示（「■ 停止」）と「盤の手を登録」の checkable な `QAction` を持ち（表示は設定に保存する）、「盤に定跡手を表示」（`BoardArrowActions::joseki()`）と合わせて定跡ウィンドウ・盤の矢印・盤の手の登録に渡す |
| `JosekiBookController` | 定跡ウィンドウの意図のシグナル（新規・開く・保存・履歴・マージ・ドロップ・定跡手の追加/編集/削除）を受けて、ダイアログを出して処理する。ファイルの操作（開く・新規・保存・別名保存・履歴・未保存の確認）、定跡手の追加・編集・削除、マージ（現在の棋譜・棋譜ファイル・複数の棋譜・別の定跡ファイル）を、どれもこのクラスが自分で行う（ダイアログの親は定跡ウィンドウ。2026-12-06 までは `JosekiFileController`・`JosekiEditController`・`JosekiMergeController` に分けていた）。「現在の棋譜から」は表示中の手順（`KifuNavigationState::currentRecordLine()`）を渡す。ドロップは定跡ファイル（.db）1つなら開き、それ以外は複数の棋譜から登録するダイアログに並べる（ドロップの処理の後で）。ドックを閉じるときとアプリを閉じるときに未保存の変更を確かめ（ドックを閉じて「破棄」なら保存した内容に戻す）、未保存の間はドックの題名に「*」を付ける。`JosekiWindowController` が作る |
| `MenuWindowController` | メニューバーの項目をカテゴリごとに集めて `MenuWindow` を作る（初回だけ）。押されたボタンは `MenuWindow` がその `QAction` を実行する |
| `BranchTreeEditController` | 分岐ツリーの右クリックメニューで分岐を編集する（本譜にする・並べ替え・削除）。対局していないときの盤上の着手を、現在の手の次の手（変化）として記録する |
| `ImageExportController` | メニューの「盤面の画像」「評価値グラフの画像」のコピー・保存（`copyBoardToClipboard()`・`saveBoardImage()` など） |
| `MainWindowAppearanceController` | 盤の拡大・縮小・反転（`flipBoard()`）、ツールバーの表示、盤を置く中央の部品の大きさ（10.5 節の「主画面の大きさとドックの配置」） |
| `SettingsResetController` | 確認のうえ全設定を初期化してアプリを終える |

### 10.4 接続 — シグナル/スロット接続の一括管理

#### なぜ接続を専用の場所にまとめるのか

ShogiBoardQ では多数のシグナル/スロット接続が必要であり、これを MainWindow の1メソッドに記述すると以下の問題が生じる。

1. **可読性**: 数十〜数百行の `connect()` 文が並ぶと、どの接続がどの機能に関係するのか把握しにくい
2. **変更の範囲**: 1つの機能の部品を足す・外すたびに、全機能の接続を書いた関数を直すことになる
3. **MainWindow の肥大化防止**: CLAUDE.md の設計原則「MainWindow should stay lean」に従う

そのため接続は、部品を全部作った後に、部品を持つドメインモジュールが自分の分を行い、モジュールをまたぐ分だけを合成ルートが行う（[4.4節](#44-ドメインモジュールの接続)）。

#### 接続の置き場所

順序は `MainWindowComposer::wireModules()`（`src/app/mainwindowcomposer.cpp`）の1か所で決まる。

| 場所 | 接続する対象 |
|------|------------|
| `RecordModule::wireInternal()` | 棋譜欄・分岐ツリー → `KifuNavigationController`・`BranchTreeEditController`、コメント・しおり、対局情報欄と文書、未確定の入力の登録（`PendingDocumentEditors::add()`） |
| `BoardModule::wireInternal()` | 盤のクリック → `BoardInteractionController`、`GameBoard::piecePlaced` → 駒音、`KifuNavigationState::changed` → `BoardSyncController` |
| `AnalysisModule::wireInternal()` | 読み筋のクリック → `PvBoardController`、思考・検討の表と棋譜解析の結果の表の右クリック（`rowContextMenuAboutToShow`）→ `PvVariationController`、「棋譜に残す…」（`recordRequested`）→ `KifuAnalysisCommentController`、USI コマンド → `UsiCommandController` |
| `MatchModule::wireInternal()` | `MatchCoordinator` の終局・中断と連続対局の次局 → `LocalGameUiController`、通信対局のエラー → `CsaGameUiController`、P2P対局のウィンドウの投了・中断 → `MatchCommandController` |
| `ShellModule::wireInternal()` | `ErrorBus` → `NotificationPresenter` など、ウィンドウ全体の知らせ |
| 各モジュールの `wireMenuActions()` | メニュー/ツールバーの `QAction` → 担当クラスのスロット |
| `MainWindowComposer::wireUiPolicyProjections()` | `UiStatePolicyManager` の `navigationEnabledChanged`・`considerationStartEnabledChanged`・`recordEditEnabledChanged` → 各パネル、評価値グラフの局面送りのボタン |
| `MainWindowComposer::wireCrossModule()` | 評価値グラフのクリック → 棋譜の移動、文書の置き換え → グラフとエンジンの表示の消去、読み込みのエラー・警告、局面編集の開始・終了 → 棋譜の作り直し、`GameChannels`・`MatchCoordinator` → 評価値グラフ・エンジンの表示・メニュー、CSA の通信ログ、定跡への登録 |

コンストラクタで済む接続は、各部品が自分でつなぐ（例: `KifuDisplayPresenter` は `KifuNavigationState::changed` を、`BoardMoveController` は `BoardInteractionController` の行き先になって `AppActivityState::changed` を、`CsaGameUiController` は `CsaGameCoordinator` のシグナルを自分のコンストラクタでつなぐ）。部品の生成と接続の順序は `docs/dev/composition-root.md` を参照。

#### メニュー/ツールバーの接続

`Ui::MainWindow` が持つ `QAction` は、担当する部品を持つモジュールの `wireMenuActions(Ui::MainWindow&)` が起動時に1回だけつなぐ。

```
wireMenuActions()
  ├── RecordModule   → KifuFileController（開く・保存・上書き・貼り付け・局面集）、
  │                    KifuClipboardController（棋譜・局面のコピー）
  ├── BoardModule    → PositionEditSession（局面編集の終了・全駒を駒箱へ・平手・詰将棋・手番の入れ替え）、
  │                    BoardInteractionController（合法手の表示）、PieceSoundPlayer（駒音）・ByoyomiSoundPlayer（秒読み）
  ├── AnalysisModule → KifuAnalysisController（棋譜解析と中止）、TsumeSearchUiController（詰み探索）、
  │                    AnalysisSession（詰み探索の中止）
  ├── MatchModule    → LocalGameUiController（対局開始・待った・再開）、
  │                    MatchCommandController（投了・即指し・中断・入玉宣言。今の窓口 GameChannels::active() へ）、
  │                    CsaGameUiController（CSA通信対局）、P2pGameUiController（P2P対局。含むビルドだけ）
  ├── JosekiModule   → JosekiStudyUiController（定跡学習）
  └── ShellModule    → MainWindowActions（新規・終了・局面編集の開始）、ImageExportController（画像のコピーと保存）、
                       MainWindowAppearanceController（盤の拡大・縮小・反転、ツールバー）、
                       DialogLauncher（エンジン設定・外観・文字の大きさ・駒音と秒読みの設定・詰将棋・持将棋・バージョン情報）、
                       MenuWindowController、DockRegistry・DockLayoutManager（配置を戻す・名前を付けて保存・固定）、
                       LanguageController（移動元・表記）、SettingsResetController
```

#### 検討モードの配線（ConsiderationUiController）

**ソース**: `src/ui/controllers/considerationuicontroller.h`, `src/ui/controllers/considerationuicontroller.cpp`

検討タブの操作を受けるのは `ConsiderationUiController`（10.3 節）で、検討タブからの接続は自分のコンストラクタで行う。検討の表示は `EngineDisplayPresenter`（10.2 節）が `AnalysisSession` のシグナルを自分でつなぐ。検討そのもの（エンジンの起動・局面の送り直し）は `AnalysisSession`（第9章）が持つ。`MainWindowComposer::wireCrossModule()` がつなぐのは知らせの表示と矢印の描き直しだけである。

```
ConsiderationUiController のコンストラクタ
  ├── ConsiderationPanel::startConsiderationRequested → startConsideration()
  │     └── 検討タブの設定（settings()）から AnalysisOptions を作り、AnalysisSession::start()
  ├── ConsiderationPanel::stopConsiderationRequested → AnalysisSession::stop()
  ├── ConsiderationPanel::engineSettingsRequested(engine) → onEngineSettingsRequested()
  │     └── ChangeEngineSettingsDialog::showFor(engine, 親) で開く（検討タブは widgets にあり、dialogs を include できない）
  └── ConsiderationPanel::settingsChanged → onSettingsChanged()
        （検討中なら、エンジンが変われば中止して始め直し、候補手の数が変われば updateMultiPV()）

EngineDisplayPresenter のコンストラクタ
  ├── AnalysisSession::considerationSearchStarted   → 検討の表と情報欄をつなぎ、setRunState(Running)（経過時間を数え直す）
  ├── AnalysisSession::considerationWaitingStarted  → setRunState(Waiting)
  ├── AnalysisSession::considerationModeEnded       → setRunState(Idle)
  ├── AnalysisSession::considerationResultsCleared  → 検討の表を消す
  └── AnalysisSession::engineNamesChanged           → 検討タブ・思考タブのエンジン名、評価値グラフの系列名

MainWindowComposer::wireCrossModule()
  ├── AnalysisSession::messageRequested → NotificationPresenter::showInformation（結果やエラーの知らせ）
  └── CandidateArrowPresenter::displayStateChanged → ThinkingPanel::setArrowDisplayState（検討中か・先読みの説明）
（矢印を出すかの切り替えは、CandidateArrowPresenter が BoardArrowActions の QAction::toggled を自分で受ける）
```

棋譜ナビゲーションで局面が変わったときは、`AnalysisSession` が `KifuNavigationState::changed` を受けて検討中の局面をエンジンに送り直す。

#### CSA通信対局の配線

CSA 通信対局の接続は、ローカル対局と同じく `MatchModule::wireInternal()` と `MainWindowComposer::wireCrossModule()` が行う。評価値と自分のエンジンの知らせは、3つの窓口をまとめた `GameChannels` のシグナルで受ける。開始・手番・終局の画面への反映（待機ダイアログ・結果のダイアログ・ステータスバー・盤の反転）だけは `CsaGameUiController`（10.5 節）が自分のコンストラクタでつなぐ。

棋譜はシグナルではなく、司令塔が棋譜の受け手（`MatchRecordSink`。ローカル対局と同じ `MatchRecordSession`。合成ルートが `GameChannels::setRecordSinkAll()` で渡す）へ書く。動作状態（`DuringCsaGame`）も司令塔が持ち、棋譜を作ってから対局中にし、終局では棋譜を確定してから待機に戻すので、シグナルをつないだ順に頼らない。着手のハイライトはローカル対局と同じく、棋譜の表示中の手が変わったのを受けて `BoardSyncController` が出す。

```
MatchModule::wireInternal()
  └── CsaGameCoordinator::errorOccurred → CsaGameUiController::showError

MainWindowComposer::wireCrossModule()
  ├── GameChannels::engineMovePlayed   → EvaluationGraphPresenter::plotEngineScore（どの対局も同じ）
  ├── GameChannels::matchEngineStarted → EngineDisplayPresenter::showMatchEngine
  ├── connectionStateChanged / csaCommLogAppended → CsaLogPanel（CSA ログ）
  └── CsaLogPanel::csaRawCommandRequested   → CsaGameCoordinator::sendRawCommand
  （盤の手は BoardMoveController が対局中の窓口 CsaGameChannel::playMove → sendHumanMove で渡す。シグナルではない）

CsaGameUiController のコンストラクタ
  └── gameStarted / gameEnded / logMessage → 自身のスロット（画面の切り替え）
```

通信対局の指し手も `GameBoard` が盤に指すので、駒音（`PieceSoundPlayer`）はローカル対局と同じ `GameBoard::piecePlaced` で受ける（`BoardModule::wireInternal()`）。人間が盤で指した手は、サーバーへ送ったときに鳴らす（確認を待たない）。

#### 対局者情報の配線（PlayerInfoPresenter）

**ソース**: `src/ui/presenters/playerinfopresenter.h`, `src/ui/presenters/playerinfopresenter.cpp`

`PlayerInfoPresenter`（10.2 節）は棋譜の文書（`KifuDocument`）の対局者と対局情報を読み、知らせの受け手として直接つながる。エンジン名の表示（2つ目のエンジン欄・評価値グラフの系列名）は `EngineDisplayPresenter` が `KifuDocument::playersChanged`・`AnalysisSession::engineNamesChanged` を自分でつなぐ。対局情報ドック（`GameInfoPane`）は合成ルートが作り、文書の対局情報を編集する画面としてつなぐ（8.5 節）。

| 接続 | つなぐ場所 |
|------|-----------|
| `KifuDocument::playersChanged`・`headerReset`・`headerEdited`・`headerValueSet`、`AppActivityState::changed` → `refresh()` | `PlayerInfoPresenter` のコンストラクタ（自分でつなぐ） |

#### その他の接続

| 接続 | 説明 |
|------|------|
| 棋譜をたどる操作 | `RecordModule::wireInternal()` が棋譜欄のナビゲーションボタン、`RecordPane::mainRowChanged`・`branchRowActivated`、`BranchTreeView::nodeActivated` を、合成ルートが評価値グラフのボタンと `EvaluationChartWidget::plyClicked` を `KifuNavigationController` へつなぐ。表示の更新は `KifuNavigationState::changed` を受けた `KifuDisplayPresenter`・`BoardSyncController`・`CommentController` などが各自で行う |
| 分岐の編集 | 分岐ツリー（`BranchTreeView::nodeContextMenuAboutToShow(nodeId, menu)`）と分岐候補欄の右クリックを `BranchTreeEditController` へつなぐ。棋譜の文書の `commentChanged` を `BranchTreeView::refreshNode` へつなぎ、図のコメントの印と説明を合わせる |
| 読み筋のクリック | `ThinkingPanel`・`ConsiderationPanel` の `pvRowClicked` を `PvBoardController::onPvRowClicked` へ、`pvDialogClosed` を各表の選択解除へつなぐ |
| 時計・評価値 | 時計は `TimeDisplayPresenter` がコンストラクタで `ShogiClock::timeUpdated` を自分でつなぐ。`wireCrossModule()` が `GameChannels::engineMovePlayed`・`MatchCoordinator::movesUndone` を `EvaluationGraphPresenter` へつなぐ |

### 10.5 Coordinators — 複数オブジェクト間の調整

Coordinators は、複数のオブジェクトをまたぐ複雑な処理フローを調整する。単一の Controller や Presenter では対処できない、オブジェクト間の協調動作をカプセル化する。

#### 一覧

`CsaGameUiController`・`CommentController` と、利用者の操作の窓口の `DialogLauncher`・`KifuFileController` は `src/ui/controllers/`、動作状態からの規則 `UiStatePolicyManager` は `src/ui/policy/`、ドックの `DockRegistry`・`DockLayoutManager` は `src/ui/docks/` にある（ここでは流れの説明のためにまとめて扱う）。棋譜の読み込み器 `KifuLoader` は kifu 層（第8章）、保存で利用者に聞くダイアログ `KifuSaveDialogs` は dialogs 層（第8章）にある。

| Coordinator | ソース | 役割 |
|------------|--------|------|
| `DialogLauncher` | `dialoglauncher.h` | 結果を受ける部品のないダイアログ（エンジン設定・詰将棋・持将棋・駒音・盤の外観・文字の大きさなど）を、必要な部品を渡して開く（成り・不成の選択は受け持たない。盤の操作に作るときに `PromoteDialog::ask()` を渡す） |
| `KifuFileController` | `kifufilecontroller.h` | 棋譜の開く・保存・上書き・自動保存・貼り付け（第8章。棋譜・局面のクリップボードへのコピーは `KifuClipboardController`）。局面集ビューア（`openSfenCollection()`。開いている間は1つで、もう一度開くと前面に出す）も開いて、選んだ局面を読む |
| `CsaGameUiController` | `csagameuicontroller.h` | CSA 通信対局のダイアログ（`openGameDialog()`。1つを使い回し、OK なら未保存を確かめて始める）、対局の開始（待機ダイアログ）と、進行の画面への反映（棋譜・自動保存は `MatchRecordSession`） |
| `CommentController` | `commentcontroller.h` | 棋譜コメントとしおりの表示・編集（14.5.3） |
| `UiStatePolicyManager` | `uistatepolicymanager.h` | 動作状態（`AppActivityState`）ごとのメニュー・ボタンの有効・無効・非表示 |
| `DockRegistry` | `dockregistry.h` | ドックの表（`DockSpec`）から13個のドックを作り、規定の場所に置き、浮動・表示・位置を保存・復元する |
| `DockLayoutManager` | `docklayoutmanager.h` | 名前付きレイアウトの保存・復元・削除、起動時のレイアウト、ドックの固定（作ったときに保存した状態にする。メニューの項目は `ShellModule::wireMenuActions()` がつなぎ、保存したレイアウトの一覧の項目はコンストラクタで受け取ったメニューに自分で作る） |

#### DialogLauncher — ダイアログ統合窓口

**ソース**: `src/ui/controllers/dialoglauncher.h`, `src/ui/controllers/dialoglauncher.cpp`

メニューから開くダイアログのうち、結果を受ける部品のないもの（設定・情報・詰将棋）の起動窓口である。依存（`Deps`）は `MainWindowComposer` が起動時に作って渡す。結果を使う部品があるダイアログは、その部品が自分で開いて受ける。対局開始は `LocalGameUiController`、CSA 通信対局は `CsaGameUiController::openGameDialog()`、棋譜の貼り付けと局面集は `KifuFileController`、検討・詰み探索・棋譜解析の条件ダイアログは、それぞれ `ConsiderationUiController`・`TsumeSearchUiController`・`KifuAnalysisController` が出す。メニューウィンドウはダイアログではなくドックなので、`MenuWindowController::toggleWindow()`（ドックの `toggleViewAction()` で出し入れし、出したら前面に出す）が受ける。

**管理するダイアログ群:**

| ダイアログ | メソッド | 説明 |
|-----------|---------|------|
| バージョン情報 | `displayVersionInformation()` | `VersionDialog` をモーダルで開く |
| Webサイト | `openProjectWebsite()` | プロジェクトのWebサイトを開く |
| エンジン設定 | `displayEngineSettingsDialog()` | USIエンジンの設定ダイアログ |
| 持将棋スコア | `displayJishogiScoreDialog()` | `JishogiScoreDialog::showFor(position, parent)`（`src/dialogs/match/jishogiscoredialog.h`）で、表示中の局面の点数を `JishogiCalculator::calculate()` で数え、先後の王手を `EngineMoveValidator::isInCheck()` で調べて、ダイアログをモーダルで開く。ダイアログは先手・後手の2列の表で、宣言点数（敵陣の駒＋持ち駒）・総点数（盤上の全駒＋持ち駒）・玉が敵陣にいるか・敵陣に玉以外の駒が10枚以上あるか（枚数つき）・王手がかかっていないか・24点法と27点法の判定を出す。A-/A+（`GameSettings::jishogiScoreFontSize`）と「結果をコピー」もある |
| 詰将棋の生成・対局 | `displayTsumeshogiGeneratorDialog()`・`displayTsumePlayDialog()` | 詰将棋の生成と対局のダイアログ |
| 駒音・盤の外観・文字の大きさ | `displayPieceSoundSettingsDialog()`・`displayBoardAppearanceDialog()`・`displayFontSettingsDialog()` | 各設定ダイアログ（盤の外観は開いたまま盤を見比べられるモードレス） |

検討の終了・詰み探索の結果の知らせ（メッセージボックス）は `NotificationPresenter::showInformation`（`AnalysisSession::messageRequested` からつなぐ）が出す。ローカル対局の終局の結果は、`MatchCoordinator::gameEndProcessed` を受けた `LocalGameUiController` が `GameResultPresenter::present()` で棋譜欄の上の帯（`GameResultPanel`）に出す（文は `LocalGameResultText`。「もう一局」「棋譜解析」と、段級位のエンジンに勝った・負けが続いたときの次の強さのボタンを添える）。棋譜欄が見えていなければ `present()` が false を返し、`showGameOverMessage` のダイアログで知らせる。エンジンの異常による中断とエンジンの入玉宣言の説明（`MatchCoordinator::gameOverMessage`）はダイアログのままである。ui・app の部品が自分で出す知らせも、静的な `NotificationPresenter::information()`・`warning()`・`critical()` で出す（`QMessageBox` の静的関数は使わない。`tst_structural_kpi` が検査する）。自動化 API の `ScopedCapture` の間はダイアログを出さずに記録し、文は PlainText で出す。閉じるのを待たずに処理を続ける知らせ（連続対局の途中の局の結果。通信対局とエンジン同士の連続対局）は `Wait::No` を渡す（`information()` は出した非モーダルのメッセージボックスを返すので、次の知らせを出すときに閉じられる）。確認の問い（はい・いいえ）は `DialogUtils::confirmAction()` と `UnsavedChangesPrompt`、dialogs・widgets の中の知らせはそのダイアログ・ウィジェットが出す。

#### KifuLoader — 棋譜の読み込み

**ソース**: `src/kifu/kifuloader.h`, `src/kifu/kifuloader.cpp`

棋譜を読み、棋譜の文書（`KifuDocument`。棋譜の正本 `KifuBranchTree` と対局情報）を置き換える Coordinator である。読む処理（`KifuLoadParser`）はワーカースレッドで行い、結果をメインスレッドで文書に載せる。表示（棋譜欄・分岐・盤）は、ツリーが変わると表示中の手（`KifuNavigationState`）が開始局面へ戻り、それを受けた `KifuDisplayPresenter`・`BoardSyncController` が各自で合わせる。

```
KifuFileController::chooseAndLoadKifuFile() など（画面からの読み込み）
  → KifuLoader::loadFileAsync(path) / loadTextAsync(text)
       └── QtConcurrent::run で KifuLoadParser::parseFile / parseText
            ▼ 終わったらメインスレッドで onLoadFinished()
       applyLoadResult(result)
         ├── 局面だけ（SFEN・BOD）→ loadPositionFromSfen() → KifuDocument::replaceWithPosition(sfen)
         └── applyRecord() → KifuDocument::replaceWithRecord(record, initialSfen, gameInfo)
              （KifuBranchTreeBuilder::buildFromKifParseResult() でツリーを作り直し、対局情報を置き換える）
              → headerReset(items) → GameInfoPane::setGameInfo()・PlayerInfoPresenter（盤の対局者名）
       → loadFinished(success) → KifuFileController::onAsyncLoadFinished() → finishLoad()（上書き保存先・未保存の状態）
```

同期版（`loadFile()`・`loadText()`・`loadPositionFromSfen()`）は自動化 API とテストが使い、失敗時は `errorOccurred` を出してから `false` を返す。`loadPositionFromSfen()` は position コマンドと同じ読み方（`UsiPosition::parse()`）で局面を確かめ、読めないか、棋譜の開始局面と同じ規則（`KifuLoadParser::startPositionProblem()`。盤と持駒として成り立つか。玉の無い図と手番でない側に王手がかかった図は受け付ける）に合わなければ棋譜を置き換えない。自動化 API の `position.set` も同じ規則で、局面集・詰将棋問題一覧のファイルの行だけは、検討・詰み探索に使う局面なのでより厳しい `SfenValidator` で読む。読み込み中に別の読み込みを始めると、前の処理は取り消す（`cancelLoad()`）。

#### CsaGameUiController — CSA通信対局の進行

**ソース**: `src/ui/controllers/csagameuicontroller.h`, `src/ui/controllers/csagameuicontroller.cpp`

通信対局の1回の接続（1局または連続した対局）を始め、画面に知らせる。通信の手順は `CsaGameCoordinator` が行い、このクラスは接続ダイアログの値で対局を始め（待機ダイアログ）、対局の開始・手番・終局を盤の向き・ステータスバー・結果のダイアログへ反映する（表示だけを受け持つ）。棋譜（対局者・開始と終了の日時・着手の行・自動保存）と動作状態は、ローカル対局と同じく司令塔と `MatchRecordSession` が受け持ち、知らせを受けるときには済んでいる。評価値グラフ・通信ログ・エラー・盤の手は合成ルートがつなぐ。

| 処理 | 説明 |
|------|------|
| `startGame(selection)` | 待機ダイアログ（`CsaWaitingDialog`）を出して `CsaGameCoordinator::startGame()` を呼び、対局が始まるかエラー・キャンセルまで待つ。始まらなければ司令塔を止める（`stopGame()` が動作状態も戻す） |
| `onGameStarted` | 後手なら盤を反転し（`MainWindowAppearanceController::flipBoard()`）、ステータスバーに知らせる（棋譜・対局者の表示と動作状態 `DuringCsaGame` は司令塔が済ませている） |
| `onGameEnded` | 結果のダイアログとステータスバーで知らせる（棋譜の確定・終了日時・自動保存と待機への切り替えは司令塔が済ませている） |

#### DockRegistry — ドックの表

**ソース**: `src/ui/docks/dockregistry.h`, `src/ui/docks/dockregistry.cpp`

メインウィンドウのドックを1つの表（`DockRegistry::specs()`）から作り、置き、状態を保存する。ドックを足すときは `DockId` と表に1行足し、中身の部品を `createAll()` に渡す。

**ドック** (`DockRegistry::DockId`。並びは表の並びと同じ):

| `DockId` | objectName | 規定の場所 | 規定で表示 | 保存のグループ |
|----------|-----------|-----------|-----------|---------------|
| `Record` | `RecordPaneDock` | 右 | する（前面） | `RecordPaneDock` |
| `GameInfo` | `GameInfoDock` | 下 | する | `GameInfoDock` |
| `Thinking` | `ThinkingDock` | 下 | する（前面） | `ThinkingDock` |
| `Consideration` | `ConsiderationDock` | 下 | する | `ConsiderationDock` |
| `UsiLog` | `UsiLogDock` | 下 | する | `UsiLogDock` |
| `CsaLog` | `CsaLogDock` | 下 | する | `CsaLogDock` |
| `Comment` | `CommentDock` | 下 | する | `CommentDock` |
| `BranchTree` | `BranchTreeDock` | 下 | する | `BranchTreeDock` |
| `EvalChart` | `EvalChartDock` | 下 | する | `EvalChartDock` |
| `Menu` | `MenuWindowDock` | 右 | しない | `MenuWindowDock` |
| `Joseki` | `JosekiWindowDock` | 下 | しない | `JosekiWindowDock` |
| `JosekiTree` | `JosekiTreeDock` | 下 | しない | `JosekiTreeDock` |
| `AnalysisResults` | `AnalysisResultsDock` | 右 | しない | `KifuAnalysisResultsDock` |

表の1行（`DockSpec`）は、objectName・題名（「表示」メニューの項目も同じ）・規定の場所（`area`）・規定で表示するか（`defaultVisible`）・規定の配置で前面に出すか（`raised`）・最小の高さ（`minimumHeight`）・規定の幅（`defaultWidth`）・状態を保存する設定のグループ（`settingsGroup`）を持つ。

| メソッド | 説明 |
|---------|------|
| `createAll(contents)` | 表の順にドックを作って「表示」メニューに表示の切り替えを足し、規定の場所に置き、保存した状態（浮動・表示・位置）を戻す。`Contents` は `DockId` の順の中身の部品（`nullptr` のドックは作らない） |
| `dock(id)`・`docks()` | 作ったドック（作っていなければ `nullptr`）・作ったドックすべて（表の順） |
| `setArrangement(arrangement)` | 規定の配置の形を決めて置き直す（浮動中のドックと、表示・非表示は変えない）。`Standard` は盤の右に棋譜、盤の下に思考・検討など。`Compact` は低い画面用で、下の欄を棋譜の下（右の列）へ移し、盤がウィンドウの高さを全部使う |
| `applyDefaultSizes()` | 右の列の規定の幅と、`Compact` の上下の分け方にする（ウィンドウの大きさを決めた後で呼ぶ） |
| `resetToDefault()` | 起動時と同じ規定の配置に戻す（浮動を解いて置き直し、表示・前面・幅を表の値にする） |
| `saveStates()` | すべてのドックの浮動・表示・位置を `DockSettings::setDockState()` で保存する |

規定の配置は表の並びで決まる。同じ場所のドックは、その場所で表の前にあるドックのタブに後ろから重ねる（右は棋譜にメニューと棋譜解析、下は対局情報から定跡ツリーまでを1つのタブにまとめる。棋譜解析の結果は、下段の評価値グラフと並べて見られるよう右に置く）。起動時の配置と「ドックレイアウトをリセット」は同じ関数（`placeAll()`）で作る。状態はすべてのドックで同じ方式で、`<グループ>/floating`・`<グループ>/visible`・`<グループ>/geometry` に保存する（12.5 節の `DockSettings::DockState`）。

| シグナル | 説明 |
|---------|------|
| `dockLockRequested(dock, locked)` | 浮動しているドックのタイトルバーの「ドックを固定」が切り替えられた |
| `layoutReset()` | `resetToDefault()` で規定の配置へ戻し終えた（`DockLayoutManager` が固定の状態を付け直す） |

ドックは `FloatingDockWidget`（`src/ui/docks/floatingdockwidget.h`）で、浮動している間は本体の前面に固定しない独立したウィンドウにし、個別の固定のチェックを付けたタイトルバーを出す。固定しているか（`isLocked()`）の正本もここにある。

#### 主画面の大きさとドックの配置

**ソース**: `src/ui/controllers/mainwindowappearancecontroller.cpp`

主画面の大きさは固定せず、ドックのドラッグ・ドッキング・境目の移動は Qt 標準の動作に任せる。盤を置く中央の部品だけを次のようにする。

- 最小の大きさを盤の大きさに合わせ（`fitCentralToBoard()`）、ウィンドウを小さくしても盤が欠けないようにする。盤を拡大・縮小したら合わせ直し、マスの大きさを `AppSettings::squareSize` に保存する
- 盤の大きさは利用者だけが決める。盤の右下の角のつまみ（`BoardResizeGrip`）をドラッグするか、盤の上で Ctrl+ホイールを使う。主画面の大きさを変えても盤の大きさは変わらない（変わるのはドックだけ）
- つまみのドラッグ（`onBoardCornerDragged()`）では、角がポインタにいちばん近づくマスの幅を `squareForCorner()` で選ぶ。盤は中央の領域の真ん中に置くので、余白のある向きでは広げた分の半分だけ角が動く。設定への保存は離したとき（`onBoardCornerReleased()`）に1回だけ行う。広げて要る大きさが画面を超えるときはそこで止め、ステータスバーで知らせる
- 盤とドックの最小の大きさが画面に入らないときだけ、画面に入る大きさまで盤を小さくして出す（`fitBoardToScreen()`）。ドックを閉じるなどして入るようになれば戻り、保存した大きさは変えない
- つまみは盤の子の部品なので、盤の画像のコピー・保存（`ImageExportController`）では隠してから `grab()` し、画像に入れない
- 縦方向のサイズポリシーを `QSizePolicy::Fixed` にし、主画面を縦に広げた分は盤の上下の余白ではなく下段のドック（思考など）が使うようにする

Qt は、入れた配置が今の主画面に収まる所だけをドッキングのドロップ先にする。縦に長いドック（棋譜）を下段に重ねるには、主画面にその高さの余地が要る。テストは `tst_dock_drag`。

#### DockLayoutManager — ドックレイアウト管理

**ソース**: `src/ui/docks/docklayoutmanager.h`, `src/ui/docks/docklayoutmanager.cpp`

`QMainWindow` のドックの配置のうち、名前付きレイアウトの保存・復元・削除、起動時のレイアウト、ドックの固定を受け持つ。コンストラクタは `DockLayoutManager(QMainWindow*, DockRegistry*, QObject*)` で、扱うドックは `DockRegistry::docks()` から取る。規定の配置へのリセットと状態の保存は `DockRegistry` に任せる。

| メソッド群 | 説明 |
|-----------|------|
| `saveLayoutAs()` | 現在のレイアウトに名前をつけて保存 |
| `restoreLayout(name)` | 名前付きレイアウトを復元 |
| `setAsStartupLayout(name)` | 起動時に自動適用するレイアウトを設定 |
| `setDocksLocked(locked)` | ドックの移動・リサイズを禁止/許可 |
| コンストラクタの `savedLayoutsMenu` | 保存したレイアウトの一覧のメニューを受け取り、項目を作ってつなぐ（`ShellModule::createDocks()` が `ui.menuSavedLayouts` を渡す） |
| `docksLocked()` | ドックを固定しているか（「ドックを固定」のチェックの初期値） |

規定の配置に戻す（「ドックの配置を初期化」）のとドックの状態の保存（終了時）は、`DockRegistry::resetToDefault()`・`saveStates()` を直接呼ぶ（`ShellModule`・`MainWindowComposer`）。

### 10.6 UI層全体のデータフロー

以下に、ユーザーが「対局中に指し手を実行する」場面での、UI層各カテゴリの連携を示す。

```
ユーザーが盤面をクリック
  │
  ▼ [View層]
ShogiView::clicked(point) シグナル
  │
  ▼ [BoardModule::wireInternal() が接続]
BoardInteractionController::onLeftClick(point)
  │  （つまめるかは BoardInputRoute::acceptsInput() に聞く。1回目で駒を選び、2回目で移動先を決める）
  ▼
BoardInputRoute::submit(from, to)
  │
  ▼ [BoardMoveController が行き先（setInputRoute）]
[Controller] BoardMoveController::playMove(from, to)
  │  └── 動作状態（AppActivityState）と MatchCoordinator::isHumanSide() で、人間が指せる手番かを確かめる
  │      BoardInteractionController::moveFromClick() でクリックを UsiMove にして playUsiMove(move)
  │      → 対局中の窓口 LocalGameChannel::playMove(move) → MatchCoordinator::playHumanMove(move)  ← game層
  │
  ├── GameBoard::applyMove(move, 直前の手の移動先)  ← Model層（司令塔が呼ぶ）
  │     ├── ShogiBoard::replacePosition(指した後の局面)
  │     │     └── [View] ShogiView が dataChanged / standChanged で変わったマスを再描画
  │     └── piecePlaced(mover, ply) シグナル
  │           └── PieceSoundPlayer::playMoveSound()（駒音）
  │
  ├── [Controller] BoardInteractionController::onMoveApplied(from, to, ok)
  │     └── 移動元・移動先のハイライト（違法手なら駒の選択を解除）
  │
  └── Strategy::onHumanMove(played) → MatchStrategyHost::completeHumanMove()  ← game層
        └── 一手の確定（時計・千日手・最大手数）→ MatchRecordSink::appendRecord()（MatchRecordSession）
              └── LiveGameSession::appendRecord() が分岐ツリーに追記し、表示中の手を足した手へ移す
                    └── KifuNavigationState::changed
                          ├── KifuDisplayPresenter::refresh() が RecordPane（棋譜欄）などに棋譜行を追加
                          ├── BoardSyncController::syncToCurrentNode() が移動元・移動先をハイライト
                          └── CommentController / EvaluationGraphPresenter などが各自で表示を合わせる
```

<!-- chapter-10-end -->

---

<!-- chapter-11-start -->
## 第11章 views/widgets/dialogs層：Qt UI部品

本章では、ユーザーが直接目にする Qt ウィジェット群を解説する。第10章で扱った Presenter / Controller が「何を表示するか」のロジックを担うのに対し、本章のクラスは「どう描画し、どう入力を受けるか」という **ビュー実体** にあたる。

### 11.1 ShogiView — 将棋盤の描画エンジン

`src/views/shogiview.h` / `shogiview.cpp`（状態・入力・マスの位置・描画）

盤・マス・駒台のセル・座標の文字・対局者カードの位置は値の型 `BoardGeometry`（`boardgeometry.h/.cpp`）、マウス操作とドラッグは `ShogiView` 自身、描画は `BoardRenderer`（`render/boardrenderer.h/.cpp`。`ShogiView::buildRenderState()` が作る値 `BoardRenderState` だけから描くので、CLI の盤面画像と共通）、ハイライトと矢印の保持は `ShogiViewHighlighting`（`shogiviewhighlighting.h/.cpp`）に分けている。駒の描画は `PiecePainter`、盤・駒台の木肌と縁は `BoardSurfacePainter`、局面によらない部分（背景・木肌・罫線・星・駒台）の画像は `BoardStaticLayer`（`boardstaticlayer.h/.cpp`）が受け持つ。

#### 11.1.1 概要

ShogiView は QWidget を直接継承した **カスタムペイントウィジェット** であり、盤面・駒・駒台・ハイライト・矢印・段筋ラベルをすべて `paintEvent()` 内の QPainter で描画する。対局者カード（名前・時計・手番の札）と「編集終了」ボタン・駒箱の先後切り替えは描かず、子として重ねた `BoardChromeWidget` が持つ（11.1.6）。QGraphicsView は使用しない（分岐ツリーの図 `BranchTreeView` は QGraphicsView の派生）。

主な責務は以下のとおり。

| 責務 | 内容 |
|------|------|
| 盤面描画 | 9×9マス、星印、段筋ラベル、将棋盤の影・余白 |
| 駒描画 | 駒アイコン（`Piece` 型 → QIcon。`piece(Piece)`）、反転表示対応 |
| 駒台描画 | 先手・後手の持ち駒と枚数（疑似座標 file=10/11 を使用。セルの位置は `BoardGeometry::standCell(Piece)`（成駒は生駒のセル）、並ぶ駒は `BoardGeometry::standPieces(Turn)`） |
| ハイライト | 層（`BoardHighlightLayer`）ごとのマスの色付け表示（直前の手・選択・合法な移動先） |
| 矢印 | Arrow 構造体によるエンジン最善手の可視化 |
| ドラッグ&ドロップ | 駒のつまみ上げ・移動先判定 |
| 対局者カードの配置 | 盤の位置（`BoardGeometry`）を `BoardChromeWidget::setBoardGeometry()` に渡す（`relayoutChrome()`） |
| リサイズ | `resizeEvent()` で対局者カードの層を置き直す（`relayoutChrome()`）。マスの大きさは拡大・縮小（`zoomTo()`・`enlargeBoard()`・Ctrl+ホイールなど）で変え、そのたびに `rebuildGeometry()` で `BoardGeometry` を作り直す |

#### 11.1.2 レンダリングレイヤー順序

`paintEvent()`（`shogiview.cpp`）は以下の順番で背面から前面へ描画する。

```
レイヤー 0〜3 : BoardStaticLayer::draw() — 背景・盤の木肌と縁・影・罫線・星・駒台の木肌を
               1枚の画像に描いて貼る（大きさ・配色・端数倍率の位相が同じなら、前に描いた画像を使い回す）
             : BoardRenderer             — 局面編集中の駒箱
レイヤー 4   : BoardRenderer — ハイライト（選択/移動可能マス）
レイヤー 5   : BoardRenderer             — 盤上の駒
レイヤー 6   : BoardRenderer             — 駒台の駒と枚数（局面編集中は駒箱の駒も）
レイヤー 6.5 : BoardRenderer             — 候補手の矢印（駒台からの始点も駒の上に重ねる）
レイヤー 7   : BoardStaticLayer::drawCoordinates() — 段・筋ラベル（詰将棋問題一覧のプレビューも同じ関数）
レイヤー 8   : BoardRenderer             — ドラッグ中の駒（最前面）
```

ハイライト（レイヤー 4）が駒（レイヤー 5）より先に描画される点に注意。これにより、ハイライトの上に駒が重なり、移動先マスが半透明の色で示される設計になっている。

#### 11.1.3 座標系とアスペクト比

```
盤座標: (file, rank)  file=1..9（右→左）, rank=1..9（上→下）
駒台座標: file=10（右側=先手）, file=11（左側=後手）
```

1マスのアスペクト比は実物の将棋盤に基づく。

```cpp
// src/views/render/boardgeometry.h
static constexpr double kSquareAspectRatio = 34.8 / 31.7;  // ≈ 1.098（縦/横）

// src/services/boardsquaresize.h（マスの幅の範囲。盤の描画・設定の宣言・CLI の盤面画像で共通）
namespace BoardSquareSize {
inline constexpr int kMin = 20;
inline constexpr int kMax = 150;
inline constexpr int kDefault = 50;
}
```

ShogiView は設定を読まず、既定の大きさ（`BoardSquareSize::kDefault`）で始まる。大きさは持ち主が `setSquareSize()` で渡す。本体の盤は `MainWindowAppearanceController` が保存した `AppSettings::squareSize` から始め、拡大・縮小のたびに保存する。読み筋盤（`PvBoardDialog::setSquareSize()`）は本体の盤の今の大きさ、局面集ビューア・詰将棋を解く画面はそれぞれの設定（`GameSettings::sfenCollectionSquareSize`・`TsumeshogiSettings::playPreferences`）で始める。どの宣言も範囲は `BoardSquareSize` で、読む側で範囲を確かめ直さない。

盤の位置は、変えない値の型 `BoardGeometry` に1度だけ計算して持つ。条件は `BoardGeometry::Params`（マスの幅 `squareSize`・盤と駒台の間 `standGapCols`・反転 `flipped`・筋と段の数・段の文字の幅を測る書体）で、マスの幅が横の基準ピクセル、縦は `squareSize * kSquareAspectRatio`（`fieldSize()`）。ShogiView は `m_geometry` を1つ持ち（`boardGeometry()`）、マスの大きさ・反転・盤が変わったときに `rebuildGeometry(squareSize, flipped)` で作り直す。描画・入力・ハイライト・対局者カードの配置はこの値を読むだけで、補いの計算やオフセットの足し上げはしない。

| 関数 | 内容（すべてウィジェット座標） |
|------|------|
| `fieldSize()`・`viewSize()` | 1マスの大きさ（縦長）、ウィジェット全体の大きさ（盤・駒台・座標の帯・影・外側の余白） |
| `board()`・`surface()` | 盤のマス目の範囲、盤の木肌（四辺の座標の帯を含む。反転しても位置は変わらない） |
| `square(file, rank)`・`squareAt(pos)` | 盤のマス（反転を含む）、点がある盤のマス（盤の外なら `QPoint()`） |
| `fileLabel(file)`・`rankLabel(rank)`・`labelPixelSize()` | 筋・段の文字の帯（反転すると上下・左右が替わる）、筋・段の文字の大きさ（1つだけ） |
| `stand(Turn)`・`standCell(Piece)`・`standPieces(Turn)` | 駒台、駒（成駒は生駒）を置くセル、駒台に並ぶ8つの生駒 |
| `standSurface(area)`・`standPieceArea(cell)` | 駒台・駒箱の木肌、セルの中で駒を描く範囲 |
| `playerCard(Turn, cardHeight, areaHeight)`・`standGap()` | 対局者カード（駒台の外側）、駒台とカード・駒箱の間 |
| `pieceBoxLabel(box)`・`pieceBoxSideSelector(box)`・`pieceBoxCell(box, rank)` | 駒箱の見出し・先後の切り替え・セル（static） |

駒台は2列4段で、先手の駒台（反転していないとき）は左の列が上から飛・金・桂・歩、右の列が王・角・銀・香。後手の駒台と反転したときの駒台は、その並びを180度回したもの。クリック位置から盤・駒台・駒箱の位置（`BoardLocation`）を求めるのは `ShogiView::locationAt()`（盤は `BoardGeometry::squareAt()`、駒台は `standCell()` のセルで判定する）。

#### 11.1.4 主要メソッド

| メソッド | 説明 |
|---------|------|
| `setBoard(ShogiBoard*)` | モデル（局面）を差し替え、別の盤なら全体を描き直す（同じ盤なら何もしない。局面の変化は盤の通知で変わったマスだけを描き直す。駒の画像は作ったとき・駒のセットと反転が変わったときに読み直す） |
| `setSquareSize(int)` | マスの幅を変えて盤の位置を計算し直す（範囲 `BoardSquareSize` の外は端に寄せる。CLI の盤面画像・外観の見本・読み筋盤なども同じ入口） |
| `highlighting()->setHighlights(layer, locations)` | 層のマスの置き換え（空なら消去。（`ShogiViewHighlighting`。変わったマスだけ描き直す） |
| `highlighting()->setArrows(arrows)`・`arrows()` | 矢印（`ShogiViewHighlighting::Arrow`）の置き換え・読み出し（ShogiView は転送しない） |
| `setPieceBoxSide(Turn)`・`pieceBoxSide()` | 駒箱の駒をどちらの駒として出すか（表示だけ。正本は `PositionEditSession`） |
| `setFlipMode(bool)` | 反転表示の切り替え |
| `setPositionEditMode(bool)` | 局面編集モードの ON/OFF |
| `chrome()` | 対局者カード・時計・手番の札（`BoardChromeWidget`）。名前・時計は `view->chrome()->card(Turn::Black)->setName()`・`setClockText()`、手番・時計の警告は `view->chrome()->setActiveSide(Turn)`・`setUrgency()` を直接呼ぶ |
| `locationAt(QPoint)` | ウィジェット座標から位置 `BoardLocation`（盤・駒台・駒箱）を求める |
| `boardGeometry()` | 盤・駒台・座標の文字の位置（`BoardGeometry`。11.1.3） |
| `enlargeBoard() / reduceBoard()` | 盤の拡大/縮小（±1px。ボタン・Ctrl+ホイール（`wheelEvent()`）の操作はここを通り、主画面の盤の右下の角のドラッグは、マスの幅を渡す `zoomTo()` を使う。つまんでいる駒を放してから変え、変わると `fieldSizeChanged` で知らせる。主画面は `MainWindowAppearanceController`、読み筋盤などは `BoardViewerWidget` がこの知らせでウィンドウを合わせる） |
| `toImage(qreal)` | 現在の盤面を QImage として出力 |

#### 11.1.5 ハイライトと矢印

**ハイライト** は層（`BoardHighlightLayer`：`LastMoveFrom`・`LastMoveTo`・`Selection`・`LegalDestinations`）ごとのマスの一覧（`QList<QPoint>`）を値で持つ。呼び出し側は `setHighlights(layer, squares)` で層のマスを置き換え、`highlights(layer)` で読む。色と描く順は層で決まり（移動元は黄緑系、移動先・選択は橙系、合法な移動先は青の縁取り）、呼び出し側は色を渡さない。`ShogiViewHighlighting::drawHighlights()` がマスの内側を半透明に塗る。

**矢印** は `ShogiViewHighlighting::Arrow` 構造体で表現され、`view->highlighting()->setArrows()` で渡す（矢印を描き持つのは `ShogiViewHighlighting` だけ）。移動元・移動先座標、優先順位（1=最善手）、色、線種を持ち、検討機能で複数の候補手を盤上に視覚化する。駒打ちの場合は `dropPiece` フィールドに駒（`Piece`）を格納する。

#### 11.1.6 対局者カード・時計・手番表示（BoardChromeWidget）

`src/views/boardchromewidget.h`

対局者カード（先手・後手の `PlayerCard`。`card(Turn)`）、局面編集の「編集終了」ボタン（`setEditExitButtonVisible(bool)`。押すと `editExitRequested`。`ShogiView::setEditExitButtonVisible()` が中継し、`PositionEditSession` が出し入れする）、駒箱の先後切り替え（`placePieceBoxSelector()`・`setPieceBoxSide()`・`pieceBoxSideClicked`）は、`BoardChromeWidget` が持つ。駒箱の先後の正本は局面編集の `PositionEditSession`（`pieceBoxSide()`）で、`pieceBoxSideClicked` を受けて覚え、盤（`ShogiView::setPieceBoxSide()`）とボタンの印に表示させる。

- ShogiView の子として盤と同じ大きさで重ね、部品のある範囲だけをマスク（`setMask`）で残す。それ以外のクリック・描画は下の ShogiView に届くので、盤の入力はそのまま。
- ShogiView は盤の位置（`BoardGeometry`）を `setBoardGeometry(std::optional<BoardGeometry>)` で渡すだけ（盤が無ければ `std::nullopt` で、カードを隠す）。カードの位置は `BoardGeometry::playerCard()`（駒台の外側）で決まり、ShogiView は駒箱をカードの下に置く。対局者名の大きさ（マスの高さに対する比）は `BoardGeometry::kNameFontScale`。
- `PlayerCard`（`src/views/playercard.h`。QFrame）は1側1枚で、上から手番の札・名前（`ElideLabel`、2行分。`nameLabel()`）・時計（`QLabel`。`clockLabel()`。太さ DemiBold は作るときに付け、大きさは配置のたびに枠に合わせる）を子に持つ。QLayout は使わず `place(rect, Metrics)` で並べるので、隠れている間も位置は同じ。手番でない側にも札の場所を取っておき、手番が替わっても名前と時計は動かない。名前は `setName()`（▲▼△▽ の印は外し、盤の向き `setFlipped()` に合わせて付け直す）、時計は `setClockText()`、配色は `applyColors(colors, active, clockColor, showBadge)`。スタイルシートは色の組ごとに覚えて使い回す。オブジェクト名（`blackPlayerCard`・`blackNameLabel`・`blackClockLabel`・`turnLabelBlack` など）は変えていない。
- 手番（`setActiveSide(Turn)`。ShogiView は `ShogiBoard::turnChanged` を `BoardChromeWidget::setActiveSide` に直接つなぐ）・時計の警告（`setUrgency()`）の状態は `BoardChromeWidget` にあり、`BoardAppearance::colorsChanged` を自分で受けて両方のカードの `applyColors()` を呼ぶ。手番の札は盤が置かれているときだけ出す。
- ShogiView には名前・時計・手番を転送する関数を持たせない。呼び出し側は `view->chrome()->card(Turn)->…`・`view->chrome()->…` を直接呼ぶ。部品は ShogiView の子孫なので `findChild` と `grab()`（盤面画像の書き出し）にも含まれる。

```
Urgency::Normal → 通常の時計の色
Urgency::Warn10 → 警告色（残10秒）
Urgency::Warn5  → 強い警告色（残5秒・秒読み）
```

---

### 11.2 主要ウィジェット一覧

`src/widgets/` ディレクトリに配置されたウィジェット群の一覧を示す（棋譜1手分などの表示用データクラスは `src/models/`、メニューウィンドウは `src/dialogs/` にある）。

| クラス名 | 基底クラス | 配置場所 | 機能 |
|---------|-----------|---------|------|
| RecordPane | QWidget | 棋譜ドック（既定は右側） | 棋譜一覧（QTableView。指し手・消費時間・しおり・コメントの列と、列の表示の切り替え）＋分岐候補一覧（折りたたみ可）＋ナビゲーションボタン＋文字サイズ・しおり編集のボタン。コメントの編集欄は持たない（棋譜コメントのドック） |
| ThinkingPanel | QWidget | 思考ドック | 対局・棋譜解析のエンジン2つ分の情報帯（`EngineInfoWidget`）と思考の表（`ThinkingTableView`）、文字の大きさのボタン、対局中の候補手の矢印のチェック（渡された `BoardArrowActions` の手番側・先読み側の `QAction`（必須）に `ActionBinding::bindCheckable()` で結ぶだけ）。2つ目のエンジンは `setSecondEngineVisible()` で出す。情報帯は表のすぐ上に続けて置き、2つの表は1つの列幅を使う（片方の `userColumnWidthChanged` をもう片方の `reloadColumnWidths` に結ぶ）。読み筋の「盤面」ボタンは `pvRowClicked(ShogiEngineThinkingModel*, int)` で通知する |
| PvTableView | QTableView | 思考の表・棋譜解析の結果の表 | 読み筋の表。数値の列の右寄せ3桁区切り、「盤面」ボタン（クリックか Enter で `boardRequested(int)`）、読み筋の描き方、行の高さと文字の大きさ（`setFontPointSize()`）を受け持つ。列の役割は `Columns`（`numeric`・`board`・`pv`）で渡し、列幅は使う側が決める |
| ThinkingTableView | PvTableView | 思考ドック・検討ドック | 思考の表。対局のエンジン2つと検討タブで共用し、列幅（保存と復元）を受け持つ。「盤面」ボタンは `pvRowClicked(ShogiEngineThinkingModel*, int)` で知らせる |
| ConsiderationPanel | QWidget | 検討ドック | 検討タブの操作（エンジン選択・時間・MultiPV・矢印の表示・開始/中止）と表を作る。矢印のチェックは渡された `BoardArrowActions::consideration()`（必須）に `ActionBinding::bindCheckable()` で結ぶだけ。設定は `ConsiderationSettings` を正本として持ち（`settings()`・`setSettings()`・`settingsChanged`）、開始/中止のボタンと経過時間は実行の状態 `RunState`（`Idle`・`Running`・`Waiting`。`EngineDisplayPresenter` が `setRunState()` で設定する）で決まる |
| UsiLogPanel / CsaLogPanel / CommentEditorPanel | LogPanel / LogPanel / QWidget | USI通信ログ・CSA通信ログ・棋譜コメントの各ドック | 各ドックの中身。通信ログの2つは共通の基底 `LogPanel`（ログ・文字の大きさ・折り返し・最新へ・全てコピー・消去・コマンドの欄）の派生で、操作列に足す部品（エンジン名・接続状態）とコマンドの送り先だけを決める。`CsaLogPanel` は CSA通信対局の待機ダイアログ（`CsaWaitingDialog`）のログ窓にもそのまま入れる。同じ設定を使うパネル（ドックと待機ダイアログ）は、文字の大きさと折り返しを変えたら互いに合わせる（`LogPanel` が生きているパネルの一覧を持ち、設定のキーが同じパネルに伝える） |
| BranchTreeView | QGraphicsView | 分岐ツリーのドック（ドックの中身そのもの。objectName は `branchTreeView`） | 分岐ツリーの図（`KifuBranchTree` を読むだけの観察者）。`setTree(tree)` でツリーの型付きの知らせを自分で受け、`nodeAppended` で手順の末尾に1手足しただけならその手だけを描き足し、それ以外（新しい変化・並べ替え・削除・作り直し）は作り直す。外とは `KifuBranchNode` の ID だけでやり取りする（`setCurrentNode(nodeId, center)`・`currentNodeId()`、シグナル `nodeActivated(nodeId)`・`nodeContextMenuAboutToShow(nodeId, menu)`、スロット `refreshNode(nodeId)`）。描く前に届いた表示中の手は、描いた時点で目立たせる。キー・マウス・ホイール・右クリックは `QGraphicsView` のイベント関数の上書きで受ける（イベントフィルタは使わない）。折りたたみもノード ID で指定する（`setCollapsed`・`isCollapsed`・`isCollapsible`・`expandAll`）。選べるかは `setClickEnabled()`（`UiStatePolicyManager` が決める）。テスト・自動化用に `isDrawn(nodeId)`・`laneOf(nodeId)`・`rebuildCount()` を持つ。行（変化）の折りたたみと段の割り当ては値型 `BranchTreeLayout`（`branchtreelayout.h/.cpp`）が計算する |
| BranchNodeItem | QGraphicsPathItem | BranchTreeView の中 | 図の1手（開始局面も同じクラスで、少し大きく太い枠で描く）。ノード ID・行・手数を型付きのメンバで持ち、`setCurrent()`・`setComment()`・`setCollapsedBadge()` で見た目を変える。`BranchTreeItemRoles`（`src/common/branchtreeitemroles.h`）の項目は自動化 API が読むためだけに付ける |
| EvaluationChartWidget | QWidget | MainWindow 下部（QDockWidget） | 評価値グラフ（2エンジン対応、ゼロライン、カーソル線）。描画は `EvaluationChartView`（QPainter で描き、変わった範囲だけを描き直す）。点は `setSeries()` で渡された `EvaluationSeries`（書き手は `EvaluationGraphPresenter`）を描くだけ。表示の設定は値 `EvaluationChartSettings`（`chartSettings()`・`setChartSettings()`。変えると `AnalysisSettings::evalChart` に保存）、軸は `EvaluationChartRange::compute()` が設定・点の範囲・描く場所の大きさから決める（`axes()`）。「表示設定…」は `settingsRequested` を出すだけで、ダイアログは `DialogLauncher` が開く |
| EngineInfoWidget | QWidget | 思考・検討のページ内（エンジンごとの情報帯。思考の表のすぐ上） | `EngineStatusModel` の値を、手番の印・エンジン名に続けて「項目名 値」で1行に並べる（予想手・探索手・深さ・ノード数・探索局面数/秒・ハッシュ使用率。予想手の項目は隠せる）。探索状況（`EngineSearchStatus`）の数値の書式（3桁区切り・百分率）はここで決める。項目の幅は項目名と見本の値を実際に描く書体で測るだけで決め、届いた値では変えない。余った幅はエンジン名、さらに余れば探索手の定跡の表記（`KifuPresentation::bookMove`）に使うので、同じ幅の帯はエンジン名や値によらず同じ位置に揃う。想定より長い値は `ElideLabel` が省略し、全文はツールチップで読める。1行に収まらなければエンジン名と指し手の行と数値の行に折り返す。高さは固定で親の最小の高さになるので、隠れている間は折り返さず、行を増やすのは画面に描いた後にする（ドックのタブの裏の帯は `isVisible()` でも見えている扱いのまま起動時の仮の幅で残り、そこで増やすとメインウィンドウを押し広げる）。部品は大きさを固定して置くので、値の更新で配置を計算しない。手番の印は `setSide()` で受ける（`EngineDisplayPresenter` が決める） |
| GameInfoPane | QWidget | 対局情報ドック（思考などのドックとタブにまとめる） | 対局情報のツールバー（元に戻す・切り取り・行の追加など）＋ QTableView。中身・編集の履歴は `GameInfoEditModel`（`src/models/`）。`Qt::DisplayRole`・`Qt::EditRole` は書いたままの文字列（編集・コピー・棋譜に使う）で、画面に出す文字（項目名・内容の表記と、空の内容の薄い案内文）はモデルの `PresentedTextRole` の1つで作る。表の描画（デリゲート）・項目名の列幅・読み上げ・ツールチップはどれもそれを読む。編集は表に入れた時点で文書に入る（「対局情報更新」のボタンは無い）。合成ルートが作り、棋譜の文書（`KifuDocument`）の対局情報を編集する画面としてつなぐ（文書の `headerReset` で中身を入れ、表が変わると `gameInfoEdited` で文書に返す） |
| AnalysisResultsPanel | QWidget | 棋譜解析の結果ドック | 操作列 `KifuAnalysisControlBar`・まとめ・絞り込みの帯 `KifuAnalysisFilterBar`・結果の表 `KifuAnalysisTableView`（`PvTableView` の派生。列幅を保存する）・境目 `KifuAnalysisSplitter`・選んだ手の説明を並べ、選んだ行と絞り込みを受け渡す。モデルは `setModel()` で1度だけ結ぶ。ドックの表示は `KifuAnalysisController` が行う（9.8節） |
| MenuWindow | QWidget | メニューのドック（棋譜ドックとタブにまとめる。`src/widgets/`） | メニュー項目をボタン形式で表示（タブ付き、お気に入り、カスタマイズモード）。作るのは `MenuWindowController` |
| MenuButtonWidget | QWidget | MenuWindow 内 | QAction をアイコン＋テキストで表示するカスタムボタン、D&D対応。見た目と大きさは `MenuButtonFace`、ドラッグの開始と中身は `MenuFavoriteDrag` が持つ |

ドックのパネル（RecordPane・ThinkingPanel・GameInfoPane・ConsiderationPanel・UsiLogPanel・CsaLogPanel・CommentEditorPanel・AnalysisResultsPanel・BranchTreeView）は、どれも `QWidget` の派生で、部品をコンストラクタで作りきる。外から後で中身を作らせる公開の関数や、中身を返す関数は持たない。`DockRegistry::createAll()` はパネルそのものをドックに入れる。

#### 汎用部品

| クラス名 | 基底クラス | 機能 |
|---------|-----------|------|
| CollapsibleGroupBox | QWidget | クリックで展開/折りたたみ可能なグループボックス |
| ElideLabel | QLabel | テキスト省略表示ラベル（幅に収まらない文字をエリプシスで省略） |
| GlobalToolTip | QFrame | 軽量なカスタムツールチップポップアップ（XSS対策済み） |
| AppToolTipFilter | QObject | Qt 標準ツールチップを GlobalToolTip に置き換えるイベントフィルタ |
| FlowLayout | QLayout | 自動折り返しレイアウト（Qt サンプルコード準拠） |
| LongLongSpinBox | QAbstractSpinBox | 64bit 整数対応スピンボックス（Qt 標準 QSpinBox は int 範囲のみ） |
| DialogUtils | （名前空間） | ダイアログの大きさの保存・復元（`restoreDialogSize`・`saveDialogSize`）など |
| FontSizeHelper | QObject | A-/A+ のフォントサイズ調整（範囲・保存・変更の通知）。設定の宣言を渡すと初期値の読み込みと保存も行う |
| FontSizeControl | QObject | A-/A+ のボタン2つを `FontSizeHelper` に結ぶ。ボタンの文字・見た目と大きさ（ドックのパネルは `PanelButton::setup()`、ダイアログと定跡ウィンドウは `Sizing::Dialog` で、見た目は `AppTheme` の役割 `AppTheme::Role::PanelTool`、大きさは文字に合わせる）・ツールチップと読み上げ名（「文字を小さくする」「文字を大きくする」）と、範囲の端で押せなくする処理はここだけで決める。ボタンは呼び出し側が置き、objectName も呼び出し側が決める。ボタンには役割のプロパティ `FontSizeControl::kRoleProperty`（`"fontSizeControl"`。値は `"decrease"`・`"increase"`）を付け、テストは表示の文字ではなくこれで探す |
| DialogFontScale | QWidget | 全ダイアログ・メッセージボックスに A-/A+ と保存を付ける（`install(dialog, 宣言, options)`）。各部品を元の大きさからの差で拡大・縮小する |
| EditActions | QObject | 元に戻す・やり直す・切り取り・コピー・貼り付けの5つの `QAction`（`enum Kind`、`action(kind)`・`setEnabled(kind, on)`）。標準ショートカット（`QKeySequence::Undo` など。`Qt::WidgetWithChildrenShortcut` で host に追加）・アイコン・実際のショートカットを添えたツールチップはここだけで決める。ボタンは `createButton(kind, parent)`（`setDefaultAction` した `QToolButton`。フォーカスを取らない。見た目と大きさは `PanelButton::setup` の既定で、ほかのパネルの小さなボタンと同じ。使う側は色を選ばない）。何をするか・有効にするかは呼び出し側が決める（`CommentEditorPanel` は `QTextEdit` の `undo()` などと `undoAvailable` などに、`GameInfoPane` は自分の編集の履歴とクリップボード操作に結ぶ） |
| ActionBinding | （名前空間） | パネルのチェックを、呼び出し側が持つ切り替えの checkable な `QAction` に結ぶ（`bindCheckable(button, action)`。QAction は必須で正本。チェックは今の値から始め、どちらを変えてももう片方が合う）。思考ドック・検討タブ・定跡ウィンドウのチェックが使い、パネルは QAction を作らない |
| EngineSelector | QObject | 登録エンジンを選ぶ部品（下記） |
| PlayerSetupWidget | QWidget | 対局開始ダイアログの対局者1人の欄（下記。game 層の `PlayerChoice`（`startgamedialogdata.h`）を使うので、widgets ではなく `src/dialogs/` にある） |
| TimeControlEditor | QWidget | 片方の対局者の持ち時間（時間・分）・秒読み・加算の欄（下記） |
| SettingsFormBinding | （値の型） | 入力欄と設定の宣言（`Setting<T>`）の対応の表（下記） |

#### EngineSelector — 登録エンジンを選ぶ部品

**ソース**: `src/widgets/engineselector.h/.cpp`

エンジンを選ぶ画面に共通の処理を1か所にまとめた部品である。
部品は呼び出し側が置き（.ui の部品でもよい。objectName は変わらない）、`Widgets{combo, settingsButton, hint}` で結ぶ。コンボは必須で、ほかは無ければ `nullptr`。
`Options` には選択の保存先 `keys`（`EngineSelectionSettings::SelectionKeys`。設定の詳細は `settings-service.md` の7章）、内蔵エンジンの項目の表示名 `builtinLabel`（空なら置かない）、一覧に出す登録エンジンの絞り込み `filter` を渡す。

| 操作 | 内容 |
|---|---|
| コンストラクタ | 登録エンジンの一覧を読み、保存した選択を名前で戻す（以前の版の番号・パスのキーも読む）。保存が無ければ先頭の登録エンジン |
| `selected()` | 選んだ登録エンジン（`std::optional<EngineEntry>`。作者名も持つ）。内蔵の項目・未選択なら `std::nullopt` |
| `isBuiltinSelected()` | 内蔵エンジンの項目を選んでいるか |
| `saveSelection()` | 選んだエンジンの名前を保存する（内蔵の項目なら空の名前） |
| `reload()` | 一覧を読み直す（選んでいたエンジンは保つ） |
| `select(name)`・`setEnabled(bool)` | 名前で選ぶ。対局の実行中などにコンボと「設定」ボタンを止める |
| `selectionChanged()` | 選んだエンジンが変わった |
| `settingsRequested(engine)` | 「設定」が押された。設定ダイアログ（`ChangeEngineSettingsDialog`）は dialogs にあり widgets から include できないので、受け手が `ChangeEngineSettingsDialog::showFor()` で開く |

「設定」ボタンは登録エンジンを選んでいるときだけ押せる。コンボは項目が1つも無いときに無効にする。案内（`hint`）は登録エンジンが無いときだけ出す（棋譜解析のダイアログが使う）。
「設定」を押したときに登録エンジンを選んでいなければ、「将棋エンジンが選択されていません。」のエラーを出す。

使う画面は次のとおり。

| 画面 | 保存先（`EngineSelectionSettings`） | 「設定」の受け手 |
|---|---|---|
| `KifuAnalysisDialog` | `kifuAnalysisSelection()` | ダイアログ自身 |
| `TsumeShogiSearchDialog` | `tsumeSearchSelection()` | ダイアログ自身 |
| `TsumeshogiGeneratorSettingsPanel`（詰将棋局面生成ダイアログの上段の欄） | `tsumeshogiGeneratorSelection()` | 欄の部品自身（設定ダイアログの親は `window()`） |
| `TsumeCollectionDialog` | `tsumeCollectionSelection()`（内蔵の項目「内蔵の判定」と、名前に KomoringHeights を含む登録エンジンだけ） | 「設定」ボタンなし |
| `CsaGameDialog` | `csaGameSelection()` | ダイアログ自身 |
| `StartGameDialog`（`PlayerSetupWidget` が使う。内蔵の項目を「人間」にする） | `GameSettings::StartGame::player1`・`player2` の `engineName`（以前の版の `engineNumber`・`enginePath` も読む） | `PlayerSetupWidget::engineSettingsRequested(engine)` を出し、ダイアログが開く |
| `ConsiderationPanel`（検討タブ） | `considerationSelection()` | `engineSettingsRequested(engine)` を出し、`ConsiderationUiController::onEngineSettingsRequested()` が開く |

`KifuAnalysisDialog`・`TsumeShogiSearchDialog` は選んだエンジンを `engine()`（`std::optional<EngineEntry>`）で返す。`KifuAnalysisController`・`TsumeSearchUiController` はそこからパスと名前を取る。
テストは `tests/tst_engineselector.cpp`（名前での保存と復元、以前の版の番号、未登録、内蔵の項目と絞り込み、詰将棋問題一覧の以前の版の保存値、「設定」と読み直し）。

#### PlayerSetupWidget・TimeControlPanel・TimeControlEditor — 対局開始ダイアログの対局者と持ち時間の欄

**ソース**: `src/dialogs/match/playersetupwidget.h/.cpp`, `src/widgets/timecontrolpanel.h/.cpp`, `src/widgets/timecontroleditor.h/.cpp`

対局開始ダイアログ（`StartGameDialog`）は、上段に先手／下手と後手／上手の対局者のカード（`frameFirstPlayer`・`frameSecondPlayer`。見出しは ▲・△ の印と、人間かエンジンかの札 `labelFirstPlayerKind`・`labelSecondPlayerKind`（役割 `HumanPill`・`EnginePill`））を並べ、その間に先後の入れ替え（`pushButtonSwapSides`）を置く。中段は左に持ち時間のカード（`frameTime`）、右に対局条件のカード（`frameConditions`。開始局面・最大手数・持将棋・人を手前に表示・連続対局）、下段に棋譜の保存（`frameKifuSave`）。スクロールの外、決定ボタンの上に、始める条件をまとめた帯（`labelStartSummary`。役割 `InfoBanner`。対局者名とエンジン名は HTML を逃がして入れる）を置く。`.ui` には入れ物のカードだけを置き、対局者の欄と持ち時間の欄はダイアログがコードで入れる。部品の objectName は以前の `.ui` と同じで、末尾に番号（1=先手／下手、2=後手／上手）が付く（`comboBoxPlayer1`・`lineEditHumanName1`・`pushButtonEngineSettings1`・`stackedWidgetPlayer1`・`basicTimeHour1`・`basicTimeMinutes1`・`byoyomiSec1`・`addEachMoveSec1` など）。

`PlayerSetupWidget(side, saved, parent)` は対局者1人の欄である。`saved` はその対局者の保存先（`GameSettings::StartGame::Player`）。

| 操作 | 内容 |
|---|---|
| コンボ | 先頭が「人間」、その後に登録エンジンが並ぶ（`EngineSelector` の内蔵の項目を「人間」に使う） |
| 下の欄 | 人間なら名前の入力欄、エンジンなら「エンジン設定」ボタン |
| `choice()`・`setChoice()` | 選んだ対局者（`PlayerChoice`。時間は含まない） |
| `load()` | 保存した選択を読む。保存したエンジンが一覧に無ければ（削除されていれば）人間にする。別のエンジンには替えない |
| `save()` | 選択を保存する。人間を選んでいるときは、前に選んだエンジンを残す |
| `reset(engine)` | 既定値に戻す（`engine` なら先頭の登録エンジン。無ければ人間） |
| `kindChanged()` | 人間かエンジンかが変わった |
| `choiceChanged()` | 選んだ対局者・名前が変わった（ダイアログの帯を合わせる） |
| `engineSettingsRequested(engine)` | 「エンジン設定」が押された。設定ダイアログは受け手（ダイアログ）が開く |

`TimeControlPanel(parent)` は持ち時間のカードの中身で、両者の時間をまとめて扱う。

| 部品・操作 | 内容 |
|---|---|
| 「後手／上手に別の時間を設定」（`checkBoxSeparateSecondPlayerTime`） | オフなら「両者」の1行だけを出し、その値を両者に使う。オンなら「先手／下手」「後手／上手」の2行。隠した後手の行の値は残し、保存もする（`rowValue`） |
| よく使う設定（`timePreset0`〜`timePreset4`） | 10分切れ負け・10分＋秒読み30秒・30分＋秒読み60秒・1手30秒・5分＋加算5秒。押すと「別の時間」を外し、両者の時間・方式を入れ、時間切れ負けを付ける |
| 持ち時間の後（`timeMethodNone`・`timeMethodByoyomi`・`timeMethodIncrement`） | 方式は両者で1つ。選んだ方式の秒数の欄だけを出し、ほかの方式の秒数は両者とも0にする。読み込んだ値・入力した値からも決まる（`TimeControlEditor::methodOf`） |
| 「時間切れを負けにする」（`checkBoxLoseOnTimeOut`） | 持ち時間のカードの中に置く |
| `value(index)`・`rowValue(index)`・`setValues(first, second)`・`swapSides()` | 対局に使う時間（「別の時間」がなければ1行目）・その行の値・両者の値を入れる・先後の入れ替え（「別の時間」があるときだけ） |
| `describe(side)` | 帯に出す時間の表記（「10分＋秒読み30秒」など） |
| `changed()` | 時間・方式・「別の時間」が変わった |

`TimeControlEditor(side, parent)` は1行分の時間の欄（時間・分と、方式に合わせた秒読みか加算の秒数）である。`value()`・`setValue()` で `TimeControlSide` を読み書きする（秒より細かい値は持たない）。`setMethod()` で出す秒数の欄を決める。今の方式と違う秒数が入ったら `byoyomiEntered`・`incrementEntered` で知らせ、パネルが方式を切り替える。

開始局面の一覧は `Handicaps::kAll` から作る（「現在の局面」の次に手合割の表の順。左七枚落ち・右七枚落ちも選べる）。選んだ手合割は `StartGameDialogData::startingHandicap` に入る。時間設定の検証は `TimeControlValidator::validate(p1, p2, hasEngine)`（`TimeControlSide` を2つ受け取る）。

#### SettingsFormBinding — 入力欄と設定の対応の表

**ソース**: `src/widgets/settingsformbinding.h/.cpp`

入力欄ごとに `add(欄, Setting<T>)` で保存先を1度だけ書けば、`load()`・`save()`・`reset()` がすべての欄を同じ表で扱う。読み込み・保存・既定値に戻すで同じ項目を3回並べなくてよい。`reset()` は宣言の既定値（`defaultValue()`）を入れ、保存はしない。

| 欄 | 設定の型 | 結ぶ値 |
|---|---|---|
| `QSpinBox` | `Setting<int>` | 値 |
| `QDoubleSpinBox` | `Setting<double>` | 値 |
| `QAbstractButton`（チェックボックス・ラジオボタン） | `Setting<bool>` | checked |
| 2つのラジオボタンの組（`add(false の欄, true の欄, 宣言)`） | `Setting<bool>` | true の欄が選ばれているか |
| ラジオボタンの組（`QList<QAbstractButton*>`） | `Setting<int>` | 選んだ位置（範囲外は先頭） |
| `QGroupBox`（チェックできるグループ） | `Setting<bool>` | checked |
| `QComboBox` | `Setting<int>` | 選んだ位置 |
| `QLineEdit` | `Setting<QString>` | 文字。`defaultText` を渡すと、未保存のときと既定値に戻すときにその値を使う |

`StartGameDialog`（対局者・時間・開始局面以外の欄）・`TsumeshogiGeneratorSettingsPanel`（生成の条件の欄と説明の開閉。「手順も出力」の欄は `TsumeshogiGeneratorDialog`）・`KifuAnalysisDialog`（思考時間と範囲のラジオの組。開始・終了手数は欄の上限を決める `setMaxPly` の後で戻すので表に入れない）・`TsumeShogiSearchDialog`（探索の制限時間の欄とラジオの組）のほか、通信対局と定跡の展開・登録・マージ・取り込みのダイアログが使う。詰将棋生成ダイアログの「既定値に戻す」は、生成の条件の表の `reset()` で宣言の既定値に戻す。

#### デリゲート

| クラス名 | 基底クラス | 機能 |
|---------|-----------|------|
| ItemTextDelegate | QStyledItemDelegate | 見た目は QStyledItemDelegate と同じで、項目の文字を `ItemTextPainter` に描かせる（下の各デリゲートの基底） |
| NumericRightAlignCommaDelegate | ItemTextDelegate | テーブル内の数値を3桁カンマ区切り＋右寄せ表示（思考・検討の表の列0〜3、解析結果の表） |
| PvTextDelegate | ItemTextDelegate | 読み筋のように長い文字列の列を軽く描く |
| KifuMoveDelegate | ItemTextDelegate | 指し手の列を、指し手用の字形を選んで描く（エンジン情報欄・定跡ウィンドウなど）。書体の規則は表のモデルの FontRole と同じ `MoveFont`（`src/style/movefont.h`） |
| RecordHighlightDelegate | ItemTextDelegate | 棋譜欄・分岐候補欄の現在行の目印とセルの大きさのキャッシュ |
| TableButtonDelegate | QStyledItemDelegate | セルを角丸のボタン風に描く。読み筋や変化を盤で見る「盤面」列は、どの表も盤の印（`Face::BoardIcon`。形は `BoardIcon`）で描く（思考・検討の表、解析結果、詰将棋の局面生成の結果、詰将棋を解く画面の「応手の一覧」「この駒の働き」）。表の外のボタン（「盤面で見る」「詰み手順を見る」）は、文の前に同じ印を付ける |

---

### 11.3 ダイアログ一覧

`src/dialogs/` ディレクトリに配置されたダイアログ群の一覧を示す。

| クラス名 | 基底クラス | .ui ファイル | 用途 |
|---------|-----------|------------|------|
| StartGameDialog | QDialog | startgamedialog.ui | 対局開始パラメータ収集（対局者・持ち時間・開始局面・連続対局設定）。先手・後手の対局者と時間の欄は `.ui` に置かず、`PlayerSetupWidget`・`TimeControlEditor` を2つずつコードで作ってグループに入れる。対局者・時間・開始局面以外の欄は `SettingsFormBinding` で設定と結ぶ |
| TsumeShogiSearchDialog | QDialog | tsumeshogisearchdialog.ui | 詰み探索の設定（エンジン選択・探索の制限時間）。選んだエンジンは `engine()`（`std::optional<EngineEntry>`）、制限時間は `timeLimitMs()`（ms。0 は無制限） |
| KifuAnalysisDialog | QDialog | kifuanalysisdialog.ui | 棋譜解析パラメータ収集（解析範囲・エンジン・思考時間）。選んだエンジンは `engine()`（`std::optional<EngineEntry>`）、範囲と思考時間は「解析開始」（`accept()`）で決めた `options()` |
| CsaGameDialog | QDialog | csagamedialog.ui | CSA通信対局設定（サーバー接続情報・対局者選択。エンジンは `EngineSelector` で選ぶ） |
| CsaWaitingDialog | QDialog | なし | CSA通信対局の接続待機表示（状態遷移・ログ表示） |
| EngineRegistrationDialog | QDialog | engineregistrationdialog.ui | USIエンジンの登録・削除・option自動取得 |
| EvaluationChartSettingsDialog | QDialog | なし | 評価値グラフの表示設定。今の設定と軸を受け取り、選んだ値を `settings()`（`EvaluationChartSettings`）で返す。評価値グラフの「表示設定…」（`settingsRequested`）を受けて `DialogLauncher::displayEvaluationChartSettings()` が開き、`setChartSettings()` でグラフに渡す |
| ChangeEngineSettingsDialog | QDialog | changeenginesettingsdialog.ui | USI engine options の編集（テキスト/スピン/チェック/コンボ/ファイル選択）。`ChangeEngineSettingsDialog(engine, parent)` で登録エンジン1つ（`EngineEntry`）を渡して作り、見出しにエンジン名と作者名を出す。開いて閉じるまで待つのは `showFor(engine, parent)` の1つ（エンジン登録・対局開始・棋譜解析・詰み探索・詰将棋生成・CSA 通信対局のダイアログと検討タブが使う） |
| PromoteDialog | QDialog | promotedialog.ui | 成り/不成の選択確認（`ask(parent)` で出して答えを返す。主画面の盤と詰将棋を解く画面で共通） |
| VersionDialog | QDialog | versiondialog.ui | バージョン情報表示 |
| PvBoardDialog | QDialog | なし | 読み筋（PV）再生ウィンドウ（ShogiView を内蔵、ナビゲーションボタン付き）。読み筋の値は `PvLine`（`pvline.h`。各手数の局面 `positions()`・手の表記 `moveText(ply)`・読み筋全体の表記 `displayPv()`・直前の手のハイライト `highlight(ply)`）で、表示する手数は `BoardViewerWidget` だけが持つ |
| KifuPasteDialog | QDialog | なし | クリップボードからの棋譜テキスト取り込み（形式自動判定） |
| JosekiWindow | QWidget | なし | 定跡ドックの中身（widgets）。表示中の局面の定跡手の表と、ファイル・定跡手・マージ・展開の操作。上の操作列は `JosekiToolBar`、局面の行は `JosekiPositionBar`、下端の状態表示は `JosekiStatusBar` に分け、`JosekiWindow` は表と、いつ合わせるか（`syncUiState()`）を受け持つ。操作は意図のシグナルで知らせ、ダイアログは ui の `JosekiBookController`・`JosekiWindowController` が出す。定跡の表示・盤の手の登録・盤の矢印の切り替えは `JosekiWindowController` が渡す `QAction`（`Actions`。必須）を正本にし、チェックは `ActionBinding::bindCheckable()` で結ぶ |
| JosekiTreeWindow | QWidget | なし | 定跡ツリーのドックの中身（widgets）。操作列 `JosekiTreeToolBar`（絞り込みの条件と保存）・局面送りの列 `JosekiTreeNavigationBar`・起点までの手順 `JosekiTreeBreadcrumbBar`・図 `JosekiTreeView`・ミニ盤面の枠 `JosekiTreePreviewPane` を並べ、ui の `JosekiTreeWindowController`・`JosekiTreeBuildCoordinator` と受け渡しをする |
| JosekiTreeView | ShogiTreeGraphicsView | なし | 定跡ツリーの図（widgets）。手の選択・表示の設定・キーとマウスの操作を受け持つ。行の並びと折りたたみは値型 `JosekiTreeRows`（段の割り当ては分岐ツリーと同じ `BranchTreeLayout`）、図形の寸法と描画・合流の強調は `JosekiTreeDiagram`、検索は `JosekiTreeSearch` |
| JosekiMoveDialog | QDialog | なし | 定跡手の追加・編集（やねうら王形式）。指し手は盤で指すか（`JosekiMoveBoard`。盤で指した手は一覧に入れ、盤の局面は一覧の手から `updateBoard()` が決める）、局面の合法手を画面の表記（`KifuPresentation::move`。定跡ウィンドウの表と同じく表記の設定に従う）で並べた一覧から選び（`JosekiMoveInputWidget`。一覧は `moveInputCombo`）、予想応手は着手後の局面の手を同じく盤で指すか、合法手と先頭の「なし」から選ぶ（`nextMoveInputCombo`）。「指し直す」は `moveInputRetry`・`nextMoveInputRetry`。値は `setEntry(const JosekiMove&)`・`entry()` で受け渡し、編集モードでは渡した指し手を変えない |
| JosekiMergeDialog | QDialog | なし | 表示中の手順・棋譜ファイルの本譜（`RecordLine`）の手を、開いている定跡に1手ずつか全部登録する（`JosekiBookSession::importMoves`。保存はしない）。「登録済」は定跡に手があるか（`hasMove`）で決め、定跡が変わると表を作り直す |
| MenuWindow | QWidget | なし | メニュー項目のボタン一覧表示（お気に入り・カテゴリ別タブ） |

---

### 11.4 .ui ファイルと C++ クラスの統合

#### 11.4.1 AUTOUIC の動作

本プロジェクトでは CMake の `set(CMAKE_AUTOUIC ON)` により、`.ui` ファイルの処理が自動化されている。

```
ビルド時の流れ:
  *.ui  →  uic  →  ui_*.h（ビルドディレクトリに生成）→  #include で取り込み
```

具体的には、`startgamedialog.ui` から `ui_startgamedialog.h` が生成され、`Ui::StartGameDialog` クラスが定義される。AUTOUIC が正しく動作するためには、`.ui` ファイルが対応する `.cpp` ファイルと同じディレクトリに存在する必要がある。

#### 11.4.2 ui->setupUi() の呼び出しパターン

`.ui` ファイルを使用するダイアログは、以下のパターンでUIを初期化する。

```cpp
// ヘッダー（前方宣言）
namespace Ui {
class StartGameDialog;
}

class StartGameDialog : public QDialog {
    Q_OBJECT
public:
    explicit StartGameDialog(QWidget *parent = nullptr);
    ~StartGameDialog() override;
private:
    std::unique_ptr<Ui::StartGameDialog> ui;   // .ui から生成されたクラス
};

// ソース（コンストラクタ）
StartGameDialog::StartGameDialog(QWidget *parent)
    : QDialog(parent), ui(std::make_unique<Ui::StartGameDialog>())
{
    ui->setupUi(this);         // UIウィジェットの生成と配置
    // ここで ui->pushButton, ui->comboBox 等にアクセス可能
    loadGameSettings();         // 設定の復元
    connectSignalsAndSlots();   // シグナル/スロット接続
}

// ui は unique_ptr が解放する（大きさは DialogFontScale が閉じたときに保存する）
StartGameDialog::~StartGameDialog() = default;
```

ポイント:
- `Ui::ClassName` はヘッダーで前方宣言し、PIMPL パターン風に `.cpp` でのみ `#include "ui_*.h"` する
- `ui->setupUi(this)` でウィジェットツリー全体が構築される
- `ui` は `std::unique_ptr` で持つ（裸の `new`/`delete` は使わない。デストラクタはヘッダーで宣言し、`ui_*.h` を取り込む `.cpp` で定義する）

#### 11.4.3 .ui なしのプログラマティック構築

`.ui` ファイルを使用しないダイアログ（CsaWaitingDialog、PvBoardDialog、KifuPasteDialog 等）は、コンストラクタ内またはプライベートメソッド（`buildUi()`・`setupUi()` など）で直接ウィジェットを生成する。

```cpp
// 自前で組み立てるパターン（PvBoardDialog・RecordPane の buildUi() も同じ形。例は簡略化）
void CsaWaitingDialog::setupUi()
{
    auto* layout = new QVBoxLayout(this);
    m_statusLabel = new QLabel(this);
    m_cancelButton = new QPushButton(tr("キャンセル"), this);
    layout->addWidget(m_statusLabel);
    layout->addWidget(m_cancelButton);
}
```

`.ui` ファイルを使うか `buildUi()` を使うかの判断基準:

| 基準 | .ui ファイル | buildUi() |
|------|------------|-----------|
| レイアウトの複雑さ | 多数のウィジェットを配置する場合 | 動的にウィジェット数が変わる場合 |
| デザイン調整 | Qt Designer で視覚的に調整したい場合 | コードで制御する方が効率的な場合 |
| 既存慣例 | StartGameDialog, CsaGameDialog 等 | RecordPane, PvBoardDialog 等 |

---

### 11.5 カスタムウィジェットの設計指針

#### 11.5.1 CollapsibleGroupBox

```
src/widgets/collapsiblegroupbox.h / .cpp
```

折りたたみ可能なグループボックス。見出しのボタンのクリックでコンテンツエリアの展開/折りたたみを切り替える。エンジン設定ダイアログのオプションのカテゴリ（`EngineSettingsOptionHandler`）で使う。

```
┌─ ▼ タイトル ──────────┐     ┌─ ▶ タイトル ───┐
│  コンテンツエリア        │  →  └─────────────────┘
│  (QVBoxLayout)          │       （折りたたみ時）
└─────────────────────────┘
```

- `contentLayout()` でコンテンツエリアの QVBoxLayout を取得し、任意のウィジェットを追加
- `setExpanded(bool)` で状態制御（`maximumHeight` を 200ms のアニメーションで変える）

#### 11.5.2 ElideLabel

```
src/widgets/elidelabel.h / .cpp
```

テキストがラベル幅に収まらない場合にエリプシス（...）で省略して描くカスタム QLabel。全文はツールチップとプロパティ `fullText` に入る。盤の対局者名（`PlayerCard`。`ShogiView::chrome()->card(Turn)->nameLabel()` で取り出せる）、USI通信ログのエンジン名、棋譜解析結果のエンジン名で使用される。

機能:
- `setFullText()` でフルテキストを設定、幅超過時に自動省略
- `setElideMode(Qt::TextElideMode)` で省略位置を変更（デフォルト: 中央。対局者名と USI通信ログのエンジン名は右端にしている）
- `wordWrap` が有効なら2行に分け、収まらない最後の行だけを省略する

#### 11.5.3 GlobalToolTip と AppToolTipFilter

```
src/widgets/globaltooltip.h / .cpp
src/widgets/apptooltipfilter.h / .cpp
```

Qt 標準のツールチップは OS やテーマに依存して見た目が不統一になりやすい。本プロジェクトでは以下の構成で統一的なツールチップを実現している。

- **GlobalToolTip**: QFrame ベースの軽量ポップアップ。`showText(QPoint, QString)` でグローバル座標にプレーンテキストを表示。XSS 対策としてラベルを `Qt::PlainText` にし、文字を HTML として読ませずにそのまま出す（エスケープはしない。`plainToolTip()` で包んだ文字は渡さない）
- **plainToolTip()**（`src/style/plaintooltip.h`）: Qt 標準のツールチップ（`setToolTip()`・`Qt::ToolTipRole`）は、タグらしいものがあると HTML として描く（`<img>` でローカルのファイルを読ませることもできる。セキュリティ監査 S12）。棋譜のコメント・対局情報・定跡ファイルのコメント・エンジン名・対局者名など外から来た文字列は、`plainToolTip(text)` で包んでから出す。文字はエスケープし、`<qt style='white-space:pre-wrap'>` で空白と改行もそのまま出す（空なら空で、ツールチップを出さない）。区切り線で分ける段は `plainToolTip(QStringList)`（分岐ツリーの手の説明とコメント）。自動化 API の部品の一覧は、ツールチップを利用者に見える文字 `shownToolTipText()` で返す。使うのは棋譜欄・対局情報・定跡ウィンドウ・思考の表のモデルと、分岐ツリー・メニューウィンドウのボタン・エンジンを選ぶコンボ・エンジン情報欄・`ElideLabel`
- **AppToolTipFilter**: QObject のイベントフィルタ。`QEvent::ToolTip` を横取りして GlobalToolTip に差し替える。対象の部品に `installEventFilter` で付ける。アプリでは `MainWindowAppearanceController::installAppToolTips()` がツールバーのボタンに装着している

#### 11.5.4 LongLongSpinBox

```
src/widgets/longlongspinbox.h / .cpp
```

Qt の QSpinBox は `int` 範囲（約±21億）しか扱えないため、USI エンジンの option で `qlonglong` 範囲が必要な場合のためのカスタムスピンボックス（エンジン設定ダイアログの spin 型のオプションに使う）。QAbstractSpinBox を継承し、`stepBy()` / `validate()` を自前実装している。

#### 11.5.5 FlowLayout

```
src/widgets/flowlayout.h / .cpp
```

Qt の公式サンプルコードを参考にした自動折り返しレイアウト。MenuWindow 内でメニューボタンを水平に並べ、ウィンドウ幅が不足すると自動で次の行に折り返す（対局情報と検討のツールバーにも使う）。`heightForWidth()` をオーバーライドして、QLayout のサイズヒント計算に対応している。

#### 11.5.6 カスタムウィジェット設計の共通パターン

本プロジェクトのカスタムウィジェットには以下の共通パターンが見られる。

**1. コンストラクタで部品を作りきる**

ウィジェットは、部品をコンストラクタで作りきる。作る処理が長いときは、コンストラクタから private の `buildUi()` などを呼んで分ける（RecordPane、PvBoardDialog、SfenCollectionDialog、TsumeCollectionDialog、TsumePlayDialog 等）。ドックのパネルも同じで、作った後に外から中身を作らせる公開の関数は持たない（11.2節）。

**2. フォントサイズの永続化**

ほぼすべてのウィジェットとダイアログにフォントサイズ増減（A+/A-）機能がある。サイズは設定の宣言の表の `Setting<int>`（例: `GameSettings::kifuPaneFontSize`）で保存・復元する。仕組みは次の2つだけ。

- **ダイアログ**: `DialogFontScale::install(this, 宣言, options)` を呼ぶ。初期値の読み込み、変更のたびの保存、全部品への反映をまとめて任せる。ダイアログに `FontSizeHelper` のメンバや A-/A+ 用の connect・`applyFontSize()` は書かない（§12.5）
- **ドックのパネル**: `FontSizeHelper` を持ち、置いた A-/A+ のボタンを `FontSizeControl` で結ぶ。`fontSizeChanged` を表示の作り直しにつなぐ。ThinkingPanel・ConsiderationPanel・UsiLogPanel・CsaLogPanel・GameInfoPane・RecordPane（`GameSettings::kifuPaneFontSize`。範囲と保存は RecordPane の `FontSizeHelper` が持つ）・CommentEditorPanel・AnalysisResultsPanel・JosekiWindow・MenuWindow（`AppSettings::menuWindowFontSize`）が使う

A-/A+ のボタンの文字・見た目・大きさ・説明と、範囲の端で押せなくする処理は、どちらも `FontSizeControl` が決める。ドックのパネルの A-/A+ とほかの小さなボタン（アイコン・短い文字）は `PanelButton::setup()` の大きさ（32×24 を基本に、文字と書体に合わせて広げる。書体が変われば測り直す）で、パネルはボタンの大きさを決めない。

**3. イベントフィルタの活用**

`eventFilter()` をオーバーライドし、子ウィジェットのイベントを横取りするパターンが多い。AppToolTipFilter ではツールチップの差し替えに使用される。自分のイベントは、横取りせずイベント関数を上書きして受ける（分岐ツリーの図 `BranchTreeView` は `QGraphicsView` の `keyPressEvent()`・`mouseReleaseEvent()`・`contextMenuEvent()`・`wheelEvent()`・`resizeEvent()` などを上書きする）。ShogiView の Ctrl+ホイールでの拡大縮小は `wheelEvent()` の上書きで行う。

**4. デリゲートによる描画カスタマイズ**

QTableView / QTreeView の表示をカスタマイズする場合は QStyledItemDelegate を継承する。文字を描く列のデリゲートは、文字の配置を覚えて描く `ItemTextDelegate`（QStyledItemDelegate の派生）を継承する。`NumericRightAlignCommaDelegate` は数値の3桁区切り右寄せ、`TableButtonDelegate` は読み筋の「盤面」のボタンのセルを担当する（11.2 のデリゲートの表）。

<!-- chapter-11-end -->

---

<!-- chapter-12-start -->
## 第12章 network層とservices層

network層はCSA（Computer Shogi Association）プロトコルによるネットワーク通信対局を実装し、services層は設定の永続化など、アプリケーション全体で利用される横断的なサービスを提供する。本章では関連する話題として、手番・時計表示の同期（app 層）、対局者名の表示（ui 層）、持ち時間の適用（game 層）もあわせて扱う。

### 12.1 全体構成

```
┌─────────────────────────────────────────────────────────────────┐
│                      network 層                                  │
│                                                                 │
│  ┌─────────────────────┐   ┌─────────────────────────────┐      │
│  │  CsaClient          │   │  CsaGameCoordinator         │      │
│  │  LineSocketTransport│   │  ゲームシステムとの橋渡し     │      │
│  │  ＋CsaProtocolSession│   │  CSA↔USI形式変換（CsaMove-  │      │
│  │  （状態機械・手番） │   │  Converter）・LiveMatchDriver│      │
│  │                     │   │  ・NetworkEnginePlayer      │      │
│  └──────────┬──────────┘   └──────────┬──────────────────┘      │
│             │ signals                  │ signals                │
│             └──────────┬───────────────┘                        │
│                        ↓                                        │
│              CsaGameUiController (ui/controllers)               │
│              棋譜・盤・ステータスバーなどへの反映                │
└─────────────────────────────────────────────────────────────────┘

┌─────────────────────────────────────────────────────────────────┐
│                      services 層                                 │
│                                                                 │
│  ┌─────────────────────┐                                        │
│  │  Setting<T>         │                                        │
│  │  INI設定の永続化     │                                        │
│  │  (ドメイン別の宣言) │                                        │
│  └─────────────────────┘                                        │
└─────────────────────────────────────────────────────────────────┘
```

手番・時計表示の同期（12.6）は `src/views/boardchromewidget`・`src/ui/presenters/timedisplaypresenter`、対局者名の表示（12.7）は `src/ui/presenters/playerinfopresenter`・`enginedisplaypresenter`、持ち時間の適用（12.8）は `src/game/livematchdriver`（`LiveMatchDriver::beginMatch()`。`MatchCoordinator::start()` が呼ぶ）にある。

### 12.2 CsaClient — CSAプロトコルクライアント

**ソース**: `src/network/csa/csaclient.h/.cpp`

CSAサーバー（[shogi-server](https://github.com/TadaoYamaoka/shogi-server)）との通信を担当するクラス。CSAプロトコル1.2.1を実装する。行の読み書き（TCP/TLS の接続と改行での区切り）は `LineSocketTransport`（`src/network/csa/linesockettransport.h`）、プロトコルの状態遷移は、ソケット・タイマー・シグナルを持たない値の状態機械 `CsaProtocolSession`（`src/network/csa/csaprotocolsession.h`）に任せ、`CsaClient` はその2つを結んで、タイマー（ログアウトの待ち・キープアライブ）と翻訳したエラーの文とシグナルだけを受け持つ薄いファサードである。

#### 責務

- 接続の確立・切断（`LineSocketTransport`。TCP か TLS）
- CSAプロトコルメッセージの解析と状態遷移（`CsaProtocolSession`）
- ログイン/ログアウト処理
- Game_Summary の受け取り（行は `CsaGameSummaryReader` が読み、値 `CsaGameSummary` で知らせる）
- 指し手の送受信と消費時間の抽出
- 対局結果の判定（結果行は2行連続で受信: 事象行 + 結果行）

#### ConnectionState — 接続状態

接続状態は `Csa::ConnectionState`（`src/network/csa/csatypes.h`。`CsaClient::ConnectionState` はその別名）の8つで、CSAプロトコルの各フェーズに対応する。状態機械の中では、段階ごとに要るものだけを持つ `std::variant` の段階（`DisconnectedPhase`・`ConnectingPhase`・`ConnectedPhase`・`WaitingPhase`・`LoggingOutPhase`・`GameReadyPhase`・`InGamePhase`）で持ち、外へはこの8つで見せる（`LoggedIn`・`WaitingForGame`・`GameOver` は `WaitingPhase` の中の区別）。

| 状態 | 説明 |
|------|------|
| `Disconnected` | 未接続。初期状態、または切断後の状態 |
| `Connecting` | `connectToHost()` 呼び出し後、TCP接続の確立を待機中 |
| `Connected` | TCP接続完了。ログインコマンドの送信が可能 |
| `LoggedIn` | ログイン成功。Game_Summaryの受信を待機 |
| `WaitingForGame` | 対局マッチング待ち（LoggedInの後、明示的に遷移） |
| `GameReady` | Game_Summary受信完了。AGREEまたはREJECTの送信が可能 |
| `InGame` | START:受信後の対局中。指し手の送受信が可能 |
| `GameOver` | 対局終了。結果行（#WIN/#LOSE/#DRAW等）の受信完了 |

#### 状態遷移図

```mermaid
stateDiagram-v2
    [*] --> Disconnected
    Disconnected --> Connecting : connectToServer()
    Connecting --> Connected : onTransportConnected()
    Connecting --> Disconnected : timeout / error
    Connected --> LoggedIn : LOGIN: OK
    Connected --> Disconnected : LOGIN: incorrect
    LoggedIn --> WaitingForGame : Game_Summary待ち
    WaitingForGame --> GameReady : END Game_Summary
    GameReady --> InGame : START:受信
    GameReady --> WaitingForGame : REJECT:受信
    InGame --> GameOver : #WIN / #LOSE / #DRAW
    GameOver --> Disconnected : 切断
    LoggedIn --> Disconnected : LOGOUT:
    WaitingForGame --> Disconnected : LOGOUT:
```

#### 受信処理のアーキテクチャ

TCPストリームはパケット境界と行境界が一致しないため、`LineSocketTransport` がデータを蓄積し、改行文字（`\n`）で分割して1行ずつ `lineReceived` で知らせる（上限を超えた行は `oversizedInput`）。`CsaClient` はその行を状態機械に渡し、返った効果の列（`CsaProtocolSession::Effects`。行の送信 `SendLine`・接続の切断・タイマーの掛け外し・知らせ）を `applyEffects()` で順に実行してシグナルにする。

```
LineSocketTransport::lineReceived → CsaClient::onTransportLineReceived(line)
                                      → CsaProtocolSession::onLineReceived(line)
                                          ├── processLoginLine()      [ConnectedPhase]
                                          ├── processWaitingLine()    [WaitingPhase。LoggedIn・WaitingForGame・GameOver]
                                          │     └── processSummaryLine()  [Game_Summary の間。CsaGameSummaryReader::read()]
                                          ├── processGameReadyLine()  [GameReadyPhase。START: / REJECT:]
                                          └── processInGameLine()     [InGamePhase]
                                                ├── processResultLine()   [#で始まる行]
                                                └── processMoveLine()     [+/-で始まる行]
                                      → CsaClient::applyEffects(effects) → シグナル
```

#### Game_Summary解析

Game_Summaryはセクション構造を持つ複合メッセージで、読み取り器 `CsaGameSummaryReader`（`src/network/csa/csagamesummaryreader.h`）が、いまどの階層を読んでいるかを1つの列挙型で持って読む。ソケットも接続の状態も持たないので、行を渡すだけで単体で試せる。

```
BEGIN Game_Summary
  Protocol_Version:1.2.1
  ...
  BEGIN Time
    Time_Unit:1sec
    Total_Time:600
    Byoyomi:10
    ...
  END Time
  BEGIN Position
    P1-KY-KE-GI-KI-OU-KI-GI-KE-KY
    ...
  END Position
END Game_Summary
```

状態機械は `BEGIN Game_Summary` を受けたら読み取り器を作り（`WaitingPhase::summaryReader`。`std::optional<CsaGameSummaryReader>`）、その間に受けた行をすべて `read()` に渡す。`read()` は状態 `Status` を返す: `Reading`（続きを待つ）・`Finished`（`END Game_Summary` まで読んだ。`summary()` を `GameReady` にして知らせる）・`TooLarge`（行の数 `kMaxLines` か大きさ `kMaxBytes` を超えた。切断する）。読み取り位置は読み取り器の中の `Section`（`TopLevel`・`Time`・`TimeBlack`・`TimeWhite`・`Position`）で、`BEGIN Time+` / `BEGIN Time-` は先手/後手の個別の持時間なので `TimeBlack` / `TimeWhite` で区別する。

#### CsaGameSummary 構造体

サーバーから受信した対局条件を保持する値（`src/network/csa/csagamesummary.h`。既定値は宣言に書き、`= {}` で作り直す）。

| フィールド | 型 | 説明 |
|-----------|-----|------|
| `protocolVersion` | `QString` | プロトコルバージョン（例: "1.2.1"） |
| `protocolMode` | `QString` | "Server" または "Direct" |
| `format` / `declaration` | `QString` | フォーマット（Shogi 1.0）／宣言ルール（Jishogi 1.1） |
| `gameId` | `QString` | 対局ID |
| `blackName` / `whiteName` | `QString` | 先手/後手の対局者名 |
| `myTurn` | `std::optional<Turn>` | こちら側の手番（`Your_Turn`。届かなければ無し） |
| `toMove` | `Turn` | 最初の手番（`To_Move`。通常は `Turn::Black`） |
| `rematchOnDraw` | `bool` | 引き分け時に再対局するか |
| `maxMoves` | `int` | 最大手数（0=無制限） |
| `timeBlack` / `timeWhite` | `CsaGameSummary::Time` | 先手/後手の持時間（`timeUnit`・`totalTime`・`byoyomi`・`increment`・`delay` などを単位時間で持つ）。共通の `Time` は両方に入れ、`Time+` / `Time-` は該当側だけを上書きする |
| `hasIndividualTime` | `bool` | `Time+` / `Time-` の個別設定があるか |
| `positionLines` | `QStringList` | 初期局面（CSA形式） |
| `moves` / `moveConsumedTimes` | `QStringList` / `QList<int>` | 途中局面からの再開用指し手リストと、各手の消費時間 |

主な関数: `isBlackSide()`（こちらが先手（下手）か）、`movesFirst()`（こちらが最初に指すか）、`timeControl()`（持ち時間の決まりを時計と同じ `TimeControl` のミリ秒で返す。時間無制限なら値はすべて 0）、`isTimeUnlimited()`、`totalTimeMs(black)`・`byoyomiMs(black)`・`incrementMs(black)`（単位時間をミリ秒に換算。1つの値は `kMaxTimeMs`（7日）まで）、`consumedUnits(line)`（指し手・意思表示の行の `,T12` の単位時間の数。再開局面の指し手と対局中の行で共通）。

対局中にいまこちらの手番かどうかは状態機械の `InGamePhase` が持ち、`CsaClient::isMyTurn()` が読む。`START:` を受けたときに `movesFirst()` から決め、指し手行（自分の手の確認を含む）を受けるたびに切り替える。指し手・意思表示の確認待ちは `awaitingMoveConfirmation()`。

#### シグナル一覧

CsaClientが発行するシグナルはすべて `CsaGameCoordinator` のスロットに接続される（1対1対応）。

| シグナル | 接続先スロット |
|---------|---------------|
| `connectionStateChanged()` | `onConnectionStateChanged()` |
| `errorOccurred()` | `onClientError()` |
| `commandRejected()` | `onCommandRejected()` |
| `loginSucceeded()` | `onLoginSucceeded()` |
| `loginFailed()` | `onLoginFailed()` |
| `logoutCompleted()` | `onLogoutCompleted()` |
| `gameSummaryReceived()` | `onGameSummaryReceived()` |
| `gameStarted()` | `onGameStarted()` |
| `gameRejected()` | `onGameRejected()` |
| `moveReceived()` | `onMoveReceived()` |
| `moveConfirmed()` | `onMoveConfirmed()` |
| `gameEnded()` | `onServerGameEnded()` |
| `gameInterrupted()` | `onGameInterrupted()` |
| `rawMessageReceived()` | `onRawMessageReceived()` |
| `rawMessageSent()` | `onRawMessageSent()` |

#### 対局結果の列挙型

対局結果は2つの列挙型で表現される。

**GameResult** — 自分にとっての結果:

| 値 | 説明 |
|----|------|
| `Win` | 勝利 |
| `Lose` | 敗北 |
| `Draw` | 引き分け |
| `Censored` | 打ち切り |
| `Chudan` | 中断 |
| `Unknown` | 不明 |

**GameEndCause** — 終局の原因:

| 値 | CSAプロトコル | 説明 |
|----|-------------|------|
| `Resign` | `#RESIGN` | 投了 |
| `TimeUp` | `#TIME_UP` | 時間切れ |
| `IllegalMove` | `#ILLEGAL_MOVE` | 反則 |
| `Sennichite` | `#SENNICHITE` | 千日手 |
| `OuteSennichite` | `#OUTE_SENNICHITE` | 連続王手の千日手 |
| `Jishogi` | `#JISHOGI` | 入玉宣言 |
| `MaxMoves` | `#MAX_MOVES` | 手数制限 |
| `Chudan` | `#CHUDAN` | 中断 |
| `IllegalAction` | `#ILLEGAL_ACTION` | 不正行為 |
| `Unknown` | — | 不明 |

結果と原因の表示名（「勝ち」「投了」など）は network に置かず、結果を画面に出す ui の `CsaGameUiController::resultText()`・`causeText()` が持つ（ステータスバーと結果のダイアログ）。

#### ログインの規則（CsaLogin）

**ソース**: `src/network/csa/csalogin.h/.cpp`

ID・パスワードの規則（CSA サーバープロトコル 3.1。ID は英数字・`_`・`-` で32文字以内、パスワードは空白を含まない32文字以内の7ビット ASCII）と、shogi-server のゲーム名の形（`名前-持時間-秒読み`、末尾の `F` はフィッシャー）を持つ。`CsaLogin::check(Credentials)` が最初に見つけた問題を `Issue`（`MissingHost`・`MissingId`・`MissingPassword`・`Whitespace`・`InvalidId`・`InvalidPassword`・`InvalidGameName`）で返し、接続ダイアログ（`CsaGameDialog`）はそれを文に直すだけである。LOGIN に送るパスワード欄（`ゲーム名[-b|-w],パスワード`）は `CsaLogin::passwordField()` が作る。

### 12.3 CsaGameCoordinator — CSA通信対局コーディネータ

**ソース**: `src/network/csa/csagamecoordinator.h/.cpp`（盤・時計・棋譜・動作状態の共通の手順は値メンバの `LiveMatchDriver`（`src/game/livematchdriver.h`）、自分の手を指すエンジンは P2P対局と共通の `NetworkEnginePlayer`（`src/network/networkengineplayer.h`）、持ち時間と消費時間は値 `CsaGameProgress`）

CsaClientとゲームシステム（GameBoard, ShogiClock等）の橋渡し役。CSA通信対局の全体フローを制御する。

#### 責務

- CsaClient のシグナルを受け取り、ゲームシステムに反映
- CSA形式 ↔ USI形式の指し手変換（`CsaMoveConverter::toUsi()` / `toCsa()`）
- 盤面への指し手適用（`applyConfirmedMove()` が `toUsi()` で得た指し手を、サーバーの消費時間と残り時間を添えて `LiveMatchDriver::commitMirrorMove()` に渡す。駆動器が盤に指し、表示用の時計を合わせ、棋譜の行を書き、ローカル対局と同じ経路の `piecePlaced` を出す。人間が盤で指した自分の手は、送ったとき（`LiveMatchDriver::notifyMoveSent()`）に出している）
- 対局の手順を `LiveMatchDriver` の手順（`record()`。`RecordLine`）1つに積み、確定した棋譜行を棋譜の受け手（`MatchRecordSink`。ローカル対局と同じ `MatchRecordSession`）へ書く。対局の開始では `LiveMatchDriver::beginMatch()` が `beginRecord(recordStart())`（サーバーの開始局面・対局者名・持ち時間と、接続ダイアログの自動保存）で新しい棋譜を作らせてから再開局面の既存手順（`StartParams::initialRecord`）を書き、終局では `LiveMatchDriver::appendEndingRecord()` が終局の行を書いた後で `completeFinish()` が `finishRecord()` を呼ぶ（自動保存は中断でないときだけ）
- 動作状態。接続してから通信対局を続ける間（`sessionContinues()`: ログアウト・失敗・予定の対局数を終えるまで。終局の後にサーバーが切っても再接続を待つ間は続ける）は `DuringCsaConnection` のリースを持ち（`updateActivity()`。`publishGameState()` のたびに合わせる）、対局の間は `LiveMatchDriver::beginMatch()` が棋譜を作った後で `DuringCsaGame` に取り直す（`MatchCoordinator::start()` と同じ手順）。終局（棋譜の確定の後）で接続中に戻すか手放し、`stopGame()` で手放す。局と局の間の「中断」（`CsaGameChannel::breakOff()`）は `stopGame()` でログアウトする
- GUI側の時計制御（サーバーの権威的な消費時間でGUI時計を補正。表示用の `ShogiClock` はサーバーの残り時間の写しで（`LiveMatchDriver::ClockMode::Mirror`）、計算には使わない）
- USIエンジンの起動・思考管理（エンジン vs サーバー対局時。`NetworkEnginePlayer` がローカル対局と同じ `MatchEngineSeat` を持つ。エンジンはローカルの対局・検討と同じ `EngineSlots` の枠 E1 に置く）
- 自分のエンジンの時間の出どころ（`NetworkEnginePlayer` が持つ `CallbackTimeSource`。司令塔は起動のときに `NetworkEnginePlayer::start()` の `LaunchConfig::timingSnapshot` に関数を渡し、その関数が `CsaGameProgress::engineTiming(pondering, 手番側の経過時間, margin)` でサーバーの残り時間・決まり・遅延・余裕から go の時間を作る（自分の手をサーバーが確認するまで残り時間は手番の初めのままなので、手番側の経過時間を引く。先読みでは今の手の消費になる）。手番側の経過時間は司令塔の `elapsedThisTurn()` が、手番（`CsaGameProgress::sideToMove()`）が変わるたびに始める自分の `QElapsedTimer` から返す。投了の消費時間もこの値で、表示用の時計を読まない）
- 対局結果の日本語変換と表示

1局の進行に入らない次の仕事は、小さな部品と値に出してある（司令塔はそれを呼んでログの文と終局の手順を書く）。

| 部品・値 | 受け持つこと |
|------|------|
| `CsaGameSummary::unsupportedReason()`・`conditionLines()` | 対局条件を受け入れるかの判断（将棋以外の Format・エンジンで指すのに時間無制限なら REJECT）と、ログに出す持時間・最大手数・宣言ルール・プロトコルの注意の文 |
| `CsaVerdictWait`（`src/network/csa/csaverdictwait.h`） | 解釈できない指し手行の後の、サーバーの裁定（#ILLEGAL_MOVE と勝敗）の待ち（仕様 3.4）。待ち始めた理由を持ち、届かなければ `timedOut` で知らせる |
| `CsaGameSeries`（`src/network/csa/csagameseries.h`） | 1つの接続（再接続を含む）で続ける対局の数（`moreGamesWanted()`）と、終局後にサーバーが切ったときの再接続の待ち（`scheduleReconnect()`・`reconnectDue`） |

LOGIN のパスワードを通信ログで伏せるのは `CsaProtocolSession::redactSensitiveCommand()` だけ（送る行 `SendLine` に、送る文とログに出す文を分けて持つ）で、司令塔は届いた文をそのまま通信ログへ出す。「すぐ指させる」は `NetworkEnginePlayer::moveNow()`（ローカル対局と同じ `Usi::requestImmediateMove()` に届く）。

自分の手番は持たない。いまの手番は `CsaClient::isMyTurn()` と確認待ち（`awaitingMoveConfirmation()`）から `turnState()`（`MyTurn`・`AwaitingConfirmation`・`OpponentTurn`）として求め、`isMyTurn()` はその `MyTurn` を返す。

#### 対局形態

CsaGameCoordinatorは2種類の対局形態をサポートする。

| PlayerType | 説明 |
|-----------|------|
| `Human` | 人間がGUI経由で指す。`BoardMoveController` が盤のクリックを `UsiMove` にして（`BoardInteractionController::moveFromClick()`）対局中の窓口（`CsaGameChannel::playMove()`）に渡し、`sendHumanMove(const UsiMove&)` が合法手か（`isLegal()`）を確かめてから `CsaMoveConverter::toCsa()` でCSA形式にしてサーバーへ送る（盤は確認を受けてから指す） |
| `Engine` | USIエンジンが自動応答。`startEngineThinking()` で `NetworkEnginePlayer::requestMove()` にエンジンの思考を頼み→結果（`onEngineMoveReady()`）を `toCsa()` でCSA変換→送信 |

#### GameState — 対局状態

`GameState` は持たずに `gameState()` で求める。接続の段階はクライアントの `ConnectionState` から、対局中・終局後・失敗は司令塔だけが知る段階 `Phase`（`Off`・`Active`・`Playing`・`Ended`・`Failed`）から決め、変わったときだけ `gameStateChanged` を出す（`publishGameState()`）。対局者の種類（`isHumanPlayer()`）と通信の余裕は開始の設定 `options()` から読み、写しを持たない。

| 状態 | 説明 | 求め方 |
|------|------|------|
| `Idle` | 待機中（初期状態・止めた・ログアウトした） | `Phase::Off` |
| `Connecting` | サーバー接続中 | `Connecting` |
| `LoggingIn` | ログイン中 | `Connected` |
| `WaitingForMatch` | マッチング待ち（対局条件を拒否した後も） | `LoggedIn`・`WaitingForGame` |
| `WaitingForAgree` | 対局条件確認中（自動AGREE。エンジンの初期化を待つ間も） | `GameReady` |
| `InGame` | 対局中 | `Phase::Playing`（START を受けてから終局を記録するまで） |
| `GameOver` | 対局終了（同じ接続で次の対局条件を待つ。サーバーが切っても残る） | `Phase::Ended` で `GameOver` か切断 |
| `Error` | 続けられない（ログイン失敗・不正な局面・エンジンの失敗・対局中でない切断・接続を始められない） | `Phase::Failed`、または `Phase::Active` で切断 |

#### CSA通信対局の全体フロー

```mermaid
sequenceDiagram
    participant Sink as MatchRecordSession（MatchRecordSink）
    participant UI as CsaGameUiController
    participant Coord as CsaGameCoordinator
    participant Client as CsaClient
    participant Server as CSAサーバー

    UI->>Coord: startGame(options)
    Coord->>Client: connectToServer(host, port)
    Client->>Server: TCP接続
    Server-->>Client: 接続完了
    Client-->>Coord: connectionStateChanged(Connected)
    Coord->>Client: login(user, pass)
    Client->>Server: LOGIN user pass
    Server-->>Client: LOGIN:user OK
    Client-->>Coord: loginSucceeded()

    Note over Server,Client: マッチング待ち
    Server-->>Client: BEGIN Game_Summary ... END
    Client-->>Coord: gameSummaryReceived()
    Coord->>Client: agree(gameId)
    Client->>Server: AGREE
    Server-->>Client: START:gameId
    Client-->>Coord: gameStarted(gameId)
    Coord->>Coord: CsaGameProgress::startClockFromSummary()
    Coord->>Coord: LiveMatchDriver::beginMatch(StartParams)（盤・時計（Mirror）・棋譜・DuringCsaGame）
    Coord->>Sink: beginRecord(recordStart()) / 再開局面の手を appendRecord（beginMatch の中）
    Coord-->>UI: gameStarted(black, white)

    Note over Server,Client: 対局中（指し手のやり取り）
    Server-->>Client: -3334FU,T5
    Client-->>Coord: moveReceived(move, 5000ms)
    Coord->>Coord: applyConfirmedMove()（toUsi → CsaGameProgress::recordMoveTime → LiveMatchDriver::commitMirrorMove）
    Coord->>Sink: appendRecord(entry)（commitMirrorMove の中）

    UI->>Coord: sendHumanMove(UsiMove)（CsaGameChannel::playMove から）
    Coord->>Client: sendMove(+7776FU)
    Client->>Server: +7776FU
    Server-->>Client: +7776FU,T3
    Client-->>Coord: moveConfirmed(move, 3000ms)

    Note over Server,Client: 対局終了
    Server-->>Client: #RESIGN / #WIN
    Client-->>Coord: gameEnded(Win, Resign)
    Coord->>Sink: appendRecord(終局行) / finishRecord(autoSave)（LiveMatchDriver::appendEndingRecord・completeFinish の中）
    Coord->>Coord: 動作状態を接続中に戻すか手放す
    Coord-->>UI: gameEnded(Win, Resign)
```

#### 時計管理の仕組み

CSA通信対局では、サーバーが権威的な消費時間（`T` に続く数値）を通知する。CsaGameCoordinatorはこの情報をもとにGUI側の時計を補正する。

1. **残り時間の追跡**: 値型 `CsaGameProgress`（`blackRemainingMs` / `whiteRemainingMs`・累計）でサーバーからの消費時間と加算を追跡（`recordMoveTime()`）
2. **時計の補正**: 対局開始時に対局条件（`CsaGameSummary::timeControl()`）とサーバーの残り時間を `LiveMatchDriver::StartParams`（`timeControl`・`initialRemainingMs`）で渡し（`beginMatch()` が `ShogiClock` に入れる）、着手ごとに `MirrorMoveParams::clock`（`remainingMs`・`nextTurn`）でサーバーの消費時間を反映した残り時間を渡す（`commitMirrorMove()` が `syncMirrorClock()` で表示用の時計に合わせる）
3. **手番の切替**: 同じ `MirrorMoveParams::clock` の `nextTurn`・`startClock` で次の手番の時計に切り替え、GUI上のカウントダウンを始める

終局はサーバーの裁定に従い、表示用の時計の時間切れでは対局を終えない（`StartParams::loseOnTimeout = false`）。

#### 指し手形式の変換

指し手形式の変換は `CsaMoveConverter`（`src/network/csa/csamoveconverter.h/.cpp`）の名前空間関数が受け持つ。盤は局面の値（`Position`。対局の盤なら `board->position()`）で受け取り、読むだけで動かさない。

| 関数 | 変換元 → 変換先 | 例 |
|------|----------------|-----|
| `toUsi(csaMove, board)` | CSA → USI（`std::optional<UsiMove>`） | `"+7776FU"` → `7g7f`。成りは盤の駒とCSAの駒種を比べて決める。書式・手番・駒が盤と合わなければ `nullopt` |
| `toCsa(move, mover, board)` | USI → CSA（`QString`） | `7g7f`（先手）→ `"+7776FU"`。動かす駒がなければ空 |

どちらも指す前の盤の駒を読む（CSAの駒種は指した後の駒のため）。盤への適用は `CsaGameCoordinator::applyConfirmedMove()` から `LiveMatchDriver::commitMirrorMove()` が `GameBoard` で行い（合法手を確かめるかは `MirrorMoveParams::validateLegality`）、棋譜の表示用の文字は `MoveRecord::play()` が `KifMoveText::format()` で作る（「同」は直前の手の移動先 `LiveMatchDriver::lastMoveDestination()` で決める）。

駒打ちの場合、CSA形式では移動元が `00`（例: `+0077FU`）となり、GUI座標では `from.x() >= BoardConstants::kBlackStandFile`（10=先手駒台, 11=後手駒台）で表現される。

#### Deps構造体

```cpp
struct Deps {
    GameBoard* gameBoard = nullptr;
    ShogiClock* clock = nullptr;
    EngineSlots* engines = nullptr;  ///< エンジンで指すとき、エンジンを置く枠
    AppActivityState* activity = nullptr;  ///< 対局中を「通信対局中」にする（無ければ動作状態を変えない）
};
```

棋譜の受け手は `setRecordSink(MatchRecordSink*)` で受け取る（司令塔は受け手より先に作るので、`MatchModule` のコンストラクタが渡す。`MatchCoordinator` と同じ）。盤のビュー・棋譜欄・ハイライトの部品は持たない。盤への着手は `GameBoard`、棋譜行は棋譜の受け手へ書き（盤のハイライトは棋譜の表示中の手から `BoardSyncController` が出す）、通信ログは `csaCommLogAppended`、自分のエンジンの評価値は `engineMovePlayed(side, ply, score)`（`MatchCoordinator` と同じ形。合成ルートが `EvaluationGraphPresenter::plotEngineScore` につなぐ）で知らせる。エンジンで指すときは、`NetworkEnginePlayer`（`m_engine`）がローカル対局と同じ `MatchEngineSeat` で枠 E1 にエンジンを借りて起動する（`Params::timeSource` に自分の `CallbackTimeSource` を渡す）。終局は `NetworkEnginePlayer::finishMatch()` → `MatchEngineSeat::finishMatch()`（勝ち・負け・引き分け。探索・先読みを止めて gameover と quit）で、ローカル対局と同じ手順で知らせ、接続を終えるときに `NetworkEnginePlayer::release()` で枠を空ける。通信対局の最中にほかの処理が枠を取ったときは、エンジンの異常と同じく `errorOccurred` → `onEngineError()` で知らせる。同じ接続の次の対局条件（`onGameSummaryReceived()`）は、エンジンが思考を頼める状態（`isReady()`）でなければ起動し直し、起動して初期化している間（`isInitializing()`）は readyok を待ってから同意する（`onEngineInitialized()`）。それ以外はすぐ同意する。思考の依頼は `NetworkEnginePlayer::requestMove(const UsiPosition&)`（→ `Usi::requestMatchMove()`）で、時間は渡さない（エンジンが `NetworkEnginePlayer` の `CallbackTimeSource` から読む）。指し手は `MatchEngineSeat::moveReady` → `NetworkEnginePlayer::moveReady` → `onEngineMoveReady(UsiMatchMove)`、投了・入玉宣言勝ちは `NetworkEnginePlayer::resigned`・`declaredWin` で届く。思考情報・USI通信ログのモデルは枠が持つ。

### 12.4 CsaGameUiController — CSA通信対局の画面への反映

**ソース**: `src/ui/controllers/csagameuicontroller.h/.cpp`

CSA通信対局の開始（待機ダイアログ）と、`CsaGameCoordinator` の進行を盤の向き・ステータスバー・結果のダイアログへ反映するクラス（表示だけ）。通信の手順も棋譜も動作状態も持たない。棋譜（対局者・持ち時間・開始と終了の日時・着手の行・自動保存）はローカル対局と同じく司令塔が `MatchRecordSession` に書き（6.9 節）、動作状態 `DuringCsaGame` も司令塔が持つ。評価値グラフ・通信ログ・エラー・盤の手の接続は合成ルートが行う（10.4 節）。

#### 役割

- コンストラクタで `CsaGameCoordinator` の `gameStarted`・`gameEnded`・`logMessage` を自分のスロットにつなぐ。ステータスバーに出すのは、状態の変化（接続・ログイン・対局条件・開始・終局・再接続・裁定待ち）と異常だけ。1手ごとの進行（手番・指し手の確認・送受信の行）は出さない（盤の手番の札・棋譜欄・通信ログが出している。司令塔も `logMessage` で知らせない。出すと、対局中は1手ごとにステータスバーを描き直す）
- `startGame(const CsaGameDialog::Selection&)`: `CsaWaitingDialog` を出して `CsaGameCoordinator::startGame()` を呼び、対局が始まるかエラー・キャンセルまで待つ。始まらなければ司令塔を止める。呼び出しは自分の `openGameDialog()`（CsaGameDialog で設定を決めた後）
- 対局開始時: 後手なら盤を反転してステータスバーに知らせる（棋譜と対局情報の作り直し・対局者の表示と `DuringCsaGame` への切り替えは、司令塔が `gameStarted` の前に済ませている）
- 終局時: 結果を表示する（棋譜の確定・終局日時・自動保存と待機への切り替えは、司令塔が `gameEnded` の前に済ませている。自動保存の指定は接続ダイアログの値を `CsaGameCoordinator::StartOptions::autoSave` に入れて渡す）
- 待機ダイアログ（`CsaWaitingDialog`）のログ窓は `CsaLogPanel` を使い、手入力のCSAコマンドは `csaRawCommandRequested` → `CsaGameCoordinator::sendRawCommand` で送る

### 12.5 設定の永続化 — 宣言の表（`Setting<T>`）

**ソース**: `src/services/setting.h`, `src/services/settingscommon.h/.cpp`, ドメイン別ヘッダー（`appsettings.h`・`gamesettings.h`・`analysissettings.h`・`networksettings.h`・`josekisettings.h`・`tsumeshogisettings.h`・`enginedialogsettings.h`・`docksettings.h`）

アプリケーション設定をINIファイル（`ShogiBoardQ.ini`）で永続化する。設定項目は `Setting<T>` で**キーと既定値を1行で宣言**し、読み書きはその宣言を通す。getter と setter の組やキー定数は手で書かない。詳しい規約は [settings-service.md](settings-service.md) にまとめている。

設定はドメイン別ヘッダーを直接 include する（まとめて取り込むヘッダーは置かない）。

#### INIファイルの場所と構造

INIファイルの場所は `SettingsCommon::settingsFilePath()` が `AppPaths::configDirectory()`（`src/services/apppaths.h`。既定は `QStandardPaths::AppConfigLocation`）から決める（Linux は `~/.config/ShogiBoardQ/ShogiBoardQ.ini`）。環境変数 `SHOGIBOARDQ_CONFIG_HOME` を指定すると、その下の `ShogiBoardQ` フォルダを使う。読み書きは `SettingsStore`（`src/services/settingsstore.h`）が持つ、アプリ全体で1つの `QSettings` を通る（テストでは `SettingsCommon::openSettings()` で直接読み書きできる）。

```ini
[SizeRelated]
mainWindowSize=@Size(1100 720)
squareSize=55

[General]
lastKifuDirectory=/home/user/kifu
language=system

[FontSize]
usiLog=10
comment=10
gameInfo=10
thinking=10
kifuPane=10
csaLog=10
engineSettings=12

[UI]
toolbarVisible=true

[EvalChart]
yLimit=2000
xLimit=500
xInterval=10
labelFontSize=7

[Consideration]
engineName=YaneuraOu
unlimitedTime=true
byoyomiSec=0
multiPV=1

[KifuAnalysis]
fontSize=10
byoyomiSec=3
engineName=YaneuraOu
fullRange=true

[EvalChartDock]
floating=false
visible=true

[RecordPaneDock]
floating=false
visible=true

[CustomDockLayouts]
layout1=@ByteArray(<QMainWindow::saveState() のバイト列>)
```

主要なグループと設定項目:

| INIグループ | 設定カテゴリ | 主な項目 |
|------------|------------|---------|
| `SizeRelated` | ウィンドウサイズ | メインウィンドウ、盤のマスの大きさ、各ダイアログのサイズ |
| `General` | 一般設定 | 最後の棋譜ディレクトリ、言語、指し手の表記、GUI共通フォント |
| `FontSize` | フォントサイズ | 各タブ・ダイアログのフォントサイズ |
| `UI` | UI状態 | 最後に選択したタブ、ツールバー表示 |
| `EvalChart` | 評価値グラフ | 表示範囲の自動・固定、Y軸上限、X軸上限、目盛り間隔、軸ラベルサイズ（`AnalysisSettings::evalChart` の構造体 `EvaluationChartSettings` を項目ごとのキーに保存） |
| `Consideration` | 検討設定 | エンジン名、時間無制限フラグ、候補手数、検討の矢印を出すか |
| `KifuAnalysis` | 棋譜解析設定 | 思考時間、エンジン名、解析範囲 |
| `GameSettings` | 対局開始ダイアログ | 対局者・持ち時間・開始局面・最大手数など前回の対局条件 |
| `CsaGameSettings` | CSA通信対局ダイアログ | 対局者、接続先、接続の維持・連続対局・自動保存などの詳細設定 |
| `*Dock` | ドック状態 | 全13個のドックのフローティング、ジオメトリ、表示状態（グループ名は `DockRegistry` の表の `settingsGroup`） |
| `CustomDockLayouts` | カスタムレイアウト | 名前付きレイアウトの保存 |
| `MenuWindow` | メニューウィンドウ | お気に入り、ボタンサイズ、選んだタブ（ドックの大きさは `DockRegistry` が保存する） |
| `Engines`・エンジン名 | エンジン登録情報 | 登録一覧とUSIオプション（§7.9。宣言の表を使わない） |

#### 宣言と読み書き

各項目はドメイン別ヘッダーの namespace に `inline const Setting<T>` として宣言する。以下は実際のコードからの抜粋:

```cpp
// src/services/analysissettings.h より
namespace AnalysisSettings {
/// USI通信ログタブのフォントサイズ（デフォルト: 10）
inline const Setting<int> usiLogFontSize{"FontSize/usiLog", 10};
}
```

```cpp
const int size = AnalysisSettings::usiLogFontSize();     // 読む（未保存なら宣言の既定値）
AnalysisSettings::usiLogFontSize.set(12);                // 書く
AnalysisSettings::usiLogFontSize.defaultValue();         // 宣言の既定値（「既定値に戻す」など）
AnalysisSettings::usiLogFontSize.remove();               // 保存値を消す
```

`Setting<T>` の要点:
0. キーと既定値がコンパイル時に決まる項目（ほとんど）は `inline constexpr SettingKey<T>`（範囲つきは `BoundedSettingKey<T>`。`src/services/settingkey.h`）で宣言する。使い方は `Setting<T>` と同じで、`Setting<T>` は実行時にキーか既定値を作る項目に使う
1. 読み書きは `SettingsStore` の共有 `QSettings` を通る。項目ごとの `.cpp` は要らない
2. 未保存のときは宣言の既定値を返す。既定値が翻訳文や実行時の場所で決まる項目は、宣言の既定値を空にして `valueOr()` で読む（例: `GameSettings::StartGame::player1.humanName.valueOr(tr("You"))`）
3. 同じ形の項目は `Setting<T>` をメンバに持つ構造体にまとめられる（対局開始ダイアログの `GameSettings::StartGame::Player` の `player1` / `player2`）
4. 1行の `Setting<T>` で書けない項目も、`setting.h` の型で1つの宣言にする（読み書きは `Setting<T>` と同じ）

| 型 | 保存の形 | 例 |
|---|---|---|
| `BoundedSetting<T>(キー, 既定値, 最小, 最大)` | 1つのキー。読みも書きも `qBound` で範囲に収める | `SoundSettings::pieceSoundVolume`（0〜100）、`AppearanceSettings::appearancePieceFilter`、`AnalysisSettings::usiLogCommandTarget`（0〜2） |
| `StructSetting<T>({SettingField<T>::of(キー, &T::メンバ), ...}, 整える関数)` | メンバごとに1つのキー。保存していない項目は `T{}` の既定値のまま | `SoundSettings::pieceSoundTone`（`PieceSoundTone::clamped`）、`TsumeshogiSettings::playPreferences`・`collectionPreferences`、`AnalysisSettings::evalChart`・`consideration`（検討の条件。エンジンの名前は保存しない） |
| `ListSetting<T>(配列のキー, 要素のキー)` | QSettings の配列。配列のキーは実行時に作ってもよい | `JosekiSettings::josekiWindowColumnWidths`、思考・検討の表の列幅（`ColumnWidthMemory` が読み書きする） |
| `StructListSetting<T>(配列のキー, {項目...})` | 構造体の配列 | `NetworkSettings::csaServerHistory`（`CsaServerHistoryEntry`。最大 `kCsaServerHistoryLimit` = 10 件） |

```cpp
// src/services/appsettings.h
inline const BoundedSetting<int> pieceSoundVolume{"Sound/pieceSoundVolume", 30, 0, 100};
// 使う側（範囲外なら 0〜100 に収めて保存）
SoundSettings::pieceSoundVolume.set(percent);
```

#### 関数として書く項目

宣言の表（`Setting<T>` と上の型）で表せない処理が要る項目だけを、ドメイン別ヘッダーに関数として宣言し、`.cpp` で `SettingsStore::withReadAccess()`・`withWriteAccess()` を使って実装する。キーはその `.cpp` の中（関数の中の文字か、無名名前空間の定数）に書き、ヘッダーに出さない（外観のキーも `appearancesettings.cpp` の中）。保存の形と値の形を換える（以前の版の開始局面の番号も読む `GameSettings::StartGame::startingPosition()`・`setStartingPosition()`、対局開始の時間を時間・分・秒の項目に保存する `GameSettings::StartGame::Player::time()`・`setTime()`・`defaultTime()`。`gamesettings.cpp`）、未保存の項目をほかの項目で代える（`AppearanceSettings::boardVisuals`。駒台の木目が未保存なら将棋盤の木目を使う）、独自の保存形式（`AppearanceSettings::boardColors` の色の文字列、`DockSettings::dockState` のグループ名を引数で受けるキー）、キーを実行時に作る宣言（`AnalysisSettings::thinkingViewColumnWidths(ThinkingTable)` は `ListSetting<int>` の宣言を返す）、ドックレイアウトの名前の一覧などである。

以前の版の保存値の引き継ぎは、読む関数・ダイアログ・パネルの中には書かず、起動時に1回だけ動く移行（何度呼んでも同じ結果）にまとめる。`main()`（`src/app/main.cpp`）が `SettingsMigrator::migrateAll()`・`AppearanceSettings::migrateLegacy()`・`UiSettingsMigrator::migrateAll()` の順に呼ぶ。

| 移行 | ソース | 引き継ぐもの |
|------|--------|------------|
| `SettingsMigrator::migrateAll()` | `src/services/settingsmigrator.h/.cpp` | エンジンごとのオプションのグループ（`EngineProfileStore::migrateLegacyOptionGroups()`）、通信対局の以前の版のパスワードの削除、対局情報の項目名の列幅1つ（`GameInfo/keyColumnWidth`）を `GameSettings::gameInfoColumnWidths()` の配列へ、小さい保存サイズを捨てる `GameSettings::jishogiScoreDialogSize`、開始局面の番号を名前へ（`startingPosition()` を `setStartingPosition()` で書き直す）、偶数の目標手数を奇数に直す `TsumeshogiSettings::upgradeLegacyGeneratorTargetMoves()`、以前の版が解く画面の設定に書いた問題集のファイル（`TsumePlay/file`）を `TsumeshogiSettings::collectionPreferences` へ |
| `AppearanceSettings::migrateLegacy()` | `src/style/appearancesettings.h/.cpp` | 廃止した駒のセットを標準のセットへ、駒台の木目を分ける前の保存（将棋盤の木目を駒台にも写す）、以前の版の外観ダイアログのタブの番号を今の ID へ |
| `UiSettingsMigrator::migrateAll()` | `src/ui/controllers/uisettingsmigrator.h/.cpp` | 列の数が変わった表の列幅。思考・検討の表（上下限の列に 0 を入れる。2つ目のエンジンの表を別に保存していた版の保存は、対局の表が未保存のときだけ引き継いで消す）・棋譜解析の結果の表（以前の版の8列の保存から指し手と候補手の列だけ残す）・定跡ウィンドウ（比率より前の列だけ残す）。列の番号はモデルの列の enum（`ShogiEngineThinkingModel::ColumnCount`・`KifuAnalysisListModel::MoveColumn`・`JosekiTableModel::ColumnCount` など）で照らすので、services ではなく models 層に置く |

列幅は、表の見出しに付けた `ColumnWidthMemory`（widgets）が、利用者がドラッグした列だけを覚えて保存する（規則は1つ: 0 は自動、正の値は利用者が決めた幅。思考・検討の表は `AnalysisSettings::ThinkingTable` の `Match`（対局の2つのエンジンの表で1つ）・`Consideration` ごと）。補助ダイアログの文字の大きさと大きさは、関数ではなく `appsettings.h` に宣言を1行ずつ書く（`AppSettings::promotionDialogFontSize`・`promotionDialogSize`・`messageBoxFontSize`・`bookmarkDialogFontSize` など。キーは `DialogAppearance/<id>/fontSize`（既定値 0）・`DialogAppearance/<id>/size`（既定値 `QSize()`）。既定値 0 は、未保存ならダイアログの元の大きさから始めるという意味）。

```cpp
// src/services/analysissettings.cpp より（表の番号でキーを作った宣言を返し、読み書きは ListSetting に任せる）
ListSetting<int> thinkingViewColumnWidths(ThinkingTable table)
{
    // キーは同じ .cpp の無名名前空間の定数。以前の版の保存の引き継ぎは UiSettingsMigrator が起動時に行う
    return ListSetting<int>{
        QString::fromLatin1(kThinkingViewColumnWidthsFmt).arg(static_cast<int>(table)),
        kArrayWidth};
}
```

設定ファイルを `QSettings settings(SettingsCommon::settingsFilePath(), QSettings::IniFormat)` で直接開くのは、`beginReadArray` / `beginGroup` でグループを開いたまま読み書きを続ける配列データ（`EngineProfileStore` のエンジン登録一覧とエンジンごとのオプション配列）だけ。共有の `QSettings` でグループを開いたままにすると、その間に読み書きするほかの項目のキーがずれるためである。`ListSetting`・`StructListSetting` は共有の `QSettings` で配列を開き、同じ呼び出しの中で閉じる。

#### 設定項目の追加方法

新しいダイアログやウィンドウを追加する際は、CLAUDE.md の「Settings Update Guidelines」に従い、以下の手順で設定を追加する。

**1. ドメイン別ヘッダーに宣言を1行ずつ足す:**

```cpp
// gamesettings.h
/// 〇〇ダイアログのウィンドウサイズ（デフォルト: 800x600）
inline const Setting<QSize> myDialogSize{"SizeRelated/myDialogSize", QSize(800, 600)};
/// 〇〇ダイアログのフォントサイズ（デフォルト: 10）
inline const Setting<int> myDialogFontSize{"FontSize/myDialog", 10};
```

**2. ダイアログで読み込み/保存を行う:**

```cpp
// mydialog.cpp
MyDialog::MyDialog(QWidget* parent)
    : QDialog(parent)
{
    setupUi();

    // 文字の大きさ（初期値の読み込みと変更のたびの保存）。A-/A+ を渡さなければ決定ボタンの列に作る。
    // 大きさは作るときに戻し、閉じたときに保存する
    DialogFontScale::Options fontOptions;
    fontOptions.decrease = ui->buttonFontDecrease;
    fontOptions.increase = ui->buttonFontIncrease;
    fontOptions.size = &GameSettings::myDialogSize;
    DialogFontScale::install(this, GameSettings::myDialogFontSize, fontOptions);
}
```

`DialogFontScale`（`src/widgets/dialogfontscale.h`）は宣言から初期値を読み、A-/A+ で変わるたびに同じ宣言へ保存する。`Options` には範囲（`minSize`・`maxSize`。既定 8〜24）、ダイアログが置いたボタン（`decrease`・`increase`）と大きさの表示（`sizeLabel`）、ダイアログの大きさの宣言（`size`。渡すと開くときに戻し、閉じるときに保存する）を渡せる。ダイアログはこの `size` を使い、`DialogUtils::restoreDialogSize` / `saveDialogSize` を自分で呼ばない（`closeEvent` だけで保存すると、Esc や「閉じる」で閉じたときに取りこぼす）。ダイアログでないウィンドウ（定跡ウィンドウ）だけが `DialogUtils` を直接使う。

永続化すべき主な設定項目:
- **ウィンドウサイズ**: ユーザーがリサイズ可能なダイアログ
- **フォントサイズ**: A-/A+ ボタンによる調整機能がある場合
- **列幅**: テーブルやリストビューの列幅
- **最後に選択した項目**: コンボボックスの選択状態、最後に開いたファイルパス

### 12.6 手番・時計表示の同期

**ソース**: `src/views/boardchromewidget.h/.cpp`, `src/views/playercard.h/.cpp`, `src/ui/presenters/timedisplaypresenter.h/.cpp`, `src/game/matchcoordinator.h/.cpp`

手番は `ShogiBoard` だけが持つ（`ShogiBoard::currentPlayer()`）。盤の手番の札は、`ShogiView::setBoard()` が `ShogiBoard::turnChanged` を `BoardChromeWidget::setActiveSide(Turn)` に直接つなぐことで合わせる。手番の側が替わると、時計の警告も消える。

対局中の時計の値は、`TimeDisplayPresenter` が `ShogiClock::timeUpdated` を直接受けて（`showClock()`）時計から読む。司令塔は中継しない。着手の確定では司令塔が時計の通知を止めてまとめて値を変え、その後で `ShogiClock::notifyTimeUpdated()` を呼ぶ。通信対局でも、サーバーの残り時間を写した同じ時計を同じ経路で表示する。`TimeDisplayPresenter` は時計の文字を `view->chrome()->card(Turn)->setClockText()` で出し、残り時間に応じた警告（`BoardChromeWidget::Urgency` の `Warn10`・`Warn5`）を `setUrgency()` で反映する。盤を反転したときなどは `refresh()` で最後の値から描き直す。人間同士の対局の考慮時間の計測は、対局モード別の Strategy（`HumanVsHumanStrategy`）が持つ。

### 12.7 対局者名の表示（PlayerInfoPresenter・EngineDisplayPresenter）

**ソース**: `src/ui/presenters/playerinfopresenter.h/.cpp`、`src/ui/presenters/enginedisplaypresenter.h/.cpp`（クラスの概要は 10.2 節）

盤の対局者名は `PlayerInfoPresenter` が対局者（`MatchPlayers`、[5.6節](#56-matchplayers--対局者)）から決める。対局中（動作状態が `DuringGame`）は最後に始めた対局の対局者（`KifuDocument::players()`）を出し、対局していなければ対局情報の名前を出す（`PlayerInfoPresenter` が文書と動作状態の知らせで決める。決め方は `PlayerInfoPresenter::boardName()` の1つで、読み筋盤も同じ名前を出す）。エンジン名（通信ログの見出し・2つ目のエンジン欄・評価値グラフの系列名・検討タブ）は `EngineDisplayPresenter` が決める。

#### 通信ログの見出し（E1・E2）

2つの通信ログ（E1=上段, E2=下段）の見出しには、その枠（`EngineSlots` の E1・E2）に入ったエンジンの名前を出す（`UsiModelBinding` が結ぶときに `EngineStatusModel::setEngineName()` する）。

| 対局者 | E1 | E2 |
|-------|----|----|
| 人間 vs 人間 | (空) | (空) |
| 人間（先手・下手） vs エンジン（後手・上手） | 後手のエンジン | (空) |
| エンジン（先手・下手） vs 人間（後手・上手） | 先手のエンジン | (空) |
| エンジン vs エンジン（平手・駒落ちとも） | 先手（下手）のエンジン | 後手（上手）のエンジン |

人間対エンジンでは、エンジンが後手でも E1 に置く。思考タブの2つ目のエンジン欄はエンジン同士の対局だけ表示する。評価値グラフは、どの対局でも先手のエンジンを1つ目、後手のエンジンを2つ目の系列として描く（`EngineDisplayPresenter` が `KifuDocument::playersChanged` を受けて `EvaluationGraphPresenter::setEngine1Name()`・`setEngine2Name()` を呼ぶ）。検討・詰み探索のエンジンは E1 だけを使う（`AnalysisSession::engineNamesChanged` → `EngineDisplayPresenter`）。

### 12.8 持ち時間の時計への適用（LiveMatchDriver::beginMatch）

**ソース**: `src/game/matchcoordinator.cpp`, `src/game/livematchdriver.h/.cpp`

ローカル対局の持ち時間は、開始の設定 `MatchStartOptions::time`（`MatchTimeSettings`。`src/game/startoptions.h`。時間の決まり `rules` と `loseOnTimeout`）に入れて司令塔に渡す。`MatchCoordinator::start()` が決まりを `normalized()` で整えて `LiveMatchDriver::StartParams`（`timeControl`・`loseOnTimeout`・`clockMode = Authoritative`・`startClockImmediately = false`）に入れ、値メンバの駆動器の `beginMatch()` が盤を開始局面にした直後に一度だけ時計に入れる（時計はまだ動かさない。`beginPlay()` で動かす）。中断した対局の再開は、時計のスナップショット（持ち時間の決まりと時間切れの扱いを含む）を `StartParams::restoreClock` で渡し、`beginMatch()` が `ShogiClock::restoreSnapshot()` で戻す。通信対局（`ClockMode::Mirror`。サーバーの残り時間を `initialRemainingMs` で渡し、すぐ動かす）と P2P対局も同じ `beginMatch()` を通る（12.3 節）。

処理の流れ（`LiveMatchDriver::beginMatch()` の時計の部分）:

1. **決まりの正規化**: `params.timeControl.normalized()` で先後の決まりを整える。秒読みと加算の排他、持ち時間0の秒読みの扱いは `TimeControl::normalized()` が受け持つ
2. **時間切れ負け**: 時計が正本（`ClockMode::Authoritative`。ローカル対局）で、時間制限があり、`loseOnTimeout` がオンのときだけ `ShogiClock::setLoseOnTimeout(true)` にする
3. **時計への適用**: `ShogiClock::setTimeControl(rules)` で先後の決まりを渡す（初手の加算も時計が行う）。残り時間の指定（`initialRemainingMs`）があれば `setRemainingTimes()` で入れる
4. **最初の手番**: `ShogiClock::setCurrentPlayer(initialTurn か盤の手番)`。開始局面の手番は盤（`ShogiBoard::currentPlayer()`）から読み、SFEN の文字列を切って求めない

```
MatchStartOptions::time = MatchTimeSettings {rules: TimeControl {black, white}, loseOnTimeout}
    ↓ MatchCoordinator::start() → LiveMatchDriver::beginMatch(StartParams)
GameBoard::newGame(開始局面)
ShogiClock::setLoseOnTimeout(Authoritative && limited && loseOnTimeout)
ShogiClock::setTimeControl(rules.normalized())
ShogiClock::setCurrentPlayer(initialTurn.value_or(盤の手番))
```

<!-- chapter-12-end -->

---

<!-- chapter-13-start -->
## 第13章 棋譜ナビゲーションとboard層

本章では棋譜ナビゲーション（`src/ui/controllers/kifunavigationcontroller`）と盤面操作（`src/board/`）を解説する。棋譜ナビゲーションは棋譜の手を辿るUI操作を統一管理し、盤面層はクリックによる駒操作と局面編集を担う。盤・評価値グラフの画像のコピーと保存（`src/ui/controllers/` の `ImageExportController` と `src/style/` の `ImageFileWriter`）もここで扱う。表示中の手を持つ `KifuNavigationState`（`src/kifu/`）と、局面に USI の1手を指した後の局面を返す `Position::sfenAfter()`（`src/core/`）もここで扱う。

### 13.1 KifuNavigationController — 棋譜ナビゲーションコントローラ

**ソース**: `src/ui/controllers/kifunavigationcontroller.h/.cpp`

棋譜を移る利用者の操作（ボタン・棋譜欄の行・分岐候補・分岐ツリー・評価値グラフ）を受けて、表示中の手（`KifuNavigationState`）を動かすコントローラ。表示の更新は行わない。棋譜欄・盤・分岐ツリーなどは `KifuNavigationState::changed()` を受けて、それぞれが自分で表示を合わせる（13.4）。

#### 依存オブジェクト

| オブジェクト | 設定方法 | 役割 |
|-------------|---------|------|
| `KifuNavigationState` | コンストラクタ | 表示中の手・選んだ手順の管理（非所有）。分岐ツリー（`KifuBranchTree`）は `state()->tree()` から辿る |
| 移動前の確認 | コンストラクタの `Guards`（`canBrowse`・`leaveGuards`） | 利用者の操作で別の手へ移る前の確認。`canBrowse` は移ってよい状態か（合成ルートが `OperationPolicy::canBrowseRecord()`（対局中・局面編集中でない）を入れる。確認の前と確認のダイアログの後に見る）、`leaveGuards` は別の手へ移る前の確認の列（順に聞き、1つでも false なら移らない。合成ルートが `CommentController::confirmLeaveEditingMove()`（未更新のコメントを更新するか捨てるか尋ねる）を入れる）。`canBrowse` を先に見るので、移れないのにコメントを聞かない |

#### 局面送りの6つの操作（QAction）

局面送りの6つの操作は、このクラスが `QAction` の組として1つだけ持つ（`enum Step { First, Back10, Prev, Next, Fwd10, Last }`、`action(Step)`）。各 `QAction` の `triggered` を対応スロットにつなぎ、どのスロットも、まず `confirmLeave()` で確認を通す。

`bindButtons(const StepButtons*)` は、ボタンの列（widgets の `StepButtons`。`Step` と同じ順の6つ）の各ボタンの `clicked` を `QAction::trigger` に、`QAction::enabledChanged` をボタンの `setEnabled` につなぎ、ボタンの説明（ツールチップ・読み上げ名）を `QAction` の文にする。合成ルートは棋譜欄と評価値グラフの2組のボタンを同じ `QAction` に結ぶので、有効・無効を2組に中継しなくても揃う。ボタンは `StepButtons` が1か所で作り、記号は向きで決まる（棋譜欄は縦の ▲▼、評価値グラフは横の ◀▶）。有効・無効は `setStepActionsEnabled(bool)` で6つまとめて切り替え（`UiStatePolicyManager::navigationEnabledChanged` を受ける）。

| 操作（`Step`） | スロット | 動作 |
|-------|---------|------|
| `First`（最初に戻る） | `onFirstClicked` → `goToFirst()` | ルートノード（0手目）へ移動 |
| `Back10`（10手戻る） | `onBack10Clicked` → `goBack(10)` | 親ノードを10回辿る |
| `Prev`（1手戻る） | `onPrevClicked` → `goBack(1)` | 親ノードへ移動 |
| `Next`（1手進む） | `onNextClicked` → `goForward(1)` | 次の手（選んだ子）へ移動 |
| `Fwd10`（10手進む） | `onFwd10Clicked` → `goForward(10)` | 次の手を10回辿る |
| `Last`（最後に進む） | `onLastClicked` → `goToLast()` | 選んでいる手順の終端まで進む |

#### goForward() の分岐選択

「進む」では `KifuNavigationState::nextNode(node)` が次の手を決める。分岐点で選んだ子（`m_selectedChildIds`）があればそれ、選んでいなければ最初の子（本譜）である。`goToLast()` は `selectedPath()` の最後のノードへ移る。

分岐点での選択は足していくだけなので、一度分岐を選んでから「戻る→進む」しても、選んだ手順を辿り直せる。

#### 確認を通さない移動と、利用者の操作

プログラムからの移動（対局の着手・棋譜解析の進み具合・読み込み）は確認を通さない。利用者の操作は、どの入口からでも移る前に `confirmLeave()` を通す。確認でやめたときは `navigationRejected()` を出す（クリックした行の強調を表示中の手に戻すため。合成ルートが `KifuDisplayPresenter::refresh` につなぐ）。

| 種類 | メソッド | 動作 |
|------|---------|------|
| 移動 | `goToFirst()` / `goToLast()` / `goBack(n)` / `goForward(n)` | 上の局面送りの動作 |
| 移動 | `goToPly(int ply)` | 選んでいる手順の指定手数へ移動 |
| 移動 | `goToNode(node)` | 指定ノードへ移動（開始局面からの経路を選んだ手順として記憶する） |
| 移動 | `goToPlyOnLine(int lineEndNodeId, int ply)` | lineEndNodeId の手で終わる手順の ply 手目へ移動し、その手順の終わりまでを選ぶ（手が無ければ移らない） |
| 移動 | `goToMainLineAtCurrentPly()` | 本譜の同じ手数へ戻る（選択を忘れる） |
| 操作 | `selectRecordRow(int row)` | 棋譜欄の行を選んだ |
| 操作 | `selectBranchCandidateRow(int row)` | 分岐候補欄の行を選んだ（候補の後ろの行は「本譜へ戻る」） |
| 操作 | `selectBranchTreeNode(int nodeId)` | 分岐ツリーの手を選んだ（`BranchTreeView::nodeActivated` から） |
| 操作 | `selectPly(int ply)` | 評価値グラフの手数・定跡ウィンドウの「定跡を外れた手」を選んだ |
| 操作 | `selectPlyOnLine(int lineEndNodeId, int ply)` | 棋譜解析の結果の行・評価値グラフの解析の点を選んだ（`goToPlyOnLine`。表示中の手と手順が変わらなければ聞かない） |

#### selectBranchTreeNode() — 分岐ツリークリック処理

```
selectBranchTreeNode(nodeId):
  1. nodeAt(nodeId) が無ければ何もしない。confirmLeave() でやめたら終了
  2. ルート（開始局面）→ KifuNavigationState::goToRoot() で分岐の選択を忘れて開始局面へ移動して終了
  3. 表示中の手順（selectedPath()）にある手なら、その手順のまま移る
     （分岐前の共有の手は親の手順の行に描いてあるため）
  4. それ以外は、その手から先頭の子をたどった手順（図でその手を描いた行）の終わりまでを選んで移る
```

#### 変更の通知

コントローラは更新用のシグナルを持たない（`navigationRejected()` だけ）。移動はすべて `KifuNavigationState::setCurrentNode()` / `resetToNode()` / `goToRoot()` を通り、表示中の手または手順が変わると `changed()` が1回出る。

### 13.2 KifuNavigationState — ナビゲーション状態管理

**ソース**: `src/kifu/kifunavigationstate.h/.cpp`

表示中の手（分岐ツリーのカーソル）と、分岐点ごとに選んだ子の記憶を持つ状態オブジェクト。棋譜の表示は、ここだけを正とする。現在の手・手数・手順・分岐候補はすべてノードIDから導き、写しを持たない。ツリーを作り直して表示中の手が無くなったときは開始局面へ戻る。

#### 主要な状態

| メンバ | 型 | 役割 |
|-------|---|------|
| `m_currentNodeId` | `int` | 表示中のノードID |
| `m_tree` | `KifuBranchTree*` | 分岐ツリーへの参照 |
| `m_selectedChildIds` | `QHash<int, int>` | 分岐点IDから選んだ子IDへの対応 |

#### 主要メソッド

| メソッド | 説明 |
|---------|------|
| `currentNode()` / `currentPly()` | 表示中のノードと手数（MainWindow は手数の変数を持たない） |
| `currentSfen()` | 表示中の局面（終局の行は直前の局面。ツリーが空なら空文字） |
| `selectedPath()` | 開始局面から、分岐点で選んだ子を辿った手順の終わりまで |
| `currentLineIndex()` | 表示中の手順の番号（0=本譜、1以上=分岐。`KifuBranchTree::allLines()` の添字） |
| `isOnMainLine()` | 本譜を表示しているか |
| `currentRecordLine()` | 表示中の手順（`RecordLine`）。手数 `currentPly` まで |
| `nextNode(node)` | node の次に進む手（選んだ子。無ければ最初の子） |
| `branchCandidatesAtCurrent()` | 表示中の手と同じ親を持つ手（分岐候補） |
| `offersBackToMainLine()` | 分岐候補欄に「本譜へ戻る」を出すか |
| `setCurrentNode(node)` / `setCurrentNode(node, lineEnd)` | node へ移り、開始局面から node（または lineEnd）までの経路を選んだ手順として記憶する |
| `resetToNode(node)` / `goToRoot()` | 選択を忘れて移る |

変わるたびに `changed()` を1回だけ出す。

### 13.3 KifuDisplayPresenter と BoardSyncController — 表示への反映

**ソース**: `src/ui/presenters/kifudisplaypresenter.h/.cpp`, `src/ui/controllers/boardsynccontroller.h/.cpp`

`KifuNavigationState::changed()` を受けて表示を合わせる側のクラス。ナビゲーション層は表示を知らない。

| クラス | 受け取るもの | 合わせるもの |
|--------|------------|-------------|
| `KifuDisplayPresenter` | `KifuNavigationState::changed()`、`LiveGameSession::activeChanged` | 棋譜欄（`KifuRecordListModel`。対局中は最新の手まで）・分岐候補欄（`KifuBranchListModel`）・分岐ツリーの図（`BranchTreeView`。表示中の手を `setCurrentNode()` で伝える。構造の変更は図が自分で受ける）。選択の変更は `QSignalBlocker` で止め、表示に合わせた変更を利用者の操作として扱わない |
| `BoardSyncController` | `KifuNavigationState::changed()` | 盤を表示中の手の局面に合わせ（違うときだけ入れ替える）、ノードの指し手から直前手のハイライト（`BoardInteractionController::showMoveHighlights()`）を作る。手番の表示は盤のビューが盤の手番から作る |
| `EvaluationGraphPresenter` | 同上 | 評価値グラフの縦線（`showCurrentPly`） |
| `CommentController` | 同上 | 棋譜コメント欄（`showCurrentComment`） |
| `JosekiWindowController` | 同上 | 定跡ウィンドウ（`updateJosekiWindow`） |
| `AnalysisSession` | 同上 | 検討中なら表示中の局面に追従（`followDisplayedPosition`） |

### 13.4 ナビゲーションフロー図

ユーザの操作から表示の更新までの全体的なデータフローを示す。

```mermaid
flowchart TD
    subgraph "ユーザ操作"
        A1["ナビゲーションボタン<br/>（先頭/前/次/末尾/10手前/10手後）"]
        A2["棋譜欄クリック"]
        A3["分岐ツリークリック"]
        A4["分岐候補クリック"]
        A5["評価値グラフクリック"]
    end

    subgraph "操作の処理"
        B["KifuNavigationController<br/>confirmLeave() → 移動"]
    end

    subgraph "状態"
        C["KifuNavigationState<br/>currentNode / selectedPath<br/>changed()"]
    end

    subgraph "表示への反映（changed() を受ける）"
        D1["KifuDisplayPresenter<br/>棋譜欄・分岐候補・分岐ツリー"]
        D2["BoardSyncController<br/>盤面とハイライト"]
        D3["EvaluationGraphPresenter<br/>縦線"]
        D4["CommentController /<br/>JosekiWindowController /<br/>AnalysisSession"]
    end

    A1 -->|"clicked"| B
    A2 -->|"selectRecordRow"| B
    A3 -->|"selectBranchTreeNode"| B
    A4 -->|"selectBranchCandidateRow"| B
    A5 -->|"selectPly"| B
    B -->|"setCurrentNode() など"| C
    C --> D1
    C --> D2
    C --> D3
    C --> D4
```

**ポイント**: どの操作も最後は `KifuNavigationState::changed()` に集まり、受け手が同じ状態から自分の表示を作り直す。接続は `RecordModule::wireInternal()`・`BoardModule::wireInternal()` と合成ルートの `wireCrossModule()` にある。確認でやめた操作は `navigationRejected()` で棋譜欄などの強調を表示中の手に戻す。

### 13.5 BoardInteractionController — 盤面操作コントローラ

**ソース**: `src/board/boardinteractioncontroller.h/.cpp`、`src/board/boardinputroute.h`

盤面上のクリックを移動元・移動先にし、ハイライトを出すコントローラ。受け付けるかの判定と着手は持たず、盤で指した手の行き先（`BoardInputRoute`）に任せる。移動元・移動先を手番の側の手にする処理（`moveFromClick()`。成り・不成の尋ね方はコンストラクタで受け取る）はここに置き、主画面と詰将棋を解く画面の行き先が `submit()` の中で使う。構築時に表示する盤（`ShogiBoard`）を受け取る。

#### 盤で指した手の行き先（BoardInputRoute）

```cpp
class BoardInputRoute
{
public:
    virtual bool acceptsInput() const = 0;   // 盤の駒をつまめるか（局面編集中は常に true）
    virtual bool isEditing() const = 0;      // 局面編集中か
    virtual void submit(const QPoint& from, const QPoint& to) = 0;  // 行き先が決まった
    virtual void cycle(const QPoint& square) = 0;   // 局面編集中の右クリック（成・不成・先後の巡回）
};
```

行き先は `setInputRoute()` で渡す（非所有。無ければクリックを受け付けない）。主画面の行き先は `BoardMoveController`（10.3 節）で、`acceptsInput()` は局面編集中か `OperationPolicy::isHumanTurnNow()`、`isEditing()` は `PositionEditSession::isEditing()` である。詰将棋を解くダイアログ（`TsumePlayDialog`）は自分で `BoardInputRoute` を実装し（正解手順の再生中でなく、解答を待っている（`TsumeGameSession::State::Ready`）ときだけ受け付ける）、指した手を解答として受け取る（局面編集をしないので `cycle()` は何もしない）。着手の結果は行き先が `onMoveApplied(from, to, success)` で返す。

#### 2クリック方式の駒移動

駒の移動は2段階のクリックで実行される。

```
1stクリック（onLeftClick）:
  1. 行き先が受け付けるか（acceptsInput()）。受け付けなければ無視
  2. 駒台の枚数0チェック
  3. startDrag() でドラッグ開始
  4. 選択マスを Selection の層に出す
     （局面編集中でなければ相手の駒台は選ばない。設定により合法な移動先を LegalDestinations の層に出す）
  5. m_state = StateSelected{移動元}

2ndクリック（onLeftClick）:
  1. m_state = StateIdle
  2. 同一マスクリック → キャンセル（finalizeDrag）
  3. 異なるマス → 合法な移動先の表示を消し、行き先の submit(from, to) に渡す
  4. 行き先から戻ったら endDrag() でドラッグを終える（行き先が成り・不成を尋ねている間は保つ）

moveFromClick(from, to)（行き先が submit() の中で呼ぶ。盤は変えない）:
  1. 移動元が盤上の駒か、手番の側の駒台の駒（玉は打てない。並びは BoardCoordinates）か
  2. BoardCoordinates::usiMoveFromSquares() で UsiMove にする
  3. EngineMoveValidator::legalStatus() で成り・不成それぞれの合法性を調べる
  4. 両方合法なら成りの選び方（コンストラクタで受け取る関数）に尋ね、成りだけ合法なら成る。どちらも不合法なら nullopt
```

右クリックは2クリック待ち中のキャンセルに使い、局面編集中（`isEditing()`）なら行き先の `cycle(square)` に渡す（盤は変えない。主画面では `PositionEditSession::cycleEditPiece()` が `PositionEditRules::cyclePiece()` で成・不成・先後を巡らせる）。2クリックの途中状態は `cancelPendingClick()`（public slot）で取り消す。盤の手番が替わったとき（`ShogiBoard::turnChanged`）・盤が作り直されたとき（`boardReset`）に自分でつなぎ、動作状態が変わったとき（`AppActivityState::changed`）は `BoardMoveController` がつなぐ。

#### ハイライト

ハイライトは盤の層（`BoardHighlightLayer`、`src/views/shogiviewhighlighting.h`）に、マスの一覧を値で渡す（`ShogiViewHighlighting::setHighlights(layer, squares)`）。色は層ごとに `ShogiViewHighlighting` が決め、このクラスは色を持たない。

| 層 | 意味 | 出す関数 |
|-----------|------|-----------|
| `Selection` | 現在選択中の駒（橙系） | `onLeftClick()`（1回目のクリック）。`clearSelectionHighlight()` で消す |
| `LastMoveFrom` | 直前の着手の移動元（黄緑系。駒打ちでは出さない） | `showMoveHighlights()` |
| `LastMoveTo` | 直前の着手の移動先（橙系） | `showMoveHighlights()` |
| `LegalDestinations` | 選択中の駒の動かせるマス（青の縁取り。`setLegalMovesVisible()` で表示を切り替える。局面編集中は出さない） | `refreshLegalMoveHighlights()` |

```
onMoveApplied(from, to, success):
  成功時 → 移動元・移動先を LastMoveFrom・LastMoveTo の層に出し、選択をクリア
  失敗時 → 全選択状態をクリア（finalizeDrag）
```

`clearAllHighlights()` は2クリックの途中状態を取り消し、直前の手の層を消す。ハイライトは値なので、呼び出し側がハイライトの物を持って `ShogiView` と同期する必要はない。

#### 駒台の座標規約

| 定数 | 値 | 意味 |
|------|---|------|
| `kBlackStandFile` | 10 | 先手駒台のファイル番号 |
| `kWhiteStandFile` | 11 | 後手駒台のファイル番号 |

盤上は `file: 1-9`、`rank: 1-9` の座標を使用し、駒台は `file: 10-11` で区別する。

### 13.6 PositionEditSession — 局面編集

**ソース**: `src/board/positioneditsession.h/.cpp`

局面編集の開始・終了、編集中の盤の操作、編集中の着手を1か所で受け持つ。「編集中か」（`isEditing()`）は動作状態が `AppActivityState::DuringPositionEdit` かの1つだけで決まり、盤の描き方（`ShogiView::setPositionEditMode()`）と「編集終了」ボタン（`ShogiView::setEditExitButtonVisible()`）はこのクラスが動作状態に合わせて切り替える。依存（`Deps`）は `view`（盤と手番は `view->board()` の `ShogiBoard`）・`board`（`BoardInteractionController`）・`currentSfen`（表示中の局面を返す関数）・`activity` で、`BoardModule` が持つ。

メニューの「局面編集」は `MainWindowActions::beginPositionEditing()` が未保存の棋譜を確認し、中断した対局を捨ててから `begin()` を呼ぶ。終了はメニューの「局面編集の終了」（`BoardModule::wireMenuActions()`）と盤の「編集終了」ボタン（`BoardChromeWidget::editExitRequested`。コンストラクタでつなぐ）から `finish()` を呼ぶ。

#### 編集開始 — begin()

```
begin():
  1. 編集中なら何もしない
  2. 表示中の局面（KifuNavigationState::currentSfen()）を、盤の手番のまま1手目の SFEN にする
     （読めなければ盤の局面）
  3. つまんでいる駒とハイライトを消し、board->setSfen(sfen)
  4. 動作状態を DuringPositionEdit にする（UiStatePolicyManager が編集メニューを有効にする）
  5. setPositionEditMode(true)、「編集終了」ボタンを出す
  6. editingStarted(sfen) シグナル
```

#### 編集終了 — finish()

```
finish():
  1. 編集中でなければ何もしない
  2. 盤の局面から SFEN を作る（board->position().toSfen(GC の手番, 1)）
  3. つまんでいる駒とハイライトを消し、board->setSfen(sfen)
  4. setPositionEditMode(false)、「編集終了」ボタンを隠す、動作状態を Idle に戻す
  5. editingFinished(sfen) シグナル
```

`editingStarted(const QString& sfen)`・`editingFinished(const QString& sfen)` は `MainWindowActions::resetRecordForEditedPosition(const QString& sfen)` につながり、渡された局面だけの棋譜（分岐ツリー）に作り直す（盤から SFEN を作り直さない）。評価値グラフは文書の置き換え（`KifuDocument::replaced`）で消える。接続は `MainWindowComposer::wireCrossModule()` にある。

#### 編集メニュー

| スロット | メニューの項目 | 動作 |
|---------|-------------|------|
| `returnAllPiecesToBox()` | 「全ての駒を駒箱へ」（`actionReturnAllPiecesToStand`） | `PositionEditRules::clear()` を呼ぶ |
| `setHiratePosition()` | 「平手初期配置」（`actionSetHiratePosition`） | 平手のSFEN（`SfenUtils::hirateSfen()`）を盤に設定し、手番を先手にする |
| `setTsumePosition()` | 「詰将棋初期配置」（`actionSetTsumePosition`） | 詰将棋の見本のSFENを盤に設定し、手番を先手にする |
| `toggleSideToMove()` | 「手番切替」（`actionChangeTurn`） | 配置はそのままで、先手 ⇔ 後手をトグル |

どれも編集中でなければ何もしない。メニューの項目は `BoardModule::wireMenuActions()` がつなぐ。

#### PositionEditRules — 局面編集の規則

**ソース**: `src/board/positioneditrules.h/.cpp`

局面編集の操作を、局面（`Position`）を変える関数として持つ。盤（`ShogiBoard`）は局面の包みと知らせだけで、編集の規則を持たない。

| 関数 | 内容 |
|------|------|
| `moved(position, from, to, pieceBoxSide)` | 盤・駒台・駒箱の間で駒を動かした局面（置けない形は `nullopt`。取った駒は取った側の持ち駒、行き所のない段の歩・香・桂は成駒） |
| `apply(board, from, to, pieceBoxSide)` | `moved` の局面を盤に渡す（`replacePosition()`） |
| `cyclePiece(board, square)` | 右クリックの成・不成・先後の巡回（先手の生駒 → 成駒 → 後手の生駒 → 成駒。行き所のない段・二歩になる形は飛ばす）の局面を盤に渡す |
| `clear(board)` | 盤上・両駒台を空にする（全駒が駒箱に戻る。手番と手数は残す。全部の駒が動くので `setPosition()`） |

置ける形かの判定（玉を持ち駒にしない・二歩でない・味方の駒の上でない・駒台に駒がある・玉を取らない）と、巡回・空にした局面を作る関数は .cpp の中だけに置く（外から呼ぶ所が無い）。

二歩の判定は移動と巡回で同じ関数（同じ筋の同じ側の歩を数える）を使う。表示の座標（駒台は筋10・11、駒箱は筋12）の駒は `BoardCoordinates::pieceAt()`・`isAvailable()` で読む。

#### applyEditMove() — 編集中の着手適用

局面編集中に盤で指した手は、`BoardMoveController::playMove()` から渡される。

```cpp
bool applyEditMove(from, to):
  1. PositionEditRules::apply(*view->board(), from, to, pieceBoxSide()) で駒を移動（駒箱の先後は自分が持つ）
     （玉を持ち駒にする・二歩・味方の駒の上・駒台に無い駒・玉を取る形は断る。行き所のない段の歩・香・桂は
      PieceRules::isDeadSquare で成駒にする。次の局面を PositionEditRules::moved() で作り、
      ShogiBoard::replacePosition() で変わった所だけを知らせる）
  2. view->endDrag() でドラッグ状態を解除
  3. board->onMoveApplied() でハイライトを更新
  （盤・駒台・駒箱の変化は ShogiBoard の通知で変わった所だけ描き直される）
```

#### cycleEditPiece() — 編集中の右クリック

局面編集中の右クリックは、盤の操作から行き先の `BoardMoveController::cycle()` を通って渡される（局面編集の盤の変更は、駒の移動も右クリックもこのクラスを通る）。編集中なら `PositionEditRules::cyclePiece(*view->board(), square)` で駒を巡らせる（駒が無い・盤外（駒台・駒箱）・編集中でなければ何もせず false）。

### 13.7 ImageExportController と ImageFileWriter — 盤面画像のコピーと保存

**ソース**: `src/ui/controllers/imageexportcontroller.h/.cpp`, `src/style/imagefilewriter.h/.cpp`

盤・評価値グラフの画像をクリップボードまたはファイルに保存する。メニューの「盤面の画像」「評価値グラフの画像」は `ImageExportController` のスロット（`copyBoardToClipboard()`・`copyEvalGraphToClipboard()`・`saveBoardImage()`・`saveEvalGraphImage()`）が受け、部品を選んで static 関数 `copyToClipboard()`・`saveImage()` に渡す。画像をファイルに書く手順（形式の名前の正規化・JPEG/WebP の品質・エラーの文）は、style 層の名前空間 `ImageFileWriter` に1つだけあり、決まった場所への PNG の保存（`ScreenshotService`）と CLI の盤面画像（`BoardImageRenderer`）も使う。

#### copyToClipboard()

```cpp
static void copyToClipboard(QWidget* widget);
```

`widget->grab()` で `QPixmap` を取得し、`QApplication::clipboard()->setPixmap()` でクリップボードにコピーする。

#### saveImage()

```cpp
static void saveImage(QWidget* parent, QWidget* widget,
                      const QString& baseName = QStringLiteral("ShogiBoard"));
```

処理フロー:

1. `ImageFileWriter::supportedFormats()` で書き出せる形式を集める（無ければ `NotificationPresenter::critical` で知らせる）
2. PNG/TIFF/JPEG/WebP/BMP 等から、書き出せる形式（`ImageFileWriter::isFormatAvailable()`）のフィルタリストを作る
3. `QFileDialog::getSaveFileName()` でファイル名を取得（デフォルト名: `<baseName>_yyyyMMdd_HHmmss.png`。`baseName` の既定は `ShogiBoard`）
4. 拡張子から形式を決定（`ImageFileWriter::normalizeFormat()`）
5. `ImageFileWriter::write()` で画像を保存（JPEG/WebP は品質95。失敗したら `QImageWriter` のエラー文を出す）

### 13.8 Position::sfenAfter — 局面に USI の1手を指す

**ソース**: `src/core/shogiposition.h/.cpp`（`Position` の static 関数。2026-12-06 までは名前空間 `SfenReplay` の `positionAfter()` だった）

局面に USI の1手を手番側の手として指した後の局面の SFEN を返す関数（`Position::sfenAfter(sfen, usiMove)`）。局面は値（`Position`）で持ち、合法手かどうかは確かめない。棋譜の読み込みと同じく、持ち駒の数が合わない駒打ちも指す（`Position::DropRule::Lenient`）。盤に依存しないので core 層に置いている。

棋譜の読み込みはこの関数を使わず、各形式のパーサが `KifLineBuilder`（8.11）で手を指しながら手順を組み立てる。

#### sfenAfter() — USI手の適用

```
sfenAfter(sfen, usiMove):
  Position::fromSfen() で局面を、UsiMove::parse() で手を読めなければ空
  Position::apply(move, DropRule::Lenient) で手番側の手として指す
  通常手（"7g7f" / "2b3c+"形式）:
    移動元が空なら空。取った駒を持ち駒に加え、手番を渡して手数を1つ進める
  駒打ち（"P*5e"形式）:
    1. 持ち駒があれば1枚減らす（無くても打つ）
    2. 打つマスに駒があっても、打った駒で置き換える
    3. 手番を相手に渡し、手数を1つ進める
  指した後の局面の SFEN を返す
```

#### 座標変換

座標は `UsiMove`・`BoardSquare`（筋・段とも1始まり）で扱い、盤の配列との変換は `Position` が行う。

#### 使う所

| 関数 | 用途 |
|---------|------|
| `Position::sfenAfter(sfen, usiMove)` | 局面から1手指した後の局面（指せなければ空）。定跡手のダイアログ（`JosekiMoveDialog`）・定跡ウィンドウの表（`JosekiTableModel`）・候補手の矢印（`CandidateArrowPresenter`）・エンジンの最善手の後の局面（`UsiModelBinding`）に使う |

テストが手順の局面列や指し手列を作るときは、`tests/test_replay.h` の `TestReplay::buildSfenRecord(initialSfen, usiMoves, hasTerminal)`（開始局面と各手の後の局面の列。`hasTerminal` が `true` のとき終局の行のために最後の局面を複製する）と `TestReplay::buildGameMoves(initialSfen, usiMoves)`（各手の `ShogiMove` の列）を使う。どちらも `Position` で手を順に指すテスト用の関数で、本体には無い。

### 13.9 棋譜ナビゲーションとboard層の協調

ナビゲーションと盤面操作は独立した層だが、以下の箇所で協調する。

| 協調ポイント | 関与クラス | 内容 |
|-------------|-----------|------|
| 盤面とハイライトの同期 | KifuNavigationController → KifuNavigationState → `BoardModule::syncToCurrentNode()` | `KifuNavigationState::changed()` を受けて盤を表示中の局面に合わせ、直前手のハイライト（`BoardInteractionController::showMoveHighlights()`）を更新する |
| 棋譜欄の行変更 | RecordPane::mainRowChanged → KifuNavigationController::selectRecordRow | 行の選択を表示中の手の移動に変え、ボタン操作と同じ経路で更新する |
| 局面編集↔通常モード切替 | PositionEditSession → AppActivityState → BoardMoveController → BoardInteractionController | 編集中かは動作状態だけで決まり、`BoardInteractionController` は行き先の `isEditing()` に聞く。動作状態が変わると、つまんでいた駒を戻す |
| 対局中の棋譜欄 | KifuDisplayPresenter | ライブ対局のセッションが動いている間は、棋譜欄に対局の最新の手までを出し、表示に合わせた行の選択変更を閲覧操作として扱わない |

<!-- chapter-13-end -->

---

<!-- chapter-14-start -->
## 第14章 MainWindowの役割と構造

### 14.1 設計思想: "MainWindow should stay lean"

CLAUDE.md に明記されているとおり、ShogiBoardQ の設計原則は **「MainWindow は痩せた状態を保つ」** ことである。部品の生成・配線・状態は合成ルートの `MainWindowComposer` が持ち、MainWindow は `.ui` の保持と、閉じるときの確認・終了処理だけを持つ。合成ルートの規則は [composition-root.md](composition-root.md) にまとめてある。

```
MainWindow（.ui・閉じるときの確認と終了処理）
  └─ MainWindowComposer（合成ルート）
       ├─ 6 ドメインモジュール  Record/Board/Match/Analysis/Joseki/Shell（起動時に全部作る）
       ├─ AppActivityState      部品どうしで共有する動作状態（1か所だけ）
       └─ compose()             モジュール生成 → 仕上げ・内部/メニュー配線 → モジュール間配線 → 初期表示
```

メニュー・盤・棋譜欄の操作は MainWindow を経由しない。各モジュールの `wireMenuActions()` が項目と処理する部品をつなぎ、複数の部品にまたがるものだけ `MainWindowActions` が受けて振り分ける（[14.6節](#146-操作の受け口mainwindowactions)）。

`mainwindow.cpp` は約 45 行で、コンストラクタで合成ルートを作って `compose()` を呼ぶだけである。

```cpp
// src/app/mainwindow.cpp
MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , ui(std::make_unique<Ui::MainWindow>())
    , m_composer(std::make_unique<MainWindowComposer>(*this, *ui))
{
    m_composer->compose();
}
```

---

### 14.2 部品と状態の置き場

MainWindow のメンバは `ui`・`m_composer`・`m_skipCloseConfirmation`（自動化 API からの終了で確認を出さない）の3つだけである。部品と動作状態は `MainWindowComposer` が持ち、`composer().record()`・`composer().match()` 等のモジュールアクセサと `composer().activity()` で読める（テストと自動化 API が使う）。

#### AppActivityState — 動作状態

`AppActivityState`（`src/common/appactivitystate.h`）は、部品どうしで共有する動作状態（`Idle`・`DuringGame`・`DuringAnalysis`・`DuringCsaGame`・`DuringTsumeSearch`・`DuringConsideration`・`DuringPositionEdit`・`DuringCsaConnection`・`DuringP2pConnection`・`DuringP2pGame`）の唯一の置き場である。共有の土台 `AppCoreServices` が値メンバに持ち、部品は組み立て時に `AppActivityState*` を受け取って使うときに読む。部品のメンバに状態のコピーを持たない。

状態を変えられるのは、`begin(動作, 持ち主)` が返す move-only の `ActivityLease` を持つ部品だけである。リースを手放す（`reset()`・破棄）と `Idle` に戻るが、別の部品が別の動作を始めた後は何もしない。取り上げられた前の持ち主には `revoked(owner)` が次のイベントループで届く（エンジンの枠の `EngineLease`・`engineRevoked` と同じ形）。値が変わると `changed()` を出す。

棋譜に付く状態（対局情報・最後に始めた対局の対局者・持ち時間と開始・終了の日時・上書き保存先・未保存かどうか）は棋譜の文書 `KifuDocument`（8.5節）が持つ。文書を置き換える操作（新規・読み込み）で一緒に消えるので、前の対局者や保存先が次の棋譜に残らない。対局者を表示するのはローカル対局中（`DuringGame`）だけである（検討・解析・通信対局のエンジンは対局者ではない）。

開始局面・表示中の局面・表示中の手数は `AppActivityState` に持たない。棋譜の正本は分岐ツリー（`KifuBranchTree`）で、表示中の手は `KifuNavigationState`（`currentNode()`・`currentPly()`・`currentSfen()`）が持つ。対局中の手順は司令塔（`MatchCoordinator::record()`、`RecordLine`）が持つ。手番は `ShogiBoard` だけが持つ。盤の手前に表示している側は `ShogiView::flipMode()` から求める。

#### 共有の土台と 6 つのドメインモジュール（`src/app/modules/`）

`MainWindowComposer` は起動時に作る部品を、共有の土台 `AppCoreServices` と 6 つのドメインモジュール（`RecordModule`・`BoardModule`・`MatchModule`・`AnalysisModule`・`JosekiModule`・`ShellModule`）に分けて `std::unique_ptr` で所有する。モジュールは単一のコンストラクタで部品を作り終え、非ウィジェットの部品を依存の低い順に `std::unique_ptr` で宣言して、C++ の逆順破棄（LIFO）で安全に解放する。ウィジェット・ドックの中身は `MainWindow`（またはドック）を親にする。

| 置き場 | 主な所有部品 |
|---------|-----------|
| `AppCoreServices`（複数のモジュールが使う、画面に依存しない部品） | `AppActivityState`・`PendingDocumentEditors`・`EngineSlots`・`KifuDocument`・`KifuNavigationState`・`LiveGameSession`・`GameBoard`・`ShogiClock`・`JosekiBookSession`・`MatchCoordinator`・`ConsecutiveGameSeries`・`CsaGameCoordinator`・`P2pGameCoordinator`（P2P 有効ビルド）・`GameChannels`・`OperationPolicy` |
| `RecordModule`（棋譜の表示と操作・ファイル） | `KifuRecordListModel`・`KifuBranchListModel`・`RecordPane`・`CommentEditorPanel`・`BranchTreeView`・`GameInfoPane`・`KifuDisplayPresenter`・`CommentController`・`KifuLoader`・`KifuNavigationController`・`BranchTreeEditController`・`KifuFileController`・`KifuClipboardController` |
| `BoardModule`（盤・時計の表示・盤の操作・矢印の切り替え・音） | `ShogiView`・`TimeDisplayPresenter`・`MainWindowAppearanceController`・`BoardInteractionController`・`BoardArrowActions`・`PieceSoundPlayer`・`ByoyomiSoundPlayer`・`PositionEditSession`・`BoardMoveController`・`PlayerInfoPresenter`・`BoardSyncController` |
| `AnalysisModule`（検討・棋譜解析・詰み探索・思考・評価値グラフ・通信ログ） | `ThinkingPanel`・`ConsiderationPanel`・`UsiLogPanel`・`CsaLogPanel`・`EvaluationChartWidget`・`AnalysisResultsPanel` とそのモデル・`AnalysisSession`・`KifuAnalysisSession`・`EvaluationGraphPresenter`・`EngineDisplayPresenter`・`PvBoardController`・`PvVariationController`・`ConsiderationUiController`・`KifuAnalysisController`・`KifuAnalysisCommentController`・`UsiCommandController`・`TsumeSearchUiController` |
| `MatchModule`（対局の画面の操作と棋譜の受け手） | `SessionResetCoordinator`・`MatchRecordSession`・`MatchCommandController`・`LocalGameUiController`・`CsaGameUiController`・`P2pGameUiController`（P2P 有効ビルド） |
| `JosekiModule`（定跡・定跡学習） | `JosekiWindowController`・`JosekiTreeWindowController`・`JosekiRegistrationController`・`JosekiStudyUiController`・`JosekiOpeningPresenter` |
| `ShellModule`（ドック・メニュー・規則・知らせ・自動化） | `NotificationPresenter`・`MenuWindowController`・`DockRegistry`（13 個のドック）・`DockLayoutManager`・`UiStatePolicyManager`・`LanguageController`・`DialogLauncher`・`ImageExportController`・`SettingsResetController`・`CandidateArrowPresenter`・`MainWindowActions`・`AutomationServer`（`--automation` 指定時のみ） |

起動時に作らないのは `AutomationServer`（`--automation` 指定時だけ）だけである。CSA 通信対局の司令塔 `CsaGameCoordinator` も、ほかの部品と同じく起動時に作る（接続は対局を始めるときに行う）。

---

### 14.3 依存の渡し方

`MainWindowComposer` は部品を依存する部品より後に作り、依存はコンストラクタの `Deps` で渡す。共通の規則は [4.2節](#42-合成ルートでの組み立て) を参照。

- **依存はポインタで渡す**: 部品は `Deps` 構造体で、ほかの部品のポインタを受け取る。たとえば `LocalGameUiController::Deps` は `match`・`recordSession`・`consecutive`・`reset`・`navState`・`liveSession`・`document` などをポインタで持つ。生成前の部品を指すための `std::function<X*()>` のゲッターは使わない。
- **状態は AppActivityState を指す**: 動作状態を使う部品は `&core.activity()`（`AppActivityState*`）を受け取り（`AutomationContext`・`MatchCoordinator`・`GameChannels`・`AnalysisSession`・`UiStatePolicyManager`・`OperationPolicy`・`BoardMoveController`・`CsaGameUiController` など）、使うときに読む。棋譜に付く状態（対局者・上書き保存先・対局情報）を使う部品は棋譜の文書 `KifuDocument*` を受け取る（`MatchRecordSession`・`LocalGameUiController`・`KifuFileController`・`PlayerInfoPresenter`・`PvBoardController`・`KifuAnalysisController`・`MatchCoordinator`・`AutomationContext` など。読むだけの部品は `const`）。
- **作った後に渡すもの**: 3つの司令塔（`MatchCoordinator`・`CsaGameCoordinator`・`P2pGameCoordinator`）は棋譜の受け手の `MatchRecordSession` より先に作るので、受け手だけ `MatchModule` のコンストラクタで `GameChannels::setRecordSinkAll()` によって渡す。ほかに、`KifuNavigationController` はコンストラクタの `Guards`（移ってよい状態か `OperationPolicy::canBrowseRecord()` と、未更新のコメントの確認 `CommentController::confirmLeaveEditingMove()`）で、できあがった部品の関数を受け取る（成りの選び方は盤の操作 `BoardInteractionController` を作るときに渡す）。合成ルートは判断を持たず、部品の関数を結ぶだけにする。盤の操作の行き先（`BoardInteractionController::setInputRoute()`）は、`BoardMoveController` が自分のコンストラクタで自分を渡す。
- **`std::function` はフックだけ**: 上位へ問い合わせ・操作を委ねるフック（未確定の編集の確定 `PendingDocumentEditors::add()` の `commit`・`hasPending`、棋譜を移る前の確認 `KifuNavigationController::Guards` など）と、層の境界をまたぐ関数（`AutomationContext` のお気に入りの取得・設定）にだけ使う。対局の文脈（人間が指すか・再開できるか）は関数で渡さず、`OperationPolicy` が `GameChannels` から読んで `AppCapabilities::Context` にする（`UiStatePolicyManager::Deps::policy`・`JosekiWindowController::Deps::operationPolicy`）。司令塔（`MatchCoordinator`）はフックを持たず、シグナルと棋譜の受け手（`MatchRecordSink`）で上位に知らせる（[4.3節](#43-シグナルと-stdfunction-コールバック)）。

二重ポインタ（`T**`）で相手の変数に書き込む形は使わない。結果を使う部品があるダイアログ（CSA 通信対局の接続ダイアログ、局面集ビューア）は、その部品（`CsaGameUiController`・`KifuFileController`）が開いて持つ。

「新規」・対局開始前・局面編集・棋譜読み込み前の、棋譜とモデルの消去は `SessionResetCoordinator` が行う。「新規」（`MainWindowActions::startNewRecord()`）も、検討・対局・エンジンを止めてから、このコーディネータで平手の開始局面だけの棋譜にする。

`tst_service_initialization` は本体の MainWindow を使い、部品が1回だけ作られてシグナルが重複してつながらないこと、司令塔・エンジンの枠・検討のセッションが1つだけであることなどを確かめる。

### 14.4 起動の手順

`MainWindowComposer::compose()` が次の順に呼ぶ。この順序を崩すと null 参照や初期表示の不整合が起きやすい。

```
MainWindow::MainWindow()
 ├─ m_composer = MainWindowComposer(*this, *ui)
 └─ m_composer->compose()
     ├─ m_ui.setupUi(&m_window)、MainWindowActionPolicy::apply(m_ui)、setDockNestingEnabled(true)
     │
     │  1) 生成 buildModules()。各コンストラクタが部品を作り終える
     ├─ AppCoreServices       // エンジンの枠・棋譜の文書・対局の盤と時計・定跡のセッション・3つの司令塔・GameChannels・OperationPolicy
     ├─ RecordModule          // 棋譜のモデルとパネル、棋譜の移動・編集・読み込み・保存
     ├─ BoardModule           // 盤のビュー、盤の操作、局面編集、駒音と秒読み、対局者名と時計の表示
     ├─ AnalysisModule        // 検討・棋譜解析のセッションとパネル、エンジンの表示、評価値グラフ
     ├─ MatchModule           // MatchRecordSession（setRecordSinkAll）、対局の画面の処理
     ├─ JosekiModule          // 定跡ウィンドウ・定跡ツリー・定跡学習
     ├─ ShellModule           // メニューウィンドウ、ドックの生成と配置、UI 状態ポリシー、言語、ダイアログ
     ├─ attachDocks() / attachResultsDock()   // できたドックを、出し入れする部品へ渡す
     │
     │  2) 接続 wireModules()
     ├─ 各モジュールの wireInternal(statusbar など)
     ├─ 各モジュールの wireMenuActions(m_ui)
     ├─ wireUiPolicyProjections()   // 動作状態ごとのパネルのボタンの有効・無効
     ├─ wireCrossModule()           // モジュールをまたぐ接続
     │
     │  3) 初期表示
     ├─ RecordModule::initializeDisplay()
     └─ ShellModule::finalizeUi(m_window)   // ウィンドウの大きさとドックの配置の復元など
```

**司令塔（MatchCoordinator）の生成と接続**: 司令塔は `AppCoreServices` のコンストラクタで、エンジンの枠（`EngineSlots`）を作った後に `MatchCoordinator::Deps`（`gameBoard`・`clock`・`activity`・`engines`）を渡して1回だけ作る。検討・詰み探索の `AnalysisSession`、棋譜解析の `KifuAnalysisSession`、通信対局の `CsaGameCoordinator`、P2P対局の `P2pGameCoordinator` も同じエンジンの枠を受け取る。3つの司令塔の窓口（`LocalGameChannel`・`CsaGameChannel`・`P2pGameChannel`）は、同じところで `GameChannels` にまとめる。

- `MatchModule` のコンストラクタが `GameChannels::setRecordSinkAll()` で3つの司令塔に棋譜の受け手（`MatchRecordSession`）を渡す。`MatchModule::wireInternal()` が司令塔の終局 `gameEnded`・`gameOverMessage`・`gameEndProcessed`、中断 `gameInterrupted`、連続対局 `nextGameReady` を `LocalGameUiController` へつなぎ、`wireCrossModule()` が評価値 `GameChannels::engineMovePlayed`・自分のエンジン `matchEngineStarted`、待った `movesUndone`、再開できるか `resumeAvailabilityChanged`、CSA の通信ログをつなぐ。時計の表示は `TimeDisplayPresenter` が `ShogiClock::timeUpdated` を自分でつなぐ。盤の手はシグナルではなく、`BoardMoveController` が作るときに受け取る窓口の組（`BoardMoveController::Deps::channels`）の今の窓口（`GameChannels::active()`）へ渡す。通信対局の棋譜はシグナルではなく司令塔が受け手に書き、動作状態も司令塔が持つので、接続の順に頼らない。
- 終局の知らせは、終局の行の追記（`MatchRecordSink::appendRecord()`）→ 棋譜の確定（`MatchRecordSink::finishRecord()`：ライブ対局のセッションの確定・終局時刻の記録・棋譜の自動保存）→ アイドルへの遷移 → `gameEnded`（`LocalGameUiController::onGameEnded()`。中断なら連続対局をやめる）→ `gameEndProcessed`（結果の帯と、連続対局の次局）の順に出る。
- `tests/tst_wiring_contracts.cpp` は本体の部品で、対局の開始と終局が実際の受け手に届くこと（UI 状態・対局者・時計・棋譜の行）と、着手と待ったで司令塔の手順・棋譜・表示中の局面がそろうことを確かめる。

起動時に対局は始めない。`finalizeUi()` が初期局面・対局者名・手番を表示する。

**終了**: `MainWindow::closeEvent()` が `MainWindowComposer::confirmClose()`（未保存の棋譜・定跡の確認）を呼び、閉じるときに `shutdown()` でウィンドウ・盤・ドックの設定を保存してエンジンを止める。`shutdown()` は2回目以降は何もしない（デストラクタからも呼ばれる）。

---

### 14.5 委譲先クラスの詳細

#### 14.5.1 AutomationServer（自動化 API）

**ファイル**: `src/automation/automationserver.h/.cpp`、`src/app/mainwindowcomposer_automation.cpp`

`ShogiBoardQ --automation` で起動したときだけ、`MainWindowComposer::startAutomationServer()`（`MainWindow::startAutomationServer()` から呼ぶ）が作る（親は MainWindow）。`QLocalServer` で改行区切りの JSON-RPC 2.0 を待ち受け、局面・棋譜・UI の操作を外部から行えるようにする。MCP サーバー（`mcp/`）と GUI のテスト（`tests/gui/`）がこれを使う。

部品は `AutomationContext` に詰めて渡す（部品のポインタと、状態として `AppActivityState`・`KifuNavigationState`）。メソッドの実装（`automationcommands_*.cpp`。メソッド `x.y` は `automationcommands_x.cpp` に置き、登録の一覧は `automationcommands.cpp`）は MainWindow を知らない。

メソッドの引数は `AutomationMethodSpecs`（`src/headless/automationmethodspecs.h`）の表に、名前・型・必須・範囲・既定値・選択肢を `ParamSpec`（`src/headless/paramspec.h`）で1行ずつ宣言する。`AutomationDispatcher::handleRequest()` はメソッドを呼ぶ前に `ParamSpecs::validate()` で引数を検査し（知らない引数・必須の欠け・型・範囲・選択肢の誤りは `-32602`）、既定値を補った引数をメソッドに渡す。メソッドは補われた値を読むだけで、`AutomationParams`（`requireString`・`optionalInt`・`requireInt`）は範囲が画面の状態で決まる引数（表の行・列など）にだけ使う。CLI の引数も同じ部品の表 `CliCommandSpecs`（`src/cli/clicommandspecs.h`）で宣言し、`shogiboardq-cli describe` が両方の表を JSON Schema として出す。MCP サーバーのツールのスキーマがこの表と一致することは `mcp/tests/test_param_specs.py` が検査する。引数を足すときは表に1行足し、MCP のツール（`mcp/shogiboardq_mcp/tooldefs.py`）のスキーマも合わせる。設計は [MCP サーバーの設計](mcp-server.md) を参照。外部からアプリを操作するときは、この自動化 API を使う。

エラーの分類は `ErrorKind`（`src/headless/errorkinds.h`）の表1つで決める。メソッドは `AutomationError(ErrorKind, message, hint)` を投げ、`AutomationDispatcher::makeError()` が `error.code` に分類の JSON-RPC のコード（`ErrorKinds::rpcCode()`）、`error.data.slug` に分類の語（`ErrorKinds::slug()`）を入れる。CLI の失敗（`CliOutput::fail(ErrorKind, message)`・`failEvent()`）も同じ語を `code` に書くので、同じ失敗はどの経路でも同じ語になる（既存ファイルへの書き込みは `file_exists`、引数の誤りは `invalid_argument`、知らないメソッド・コマンドは `unknown_operation`、棋譜が読めないときは `parse_error`）。`shogiboardq-cli environment` は既定のソケット（`AutomationEndpoint::defaultSocketPath()`）・エンドポイントファイル（`endpointFilePath()`）・設定ファイルの場所、1メッセージの上限（`AutomationEndpoint::kMaxMessageBytes`）と分類の表（`ErrorKinds::toJson()`）を出し、MCP サーバーはこれを読んで値を写さない。分類の一覧は [MCP サーバーの設計](mcp-server.md#エラーの分類) を参照。

応答の後に行う UI 操作（`board.click`・`dialog.clickButton`・`action.trigger`・`dialog.close`・`widget.showDock`・`widget.click`・`widget.setValue`・`widget.clickCell`・`widget.editCell`・`dock.configure`・`menu.select`・`branch.click`）は、`AutomationInteractions::queue(QueuedInteraction{target, check, perform}, response)`（`src/automation/automationinteractions.h`）で予約する。モーダルダイアログを開く操作でも応答を返せるよう、操作は応答を書いた後のイベントループで行う。`check` は予約の時点（`queue()` が走らせ、失敗すれば予約せずにエラーの応答）と実行の直前（対象が隠れた・無効になった・別のダイアログに遮られたなど）の2回走り（メソッドは同じ検査を予約の前に書かない）、`perform` が投げた `AutomationError` も含めて結果を記録する（実行時の失敗は握りつぶさない）。応答には `"queued": true` と操作の番号 `"interaction"` が付き、`ui.interaction {id}` で状態（`pending`・`running`（開いたモーダルダイアログが閉じるまで）・`done`・`failed`（`error` に `code`・`message`・`data.slug`）・`cancelled`（実行前に対象が消えた））を引ける。記録は新しいものから `kHistoryLimit`（256）件まで残す。`app.quit` だけはこの仕組みを使わず、`AutomationDeferredCall` で応答の後に終了する。マウス入力は `AutomationInput::sendClick()`・`sendDrag()`（`automationinput.h`）の2つで送り（盤・表のセル・分岐ツリー・ドックのタイトルバー）、部品の読み（`widget.text`）と書き（`widget.setValue`）は型ごとのアダプタの表 `AutomationWidgetAdapters::describe()`・`writer()`（`automationwidgetadapters.h`）で行う（型を足すときは表に1行足す）。MCP サーバーの `AppClient.call_queued()` はこの番号で操作の実行を待つ（[MCP サーバーの設計](mcp-server.md)）。

#### 14.5.2 DockRegistry（ドックの作成）

**ファイル**: `src/ui/docks/dockregistry.h/.cpp`、`src/app/modules/shellmodule.cpp`（`createDocks()`）

13 個のドック（棋譜、対局情報、思考、検討、USI 通信ログ、CSA 通信ログ、棋譜コメント、分岐ツリー、評価値グラフ、メニュー、定跡、定跡ツリー、棋譜解析）の名前・規定の配置・状態の保存は `DockRegistry` の表で決まる（表の中身は 10.5 節の「DockRegistry — ドックの表」）。ドックの中身（`RecordPane`・`ThinkingPanel`・`ConsiderationPanel`・`UsiLogPanel`・`CsaLogPanel`・`CommentEditorPanel`・`BranchTreeView`・`AnalysisResultsPanel` など）は、どれもコンストラクタで部品を作りきる `QWidget` で、先に作ったモジュールが持つ。メニューウィンドウと定跡ウィンドウも、`MenuWindowController`・`JosekiWindowController` がコンストラクタで作る。`DockRegistry::createAll()` はパネルそのものをドックに入れるだけである。棋譜解析の結果のドックを解析の開始時に出すのは `KifuAnalysisController` である。

`ShellModule` のコンストラクタが呼ぶ `createDocks()` は、中身の部品を `DockId` の順に `DockRegistry::Contents` に詰めて渡すだけである。

```cpp
// src/app/modules/shellmodule.cpp（createDocks、抜粋）
DockRegistry::Contents contents{};
using Id = DockRegistry::DockId;
put(Id::Record, record.recordPane());
put(Id::GameInfo, record.gameInfoPane());
// ...
put(Id::Joseki, joseki.windowController()->josekiWindow());
put(Id::JosekiTree, joseki.treeController()->treeWindow());
put(Id::AnalysisResults, analysis.analysisResults());

m_dockRegistry = std::make_unique<DockRegistry>(&window, ui.Display);
m_dockRegistry->createAll(contents);
m_menuWindowController->attachDock(m_dockRegistry->dock(Id::Menu));
// 保存したレイアウトの一覧のメニューは、作るときに渡す
m_dockLayoutManager = std::make_unique<DockLayoutManager>(&window, m_dockRegistry.get(), ui.menuSavedLayouts);
```

ドックを使う部品には1つずつ渡す。メニューウィンドウは `MenuWindowController::attachDock()`、定跡ウィンドウと定跡ツリーは `JosekiModule::attachDocks()`、棋譜解析の結果は `AnalysisModule::attachResultsDock()` で受け取る（後の2つは `buildModules()` の最後で渡す）。

#### 14.5.3 CommentController

**ファイル**: `src/ui/controllers/commentcontroller.h/.cpp`

表示中の手のコメント・しおりの表示と編集を MainWindow から分離したクラス。コメント・しおりの正本は分岐ツリーのノードで、書き込みは棋譜の文書 `KifuDocument`（`setComment()`・`setBookmark()`。`CommentController::Deps::document`）を通す（未保存の判定と通知のため）。

**提供機能**:
- `showCurrentComment()` — `KifuNavigationState::changed()` を受けて、表示中の手のコメントをコメント欄（`CommentEditorPanel`）に出す
- `onCommentUpdated()` — コメント欄の「コメント更新」を表示中のノードに書く
- `onBookmarkEditRequested()` — 棋譜欄の「しおり」ボタンで、表示中の手のしおりを編集する
- `confirmLeaveEditingMove()` — 別の手へ移る前に、未更新のコメントをどうするか尋ねる（合成ルートが `KifuNavigationController` の `Guards::leaveGuards` に入れる）。確認は棋譜・定跡と同じ `UnsavedChangesPrompt`（保存・破棄・キャンセル）で、保存は書いていた手に確定し（`CommentEditorPanel::commitPendingComment()`）、破棄は捨てる（`discardPendingComment()`）。コメント欄は未更新か（`hasUnsavedComment()`）を返し、確定・破棄を受けるだけで、確認は出さない

編集する手は、`Deps::navState` の表示中の手（`KifuNavigationState`）から決める。表示中の手が同じまま棋譜に手が足された・並べ替えられたときの知らせでは、書きかけの本文があればコメント欄を描き直さない（`onNavigationChanged()`）。

---

### 14.6 操作の受け口（MainWindowActions）

MainWindow はスロットを持たない。メニュー・盤・棋譜欄の操作は、処理する部品のスロットへ直接つなぐ。メニュー・ツールバーの項目のつなぎ込みは、部品を持つモジュールの `wireMenuActions()` が起動時に1回だけ行う（例外は、言語・指し手の表記の排他の組（`LanguageController`）と、保存したレイアウトの一覧（`DockLayoutManager`）と、「盤に定跡手を表示」（`BoardArrowActions`）だけ）。たとえば待ったは `LocalGameUiController` のスロットへ、投了は `MatchCommandController` のスロットへ、棋譜の保存は `KifuFileController` へ、ダイアログの表示は `DialogLauncher` へ直接つなぐ。

1つの部品では完結しないものだけ、`MainWindowActions`（`src/ui/controllers/mainwindowactions.h`）のスロットが受ける。部品は `MainWindowActions::Deps` でポインタとして受け取る（すべて非所有）。

| スロット | 接続元 | 処理 |
|---------|--------|------|
| `resetToInitialState()` | メニュー「新規」 | 未保存の棋譜を確認 → `startNewRecord()` |
| `startNewRecord()` | 「新規」・テスト | 検討・詰み探索を止め（`AnalysisSession::stop()`）、対局の後始末（`MatchCommandController::abandonChannels()` で通信対局・P2P対局を含む全窓口を、`LocalGameUiController::abandonLocalGame()` で終局の状態・連続対局・中断した対局を）、対局・棋譜解析のエンジンを止め（`EngineSlots::destroyEngines()`）、平手の開始局面だけの棋譜にする（`SessionResetCoordinator::resetToNewRecord()`） |
| `beginPositionEditing()` | メニュー「局面編集の開始」 | 未保存の棋譜を確認し、中断した対局を破棄（`LocalGameUiController::discardInterruptedGame()`） → `PositionEditSession::begin()` |
| `resetRecordForEditedPosition(sfen)` | `PositionEditSession::editingStarted` / `editingFinished` | シグナルで渡された局面を開始局面とする棋譜に作り直す（`SessionResetCoordinator`） |
| `requestQuit()` | メニュー「終了」 | ウィンドウを閉じる（確認は `MainWindow::closeEvent()`）。閉じられたらアプリを終了する |

盤上で指した手は `BoardMoveController`（`src/ui/controllers/`）が受ける。`BoardInteractionController` の行き先（`BoardInputRoute`）として `submit()` で受け、`AppActivityState` を見て次のように振り分ける。

- 局面編集中: 駒の配置を変える（`PositionEditSession::applyEditMove()`）
- 待機中: 表示中の手の次の手（変化）として棋譜に記録する（`BranchTreeEditController`）
- 対局中（ローカル・通信・P2P）で人間の手番: 対局中の窓口（`GameChannel::playMove()`）に渡す。ローカル対局は司令塔（`MatchCoordinator::playHumanMove()`）が合法手を確かめて指し、通信対局は `CsaGameCoordinator::sendHumanMove()` がサーバーへ、P2P対局は `P2pGameCoordinator::playMove()` が相手へ送る

人間が盤で操作できる手番かの判定は `OperationPolicy::isHumanTurnNow()`（対局していなければ、変化の入力を受け付けるか）で、`BoardMoveController::acceptsInput()`（局面編集中は判定を使わずに受け付ける）と定跡ウィンドウが使う。盤面クリックは `UiStatePolicyManager` の表に含めない。矢印ボタンなどの有効・無効は `UiStatePolicyManager` が状態ごとに決める（[UI状態ポリシー](ui-state-policy.md)）。

---

### 14.7 MainWindow から切り出した責務

MainWindow は `.ui` の保持と閉じるときの処理だけを持ち、ロジックは専用クラスに置く。主な置き場は次のとおり。

| クラス | 責務 |
|-------------|---------------|
| `MainWindowComposer` | 部品の生成・シグナル接続・初期表示・終了処理 |
| 各ドメインモジュール | 部品の生成・所有と、モジュール内のシグナル・メニューの項目の接続（`wireInternal()`・`wireMenuActions()`） |
| `MainWindowActions` | 複数の部品にまたがる操作（新規・局面編集の開始・終了） |
| `AppActivityState` | 動作状態 |
| `MatchRecordSession` | 対局の棋譜の受け手（ローカル・通信・P2P対局の棋譜の追記・確定と自動保存） |
| `MatchCommandController` | 投了・中断・即指し・入玉宣言・「新規」の後始末を今の窓口へ送る |
| `LocalGameUiController` | ローカル対局の開始・待った・中断と再開・連続対局の次局・終局後の表示 |
| `CsaGameUiController` | CSA 通信対局の開始と、進行の画面への反映 |
| `SessionResetCoordinator` | 対局の開始前・新規・局面編集・棋譜の読み込み前に、棋譜と表示を作り直す |
| `DockRegistry` | ドックの表からの作成・規定の配置・状態の保存と復元（`DockLayoutManager` は名前付きレイアウト・起動時のレイアウト・固定） |
| `CommentController` | 表示中の手のコメント・しおりの表示と編集 |
| `ConsiderationUiController` | 検討タブの操作（開始・中止・エンジン変更・候補手の数）を検討のセッションへ伝える |
| `PlayerInfoPresenter` | 盤の対局者名の表示 |
| `EngineDisplayPresenter` | エンジンの表示（思考・検討・通信ログ・2つ目のエンジン欄・評価値グラフの系列名）とその消去 |
| `KifuNavigationController` / `KifuNavigationState` | 棋譜を移る操作と、表示中の手 |
| `KifuDisplayPresenter` / `BoardSyncController` | 表示中の手に合わせた棋譜欄・分岐ツリー・盤の表示 |
| `BoardMoveController` | 盤で指した手の振り分け |
| `KifuLoader` | 棋譜ファイル・貼り付け・局面の読み込みと分岐ツリーの作り直し |

#### 設計の方針

1. **ラッパーメソッドを置かない**: MainWindow が単にメソッド呼び出しを中継するだけのラッパーは作らず、`connect()` を担当のクラスへ直接つなぐ
2. **デッドコードを残さない**: どのシグナルにも接続されておらず、直接呼び出しもないスロットは削除する
3. **起動時に全部作る**: 遅延生成（`ensure*()`）は使わず、合成ルートが全部品を作ってからポインタで結ぶ。`tst_structural_kpi` の `appLayerHasNoLazyEnsure` が app 層に `ensure*` が戻らないことを確かめる
4. **状態は1か所**: 状態のコピーを持たず、動作状態は `AppActivityState`、対局者は司令塔の `MatchStartOptions::players`（開始時に `MatchRecordSession::beginRecordFrom()` が `KifuDocument::beginMatch()` で棋譜の文書に記録する）、上書き保存先と対局情報は `KifuDocument`、表示中の手は `KifuNavigationState`、手番は `ShogiBoard` だけを正とする
5. **状態表による UI の有効・無効**: 動作状態ごとのメニュー・ボタンの有効・無効は `UiStatePolicyManager` の状態表に置く

<!-- chapter-14-end -->

---

<!-- chapter-15-start -->
## 第15章 機能フロー詳解

本章では、ShogiBoardQの主要な5つのユースケースについて、シーケンス図と解説を通じてデータと制御の流れを追う。各フローは実際のクラス名・メソッド名に対応しており、コードリーディングの導線として活用できる。

---

### 15.1 対局開始フロー

対局開始は、ユーザーがメニューから「対局」を選択し、ダイアログで設定を行ってから、盤面・時計・エンジンが初期化されるまでの一連の処理である。

```mermaid
sequenceDiagram
    participant User as ユーザー
    participant GS as LocalGameUiController
    participant SGD as StartGameDialog
    participant GSB as GameStartOptionsBuilder
    participant SRC as SessionResetCoordinator
    participant RS as MatchRecordSession
    participant DOC as KifuDocument
    participant MC as MatchCoordinator
    participant ST as Strategy
    participant SEAT as MatchEngineSeat
    participant USI as Usi

    User->>GS: メニュー「対局」選択<br/>（MatchModule::wireMenuActions() が startGameFromDialog() へ接続）
    GS->>SGD: ダイアログ表示
    User->>SGD: 対局設定を入力しOK
    SGD-->>GS: ダイアログ結果（StartGameDialogData）
    Note over GS: 表示中の手順（RecordLine）・表示中の手のノード<br/>・盤の手前の側を GameStartRequest に詰める
    GS->>GSB: plan(request, &error)
    Note over GSB: 開始する手順と局面を決めて玉の数を確かめ、<br/>GameStartPlan（MatchStartOptions・<br/>開始前の整え方）を作る
    GSB-->>GS: GameStartPlan
    GS->>GS: startGame(plan, beginSeries=true)
    GS->>RS: beginRecordFrom(plan.preparation, 対局者・持ち時間・自動保存)
    RS->>SRC: prepareGameStart(preparation)
    Note over SRC: ライブ対局を捨てて開始ノードから始め直す<br/>新しい棋譜なら文書の置き換えで表示が消える<br/>（現在局面から続けるときは評価値グラフを切り詰める）
    RS->>DOC: beginMatch(players, time, continuesRecord)
    Note over DOC: 対局者・持ち時間・開始日時を記録し、<br/>対局情報を作り直す（headerReset → 対局情報欄・盤の対局者名）
    Note over GS: 盤の対局者名は playersChanged を受けた PlayerInfoPresenter、<br/>エンジンの表示は EngineDisplayPresenter
    GS->>MC: start(MatchStartOptions)
    Note over MC: LiveMatchDriver::beginMatch(StartParams) で<br/>動作状態を DuringGame にし、盤を開始局面にし、<br/>時計に持ち時間を設定
    MC->>ST: 対局者の組で Strategy を作って start()
    ST->>SEAT: start(Params)（エンジンを使う対局）
    SEAT->>USI: EngineSlots::acquire() → startEngine()
    Note over USI: エンジンプロセス起動<br/>usi → usiok<br/>isready → readyok
    Note over GS: 時計の表示（TimeDisplayPresenter::showClock）
    GS->>MC: beginPlay()（時計の開始）
    MC->>ST: startInitialMoveIfNeeded()
    alt エンジンが先手の場合
        ST->>MC: requestEngineMove(side)（エンジンの初期化中なら MatchEngineSeat::initialized を待つ）
        MC->>SEAT: requestMove(position)（定跡を使う対局者で定跡手があれば requestBookMove）
        SEAT->>USI: requestMatchMove()（position + go）
    end
```

**主要クラスの役割:**

| クラス | 責務 |
|--------|------|
| `LocalGameUiController` | メニューの「対局」を受けてダイアログを出し、開始の手順（棋譜を整える → 棋譜の文書への対局の記録 → 対局 → 時計の表示 → 初手）を `startGame()` で順に行う（`src/app/`） |
| `StartGameDialog` | 対局者（人間・エンジン）・時間設定・開始局面のUI入力を収集し、`StartGameDialogData` として返す（`data()`）。先手・後手の欄は `PlayerSetupWidget`（`src/dialogs/`）・`TimeControlEditor`（`src/widgets/`） |
| `GameStartOptionsBuilder` | ダイアログの値と表示中の手順から `GameStartPlan` を作る。状態を持たず、共有状態には触れない（`src/game/`） |
| `SessionResetCoordinator` | 開始前の棋譜と表示の作り直し（`prepareGameStart()`。盤面・棋譜・評価値グラフ・エンジン表示など）（`src/app/`） |
| `MatchRecordSession` | 対局の棋譜の受け手。開始時に `beginRecordFrom()` で棋譜を整えて文書に対局を記録し、自動保存の指定を覚える（`src/ui/controllers/`） |
| `KifuDocument` | 対局者・持ち時間・開始日時を記録し、対局情報（対局日・開始日時・対局者・手合割・持ち時間）を作り直す（`beginMatch()`。`src/kifu/`） |
| `MatchCoordinator` | 対局進行の司令塔。対局の手順と対局者を持ち、対局者の組で Strategy を作る。盤・時計・棋譜・動作状態の共通の手順は値メンバの `LiveMatchDriver` に任せる |
| `MatchEngineSeat` | 対局で指すエンジン1台。枠のリース・持ち時間の出どころ・初期化と指し手の知らせ（`src/game/`） |
| `Usi` | USIプロトコル通信ファサード。エンジンプロセスの起動と初期化を実行 |

**補足:**
- `GameStartOptionsBuilder::plan()` は開始する手順（現在の局面から始めるなら、表示中の手順の表示中の手数まで）を決める。始められないときは理由を返し、`LocalGameUiController` が `NotificationPresenter::warning` で知らせる
- 対局ダイアログからの開始・連続対局の次局（`ConsecutiveGameSeries::nextGameReady` → `LocalGameUiController::startNextGame()`）は、どれも `LocalGameUiController::startGame()` を通る。中断した対局の再開は `LocalGameUiController::resumeInterruptedGame()` が中断の行を除いて棋譜を直前の手へ戻し、`MatchCoordinator::resumeInterruptedGame()` で中断した局面・時計に戻して `beginPlay()` で時計を動かす
- 盤・棋譜欄・手番の表示は、`LocalGameUiController` が個別に命じるのではなく、分岐ツリーと表示中の手が変わったときに各部品（`BoardSyncController`・`KifuDisplayPresenter` など）が自分で合わせる。メニュー・ボタンの有効/無効は動作状態（`AppActivityState`）の変化を `UiStatePolicyManager` が受けて切り替える
- `MatchCoordinator::start()` は `MatchStartOptions::players`（`MatchPlayers`）から Strategy を選ぶ。エンジン同士なら `EngineVsEngineStrategy`、片方がエンジンなら `HumanVsEngineStrategy`、人間同士なら `HumanVsHumanStrategy`（6.2 節）
- エンジン同士の対局では E1・E2 の枠に2つの `MatchEngineSeat`（それぞれ `Usi` を1つ持つ）を作り、交互に go/bestmove を繰り返す

---

### 15.2 指し手実行フロー

人間が盤面をクリックして駒を移動し、合法手判定・盤面更新・棋譜記録・エンジン応答までを含む一連の処理。

```mermaid
sequenceDiagram
    participant User as ユーザー
    participant SV as ShogiView
    participant BIC as BoardInteractionController
    participant BMC as BoardMoveController
    participant SGC as GameBoard
    participant MV as EngineMoveValidator
    participant SB as ShogiBoard
    participant MC as MatchCoordinator
    participant GS as MatchRecordSession
    participant BSP as BoardSyncController
    participant USI as MatchEngineSeat / Usi

    User->>SV: 盤面クリック（1回目: 駒選択）
    SV-->>BIC: clicked(マス) シグナル → onLeftClick()
    Note over SV: クリック位置は locationAt() で位置（BoardLocation。盤・駒台・駒箱）にする
    BIC->>BMC: acceptsInput()（BoardInputRoute）
    Note over BMC: 局面編集中か、OperationPolicy::isHumanTurnNow()
    BIC->>BIC: 駒を選び、ハイライトを出す
    Note over BIC: Selection の層に出す<br/>（設定により合法な移動先も LegalDestinations の層に表示）

    User->>SV: 盤面クリック（2回目: 移動先指定）
    SV-->>BIC: clicked(マス) シグナル → onLeftClick()
    BIC->>BMC: submit(from, to)（BoardInputRoute）→ playMove()
    Note over BMC: 動作状態（AppActivityState）で振り分ける。<br/>対局中なら、受け付けられる状態で<br/>手番が人間（MatchCoordinator::isHumanSide）か確かめる

    BMC->>BIC: moveFromClick()
    BIC->>MV: legalStatus()（盤・駒台・指し手）
    MV-->>BIC: 成り・不成それぞれの合法性

    alt 合法手の場合
        BIC-->>BMC: UsiMove（成り・不成も決まった手）
        BMC->>MC: playUsiMove() → LocalGameChannel::playMove() → playHumanMove(UsiMove)
        MC->>SGC: applyMove(UsiMove, 直前の手の移動先)
        SGC->>SB: replacePosition(指した後の局面)
        SB-->>SV: dataChanged / standChanged / turnChanged シグナル
        SV->>SV: 変わったマス・駒台を再描画
        SGC-->>MC: 指した手（RecordEntry）
        MC-->>BMC: Played
        BMC->>BIC: onMoveApplied(from, to, true)
        Note over BIC: LastMoveFrom・LastMoveTo の層に出す
        Note over MC: Strategy → completeHumanMove()<br/>LiveMatchDriver::commitLocalMove() が<br/>時計の確定と消費時間の記録
        MC->>GS: appendRecord()（MatchRecordSink。LiveMatchDriver が書く。ライブ対局のセッションに追記）
        GS-->>BSP: 表示中の手が最新の手になり、盤・ハイライト・手番の表示を合わせる
        MC->>SGC: LiveMatchDriver::notifyPiecePlaced() → notifyPiecePlaced()
        SGC-->>SV: piecePlaced シグナル（駒音は PieceSoundPlayer）
        Note over MC: 千日手と最大手数の判定

        alt エンジン手番（人間対エンジン）
            MC->>USI: MatchEngineSeat::requestMove() → Usi::requestMatchMove()（position + go）
            USI-->>MC: Usi::matchMoveReady → MatchEngineSeat::moveReady シグナル（bestmove。Strategy が受ける）
            MC->>SGC: applyEngineMove() → applyMove()（合法手か確かめてから指す）
            MC->>GS: appendRecord()（エンジンの手）
            Note over MC: engineMovePlayed シグナルで<br/>評価値グラフに点を足す
        end
    else 違法手の場合
        SGC-->>BMC: nullopt（盤は変わらない）
        BMC->>BIC: onMoveApplied(from, to, false)
        Note over BIC: 駒の選択とドラッグを解除
    end
```

**主要クラスの役割:**

| クラス | 責務 |
|--------|------|
| `ShogiView` | 盤面の描画とマウスイベントの発行。クリックを `locationAt()` で位置にして `clicked` で知らせる |
| `BoardInteractionController` | 2クリック方式の駒選択と、行き先（`BoardInputRoute`）への移動元・移動先の受け渡し、ハイライト管理 |
| `BoardMoveController` | 主画面の `BoardInputRoute`。つまめるかを答え、盤で決まった手を動作状態に合わせて局面編集・棋譜の変化の記録・通信対局・対局に振り分ける（`src/ui/controllers/`） |
| `GameBoard` | 指し手の検証と盤面更新の実行。駒を置いた知らせ（`piecePlaced`） |
| `EngineMoveValidator` | 合法手判定ロジック（王手放置、二歩、打ち歩詰め、行き所のない駒等を検査） |
| `ShogiBoard` | 9x9盤面 + 駒台のデータモデル。手番もここだけが持つ |
| `MatchCoordinator` | 一手の確定（時計・棋譜の行は `LiveMatchDriver::commitLocalMove()`、千日手・最大手数は司令塔）と、エンジンへの手番渡し |
| `MatchRecordSession` | 対局の棋譜の受け手（`MatchRecordSink`）。確定した行をライブ対局のセッション（分岐ツリー）に追記する（`src/ui/controllers/`） |
| `BoardSyncController` | 表示中の手の局面に盤を合わせ、指し手のハイライトと手番を示す（`src/ui/controllers/`） |

**補足:**
- `BoardMoveController::playMove()` が行き先（`OperationPolicy::boardInput()`）で振り分ける。局面編集中は `PositionEditSession::applyEditMove()`、待機中は `BranchTreeEditController::recordMove()`、対局中（ローカル・通信・P2P）は対局中の窓口の `GameChannel::playMove()` で、ローカル対局は上のフローである。定跡ウィンドウの手は `playUsiMove()` から同じ処理に入る。どの場合も `onMoveApplied()` で手を受け付けたかを盤の操作へ返す
- 成り・不成は盤の操作の `BoardInteractionController::moveFromClick()` が合法性と合わせて決め、クリックを1回だけ `UsiMove` にする（盤に指すのは `applyMove()`）。両方とも合法なら成りダイアログ（盤の操作を作るときに渡す `PromoteDialog::ask()`）で選ばせ、成りだけが合法（行き所のない駒）なら成る（6.6 節）
- `MatchCoordinator::playHumanMove()` は合法手を盤に指してから、対局者の組の Strategy（人間対エンジンなら `HumanVsEngineStrategy`）に渡す。Strategy は `MatchStrategyHost::completeHumanMove()` で一手を確定させ、エンジンの手番なら `requestEngineMove()` で `MatchEngineSeat::requestMove()` → `Usi::requestMatchMove()`（position と go）を頼み、`MatchEngineSeat::moveReady` シグナルで受けた応手を `applyEngineMove()` で指す
- 手番は `ShogiBoard` だけが持ち、`ShogiBoard::turnChanged` を `BoardChromeWidget::setActiveSide()` が受けて盤の手番表示を切り替える。時計の表示は `TimeDisplayPresenter` が `ShogiClock::timeUpdated` を直接受けて合わせる
- 人間同士の対局ではエンジンとの通信はなく、司令塔が一手を確定して手番が交互に切り替わる。通信対局では `BoardMoveController` が対局中の窓口 `CsaGameChannel::playMove()` から手を `CsaGameCoordinator::sendHumanMove(const UsiMove&)` へ渡す（15.5）。P2P対局は `P2pGameChannel::playMove()` から `P2pGameCoordinator::playMove()` へ渡す
- 対局していないときに盤で指した手は、`BranchTreeEditController::recordMove()` が棋譜の変化として記録する

---

### 15.3 棋譜読み込みフロー

棋譜ファイル（KIF / KI2 / CSA / JKF / USEN / USI形式）を読み込み、内部データモデルを構築してUIに反映するまでのフロー。

```mermaid
sequenceDiagram
    participant User as ユーザー
    participant KFC as KifuFileController
    participant KLC as KifuLoader
    participant KLP as KifuLoadParser
    participant DOC as KifuDocument
    participant KBT as KifuBranchTree
    participant NS as KifuNavigationState
    participant KDP as KifuDisplayPresenter
    participant BSP as BoardSyncController

    User->>KFC: ファイル選択（メニュー「棋譜を開く」）
    KFC->>KLC: loadFileAsync(filePath)
    KLC->>KLP: parseFile(filePath, ..., cancel)（別スレッド）
    Note over KLP: 形式を判定し、文字コードを判別してテキストを読み、<br/>形式ごとの parse() を呼ぶ<br/>初期局面SFEN・対局情報・本譜と変化（KifParseResult）を返す
    KLP-->>KLC: KifuLoadResult
    KLC->>KLC: applyLoadResult()（メインスレッド）

    KLC->>DOC: replaceWithRecord(record, gameInfo)
    DOC->>KBT: KifuBranchTreeBuilder::buildFromKifParseResult()
    Note over KBT: 本譜ラインをルートに設定<br/>変化手順を子ノードとして追加<br/>（棋譜の正本。作り終えてから変更を1回通知）
    KBT-->>NS: 表示中の手が開始局面へ戻り changed() を出す
    NS-->>KDP: 棋譜欄・分岐候補欄・分岐ツリーに表示中の手と手順を映す
    NS-->>BSP: 開始局面を盤面に描画
    Note over DOC: 対局情報を読んだものにし、前の対局者・持ち時間・<br/>上書き保存先を消す（replaced → 評価値グラフ・エンジンの表示を消す。<br/>headerReset → 対局情報欄・盤の対局者名）
    KLC-->>KFC: loadFinished
    KFC->>DOC: markSaved(filePath)（finishLoad()。上書き保存先にし、変更なしとする）
```

**主要クラスの役割:**

| クラス | 責務 |
|--------|------|
| `KifuFileController` | 「棋譜を開く」などのファイル操作の入口。進行ダイアログの表示と、読み込み後の上書き保存先・未保存の状態の設定（`finishLoad()`。`src/ui/controllers/`） |
| `KifuLoader` | 棋譜ファイル・貼り付け・局面を読み、棋譜の文書を置き換える。パースの起動（別スレッド）と結果の適用（`src/kifu/`） |
| `KifuDocument` | 開いている棋譜の文書。分岐ツリーの作り直しと対局情報の置き換え、前の棋譜の対局者・持ち時間・上書き保存先の消去（`src/kifu/`） |
| `KifuLoadParser` | 形式判定、ファイルの文字コードの判別、フォーマット変換器への振り分け。結果を `KifuLoadResult` にまとめる（`src/kifu/`） |
| `KifTextParser` | KIF形式のテキストの解析（`parseKif()`。KI2 の `parseKi2()` と同じ読み取り）。手合割→SFEN変換、指し手→USI変換、変化抽出 |
| `KifLineBuilder` | 各形式のパーサが手順を組み立てる部品。手を指しながら局面を進め、棋譜の行（`RecordEntry`）を作る（`src/kifu/formats/`） |
| `KifuBranchTreeBuilder` | `KifParseResult` から分岐ツリーを組み立てる（`src/kifu/`） |
| `KifuBranchTree` | 分岐棋譜のツリー構造。本譜と変化を木構造で管理する棋譜の正本 |
| `KifuNavigationState` | 表示中のノード。ツリーや表示中の手が変わると `changed()` を出す（`src/kifu/`） |
| `KifuDisplayPresenter` | 棋譜欄（`KifuRecordListModel`）・分岐候補欄・分岐ツリーに、表示中の手と手順を映す（`src/ui/presenters/`） |
| `BoardSyncController` | 表示中の手の局面に盤を合わせ、指し手のハイライトと手番を示す（`src/ui/controllers/`） |

**補足:**
- 同期版の `loadFile()` / `loadText()` / `loadPositionFromSfen()`（自動化 API・テストで使用）と、テキストからの読み込み（`loadTextAsync()`、クリップボード貼り付けで使用、形式を自動判定）も同じ `applyLoadResult()` を通る。SFEN・BOD は局面だけを読み、`loadPositionFromSfen()` で開始局面にする
- KIF以外の形式も同様のパターンで処理される: `KifTextParser::parseKi2()`（KI2形式）、`CsaToSfenConverter`（CSA形式）等。変換器はテキストを読むだけで、ファイルを読むのは `KifuLoadParser` である
- 読み込みが作るのは分岐ツリー（棋譜の正本）だけである。棋譜欄・分岐・盤は、ツリーが変わって表示中の手が開始局面へ戻ったことを受けた各部品が自分で合わせる。対局を始めるときは、表示中の手順（`KifuNavigationState::currentRecordLine()`）から司令塔の手順（`RecordLine`）を作る（15.1、8.7）
- 各手の後の局面は、パーサが手を読むたびに `KifLineBuilder::addMove()` が局面を進めて作る（8.11）。読めない手・指せない手は `ParseOptions` に従い、既定ではその手の手前で手順を打ち切って警告を出す

---

### 15.4 検討モードフロー

検討モードは、現在の局面をエンジンに解析させ、候補手と評価値をリアルタイム表示する機能。局面移動に追従して再解析する動作も含む。

```mermaid
sequenceDiagram
    participant User as ユーザー
    participant CTM as ConsiderationPanel
    participant CUI as ConsiderationUiController
    participant EDP as EngineDisplayPresenter
    participant AS as AnalysisSession
    participant USI as Usi
    participant TIF as ThinkingInfoFormatter
    participant UMB as UsiModelBinding
    participant SETM as ShogiEngineThinkingModel
    participant NS as KifuNavigationState

    User->>CTM: 開始/中止ボタンクリック（RunState が Idle）
    CTM-->>CUI: startConsiderationRequested → startConsideration()
    Note over CUI: 検討タブの設定（settings()）を読み、表示中の手順（分岐ツリー）から<br/>KifuNavigationState::currentUsiPosition() で検討する局面と直前の手を決め、<br/>AnalysisOptions を作る
    CUI->>AS: start(AnalysisOptions)
    AS->>USI: acquire(this, 1, ...) → startEngine(enginePath, engineName)（E1 の枠のリース）
    Note over USI: エンジンプロセス起動<br/>usi → usiok<br/>isready → readyok
    AS->>USI: startConsideration(position, byoyomiMs, multiPV)
    Note over USI: setoption MultiPV を送信<br/>position ... を送信<br/>go infinite を送信（時間制限は stopAfterMs）
    AS-->>EDP: considerationSearchStarted シグナル
    EDP->>CTM: setRunState(Running)（経過時間を数え直す）
    Note over EDP: E1 の読み筋を検討の表へ（UsiModelBinding::setConsideration）、<br/>検討タブ・思考タブの情報欄を E1 のモデルに

    loop エンジン思考中
        USI-->>TIF: info行受信
        TIF->>TIF: 50ms ごとにまとめて処理
        Note over TIF: 評価値・読み筋・深さ等を解析<br/>USI指し手を漢字棋譜に変換
        TIF-->>UMB: thinkingInfoUpdated(ThinkingInfoRow) シグナル
        UMB->>SETM: 検討の表の multipv の行を更新
        Note over SETM: CandidateArrowPresenter が<br/>モデルの変化を受けて盤に矢印を描く
    end

    alt 時間制限あり
        USI->>USI: 制限時間で stop送信
        USI-->>AS: bestMoveReceived シグナル
        AS-->>EDP: considerationWaitingStarted シグナル
        EDP->>CTM: setRunState(Waiting)
        Note over CTM: 経過時間を止めて次の局面を待つ<br/>（ボタンは「検討中止」のまま）
    end

    alt ユーザーが局面を移動
        User->>NS: 棋譜欄・分岐ツリーで別の手を選択
        NS-->>AS: changed() シグナル → followDisplayedPosition()
        AS->>AS: updatePosition(UsiPosition::fromSfen(node->sfen(), lastMove))
        AS->>USI: stop → bestmove待ち
        AS-->>EDP: considerationResultsCleared シグナル（検討の表を消す）
        AS->>USI: startConsideration(newPosition, ...)
        Note over AS: 新しい局面で検討を再開
    end

    User->>CTM: 開始/中止ボタンクリック（RunState が Running・Waiting）
    CTM-->>CUI: stopConsiderationRequested → stopConsideration()
    CUI->>AS: stop()
    AS->>USI: 探索を取り消し、自分のリースを手放す（EngineLease::reset。枠を空ける）
    AS-->>EDP: considerationModeEnded シグナル（動作状態はアイドルへ）
    EDP->>CTM: setRunState(Idle)（経過時間を止め、ボタンを「検討開始」に戻す）
    Note over CTM: CandidateArrowPresenter も considerationModeEnded を受けて矢印を消す
```

**主要クラスの役割:**

| クラス | 責務 |
|--------|------|
| `ConsiderationPanel` | 検討ドックの中身（`src/widgets/`）。エンジン選択・時間設定・MultiPV設定・矢印（`BoardArrowActions::consideration()` に結ぶ）・開始/中止ボタン。設定は `ConsiderationSettings` を正本として持ち（`settings()`・`setSettings()`・`settingsChanged`）、保存・復元も担う。ボタンと経過時間は実行の状態（`RunState`）で決まる |
| `ConsiderationUiController` | 検討タブの開始・中止・条件の変更（エンジン・候補手の数）・エンジン設定を検討のセッションへ伝える。表示には触れない（`src/ui/controllers/`） |
| `EngineDisplayPresenter` | 検討タブの実行の状態・情報欄・検討の表への読み筋を、`AnalysisSession` の知らせだけから決める（`src/ui/presenters/`） |
| `AnalysisSession` | 検討・詰み探索のセッション。E1 の枠にエンジンを作り、局面や候補手の数が変わるたびに探索をやり直す。検討中は `KifuNavigationState::changed` を受けて表示中の局面を追う（`src/analysis/`） |
| `Usi` | エンジンへのposition/goコマンド送信、info行の受信 |
| `ThinkingInfoFormatter` | info行を解析し、評価値・読み筋（漢字変換含む）を `ThinkingInfoRow` に、探索状況を `EngineSearchStatus` にしてシグナルで通知（`src/engine/`） |
| `UsiModelBinding` | エンジン1台のシグナルを受けて、思考の表・検討の表・情報欄・通信ログのモデルを更新する（`src/ui/presenters/`） |
| `ShogiEngineThinkingModel` | 思考情報の表示モデル（MultiPV対応。`src/models/`） |
| `CandidateArrowPresenter` | 検討中（`AnalysisSession::isConsidering()`）なら、検討の表のモデルの候補手から盤の矢印を描く（出すかは `BoardArrowActions::consideration()`。`src/ui/presenters/`） |

**補足:**
- 検討モードのMultiPVは動的に変更可能。`ConsiderationPanel::settingsChanged` → `ConsiderationUiController::onSettingsChanged()` → `AnalysisSession::updateMultiPV()` の経路で伝わり、探索をやり直す
- 局面変更・MultiPV変更のやり直しは、`AnalysisSession` がエンジンに頼み直すだけで行う。探索していなければすぐ始め、探索中ならエンジンの側（`UsiEngineSession::search`）で stop を送り、結果を捨ててから最後の依頼だけを始めるので、二重に再開しない。`AnalysisSession` の状態は探索中（`Searching`）と次の局面を待つ（`Waiting`）だけ
- 矢印表示は `CandidateArrowPresenter` が、検討中かどうかを `AnalysisSession::isConsidering()` から、表示の有無を `Deps::arrows`（`BoardArrowActions::consideration()`）から、候補手を検討の表のモデル（`Deps::consideration`）から読み、`ShogiView` に矢印を描く
- 検討中にエンジンを変えると、`ConsiderationUiController::onSettingsChanged()` が検討を止めて新しいエンジンで始め直す

---

### 15.5 CSA通信対局フロー

CSAプロトコルを使用したネットワーク対局の、接続からログイン、対局開始、指し手交換、対局終了までの一連のフロー。

```mermaid
sequenceDiagram
    participant User as ユーザー
    participant CGD as CsaGameDialog
    participant CGS as CsaGameUiController
    participant CGC as CsaGameCoordinator
    participant CC as CsaClient
    participant Srv as CSAサーバー
    participant LMD as LiveMatchDriver
    participant SGC as GameBoard
    participant GS as MatchRecordSession
    participant CEP as NetworkEnginePlayer

    User->>CGD: 接続情報を入力しOK（CsaGameUiController::openGameDialog）
    CGD->>CGS: 未保存を確かめて startGame(dialog->selection())
    Note over CGS: 待機ダイアログ（CsaWaitingDialog）を出し、<br/>対局が始まるかエラー・キャンセルまで待つ
    CGS->>CGC: startGame(StartOptions)
    CGC->>CC: connectToServer(host, port)
    CC->>Srv: TCP接続（LineSocketTransport）
    Srv-->>CC: 接続確立
    CC-->>CGC: connectionStateChanged(Connected)

    CGC->>CC: login(username, password)
    CC->>Srv: LOGIN username password
    Srv-->>CC: LOGIN:username OK
    CC-->>CGC: loginSucceeded シグナル
    opt エンジンが指す場合
        CGC->>CEP: startEngine() → start(...)（MatchEngineSeat が EngineSlots の枠 E1 を借りる）
    end

    Note over Srv: マッチング処理
    Srv-->>CC: BEGIN Game_Summary
    Note over CC: CsaProtocolSession の待機の段階で<br/>CsaGameSummaryReader が1行ずつ読み、<br/>対局ID・対局者名・自分の手番（myTurn）・<br/>手番（toMove）・時間設定・初期局面を CsaGameSummary に
    Srv-->>CC: END Game_Summary
    CC-->>CGC: gameSummaryReceived(CsaGameSummary)
    Note over CGC: CsaGameProgress::forSummary() と<br/>開始の手順 startLine()（読めなければ REJECT）
    CGC->>CC: agree(gameId)（agreeToSummary()。エンジンの初期化中は initialized の後）
    CC->>Srv: AGREE gameId
    Srv-->>CC: START:gameId
    CC-->>CGC: gameStarted シグナル
    CGC->>LMD: beginMatch(StartParams)（DuringCsaGame・時計は Mirror・開始の手順・残り時間）
    LMD->>SGC: 開始の手順の最後の局面を盤に置く（ShogiBoard::setSfen）
    LMD->>GS: beginRecord(MatchRecordStart：開始局面・対局者・持ち時間・自動保存)（MatchRecordSink）
    Note over GS: beginRecordFrom(): 棋譜を作り直してライブ記録を始め、<br/>対局を記録する（対局者・持ち時間・開始日時）
    LMD->>GS: appendRecord(既存の手順)
    Note over LMD: 棋譜を作ってから動作状態を DuringCsaGame にする
    CGC-->>CGS: gameStarted(blackName, whiteName)
    Note over CGS: 盤の反転・ステータスバー

    loop 対局中
        alt 自分の手番（CsaGameCoordinator::isMyTurn()）
            alt 人間が指す場合
                User->>CGC: 盤面クリック → BoardMoveController → CsaGameChannel::playMove → sendHumanMove()
                Note over CGC: 盤の操作の moveFromClick() が盤は変えずに合法性と成りを確定した手。<br/>送ったときに LiveMatchDriver::notifyMoveSent()（自分の時計を止め、駒音）
            else エンジンが指す場合
                CGC->>CEP: startEngineThinking() → requestMove(position)（時間はサーバーの残り時間から timingSnapshot が作る）
                CEP-->>CGC: moveReady（bestmove）
            end
            CGC->>CC: sendMove("+7776FU")（CsaMoveConverter::toCsa()）
            CC->>Srv: +7776FU
            Srv-->>CC: +7776FU,T3
            CC-->>CGC: moveConfirmed シグナル
        else 相手の手番
            Srv-->>CC: -3334FU,T5
            CC-->>CGC: moveReceived(move, consumedTimeMs)
        end
        CGC->>CGC: applyConfirmedMove()（CsaMoveConverter::toUsi()、合法手の確認）
        CGC->>LMD: commitMirrorMove(MirrorMoveParams)
        LMD->>SGC: 盤に指す
        Note over LMD: 消費時間・サーバーの残り時間で時計を合わせ、<br/>CsaGameProgress（持ち時間・手番）は司令塔が更新
        LMD->>GS: appendRecord(entry)（MatchRecordSink）
        LMD->>SGC: notifyPiecePlaced()（人間が盤で指した自分の手は送ったときに済ませている）
        Note over SGC: piecePlaced シグナル<br/>（駒音）
    end

    Srv-->>CC: #RESIGN or #TIME_UP etc.
    Note over CC: CsaProtocolSession::processResultLine()
    CC-->>CGC: gameEnded(result, cause, consumedTimeMs)
    CGC->>LMD: beginFinish() → appendEndingRecord() → completeFinish()
    LMD->>GS: appendRecord(終局行)（MatchRecordSink）
    Note over LMD: エンジンへ gameover（NetworkEnginePlayer::finishMatch）、<br/>時計の停止
    LMD->>GS: finishRecord(autoSave)
    Note over GS: ライブ対局の確定・終局時刻の記録・自動保存
    Note over CGC: 動作状態を接続中に戻すか手放す（publishGameState()）。<br/>予定の対局数を終えたら切断、まだなら次の対局条件を待つ
    CGC-->>CGS: gameEnded シグナル
    Note over CGS: 結果のダイアログ
```

**主要クラスの役割:**

| クラス | 責務 |
|--------|------|
| `CsaGameDialog` | CSA通信対局の接続設定UI（ホスト・ポート・ユーザー名・パスワード・エンジン選択（`EngineSelector`）） |
| `CsaGameUiController` | 通信対局の1回の接続を画面に反映する。接続ダイアログの値で `CsaGameCoordinator` に開始を頼み（待機ダイアログ）、対局の開始・終局を盤の向き・ステータスバー・結果のダイアログへ映す（`src/ui/controllers/`） |
| `MatchRecordSession` | 通信対局の棋譜（作り直し・対局者・持ち時間・開始と終了の日時・着手の行・自動保存）を、ローカル対局と同じ棋譜の受け手（`MatchRecordSink`）として受け持つ。投了・中断・入玉宣言は今の窓口（`CsaGameChannel`）経由でサーバーへ送る（`src/app/`） |
| `CsaGameCoordinator` | CSA通信対局の進行管理（合成ルートが起動時に1つ作る）。1局の進行（持ち時間・手数・手番）は `CsaGameProgress` に持ち、手順は `LiveMatchDriver` が持つ。自分の手番かは `CsaClient::isMyTurn()` から求める。盤・時計・棋譜・動作状態 `DuringCsaGame` は値メンバの `LiveMatchDriver` を通す（`MatchCoordinator` と同じ順） |
| `LiveMatchDriver` | 3つの司令塔に共通の手順（開始 `beginMatch()`・確定した手の反映 `commitMirrorMove()`・送った手 `notifyMoveSent()`・終局 `beginFinish()`→`appendEndingRecord()`→`completeFinish()`）（`src/game/`） |
| `CsaClient` | CSAプロトコルのTCP/IP通信の窓口。行の読み書きは `LineSocketTransport`、行の処理と段階の遷移はソケットを持たない `CsaProtocolSession` が行う。Game_Summary は `CsaGameSummaryReader` が読んで値 `CsaGameSummary`（`myTurn` は `std::optional<Turn>`、`toMove` は `Turn`）にする |
| `NetworkEnginePlayer` | エンジンで指すときの `MatchEngineSeat`（`Usi` の起動・知らせ・終局の手順。ローカル対局と共有）と、司令塔が渡した関数から USI の持ち時間を読む `CallbackTimeSource`（`src/network/`。P2P対局と共通） |
| `GameBoard` | 盤面データの更新と、駒を置いた知らせ（`piecePlaced`） |

**補足:**
- `CsaClient` の接続の状態 `ConnectionState`（`csatypes.h`）は `Disconnected → Connecting → Connected → LoggedIn → WaitingForGame → GameReady → InGame → GameOver` と遷移する。状態は `CsaProtocolSession` の段階（`Phase`。`DisconnectedPhase`・`ConnectingPhase`・`ConnectedPhase`・`WaitingPhase`・`LoggingOutPhase`・`GameReadyPhase`・`InGamePhase`）から求める（12.2 節）
- CSA形式の指し手（例: `+7776FU`）とUSI形式の指し手（例: `7g7f`）の変換は `CsaMoveConverter`（`toCsa()`・`toUsi()`）だけが担当する。どちらも指す前の盤の駒を読み、盤は動かさない。棋譜の表記は `KifMoveText::format()` で作り、盤への適用は `LiveMatchDriver::commitMirrorMove()` が行う
- 自分の手も相手の手も、サーバーからの確認（`moveConfirmed`／`moveReceived`）を受けてから盤に指す。盤で入力した手はその時点では盤を変えない
- 解釈できない指し手行が届いたときは、すぐ終局させずサーバーの裁定（`#ILLEGAL_MOVE` と勝敗）を待つ
- エンジン対局時は `NetworkEnginePlayer` の `MatchEngineSeat` が `Usi` を借り、`matchMoveReady` で受けた応手を `NetworkEnginePlayer::moveReady` で `CsaGameCoordinator` に返す
- 駒を置いた知らせは、ローカル対局と同じ `GameBoard::piecePlaced`（`notifyPiecePlaced()` が出す）で、駒音はこれを受ける。人間が盤で指した手は、サーバーへ送ったとき（`sendHumanMove()` → `LiveMatchDriver::notifyMoveSent()`）に知らせ、表示の時計の自分の側もこの時点で止める（消費時間はサーバーが決めるので、確認で残り時間を合わせ直してから相手の時計を進める）。相手の手とエンジンの手は、確認を受けて盤に指した後に知らせる
- 終局原因（投了・時間切れ・千日手・入玉宣言等）は `CsaClient::GameEndCause` 列挙型で分類され、対応する結果表示が行われる

<!-- chapter-15-end -->

---

<!-- chapter-16-start -->
## 第16章 国際化（i18n）と翻訳

ShogiBoardQは日本語・英語・簡体字中国語・繁体字中国語の4言語をサポートしている（原文は日本語）。本章ではQtの国際化フレームワークを活用した翻訳の仕組みと、実行時の言語切替メカニズムについて解説する。

### 16.1 翻訳ワークフローの全体像

ソースコード中の `tr()` マクロで囲まれた文字列が翻訳対象となり、以下のパイプラインで処理される。

```
┌─────────────────────────────────────────────────────────────────┐
│                     翻訳ワークフロー                              │
├─────────────────────────────────────────────────────────────────┤
│                                                                 │
│  ① ソースコード (.cpp / .h / .ui)                                │
│      tr("言語設定") / tr("棋譜解析完了")                           │
│            │                                                    │
│            ▼                                                    │
│  ② lupdate（文字列抽出）                                         │
│      cmake --build build --target update_translations          │
│            │                                                    │
│            ▼                                                    │
│  ③ .ts ファイル編集（XML形式）                                    │
│      <source> に対する <translation> を記述                       │
│            │                                                    │
│            ▼                                                    │
│  ④ lrelease / cmake ビルド（バイナリ変換）                        │
│      qt_add_translation() が .ts → .qm を生成                   │
│            │                                                    │
│            ▼                                                    │
│  ⑤ .qm ファイル（コンパクトなバイナリ翻訳）                       │
│      実行時に QTranslator::load() で読み込み                      │
│                                                                 │
└─────────────────────────────────────────────────────────────────┘
```

各ステップの概要を以下にまとめる。

| ステップ | ツール/ファイル | 役割 |
|----------|----------------|------|
| ① `tr()` | ソースコード中のマクロ | 翻訳対象の文字列をマーク |
| ② `lupdate` | `update_translations` ターゲット | ソースから `.ts` ファイルへ文字列を抽出・同期（明示的に実行する） |
| ③ `.ts` 編集 | テキストエディタ or Qt Linguist | 翻訳テキストを入力 |
| ④ `lrelease` | CMakeビルド時に自動実行 | `.ts` → `.qm` バイナリ変換 |
| ⑤ `.qm` ロード | `QTranslator` + `QApplication` | 実行時に翻訳を適用 |

### 16.2 翻訳ファイルの構造

翻訳ファイルは `resources/translations/` に格納されるXML形式の `.ts` ファイルである。

| ファイル | 言語 |
|---------|------|
| `ShogiBoardQ_ja_JP.ts` | 日本語（原文と同じ訳を入れる） |
| `ShogiBoardQ_en.ts` | 英語 |
| `ShogiBoardQ_zh_CN.ts` | 簡体字中国語 |
| `ShogiBoardQ_zh_TW.ts` | 繁体字中国語（台湾の用語） |

4言語とも未翻訳（`type="unfinished"`）を0件に保つ。CI の `translation-check` ジョブは、未翻訳の数が `resources/translations/baseline-unfinished.txt` から増えると失敗する。`tst_translation_files` は、4言語のカタログ（原文の集合）とプレースホルダー（`%1` など）が揃っているかを確かめる。

#### .ts ファイルのXML構造

```xml
<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="ja_JP">
  <context>
    <name>ConsiderationUiController</name>    <!-- クラス名 -->
    <message>
      <location filename="../../src/ui/controllers/considerationuicontroller.cpp" line="60"/>
      <source>将棋エンジンが選択されていません。</source>  <!-- 原文 -->
      <translation>No shogi engine is selected.</translation>  <!-- 翻訳（未翻訳なら type="unfinished" で空） -->
    </message>
    ...
  </context>
  <context>
    <name>BranchTreeView</name>
    ...
  </context>
</TS>
```

主要なXML要素を以下に示す。

| 要素 | 説明 |
|------|------|
| `<TS>` | ルート要素。`version` と `language` 属性を持つ |
| `<context>` | クラス単位のグルーピング。`<name>` でクラス名を示す |
| `<message>` | 翻訳単位。1つの `tr()` 呼び出しに対応 |
| `<location>` | ソースファイルのパスと行番号（`lupdate` が自動設定） |
| `<source>` | 翻訳元の文字列（`tr()` に渡された文字列） |
| `<translation>` | 翻訳先の文字列。未翻訳の場合は `type="unfinished"` |

`<translation>` 要素の `type` 属性の意味は以下の通り。

| type属性 | 意味 |
|----------|------|
| `type="unfinished"` | 未翻訳。翻訳テキストを追加する必要がある |
| `type="vanished"`・`type="obsolete"` | ソースコードから該当する `tr()` が削除された。`.qm` には入らない。クラスを改名したときは、旧文脈のこの訳を新しい文脈へ移してから、旧文脈を消す |
| （属性なし） | 翻訳済み。正常状態 |

### 16.3 CMakeによるビルド統合

`CMakeLists.txt` で翻訳ファイルのビルドパイプラインが定義されている。

```cmake
# ==== Translations (.ts) ====
set(TS_FILES
    resources/translations/ShogiBoardQ_ja_JP.ts
    resources/translations/ShogiBoardQ_en.ts
    resources/translations/ShogiBoardQ_zh_CN.ts
    resources/translations/ShogiBoardQ_zh_TW.ts
)

# .qm 生成（lrelease のみ。ソースのスキャンはしない）
qt_add_translation(QM_FILES ${TS_FILES})
add_custom_target(translations ALL DEPENDS ${QM_FILES})
add_dependencies(ShogiBoardQ translations)

# lupdate（ソースから .ts を更新）は明示的に実行する
add_custom_target(update_translations
    COMMAND Qt6::lupdate ${CMAKE_SOURCE_DIR}/src -ts ${TS_FILES}
    WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

# .qm ファイルを実行可能ファイルと同じディレクトリにコピー
foreach(QM_FILE ${QM_FILES})
    add_custom_command(TARGET ShogiBoardQ POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${QM_FILE}
            $<TARGET_FILE_DIR:ShogiBoardQ>)
endforeach()

# Qt 標準ダイアログの翻訳（qtbase_ja / zh_CN / zh_TW）をリソースに同梱する
qt_add_resources(ShogiBoardQ qt_dialog_translations PREFIX "/translations/qt" ...)
```

ポイント:

- 通常のビルドは `lrelease` だけを行う。ソースの `tr()` を `.ts` に反映するには `update_translations` ターゲットを実行する
- `lupdate` のスキャン対象を `${CMAKE_SOURCE_DIR}/src` に限定することで、`build/` 配下の autogen ファイルを拾わない
- 生成された `.qm` ファイルはビルド後に実行ファイルと同じディレクトリへコピーされる
- Qt 標準ダイアログ（ファイル選択など）の翻訳は、配布スクリプトが落としても使えるよう `:/translations/qt/` に埋め込む

### 16.4 起動時の翻訳ロード

`main.cpp` は `QApplication` を作った直後、ウィジェットを作る前に `ApplicationTranslations`（`src/services/applicationtranslations.h/.cpp`）を作り、終了処理まで持っておく。`ApplicationTranslations` は `AppSettings::language`（`General/language`）を読み、言語を1つに決めて翻訳を読み込む。

```
┌──────────────────────────────────────────────────────────┐
│               翻訳ロードのフロー                            │
├──────────────────────────────────────────────────────────┤
│                                                          │
│  AppSettings::language() で設定値を取得                     │
│         │  "system" ならシステムの UI 言語の先頭を使う         │
│         ▼                                                │
│  NotationStyle::resolveLanguage()                        │
│         ├── 日本語 → "ja_JP"                               │
│         ├── 中国語 → 繁体字なら "zh_TW"、それ以外は "zh_CN"   │
│         └── それ以外 → "en"                                │
│         │                                                │
│         ├→ Qt 標準ダイアログ: qtbase_<言語>.qm               │
│         │   （:/translations/qt/ → Qt の翻訳ディレクトリ）     │
│         ├→ アプリ: ShogiBoardQ_<言語>.qm                    │
│         │   （実行ファイルと同じディレクトリ）                  │
│         └→ 棋譜表記の設定: NotationStyle::configure()        │
│                                                          │
└──────────────────────────────────────────────────────────┘
```

`main.cpp` の該当部分（抜粋）:

```cpp
// 終了時の設定初期化メッセージも翻訳できるよう、このスコープで保持する。
const ApplicationTranslations translations;

configureApplicationAppearance(a, translations.language());  // フォントも言語に合わせる
```

`ApplicationTranslations` のコンストラクタ（抜粋）:

```cpp
const QStringList systemLanguages = QLocale::system().uiLanguages();
m_language = NotationStyle::resolveLanguage(AppSettings::language(),
    systemLanguages.isEmpty() ? QLocale::system().name() : systemLanguages.first());

// Qt 標準ダイアログの翻訳（日本語は "ja"）
const QString qtLanguage = m_language == QStringLiteral("ja_JP") ? QStringLiteral("ja") : m_language;
if (m_qtTranslator.load(":/translations/qt/qtbase_" + qtLanguage + ".qm")
    || m_qtTranslator.load("qtbase_" + qtLanguage, QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
    QCoreApplication::installTranslator(&m_qtTranslator);

// アプリの翻訳（directory は実行ファイルと同じディレクトリ）
if (m_appTranslator.load(directory.filePath("ShogiBoardQ_" + m_language + ".qm")))
    QCoreApplication::installTranslator(&m_appTranslator);
else
    qCWarning(lcApp) << "Translation file not found:" << m_language;

// 棋譜の表記（漢数字か英字か、など）は言語と表記の設定から決める
NotationStyle::configure(m_language, AppSettings::moveNotation(), AppSettings::notationOrigin());
```

表示言語と表記の設定は services の `NotationStyle`（`src/services/notationstyle.h`）が持つ。`ApplicationTranslations` は kifu を参照しない。画面の表記を作る `KifuPresentation`（`src/kifu/kifupresentation.h`）は `NotationStyle::options()` を読み、`KifuPresentation::Notation`・`Options` は `NotationStyle` の型の別名、`configure()`・`options()`・`revision()`・`resolveLanguage()` は `NotationStyle` へ転送する。日本語表記の指し手は棋譜と同じ `KifMoveText`、段の漢数字は `ShogiNotation` で作る。表記は日本語表記・中国語（簡体字）表記・中国語（繁体字）表記・英語表記の4つ（`Notation::Japanese`・`SimplifiedChinese`・`TraditionalChinese`・`Western`）で、「言語に合わせる」（`moveNotation` が `auto`）では英語の画面は英語表記、簡体字・繁体字中国語の画面は中国語（簡体字・繁体字）表記、日本語の画面は日本語表記にする。中国語の表記は日本語表記と同じ形で、駒名の字だけを中国語の字形にする（`KifuPresentation::kanji()`。簡体字は歩→步・飛→飞・銀→银・馬→马・龍→龙、繁体字は歩→步。棋譜の表記 `RecordEntry::displayText` は日本語のまま持ち、表示のたびに直す）。指し手の書体（`MoveFont`）は日本語表記だけ日本語棋譜の書体で、中国語の表記は画面の書体（中国語の書体）で書く。英語表記で移動元を付けるかは KI2 の修飾語と同じ判定（`Ki2MoveNotation::annotate()` が返す `Annotation::sources`。合法手で決めるので、ピンされて動けない駒は数えない）で決める。

言語は日本語・英語・簡体字・繁体字のいずれかに必ず決まる。日本語のときも `ShogiBoardQ_ja_JP.qm` を読み込む（訳は原文と同じ）。`QTranslator` は `ApplicationTranslations` のメンバなので、破棄するとアプリケーションへの登録も外れる。

### 16.5 LanguageController: 実行時言語切替

LanguageControllerは、メニューからの言語と棋譜表記の選択をハンドリングし、設定の保存と再起動の案内を行うコントローラである。

**ファイル**: `src/ui/controllers/languagecontroller.h`, `src/ui/controllers/languagecontroller.cpp`

#### クラス構成

```
LanguageController (QObject)
├── Deps（メニュー項目。どれも無くてよい）
│   ├── parentWidget                      再起動の知らせ・表記の説明の親ウィジェット
│   ├── systemLanguage / japanese / english / chineseSimplified / chineseTraditional
│   │                                     言語のメニュー項目
│   └── notationAuto / notationJapanese / notationWestern
│                                         棋譜表記の排他の組のメニュー項目
├── メンバ
│   ├── m_languageGroup: QActionGroup*    言語の排他選択グループ（項目の data が言語コード "system"・"ja_JP"・"en"・"zh_CN"・"zh_TW"）
│   ├── m_notationGroup: QActionGroup*    棋譜表記（言語に合わせる・日本語表記・英語表記）の排他選択グループ
│   └── m_parentWidget: QWidget*          ダイアログ表示用の親ウィジェット
├── public メソッド
│   ├── LanguageController(Deps, parent)  排他の組を作って設定とつなぐ（コンストラクタで登録まで行う）
│   ├── updateMenuState()                 現在の設定でチェック状態を更新
│   └── notationOrigin()                  移動元を付けるか（「移動元」のチェックの初期値）
├── public slots（ShellModule::wireMenuActions() がつなぐ）
│   ├── onOriginTriggered(bool)           「英語表記で移動元を常に表示」の切り替え時
│   └── showNotationHelp()                棋譜表記の読み方を表示
├── private slots
│   ├── onLanguageTriggered(QAction*)     言語の選択時（項目の data を保存し、変わっていれば再起動を案内）
│   └── onNotationTriggered(QAction*)     棋譜表記の選択時
└── private メソッド
    ├── setNotationActions()              棋譜表記の排他の組の登録と接続
    └── restartNotice()                   再起動の案内ダイアログ
```

#### 言語切替のシーケンス

```mermaid
sequenceDiagram
    participant User as ユーザー
    participant Menu as 言語メニュー
    participant LC as LanguageController
    participant SS as AppSettings
    participant MB as NotificationPresenter

    User->>Menu: 「日本語」を選択
    Menu->>LC: onLanguageTriggered(action)（QActionGroup::triggered。data は "ja_JP"）
    LC->>SS: language() で現在値を確認
    SS-->>LC: "system"（変更前の値）
    LC->>SS: language.set("ja_JP")
    LC->>MB: information("再起動してください")（restartNotice）
    MB-->>User: ダイアログ表示
    LC->>LC: updateMenuState()
    LC->>Menu: 「日本語」にチェックマーク
```

重要な設計上のポイント:

- **再起動が必要**: 言語と棋譜表記の変更は即座には反映されない。翻訳と棋譜表記は起動時に `ApplicationTranslations` が決めるため、変更を反映するにはアプリケーションの再起動が必要
- **排他選択**: `QActionGroup` により、5つの言語オプション（システム/日本語/英語/简体中文/繁體中文）は常に1つだけが選択される
- **同一言語の再選択を無視**: `onLanguageTriggered()` は現在の設定と同じ言語なら保存も案内もしない

#### 合成ルートとの統合

LanguageController は `ShellModule` が作る。メニューのアクションは `Deps` に詰めて渡す。

```cpp
// src/app/modules/shellmodule.cpp（createControllers）
LanguageController::Deps ld;
ld.parentWidget = &window;
ld.systemLanguage = m_ui.actionLanguageSystem;
ld.japanese = m_ui.actionLanguageJapanese;
ld.english = m_ui.actionLanguageEnglish;
ld.chineseSimplified = m_ui.actionLanguageChineseSimplified;
ld.chineseTraditional = m_ui.actionLanguageChineseTraditional;
ld.notationAuto = m_ui.actionNotationAuto;
ld.notationJapanese = m_ui.actionNotationJapanese;
ld.notationWestern = m_ui.actionNotationWestern;
m_languageController = std::make_unique<LanguageController>(ld);
```

言語と棋譜表記の排他の組は、コンストラクタの内部で `QActionGroup::triggered` と対応するスロットが接続される。「移動元」と「棋譜表記の読み方」は排他の組ではないので、`ShellModule::wireMenuActions()` がつなぐ（「移動元」は `notationOrigin()` の値から始める）。

### 16.6 AppSettingsによる言語設定の永続化

言語設定は `AppSettings::language`（`src/services/appsettings.h`）としてINIファイルに保存される。ほかの設定と同じく、宣言の表に1行で書いた `Setting<QString>` である（§12.5）。

```cpp
// appsettings.h
/// 言語コード（デフォルト: "system"）
inline const Setting<QString> language{"General/language", "system"};

// 読み書き
const QString current = AppSettings::language();  // LanguageController（メニューの選択の印・切り替え）
AppSettings::language.set(lang);
```

起動時は `ApplicationTranslations`（`src/services/applicationtranslations.cpp`）がこの値を読み、`"system"` ならシステムのUI言語から解決して翻訳ファイルを選ぶ。

| 設定キー | 取りうる値 | デフォルト | 説明 |
|---------|-----------|-----------|------|
| `General/language` | `"system"`, `"ja_JP"`, `"en"`, `"zh_CN"`, `"zh_TW"` | `"system"` | 表示言語の設定 |

### 16.7 翻訳追加の手順

新しい翻訳可能文字列を追加してから翻訳が反映されるまでの具体的な手順を示す。

#### ステップ1: ソースコードで `tr()` を使用

```cpp
// 新しいダイアログメッセージを追加する例
QMessageBox::information(this,
    tr("エクスポート完了"),
    tr("棋譜のエクスポートが完了しました。"));
```

#### ステップ2: `lupdate` で翻訳ファイルを更新

```bash
cmake --build build --target update_translations
```

このコマンドにより、新しい `tr()` 文字列が4言語の `.ts` ファイルに `type="unfinished"` として追加される。既存の翻訳は保持される。

#### ステップ3: `.ts` ファイルを編集して翻訳を入力

日本語が原文の場合、英語・簡体字・繁体字（`ShogiBoardQ_en.ts`・`ShogiBoardQ_zh_CN.ts`・`ShogiBoardQ_zh_TW.ts`）に翻訳を追加し、`ShogiBoardQ_ja_JP.ts` には原文と同じ文字列を訳として入れる。英語の例:

```xml
<message>
    <source>エクスポート完了</source>
    <translation>Export Complete</translation>   <!-- type="unfinished" を削除 -->
</message>
<message>
    <source>棋譜のエクスポートが完了しました。</source>
    <translation>Kifu export has been completed.</translation>
</message>
```

翻訳を入力したら `type="unfinished"` 属性を削除する（または Qt Linguist で翻訳済みにマークする）。4言語とも未翻訳が0件になったことを確かめる。

```bash
grep -c 'type="unfinished"' resources/translations/*.ts
```

`%n` の複数形（`<numerusform>`）は使わない。`tst_translation_files` が訳を空と判定する。件数は `%2` などの通常の引数で渡す。

#### ステップ4: ビルドして .qm を生成

```bash
cmake --build build
```

CMakeの `qt_add_translation()` が `lrelease` を実行し、`.ts` → `.qm` の変換が行われる。

#### ステップ5: 動作確認

アプリケーションを起動し、言語メニューから対象言語を選択（→再起動）して翻訳が反映されていることを確認する。

### 16.8 `tr()` マクロの使い方

#### 基本的な使い方

```cpp
// QObject を継承するクラス内で使用
setWindowTitle(tr("対局設定"));

// 引数を含む文字列
statusBar()->showMessage(tr("手数: %1").arg(moveCount));
```

#### 注意事項

| 項目 | 説明 |
|------|------|
| QObject派生クラス内で使用 | `tr()` は `QObject::tr()` のマクロであり、QObject派生クラスのメンバ関数内で使用する |
| QObject でないクラス・名前空間 | クラスは `Q_DECLARE_TR_FUNCTIONS(クラス名)` を付けて `tr()` を使う。関数だけの名前空間は `QCoreApplication::translate("文脈名", "...")` に文脈名をリテラルで渡す。`QObject::tr()` を借りると文脈が `QObject` になり、同じ原文の別の箇所と訳を分けられない。`lupdate` は自作の関数に包んだ文字列を拾わない |
| リテラル文字列のみ | `tr(variable)` はNG。`lupdate` は静的にソースを解析するため、リテラル文字列のみ抽出できる |
| `%1`, `%2` で引数 | `QString::arg()` と組み合わせて動的な値を埋め込む |
| `.ui` ファイル | Qt Designer で設定した文字列は自動的に `tr()` でラップされる |

<!-- chapter-16-end -->

---

<!-- chapter-17-start -->
## 第17章 新機能の追加ガイド

本章では、ShogiBoardQに新機能を追加する際の標準的な手順を、実践チュートリアル形式で解説する。仮の新機能「棋譜にタグを付ける機能」（棋譜ファイルに「急戦」「居飛車」等のタグを付与し、検索・フィルタリングを可能にする）を題材として、ファイル配置からビルド確認までの全工程を一通り示す。

### 17.1 ファイル配置先の選定

新しいクラスをどのディレクトリに配置するかは、そのクラスの責務で決まる。判断基準を以下にまとめる。

#### ディレクトリ選定フローチャート

```
新クラスの主な責務は？
│
├─ 将棋のルール・盤面ロジック ──→ src/core/
│
├─ 対局進行・ゲーム管理 ──→ src/game/
│
├─ 棋譜データ・フォーマット変換 ──→ src/kifu/
│    └─ フォーマット変換器 ──→ src/kifu/formats/
│
├─ エンジン通信・USIプロトコル ──→ src/engine/
│
├─ 解析（検討・棋譜解析・詰み探索） ──→ src/analysis/
│
├─ 詰将棋（探索と検証・解く・生成） ──→ src/tsume/（solver/・play/・gen/）
│
├─ ネットワーク通信（CSA・P2P） ──→ src/network/（P2P のソケットを使わない部分は src/game/p2p/）
│
├─ ナビゲーション（棋譜移動・分岐） ──→ src/ui/controllers/
│
├─ 盤面操作（クリック・局面編集） ──→ src/board/
│
├─ UI関連
│    ├─ データ表示の同期 ──→ src/ui/presenters/
│    ├─ ユーザー操作のハンドリング・複数コンポーネントの調整 ──→ src/ui/controllers/
│    └─ 動作状態からの規則 ──→ src/ui/policy/（ドックは src/ui/docks/）
│
├─ 音（駒音・秒読み。Qt Multimedia） ──→ src/audio/
│
├─ 部品の組み立て（合成ルート。生成とシグナル接続）・メニューのアクションの接続・
│  利用者操作の振り分け・対局の流れの UI 側 ──→ src/app/
│
├─ ウィジェット（再利用可能なUI部品） ──→ src/widgets/
│
├─ ダイアログ（モーダル/モードレス） ──→ src/dialogs/
│
├─ Qtモデル（QAbstractListModel等） ──→ src/models/
│
├─ 設定・永続化・横断サービス ──→ src/services/
│
├─ ウィジェットの書体・アプリのスタイル・スタイルシート ──→ src/style/
│
├─ 自動化 API ──→ src/automation/
│
├─ CLI・自動化 API・MCP が共有する GUI 非依存の部品（引数の表・エラーの分類・変換）──→ src/headless/
│
├─ CLI（shogiboardq-cli）のコマンド・エンジンの実行器 ──→ src/cli/
│
└─ ログ・エラー通知・共有状態などの土台 ──→ src/common/
```

置き場所は層の規則にも合わせる。下の層は上の層を `#include` しない。下から順に core・common → services → kifu → engine → game → analysis・tsume・network → style → models → widgets → views → board → dialogs → ui → app で、automation・cli は外側の入口である（analysis・tsume・network は互いを参照しない。audio は services の上の横の層で、ui・app だけが使う）。`tests/tst_layer_dependencies.cpp` が `#include` を調べて確かめる（§3.2）。たとえば game のクラスは ui の部品を知らないので、表示や棋譜への反映はシグナルか、上の層が実装するインターフェース（司令塔の棋譜の受け手 `MatchRecordSink` を app の `MatchRecordSession` が実装する、など）で知らせる。

#### 今回の例: 棋譜タグ機能

棋譜タグ機能は以下の3つのクラスで構成すると仮定する。

| クラス | 責務 | 配置先 |
|-------|------|--------|
| `KifuTagModel` | タグデータの管理（追加・削除・検索） | `src/models/` |
| `KifuTagController` | タグ編集の操作の処理（ダイアログを出し、結果を受ける） | `src/ui/controllers/` |
| `KifuTagDialog` | タグ編集ダイアログのUI | `src/dialogs/` |

`KifuTagController`（ui）は `KifuTagModel`（models）と `KifuTagDialog`（dialogs）を参照できるが、逆向きの参照はできない。クラス名は役割に合わせる（`*Presenter` は表示への反映、`*Controller` は利用者操作の処理、`*Coordinator` は複数の部品にまたがる流れ）。タグ編集はメニューからの操作を処理するので `*Controller` とする。

> **ポイント**: ヘッダファイル（`.h`）は対応するソースファイル（`.cpp`）と同じディレクトリに配置する。ソースファイルは `CMakeLists.txt` に列挙しているので、配置先に対応する `SRC_*`（例: `src/models/` なら `SRC_MODELS`）に `.cpp` と `.h` を書き足す（[1.4節](#14-cmakeビルド構成の概要)）。

### 17.2 Deps構造体を持つ新クラスの作成

新しいクラスは第4章で解説した「Deps構造体パターン」に従う。ここでは `KifuTagController` の実装例を示す。

#### ヘッダファイル

```cpp
// src/ui/controllers/kifutagcontroller.h

#ifndef KIFUTAGCONTROLLER_H
#define KIFUTAGCONTROLLER_H

/// @file kifutagcontroller.h
/// @brief 棋譜タグ編集の操作を処理するコントローラの定義

#include <QObject>

class QWidget;
class KifuTagModel;

/**
 * @brief 棋譜タグ編集の操作を処理するクラス
 *
 * 責務:
 * - タグ編集ダイアログの表示制御
 * - ダイアログの結果の受け取り
 *
 * Deps構造体で必要なオブジェクトを受け取る（合成ルートが起動時に1回渡す）。
 */
class KifuTagController : public QObject
{
    Q_OBJECT

public:
    /// 依存オブジェクト
    struct Deps {
        QWidget* parentWidget = nullptr;       ///< 親ウィジェット（必須、非所有）
        KifuTagModel* tagModel = nullptr;      ///< タグモデル（必須、非所有）
    };

    explicit KifuTagController(const Deps& deps, QObject* parent = nullptr);

public slots:
    /// タグ編集ダイアログを表示する（actionEditTags に接続）
    void showTagEditDialog();

signals:
    /// タグ変更の保存を要求する（→ KifuFileController::overwriteKifuFile）
    void saveRequested();

private:
    QWidget* m_parentWidget = nullptr;  ///< 親ウィジェット（非所有）
    KifuTagModel* m_tagModel = nullptr; ///< タグモデル（非所有）
};

#endif // KIFUTAGCONTROLLER_H
```

#### ソースファイル

```cpp
// src/ui/controllers/kifutagcontroller.cpp

/// @file kifutagcontroller.cpp
/// @brief 棋譜タグ編集の操作を処理するコントローラの実装

#include "kifutagcontroller.h"

#include "kifutagmodel.h"
#include "kifutagdialog.h"

// ============================================================
// 初期化
// ============================================================

KifuTagController::KifuTagController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_parentWidget(deps.parentWidget)
    , m_tagModel(deps.tagModel)
{
    Q_ASSERT(m_parentWidget && m_tagModel);
}

// ============================================================
// スロット
// ============================================================

void KifuTagController::showTagEditDialog()
{
    KifuTagDialog dialog(m_tagModel, m_parentWidget);
    // 保存はダイアログで OK を押したときだけ。キャンセルでは棋譜を書き換えない
    if (dialog.exec() == QDialog::Accepted) {
        emit saveRequested();
    }
}
```

**テンプレートの要点**:

| 要素 | ルール |
|------|--------|
| **Deps のフィールド** | 全て `nullptr` または適切なデフォルト値で初期化。必須の依存はコンストラクタで `Q_ASSERT` する |
| **コンストラクタ** | 初期化リストで `Deps` の値をメンバーにコピー。作ったあとに `set*` で依存を注入しない |
| **ファイルヘッダー** | `@file` と `@brief` の2行（commenting-style-guide.md §2） |
| **クラスコメント** | `@brief` + 責務の箇条書き（commenting-style-guide.md §3） |

### 17.3 合成ルート（ドメインモジュール）に部品を追加

部品の生成と依存の設定は、MainWindow ではなく該当するドメインモジュール（`src/app/modules/*module.{h,cpp}`）で行う。部品は起動時に1回だけ作り、`ensure*()` は使わない（[4.2節](#42-合成ルートでの組み立て)、[composition-root.md](composition-root.md)）。

#### 1. 該当モジュールのヘッダにメンバを追加

```cpp
// src/app/modules/recordmodule.h に追加

class KifuTagController;
class KifuTagModel;

class RecordModule : public QObject {
    // ...
    std::unique_ptr<KifuTagModel> m_kifuTagModel;
    std::unique_ptr<KifuTagController> m_kifuTagController;
};
```

> **ポイント**: 前方宣言をヘッダ冒頭の前方宣言セクションに追加する。`#include` ではなく前方宣言を使うことで、ヘッダの依存関係を最小化する。非ウィジェット部品は依存の低い順に `std::unique_ptr` で保持し（逆順 LIFO で安全に破棄）、ウィジェットは `MainWindow` を親にして `QPointer` で保持する。

#### 2. モジュールの生成段階で作る

依存する部品が先にできている順に、モジュールのコンストラクタで1回だけ作る。`Deps` は作るときにコンストラクタへ渡す。

```cpp
// src/app/modules/recordmodule.cpp（コンストラクタ、抜粋）

m_kifuTagModel = std::make_unique<KifuTagModel>();

KifuTagController::Deps td;
td.parentWidget = &window;
td.tagModel = m_kifuTagModel.get();
m_kifuTagController = std::make_unique<KifuTagController>(td);
```

依存する部品は先に作っておく（作った後に `set*` で注入しない）。モデルのように依存のない部品はコンストラクタで作る。

動作状態が要るときは、値を写さずに `AppActivityState` へのポインタ（`&m_core.activity()`）を渡し、部品は使うときに読む。状態を変える部品は `begin()` で `ActivityLease` を受け取る。個々のフィールドへのポインタ（`QString*` など）は渡さない。部品を `std::function<X*()>` のゲッターで渡さない。

#### 3. シグナルをつなぐ

モジュール内のシグナル接続は各モジュールの `wireInternal()`、メニュー項目は `wireMenuActions(Ui::MainWindow&)`、モジュール間をまたぐ接続のみ `MainWindowComposer::wireCrossModule()` に書く（§17.4）。

`tst_structural_kpi` の `appLayerHasNoLazyEnsure` が app 層に `ensure*` がないことを確かめる。テストから部品を読むときは `MainWindow::composer().record()` 等のモジュールアクセサを使う。

### 17.4 シグナル/スロットの接続

シグナル/スロット接続は **`connect()` のメンバー関数ポインタ構文** を使用する。ラムダ式は禁止である（CLAUDE.md の Code Style 参照）。

#### 接続コードの例

```cpp
// src/app/modules/recordmodule.cpp（wireMenuActions。メニュー項目 → 処理する部品のスロット）
connect(ui.actionEditTags, &QAction::triggered,
        m_kifuTagController.get(), &KifuTagController::showTagEditDialog);

// src/app/modules/recordmodule.cpp（wireInternal。部品のシグナル → 同じモジュール内の別部品）
connect(m_kifuTagController.get(), &KifuTagController::saveRequested,
        m_kifuFileController.get(), &KifuFileController::overwriteKifuFile);
```

メニュー・ツールバーの項目とモジュール内の接続は各モジュールが自己完結させ、モジュールをまたぐ接続だけを `MainWindowComposer::wireCrossModule()` に集約する。

#### 接続時の注意事項

| ルール | 理由 | 例 |
|--------|------|-----|
| ラムダ禁止 | 接続の追跡を困難にするため | `connect(a, &A::sig, [this](){...})` は使わない |
| `Qt::UniqueConnection` | 重複接続を防ぐ（同じ接続を二度通りうる場合） | `connect(..., Qt::UniqueConnection)` |
| 接続先のコメント | コードを追わずに接続関係を把握できるようにする | `/// タグ変更の保存を要求（→ KifuFileController）` |

#### 部品が内部に持つ下位の部品の接続

部品が内部に下位の部品を持つ場合は、下位の部品を作るところで、そのシグナルを接続する。app 層の外の部品が自分の中に持つ下位の部品は、必要になったときに作ってよい（下の例）。起動時から要る下位の部品は、持ち主のコンストラクタで作ってつなぐ（実例: `MenuWindowController`・`JosekiWindowController` は、起動時にドックへ入れるメニューウィンドウ・定跡ウィンドウをコンストラクタで作ってシグナルをつなぐ）。app 層の部品は、合成ルートが起動時に作る。

```cpp
void KifuTagController::ensureTagEditor()
{
    if (m_tagEditor) return;

    m_tagEditor = new KifuTagEditor(this);

    // 下位の部品のシグナルを、この部品のスロットで受ける
    connect(m_tagEditor, &KifuTagEditor::tagAdded,
            this, &KifuTagController::onTagAdded);
}
```

### 17.5 設定の宣言の表に設定項目を追加

ダイアログの状態（ウィンドウサイズ、フォントサイズ等）を永続化する場合は、ドメイン別ヘッダーの宣言の表に `Setting<T>` を1行ずつ足す（§12.5、[settings-service.md](settings-service.md)）。getter と setter の組やキー定数は書かない。

#### 1. ドメイン別ヘッダーに宣言を追加

棋譜タグは対局・棋譜の設定なので `gamesettings.h` に置く。

```cpp
// src/services/gamesettings.h — namespace GameSettings 内に追加

/// 棋譜タグダイアログのフォントサイズ（デフォルト: 10）
inline const Setting<int> kifuTagDialogFontSize{"FontSize/kifuTag", 10};

/// 棋譜タグダイアログのウィンドウサイズ（デフォルト: 400x300）
inline const Setting<QSize> kifuTagDialogSize{"SizeRelated/kifuTagDialogSize", QSize(400, 300)};
```

宣言は `inline const` なので `.cpp` への実装は要らない。

#### 2. ダイアログ側で読み込み・保存

```cpp
// src/dialogs/kifutagdialog.cpp

KifuTagDialog::KifuTagDialog(KifuTagModel* model, QWidget* parent)
    : QDialog(parent)
    , m_model(model)
{
    setupUi();

    // 文字の大きさ（初期値を読み、変更のたびに保存する。A-/A+ は決定ボタンの列に作る）
    DialogFontScale::install(this, GameSettings::kifuTagDialogFontSize);

    // 設定の読み込み
    DialogUtils::restoreDialogSize(this, GameSettings::kifuTagDialogSize);
}

void KifuTagDialog::closeEvent(QCloseEvent* event)
{
    // 設定の保存（フォントサイズは DialogFontScale が保存済み）
    DialogUtils::saveDialogSize(this, GameSettings::kifuTagDialogSize);
    QDialog::closeEvent(event);
}
```

ダイアログには `FontSizeHelper` のメンバ、A-/A+ 用の connect やスロット、`applyFontSize()` を書かない。`DialogFontScale` が A-/A+ を `FontSizeControl` で結び、変わるたびに全部品（コンボボックスの一覧・ダイアログのメニューを含む）へ反映する。

- **ボタンの置き場所**: .ui などにダイアログ自身の A-/A+ を置くときは、`Options` の `decrease`・`increase`（大きさの表示があれば `sizeLabel`）に渡す。渡さなければ決定ボタンの列の横に作る
- **大きさ**: `Options::size` に `Setting<QSize>` を渡すと、ダイアログの大きさも開くときに戻し、閉じるときに保存する（上の `restoreDialogSize` / `saveDialogSize` を書かなくてよい）
- **相対の大きさ**: 各部品を元の大きさからの差で拡大・縮小するので、太字や大きめの見出しは作るときに1回だけ相対の大きさを決める。変わるたびに付け直さない
- **追加の調整**: 行の高さなど大きさに合わせた処理は、`install()` が返す部品の `fontSize()`（`FontSizeHelper*`）の `fontSizeChanged` につなぐ（`KifuPasteDialog`・`JishogiScoreDialog` と同じ形）。内容を作り直して後から部品を足したときは `rescale()` を呼ぶ
- **対象外**: 盤面など文字の大きさを自分で決める部品は、プロパティ `dialogFontScaleExcluded` を true にする（`TsumePlayDialog` の盤の `ShogiView` など）

ダイアログ自身の A-/A+ を置き、行の高さも合わせるときは次のように書く。

```cpp
DialogFontScale::Options fontOptions;
fontOptions.decrease = m_fontDecrease;
fontOptions.increase = m_fontIncrease;
fontOptions.sizeLabel = m_fontSizeLabel;
auto* fontScale = DialogFontScale::install(this, GameSettings::kifuTagDialogFontSize, fontOptions);
connect(fontScale->fontSize(), &FontSizeHelper::fontSizeChanged, this, &KifuTagDialog::fitRowHeights);
```

#### 設定項目を追加するときの規約

| 項目 | 規約 |
|------|------|
| **置き場所** | 機能に合うドメイン別ヘッダー（`appsettings.h`・`gamesettings.h`・`analysissettings.h`・`networksettings.h`・`josekisettings.h`・`tsumeshogisettings.h`・`enginedialogsettings.h`・`docksettings.h`） |
| **宣言** | `inline const Setting<T> name{"Group/key", 既定値};` を1行。ドキュメントコメントに既定値を書く。範囲付きは `BoundedSetting<T>`、構造体は `StructSetting<T>`、配列は `ListSetting<T>`・`StructListSetting<T>`（§12.5） |
| **INIキー命名** | `グループ名/キー名` 形式（例: `FontSize/kifuTag`）。キーを変えると保存済みの値は読まれなくなる |
| **読み書き** | `NS::name()` / `NS::name.set(v)` / `NS::name.defaultValue()`。既定値が翻訳文や実行時の場所で決まる項目は `NS::name.valueOr(...)` |
| **関数にする項目** | 宣言の型で表せない処理（古い保存値の引き継ぎ、未保存の項目の代わり、独自の保存形式など）が要るものだけ。`SettingsStore::withReadAccess()`・`withWriteAccess()` を使い、キーはその `.cpp` の中に書く（ヘッダーに出さない） |
| **QSettings の直接構築** | `beginReadArray` / `beginGroup` でグループを開いたまま読み書きする配列データだけ（`QSettings settings(SettingsCommon::settingsFilePath(), QSettings::IniFormat)`） |
| **永続化対象の判断** | ウィンドウサイズ、フォントサイズ、列幅、最後の選択状態など |

### 17.6 tr()による翻訳対応

ユーザーに表示する文字列は全て `tr()` でラップし、翻訳可能にする。

#### tr() の使い方

```cpp
// 基本形: QObject 派生クラス内
setWindowTitle(tr("タグ編集"));

// パラメータ付き
statusBar()->showMessage(tr("%1 件のタグを追加しました").arg(count));

// コンテキスト付き（同じ文字列でも異なるクラスで別の翻訳が必要な場合）
// tr() は自動的にクラス名をコンテキストとして使用する

// QObject 非派生クラスの場合
QCoreApplication::translate("KifuTagDialog", "タグ編集");
```

#### 翻訳で避けるべきパターン

```cpp
// 悪い例: 文字列の連結
label->setText(tr("合計") + ": " + QString::number(count) + tr("件"));

// 良い例: %1 プレースホルダを使う
label->setText(tr("合計: %1 件").arg(count));

// 悪い例: 翻訳不要な文字列を tr() で囲む
qDebug() << tr("Debug message");   // デバッグログは翻訳不要

// 良い例: tr() を付けない
qDebug() << "Debug message";
```

#### lupdate の実行

`tr()` でラップした文字列を追加・変更したら、翻訳ファイルを更新する。

```bash
cmake --build build --target update_translations
```

4言語（`ja_JP`・`en`・`zh_CN`・`zh_TW`）の `.ts` ファイルがまとめて更新される（§16.7）。

#### .ts ファイルの編集

`lupdate` 実行後、`.ts` ファイル内の `type="unfinished"` エントリに翻訳を追加する。

```xml
<!-- resources/translations/ShogiBoardQ_en.ts に追加されるエントリ例 -->
<context>
    <name>KifuTagDialog</name>
    <message>
        <source>タグ編集</source>
        <translation type="unfinished"></translation>  <!-- ← 翻訳を追加 -->
    </message>
</context>
```

翻訳を追加した後:

```xml
<message>
    <source>タグ編集</source>
    <translation>Edit Tags</translation>  <!-- type属性を削除 -->
</message>
```

> **参考**: 翻訳ワークフローの詳細は [第16章](#第16章-国際化i18nと翻訳) を参照。

### 17.7 コメントの記述

[commenting-style-guide.md](commenting-style-guide.md) に従ってコメントを記述する。ここでは新機能追加時に必要なコメントの種類と具体例をまとめる。

#### ファイルヘッダー（§2）

全ての `.h` / `.cpp` ファイルに `@file` と `@brief` を付ける。

```cpp
// .h ファイル
/// @file kifutagcontroller.h
/// @brief 棋譜タグ編集の操作を処理するコントローラの定義

// .cpp ファイル
/// @file kifutagcontroller.cpp
/// @brief 棋譜タグ編集の操作を処理するコントローラの実装
```

#### クラスコメント（§3）

クラス宣言の直前に `@brief` + 責務を記述する。Deps構造体を持つクラスでは、Depsパターンの使用を明記する。

```cpp
/**
 * @brief 棋譜タグ編集の操作を処理するクラス
 *
 * 責務:
 * - タグ編集ダイアログの表示制御
 * - ダイアログの結果の受け取り
 *
 * Deps構造体で必要なオブジェクトを受け取る（合成ルートが起動時に1回渡す）。
 */
class KifuTagController : public QObject
```

#### シグナル・スロットコメント（§5）

接続元または接続先を明示する。

```cpp
signals:
    /// タグ変更の保存を要求する（→ KifuFileController::overwriteKifuFile）
    void saveRequested();

public slots:
    /// タグ編集ダイアログを表示する（actionEditTags に接続）
    void showTagEditDialog();
```

#### メンバー変数（§6）

`///<` で行末コメントを付ける。ポインタは所有権を明記する。

```cpp
private:
    QWidget* m_parentWidget = nullptr;     ///< 親ウィジェット（非所有）
    KifuTagModel* m_tagModel = nullptr;    ///< タグモデル（非所有）
```

#### .cpp 内のインラインコメント（§9）

**Why（なぜ）** を書く。コードの繰り返しは書かない。

```cpp
// 良い例: なぜそうするかを説明
// 保存はダイアログで OK を押したときだけ。キャンセルでは棋譜を書き換えない
if (dialog.exec() == QDialog::Accepted) {
    emit saveRequested();
}

// 悪い例: コードの繰り返し
// ダイアログを表示する  ← 見れば分かる
dialog.exec();
```

#### セクション区切り（§8）

```cpp
// .h 内
public:
    // --- 初期化 ---
    explicit KifuTagController(const Deps& deps, QObject* parent = nullptr);

    // --- 操作 ---
    void showTagEditDialog();

// .cpp 内
// ============================================================
// 初期化
// ============================================================

KifuTagController::KifuTagController(const Deps& deps, QObject* parent)
```

### 17.8 チェックリスト

新機能の追加が完了したら、以下の項目を確認する。

#### コーディング規約チェック

| # | 確認項目 | 参照 |
|---|---------|------|
| 1 | `connect()` でラムダ式を使っていないか | CLAUDE.md Code Style |
| 2 | `std::as_const()` でQt コンテナの detach を防いでいるか | CLAUDE.md Code Style |
| 3 | コンパイラ警告が出ていないか（`-Wall -Wextra -Wpedantic -Wshadow -Wconversion`） | CLAUDE.md Code Style |
| 4 | `tr()` でユーザー向け文字列をラップしているか | 第16章、§17.6 |
| 5 | commenting-style-guide.md に従ったコメントを書いたか | §17.7 |

#### 設計パターンチェック

| # | 確認項目 | 参照 |
|---|---------|------|
| 6 | `Deps` 構造体で依存を注入しているか | 第4章 §4.1 |
| 7 | 部品を該当するドメインモジュールに足し、起動時に1回だけ作っているか（app 層に `ensure*()` を置かない） | 第4章 §4.2 |
| 8 | 依存をポインタで渡しているか（`std::function<X*()>` のゲッターを使わず、動作状態は `AppActivityState` を指す） | 第4章 §4.2 |
| 9 | MainWindowへのロジック追加を最小限にしているか | CLAUDE.md Design Principles |
| 10 | ポインタの所有権をコメントで明記しているか | commenting-style-guide.md §6 |

#### 設定の永続化チェック

| # | 確認項目 | 参照 |
|---|---------|------|
| 11 | ダイアログのウィンドウサイズを保存しているか（`DialogUtils::restoreDialogSize` / `saveDialogSize`） | CLAUDE.md Settings Update Guidelines |
| 12 | フォントサイズ調整機能がある場合、サイズを保存しているか（ダイアログは `DialogFontScale::install` に、パネルは `FontSizeHelper` に宣言を渡し、ボタンは `FontSizeControl` で結ぶ） | CLAUDE.md Settings Update Guidelines |
| 13 | テーブル/リストの列幅を保存しているか（該当する場合） | CLAUDE.md Settings Update Guidelines |
| 14 | コンボボックス等の選択状態を保存しているか（該当する場合） | CLAUDE.md Settings Update Guidelines |

どの項目も、getter と setter の組ではなく `Setting<T>` の宣言1行で足す。関数にするのは処理が要る項目だけ（§17.5）。

#### 翻訳チェック

| # | 確認項目 | 参照 |
|---|---------|------|
| 15 | `update_translations` ターゲット（`lupdate`）を実行して `.ts` ファイルを更新したか | CLAUDE.md Translation Guidelines |
| 16 | 4言語の `.ts` ファイルの `type="unfinished"` エントリに翻訳を追加し、未翻訳が0件か | 第16章 §16.2、§16.7 |
| 17 | デバッグログやINIキー等の翻訳不要な文字列に `tr()` を付けていないか | §17.6 |

#### ビルド・動作確認チェック

| # | 確認項目 | 手順 |
|---|---------|------|
| 18 | ビルドが通るか | `cmake --build build` |
| 19 | clang-tidy の警告が出ていないか | `cmake -B build -DENABLE_CLANG_TIDY=ON && cmake --build build` |
| 20 | 追加した機能が正常に動作するか | `./build/ShogiBoardQ` で手動確認 |

#### 全手順のまとめ

```
新機能の追加手順

① ファイル配置先を決定（§17.1 のフローチャート参照）
     │
② ヘッダ / ソースファイルを作成（§17.2）
   ├─ Deps 構造体を定義
   ├─ コンストラクタを実装（Deps の値をメンバーへ）
   └─ スロットメソッドを実装
     │
③ 合成ルートに部品を追加（§17.3）
   ├─ 該当するドメインモジュール（src/app/modules/）のヘッダーにメンバーを宣言
   ├─ モジュールのコンストラクタで、Deps を渡して1回だけ作る
   └─ CMakeLists.txt の SRC_* に新しいファイルを列挙（§1.4）
     │
④ シグナル / スロット接続を追加（§17.4）
   ├─ メニューの項目は wireMenuActions()、部品どうしは wireInternal()・wireCrossModule()
   └─ connect() はメンバー関数ポインタ構文のみ
     │
⑤ 設定の宣言の表に設定項目を追加（§17.5）
   ├─ ドメイン別ヘッダーに Setting<T> を1行ずつ宣言
   └─ ダイアログで読み込み / 保存（DialogFontScale・DialogUtils に宣言を渡す）
     │
⑥ tr() で翻訳対応（§17.6）
   ├─ ユーザー向け文字列を tr() でラップ
   ├─ lupdate を実行
   └─ .ts ファイルに翻訳を追加
     │
⑦ コメントを記述（§17.7）
   └─ commenting-style-guide.md に準拠
     │
⑧ チェックリストで最終確認（§17.8）
   └─ ビルド → clang-tidy → 動作確認
```

<!-- chapter-17-end -->

---

<!-- chapter-18-start -->
## 第18章 用語集・索引

本章は、ShogiBoardQの開発において頻出する将棋用語・技術略語を整理し、全クラスとファイルの逆引き索引を提供する。

---

### 18.1 将棋用語 日英対応表

| 日本語 | 英語 | SFEN/USI表記 | 補足 |
|--------|------|-------------|------|
| 先手（せんて） | Black / First player | `b` | SFEN手番表記。先に指す側 |
| 後手（ごて） | White / Second player | `w` | SFEN手番表記 |
| 玉将（ぎょくしょう） | King | `K` / `k` | 先手=`K`、後手=`k` |
| 飛車（ひしゃ） | Rook | `R` / `r` | 成ると竜王（`+R`） |
| 角行（かくぎょう） | Bishop | `B` / `b` | 成ると竜馬（`+B`） |
| 金将（きんしょう） | Gold | `G` / `g` | 成りなし |
| 銀将（ぎんしょう） | Silver | `S` / `s` | 成ると成銀（`+S`） |
| 桂馬（けいま） | Knight | `N` / `n` | 成ると成桂（`+N`） |
| 香車（きょうしゃ） | Lance | `L` / `l` | 成ると成香（`+L`） |
| 歩兵（ふひょう） | Pawn | `P` / `p` | 成ると「と金」（`+P`） |
| 成る（なる） | Promote | `+`（USI末尾） | 例: `7c7b+` |
| 不成（ならず） | Non-promote | （`+`なし） | 例: `7c7b` |
| 持ち駒（もちごま） | Hand pieces / Pieces in hand | SFEN第3フィールド | 例: `S2Pb2p` |
| 王手（おうて） | Check | — | 玉が取られる状態 |
| 詰み（つみ） | Checkmate | `mate` | USIの`score mate N` |
| 千日手（せんにちて） | Repetition | — | 同一局面4回で引き分け |
| 入玉（にゅうぎょく） | Entering King | — | 玉が敵陣に入ること |
| 持将棋（じしょうぎ） | Impasse / Jishogi | — | 両玉入玉で点数判定 |
| 投了（とうりょう） | Resignation | — | 負けを宣言 |
| 中断（ちゅうだん） | Adjournment / Break | — | 対局の一時停止 |
| 筋（すじ） | File | 1〜9（右→左） | 縦の列。9が左端 |
| 段（だん） | Rank | 1〜9 / a〜i | 横の行。1（a）が先手側 |
| 棋譜（きふ） | Kifu / Game record | — | 指し手の記録 |
| 定跡（じょうせき） | Joseki / Opening book | — | 定番の序盤手順 |
| 検討（けんとう） | Consideration / Analysis | — | エンジンによる局面分析 |
| 読み筋（よみすじ） | Principal Variation (PV) | `pv`（USI info） | エンジンの最善手順 |
| 評価値（ひょうかち） | Evaluation score | `score cp N` | センチポーン単位 |
| 秒読み（びょうよみ） | Byoyomi | `byoyomi` | 持ち時間後の秒数制限 |
| 手数（てすう） | Move number / Ply | SFEN第4フィールド | 何手目かの番号 |
| 駒台（こまだい） | Piece stand | — | 持ち駒の置き場 |
| 打つ（うつ） | Drop | `P*3d`（USI） | 持ち駒を盤上に置く |

---

### 18.2 略語一覧

| 略語 | 正式名称 | 意味 | 参照章 |
|------|---------|------|--------|
| **SFEN** | Shogi Forsyth-Edwards Notation | 局面を1行テキストで表現する記法。FEN（チェス）の将棋版 | 第2章 §2.3 |
| **USI** | Universal Shogi Interface | 将棋エンジンとGUI間の通信プロトコル。UCI（チェス）の将棋版 | 第2章 §2.4, 第7章 |
| **CSA** | Computer Shogi Association | コンピュータ将棋協会。ネットワーク対局プロトコルおよび棋譜形式の名称 | 第2章 §2.5, 第12章 |
| **PV** | Principal Variation | エンジンが示す最善手順（読み筋） | 第7章 §7.7, 第9章 |
| **MultiPV** | Multiple Principal Variations | 複数の候補手を同時に表示する機能 | 第9章 §9.1 |
| **KIF** | 棋譜ファイル（Kifu File） | 日本語表記の棋譜形式。柿木将棋が起源 | 第2章 §2.5 |
| **KI2** | 棋譜ファイル2（Kifu File 2） | KIFの改良版。座標を省略し日本語のみで表記 | 第2章 §2.5 |
| **JKF** | JSON Kifu Format | JSON形式の棋譜フォーマット | 第2章 §2.5 |
| **USEN** | URL-Safe Encoded Notation | URL安全な棋譜エンコード形式 | 第2章 §2.5 |
| **MVP** | Model-View-Presenter | UI設計パターン。Model→Viewの同期をPresenterが担当 | 第4章 §4.5 |
| **Deps** | Dependencies（依存構造体） | 依存注入用のPOD構造体パターン | 第4章 §4.1 |
| **MOC** | Meta-Object Compiler | Qtのメタオブジェクトコンパイラ。シグナル/スロットを処理 | 第4章 |
| **INI** | Initialization File | Windows形式の設定ファイル。`Setting<T>` の宣言の表で読み書きする | 第12章 §12.5 |

---

### 18.3 クラス名逆引き一覧

全主要クラス・名前空間をアルファベット順に掲載する。「種別」列の凡例: C=クラス, S=構造体（値型）, NS=名前空間。

| 名前 | 種別 | ディレクトリ | 説明 | 解説章 |
|------|------|-------------|------|--------|
| AnalysisComment | S | kifu | 棋譜のコメントに書く、1局面の解析結果（「#項目=値」の行と値の対応） | 第9章 |
| AnalysisOptions | S | analysis | 検討・詰み探索の開始オプション | 第9章 |
| AnalysisResultsPanel | C | widgets | 棋譜解析の結果ドックの中身（操作列 `KifuAnalysisControlBar`・絞り込みの帯 `KifuAnalysisFilterBar`・結果の表 `KifuAnalysisTableView`・境目 `KifuAnalysisSplitter` などを並べる） | 第9章, 第11章 |
| AnalysisSession | C | analysis | 検討・詰み探索（1つのエンジンで局面を調べる）のセッション | 第9章 |
| AnalysisSettings | NS | services | 解析・検討の設定の宣言の表 | 第9章, 第12章 |
| ActionBinding | NS | widgets | パネルのチェックと切り替えの `QAction` の結び付け（思考ドック・検討タブ・定跡ウィンドウで共通） | 第11章 |
| ActivityLease | C | common | 動作状態を持つ権利（`AppActivityState::begin()` が返す move-only の値。手放すと待機中に戻す） | 第3章, 第14章 |
| AppActivityState | C | common | アプリの動作状態（待機・対局・解析・検討・詰み探索・通信対局・局面編集）の正本 | 第3章, 第14章 |
| AppCapabilities | S | ui/policy | 動作状態と対局の文脈（`Context`）から求める機能の可否の値（`compute()`。`UiStatePolicyManager` と `OperationPolicy` が使う） | 第6章, 第14章 |
| ApplicationTranslations | C | services | 起動時の言語の決定と翻訳ファイルの読み込み | 第16章 |
| AppearanceSettings | NS | style | 対局画面の外観（駒のセット・配色・見た目）と外観ダイアログの設定の宣言の表 | 第12章 |
| AppearanceState | S | style | 外観（駒のセット・配色・見た目）をまとめた値（正本は `BoardAppearance`） | 第12章 |
| AppPaths | NS | services | 設定・データ・キャッシュの置き場所（環境変数で別の場所へ切り替えられる） | 第12章 |
| AppSettings | NS | services | アプリ全般の設定の宣言の表（`Setting<T>`） | 第12章 |
| AppToolTipFilter | C | widgets | アプリ全体のツールチップフィルタ | 第11章 |
| AutomationActionPolicy | NS | automation | 自動化 API が実行してよい QAction の許可リスト | 第14章 |
| AutomationContext | S | automation | 自動化 API のメソッド実装に渡すアプリ側の状態と部品 | 第14章 |
| AutomationDispatcher | C | automation | JSON-RPC 2.0 の解析とメソッド表（GUI 非依存）。呼ぶ前に引数を `AutomationMethodSpecs` で検査し既定値を補う | 第14章 |
| AutomationInput | NS | automation | 自動化 API が送る通常のマウス入力（`sendClick()`・`sendDrag()`） | 第14章 |
| AutomationInteractions | NS | automation | 応答の後に行う UI 操作の予約（`queue()`）・実行直前の再検査・結果の記録（`status()`。`ui.interaction`） | 第14章 |
| AutomationMethodSpecs | NS | headless | 自動化 API の全メソッドの引数の表（`all()`・`find()`） | 第14章 |
| AutomationServer | C | automation | 自動化 API のローカルソケットサーバー（改行区切り JSON-RPC 2.0） | 第4章, 第14章 |
| AutomationWidgetAdapters | NS | automation | 部品の型ごとの読み（`describe()`。`widget.text`）と書き（`writer()`。`widget.setValue`）の表 | 第14章 |
| BoardChromeWidget | C | views | 盤に重ねる対局者カード（先手・後手の `PlayerCard`。`card(Turn)`）・編集用ボタン・駒箱の先後切り替え | 第11章 |
| BoardCoordinates | NS | core | 盤面表示の座標（駒台は筋10・11、駒箱は筋12）と駒・USI の指し手の対応 | 第5章 |
| BoardGeometry | C | views | 盤・マス・駒台のセル・座標の文字・対局者カードの位置（マスの大きさ・反転・筋と段の数から1度だけ計算する変えない値。ウィジェット座標） | 第11章 |
| BoardImageRenderer | C | cli | 盤面画像の描画（render-board） | 第13章 |
| BoardInputRoute | C | board | 盤で指した手の行き先のインターフェース（`acceptsInput()`・`isEditing()`・`submit()`・`cycle()`） | 第13章 |
| BoardInteractionController | C | board | 盤のクリックを移動元・移動先にして行き先へ渡す操作、クリックを手番の側の手にする処理（成り・不成の尋ね方を含む。`moveFromClick()`）と、ハイライト制御 | 第13章 |
| BoardArrowActions | C | ui/presenters | 盤の矢印を出すかの4つの切り替え（手番側・先読み側・検討・定跡手）の `QAction` と、その保存 | 第9章, 第10章 |
| BoardMoveController | C | ui/controllers | 主画面の `BoardInputRoute`。盤で指した手を、動作状態に合わせて処理する（局面編集・棋譜の変化の記録・通信対局・対局） | 第10章, 第15章 |
| BoardResizeGrip | C | views | 主画面の盤の右下の角に置く、大きさを変えるつまみ（ドラッグした角の位置を知らせるだけ） | 第10章, 第11章 |
| BoardSquare | S | core | 盤のマス（筋・段）の値型 | 第5章 |
| BoardStaticLayer | C | views | 盤面のうち局面によらない部分（盤・マス・罫線・駒台の木肌など）の画像と、筋・段の文字の描き方（`drawCoordinates`。盤と詰将棋問題一覧のプレビューで共通） | 第11章 |
| BoardViewerWidget | C | views | 盤と縮小・拡大・回転・局面送り（読み筋盤・局面集ビューア・詰将棋を解く画面・外観の見本で共通） | 第11章 |
| BoardSyncController | C | ui/controllers | 表示中の手の局面に盤を合わせ、指し手のハイライトと手番を示す | 第10章 |
| BranchNodeItem | C | widgets | 分岐ツリーの図の1手（開始局面を含む）の図形 | 第11章 |
| BranchTreeEditController | C | ui/controllers | 分岐ツリーの右クリックメニューからの分岐の編集と、盤上の変化の記録 | 第10章 |
| BranchTreeLayout | S | widgets | 分岐ツリーの行（変化）の折りたたみと段の割り当て（描画に依存しない値型） | 第11章 |
| BranchTreeView | C | widgets | 分岐ツリーの図（ツリーの変更を受けて描き直す・表示中の手の強調・クリックとキー操作。外とはノード ID でやり取りする） | 第11章, 第13章 |
| BuiltinEngineDefaults | NS | engine | 内蔵エンジンの最初の設定（スレッド数・ハッシュ。設定が保存されていなければ起動時に1回だけ保存） | 第7章 |
| CandidateArrowPresenter | C | ui/presenters | 検討と対局のエンジンの読み（検討の表・思考の表）と定跡手を盤上の矢印にする | 第9章, 第10章 |
| ChangeEngineSettingsDialog | C | dialogs | エンジン設定変更ダイアログ | 第11章 |
| CliCommandSpecs | NS | cli | `shogiboardq-cli` の全コマンドの引数の表（引数名は MCP のツールと同じ。オプション名は引数名の `_` を `-` にしたもの、旧名・`--no-<名前>`・`--params-json` も受ける。`parse()`・`usage()`） | 第14章 |
| ClockTimeSource | C | engine | ローカル対局の対局時計から読むエンジンの時間の出どころ（`MatchTimeSource` の実装。`MatchCoordinator` が持つ） | 第7章 |
| CollapsibleGroupBox | C | widgets | 折りたたみ可能なグループボックス | 第11章 |
| ColorSchemeController | C | ui/controllers | 「設定」→「画面の配色」（選んだ配色の保存と、再起動の知らせ） | 第10章 |
| ColumnWidthMemory | C | widgets | 利用者が決めた列幅の覚えと保存（0 は自動、正の値は利用者の幅。表の見出しに付ける） | 第11章 |
| CommentController | C | ui/controllers | 表示中の手のコメント・しおりの表示と編集、別の手へ移る前の未更新のコメントの確認 | 第14章 |
| ConcealCover | C | widgets | パネルを覆って中身を見せない板 | 第11章 |
| ConsecutiveGameSeries | C | game | エンジン同士の連続対局（局数・手番の入れ替え・次局の計画） | 第6章 |
| ConsiderationSettings | S | services | 検討の条件の値（エンジン・時間・候補手の数。範囲もここ。`analysissettings.h`） | 第9章 |
| ConsiderationPanel | C | widgets | 検討ドックの中身（ツールバー・エンジン情報・候補手の表）。設定の正本と実行の状態（`RunState`）を持つ | 第9章, 第11章 |
| ConsiderationUiController | C | ui/controllers | 検討タブの開始・中止・条件の変更・エンジン設定を検討のセッションへ伝える | 第9章, 第10章 |
| CsaClient | C | network | CSAプロトコル通信クライアントの窓口（行の読み書きは `LineSocketTransport`、行の処理は `CsaProtocolSession`） | 第12章 |
| CsaExporter | C | kifu/formats | CSA形式の書き出し | 第8章 |
| CsaGameChannel | C | network | 通信対局の窓口（`GameChannel` の実装。操作はサーバーへ送り、入玉宣言の成否はサーバーが判定する） | 第6章, 第12章 |
| CsaGameCoordinator | C | network | CSAネットワーク対局の統合調整（盤・時計・棋譜・動作状態は `LiveMatchDriver`、自分のエンジンは `NetworkEnginePlayer`） | 第12章 |
| CsaGameDialog | C | dialogs | CSA対局接続ダイアログ | 第11章 |
| CsaGameProgress | S | network | 通信対局1局ぶんの進行（手順 `RecordLine`・持ち時間・消費時間） | 第12章 |
| CsaGameSummary | S | network | 対局条件（Game_Summary）の値。持時間は `CsaGameSummary::Time` | 第12章 |
| CsaGameSummaryReader | C | network | Game_Summary を1行ずつ読み、読み終え・上限超えを状態で返す | 第12章 |
| CsaGameUiController | C | ui/controllers | 通信対局の開始（接続ダイアログ・待機ダイアログ）と、開始・終局の画面への反映（棋譜・自動保存は `MatchRecordSession`） | 第10章, 第12章 |
| CsaLogPanel | C | widgets | CSA通信ログドックの中身（`LogPanel` の派生。接続状態・接続中だけ送れるコマンド） | 第11章, 第12章 |
| CsaProtocolSession | C | network | CSA サーバープロトコルの Sans-I/O の状態機械（ソケット・タイマーを持たず、受けた行から段階の遷移と効果を返す） | 第12章 |
| LogPanel | C | widgets | 通信ログのパネルの共通部分（USI・CSA） | 第11章 |
| CsaMoveConverter | NS | network | CSA と USI の指し手の変換（`toCsa`・`toUsi`） | 第12章 |
| CsaToSfenConverter | C | kifu/formats | CSA形式→SFEN変換器 | 第8章 |
| CsaWaitingDialog | C | dialogs | CSA接続待機ダイアログ | 第11章 |
| DialogLauncher | C | ui/controllers | メニューから開くダイアログの起動 | 第10章 |
| DialogFontScale | C | widgets | ダイアログの A-/A+ と保存（全ダイアログ共通。元の大きさからの差で拡大・縮小する） | 第11章, 第17章 |
| DialogUtils | NS | widgets | ダイアログの大きさの保存・復元、文字の大きさの適用 | 第11章 |
| DockLayoutManager | C | ui/docks | 名前付きレイアウト・起動時のレイアウト・ドックの固定 | 第10章 |
| DockRegistry | C | ui/docks | ドックの表（`DockSpec`）からの作成・規定の配置・状態の保存と復元 | 第10章, 第14章 |
| DockSettings | NS | services | ドックの状態（`DockState`。浮動・表示・位置）・固定・名前付きレイアウトの設定 | 第12章 |
| EditActions | C | widgets | 元に戻す〜貼り付けの5つの `QAction`（標準ショートカット・ツールチップ・ボタン。コメント欄・対局情報で共通） | 第11章 |
| ElideLabel | C | widgets | テキスト省略表示ラベル | 第11章 |
| EngineAnalysisRunner | C | analysis | 局面の列を1つのエンジンで順に解析する実行器（借りた `UsiEngineSession` を使う。GUI の棋譜解析と CLI の analyze・analyze-kifu で共通） | 第9章 |
| EngineDisplayPresenter | C | ui/presenters | エンジンの表示の持ち主（枠 E1・E2 とモデルの結び・検討の表示・2つ目のエンジン欄・評価値グラフの系列名・表示の消去） | 第9章, 第10章 |
| EngineInfoWidget | C | widgets | 思考の表の上のエンジン情報の帯（項目の幅は書体だけで決める） | 第11章 |
| EngineLease | C | engine | 枠のエンジンを使う権利（move-only。`EngineSlots::acquire()` が返し、手放すと枠を空ける） | 第6章 |
| EngineMoveDelay | S | engine | 人間と指すエンジンが、指すまでに置く間 | 第7章 |
| EngineSlots | C | engine | エンジンの枠 E1・E2 の生成・起動・破棄と手番との対応（対局・検討・棋譜解析・通信対局で共有。使う側には `EngineLease` を渡し、取り上げたら `engineRevoked`） | 第6章 |
| EngineSelectionSettings | NS | services | 登録エンジン一覧の検索（名前・パス）と機能ごとに選んだエンジンの保存 | 第7章 |
| EngineMoveValidator | C | core | 合法手判定・合法手の一覧 | 第2章, 第5章 |
| EngineOptionDescriptions | C | dialogs | USIエンジンオプション説明データベース | 第7章 |
| EnginePosition | C | core | エンジン内部の局面データ（`fmv` の合法手生成が使う） | 第5章 |
| EngineProcessManager | C | engine | エンジンプロセスのライフサイクル管理 | 第7章 |
| EngineProfileStore | NS | services | 登録エンジンの設定（一覧・USIオプション・先読みの設定）の保存形式を知る唯一の場所 | 第7章 |
| EngineRegistrationDialog | C | dialogs | エンジン登録・設定ダイアログ | 第11章 |
| EngineRegistrationHandler | C | engine | エンジン登録（usi〜usiok の問い合わせ・オプションの解析・登録一覧 `RegisteredEngines` と設定の保存） | 第7章 |
| EngineSearchStatus | S | engine | エンジンの探索状況（探索中の手・深さ・ノード数・NPS・ハッシュ使用率）の値 | 第7章 |
| EngineSelector | C | widgets | 登録エンジンを選ぶ部品（コンボ・「設定」ボタン・未登録の案内・選択の保存。設定ダイアログは `settingsRequested` で受け手に頼む） | 第11章 |
| EngineSettingsOptionHandler | C | dialogs | エンジン設定オプションのウィジェット生成・データ管理 | 第11章 |
| EngineVsEngineStrategy | C | game | エンジン対エンジンの Strategy | 第6章 |
| ErrorBus | C | common | アプリ全体のエラー通知イベントバス（シングルトン） | 第4章, 第12章 |
| ErrorKinds | NS | headless | CLI・自動化 API・MCP で共有するエラーの分類（enum `ErrorKind`）と、語（slug）・JSON-RPC のコードの表（`slug()`・`rpcCode()`・`toJson()`） | 第14章 |
| EvaluationChartWidget | C | widgets | 評価値グラフチャートウィジェット（`EvaluationSeries` を描くだけ） | 第11章 |
| EvaluationChartRange | N | widgets | 評価値グラフの軸の範囲と目盛りの計算（`compute()` が `EvaluationChartAxes` を返す） | 第11章 |
| EvaluationChartSettingsDialog | C | dialogs | 評価値グラフの表示設定のダイアログ | 第11章 |
| EvaluationGraphPresenter | C | ui/presenters | 評価値グラフの点の書き手（対局・通信対局・棋譜解析）と表示中の手数 | 第10章 |
| EvaluationSeries | C | models | 評価値グラフの点（先手から見た評価値の列が2本・系列名・解析した手順の番号） | 第10章 |
| FixedTimeSource | C | engine | 決まった残り時間を返すエンジンの時間の出どころ（時計のない対局・テスト） | 第7章 |
| FlowLayout | C | widgets | フロー（折り返し）レイアウトマネージャ | 第11章 |
| FontSizeControl | C | widgets | A-/A+ のボタンの組（文字・見た目・説明・範囲の端での無効化） | 第11章 |
| FontSizeHelper | C | widgets | 文字の大きさ（A-/A+）の状態・範囲・保存と変更の通知 | 第11章 |
| GameBoard | C | game | 対局の盤（合法手の検証と指し手の適用、指した手を棋譜の1行に。着手確定の知らせ） | 第6章 |
| GameChannel | C | game | 対局相手の窓口のインターフェース（盤の手・投了・中断・即指し・入玉宣言をローカル対局・通信対局・P2P対局で同じ操作に。実装は `LocalGameChannel`・`CsaGameChannel`・`P2pGameChannel`） | 第6章 |
| GameChannels | C | game | ローカル・通信・P2P対局の窓口の組と、今の動作状態で使う窓口 `active()`（棋譜の受け手は `setRecordSinkAll()` で渡す） | 第6章, 第14章 |
| GameInfo | NS | kifu/model | 対局情報の規則（対局者の見出し・手合割の値） | 第8章 |
| GameInfoEditModel | C | models | 対局情報の表の中身・編集の履歴 | 第11章 |
| GameInfoPane | C | widgets | 対局情報ドックの中身（ツールバー＋表） | 第11章 |
| GameModeStrategy | C | game | 対局モード別の手番の進め方（人間対人間・人間対エンジン・エンジン対エンジン） | 第6章 |
| GameResultPanel | C | widgets/panels | 終局の結果の帯（棋譜欄の上。見出し・説明と「もう一局」「棋譜解析」など） | 第11章 |
| GameResultPresenter | C | ui/presenters | 終局の結果の帯を出し、次の対局の開始・棋譜の置き換えで消す | 第10章 |
| GameSettings | NS | services | 対局・棋譜の設定の宣言の表 | 第12章 |
| GameStartOptionsBuilder | C | game | 対局開始ダイアログの値から、対局の開始の計画（局面・対局者・時間・連続対局）を作る | 第6章 |
| GameStartPlan | S | game | 対局の開始の計画（開始の設定・時間・開始前の整え方・連続対局） | 第6章 |
| GlobalToolTip | C | widgets | グローバルツールチップ表示ウィジェット | 第11章 |
| Handicaps | NS | core | 手合割（名前・JKF の preset・開始局面）の表と、局面の手合割（`of`・`ofStart`・`isHirate`） | 第8章 |
| OperationPolicy | C | ui/policy | 盤を人間が操作できる手番か・対局が進行中かの判定 | 第6章 |
| HumanVsEngineStrategy | C | game | 人間対エンジンの Strategy | 第6章 |
| HumanVsHumanStrategy | C | game | 人間対人間の Strategy | 第6章 |
| ImageExportController | C | ui/controllers | 盤・評価値グラフの画像のクリップボードへのコピーと、形式を選んだファイルへの保存 | 第13章 |
| ImageFileWriter | NS | style | 画像ファイルの書き出し（形式の一覧・名前の正規化・JPEG/WebP の品質。画像の保存・スクリーンショット・CLI の盤面画像で共通） | 第13章 |
| InterruptedGameState | S | game | 中断したローカル対局の状態（アプリ起動中だけ保持する） | 第6章 |
| ItemTextDelegate | C | widgets | 項目の文字を、配置を覚えて描くデリゲート | 第11章 |
| JishogiCalculator | C | core | 持将棋の点数計算と宣言の判定（`judge()` が `Verdict` を返す。駒の点数・敵陣に要る駒の数 `kRequiredPiecesInCamp`・点数の閾値はここだけ。文言は `NyugyokuJudgement`・`JishogiScoreDialog` が作り、数はここから入れる） | 第12章 |
| JishogiScoreDialog | C | dialogs | 持将棋の点数ダイアログ（`showFor()` が局面から点数と王手を計算して開く） | 第10章 |
| JkfExporter | C | kifu/formats | JKF形式の書き出し | 第8章 |
| JkfToSfenConverter | C | kifu/formats | JKF形式→SFEN変換器 | 第8章 |
| JosekiBook | C | kifu/joseki | 定跡のデータの値型（局面のキー（`SfenUtils::normalizeSfenKey()`）から局面の登録（登録したときの SFEN・定跡手）を引く表1つ。棋譜で指された手を数えるのは `addPlayedMove()`）。読み書きは `JosekiBookFile::load()`・`save()` | 第8章, 第11章 |
| JosekiBookController | C | ui/controllers | 定跡ウィンドウからの定跡の操作（ファイル・定跡手・マージ・ドロップ・閉じるときの確認） | 第10章 |
| JosekiBookSession | C | kifu/joseki | 開いている定跡ファイル（`JosekiBook` の値・変更状態・読み書き） | 第8章, 第11章 |
| JosekiCourseDialog | C | dialogs | 定跡学習のコース一覧（説明は `JosekiCourseDetailPane`） | [joseki-study.md](joseki-study.md) |
| JosekiCourseLibrary | C | kifu/joseki/study | コースごとの学習の状況と絞り込みの規則 | [joseki-study.md](joseki-study.md) |
| JosekiMergeDialog | C | dialogs | 定跡結合ダイアログ | 第11章 |
| JosekiMoveDialog | C | dialogs | 定跡手入力ダイアログ（値は `setEntry()`・`entry()`） | 第11章 |
| JosekiMoveBoard | C | dialogs | 定跡手ダイアログの盤（`BoardInputRoute` の行き先。指した手を `movePlayed` で知らせる） | 第11章 |
| JosekiMoveInputWidget | C | dialogs | 定跡手の入力欄（局面の合法手を画面の表記で並べた一覧。データは USI） | 第11章 |
| JosekiStudyCoordinator | C | analysis | 定跡学習の進行（出題・相手の応手・反撃の再生・定跡外の手の解析） | [joseki-study.md](joseki-study.md) |
| JosekiStudyDialog | C | dialogs | 定跡学習の画面（上段の帯 `JosekiStudyTopBar`・盤 `JosekiStudyBoard`・右側 `JosekiStudySidePanel` を並べる） | [joseki-study.md](joseki-study.md) |
| JosekiStudySession | C | kifu/joseki/study | 解説とドリルの状態機械（見ている手順は値 `JosekiGuidedLine`、ドリル1回分の手と成績は値 `JosekiDrillRun`） | [joseki-study.md](joseki-study.md) |
| JosekiPositionBar | C | widgets | 定跡ウィンドウの局面の行（SFEN とコピー・手数違いの登録・定跡を外れた手） | 第11章 |
| JosekiStatusBar | C | widgets | 定跡ウィンドウの下端の状態表示（ファイルの場所・件数・未保存の札） | 第11章 |
| JosekiToolBar | C | widgets | 定跡ウィンドウの操作列（ボタン・メニュー・表示のチェック） | 第11章 |
| JosekiTreeWindow | C | widgets | 定跡ツリーのパネル（操作列 `JosekiTreeToolBar`・局面送り `JosekiTreeNavigationBar`・パンくず `JosekiTreeBreadcrumbBar`・ミニ盤面の枠 `JosekiTreePreviewPane` を並べる） | 第11章 |
| JosekiTreeView | C | widgets | 定跡ツリーの図（行の並びと折りたたみ `JosekiTreeRows`・図形 `JosekiTreeDiagram`・検索 `JosekiTreeSearch` を使う） | 第11章 |
| JosekiWindow | C | widgets | 定跡ドックの中身（定跡手の表と操作。操作は意図のシグナルで知らせる） | 第11章 |
| JosekiWindowController | C | ui/controllers | 定跡ウィンドウの表示・更新と、選んだ定跡手の着手の要求 | 第10章 |
| Ki2Exporter | C | kifu/formats | KI2形式の書き出し | 第8章 |
| Ki2Lexer | NS | kifu/formats | KI2形式固有の行の字句解析（指し手の行・「まで…」の結果の行） | 第8章 |
| KifExporter | C | kifu/formats | KIF形式の書き出し | 第8章 |
| KifLineBuilder | C | kifu/formats | 棋譜の読み込みで1本の手順を組み立てる（全形式で共通。指しながら `RecordEntry` を作る） | 第8章 |
| KifMoveGrammar | NS | kifu/formats | KIF・KI2 の指し手の文字列の文法（`MoveText`・`parseMoveText()`・`resolve()`） | 第8章 |
| KifMoveText | NS | kifu/model | KIF 形式の指し手の文字列（ヘッダーオンリー） | 第5章 |
| KifParseResult | S | kifu/model | 棋譜の変換器が返す、本譜と変化の解析結果 | 第8章 |
| KifuTextDecoder | NS | kifu/model | KIF形式ファイルの読み込み | 第8章 |
| KifTextParser | NS | kifu/formats | KIF・KI2 のテキストを読む（`parseKif`・`parseKi2`。行の分類・変化の区切り・開始局面を両形式で共有） | 第8章 |
| KifuAnalysisCommentController | C | ui/controllers | 棋譜解析の結果を棋譜のコメントに書き込む・消す・結果の表に戻す | 第9章 |
| KifuAnalysisController | C | ui/controllers | 棋譜解析の画面（メニューの「棋譜解析」「解析中止」・条件ダイアログと、解析の進み具合の表示。実行は `KifuAnalysisSession`） | 第9章 |
| KifuAnalysisSession | C | analysis | 棋譜解析の実行（枠 E1 のエンジンと動作状態「棋譜解析中」のリース、局面の列の解析） | 第9章 |
| KifuAnalysisDialog | C | dialogs | 棋譜解析設定ダイアログ | 第11章 |
| KifuAnalysisListModel | C | models | 棋譜解析の結果の表のモデル（8列。行は `KifuAnalysisRow` の値） | 第9章 |
| KifuAnalysisRequest | S | analysis | 棋譜解析の依頼（手順・範囲と思考時間 `Options`・エンジン・分岐ライン） | 第9章 |
| KifuAnalysisRow | S | models | 棋譜解析の結果の表の1行（作った後は変えない値） | 第9章 |
| KifuAnalysisRowPresenter | C | ui/presenters | 棋譜解析の1局面の結果（`PlyAnalysis`）を結果の表の1行にし、先手から見た評価値を返す | 第9章, 第10章 |
| KifuBranchListModel | C | models | 分岐候補リストモデル | 第11章 |
| KifuBranchNode | C | kifu/model | 分岐ツリーのノード | 第8章 |
| KifuBranchTree | C | kifu/model | 分岐ツリーデータモデル | 第8章 |
| KifuBranchTreeBuilder | C | kifu | 分岐ツリー構築ビルダー | 第8章 |
| KifuClipboardController | C | ui/controllers | 棋譜・局面のクリップボードへのコピー（棋譜を形式で・USI で表示中の手まで・局面を SFEN と BOD で） | 第10章 |
| KifuConversionService | C | headless | 棋譜ファイル・文字列を各形式へ変換する GUI 非依存サービス（CLI の変換・解析が使う。失敗は `Failure`） | 第8章 |
| KifuDisplayPresenter | C | ui/presenters | 棋譜欄・分岐候補欄・分岐ツリーに、表示中の手と手順を映す | 第10章 |
| KifuDocument | C | kifu | 開いている棋譜の文書（分岐ツリー・対局情報・対局の記録・上書き保存先。未保存は保存した時点との比較で求める） | 第8章 |
| KifuExport | NS | kifu | 形式ごとの書き出しの表（GUI の保存・コピーと CLI の変換で共通） | 第8章 |
| KifuRecordSnapshot | C | kifu | 保存を始めたときの棋譜の写し（分岐ツリーと対局情報。確認の間に文書が替わっても、始めたときの棋譜を書く） | 第8章 |
| KifuFileController | C | ui/controllers | 棋譜の開く・保存・上書き・自動保存・貼り付けと局面集ビューア（コピーは `KifuClipboardController`） | 第3章, 第8章 |
| KifuFormats | NS | kifu | 棋譜の形式（読み込み・保存・変換で共通の enum）と判定 | 第8章 |
| KifuLoader | C | kifu | 棋譜ファイル・貼り付け・局面を読み、棋譜の文書（`KifuDocument`）を置き換える（読み込みの実体は `KifuLoadParser`） | 第8章, 第15章 |
| KifuLoadParser | NS | kifu | 棋譜の読み込み口（ファイルの文字コードの判別と、形式ごとの変換器への振り分け） | 第8章 |
| KifuNavigationController | C | ui/controllers | 棋譜ナビゲーション操作（局面送りの6つの QAction と棋譜欄・評価値グラフのボタンの結び付け・分岐）の処理 | 第13章 |
| KifuNodeReplay | C | kifu/formats | 手順のノードを指す前の局面と一緒にたどる（KI2・JKF の書き出しで共有） | 第8章 |
| KifuNavigationState | C | kifu | 表示中のノードと手順。変わると `changed()` を出す | 第8章, 第13章 |
| KifuParseOutcome | S | kifu/model | 形式ごとの `parse()` が返す1回の解析の結果（棋譜・開始局面・手合割・対局情報・警告） | 第8章 |
| KifuPasteDialog | C | dialogs | 棋譜ペーストダイアログ | 第11章 |
| KifuPresentation | NS | kifu | 画面に出す棋譜の表記（指し手・読み筋・終局語・対局情報の見出しと値）を表示言語と表記の設定（`NotationStyle`）に合わせて作る。日本語は `KifMoveText`、英語表記の移動元の要否は `Ki2MoveNotation::annotate()` の `sources` | 第11章, 第16章 |
| KifuRecordListModel | C | models | 棋譜レコードリストモデル | 第11章 |
| KifuSaveDialogs | C | dialogs | 棋譜の保存で利用者に聞くこと（保存先・未保存の確認など。静的な関数だけ） | 第8章 |
| KifuSaveFile | NS | kifu | 棋譜の保存形式と文字コード（拡張子の表から）、ファイルへの書き出し、既定のファイル名 | 第8章 |
| LanguageController | C | ui/controllers | アプリ言語切替の制御 | 第10章, 第16章 |
| LegalMoveStatus | S | core | 指し手の成り・不成それぞれの合法性 | 第5章 |
| LineSocketTransport | C | network | 改行区切りの TCP/TLS ソケット（行の読み書き・上限・再入の防止だけ。プロトコルの状態は持たない） | 第12章 |
| LiveGameSession | C | kifu | 対局中の棋譜一時記録セッション | 第8章 |
| LiveMatchDriver | C | game | ローカル・CSA・P2P の3つの司令塔が値メンバとして持つ対局の共通の手順（開始・送った手・確定した手の反映・待った・終局） | 第6章, 第12章, 第15章 |
| LocalGameChannel | C | game | ローカル対局の窓口（`GameChannel` の実装。`MatchCoordinator` と時計を包む） | 第6章 |
| LocalGameResultText | C | ui/controllers | ローカル対局の終局の結果の見出しと説明の文 | 第10章 |
| LocalGameUiController | C | ui/controllers | ローカル対局の開始ダイアログ・開始の手順・待った・中断と再開・連続対局の次局・終局の結果と「もう一局」・強さの提案 | 第6章, 第15章 |
| LongLongSpinBox | C | widgets | 64ビット整数スピンボックス | 第11章 |
| MainWindow | C | app | メインウィンドウ（.ui と閉じるときの確認・終了処理） | 第3章, 第14章 |
| MainWindowActions | C | ui/controllers | メニュー・盤・棋譜欄からの複数部品横断操作の振り分け先 | 第14章 |
| MainWindowAppearanceController | C | ui/controllers | 盤の反転・拡大縮小、ツールバーなど外観の操作 | 第10章 |
| MainWindowComposer | C | app | 合成ルート。6 ドメインモジュールの生成・モジュール間配線・終了処理 | 第3章, 第4章, 第14章 |
| MatchAutoSave | S | game | 終局した棋譜の自動保存の指定（有効・保存先・形式。ローカル対局・通信対局で同じ） | 第6章 |
| MatchCoordinator | C | game | ローカル対局（人間・エンジン）の司令塔。手順・一手の確定・終局・待った・中断と再開 | 第6章 |
| MatchEngineSeat | C | game | 対局で指すエンジン1台（枠のリース・持ち時間の出どころ・知らせ・終局の手順）。人間対エンジン・エンジン同士・通信対局・P2P対局で共有 | 第6章, 第12章 |
| MatchPlayers | S | core | 対局者（先手・後手を人間とエンジンのどちらが指すかと、その名前） | 第3章, 第5章 |
| MatchRecordSession | C | ui/controllers | 対局の棋譜の受け手（`MatchRecordSink` の実装。ローカル・通信・P2P対局の棋譜を開始から終局・自動保存まで1本の流れで扱う）と、今の窓口への投了・中断・即指し・入玉宣言 | 第6章, 第8章, 第15章 |
| MatchRecordSink | C | game | 対局の棋譜の受け手のインターフェース（新しい棋譜・行の追記と取り消し・終局での確定。実装は `MatchRecordSession`。ローカル・通信・P2P対局の司令塔が `LiveMatchDriver` を通して使う） | 第6章, 第12章 |
| MatchRecordStart | S | game | 司令塔が始める対局の新しい棋譜（開始局面・対局者・持ち時間・自動保存。通信対局の開始で `MatchRecordSink::beginRecord()` に渡す） | 第6章, 第12章 |
| MatchSessionState | C | game | 対局の設定と終了状態の持ち主 | 第6章 |
| MatchStartOptions | S | game | 対局開始の設定（対局者・手順・時間の決まり・エンジンのパス） | 第6章 |
| MatchStrategyHost | C | game | Strategy が司令塔に頼む操作のインターフェース | 第6章 |
| MatchTimeSettings | S | game | 対局の時間の決まり（持ち時間・秒読み・加算と、時間切れの扱い。`MatchStartOptions::time`） | 第6章, 第12章 |
| MatchTimeSource | C | engine | エンジンの思考に使う時間の出どころのインターフェース（ローカル対局は対局時計、通信対局はサーバーの残り時間） | 第7章, 第12章 |
| MateAnswer | S | engine | 詰みの問い合わせの答え（`Mate`・`NoMate`・`Unknown`・`Unsupported` と手順。`UsiCheckmate` からの変換は `fromCheckmate()` だけ） | 第7章, 第9章 |
| MateOracle | C | engine | エンジン1台への詰みの問い合わせ（go mate。`UsiEngineSession` を持つ） | 第7章, 第9章 |
| AsyncMateQueryDriver | C | tsume/solver | 引き出し型の問い合わせ元（`MateQuerySource`）を最後まで回す | 第7章, 第9章 |
| MateQuerySource | C | engine | 引き出し型の問い合わせ元のインターフェース（`nextQuery()`・`submit()`・`isDone()`） | 第7章, 第9章 |
| MateSearchPosition | NS | analysis | 詰み探索に送る局面（途中局面は開始局面からの手順、開始局面は `Position` で攻方の手番・手数1に） | 第9章 |
| MateSearchRunner | C | cli | 登録エンジンで詰みを探す実行器（CLI の mate が使う） | 第9章 |
| NetworkEnginePlayer | C | network | CSA通信対局・P2P対局で自分の手を指すエンジン（`MatchEngineSeat`）と、司令塔の関数から持ち時間を読む時間の出どころ | 第12章, 第15章 |
| MenuButtonFace | C | widgets | メニューのボタンの見た目（アイコン・文字・チェックの印）と大きさ | 第11章 |
| MenuButtonWidget | C | widgets | メニューボタンウィジェット（見た目は `MenuButtonFace`、ドラッグは `MenuFavoriteDrag`） | 第11章 |
| MenuFavoriteDrag | C | widgets | お気に入りのドラッグの開始と、運ぶ中身の読み書き | 第11章 |
| MenuWindow | C | widgets | メニュー項目をボタンで並べるドックのパネル | 第11章 |
| MenuWindowController | C | ui/controllers | メニューウィンドウの表示と、押されたボタンの項目の通知 | 第10章 |
| MistakeDeck | C | kifu/review | 過去の悪手の復習帳（`mistake_review.sqlite`） | 第9章 |
| MistakeQuestion | S | kifu/review | 実戦の悪手から作る1局面1問の問題（値だけ） | 第9章 |
| MistakeReviewController | C | ui/controllers | 解析の結果から復習帳へ入れる・「過去の悪手の復習」を開く・今日の復習を出題する | 第9章 |
| MistakeReviewDialog | C | dialogs/kifu | 過去の悪手の復習帳の一覧 | 第9章 |
| MoveRecord | NS | kifu/model | 指す前の局面と指し手から棋譜の1行を作る（`play()`。棋譜の読み込みの `KifLineBuilder` と対局の着手の `GameBoard` で共通） | 第6章, 第8章 |
| MoveFont | NS | style | 指し手・読み筋の書体の規則（表のモデルの FontRole と `KifuMoveDelegate` で共通。ヘッダーオンリー） | 第11章 |
| NotationStyle | NS | services | 表示言語と棋譜の表記の設定（`configure()`・`options()`・`revision()`・`resolveLanguage()`。`ApplicationTranslations` が決め、`KifuPresentation` が読む） | 第16章 |
| NotificationPresenter | C | ui/presenters | エラー・警告・情報の知らせのダイアログ（ui・app の唯一の出し手。静的な `information`・`warning`・`critical`） | 第4章 |
| NumericRightAlignCommaDelegate | C | widgets | 数値右寄せカンマ区切りデリゲート | 第11章 |
| MatchCommandController | C | ui/controllers | 投了・中断・すぐ指させる・入玉宣言・「新規」の後始末（今の窓口 `GameChannel` へ送る。どの対局でも共通） | 第6章, 第10章 |
| OperationSpec | S | headless | 操作1つ（CLI のコマンド・自動化 API のメソッド）の名前・説明・引数の表 | 第14章 |
| PanelButton | N | widgets | ドックのパネルの小さなボタンの見た目と大きさ（`setup`・`sizeFor`） | 第11章 |
| ParamSpec | S | headless | 引数1つの仕様（名前・型・必須・範囲・既定値・選択肢・説明）。`ParamSpecs::inputSchema()`・`validate()` で JSON Schema の出力と検査を行う | 第14章 |
| ParseOptions | S | kifu/model | 読めない手・指せない手・パスの扱い（手順を打ち切るか、棋譜全体を失敗にするか） | 第8章 |
| ParseReport | C | kifu/model | 読み込み中の警告と失敗の記録（`ParseOptions` に従って読めない手を扱う） | 第8章 |
| PendingDocumentEditors | C | ui/controllers | 棋譜の文書へまだ書き戻していない画面の入力（対局情報欄・コメント欄）の確定と問い合わせ（保存・書き出し・対局の開始の前） | 第8章, 第14章 |
| PieceImageProvider | C | style | 駒の画像の解決とキャッシュ（駒のセットは `BoardAppearance`） | 第11章 |
| PieceSoundPlayer | C | audio | 駒音（駒を指したときの効果音）の再生 | 第10章 |
| PieceStyleCatalog | C | style | 駒のセットの表（ID・分類 `Family`・表示名・画像の場所） | 第12章 |
| PlayerCard | C | views | 対局者1人のカード（手番の札・名前・時計を子に持ち、`place()` で並べる。`setName()`・`setClockText()`・`applyColors()`） | 第11章, 第12章 |
| PlayerInfoPresenter | C | ui/presenters | 盤の対局者名を出す | 第10章, 第12章 |
| PlayerChoice | S | game | 対局開始ダイアログで選んだ対局者1人（人間かエンジンか・名前・エンジン・時間。`startgamedialogdata.h`） | 第6章 |
| PlayerSetupWidget | C | dialogs | 対局開始ダイアログの対局者1人の欄（「人間」と登録エンジンのコンボ・名前・「エンジン設定」。`EngineSelector` を使う） | 第11章 |
| PlyAnalysis | S | analysis | 棋譜解析の1局面の結果（評価値・読み筋・定跡か） | 第9章 |
| PlyAnalysisCollector | C | analysis | 1局面の info と bestmove から `PlyAnalysis` を作る | 第9章 |
| Position | C | core | 局面の値（盤・持ち駒・手番・手数）。SFEN の読み書きと指し手の適用（USI の1手を指した後の SFEN は `sfenAfter()`） | 第2章, 第5章, 第13章 |
| PositionCollectionFile | NS | kifu | 局面集ファイル（1行1局面）の規則。局面集ビューアと詰将棋問題一覧で共有 | 第9章, 第11章 |
| PositionEditRules | NS | board | 局面編集の規則（駒の移動・成・不成・先後の巡回・盤を空にする。`Position` を変える関数） | 第13章 |
| PositionEditSession | C | board | 局面編集の開始・終了・編集メニュー・編集中の着手（編集中かは動作状態で決まる） | 第13章 |
| PositionValidator | NS | core | 局面として成り立つかの検査（駒の数・駒台の玉・玉の重複と有無・手番でない側への王手）と王手・合法手の数 | 第3章 |
| PromoteDialog | C | dialogs | 成/不成確認ダイアログ（`ask()`。主画面の盤と詰将棋を解く画面で共通） | 第6章, 第11章 |
| PvBoardDialog | C | dialogs | 読み筋盤面表示ダイアログ | 第11章 |
| PvBoardController | C | ui/controllers | 読み筋クリックの制御 | 第10章 |
| PvVariationController | C | ui/controllers | 読み筋を棋譜の変化として足す | 第10章 |
| PvLine | C | dialogs | 読み筋盤の読み筋1本の値（各手数の局面・手の表記・直前の手のハイライト `PvLine::Highlight`） | 第11章 |
| PvText | C | core | 局面の上で指した読み筋の値（表記は `KifuPresentation::pv`） | 第7章 |
| PvTableView | C | widgets | 読み筋の表（数値の列・「盤面」ボタン・読み筋の描き方。思考の表と棋譜解析の結果の表で使う） | 第11章 |
| QueuedInteraction | S | automation | 応答の後に行う UI 操作1つ（対象・実行直前の検査・操作） | 第14章 |
| RecentFileList | C | common | 最近使ったファイルの一覧（新しい順・重複なし・上限つき） | 第11章 |
| RecentFilesMenu | C | widgets | 「履歴」ボタンのメニュー（ファイル・履歴をクリア）を作り、選ばれた項目を知らせる | 第11章 |
| RecentKifuController | C | ui/controllers | 「最近開いた棋譜」のメニュー | 第8章 |
| RecordEntry | S | kifu/model | 棋譜の1行（指した手か終局） | 第8章 |
| RecordLine | S | kifu/model | 1本の手順の値（局面列・指し手・表記・表示中の手数。末尾に終局行を持てる。読み込み結果の本譜・変化にも使う） | 第8章 |
| RecordPane | C | widgets | 棋譜ペインウィジェット | 第11章 |
| SessionResetCoordinator | C | app | 対局の開始前・新規・局面編集・棋譜の読み込み前に、棋譜と表示を作り直す | 第6章 |
| Setting | C | services | 設定ファイルの1項目（キーと既定値）の宣言。読み書きの入口になるテンプレート（ヘッダーオンリー） | 第12章 |
| SettingsCommon | NS | services | 設定ファイルのパスと、アプリ全体で共有する `QSettings` | 第12章 |
| SettingsMigrator | NS | services | 以前の版の設定の引き継ぎ（services の設定。起動時に `migrateAll()`） | 第12章 |
| SettingsResetController | C | ui/controllers | 全設定の初期化と、それに伴う終了確認 | 第10章 |
| SettingsFormBinding | C | widgets | 入力欄と設定の宣言（`Setting<T>`）の対応の表（読み込み・保存・既定値に戻す） | 第11章 |
| SfenUtils | NS | core | SFEN文字列のユーティリティ（ヘッダーオンリー） | 第2章, 第5章 |
| SfenValidator | NS | core | SFEN の検査（手番・手数の欄と `PositionValidator` の結果と、読めた局面を値 `SfenValidation` で返す。JSON は headless の `SfenValidationJson`） | 第9章 |
| ShiftJisCodec | NS | kifu/model | Shift_JIS（CP932）の変換（ICU のない Qt でも使える） | 第8章 |
| ShogiBoard | C | core | 表示・局面編集に使う盤（Position を1つ持ち、変更をシグナルで知らせる包み。変わった所だけを知らせる `replacePosition()`） | 第5章 |
| ShogiClock | C | core | 対局時計・時間管理 | 第5章 |
| ShogiEngineThinkingModel | C | models | 思考の表のモデル（行は `ShogiInfoRecord` の値。MultiPV対応） | 第7章, 第11章 |
| ShogiInfoRecord | C | models | USIエンジン思考情報レコード | 第7章, 第8章 |
| ShogiMove | S | core | 指した手の記録（USI の指し手と、動かした駒・取った駒） | 第5章 |
| ShogiNotation | NS | core | 棋譜の表記（筋・段・駒の名前・CSA の駒種）の対応表（ヘッダーオンリー） | 第2章, 第5章 |
| ShogiView | C | views | 将棋盤の描画とマウス入力（クリックは `locationAt()` で位置にして `clicked` で知らせる） | 第11章 |
| ShogiViewHighlighting | C | views | 盤のハイライト（層 `BoardHighlightLayer` ごとのマス）と矢印 | 第11章 |
| ShortcutListDialog | C | dialogs/settings | キーボードショートカットの一覧 | 第11章 |
| StartGameDialog | C | dialogs | 対局開始設定ダイアログ（選んだ条件は `data()` で `StartGameDialogData` として返す） | 第11章 |
| StartGameDialogData | S | game | 対局開始ダイアログで選んだ対局の条件（対局者2人・開始局面の手合割・最大手数・連続対局など） | 第6章 |
| StepButtons | C | widgets | 局面送りの6つのボタンの列（棋譜欄は縦、評価値グラフは横） | 第11章 |
| StrengthAdvisor | NS | services | 段級位のエンジンとの勝敗の記録と、次に勧める強さ | 第7章 |
| TableButtonDelegate | C | widgets | 表のセルを控えめなボタンとして描画する（読み筋の盤面・定跡手の着手と編集など） | 第11章 |
| TerminalCodes | NS | kifu/formats | 棋譜形式ごとの終局の符号（CSA・JKF・USI・USEN） | 第8章 |
| ThinkingConcealPresenter | C | ui/presenters | 対局中に形勢と読みのパネルを覆い、終局で外す | 第10章 |
| ThinkingInfoFormatter | C | engine | エンジンの info 行を、思考の表の行（`ThinkingInfoRow`）と探索状況（`EngineSearchStatus`）にする | 第7章 |
| ThinkingInfoRow | S | engine | 思考タブの1行分の表示データ | 第7章 |
| ThinkingPanel | C | widgets | 思考ドックの中身（エンジン2つ分の情報と思考の表、対局中の矢印のチェック） | 第11章 |
| ThinkingTableView | C | widgets | 思考の表（`PvTableView` の派生。対局のエンジン2つと検討タブで共用。列幅） | 第11章 |
| TimeControl | S | core | 持ち時間の決まり（持ち時間・秒読み・加算・遅延）の値型 | 第5章, 第6章 |
| TimeControlEditor | C | widgets | 片方の対局者の持ち時間・秒読み・加算の欄（`TimeControlSide` で読み書き。秒読みと加算は排他） | 第11章 |
| TimeDisplayPresenter | C | ui/presenters | 時計の表示の更新（`ShogiClock::timeUpdated` を直接受ける） | 第10章 |
| TsumeAnalysisService | C | tsume/play | 詰将棋の局面の判定を共有するサービス（外部エンジンか内蔵の探索と、判定のキャッシュ） | 第9章 |
| TsumeBundledCollections | NS | tsume/play | 付属の問題集の場所と手数ごとの一覧 | 第9章 |
| TsumeCertificationPipeline | C | tsume/solver | 詰将棋の候補1つを採択か棄却まで進める4段階（手数の確認 → 唯一解の検査 → 1枚除去 → 除去後の唯一解の検査。ランダム生成と逆算生成の厳密証明で共通） | 第9章 |
| TsumeCollectionSession | C | tsume/play | 詰将棋集の進捗・解析待ちの管理 | 第9章 |
| TsumeEditBoard | NS | tsume/gen | 詰将棋の候補局面を組み立てる盤（片玉の盤と攻方持駒）と、盤面の規則・利きの計算（`buildSfen()` など。乱数は使わない） | 第9章 |
| TsumeFirstMoveCheck | C | tsume/gen | 成長中の候補局面の軽量初手余詰チェック（引き出し型: `nextQuery()`・`submit()`・`verdict()`） | 第9章 |
| TsumeLineMetrics | NS | tsume/gen | 局面と詰み手順の評価（手順の特徴 `Metrics`・長手数ヒューリスティック評価 `scoreNode()`・系統キー・類似作キー算出） | 第9章 |
| TsumeLocalSolver | C | tsume/solver | 内蔵の詰み探索（Shidare の `shogi::TsumeSearch`・`shogi::TsumeDfpnSearch`）を使い回す候補の選別・読み筋の取り出し・余詰の検出 | 第9章 |
| TsumeMateEngineClient | C | tsume/solver | 詰将棋エンジン1台との接続・問い合わせ・期限切れ後の復旧（`MateOracle` を持つ。対局・一覧の判定と逆算生成で共通） | 第7章, 第9章 |
| TsumePositionEdits | NS | tsume/gen | いまある局面を変える候補の生成（複合盤面変異・標的型余詰リペア。純粋局面演算） | 第9章 |
| TsumePositionPreview | C | views | 詰将棋問題一覧の小さな盤（盤と同じ配置 `BoardGeometry`・木肌・筋と段の文字） | 第11章 |
| TsumeRetrogradeBeam | C | tsume/gen | 逆算生成の探索の状態（手数層ごとのビーム・評価待ち・リペアキュー・証明待ち・既出と類似作の記録・統計）と、候補の供給・チェックポイントへの読み書き | 第9章 |
| TsumeRetrogradeCheckpoint | C | tsume/gen | 逆算生成のチェックポイントファイルの形式（版・生成条件の記録と再開時の照合）と原子的な保存 | 第9章 |
| TsumeRetrogradeGenerator | C | tsume/gen | 詰み局面・種局面からの逆算・盤面変異・標的型余詰リペア・多層ビームサーチによる長手数詰将棋自動生成の進行（候補の評価 → 初手余詰チェック → 厳密証明。GUI と CLI `grow-tsume` で共通） | 第9章 |
| TsumeRetrogradeOps | NS | tsume/gen | 0手詰み生成・1手/2手逆算・接尾辞切り出し（純粋局面演算） | 第9章 |
| TsumeRetrogradeScreener | NS | tsume/gen | 逆算生成の成長の段階の事前のふるい分け（`TsumeLocalSolver` の探索を使う） | 第9章 |
| TsumeSearchUiController | C | ui/controllers | 詰み探索（メニューの「詰み探索」: 条件ダイアログを出して表示中の局面を探索する） | 第9章 |
| TsumeshogiGenerator | C | tsume/gen | 詰将棋局面の自動生成・ランダム配置（候補の待ち行列・問い合わせの中継・結果の集計） | 第9章 |
| TsumeShogiSearchDialog | C | dialogs | 詰将棋探索ダイアログ | 第11章 |
| TsumeVerificationJob | C | tsume/solver | 総予算と1回の上限つきの唯一解の検査（生成と CLI の余詰検査で共通） | 第9章 |
| TsumeVerificationRunner | C | cli | 詰将棋の検証の実行器（CLI の verify-tsume が使う） | 第9章 |
| UiSettingsMigrator | NS | models | 表の列の構造に依存する設定（列幅など）の以前の版からの引き継ぎ（起動時に `migrateAll()`） | 第12章 |
| UiStatePolicyManager | C | ui/policy | 動作状態ごとのメニュー・ボタンの有効・無効（コンパイル時の表） | 第6章, 第10章, 第14章 |
| UsenCodec | NS | kifu/formats | USEN の符号（指し手の3文字・開始局面・手順）の符号化と復号 | 第8章 |
| UsenExporter | C | kifu/formats | USEN形式の書き出し | 第8章 |
| UsenToSfenConverter | C | kifu/formats | USEN形式→SFEN変換器 | 第8章 |
| Usi | C | engine | GUI から使う USI エンジン1台の窓口（型付きの送信メソッド） | 第7章 |
| UsiBestMove | S | engine | エンジンが返した bestmove の値型 | 第7章 |
| UsiCommandController | C | ui/controllers | USIエンジンコマンド送信の制御 | 第10章 |
| EngineStatusModel | C | models | エンジン1台の情報欄（エンジン名・探索状況・予想手）と通信ログの行の知らせ | 第7章, 第11章 |
| UsiEngineSession | C | engine | USI エンジン1台への接続（起動・初期化・探索・終了）。`UsiProtocolMachine` の効果を実行し、プロセスとタイマーを持つ。GUI と CLI が共用する | 第7章 |
| UsiExporter | C | kifu/formats | USI形式の書き出し | 第8章 |
| UsiInfo | S | engine | info 行を解析した値（UsiScore を含む） | 第7章 |
| UsiLineParser | NS | engine | エンジンからの受信行（info・bestmove・checkmate・option・id）を型付きの値にする | 第7章 |
| UsiLogPanel | C | widgets | USI通信ログドックの中身（`LogPanel` の派生。エンジン名・送信先） | 第7章, 第11章 |
| UsiMatchHandler | C | engine | 対局での position/go/bestmove のやり取り（先読みを含む） | 第7章 |
| UsiModelBinding | C | ui/presenters | エンジン1台の思考情報・通信ログを、表示のモデルへ反映する | 第7章, 第10章 |
| UsiMove | S | core | USI と1対1に対応する指し手の値型（ヘッダーだけで完結する） | 第2章, 第5章 |
| UsiPosition | C | core | エンジンに探索させる局面（開始局面・指し手の列・直前の手） | 第5章, 第7章, 第9章 |
| UsiProtocolMachine | C | engine | USI プロトコルの純粋な状態機械（状態 `UsiState` の遷移と、送るコマンド・知らせなどの効果 `UsiEffects` を返す） | 第7章 |
| UsiScore | S | core | USI の評価値（score cp / score mate とその境界） | 第7章 |
| UsiToSfenConverter | C | kifu/formats | USI形式→SFEN変換器 | 第8章 |
| VersionDialog | C | dialogs | バージョン情報ダイアログ | 第11章 |

---

### 18.4 ファイル→章 対応表（逆引き）

主要ソースファイルがどの章で解説されているかの逆引き一覧。ヘッダー（`.h`）と実装（`.cpp`）は同一ディレクトリに配置されているため、ファイル名部分のみ記載する。

#### core/（第2章, 第5章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| shogiboard | 第2章, 第5章 | 盤面・駒台の状態管理 |
| shogimove | 第2章, 第5章 | 指した手の記録（USI の指し手と、動かした駒・取った駒） |
| usimove | 第2章, 第5章 | USI と1対1に対応する指し手（`UsiMove`・`BoardSquare`） |
| enginemovevalidator | 第2章, 第5章 | 合法手判定 |
| fmv* | 第2章, 第5章 | 合法手判定の内部（局面・利き・指し手の生成） |
| shogiclock | 第5章 | 対局時計 |
| matchplayers | 第3章, 第5章 | 対局者（`MatchPlayers`） |
| shogiposition | 第2章, 第5章, 第13章 | 局面の値 `Position`（SFEN の読み書き・指し手の適用・USI の1手を指した後の SFEN `sfenAfter()`） |
| sfenutils | 第2章, 第5章 | SFENユーティリティ |
| shoginotation | 第2章, 第5章 | 棋譜の表記の対応表 |
| legalmovestatus | 第5章 | 合法手ステータス |
| terminaltype | 第8章 | 終局手の種類と終局語の対応表 |
| boardcoordinates | 第5章 | 盤面表示の座標（駒台は筋10・11、駒箱は筋12）と駒・USI の指し手の対応 |
| handicaps | 第8章 | 手合割（名前・JKF の preset・開始局面）の表 |
| jishogicalculator | 第10章, 第12章 | 持将棋の点数計算・判定 |
| timecontrol | 第5章, 第6章 | 持ち時間の決まり（持ち時間・秒読み・加算・遅延）の値型 |
| usiscore | 第7章 | USI の評価値（score cp / score mate とその境界） |
| sfenvalidator | 第9章 | SFEN の検査（`SfenValidator`。手番・手数の欄と `PositionValidator` の結果と、読めた局面を値で返す） |

#### game/（第6章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| matchcoordinator | 第4章, 第6章 | ローカル対局の司令塔 |
| matchengineseat | 第6章, 第12章 | 対局で指すエンジン1台 |
| matchrecordsink | 第6章, 第12章 | 対局の棋譜の受け手（インターフェース）と、司令塔が始める対局の新しい棋譜 `MatchRecordStart` |
| gamechannel | 第6章 | 対局相手の窓口 `GameChannel`（盤の手・投了・中断・即指し・入玉宣言をローカル・通信・P2P対局で同じ操作に）とローカル対局の実装 `LocalGameChannel` |
| gamechannels | 第6章, 第14章 | 窓口の組 `GameChannels` と、今の動作状態で使う窓口（`active()`） |
| livematchdriver | 第6章, 第12章, 第15章 | ローカル・CSA・P2P の3つの司令塔が値メンバとして持つ対局の共通の手順（開始・送った手・確定した手の反映・待った・終局） |
| matchautosave | 第6章 | 終局した棋譜の自動保存の指定（ローカル対局・通信対局で同じ） |
| gamemodestrategy | 第6章 | 対局モード別の Strategy（実装は humanvs*strategy・enginevsenginestrategy） |
| gameboard | 第6章 | 対局の盤（指し手の検証と盤への適用、棋譜の1行） |
| consecutivegameseries | 第6章 | エンジン同士の連続対局（局数・手番の入れ替え・次局の計画） |
| enginevsenginestrategy | 第6章 | エンジン対エンジンの Strategy |
| gamestartoptionsbuilder | 第6章 | 対局開始ダイアログの値から、対局の開始の計画（局面・対局者・時間・連続対局）を作る |
| humanvsenginestrategy | 第6章 | 人間対エンジンの Strategy |
| humanvshumanstrategy | 第6章 | 人間対人間の Strategy |

#### engine/（第7章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| usi | 第7章 | GUI から使うエンジン1台の窓口 |
| usiprotocolmachine | 第7章 | USI プロトコルの純粋な状態機械（状態の遷移と、送るコマンド・知らせなどの効果を返す） |
| engineprocessmanager | 第7章 | エンジンプロセス管理 |
| usimatchhandler | 第7章 | 対局・解析での USI のやり取り（position/go/bestmove） |
| matchtimesource | 第7章 | エンジンの思考に使う時間の出どころ（`MatchTimeSource`・`ClockTimeSource`・`FixedTimeSource`） |
| enginemovedelay | 第7章 | 人間と指すエンジンが、指すまでに置く間（`EngineMoveDelay`） |
| builtinenginedefaults | 第7章 | 内蔵エンジンの最初の設定（スレッド数・ハッシュ） |
| usienginesession | 第7章 | USI エンジン1台への接続（起動・初期化・探索・終了。`UsiProtocolMachine` の効果を実行する）。GUI と CLI が共用する |
| usilineparser | 第7章 | エンジンからの受信行（info・bestmove・checkmate・option・id）を型付きの値にする |
| mateoracle | 第7章, 第9章 | 詰みの問い合わせ（`MateOracle`）と答え（`MateAnswer`） |
| engineregistrationhandler | 第7章 | エンジン登録のワーカースレッド管理・USI解析・設定の永続化 |
| thinkinginfoformatter | 第7章 | エンジンの info 行を、思考の表の行（`ThinkingInfoRow`）と探索状況（`EngineSearchStatus`）にする |
| thinkinginforow | 第7章 | 思考タブの1行分の表示データ |
| enginesearchstatus | 第7章 | 探索状況（探索中の手・深さ・ノード数・NPS・ハッシュ使用率）の値 |
| usiinfo | 第7章 | info 行を解析した値（`UsiScore` を含む） |
| engineslots | 第6章, 第7章 | エンジンの枠 E1・E2（`EngineSlots`）の生成・破棄（対局・検討・棋譜解析・通信対局で共有）と枠のリース `EngineLease` |

#### kifu/（第8章）

`model/`（文書の部品・分岐ツリー・手順の値）と `joseki/`（定跡）の下のファイルも、この表に入れる。

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| kifudocument | 第8章 | 開いている棋譜の文書（分岐ツリー・対局情報・対局の記録・上書き保存先・未保存の判定） |
| kifuexport | 第8章 | 形式ごとの書き出しの表 |
| kifurecordsnapshot | 第8章 | 保存を始めたときの棋譜の写し |
| kifubranchtree | 第8章 | 分岐ツリー |
| kifubranchnode | 第8章 | 分岐ノード |
| kifubranchtreebuilder | 第8章 | ツリー構築 |
| analysiscomment | 第9章 | 棋譜のコメントに書く、1局面の解析結果 |
| kifusavefile | 第8章 | 保存形式と文字コード（拡張子の表から）、ファイルへの書き出し、既定のファイル名 |
| kifunavigationstate | 第8章, 第13章 | 表示中のノード |
| recordline | 第8章 | 手順の値（RecordLine） |
| livegamesession | 第8章 | 対局中セッション |
| gamedatetext | 第8章 | 対局情報の日付・日時の読み取り（棋譜ライブラリの対局日と CSA への書き出しで共通） |
| kifutextdecoder | 第8章 | 棋譜・局面のテキストの文字コードの判別（全形式で共通） |
| kifparsetypes | 第8章 | パース型定義（`KifParseResult`・`KifuParseOutcome`・`ParseOptions`・`ParseReport`） |
| josekibook | 第8章, 第11章 | 定跡のデータの値型 `JosekiBook` と定跡ファイルの読み書き `JosekiBookFile` |
| josekibooksession | 第8章, 第11章 | 開いている定跡ファイル（`JosekiBook` の値・変更状態・読み書き） |
| review/mistakequestion, review/mistakedeck | 第9章 | 実戦の悪手から作る1局面1問の問題と、対局をまたいで覚える復習帳（`mistake_review.sqlite`） |
| joseki/study/ の josekicourse*, josekistudy*, josekireview, josekirefutationreplay, josekiopeningdetector | [joseki-study.md](joseki-study.md) | 定跡学習の教材・出題・進捗（エンジンと画面に依存しない） |
| kifuformat | 第8章 | 棋譜の形式（読み込み・保存・変換で共通の enum）と判定、拡張子の表（形式・文字コード・保存の見出し） |
| kifuloadparser | 第8章 | 棋譜の読み込み口（ファイルの文字コードの判別と、形式ごとの変換器への振り分け） |
| recordentry | 第8章 | 棋譜の1行（指した手か終局） |
| moverecord | 第6章, 第8章 | 指す前の局面と指し手から棋譜の1行を作る（`MoveRecord::play`） |
| shiftjiscodec | 第8章 | Shift_JIS（CP932）の変換（ICU のない Qt でも使える） |
| kifupresentation | 第11章, 第16章 | 画面に出す棋譜の表記（表示言語と表記の設定に合わせる） |
| positioncollectionfile | 第9章 | 局面集ファイル（1行1局面）の規則（局面集ビューアと詰将棋問題一覧で共有） |
| kifuloader | 第8章, 第15章 | 棋譜ファイル・貼り付け・局面を読み、分岐ツリーを作り直す |
| kifmovetext | 第5章, 第8章 | KIF 形式の指し手の文字列（`model/`） |

#### kifu/formats/（第8章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| csatosfenconverter | 第8章 | CSA→SFEN変換 |
| jkftosfenconverter | 第8章 | JKF→SFEN変換 |
| usentosfenconverter | 第8章 | USEN→SFEN変換 |
| usitosfenconverter | 第8章 | USI→SFEN変換 |
| csaexporter | 第8章 | CSA形式の書き出し |
| jkfexporter | 第8章 | JKF形式の書き出し |
| ki2exporter | 第8章 | KI2形式の書き出し |
| ki2lexer | 第8章 | KI2形式固有の行の字句解析 |
| kifexporter | 第8章 | KIF形式の書き出し |
| kiftextparser | 第8章 | KIF・KI2 の読み取り（`parseKif`・`parseKi2`） |
| kifmovegrammar | 第8章 | KIF・KI2 の指し手の文法 |
| kiflinebuilder | 第8章 | 1本の手順の組み立て（全形式で共通） |
| kifunodereplay | 第8章 | 手順のノードを局面と一緒にたどる（KI2・JKF の書き出し） |
| usencodec | 第8章 | USEN の符号化と復号 |
| terminalcodes | 第8章 | 棋譜形式ごとの終局の符号（CSA・JKF・USI・USEN） |
| usenexporter | 第8章 | USEN形式の書き出し |
| usiexporter | 第8章 | USI形式の書き出し |

#### analysis/（第9章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| analysissession | 第9章 | 検討・詰み探索のセッション |
| analysisoptions | 第9章 | 検討・詰み探索の開始オプション |
| kifuanalysissession | 第9章 | 棋譜解析の実行（`KifuAnalysisSession`。エンジン・動作状態のリースと局面の列の解析）と依頼 `KifuAnalysisRequest` |
| engineanalysisrunner | 第9章 | 局面の列を1つのエンジンで順に解析する実行器（`EngineAnalysisRunner`。GUI の棋譜解析と CLI で共通）と1局面の結果（`PlyAnalysis`・`PlyAnalysisCollector`） |
| matesearchposition | 第9章 | 詰み探索に送る局面（`MateSearchPosition::forLine`・`attackerToMove`） |
| josekistudycoordinator, josekideviationanalyzer | [joseki-study.md](joseki-study.md) | 定跡学習の進行と、定跡外の手の短い解析 |

詰将棋（探索と検証・解く・生成）は `tsume/`（下の表）にある。棋譜解析・検討・詰み探索の操作は `ui/controllers/`（`KifuAnalysisController`・`ConsiderationUiController`・`TsumeSearchUiController`）、解析結果の表示は `widgets/`（`AnalysisResultsPanel`）と `ui/presenters/`、解析結果のモデルは `models/` にある。

#### tsume/（第9章）

`solver/`（共通の探索と検証）← `play/`（解く）・`gen/`（生成）の向きに依存する。

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| solver/tsumeevaluation | 第9章 | 詰みの判定結果 |
| solver/tsumecertificationpipeline | 第9章 | 候補1つの4段階の認証（手数の確認 → 唯一解の検査 → 1枚除去 → 除去後の唯一解の検査。ランダム生成と逆算生成の厳密証明で共通） |
| solver/tsumeverificationjob | 第9章 | 総予算つきの唯一解の検査（生成と CLI の余詰検査で共通） |
| solver/tsumemateengineclient | 第7章, 第9章 | 詰将棋エンジン1台との接続・問い合わせ・期限切れ後の復旧（対局・一覧の判定と逆算生成で共通） |
| solver/tsumelocalsolver | 第9章 | 内蔵の詰み探索を使い回す候補の選別・読み筋の取り出し・余詰の検出 |
| play/tsumeanalysisservice | 第9章 | 詰将棋の局面の判定を共有するサービス（外部エンジンか内蔵の探索と、判定のキャッシュ） |
| play/tsumecollectionsession | 第9章 | 詰将棋集の進捗・解析待ちの管理 |
| play/tsumebundledcollections | 第9章 | 付属の問題集の場所と手数ごとの一覧 |
| play/tsumeprogressrepository | 第9章 | 挑戦・正答の記録（SQLite） |
| gen/tsumeshogigenerator | 第9章 | 詰将棋局面の自動生成・ランダム配置（候補の待ち行列・問い合わせの中継・結果の集計） |
| gen/tsumeretrogradegenerator | 第9章 | 詰将棋局面の自動生成・逆算/編集の進行（候補の評価 → 初手余詰チェック → 厳密証明） |
| gen/tsumeretrogradebeam | 第9章 | 逆算生成の探索の状態（ビーム・待ち行列・既出の記録・統計）と候補の供給・チェックポイントへの読み書き |
| gen/tsumeretrogradescreener | 第9章 | 逆算生成の成長の段階の事前のふるい分け（`TsumeLocalSolver` を使う） |
| gen/tsumefirstmovecheck | 第9章 | 成長中の候補の軽量初手余詰チェック（引き出し型） |
| gen/tsumeretrogradecheckpoint | 第9章 | 逆算生成のチェックポイントファイルの形式と原子的な保存 |
| gen/tsumeretrogradeops | 第9章 | 0手詰み生成・1手/2手逆算・接尾辞切り出し（純粋局面演算） |
| gen/tsumepositionedits | 第9章 | 複合盤面変異・標的型余詰リペア（純粋局面演算） |
| gen/tsumelinemetrics | 第9章 | 局面と詰み手順の評価・系統キー・類似キー算出 |
| gen/tsumeeditboard・tsumeeditrandom | 第9章 | 候補局面を組み立てる盤と盤面の規則・利き、候補の選び方に使う乱数の補助 |

#### network/（第12章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| csaclient | 第12章 | CSAプロトコルクライアントの窓口（`LineSocketTransport` と `CsaProtocolSession` を組み合わせる） |
| csaprotocolsession | 第12章 | CSA サーバープロトコルの Sans-I/O の状態機械（段階 `Phase` と、受けた行から返す効果） |
| linesockettransport | 第12章 | 改行区切りの TCP/TLS ソケット（行の読み書きだけ） |
| csatypes | 第12章 | 接続の状態・対局の結果・終局の原因の列挙型（`Csa::ConnectionState` など） |
| csagamecoordinator | 第12章 | CSA対局調整（盤・時計・棋譜・動作状態は `LiveMatchDriver` を通す） |
| networkengineplayer | 第12章, 第15章 | 自分の手を指すエンジン（`MatchEngineSeat`）と、司令塔の関数から読む持ち時間（CSA通信対局・P2P対局で共通） |
| csagamechannel | 第6章, 第12章 | 通信対局の窓口（`GameChannel` の実装） |
| csagameprogress | 第12章 | 1局ぶんの進行の値型 |
| csagamesummary | 第12章 | 対局条件（Game_Summary）の値（`CsaGameSummary`） |
| csagamesummaryreader | 第12章 | Game_Summary を1行ずつ読む（`CsaGameSummaryReader`） |
| csalogin | 第12章 | ログインの規則（`CsaLogin::check`・`passwordField`） |
| csamoveconverter | 第12章 | CSA と USI の指し手の変換（`toCsa`・`toUsi`） |

#### style/（第11章, 第16章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| applicationfonts | 第16章 | 表示言語に応じた書体 |
| applicationstyle / applicationrendering | 第11章 | アプリ全体のスタイルと描画の設定 |
| movefont | 第11章 | 指し手・読み筋の書体の規則 |
| apptheme | 第11章 | 共通テーマ（カラートークン・全体のスタイルシート・ボタンなどの役割プロパティ `AppTheme::Role`。`docs/dev/button-color-scheme.md`） |
| themecolors / themeicons | 第11章 | 画面の配色（明るい・暗い）。明るい配色の値で書いた色とスタイルシート・線画のアイコンを、今の配色の色にする |
| imagefilewriter | 第13章 | 画像ファイルの書き出し（形式の一覧・名前の正規化・JPEG/WebP の品質） |
| tablestyles | 第11章 | 表のスタイルシート |
| plaintooltip | 第11章 | 外から来た文字列を文字のまま出すツールチップ（`plainToolTip`） |
| boardappearance | 第11章, 第12章 | 対局画面の外観（駒のセット・配色・見た目）の持ち主 |
| appearancestate | 第12章 | 外観をまとめた値 |
| appearancesettings | 第12章 | 外観と外観ダイアログの設定の宣言の表 |
| boardcolors / boardvisuals | 第11章 | 盤の配色と質感の値 |
| boardappearancecatalog / boardcolorpresets | 第11章 | 部品の見本・おすすめの組み合わせ・おすすめ配色 |
| piecestylecatalog | 第12章 | 駒のセットの表（ID・分類・表示名・画像の場所） |
| pieceimageprovider | 第11章 | 駒の画像の解決とキャッシュ |

#### board/（第13章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| boardinteractioncontroller | 第13章 | 盤面操作制御（クリックを手にする処理・成りの尋ね方を含む） |
| boardinputroute | 第13章 | 盤で指した手の行き先 |
| positioneditrules | 第13章 | 局面編集の規則（Position を変える関数） |
| positioneditsession | 第13章 | 局面編集 |

#### ui/presenters/（第10章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| playerinfopresenter | 第10章, 第12章 | 盤の対局者名の表示 |
| josekiopeningpresenter | 第10章 | 戦型・囲いのステータスバーの表示 |
| timedisplaypresenter | 第10章 | 時間表示更新（`ShogiClock::timeUpdated` を直接受ける） |
| kifuanalysisrowpresenter | 第9章, 第10章 | 棋譜解析の1局面の結果を結果の表の1行にする |
| candidatearrowpresenter | 第9章, 第10章 | 検討と対局のエンジンの読みと定跡手を盤上の矢印にする |
| gameresultpresenter | 第10章 | 終局の結果の帯（棋譜欄の上）を出す・消す |
| thinkingconcealpresenter | 第10章 | 対局中に形勢と読みのパネルを覆い、終局で外す |
| kifudisplaypresenter | 第10章 | 棋譜欄・分岐候補欄・分岐ツリーに、表示中の手と手順を映す |
| enginedisplaypresenter | 第9章, 第10章 | エンジンの表示の持ち主（枠 E1・E2 とモデルの結び・検討の表示・2つ目のエンジン欄・系列名・表示の消去） |
| evaluationgraphpresenter | 第10章 | 評価値グラフの点の書き手と表示中の手数 |
| usimodelbinding | 第7章, 第10章 | エンジン1台の思考情報・通信ログを、表示のモデルへ反映する |
| boardarrowactions | 第9章, 第10章 | 盤の矢印を出すかの4つの切り替え（`QAction`）とその保存 |
| notificationpresenter | 第4章, 第10章 | ui・app の知らせ（情報・警告・エラー）の唯一の出し手 |

#### audio/（第10章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| piecesoundplayer / piecesoundprocessor | 第10章 | 駒音（駒を指したときの効果音）の再生と音質の加工 |
| byoyomisoundplayer | 第10章 | 対局時計の秒読み・カウントダウンの音声 |

#### ui/controllers/（第10章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| considerationuicontroller | 第9章, 第10章 | 検討タブの操作を検討のセッションへ伝える |
| josekiwindowcontroller | 第10章 | 定跡ウィンドウ（局面・着手・棋譜への展開） |
| josekibookcontroller | 第10章 | 定跡ウィンドウからの定跡の操作（ファイル・定跡手の追加/編集/削除・マージ・ドロップ・閉じるときの確認） |
| menuwindowcontroller | 第10章 | メニューウィンドウ |
| languagecontroller | 第10章, 第16章 | 言語切替 |
| colorschemecontroller | 第10章 | 「画面の配色」のメニュー |
| matchcommandcontroller | 第6章, 第10章 | 投了・中断・すぐ指させる・入玉宣言を今の窓口へ送る（どの対局でも共通） |
| boardsynccontroller | 第10章, 第13章 | 表示中の手の局面に盤を合わせ、指し手をハイライトする |
| mainwindowactions | 第14章, 第15章 | 複数の部品にまたがる利用者操作（新規・局面編集の開始・終了） |
| localgameuicontroller | 第6章, 第15章 | ローカル対局の開始ダイアログ・開始の手順・待った・中断と再開・連続対局の次局・終局の結果と「もう一局」・強さの提案 |
| localgameresulttext | 第6章, 第10章 | 終局の結果の帯の見出しと説明の文 |
| matchrecordsession | 第6章, 第8章, 第15章 | 対局の棋譜の受け手（`MatchRecordSink`）。どの対局の棋譜も開始から終局・自動保存まで1本の流れで扱う |
| sessionresetcoordinator | 第6章 | 対局の開始前・新規・局面編集・棋譜の読み込み前に、棋譜と表示を作り直す |
| josekitreewindowcontroller, josekitreebuildcoordinator, josekitreebrowsestate | 第10章 | 定跡ツリーのウィンドウ・構築・開閉と選択の状態 |
| josekiregistrationcontroller | 第10章 | 読み筋・盤の手・対局の手の定跡への登録 |
| josekistudyuicontroller, josekicoursepackcontroller | 第10章 | 定跡学習を開く操作・コースの取り込みと書き出し（設計は [joseki-study.md](joseki-study.md)） |
| pvboardcontroller | 第10章 | 読み筋のクリックで読み筋盤を開く |
| pvvariationcontroller | 第10章 | 読み筋を棋譜の変化として足す |
| usicommandcontroller | 第10章 | USIコマンド送信 |
| boardmovecontroller | 第10章, 第15章 | 盤で指した手を、動作状態に合わせて処理する（局面編集・棋譜の変化の記録・通信対局・対局） |
| branchtreeeditcontroller | 第10章 | 分岐ツリーの右クリックメニューからの分岐の編集と、盤上の変化の記録 |
| kifuanalysiscommentcontroller | 第9章 | 棋譜解析の結果を棋譜のコメントに残す・消す・結果の表に戻す |
| mistakequestions, mistakereviewcontroller, kifumistakedrillcontroller | 第9章 | 解析の結果の行を悪手の問題と出題にする変換、過去の悪手の復習、今の解析の結果のドリル |
| kifuanalysiscontroller | 第9章 | 棋譜解析（メニューの「棋譜解析」「解析中止」と、解析の進み具合の表示） |
| mainwindowappearancecontroller | 第10章 | 盤の反転・拡大縮小、ツールバーなど外観の操作 |
| settingsresetcontroller | 第10章 | 全設定の初期化と、それに伴う終了確認 |
| tsumesearchuicontroller | 第9章 | 詰み探索（メニューの「詰み探索」: 条件ダイアログを出して表示中の局面を探索する） |
| dialoglauncher | 第10章 | メニューから開くダイアログの起動 |
| kifufilecontroller | 第8章 | 棋譜の開く・保存・上書き・自動保存・貼り付けと局面集ビューア |
| recentkifucontroller | 第8章 | 「最近開いた棋譜」のメニュー |
| kifuclipboardcontroller | 第8章, 第10章 | 棋譜・局面のクリップボードへのコピー |
| pendingdocumenteditors | 第8章, 第14章 | 棋譜の文書へまだ書き戻していない画面の入力（対局情報欄・コメント欄）の確定と問い合わせ |
| commentcontroller | 第14章 | 表示中の手のコメント・しおりの表示と編集、別の手へ移る前の未更新のコメントの確認 |
| csagameuicontroller | 第10章, 第12章 | 通信対局の開始（接続ダイアログ・待機ダイアログ）と、開始・終局の画面への反映 |
| kifunavigationcontroller | 第13章 | 棋譜ナビゲーション（局面送りの6つの QAction・分岐） |
| imageexportcontroller | 第13章 | 部品（盤・評価値グラフ）の画像のクリップボードへのコピーと、形式を選んだファイルへの保存 |

#### ui/policy/（第6章, 第10章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| uistatepolicymanager | 第10章, 第14章 | 動作状態ごとの UI の有効・無効 |
| operationpolicy | 第6章, 第14章 | 盤の手の行き先・棋譜を移って/変えてよいか・人間が指せる手番か・対局が進行中かの判定 |
| appcapabilities | 第6章, 第14章 | 動作状態と対局の文脈から求める機能の可否の値（`AppCapabilities::compute`） |

#### ui/docks/（第10章, 第14章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| dockregistry | 第10章, 第14章 | ドックの表からの作成・規定の配置・状態の保存と復元 |
| docklayoutmanager | 第10章 | 名前付きレイアウト・起動時のレイアウト・ドックの固定 |

#### views/（第11章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| shogiview | 第11章 | 将棋盤の描画とマウス入力 |
| boardgeometry | 第11章 | 盤・駒台・座標の文字・対局者カードの位置（ウィジェット座標の値） |
| boardchromewidget | 第11章 | 盤に重ねる対局者カード・編集終了ボタン・駒箱の先後切り替え |
| playercard | 第11章, 第12章 | 対局者1人のカード（手番の札・名前・時計） |
| boardstaticlayer | 第11章 | 盤面のうち局面によらない部分（盤・マス・段筋の文字など）の画像 |
| shogiviewhighlighting | 第11章 | 盤のハイライトと矢印 |

#### widgets/（第11章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| recordpane | 第11章 | 棋譜ペイン |
| gameresultpanel | 第11章 | 終局の結果の帯（棋譜欄の上。表示と意図のシグナルだけ） |
| concealcover | 第11章 | パネルを覆って中身を見せない板（対局中に形勢と読みを隠す） |
| josekiwindow | 第11章 | 定跡ドックの中身 |
| josekitoolbar, josekipositionbar, josekistatusbar | 第11章 | 定跡ウィンドウの操作列・局面の行・状態表示 |
| josekitreewindow, josekitreetoolbar, josekitreenavigationbar, josekitreebreadcrumbbar, josekitreepreviewpane | 第11章 | 定跡ツリーのパネルと、その操作列・局面送り・パンくず・ミニ盤面の枠 |
| josekitreeview, josekitreerows, josekitreediagram, josekitreesearch, josekitreenodeitem | 第11章 | 定跡ツリーの図と、その行の並びと折りたたみ・図形の描画・検索・1手の図形 |
| josekitableview | 第11章 | 定跡手の表 |
| branchtreeview | 第11章, 第13章 | 分岐ツリーの図（`BranchTreeView`。ドックの中身の `QGraphicsView`） |
| branchnodeitem | 第11章 | 分岐ツリーの図の1手の図形（`BranchNodeItem`） |
| branchtreelayout | 第11章 | 分岐ツリーの行の折りたたみと段の割り当て |
| evaluationchartwidget | 第11章 | 評価値チャート（`EvaluationSeries` を描くだけ） |
| evaluationchartrange | 第11章 | 評価値グラフの軸の範囲と目盛りの計算 |
| engineinfowidget | 第11章 | エンジン情報（探索状況の書式を決める。列幅を自分で保存） |
| menubuttonface | 第11章 | メニューのボタンの見た目と大きさ |
| menubuttonwidget | 第11章 | メニューボタン |
| menufavoritedrag | 第11章 | お気に入りのドラッグ |
| collapsiblegroupbox | 第11章 | 折りたたみボックス |
| columnwidthmemory | 第11章 | 利用者が決めた列幅の覚えと保存 |
| elidelabel | 第11章 | テキスト省略ラベル |
| flowlayout | 第11章 | フローレイアウト |
| globaltooltip | 第11章 | ツールチップ |
| apptooltipfilter | 第11章 | ツールチップフィルタ |
| longlongspinbox | 第11章 | 64bit スピンボックス |
| numericrightaligncommadelegate | 第11章 | 数値デリゲート |
| panelbutton | 第11章 | ドックのパネルの小さなボタンの見た目と大きさ |
| dialogutils | 第11章, 第17章 | ダイアログの大きさの保存・復元など |
| fontsizehelper | 第11章, 第17章 | A-/A+ のフォントサイズ調整 |
| fontsizecontrol | 第11章 | A-/A+ のボタンの組 |
| editactions | 第11章 | 元に戻す〜貼り付けの QAction の組 |
| actionbinding | 第11章 | パネルのチェックと切り替えの QAction の結び付け |
| dialogfontscale | 第11章, 第17章 | ダイアログの A-/A+ と保存 |
| engineselector | 第11章 | 登録エンジンを選ぶ部品 |
| recentfilesmenu | 第11章 | 「履歴」ボタンのメニュー |
| timecontroleditor | 第11章 | 片方の対局者の持ち時間・秒読み・加算の欄 |
| settingsformbinding | 第11章 | 入力欄と設定の宣言の対応の表 |
| stepbuttons | 第11章 | 局面送りの6つのボタンの列 |
| analysisresultspanel, kifuanalysiscontrolbar, kifuanalysisfilterbar, kifuanalysistableview, kifuanalysissplitter | 第9章, 第11章 | 棋譜解析の結果ドックの中身と、その操作列（解析の進み）・絞り込みの帯・結果の表・表と説明の境目 |
| considerationpanel | 第9章, 第11章 | 検討ドックの中身（ツールバー・エンジン情報・候補手の表。設定の正本と実行の状態） |
| gameinfopane | 第11章 | 対局情報ドックの中身（ツールバー＋表） |
| thinkingpanel | 第11章 | 思考ドックの中身（エンジン2つ分の情報と思考の表、対局中の矢印のチェック） |
| pvtableview | 第11章 | 読み筋の表（数値の列・「盤面」ボタン・読み筋の描き方。思考の表と棋譜解析の結果の表で使う） |
| thinkingtableview | 第11章 | 思考の表（`PvTableView` の派生。対局のエンジン2つと検討タブで共用。列幅） |
| csalogpanel | 第11章, 第12章 | CSA通信ログドックの中身（`LogPanel` の派生。接続状態・手入力のコマンド） |
| logpanel | 第11章 | 通信ログのパネルの共通部分 `LogPanel` |
| toolbarwidth | 第11章 | ドックの操作列がドックの最小幅を広げないようにする |
| itemtextdelegate | 第11章 | 項目の文字を、配置を覚えて描くデリゲート |
| tablemodelutils | 第11章 | 表へのモデルの付け替え（Qt が置き換えた選択モデルを解放する） |
| tablebuttondelegate | 第11章 | 表のセルを控えめなボタンとして描画する（読み筋の盤面・定跡手の着手と編集など） |
| usilogpanel | 第7章, 第11章 | USI通信ログドックの中身（`LogPanel` の派生） |
| menuwindow | 第11章 | メニューのドックの中身（メニュー項目をボタンで並べる） |

#### dialogs/（第11章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| startgamedialog | 第11章 | 対局開始 |
| josekicoursedialog, josekicoursedetailpane, josekistudydialog, josekistudytopbar, josekistudyboard, josekistudysidepanel, josekistudypanels, josekidrillstrip, josekistudystatuspresenter | [joseki-study.md](joseki-study.md) | 定跡学習のコース一覧と学習画面 |
| kifuanalysisdialog | 第11章 | 棋譜解析 |
| mistakereviewdialog | 第9章 | 過去の悪手の復習帳の一覧 |
| shortcutlistdialog | 第11章 | キーボードショートカットの一覧 |
| tsumecollectionhomebar, tsumeprogressfilterbar, tsumecollectionsettingspanel, tsumestatusbar | [tsume-play.md](tsume-play.md) | 詰将棋の問題一覧の上の帯・履歴の絞り込み・設定の欄と、解く画面の結果の帯 |
| csagamedialog | 第11章 | CSA対局 |
| engineregistrationdialog | 第11章 | エンジン登録 |
| evaluationchartsettingsdialog | 第11章 | 評価値グラフの表示設定 |
| boardappearancedialog / boardappearancesamples | 第11章 | 対局画面の外観ダイアログと、見本の画像の描画 |
| changeenginesettingsdialog | 第11章 | エンジン設定変更 |
| promotedialog | 第6章, 第11章 | 成/不成確認（`PromoteDialog::ask()`） |
| versiondialog | 第11章 | バージョン情報 |
| tsumeshogisearchdialog | 第11章 | 詰将棋探索 |
| pvboarddialog | 第11章 | 読み筋盤面 |
| pvline | 第11章 | 読み筋盤の読み筋の値 `PvLine` |
| kifupastedialog | 第11章 | 棋譜ペースト |
| csawaitingdialog | 第11章 | CSA待機 |
| josekimergedialog | 第11章 | 定跡結合 |
| josekimovedialog | 第11章 | 定跡手入力 |
| josekimoveinputwidget | 第11章 | 定跡手の入力欄（局面の合法手の一覧） |
| enginesettingsoptionhandler | 第11章 | エンジン設定オプションのウィジェット生成・データ管理 |
| jishogiscoredialog | 第10章 | 持将棋の点数ダイアログ |
| kifusavedialogs | 第8章 | 棋譜保存の確認・保存ダイアログ |
| engineoptiondescriptions | 第7章 | エンジン設定画面のオプションの説明と分類 |
| playersetupwidget | 第11章 | 対局開始ダイアログの対局者1人の欄（game の `PlayerChoice` を使うので dialogs に置く） |

#### models/（第11章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| kifurecordlistmodel | 第11章 | 棋譜レコードモデル |
| kifubranchlistmodel | 第11章 | 分岐候補モデル |
| kifuanalysislistmodel | 第9章 | 解析結果の表のモデル（行は `KifuAnalysisRow` の値） |
| kifuanalysisrow | 第9章 | 解析結果の表の1行 |
| gameinfoeditmodel | 第11章 | 対局情報の表の中身・編集の履歴・画面に出す文字（`PresentedTextRole`） |
| josekitablemodel | 第11章 | 定跡の表のモデル（データは `JosekiBookSession`） |
| shogienginethinkingmodel | 第7章 | 思考結果モデル |
| shogiinforecord | 第7章, 第8章 | 思考情報レコード |
| enginestatusmodel | 第7章 | エンジン1台の情報欄（エンジン名・探索状況）と通信ログの行の知らせ |
| uisettingsmigrator | 第12章 | 表の列の構造に依存する設定（列幅など）の以前の版からの引き継ぎ |
| evaluationseries | 第10章 | 評価値グラフの点（先手から見た評価値の列が2本） |

#### services/（第12章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| setting | 第12章 | 設定1項目の宣言（`Setting<T>`） |
| settingscommon | 第12章 | 設定ファイルのパスと共有 `QSettings` |
| appsettings ほか `*settings` | 第12章 | ドメイン別の設定の宣言の表 |
| applicationtranslations | 第16章 | 起動時の言語の決定と翻訳ファイルの読み込み |
| notationstyle | 第16章 | 表示言語と棋譜の表記の設定（`NotationStyle`） |
| apppaths | 第12章 | 設定・データ・キャッシュの置き場所（環境変数で別の場所へ切り替えられる） |
| engineprofilestore | 第7章 | 登録エンジンの設定（一覧・USIオプション・先読みの設定）の保存形式を知る唯一の場所 |
| engineoption | 第7章 | USIオプション1つの値（`EngineOption`） |
| registeredengines | 第7章 | 登録エンジンの一覧と検索（名前・パス。GUI・CLI・自動化 API で共通） |
| engineselectionsettings | 第7章 | 機能ごとに選んだエンジンの保存 |
| strengthadvisor | 第7章 | 段級位のエンジンとの勝敗の記録と、次に勧める強さ |
| piecesoundtone | 第10章 | 駒音の音質の値 |
| settingsmigrator | 第12章 | 以前の版の設定の引き継ぎ（services の設定） |

#### common/（第4章, 第12章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| appactivitystate | 第3章, 第14章 | アプリの動作状態（`AppActivityState`）と持ち主のリース（`ActivityLease`） |
| errorbus | 第4章, 第12章 | エラー通知バス |
| logcategories | 第4章 | ログカテゴリ |
| recentfilelist | 第8章, 第11章 | 最近使ったファイルの一覧（定跡・局面集・「最近開いた棋譜」） |
| branchtreeitemroles | 第13章 | 分岐ツリーの描画と自動化で共有する項目のキー |
| threadtypes | 第9章 | スレッド間で使う共通型（ジョブの世代番号・キャンセルフラグ） |

#### app/（第1章, 第3章, 第14章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| main | 第1章 | アプリケーションエントリーポイント |
| mainwindow | 第3章, 第14章 | メインウィンドウ（.ui と閉じるときの確認・終了処理） |
| mainwindowcomposer | 第3章, 第4章, 第14章 | 合成ルート（6 ドメインモジュールは `src/app/modules/*module`、自動化起動は `mainwindowcomposer_automation.cpp`） |
| modules/appcoreservices | 第4章, 第14章 | 複数のモジュールが使う、画面に依存しない部品の所有 |
| modules/recordmodule, boardmodule, matchmodule, analysismodule, josekimodule, shellmodule | 第4章, 第10章, 第14章 | 6つのドメインモジュール（部品の所有と、内部・メニューの接続） |

#### automation/（第14章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| automationactionpolicy | 第14章 | 自動化 API が実行してよい QAction の許可リスト |
| automationcommands / automationcommands_* | 第14章 | メソッドの登録の一覧と、名前空間ごとのメソッドの実装（`x.y` は `automationcommands_x.cpp`） |
| automationdispatcher | 第14章 | JSON-RPC 2.0 の解析とメソッド表（GUI 非依存） |
| automationinput | 第14章 | 通常のマウス入力（クリック・ドラッグ）の送信 |
| automationinteractions | 第14章 | 応答の後に行う UI 操作の予約と結果の記録（`ui.interaction`）、遅延呼び出し `AutomationDeferredCall` |
| automationserver | 第4章, 第14章 | 自動化 API のローカルソケットサーバー（改行区切り JSON-RPC 2.0） |
| automationwidgetadapters | 第14章 | 部品の型ごとの読み書きの表 |

#### headless/（第14章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| automationendpoint | 第14章 | 自動化 API の接続先（既定のソケット・エンドポイントファイル・1メッセージの上限。サーバーと CLI の environment で共通） |
| automationmethodspecs | 第14章 | 自動化 API の全メソッドの引数の表 |
| errorkinds | 第14章 | エラーの分類 `ErrorKind` と語・JSON-RPC のコードの表（CLI・自動化 API・MCP で共有） |
| kifuconversionservice | 第8章 | 棋譜ファイル・文字列を各形式へ変換する GUI 非依存サービス（CLI の変換・解析が使う） |
| inputpath / outputpath | 第14章 | 読み込むファイル・書き出し先の事前検査（CLI と自動化 API で共通） |
| recordjson | 第14章 | 棋譜の行の JSON（CLI の convert-kifu と自動化 API の kifu.get で共通） |
| paramspec | 第14章 | 引数の表の部品（`ParamSpec`・`OperationSpec`）と JSON Schema の出力・検査（CLI・自動化 API・MCP で共有） |

#### cli/（第14章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| main / cliargs / clioutput / clicommands_* | 第14章 | `shogiboardq-cli`（GUI を起動しない JSON 出力コマンド。MCP サーバーが呼び出す） |
| clicommandspecs | 第14章 | 全コマンドの引数の表（オプションの登録・使い方の文・JSON への変換と検査） |
| boardimagerenderer | 第13章 | 盤面画像の描画（render-board。cli で views を使うのはこれだけ） |
| enginecatalog | 第14章 | 登録エンジンの名前の解決 |
| matesearchrunner | 第9章 | 登録エンジンで詰みを探す実行器（mate） |
| tsumeverificationrunner | 第9章 | 詰将棋の検証の実行器（verify-tsume） |
| sfenvalidationjson | 第14章 | SFEN の検査結果の JSON（validate-sfen） |

#### resources/（第1章, 第16章）

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| shogiboardq.qrc | 第1章 | Qtリソース定義 |
| translations/ShogiBoardQ_ja_JP.ts | 第1章, 第16章 | 日本語翻訳 |
| translations/ShogiBoardQ_en.ts | 第1章, 第16章 | 英語翻訳 |
| translations/ShogiBoardQ_zh_CN.ts | 第16章 | 簡体字中国語翻訳 |
| translations/ShogiBoardQ_zh_TW.ts | 第16章 | 繁体字中国語翻訳 |

#### その他

| ファイル | 解説章 | 内容 |
|---------|--------|------|
| CMakeLists.txt | 第1章 | CMakeビルド設定 |
| CLAUDE.md | 第1章, 第4章 | 開発ガイドライン |
| mcp/ | 第14章 | MCP サーバー（`shogiboardq-cli` と自動化 API を呼び出す） |

---

### 18.5 章別 主要トピック索引

各章の主要トピックへのクイックリファレンス。

| トピック | 章 | 節 |
|---------|----|----|
| SFEN記法 | 第2章 | §2.3 |
| USI指し手記法 | 第2章 | §2.4 |
| 棋譜フォーマット比較 | 第2章 | §2.5 |
| レイヤー構造と層間の依存ルール | 第3章 | §3.1–§3.2 |
| 動作状態（AppActivityState）と対局者（MatchPlayers） | 第3章 | §3.4 |
| Deps構造体パターン | 第4章 | §4.1 |
| 合成ルート（MainWindowComposer） | 第4章 | §4.2 |
| シグナルと std::function コールバック | 第4章 | §4.3 |
| ドメインモジュールの接続 | 第4章 | §4.4 |
| MVP分割（Presenter/Controller/Coordinator） | 第4章 | §4.5 |
| ErrorBusシングルトン | 第4章 | §4.6 |
| connect()でのラムダ禁止 | 第4章 | §4.7 |
| 局面の値 Position（81マスの `std::array<Piece, 81>`・持ち駒）と表示の盤 ShogiBoard | 第5章 | §5.2 |
| 対局者（MatchPlayers） | 第5章 | §5.6 |
| MatchCoordinator（対局司令塔） | 第6章 | §6.2 |
| MatchRecordSession・LocalGameUiController（対局の流れの UI 側・棋譜の受け手） | 第6章 | §6.9 |
| LiveMatchDriver（3つの司令塔に共通の対局の手順） | 第6章 | §6.1・§6.11 |
| エンジン3層構造（Usi/UsiEngineSession/EngineProcessManager） | 第7章 | §7.1 |
| USI プロトコルの状態機械（UsiProtocolMachine の状態と効果） | 第7章 | §7.2・§7.4 |
| 分岐ツリー（KifuBranchTree/Node） | 第8章 | §8.2 |
| TerminalType（終局手の種類） | 第8章 | §8.2 |
| 検討・棋譜解析・詰将棋探索の3モード比較 | 第9章 | §9.1 |
| 検討モード（Consideration） | 第9章 | §9.4–§9.5 |
| 棋譜解析（KifuAnalysis） | 第9章 | §9.6 |
| 詰将棋探索（TsumeSearch） | 第9章 | §9.7 |
| ShogiViewの描画パイプライン | 第11章 | §11.1 |
| CSAプロトコル状態遷移（CsaProtocolSession） | 第12章 | §12.2 |
| 設定の宣言の表（`Setting<T>`）とINI永続化 | 第12章 | §12.5 |
| ドメインモジュールと AppActivityState | 第14章 | §14.2 |
| 起動の手順 | 第14章 | §14.4 |
| MainWindow から切り出した責務 | 第14章 | §14.7 |
| ユースケースシーケンス図（5パターン） | 第15章 | §15.1–§15.5 |
| Qt Linguistワークフロー | 第16章 | §16.1 |
| 新機能追加チェックリスト | 第17章 | §17.8 |

<!-- chapter-18-end -->
