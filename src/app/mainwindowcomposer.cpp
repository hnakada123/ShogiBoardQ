/// @file mainwindowcomposer.cpp
/// @brief 合成ルートの起動・終了手順と終了確認

#ifdef SBQ_ENABLE_P2P
#include "p2pgamecoordinator.h"
#include "p2pgameuicontroller.h"
#endif
#include "mainwindowcomposer.h"
#include "mainwindow.h"
#include "ui_mainwindow.h"

#include "appsettings.h"
#include "csagamecoordinator.h"
#include "docklayoutmanager.h"
#include "dockregistry.h"
#include "engineslots.h"
#include "gamechannels.h"
#include "operationpolicy.h"
#include "josekiwindowcontroller.h"
#include "kifudisplaypresenter.h"
#include "kifudocument.h"
#include "kifufilecontroller.h"
#include "mainwindowappearancecontroller.h"
#include "matchcoordinator.h"
#include "sessionresetcoordinator.h"
#include "gameboard.h"
#include "shogiview.h"

MainWindowComposer::MainWindowComposer(MainWindow& window, Ui::MainWindow& ui)
    : QObject(&window)
    , m_window(window)
    , m_ui(ui)
{
    // MainWindow::findChildren で探索できるよう QObject ツリーにぶら下げる。
    // 破棄時はメンバの逆順デストラクタが QObject::~QObject() より先に走り、親から外れてから基底が破棄される
    m_ownedCoreControllers.setParent(this);
    m_ownedCoordinators.setParent(this);
    m_ownedPresenters.setParent(this);
    m_ownedUiControllers.setParent(this);
}

MainWindowComposer::~MainWindowComposer()
{
    // 破棄中に ActivityLease が手放されても、破棄途中の画面コントローラへ状態変更が飛ばないようにする
    disconnect(&m_activity, &AppActivityState::changed, nullptr, nullptr);
    // 上位層の MatchRecordSession が司令塔より先に破棄されるため、棋譜の受け手への参照を先に切る
    if (m_c.gameChannels) m_c.gameChannels->setRecordSinkAll(nullptr);
    if (m_c.document) m_c.document->clearPendingEditors();
}

void MainWindowComposer::compose()
{
    // 1) 生成。依存する部品が先にできている順に、起動時に1回だけ作る
    createRecordAndModels();
    createBoard();
    createPanels();
    createMatchAndAnalysis();
    createPresentersAndDocks();
    createSessions();
    createControllers();

    // 2) 部品どうしのシグナル接続
    connectRecord();
    connectBoard();
    connectGame();
    connectAnalysisAndUi();

    // 3) 初期表示
    finalizeUi();
}

void MainWindowComposer::finalizeUi()
{
    // 棋譜欄・分岐の初期表示（対局は始めない。盤は作ったときに渡してある。対局情報の対局者名は空なので、
    // 盤には PlayerInfoPresenter が「先手」「後手」と補って出す）
    m_c.kifuDisplay->refresh();

    // ウィンドウの大きさ（小さすぎる保存値は使わない）と、起動時のドックのレイアウト
    const QSize windowSize = AppSettings::mainWindowSize();
    if (windowSize.width() > 100 && windowSize.height() > 100) m_window.resize(windowSize);
    m_c.dockLayoutManager->restoreStartupLayoutIfSet();

    m_c.appearance->installAppToolTips();
}

void MainWindowComposer::shutdown()
{
    if (m_shutdownDone) return;
    m_shutdownDone = true;

    // 設定保存（ウィンドウ・ドックの配置。盤のマスの大きさは変わるたびに MainWindowAppearanceController が保存する）
    AppSettings::mainWindowSize.set(m_window.size());
    if (m_c.dockRegistry) m_c.dockRegistry->saveStates();

#ifdef SBQ_ENABLE_P2P
    // 募集を取り下げ、対局中なら中断を知らせ、証跡を保存して通信プロセスを止める
    if (m_c.p2pUi) m_c.p2pUi->shutdown();
#endif

    // エンジンが起動していれば quit を送って止める（対局・検討のどちらのエンジンも）
    if (m_c.engines) {
        m_c.engines->shutdown();
    }

    // 終了処理中に盤がクリックされても、操作できない手番として扱う（盤の操作が参照し続けるので破棄はしない）
    if (m_c.operationPolicy) m_c.operationPolicy->disable();
    // コントローラ群が文書（m_window の子）より先に破棄されるため、保留編集フックを切る
    if (m_c.document) m_c.document->clearPendingEditors();
}

bool MainWindowComposer::confirmClose()
{
    if (m_c.kifuFileController && !m_c.kifuFileController->confirmDiscardUnsaved()) return false;
    return !m_c.joseki || m_c.joseki->confirmClose();
}
