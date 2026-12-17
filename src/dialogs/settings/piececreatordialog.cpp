/// @file piececreatordialog.cpp
/// @brief アプリ内「オリジナル駒を制作」ダイアログの実装

#include "piececreatordialog.h"

#include "appearancesettings.h"
#include "appnotice.h"
#include "boardappearancepreview.h"
#include "boardappearancesamples.h"
#include "custompiecepack.h"
#include "dialogfontscale.h"
#include "piecebundledfont.h"
#include "pieceimagepanel.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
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
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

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

void configureCompactCombo(QComboBox* combo)
{
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(8);
    combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

QScrollArea* wrapScrollPage(QWidget* parent, QWidget* content, const QString& objectName)
{
    auto* area = new QScrollArea(parent);
    area->setObjectName(objectName);
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(content);
    return area;
}

} // namespace

PieceCreatorDialog::PieceCreatorDialog(const PieceSetRecipe& initial, const QString& overwriteStyleId, QWidget* parent)
    : AppDialog(parent)
    , m_initialRecipe(initial)
    , m_workingRecipe(initial)
    , m_overwriteStyleId(overwriteStyleId)
    , m_colorPicker(new QColorDialog(this))
    , m_previewTimer(new QTimer(this))
{
    setWindowTitle(m_overwriteStyleId.isEmpty() ? tr("オリジナル駒を制作") : tr("オリジナル駒を編集"));
    setMinimumSize(940, 620);

    m_previewTimer->setSingleShot(true);
    m_previewTimer->setInterval(35);
    connect(m_previewTimer, &QTimer::timeout, this, &PieceCreatorDialog::rebuildPreview);

    auto* root = new QVBoxLayout(this);
    auto* content = new QHBoxLayout;

    m_controlTabs = new QTabWidget(this);
    m_controlTabs->setObjectName(QStringLiteral("pieceCreatorTabs"));
    m_controlTabs->setMinimumWidth(410);
    m_controlTabs->setMaximumWidth(520);
    buildBasicTab(m_controlTabs);
    buildSurfaceTab(m_controlTabs);
    buildImageTab(m_controlTabs);
    const int tabsW = m_controlTabs->tabBar()->sizeHint().width() + 8;
    m_controlTabs->setMinimumWidth(qMax(m_controlTabs->minimumWidth(), tabsW));
    m_controlTabs->setMaximumWidth(qMax(m_controlTabs->maximumWidth(), tabsW));
    content->addWidget(m_controlTabs, 2);

    buildPreviewPane(content);
    root->addLayout(content, 1);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto* resetButton = m_buttons->addButton(tr("初期値に戻す"), QDialogButtonBox::ResetRole);
    resetButton->setObjectName(QStringLiteral("resetPieceCreatorButton"));
    connect(resetButton, &QPushButton::clicked, this, &PieceCreatorDialog::resetToDefaults);
    m_saveButton = m_buttons->addButton(tr("保存"), QDialogButtonBox::AcceptRole);
    m_saveButton->setObjectName(QStringLiteral("savePieceSetButton"));
    connect(m_saveButton, &QPushButton::clicked, this, &PieceCreatorDialog::saveAndAccept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    root->addWidget(m_buttons);

    m_colorPicker->setObjectName(QStringLiteral("pieceCreatorColorPicker"));
    m_colorPicker->setOption(QColorDialog::DontUseNativeDialog);
    m_colorPicker->setWindowModality(Qt::WindowModal);
    connect(m_colorPicker, &QColorDialog::colorSelected, this, &PieceCreatorDialog::applyColor);

    populateFromRecipe(m_initialRecipe);
    rebuildPreview();

    DialogFontScale::Options opts;
    opts.size = AppearanceSettings::pieceCreatorDialogSize;
    setupFontScale(AppearanceSettings::pieceCreatorDialogFontSize, opts);
    DialogFontScale::Options pickerOpts;
    pickerOpts.size = AppearanceSettings::boardColorPickerSize;
    DialogFontScale::install(m_colorPicker, AppearanceSettings::colorPickerDialogFontSize, pickerOpts);
}

void PieceCreatorDialog::buildBasicTab(QTabWidget* tabs)
{
    auto* page = new QWidget(tabs);
    auto* layout = new QVBoxLayout(page);

    auto* infoGroup = new QGroupBox(tr("駒セット情報"), page);
    auto* infoForm = new QFormLayout(infoGroup);
    infoForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_nameEdit = new QLineEdit(infoGroup);
    m_nameEdit->setObjectName(QStringLiteral("pieceCreatorNameEdit"));
    m_nameEdit->setMaxLength(CustomPiecePack::kMaxMetadataFieldLength);
    m_nameEdit->setPlaceholderText(tr("例: 自作の楷書二字駒"));
    infoForm->addRow(tr("名前"), m_nameEdit);

    m_authorEdit = new QLineEdit(infoGroup);
    m_authorEdit->setObjectName(QStringLiteral("pieceCreatorAuthorEdit"));
    m_authorEdit->setMaxLength(CustomPiecePack::kMaxMetadataFieldLength);
    infoForm->addRow(tr("作者"), m_authorEdit);

    m_licenseEdit = new QLineEdit(infoGroup);
    m_licenseEdit->setObjectName(QStringLiteral("pieceCreatorLicenseEdit"));
    m_licenseEdit->setMaxLength(CustomPiecePack::kMaxMetadataFieldLength);
    m_licenseEdit->setPlaceholderText(tr("例: CC-BY-4.0"));
    infoForm->addRow(tr("ライセンス"), m_licenseEdit);

    m_descriptionEdit = new QLineEdit(infoGroup);
    m_descriptionEdit->setObjectName(QStringLiteral("pieceCreatorDescriptionEdit"));
    m_descriptionEdit->setMaxLength(CustomPiecePack::kMaxDescriptionLength);
    infoForm->addRow(tr("説明"), m_descriptionEdit);
    layout->addWidget(infoGroup);

    buildFontSection(layout, page);
    buildLetteringSection(layout, page);
    layout->addStretch();

    connect(m_nameEdit, &QLineEdit::textChanged, this, &PieceCreatorDialog::updateSaveButtonState);

    tabs->addTab(wrapScrollPage(tabs, page, QStringLiteral("pieceCreatorBasicScroll")), tr("書体・文字"));
}

void PieceCreatorDialog::buildFontSection(QVBoxLayout* pageLayout, QWidget* parent)
{
    auto* fontGroup = new QGroupBox(tr("書体"), parent);
    auto* fontLayout = new QVBoxLayout(fontGroup);
    auto* radioGrid = new QGridLayout;
    m_systemFontRadio = new QRadioButton(tr("OS の書体を使う"), fontGroup);
    m_systemFontRadio->setObjectName(QStringLiteral("pieceCreatorSystemFontRadio"));
    m_fileFontRadio = new QRadioButton(tr("フォントファイルを指定"), fontGroup);
    m_fileFontRadio->setObjectName(QStringLiteral("pieceCreatorFileFontRadio"));
    m_bundledFontRadio = new QRadioButton(tr("同梱の楷書体（%1）").arg(PieceBundledFont::displayName()), fontGroup);
    m_bundledFontRadio->setObjectName(QStringLiteral("pieceCreatorBundledFontRadio"));
    m_bundledFontRadio->setToolTip(tr("アプリに同梱している筆書きの楷書体です。2文字駒に向いています。"));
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
    configureCompactCombo(m_fontCombo);
    fontForm->addRow(tr("書体名"), m_fontCombo);

    m_fontWeightCombo = new QComboBox(fontGroup);
    m_fontWeightCombo->setObjectName(QStringLiteral("pieceCreatorFontWeightCombo"));
    configureCompactCombo(m_fontWeightCombo);
    for (const WeightChoice& choice : kWeightChoices) {
        m_fontWeightCombo->addItem(tr(choice.label), choice.weight);
    }
    fontForm->addRow(tr("太さ"), m_fontWeightCombo);

    auto* fileRow = new QHBoxLayout;
    m_fontFileEdit = new QLineEdit(fontGroup);
    m_fontFileEdit->setObjectName(QStringLiteral("pieceCreatorFontFileEdit"));
    m_fontFileEdit->setReadOnly(true);
    m_fontFileEdit->setPlaceholderText(tr(".ttf / .otf / .ttc を選択"));
    m_fontFileBrowseButton = new QPushButton(tr("参照…"), fontGroup);
    m_fontFileBrowseButton->setObjectName(QStringLiteral("pieceCreatorFontBrowseButton"));
    m_fontFileBrowseButton->setAutoDefault(false);
    fileRow->addWidget(m_fontFileEdit, 1);
    fileRow->addWidget(m_fontFileBrowseButton);
    fontForm->addRow(tr("ファイル"), fileRow);

    addSliderField(fontForm, tr("肉付け"), QStringLiteral("pieceCreatorThickening"),
                   PieceSetRecipe::kMinThickening, PieceSetRecipe::kMaxThickening, QString(),
                   m_thickeningSlider, m_thickeningSpin);
    const QString thickeningTip = tr("文字の輪郭を太らせます。太さを選べない書体を太く見せるときに使います。");
    m_thickeningSlider->setToolTip(thickeningTip);
    m_thickeningSpin->setToolTip(thickeningTip);
    fontLayout->addLayout(fontForm);

    m_warningLabel = new QLabel(fontGroup);
    m_warningLabel->setObjectName(QStringLiteral("pieceCreatorFontWarning"));
    m_warningLabel->setWordWrap(true);
    m_warningLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    m_warningLabel->setStyleSheet(QStringLiteral("color: #b00020; font-weight: bold;"));
    m_warningLabel->setVisible(false);
    fontLayout->addWidget(m_warningLabel);
    pageLayout->addWidget(fontGroup);

    connect(m_systemFontRadio, &QRadioButton::toggled, this, &PieceCreatorDialog::onFontSourceToggled);
    connect(m_fileFontRadio, &QRadioButton::toggled, this, &PieceCreatorDialog::onFontSourceToggled);
    connect(m_bundledFontRadio, &QRadioButton::toggled, this, &PieceCreatorDialog::onFontSourceToggled);
    connect(m_fontCombo, &QFontComboBox::currentFontChanged, this, &PieceCreatorDialog::schedulePreviewUpdate);
    connect(m_fontWeightCombo, &QComboBox::currentIndexChanged, this, &PieceCreatorDialog::schedulePreviewUpdate);
    connect(m_fontFileBrowseButton, &QPushButton::clicked, this, &PieceCreatorDialog::browseFontFile);
}

void PieceCreatorDialog::buildLetteringSection(QVBoxLayout* pageLayout, QWidget* parent)
{
    auto* group = new QGroupBox(tr("文字表記と配置"), parent);
    auto* groupLayout = new QVBoxLayout(group);

    auto* presetForm = new QFormLayout;
    presetForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_letteringPresetCombo = new QComboBox(group);
    m_letteringPresetCombo->setObjectName(QStringLiteral("pieceCreatorLetteringPresetCombo"));
    configureCompactCombo(m_letteringPresetCombo);
    for (int i = 0; i < static_cast<int>(PieceSetRecipe::LetteringPreset::Count); ++i) {
        m_letteringPresetCombo->addItem(
            PieceSetRecipe::letteringPresetName(static_cast<PieceSetRecipe::LetteringPreset>(i)), i);
    }
    m_letteringPresetCombo->setToolTip(
        tr("駒の文字を入れ替えます。2文字駒のプリセットは、書体を同梱の楷書体に、肉付けを楷書体に合う値にします"
           "（フォントファイルを指定しているときは文字だけを替えます）。"));
    presetForm->addRow(tr("表記プリセット"), m_letteringPresetCombo);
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
        connect(edit, &QLineEdit::textChanged, this, &PieceCreatorDialog::schedulePreviewUpdate);
        m_labelEdits[static_cast<std::size_t>(i)] = edit;
        grid->addWidget(pieceLabel, row, col);
        grid->addWidget(edit, row, col + 1);
    }
    groupLayout->addLayout(grid);

    auto* layoutForm = new QFormLayout;
    layoutForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    addSliderField(layoutForm, tr("文字の大きさ"), QStringLiteral("pieceCreatorFontSize"),
                   PieceSetRecipe::kMinFontSizePercent, PieceSetRecipe::kMaxFontSizePercent,
                   QStringLiteral(" %"), m_fontSizeSlider, m_fontSizeSpin);
    addSliderField(layoutForm, tr("縦横比"), QStringLiteral("pieceCreatorAspect"),
                   PieceSetRecipe::kMinAspectRatioPercent, PieceSetRecipe::kMaxAspectRatioPercent,
                   QStringLiteral(" %"), m_aspectSlider, m_aspectSpin);
    addSliderField(layoutForm, tr("2文字の間隔"), QStringLiteral("pieceCreatorSpacing"),
                   PieceSetRecipe::kMinTwoCharSpacingPercent, PieceSetRecipe::kMaxTwoCharSpacingPercent,
                   QStringLiteral(" %"), m_spacingSlider, m_spacingSpin);
    addSliderField(layoutForm, tr("上下位置"), QStringLiteral("pieceCreatorOffset"),
                   PieceSetRecipe::kMinVerticalOffsetPercent, PieceSetRecipe::kMaxVerticalOffsetPercent,
                   QStringLiteral(" %"), m_offsetSlider, m_offsetSpin);
    groupLayout->addLayout(layoutForm);

    connect(m_letteringPresetCombo, &QComboBox::activated, this, &PieceCreatorDialog::applyLetteringPreset);
    pageLayout->addWidget(group);
}

void PieceCreatorDialog::buildSurfaceTab(QTabWidget* tabs)
{
    auto* page = new QWidget(tabs);
    auto* layout = new QVBoxLayout(page);

    auto* presetForm = new QFormLayout;
    presetForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_surfacePresetCombo = new QComboBox(page);
    m_surfacePresetCombo->setObjectName(QStringLiteral("pieceCreatorSurfacePresetCombo"));
    configureCompactCombo(m_surfacePresetCombo);
    const auto presets = PieceSetRecipe::surfacePresets();
    for (const auto& preset : presets) {
        m_surfacePresetCombo->addItem(preset.name, preset.id);
    }
    presetForm->addRow(tr("木肌プリセット"), m_surfacePresetCombo);
    layout->addLayout(presetForm);

    auto* surfaceGroup = new QGroupBox(tr("駒面と縁"), page);
    auto* surfaceLayout = new QVBoxLayout(surfaceGroup);
    m_gradientCheck = new QCheckBox(tr("上下グラデーションを使う"), surfaceGroup);
    m_gradientCheck->setObjectName(QStringLiteral("pieceCreatorGradientCheck"));
    surfaceLayout->addWidget(m_gradientCheck);

    auto* surfaceForm = new QFormLayout;
    surfaceForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    addColorField(surfaceForm, tr("駒面の色（上）"), QStringLiteral("pieceCreatorSurfaceTop"),
                  &PieceSetRecipe::surfaceTop);
    addColorField(surfaceForm, tr("駒面の色（下）"), QStringLiteral("pieceCreatorSurfaceBottom"),
                  &PieceSetRecipe::surfaceBottom);
    addColorField(surfaceForm, tr("縁の色"), QStringLiteral("pieceCreatorEdgeColor"), &PieceSetRecipe::edgeColor);

    m_edgeWidthSpin = new QDoubleSpinBox(surfaceGroup);
    m_edgeWidthSpin->setObjectName(QStringLiteral("pieceCreatorEdgeWidth"));
    m_edgeWidthSpin->setRange(PieceSetRecipe::kMinEdgeWidth, PieceSetRecipe::kMaxEdgeWidth);
    m_edgeWidthSpin->setSingleStep(0.05);
    m_edgeWidthSpin->setDecimals(2);
    surfaceForm->addRow(tr("縁の太さ"), m_edgeWidthSpin);
    surfaceLayout->addLayout(surfaceForm);
    layout->addWidget(surfaceGroup);

    auto* textGroup = new QGroupBox(tr("文字色"), page);
    auto* textForm = new QFormLayout(textGroup);
    textForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    addColorField(textForm, tr("通常駒の文字色"), QStringLiteral("pieceCreatorInkColor"), &PieceSetRecipe::inkColor);
    addColorField(textForm, tr("成駒の文字色"), QStringLiteral("pieceCreatorPromotedColor"),
                  &PieceSetRecipe::promotedColor);
    layout->addWidget(textGroup);

    auto* grainGroup = new QGroupBox(tr("木目"), page);
    auto* grainForm = new QFormLayout(grainGroup);
    grainForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_grainPatternCombo = new QComboBox(grainGroup);
    m_grainPatternCombo->setObjectName(QStringLiteral("pieceCreatorGrainPatternCombo"));
    configureCompactCombo(m_grainPatternCombo);
    for (int i = 0; i < static_cast<int>(PieceSetRecipe::GrainPattern::Count); ++i) {
        m_grainPatternCombo->addItem(
            PieceSetRecipe::grainPatternDisplayName(static_cast<PieceSetRecipe::GrainPattern>(i)), i);
    }
    grainForm->addRow(tr("木目パターン"), m_grainPatternCombo);
    addColorField(grainForm, tr("木目の色"), QStringLiteral("pieceCreatorGrainColor"), &PieceSetRecipe::grainColor);
    addSliderField(grainForm, tr("木目の濃さ"), QStringLiteral("pieceCreatorGrainDensity"),
                   0, 25, QStringLiteral(" %"), m_grainDensitySlider, m_grainDensitySpin);
    layout->addWidget(grainGroup);
    layout->addStretch();

    connect(m_surfacePresetCombo, &QComboBox::activated, this, &PieceCreatorDialog::applySurfacePreset);
    connect(m_gradientCheck, &QCheckBox::toggled, this, &PieceCreatorDialog::updateSurfaceControlsState);
    connect(m_edgeWidthSpin, &QDoubleSpinBox::valueChanged, this, &PieceCreatorDialog::schedulePreviewUpdate);
    connect(m_grainPatternCombo, &QComboBox::currentIndexChanged, this, &PieceCreatorDialog::updateSurfaceControlsState);

    tabs->addTab(wrapScrollPage(tabs, page, QStringLiteral("pieceCreatorSurfaceScroll")), tr("駒面・木目・配色"));
}

void PieceCreatorDialog::buildImageTab(QTabWidget* tabs)
{
    m_imagePanel = new PieceImagePanel(tabs);
    m_imagePanel->setObjectName(QStringLiteral("pieceCreatorImagePanel"));
    connect(m_imagePanel, &PieceImagePanel::changed, this, &PieceCreatorDialog::schedulePreviewUpdate);
    tabs->addTab(wrapScrollPage(tabs, m_imagePanel, QStringLiteral("pieceCreatorImageScroll")), tr("画像の駒"));
}

void PieceCreatorDialog::buildPreviewPane(QHBoxLayout* content)
{
    auto* right = new QVBoxLayout;
    auto* toolbar = new QHBoxLayout;
    toolbar->addWidget(new QLabel(tr("プレビュー"), this));
    toolbar->addStretch();

    auto* position = new QComboBox(this);
    position->setObjectName(QStringLiteral("pieceCreatorPreviewPosition"));
    position->addItems({tr("初期局面"), tr("成駒・持駒の見本")});
    toolbar->addWidget(position);

    auto* flip = new QPushButton(tr("盤面反転"), this);
    flip->setObjectName(QStringLiteral("pieceCreatorPreviewFlip"));
    flip->setCheckable(true);
    flip->setAutoDefault(false);
    toolbar->addWidget(flip);
    right->addLayout(toolbar);

    m_preview = new BoardAppearancePreview(this);
    m_preview->setObjectName(QStringLiteral("pieceCreatorPreview"));
    DialogFontScale::exclude(m_preview);
    right->addWidget(m_preview, 1);

    auto* licenseNotice = new QLabel(
        tr("保存した駒は、文字の駒は文字をパス化した SVG、画像の駒は PNG として書き出されます。"
           "他者へ配布する場合は、使用したフォントと画像の利用条件を確認してください。"),
        this);
    licenseNotice->setObjectName(QStringLiteral("pieceCreatorLicenseNotice"));
    licenseNotice->setWordWrap(true);
    licenseNotice->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    right->addWidget(licenseNotice);

    content->addLayout(right, 3);

    connect(position, &QComboBox::currentIndexChanged, m_preview, &BoardAppearancePreview::setPosition);
    connect(flip, &QPushButton::toggled, m_preview, &BoardAppearancePreview::setFlipped);
}

void PieceCreatorDialog::addColorField(QFormLayout* form, const QString& label, const QString& objectName,
                                       QColor PieceSetRecipe::* member)
{
    auto* button = new QPushButton(this);
    button->setObjectName(objectName);
    button->setAccessibleName(label);
    button->setMinimumHeight(32);
    button->setIconSize(QSize(32, 20));
    button->setAutoDefault(false);
    form->addRow(label, button);
    m_colorFields.append({button, member, label});
    connect(button, &QPushButton::clicked, this, &PieceCreatorDialog::chooseColor);
}

void PieceCreatorDialog::addSliderField(QFormLayout* form, const QString& label, const QString& objectName,
                                        int minVal, int maxVal, const QString& suffix,
                                        QSlider*& sliderOut, QSpinBox*& spinOut)
{
    auto* row = new QHBoxLayout;
    sliderOut = new QSlider(Qt::Horizontal, this);
    sliderOut->setObjectName(objectName + QStringLiteral("Slider"));
    sliderOut->setRange(minVal, maxVal);
    spinOut = new QSpinBox(this);
    spinOut->setObjectName(objectName + QStringLiteral("Spin"));
    spinOut->setRange(minVal, maxVal);
    spinOut->setSuffix(suffix);
    row->addWidget(sliderOut, 1);
    row->addWidget(spinOut);
    form->addRow(label, row);

    connect(sliderOut, &QSlider::valueChanged, spinOut, &QSpinBox::setValue);
    connect(spinOut, &QSpinBox::valueChanged, sliderOut, &QSlider::setValue);
    connect(spinOut, &QSpinBox::valueChanged, this, &PieceCreatorDialog::schedulePreviewUpdate);
}

void PieceCreatorDialog::populateFromRecipe(const PieceSetRecipe& recipe)
{
    m_workingRecipe = recipe;

    const QSignalBlocker bName(m_nameEdit), bAuthor(m_authorEdit), bLicense(m_licenseEdit), bDesc(m_descriptionEdit);
    const QSignalBlocker bSys(m_systemFontRadio), bFile(m_fileFontRadio), bBundled(m_bundledFontRadio);
    const QSignalBlocker bFont(m_fontCombo), bWeight(m_fontWeightCombo), bThick(m_thickeningSpin);
    const QSignalBlocker bSize(m_fontSizeSpin), bAspect(m_aspectSpin), bSpace(m_spacingSpin), bOffset(m_offsetSpin);
    const QSignalBlocker bGrad(m_gradientCheck), bEdge(m_edgeWidthSpin), bGrainPat(m_grainPatternCombo),
        bGrainDen(m_grainDensitySpin);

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
    m_thickeningSpin->setValue(recipe.thickening);
    m_thickeningSlider->setValue(recipe.thickening);

    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        const QSignalBlocker bEdit(m_labelEdits[static_cast<std::size_t>(i)]);
        m_labelEdits[static_cast<std::size_t>(i)]->setText(recipe.labels[static_cast<std::size_t>(i)]);
    }

    m_fontSizeSpin->setValue(recipe.fontSizePercent);
    m_fontSizeSlider->setValue(recipe.fontSizePercent);
    m_aspectSpin->setValue(recipe.aspectRatioPercent);
    m_aspectSlider->setValue(recipe.aspectRatioPercent);
    m_spacingSpin->setValue(recipe.twoCharSpacingPercent);
    m_spacingSlider->setValue(recipe.twoCharSpacingPercent);
    m_offsetSpin->setValue(recipe.verticalOffsetPercent);
    m_offsetSlider->setValue(recipe.verticalOffsetPercent);

    m_gradientCheck->setChecked(recipe.useGradient);
    m_edgeWidthSpin->setValue(recipe.edgeWidth);
    m_grainPatternCombo->setCurrentIndex(static_cast<int>(recipe.grainPattern));
    const int densityPct = qBound(0, static_cast<int>(std::lround(recipe.grainDensity * 100.0)), 25);
    m_grainDensitySpin->setValue(densityPct);
    m_grainDensitySlider->setValue(densityPct);

    m_imagePanel->setFaces(recipe.imageFaces);

    onFontSourceToggled();
    updateSurfaceControlsState();
    refreshColorButtons();
}

PieceSetRecipe PieceCreatorDialog::currentRecipe() const
{
    PieceSetRecipe recipe = m_workingRecipe;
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
    recipe.thickening = m_thickeningSpin->value();

    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        recipe.labels[static_cast<std::size_t>(i)] = m_labelEdits[static_cast<std::size_t>(i)]->text().trimmed();
    }
    recipe.fontSizePercent = m_fontSizeSpin->value();
    recipe.aspectRatioPercent = m_aspectSpin->value();
    recipe.twoCharSpacingPercent = m_spacingSpin->value();
    recipe.verticalOffsetPercent = m_offsetSpin->value();

    recipe.useGradient = m_gradientCheck->isChecked();
    recipe.edgeWidth = m_edgeWidthSpin->value();
    recipe.grainPattern = static_cast<PieceSetRecipe::GrainPattern>(m_grainPatternCombo->currentData().toInt());
    recipe.grainDensity = static_cast<double>(m_grainDensitySpin->value()) / 100.0;
    recipe.imageFaces = m_imagePanel->faces();
    return recipe;
}

void PieceCreatorDialog::onFontSourceToggled()
{
    const bool useFile = m_fileFontRadio->isChecked();
    const bool useSystem = m_systemFontRadio->isChecked();
    m_fontCombo->setEnabled(useSystem);
    m_fontWeightCombo->setEnabled(useSystem);
    m_fontFileEdit->setEnabled(useFile);
    m_fontFileBrowseButton->setEnabled(useFile);
    schedulePreviewUpdate();
}

void PieceCreatorDialog::browseFontFile()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("フォントファイルを選択"), QString(), tr("フォントファイル (*.ttf *.otf *.ttc)"));
    if (path.isEmpty()) return;
    m_fileFontRadio->setChecked(true);
    m_fontFileEdit->setText(path);
    schedulePreviewUpdate();
}

void PieceCreatorDialog::applyLetteringPreset(int index)
{
    if (index < 0 || index >= static_cast<int>(PieceSetRecipe::LetteringPreset::Count)) return;
    // 文字と、表記に合う書体・肉付けを入れ替える（ほかの欄は今の値のまま）
    PieceSetRecipe recipe = currentRecipe();
    recipe.applyLetteringPreset(static_cast<PieceSetRecipe::LetteringPreset>(index));
    populateFromRecipe(recipe);
}

void PieceCreatorDialog::applySurfacePreset(int index)
{
    const auto presets = PieceSetRecipe::surfacePresets();
    if (index < 0 || index >= presets.size()) return;
    m_workingRecipe.applySurfacePreset(presets.at(index));

    const QSignalBlocker bGrad(m_gradientCheck), bPat(m_grainPatternCombo), bDen(m_grainDensitySpin);
    m_gradientCheck->setChecked(m_workingRecipe.useGradient);
    m_grainPatternCombo->setCurrentIndex(static_cast<int>(m_workingRecipe.grainPattern));
    const int densityPct = qBound(0, static_cast<int>(std::lround(m_workingRecipe.grainDensity * 100.0)), 25);
    m_grainDensitySpin->setValue(densityPct);
    m_grainDensitySlider->setValue(densityPct);
    updateSurfaceControlsState();
    refreshColorButtons();
    schedulePreviewUpdate();
}

void PieceCreatorDialog::chooseColor()
{
    for (const ColorField& field : std::as_const(m_colorFields)) {
        if (field.button != sender()) continue;
        m_selectedColorMember = field.member;
        m_colorPicker->setWindowTitle(tr("%1を選択").arg(field.label));
        m_colorPicker->setOption(QColorDialog::ShowAlphaChannel, false);
        m_colorPicker->setCurrentColor(m_workingRecipe.*field.member);
        m_colorPicker->open();
        return;
    }
}

void PieceCreatorDialog::applyColor(const QColor& color)
{
    if (!m_selectedColorMember || !color.isValid()) return;
    m_workingRecipe.*m_selectedColorMember = color;
    refreshColorButtons();
    schedulePreviewUpdate();
}

void PieceCreatorDialog::refreshColorButtons()
{
    const QColor frame = palette().color(QPalette::Mid);
    for (const ColorField& field : std::as_const(m_colorFields)) {
        const QColor color = m_workingRecipe.*field.member;
        field.button->setIcon(BoardAppearanceSamples::colorSwatch(color, frame));
        field.button->setText(color.name(QColor::HexRgb).toUpper());
    }
}

void PieceCreatorDialog::updateSurfaceControlsState()
{
    const bool gradient = m_gradientCheck->isChecked();
    const bool hasGrain =
        static_cast<PieceSetRecipe::GrainPattern>(m_grainPatternCombo->currentData().toInt())
        != PieceSetRecipe::GrainPattern::None;
    for (const ColorField& field : std::as_const(m_colorFields)) {
        if (field.member == &PieceSetRecipe::surfaceBottom) field.button->setEnabled(gradient);
        if (field.member == &PieceSetRecipe::grainColor) field.button->setEnabled(hasGrain);
    }
    m_grainDensitySlider->setEnabled(hasGrain);
    m_grainDensitySpin->setEnabled(hasGrain);
    schedulePreviewUpdate();
}

void PieceCreatorDialog::updateSaveButtonState()
{
    if (m_saveButton) {
        m_saveButton->setEnabled(m_lastCheckValid && !m_nameEdit->text().trimmed().isEmpty());
    }
}

void PieceCreatorDialog::schedulePreviewUpdate()
{
    if (m_previewTimer) m_previewTimer->start();
}

void PieceCreatorDialog::updateValidationUi(const PieceSetGenerator::FontCheckResult& check)
{
    m_lastCheckValid = check.canGenerate();
    QStringList warnings;
    if (!check.fontValid) {
        warnings.append(check.errorMessage);
    } else {
        if (!check.emptyLabelPieces.isEmpty()) {
            warnings.append(tr("文字が空の駒: %1").arg(check.emptyLabelPieces.join(QStringLiteral(", "))));
        }
        if (!check.missingGlyphs.isEmpty()) {
            QStringList items;
            for (const auto& entry : check.missingGlyphs) {
                items.append(QStringLiteral("%1(%2)").arg(entry.pieceName, entry.missingChars));
            }
            warnings.append(tr("書体に含まれない文字: %1").arg(items.join(QStringLiteral(", "))));
        }
    }
    m_warningLabel->setText(warnings.join(QLatin1Char('\n')));
    m_warningLabel->setVisible(!warnings.isEmpty());
    updateSaveButtonState();
}

void PieceCreatorDialog::rebuildPreview()
{
    const PieceSetRecipe recipe = currentRecipe();
    const PieceSetGenerator::FontCheckResult check = PieceSetGenerator::checkFontAndLabels(recipe);
    updateValidationUi(check);
    m_imagePanel->setBaseRecipe(recipe);

    m_previewSet = check.fontValid
        ? PieceSetGenerator::renderPreviewSet(recipe)
        : PieceSetGenerator::PreviewSet{};

    if (m_previewSet.valid) {
        const PieceSetGenerator::PreviewSet snapshot = m_previewSet;
        m_preview->setPieceIconProvider([snapshot](Piece piece, bool flipped) {
            return snapshot.iconFor(piece, flipped);
        });
    } else {
        m_preview->setPieceIconProvider({});
    }
}

void PieceCreatorDialog::resetToDefaults()
{
    // 名前と、割り当てた画像は残す
    PieceSetRecipe defaults = PieceSetRecipe::defaultRecipe();
    defaults.name = m_nameEdit->text().trimmed();
    defaults.imageFaces = m_imagePanel->faces();
    populateFromRecipe(defaults);
    rebuildPreview();
}

void PieceCreatorDialog::saveAndAccept()
{
    const PieceSetRecipe recipe = currentRecipe();
    QString error;
    const QString styleId = PieceSetGenerator::savePack(recipe, m_overwriteStyleId, &error);
    if (styleId.isEmpty()) {
        AppNotice::show(this, AppNotice::Kind::Warning, windowTitle(), error);
        return;
    }
    m_savedStyleId = styleId;
    accept();
}
