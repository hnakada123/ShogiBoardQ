/// @file piececreatordialog.cpp
/// @brief アプリ内「オリジナル駒を制作」ダイアログの実装

#include "piececreatordialog.h"

#include "appearancesettings.h"
#include "appnotice.h"
#include "boardappearancepreview.h"
#include "boardpreviewpane.h"
#include "dialogfontscale.h"
#include "piececreatorbasictab.h"
#include "piececreatorsurfacetab.h"
#include "pieceimagepanel.h"

#include <QColorDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QVBoxLayout>

namespace {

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
    , m_overwriteStyleId(overwriteStyleId)
    , m_colorPicker(new QColorDialog(this))
    , m_previewTimer(new QTimer(this))
{
    setWindowTitle(m_overwriteStyleId.isEmpty() ? tr("オリジナル駒を制作") : tr("オリジナル駒を編集"));
    setMinimumSize(940, 620);

    m_colorPicker->setObjectName(QStringLiteral("pieceCreatorColorPicker"));
    m_colorPicker->setOption(QColorDialog::DontUseNativeDialog);
    m_colorPicker->setWindowModality(Qt::WindowModal);

    m_previewTimer->setSingleShot(true);
    m_previewTimer->setInterval(35);
    connect(m_previewTimer, &QTimer::timeout, this, &PieceCreatorDialog::rebuildPreview);

    auto* root = new QVBoxLayout(this);
    auto* content = new QHBoxLayout;

    m_controlTabs = new QTabWidget(this);
    m_controlTabs->setObjectName(QStringLiteral("pieceCreatorTabs"));
    m_controlTabs->setMinimumWidth(410);
    m_controlTabs->setMaximumWidth(520);

    m_basicTab = new PieceCreatorBasicTab(m_controlTabs);
    connect(m_basicTab, &PieceCreatorBasicTab::changed, this, &PieceCreatorDialog::schedulePreviewUpdate);
    connect(m_basicTab, &PieceCreatorBasicTab::nameChanged, this, &PieceCreatorDialog::updateSaveButtonState);
    connect(m_basicTab, &PieceCreatorBasicTab::letteringPresetActivated,
            this, &PieceCreatorDialog::applyLetteringPreset);
    m_controlTabs->addTab(wrapScrollPage(m_controlTabs, m_basicTab, QStringLiteral("pieceCreatorBasicScroll")),
                          tr("書体・文字"));

    m_surfaceTab = new PieceCreatorSurfaceTab(m_colorPicker, m_controlTabs);
    connect(m_surfaceTab, &PieceCreatorSurfaceTab::changed, this, &PieceCreatorDialog::schedulePreviewUpdate);
    m_controlTabs->addTab(wrapScrollPage(m_controlTabs, m_surfaceTab, QStringLiteral("pieceCreatorSurfaceScroll")),
                          tr("駒面・木目・配色"));

    m_imagePanel = new PieceImagePanel(m_controlTabs);
    m_imagePanel->setObjectName(QStringLiteral("pieceCreatorImagePanel"));
    connect(m_imagePanel, &PieceImagePanel::changed, this, &PieceCreatorDialog::schedulePreviewUpdate);
    m_controlTabs->addTab(wrapScrollPage(m_controlTabs, m_imagePanel, QStringLiteral("pieceCreatorImageScroll")),
                          tr("画像の駒"));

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

    populateFromRecipe(initial);
    rebuildPreview();

    DialogFontScale::Options opts;
    opts.size = AppearanceSettings::pieceCreatorDialogSize;
    setupFontScale(AppearanceSettings::pieceCreatorDialogFontSize, opts);
    DialogFontScale::Options pickerOpts;
    pickerOpts.size = AppearanceSettings::boardColorPickerSize;
    DialogFontScale::install(m_colorPicker, AppearanceSettings::colorPickerDialogFontSize, pickerOpts);
}

void PieceCreatorDialog::buildPreviewPane(QHBoxLayout* content)
{
    BoardPreviewPane::Config config;
    config.previewLabel = tr("プレビュー");
    config.initialPositionLabel = tr("初期局面");
    config.samplePositionLabel = tr("成駒・持駒の見本");
    config.flipLabel = tr("盤面反転");
    config.positionObjectName = QStringLiteral("pieceCreatorPreviewPosition");
    config.flipObjectName = QStringLiteral("pieceCreatorPreviewFlip");
    config.previewObjectName = QStringLiteral("pieceCreatorPreview");
    m_previewPane = new BoardPreviewPane(config, this);

    auto* licenseNotice = new QLabel(
        tr("保存した駒は、文字の駒は文字をパス化した SVG、画像の駒は PNG として書き出されます。"
           "他者へ配布する場合は、使用したフォントと画像の利用条件を確認してください。"),
        m_previewPane);
    licenseNotice->setObjectName(QStringLiteral("pieceCreatorLicenseNotice"));
    licenseNotice->setWordWrap(true);
    licenseNotice->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    m_previewPane->addFooterWidget(licenseNotice);

    content->addWidget(m_previewPane, 3);
}

void PieceCreatorDialog::populateFromRecipe(const PieceSetRecipe& recipe)
{
    m_basicTab->applyRecipe(recipe);
    m_surfaceTab->applyRecipe(recipe);
    m_imagePanel->setFaces(recipe.imageFaces);
}

PieceSetRecipe PieceCreatorDialog::currentRecipe() const
{
    PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
    m_basicTab->writeToRecipe(recipe);
    m_surfaceTab->writeToRecipe(recipe);
    recipe.imageFaces = m_imagePanel->faces();
    return recipe;
}

void PieceCreatorDialog::applyLetteringPreset(int index)
{
    if (index < 0 || index >= static_cast<int>(PieceSetRecipe::LetteringPreset::Count)) return;
    // 文字と、表記に合う書体・肉付けを入れ替える（ほかの欄は今の値のまま）
    PieceSetRecipe recipe = currentRecipe();
    recipe.applyLetteringPreset(static_cast<PieceSetRecipe::LetteringPreset>(index));
    populateFromRecipe(recipe);
    schedulePreviewUpdate();
}

void PieceCreatorDialog::updateSaveButtonState()
{
    if (m_saveButton) {
        m_saveButton->setEnabled(m_lastCheckValid && !m_basicTab->nameText().isEmpty());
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
    m_basicTab->setValidationWarnings(warnings);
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

    BoardAppearancePreview* preview = m_previewPane->preview();
    if (m_previewSet.valid) {
        const PieceSetGenerator::PreviewSet snapshot = m_previewSet;
        preview->setPieceIconProvider([snapshot](Piece piece, bool flipped) {
            return snapshot.iconFor(piece, flipped);
        });
    } else {
        preview->setPieceIconProvider({});
    }
}

void PieceCreatorDialog::resetToDefaults()
{
    // 名前と、割り当てた画像は残す
    PieceSetRecipe defaults = PieceSetRecipe::defaultRecipe();
    defaults.name = m_basicTab->nameText();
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
