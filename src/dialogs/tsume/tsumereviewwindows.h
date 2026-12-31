#ifndef TSUMEREVIEWWINDOWS_H
#define TSUMEREVIEWWINDOWS_H

/// @file tsumereviewwindows.h
/// @brief 詰将棋を解く画面から開く別ウィンドウ（詰み手順・応手の一覧・この駒の働き）の開閉

#include "usimove.h"

#include <QObject>
#include <QPointer>

class BoardViewerWidget;
class PvBoardDialog;
class QWidget;
class TsumePieceRoleWindow;
class TsumePlayCoordinator;
class TsumeReplayPresenter;
class TsumeReplyListWindow;

/**
 * @brief 手順の再生の間に開く3つのウィンドウを、1つずつ開いて閉じる
 *
 * ウィンドウで選ばれた変化は TsumePlayCoordinator に渡すだけで、調べる処理と盤の表示は持たない。
 * 見せるウィンドウが閉じたら調査をやめる（共有の判定器を占めない）。
 */
class TsumeReviewWindows : public QObject
{
    Q_OBJECT
public:
    /// dialog は開くウィンドウの親（詰将棋を解く画面）。viewer の盤の向きと大きさに合わせる
    TsumeReviewWindows(TsumePlayCoordinator* coordinator, const TsumeReplayPresenter* presenter,
                       const BoardViewerWidget* viewer, QWidget* dialog);

    /// 盤の square の駒の右クリックのメニュー（「この駒の働きを調べる」）を出す。駒が無ければ何もしない
    void showPieceMenu(BoardSquare square);
    /// 応手の一覧を開いていれば、表示中の局面に合わせる
    void refreshReplyList();

public slots:
    void openMateLine();
    void openReplyList();
    void closeAll();

private slots:
    void replyListClosed();
    void pieceRoleClosed();

private:
    void openPieceRole(BoardSquare square);
    /// 窓を詰将棋を解く画面の右（入らなければ左）に置く
    void placeBesideDialog(QWidget* window) const;

    TsumePlayCoordinator* m_coordinator = nullptr;
    const TsumeReplayPresenter* m_presenter = nullptr;
    const BoardViewerWidget* m_viewer = nullptr;
    QWidget* m_dialog = nullptr;
    QPointer<PvBoardDialog> m_mateLine;
    QPointer<TsumeReplyListWindow> m_replyList;
    QPointer<TsumePieceRoleWindow> m_pieceRole;
};

#endif // TSUMEREVIEWWINDOWS_H
