/// @file josekitreepreviewpane.cpp
/// @brief 定跡ツリーのミニ盤面プレビューの枠の実装

#include "josekitreepreviewpane.h"

#include "apptheme.h"
#include "elidelabel.h"
#include "josekitreebutton.h"

#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>

JosekiTreePreviewPane::JosekiTreePreviewPane(QWidget *parent)
    : QWidget(parent)
{
    setMinimumWidth(200);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 2, 2, 2);
    layout->setSpacing(4);

    // 見出し・盤面反転・局面移動を1行にまとめ、ミニ盤面の縦スペースを最大化する
    auto *headerLayout = new QHBoxLayout();
    headerLayout->setContentsMargins(0, 0, 0, 0);
    headerLayout->setSpacing(4);

    m_headingLabel = new ElideLabel(this);
    m_headingLabel->setFullText(tr("局面プレビュー"));
    AppTheme::setRole(m_headingLabel, AppTheme::Role::AccentBoldText);
    headerLayout->addWidget(m_headingLabel, 1);

    auto *flipButton = JosekiTreeButton::create(tr("反転"), tr("プレビュー盤面を回転する"), this);
    flipButton->setObjectName(QStringLiteral("josekiTreePreviewFlip"));
    connect(flipButton, &QPushButton::clicked, this, &JosekiTreePreviewPane::flipRequested);
    headerLayout->addWidget(flipButton);

    m_activateButton = JosekiTreeButton::create(tr("この局面へ移動"), tr("選択中の局面へ移動する"), this);
    m_activateButton->setObjectName(QStringLiteral("josekiTreeActivate"));
    m_activateButton->setEnabled(false);
    connect(m_activateButton, &QPushButton::clicked, this, &JosekiTreePreviewPane::activateRequested);
    headerLayout->addWidget(m_activateButton);

    layout->addLayout(headerLayout);

    m_boardLayout = new QVBoxLayout();
    m_boardLayout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(m_boardLayout, 1);
}

void JosekiTreePreviewPane::setBoardWidget(QWidget *widget)
{
    if (!widget) return;
    widget->setParent(this);
    m_boardLayout->addWidget(widget, 1);
}

void JosekiTreePreviewPane::setSelection(const QString &heading, bool canActivate, const QString &activateText)
{
    m_headingLabel->setFullText(heading);
    m_activateButton->setEnabled(canActivate);
    m_activateButton->setText(activateText.isEmpty() ? tr("この局面へ移動") : activateText);
}
