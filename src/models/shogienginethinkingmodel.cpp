/// @file shogienginethinkingmodel.cpp
/// @brief エンジン思考結果の表示用リストモデルの実装

#include "shogienginethinkingmodel.h"
#include "scoretext.h"
#include "movefont.h"
#include "plaintooltip.h"
#include <algorithm>
#include <utility>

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
    if (!index.isValid() || index.row() < 0 || static_cast<std::size_t>(index.row()) >= m_rows.size()) {
        return QVariant();
    }
    const std::size_t rowIdx = static_cast<std::size_t>(index.row());

    if (role == Qt::ToolTipRole && index.column() == PvColumn) {
        return plainToolTip(m_rows.at(rowIdx).displayPv(true));
    }

    if (role == Qt::FontRole && index.column() == PvColumn) return MoveFont::role();

    if (index.column() == BoundColumn) {
        if (role == Qt::TextAlignmentRole) return Qt::AlignCenter;
        const UsiScore& score = m_rows.at(rowIdx).score();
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

    // 盤面列はボタン（文字はボタンに描かず、盤の印を描く。自動化 API と読み上げの名前）
    if (index.column() == BoardColumn) {
        if (role == Qt::DisplayRole) {
            return boardButtonText();
        }
        if (role == Qt::ToolTipRole) {
            return tr("読み筋を盤面で表示します。");
        }
        if (role == Qt::TextAlignmentRole) {
            return Qt::AlignCenter;
        }
        return QVariant();
    }

    if (role != Qt::DisplayRole) {
        return QVariant();
    }

    const ShogiInfoRecord* record = &m_rows.at(rowIdx);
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
    if (row < 0 || static_cast<std::size_t>(row) >= m_rows.size()) {
        return nullptr;
    }
    return &m_rows.at(static_cast<std::size_t>(row));
}

std::optional<int> ShogiEngineThinkingModel::findRowByMultipv(int multipv) const
{
    for (std::size_t i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).multipv() == multipv) {
            return static_cast<int>(i);
        }
    }
    return std::nullopt;
}

// ============================================================
// MultiPV対応
// ============================================================

void ShogiEngineThinkingModel::enqueuePrependRow(const ThinkingInfoRow& row, int maxRows)
{
    if (maxRows <= 0) return;
    if (!m_pendingPrepends.empty()) {
        if (ShogiInfoRecord::hasSameContent(m_pendingPrepends.back(), row)) return;
    } else if (!m_rows.empty() && m_rows.front().hasSameContent(row)) {
        return;
    }
    m_pendingPrepends.push_back(row);
    while (m_pendingPrepends.size() > static_cast<std::size_t>(maxRows)) {
        m_pendingPrepends.pop_front();
    }
    m_pendingPrependMaxRows = maxRows;
    scheduleFlush();
}

void ShogiEngineThinkingModel::updateByMultipv(const ThinkingInfoRow& row, int maxMultiPV)
{
    if (!m_pendingPrepends.empty() || !m_pendingMultipv.isEmpty()) flushPending();
    const int multipv = row.multipv;
    if (multipv < 1 || multipv > maxMultiPV) return;

    // 同じmultipv値を持つ既存の行を探す
    const auto existingRow = findRowByMultipv(multipv);
    if (existingRow && m_rows.at(static_cast<std::size_t>(*existingRow)).hasSameContent(row)) return;

    if (existingRow.has_value()) {
        // 既存の行を更新（実際に値が変わった列区間のみ dataChanged を発行し、不変の盤面列・未変更列の再描画を防ぐ）
        const std::size_t existingIdx = static_cast<std::size_t>(*existingRow);
        const ShogiInfoRecord previous = m_rows.at(existingIdx);
        m_rows[existingIdx] = ShogiInfoRecord(row);

        const auto effectiveBound = [](const UsiScore& score) {
            return score.isCp() ? score.bound : UsiScore::Bound::None;
        };
        const auto scoreDisplayChanged = [](const UsiScore& a, const UsiScore& b) {
            return a.kind != b.kind || a.value != b.value
                || a.mateCountKnown != b.mateCountKnown || a.mateWin != b.mateWin;
        };
        const bool changed[ColumnCount] = {
            previous.timeMs() != row.timeMs,
            previous.depth() != row.depth,
            previous.nodes() != row.nodes,
            scoreDisplayChanged(previous.score(), row.score),
            effectiveBound(previous.score()) != effectiveBound(row.score),
            false, // BoardColumn（「表示」ボタン）は常に固定
            !(previous.pv() == row.pv),
        };
        int col = 0;
        while (col < ColumnCount) {
            if (!changed[col]) {
                ++col;
                continue;
            }
            const int start = col;
            while (col + 1 < ColumnCount && changed[col + 1]) ++col;
            emit dataChanged(index(*existingRow, start), index(*existingRow, col));
            ++col;
        }
    } else {
        // multipv順に新しい行を挿入
        int insertPos = 0;
        for (std::size_t i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i).multipv() < multipv) {
                insertPos = static_cast<int>(i) + 1;
            }
        }

        beginInsertRows(QModelIndex(), insertPos, insertPos);
        m_rows.insert(m_rows.begin() + static_cast<std::ptrdiff_t>(insertPos), ShogiInfoRecord(row));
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

    const auto limit = static_cast<std::size_t>(maxRows);
    if (m_rows.size() <= limit) return;
    beginRemoveRows(QModelIndex(), maxRows, static_cast<int>(m_rows.size()) - 1);
    m_rows.erase(m_rows.begin() + static_cast<std::ptrdiff_t>(limit), m_rows.end());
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
    if (m_rows.empty()) return;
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
    if (!m_pendingPrepends.empty()) {
        std::deque<ThinkingInfoRow> batch;
        batch.swap(m_pendingPrepends);
        const int maxRows = m_pendingPrependMaxRows;
        m_pendingPrependMaxRows = 0;
        const int count = static_cast<int>(batch.size());
        beginInsertRows(QModelIndex(), 0, count - 1);
        for (ThinkingInfoRow& item : batch) {
            m_rows.emplace_front(std::move(item));
        }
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
        for (const int key : std::as_const(keys)) {
            updateByMultipv(updates.value(key), maxMultiPV);
        }
    }
}
