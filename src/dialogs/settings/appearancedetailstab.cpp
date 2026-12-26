/// @file appearancedetailstab.cpp
/// @brief 外観ダイアログの「詳細」タブ（配色・外観詳細設定）の実装

#include "appearancedetailstab.h"

#include "appearancestate.h"
#include "boardappearance.h"
#include "boardappearancesamples.h"
#include "boardvisuals.h"
#include "colorswatchbutton.h"
#include "piecestylecatalog.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QFormLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <optional>

namespace Samples = BoardAppearanceSamples;

AppearanceDetailsTab::AppearanceDetailsTab(QColorDialog* sharedPicker, QWidget* parent)
    : QTabWidget(parent)
    , m_picker(sharedPicker)
    , m_presetLabel(new QLabel(this))
    , m_presetCombo(new QComboBox(this))
{
    setObjectName(QStringLiteral("boardColorTabs"));
    setTabPosition(QTabWidget::West);

    m_presets = BoardColorPresets::palettes();

    m_presetLabel->setObjectName(QStringLiteral("boardColorPresetLabel"));
    m_presetCombo->setObjectName(QStringLiteral("boardColorPresetCombo"));
    m_presetCombo->setPlaceholderText(
        QCoreApplication::translate("BoardAppearanceDialog", "カスタム（個別に指定）"));
    m_presetCombo->setIconSize(QSize(120, 72));
    m_presetCombo->setMaxVisibleItems(5);
    m_presetLabel->setBuddy(m_presetCombo);

    createColorPages();
    createAppearancePage();

    connect(m_presetCombo, &QComboBox::activated, this, &AppearanceDetailsTab::applyPreset);
    connect(m_picker, &QColorDialog::colorSelected, this, &AppearanceDetailsTab::applyColor);
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &AppearanceDetailsTab::rebuildPresets);
    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged,
            this, &AppearanceDetailsTab::refreshButtons);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged,
            this, &AppearanceDetailsTab::refreshVisuals);

    rebuildPresets();
    refreshButtons();
    refreshVisuals();
}

void AppearanceDetailsTab::createColorPages()
{
    auto page = [this](const QString& title, const QString& note = QString()) {
        auto* widget = new QWidget(this);
        auto* layout = new QVBoxLayout(widget);
        if (count() == 0) {
            layout->addWidget(m_presetLabel);
            layout->addWidget(m_presetCombo);
        }
        auto* form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        layout->addLayout(form);
        if (!note.isEmpty()) {
            auto* label = new QLabel(note, widget);
            label->setWordWrap(true);
            layout->addWidget(label);
        }
        layout->addStretch();
        addTab(widget, title);
        return form;
    };

    // 色の表（BoardColors::fields）の分類ごとに1つのタブ
    const QString transparentNote =
        QCoreApplication::translate("BoardAppearanceDialog", "背景や枠線のアルファ値を0にすると透明になります。");
    std::optional<BoardColors::Group> group;
    QFormLayout* form = nullptr;
    for (const BoardColors::Field& field : BoardColors::fields()) {
        if (field.group != group) {
            group = field.group;
            switch (field.group) {
            case BoardColors::Group::Board:
                form = page(QCoreApplication::translate("BoardAppearanceDialog", "盤・駒台"));
                break;
            case BoardColors::Group::Card:
                form = page(QCoreApplication::translate("BoardAppearanceDialog", "カード全体"),
                            QCoreApplication::translate("BoardAppearanceDialog",
                                                        "対局者名と持ち時間を囲むカードの色を設定します。"));
                break;
            case BoardColors::Group::Turn:
                form = page(QCoreApplication::translate("BoardAppearanceDialog", "手番"),
                            QCoreApplication::translate("BoardAppearanceDialog", "「手番」バッジの色を設定します。")
                                + QChar(0x0a) + transparentNote);
                break;
            case BoardColors::Group::Name:
                form = page(QCoreApplication::translate("BoardAppearanceDialog", "対局者名"), transparentNote);
                break;
            case BoardColors::Group::Clock:
                form = page(QCoreApplication::translate("BoardAppearanceDialog", "持ち時間"), transparentNote);
                break;
            }
        }
        addColorField(form, field);
    }
}

void AppearanceDetailsTab::addColorField(QFormLayout* form, const BoardColors::Field& field)
{
    const QString label = QCoreApplication::translate("BoardAppearanceDialog", field.label);
    auto* button = new ColorSwatchButton(this);
    button->setObjectName(QString::fromLatin1(field.objectName));
    button->setAccessibleName(label);
    button->setAlphaEnabled(BoardColors::supportsTransparency(field.member));
    form->addRow(label, button);
    m_fields.append({button, field.member, label});
    connect(button, &QPushButton::clicked, this, &AppearanceDetailsTab::chooseColor);
}

void AppearanceDetailsTab::createAppearancePage()
{
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    auto* description = new QLabel(
        QCoreApplication::translate("BoardAppearanceDialog",
                                    "駒の大きさ・駒の影・木目を設定します。すべての将棋盤に反映・保存されます。"),
        page);
    description->setWordWrap(true);
    layout->addWidget(description);

    auto* form = new QFormLayout;
    m_pieceScale = new QSpinBox(page);
    m_pieceScale->setObjectName(QStringLiteral("boardPieceScale"));
    m_pieceScale->setRange(BoardVisuals::kMinPieceScale, BoardVisuals::kMaxPieceScale);
    m_pieceScale->setSuffix(QStringLiteral(" %"));
    form->addRow(QCoreApplication::translate("BoardAppearanceDialog", "駒の大きさ"), m_pieceScale);
    layout->addLayout(form);

    m_woodGrain = new QCheckBox(
        QCoreApplication::translate("BoardAppearanceDialog", "将棋盤の木目を表示する"), page);
    m_woodGrain->setObjectName(QStringLiteral("boardWoodGrain"));
    m_pieceShadow = new QCheckBox(
        QCoreApplication::translate("BoardAppearanceDialog", "駒の影を表示する"), page);
    m_pieceShadow->setObjectName(QStringLiteral("boardPieceShadow"));
    m_standWoodGrain = new QCheckBox(
        QCoreApplication::translate("BoardAppearanceDialog", "駒台の木目を表示する"), page);
    m_standWoodGrain->setObjectName(QStringLiteral("standWoodGrain"));
    layout->addWidget(m_woodGrain);
    layout->addWidget(m_pieceShadow);
    layout->addWidget(m_standWoodGrain);
    layout->addStretch();

    // 既存タブの保存済み番号を維持するため末尾に追加する。
    addTab(page, QCoreApplication::translate("BoardAppearanceDialog", "外観"));

    connect(m_pieceScale, &QSpinBox::valueChanged, this, &AppearanceDetailsTab::applyVisuals);
    connect(m_woodGrain, &QCheckBox::toggled, this, &AppearanceDetailsTab::applyVisuals);
    connect(m_pieceShadow, &QCheckBox::toggled, this, &AppearanceDetailsTab::applyVisuals);
    connect(m_standWoodGrain, &QCheckBox::toggled, this, &AppearanceDetailsTab::applyVisuals);
}

void AppearanceDetailsTab::chooseColor()
{
    for (const auto& field : std::as_const(m_fields)) {
        if (field.button != sender()) continue;
        m_selectedMember = field.member;
        m_picker->setWindowTitle(
            QCoreApplication::translate("BoardAppearanceDialog", "%1の色").arg(field.label));
        m_picker->setOption(QColorDialog::ShowAlphaChannel, field.button->alphaEnabled());
        m_picker->setCurrentColor(BoardAppearance::instance().colors().*field.member);
        m_picker->open();
        return;
    }
}

void AppearanceDetailsTab::applyColor(const QColor& color)
{
    if (!m_selectedMember || !color.isValid()) return;
    AppearanceState state = BoardAppearance::instance().state();
    state.colors.*m_selectedMember = color;
    BoardAppearance::instance().apply(state);
}

void AppearanceDetailsTab::refreshButtons()
{
    const auto colors = BoardAppearance::instance().colors();
    for (const auto& field : std::as_const(m_fields)) {
        field.button->setColor(colors.*field.member);
    }
    syncPresetSelection();
}

void AppearanceDetailsTab::rebuildPresets()
{
    // 配色は駒のセットによらない。見本に描く駒と見出しの駒の名前だけを描き直す
    const QString style = BoardAppearance::instance().pieceStyle();
    m_presetLabel->setText(
        QCoreApplication::translate("BoardAppearanceDialog", "%1に合うおすすめ配色")
            .arg(PieceStyleCatalog::displayName(style)));
    const QSignalBlocker blocker(m_presetCombo);
    if (m_presetCombo->count() != m_presets.size()) {
        m_presetCombo->clear();
        for (const auto& preset : std::as_const(m_presets)) m_presetCombo->addItem(preset.name);
    }
    for (int i = 0; i < m_presetCombo->count(); ++i) {
        m_presetCombo->setItemIcon(i, Samples::paletteSample(m_presets.at(i).colors, style));
    }
    syncPresetSelection();
}

void AppearanceDetailsTab::applyPreset(int index)
{
    if (index < 0 || index >= m_presets.size()) return;
    AppearanceState state = BoardAppearance::instance().state();
    state.colors.setBoardPalette(m_presets.at(index).colors);
    BoardAppearance::instance().apply(state);
}

void AppearanceDetailsTab::syncPresetSelection()
{
    const auto colors = BoardAppearance::instance().colors();
    int selected = -1;
    for (qsizetype i = 0; i < m_presets.size(); ++i) {
        if (m_presets.at(i).colors.sameBoardPalette(colors)) {
            selected = static_cast<int>(i);
            break;
        }
    }
    const QSignalBlocker blocker(m_presetCombo);
    m_presetCombo->setCurrentIndex(selected);
}

void AppearanceDetailsTab::applyVisuals()
{
    BoardAppearance::instance().setVisuals(
        {m_woodGrain->isChecked(), m_pieceShadow->isChecked(),
         m_pieceScale->value(), m_standWoodGrain->isChecked()});
}

void AppearanceDetailsTab::refreshVisuals()
{
    const auto visuals = BoardAppearance::instance().visuals();
    const QSignalBlocker blockGrain(m_woodGrain), blockShadow(m_pieceShadow),
        blockScale(m_pieceScale), blockStand(m_standWoodGrain);
    m_woodGrain->setChecked(visuals.woodGrain);
    m_pieceShadow->setChecked(visuals.pieceShadow);
    m_pieceScale->setValue(visuals.pieceScale);
    m_standWoodGrain->setChecked(visuals.standWoodGrain);
}
