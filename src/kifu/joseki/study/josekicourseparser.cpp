/// @file josekicourseparser.cpp
/// @brief 定跡コースパック（v1）のパーサーおよび構造・合法手・到達性・翻訳検証の実装

#include "josekicourseparser.h"

#include "boundedfile.h"
#include "enginemovevalidator.h"
#include "packpathguard.h"
#include "sfenutils.h"
#include "sfenvalidator.h"
#include "shogiposition.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQueue>

#include <utility>

namespace JosekiCourseParser {

namespace {

namespace Limits = JosekiCourseLimits;

void addIssue(QList<JosekiCourseIssue>& issues, const char* code, const QString& message)
{
    issues.append({QString::fromLatin1(code), message});
}

bool isValidPlainText(const QString& text, int maxLen)
{
    if (text.size() > maxLen) return false;
    for (const QChar ch : text) {
        const ushort u = ch.unicode();
        if (u < 0x20 && ch != QLatin1Char('\n')) return false;
    }
    return true;
}

bool readStrictInt(const QJsonObject& obj, const QString& key, int minVal, int maxVal, int& out,
                   bool required, QList<JosekiCourseIssue>& issues)
{
    if (!obj.contains(key)) {
        if (required) addIssue(issues, "missing_field", QStringLiteral("Missing required field: %1").arg(key));
        return !required;
    }
    const QJsonValue v = obj.value(key);
    const int n = v.toInt(minVal - 1);
    if (!v.isDouble() || static_cast<double>(n) != v.toDouble() || n < minVal || n > maxVal) {
        addIssue(issues, "invalid_field",
                 QStringLiteral("Field \"%1\" must be an integer in [%2, %3]").arg(key).arg(minVal).arg(maxVal));
        return false;
    }
    out = n;
    return true;
}

bool readStringField(const QJsonObject& obj, const QString& key, int maxLen, bool required, QString& out,
                     QList<JosekiCourseIssue>& issues)
{
    if (!obj.contains(key) || obj.value(key).isNull()) {
        if (required) addIssue(issues, "missing_field", QStringLiteral("Missing required string: %1").arg(key));
        return !required;
    }
    if (!obj.value(key).isString()) {
        addIssue(issues, "invalid_field", QStringLiteral("Field \"%1\" must be a string").arg(key));
        return false;
    }
    const QString text = obj.value(key).toString().trimmed();
    if (required && text.isEmpty()) {
        addIssue(issues, "invalid_field", QStringLiteral("Field \"%1\" must not be empty").arg(key));
        return false;
    }
    if (!isValidPlainText(text, maxLen)) {
        addIssue(issues, "invalid_field", QStringLiteral("Field \"%1\" contains control chars or exceeds limit").arg(key));
        return false;
    }
    out = text;
    return true;
}

bool parseCourseSide(const QString& text, JosekiCourseSide& out)
{
    if (text == QLatin1String("black")) { out = JosekiCourseSide::Black; return true; }
    if (text == QLatin1String("white")) { out = JosekiCourseSide::White; return true; }
    if (text == QLatin1String("both")) { out = JosekiCourseSide::Both; return true; }
    return false;
}

bool parseTurn(const QString& text, Turn& out)
{
    if (text == QLatin1String("black")) { out = Turn::Black; return true; }
    if (text == QLatin1String("white")) { out = Turn::White; return true; }
    return false;
}

bool parseAnnotationStyle(const QString& text, JosekiAnnotationStyle& out)
{
    if (text.isEmpty() || text == QLatin1String("point")) { out = JosekiAnnotationStyle::Point; return true; }
    if (text == QLatin1String("threat")) { out = JosekiAnnotationStyle::Threat; return true; }
    if (text == QLatin1String("plan")) { out = JosekiAnnotationStyle::Plan; return true; }
    return false;
}

bool parseAnnotations(const QJsonObject& obj, QList<JosekiArrowAnnotation>& arrowsOut,
                      QList<BoardSquare>& highlightsOut, const QString& ctx, QList<JosekiCourseIssue>& issues)
{
    if (obj.contains(QStringLiteral("arrows"))) {
        const QJsonValue v = obj.value(QStringLiteral("arrows"));
        if (!v.isArray()) {
            addIssue(issues, "invalid_annotation", QStringLiteral("%1: arrows must be an array").arg(ctx));
            return false;
        }
        const QJsonArray arr = v.toArray();
        if (arr.size() > Limits::kMaxArrowsPerEntry) {
            addIssue(issues, "limit_exceeded", QStringLiteral("%1: too many arrows").arg(ctx));
            return false;
        }
        for (const QJsonValue& item : arr) {
            if (!item.isObject()) {
                addIssue(issues, "invalid_annotation", QStringLiteral("%1: arrow must be an object").arg(ctx));
                return false;
            }
            const QJsonObject ao = item.toObject();
            JosekiArrowAnnotation arrow;
            const auto toSq = UsiNotation::parseSquare(ao.value(QStringLiteral("to")).toString());
            if (!toSq) {
                addIssue(issues, "invalid_annotation", QStringLiteral("%1: invalid arrow 'to' square").arg(ctx));
                return false;
            }
            arrow.to = *toSq;
            if (ao.contains(QStringLiteral("dropPiece")) && !ao.value(QStringLiteral("dropPiece")).toString().isEmpty()) {
                const QString dp = ao.value(QStringLiteral("dropPiece")).toString();
                if (dp.size() != 1) {
                    addIssue(issues, "invalid_annotation", QStringLiteral("%1: invalid arrow dropPiece").arg(ctx));
                    return false;
                }
                arrow.dropPiece = UsiNotation::dropPieceFromChar(dp.at(0));
                if (arrow.dropPiece == Piece::None) {
                    addIssue(issues, "invalid_annotation", QStringLiteral("%1: unknown arrow dropPiece").arg(ctx));
                    return false;
                }
            } else {
                const auto fromSq = UsiNotation::parseSquare(ao.value(QStringLiteral("from")).toString());
                if (!fromSq) {
                    addIssue(issues, "invalid_annotation", QStringLiteral("%1: invalid arrow 'from' square").arg(ctx));
                    return false;
                }
                arrow.from = *fromSq;
            }
            if (!parseAnnotationStyle(ao.value(QStringLiteral("style")).toString(), arrow.style)) {
                addIssue(issues, "invalid_annotation", QStringLiteral("%1: unknown arrow style").arg(ctx));
                return false;
            }
            arrowsOut.append(arrow);
        }
    }

    if (obj.contains(QStringLiteral("highlights"))) {
        const QJsonValue v = obj.value(QStringLiteral("highlights"));
        if (!v.isArray()) {
            addIssue(issues, "invalid_annotation", QStringLiteral("%1: highlights must be an array").arg(ctx));
            return false;
        }
        const QJsonArray arr = v.toArray();
        if (arr.size() > Limits::kMaxHighlightsPerEntry) {
            addIssue(issues, "limit_exceeded", QStringLiteral("%1: too many highlights").arg(ctx));
            return false;
        }
        for (const QJsonValue& item : arr) {
            const auto sq = UsiNotation::parseSquare(item.toString());
            if (!item.isString() || !sq) {
                addIssue(issues, "invalid_annotation", QStringLiteral("%1: invalid highlight square").arg(ctx));
                return false;
            }
            highlightsOut.append(*sq);
        }
    }
    return true;
}

bool parseMetadata(const QJsonObject& root, const ParseOptions& options, JosekiCourse& course,
                   QList<JosekiCourseIssue>& issues)
{
    int schemaVer = 0;
    if (!readStrictInt(root, QStringLiteral("schemaVersion"), Limits::kSchemaVersion, Limits::kSchemaVersion,
                       schemaVer, true, issues)) {
        return false;
    }
    readStringField(root, QStringLiteral("id"), Limits::kMaxIdLength, true, course.id, issues);
    if (!course.id.isEmpty() && !isValidCourseIdentifier(course.id)) {
        addIssue(issues, "invalid_id", QStringLiteral("Invalid course id: %1").arg(course.id));
    }
    if (!options.expectedFolderId.isEmpty() && course.id != options.expectedFolderId) {
        addIssue(issues, "id_mismatch",
                 QStringLiteral("Course id \"%1\" does not match folder \"%2\"").arg(course.id, options.expectedFolderId));
    }
    QString catStr;
    if (readStringField(root, QStringLiteral("category"), 32, true, catStr, issues)) {
        if (const auto category = JosekiCourseCategories::fromId(catStr)) course.category = *category;
        else addIssue(issues, "invalid_field", QStringLiteral("Unknown category: %1").arg(catStr));
    }
    readStrictInt(root, QStringLiteral("difficulty"), 1, 3, course.difficulty, true, issues);
    QString sideStr;
    if (readStringField(root, QStringLiteral("side"), 16, true, sideStr, issues)
        && !parseCourseSide(sideStr, course.side)) {
        addIssue(issues, "invalid_field", QStringLiteral("Unknown side: %1").arg(sideStr));
    }
    readStringField(root, QStringLiteral("titleKey"), Limits::kMaxMetaFieldLength, true, course.titleKey, issues);
    readStringField(root, QStringLiteral("summaryKey"), Limits::kMaxMetaFieldLength, true, course.summaryKey, issues);
    readStringField(root, QStringLiteral("author"), Limits::kMaxMetaFieldLength, false, course.author, issues);
    readStringField(root, QStringLiteral("license"), Limits::kMaxMetaFieldLength, false, course.license, issues);

    course.openingDetection = root.value(QStringLiteral("openingDetection")).toBool(true);

    if (root.contains(QStringLiteral("tags"))) {
        const QJsonValue tv = root.value(QStringLiteral("tags"));
        if (!tv.isArray() || tv.toArray().size() > Limits::kMaxTagCount) {
            addIssue(issues, "invalid_field", QStringLiteral("tags must be an array of up to %1 strings").arg(Limits::kMaxTagCount));
        } else {
            const QJsonArray tagItems = tv.toArray();
            for (const QJsonValue& item : tagItems) {
                const QString tag = item.toString().trimmed();
                if (!item.isString() || tag.isEmpty() || !isValidPlainText(tag, Limits::kMaxTagLength)) {
                    addIssue(issues, "invalid_field", QStringLiteral("Invalid tag entry"));
                } else {
                    course.tags.append(tag);
                }
            }
        }
    }
    return issues.isEmpty();
}

void parseLessons(const QJsonObject& root, JosekiCourse& course, QList<JosekiCourseIssue>& issues)
{
    const QJsonValue lv = root.value(QStringLiteral("lessons"));
    if (!lv.isArray() || lv.toArray().isEmpty() || lv.toArray().size() > Limits::kMaxLessons) {
        addIssue(issues, "invalid_lessons",
                 QStringLiteral("lessons must be a non-empty array (max %1)").arg(Limits::kMaxLessons));
        return;
    }
    QSet<QString> seenIds;
    const QJsonArray lessonItems = lv.toArray();
    for (const QJsonValue& item : lessonItems) {
        if (!item.isObject()) {
            addIssue(issues, "invalid_lesson", QStringLiteral("Lesson entry must be an object"));
            continue;
        }
        const QJsonObject lo = item.toObject();
        JosekiLesson lesson;
        readStringField(lo, QStringLiteral("id"), Limits::kMaxIdLength, true, lesson.id, issues);
        if (!isValidCourseIdentifier(lesson.id) || seenIds.contains(lesson.id)) {
            addIssue(issues, "invalid_lesson_id", QStringLiteral("Invalid or duplicate lesson id: %1").arg(lesson.id));
        }
        seenIds.insert(lesson.id);
        readStringField(lo, QStringLiteral("titleKey"), Limits::kMaxMetaFieldLength, true, lesson.titleKey, issues);
        readStringField(lo, QStringLiteral("goalKey"), Limits::kMaxMetaFieldLength, true, lesson.goalKey, issues);
        QString sideStr;
        if (readStringField(lo, QStringLiteral("learnerSide"), 16, true, sideStr, issues)
            && !parseTurn(sideStr, lesson.learnerSide)) {
            addIssue(issues, "invalid_lesson", QStringLiteral("Invalid learnerSide in lesson %1").arg(lesson.id));
        }
        readStringField(lo, QStringLiteral("startSfen"), 256, true, lesson.startSfen, issues);
        const QJsonValue ml = lo.value(QStringLiteral("mainLine"));
        if (!ml.isArray() || ml.toArray().isEmpty() || ml.toArray().size() > Limits::kMaxMainLineLength) {
            addIssue(issues, "invalid_lesson", QStringLiteral("Invalid mainLine in lesson %1").arg(lesson.id));
        } else {
            const QJsonArray mainLineItems = ml.toArray();
            for (const QJsonValue& mv : mainLineItems) {
                const QString m = mv.toString().trimmed();
                if (!mv.isString() || !UsiMove::parse(m).has_value()) {
                    addIssue(issues, "invalid_move", QStringLiteral("Invalid USI move \"%1\" in lesson %2").arg(m, lesson.id));
                } else {
                    lesson.mainLine.append(m);
                }
            }
        }
        const QJsonValue gk = lo.value(QStringLiteral("goalPositionKeys"));
        if (!gk.isArray() || gk.toArray().isEmpty() || gk.toArray().size() > Limits::kMaxGoalPositions) {
            addIssue(issues, "invalid_lesson", QStringLiteral("Invalid goalPositionKeys in lesson %1").arg(lesson.id));
        } else {
            const QJsonArray goalItems = gk.toArray();
            for (const QJsonValue& g : goalItems) {
                const QString s = g.toString().trimmed();
                if (!g.isString() || s.isEmpty()) {
                    addIssue(issues, "invalid_lesson", QStringLiteral("Empty goalPositionKey in lesson %1").arg(lesson.id));
                } else {
                    lesson.goalPositionKeys.insert(SfenUtils::normalizeSfenKey(s));
                }
            }
        }
        lesson.maxPlies = qMin(Limits::kMaxLessonPlies, static_cast<int>(lesson.mainLine.size()) + 8);
        readStrictInt(lo, QStringLiteral("maxPlies"), 1, Limits::kMaxLessonPlies, lesson.maxPlies, false, issues);
        course.lessons.append(lesson);
    }
}

void parseAcceptedMoves(const QJsonObject& po, const QString& key, JosekiPositionNode& node,
                        QList<JosekiCourseIssue>& issues)
{
    if (!po.contains(QStringLiteral("acceptedMoves"))) return;
    const QJsonValue v = po.value(QStringLiteral("acceptedMoves"));
    if (!v.isArray() || v.toArray().size() > Limits::kMaxMovesPerNode) {
        addIssue(issues, "invalid_position", QStringLiteral("Invalid acceptedMoves at %1").arg(key));
        return;
    }
    QSet<QString> seen;
    const QJsonArray items = v.toArray();
    for (const QJsonValue& item : items) {
        if (!item.isObject()) {
            addIssue(issues, "invalid_position", QStringLiteral("acceptedMoves item must be an object at %1").arg(key));
            continue;
        }
        const QJsonObject mo = item.toObject();
        JosekiAcceptedMove am;
        readStringField(mo, QStringLiteral("move"), 16, true, am.move, issues);
        if (!UsiMove::parse(am.move).has_value() || seen.contains(am.move)) {
            addIssue(issues, "invalid_move", QStringLiteral("Invalid or duplicate acceptedMove \"%1\" at %2").arg(am.move, key));
            continue;
        }
        seen.insert(am.move);
        am.primary = mo.value(QStringLiteral("primary")).toBool(false);
        am.transposition = mo.value(QStringLiteral("transposition")).toBool(false);
        readStringField(mo, QStringLiteral("noteKey"), Limits::kMaxMetaFieldLength, false, am.noteKey, issues);
        parseAnnotations(mo, am.arrows, am.highlights, key + QLatin1Char(':') + am.move, issues);
        node.acceptedMoves.append(am);
    }
}

void parseOpponentReplies(const QJsonObject& po, const QString& key, JosekiPositionNode& node,
                          QList<JosekiCourseIssue>& issues)
{
    if (!po.contains(QStringLiteral("opponentReplies"))) return;
    const QJsonValue v = po.value(QStringLiteral("opponentReplies"));
    if (!v.isArray() || v.toArray().size() > Limits::kMaxMovesPerNode) {
        addIssue(issues, "invalid_position", QStringLiteral("Invalid opponentReplies at %1").arg(key));
        return;
    }
    QSet<QString> seen;
    const QJsonArray items = v.toArray();
    for (const QJsonValue& item : items) {
        if (!item.isObject()) {
            addIssue(issues, "invalid_position", QStringLiteral("opponentReplies item must be an object at %1").arg(key));
            continue;
        }
        const QJsonObject ro = item.toObject();
        JosekiOpponentReply rep;
        readStringField(ro, QStringLiteral("move"), 16, true, rep.move, issues);
        if (!UsiMove::parse(rep.move).has_value() || seen.contains(rep.move)) {
            addIssue(issues, "invalid_move", QStringLiteral("Invalid or duplicate opponentReply \"%1\" at %2").arg(rep.move, key));
            continue;
        }
        seen.insert(rep.move);
        readStrictInt(ro, QStringLiteral("weight"), 1, 1000, rep.weight, false, issues);
        readStringField(ro, QStringLiteral("tag"), Limits::kMaxTagLength, false, rep.tag, issues);
        readStringField(ro, QStringLiteral("noteKey"), Limits::kMaxMetaFieldLength, false, rep.noteKey, issues);
        parseAnnotations(ro, rep.arrows, rep.highlights, key + QLatin1Char(':') + rep.move, issues);
        node.opponentReplies.append(rep);
    }
}

void parseCommonMistakes(const QJsonObject& po, const QString& key, JosekiPositionNode& node,
                         QList<JosekiCourseIssue>& issues)
{
    if (!po.contains(QStringLiteral("commonMistakes"))) return;
    const QJsonValue v = po.value(QStringLiteral("commonMistakes"));
    if (!v.isArray() || v.toArray().size() > Limits::kMaxMistakesPerNode) {
        addIssue(issues, "invalid_position", QStringLiteral("Invalid commonMistakes at %1").arg(key));
        return;
    }
    QSet<QString> seen;
    const QJsonArray items = v.toArray();
    for (const QJsonValue& item : items) {
        if (!item.isObject()) {
            addIssue(issues, "invalid_position", QStringLiteral("commonMistakes item must be an object at %1").arg(key));
            continue;
        }
        const QJsonObject mo = item.toObject();
        JosekiCommonMistake cm;
        readStringField(mo, QStringLiteral("move"), 16, true, cm.move, issues);
        if (!UsiMove::parse(cm.move).has_value() || seen.contains(cm.move)) {
            addIssue(issues, "invalid_move", QStringLiteral("Invalid or duplicate commonMistake \"%1\" at %2").arg(cm.move, key));
            continue;
        }
        seen.insert(cm.move);
        readStringField(mo, QStringLiteral("reasonKey"), Limits::kMaxMetaFieldLength, true, cm.reasonKey, issues);
        if (mo.contains(QStringLiteral("refutationPv"))) {
            const QJsonValue pv = mo.value(QStringLiteral("refutationPv"));
            if (!pv.isArray() || pv.toArray().size() > Limits::kMaxRefutationLength) {
                addIssue(issues, "invalid_position", QStringLiteral("Invalid refutationPv at %1").arg(key));
            } else {
                const QJsonArray pvItems = pv.toArray();
                for (const QJsonValue& pvItem : pvItems) {
                    const QString m = pvItem.toString().trimmed();
                    if (!pvItem.isString() || !UsiMove::parse(m).has_value()) {
                        addIssue(issues, "invalid_move", QStringLiteral("Invalid refutation move \"%1\" at %2").arg(m, key));
                    } else {
                        cm.refutationPv.append(m);
                    }
                }
            }
        }
        QList<BoardSquare> unusedHighlights;
        parseAnnotations(mo, cm.arrows, unusedHighlights, key + QLatin1Char(':') + cm.move, issues);
        node.commonMistakes.append(cm);
    }
}

void parsePositions(const QJsonObject& root, JosekiCourse& course, QList<JosekiCourseIssue>& issues)
{
    const QJsonValue pv = root.value(QStringLiteral("positions"));
    if (!pv.isObject() || pv.toObject().isEmpty() || pv.toObject().size() > Limits::kMaxPositions) {
        addIssue(issues, "invalid_positions",
                 QStringLiteral("positions must be a non-empty object (max %1)").arg(Limits::kMaxPositions));
        return;
    }
    const QJsonObject posObj = pv.toObject();
    for (auto it = posObj.constBegin(); it != posObj.constEnd(); ++it) {
        const QString rawKey = it.key().trimmed();
        const QString normKey = SfenUtils::normalizeSfenKey(rawKey);
        if (!it.value().isObject() || normKey.isEmpty() || course.positions.contains(normKey)) {
            addIssue(issues, "invalid_position", QStringLiteral("Invalid or duplicate position key: %1").arg(rawKey));
            continue;
        }
        const QJsonObject po = it.value().toObject();
        JosekiPositionNode node;
        node.transposed = po.value(QStringLiteral("transposed")).toBool(false);
        readStringField(po, QStringLiteral("positionNoteKey"), Limits::kMaxMetaFieldLength, false,
                        node.positionNoteKey, issues);
        parseAcceptedMoves(po, normKey, node, issues);
        parseOpponentReplies(po, normKey, node, issues);
        parseCommonMistakes(po, normKey, node, issues);
        course.positions.insert(normKey, node);
    }
}

void validatePositionLegality(const QString& key, const JosekiPositionNode& node, QList<JosekiCourseIssue>& issues)
{
    const std::optional<Position> pos = Position::fromSfenKeyBytes(key.toUtf8());
    if (!pos) {
        addIssue(issues, "invalid_sfen", QStringLiteral("Cannot parse position key SFEN: %1").arg(key));
        return;
    }
    const EngineMoveValidator::Context ctx = EngineMoveValidator::load(*pos);
    QSet<QString> acceptedSet;
    for (const JosekiAcceptedMove& am : node.acceptedMoves) {
        const auto move = UsiMove::parse(am.move);
        if (!move || !EngineMoveValidator::isLegal(ctx, *move)) {
            addIssue(issues, "illegal_move", QStringLiteral("Illegal acceptedMove %1 at %2").arg(am.move, key));
        }
        acceptedSet.insert(am.move);
    }
    for (const JosekiOpponentReply& rep : node.opponentReplies) {
        const auto move = UsiMove::parse(rep.move);
        if (!move || !EngineMoveValidator::isLegal(ctx, *move)) {
            addIssue(issues, "illegal_move", QStringLiteral("Illegal opponentReply %1 at %2").arg(rep.move, key));
        }
    }
    for (const JosekiCommonMistake& cm : node.commonMistakes) {
        if (acceptedSet.contains(cm.move)) {
            addIssue(issues, "conflicting_move",
                     QStringLiteral("Move %1 listed in both acceptedMoves and commonMistakes at %2").arg(cm.move, key));
            continue;
        }
        Position sim = *pos;
        const auto m0 = UsiMove::parse(cm.move);
        if (!m0 || !EngineMoveValidator::applyIfLegal(sim, *m0)) {
            addIssue(issues, "illegal_move", QStringLiteral("Illegal commonMistake %1 at %2").arg(cm.move, key));
            continue;
        }
        for (const QString& pvMove : cm.refutationPv) {
            const auto pm = UsiMove::parse(pvMove);
            if (!pm || !EngineMoveValidator::applyIfLegal(sim, *pm)) {
                addIssue(issues, "illegal_refutation",
                         QStringLiteral("Illegal refutationPv move %1 after %2 at %3").arg(pvMove, cm.move, key));
                break;
            }
        }
    }
}

void validateLessonMainLine(const JosekiCourse& course, const JosekiLesson& lesson, const Position& startPos,
                            QList<JosekiCourseIssue>& issues)
{
    Position cur = startPos;
    for (const QString& moveStr : lesson.mainLine) {
        const QString curKey = cur.positionKey();
        const auto nodeIt = course.positions.constFind(curKey);
        if (nodeIt == course.positions.constEnd()) {
            addIssue(issues, "missing_position",
                     QStringLiteral("Lesson %1 mainLine position missing in positions: %2").arg(lesson.id, curKey));
        } else {
            const bool learnerTurn = (cur.sideToMove() == lesson.learnerSide);
            bool foundInNode = false;
            if (learnerTurn) {
                for (const JosekiAcceptedMove& am : nodeIt->acceptedMoves) {
                    if (am.move == moveStr) { foundInNode = true; break; }
                }
            } else {
                for (const JosekiOpponentReply& rep : nodeIt->opponentReplies) {
                    if (rep.move == moveStr) { foundInNode = true; break; }
                }
            }
            if (!foundInNode) {
                addIssue(issues, "mainline_not_in_node",
                         QStringLiteral("Lesson %1 mainLine move %2 not registered at %3").arg(lesson.id, moveStr, curKey));
            }
        }
        const auto mv = UsiMove::parse(moveStr);
        if (!mv || !EngineMoveValidator::applyIfLegal(cur, *mv)) {
            addIssue(issues, "illegal_move", QStringLiteral("Illegal mainLine move %1 in lesson %2").arg(moveStr, lesson.id));
            return;
        }
    }
    if (!lesson.goalPositionKeys.contains(cur.positionKey())) {
        addIssue(issues, "goal_mismatch",
                 QStringLiteral("Lesson %1 mainLine end position is not in goalPositionKeys: %2")
                     .arg(lesson.id, cur.positionKey()));
    }
}

void validateLessonReachability(const JosekiCourse& course, const JosekiLesson& lesson, const Position& startPos,
                                QList<JosekiCourseIssue>& issues)
{
    QHash<QString, QStringList> reverseEdges;
    QQueue<Position> queue;
    QSet<QString> visited;
    visited.insert(startPos.positionKey());
    queue.enqueue(startPos);

    while (!queue.isEmpty()) {
        const Position p = queue.dequeue();
        const QString pKey = p.positionKey();
        if (lesson.goalPositionKeys.contains(pKey)) continue;

        const auto it = course.positions.constFind(pKey);
        if (it == course.positions.constEnd()) {
            addIssue(issues, "dead_link",
                     QStringLiteral("Lesson %1 reaches unregistered non-goal position: %2").arg(lesson.id, pKey));
            continue;
        }
        const bool learnerTurn = (p.sideToMove() == lesson.learnerSide);
        QStringList nextMoves;
        if (learnerTurn) {
            for (const JosekiAcceptedMove& am : it->acceptedMoves) nextMoves.append(am.move);
        } else {
            for (const JosekiOpponentReply& rep : it->opponentReplies) nextMoves.append(rep.move);
        }
        if (nextMoves.isEmpty()) {
            addIssue(issues, "dead_link",
                     QStringLiteral("Lesson %1 has no outgoing moves for side to move at %2").arg(lesson.id, pKey));
            continue;
        }
        for (const QString& m : nextMoves) {
            Position next = p;
            const auto um = UsiMove::parse(m);
            if (!um || !EngineMoveValidator::applyIfLegal(next, *um)) continue;
            const QString nKey = next.positionKey();
            reverseEdges[nKey].append(pKey);
            if (!visited.contains(nKey)) {
                visited.insert(nKey);
                queue.enqueue(next);
            }
        }
    }

    QSet<QString> canReachGoal;
    QQueue<QString> revQueue;
    for (const QString& gk : lesson.goalPositionKeys) {
        if (visited.contains(gk)) {
            canReachGoal.insert(gk);
            revQueue.enqueue(gk);
        }
    }
    while (!revQueue.isEmpty()) {
        const QString curKey = revQueue.dequeue();
        const auto previousKeys = reverseEdges.value(curKey);
        for (const QString& prev : previousKeys) {
            if (!canReachGoal.contains(prev)) {
                canReachGoal.insert(prev);
                revQueue.enqueue(prev);
            }
        }
    }
    for (const QString& nodeKey : visited) {
        if (!canReachGoal.contains(nodeKey)) {
            addIssue(issues, "unreachable_goal",
                     QStringLiteral("Lesson %1 position cannot reach any goal: %2").arg(lesson.id, nodeKey));
        }
    }
}

void validateLessonGraph(const JosekiCourse& course, const JosekiLesson& lesson, QList<JosekiCourseIssue>& issues)
{
    const SfenValidation sv = SfenValidator::validate(lesson.startSfen);
    if (!sv.valid || !sv.position) {
        addIssue(issues, "invalid_sfen", QStringLiteral("Invalid startSfen in lesson %1").arg(lesson.id));
        return;
    }
    validateLessonMainLine(course, lesson, *sv.position, issues);
    validateLessonReachability(course, lesson, *sv.position, issues);
}

QSet<QString> collectRequiredTranslationKeys(const JosekiCourse& course)
{
    QSet<QString> keys;
    const auto add = [&keys](const QString& k) {
        if (!k.isEmpty()) keys.insert(k);
    };
    add(course.titleKey);
    add(course.summaryKey);
    for (const JosekiLesson& lesson : course.lessons) {
        add(lesson.titleKey);
        add(lesson.goalKey);
    }
    for (auto it = course.positions.constBegin(); it != course.positions.constEnd(); ++it) {
        add(it->positionNoteKey);
        for (const JosekiAcceptedMove& am : it->acceptedMoves) add(am.noteKey);
        for (const JosekiOpponentReply& rep : it->opponentReplies) add(rep.noteKey);
        for (const JosekiCommonMistake& cm : it->commonMistakes) add(cm.reasonKey);
    }
    return keys;
}

bool loadTranslations(const QString& canonicalPackDir, const ParseOptions& options, qint64& totalBytes,
                      JosekiCourse& course, QList<JosekiCourseIssue>& issues)
{
    QString canonicalI18n;
    const QString i18nPath = QDir(canonicalPackDir).filePath(QStringLiteral("i18n"));
    if (!PackPathGuard::isRegularDirWithin(i18nPath, canonicalPackDir, canonicalI18n)) {
        addIssue(issues, "missing_i18n", QStringLiteral("Missing or unsafe i18n directory"));
        return false;
    }
    const QDir i18nDir(canonicalI18n);
    const QFileInfoList entries = i18nDir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const QFileInfo& info : entries) {
        const QString fileName = info.fileName();
        if (!fileName.endsWith(QLatin1String(".json"))) continue;
        const QString lang = fileName.left(fileName.size() - 5);
        if (!PackPathGuard::isSafeRelativeName(lang)) {
            addIssue(issues, "invalid_i18n", QStringLiteral("Unsafe i18n filename: %1").arg(fileName));
            continue;
        }
        QString canonicalFile;
        qint64 fileSize = 0;
        if (!PackPathGuard::isRegularFileWithin(info.filePath(), canonicalI18n, canonicalFile,
                                                &fileSize, Limits::kMaxI18nJsonBytes)) {
            addIssue(issues, "invalid_i18n", QStringLiteral("Unsafe or oversized i18n file: %1").arg(fileName));
            continue;
        }
        totalBytes += fileSize;
        if (totalBytes > Limits::kMaxPackTotalBytes) {
            addIssue(issues, "limit_exceeded", QStringLiteral("Course pack exceeds maximum total size"));
            return false;
        }
        QByteArray bytes;
        const BoundedFile::Result res = BoundedFile::read(canonicalFile, Limits::kMaxI18nJsonBytes, bytes);
        if (res != BoundedFile::Result::Ok) {
            addIssue(issues, "invalid_i18n", BoundedFile::describe(res, canonicalFile, Limits::kMaxI18nJsonBytes));
            continue;
        }
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            addIssue(issues, "invalid_i18n", QStringLiteral("Invalid JSON in %1: %2").arg(fileName, err.errorString()));
            continue;
        }
        QHash<QString, QString> map;
        const QJsonObject obj = doc.object();
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
            if (!it.value().isString()) {
                addIssue(issues, "invalid_i18n", QStringLiteral("%1: value for \"%2\" must be string").arg(fileName, it.key()));
                continue;
            }
            const QString val = it.value().toString();
            if (!isValidPlainText(val, Limits::kMaxTranslationTextLength)) {
                addIssue(issues, "invalid_i18n", QStringLiteral("%1: invalid or oversized text for \"%2\"").arg(fileName, it.key()));
                continue;
            }
            map.insert(it.key(), val);
        }
        course.translations.insert(lang, map);
    }

    if (course.translations.isEmpty()) {
        addIssue(issues, "missing_i18n", QStringLiteral("No valid i18n JSON files found"));
        return false;
    }

    const QSet<QString> requiredKeys = collectRequiredTranslationKeys(course);
    if (options.requireAllFourLanguages) {
        const QStringList languages = requiredLanguages();
        for (const QString& lang : languages) {
            if (!course.translations.contains(lang)) {
                addIssue(issues, "missing_language", QStringLiteral("Missing required language file: i18n/%1.json").arg(lang));
                continue;
            }
            const QHash<QString, QString>& map = course.translations.value(lang);
            for (const QString& k : requiredKeys) {
                if (!map.contains(k) || map.value(k).trimmed().isEmpty()) {
                    addIssue(issues, "missing_translation",
                             QStringLiteral("Missing translation key \"%1\" in i18n/%2.json").arg(k, lang));
                }
            }
        }
    } else {
        for (const QString& k : requiredKeys) {
            if (course.translate(k).trimmed().isEmpty()) {
                addIssue(issues, "missing_translation", QStringLiteral("Missing translation key \"%1\" in all languages").arg(k));
            }
        }
    }
    return issues.isEmpty();
}

} // namespace

bool isValidCourseIdentifier(const QString& id)
{
    if (id.isEmpty() || id.size() > Limits::kMaxIdLength) return false;
    for (const QChar ch : id) {
        const ushort u = ch.unicode();
        const bool ok = (u >= 'a' && u <= 'z') || (u >= '0' && u <= '9')
            || ch == QLatin1Char('_') || ch == QLatin1Char('-');
        if (!ok) return false;
    }
    return PackPathGuard::isSafePackId(id);
}

QStringList requiredLanguages()
{
    return {QStringLiteral("ja"), QStringLiteral("en"), QStringLiteral("zh-CN"), QStringLiteral("zh-TW")};
}

ParseResult parseDirectory(const QString& packDirPath, const ParseOptions& options)
{
    ParseResult result;
    result.course.sourceKind = options.sourceKind;

    QString canonicalPack;
    if (!options.canonicalBaseDir.isEmpty()) {
        if (!PackPathGuard::isRegularDirWithin(packDirPath, options.canonicalBaseDir, canonicalPack)) {
            addIssue(result.issues, "unsafe_path", QStringLiteral("Course directory is unsafe or outside base directory"));
            return result;
        }
    } else {
        if (!PackPathGuard::isRegularDirNoSymlink(packDirPath)) {
            addIssue(result.issues, "unsafe_path", QStringLiteral("Course directory does not exist or is a symlink"));
            return result;
        }
        canonicalPack = QFileInfo(PackPathGuard::stripTrailingSlashes(packDirPath)).canonicalFilePath();
    }
    result.course.directoryPath = canonicalPack;

    QString canonicalCourseJson;
    qint64 totalBytes = 0;
    const QString courseJsonPath = QDir(canonicalPack).filePath(QStringLiteral("course.json"));
    if (!PackPathGuard::isRegularFileWithin(courseJsonPath, canonicalPack, canonicalCourseJson,
                                            &totalBytes, Limits::kMaxCourseJsonBytes)) {
        addIssue(result.issues, "missing_course_json", QStringLiteral("Missing, unsafe, or oversized course.json"));
        return result;
    }

    QByteArray jsonBytes;
    const BoundedFile::Result readRes = BoundedFile::read(canonicalCourseJson, Limits::kMaxCourseJsonBytes, jsonBytes);
    if (readRes != BoundedFile::Result::Ok) {
        addIssue(result.issues, "read_failed", BoundedFile::describe(readRes, canonicalCourseJson, Limits::kMaxCourseJsonBytes));
        return result;
    }

    QJsonParseError jsonErr{};
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &jsonErr);
    if (jsonErr.error != QJsonParseError::NoError || !doc.isObject()) {
        addIssue(result.issues, "invalid_json", QStringLiteral("Invalid JSON in course.json: %1").arg(jsonErr.errorString()));
        return result;
    }

    const QJsonObject root = doc.object();
    if (!parseMetadata(root, options, result.course, result.issues)) return result;
    parseLessons(root, result.course, result.issues);
    parsePositions(root, result.course, result.issues);
    if (!result.issues.isEmpty()) return result;

    for (auto it = result.course.positions.constBegin(); it != result.course.positions.constEnd(); ++it) {
        validatePositionLegality(it.key(), it.value(), result.issues);
    }
    for (const JosekiLesson& lesson : std::as_const(result.course.lessons)) {
        validateLessonGraph(result.course, lesson, result.issues);
    }
    loadTranslations(canonicalPack, options, totalBytes, result.course, result.issues);

    const QString folderName = QFileInfo(canonicalPack).fileName();
    result.course.storageId = (options.sourceKind == JosekiCourseSourceKind::Custom)
        ? QStringLiteral("custom:") + folderName
        : result.course.id;
    return result;
}

BatchValidationResult validateDirectoryOrCollection(const QString& dirPath, bool requireAllFourLanguages)
{
    BatchValidationResult batch;
    batch.directory = dirPath;
    if (!PackPathGuard::isRegularDirNoSymlink(dirPath)) {
        addIssue(batch.errors, "unsafe_path", QStringLiteral("Directory does not exist or is a symlink"));
        return batch;
    }
    const QString canonicalDir = QFileInfo(PackPathGuard::stripTrailingSlashes(dirPath)).canonicalFilePath();
    batch.directory = canonicalDir;

    auto makeEntry = [](const QString& targetDir, const ParseResult& parsed) {
        CourseValidationEntry entry;
        entry.id = parsed.course.id;
        entry.directory = parsed.course.directoryPath.isEmpty() ? targetDir : parsed.course.directoryPath;
        entry.valid = parsed.ok();
        entry.lessonCount = static_cast<int>(parsed.course.lessons.size());
        entry.positionCount = static_cast<int>(parsed.course.positions.size());
        entry.languages = parsed.course.translations.keys();
        entry.languages.sort();
        entry.issues = parsed.issues;
        return entry;
    };

    const QString directCourseJson = QDir(canonicalDir).filePath(QStringLiteral("course.json"));
    if (QFileInfo::exists(directCourseJson)) {
        ParseOptions opts;
        opts.requireAllFourLanguages = requireAllFourLanguages;
        opts.sourceKind = JosekiCourseSourceKind::Custom;
        const ParseResult parsed = parseDirectory(canonicalDir, opts);
        batch.courses.append(makeEntry(canonicalDir, parsed));
        batch.valid = parsed.ok();
        return batch;
    }

    const QDir parentDir(canonicalDir);
    const QFileInfoList subdirs = parentDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    if (subdirs.isEmpty()) {
        addIssue(batch.errors, "no_courses", QStringLiteral("No course directories found in %1").arg(canonicalDir));
        return batch;
    }

    bool allValid = true;
    for (const QFileInfo& sub : subdirs) {
        ParseOptions opts;
        opts.canonicalBaseDir = canonicalDir;
        opts.requireAllFourLanguages = requireAllFourLanguages;
        opts.sourceKind = requireAllFourLanguages ? JosekiCourseSourceKind::Bundled : JosekiCourseSourceKind::Custom;
        if (requireAllFourLanguages) opts.expectedFolderId = sub.fileName();
        const ParseResult parsed = parseDirectory(sub.filePath(), opts);
        if (!parsed.ok()) allValid = false;
        batch.courses.append(makeEntry(sub.filePath(), parsed));
    }
    batch.valid = allValid && batch.errors.isEmpty();
    return batch;
}

QJsonObject validationToJson(const BatchValidationResult& result)
{
    auto issuesToJson = [](const QList<JosekiCourseIssue>& list) {
        QJsonArray arr;
        for (const JosekiCourseIssue& issue : list) {
            QJsonObject io;
            io[QStringLiteral("code")] = issue.code;
            io[QStringLiteral("message")] = issue.message;
            arr.append(io);
        }
        return arr;
    };

    int validCount = 0;
    int invalidCount = 0;
    QJsonArray coursesArr;
    for (const CourseValidationEntry& c : result.courses) {
        if (c.valid) ++validCount;
        else ++invalidCount;
        QJsonObject co;
        co[QStringLiteral("id")] = c.id;
        co[QStringLiteral("directory")] = c.directory;
        co[QStringLiteral("valid")] = c.valid;
        co[QStringLiteral("lesson_count")] = c.lessonCount;
        co[QStringLiteral("position_count")] = c.positionCount;
        co[QStringLiteral("languages")] = QJsonArray::fromStringList(c.languages);
        co[QStringLiteral("issues")] = issuesToJson(c.issues);
        coursesArr.append(co);
    }

    QJsonObject obj;
    obj[QStringLiteral("ok")] = true;
    obj[QStringLiteral("valid")] = result.valid;
    obj[QStringLiteral("directory")] = result.directory;
    obj[QStringLiteral("course_count")] = static_cast<int>(result.courses.size());
    obj[QStringLiteral("valid_count")] = validCount;
    obj[QStringLiteral("invalid_count")] = invalidCount;
    obj[QStringLiteral("courses")] = coursesArr;
    obj[QStringLiteral("errors")] = issuesToJson(result.errors);
    return obj;
}

} // namespace JosekiCourseParser
