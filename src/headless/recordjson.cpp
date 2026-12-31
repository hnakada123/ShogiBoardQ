/// @file recordjson.cpp
/// @brief 棋譜の行の JSON の実装

#include "recordjson.h"

QJsonObject RecordJson::entry(int ply, const RecordEntry& entry)
{
    QJsonObject obj;
    obj[QStringLiteral("ply")] = ply;
    obj[QStringLiteral("text")] = entry.displayText;
    if (!entry.isTerminal() && entry.move.move.isValid()) obj[QStringLiteral("usi")] = entry.move.move.toString();
    if (const QString time = entry.time.toText(); !time.isEmpty()) obj[QStringLiteral("time")] = time;
    if (!entry.comment.isEmpty()) obj[QStringLiteral("comment")] = entry.comment;
    if (!entry.bookmark.isEmpty()) obj[QStringLiteral("bookmark")] = entry.bookmark;
    return obj;
}

QJsonArray RecordJson::moves(const RecordLine& line)
{
    QJsonArray array;
    for (qsizetype i = 0; i < line.entries.size(); ++i)
        array.append(entry(line.startPly + static_cast<int>(i), line.entries.at(i)));
    return array;
}

void RecordJson::addOpening(QJsonObject& obj, const QString& comment, const QString& bookmark)
{
    if (!comment.isEmpty()) obj[QStringLiteral("opening_comment")] = comment;
    if (!bookmark.isEmpty()) obj[QStringLiteral("opening_bookmark")] = bookmark;
}

QJsonArray RecordJson::lost(const KifuExport::Loss& loss)
{
    QJsonArray names;
    if (loss.variations) names.append(QStringLiteral("variations"));
    if (loss.times) names.append(QStringLiteral("times"));
    if (loss.comments) names.append(QStringLiteral("comments"));
    if (loss.bookmarks) names.append(QStringLiteral("bookmarks"));
    if (!loss.terminals.isEmpty()) names.append(QStringLiteral("terminals"));
    if (!loss.gameInfo.isEmpty()) names.append(QStringLiteral("game_info"));
    return names;
}
