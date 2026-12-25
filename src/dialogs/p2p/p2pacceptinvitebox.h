#ifndef P2PACCEPTINVITEBOX_H
#define P2PACCEPTINVITEBOX_H

/// @file p2pacceptinvitebox.h
/// @brief 「招待」タブの「招待を受ける」の枠（合言葉・招待文字列を確かめて接続する）

#include <QGroupBox>
#include <QPointer>

#include <optional>

#include "p2plobbyservice.h"

class QCheckBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;

/**
 * @brief 「招待を受ける」の枠
 *
 * 上から順に進める: 入力する → 確かめる → 結果を見る → 接続する。確かめた結果と、接続の途中・つなげなかった理由も、
 * 同じ欄に出す。ロビーは表示のために読むだけで、操作は意図のシグナルで知らせる。「接続する」が押されたら connectClicked
 * で知らせ、表示名を確かめた P2pInvitePanel が startConnect() を呼ぶ。
 */
class P2pAcceptInviteBox : public QGroupBox
{
    Q_OBJECT
public:
    explicit P2pAcceptInviteBox(P2pLobbyService* lobby, QWidget* parent = nullptr);

    /// 招待を確かめられるか（できない間は「接続する」も押せない）
    void setAvailable(bool available);
    /// 入力した招待での接続を頼み（connectRequested）、欄を空にして「接続しています…」を出す
    void startConnect();
    /// 確かめた・使った文字列で、つなげなかった理由を、欄の下に出す
    void showConnectResult(const QString& text);

public slots:
    /// 接続の途中の文（「接続しています…」）を消す（交渉が終わった・つなげなかった）
    void clearConnectProgress();

signals:
    /// 受け取った招待文字列・合言葉を確かめる
    void inspectRequested(const QString& invite);
    /// 「接続する」が押された
    void connectClicked();
    /// その招待で接続する（attempt は、確かめた結果の種類）
    void connectRequested(const QString& invite, P2pLobbyService::ConnectAttempt attempt, bool allowPrivate);
    /// 文が替わって、要る高さが変わったかもしれない
    void contentResized();

private slots:
    void onInputChanged();
    void onInspectInvite();
    void onInviteInspected(const P2pLobbyService::InviteInfo& info);
    void onInspectRejected(PeerIpc::InviteRejection rejection);

private:
    /// 欄の下の文
    void setInfoText(const QString& text);

    QPointer<P2pLobbyService> m_lobby;
    QPlainTextEdit* m_inviteIn = nullptr;
    QPushButton* m_inspectInvite = nullptr;
    QLabel* m_inviteInInfo = nullptr;
    QCheckBox* m_allowPrivate = nullptr;
    QPushButton* m_connectInvite = nullptr;
    bool m_inspectingCode = false;                     ///< 確かめている文字列が合言葉（断られた理由の文を選ぶ）
    std::optional<PeerIpc::InviteKind> m_inspectedKind;   ///< 確かめた結果の種類（接続するときの試みの種類）
    bool m_connecting = false;                         ///< 招待で接続している途中（欄の下に「接続しています…」）
};

#endif // P2PACCEPTINVITEBOX_H
