/// @file matchengineseat.cpp
/// @brief 対局で指すエンジン1台の実装

#include "matchengineseat.h"
#include "usienginesession.h"
#include "usimessages.h"

#include "usi.h"

MatchEngineSeat::MatchEngineSeat(EngineSlots* engines, QObject* parent)
    : QObject(parent)
    , m_engines(engines)
{
    Q_ASSERT(m_engines);
    connect(m_engines, &EngineSlots::engineRevoked, this, &MatchEngineSeat::onEngineRevoked);
}

MatchEngineSeat::~MatchEngineSeat() = default;

void MatchEngineSeat::start(const Params& params)
{
    release();
    m_lease = m_engines->acquire(this, params.slot, params.engineName);
    Usi* engine = m_lease.engine();
    const QString role = !params.role.isEmpty() ? params.role
        : (params.side == Turn::Black ? QStringLiteral("black") : QStringLiteral("white"));
    engine->setLogIdentity(params.slot == 2 ? QStringLiteral("E2") : QStringLiteral("E1"), role,
                           params.engineName.isEmpty() ? QStringLiteral("Engine") : params.engineName);
    engine->setMatchTimeSource(params.timeSource);
    engine->setMoveDelay(params.moveDelay);
    if (!params.sessionOptions.isEmpty()) {
        engine->session()->setSessionOptions(params.sessionOptions);
    }
    connect(engine, &Usi::engineInitialized, this, &MatchEngineSeat::initialized);
    connect(engine, &Usi::matchMoveReady, this, &MatchEngineSeat::moveReady);
    connect(engine, &Usi::resigned, this, &MatchEngineSeat::resigned);
    connect(engine, &Usi::declaredWin, this, &MatchEngineSeat::declaredWin);
    connect(engine, &Usi::errorOccurred, this, &MatchEngineSeat::errorOccurred);
    // 起動の失敗は戻った後に errorOccurred で届く
    engine->startEngine(params.enginePath, params.profileName.isEmpty() ? params.engineName : params.profileName);
}

Usi* MatchEngineSeat::engine() const
{
    return m_lease.engine();
}

bool MatchEngineSeat::isInitializing() const
{
    const Usi* engine = this->engine();
    return engine && engine->isInitializing();
}

bool MatchEngineSeat::isReady() const
{
    const Usi* engine = this->engine();
    return engine && engine->isInitialized();
}

void MatchEngineSeat::requestMove(const UsiPosition& position)
{
    if (Usi* e = engine()) e->requestMatchMove(position);
}

void MatchEngineSeat::requestBookMove(const UsiPosition& position, const UsiMove& move, int delayMs,
                                      std::optional<double> bookRatio)
{
    if (Usi* e = engine()) e->requestBookMove(position, move, delayMs, bookRatio);
}

void MatchEngineSeat::moveNow()
{
    if (Usi* e = engine()) e->requestImmediateMove();
}

void MatchEngineSeat::cancelThinking()
{
    if (Usi* e = engine()) e->cancelCurrentOperation();
}

void MatchEngineSeat::forgetPonder()
{
    if (Usi* e = engine()) e->forgetPonder();
}

void MatchEngineSeat::finish(GameOverResult result)
{
    Usi* engine = this->engine();
    if (!engine) return;
    m_finished = true;
    // 終局を知らせた後に届く知らせ（投了の bestmove など）は受けない
    disconnect(engine, nullptr, this, nullptr);
    // 終局手順（探索中なら stop → gameover <result> → quit）を原子的に実行する
    engine->finishGame(result);
}

void MatchEngineSeat::finishMatch(const MatchGameEndInfo& info, Turn side, bool releaseSeat)
{
    finish(MatchEnding::engineResult(info, side));
    if (releaseSeat) release();
}

void MatchEngineSeat::release()
{
    m_finished = false;
    if (Usi* engine = this->engine()) disconnect(engine, nullptr, this, nullptr);
    // 枠を空ける（quit を送り、後で破棄する。思考情報・通信ログの表示は残す）
    m_lease.reset();
}

void MatchEngineSeat::onEngineRevoked(QObject* owner)
{
    if (owner != this) return;
    // アプリの終了や終局後（思考表示のために枠へ残した状態）の枠解放は異常ではない
    if (m_engines->isShuttingDown() || m_finished) return;
    // 対局の最中にほかの処理が枠を取った。エンジンの異常と同じく知らせる
    emit errorOccurred(tr("エンジンを別の処理が使い始めたため、対局のエンジンを止めました"));
}
