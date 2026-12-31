/// @file coachchatpanel.cpp
/// @brief ローカル AI に質問するか、検証した手順を質問文としてコピーする

#include "coachchatpanel.h"

#include "apptheme.h"
#include "coachchat.h"
#include "coachsettings.h"

#include <QApplication>
#include <QClipboard>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

CoachChatPanel::CoachChatPanel(QWidget* parent)
    : QWidget(parent)
    , m_chat(new CoachChat(this))
    , m_port(new QSpinBox(this))
    , m_model(new QLineEdit(CoachSettings::model(), this))
    , m_input(new QLineEdit(this))
    , m_log(new QPlainTextEdit(this))
    , m_send(new QPushButton(tr("送信"), this))
{
    auto* notice = new QLabel(tr("送信先はこの PC の AI です。局面、解説、質問、直近の会話を送ります。AI の回答には誤りがあり得ます。"), this);
    notice->setWordWrap(true);
    AppTheme::setRole(notice, AppTheme::Role::MutedText);
    auto* endpoint = new QHBoxLayout;
    m_port->setRange(1, 65535);
    m_port->setValue(CoachSettings::port());
    m_port->setAccessibleName(tr("ポート"));
    m_model->setPlaceholderText(tr("モデル名"));
    m_model->setAccessibleName(tr("モデル名"));
    m_model->setMaxLength(160);
    endpoint->addWidget(new QLabel(QStringLiteral("127.0.0.1"), this));
    endpoint->addWidget(m_port);
    endpoint->addWidget(m_model, 1);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(200);
    m_log->setObjectName(QStringLiteral("coachChatHistory"));
    m_log->setPlaceholderText(tr("チャット対応のローカル AI サーバーが必要です。別の AI を使うときは「質問をコピー」を押して貼り付けてください。"));
    m_input->setMaxLength(600);
    m_input->setObjectName(QStringLiteral("coachQuestion"));
    m_input->setPlaceholderText(tr("なぜこの手がよいのですか？"));
    auto* copy = new QPushButton(tr("質問をコピー"), this);
    copy->setAutoDefault(false);
    m_send->setAutoDefault(false);
    AppTheme::setRole(m_send, AppTheme::Role::PrimaryAction);
    auto* actions = new QHBoxLayout;
    actions->addWidget(copy);
    actions->addWidget(m_send, 1);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(notice);
    layout->addLayout(endpoint);
    layout->addWidget(m_log, 1);
    layout->addWidget(m_input);
    layout->addLayout(actions);
    connect(m_send, &QPushButton::clicked, this, &CoachChatPanel::send);
    connect(m_input, &QLineEdit::returnPressed, this, &CoachChatPanel::send);
    connect(copy, &QPushButton::clicked, this, &CoachChatPanel::copyQuestion);
    connect(m_chat, &CoachChat::answered, this, &CoachChatPanel::appendAnswer);
    connect(m_chat, &CoachChat::failed, this, &CoachChatPanel::showError);
}

void CoachChatPanel::setEvidence(const QString& evidence)
{
    if (m_evidence == evidence) return;
    m_chat->reset();
    m_evidence = evidence;
    m_input->clear();
    m_log->clear();
    setBusy(false);
}

void CoachChatPanel::setBusy(bool busy)
{
    m_input->setEnabled(!busy);
    m_model->setEnabled(!busy);
    m_port->setEnabled(!busy);
    m_send->setEnabled(!m_evidence.isEmpty());
    m_send->setText(busy ? tr("中止") : tr("送信"));
}

void CoachChatPanel::send()
{
    if (!m_input->isEnabled()) {
        m_chat->reset();
        m_log->clear();
        setBusy(false);
        return;
    }
    const auto question = m_input->text().trimmed().isEmpty() ? m_input->placeholderText() : m_input->text();
    if (m_port->value() != CoachSettings::port() || m_model->text() != CoachSettings::model()) {
        m_chat->reset();
        m_log->clear();
    }
    CoachSettings::port.set(m_port->value());
    CoachSettings::model.set(m_model->text());
    if (!m_chat->ask(static_cast<quint16>(m_port->value()), m_model->text(), m_evidence, question)) {
        showError();
        return;
    }
    m_log->appendPlainText(tr("質問　%1").arg(question));
    setBusy(true);
}

void CoachChatPanel::appendAnswer(const QString& answer)
{
    m_log->appendPlainText(tr("AI　%1").arg(answer));
    m_input->clear();
    setBusy(false);
    m_input->setFocus();
}

void CoachChatPanel::showError()
{
    m_log->appendPlainText(tr("回答を取得できませんでした。サーバー、ポート、モデル名を確認してください。"));
    setBusy(false);
}

void CoachChatPanel::copyQuestion()
{
    const auto question = m_input->text().trimmed().isEmpty() ? m_input->placeholderText() : m_input->text();
    QApplication::clipboard()->setText(tr("将棋の初心者向けに、次の局面で確認できる範囲で説明してください。想定手順は一例です。\n%1\n%2")
        .arg(m_evidence, question));
}
