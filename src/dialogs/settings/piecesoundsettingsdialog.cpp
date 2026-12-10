/// @file piecesoundsettingsdialog.cpp
/// @brief 駒音の設定（音量・音の高さ・イコライザー）ダイアログの実装

#include "piecesoundsettingsdialog.h"
#include "appsettings.h"
#include "dialogfontscale.h"
#include "countspinbox.h"
#include "soundequalizerbox.h"
#include "soundsettings.h"
#include <QSpinBox>

#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>

PieceSoundSettingsDialog::PieceSoundSettingsDialog(int volume, const PieceSoundTone& tone, QWidget* parent)
    : AppDialog(parent)
    , m_initialVolume(volume)
    , m_initialTone(tone)
    , m_volumeSlider(new QSlider(Qt::Horizontal, this))
    , m_pitchSlider(new QSlider(Qt::Horizontal, this))
    , m_equalizer(new SoundEqualizerBox(QStringLiteral("pieceSound"), this))
    , m_volumeValue(new QSpinBox(this))
    , m_pitchValue(new CountSpinBox(tr(" 半音", "1 のとき"), tr(" 半音"), this))
{
    setWindowTitle(tr("駒音の設定"));
    m_volumeSlider->setObjectName(QStringLiteral("pieceSoundVolume"));
    m_pitchSlider->setObjectName(QStringLiteral("pieceSoundPitch"));
    setSizeGripEnabled(true);

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(10);

    // --- 音量 / 音の高さ（横スライダー） ---
    auto* grid = new QGridLayout();
    m_volumeSlider->setRange(SoundSettings::pieceSoundVolume.minimum(), SoundSettings::pieceSoundVolume.maximum());
    m_volumeSlider->setPageStep(10);
    m_volumeSlider->setTickInterval(10);
    m_volumeSlider->setTickPosition(QSlider::TicksBelow);
    m_volumeSlider->setMinimumWidth(280);

    m_pitchSlider->setRange(-PieceSoundTone::kMaxSemitones, PieceSoundTone::kMaxSemitones);
    m_pitchSlider->setPageStep(3);
    m_pitchSlider->setTickInterval(3);
    m_pitchSlider->setTickPosition(QSlider::TicksBelow);
    m_pitchSlider->setMinimumWidth(280);

    auto* volumeTitle = new QLabel(tr("音量"), this);
    auto* pitchTitle = new QLabel(tr("音の高さ"), this);
    volumeTitle->setBuddy(m_volumeValue);
    pitchTitle->setBuddy(m_pitchValue);
    grid->addWidget(volumeTitle, 0, 0);
    grid->addWidget(m_volumeSlider, 0, 1);
    grid->addWidget(m_volumeValue, 0, 2);
    grid->addWidget(pitchTitle, 1, 0);
    grid->addWidget(m_pitchSlider, 1, 1);
    grid->addWidget(m_pitchValue, 1, 2);
    grid->setColumnStretch(1, 1);
    mainLayout->addLayout(grid);

    // --- イコライザー（縦スライダー） ---
    mainLayout->addWidget(m_equalizer);

    // --- 説明 ---
    auto* hintLabel = new QLabel(tr("スライダーを動かすと駒音が鳴ります。"), this);
    hintLabel->setWordWrap(true);
    mainLayout->addWidget(hintLabel);

    // --- ボタン ---
    auto* buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    auto* defaultsButton = buttonBox->addButton(tr("標準に戻す"), QDialogButtonBox::ResetRole);
    auto* previewButton = buttonBox->addButton(tr("試聴"), QDialogButtonBox::ActionRole);
    mainLayout->addWidget(buttonBox);

    const struct {
        QSlider* slider;
        QSpinBox* input;
        QString title;
        QString suffix;
    } controls[] = {
        {m_volumeSlider, m_volumeValue, tr("音量"), QStringLiteral(" %")},
        {m_pitchSlider, m_pitchValue, tr("音の高さ"), QString()},  // 単位は CountSpinBox が単数・複数で付け替える
    };
    for (const auto& control : controls) {
        control.input->setRange(control.slider->minimum(), control.slider->maximum());
        if (!control.suffix.isEmpty()) control.input->setSuffix(control.suffix);
        control.input->setKeyboardTracking(false);
        control.input->setObjectName(control.slider->objectName() + QStringLiteral("Value"));
        control.input->setAccessibleName(control.title);
        control.slider->setAccessibleName(control.title);
        connect(control.input, &QSpinBox::valueChanged, control.slider, &QSlider::setValue);
    }
    setupFontScale(AppSettings::pieceSoundDialogFontSize, {AppSettings::pieceSoundDialogSize});

    // 初期値を反映してから接続する（初期化で試聴しないため）
    applySliders(m_initialVolume, m_initialTone);

    connect(m_volumeSlider, &QSlider::valueChanged, this, &PieceSoundSettingsDialog::onVolumeChanged);
    connect(m_pitchSlider, &QSlider::valueChanged, this, &PieceSoundSettingsDialog::onToneSliderChanged);
    connect(m_equalizer, &SoundEqualizerBox::changed, this, &PieceSoundSettingsDialog::onToneSliderChanged);
    for (QSlider* slider : {m_volumeSlider, m_pitchSlider}) {
        connect(slider, &QSlider::sliderReleased, this, &PieceSoundSettingsDialog::onSliderReleased);
    }
    connect(m_equalizer, &SoundEqualizerBox::sliderReleased, this, &PieceSoundSettingsDialog::onSliderReleased);
    connect(defaultsButton, &QPushButton::clicked, this, &PieceSoundSettingsDialog::restoreDefaults);
    connect(previewButton, &QPushButton::clicked, this, &PieceSoundSettingsDialog::previewSound);
    connect(buttonBox, &QDialogButtonBox::accepted, this, &PieceSoundSettingsDialog::accept);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &PieceSoundSettingsDialog::reject);
}

void PieceSoundSettingsDialog::reject()
{
    emit volumeChanged(m_initialVolume);
    emit toneChanged(m_initialTone);
    QDialog::reject();
}

void PieceSoundSettingsDialog::onVolumeChanged(int value)
{
    updateLabels();
    if (m_updating) return;

    emit volumeChanged(value);
    // ドラッグ中は連続して鳴らさず、離したとき（onSliderReleased）に試聴する
    if (!anySliderDown()) {
        emit previewRequested();
    }
}

void PieceSoundSettingsDialog::onToneSliderChanged()
{
    updateLabels();
    if (m_updating) return;

    emit toneChanged(toneFromSliders());
    if (!anySliderDown()) {
        emit previewRequested();
    }
}

void PieceSoundSettingsDialog::onSliderReleased()
{
    previewSound();
}

void PieceSoundSettingsDialog::previewSound()
{
    emit previewRequested();
}

void PieceSoundSettingsDialog::restoreDefaults()
{
    applySliders(SoundSettings::pieceSoundVolume.defaultValue(), PieceSoundTone{});
    emit volumeChanged(SoundSettings::pieceSoundVolume.defaultValue());
    emit toneChanged(PieceSoundTone{});
    emit previewRequested();
}

PieceSoundTone PieceSoundSettingsDialog::toneFromSliders() const
{
    PieceSoundTone tone;
    tone.pitchSemitones = m_pitchSlider->value();
    tone.setEqualizer(m_equalizer->value());
    return tone;
}

void PieceSoundSettingsDialog::applySliders(int volume, const PieceSoundTone& tone)
{
    m_updating = true;
    m_volumeSlider->setValue(volume);
    m_pitchSlider->setValue(tone.pitchSemitones);
    m_equalizer->setValue(tone.equalizer());
    m_updating = false;
    updateLabels();
}

void PieceSoundSettingsDialog::updateLabels()
{
    const QList<QPair<QSpinBox*, QSlider*>> controls{{m_volumeValue, m_volumeSlider}, {m_pitchValue, m_pitchSlider}};
    // シグナルは止めない（音の高さの単位は valueChanged で単数・複数を切り替えるため）。
    // 入力欄からスライダーへ同じ値が戻るだけなので、往復はしない。
    for (const auto& control : controls) {
        control.first->setValue(control.second->value());
    }
}

bool PieceSoundSettingsDialog::anySliderDown() const
{
    return m_volumeSlider->isSliderDown() || m_pitchSlider->isSliderDown() || m_equalizer->isSliderDown();
}
