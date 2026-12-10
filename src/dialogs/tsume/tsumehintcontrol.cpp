#include "tsumehintcontrol.h"

#include <QPushButton>

TsumeHintControl::TsumeHintControl(QWidget* parent)
    : QStackedWidget(parent)
    , m_show(new QPushButton(tr("ヒント"), this))
    , m_clear(new QPushButton(tr("ヒント解除"), this))
{
    m_show->setObjectName(QStringLiteral("tsumeHint"));
    m_show->setToolTip(tr("今の局面から詰ませるために指す駒を光らせます。指すと光るのをやめます。"));
    m_clear->setObjectName(QStringLiteral("tsumeHintClear"));
    for (auto* button : {m_show, m_clear}) {
        button->setAutoDefault(false);
        addWidget(button);
    }
    connect(m_show, &QPushButton::clicked, this, &TsumeHintControl::requestHint);
    connect(m_clear, &QPushButton::clicked, this, &TsumeHintControl::clearHint);
}

void TsumeHintControl::setAvailable(bool available)
{
    m_show->setEnabled(available);
}

void TsumeHintControl::setShowingClear(bool showingClear)
{
    setCurrentWidget(showingClear ? m_clear : m_show);
}
