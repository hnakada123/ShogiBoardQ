/// @file tsumemateengine.cpp
/// @brief 最短手数を確認できる詰み探索エンジンで詰みを判定するクラスの実装

#include "tsumemateengine.h"

#include "tsumemateengineclient.h"

#include <algorithm>

namespace {
/// 起動から readyok まで。大きなハッシュの確保に時間がかかるエンジンがある
constexpr int kInitializationTimeoutMs = 15000;
/// タイムアウト後にプロセスを生かしたまま stop 応答を待つ上限（ms）
constexpr int kSoftStopTimeoutMs = 3000;
} // namespace

TsumeMateEngine::TsumeMateEngine(QObject* parent)
    : QObject(parent)
    , m_client(new TsumeMateEngineClient(this))
{
    connect(m_client, &TsumeMateEngineClient::ready, this, &TsumeMateEngine::onClientReady);
    connect(m_client, &TsumeMateEngineClient::answered, this, &TsumeMateEngine::onClientAnswered);
    connect(m_client, &TsumeMateEngineClient::unsupported, this, &TsumeMateEngine::onClientUnsupported);
    connect(m_client, &TsumeMateEngineClient::shortestMateUnsupported,
            this, &TsumeMateEngine::onClientShortestMateUnsupported);
    connect(m_client, &TsumeMateEngineClient::timedOut, this, &TsumeMateEngine::onClientTimedOut);
    connect(m_client, &TsumeMateEngineClient::errorOccurred, this, &TsumeMateEngine::onClientError);
}

TsumeMateEngine::~TsumeMateEngine() { cancel(); }

QList<QPair<QString, QString>> TsumeMateEngine::requiredOptions()
{
    return TsumeMateEngineClient::requiredOptions();
}

bool TsumeMateEngine::canVerifyShortestMate(
    const std::function<std::optional<EngineOption>(const QString&)>& lookup)
{
    return TsumeMateEngineClient::canVerifyShortestMate(lookup);
}

bool TsumeMateEngine::canVerifyShortestMate(const QList<EngineOption>& options)
{
    return TsumeMateEngineClient::canVerifyShortestMate(options);
}

void TsumeMateEngine::setExecutable(const QString& path)
{
    if (path == m_executable) return;
    cancel();
    m_executable = path;
}

void TsumeMateEngine::cancel()
{
    m_searching = false;
    m_client->shutdown();
}

void TsumeMateEngine::search(const QString& sfen, int milliseconds)
{
    m_sfen = sfen;
    m_milliseconds = std::clamp(milliseconds, 1, 600000);
    m_searching = true;

    const auto state = m_client->state();
    if (state == TsumeMateEngineClient::State::Ready) {
        beginSearch();
        return;
    }
    // タイムアウト後のソフト復旧中または起動中なら、ready 到着後にすぐ探索を開始する
    if (state == TsumeMateEngineClient::State::Recovering
        || state == TsumeMateEngineClient::State::Starting) {
        return;
    }

    TsumeMateEngineClient::Config config;
    config.enginePath = m_executable;
    config.initTimeoutMs = kInitializationTimeoutMs;
    config.requireShortestMate = true;
    config.softStopTimeoutMs = kSoftStopTimeoutMs;
    m_client->start(config);
}

void TsumeMateEngine::onClientReady()
{
    if (!m_searching) return;
    beginSearch();
}

void TsumeMateEngine::beginSearch()
{
    if (!UsiPosition::parse(m_sfen)) {
        // 読めない局面はエンジンに送らない
        deliverResult({TsumeEvaluation::Status::Unknown, 0, {}, tr("詰みを調べる局面を読めません。")});
        return;
    }
    // Komoring 1.1.0 は時間制限で最短化を打ち切っても既発見の PV を返す場合がある。
    // go mate infinite で探させ、制限時間までに自然に終わった MinLength の結果だけを確定扱いにする
    const auto res = m_client->ask(m_sfen, m_milliseconds, true, true);
    if (res != TsumeMateEngineClient::AskResult::Sent) {
        fail(tr("判定エンジンが終了しました。実行ファイルを確認してください。"));
    }
}

void TsumeMateEngine::deliverResult(const TsumeEvaluation& result)
{
    m_searching = false;
    emit finished(result);
}

void TsumeMateEngine::onClientAnswered(const MateAnswer& answer, qint64 /*elapsedMs*/)
{
    if (!m_searching) return;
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
    case MateAnswer::Kind::Unknown:
        result.detail = tr("エンジンが判定を完了できませんでした。時間を増やして再判定できます。");
        break;
    }
    deliverResult(result);
}

void TsumeMateEngine::onClientUnsupported()
{
    if (!m_searching) return;
    deliverResult({TsumeEvaluation::Status::Unknown, 0, {},
                   tr("エンジンが判定を完了できませんでした。時間を増やして再判定できます。")});
}

void TsumeMateEngine::onClientShortestMateUnsupported()
{
    if (!m_searching) return;
    fail(tr("最短手数を確認できるKomoringHeightsを選択してください。"));
}

void TsumeMateEngine::fail(const QString& message)
{
    cancel();
    emit finished({TsumeEvaluation::Status::Unknown, 0, {}, message});
}

void TsumeMateEngine::onClientError(const QString& message, bool duringStartup)
{
    if (!m_searching) return;
    if (duringStartup) {
        fail(tr("判定エンジンを実行できません: %1").arg(message.isEmpty() ? m_executable : message));
        return;
    }
    fail(tr("判定エンジンが終了しました。実行ファイルを確認してください。"));
}

void TsumeMateEngine::onClientTimedOut()
{
    if (!m_searching) return;
    // タイムアウト時はプロセスを生かしたままソフト復旧をバックグラウンドで進め、次の判定でハッシュを再利用する
    m_searching = false;
    m_client->recoverAfterTimeout();
    emit finished({TsumeEvaluation::Status::Unknown, 0, {},
                   tr("制限時間内に判定が完了しませんでした。不詰とは判定していません。")});
}
