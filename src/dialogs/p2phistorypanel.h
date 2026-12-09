#ifndef P2PHISTORYPANEL_H
#define P2PHISTORYPANEL_H

/// @file p2phistorypanel.h
/// @brief P2P対局の記録の一覧（結果と署名の状態を分けて出す。証跡の検証・書き出し・削除。実装仕様 9章・11章）

#include <QByteArray>
#include <QList>
#include <QString>
#include <QWidget>

#include "p2precordstore.h"

class P2pEvidenceService;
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

        bool operator==(const DisplayRow& other) const
        {
            return dateText == other.dateText && evidencePath == other.evidencePath && gameId == other.gameId
                && opponentText == other.opponentText && opponentToolTip == other.opponentToolTip
                && sideText == other.sideText && resultText == other.resultText
                && resultToolTip == other.resultToolTip && categoryText == other.categoryText;
        }
    };

    P2pHistoryPanel(P2pRecordStore* store, P2pKnownPeers* knownPeers, QWidget* parent = nullptr);
    ~P2pHistoryPanel() override;

    void setHideUnknownNames(bool hide) { m_hideUnknownNames = hide; reload(); }

public slots:
    void reload();

private slots:
    void onVerificationUpdated();
    void onVerify();
    void onExport();
    void onRemove();
    void onSelectionChanged();

private:
    QList<DisplayRow> buildDisplayRows() const;
    QString selectedPath() const;
    QByteArray selectedGameId() const;

    P2pRecordStore* m_store = nullptr;          ///< 非所有
    P2pKnownPeers* m_knownPeers = nullptr;      ///< 非所有
    P2pEvidenceService* m_evidence = nullptr;   ///< 子オブジェクト（証跡の検証キャッシュ・書き出し）
    bool m_hideUnknownNames = false;
    P2pHistoryModel* m_model = nullptr;
    QTableView* m_table = nullptr;
    QPushButton* m_verify = nullptr;
    QPushButton* m_export = nullptr;
    QPushButton* m_remove = nullptr;
    QList<P2pRecordStore::Entry> m_entries;
};

#endif // P2PHISTORYPANEL_H
