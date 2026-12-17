/// @file tsumeevaluationcache.cpp
/// @brief 詰将棋の解析結果キャッシュの実装

#include "tsumeevaluationcache.h"

#include "apppaths.h"
#include "tsumecollection.h"
#include "tsumesqlitedb.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlQuery>

namespace {
constexpr int kSchemaVersion = 1;
constexpr int kTouchFlushThreshold = 64;
constexpr int kTouchFlushDelayMs = 2000;
constexpr int kPruneIntervalWrites = 64;
/// キャッシュから読む詰みの手数の上限（既知の最長の詰将棋 1525手より十分長い。データベースの行は
/// ファイルを書ける者なら変えられるので、2147483647 手のような値を、手数として使わない）
constexpr int kMaxCachedMatePlies = 9999;
/// SQLite のバインド変数上限（999）に余裕を持たせた IN 句チャンクサイズ
constexpr qsizetype kBatchChunkSize = 400;

std::optional<TsumeEvaluation> parseCachedRow(int status, int plies, const QByteArray& pvBytes)
{
    if (status != 1 && status != 2) return std::nullopt;
    TsumeEvaluation result;
    result.status = status == 1 ? TsumeEvaluation::Status::Mate : TsumeEvaluation::Status::NoMate;
    result.plies = plies;
    constexpr qsizetype kMaxPvJsonBytes = 65536;
    if (pvBytes.size() > kMaxPvJsonBytes) return std::nullopt;
    const QJsonArray pvMoves = QJsonDocument::fromJson(pvBytes).array();
    if (pvMoves.size() > kMaxCachedMatePlies) return std::nullopt;
    result.pv.reserve(pvMoves.size());
    for (const auto& move : pvMoves) result.pv.append(move.toString());
    if (result.status == TsumeEvaluation::Status::Mate
        && (result.plies < 1 || result.plies > kMaxCachedMatePlies || result.plies % 2 != 1)) {
        return std::nullopt;
    }
    if (result.status == TsumeEvaluation::Status::Mate && !result.pv.isEmpty()) {
        result.bestMove = result.pv.first();
    }
    return result;
}
} // namespace

TsumeEvaluationCache::TsumeEvaluationCache(const QString& cacheDirectory, QObject* parent)
    : QObject(parent)
    , m_cacheDirectory(cacheDirectory.isEmpty() ? AppPaths::cacheDirectory() : cacheDirectory)
{
    m_db = TsumeSqliteDb::createConnection(QStringLiteral("tsume-cache-"),
                                           m_cacheDirectory + QStringLiteral("/tsume_cache.sqlite"));
    m_flushTimer.setSingleShot(true);
    connect(&m_flushTimer, &QTimer::timeout, this, &TsumeEvaluationCache::onFlushTimer);
}

TsumeEvaluationCache::~TsumeEvaluationCache()
{
    m_flushTimer.stop();
    flushPendingTouches();
    TsumeSqliteDb::closeAndRemove(m_db);
}

bool TsumeEvaluationCache::open()
{
    if (!TsumeSqliteDb::openPrivate(m_db, m_cacheDirectory)) return false;
    QSqlQuery query(m_db);
    query.exec(QStringLiteral("PRAGMA page_size=4096"));
    query.exec(QStringLiteral("PRAGMA auto_vacuum=INCREMENTAL"));
    query.exec(QStringLiteral("PRAGMA max_page_count=16384")); // 64 MiB（履歴は制限しない）
    TsumeSqliteDb::configureWal(m_db);
    if (!query.exec(QStringLiteral(
            "CREATE TABLE IF NOT EXISTS evaluations ("
            "position TEXT, engine TEXT, status INTEGER, plies INTEGER, pv TEXT, used INTEGER, "
            "PRIMARY KEY(position,engine))"))) {
        m_db.close(); // キャッシュ障害は履歴保存・対局を妨げない
        return false;
    }
    query.exec(QStringLiteral("CREATE INDEX IF NOT EXISTS evaluation_age ON evaluations(used)"));
    TsumeSqliteDb::ensureSchemaVersion(m_db, kSchemaVersion);
    m_writesSincePrune = 0;
    return true;
}

QString TsumeEvaluationCache::compositeKey(const QString& id, const QString& engine)
{
    return engine + QLatin1Char('\n') + id;
}

void TsumeEvaluationCache::setVerifiedCollection(const QByteArray& contents, const TsumeCollection::Result& parsed)
{
    m_certified.clear();
    m_bypassCertified.clear();
    m_validated.clear();
    const int plies = TsumeCollection::verifiedMateLength(contents, parsed);
    if (plies == 0) return;
    for (qsizetype i = 0; i < parsed.problems.size(); ++i) {
        const QStringList& refMoves = parsed.problems[i].referenceMoves;
        TsumeEvaluation eval(TsumeEvaluation::Status::Mate, plies, refMoves, {});
        if (!refMoves.isEmpty()) eval.bestMove = refMoves.first();
        m_certified.insert(parsed.positionIds[i], std::move(eval));
    }
}

std::optional<TsumeEvaluation> TsumeEvaluationCache::validatedCached(const QString& id, const QString& engine,
                                                                     bool requireLine)
{
    const QString key = compositeKey(id, engine);
    const auto usable = [requireLine](const TsumeEvaluation& result) {
        return !requireLine || result.status != TsumeEvaluation::Status::Mate
               || result.pv.size() == result.plies;
    };
    if (const auto* verified = m_validated.object(key); verified && usable(*verified)) return *verified;

    std::optional<TsumeEvaluation> result;
    const auto certified = m_certified.constFind(id);
    if (certified != m_certified.cend() && !m_bypassCertified.contains(key)) {
        result = *certified;
    } else {
        result = cached(id, engine);
    }
    if (!result || !usable(*result)) return std::nullopt;
    if (result->status == TsumeEvaluation::Status::Mate && !result->pv.isEmpty()
        && (result->pv.size() != result->plies
            || !TsumeCollection::validMateLine(id + QStringLiteral(" 1"), result->pv))) {
        return std::nullopt;
    }
    if (result->status == TsumeEvaluation::Status::Mate && result->bestMove.isEmpty() && !result->pv.isEmpty()) {
        result->bestMove = result->pv.first();
    }
    m_validated.insert(key, new TsumeEvaluation(*result));
    return result;
}

QHash<QString, TsumeEvaluation> TsumeEvaluationCache::validatedCachedBatch(const QStringList& ids,
                                                                           const QString& engine,
                                                                           bool requireLine)
{
    QHash<QString, TsumeEvaluation> out;
    if (ids.isEmpty()) return out;
    out.reserve(ids.size());

    const auto usable = [requireLine](const TsumeEvaluation& result) {
        return !requireLine || result.status != TsumeEvaluation::Status::Mate
               || result.pv.size() == result.plies;
    };
    const auto acceptAndStore = [&](const QString& id, const QString& key, TsumeEvaluation result) {
        if (!usable(result)) return;
        if (result.status == TsumeEvaluation::Status::Mate && !result.pv.isEmpty()
            && (result.pv.size() != result.plies
                || !TsumeCollection::validMateLine(id + QStringLiteral(" 1"), result.pv))) {
            return;
        }
        if (result.status == TsumeEvaluation::Status::Mate && result.bestMove.isEmpty() && !result.pv.isEmpty()) {
            result.bestMove = result.pv.first();
        }
        m_validated.insert(key, new TsumeEvaluation(result));
        out.insert(id, std::move(result));
    };

    QStringList dbIds;
    QSet<QString> seenDbIds;
    dbIds.reserve(ids.size());
    for (const QString& id : ids) {
        if (out.contains(id) || seenDbIds.contains(id)) continue;
        const QString key = compositeKey(id, engine);
        if (const auto* verified = m_validated.object(key); verified && usable(*verified)) {
            out.insert(id, *verified);
            continue;
        }
        const auto certified = m_certified.constFind(id);
        if (certified != m_certified.cend() && !m_bypassCertified.contains(key)) {
            acceptAndStore(id, key, *certified);
            continue;
        }
        seenDbIds.insert(id);
        dbIds.append(id);
    }

    if (dbIds.isEmpty() || !m_db.isOpen()) return out;

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    for (qsizetype offset = 0; offset < dbIds.size(); offset += kBatchChunkSize) {
        const qsizetype count = qMin(kBatchChunkSize, dbIds.size() - offset);
        QStringList placeholders;
        placeholders.reserve(count);
        for (qsizetype i = 0; i < count; ++i) placeholders.append(QStringLiteral("?"));

        QSqlQuery query(m_db);
        query.prepare(QStringLiteral("SELECT position,status,plies,pv FROM evaluations WHERE engine=? AND position IN (")
                      + placeholders.join(QLatin1Char(',')) + QLatin1Char(')'));
        query.addBindValue(engine);
        for (qsizetype i = 0; i < count; ++i) query.addBindValue(dbIds.at(offset + i));
        if (!query.exec()) continue;

        while (query.next()) {
            const QString id = query.value(0).toString();
            auto parsed = parseCachedRow(query.value(1).toInt(), query.value(2).toInt(), query.value(3).toByteArray());
            if (!parsed) continue;
            recordTouch(id, engine, nowMs);
            acceptAndStore(id, compositeKey(id, engine), std::move(*parsed));
        }
    }
    return out;
}

std::optional<TsumeEvaluation> TsumeEvaluationCache::cached(const QString& id, const QString& engine)
{
    if (!m_db.isOpen()) return std::nullopt;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("SELECT status,plies,pv FROM evaluations WHERE position=? AND engine=?"));
    query.addBindValue(id);
    query.addBindValue(engine);
    if (!query.exec() || !query.next()) return std::nullopt;

    auto result = parseCachedRow(query.value(0).toInt(), query.value(1).toInt(), query.value(2).toByteArray());
    query.finish();
    if (!result) return std::nullopt;

    recordTouch(id, engine, QDateTime::currentMSecsSinceEpoch());
    return result;
}

void TsumeEvaluationCache::recordTouch(const QString& id, const QString& engine, qint64 timestampMs)
{
    m_pendingTouches.insert({id, engine}, timestampMs);
    if (m_pendingTouches.size() >= kTouchFlushThreshold) {
        flushPendingTouches();
    } else if (!m_flushTimer.isActive()) {
        m_flushTimer.start(kTouchFlushDelayMs);
    }
}

void TsumeEvaluationCache::onFlushTimer()
{
    flushPendingTouches();
}

void TsumeEvaluationCache::flushPendingTouches()
{
    m_flushTimer.stop();
    if (m_pendingTouches.isEmpty() || !m_db.isOpen()) {
        m_pendingTouches.clear();
        return;
    }
    const auto touches = std::exchange(m_pendingTouches, {});
    const bool inTx = m_db.transaction();
    QSqlQuery touch(m_db);
    if (touch.prepare(QStringLiteral("UPDATE evaluations SET used=? WHERE position=? AND engine=?"))) {
        for (auto it = touches.cbegin(); it != touches.cend(); ++it) {
            touch.bindValue(0, it.value());
            touch.bindValue(1, it.key().first);
            touch.bindValue(2, it.key().second);
            touch.exec();
        }
    }
    if (inTx) m_db.commit();
}

void TsumeEvaluationCache::pruneCache()
{
    if (!m_db.isOpen()) return;
    flushPendingTouches();
    const bool inTx = m_db.transaction();
    QSqlQuery query(m_db);
    query.exec(QStringLiteral(
        "DELETE FROM evaluations WHERE rowid IN "
        "(SELECT rowid FROM evaluations ORDER BY used DESC LIMIT -1 OFFSET 10000)"));
    bool needVacuum = false;
    if (query.exec(QStringLiteral("PRAGMA page_count")) && query.next() && query.value(0).toInt() > 14000) {
        query.finish();
        query.exec(QStringLiteral(
            "DELETE FROM evaluations WHERE rowid IN "
            "(SELECT rowid FROM evaluations ORDER BY used LIMIT 2500)"));
        needVacuum = true;
    }
    query.finish();
    if (inTx) m_db.commit();
    if (needVacuum) {
        QSqlQuery vac(m_db);
        vac.exec(QStringLiteral("PRAGMA incremental_vacuum"));
    }
}

void TsumeEvaluationCache::cache(const QString& id, const QString& engine, const TsumeEvaluation& result)
{
    if (!m_db.isOpen() || result.status == TsumeEvaluation::Status::Unknown) return;
    const QString key = compositeKey(id, engine);
    m_validated.remove(key);
    m_pendingTouches.remove({id, engine});

    QSqlQuery query(m_db);
    query.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO evaluations(position,engine,status,plies,pv,used) VALUES(?,?,?,?,?,?)"));
    query.addBindValue(id);
    query.addBindValue(engine);
    query.addBindValue(result.status == TsumeEvaluation::Status::Mate ? 1 : 2);
    query.addBindValue(result.plies);
    query.addBindValue(QString::fromUtf8(
        QJsonDocument(QJsonArray::fromStringList(result.pv)).toJson(QJsonDocument::Compact)));
    query.addBindValue(QDateTime::currentMSecsSinceEpoch());
    query.exec(); // 満杯・読取専用などでも解析結果自体は利用できる

    // 初回書き込みおよび一定件数ごとにのみ整理（毎回の前後 2 重スキャンを廃止）
    ++m_writesSincePrune;
    if (m_writesSincePrune == 1 || m_writesSincePrune >= kPruneIntervalWrites) {
        pruneCache();
        if (m_writesSincePrune >= kPruneIntervalWrites) m_writesSincePrune = 1;
    }
}

void TsumeEvaluationCache::removeCached(const QString& id, const QString& engine)
{
    const QString key = compositeKey(id, engine);
    m_validated.remove(key);
    m_bypassCertified.insert(key); // 「再判定」では同梱の検証結果も使わず探索する
    m_pendingTouches.remove({id, engine});
    if (!m_db.isOpen()) return;
    QSqlQuery query(m_db);
    query.prepare(QStringLiteral("DELETE FROM evaluations WHERE position=? AND engine=?"));
    query.addBindValue(id);
    query.addBindValue(engine);
    query.exec();
}

void TsumeEvaluationCache::removeCachedBatch(const QStringList& ids, const QString& engine)
{
    if (ids.isEmpty()) return;
    for (const QString& id : ids) {
        const QString key = compositeKey(id, engine);
        m_validated.remove(key);
        m_bypassCertified.insert(key);
        m_pendingTouches.remove({id, engine});
    }
    if (!m_db.isOpen()) return;
    const bool inTx = m_db.transaction();
    QSqlQuery query(m_db);
    if (query.prepare(QStringLiteral("DELETE FROM evaluations WHERE position=? AND engine=?"))) {
        for (const QString& id : ids) {
            query.bindValue(0, id);
            query.bindValue(1, engine);
            query.exec();
        }
    }
    if (inTx) m_db.commit();
}
