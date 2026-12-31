/// @file mistakedeck.cpp
/// @brief 過去の悪手の復習帳の実装

#include "mistakedeck.h"

#include <QDir>
#include <QSqlError>
#include <QSqlQuery>
#include <algorithm>

#include "apppaths.h"
#include "privatesqlitedb.h"
#include "sfenutils.h"

namespace {

constexpr int kSchemaVersion = 1;

/// 評価値の保存の形（"cp 120"・"mate 5"・手数の分からない詰みは "mate +"・"mate -"・無ければ空）
QString scoreText(const UsiScore& score)
{
    if (score.isCp()) return QStringLiteral("cp %1").arg(score.value);
    if (!score.isMate()) return {};
    if (score.mateCountKnown && score.value != 0) return QStringLiteral("mate %1").arg(score.value);
    return score.mateWin ? QStringLiteral("mate +") : QStringLiteral("mate -");
}

UsiScore scoreFrom(const QString& text)
{
    const QString value = text.section(QLatin1Char(' '), 1);
    if (text.startsWith(QLatin1String("cp "))) return UsiScore::cp(value.toInt());
    if (!text.startsWith(QLatin1String("mate "))) return {};
    if (value.size() > 1) return UsiScore::mate(value.toInt());
    bool isNumber = false;
    const int plies = value.toInt(&isNumber);
    if (isNumber) return UsiScore::mate(plies);
    UsiScore score;
    score.kind = UsiScore::Kind::Mate;
    score.mateWin = value == QLatin1String("+");
    return score;
}

template <typename Enum>
Enum enumFrom(int value, Enum last)
{
    return value >= 0 && value <= static_cast<int>(last) ? static_cast<Enum>(value) : Enum::None;
}

QStringList moves(const QString& text)
{
    return text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

} // namespace

MistakeDeck::MistakeDeck(const QString& dataDirectory)
    : m_dataDirectory(dataDirectory)
    , m_progress(dataDirectory)
{
}

MistakeDeck::~MistakeDeck()
{
    PrivateSqliteDb::closeAndRemove(m_db);
}

bool MistakeDeck::open()
{
    if (m_db.isOpen()) return true;
    m_error.clear();
    const QString dir = m_dataDirectory.isEmpty() ? AppPaths::dataDirectory() : m_dataDirectory;
    m_db = PrivateSqliteDb::createConnection(QStringLiteral("mistake_review_"),
                                             QDir(dir).filePath(QStringLiteral("mistake_review.sqlite")));
    if (!PrivateSqliteDb::openPrivate(m_db, dir, &m_error)) {
        PrivateSqliteDb::closeAndRemove(m_db);
        return false;
    }
    PrivateSqliteDb::configureWal(m_db);
    if (!createTables()) {
        PrivateSqliteDb::closeAndRemove(m_db);
        return false;
    }
    PrivateSqliteDb::ensureSchemaVersion(m_db, kSchemaVersion);
    return true;
}

bool MistakeDeck::createTables()
{
    QSqlQuery query(m_db);
    if (query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS mistakes ("
            "  position_key TEXT PRIMARY KEY,"
            "  sfen TEXT NOT NULL,"
            "  preceding_move TEXT NOT NULL DEFAULT '',"
            "  best_move TEXT NOT NULL,"
            "  best_line TEXT NOT NULL DEFAULT '',"
            "  played_move TEXT NOT NULL,"
            "  played_line TEXT NOT NULL DEFAULT '',"
            "  quality INTEGER NOT NULL DEFAULT 0,"
            "  swing INTEGER NOT NULL DEFAULT 0,"
            "  loss REAL NOT NULL DEFAULT 0,"
            "  score_before TEXT NOT NULL DEFAULT '',"
            "  score_after TEXT NOT NULL DEFAULT '',"
            "  ply INTEGER NOT NULL DEFAULT 0,"
            "  black_name TEXT NOT NULL DEFAULT '',"
            "  white_name TEXT NOT NULL DEFAULT '',"
            "  added_at TEXT NOT NULL"
            ")")))
        return true;
    m_error = query.lastError().text();
    return false;
}

int MistakeDeck::count()
{
    if (!open()) return 0;
    QSqlQuery query(m_db);
    return query.exec(QStringLiteral("SELECT COUNT(*) FROM mistakes")) && query.next() ? query.value(0).toInt() : 0;
}

int MistakeDeck::add(const QList<MistakeQuestion>& questions)
{
    if (!open()) return -1;
    const int previous = count();
    if (!m_db.transaction()) {
        m_error = m_db.lastError().text();
        return -1;
    }
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "INSERT INTO mistakes (position_key, sfen, preceding_move, best_move, best_line, played_move, played_line,"
        "  quality, swing, loss, score_before, score_after, ply, black_name, white_name, added_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(position_key) DO UPDATE SET "
        "  sfen = excluded.sfen, preceding_move = excluded.preceding_move, best_move = excluded.best_move,"
        "  best_line = excluded.best_line, played_move = excluded.played_move, played_line = excluded.played_line,"
        "  quality = excluded.quality, swing = excluded.swing, loss = excluded.loss,"
        "  score_before = excluded.score_before, score_after = excluded.score_after, ply = excluded.ply,"
        "  black_name = excluded.black_name, white_name = excluded.white_name"));
    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    for (const MistakeQuestion& question : questions) {
        const QVariant values[] = {
            SfenUtils::normalizeSfenKey(question.sfen), question.sfen, question.precedingMove, question.bestMove,
            question.bestLine.join(QLatin1Char(' ')), question.playedMove,
            question.playedLine.join(QLatin1Char(' ')), static_cast<int>(question.quality),
            static_cast<int>(question.swing), question.loss, scoreText(question.before), scoreText(question.after),
            question.ply, question.blackName, question.whiteName, now};
        for (int i = 0; i < static_cast<int>(std::size(values)); ++i) {
            // 空の QString は NULL として入るので、空の文字列に直す
            const bool isNullText = values[i].typeId() == QMetaType::QString && values[i].toString().isNull();
            query.bindValue(i, isNullText ? QVariant(QString(QLatin1String(""))) : values[i]);
        }
        if (!query.exec()) {
            m_error = query.lastError().text();
            m_db.rollback();
            return -1;
        }
    }
    if (!m_db.commit()) {
        m_error = m_db.lastError().text();
        m_db.rollback();
        return -1;
    }
    const int added = count() - previous;
    trim();
    return added;
}

bool MistakeDeck::trim()
{
    const int excess = count() - kMaxQuestions;
    if (excess <= 0) return true;
    QStringList oldest;
    {
        QSqlQuery query(m_db);
        query.prepare(QStringLiteral("SELECT position_key FROM mistakes ORDER BY added_at, rowid LIMIT ?"));
        query.addBindValue(excess);
        if (!query.exec()) {
            m_error = query.lastError().text();
            return false;
        }
        while (query.next()) oldest.append(query.value(0).toString());
    }
    return remove(oldest);
}

bool MistakeDeck::remove(const QStringList& keys)
{
    if (!open()) return false;
    // 記録は別のファイルにあり、まとめて取り消せない。先に消せば、途中で失敗しても、問題のない記録は残らない
    // （残ると、同じ局面をまた入れたときに、前の記録の続きになる）
    if (!m_progress.forgetPositions(QString::fromLatin1(kCourseId), keys)) {
        m_error = m_progress.error();
        return false;
    }
    if (!m_db.transaction()) {
        m_error = m_db.lastError().text();
        return false;
    }
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM mistakes WHERE position_key = ?"));
    for (const QString& key : keys) {
        query.bindValue(0, key);
        if (!query.exec()) {
            m_error = query.lastError().text();
            m_db.rollback();
            return false;
        }
    }
    if (!m_db.commit()) {
        m_error = m_db.lastError().text();
        m_db.rollback();
        return false;
    }
    return true;
}

QList<MistakeDeck::Entry> MistakeDeck::entries()
{
    if (!open()) return {};
    QSqlQuery query(m_db);
    if (!query.exec(QStringLiteral(
            "SELECT position_key, sfen, preceding_move, best_move, best_line, played_move, played_line, quality, swing,"
            "  loss, score_before, score_after, ply, black_name, white_name, added_at "
            "FROM mistakes ORDER BY added_at DESC, rowid DESC"))) {
        m_error = query.lastError().text();
        return {};
    }
    const auto mastery = m_progress.coursePositionMastery(QString::fromLatin1(kCourseId));
    QList<Entry> result;
    while (query.next()) {
        Entry entry;
        entry.key = query.value(0).toString();
        MistakeQuestion& question = entry.question;
        question.sfen = query.value(1).toString();
        question.precedingMove = query.value(2).toString();
        question.bestMove = query.value(3).toString();
        question.bestLine = moves(query.value(4).toString());
        question.playedMove = query.value(5).toString();
        question.playedLine = moves(query.value(6).toString());
        question.quality = enumFrom(query.value(7).toInt(), MoveJudgement::Quality::Blunder);
        question.swing = enumFrom(query.value(8).toInt(), MoveJudgement::MateSwing::AllowedMate);
        question.loss = query.value(9).toDouble();
        question.before = scoreFrom(query.value(10).toString());
        question.after = scoreFrom(query.value(11).toString());
        question.ply = query.value(12).toInt();
        question.blackName = query.value(13).toString();
        question.whiteName = query.value(14).toString();
        entry.addedAt = QDateTime::fromString(query.value(15).toString(), Qt::ISODate);
        const auto found = mastery.constFind(entry.key);
        if (found != mastery.constEnd()) {
            entry.attempts = found->attempts;
            entry.nextReview = QDateTime::fromString(found->nextReviewAt, Qt::ISODate);
            entry.due = m_progress.isDue(*found);
        }
        result.append(entry);
    }
    // 復習の日が来た問題 → まだ解いていない問題 → 復習の日が先の問題
    const auto group = [](const Entry& entry) { return entry.due ? (entry.attempts > 0 ? 0 : 1) : 2; };
    std::stable_sort(result.begin(), result.end(), [&group](const Entry& a, const Entry& b) {
        if (group(a) != group(b)) return group(a) < group(b);
        return group(a) != 1 && a.nextReview < b.nextReview;
    });
    return result;
}
