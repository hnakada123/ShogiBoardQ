#ifndef P2PHISTORYPANEL_H
#define P2PHISTORYPANEL_H

/// @file p2phistorypanel.h
/// @brief P2P対局の記録の一覧（結果と署名の状態を分けて出す。証跡の検証・書き出し・削除。実装仕様 9章・11章）

#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QWidget>

#include <optional>

#include "asynctaskrunner.h"
#include "p2pevidenceverifier.h"
#include "p2precordstore.h"

class P2pHistoryModel;
class P2pKnownPeers;
class QPushButton;
class QTableView;

class P2pHistoryPanel : public QWidget
{
    Q_OBJECT
public:
    struct DisplayRow {
        QString dateText;
        QString evidencePath;
        QByteArray gameId;
        QString opponentText;
        QString opponentToolTip;
        QString sideText;
        QString resultText;
        QString resultToolTip;
        QString categoryText;
    };

    P2pHistoryPanel(P2pRecordStore* store, P2pKnownPeers* knownPeers, QWidget* parent = nullptr);
    ~P2pHistoryPanel() override;

    void setHideUnknownNames(bool hide) { m_hideUnknownNames = hide; reload(); }

public slots:
    void reload();

private slots:
    void onVerificationFinished();
    void onVerify();
    void onExport();
    void onRemove();
    void onSelectionChanged();

private:
    /// 証跡を検証した結果。大きさと更新時刻が前に検証したときと同じなら、検証し直さない
    struct VerifiedFile {
        qint64 size = -1;
        QDateTime modified;
        std::optional<P2p::EvidenceReport> report;   ///< 読めなければ nullopt
    };

    struct VerifyBatchItem {
        QString path;
        VerifiedFile verified;
    };

    QList<DisplayRow> buildDisplayRows() const;
    QString selectedPath() const;
    QByteArray selectedGameId() const;

    P2pRecordStore* m_store = nullptr;        ///< 非所有
    P2pKnownPeers* m_knownPeers = nullptr;    ///< 非所有
    bool m_hideUnknownNames = false;
    P2pHistoryModel* m_model = nullptr;
    QTableView* m_table = nullptr;
    QPushButton* m_verify = nullptr;
    QPushButton* m_export = nullptr;
    QPushButton* m_remove = nullptr;
    QList<P2pRecordStore::Entry> m_entries;
    /// 一覧に出している証跡の検証の結果（作り直すたびに、今の一覧の分だけにする）
    QHash<QString, VerifiedFile> m_verified;
    AsyncTaskRunner<QList<VerifyBatchItem>> m_verifyRunner;
};

#endif // P2PHISTORYPANEL_H
