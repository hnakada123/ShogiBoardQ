/// @file thinkinginfoformatter.cpp
/// @brief エンジンの info 行を表示用の値に整える処理の実装

#include "thinkinginfoformatter.h"

#include "pvtext.h"
#include "usimove.h"

#include <QTimer>
#include <utility>

ThinkingInfoFormatter::ThinkingInfoFormatter(QObject* parent)
    : QObject(parent)
{
    m_flushTimer.setSingleShot(true);
    m_flushTimer.setInterval(50);
    connect(&m_flushTimer, &QTimer::timeout, this, &ThinkingInfoFormatter::flushInfoBuffer);
}

ThinkingInfoFormatter::~ThinkingInfoFormatter() = default;

// ============================================================
// 探索の局面
// ============================================================

void ThinkingInfoFormatter::setSearchPosition(const UsiPosition& position)
{
    m_baseSfen = position.sfen();
    const std::optional<UsiMove>& last = position.lastMove();
    m_lastUsiMove = last ? last->toString() : QString();
    m_previousTo = last ? last->to : BoardSquare{};
}

// ============================================================
// info処理
// ============================================================

void ThinkingInfoFormatter::onInfoReceived(const UsiInfo& info)
{
    constexpr qsizetype kMaxBufferedInfos = 256;
    if (m_infoBuffer.size() >= kMaxBufferedInfos) {
        const int targetMultipv = qMax(1, info.multipv);
        bool replaced = false;
        for (qsizetype i = m_infoBuffer.size() - 1; i >= 0; --i) {
            if (qMax(1, m_infoBuffer.at(i).multipv) == targetMultipv) {
                m_infoBuffer[i] = info;
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            m_infoBuffer.removeFirst();
            m_infoBuffer.append(info);
        }
    } else {
        m_infoBuffer.append(info);
    }
    if (!m_flushTimer.isActive()) {
        m_flushTimer.start();
    }
}

void ThinkingInfoFormatter::flushInfoBuffer()
{
    m_flushTimer.stop();
    QList<UsiInfo> batch;
    batch.swap(m_infoBuffer);
    for (const UsiInfo& info : std::as_const(batch)) processInfo(info);
}

void ThinkingInfoFormatter::processInfo(const UsiInfo& info)
{
    // 読み筋を探索の局面の上で指す（表記は表示する側が作る）
    const PvText pv = PvText::play(m_baseSfen, info.pv, m_previousTo);

    EngineSearchStatus status;
    status.searchedMove.move = searchedMovePv(!info.currmove.isEmpty() ? info.currmove : pv.usiMoves().value(0));
    status.depth = info.depth;
    status.seldepth = info.depth >= 0 ? info.seldepth : -1;
    status.nodes = info.nodes;
    status.nps = info.nps;
    status.hashfull = info.hashfull;
    emit searchStatusUpdated(status);

    ThinkingInfoRow row;
    row.timeMs = info.timeMs;
    row.depth = info.depth;
    row.nodes = info.nodes;
    row.score = info.score;
    if (row.timeMs < 0 && row.depth < 0 && row.nodes < 0 && row.score.isNone() && !pv.isDisplayable()) return;
    row.pv = pv;
    row.lastUsiMove = m_lastUsiMove;
    row.multipv = qMax(1, info.multipv);
    emit thinkingInfoUpdated(row);
}

void ThinkingInfoFormatter::requestClearThinkingInfo()
{
    m_flushTimer.stop();
    m_infoBuffer.clear();
    emit clearThinkingInfoRequested();
}

void ThinkingInfoFormatter::discardPendingInfo()
{
    m_flushTimer.stop();
    m_infoBuffer.clear();
}

void ThinkingInfoFormatter::presentBookMove(const UsiPosition& position, const UsiMove& move,
                                            std::optional<double> bookRatio)
{
    requestClearThinkingInfo();
    const std::optional<UsiMove>& last = position.lastMove();
    const PvText played = PvText::play(position.sfen(), QStringList{move.toString()}, last ? last->to : BoardSquare{});
    // 探索はしないので、深さ・ノード数は0にする（前の探索の値を残さない）
    EngineSearchStatus status;
    status.searchedMove = EngineSearchStatus::SearchedMove{played, bookRatio};
    status.depth = 0;
    status.seldepth = 0;
    status.nodes = 0;
    status.nps = 0;
    emit searchStatusUpdated(status);
}

void ThinkingInfoFormatter::presentCheckmate(const UsiCheckmate& result)
{
    if (result.result != UsiCheckmate::Result::Mate || result.pv.isEmpty()) return;
    flushInfoBuffer();
    UsiInfo info;
    info.score = UsiScore::mate(static_cast<int>(result.pv.size()));
    info.pv = result.pv;
    processInfo(info);
}

// ============================================================
// 情報欄
// ============================================================

PvText ThinkingInfoFormatter::searchedMovePv(const QString& usi)
{
    if (usi.isEmpty()) return {};

    // info ごとに呼ばれ、同じ手が何度も届く。局面が同じ間は手ごとに作った 1 手分の PvText を使う
    constexpr qsizetype kMaxSearchedMoves = 128;
    if (m_baseSfen != m_searchedSfenSource || m_searchedMoves.size() >= kMaxSearchedMoves) {
        m_searchedMoves.clear();
        m_searchedSfenSource = m_baseSfen;
    }
    const auto it = m_searchedMoves.constFind(usi);
    if (it != m_searchedMoves.cend()) return it.value();
    // 局面と合わない手（前の局面の探索の残りなど）は出さない
    const PvText move = PvText::play(m_baseSfen, QStringList{usi}, m_previousTo);
    const PvText valid = move.moveCount() > 0 ? move : PvText{};
    m_searchedMoves.insert(usi, valid);
    return valid;
}
