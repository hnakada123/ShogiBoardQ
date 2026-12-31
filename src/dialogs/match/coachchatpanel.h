#ifndef COACHCHATPANEL_H
#define COACHCHATPANEL_H

/// @file coachchatpanel.h
/// @brief 指導盤の任意の補足質問。AI の文と検証済みの解説は別に表示する。

#include <QWidget>

class CoachChat;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;

class CoachChatPanel : public QWidget
{
    Q_OBJECT
public:
    explicit CoachChatPanel(QWidget* parent);
    void setEvidence(const QString& evidence);
    QString evidence() const { return m_evidence; }

private:
    void send();
    void appendAnswer(const QString& answer);
    void showError();
    void setBusy(bool busy);
    void copyQuestion();

    CoachChat* m_chat;
    QSpinBox* m_port;
    QLineEdit* m_model;
    QLineEdit* m_input;
    QPlainTextEdit* m_log;
    QPushButton* m_send;
    QString m_evidence;
};

#endif // COACHCHATPANEL_H
