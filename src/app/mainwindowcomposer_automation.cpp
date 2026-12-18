/// @file mainwindowcomposer_automation.cpp
/// @brief 自動化 API（--automation）のサーバー生成

#ifdef SBQ_ENABLE_P2P
#include "p2pgameuicontroller.h"
#endif
#include "mainwindowcomposer.h"

#include <QJsonObject>
#include <QMainWindow>
#include <QMetaEnum>
#include <QTextStream>
#include <memory>
#include <optional>

#include "automationactionpolicy.h"
#include "automationcommands.h"
#include "automationcontext.h"
#include "automationserver.h"
#include "csagamecoordinator.h"
#include "gameboard.h"
#include "logcategories.h"
#include "menuwindow.h"
#include "menuwindowcontroller.h"

// 自動化 API のサーバーを生成し、状態と部品を渡して待ち受けを始める。
// 生成は1回だけ。失敗しても GUI の起動は続ける。
void MainWindowComposer::startAutomationServer(const QString& socketPath, bool restricted)
{
    if (m_shell->automationServer()) return;
#ifdef SBQ_ENABLE_P2P
    // 自動化 API を有効にしたときは P2P対局の部品を作らない（ローカルのソケットから招待・対局・確定を始めさせない）。
    // ガイドの画像を撮るためのビルド（ENABLE_P2P_DOCS_AUTOMATION）だけは、自動化 API から操作できる
    if (P2pGameUiController* p2pUi = m_match->p2pUi()) {
        if (AutomationActionPolicy::allowsP2pPlay()) {
            QTextStream(stderr) << "automation: this build is for guide screenshots; the automation API can drive P2P play. "
                                   "Do not distribute it.\n";
        } else {
            p2pUi->disableForAutomation();
        }
    }
#endif

    auto server = std::make_unique<AutomationServer>();

    AutomationContext ctx;
    ctx.mainWindow = &m_window;
    ctx.board = m_board->gameBoard()->board();
    ctx.shogiView = m_board->shogiView();
    ctx.branchTree = m_core->branchTree();
    ctx.activity = &m_core->activity();
    ctx.document = m_core->document();
    ctx.analysis = m_analysis->analysisSession();
    ctx.navState = m_core->navState();
    ctx.navigationController = m_record->kifuNavController();
    ctx.operationPolicy = m_core->operationPolicy();
    ctx.pendingEditors = &m_core->pendingEditors();
    ctx.kifuFileController = m_record->kifuFileController();
    ctx.csaStatus = [csa = m_match->csaGame()]() -> std::optional<QJsonObject> {
        if (!csa || csa->gameState() == CsaGameCoordinator::GameState::Idle) return std::nullopt;
        return QJsonObject{
            {QStringLiteral("state"), QString::fromLatin1(QMetaEnum::fromType<CsaGameCoordinator::GameState>()
                .valueToKey(static_cast<quint64>(csa->gameState())))},
            {QStringLiteral("is_my_turn"), csa->isMyTurn()},
            {QStringLiteral("is_black"), csa->isBlackSide()},
            {QStringLiteral("is_human"), csa->isHumanPlayer()},
            {QStringLiteral("black_remaining_ms"), csa->blackRemainingMs()},
            {QStringLiteral("white_remaining_ms"), csa->whiteRemainingMs()},
            {QStringLiteral("black_consumed_ms"), csa->blackTotalTimeMs()},
            {QStringLiteral("white_consumed_ms"), csa->whiteTotalTimeMs()}};
    };
    ctx.interactions = &server->interactions();
    ctx.selectorRegistry = &server->selectorRegistry();
    ctx.dockRegistry = m_shell->dockRegistry();
    ctx.menuFavorites = [this]() { return m_shell->menuWindowController()->menuWindow()->favorites(); };
    ctx.availableMenuActions = [this]() { return m_shell->menuWindowController()->menuWindow()->availableActions(); };
    ctx.setMenuFavorites = [this](const QStringList& names) {
        m_shell->menuWindowController()->menuWindow()->setFavorites(names);
    };
    ctx.quitApplication = [this]() {
        // 自動化からの終了では未保存確認ダイアログを出さない
        if (m_quitWithoutConfirmation) m_quitWithoutConfirmation();
        else m_window.close();
    };
    server->setRestricted(restricted);
    if (restricted) {
        AutomationCommands::registerRestricted(server->dispatcher(), ctx);
    } else {
        AutomationCommands::registerAll(server->dispatcher(), ctx);
    }

    QString error;
    if (!server->listen(socketPath, &error)) {
        qCWarning(lcApp) << "automation API not started:" << error;
        QTextStream(stderr) << "automation: " << error << '\n';
        return;
    }
    const QString listeningPath = server->socketPath();
    m_shell->setAutomationServer(std::move(server));
    QTextStream(stdout) << "automation: listening on " << listeningPath << Qt::endl;
}
