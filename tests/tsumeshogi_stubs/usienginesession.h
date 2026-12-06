#ifndef TSUMESHOGI_TEST_USIENGINESESSION_H
#define TSUMESHOGI_TEST_USIENGINESESSION_H

#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <QStringList>
#include <optional>

#include "engineoption.h"
#include "usigotime.h"
#include "usimessages.h"
#include "usiposition.h"

struct UsiSearchRequest {
    UsiPosition position;
    UsiGo go;
    bool sendUsiNewGameBefore = false;
    int stopAfterMs = 0;
    int replyTimeoutMs = 0;

    static UsiSearchRequest mate(const UsiPosition& position, int timeLimitMs, bool resetHashBefore = false)
    {
        UsiSearchRequest request;
        request.position = position;
        request.go = UsiGo::mate(timeLimitMs);
        request.sendUsiNewGameBefore = resetHashBefore;
        return request;
    }
};

// ジェネレータ（MateOracle）の状態遷移テスト用。起動は即座に成功し、探索の依頼を直接記録する。
class UsiEngineSession : public QObject
{
    Q_OBJECT
public:
    explicit UsiEngineSession(QObject* parent = nullptr) : QObject(parent) {}
    void startAsync(const QString&, const QString&) {}
    bool isInitializing() const { return false; }
    void setInitializationTimeoutMs(int) {}
    void setSessionOptions(const QList<QPair<QString, QString>>&) {}
    std::optional<EngineOption> reportedOption(const QString&) const { return std::nullopt; }
    void sendUsiNewGame() {}
    void cancelCurrentOperation() {}
    void quit() {}
    bool search(const UsiSearchRequest& request)
    {
        if (request.position.isEmpty()) return false;
        positions.append(request.position.command());
        timeouts.append(request.go.mateTimeMs);
        return true;
    }
    void stop() { ++stops; }
    void cancelSearch() {}
    void recoverAfterTimeoutAsync(int = 3000, int = 3000, bool = true) { emit recoveryFinished(false); }

    QStringList positions;
    QList<int> timeouts;
    int stops = 0;

signals:
    void ready();
    void errorOccurred(const QString&);
    void searchTimedOut();
    void recoveryFinished(bool ok);
    void checkmateReceived(const UsiCheckmate&);
    void bestMoveReceived(const UsiBestMove&);
};

#endif
