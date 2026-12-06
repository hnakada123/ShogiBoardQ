/// @file tsumeanalysisservice.cpp
/// @brief 詰将棋局面判定の共有サービスの実装

#include "tsumeanalysisservice.h"

#include "position.h"
#include "tsumecollection.h"
#include "tsumeevaluationcache.h"
#include "tsumemateengineclient.h"
#include "tsumepositionops.h"
#include "tsumesolutionsearch.h"
#include "usiposition.h"
#include "version.h" // Hayanagi の HAYANAGI_VERSION

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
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
    QString absolutePath;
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
// TsumeAnalysisService::Slot
// ============================================================

TsumeAnalysisService::Slot::Slot(TsumeAnalysisService* sharedService)
    : m_sharedService(sharedService)
    , m_alive(std::make_shared<bool>(true))
{
    if (!m_sharedService) m_ownedService = std::make_unique<TsumeAnalysisService>();
}

TsumeAnalysisService::Slot::~Slot()
{
    *m_alive = false;
    cancel();
}

void TsumeAnalysisService::Slot::setSharedService(TsumeAnalysisService* sharedService)
{
    if (sharedService == m_sharedService.data() && (sharedService != nullptr || m_ownedService != nullptr)) {
        return;
    }
    cancel();
    m_sharedService = sharedService;
    if (m_sharedService) {
        if (m_ownedService) {
            m_ownedService->cancelAll();
            m_ownedService.release()->deleteLater();
        }
    } else if (!m_ownedService) {
        m_ownedService = std::make_unique<TsumeAnalysisService>();
    }
}

TsumeAnalysisService* TsumeAnalysisService::Slot::activeService() const
{
    return m_sharedService ? m_sharedService.data() : m_ownedService.get();
}

void TsumeAnalysisService::Slot::configure(const QString& enginePath, TsumeEvaluationCache* cache)
{
    cancel();
    if (TsumeAnalysisService* service = activeService()) {
        service->configure(enginePath, cache);
    }
}

void TsumeAnalysisService::Slot::evaluate(const QString& sfen, int milliseconds, bool requireLine,
                                          Callback onFinished)
{
    evaluate(sfen, milliseconds,
             requireLine ? TsumeEvaluation::DetailLevel::FullLine : TsumeEvaluation::DetailLevel::LengthOnly,
             Priority::Interactive, std::move(onFinished));
}

void TsumeAnalysisService::Slot::evaluate(const QString& sfen, int milliseconds,
                                          TsumeEvaluation::DetailLevel detailLevel,
                                          Priority priority, Callback onFinished)
{
    if (m_requestId != 0) cancel();
    TsumeAnalysisService* service = activeService();
    if (!service) return;

    const auto idHolder = std::make_shared<RequestId>(0);
    const RequestId id = service->submit(
        sfen, milliseconds, detailLevel, priority,
        [this, alive = m_alive, idHolder, cb = std::move(onFinished)](const TsumeEvaluation& result) {
            if (!*alive) return;
            if (*idHolder == 0 || m_requestId != *idHolder) return;
            m_requestId = 0;
            if (cb) cb(result);
        });
    *idHolder = id;
    m_requestId = id;
}

void TsumeAnalysisService::Slot::cancel()
{
    const RequestId id = m_requestId;
    m_requestId = 0;
    if (TsumeAnalysisService* service = activeService()) {
        if (!m_sharedService) {
            // 独立モードでは既存の cancel() 契約に従いエンジンプロセスも確実に停止する
            service->cancelAll();
        } else if (id != 0) {
            service->cancel(id);
        }
    }
}

QString TsumeAnalysisService::Slot::engineKey() const
{
    const TsumeAnalysisService* service = activeService();
    return service ? service->engineKey() : QString();
}

QString TsumeAnalysisService::Slot::enginePath() const
{
    const TsumeAnalysisService* service = activeService();
    return service ? service->enginePath() : QString();
}

// ============================================================
// TsumeAnalysisService
// ============================================================

TsumeAnalysisService::TsumeAnalysisService(QObject* parent)
    : QObject(parent)
    , m_client(new TsumeMateEngineClient(this))
    , m_search(new TsumeSolutionSearch(this))
{
    connect(m_client, &TsumeMateEngineClient::ready, this, &TsumeAnalysisService::onClientReady);
    connect(m_client, &TsumeMateEngineClient::answered, this, &TsumeAnalysisService::onClientAnswered);
    connect(m_client, &TsumeMateEngineClient::unsupported, this, &TsumeAnalysisService::onClientUnsupported);
    connect(m_client, &TsumeMateEngineClient::shortestMateUnsupported,
            this, &TsumeAnalysisService::onClientShortestMateUnsupported);
    connect(m_client, &TsumeMateEngineClient::timedOut, this, &TsumeAnalysisService::onClientTimedOut);
    connect(m_client, &TsumeMateEngineClient::errorOccurred, this, &TsumeAnalysisService::onClientError);
    connect(m_search, &TsumeSolutionSearch::finished, this, &TsumeAnalysisService::onInternalFinished);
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
    // 内蔵判定の結果は Hayanagi の版ごとに保存する。サブモジュールを更新すると版が変わり、
    // 以前の判定結果は使わない。ShogiBoardQ 側の判定方式を変えたときは末尾の版（v4）を上げる
    // （v3: 反復深化の探索と証明数探索を同時に動かす。v4: 手数の上限（31手）を外した）。
    if (enginePath.isEmpty()) {
        return QStringLiteral("hayanagi-%1-v4").arg(QLatin1String(HAYANAGI_VERSION));
    }

    const QFileInfo info(enginePath);
    const QString absPath = info.absoluteFilePath();
    if (info.exists() && info.isFile()) {
        const qint64 size = info.size();
        const qint64 mtimeMs = info.lastModified().toMSecsSinceEpoch();
        {
            const QMutexLocker lock(&keyCacheMutex());
            const auto it = keyCache().constFind(absPath);
            if (it != keyCache().cend() && it->size == size && it->mtimeMs == mtimeMs) {
                return it->engineKey;
            }
        }
        QFile file(absPath);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (file.open(QIODevice::ReadOnly)) hash.addData(&file);
        const QString key = QStringLiteral("komoring-minlength-infinite-alllegal-rootor-v1:")
            + QString::fromLatin1(hash.result().toHex()) + QLatin1Char(':') + absPath;
        {
            const QMutexLocker lock(&keyCacheMutex());
            keyCache().insert(absPath, CachedBinaryKey{absPath, size, mtimeMs, key});
        }
        return key;
    }

    QFile file(enginePath);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (file.open(QIODevice::ReadOnly)) hash.addData(&file);
    return QStringLiteral("komoring-minlength-infinite-alllegal-rootor-v1:")
        + QString::fromLatin1(hash.result().toHex()) + QLatin1Char(':') + absPath;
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

    // 確定キャッシュの確認（FirstMove / FullLine または外部エンジン時は手順付きキャッシュを要求）
    if (m_cache && !posId.isEmpty()) {
        const bool needCachedLine = (detailLevel != TsumeEvaluation::DetailLevel::LengthOnly)
            || !m_enginePath.isEmpty();
        if (auto cached = m_cache->validatedCached(posId, m_engineKey, needCachedLine)) {
            if (cached->status == TsumeEvaluation::Status::Mate
                && cached->bestMove.isEmpty() && !cached->pv.isEmpty()) {
                cached->bestMove = cached->pv.first();
            }
            enqueueDelivery(id, std::move(*cached), std::move(onFinished));
            return id;
        }
    }

    Request req;
    req.id = id;
    req.sfen = sfen;
    req.positionId = posId;
    req.milliseconds = milliseconds;
    req.detailLevel = detailLevel;
    req.priority = priority;
    req.callback = std::move(onFinished);

    // より優先度の高い要求が来たら、低優先度の進行中探索を中断して先頭へ戻す
    if (m_active && static_cast<int>(priority) > static_cast<int>(m_active->priority)) {
        Request preempted = std::move(*m_active);
        m_active.reset();
        if (!m_enginePath.isEmpty()) {
            m_externalSearching = false;
            m_client->softAbortQuery();
        } else {
            m_search->cancel();
        }
        enqueueRequest(std::move(preempted));
    }

    enqueueRequest(std::move(req));
    if (!m_active) startNext();
    return id;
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
        if (!m_enginePath.isEmpty()) {
            m_externalSearching = false;
            m_client->softAbortQuery();
        } else {
            m_search->cancel();
        }
        if (!m_queue.isEmpty()) startNext();
    }
}

void TsumeAnalysisService::cancelAll()
{
    m_deliveryTimer.stop();
    m_deliveries.clear();
    m_queue.clear();
    m_active.reset();
    m_externalSearching = false;
    m_client->shutdown();
    m_search->cancel();
}

void TsumeAnalysisService::enqueueRequest(Request request)
{
    // 同一優先度は FIFO、より高い優先度は先頭側へ挿入する
    qsizetype insertPos = m_queue.size();
    for (qsizetype i = 0; i < m_queue.size(); ++i) {
        if (static_cast<int>(request.priority) > static_cast<int>(m_queue.at(i).priority)) {
            insertPos = i;
            break;
        }
    }
    m_queue.insert(insertPos, std::move(request));
}

void TsumeAnalysisService::enqueueDelivery(RequestId id, TsumeEvaluation result, Callback callback)
{
    m_deliveries.append(PendingDelivery{id, std::move(result), std::move(callback)});
    if (!m_deliveryTimer.isActive()) m_deliveryTimer.start(0);
}

void TsumeAnalysisService::flushDeliveries()
{
    const QPointer<TsumeAnalysisService> guard(this);
    while (guard && !m_deliveries.isEmpty()) {
        PendingDelivery delivery = std::move(m_deliveries.front());
        m_deliveries.removeFirst();
        if (delivery.callback) delivery.callback(delivery.result);
    }
}

void TsumeAnalysisService::startNext()
{
    while (!m_active && !m_queue.isEmpty()) {
        Request req = std::move(m_queue.front());
        m_queue.removeFirst();

        if (!m_enginePath.isEmpty()) {
            m_active = std::move(req);
            startExternalSearch();
            return;
        }

        // 手番でない側（玉方）に王手がかかった局面は詰将棋の局面でない。内蔵の探索に渡さない
        // （Hayanagi の合法手生成は、この局面を前提にしていない）
        shogi::Position position;
        if (!position.set_sfen(req.sfen.toStdString(), true) || TsumePositionOps::isDefenderKingInCheck(position)) {
            TsumeEvaluation invalid;
            invalid.failure = TsumeEvaluation::FailureKind::InvalidPosition;
            enqueueDelivery(req.id, std::move(invalid), std::move(req.callback));
            continue;
        }

        m_active = std::move(req);
        m_search->start(position, m_active->milliseconds, m_active->detailLevel);
        return;
    }
}

void TsumeAnalysisService::startExternalSearch()
{
    if (!m_active) return;
    m_externalSearching = true;
    const auto state = m_client->state();
    if (state == TsumeMateEngineClient::State::Ready) {
        sendExternalQuery();
        return;
    }
    // タイムアウト後のソフト復旧中または起動中なら、ready 到着後にすぐ探索を開始する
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
    if (!m_active || !m_externalSearching) return;
    if (!UsiPosition::parse(m_active->sfen)) {
        // 読めない局面はエンジンに送らず非同期に完了させる
        m_externalSearching = false;
        TsumeEvaluation invalid{
            TsumeEvaluation::Status::Unknown, 0, {},
            QCoreApplication::translate("TsumeMateEngine", "詰みを調べる局面を読めません。"),
            {}, TsumeEvaluation::FailureKind::EngineError};
        Request req = std::move(*m_active);
        m_active.reset();
        enqueueDelivery(req.id, std::move(invalid), std::move(req.callback));
        if (!m_queue.isEmpty()) startNext();
        return;
    }
    // Komoring 1.1.0 は時間制限で最短化を打ち切っても既発見の PV を返す場合がある。
    // go mate infinite で探させ、制限時間までに自然に終わった MinLength の結果だけを確定扱いにする
    const int clampedMs = std::clamp(m_active->milliseconds, 1, 600000);
    const auto res = m_client->ask(m_active->sfen, clampedMs, true, true);
    if (res != TsumeMateEngineClient::AskResult::Sent) {
        failExternal(QCoreApplication::translate("TsumeMateEngine",
                                                 "判定エンジンが終了しました。実行ファイルを確認してください。"));
    }
}

void TsumeAnalysisService::onClientReady()
{
    if (!m_externalSearching || !m_active) return;
    sendExternalQuery();
}

void TsumeAnalysisService::onClientAnswered(const MateAnswer& answer, qint64 /*elapsedMs*/)
{
    if (!m_externalSearching || !m_active) return;
    m_externalSearching = false;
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
    case MateAnswer::Kind::TooLong:
    case MateAnswer::Kind::Unknown:
        result.detail = QCoreApplication::translate(
            "TsumeMateEngine", "エンジンが判定を完了できませんでした。時間を増やして再判定できます。");
        break;
    }
    finishExternal(std::move(result));
}

void TsumeAnalysisService::onClientUnsupported()
{
    if (!m_externalSearching || !m_active) return;
    m_externalSearching = false;
    finishExternal({TsumeEvaluation::Status::Unknown, 0, {},
                    QCoreApplication::translate(
                        "TsumeMateEngine",
                        "エンジンが判定を完了できませんでした。時間を増やして再判定できます。")});
}

void TsumeAnalysisService::onClientShortestMateUnsupported()
{
    if (!m_externalSearching || !m_active) return;
    failExternal(QCoreApplication::translate("TsumeMateEngine",
                                             "最短手数を確認できるKomoringHeightsを選択してください。"));
}

void TsumeAnalysisService::onClientTimedOut()
{
    if (!m_externalSearching || !m_active) return;
    // タイムアウト時はプロセスを生かしたままソフト復旧をバックグラウンドで進め、次の判定でハッシュを再利用する
    m_externalSearching = false;
    m_client->recoverAfterTimeout();
    finishExternal({TsumeEvaluation::Status::Unknown, 0, {},
                    QCoreApplication::translate(
                        "TsumeMateEngine",
                        "制限時間内に判定が完了しませんでした。不詰とは判定していません。")});
}

void TsumeAnalysisService::onClientError(const QString& message, bool duringStartup)
{
    if (!m_externalSearching || !m_active) return;
    if (duringStartup) {
        failExternal(QCoreApplication::translate("TsumeMateEngine", "判定エンジンを実行できません: %1")
                         .arg(message.isEmpty() ? m_enginePath : message));
        return;
    }
    failExternal(QCoreApplication::translate("TsumeMateEngine",
                                             "判定エンジンが終了しました。実行ファイルを確認してください。"));
}

void TsumeAnalysisService::failExternal(const QString& message)
{
    m_externalSearching = false;
    m_client->shutdown();
    finishExternal({TsumeEvaluation::Status::Unknown, 0, {}, message});
}

void TsumeAnalysisService::onInternalFinished(const TsumeEvaluation& evaluation)
{
    if (!m_active) return;
    TsumeEvaluation result = evaluation;
    if (result.status == TsumeEvaluation::Status::Mate) {
        if (result.bestMove.isEmpty() && !result.pv.isEmpty()) result.bestMove = result.pv.first();
    } else if (result.status == TsumeEvaluation::Status::NoMate) {
        result.failure = TsumeEvaluation::FailureKind::NoMate;
    } else {
        result.detail = QCoreApplication::translate(
            "TsumePositionAnalyzer",
            "内蔵判定の時間または探索の上限に達しました。判定時間を増やすか、KomoringHeightsで再判定できます。");
        result.failure = TsumeEvaluation::FailureKind::TimeoutOrLimit;
    }
    completeActive(std::move(result));
}

void TsumeAnalysisService::finishExternal(TsumeEvaluation result)
{
    if (!m_active) return;
    if (result.status == TsumeEvaluation::Status::Mate) {
        const auto check = TsumePositionOps::validateMateLine(m_active->sfen, result.pv);
        if (!check.valid) {
            result = TsumeEvaluation{
                TsumeEvaluation::Status::Unknown,
                0,
                {},
                QCoreApplication::translate(
                    "TsumePositionAnalyzer",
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
    completeActive(std::move(result));
}

void TsumeAnalysisService::completeActive(TsumeEvaluation result)
{
    if (!m_active) return;
    Request completed = std::move(*m_active);
    m_active.reset();

    if (m_cache && !completed.positionId.isEmpty()) {
        m_cache->cache(completed.positionId, m_engineKey, result);
    }

    const QPointer<TsumeAnalysisService> guard(this);
    if (completed.callback) completed.callback(result);
    if (guard && !m_active && !m_queue.isEmpty()) startNext();
}
