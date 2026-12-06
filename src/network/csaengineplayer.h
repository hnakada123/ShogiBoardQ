#ifndef CSAENGINEPLAYER_H
#define CSAENGINEPLAYER_H

/// @file csaengineplayer.h
/// @brief CSA通信対局で自分の手を指すエンジン（MatchEngineSeat + MatchTimeSource の所有）

#include <QObject>
#include <QString>

#include <functional>

#include "matchtimesource.h"
#include "usigotime.h"
#include "usimatchhandler.h"
#include "usiposition.h"

class EngineSlots;
class MatchEngineSeat;
struct MatchGameEndInfo;

/**
 * @brief CSA通信対局で自分の手を指す登録エンジン（枠 E1）
 *
 * MatchEngineSeat のライフサイクルと、サーバー管理の残り時間から USI の持ち時間を作る
 * MatchTimeSource の実装を担い、CsaGameCoordinator からエンジン席と多重継承を分離する。
 */
class CsaEnginePlayer : public QObject, public MatchTimeSource
{
    Q_OBJECT
public:
    using TimingProvider = std::function<UsiGoTimeInput(bool pondering)>;

    explicit CsaEnginePlayer(EngineSlots* engines, QObject* parent = nullptr);
    ~CsaEnginePlayer() override;

    void start(const QString& enginePath, const QString& engineName, Turn side, TimingProvider timing);
    bool isReady() const;
    bool isInitializing() const;
    void requestMove(const UsiPosition& position);
    void moveNow();
    void finish(const MatchGameEndInfo& endInfo, Turn mySide);
    void release();

    // --- MatchTimeSource ---
    MatchSearchTiming snapshot(Turn side, bool pondering) const override;

signals:
    void initialized();
    void moveReady(const UsiMatchMove& move);
    void resigned();
    void declaredWin();
    void errorOccurred(const QString& message);

private slots:
    void onResigned(Turn side);
    void onDeclaredWin(Turn side);

private:
    MatchEngineSeat* m_seat = nullptr;
    TimingProvider m_timing;
};

#endif // CSAENGINEPLAYER_H
