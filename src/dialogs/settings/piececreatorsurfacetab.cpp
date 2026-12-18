/// @file piececreatorsurfacetab.cpp
/// @brief 駒制作ダイアログの「駒面・木目・配色」タブの実装

#include "piececreatorsurfacetab.h"

#include "colorswatchbutton.h"
#include "sliderspinbox.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <cmath>

namespace {

void configureCompactCombo(QComboBox* combo)
{
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(8);
    combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

} // namespace

PieceCreatorSurfaceTab::PieceCreatorSurfaceTab(QColorDialog* sharedPicker, QWidget* parent)
    : QWidget(parent)
    , m_colorPicker(sharedPicker)
{
    auto* layout = new QVBoxLayout(this);

    auto* presetForm = new QFormLayout;
    presetForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_surfacePresetCombo = new QComboBox(this);
    m_surfacePresetCombo->setObjectName(QStringLiteral("pieceCreatorSurfacePresetCombo"));
    configureCompactCombo(m_surfacePresetCombo);
    const auto presets = PieceSetRecipe::surfacePresets();
    for (const auto& preset : presets) {
        m_surfacePresetCombo->addItem(preset.name, preset.id);
    }
    presetForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "木肌プリセット"), m_surfacePresetCombo);
    layout->addLayout(presetForm);

    auto* surfaceGroup = new QGroupBox(QCoreApplication::translate("PieceCreatorDialog", "駒面と縁"), this);
    auto* surfaceLayout = new QVBoxLayout(surfaceGroup);
    m_gradientCheck = new QCheckBox(
        QCoreApplication::translate("PieceCreatorDialog", "上下グラデーションを使う"), surfaceGroup);
    m_gradientCheck->setObjectName(QStringLiteral("pieceCreatorGradientCheck"));
    surfaceLayout->addWidget(m_gradientCheck);

    auto* surfaceForm = new QFormLayout;
    surfaceForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    addColorField(surfaceForm, QCoreApplication::translate("PieceCreatorDialog", "駒面の色（上）"),
                  QStringLiteral("pieceCreatorSurfaceTop"), &PieceSetRecipe::surfaceTop);
    addColorField(surfaceForm, QCoreApplication::translate("PieceCreatorDialog", "駒面の色（下）"),
                  QStringLiteral("pieceCreatorSurfaceBottom"), &PieceSetRecipe::surfaceBottom);
    addColorField(surfaceForm, QCoreApplication::translate("PieceCreatorDialog", "縁の色"),
                  QStringLiteral("pieceCreatorEdgeColor"), &PieceSetRecipe::edgeColor);

    m_edgeWidthSpin = new QDoubleSpinBox(surfaceGroup);
    m_edgeWidthSpin->setObjectName(QStringLiteral("pieceCreatorEdgeWidth"));
    m_edgeWidthSpin->setRange(PieceSetRecipe::kMinEdgeWidth, PieceSetRecipe::kMaxEdgeWidth);
    m_edgeWidthSpin->setSingleStep(0.05);
    m_edgeWidthSpin->setDecimals(2);
    surfaceForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "縁の太さ"), m_edgeWidthSpin);
    surfaceLayout->addLayout(surfaceForm);
    layout->addWidget(surfaceGroup);

    auto* textGroup = new QGroupBox(QCoreApplication::translate("PieceCreatorDialog", "文字色"), this);
    auto* textForm = new QFormLayout(textGroup);
    textForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    addColorField(textForm, QCoreApplication::translate("PieceCreatorDialog", "通常駒の文字色"),
                  QStringLiteral("pieceCreatorInkColor"), &PieceSetRecipe::inkColor);
    addColorField(textForm, QCoreApplication::translate("PieceCreatorDialog", "成駒の文字色"),
                  QStringLiteral("pieceCreatorPromotedColor"), &PieceSetRecipe::promotedColor);
    layout->addWidget(textGroup);

    auto* grainGroup = new QGroupBox(QCoreApplication::translate("PieceCreatorDialog", "木目"), this);
    auto* grainForm = new QFormLayout(grainGroup);
    grainForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_grainPatternCombo = new QComboBox(grainGroup);
    m_grainPatternCombo->setObjectName(QStringLiteral("pieceCreatorGrainPatternCombo"));
    configureCompactCombo(m_grainPatternCombo);
    for (int i = 0; i < static_cast<int>(PieceSetRecipe::GrainPattern::Count); ++i) {
        m_grainPatternCombo->addItem(
            PieceSetRecipe::grainPatternDisplayName(static_cast<PieceSetRecipe::GrainPattern>(i)), i);
    }
    grainForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "木目パターン"), m_grainPatternCombo);
    addColorField(grainForm, QCoreApplication::translate("PieceCreatorDialog", "木目の色"),
                  QStringLiteral("pieceCreatorGrainColor"), &PieceSetRecipe::grainColor);
    m_grainDensity = new SliderSpinBox(QStringLiteral("pieceCreatorGrainDensity"),
                                       0, 25, QStringLiteral(" %"), grainGroup);
    grainForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "木目の濃さ"), m_grainDensity);
    layout->addWidget(grainGroup);
    layout->addStretch();

    connect(m_surfacePresetCombo, &QComboBox::activated, this, &PieceCreatorSurfaceTab::applySurfacePreset);
    connect(m_gradientCheck, &QCheckBox::toggled, this, &PieceCreatorSurfaceTab::onControlsToggled);
    connect(m_edgeWidthSpin, &QDoubleSpinBox::valueChanged, this, &PieceCreatorSurfaceTab::changed);
    connect(m_grainPatternCombo, &QComboBox::currentIndexChanged, this, &PieceCreatorSurfaceTab::onControlsToggled);
    connect(m_grainDensity, &SliderSpinBox::valueChanged, this, &PieceCreatorSurfaceTab::changed);
    connect(m_colorPicker, &QColorDialog::colorSelected, this, &PieceCreatorSurfaceTab::applyColor);
}

void PieceCreatorSurfaceTab::addColorField(QFormLayout* form, const QString& label, const QString& objectName,
                                           QColor PieceSetRecipe::* member)
{
    auto* button = new ColorSwatchButton(this);
    button->setObjectName(objectName);
    button->setAccessibleName(label);
    button->setMinimumHeight(32);
    button->setSwatchSize(QSize(32, 20));
    button->setAlphaEnabled(false);
    form->addRow(label, button);
    m_colorFields.append({button, member, label});
    connect(button, &QPushButton::clicked, this, &PieceCreatorSurfaceTab::chooseColor);
}

void PieceCreatorSurfaceTab::applyRecipe(const PieceSetRecipe& recipe)
{
    const QSignalBlocker bGrad(m_gradientCheck), bEdge(m_edgeWidthSpin), bPat(m_grainPatternCombo);
    m_gradientCheck->setChecked(recipe.useGradient);
    m_edgeWidthSpin->setValue(recipe.edgeWidth);
    m_grainPatternCombo->setCurrentIndex(static_cast<int>(recipe.grainPattern));
    const int densityPct = qBound(0, static_cast<int>(std::lround(recipe.grainDensity * 100.0)), 25);
    m_grainDensity->setValueSilently(densityPct);
    for (const ColorField& field : std::as_const(m_colorFields)) {
        field.button->setColor(recipe.*field.member);
    }
    updateControlsEnabled();
}

void PieceCreatorSurfaceTab::writeToRecipe(PieceSetRecipe& recipe) const
{
    recipe.useGradient = m_gradientCheck->isChecked();
    recipe.edgeWidth = m_edgeWidthSpin->value();
    recipe.grainPattern = static_cast<PieceSetRecipe::GrainPattern>(m_grainPatternCombo->currentData().toInt());
    recipe.grainDensity = static_cast<double>(m_grainDensity->value()) / 100.0;
    for (const ColorField& field : std::as_const(m_colorFields)) {
        recipe.*field.member = field.button->color();
    }
}

void PieceCreatorSurfaceTab::applySurfacePreset(int index)
{
    const auto presets = PieceSetRecipe::surfacePresets();
    if (index < 0 || index >= presets.size()) return;
    PieceSetRecipe temp;
    temp.applySurfacePreset(presets.at(index));
    temp.edgeWidth = m_edgeWidthSpin->value();
    applyRecipe(temp);
    emit changed();
}

void PieceCreatorSurfaceTab::chooseColor()
{
    for (const ColorField& field : std::as_const(m_colorFields)) {
        if (field.button != sender()) continue;
        m_activeColorButton = field.button;
        m_colorPicker->setWindowTitle(
            QCoreApplication::translate("PieceCreatorDialog", "%1を選択").arg(field.label));
        m_colorPicker->setOption(QColorDialog::ShowAlphaChannel, false);
        m_colorPicker->setCurrentColor(field.button->color());
        m_colorPicker->open();
        return;
    }
}

void PieceCreatorSurfaceTab::applyColor(const QColor& color)
{
    if (!m_activeColorButton || !color.isValid()) return;
    m_activeColorButton->setColor(color);
    emit changed();
}

void PieceCreatorSurfaceTab::updateControlsEnabled()
{
    const bool gradient = m_gradientCheck->isChecked();
    const bool hasGrain =
        static_cast<PieceSetRecipe::GrainPattern>(m_grainPatternCombo->currentData().toInt())
        != PieceSetRecipe::GrainPattern::None;
    for (const ColorField& field : std::as_const(m_colorFields)) {
        if (field.member == &PieceSetRecipe::surfaceBottom) field.button->setEnabled(gradient);
        if (field.member == &PieceSetRecipe::grainColor) field.button->setEnabled(hasGrain);
    }
    m_grainDensity->setEnabled(hasGrain);
}

void PieceCreatorSurfaceTab::onControlsToggled()
{
    updateControlsEnabled();
    emit changed();
}
