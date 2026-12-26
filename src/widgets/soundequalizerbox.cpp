/// @file soundequalizerbox.cpp
/// @brief 3バンドイコライザーの欄（駒音・秒読み音声の設定ダイアログで共通）の実装

#include "soundequalizerbox.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>

SoundEqualizerBox::SoundEqualizerBox(const QString& namePrefix, QWidget* parent)
    : QGroupBox(tr("イコライザー"), parent)
{
    const struct {
        QString title;
        QLatin1String name;
    } specs[] = {
        {tr("低音"), QLatin1String("Low")},
        {tr("中音"), QLatin1String("Mid")},
        {tr("高音"), QLatin1String("High")},
    };

    auto* layout = new QHBoxLayout;
    setLayout(layout);
    for (std::size_t i = 0; i < m_bands.size(); ++i) {
        Band& band = m_bands[i];
        band.slider = new QSlider(Qt::Vertical, this);
        band.slider->setRange(-SoundEqualizer::kMaxGainDb, SoundEqualizer::kMaxGainDb);
        band.slider->setPageStep(3);
        band.slider->setTickInterval(3);
        band.slider->setTickPosition(QSlider::TicksBothSides);
        band.slider->setMinimumHeight(140);
        band.slider->setObjectName(namePrefix + specs[i].name);
        band.slider->setAccessibleName(specs[i].title);

        band.input = new QSpinBox(this);
        band.input->setRange(band.slider->minimum(), band.slider->maximum());
        band.input->setSuffix(QStringLiteral(" dB"));
        band.input->setKeyboardTracking(false);
        band.input->setObjectName(band.slider->objectName() + QStringLiteral("Value"));
        band.input->setAccessibleName(specs[i].title);

        auto* title = new QLabel(specs[i].title, this);
        title->setAlignment(Qt::AlignHCenter);
        title->setBuddy(band.input);

        auto* column = new QVBoxLayout;
        column->addWidget(title);
        column->addWidget(band.slider, 0, Qt::AlignHCenter);
        column->addWidget(band.input);
        layout->addLayout(column);

        connect(band.input, &QSpinBox::valueChanged, band.slider, &QSlider::setValue);
        connect(band.slider, &QSlider::valueChanged, this, &SoundEqualizerBox::onSliderChanged);
        connect(band.slider, &QSlider::sliderReleased, this, &SoundEqualizerBox::sliderReleased);
    }
}

SoundEqualizer SoundEqualizerBox::value() const
{
    SoundEqualizer equalizer;
    equalizer.lowDb = m_bands[0].slider->value();
    equalizer.midDb = m_bands[1].slider->value();
    equalizer.highDb = m_bands[2].slider->value();
    return equalizer;
}

void SoundEqualizerBox::setValue(const SoundEqualizer& equalizer)
{
    const SoundEqualizer clamped = equalizer.clamped();
    m_updating = true;
    m_bands[0].slider->setValue(clamped.lowDb);
    m_bands[1].slider->setValue(clamped.midDb);
    m_bands[2].slider->setValue(clamped.highDb);
    m_updating = false;
}

bool SoundEqualizerBox::isSliderDown() const
{
    for (const Band& band : m_bands) {
        if (band.slider->isSliderDown()) return true;
    }
    return false;
}

void SoundEqualizerBox::onSliderChanged()
{
    // 数値の欄を合わせる（欄からスライダーへは同じ値が戻るだけなので往復しない）
    for (const Band& band : m_bands) {
        const QSignalBlocker blocker(band.input);
        band.input->setValue(band.slider->value());
    }
    if (m_updating) return;
    emit changed(value());
}
