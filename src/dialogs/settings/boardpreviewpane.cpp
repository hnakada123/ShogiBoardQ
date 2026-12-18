/// @file boardpreviewpane.cpp
/// @brief 外観ダイアログ・駒制作ダイアログで共用する右側の盤面プレビューペインの実装

#include "boardpreviewpane.h"

#include "boardappearancepreview.h"
#include "dialogfontscale.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

BoardPreviewPane::BoardPreviewPane(const Config& config, QWidget* parent)
    : QWidget(parent)
{
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);

    auto* toolbar = new QHBoxLayout;
    toolbar->addWidget(new QLabel(config.previewLabel, this));
    toolbar->addStretch();

    m_positionCombo = new QComboBox(this);
    m_positionCombo->setObjectName(config.positionObjectName);
    m_positionCombo->addItems({config.initialPositionLabel, config.samplePositionLabel});
    toolbar->addWidget(m_positionCombo);

    m_flipButton = new QPushButton(config.flipLabel, this);
    m_flipButton->setObjectName(config.flipObjectName);
    m_flipButton->setCheckable(true);
    m_flipButton->setAutoDefault(false);
    toolbar->addWidget(m_flipButton);
    m_layout->addLayout(toolbar);

    m_preview = new BoardAppearancePreview(this);
    if (!config.previewObjectName.isEmpty()) m_preview->setObjectName(config.previewObjectName);
    DialogFontScale::exclude(m_preview);
    m_layout->addWidget(m_preview, 1);

    connect(m_positionCombo, &QComboBox::currentIndexChanged, m_preview, &BoardAppearancePreview::setPosition);
    connect(m_flipButton, &QPushButton::toggled, m_preview, &BoardAppearancePreview::setFlipped);
}

void BoardPreviewPane::insertTopLayout(QLayout* layout)
{
    if (layout) m_layout->insertLayout(0, layout);
}

void BoardPreviewPane::addFooterWidget(QWidget* widget)
{
    if (widget) m_layout->addWidget(widget);
}
