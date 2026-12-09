#ifndef TSUMEGENERATORRESULTSMODEL_H
#define TSUMEGENERATORRESULTSMODEL_H

/// @file tsumegeneratorresultsmodel.h
/// @brief 詰将棋局面生成の結果一覧モデル（QTableView 用）

#include <QAbstractTableModel>
#include <QList>
#include <QString>
#include <QStringList>

/// 採択した詰将棋局面 1 件（結果の表の行と同じ順）
struct TsumeGeneratorResult {
    QString sfen;
    QStringList pv;
};

/// 詰将棋局面生成の結果一覧モデル（QTableView 用）
class TsumeGeneratorResultsModel final : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        ColIndex = 0,
        ColSfen,
        ColBoard,
        ColMoves,
        ColCount
    };

    explicit TsumeGeneratorResultsModel(QObject* parent = nullptr);

    void clear();
    void appendRow(const TsumeGeneratorResult& row);
    void appendRows(const QList<TsumeGeneratorResult>& rows);

    const QList<TsumeGeneratorResult>& results() const { return m_rows; }
    const TsumeGeneratorResult& resultAt(qsizetype row) const { return m_rows.at(row); }
    qsizetype resultCount() const { return m_rows.size(); }
    bool isEmpty() const { return m_rows.isEmpty(); }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

private:
    QList<TsumeGeneratorResult> m_rows;
};

#endif // TSUMEGENERATORRESULTSMODEL_H
