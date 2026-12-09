/// @file tsumegeneratorresultsmodel.cpp
/// @brief 詰将棋局面生成の結果一覧モデルの実装

#include "tsumegeneratorresultsmodel.h"

#include "plaintooltip.h"

#include <QCoreApplication>

namespace {
QString genTr(const char* text)
{
    return QCoreApplication::translate("TsumeshogiGeneratorDialog", text);
}
} // namespace

TsumeGeneratorResultsModel::TsumeGeneratorResultsModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}

void TsumeGeneratorResultsModel::clear()
{
    beginResetModel();
    m_rows.clear();
    endResetModel();
}

void TsumeGeneratorResultsModel::appendRow(const TsumeGeneratorResult& row)
{
    const int pos = static_cast<int>(m_rows.size());
    beginInsertRows(QModelIndex(), pos, pos);
    m_rows.append(row);
    endInsertRows();
}

void TsumeGeneratorResultsModel::appendRows(const QList<TsumeGeneratorResult>& rows)
{
    if (rows.isEmpty()) return;
    const int first = static_cast<int>(m_rows.size());
    const int last = first + static_cast<int>(rows.size()) - 1;
    beginInsertRows(QModelIndex(), first, last);
    m_rows.append(rows);
    endInsertRows();
}

int TsumeGeneratorResultsModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

int TsumeGeneratorResultsModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColCount;
}

QVariant TsumeGeneratorResultsModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) return {};
    const TsumeGeneratorResult& row = m_rows.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case ColIndex: return QString::number(index.row() + 1);
        case ColSfen: return row.sfen;
        case ColBoard: return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "表示"));
        case ColMoves: return QString::number(row.pv.size());
        default: return {};
        }
    case Qt::ToolTipRole:
        if (index.column() == ColSfen) return plainToolTip(row.sfen);
        if (index.column() == ColBoard) {
            return genTr(QT_TRANSLATE_NOOP(
                "TsumeshogiGeneratorDialog",
                "盤面と詰み手順を表示します。行のダブルクリック、または Enter キーでも開けます。"));
        }
        return {};
    case Qt::TextAlignmentRole:
        if (index.column() == ColIndex || index.column() == ColMoves) return static_cast<int>(Qt::AlignCenter);
        return {};
    default:
        return {};
    }
}

QVariant TsumeGeneratorResultsModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
    switch (section) {
    case ColIndex: return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "#"));
    case ColSfen: return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "SFEN"));
    case ColBoard: return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "盤面"));
    case ColMoves: return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "手数"));
    default: return {};
    }
}
