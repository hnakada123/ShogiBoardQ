/// @file tsumeanalysisservice.cpp
/// @brief 詰将棋局面判定の共有サービスの実装

#include "tsumeanalysisservice.h"

#include "position.h"
#include "tsumecollection.h"
#include "tsumemateengine.h"
#include "tsumepositionops.h"
#include "tsumeprogressstore.h"
#include "tsumesolutionsearch.h"
#include "version.h" // Hayanagi の HAYANAGI_VERSION

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>

#include <utility>

namespace {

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

TsumeAnalysisService::TsumeAnalysisService(QObject* parent)
    : QObject(parent)
    , m_engine(new TsumeMateEngine(this))
    , m_search(new TsumeSolutionSearch(this))
{
    connect(m_engine, &TsumeMateEngine::finished, this, &TsumeAnalysisService::onEngineFinished);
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

void TsumeAnalysisService::configure(const QString& enginePath, TsumeProgressStore* store)
{
    m_store = store;
    const QString newKey = computeEngineKey(enginePath);
    if (m_configured && enginePath == m_enginePath && newKey == m_engineKey) {
        return;
    }
    cancelAll();
    m_configured = true;
    m_enginePath = enginePath;
    m_engineKey = newKey;
    m_engine->setExecutable(enginePath);
}

TsumeAnalysisService::RequestId TsumeAnalysisService::submit(const QString& sfen, int milliseconds,
                                                             TsumeEvaluation::DetailLevel detailLevel,
                                                             Priority priority, Callback onFinished)
{
    const RequestId id = m_nextId++;
    const QString posId = TsumeCollection::positionId(sfen);

    // 確定キャッシュの確認（FirstMove / FullLine または外部エンジン時は手順付きキャッシュを要求）
    if (m_store && !posId.isEmpty()) {
        const bool needCachedLine = (detailLevel != TsumeEvaluation::DetailLevel::LengthOnly)
            || !m_enginePath.isEmpty();
        if (auto cached = m_store->validatedCached(posId, m_engineKey, needCachedLine)) {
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
        if (!m_enginePath.isEmpty()) m_engine->cancel();
        else m_search->cancel();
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
        if (!m_enginePath.isEmpty()) m_engine->cancel();
        else m_search->cancel();
        if (!m_queue.isEmpty()) startNext();
    }
}

void TsumeAnalysisService::cancelAll()
{
    m_deliveryTimer.stop();
    m_deliveries.clear();
    m_queue.clear();
    m_active.reset();
    m_engine->cancel();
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
            m_engine->search(m_active->sfen, m_active->milliseconds);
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

void TsumeAnalysisService::onEngineFinished(const TsumeEvaluation& evaluation)
{
    if (!m_active) return;
    TsumeEvaluation result = evaluation;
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

    if (m_store && !completed.positionId.isEmpty()) {
        m_store->cache(completed.positionId, m_engineKey, result);
    }

    const QPointer<TsumeAnalysisService> guard(this);
    if (completed.callback) completed.callback(result);
    if (guard && !m_active && !m_queue.isEmpty()) startNext();
}
