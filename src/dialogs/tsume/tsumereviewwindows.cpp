/// @file tsumereviewwindows.cpp
/// @brief 詰将棋を解く画面から開く別ウィンドウの開閉の実装

#include "tsumereviewwindows.h"

#include "boardviewerwidget.h"
#include "dialogutils.h"
#include "pvboarddialog.h"
#include "pvtext.h"
#include "shogiview.h"
#include "tsumelinereplay.h"
#include "tsumepiecerolewindow.h"
#include "tsumeplaycoordinator.h"
#include "tsumeplaystatuspresenter.h"
#include "tsumereplaypresenter.h"
#include "tsumereplylistwindow.h"
#include "usimove.h"

#include <QAction>
#include <QCursor>
#include <QMenu>
#include <QScreen>

TsumeReviewWindows::TsumeReviewWindows(TsumePlayCoordinator* coordinator, const TsumeReplayPresenter* presenter,
                                       const BoardViewerWidget* viewer, QWidget* dialog)
    : QObject(dialog)
    , m_coordinator(coordinator)
    , m_presenter(presenter)
    , m_viewer(viewer)
    , m_dialog(dialog)
{
    connect(m_coordinator, &TsumePlayCoordinator::reviewWindowsShouldClose, this, &TsumeReviewWindows::closeAll);
}

void TsumeReviewWindows::openMateLine()
{
    const TsumeLineReplay* replay = m_coordinator->replay();
    const std::optional<TsumeLineReplay::ReplyMate> mate = replay->replyMate();
    if (!m_coordinator->reviewing() || !mate) return;

    const std::optional<UsiMove> reply = UsiMove::parse(mate->reply);
    auto* window = new PvBoardDialog(PvText::play(mate->sfen, mate->moves, reply ? reply->to : BoardSquare{}), m_dialog);
    window->setObjectName(QStringLiteral("tsumeMateLineWindow"));
    window->setWindowTitle(
        tr("%1 の後の詰み手順").arg(m_presenter->lineLabels().value(replay->variation()->replyPly + 1)));
    window->setPlayerNames(TsumePlayStatusPresenter::playerName(*m_coordinator, Turn::Black),
                           TsumePlayStatusPresenter::playerName(*m_coordinator, Turn::White));
    window->setLastMove(mate->reply);
    window->setFlipMode(m_viewer->isFlipped());
    window->setSquareSize(m_viewer->view()->squareSize());
    window->setAttribute(Qt::WA_DeleteOnClose);
    if (m_mateLine) {
        window->move(m_mateLine->pos());
        m_mateLine->close();
    }
    m_mateLine = window;
    DialogUtils::showWindow(window);
}

void TsumeReviewWindows::openReplyList()
{
    if (!m_coordinator->reviewing()) return;
    if (!m_replyList) {
        auto* window = new TsumeReplyListWindow(m_coordinator->replay(), m_coordinator->survey(), m_dialog);
        window->setAttribute(Qt::WA_DeleteOnClose);
        connect(window, &TsumeReplyListWindow::replyChosen, m_coordinator, &TsumePlayCoordinator::chooseReply);
        connect(window, &QDialog::finished, this, &TsumeReviewWindows::replyListClosed);
        placeBesideDialog(window);
        m_replyList = window;
    }
    refreshReplyList();
    DialogUtils::showWindow(m_replyList);
    m_replyList->raise();
    m_replyList->activateWindow();
}

void TsumeReviewWindows::refreshReplyList()
{
    if (!m_replyList) return;
    // 調べる局面があれば、調査の知らせ（TsumeReplySurvey::changed）で窓が合わせ直す
    if (!m_coordinator->surveyCurrentReplies()) m_replyList->refresh();
}

void TsumeReviewWindows::replyListClosed()
{
    // 閉じた窓は削除されるまで残るので、ここで手放す。残すと、その間に局面が替わったとき、
    // 見せる先の無い応手の調査を始めて、共有の判定器を占めてしまう
    m_coordinator->cancelSurvey();
    m_replyList = nullptr;
}

void TsumeReviewWindows::showPieceMenu(BoardSquare square)
{
    using Check = TsumePlayCoordinator::PieceRoleCheck;
    const Check check = m_coordinator->pieceRoleCheck(square);
    if (check == Check::NoPiece) return;
    QMenu menu(m_dialog);
    menu.setObjectName(QStringLiteral("tsumePieceMenu"));
    QAction* examine = menu.addAction(tr("この駒の働きを調べる"));
    examine->setObjectName(QStringLiteral("tsumeExaminePiece"));
    QString reason;
    switch (check) {
    case Check::NotOnSolution: reason = tr("「正解手順」で手順を再生している間に調べられます"); break;
    case Check::Loading: reason = tr("正解手順を確かめ終えてから調べられます"); break;
    case Check::NotInStart: reason = tr("問題の局面に無い駒（打った駒）は調べられません"); break;
    case Check::DefenderKing: reason = tr("玉方の玉は調べられません"); break;
    case Check::Available:
    case Check::NoPiece: break;
    }
    if (!reason.isEmpty()) {
        examine->setEnabled(false);
        menu.addAction(reason)->setEnabled(false);
    }
    // メニューを開いている間に局面が替わることがあるので、調べるときに確かめ直す（openPieceRole）
    if (menu.exec(QCursor::pos()) != examine) return;
    openPieceRole(square);
}

void TsumeReviewWindows::openPieceRole(BoardSquare square)
{
    if (!m_coordinator->examinePiece(square)) return;
    if (!m_pieceRole) {
        auto* window = new TsumePieceRoleWindow(m_coordinator->pieceRole(), m_dialog);
        window->setAttribute(Qt::WA_DeleteOnClose);
        connect(window, &TsumePieceRoleWindow::findingChosen,
                m_coordinator, &TsumePlayCoordinator::choosePieceRoleFinding);
        connect(window, &QDialog::finished, this, &TsumeReviewWindows::pieceRoleClosed);
        placeBesideDialog(window);
        m_pieceRole = window;
    }
    m_pieceRole->refresh();
    DialogUtils::showWindow(m_pieceRole);
    m_pieceRole->raise();
    m_pieceRole->activateWindow();
}

void TsumeReviewWindows::pieceRoleClosed()
{
    // 見せる先の無い調査で、共有の判定器を占めない
    m_coordinator->cancelPieceRole();
    m_pieceRole = nullptr;
}

void TsumeReviewWindows::closeAll()
{
    if (m_mateLine) m_mateLine->close();
    if (m_replyList) m_replyList->close();
    if (m_pieceRole) m_pieceRole->close();
}

void TsumeReviewWindows::placeBesideDialog(QWidget* window) const
{
    const QScreen* screen = m_dialog->screen();
    if (!screen) return;
    const QRect frame = m_dialog->frameGeometry();
    const QRect screenRect = screen->availableGeometry();
    const int width = window->width() + frame.width() - m_dialog->width();
    int x = frame.right() + 1;
    if (x + width > screenRect.right()) x = frame.left() - width;
    if (x >= screenRect.left()) window->move(x, frame.top());
}
