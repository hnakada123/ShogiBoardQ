/// @file menuactionswiring.cpp
/// @brief メニュー・ツールバーの項目を、処理する部品へつなぐ

#ifdef SBQ_ENABLE_P2P
#include "p2pgameuicontroller.h"
#endif
#include "menuactionswiring.h"
#include "ui_mainwindow.h"

#include "analysissession.h"
#include "boardinteractioncontroller.h"
#include "csagameuicontroller.h"
#include "docklayoutmanager.h"
#include "dockregistry.h"
#include "dialoglauncher.h"
#include "localgameuicontroller.h"
#include "matchrecordsession.h"
#include "imageexportcontroller.h"
#include "kifuanalysiscontroller.h"
#include "kifuclipboardcontroller.h"
#include "kifufilecontroller.h"
#include "languagecontroller.h"
#include "mainwindowactions.h"
#include "mainwindowappearancecontroller.h"
#include "menuwindowcontroller.h"
#include "piecesoundplayer.h"
#include "byoyomisoundplayer.h"
#include "positioneditsession.h"
#include "settingsresetcontroller.h"
#include "tsumesearchcontroller.h"

#include <QApplication>

namespace MenuActionsWiring {

namespace {

/// チェックできる項目: 設定を持つ部品の今の値 checked から始め、変えたら receiver に渡す（保存は receiver が行う）。
/// メニューではアイコンの代わりにチェックの印を出す
template<class Receiver>
void bindCheck(QAction* action, bool checked, Receiver* receiver, void (Receiver::*slot)(bool))
{
    action->setIconVisibleInMenu(false);
    action->setChecked(checked);
    QObject::connect(action, &QAction::toggled, receiver, slot);
}

void wireFileMenu(const Deps& d)
{
    Ui::MainWindow* ui = d.ui;
    QObject::connect(ui->actionNewGame, &QAction::triggered, d.actions, &MainWindowActions::resetToInitialState);
    QObject::connect(ui->actionOpenKifuFile, &QAction::triggered, d.kifuFiles, &KifuFileController::chooseAndLoadKifuFile);
    QObject::connect(ui->actionSave, &QAction::triggered, d.kifuFiles, &KifuFileController::overwriteKifuFile);
    QObject::connect(ui->actionSaveAs, &QAction::triggered, d.kifuFiles, &KifuFileController::saveKifuToFile);
    QObject::connect(ui->actionSaveBoardImage, &QAction::triggered, d.images, &ImageExportController::saveBoardImage);
    QObject::connect(ui->actionSaveEvaluationGraph, &QAction::triggered, d.images, &ImageExportController::saveEvalGraphImage);
    QObject::connect(ui->actionQuit, &QAction::triggered, d.actions, &MainWindowActions::requestQuit);
}

void wireEditMenu(const Deps& d)
{
    Ui::MainWindow* ui = d.ui;
    KifuClipboardController* copy = d.clipboard;
    QObject::connect(ui->actionCopyKIF, &QAction::triggered, copy, &KifuClipboardController::copyKifToClipboard);
    QObject::connect(ui->actionCopyKI2, &QAction::triggered, copy, &KifuClipboardController::copyKi2ToClipboard);
    QObject::connect(ui->actionCopyCSA, &QAction::triggered, copy, &KifuClipboardController::copyCsaToClipboard);
    QObject::connect(ui->actionCopyUSICurrent, &QAction::triggered, copy, &KifuClipboardController::copyUsiCurrentToClipboard);
    QObject::connect(ui->actionCopyUSIAll, &QAction::triggered, copy, &KifuClipboardController::copyUsiToClipboard);
    QObject::connect(ui->actionCopyJKF, &QAction::triggered, copy, &KifuClipboardController::copyJkfToClipboard);
    QObject::connect(ui->actionCopyUSEN, &QAction::triggered, copy, &KifuClipboardController::copyUsenToClipboard);
    QObject::connect(ui->actionCopySFEN, &QAction::triggered, copy, &KifuClipboardController::copySfenToClipboard);
    QObject::connect(ui->actionCopyBOD, &QAction::triggered, copy, &KifuClipboardController::copyBodToClipboard);
    QObject::connect(ui->actionPasteKifu, &QAction::triggered, d.kifuFiles, &KifuFileController::pasteKifuFromClipboard);
    QObject::connect(ui->actionSfenCollectionViewer, &QAction::triggered, d.kifuFiles, &KifuFileController::openSfenCollection);
    QObject::connect(ui->actionCopyBoardToClipboard, &QAction::triggered, d.images, &ImageExportController::copyBoardToClipboard);
    QObject::connect(ui->actionCopyEvalGraphToClipboard, &QAction::triggered, d.images, &ImageExportController::copyEvalGraphToClipboard);
    // 局面編集（終了と、編集中の盤の操作）
    PositionEditSession* edit = d.positionEdit;
    QObject::connect(ui->actionStartEditPosition, &QAction::triggered, d.actions, &MainWindowActions::beginPositionEditing);
    QObject::connect(ui->actionEndEditPosition, &QAction::triggered, edit, &PositionEditSession::finish);
    QObject::connect(ui->actionReturnAllPiecesToStand, &QAction::triggered, edit, &PositionEditSession::returnAllPiecesToBox);
    QObject::connect(ui->actionSetHiratePosition, &QAction::triggered, edit, &PositionEditSession::setHiratePosition);
    QObject::connect(ui->actionSetTsumePosition, &QAction::triggered, edit, &PositionEditSession::setTsumePosition);
    QObject::connect(ui->actionChangeTurn, &QAction::triggered, edit, &PositionEditSession::toggleSideToMove);
}

void wireGameMenu(const Deps& d)
{
    Ui::MainWindow* ui = d.ui;
    MatchRecordSession* recordSession = d.recordSession;
    LocalGameUiController* localUi = d.localGameUi;
    DialogLauncher* dialogs = d.dialogs;
    QObject::connect(ui->actionStartGame, &QAction::triggered, localUi, &LocalGameUiController::startGameFromDialog);
    QObject::connect(ui->actionCSA, &QAction::triggered, d.csaUi, &CsaGameUiController::openGameDialog);
#ifdef SBQ_ENABLE_P2P
    if (d.p2pUi) QObject::connect(ui->actionP2pGame, &QAction::triggered, d.p2pUi, &P2pGameUiController::openWindow);
#endif
    QObject::connect(ui->actionResign, &QAction::triggered, recordSession, &MatchRecordSession::resign);
    QObject::connect(ui->actionUndoMove, &QAction::triggered, localUi, &LocalGameUiController::undoTwoMoves);
    QObject::connect(ui->actionMakeImmediateMove, &QAction::triggered, recordSession, &MatchRecordSession::makeEngineMoveNow);
    QObject::connect(ui->actionBreakOffGame, &QAction::triggered, recordSession, &MatchRecordSession::breakOff);
    QObject::connect(ui->actionResumeGame, &QAction::triggered, localUi, &LocalGameUiController::resumeInterruptedGame);
    QObject::connect(ui->actionTsumePlay, &QAction::triggered, dialogs, &DialogLauncher::displayTsumePlayDialog);
    QObject::connect(ui->actionAnalyzeKifu, &QAction::triggered, d.kifuAnalysis, &KifuAnalysisController::showDialogAndStart);
    QObject::connect(ui->actionCancelAnalyzeKifu, &QAction::triggered, d.kifuAnalysis, &KifuAnalysisController::stop);
    QObject::connect(ui->actionTsumeShogiSearch, &QAction::triggered, d.tsumeSearch, &TsumeSearchController::showDialogAndStart);
    QObject::connect(ui->actionStopTsumeSearch, &QAction::triggered, d.analysis, &AnalysisSession::stop);
    QObject::connect(ui->actionTsumeshogiGenerator, &QAction::triggered, dialogs, &DialogLauncher::displayTsumeshogiGeneratorDialog);
    QObject::connect(ui->actionJishogiScore, &QAction::triggered, dialogs, &DialogLauncher::displayJishogiScoreDialog);
    QObject::connect(ui->actionNyugyokuDeclaration, &QAction::triggered, recordSession, &MatchRecordSession::declareNyugyoku);
}

void wireDisplayMenu(const Deps& d)
{
    Ui::MainWindow* ui = d.ui;
    MainWindowAppearanceController* appearance = d.appearance;
    QObject::connect(ui->actionFlipBoard, &QAction::triggered, appearance, &MainWindowAppearanceController::flipBoard);
    QObject::connect(ui->actionEnlargeBoard, &QAction::triggered, appearance, &MainWindowAppearanceController::onActionEnlargeBoardTriggered);
    QObject::connect(ui->actionShrinkBoard, &QAction::triggered, appearance, &MainWindowAppearanceController::onActionShrinkBoardTriggered);
    QObject::connect(ui->actionBoardAppearance, &QAction::triggered, d.dialogs, &DialogLauncher::displayBoardAppearanceDialog);
    bindCheck(ui->actionLegalMoves, d.boardController->legalMovesVisible(), d.boardController,
              &BoardInteractionController::setLegalMovesVisible);
    QObject::connect(ui->actionFontSettings, &QAction::triggered, d.dialogs, &DialogLauncher::displayFontSettingsDialog);
    bindCheck(ui->actionToolBar, appearance->isToolBarVisible(), appearance,
              &MainWindowAppearanceController::onToolBarVisibilityToggled);
    // ドックの配置
    DockLayoutManager* layout = d.dockLayout;
    QObject::connect(ui->actionResetDockLayout, &QAction::triggered, d.docks, &DockRegistry::resetToDefault);
    QObject::connect(ui->actionSaveDockLayout, &QAction::triggered, layout, &DockLayoutManager::saveLayoutAs);
    bindCheck(ui->actionLockDocks, layout->docksLocked(), layout, &DockLayoutManager::setDocksLocked);
    // ツールバーだけにある項目
    QObject::connect(ui->actionMenuWindow, &QAction::triggered, d.menuWindow, &MenuWindowController::toggleWindow);
}

void wireSettingsMenu(const Deps& d)
{
    Ui::MainWindow* ui = d.ui;
    QObject::connect(ui->actionEngineSettings, &QAction::triggered, d.dialogs, &DialogLauncher::displayEngineSettingsDialog);
    bindCheck(ui->actionPieceSound, d.pieceSound->isEnabled(), d.pieceSound, &PieceSoundPlayer::setEnabled);
    QObject::connect(ui->actionPieceSoundSettings, &QAction::triggered, d.dialogs, &DialogLauncher::displayPieceSoundSettingsDialog);
    bindCheck(ui->actionByoyomiSound, d.byoyomiSound->isEnabled(), d.byoyomiSound, &ByoyomiSoundPlayer::setEnabled);
    QObject::connect(ui->actionByoyomiSoundSettings, &QAction::triggered, d.dialogs, &DialogLauncher::displayByoyomiSoundSettingsDialog);
    QObject::connect(ui->actionResetSettings, &QAction::triggered, d.settingsReset, &SettingsResetController::confirmAndQuit);
    // 指し手の表記（言語に合わせる・日本式・英語式の組は LanguageController がつなぐ）
    bindCheck(ui->actionNotationOrigin, d.language->notationOrigin(), d.language, &LanguageController::onOriginTriggered);
    QObject::connect(ui->actionNotationHelp, &QAction::triggered, d.language, &LanguageController::showNotationHelp);
}

void wireHelpMenu(const Deps& d)
{
    Ui::MainWindow* ui = d.ui;
    QObject::connect(ui->actionVersionInfo, &QAction::triggered, d.dialogs, &DialogLauncher::displayVersionInformation);
    QObject::connect(ui->actionOpenWebsite, &QAction::triggered, d.dialogs, &DialogLauncher::openProjectWebsite);
    QObject::connect(ui->actionAboutQt, &QAction::triggered, qApp, &QApplication::aboutQt);
}

} // namespace

void wire(const Deps& d)
{
    Q_ASSERT(d.ui && d.actions && d.dialogs && d.kifuFiles && d.clipboard && d.recordSession && d.localGameUi
             && d.csaUi && d.menuWindow && d.analysis && d.positionEdit && d.kifuAnalysis && d.tsumeSearch
             && d.appearance && d.images && d.boardController && d.pieceSound && d.byoyomiSound
             && d.settingsReset && d.docks && d.dockLayout && d.language);
    wireFileMenu(d);
    wireEditMenu(d);
    wireDisplayMenu(d);
    wireGameMenu(d);
    wireSettingsMenu(d);
    wireHelpMenu(d);
}

} // namespace MenuActionsWiring
