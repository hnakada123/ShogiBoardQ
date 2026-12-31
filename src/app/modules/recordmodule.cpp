/// @file recordmodule.cpp
/// @brief 棋譜サブシステムモジュールの実装

#include "recordmodule.h"
#include "appcoreservices.h"
#include "ui_mainwindow.h"

#include <QMainWindow>
#include <QMenu>
#include <QStatusBar>
#include <functional>

#include "branchtreeeditcontroller.h"
#include "branchtreeview.h"
#include "commentcontroller.h"
#include "commenteditorpanel.h"
#include "gameboard.h"
#include "gameinfopane.h"
#include "kifubranchlistmodel.h"
#include "kifubranchtree.h"
#include "kifuclipboardcontroller.h"
#include "kifudisplaypresenter.h"
#include "kifudocument.h"
#include "kifufilecontroller.h"
#include "kifulibraryuicontroller.h"
#include "kifuloader.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "kifurecordlistmodel.h"
#include "livegamesession.h"
#include "operationpolicy.h"
#include "pendingdocumenteditors.h"
#include "recentkifucontroller.h"
#include "recordpane.h"

RecordModule::RecordModule(QMainWindow& window, QStatusBar* statusBar, AppCoreServices& core)
    : QObject(nullptr)
    , m_core(core)
    , m_recordPane(new RecordPane(&window))
    , m_commentEditor(new CommentEditorPanel(&window))
    , m_branchTreeView(new BranchTreeView(&window))
    , m_gameInfoPane(new GameInfoPane(&window))
{
    KifuBranchTree* branchTree = m_core.branchTree();
    KifuNavigationState* navState = m_core.navState();
    KifuDocument* document = m_core.document();
    OperationPolicy* policy = m_core.operationPolicy();

    m_kifuRecord = std::make_unique<KifuRecordListModel>(branchTree);
    m_kifuBranch = std::make_unique<KifuBranchListModel>(branchTree);

    m_recordPane->setModels(m_kifuRecord.get(), m_kifuBranch.get());

    KifuDisplayPresenter::Deps dd;
    dd.navState = navState;
    dd.liveSession = m_core.liveGameSession();
    dd.recordModel = m_kifuRecord.get();
    dd.branchModel = m_kifuBranch.get();
    dd.recordView = m_recordPane->kifuView();
    dd.treeView = m_branchTreeView;
    m_kifuDisplay = std::make_unique<KifuDisplayPresenter>(dd);

    CommentController::Deps cd;
    cd.editor = m_commentEditor;
    cd.navState = navState;
    cd.document = document;
    cd.parentWidget = &window;
    cd.statusBar = statusBar;
    cd.policy = policy;
    m_commentController = std::make_unique<CommentController>(cd);

    m_kifuLoader = std::make_unique<KifuLoader>(document);

    KifuNavigationController::Guards navGuards;
    navGuards.canBrowse = std::bind(&OperationPolicy::canBrowseRecord, policy);
    navGuards.leaveGuards.append(std::bind(&CommentController::confirmLeaveEditingMove, m_commentController.get()));
    m_kifuNavController = std::make_unique<KifuNavigationController>(navState, std::move(navGuards));

    BranchTreeEditController::Deps ed;
    ed.tree = branchTree;
    ed.navState = navState;
    ed.navController = m_kifuNavController.get();
    ed.policy = policy;
    ed.parentWidget = &window;
    m_branchEdit = std::make_unique<BranchTreeEditController>(ed);

    KifuFileController::Deps fd;
    fd.parentWidget = &window;
    fd.document = document;
    fd.loader = m_kifuLoader.get();
    fd.activity = &m_core.activity();
    fd.operationPolicy = policy;
    fd.pendingEditors = &m_core.pendingEditors();
    m_kifuFileController = std::make_unique<KifuFileController>(fd);

    KifuLibraryUiController::Deps ld;
    ld.parentWidget = &window;
    ld.kifuFileController = m_kifuFileController.get();
    ld.navState = navState;
    ld.operationPolicy = policy;
    ld.activity = &m_core.activity();
    m_kifuLibraryUi = std::make_unique<KifuLibraryUiController>(ld);

    m_kifuClipboard = std::make_unique<KifuClipboardController>(
        KifuClipboardController::Deps{document, m_core.gameBoard()->board(), navState, &m_core.pendingEditors()});
}

RecordModule::~RecordModule()
{
    if (m_branchTreeView) m_branchTreeView->setTree(nullptr);
}

void RecordModule::wireInternal(QStatusBar* statusBar)
{
    KifuNavigationController* nav = m_kifuNavController.get();
    nav->bindButtons(m_recordPane->stepButtons());
    nav->addStepShortcuts(m_recordPane->window());
    connect(m_recordPane, &RecordPane::mainRowChanged, nav, &KifuNavigationController::selectRecordRow);
    connect(m_recordPane, &RecordPane::branchRowActivated, nav, &KifuNavigationController::selectBranchCandidateRow);
    connect(m_branchTreeView, &BranchTreeView::nodeActivated, nav, &KifuNavigationController::selectBranchTreeNode);
    connect(nav, &KifuNavigationController::navigationRejected,
            m_kifuDisplay.get(), &KifuDisplayPresenter::refresh, Qt::QueuedConnection);

    connect(m_branchTreeView, &BranchTreeView::nodeContextMenuAboutToShow,
            m_branchEdit.get(), &BranchTreeEditController::onNodeContextMenuAboutToShow);
    connect(m_recordPane, &RecordPane::branchContextMenuRequested,
            m_branchEdit.get(), &BranchTreeEditController::onCandidateContextMenuRequested);

    connect(m_commentEditor, &CommentEditorPanel::commentUpdated,
            m_commentController.get(), &CommentController::onCommentUpdated);
    connect(m_recordPane, &RecordPane::bookmarkEditRequested,
            m_commentController.get(), &CommentController::onBookmarkEditRequested);

    KifuDocument* doc = m_core.document();
    connect(doc, &KifuDocument::commentChanged, m_kifuRecord.get(), &KifuRecordListModel::refreshNode);
    connect(doc, &KifuDocument::commentChanged, m_branchTreeView, &BranchTreeView::refreshNode);
    connect(doc, &KifuDocument::bookmarkChanged, m_kifuRecord.get(), &KifuRecordListModel::refreshNode);

    GameInfoPane* gameInfo = m_gameInfoPane;
    PendingDocumentEditors& pendingEditors = m_core.pendingEditors();
    pendingEditors.add(gameInfo, std::bind(&GameInfoPane::commitPendingEditor, gameInfo),
                       std::bind(&GameInfoPane::hasPendingEditor, gameInfo));
    pendingEditors.add(m_commentController.get(),
                       std::bind(&CommentController::commitPendingComment, m_commentController.get()),
                       std::bind(&CommentController::hasPendingComment, m_commentController.get()));

    connect(doc, &KifuDocument::headerReset, gameInfo, &GameInfoPane::setGameInfo);
    connect(doc, &KifuDocument::headerValueSet, gameInfo, &GameInfoPane::updateGameInfoValue);
    connect(gameInfo, &GameInfoPane::gameInfoEdited, doc, &KifuDocument::editHeader);

    connect(m_kifuFileController.get(), &KifuFileController::statusMessage, statusBar, &QStatusBar::showMessage);
    connect(m_kifuClipboard.get(), &KifuClipboardController::statusMessage, statusBar, &QStatusBar::showMessage);
}

void RecordModule::wireMenuActions(Ui::MainWindow& ui)
{
    KifuFileController* files = m_kifuFileController.get();
    connect(ui.actionOpenKifuFile, &QAction::triggered, files, &KifuFileController::chooseAndLoadKifuFile);
    m_recentKifu = std::make_unique<RecentKifuController>(ui.menuRecentKifu, files, m_recordPane->window());
    ui.menuRecentKifu->setEnabled(ui.actionOpenKifuFile->isEnabled());
    connect(ui.actionOpenKifuFile, &QAction::enabledChanged, ui.menuRecentKifu, &QMenu::setEnabled);
    connect(ui.actionKifuLibrary, &QAction::triggered, m_kifuLibraryUi.get(), &KifuLibraryUiController::openLibraryDialog);
    connect(ui.actionSave, &QAction::triggered, files, &KifuFileController::overwriteKifuFile);
    connect(ui.actionSaveAs, &QAction::triggered, files, &KifuFileController::saveKifuToFile);
    connect(ui.actionPasteKifu, &QAction::triggered, files, &KifuFileController::pasteKifuFromClipboard);
    connect(ui.actionSfenCollectionViewer, &QAction::triggered, files, &KifuFileController::openSfenCollection);

    KifuClipboardController* copy = m_kifuClipboard.get();
    connect(ui.actionCopyKIF, &QAction::triggered, copy, &KifuClipboardController::copyKifToClipboard);
    connect(ui.actionCopyKI2, &QAction::triggered, copy, &KifuClipboardController::copyKi2ToClipboard);
    connect(ui.actionCopyCSA, &QAction::triggered, copy, &KifuClipboardController::copyCsaToClipboard);
    connect(ui.actionCopyUSICurrent, &QAction::triggered, copy, &KifuClipboardController::copyUsiCurrentToClipboard);
    connect(ui.actionCopyUSIAll, &QAction::triggered, copy, &KifuClipboardController::copyUsiToClipboard);
    connect(ui.actionCopyJKF, &QAction::triggered, copy, &KifuClipboardController::copyJkfToClipboard);
    connect(ui.actionCopyUSEN, &QAction::triggered, copy, &KifuClipboardController::copyUsenToClipboard);
    connect(ui.actionCopySFEN, &QAction::triggered, copy, &KifuClipboardController::copySfenToClipboard);
    connect(ui.actionCopyBOD, &QAction::triggered, copy, &KifuClipboardController::copyBodToClipboard);
}

void RecordModule::initializeDisplay()
{
    m_gameInfoPane->setGameInfo(m_core.document()->header(), true);
    m_kifuDisplay->refresh();
}

bool RecordModule::confirmClose()
{
    return !m_kifuFileController || m_kifuFileController->confirmDiscardUnsaved();
}

KifuDocument* RecordModule::document() const { return m_core.document(); }
KifuBranchTree* RecordModule::branchTree() const { return m_core.branchTree(); }
KifuNavigationState* RecordModule::navState() const { return m_core.navState(); }
LiveGameSession* RecordModule::liveGameSession() const { return m_core.liveGameSession(); }
RecordPane* RecordModule::recordPane() const { return m_recordPane; }
BranchTreeView* RecordModule::branchTreeView() const { return m_branchTreeView; }
CommentEditorPanel* RecordModule::commentEditor() const { return m_commentEditor; }
GameInfoPane* RecordModule::gameInfoPane() const { return m_gameInfoPane; }
