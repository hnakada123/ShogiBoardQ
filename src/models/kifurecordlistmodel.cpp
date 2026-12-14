/// @file kifurecordlistmodel.cpp
/// @brief 棋譜欄のモデルの実装

#include "kifurecordlistmodel.h"
#include "movefont.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifupresentation.h"
#include "plaintooltip.h"
#include "tablestyles.h"

#include <QBrush>
#include <QColor>
#include <QFont>
#include <utility>

namespace {
constexpr qsizetype kMaxMoveDisplayChars = 200;
constexpr qsizetype kMaxBookmarkDisplayChars = 200;
constexpr qsizetype kMaxCommentDisplayChars = 512;

QString clipDisplayText(const QString& text, qsizetype maxChars)
{
    if (text.size() <= maxChars) return text;
    qsizetype end = maxChars;
    if (end > 0 && text.at(end - 1).isHighSurrogate()) --end;
    return text.left(end) + QChar(u'…');
}

QString clipSimplifiedComment(const QString& raw)
{
    // 長大なコメント全体を毎回 simplified() せず、先頭のみ切り出してから整形する（M-8）
    if (raw.size() <= kMaxCommentDisplayChars) return raw.simplified();
    qsizetype end = kMaxCommentDisplayChars;
    if (end > 0 && raw.at(end - 1).isHighSurrogate()) --end;
    return QStringView(raw).left(end).toString().simplified() + QChar(u'…');
}
} // namespace

KifuRecordListModel::KifuRecordListModel(const KifuBranchTree* tree, QObject* parent)
    : QAbstractTableModel(parent)
    , m_tree(tree)
{
}

int KifuRecordListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

int KifuRecordListModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

KifuBranchNode* KifuRecordListModel::nodeAt(int row) const
{
    return row >= 0 && row < m_rows.size() ? m_tree->nodeAt(m_rows.at(row).nodeId) : nullptr;
}

bool KifuRecordListModel::isBranchRow(const KifuBranchNode* node) const
{
    return node->parent() != nullptr && node->parent()->hasBranch();
}

QString KifuRecordListModel::moveText(int row, const KifuBranchNode* node, bool fullOrigin) const
{
    if (!node->parent()) return tr("=== 開始局面 ===");
    return m_rows.at(row).moveText.text(0, fullOrigin, [this, node, fullOrigin] {
        return KifuPresentation::numberedLabel(
            node->ply(), KifuPresentation::nodeLabel(*node, fullOrigin), isBranchRow(node));
    });
}

QVariant KifuRecordListModel::data(const QModelIndex& index, int role) const
{
    const KifuBranchNode* node = index.isValid() ? nodeAt(index.row()) : nullptr;
    if (!node) return QVariant();
    const int col = index.column();

    switch (role) {
    case Qt::DisplayRole:
        switch (col) {
        case MoveColumn: return clipDisplayText(moveText(index.row(), node, false), kMaxMoveDisplayChars);
        case TimeColumn: return node->parent() ? node->timeText() : tr("（１手 / 合計）");
        case BookmarkColumn: return clipDisplayText(node->bookmark(), kMaxBookmarkDisplayChars);
        case CommentColumn: return clipSimplifiedComment(node->comment());
        default: return QVariant();
        }
    case Qt::ToolTipRole:
        if (col == MoveColumn) return plainToolTip(moveText(index.row(), node, true));
        if (col == CommentColumn && !node->comment().isEmpty()) return plainToolTip(node->comment());
        return QVariant();
    case Qt::FontRole:
        return col == MoveColumn && node->isActualMove() ? MoveFont::role() : QVariant();
    case Qt::BackgroundRole: {
        // 現在行は淡い青、分岐がある手はオレンジ系、その他は白
        static const QBrush kCurrentBg(TableStyles::selectionBackground());
        static const QBrush kBranchBg(QColor(255, 224, 178));
        static const QBrush kWhiteBg(QColor(0xff, 0xff, 0xff));
        if (index.row() == m_currentRow) return kCurrentBg;
        return isBranchRow(node) ? kBranchBg : kWhiteBg;
    }
    case Qt::TextAlignmentRole:
        return col == TimeColumn ? QVariant(Qt::AlignCenter) : QVariant();
    default:
        return QVariant();
    }
}

QVariant KifuRecordListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole) return QVariant();
    if (orientation == Qt::Vertical) return section + 1;
    switch (section) {
    case MoveColumn: return tr("指し手");
    case TimeColumn: return tr("消費時間");
    case BookmarkColumn: return tr("しおり");
    case CommentColumn: return tr("コメント");
    default: return QVariant();
    }
}

void KifuRecordListModel::setPath(const QList<KifuBranchNode*>& path)
{
    QList<int> ids;
    ids.reserve(path.size());
    for (const KifuBranchNode* node : path) ids.append(node->nodeId());

    // 先頭から同じ行は残す。何も同じでなければ全行を足し直す（棋譜欄が全行の幅を測り直す）
    qsizetype same = 0;
    while (same < ids.size() && same < m_rows.size() && ids.at(same) == m_rows.at(same).nodeId) ++same;
    if (same < m_rows.size()) {
        beginRemoveRows(QModelIndex(), static_cast<int>(same), static_cast<int>(m_rows.size() - 1));
        m_rows.resize(same);
        if (m_currentRow >= same) m_currentRow = -1;
        endRemoveRows();
    }
    if (same < ids.size()) {
        beginInsertRows(QModelIndex(), static_cast<int>(same), static_cast<int>(ids.size() - 1));
        m_rows.reserve(ids.size());
        for (qsizetype i = same; i < ids.size(); ++i) m_rows.append(Row{ids.at(i), {}});
        endInsertRows();
    }
}

void KifuRecordListModel::setCurrentHighlightRow(int row)
{
    if (m_currentRow == row) return;
    const int oldRow = std::exchange(m_currentRow, row);
    for (const int r : {oldRow, row}) {
        if (r >= 0 && r < rowCount()) emit dataChanged(index(r, 0), index(r, ColumnCount - 1), {Qt::BackgroundRole});
    }
}

void KifuRecordListModel::refreshNode(int nodeId)
{
    for (qsizetype i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).nodeId == nodeId) {
            m_rows[i].moveText.clear();
            const int row = static_cast<int>(i);
            emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
            return;
        }
    }
}

void KifuRecordListModel::refreshAll()
{
    for (Row& row : m_rows) row.moveText.clear();
    if (rowCount() > 0) emit dataChanged(index(0, 0), index(rowCount() - 1, ColumnCount - 1));
}
