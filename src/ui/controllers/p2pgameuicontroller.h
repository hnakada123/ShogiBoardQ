#ifndef P2PGAMEUICONTROLLER_H
#define P2PGAMEUICONTROLLER_H

/// @file p2pgameuicontroller.h
/// @brief P2P対局の画面（ウィンドウ・プレイヤー鍵の準備・条件確認・申し出・終局の知らせ。実装仕様 10.2節・11章）

#include <QObject>
#include <QPointer>
#include <QString>

#include <optional>

#include "p2pframes.h"
#include "p2pidentitystore.h"
#include "p2plobbyservice.h"
#include "p2pmatch.h"
#include "peerprocess.h"

class AppActivityState;
class KifuFileController;
class MainWindowAppearanceController;
class P2pConfirmDialog;
class P2pFriendPresence;
class P2pGameCoordinator;
class P2pLobbyService;
class P2pOfferController;
class P2pPlayerProfile;
class P2pRecordsController;
class P2pWindow;
class QMessageBox;
class QWidget;

/**
 * @brief P2P対局の利用者の操作と画面への反映
 *
 * 通信プロセス・プレイヤー鍵・保存先を持つ部品（P2pLobbyService）とウィンドウは、利用者が「P2P対局」を開いたときに
 * 初めて作る。自動化 API を有効にして起動したときは作らない（ローカルのソケットから招待・対局・署名を始められない
 * ようにする。実装仕様 10.2節）。相手から来た文字列は PlainText で出す。
 */
class P2pGameUiController : public QObject
{
    Q_OBJECT
public:
    struct Deps {
        P2pGameCoordinator* game = nullptr;
        AppActivityState* activity = nullptr;
        QWidget* parentWidget = nullptr;
        MainWindowAppearanceController* appearance = nullptr;  ///< 後手のとき盤を反転する（通信対局と同じ）
        KifuFileController* kifuFiles = nullptr;   ///< 未保存の棋譜の確認（招待・申し込みの前と、条件確認画面の注意）
    };

    explicit P2pGameUiController(const Deps& deps, QObject* parent = nullptr);
    ~P2pGameUiController() override;

    /// 自動化 API を有効にして起動した（P2P対局の部品を作らない）
    void disableForAutomation();
    /// アプリの終了（招待を無効にし、対局中なら中断を知らせ、通信プロセスを止める）
    void shutdown();

signals:
    /// P2Pウィンドウの「投了」操作（MatchCommandController::resign へ接続する）
    void resignRequested();
    /// P2Pウィンドウの「中断を申し出る」操作（MatchCommandController::breakOff へ接続する）
    void offerAbortRequested();

public slots:
    /// 「P2P対局」のウィンドウを開く（初めてならロックを取り、部品を作る）
    void openWindow();

private slots:
    void onStartRequested();
    void onStopRequested();
    void onRecreateIdentity();
    void onCreateInviteRequested();
    void onInspectInviteRequested(const QString& invite);
    void onConnectInviteRequested(const QString& invite, P2pLobbyService::ConnectAttempt attempt, bool allowPrivate);
    /// 「相手」タブで選んだ友だちに対局を申し込む
    void onApplyToFriendRequested(const QByteArray& playerKey);
    void onOfferDrawRequested();
    void onLeaveGameRequested();
    void onConnectFailureNoticeRequested(bool isWarning, const QString& title, const QString& text);
    void onConfirmCancelled();
    void onNegotiationChanged();
    void onNegotiationEnded(bool started, std::optional<P2p::ErrorCode> code, bool byPeer);
    void onGameStarted();
    void onGameFinished(P2p::Settlement ending, std::optional<P2p::ErrorCode> error, const QString& evidencePath);
    /// 自分のエンジンについての知らせ（起動の失敗・異常終了・指せない手・入玉宣言）
    void onEngineNotice(P2pGameCoordinator::EngineNoticeKind kind, const QString& detail);
    void onPeerFailed(PeerProcess::Failure failure, const QString& detail);
    /// パスフレーズの要らない読み込み（保管庫・暗号化しないファイル）が終わった
    void onIdentityFinished(P2pIdentityStore::Failure failure);

private:
    bool ensureLobby();
    /// 対局が始まると棋譜を作り直すので、招待を作る・招待で接続する・友だちに申し込む前に、未保存の棋譜を確かめる
    bool confirmDiscardRecord();
    /// ネットワークに参加する（プレイヤー鍵は読み込み済み）
    void beginNetwork();
    /// P2P対局のウィンドウの操作から出すダイアログの親（ウィンドウを閉じていれば本体）
    QWidget* dialogParent() const;
    /// 相手・通信プロセスから届いた知らせの親（利用者が使っている側。P2P対局のウィンドウは本体の後ろにも回せる）
    QWidget* noticeParent() const;

    Deps m_deps;
    P2pPlayerProfile* m_profile = nullptr;      ///< 子オブジェクト（開いたときに、空いている番号のプレイヤーで作る）
    P2pLobbyService* m_lobby = nullptr;          ///< 子オブジェクト（開いたときに作る）
    P2pFriendPresence* m_presence = nullptr;     ///< 子オブジェクト（友だちの在席。ロビーと一緒に作る）
    P2pRecordsController* m_records = nullptr;   ///< 子オブジェクト（「対局記録」「相手」タブの操作・証跡検証）
    QPointer<P2pWindow> m_window;
    QPointer<P2pConfirmDialog> m_confirm;
    P2pOfferController* m_offers = nullptr;  ///< 子オブジェクト（合意引き分け・合意中断の申し出の箱）
    QPointer<QMessageBox> m_failureBox; ///< 通信プロセスの失敗の知らせ（モードレス。閉じたら消える）
    QPointer<QMessageBox> m_engineBox;   ///< エンジンについての知らせ（モードレス。続けて届いたら入れ替える）
    QPointer<QMessageBox> m_connectFailedBox; ///< つながらなかった知らせ（モードレス。続けて届いたら入れ替える）
    bool m_automationDisabled = false;
    bool m_startAfterUnlock = false;   ///< 鍵を読み込んだら参加する
};

#endif // P2PGAMEUICONTROLLER_H
