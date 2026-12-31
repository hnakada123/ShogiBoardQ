/// @file mainwindowactionpolicy.cpp
/// @brief メインウィンドウの各 QAction への自動化許可タグ付けの実装

#include "mainwindowactionpolicy.h"

#include "automationmeta.h"
#include "ui_mainwindow.h"

namespace {

// 自動化 API から実行してよい QAction（Ui::MainWindow のメンバポインタ単一表。
// 終了・上書き保存・外部サイトを開く・設定リセットなど、ユーザーの意図なしに実行すべきでない動作は未タグ＝拒否とする）
constexpr QAction* Ui::MainWindow::* kAllowedActions[] = {
    // ファイル・棋譜
    &Ui::MainWindow::actionOpenKifuFile,
    &Ui::MainWindow::actionKifuLibrary,
    &Ui::MainWindow::actionSaveAs,
    &Ui::MainWindow::actionPasteKifu,
    &Ui::MainWindow::actionSfenCollectionViewer,
    &Ui::MainWindow::actionSaveBoardImage,
    &Ui::MainWindow::actionSaveEvaluationGraph,
    &Ui::MainWindow::actionCopyKIF,
    &Ui::MainWindow::actionCopyKI2,
    &Ui::MainWindow::actionCopyCSA,
    &Ui::MainWindow::actionCopyJKF,
    &Ui::MainWindow::actionCopyUSEN,
    &Ui::MainWindow::actionCopyUSIAll,
    &Ui::MainWindow::actionCopyUSICurrent,
    &Ui::MainWindow::actionCopySFEN,
    &Ui::MainWindow::actionCopyBOD,
    &Ui::MainWindow::actionCopyBoardToClipboard,
    &Ui::MainWindow::actionCopyEvalGraphToClipboard,
    // 対局
    &Ui::MainWindow::actionNewGame,
    &Ui::MainWindow::actionStartGame,
    &Ui::MainWindow::actionCoach,
    &Ui::MainWindow::actionResign,
    &Ui::MainWindow::actionBreakOffGame,
    &Ui::MainWindow::actionResumeGame,
    &Ui::MainWindow::actionUndoMove,
    &Ui::MainWindow::actionMakeImmediateMove,
    &Ui::MainWindow::actionCSA,
    &Ui::MainWindow::actionJishogiScore,
    &Ui::MainWindow::actionNyugyokuDeclaration,
    // 解析・詰将棋
    &Ui::MainWindow::actionAnalyzeKifu,
    &Ui::MainWindow::actionCancelAnalyzeKifu,
    &Ui::MainWindow::actionTsumeShogiSearch,
    &Ui::MainWindow::actionStopTsumeSearch,
    &Ui::MainWindow::actionTsumeshogiGenerator,
    &Ui::MainWindow::actionTsumePlay,
    &Ui::MainWindow::actionJosekiStudy,
    &Ui::MainWindow::actionMistakeReview,
    // 局面編集
    &Ui::MainWindow::actionStartEditPosition,
    &Ui::MainWindow::actionEndEditPosition,
    &Ui::MainWindow::actionSetHiratePosition,
    &Ui::MainWindow::actionSetTsumePosition,
    &Ui::MainWindow::actionReturnAllPiecesToStand,
    &Ui::MainWindow::actionChangeTurn,
    // 表示
    &Ui::MainWindow::actionFlipBoard,
    &Ui::MainWindow::actionShowJosekiArrows,
    &Ui::MainWindow::actionLegalMoves,
    &Ui::MainWindow::actionEnlargeBoard,
    &Ui::MainWindow::actionShrinkBoard,
    &Ui::MainWindow::actionToolBar,
    &Ui::MainWindow::actionLockDocks,
    &Ui::MainWindow::actionResetDockLayout,
    &Ui::MainWindow::actionSaveDockLayout,
    &Ui::MainWindow::actionMenuWindow,
    &Ui::MainWindow::actionBoardAppearance,
    &Ui::MainWindow::actionFontSettings,
    &Ui::MainWindow::actionPieceSound,
    &Ui::MainWindow::actionPieceSoundSettings,
    &Ui::MainWindow::actionByoyomiSound,
    &Ui::MainWindow::actionByoyomiSoundSettings,
    // 設定・情報
    &Ui::MainWindow::actionEngineSettings,
    &Ui::MainWindow::actionNotationAuto,
    &Ui::MainWindow::actionNotationJapanese,
    &Ui::MainWindow::actionNotationWestern,
    &Ui::MainWindow::actionNotationOrigin,
    &Ui::MainWindow::actionNotationHelp,
    &Ui::MainWindow::actionLanguageSystem,
    &Ui::MainWindow::actionLanguageJapanese,
    &Ui::MainWindow::actionLanguageEnglish,
    &Ui::MainWindow::actionLanguageChineseSimplified,
    &Ui::MainWindow::actionLanguageChineseTraditional,
    &Ui::MainWindow::actionColorSchemeSystem,
    &Ui::MainWindow::actionColorSchemeLight,
    &Ui::MainWindow::actionColorSchemeDark,
    &Ui::MainWindow::actionShortcutList,
    &Ui::MainWindow::actionVersionInfo,
};

} // namespace

void MainWindowActionPolicy::apply(Ui::MainWindow& ui)
{
    for (QAction* Ui::MainWindow::* member : kAllowedActions) {
        AutomationMeta::allowAction(ui.*member);
    }
    // P2P 対局は撮影用ビルド＋明示環境変数のときのみ許可（通常ビルドでは拒否）
    AutomationMeta::setActionAccess(ui.actionP2pGame, AutomationMeta::ActionAccess::P2pDocsLabOnly);
}
