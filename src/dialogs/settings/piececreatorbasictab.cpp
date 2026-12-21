/// @file piececreatorbasictab.cpp
/// @brief 駒制作ダイアログの「書体・文字」タブの実装

#include "piececreatorbasictab.h"

#include "apptheme.h"
#include "automationmeta.h"
#include "custompiecepack.h"
#include "dialoglayout.h"
#include "piecebundledfont.h"
#include "sliderspinbox.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QFileDialog>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

namespace {

struct WeightChoice {
    int weight;
    const char* label;
};

constexpr WeightChoice kWeightChoices[] = {
    {QFont::Light, QT_TRANSLATE_NOOP("PieceCreatorDialog", "細字")},
    {QFont::Normal, QT_TRANSLATE_NOOP("PieceCreatorDialog", "標準")},
    {QFont::Medium, QT_TRANSLATE_NOOP("PieceCreatorDialog", "中太")},
    {QFont::DemiBold, QT_TRANSLATE_NOOP("PieceCreatorDialog", "やや太字")},
    {QFont::Bold, QT_TRANSLATE_NOOP("PieceCreatorDialog", "太字")},
    {QFont::ExtraBold, QT_TRANSLATE_NOOP("PieceCreatorDialog", "極太")},
};

} // namespace

PieceCreatorBasicTab::PieceCreatorBasicTab(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    buildInfoSection(layout);
    buildFontSection(layout);
    buildLetteringSection(layout);
    layout->addStretch();
}

void PieceCreatorBasicTab::buildInfoSection(QVBoxLayout* pageLayout)
{
    auto* infoGroup = new QGroupBox(QCoreApplication::translate("PieceCreatorDialog", "駒セット情報"), this);
    auto* infoForm = new QFormLayout(infoGroup);
    infoForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_nameEdit = new QLineEdit(infoGroup);
    m_nameEdit->setObjectName(QStringLiteral("pieceCreatorNameEdit"));
    m_nameEdit->setMaxLength(CustomPiecePack::kMaxMetadataFieldLength);
    m_nameEdit->setPlaceholderText(QCoreApplication::translate("PieceCreatorDialog", "例: 自作の楷書二字駒"));
    infoForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "名前"), m_nameEdit);

    m_authorEdit = new QLineEdit(infoGroup);
    m_authorEdit->setObjectName(QStringLiteral("pieceCreatorAuthorEdit"));
    m_authorEdit->setMaxLength(CustomPiecePack::kMaxMetadataFieldLength);
    infoForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "作者"), m_authorEdit);

    m_licenseEdit = new QLineEdit(infoGroup);
    m_licenseEdit->setObjectName(QStringLiteral("pieceCreatorLicenseEdit"));
    m_licenseEdit->setMaxLength(CustomPiecePack::kMaxMetadataFieldLength);
    m_licenseEdit->setPlaceholderText(QCoreApplication::translate("PieceCreatorDialog", "例: CC-BY-4.0"));
    infoForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "ライセンス"), m_licenseEdit);

    m_descriptionEdit = new QLineEdit(infoGroup);
    m_descriptionEdit->setObjectName(QStringLiteral("pieceCreatorDescriptionEdit"));
    m_descriptionEdit->setMaxLength(CustomPiecePack::kMaxDescriptionLength);
    infoForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "説明"), m_descriptionEdit);

    pageLayout->addWidget(infoGroup);
    connect(m_nameEdit, &QLineEdit::textChanged, this, &PieceCreatorBasicTab::nameChanged);
}

void PieceCreatorBasicTab::buildFontSection(QVBoxLayout* pageLayout)
{
    auto* fontGroup = new QGroupBox(QCoreApplication::translate("PieceCreatorDialog", "書体"), this);
    auto* fontLayout = new QVBoxLayout(fontGroup);
    auto* radioGrid = new QGridLayout;
    m_systemFontRadio = new QRadioButton(QCoreApplication::translate("PieceCreatorDialog", "OS の書体を使う"), fontGroup);
    m_systemFontRadio->setObjectName(QStringLiteral("pieceCreatorSystemFontRadio"));
    m_fileFontRadio =
        new QRadioButton(QCoreApplication::translate("PieceCreatorDialog", "フォントファイルを指定"), fontGroup);
    m_fileFontRadio->setObjectName(QStringLiteral("pieceCreatorFileFontRadio"));
    m_bundledFontRadio = new QRadioButton(
        QCoreApplication::translate("PieceCreatorDialog", "同梱の楷書体（%1）").arg(PieceBundledFont::displayName()),
        fontGroup);
    m_bundledFontRadio->setObjectName(QStringLiteral("pieceCreatorBundledFontRadio"));
    m_bundledFontRadio->setToolTip(
        QCoreApplication::translate("PieceCreatorDialog",
                                    "アプリに同梱している筆書きの楷書体です。2文字駒に向いています。"));
    m_bundledFontRadio->setEnabled(PieceBundledFont::isAvailable());
    radioGrid->addWidget(m_systemFontRadio, 0, 0);
    radioGrid->addWidget(m_fileFontRadio, 0, 1);
    radioGrid->addWidget(m_bundledFontRadio, 1, 0, 1, 2);
    radioGrid->setColumnStretch(2, 1);
    fontLayout->addLayout(radioGrid);

    auto* fontForm = new QFormLayout;
    fontForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_fontCombo = new QFontComboBox(fontGroup);
    m_fontCombo->setObjectName(QStringLiteral("pieceCreatorFontCombo"));
    DialogUtils::configureCompactCombo(m_fontCombo);
    fontForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "書体名"), m_fontCombo);

    m_fontWeightCombo = new QComboBox(fontGroup);
    m_fontWeightCombo->setObjectName(QStringLiteral("pieceCreatorFontWeightCombo"));
    DialogUtils::configureCompactCombo(m_fontWeightCombo);
    for (const WeightChoice& choice : kWeightChoices) {
        m_fontWeightCombo->addItem(QCoreApplication::translate("PieceCreatorDialog", choice.label), choice.weight);
    }
    fontForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "太さ"), m_fontWeightCombo);

    auto* fileRow = new QHBoxLayout;
    m_fontFileEdit = new QLineEdit(fontGroup);
    m_fontFileEdit->setObjectName(QStringLiteral("pieceCreatorFontFileEdit"));
    m_fontFileEdit->setReadOnly(true);
    m_fontFileEdit->setPlaceholderText(QCoreApplication::translate("PieceCreatorDialog", ".ttf / .otf / .ttc を選択"));
    AutomationMeta::setAccess(m_fontFileEdit, AutomationMeta::Access::Forbidden);
    m_fontFileBrowseButton = new QPushButton(QCoreApplication::translate("PieceCreatorDialog", "参照…"), fontGroup);
    m_fontFileBrowseButton->setObjectName(QStringLiteral("pieceCreatorFontBrowseButton"));
    m_fontFileBrowseButton->setAutoDefault(false);
    AutomationMeta::setAccess(m_fontFileBrowseButton, AutomationMeta::Access::Forbidden);
    fileRow->addWidget(m_fontFileEdit, 1);
    fileRow->addWidget(m_fontFileBrowseButton);
    fontForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "ファイル"), fileRow);

    m_thickening = new SliderSpinBox(QStringLiteral("pieceCreatorThickening"),
                                     PieceSetRecipe::kMinThickening, PieceSetRecipe::kMaxThickening,
                                     QString(), fontGroup);
    m_thickening->setControlToolTip(
        QCoreApplication::translate("PieceCreatorDialog",
                                    "文字の輪郭を太らせます。太さを選べない書体を太く見せるときに使います。"));
    fontForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "肉付け"), m_thickening);
    fontLayout->addLayout(fontForm);

    m_warningLabel = new QLabel(fontGroup);
    m_warningLabel->setObjectName(QStringLiteral("pieceCreatorFontWarning"));
    m_warningLabel->setTextFormat(Qt::PlainText);
    m_warningLabel->setWordWrap(true);
    m_warningLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    AppTheme::setRole(m_warningLabel, AppTheme::Role::ErrorBoldText);
    m_warningLabel->setVisible(false);
    fontLayout->addWidget(m_warningLabel);
    pageLayout->addWidget(fontGroup);

    connect(m_systemFontRadio, &QRadioButton::toggled, this, &PieceCreatorBasicTab::onFontSourceToggled);
    connect(m_fileFontRadio, &QRadioButton::toggled, this, &PieceCreatorBasicTab::onFontSourceToggled);
    connect(m_bundledFontRadio, &QRadioButton::toggled, this, &PieceCreatorBasicTab::onFontSourceToggled);
    connect(m_fontCombo, &QFontComboBox::currentFontChanged, this, &PieceCreatorBasicTab::changed);
    connect(m_fontWeightCombo, &QComboBox::currentIndexChanged, this, &PieceCreatorBasicTab::changed);
    connect(m_fontFileBrowseButton, &QPushButton::clicked, this, &PieceCreatorBasicTab::browseFontFile);
    connect(m_thickening, &SliderSpinBox::valueChanged, this, &PieceCreatorBasicTab::changed);
}

void PieceCreatorBasicTab::buildLetteringSection(QVBoxLayout* pageLayout)
{
    auto* group = new QGroupBox(QCoreApplication::translate("PieceCreatorDialog", "文字表記と配置"), this);
    auto* groupLayout = new QVBoxLayout(group);

    auto* presetForm = new QFormLayout;
    presetForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_letteringPresetCombo = new QComboBox(group);
    m_letteringPresetCombo->setObjectName(QStringLiteral("pieceCreatorLetteringPresetCombo"));
    DialogUtils::configureCompactCombo(m_letteringPresetCombo);
    for (int i = 0; i < static_cast<int>(PieceSetRecipe::LetteringPreset::Count); ++i) {
        m_letteringPresetCombo->addItem(
            PieceSetRecipe::letteringPresetName(static_cast<PieceSetRecipe::LetteringPreset>(i)), i);
    }
    m_letteringPresetCombo->setToolTip(QCoreApplication::translate(
        "PieceCreatorDialog",
        "駒の文字を入れ替えます。2文字駒のプリセットは、書体を同梱の楷書体に、肉付けを楷書体に合う値にします。"
        "簡体字・繁体字のプリセットは、同梱の楷書体の代わりに、その字を持つ OS の書体（2文字駒は楷書体を優先）にします"
        "（フォントファイルを指定しているときは文字だけを替えます）。"));
    presetForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "表記プリセット"), m_letteringPresetCombo);
    groupLayout->addLayout(presetForm);

    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(4);
    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        const int row = i / 3;
        const int col = (i % 3) * 2;
        auto* pieceLabel = new QLabel(PieceSetRecipe::pieceDisplayName(i), group);
        auto* edit = new QLineEdit(group);
        edit->setObjectName(QStringLiteral("pieceLabel_") + PieceSetRecipe::pieceId(i));
        edit->setMaxLength(4);
        edit->setFixedWidth(56);
        edit->setAlignment(Qt::AlignCenter);
        connect(edit, &QLineEdit::textChanged, this, &PieceCreatorBasicTab::changed);
        m_labelEdits[static_cast<std::size_t>(i)] = edit;
        grid->addWidget(pieceLabel, row, col);
        grid->addWidget(edit, row, col + 1);
    }
    groupLayout->addLayout(grid);

    auto* layoutForm = new QFormLayout;
    layoutForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_fontSize = new SliderSpinBox(QStringLiteral("pieceCreatorFontSize"),
                                   PieceSetRecipe::kMinFontSizePercent, PieceSetRecipe::kMaxFontSizePercent,
                                   QStringLiteral(" %"), group);
    m_aspect = new SliderSpinBox(QStringLiteral("pieceCreatorAspect"),
                                 PieceSetRecipe::kMinAspectRatioPercent, PieceSetRecipe::kMaxAspectRatioPercent,
                                 QStringLiteral(" %"), group);
    m_spacing = new SliderSpinBox(QStringLiteral("pieceCreatorSpacing"),
                                  PieceSetRecipe::kMinTwoCharSpacingPercent, PieceSetRecipe::kMaxTwoCharSpacingPercent,
                                  QStringLiteral(" %"), group);
    m_offset = new SliderSpinBox(QStringLiteral("pieceCreatorOffset"),
                                 PieceSetRecipe::kMinVerticalOffsetPercent, PieceSetRecipe::kMaxVerticalOffsetPercent,
                                 QStringLiteral(" %"), group);
    layoutForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "文字の大きさ"), m_fontSize);
    layoutForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "縦横比"), m_aspect);
    layoutForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "2文字の間隔"), m_spacing);
    layoutForm->addRow(QCoreApplication::translate("PieceCreatorDialog", "上下位置"), m_offset);
    groupLayout->addLayout(layoutForm);

    connect(m_fontSize, &SliderSpinBox::valueChanged, this, &PieceCreatorBasicTab::changed);
    connect(m_aspect, &SliderSpinBox::valueChanged, this, &PieceCreatorBasicTab::changed);
    connect(m_spacing, &SliderSpinBox::valueChanged, this, &PieceCreatorBasicTab::changed);
    connect(m_offset, &SliderSpinBox::valueChanged, this, &PieceCreatorBasicTab::changed);
    connect(m_letteringPresetCombo, &QComboBox::activated, this, &PieceCreatorBasicTab::letteringPresetActivated);
    pageLayout->addWidget(group);
}

void PieceCreatorBasicTab::applyRecipe(const PieceSetRecipe& recipe)
{
    const QSignalBlocker bName(m_nameEdit), bAuthor(m_authorEdit), bLicense(m_licenseEdit), bDesc(m_descriptionEdit);
    const QSignalBlocker bSys(m_systemFontRadio), bFile(m_fileFontRadio), bBundled(m_bundledFontRadio);
    const QSignalBlocker bFont(m_fontCombo), bWeight(m_fontWeightCombo);

    m_nameEdit->setText(recipe.name);
    m_authorEdit->setText(recipe.author);
    m_licenseEdit->setText(recipe.license);
    m_descriptionEdit->setText(recipe.description);

    m_systemFontRadio->setChecked(recipe.fontSource == PieceSetRecipe::FontSource::System);
    m_fileFontRadio->setChecked(recipe.fontSource == PieceSetRecipe::FontSource::File);
    m_bundledFontRadio->setChecked(recipe.fontSource == PieceSetRecipe::FontSource::Bundled);
    const QString family = recipe.fontFamily.isEmpty() ? PieceSetRecipe::defaultFontFamily() : recipe.fontFamily;
    m_fontCombo->setCurrentFont(QFont(family));
    int weightIndex = 2;
    for (int i = 0; i < m_fontWeightCombo->count(); ++i) {
        if (m_fontWeightCombo->itemData(i).toInt() == recipe.fontWeight) {
            weightIndex = i;
            break;
        }
    }
    m_fontWeightCombo->setCurrentIndex(weightIndex);
    m_fontFileEdit->setText(recipe.fontFilePath);
    m_thickening->setValueSilently(recipe.thickening);

    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        QLineEdit* edit = m_labelEdits[static_cast<std::size_t>(i)];
        const QSignalBlocker bEdit(edit);
        edit->setText(recipe.labels[static_cast<std::size_t>(i)]);
    }

    m_fontSize->setValueSilently(recipe.fontSizePercent);
    m_aspect->setValueSilently(recipe.aspectRatioPercent);
    m_spacing->setValueSilently(recipe.twoCharSpacingPercent);
    m_offset->setValueSilently(recipe.verticalOffsetPercent);

    updateFontSourceEnabled();
}

void PieceCreatorBasicTab::writeToRecipe(PieceSetRecipe& recipe) const
{
    recipe.name = m_nameEdit->text().trimmed();
    recipe.author = m_authorEdit->text().trimmed();
    recipe.license = m_licenseEdit->text().trimmed();
    recipe.description = m_descriptionEdit->text().trimmed();

    recipe.fontSource = m_fileFontRadio->isChecked() ? PieceSetRecipe::FontSource::File
        : m_bundledFontRadio->isChecked() ? PieceSetRecipe::FontSource::Bundled
        : PieceSetRecipe::FontSource::System;
    recipe.fontFamily = m_fontCombo->currentFont().family();
    recipe.fontWeight = m_fontWeightCombo->currentData().toInt();
    recipe.fontFilePath = m_fontFileEdit->text().trimmed();
    recipe.thickening = m_thickening->value();

    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        recipe.labels[static_cast<std::size_t>(i)] = m_labelEdits[static_cast<std::size_t>(i)]->text().trimmed();
    }
    recipe.fontSizePercent = m_fontSize->value();
    recipe.aspectRatioPercent = m_aspect->value();
    recipe.twoCharSpacingPercent = m_spacing->value();
    recipe.verticalOffsetPercent = m_offset->value();
}

QString PieceCreatorBasicTab::nameText() const
{
    return m_nameEdit->text().trimmed();
}

void PieceCreatorBasicTab::setValidationWarnings(const QStringList& warnings)
{
    m_warningLabel->setText(warnings.join(QLatin1Char('\n')));
    m_warningLabel->setVisible(!warnings.isEmpty());
}

void PieceCreatorBasicTab::updateFontSourceEnabled()
{
    const bool useFile = m_fileFontRadio->isChecked();
    const bool useSystem = m_systemFontRadio->isChecked();
    m_fontCombo->setEnabled(useSystem);
    m_fontWeightCombo->setEnabled(useSystem);
    m_fontFileEdit->setEnabled(useFile);
    m_fontFileBrowseButton->setEnabled(useFile);
}

void PieceCreatorBasicTab::onFontSourceToggled()
{
    updateFontSourceEnabled();
    emit changed();
}

void PieceCreatorBasicTab::browseFontFile()
{
    const QString path = QFileDialog::getOpenFileName(
        window(),
        QCoreApplication::translate("PieceCreatorDialog", "フォントファイルを選択"),
        QString(),
        QCoreApplication::translate("PieceCreatorDialog", "フォントファイル (*.ttf *.otf *.ttc)"));
    if (path.isEmpty()) return;
    m_fileFontRadio->setChecked(true);
    m_fontFileEdit->setText(path);
    emit changed();
}
