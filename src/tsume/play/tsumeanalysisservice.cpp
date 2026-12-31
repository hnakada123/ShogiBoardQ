/// @file tsumeanalysisservice.cpp
/// @brief 詰将棋局面判定・玉方応手探索の共有サービスの実装

#include "tsumeanalysisservice.h"

#include "boundedfile.h"
#include "position.h"
#include "tsumecollection.h"
#include "tsumedefensesearch.h"
#include "tsumeevaluationcache.h"
#include "tsumemateengineclient.h"
#include "tsumepositionops.h"
#include "tsumesolutionsearch.h"
#include "usiposition.h"
#include "version.h" // Shidare の SHIDARE_VERSION

#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <utility>

namespace {

/// 起動から readyok まで。大きなハッシュの確保に時間がかかるエンジンがある
constexpr int kExternalInitTimeoutMs = 15000;
/// タイムアウト後にプロセスを生かしたまま stop 応答を待つ上限（ms）
constexpr int kExternalSoftStopTimeoutMs = 3000;

struct CachedBinaryKey {
    qint64 size = -1;
    qint64 mtimeMs = 0;
    QString engineKey;
};

QMutex& keyCacheMutex()
{
    static QMutex mutex;
    return mutex;
}

QHash<QString, CachedBinaryKey>& keyCache()
{
    static QHash<QString, CachedBinaryKey> cache;
    return cache;
}

} // namespace

// ============================================================
// TsumeAnalysisService
// ============================================================

TsumeAnalysisService::TsumeAnalysisService(QObject* parent)
    : QObject(parent)
    , m_client(new TsumeMateEngineClient(this))
    , m_search(new TsumeSolutionSearch(this))
    , m_defense(new TsumeDefenseSearch(this))
{
    connect(m_client, &TsumeMateEngineClient::ready, this, &TsumeAnalysisService::onClientReady);
    connect(m_client, &TsumeMateEngineClient::answered, this, &TsumeAnalysisService::onClientAnswered);
    connect(m_client, &TsumeMateEngineClient::unsupported, this, &TsumeAnalysisService::onClientUnsupported);
    connect(m_client, &TsumeMateEngineClient::shortestMateUnsupported,
            this, &TsumeAnalysisService::onClientShortestMateUnsupported);
    connect(m_client, &TsumeMateEngineClient::timedOut, this, &TsumeAnalysisService::onClientTimedOut);
    connect(m_client, &TsumeMateEngineClient::errorOccurred, this, &TsumeAnalysisService::onClientError);
    connect(m_search, &TsumeSolutionSearch::finished, this, &TsumeAnalysisService::onInternalFinished);
    connect(m_defense, &TsumeDefenseSearch::finished, this, &TsumeAnalysisService::onDefenseFinished);
    m_deliveryTimer.setSingleShot(true);
    connect(&m_deliveryTimer, &QTimer::timeout, this, &TsumeAnalysisService::flushDeliveries);
    configure({}, nullptr);
}

TsumeAnalysisService::~TsumeAnalysisService()
{
    cancelAll();
}

QString TsumeAnalysisService::computeEngineKey(const QString& enginePath)
{
    if (enginePath.isEmpty()) {
        return QStringLiteral("shidare-%1-v1").arg(QLatin1String(SHIDARE_VERSION));
    }

    constexpr qint64 kMaxHashedBinaryBytes = 256LL * 1024 * 1024;
    const QFileInfo info(enginePath);
    const QString absPath = info.absoluteFilePath();
    if (!absPath.contains(QChar(u'\0')) && info.exists() && info.isFile()) {
        const qint64 size = info.size();
        const qint64 mtimeMs = info.lastModified().toMSecsSinceEpoch();
        if (size >= 0 && size <= kMaxHashedBinaryBytes) {
            {
                const QMutexLocker lock(&keyCacheMutex());
                const auto it = keyCache().constFind(absPath);
                if (it != keyCache().cend() && it->size == size && it->mtimeMs == mtimeMs) {
                    return it->engineKey;
                }
            }
            if (const std::optional<QByteArray> digest = BoundedFile::sha256Hex(absPath, kMaxHashedBinaryBytes)) {
                const QString key = QStringLiteral("komoring-minlength-infinite-alllegal-rootor-v1:")
                    + QString::fromLatin1(*digest) + QLatin1Char(':') + absPath;
                {
                    const QMutexLocker lock(&keyCacheMutex());
                    keyCache().insert(absPath, CachedBinaryKey{size, mtimeMs, key});
                }
                return key;
            }
        }
    }

    return QStringLiteral("komoring-minlength-infinite-alllegal-rootor-v1::") + absPath;
}

void TsumeAnalysisService::configure(const QString& enginePath, TsumeEvaluationCache* cache)
{
    m_cache = cache;
    const QString newKey = computeEngineKey(enginePath);
    if (m_configured && enginePath == m_enginePath && newKey == m_engineKey) {
        return;
    }
    cancelAll();
    m_configured = true;
    m_enginePath = enginePath;
    m_engineKey = newKey;
}

TsumeAnalysisService::RequestId TsumeAnalysisService::submit(const QString& sfen, int milliseconds,
                                                             TsumeEvaluation::DetailLevel detailLevel,
                                                             Priority priority, Callback onFinished)
{
    const RequestId id = m_nextId++;
    const QString posId = TsumeCollection::positionId(sfen);

    if (m_cache && !posId.isEmpty()) {
        const bool needCachedLine = (detailLevel != TsumeEvaluation::DetailLevel::LengthOnly)
            || !m_enginePath.isEmpty();
        if (auto cached = m_cache->validatedCached(posId, m_engineKey, needCachedLine)) {
            if (cached->status == TsumeEvaluation::Status::Mate
                && cached->bestMove.isEmpty() && !cached->pv.isEmpty()) {
                cached->bestMove = cached->pv.first();
            }
            enqueueEvalDelivery(id, std::move(*cached), std::move(onFinished));
            return id;
        }
    }

    Request req{id, milliseconds, priority, EvalPayload{sfen, posId, detailLevel, std::move(onFinished)}};

    if (m_active && static_cast<int>(priority) > static_cast<int>(m_active->priority)) {
        Request preempted = std::move(*m_active);
        m_active.reset();
        stopActiveBackend();
        enqueueRequest(std::move(preempted));
    }

    enqueueRequest(std::move(req));
    if (!m_active) startNext();
    return id;
}

TsumeAnalysisService::AnalysisHandle TsumeAnalysisService::submitHandled(
    const QString& sfen, int milliseconds, TsumeEvaluation::DetailLevel detailLevel,
    Priority priority, Callback onFinished)
{
    return AnalysisHandle(this, submit(sfen, milliseconds, detailLevel, priority, std::move(onFinished)));
}

TsumeAnalysisService::RequestId TsumeAnalysisService::submitDefense(
    const shogi::Position& position, shogi::Color attacker, int remainingPlies,
    int milliseconds, Priority priority, DefenseCallback onFinished)
{
    const RequestId id = m_nextId++;
    Request req{id, milliseconds, priority, DefensePayload{position, attacker, remainingPlies, std::move(onFinished)}};

    if (m_active && static_cast<int>(priority) > static_cast<int>(m_active->priority)) {
        Request preempted = std::move(*m_active);
        m_active.reset();
        stopActiveBackend();
        enqueueRequest(std::move(preempted));
    }

    enqueueRequest(std::move(req));
    if (!m_active) startNext();
    return id;
}

TsumeAnalysisService::AnalysisHandle TsumeAnalysisService::submitDefenseHandled(
    const shogi::Position& position, shogi::Color attacker, int remainingPlies,
    int milliseconds, Priority priority, DefenseCallback onFinished)
{
    return AnalysisHandle(
        this, submitDefense(position, attacker, remainingPlies, milliseconds, priority, std::move(onFinished)));
}

void TsumeAnalysisService::stopActiveBackend()
{
    const ActiveBackend backend = std::exchange(m_activeBackend, ActiveBackend::None);
    switch (backend) {
    case ActiveBackend::None:
        break;
    case ActiveBackend::Defense:
        m_defense->cancel();
        break;
    case ActiveBackend::External:
        m_client->softAbortQuery();
        break;
    case ActiveBackend::Internal:
        m_search->cancel();
        break;
    }
}

void TsumeAnalysisService::cancel(RequestId id)
{
    if (id == 0) return;
    for (qsizetype i = m_deliveries.size() - 1; i >= 0; --i) {
        if (m_deliveries.at(i).id == id) m_deliveries.removeAt(i);
    }
    for (qsizetype i = m_queue.size() - 1; i >= 0; --i) {
        if (m_queue.at(i).id == id) m_queue.removeAt(i);
    }
    if (m_active && m_active->id == id) {
        m_active.reset();
        stopActiveBackend();
        if (!m_queue.isEmpty()) startNext();
    }
}

void TsumeAnalysisService::cancelAll()
{
    m_deliveryTimer.stop();
    m_deliveries.clear();
    m_queue.clear();
    m_active.reset();
    m_activeBackend = ActiveBackend::None;
    m_client->shutdown();
    m_search->cancel();
    m_defense->cancel();
}

void TsumeAnalysisService::enqueueRequest(Request request)
{
    qsizetype insertPos = m_queue.size();
    for (qsizetype i = 0; i < m_queue.size(); ++i) {
        if (static_cast<int>(request.priority) > static_cast<int>(m_queue.at(i).priority)) {
            insertPos = i;
            break;
        }
    }
    m_queue.insert(insertPos, std::move(request));
}

void TsumeAnalysisService::enqueueEvalDelivery(RequestId id, TsumeEvaluation result, Callback callback)
{
    m_deliveries.append(PendingDelivery{id, EvalDelivery{std::move(result), std::move(callback)}});
    if (!m_deliveryTimer.isActive()) m_deliveryTimer.start(0);
}

void TsumeAnalysisService::flushDeliveries()
{
    const QPointer<TsumeAnalysisService> guard(this);
    while (guard && !m_deliveries.isEmpty()) {
        PendingDelivery delivery = std::move(m_deliveries.front());
        m_deliveries.removeFirst();
        if (auto* eval = std::get_if<EvalDelivery>(&delivery.payload)) {
            if (eval->callback) eval->callback(eval->result);
        } else if (auto* def = std::get_if<DefenseDelivery>(&delivery.payload)) {
            if (def->callback) def->callback(def->result);
        }
    }
}

void TsumeAnalysisService::startNext()
{
    while (!m_active && !m_queue.isEmpty()) {
        Request req = std::move(m_queue.front());
        m_queue.removeFirst();

        if (std::holds_alternative<DefensePayload>(req.payload)) {
            m_active = std::move(req);
            m_activeBackend = ActiveBackend::Defense;
            const auto& def = std::get<DefensePayload>(m_active->payload);
            m_defense->start(def.position, def.attacker, def.remainingPlies, m_active->milliseconds);
            return;
        }

        if (!m_enginePath.isEmpty()) {
            m_active = std::move(req);
            startExternalSearch();
            return;
        }

        auto& eval = std::get<EvalPayload>(req.payload);
        shogi::Position position;
        if (!position.set_sfen(eval.sfen.toStdString(), true) || TsumePositionOps::isDefenderKingInCheck(position)) {
            TsumeEvaluation invalid;
            invalid.failure = TsumeEvaluation::FailureKind::InvalidPosition;
            enqueueEvalDelivery(req.id, std::move(invalid), std::move(eval.callback));
            continue;
        }

        m_active = std::move(req);
        m_activeBackend = ActiveBackend::Internal;
        const auto& activeEval = std::get<EvalPayload>(m_active->payload);
        m_search->start(position, m_active->milliseconds, activeEval.detailLevel);
        return;
    }
}

void TsumeAnalysisService::startExternalSearch()
{
    if (!m_active || !std::holds_alternative<EvalPayload>(m_active->payload)) return;
    m_activeBackend = ActiveBackend::External;
    const auto state = m_client->state();
    if (state == TsumeMateEngineClient::State::Ready) {
        sendExternalQuery();
        return;
    }
    if (state == TsumeMateEngineClient::State::Recovering
        || state == TsumeMateEngineClient::State::Starting) {
        return;
    }

    TsumeMateEngineClient::Config config;
    config.enginePath = m_enginePath;
    config.initTimeoutMs = kExternalInitTimeoutMs;
    config.requireShortestMate = true;
    config.softStopTimeoutMs = kExternalSoftStopTimeoutMs;
    m_client->start(config);
}

void TsumeAnalysisService::sendExternalQuery()
{
    if (!isExternalActive()) return;
    const auto* eval = std::get_if<EvalPayload>(&m_active->payload);
    if (!eval) return;
    if (!UsiPosition::parse(eval->sfen)) {
        m_activeBackend = ActiveBackend::None;
        TsumeEvaluation invalid{
            TsumeEvaluation::Status::Unknown, 0, {},
            QCoreApplication::translate("TsumeAnalysisService", "詰みを調べる局面を読めません。"),
            {}, TsumeEvaluation::FailureKind::EngineError};
        Request req = std::move(*m_active);
        m_active.reset();
        auto& reqEval = std::get<EvalPayload>(req.payload);
        enqueueEvalDelivery(req.id, std::move(invalid), std::move(reqEval.callback));
        if (!m_queue.isEmpty()) startNext();
        return;
    }
    const int clampedMs = std::clamp(m_active->milliseconds, 1, 600000);
    const auto res = m_client->ask(eval->sfen, clampedMs, true, true);
    if (res != TsumeMateEngineClient::AskResult::Sent) {
        failExternal(QCoreApplication::translate("TsumeAnalysisService",
                                                 "判定エンジンが終了しました。実行ファイルを確認してください。"));
    }
}

void TsumeAnalysisService::onClientReady()
{
    if (!isExternalActive()) return;
    sendExternalQuery();
}

void TsumeAnalysisService::onClientAnswered(const MateAnswer& answer, qint64 /*elapsedMs*/)
{
    if (!isExternalActive()) return;
    m_activeBackend = ActiveBackend::None;
    TsumeEvaluation result;
    switch (answer.kind) {
    case MateAnswer::Kind::Mate:
        result.status = TsumeEvaluation::Status::Mate;
        result.pv = answer.pv;
        result.plies = static_cast<int>(answer.pv.size());
        break;
    case MateAnswer::Kind::NoMate:
        result.status = TsumeEvaluation::Status::NoMate;
        break;
    case MateAnswer::Kind::Unsupported:
        result.detail = QCoreApplication::translate(
            "TsumeAnalysisService", "エンジンが判定を完了できませんでした。時間を増やして再判定できます。");
        result.failure = TsumeEvaluation::FailureKind::EngineError;
        break;
    case MateAnswer::Kind::TooLong:
    case MateAnswer::Kind::Unknown:
        result.detail = QCoreApplication::translate(
            "TsumeAnalysisService", "エンジンが判定を完了できませんでした。時間を増やして再判定できます。");
        result.failure = TsumeEvaluation::FailureKind::TimeoutOrLimit;
        break;
    }
    finishExternal(std::move(result));
}

void TsumeAnalysisService::onClientUnsupported()
{
    if (!isExternalActive()) return;
    m_activeBackend = ActiveBackend::None;
    finishExternal({TsumeEvaluation::Status::Unknown, 0, {},
                    QCoreApplication::translate(
                        "TsumeAnalysisService",
                        "エンジンが判定を完了できませんでした。時間を増やして再判定できます。")});
}

void TsumeAnalysisService::onClientShortestMateUnsupported()
{
    if (!isExternalActive()) return;
    failExternal(QCoreApplication::translate("TsumeAnalysisService",
                                             "最短手数を確認できるKomoringHeightsを選択してください。"));
}

void TsumeAnalysisService::onClientTimedOut()
{
    if (!isExternalActive()) return;
    m_activeBackend = ActiveBackend::None;
    m_client->recoverAfterTimeout();
    finishExternal({TsumeEvaluation::Status::Unknown, 0, {},
                    QCoreApplication::translate(
                        "TsumeAnalysisService",
                        "制限時間内に判定が完了しませんでした。不詰とは判定していません。"),
                    {}, TsumeEvaluation::FailureKind::TimeoutOrLimit});
}

void TsumeAnalysisService::onClientError(const QString& message, bool duringStartup)
{
    if (!isExternalActive()) return;
    if (duringStartup) {
        failExternal(QCoreApplication::translate("TsumeAnalysisService", "判定エンジンを実行できません: %1")
                         .arg(message.isEmpty() ? m_enginePath : message));
        return;
    }
    failExternal(QCoreApplication::translate("TsumeAnalysisService",
                                             "判定エンジンが終了しました。実行ファイルを確認してください。"));
}

void TsumeAnalysisService::failExternal(const QString& message)
{
    m_activeBackend = ActiveBackend::None;
    m_client->shutdown();
    finishExternal({TsumeEvaluation::Status::Unknown, 0, {}, message});
}

void TsumeAnalysisService::onInternalFinished(const TsumeEvaluation& evaluation)
{
    if (!m_active || m_activeBackend != ActiveBackend::Internal) return;
    m_activeBackend = ActiveBackend::None;
    TsumeEvaluation result = evaluation;
    if (result.status == TsumeEvaluation::Status::Mate) {
        if (result.bestMove.isEmpty() && !result.pv.isEmpty()) result.bestMove = result.pv.first();
    } else if (result.status == TsumeEvaluation::Status::NoMate) {
        result.failure = TsumeEvaluation::FailureKind::NoMate;
    } else {
        result.detail = QCoreApplication::translate(
            "TsumeAnalysisService",
            "内蔵判定の時間または探索の上限に達しました。判定時間を増やすか、KomoringHeightsで再判定できます。");
        result.failure = TsumeEvaluation::FailureKind::TimeoutOrLimit;
    }
    completeActiveEval(std::move(result));
}

void TsumeAnalysisService::onDefenseFinished(const shogi::TsumeResult& result)
{
    if (!m_active || m_activeBackend != ActiveBackend::Defense) return;
    m_activeBackend = ActiveBackend::None;
    Request completed = std::move(*m_active);
    m_active.reset();

    auto& def = std::get<DefensePayload>(completed.payload);
    const QPointer<TsumeAnalysisService> guard(this);
    if (def.callback) def.callback(result);
    if (guard && !m_active && !m_queue.isEmpty()) startNext();
}

void TsumeAnalysisService::finishExternal(TsumeEvaluation result)
{
    if (!m_active) return;
    const auto* eval = std::get_if<EvalPayload>(&m_active->payload);
    if (!eval) return;
    if (result.status == TsumeEvaluation::Status::Mate) {
        const auto check = TsumePositionOps::validateMateLine(eval->sfen, result.pv);
        if (!check.valid) {
            result = TsumeEvaluation{
                TsumeEvaluation::Status::Unknown,
                0,
                {},
                QCoreApplication::translate(
                    "TsumeAnalysisService",
                    "エンジンが返した手順を合法な詰み手順として確認できませんでした。"),
                {},
                TsumeEvaluation::FailureKind::InvalidEngineLine,
            };
        } else if (result.bestMove.isEmpty() && !result.pv.isEmpty()) {
            result.bestMove = result.pv.first();
        }
    } else if (result.status == TsumeEvaluation::Status::NoMate) {
        result.failure = TsumeEvaluation::FailureKind::NoMate;
    } else if (result.failure == TsumeEvaluation::FailureKind::None) {
        result.failure = TsumeEvaluation::FailureKind::EngineError;
    }
    completeActiveEval(std::move(result));
}

void TsumeAnalysisService::completeActiveEval(TsumeEvaluation result)
{
    if (!m_active || !std::holds_alternative<EvalPayload>(m_active->payload)) return;
    m_activeBackend = ActiveBackend::None;
    Request completed = std::move(*m_active);
    m_active.reset();

    auto& eval = std::get<EvalPayload>(completed.payload);
    if (m_cache && !eval.positionId.isEmpty()) {
        m_cache->cache(eval.positionId, m_engineKey, result);
    }

    const QPointer<TsumeAnalysisService> guard(this);
    if (eval.callback) eval.callback(result);
    if (guard && !m_active && !m_queue.isEmpty()) startNext();
}
