/// @file csagameuicontroller.cpp
/// @brief CSA 通信対局の開始と、通信対局の進行の画面への反映の実装

#include "csagameuicontroller.h"

#include "csagamecoordinator.h"
#include "csagamedialog.h"
#include "csawaitingdialog.h"
#include "kifufilecontroller.h"
#include "logcategories.h"
#include "mainwindowappearancecontroller.h"
#include "notificationpresenter.h"
#include "shogiview.h"

#include <QStatusBar>

namespace {
void wipeString(QString& text)
{
    if (!text.isEmpty()) {
        auto* bytes = reinterpret_cast<volatile char*>(text.data());
        const auto byteCount = static_cast<size_t>(text.size()) * sizeof(QChar);
        for (size_t i = 0; i < byteCount; ++i) {
            bytes[i] = 0;
        }
    }
    text.clear();
    text.squeeze();
}
} // namespace

CsaGameUiController::CsaGameUiController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.coordinator);
    CsaGameCoordinator* const c = m_deps.coordinator;

    // 対局の開始・終局・状態の変化と異常の知らせの反映。手番はステータスバーに出さない（盤の手番の札が出している。
    // 出すと、対局中は1手ごとにステータスバーを描き直す）
    connect(c, &CsaGameCoordinator::gameStarted, this, &CsaGameUiController::onGameStarted);
    connect(c, &CsaGameCoordinator::gameEnded, this, &CsaGameUiController::onGameEnded);
    connect(c, &CsaGameCoordinator::logMessage, this, &CsaGameUiController::onLogMessage);
}

// ============================================================
// 対局の開始
// ============================================================

void CsaGameUiController::openGameDialog()
{
    if (!m_gameDialog) m_gameDialog = new CsaGameDialog(m_deps.parentWidget);
    m_gameDialog->refreshChoices();
    if (m_gameDialog->exec() != QDialog::Accepted) {
        m_gameDialog->clearPassword();
        return;
    }
    CsaGameDialog::Selection selection = m_gameDialog->selection();
    m_gameDialog->clearPassword();
    if (m_deps.kifuFiles && !m_deps.kifuFiles->confirmDiscardUnsaved()) {
        wipeString(selection.start.password);
        return;
    }
    // 待機ダイアログを出して対局が始まるまで待つ（始まった後はこのクラスが進める）
    (void)startGame(std::move(selection));
}

bool CsaGameUiController::startGame(CsaGameDialog::Selection selection)
{
    m_autoFlipBoard = selection.autoFlipBoard;

    CsaGameCoordinator* const c = m_deps.coordinator;
    CsaWaitingDialog waitingDialog(c, m_deps.parentWidget);
    connect(&waitingDialog, &CsaWaitingDialog::cancelRequested, this, &CsaGameUiController::onWaitingCancelled);
    connect(&waitingDialog, &CsaWaitingDialog::rawCommandRequested, this, &CsaGameUiController::onWaitingRawCommand);

    // 待機ダイアログがシグナルを受け取れるようになってから始める。ログインから START までの通信ログと
    // エンジンの起動の通信ログを残すため、前の対局のログは接続の前に消す
    emit gameStarting();
    c->startGame(selection.start);
    wipeString(selection.start.password);
    // 対局開始またはエラーまで待つ
    const bool started = waitingDialog.exec() == QDialog::Accepted
        && c->gameState() == CsaGameCoordinator::GameState::InGame;
    if (!started && c->gameState() != CsaGameCoordinator::GameState::Idle) c->stopGame();
    return started;
}

void CsaGameUiController::onWaitingCancelled()
{
    qCDebug(lcUi) << "onWaitingCancelled: cancelled by user";
    m_deps.coordinator->stopGame();
    showStatus(tr("通信対局をキャンセルしました"), 3000);
}

void CsaGameUiController::onWaitingRawCommand(const QString& command)
{
    if (m_deps.coordinator && m_deps.coordinator->isConnected()) {
        m_deps.coordinator->sendRawCommand(command);
    }
}

// ============================================================
// 司令塔からの通知
// ============================================================

void CsaGameUiController::onGameStarted(const QString& blackName, const QString& whiteName)
{
    qCDebug(lcUi) << "onGameStarted:" << blackName << "vs" << whiteName;
    CsaGameCoordinator* const c = m_deps.coordinator;

    // 後手のときは自分側から見る（通常の対局と同じ経路で反転し、評価値グラフや名前表示の向きも揃える）
    if (m_autoFlipBoard && m_deps.appearance) {
        m_deps.appearance->ensureBottomSide(c->isBlackSide() ? Turn::Black : Turn::White);
    }
    // 棋譜・対局者の表示と動作状態は、司令塔がこの知らせの前に整えている（同じ接続での次局もここを通る）
    showStatus(tr("CSA通信対局開始: %1 vs %2").arg(blackName, whiteName), 5000);
}

void CsaGameUiController::onGameEnded(CsaClient::GameResult result, CsaClient::GameEndCause cause, int consumedTimeMs)
{
    const QString shownResult = resultText(result);
    const QString shownCause = causeText(cause);
    qCDebug(lcUi) << "onGameEnded:" << shownResult << "(" << shownCause << ")" << "consumedTimeMs=" << consumedTimeMs;

    // 棋譜の確定・終了日時・自動保存と待機への切り替えは、司令塔がこの知らせの前に済ませている
    showGameEndDialog(tr("対局終了"), tr("対局が終了しました。\n\n結果: %1\n原因: %2").arg(shownResult, shownCause));
    showStatus(tr("対局終了: %1 (%2)").arg(shownResult, shownCause), 5000);
}

void CsaGameUiController::onLogMessage(const QString& message, bool isError)
{
    if (isError) qCWarning(lcUi) << message;
    else qCDebug(lcUi) << message;
    showStatus(message, 3000);
}

// ============================================================
// 表示
// ============================================================

QString CsaGameUiController::resultText(CsaClient::GameResult result)
{
    switch (result) {
    case CsaClient::GameResult::Win:      return tr("勝ち");
    case CsaClient::GameResult::Lose:     return tr("負け");
    case CsaClient::GameResult::Draw:     return tr("引き分け");
    case CsaClient::GameResult::Censored: return tr("打ち切り");
    case CsaClient::GameResult::Chudan:   return tr("中断");
    case CsaClient::GameResult::Unknown:  break;
    }
    return tr("不明");
}

QString CsaGameUiController::causeText(CsaClient::GameEndCause cause)
{
    switch (cause) {
    case CsaClient::GameEndCause::Resign:         return tr("投了");
    case CsaClient::GameEndCause::TimeUp:         return tr("時間切れ");
    case CsaClient::GameEndCause::IllegalMove:    return tr("反則");
    case CsaClient::GameEndCause::Sennichite:     return tr("千日手");
    case CsaClient::GameEndCause::OuteSennichite: return tr("連続王手の千日手");
    case CsaClient::GameEndCause::Jishogi:        return tr("入玉宣言");
    case CsaClient::GameEndCause::MaxMoves:       return tr("手数制限");
    case CsaClient::GameEndCause::Chudan:         return tr("中断");
    case CsaClient::GameEndCause::IllegalAction:  return tr("不正行為");
    case CsaClient::GameEndCause::Unknown:        break;
    }
    return tr("不明");
}

void CsaGameUiController::showGameEndDialog(const QString& title, const QString& message)
{
    // 対局を続けるときは、結果の表示が次の対局の開始を止めないようにする
    NotificationPresenter::replaceInformation(m_resultNotice, m_deps.parentWidget, title, message,
                                              m_deps.coordinator->moreGamesWanted()
                                                  ? NotificationPresenter::Wait::No
                                                  : NotificationPresenter::Wait::UntilClosed);
}

void CsaGameUiController::showError(const QString& message)
{
    // 通信対局のエラーの文はサーバーの受信で何度でも届くので、待たずに出して前のものと差し替える（セキュリティ監査 V1）
    NotificationPresenter::replaceCritical(m_errorNotice, m_deps.parentWidget, tr("エラー"), message,
                                           NotificationPresenter::Wait::No);
}

void CsaGameUiController::showStatus(const QString& message, int timeoutMs) const
{
    if (m_deps.statusBar) m_deps.statusBar->showMessage(message, timeoutMs);
}
