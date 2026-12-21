/// @file josekitree.cpp
/// @brief 定跡ツリーの幅優先構築・合流検出・オンデマンド展開・棋譜部分木変換の実装

#include "josekitree.h"

#include "enginemovevalidator.h"
#include "kifmovetext.h"
#include "moverecord.h"
#include "recordtime.h"
#include "sfenutils.h"
#include "shogiposition.h"

#include <QElapsedTimer>

#include <algorithm>
#include <deque>
#include <utility>

namespace JosekiTree {

namespace {

struct CandidateMove {
    JosekiMove bookMove;
    UsiMove usi;
    std::optional<double> ratioPercent;
};

struct QueueFrame {
    int nodeId = 0;
    Position position;
    BoardSquare prevTo;
    int depthLimit = Options::kDefaultMaxDepth;
};

QString formatMoveLabel(const Position &before, const UsiMove &move, BoardSquare prevTo,
                        const KifuPresentation::Options &style, bool fullOrigin)
{
    if (style.notation != KifuPresentation::Notation::Western) {
        const Turn mover = before.sideToMove();
        const Piece moving = move.isDrop() ? move.dropPieceFor(mover) : before.pieceAt(move.from);
        if (moving == Piece::None) return move.toString();
        QString text;
        KifMoveText::append(text, mover, moving, move, prevTo, KifMoveText::SameSquare::Compact);
        return KifuPresentation::kanji(std::move(text), style);
    }
    KifuPresentation::Options opt = style;
    opt.alwaysOrigin = fullOrigin || opt.alwaysOrigin;
    return KifuPresentation::move(before, move, opt, true);
}

bool compareCandidates(const CandidateMove &a, const CandidateMove &b, SortOrder order)
{
    if (order == SortOrder::Frequency) {
        if (a.bookMove.frequency != b.bookMove.frequency) return a.bookMove.frequency > b.bookMove.frequency;
        return a.bookMove.value > b.bookMove.value;
    }
    if (order == SortOrder::Value) {
        if (a.bookMove.value != b.bookMove.value) return a.bookMove.value > b.bookMove.value;
        return a.bookMove.frequency > b.bookMove.frequency;
    }
    return false;
}

struct FirstCandidateSelection {
    std::optional<CandidateMove> best;
    bool hasMultipleCandidates = false;
};

FirstCandidateSelection selectFirstCandidate(const QList<JosekiMove> &raw,
                                             const Position &position,
                                             SortOrder sortOrder,
                                             double minRatioPercent,
                                             int minFrequency)
{
    FirstCandidateSelection out;
    if (raw.isEmpty()) return out;
    const qint64 totalFreq = frequencyTotal(raw);
    const EngineMoveValidator::Context context = EngineMoveValidator::load(position);

    if (sortOrder == SortOrder::BookOrder) {
        for (const JosekiMove &move : raw) {
            if (move.frequency < minFrequency) continue;
            if (!meetsMinRatio(move, totalFreq, minRatioPercent)) continue;
            const std::optional<UsiMove> usi = UsiMove::parse(move.move);
            if (!usi || !EngineMoveValidator::isLegal(context, *usi)) continue;
            if (!out.best) {
                out.best = CandidateMove{move, *usi, frequencyRatioPercent(move, totalFreq)};
            } else {
                out.hasMultipleCandidates = true;
                break;
            }
        }
        return out;
    }

    int eligibleCount = 0;
    for (const JosekiMove &move : raw) {
        if (move.frequency < minFrequency) continue;
        if (!meetsMinRatio(move, totalFreq, minRatioPercent)) continue;
        const std::optional<UsiMove> usi = UsiMove::parse(move.move);
        if (!usi || !EngineMoveValidator::isLegal(context, *usi)) continue;
        ++eligibleCount;
        CandidateMove cand{move, *usi, frequencyRatioPercent(move, totalFreq)};
        if (!out.best || compareCandidates(cand, *out.best, sortOrder)) out.best = std::move(cand);
    }
    out.hasMultipleCandidates = (eligibleCount >= 2);
    return out;
}

template <typename MovesLookup>
MainLineResult traceMainLineImpl(MovesLookup &&movesAtPosition,
                                 const MainLineOptions &options,
                                 const CancelFlag &cancel)
{
    MainLineResult result;
    if (isCanceled(cancel)) {
        result.canceled = true;
        return result;
    }

    const int maxSteps = qBound(0, options.maxSteps, 1000);
    if (maxSteps <= 0) return result;

    const QString startSfen = options.startSfen.isEmpty() ? SfenUtils::hirateSfen() : options.startSfen;
    const std::optional<Position> startPos = SfenUtils::positionFromSfenLike(startSfen);
    if (!startPos) return result;

    Position cur = *startPos;
    BoardSquare prevTo = options.previousMove ? options.previousMove->to : BoardSquare{};
    QSet<QString> visited = options.visitedPositionKeys;
    visited.insert(cur.positionKey());
    const int basePly = qMax(0, options.startPly);
    const double minRatio = qBound(0.0, options.minRatioPercent, 100.0);
    const int minFreq = qMax(0, options.minFrequency);

    for (int step = 0; step <= maxSteps; ++step) {
        if ((step & 0x0F) == 0 && isCanceled(cancel)) {
            result.canceled = true;
            return result;
        }
        const QList<JosekiMove> &raw = movesAtPosition(cur);
        const FirstCandidateSelection sel =
            selectFirstCandidate(raw, cur, options.sortOrder, minRatio, minFreq);
        if (step == 0) result.startIsBranchPoint = sel.hasMultipleCandidates;
        else result.steps.last().isBranchPoint = sel.hasMultipleCandidates;

        if (!sel.best) break;

        Position next = cur;
        if (!next.apply(sel.best->usi)) break;
        const QString nextKey = next.positionKey();
        if (visited.contains(nextKey)) {
            result.stoppedByCycle = true;
            break;
        }
        if (step == maxSteps) {
            result.truncated = true;
            break;
        }

        LineStep entry;
        entry.sfen = next.toSfen();
        entry.positionKey = nextKey;
        entry.ply = basePly + step + 1;
        entry.move = sel.best->usi;
        entry.label = formatMoveLabel(cur, sel.best->usi, prevTo, options.notationOptions, false);
        entry.comment = sel.best->bookMove.comment;
        result.steps.append(std::move(entry));

        visited.insert(nextKey);
        cur = std::move(next);
        prevTo = sel.best->usi.to;
    }
    return result;
}

class Builder
{
public:
    Builder(const JosekiBookView &book, const Options &options, const CancelFlag &cancel)
        : m_book(book)
        , m_options(options.normalized())
        , m_cancel(cancel)
    {
    }

    Snapshot run()
    {
        QElapsedTimer timer;
        timer.start();

        Snapshot snapshot;
        snapshot.bookReadOnly = m_book.isReadOnly();
        if (isCanceled(m_cancel)) {
            snapshot.canceled = true;
            return snapshot;
        }

        const QString rootSfen = m_options.rootSfen.isEmpty() ? SfenUtils::hirateSfen() : m_options.rootSfen;
        const std::optional<Position> rootPos = SfenUtils::positionFromSfenLike(rootSfen);
        if (!rootPos) return snapshot;

        initRoot(snapshot, *rootPos);
        expandQueue(snapshot);
        if (!snapshot.canceled && m_options.mainLineMaxSteps > 0) {
            MainLineOptions lineOpt;
            lineOpt.startSfen = snapshot.nodes.constFirst().afterSfen;
            lineOpt.startPly = m_options.rootPly;
            lineOpt.previousMove = m_options.rootPreviousMove;
            lineOpt.maxSteps = m_options.mainLineMaxSteps;
            lineOpt.minRatioPercent = m_options.minRatioPercent;
            lineOpt.minFrequency = m_options.minFrequency;
            lineOpt.sortOrder = m_options.sortOrder;
            lineOpt.visitedPositionKeys = m_options.mainLineVisitedKeys;
            lineOpt.notationOptions = m_options.notationOptions;
            MainLineResult line = traceMainLineImpl(
                [this](const Position &pos) -> const QList<JosekiMove> & { return movesFor(pos); }, lineOpt, m_cancel);
            if (line.canceled) {
                snapshot.canceled = true;
            } else {
                snapshot.forwardMainLine = std::move(line.steps);
                snapshot.rootIsBranchPoint = line.startIsBranchPoint;
                snapshot.forwardMainLineTruncated = line.truncated;
            }
        }
        snapshot.elapsedMs = timer.elapsed();
        return snapshot;
    }

private:
    const QList<JosekiMove> &movesFor(const Position &position)
    {
        const QByteArray key = position.positionKey().toUtf8();
        const auto it = m_moveCache.constFind(key);
        if (it != m_moveCache.constEnd()) return it.value();
        return m_moveCache.insert(key, m_book.movesAt(position)).value();
    }

    bool hasAnyLegalBookMove(const Position &position)
    {
        const QList<JosekiMove> &raw = movesFor(position);
        if (raw.isEmpty()) return false;
        const EngineMoveValidator::Context context = EngineMoveValidator::load(position);
        for (const JosekiMove &move : raw) {
            const std::optional<UsiMove> usi = UsiMove::parse(move.move);
            if (usi && EngineMoveValidator::isLegal(context, *usi)) return true;
        }
        return false;
    }

    QList<CandidateMove> collectCandidates(const Position &position, const QString &pathKey, int &outOmitted)
    {
        outOmitted = 0;
        const QList<JosekiMove> &raw = movesFor(position);
        if (raw.isEmpty()) return {};

        const qint64 totalFreq = frequencyTotal(raw);
        const EngineMoveValidator::Context context = EngineMoveValidator::load(position);
        QList<CandidateMove> legal;
        legal.reserve(raw.size());
        for (const JosekiMove &move : raw) {
            const std::optional<UsiMove> usi = UsiMove::parse(move.move);
            if (!usi || !EngineMoveValidator::isLegal(context, *usi)) continue;
            legal.append(CandidateMove{move, *usi, frequencyRatioPercent(move, totalFreq)});
        }
        if (legal.isEmpty()) return {};

        if (m_options.sortOrder != SortOrder::BookOrder) {
            const SortOrder order = m_options.sortOrder;
            std::stable_sort(legal.begin(), legal.end(), [order](const CandidateMove &a, const CandidateMove &b) {
                return compareCandidates(a, b, order);
            });
        }

        if (m_options.showAllMovesPaths.contains(pathKey)) return legal;

        QList<CandidateMove> selected;
        selected.reserve(qMin(static_cast<int>(legal.size()), m_options.maxMovesPerPosition));
        for (const CandidateMove &cand : std::as_const(legal)) {
            if (cand.bookMove.frequency < m_options.minFrequency) {
                ++outOmitted;
                continue;
            }
            if (!meetsMinRatio(cand.bookMove, totalFreq, m_options.minRatioPercent)) {
                ++outOmitted;
                continue;
            }
            if (selected.size() >= m_options.maxMovesPerPosition) {
                ++outOmitted;
                continue;
            }
            selected.append(cand);
        }
        return selected;
    }

    static bool isAncestorKey(const Snapshot &snapshot, int nodeId, const QString &posKey)
    {
        for (int cur = nodeId; cur >= 0; cur = snapshot.nodes.at(cur).parentId) {
            if (snapshot.nodes.at(cur).positionKey == posKey) return true;
        }
        return false;
    }

    void initRoot(Snapshot &snapshot, const Position &rootPos)
    {
        Node root;
        root.id = 0;
        root.parentId = -1;
        root.depth = 0;
        root.ply = m_options.rootPly;
        root.afterSfen = rootPos.toSfen();
        root.positionKey = rootPos.positionKey();
        root.mover = rootPos.sideToMove();
        root.onCurrentKifuPath = true;
        snapshot.nodes.reserve(qMin(m_options.maxNodes + 1, 256));
        snapshot.nodes.append(std::move(root));
        m_firstNodeByKey.insert(snapshot.nodes.constFirst().positionKey, 0);

        const int rootDepthLimit = qMax(m_options.maxDepth, m_options.extraDepthByPath.value(QString(), 0));
        const BoardSquare prevTo = m_options.rootPreviousMove ? m_options.rootPreviousMove->to : BoardSquare{};
        snapshot.rootPreviousMove = m_options.rootPreviousMove;
        m_queue.push_back(QueueFrame{0, rootPos, prevTo, rootDepthLimit});
    }

    void expandQueue(Snapshot &snapshot)
    {
        int processed = 0;
        while (!m_queue.empty()) {
            if ((++processed & 0x1F) == 0 && isCanceled(m_cancel)) {
                snapshot.canceled = true;
                return;
            }
            QueueFrame frame = std::move(m_queue.front());
            m_queue.pop_front();
            expandNode(snapshot, frame);
        }
    }

    void expandNode(Snapshot &snapshot, const QueueFrame &frame)
    {
        const QString parentPath = snapshot.nodes.at(frame.nodeId).pathKey;
        const int depthLimit = qMax(frame.depthLimit, m_options.extraDepthByPath.value(parentPath, 0));
        const int parentDepth = snapshot.nodes.at(frame.nodeId).depth;

        if (parentDepth >= depthLimit) {
            Node &leaf = snapshot.nodes[frame.nodeId];
            leaf.reachedDepthLimit = true;
            if (m_options.checkLeafContinuation) {
                leaf.hasUnexpandedChildren = hasAnyLegalBookMove(frame.position);
                leaf.continuationKnown = true;
            } else {
                leaf.hasUnexpandedChildren = true;
                leaf.continuationKnown = false;
            }
            return;
        }

        int omitted = 0;
        const QList<CandidateMove> candidates = collectCandidates(frame.position, parentPath, omitted);
        snapshot.nodes[frame.nodeId].omittedChildCount = omitted;

        const QString beforeSfen = snapshot.nodes.at(frame.nodeId).afterSfen;
        const bool parentOnKifu = snapshot.nodes.at(frame.nodeId).onCurrentKifuPath;

        for (const CandidateMove &cand : candidates) {
            if (snapshot.moveNodeCount() >= m_options.maxNodes) {
                snapshot.truncated = true;
                Node &parent = snapshot.nodes[frame.nodeId];
                parent.hasUnexpandedChildren = true;
                parent.continuationKnown = true;
                break;
            }
            appendChild(snapshot, frame, beforeSfen, parentPath, parentOnKifu, depthLimit, cand);
        }
    }

    void appendChild(Snapshot &snapshot, const QueueFrame &frame, const QString &beforeSfen,
                     const QString &parentPath, bool parentOnKifu, int depthLimit, const CandidateMove &cand)
    {
        Position nextPos = frame.position;
        if (!nextPos.apply(cand.usi)) return;

        const int childId = static_cast<int>(snapshot.nodes.size());
        const int childDepth = snapshot.nodes.at(frame.nodeId).depth + 1;
        const QString childPath = appendPathKey(parentPath, cand.bookMove.move);

        Node child;
        child.id = childId;
        child.parentId = frame.nodeId;
        child.depth = childDepth;
        child.ply = m_options.rootPly + childDepth;
        child.pathKey = childPath;
        child.beforeSfen = beforeSfen;
        child.afterSfen = nextPos.toSfen();
        child.positionKey = nextPos.positionKey();
        child.mover = frame.position.sideToMove();
        child.label = formatMoveLabel(frame.position, cand.usi, frame.prevTo, m_options.notationOptions, false);
        child.tooltipMove = formatMoveLabel(frame.position, cand.usi, frame.prevTo, m_options.notationOptions, true);
        if (cand.bookMove.nextMove) {
            if (const std::optional<UsiMove> reply = UsiMove::parse(*cand.bookMove.nextMove)) {
                child.nextMoveLabel = formatMoveLabel(nextPos, *reply, cand.usi.to, m_options.notationOptions, false);
            }
        }
        child.bookMove = cand.bookMove;
        child.ratioPercent = cand.ratioPercent;
        child.onCurrentKifuPath = parentOnKifu
            && (childDepth - 1) < m_options.kifuHighlightMoves.size()
            && m_options.kifuHighlightMoves.at(childDepth - 1) == cand.bookMove.move;

        const bool isCycle = isAncestorKey(snapshot, frame.nodeId, child.positionKey);
        bool shouldEnqueue = false;
        if (isCycle) {
            child.isCycle = true;
            ++snapshot.cycleCount;
        } else {
            const auto existing = m_firstNodeByKey.constFind(child.positionKey);
            if (existing != m_firstNodeByKey.constEnd()) {
                child.isTransposition = true;
                child.transpositionTargetId = existing.value();
                ++snapshot.transpositionCount;
                shouldEnqueue = m_options.expandTranspositionPaths.contains(childPath);
            } else {
                m_firstNodeByKey.insert(child.positionKey, childId);
                shouldEnqueue = true;
            }
        }

        snapshot.nodes[frame.nodeId].children.append(childId);
        snapshot.nodes.append(std::move(child));
        if (shouldEnqueue) {
            m_queue.push_back(QueueFrame{childId, std::move(nextPos), cand.usi.to, depthLimit});
        }
    }

    const JosekiBookView &m_book;
    Options m_options;
    CancelFlag m_cancel;
    QHash<QByteArray, QList<JosekiMove>> m_moveCache;
    QHash<QString, int> m_firstNodeByKey;
    std::deque<QueueFrame> m_queue;
};

} // namespace

Options Options::normalized() const
{
    Options out = *this;
    out.maxDepth = qBound(kMinDepth, out.maxDepth, kMaxDepth);
    out.maxMovesPerPosition = qBound(1, out.maxMovesPerPosition, kMaxMovesPerPosition);
    out.minRatioPercent = qBound(0.0, out.minRatioPercent, 100.0);
    out.minFrequency = qMax(0, out.minFrequency);
    out.maxNodes = qBound(kMinMaxNodes, out.maxNodes, kHardMaxNodes);
    out.rootPly = qMax(0, out.rootPly);
    out.mainLineMaxSteps = qBound(0, out.mainLineMaxSteps, 1000);
    return out;
}

QString appendPathKey(const QString &parentPathKey, const QString &usiMove)
{
    if (parentPathKey.isEmpty()) return usiMove;
    return parentPathKey + QLatin1Char(' ') + usiMove;
}

QList<int> Snapshot::pathNodeIds(int nodeId) const
{
    QList<int> path;
    if (nodeId < 0 || nodeId >= nodes.size()) return path;
    for (int cur = nodeId; cur >= 0; cur = nodes.at(cur).parentId) {
        path.append(cur);
        if (path.size() > nodes.size()) break;
    }
    std::reverse(path.begin(), path.end());
    return path;
}

QStringList Snapshot::usiMovesTo(int nodeId) const
{
    const QList<int> path = pathNodeIds(nodeId);
    QStringList moves;
    if (path.size() <= 1) return moves;
    moves.reserve(path.size() - 1);
    for (qsizetype i = 1; i < path.size(); ++i) {
        moves.append(nodes.at(path.at(i)).bookMove.move);
    }
    return moves;
}

int Snapshot::findByPathKey(const QString &pathKey) const
{
    for (const Node &node : nodes) {
        if (node.pathKey == pathKey) return node.id;
    }
    return -1;
}

QList<KifuBranchTree::SubtreeEntry> Snapshot::toSubtreeEntries(int targetNodeId, bool includeDescendants) const
{
    if (nodes.isEmpty()) return {};
    return buildSubtreeEntries(nodes.constFirst().afterSfen, rootPreviousMove, {}, *this, targetNodeId,
                               includeDescendants);
}

QList<KifuBranchTree::SubtreeEntry> buildSubtreeEntries(const QString &anchorSfen,
                                                        const std::optional<UsiMove> &anchorPreviousMove,
                                                        const QList<LineStep> &trailSteps,
                                                        const Snapshot &snapshot,
                                                        int targetNodeId,
                                                        bool includeDescendants)
{
    QList<KifuBranchTree::SubtreeEntry> entries;
    if (snapshot.nodes.isEmpty() || targetNodeId < 0 || targetNodeId >= snapshot.nodes.size()) return entries;

    const std::optional<Position> startPosOpt = SfenUtils::positionFromSfenLike(anchorSfen);
    if (!startPosOpt) return entries;

    Position pos = *startPosOpt;
    BoardSquare prevTo = anchorPreviousMove ? anchorPreviousMove->to : BoardSquare{};
    int parentEntryIdx = -1;

    // 1) 棋譜アンカーから現在のツリー起点までの探索トレイルを再生
    for (const LineStep &step : trailSteps) {
        if (!step.move) return {};
        std::optional<RecordEntry> played = MoveRecord::play(pos, *step.move, prevTo, RecordTime::fromMilliseconds(0, 0));
        if (!played) return {};
        if (!step.comment.isEmpty()) played->comment = step.comment;
        const int idx = static_cast<int>(entries.size());
        entries.append(KifuBranchTree::SubtreeEntry{parentEntryIdx, std::move(*played)});
        parentEntryIdx = idx;
        prevTo = step.move->to;
    }

    // 2) ツリー起点から targetNodeId までの経路を繋ぐ
    const QList<int> prefix = snapshot.pathNodeIds(targetNodeId);
    for (qsizetype i = 1; i < prefix.size(); ++i) {
        const Node &node = snapshot.nodes.at(prefix.at(i));
        const std::optional<UsiMove> usi = UsiMove::parse(node.bookMove.move);
        if (!usi) return {};
        std::optional<RecordEntry> played = MoveRecord::play(pos, *usi, prevTo, RecordTime::fromMilliseconds(0, 0));
        if (!played) return {};
        if (!node.bookMove.comment.isEmpty()) played->comment = node.bookMove.comment;
        const int idx = static_cast<int>(entries.size());
        entries.append(KifuBranchTree::SubtreeEntry{parentEntryIdx, std::move(*played)});
        parentEntryIdx = idx;
        prevTo = usi->to;
    }

    if (!includeDescendants) return entries;

    // 3) targetNodeId の子孫を DFS で追加する
    struct Frame {
        int nodeId = 0;
        int entryIdx = -1;
        Position pos;
        BoardSquare prevTo;
    };
    QList<Frame> stack;
    stack.append(Frame{targetNodeId, parentEntryIdx, pos, prevTo});

    while (!stack.isEmpty()) {
        const Frame cur = stack.takeLast();
        const QList<int> &children = snapshot.nodes.at(cur.nodeId).children;
        // DFS 順序を保つため逆順で積む
        for (qsizetype i = children.size() - 1; i >= 0; --i) {
            const int childId = children.at(i);
            const Node &child = snapshot.nodes.at(childId);
            const std::optional<UsiMove> usi = UsiMove::parse(child.bookMove.move);
            if (!usi) continue;
            Position nextPos = cur.pos;
            std::optional<RecordEntry> played =
                MoveRecord::play(nextPos, *usi, cur.prevTo, RecordTime::fromMilliseconds(0, 0));
            if (!played) continue;
            if (!child.bookMove.comment.isEmpty()) played->comment = child.bookMove.comment;
            const int idx = static_cast<int>(entries.size());
            entries.append(KifuBranchTree::SubtreeEntry{cur.entryIdx, std::move(*played)});
            stack.append(Frame{childId, idx, std::move(nextPos), usi->to});
        }
    }
    return entries;
}

Snapshot build(const JosekiBookView &book, const Options &options, const CancelFlag &cancel)
{
    return Builder(book, options, cancel).run();
}

MainLineResult traceMainLine(const JosekiBookView &book, const MainLineOptions &options, const CancelFlag &cancel)
{
    return traceMainLineImpl([&book](const Position &pos) { return book.movesAt(pos); }, options, cancel);
}

} // namespace JosekiTree
