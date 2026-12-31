#ifndef COACHCHAT_H
#define COACHCHAT_H

/// @file coachchat.h
/// @brief 指導盤の補足質問。明示された質問だけを同じ PC のチャット API に送る。

#include <QJsonArray>
#include <QObject>
#include <QPointer>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

class CoachChat : public QObject
{
    Q_OBJECT
public:
    explicit CoachChat(QObject* parent = nullptr);
    ~CoachChat() override;
    bool ask(quint16 port, const QString& model, const QString& evidence, const QString& question);
    void reset();

signals:
    void answered(const QString& text);
    void failed();

private:
    void finish();
    void checkSize();
    void timedOut();
    void abort();

    QNetworkAccessManager* m_network;
    QPointer<QNetworkReply> m_reply;
    QTimer* m_deadline;
    QJsonArray m_history;
    QString m_question;
};

#endif // COACHCHAT_H
