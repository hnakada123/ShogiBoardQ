/// @file shogienginethinkingmodel.cpp
/// @brief エンジン思考結果の表示用リストモデルの実装

#include "shogienginethinkingmodel.h"
#include "scoretext.h"
#include "movefont.h"
#include "plaintooltip.h"
#include <algorithm>

// ============================================================
// 初期化
// ============================================================

ShogiEngineThinkingModel::ShogiEngineThinkingModel(QObject *parent) : QAbstractTableModel(parent)
{
    m_flushTimer.setSingleShot(true);
    m_flushTimer.setInterval(kBatchIntervalMs);
    connect(&m_flushTimer, &QTimer::timeout, this, &ShogiEngineThinkingModel::onFlushTimeout);
}

int ShogiEngineThinkingModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
}

// ============================================================
// Qtモデルインターフェース
// ============================================================

int ShogiEngineThinkingModel::columnCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)

    // 時間・深さ・ノード数・評価値・上下限・盤面・読み筋
    return ColumnCount;
}

QVariant ShogiEngineThinkingModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) {
        return QVariant();
    }

    if (role == Qt::ToolTipRole && index.column() == PvColumn) {
        return plainToolTip(m_rows.at(index.row()).displayPv(true));
    }

    if (role == Qt::FontRole && index.column() == PvColumn) return MoveFont::role();

    if (index.column() == BoundColumn) {
        if (role == Qt::TextAlignmentRole) return Qt::AlignCenter;
        const UsiScore& score = m_rows.at(index.row()).score();
        if (!score.isCp()) return QVariant();
        if (role == Qt::DisplayRole) {
            if (score.bound == UsiScore::Bound::Lower) return QStringLiteral("++");
            if (score.bound == UsiScore::Bound::Upper) return QStringLiteral("--");
        }
        if (role == Qt::ToolTipRole) {
            if (score.bound == UsiScore::Bound::Lower) return tr("下限値：この値以上");
            if (score.bound == UsiScore::Bound::Upper) return tr("上限値：この値以下");
        }
        return QVariant();
    }

    // 盤面列はボタン風の表示
    if (index.column() == BoardColumn) {
        if (role == Qt::DisplayRole) {
            return boardButtonText();
        }
        if (role == Qt::TextAlignmentRole) {
            return Qt::AlignCenter;
        }
        return QVariant();
    }

    if (role != Qt::DisplayRole) {
        return QVariant();
    }

    const ShogiInfoRecord* record = &m_rows.at(index.row());
    switch (index.column()) {
    case TimeColumn:
        return record->timeMs() >= 0 ? QVariant(record->timeMs()) : QVariant();
    case DepthColumn:
        return record->depth() >= 0 ? QVariant(record->depth()) : QVariant();
    case NodesColumn:
        return record->nodes() >= 0 ? QVariant(record->nodes()) : QVariant();
    case ScoreColumn:
        return scoreDisplay(record->score());
    case PvColumn:
        return record->displayPv();
    default:
        return QVariant();
    }
}

QVariant ShogiEngineThinkingModel::scoreDisplay(const UsiScore& score)
{
    switch (score.kind) {
    case UsiScore::Kind::None:
        return QVariant();
    case UsiScore::Kind::Cp:
        return score.value;
    case UsiScore::Kind::Mate:
        return ScoreText::mate(score);
    }
    return QVariant();
}

QString ShogiEngineThinkingModel::boardButtonText()
{
    return tr("表示");
}

QVariant ShogiEngineThinkingModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Horizontal && role == Qt::ToolTipRole) {
        if (section == ScoreColumn)
            return tr("探索開始局面の手番側から見た評価値です。正は手番側有利、負は相手側有利です。");
        if (section == BoundColumn)
            return tr("++：下限値（この値以上）\n--：上限値（この値以下）");
    }
    if (role != Qt::DisplayRole) {
        return QVariant();
    }

    if (orientation == Qt::Horizontal) {
        switch (section) {
        case TimeColumn:
            return tr("時間(ms)");
        case DepthColumn:
            return tr("深さ");
        case NodesColumn:
            return tr("ノード数");
        case ScoreColumn:
            return tr("評価値");
        case BoundColumn:
            return tr("上下限");
        case BoardColumn:
            return tr("盤面");
        case PvColumn:
            return tr("読み筋");
        default:
            return QVariant();
        }
    } else {
        return QVariant(section + 1);
    }
}

// ============================================================
// レコードアクセス
// ============================================================

const ShogiInfoRecord* ShogiEngineThinkingModel::recordAt(int row) const
{
    if (row < 0 || row >= m_rows.size()) {
        return nullptr;
    }
    return &m_rows.at(row);
}

std::optional<int> ShogiEngineThinkingModel::findRowByMultipv(int multipv) const
{
    for (qsizetype i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).multipv() == multipv) {
            return static_cast<int>(i);
        }
    }
    return std::nullopt;
}

// ============================================================
// MultiPV対応
// ============================================================

void ShogiEngineThinkingModel::prependRow(const ThinkingInfoRow& row, int maxRows)
{
    if (!m_pendingPrepends.isEmpty() || !m_pendingMultipv.isEmpty()) flushPending();
    if (!m_rows.isEmpty() && m_rows.first().hasSameContent(row)) return;
    beginInsertRows(QModelIndex(), 0, 0);
    m_rows.prepend(ShogiInfoRecord(row));
    endInsertRows();
    trimToMaxRows(maxRows);
}

void ShogiEngineThinkingModel::enqueuePrependRow(const ThinkingInfoRow& row, int maxRows)
{
    if (maxRows <= 0) return;
    if (!m_pendingPrepends.isEmpty()) {
        if (ShogiInfoRecord(m_pendingPrepends.first()).hasSameContent(row)) return;
    } else if (!m_rows.isEmpty() && m_rows.first().hasSameContent(row)) {
        return;
    }
    m_pendingPrepends.prepend(row);
    if (m_pendingPrepends.size() > maxRows) m_pendingPrepends.resize(maxRows);
    m_pendingPrependMaxRows = maxRows;
    scheduleFlush();
}

void ShogiEngineThinkingModel::updateByMultipv(const ThinkingInfoRow& row, int maxMultiPV)
{
    if (!m_pendingPrepends.isEmpty() || !m_pendingMultipv.isEmpty()) flushPending();
    const int multipv = row.multipv;
    if (multipv < 1 || multipv > maxMultiPV) return;

    // 同じmultipv値を持つ既存の行を探す
    const auto existingRow = findRowByMultipv(multipv);
    if (existingRow && m_rows.at(*existingRow).hasSameContent(row)) return;

    if (existingRow.has_value()) {
        // 既存の行を更新
        m_rows[*existingRow] = ShogiInfoRecord(row);

        const QModelIndex topLeft = index(*existingRow, 0);
        const QModelIndex bottomRight = index(*existingRow, columnCount() - 1);
        emit dataChanged(topLeft, bottomRight);
    } else {
        // multipv順に新しい行を挿入
        int insertPos = 0;
        for (qsizetype i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i).multipv() < multipv) {
                insertPos = static_cast<int>(i) + 1;
            }
        }

        beginInsertRows(QModelIndex(), insertPos, insertPos);
        m_rows.insert(insertPos, ShogiInfoRecord(row));
        endInsertRows();
    }

    // maxMultiPVを超える行を末尾から削除
    trimToMaxRows(maxMultiPV);
}

void ShogiEngineThinkingModel::trimToMaxRows(int maxRows)
{
    if (maxRows < 0) {
        maxRows = 0;
    }

    if (m_rows.size() <= maxRows) return;
    beginRemoveRows(QModelIndex(), maxRows, static_cast<int>(m_rows.size()) - 1);
    m_rows.remove(maxRows, m_rows.size() - maxRows);
    endRemoveRows();
}

void ShogiEngineThinkingModel::clear()
{
    m_flushTimer.stop();
    m_pendingPrepends.clear();
    m_pendingMultipv.clear();
    m_pendingPrependMaxRows = 0;
    m_pendingMaxMultiPV = 0;
    // 行の削除として知らせる。リセットで知らせると、表は見出しまで作り直し、表示領域の全体を2回描く
    // （エンジンが指すたびに起きる）
    if (m_rows.isEmpty()) return;
    beginRemoveRows(QModelIndex(), 0, static_cast<int>(m_rows.size()) - 1);
    m_rows.clear();
    endRemoveRows();
}

void ShogiEngineThinkingModel::enqueueMultipvUpdate(const ThinkingInfoRow& row, int maxMultiPV)
{
    if (row.multipv < 1 || row.multipv > maxMultiPV) return;
    m_pendingMultipv.insert(row.multipv, row);
    m_pendingMaxMultiPV = maxMultiPV;
    scheduleFlush();
}

void ShogiEngineThinkingModel::scheduleFlush()
{
    if (!m_flushTimer.isActive()) m_flushTimer.start();
}

void ShogiEngineThinkingModel::onFlushTimeout()
{
    flushPending();
}

void ShogiEngineThinkingModel::flushPending()
{
    m_flushTimer.stop();
    if (!m_pendingPrepends.isEmpty()) {
        QList<ThinkingInfoRow> batch;
        batch.swap(m_pendingPrepends);
        const int maxRows = m_pendingPrependMaxRows;
        m_pendingPrependMaxRows = 0;
        const int count = static_cast<int>(batch.size());
        beginInsertRows(QModelIndex(), 0, count - 1);
        QList<ShogiInfoRecord> records;
        records.reserve(batch.size() + m_rows.size());
        for (const ThinkingInfoRow& item : std::as_const(batch)) records.append(ShogiInfoRecord(item));
        records.append(m_rows);
        m_rows.swap(records);
        endInsertRows();
        if (maxRows > 0) trimToMaxRows(maxRows);
    }
    if (!m_pendingMultipv.isEmpty()) {
        QHash<int, ThinkingInfoRow> updates;
        updates.swap(m_pendingMultipv);
        const int maxMultiPV = m_pendingMaxMultiPV;
        m_pendingMaxMultiPV = 0;
        QList<int> keys = updates.keys();
        std::sort(keys.begin(), keys.end());
        for (const int key : keys) {
            updateByMultipv(updates.value(key), maxMultiPV);
        }
    }
}
