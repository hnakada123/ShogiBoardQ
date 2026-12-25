/// @file josekiopeningdetector.cpp
/// @brief 定跡コースの局面キー索引に基づく戦型・囲い自動判定の実装

#include "josekiopeningdetector.h"

#include "enginemovevalidator.h"
#include "josekicoursecatalog.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QMap>
#include <QSet>
#include <algorithm>

namespace {

constexpr int kMinCoursePlyForDetection = 4;

int extractSfenMoveNumber(const QString& sfen)
{
    const QStringList parts = sfen.trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() >= 4) {
        bool ok = false;
        const int n = parts.at(3).toInt(&ok);
        if (ok && n >= 1) return n;
    }
    return 1;
}

QChar swapPieceCase(QChar ch)
{
    if (ch.isUpper()) return ch.toLower();
    if (ch.isLower()) return ch.toUpper();
    return ch;
}

QString flipBoardField(const QString& board)
{
    const QStringList ranks = board.split(QLatin1Char('/'));
    if (ranks.size() != 9) return {};
    QStringList outRanks;
    outRanks.reserve(9);
    for (int r = 8; r >= 0; --r) {
        const QString& rank = ranks.at(r);
        QStringList tokens;
        for (int i = 0; i < rank.size(); ++i) {
            if (rank.at(i) == QLatin1Char('+') && i + 1 < rank.size()) {
                tokens.append(QStringLiteral("+") + swapPieceCase(rank.at(i + 1)));
                ++i;
            } else {
                tokens.append(QString(swapPieceCase(rank.at(i))));
            }
        }
        std::reverse(tokens.begin(), tokens.end());
        outRanks.append(tokens.join(QString()));
    }
    return outRanks.join(QLatin1Char('/'));
}

QString flipHandField(const QString& hand)
{
    if (hand == QLatin1String("-")) return hand;
    QString flipped;
    flipped.reserve(hand.size());
    for (const QChar ch : hand) {
        flipped.append(ch.isLetter() ? swapPieceCase(ch) : ch);
    }
    return flipped;
}

/// 局面キーの手番の欄だけを替えたキー（先後反転した局面を、手番を変えずに引くのに使う）
QString withSideToMove(const QString& key, QStringView sideToMove)
{
    const qsizetype first = key.indexOf(QLatin1Char(' '));
    const qsizetype second = first < 0 ? -1 : key.indexOf(QLatin1Char(' '), first + 1);
    if (second < 0) return {};
    return key.left(first + 1) + sideToMove + key.mid(second);
}

/// 局面キーの盤から一方の駒だけを残した並び（もう一方の駒は空きマスにする）
QString sideShape(const QString& key, Turn side)
{
    const qsizetype boardEnd = key.indexOf(QLatin1Char(' '));
    const QStringView board = QStringView(key).left(boardEnd < 0 ? key.size() : boardEnd);
    QString shape = side == Turn::Black ? QStringLiteral("b:") : QStringLiteral("w:");
    shape.reserve(2 + Position::kSquareCount + Position::kRanks + 8);
    bool promoted = false;
    for (const QChar ch : board) {
        if (ch == QLatin1Char('/')) {
            shape.append(ch);
        } else if (ch.isDigit()) {
            shape.append(QString(ch.digitValue(), QLatin1Char('.')));
        } else if (ch == QLatin1Char('+')) {
            promoted = true;
            continue;
        } else if (side == Turn::Black ? ch.isUpper() : ch.isLower()) {
            if (promoted) shape.append(QLatin1Char('+'));
            shape.append(ch);
        } else {
            shape.append(QLatin1Char('.'));
        }
        promoted = false;
    }
    return shape;
}

/// 学習者の飛車（竜）が最初の筋を離れたか。振り飛車・右四間飛車は飛車を振ったところ、横歩取りは横歩を取ったところで戦法が決まる
bool learnerRookLeftHomeFile(const Position& pos, Turn learner)
{
    const int homeFile = learner == Turn::Black ? 2 : 8;
    bool found = false;
    for (int file = 1; file <= Position::kFiles; ++file) {
        for (int rank = 1; rank <= Position::kRanks; ++rank) {
            const Piece piece = pos.pieceAt(file, rank);
            if (piece == Piece::None || pieceSide(piece) != learner) continue;
            const PieceKind kind = pieceKind(piece);
            if (kind != PieceKind::Rook && kind != PieceKind::Dragon) continue;
            if (file == homeFile) return false;
            found = true;
        }
    }
    return found;
}

/// 学習者の玉が最初のマスから動いたか（囲いに玉を入れ始めたところ）
bool learnerKingLeftHome(const Position& pos, Turn learner)
{
    const Piece king = makePiece(learner, PieceKind::King);
    if (pos.pieceAt(BoardSquare{5, learner == Turn::Black ? Position::kRanks : 1}) == king) return false;
    return pos.countOnBoard(king) > 0;
}

/**
 * @brief 1 つのコースの局面を、レッスンの本筋と局面ノードの分岐（正解手・相手の応手）でたどって集める
 *
 * 局面ごとに、開始局面からの手数（浅いほう）・学習者がコースの手を指した後か・コースに続きの手があるかを持つ。
 * 分岐の局面にも実際の手数が付くので、浅い局面を深い局面と取り違えない。
 */
class CourseWalker
{
public:
    struct Visit {
        Position position;
        int ply = 0;
        bool committed = false;      ///< 学習者がコースの手を 1 手以上指した後か
        Turn learner = Turn::Black;
        bool hasContinuation = false;
    };

    explicit CourseWalker(const JosekiCourse& course) : m_course(course) {}

    void walk()
    {
        for (const JosekiLesson& lesson : m_course.lessons) walkMainLine(lesson);
        while (!m_queue.isEmpty()) followBranches(m_queue.takeFirst());
    }

    const QHash<QString, Visit>& visits() const { return m_visits; }

private:
    void walkMainLine(const JosekiLesson& lesson)
    {
        const auto start = Position::fromSfen(lesson.startSfen);
        if (!start) return;
        Position pos = *start;
        int ply = qMax(0, extractSfenMoveNumber(lesson.startSfen) - 1);
        bool committed = false;
        for (qsizetype i = 0;; ++i) {
            const bool continues = i < lesson.mainLine.size();
            visit(pos, ply, committed, lesson.learnerSide, continues);
            if (!continues) break;
            const auto move = UsiMove::parse(lesson.mainLine.at(i));
            const bool byLearner = pos.sideToMove() == lesson.learnerSide;
            if (!move || !EngineMoveValidator::applyIfLegal(pos, *move)) break;
            committed = committed || byLearner;
            ++ply;
        }
    }

    void followBranches(const QString& key)
    {
        const auto node = m_course.positions.constFind(key);
        if (node == m_course.positions.constEnd()) return;
        const Visit from = m_visits.value(key);
        bool hasMoves = false;
        for (const JosekiAcceptedMove& accepted : node->acceptedMoves) hasMoves = follow(from, accepted.move) || hasMoves;
        for (const JosekiOpponentReply& reply : node->opponentReplies) hasMoves = follow(from, reply.move) || hasMoves;
        if (hasMoves) m_visits[key].hasContinuation = true;
    }

    bool follow(const Visit& from, const QString& moveText)
    {
        const auto move = UsiMove::parse(moveText);
        Position next = from.position;
        if (!move || !EngineMoveValidator::applyIfLegal(next, *move)) return false;
        const bool byLearner = from.position.sideToMove() == from.learner;
        visit(next, from.ply + 1, from.committed || byLearner, from.learner, false);
        return true;
    }

    /// 初めての局面か、学習者の手の後になった・浅くなった局面なら覚えて、分岐をたどり直す
    void visit(const Position& pos, int ply, bool committed, Turn learner, bool continues)
    {
        const QString key = pos.positionKey();
        const auto it = m_visits.find(key);
        if (it == m_visits.end()) {
            m_visits.insert(key, Visit{pos, ply, committed, learner, continues});
            m_queue.append(key);
            return;
        }
        it->hasContinuation = it->hasContinuation || continues;
        if ((committed && !it->committed) || (committed == it->committed && ply < it->ply)) {
            it->ply = ply;
            it->committed = committed;
            m_queue.append(key);
        }
    }

    const JosekiCourse& m_course;
    QHash<QString, Visit> m_visits;
    QList<QString> m_queue;
};

} // namespace

QString JosekiOpeningDetector::CourseInfo::translate(const QString& key, const QString& localeCode) const
{
    auto lookup = [this, &key](const QString& lang) -> QString {
        const auto it = translations.constFind(lang);
        if (it == translations.constEnd()) return {};
        const auto tit = it->constFind(key);
        return tit == it->constEnd() ? QString() : *tit;
    };
    if (!localeCode.isEmpty()) {
        const QString exact = lookup(localeCode);
        if (!exact.isEmpty()) return exact;
    }
    if (localeCode != QLatin1String("ja")) {
        const QString en = lookup(QStringLiteral("en"));
        if (!en.isEmpty()) return en;
    }
    const QString ja = lookup(QStringLiteral("ja"));
    if (!ja.isEmpty()) return ja;
    for (auto it = translations.constBegin(); it != translations.constEnd(); ++it) {
        const auto tit = it->constFind(key);
        if (tit != it->constEnd() && !tit->isEmpty()) return *tit;
    }
    return {};
}

QString JosekiOpeningDetector::flipNormalizedPositionKey(const QString& sfenOrKey)
{
    const QString norm = SfenUtils::normalizeSfenKey(sfenOrKey);
    const QStringList parts = norm.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() < 3) return {};

    const QString flippedBoard = flipBoardField(parts.at(0));
    if (flippedBoard.isEmpty()) return {};
    const QString flippedTurn = (parts.at(1) == QLatin1String("b"))
        ? QStringLiteral("w")
        : QStringLiteral("b");
    const QString flippedHand = flipHandField(parts.at(2));
    return SfenUtils::normalizeSfenKey(
        QStringLiteral("%1 %2 %3").arg(flippedBoard, flippedTurn, flippedHand));
}

void JosekiOpeningDetector::buildFromCatalog(const JosekiCourseCatalog& catalog)
{
    buildFromCourses(catalog.courses());
}

void JosekiOpeningDetector::buildFromCourses(const QList<JosekiCourse>& courses)
{
    m_courses.clear();
    m_index.clear();
    m_courses.reserve(courses.size());

    for (const JosekiCourse& c : courses) {
        if (!c.openingDetection) continue;
        CourseInfo info;
        info.storageId = c.storageId;
        info.titleKey = c.titleKey;
        info.category = c.category;
        info.translations = c.translations;
        m_courses.append(std::move(info));
        indexCourse(static_cast<int>(m_courses.size()) - 1, c);
    }
}

void JosekiOpeningDetector::indexCourse(int courseIndex, const JosekiCourse& course)
{
    CourseWalker walker(course);
    walker.walk();
    const bool castle = course.category == JosekiCourseCategory::Castle;

    QSet<QString> goalKeys;
    for (const JosekiLesson& lesson : course.lessons) goalKeys.unite(lesson.goalPositionKeys);

    const auto& visits = walker.visits();
    for (auto it = visits.constBegin(); it != visits.constEnd(); ++it) {
        const CourseWalker::Visit& v = it.value();
        IndexEntry entry;
        entry.courseIndex = courseIndex;
        entry.coursePly = v.ply;
        entry.isGoal = goalKeys.contains(it.key());
        entry.committed = v.committed;
        entry.learnerToMove = v.position.sideToMove() == v.learner;
        entry.hasContinuation = v.hasContinuation;
        entry.transposed = course.positions.value(it.key()).transposed;
        entry.established = entry.isGoal
            || (castle ? learnerKingLeftHome(v.position, v.learner) : learnerRookLeftHomeFile(v.position, v.learner));
        entry.learner = v.learner;
        m_index[it.key()].append(entry);
        m_courses[courseIndex].shapes.insert(sideShape(it.key(), Turn::Black));
        m_courses[courseIndex].shapes.insert(sideShape(it.key(), Turn::White));
    }

    // 本筋・分岐でたどれないゴール局面も、手順を入れ替えて着いたときのために含める
    for (const JosekiLesson& lesson : course.lessons) {
        for (const QString& goal : lesson.goalPositionKeys) {
            if (visits.contains(goal) || courseContains(courseIndex, goal)) continue;
            IndexEntry entry;
            entry.courseIndex = courseIndex;
            entry.coursePly = qMax(0, extractSfenMoveNumber(lesson.startSfen) - 1)
                + static_cast<int>(lesson.mainLine.size());
            entry.isGoal = true;
            entry.committed = true;
            entry.learnerToMove = goal.section(QLatin1Char(' '), 1, 1)
                == (lesson.learnerSide == Turn::Black ? QLatin1String("b") : QLatin1String("w"));
            entry.established = true;
            entry.learner = lesson.learnerSide;
            m_index[goal].append(entry);
            m_courses[courseIndex].shapes.insert(sideShape(goal, Turn::Black));
            m_courses[courseIndex].shapes.insert(sideShape(goal, Turn::White));
        }
    }
}

bool JosekiOpeningDetector::isMatchable(const IndexEntry& entry)
{
    if (!entry.committed) return false;
    if (entry.isGoal) return true;
    // 戦法・囲いが決まる前の手順前後の局面は、ほかのコースの本来の局面と重なりやすいので、名前を決めるのに使わない
    return entry.coursePly >= kMinCoursePlyForDetection && (!entry.transposed || entry.established);
}

int JosekiOpeningDetector::indexedPositionCount() const
{
    int count = 0;
    for (auto it = m_index.constBegin(); it != m_index.constEnd(); ++it) {
        if (std::any_of(it->cbegin(), it->cend(), isMatchable)) ++count;
    }
    return count;
}

bool JosekiOpeningDetector::courseContains(int courseIndex, const QString& posKey) const
{
    const auto it = m_index.constFind(posKey);
    if (it == m_index.constEnd()) return false;
    return std::any_of(it->cbegin(), it->cend(),
                       [courseIndex](const IndexEntry& e) { return e.courseIndex == courseIndex; });
}

bool JosekiOpeningDetector::courseContainsAny(int courseIndex, const QStringList& posKeys) const
{
    return std::any_of(posKeys.cbegin(), posKeys.cend(),
                       [this, courseIndex](const QString& key) { return courseContains(courseIndex, key); });
}

bool JosekiOpeningDetector::shapeInCourse(int courseIndex, const QStringList& posKeys, Turn side) const
{
    if (posKeys.isEmpty()) return false;
    // 手番違いのキーは盤が同じなので、1 つ目だけで比べる
    return m_courses.at(courseIndex).shapes.contains(sideShape(posKeys.first(), side));
}

QHash<int, int> JosekiOpeningDetector::leftCoursePlies(const QList<QStringList>& keys, bool pairwise) const
{
    QHash<int, int> left;
    QSet<int> established;
    const qsizetype count = keys.size();
    for (qsizetype ply = 0; ply + 1 < count; ++ply) {
        for (const QString& key : keys.at(ply)) {
            const auto it = m_index.constFind(key);
            if (it == m_index.constEnd()) continue;
            for (const IndexEntry& entry : *it) {
                const int course = entry.courseIndex;
                if (entry.committed && entry.established) established.insert(course);
                if (!entry.hasContinuation || established.contains(course)) continue;
                if (courseContainsAny(course, keys.at(ply + 1))) continue;
                const bool castle = m_courses.at(course).category == JosekiCourseCategory::Castle;
                // 反転では、相手の手の後の局面はコースにない。相手の駒の並びがコースにあれば、組んだ側が指した
                // 2 手後の局面と比べる
                qsizetype after = ply + 1;
                if (pairwise && (castle || shapeInCourse(course, keys.at(ply + 1), opponent(entry.learner)))) {
                    if (ply + 2 >= count) continue;
                    if (courseContainsAny(course, keys.at(ply + 2))) continue;
                    after = ply + 2;
                }
                // 囲いは自分の駒の形なので、相手の手でコースを外れても、自分の駒の並びがコースにあれば変わらない
                if (castle) {
                    if (!pairwise && !entry.learnerToMove) continue;
                    if (shapeInCourse(course, keys.at(after), entry.learner)) continue;
                }
                left.insert(course, static_cast<int>(ply));
            }
        }
    }
    return left;
}

void JosekiOpeningDetector::considerKeys(const QStringList& posKeys, int recordPly, bool mirrored,
                                         const QHash<int, int>& leftPlies, const QString& localeCode,
                                         Result& result, BestScores& scores) const
{
    // コースごとに 1 つ（手番違いのキーの両方にあれば手数の深いほう）。後で手順がコースを外れたなら、その手数までの一致は使わない
    QMap<int, IndexEntry> byCourse;
    for (const QString& key : posKeys) {
        const auto it = m_index.constFind(key);
        if (it == m_index.constEnd()) continue;
        for (const IndexEntry& entry : *it) {
            if (!isMatchable(entry)) continue;
            const auto left = leftPlies.constFind(entry.courseIndex);
            if (left != leftPlies.constEnd() && recordPly <= *left) continue;
            const auto known = byCourse.constFind(entry.courseIndex);
            if (known == byCourse.constEnd() || entry.coursePly > known->coursePly) byCourse.insert(entry.courseIndex, entry);
        }
    }

    // 組んだ側・種類（戦法・囲い）ごとに分ける
    std::array<std::array<QList<IndexEntry>, 2>, 2> candidates;
    for (const IndexEntry& entry : std::as_const(byCourse)) {
        const Turn side = mirrored ? opponent(entry.learner) : entry.learner;
        const bool castle = m_courses.at(entry.courseIndex).category == JosekiCourseCategory::Castle;
        candidates[turnIndex(side)][castle ? 1 : 0].append(entry);
    }

    // 同一カテゴリ内で複数コースにまたがる曖昧な共通局面は、単一候補に絞れるかゴール到達時のみ採用
    auto pickBest = [&](const QList<IndexEntry>& list, Turn side, std::optional<Match>& target, int& bestScore) {
        if (list.isEmpty()) return;
        const IndexEntry* chosen = nullptr;
        if (list.size() == 1) {
            chosen = &list.first();
        } else {
            for (const IndexEntry& e : list) {
                if (e.isGoal && (!chosen || e.coursePly > chosen->coursePly)) chosen = &e;
            }
        }
        if (!chosen) return;

        // ゴール達成・深い手数・直一致（非反転）ほど高スコア
        const int score = (chosen->isGoal ? 10000 : 0)
            + recordPly * 20
            + chosen->coursePly * 10
            + (mirrored ? 0 : 5);
        if (score >= bestScore) {
            bestScore = score;
            const CourseInfo& info = m_courses.at(chosen->courseIndex);
            Match m;
            m.storageId = info.storageId;
            m.title = info.translate(info.titleKey, localeCode);
            m.category = info.category;
            m.matchedPly = recordPly;
            m.isGoal = chosen->isGoal;
            m.mirrored = mirrored;
            m.side = side;
            target = std::move(m);
        }
    };

    for (const Turn side : {Turn::Black, Turn::White}) {
        const std::size_t s = turnIndex(side);
        pickBest(candidates[s][0], side, result.side(side).opening, scores.value[s][0]);
        pickBest(candidates[s][1], side, result.side(side).castle, scores.value[s][1]);
    }
}

JosekiOpeningDetector::Result JosekiOpeningDetector::detect(const QStringList& sfensUpToCurrent,
                                                            const QString& localeCode) const
{
    Result result;
    if (m_index.isEmpty() || sfensUpToCurrent.isEmpty()) return result;

    // 反転は、先後反転した局面（手番も反転）と、手番だけを元に戻した局面の両方で引く。平手では後手が 1 手遅れるので、
    // 両者が同じ数だけ指した局面を、手番を戻したほうのキーでコースと比べる
    QList<QStringList> directKeys;
    QList<QStringList> mirroredKeys;
    directKeys.reserve(sfensUpToCurrent.size());
    mirroredKeys.reserve(sfensUpToCurrent.size());
    for (const QString& sfen : sfensUpToCurrent) {
        const QString key = sfen.isEmpty() ? QString() : SfenUtils::normalizeSfenKey(sfen);
        const QString flipped = key.isEmpty() ? QString() : flipNormalizedPositionKey(key);
        if (key.isEmpty() || flipped.isEmpty()) {
            directKeys.append(key.isEmpty() ? QStringList() : QStringList{key});
            mirroredKeys.append(QStringList());
            continue;
        }
        directKeys.append(QStringList{key});
        mirroredKeys.append(QStringList{withSideToMove(flipped, key.section(QLatin1Char(' '), 1, 1)), flipped});
    }
    const QHash<int, int> directLeft = leftCoursePlies(directKeys, false);
    const QHash<int, int> mirroredLeft = leftCoursePlies(mirroredKeys, true);

    BestScores scores;
    for (int ply = 0; ply < directKeys.size(); ++ply) {
        considerKeys(directKeys.at(ply), ply, false, directLeft, localeCode, result, scores);
        considerKeys(mirroredKeys.at(ply), ply, true, mirroredLeft, localeCode, result, scores);
    }
    return result;
}
