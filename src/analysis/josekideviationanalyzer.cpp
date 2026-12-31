/// @file josekideviationanalyzer.cpp
/// @brief 定跡学習ドリルで登録外の手を指したときの Shidare 簡易解析器実装

#include "josekideviationanalyzer.h"

#include "builtinengines.h"
#include "enginemovevalidator.h"
#include "shogiposition.h"
#include "usienginesession.h"
#include "usimove.h"
#include "usiposition.h"

#include <QFileInfo>

namespace {

constexpr int kMateEquivalentCp = 30000;

QStringList extractLegalPrefix(const QString& startSfen, const QStringList& rawMoves, int maxPlies)
{
    QStringList out;
    const auto start = Position::fromSfen(startSfen);
    if (!start) return out;
    const qsizetype played = EngineMoveValidator::legalPositions(*start, rawMoves.mid(0, maxPlies)).size() - 1;
    for (qsizetype i = 0; i < played; ++i) out.append(UsiMove::fromString(rawMoves.at(i)).toString());
    return out;
}

} // namespace

JosekiDeviationAnalyzer::JosekiDeviationAnalyzer(QObject* parent)
    : QObject(parent)
    , m_session(new UsiEngineSession(this))
    , m_runner(new EngineAnalysisRunner(m_session, this))
{
    connect(m_runner, &EngineAnalysisRunner::positionStarted,
            this, &JosekiDeviationAnalyzer::onPositionStarted);
    connect(m_runner, &EngineAnalysisRunner::lineUpdated,
            this, &JosekiDeviationAnalyzer::onLineUpdated);
    connect(m_runner, &EngineAnalysisRunner::positionFinished,
            this, &JosekiDeviationAnalyzer::onPositionFinished);
    connect(m_runner, &EngineAnalysisRunner::finished,
            this, &JosekiDeviationAnalyzer::onRunnerFinished);
    connect(m_runner, &EngineAnalysisRunner::errorOccurred,
            this, &JosekiDeviationAnalyzer::onRunnerError);
}

JosekiDeviationAnalyzer::~JosekiDeviationAnalyzer()
{
    cancel();
}

bool JosekiDeviationAnalyzer::isAvailable() const
{
    if (!m_enginePathOverride.isEmpty()) {
        const QFileInfo fi(m_enginePathOverride);
        return fi.exists() && fi.isFile();
    }
    return BuiltinEngines::shidare().has_value();
}

bool JosekiDeviationAnalyzer::isRunning() const
{
    return m_activeRequestId != 0 && m_runner && m_runner->isRunning();
}

void JosekiDeviationAnalyzer::setThinkMs(int thinkMs)
{
    m_thinkMs = qBound(100, thinkMs, 10000);
}

void JosekiDeviationAnalyzer::setEnginePathOverride(const QString& enginePath, const QString& displayName)
{
    m_enginePathOverride = enginePath;
    m_engineNameOverride = displayName;
}

void JosekiDeviationAnalyzer::resetPendingState()
{
    m_pending = Result{};
    m_currentPly = -1;
    m_latestPv.clear();
    m_hasBefore = false;
    m_hasAfter = false;
}

int JosekiDeviationAnalyzer::scoreToComparableCp(const UsiScore& score)
{
    if (score.isCp()) return score.value;
    if (score.isMate()) {
        const int sign = score.mateSign();
        const int plies = qBound(0, qAbs(score.value), 500);
        return sign * (kMateEquivalentCp - plies * 10);
    }
    return 0;
}

bool JosekiDeviationAnalyzer::start(const QString& beforeSfen, const QString& playedMoveUsi)
{
    return begin(beforeSfen, playedMoveUsi, Mode::Deviation);
}

bool JosekiDeviationAnalyzer::coach(const QString& sfen, const QString& trial)
{
    return begin(sfen, trial, Mode::Coach);
}

bool JosekiDeviationAnalyzer::reply(const QString& sfen, const QString& move)
{
    return begin(sfen, move, Mode::ReplyOnly);
}

bool JosekiDeviationAnalyzer::begin(const QString& beforeSfen, const QString& playedMoveUsi, Mode mode)
{
    cancel();
    const bool coaching = mode != Mode::Deviation;

    QString enginePath = m_enginePathOverride;
    QString engineName = m_engineNameOverride;
    QString displayName = m_engineNameOverride;
    bool isBuiltin = false;

    if (enginePath.isEmpty()) {
        const auto builtin = BuiltinEngines::shidare();
        if (!builtin) {
            emit analysisFailed(tr("内蔵エンジン Shidare が見つかりません。"));
            return false;
        }
        enginePath = builtin->path;
        engineName = builtin->name;
        displayName = BuiltinEngines::displayName(*builtin);
        isBuiltin = true;
    } else if (engineName.isEmpty()) {
        engineName = QStringLiteral("CustomEngine");
        displayName = QFileInfo(enginePath).fileName();
    }

    const auto beforePos = UsiPosition::fromSfen(beforeSfen);
    const auto move = UsiMove::parse(playedMoveUsi);
    const bool hintOnly = mode == Mode::Coach && playedMoveUsi.isEmpty();
    if (!beforePos || (!hintOnly && !move)) {
        emit analysisFailed(tr("解析対象の局面または指し手が不正です。"));
        return false;
    }
    std::optional<UsiPosition> afterPos;
    if (move) {
        if (EngineMoveValidator::isLegal(EngineMoveValidator::load(beforePos->position()), *move))
            afterPos = beforePos->withMove(*move);
        if (!afterPos) {
            emit analysisFailed(tr("指定された指し手はこの局面の合法手ではありません。"));
            return false;
        }
    }

    // 数値評価値と反撃 PV を確実に得るため、定跡参照を切って思考させる
    QList<QPair<QString, QString>> sessionOpts;
    if (isBuiltin && coaching) {
        // 対局中のエンジンと同時に動く。相手の棋力制限は指導用に引き継がない。
        sessionOpts = {{QStringLiteral("Threads"), QStringLiteral("1")},
                       {QStringLiteral("USI_Hash"), QStringLiteral("32")},
                       {QStringLiteral("Hash"), QStringLiteral("32")},
                       {QStringLiteral("USI_LimitStrength"), QStringLiteral("false")}};
    } else if (isBuiltin) {
        const auto defaults = BuiltinEngines::defaultOptions(engineName, enginePath);
        for (const EngineOption& opt : defaults) {
            if (opt.name.compare(QStringLiteral("OwnBook"), Qt::CaseInsensitive) == 0
                || opt.name.compare(QStringLiteral("USI_OwnBook"), Qt::CaseInsensitive) == 0) {
                continue;
            }
            const QString val = opt.currentValue.isEmpty() ? opt.defaultValue : opt.currentValue;
            if (!val.isEmpty()) sessionOpts.append({opt.name, val});
        }
    }
    sessionOpts.append({QStringLiteral("USI_OwnBook"), QStringLiteral("false")});
    sessionOpts.append({QStringLiteral("OwnBook"), QStringLiteral("false")});
    m_session->setSessionOptions(sessionOpts);

    resetPendingState();
    m_pending.beforeSfen = beforePos->sfen();
    if (move) m_pending.playedMoveUsi = move->toString();
    if (afterPos) m_pending.afterSfen = afterPos->sfen();
    m_pending.learnerSide = beforePos->sideToMove();
    m_pending.engineDisplayName = displayName;

    m_activeRequestId = ++m_requestId;
    m_mode = mode;

    EngineAnalysisRunner::Request req;
    req.enginePath = enginePath;
    req.engineName = engineName;
    if (mode == Mode::ReplyOnly) {
        req.positions = {afterPos};
        req.firstPly = 1;
    } else {
        req.positions = {beforePos};
        if (afterPos) req.positions.append(afterPos);
        req.firstPly = 0;
    }
    req.thinkMs = m_thinkMs;
    req.multiPv = 1;
    req.replyTimeoutMs = 8000;

    emit analysisStarted();
    m_runner->start(req);
    return true;
}

void JosekiDeviationAnalyzer::cancel()
{
    m_activeRequestId = 0;
    resetPendingState();
    if (m_runner && m_runner->isRunning()) {
        m_runner->cancel();
    }
}

void JosekiDeviationAnalyzer::onPositionStarted(int ply)
{
    if (m_activeRequestId == 0) return;
    m_currentPly = ply;
    m_latestPv.clear();
}

void JosekiDeviationAnalyzer::onLineUpdated(const UsiInfo& info)
{
    if (m_activeRequestId == 0) return;
    if (info.multipv == 1 && info.hasPv()) {
        m_latestPv = info.pv;
    }
}

void JosekiDeviationAnalyzer::onPositionFinished(const PlyAnalysis& analysis, const UsiBestMove& bestMove)
{
    if (m_activeRequestId == 0) return;
    const UsiScore learnerScore = analysis.blackScore.viewedBy(m_pending.learnerSide);

    if (analysis.ply == 0) {
        m_hasBefore = true;
        m_pending.beforeScore = learnerScore;
        if (bestMove.isMove()) {
            m_pending.bestMoveUsi = bestMove.move;
            const auto line = m_latestPv.value(0) == bestMove.move ? m_latestPv : QStringList{bestMove.move};
            m_pending.bestPv = extractLegalPrefix(m_pending.beforeSfen, line, kMaxRefutationPlies);
        }
    } else if (analysis.ply == 1) {
        m_hasAfter = true;
        m_pending.afterScore = learnerScore;
        m_pending.depth = analysis.depth;
        QStringList rawPv = m_latestPv;
        if (!bestMove.isMove()) rawPv.clear();
        else if (rawPv.value(0) != bestMove.move) rawPv = {bestMove.move};
        m_pending.refutationPv = extractLegalPrefix(m_pending.afterSfen, rawPv, kMaxRefutationPlies);
    }
}

void JosekiDeviationAnalyzer::onRunnerFinished(bool stopped)
{
    if (m_activeRequestId == 0) return;
    const quint64 finishedId = m_activeRequestId;
    m_activeRequestId = 0;
    if (stopped || finishedId != m_requestId) return;

    const bool ok = m_mode == Mode::ReplyOnly
        ? m_hasAfter
        : (m_hasBefore && (m_pending.playedMoveUsi.isEmpty() || m_hasAfter));
    if (!ok) {
        emit analysisFailed(tr("解析結果を取得できませんでした。"));
        return;
    }

    if (!m_pending.beforeScore.isNone() && !m_pending.afterScore.isNone()) {
        m_pending.scoreDiffCp =
            scoreToComparableCp(m_pending.afterScore) - scoreToComparableCp(m_pending.beforeScore);
    }
    const Result done = m_pending;
    resetPendingState();
    emit analysisReady(done);
}

void JosekiDeviationAnalyzer::onRunnerError(EngineAnalysisRunner::ErrorKind, const QString& message)
{
    if (m_activeRequestId == 0) return;
    m_activeRequestId = 0;
    resetPendingState();
    emit analysisFailed(message.isEmpty() ? tr("Shidare による解析に失敗しました。") : message);
}
