#include "tsumepiecerolemodel.h"
#include "plaintooltip.h"

TsumePieceRoleModel::TsumePieceRoleModel(QObject* parent)
    : QAbstractTableModel(parent)
{
}

namespace {
bool sameKey(const TsumePieceRoleModel::Row& a, const TsumePieceRoleModel::Row& b)
{
    return a.ply == b.ply && a.move == b.move;
}
} // namespace

void TsumePieceRoleModel::setRows(const QList<Row>& rows)
{
    // 今の行が新しい行の先頭と同じ応手の並びなら、変わった行と足した行だけを知らせる
    bool prefix = rows.size() >= m_rows.size();
    for (qsizetype index = 0; prefix && index < m_rows.size(); ++index) prefix = sameKey(rows.at(index), m_rows.at(index));
    if (!prefix) {
        beginResetModel();
        m_rows = rows;
        endResetModel();
        return;
    }
    for (qsizetype index = 0; index < m_rows.size(); ++index) {
        if (rows.at(index) == m_rows.at(index)) continue;
        m_rows[index] = rows.at(index);
        const int row = static_cast<int>(index);
        emit dataChanged(this->index(row, 0), this->index(row, ColumnCount - 1));
    }
    if (rows.size() == m_rows.size()) return;
    beginInsertRows({}, static_cast<int>(m_rows.size()), static_cast<int>(rows.size()) - 1);
    m_rows += rows.mid(m_rows.size());
    endInsertRows();
}

int TsumePieceRoleModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

int TsumePieceRoleModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant TsumePieceRoleModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) return {};
    const Row& row = m_rows.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        switch (index.column()) {
        case Ply: return row.plyText;
        case Reply: return row.reply;
        case WithPiece: return row.withPiece;
        case WithoutPiece: return row.withoutPiece;
        case Board: return row.choosable ? tr("盤面") : QString();
        case Note: return row.note;
        default: return {};
        }
    case Qt::ToolTipRole:
        if (index.column() == Board) return row.choosable ? QVariant(tr("この変化を盤に出します。")) : QVariant();
        // 手順の表記は、HTML として読ませずに文字のまま出す
        return row.toolTip.isEmpty() ? QVariant() : QVariant(plainToolTip(row.toolTip));
    default:
        return {};
    }
}

Qt::ItemFlags TsumePieceRoleModel::flags(const QModelIndex& index) const
{
    if (!index.isValid() || index.row() >= m_rows.size()) return Qt::NoItemFlags;
    // 駒がある局面では指せない応手は、盤に出せないので押せない（文字は薄く出す）
    if (!m_rows.at(index.row()).choosable) return Qt::NoItemFlags;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
}

QVariant TsumePieceRoleModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal) return {};
    if (role == Qt::ToolTipRole) {
        switch (section) {
        case Ply: return tr("玉方が応手を指す手数");
        case WithPiece: return tr("問題の局面のまま、この応手を指した後の結果");
        case WithoutPiece:
            return tr("この駒を除いて玉方の持駒にした局面（玉方の持駒にできない駒は、盤から除いただけの局面）で、"
                      "この応手を指した後の結果");
        default: return {};
        }
    }
    if (role != Qt::DisplayRole) return {};
    switch (section) {
    case Ply: return tr("手数");
    case Reply: return tr("応手");
    case WithPiece: return tr("この駒あり");
    case WithoutPiece: return tr("除くと");
    case Board: return tr("盤面");
    case Note: return tr("備考");
    default: return {};
    }
}
