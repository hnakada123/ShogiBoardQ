#ifndef P2PCREATEINVITEBOX_H
#define P2PCREATEINVITEBOX_H

/// @file p2pcreateinvitebox.h
/// @brief 「招待」タブの「招待する」の枠（招待を作る・合言葉と招待文字列を渡す）

#include <QGroupBox>
#include <QPointer>

#include "p2pinviteclipboard.h"

class P2pLobbyService;
class QLabel;
class QPlainTextEdit;
class QPushButton;

/**
 * @brief 「招待する」の枠
 *
 * 作った招待（合言葉・招待文字列・期限・注意）を出し、コピーする。ロビーは表示のために読むだけで、招待を作る操作は
 * createRequested で知らせる（表示名と条件を確かめるのは P2pInvitePanel）。
 */
class P2pCreateInviteBox : public QGroupBox
{
    Q_OBJECT
public:
    explicit P2pCreateInviteBox(P2pLobbyService* lobby, QWidget* parent = nullptr);

    void setCreateEnabled(bool enabled);
    /// 今の設定で作る招待に何が入るか（「接続」タブの設定から決まる文。注意の欄に出す）
    void setInviteContentsText(const QString& text);
    /// 新しい招待ができるまで（合言葉の鍵を作る間）、前の招待を新しい招待と取り違えないように消しておく
    void clearInvite();

signals:
    /// 「招待を作る」が押された
    void createRequested();
    /// 文が替わって、要る高さが変わったかもしれない
    void contentResized();

private slots:
    void onInviteCreated(const QString& invite, const QString& code, quint64 expiresAt, int addressCount);
    void onCopyInvite();
    void onCopyCode();

private:
    QPointer<P2pLobbyService> m_lobby;
    QPushButton* m_createInvite = nullptr;
    QWidget* m_codeRow = nullptr;                ///< 合言葉の行（合言葉があるときだけ出す）
    QLabel* m_codeOut = nullptr;
    QPushButton* m_copyCode = nullptr;
    QLabel* m_noCode = nullptr;                  ///< 合言葉の付かない招待の案内（招待文字列を渡してもらう）
    QPlainTextEdit* m_inviteOut = nullptr;
    QPushButton* m_copyInvite = nullptr;
    QLabel* m_inviteOutInfo = nullptr;
    QLabel* m_inviteNotes = nullptr;
    quint64 m_inviteExpiresAt = 0;               ///< 作った招待の期限（UNIX 秒）
    P2pInviteClipboard m_clipboard;
};

#endif // P2PCREATEINVITEBOX_H
