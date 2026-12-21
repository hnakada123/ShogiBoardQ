/// @file josekiopeningdetector.cpp
/// @brief 定跡コースの局面キー索引に基づく戦型・囲い自動判定の実装

#include "josekiopeningdetector.h"

#include "enginemovevalidator.h"
#include "josekicoursecatalog.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "usimove.h"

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

    for (int i = 0; i < courses.size(); ++i) {
        const JosekiCourse& c = courses.at(i);
        CourseInfo info;
        info.storageId = c.storageId;
        info.titleKey = c.titleKey;
        info.category = c.category;
        info.translations = c.translations;
        m_courses.append(std::move(info));
        indexCourse(i, c);
    }
}

void JosekiOpeningDetector::indexCourse(int courseIndex, const JosekiCourse& course)
{
    QHash<QString, int> deepestPly;
    QSet<QString> goalKeys;

    auto recordKey = [&deepestPly](const QString& key, int ply) {
        auto it = deepestPly.find(key);
        if (it == deepestPly.end() || ply > *it) deepestPly.insert(key, ply);
    };

    for (const JosekiLesson& lesson : course.lessons) {
        const int startPly = qMax(0, extractSfenMoveNumber(lesson.startSfen) - 1);
        for (const QString& gk : lesson.goalPositionKeys) {
            goalKeys.insert(gk);
            recordKey(gk, startPly + static_cast<int>(lesson.mainLine.size()));
        }
        auto posOpt = Position::fromSfen(lesson.startSfen);
        if (!posOpt) continue;
        Position pos = *posOpt;
        recordKey(pos.positionKey(), startPly);
        for (int i = 0; i < lesson.mainLine.size(); ++i) {
            const auto mv = UsiMove::parse(lesson.mainLine.at(i));
            if (!mv || !EngineMoveValidator::applyIfLegal(pos, *mv)) break;
            const int ply = startPly + i + 1;
            recordKey(pos.positionKey(), ply);
        }
    }

    // 分岐で到達する局面ノードも最低限の深さ付きで索引へ含める
    for (auto it = course.positions.constBegin(); it != course.positions.constEnd(); ++it) {
        if (!deepestPly.contains(it.key())) {
            deepestPly.insert(it.key(), kMinCoursePlyForDetection);
        }
    }

    for (auto it = deepestPly.constBegin(); it != deepestPly.constEnd(); ++it) {
        const bool isGoal = goalKeys.contains(it.key());
        if (!isGoal && it.value() < kMinCoursePlyForDetection) continue;
        m_index[it.key()].append(IndexEntry{courseIndex, it.value(), isGoal});
    }
}

void JosekiOpeningDetector::considerKey(const QString& posKey, int recordPly, bool mirrored,
                                        const QString& localeCode, Result& result,
                                        int& bestOpeningScore, int& bestCastleScore) const
{
    const auto it = m_index.constFind(posKey);
    if (it == m_index.constEnd() || it->isEmpty()) return;

    // 同一カテゴリ内で複数コースにまたがる曖昧な共通局面は、単一候補に絞れるかゴール到達時のみ採用
    QList<IndexEntry> openingCandidates;
    QList<IndexEntry> castleCandidates;
    for (const IndexEntry& entry : *it) {
        const CourseInfo& info = m_courses.at(entry.courseIndex);
        if (info.category == JosekiCourseCategory::Castle) castleCandidates.append(entry);
        else openingCandidates.append(entry);
    }

    auto pickBest = [&](const QList<IndexEntry>& candidates, std::optional<Match>& target, int& bestScore) {
        if (candidates.isEmpty()) return;
        const IndexEntry* chosen = nullptr;
        if (candidates.size() == 1) {
            chosen = &candidates.first();
        } else {
            for (const IndexEntry& e : candidates) {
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
            target = std::move(m);
        }
    };

    pickBest(openingCandidates, result.opening, bestOpeningScore);
    pickBest(castleCandidates, result.castle, bestCastleScore);
}

JosekiOpeningDetector::Result JosekiOpeningDetector::detect(const QStringList& sfensUpToCurrent,
                                                            const QString& localeCode) const
{
    Result result;
    if (m_index.isEmpty() || sfensUpToCurrent.isEmpty()) return result;

    int bestOpeningScore = -1;
    int bestCastleScore = -1;
    for (int ply = 0; ply < sfensUpToCurrent.size(); ++ply) {
        const QString& sfen = sfensUpToCurrent.at(ply);
        if (sfen.isEmpty()) continue;
        const QString key = SfenUtils::normalizeSfenKey(sfen);
        considerKey(key, ply, false, localeCode, result, bestOpeningScore, bestCastleScore);
        const QString flipped = flipNormalizedPositionKey(key);
        if (!flipped.isEmpty() && flipped != key) {
            considerKey(flipped, ply, true, localeCode, result, bestOpeningScore, bestCastleScore);
        }
    }
    return result;
}
