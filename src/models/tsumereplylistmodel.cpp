#include "tsumereplylistmodel.h"
#include "plaintooltip.h"

TsumeReplyListModel::TsumeReplyListModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}

void TsumeReplyListModel::setRows(const QList<Row>& rows)
{
    bool sameMoves = rows.size() == m_rows.size();
    for (qsizetype index = 0; sameMoves && index < rows.size(); ++index)
        sameMoves = rows.at(index).move == m_rows.at(index).move;
    if (!sameMoves) {
        beginResetModel();
        m_rows = rows;
        endResetModel();
        return;
    }
    for (qsizetype index = 0; index < rows.size(); ++index) {
        if (rows.at(index) == m_rows.at(index)) continue;
        m_rows[index] = rows.at(index);
        const int row = static_cast<int>(index);
        emit dataChanged(this->index(row, 0), this->index(row, ColumnCount - 1));
    }
}

int TsumeReplyListModel::rowOf(const QString& move) const
{
    for (qsizetype index = 0; index < m_rows.size(); ++index) {
        if (m_rows.at(index).move == move) return static_cast<int>(index);
    }
    return -1;
}

int TsumeReplyListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

int TsumeReplyListModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant TsumeReplyListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) return {};
    const Row& row = m_rows.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case Reply: return row.reply;
        case Result: return row.result;
        case Surplus: return row.surplus;
        case Board: return tr("盤面");
        case Note: return row.note;
        default: return {};
        }
    case Qt::ToolTipRole: {
        if (index.column() == Board) return tr("この応手の後の手順を盤に出します。");
        if (row.toolTip.isEmpty() && row.toolTipProvider) {
            row.toolTip = row.toolTipProvider();
        }
        // 手順の表記・判定器の理由は、HTML として読ませずに文字のまま出す
        return row.toolTip.isEmpty() ? QVariant() : QVariant(plainToolTip(row.toolTip));
    }
    case ShownRole:
        return row.shown;
    default:
        return {};
    }
}

QVariant TsumeReplyListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal) return {};
    if (role == Qt::ToolTipRole && section == Surplus)
        return tr("詰み手順で詰ませたときに、攻め方の手に残る持ち駒（駒余り）");
    if (role != Qt::DisplayRole) return {};
    switch (section) {
    case Reply: return tr("応手");
    case Result: return tr("結果");
    case Surplus: return tr("残る持ち駒");
    case Board: return tr("盤面");
    case Note: return tr("備考");
    default: return {};
    }
}
