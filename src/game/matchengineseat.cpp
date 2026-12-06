/// @file matchengineseat.cpp
/// @brief 対局で指すエンジン1台の実装

#include "matchengineseat.h"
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
    connect(engine, &Usi::engineInitialized, this, &MatchEngineSeat::initialized);
    connect(engine, &Usi::matchMoveReady, this, &MatchEngineSeat::moveReady);
    connect(engine, &Usi::resigned, this, &MatchEngineSeat::resigned);
    connect(engine, &Usi::declaredWin, this, &MatchEngineSeat::declaredWin);
    connect(engine, &Usi::errorOccurred, this, &MatchEngineSeat::errorOccurred);
    // 起動の失敗は戻った後に errorOccurred で届く
    engine->startEngine(params.enginePath, params.engineName);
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
                                      const QString& label)
{
    if (Usi* e = engine()) e->requestBookMove(position, move, delayMs, label);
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
    if (Usi* engine = this->engine()) disconnect(engine, nullptr, this, nullptr);
    // 枠を空ける（quit を送り、後で破棄する。思考情報・通信ログの表示は残す）
    m_lease.reset();
}

void MatchEngineSeat::onEngineRevoked(QObject* owner)
{
    if (owner != this) return;
    // アプリの終了で止めたエンジンは異常ではない。対局も一緒に終わるので、利用者に知らせて終了を止めない
    // （中断の行は閉じる棋譜に書くだけで、中断は自動保存もしない）
    if (m_engines->isShuttingDown()) return;
    // 対局の最中にほかの処理が枠を取った。エンジンの異常と同じく知らせる
    emit errorOccurred(tr("エンジンを別の処理が使い始めたため、対局のエンジンを止めました"));
}
