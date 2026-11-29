#ifndef TSUMESHOGI_TEST_USIPROTOCOLHANDLER_H
#define TSUMESHOGI_TEST_USIPROTOCOLHANDLER_H

#include <QList>
#include <QObject>
#include <QPair>
#include <QStringList>
#include <optional>

#include "engineoption.h"
#include "usimessages.h"

// ジェネレータの状態遷移テスト用。送った探索を記録し、応答はテストから注入する。
class UsiProtocolHandler : public QObject
{
    Q_OBJECT
public:
    explicit UsiProtocolHandler(QObject* parent = nullptr) : QObject(parent) {}
    void setSessionOptions(const QList<QPair<QString, QString>>&) {}
    std::optional<EngineOption> reportedOption(const QString&) const { return std::nullopt; }
    void sendUsiNewGame() {}
    QStringList positions;
    QList<int> timeouts;
    int stops = 0;
signals:
    void checkmateReceived(const UsiCheckmate& result);
    void bestMoveReceived(const UsiBestMove& result);
};

#endif
