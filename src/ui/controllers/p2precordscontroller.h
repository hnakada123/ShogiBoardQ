#ifndef P2PRECORDSCONTROLLER_H
#define P2PRECORDSCONTROLLER_H

/// @file p2precordscontroller.h
/// @brief P2P対局の記録・既知の相手パネルの操作と証跡検証サービスを仲介するコントローラ

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include "p2phistorypanel.h"
#include "p2ppeerspanel.h"
#include "p2precordstore.h"

class P2pEvidenceService;
class P2pFriendPresence;
class P2pIdentityStore;
class P2pKnownPeers;
class P2pWindow;
class QWidget;

/**
 * @brief P2P対局の「対局記録」「相手」タブのドメイン操作・証跡検証・設定保存を受け持つコントローラ
 *
 * P2pHistoryPanel / P2pPeersPanel を純粋ビューとして保ち、P2pEvidenceService の所有、
 * P2pRecordStore / P2pKnownPeers / P2pFriendPresence への変更操作、確認ダイアログと
 * ファイル書き出し・設定保存を一元管理する。
 */
class P2pRecordsController : public QObject
{
    Q_OBJECT
public:
    struct Deps {
        P2pRecordStore* store = nullptr;               ///< 非所有（対局記録の読み書き）
        P2pKnownPeers* knownPeers = nullptr;           ///< 非所有（既知の相手の読み書き）
        const P2pIdentityStore* identity = nullptr;    ///< 非所有（確認コード計算用の自分の公開鍵）
        P2pFriendPresence* presence = nullptr;         ///< 非所有（友だちの在席）
        int playerNumber = 1;                          ///< プレイヤー番号（設定保存のキー）
        QWidget* dialogParent = nullptr;               ///< 確認・結果ダイアログの親（パネル未接続時のフォールバック）
    };

    explicit P2pRecordsController(const Deps& deps, QObject* parent = nullptr);
    ~P2pRecordsController() override;

    /// P2pWindow と配下の「対局記録」「相手」パネルを接続する
    void attachWindow(P2pWindow* window);
    /// 「対局記録」パネルを接続し、表示行を更新する
    void attachHistoryPanel(P2pHistoryPanel* panel);
    /// 「相手」パネルを接続し、表示行を更新する
    void attachPeersPanel(P2pPeersPanel* panel);
    /// 友だちの在席サービスを差し替える（テスト・起動後接続向け）
    void setPresence(P2pFriendPresence* presence);

public slots:
    /// 「対局したことのない相手の表示名を出さない」設定を反映する
    void setHideUnknownNames(bool hide);
    /// 記録と相手の両方を再読み込みする
    void reloadAll();
    /// 対局記録の一覧を再読み込みする
    void reloadHistory();
    /// 既知の相手の一覧を再読み込みする
    void reloadPeers();

private slots:
    void onVerificationUpdated();
    void onVerifyRequested(const QString& evidencePath);
    void onExportRequested(const QString& evidencePath);
    void onRemoveRecordRequested(const QByteArray& gameId);

    void onRenamePeerRequested(const QByteArray& playerKey, const QString& currentLocalName);
    void onVerificationCodeRequested(const QByteArray& playerKey);
    void onVerifiedToggleRequested(const QByteArray& playerKey, bool verified);
    void onBlockedToggleRequested(const QByteArray& playerKey, bool blocked);
    void onFriendToggleRequested(const QByteArray& playerKey, bool add);
    void onRemovePeerRequested(const QByteArray& playerKey);
    void onSharingToggled(bool sharing);
    void onPeersVisibilityChanged(bool visible);

private:
    QList<P2pHistoryPanel::DisplayRow> buildHistoryRows() const;
    QList<P2pPeersPanel::DisplayRow> buildPeerRows() const;
    QWidget* historyParent() const;
    QWidget* peersParent() const;

    Deps m_deps;
    P2pEvidenceService* m_evidence = nullptr;  ///< 子オブジェクト（証跡の検証キャッシュ・非同期検証）
    QPointer<P2pHistoryPanel> m_historyPanel;
    QPointer<P2pPeersPanel> m_peersPanel;
    QPointer<P2pFriendPresence> m_presence;
    QList<P2pRecordStore::Entry> m_entries;
    bool m_hideUnknownNames = false;
};

#endif // P2PRECORDSCONTROLLER_H
