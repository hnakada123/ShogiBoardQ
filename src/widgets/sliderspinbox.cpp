/// @file sliderspinbox.cpp
/// @brief 水平スライダーと数値入力（QSpinBox）を双方向同期する複合コントロールの実装

#include "sliderspinbox.h"

#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>

SliderSpinBox::SliderSpinBox(const QString& namePrefix, int minimum, int maximum,
                             const QString& suffix, QWidget* parent)
    : QWidget(parent)
    , m_slider(new QSlider(Qt::Horizontal, this))
    , m_spin(new QSpinBox(this))
{
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);

    m_slider->setObjectName(namePrefix + QStringLiteral("Slider"));
    m_slider->setRange(minimum, maximum);

    m_spin->setObjectName(namePrefix + QStringLiteral("Spin"));
    m_spin->setRange(minimum, maximum);
    if (!suffix.isEmpty()) m_spin->setSuffix(suffix);

    row->addWidget(m_slider, 1);
    row->addWidget(m_spin);

    connect(m_slider, &QSlider::valueChanged, m_spin, &QSpinBox::setValue);
    connect(m_spin, &QSpinBox::valueChanged, m_slider, &QSlider::setValue);
    connect(m_spin, &QSpinBox::valueChanged, this, &SliderSpinBox::valueChanged);
}

int SliderSpinBox::value() const
{
    return m_spin->value();
}

void SliderSpinBox::setValue(int value)
{
    m_spin->setValue(value);
}

void SliderSpinBox::setValueSilently(int value)
{
    const QSignalBlocker blockSlider(m_slider);
    const QSignalBlocker blockSpin(m_spin);
    m_spin->setValue(value);
    m_slider->setValue(m_spin->value());
}

void SliderSpinBox::setControlToolTip(const QString& tip)
{
    m_slider->setToolTip(tip);
    m_spin->setToolTip(tip);
}

void SliderSpinBox::setControlAccessibleName(const QString& name)
{
    m_slider->setAccessibleName(name);
    m_spin->setAccessibleName(name);
}
