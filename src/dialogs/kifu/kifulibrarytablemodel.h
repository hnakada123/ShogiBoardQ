#ifndef KIFULIBRARYTABLEMODEL_H
#define KIFULIBRARYTABLEMODEL_H

/// @file kifulibrarytablemodel.h
/// @brief 棋譜ライブラリ一覧テーブルのモデル

#include <QAbstractTableModel>
#include <QHash>
#include <QList>
#include <QString>

#include "kifulibrarytypes.h"

/**
 * @brief 棋譜ライブラリの検索結果一覧を表示するテーブルモデル
 *
 * 戦型・囲いの storageId は現在言語のコース名マップで解決して整形する。
 */
class KifuLibraryTableModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        DateColumn = 0,
        BlackColumn,
        WhiteColumn,
        OpeningColumn,
        HandicapColumn,
        MovesColumn,
        ResultColumn,
        EventFileColumn,
        ColumnCount
    };

    explicit KifuLibraryTableModel(QObject* parent = nullptr);

    void setOpeningTitles(QHash<QString, QString> titles);
    void setRecords(QList<KifuLibraryRecord> records);

    const KifuLibraryRecord* recordAt(int row) const;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    QString formatOpeningSummary(const KifuLibraryRecord& record) const;
    static QString formatResultText(const KifuLibraryRecord& record);
    static QString sampleText(int column);

private:
    QString sideOpeningText(const QString& prefix, const QString& openingId, const QString& castleId) const;

    QList<KifuLibraryRecord> m_records;
    QHash<QString, QString> m_openingTitles;
};

#endif // KIFULIBRARYTABLEMODEL_H
