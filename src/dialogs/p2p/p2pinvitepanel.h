#ifndef P2PINVITEPANEL_H
#define P2PINVITEPANEL_H

/// @file p2pinvitepanel.h
/// @brief P2P対局のウィンドウの「招待」タブ（名乗る名前と対局の条件・招待する・招待を受ける）

#include <QPointer>
#include <QWidget>
#include <functional>
#include <utility>

#include "p2plobbyservice.h"

class P2pAcceptInviteBox;
class P2pConditionsBox;
class P2pCreateInviteBox;

/**
 * @brief 「招待」タブ
 *
 * 上に、名乗る名前と対局の条件（P2pConditionsBox）。その下に「招待する」（P2pCreateInviteBox）と「招待を受ける」
 * （P2pAcceptInviteBox）を左右に並べる。ここが受け持つのは、押せる操作の切り替えと、招待を作る・接続する前に表示名と条件を
 * 確かめて保存すること。ロビーと司令塔は表示のために読むだけで、招待の操作は意図のシグナルで知らせる（受けるのは
 * P2pGameUiController）。
 */
class P2pInvitePanel : public QWidget
{
    Q_OBJECT
public:
    /// player はこの PC の何人目のプレイヤーか（表示名と対局者の選択を、プレイヤーごとに覚える）
    P2pInvitePanel(P2pLobbyService* lobby, P2pGameCoordinator* game, int player, QWidget* parent = nullptr);

    /// 名乗る表示名・持ち時間・先後の希望・自分の対局者（人間か、登録エンジンか）
    P2pGameCoordinator::Conditions conditions() const;

    /// 表示名が使えるか
    bool hasValidDisplayName() const;
    /// 表示名が使えるか確かめる（使えなければ知らせて、表示名の欄に入力を移して false）
    bool checkDisplayName();

    void loadSettings();
    void saveSettings();
    /// 招待を作る・招待で接続する前の確認（false なら始めない。未保存の棋譜の確認など、ダイアログを出してよい）
    void setStartGuard(std::function<bool()> guard) { m_startGuard = std::move(guard); }
    /// 登録エンジンの一覧を読み直す（選んでいたエンジンが削除されていれば「人間」に戻す。別のエンジンに替えない）
    void reloadEngines();
    /// 今の設定で作る招待に何が入るか（「接続」タブの設定から決まる文。注意の欄に出す）
    void setInviteContentsText(const QString& text);
    /// 接続・交渉の状態に合わせて、押せる操作を出し直す
    void refresh();
    /// 招待の欄で確かめた・使った文字列で、つなげなかった理由を、欄の下に出す
    void showConnectResult(const QString& text);
    /// 招待での接続の途中の文（「接続しています…」）を消す（交渉が終わった・つなげなかった）
    void clearConnectProgress();

signals:
    /// 招待を作る（表示名・持ち時間・先後の希望・対局者はこのタブの欄の値）
    void createInviteRequested();
    /// 受け取った招待文字列・合言葉を確かめる・その招待で接続する（attempt は、確かめた結果の種類）
    void inspectInviteRequested(const QString& invite);
    void connectInviteRequested(const QString& invite, P2pLobbyService::ConnectAttempt attempt, bool allowPrivate);
    /// 文が替わって、要る高さが変わったかもしれない（ウィンドウが収まる高さまで広げる）
    void contentResized();

private slots:
    void onCreateInvite();
    void onConnectInvite();

private:
    /// 接続していて、交渉・対局をしていないか（招待を作る・受けるを始められる）
    bool canStart() const;
    /// 始める前の確認を済ませて、まだ始められるか（確認の間に接続が切れた・交渉が始まったら false）
    bool passStartGuard() const;

    std::function<bool()> m_startGuard;
    QPointer<P2pLobbyService> m_lobby;
    QPointer<P2pGameCoordinator> m_game;
    P2pConditionsBox* m_conditions = nullptr;   ///< 名乗る名前と対局の条件
    P2pCreateInviteBox* m_create = nullptr;     ///< 招待する
    P2pAcceptInviteBox* m_accept = nullptr;     ///< 招待を受ける
};

#endif // P2PINVITEPANEL_H
