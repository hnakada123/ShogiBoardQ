/// @file boardappearancedialog.cpp
/// @brief 対局画面の外観ダイアログの実装

#include "boardappearancedialog.h"
#include "appearancesettings.h"
#include "appnotice.h"
#include "boardappearance.h"
#include "boardappearancepreview.h"
#include "boardappearancesamples.h"
#include "custompiecemetadatadialog.h"
#include "custompiecepack.h"
#include "dialogfontscale.h"
#include "piececreatordialog.h"
#include "pieceimageprovider.h"
#include "piecesetgenerator.h"
#include "piecestylecatalog.h"

#include <QAction>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <optional>

namespace Samples = BoardAppearanceSamples;

namespace {

/// 元画像の無い画像の駒（書き出した駒セットを取り込んだもの）があれば、編集の前に知らせる
void noticeFixedImagePieces(QWidget* parent, const QString& title, const QStringList& pieces)
{
    if (pieces.isEmpty()) return;
    AppNotice::show(parent, AppNotice::Kind::Information, title,
                    BoardAppearanceDialog::tr("次の駒は元の画像が保存されていないため、画像の位置・大きさ・文字を変えられません"
                                              "（画像はそのまま残ります）。画像を選び直すことはできます。\n\n%1")
                        .arg(pieces.join(QStringLiteral(", "))));
}

} // namespace

BoardAppearanceDialog::BoardAppearanceDialog(QWidget* parent)
    : AppDialog(parent), m_picker(new QColorDialog(this))
{
    setWindowTitle(tr("対局画面の外観"));
    m_opening = BoardAppearance::instance().state();
    m_presets = BoardColorPresets::palettes();
    setMinimumSize(960, 640);
    auto* layout = new QVBoxLayout(this);
    auto* description = new QLabel(tr("駒・将棋盤・背景・駒台・対局者情報を自由に組み合わせられます。選択はすべての盤面に反映・保存されます。"), this);
    description->setWordWrap(true);
    layout->addWidget(description);
    m_presetLabel = new QLabel(this);
    m_presetLabel->setObjectName(QStringLiteral("boardColorPresetLabel"));
    m_presetCombo = new QComboBox(this);
    m_presetCombo->setObjectName(QStringLiteral("boardColorPresetCombo"));
    m_presetCombo->setPlaceholderText(tr("カスタム（個別に指定）"));
    m_presetCombo->setIconSize(QSize(120, 72));
    m_presetCombo->setMaxVisibleItems(5);
    m_presetLabel->setBuddy(m_presetCombo);
    connect(m_presetCombo, &QComboBox::activated, this, &BoardAppearanceDialog::applyPreset);
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &BoardAppearanceDialog::rebuildPresets);
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("boardColorTabs"));
    m_tabs->setTabPosition(QTabWidget::West);
    createColorPages();
    createAppearancePage();
    createWorkspace(layout);
    m_tabs->setCurrentIndex(qBound(0, AppearanceSettings::boardColorDialogTab(), m_tabs->count() - 1));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto* undo = buttons->addButton(tr("開いたときの外観に戻す"), QDialogButtonBox::ResetRole);
    undo->setObjectName(QStringLiteral("restoreOpeningAppearanceButton"));
    connect(undo, &QPushButton::clicked, this, &BoardAppearanceDialog::restoreOpeningAppearance);
    auto* reset = buttons->addButton(tr("標準色に戻す"), QDialogButtonBox::ResetRole);
    reset->setObjectName(QStringLiteral("resetBoardColorsButton"));
    connect(reset, &QPushButton::clicked, this, &BoardAppearanceDialog::restoreDefaults);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    m_picker->setObjectName(QStringLiteral("boardColorPicker"));
    m_picker->setOption(QColorDialog::DontUseNativeDialog);
    m_picker->setWindowModality(Qt::WindowModal);
    connect(m_picker, &QColorDialog::colorSelected, this, &BoardAppearanceDialog::applyColor);
    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged,
            this, &BoardAppearanceDialog::refreshButtons);
    rebuildPresets();
    refreshButtons();
    // 文字の大きさと、閉じたときに保存する大きさ（色の選択も同じ）
    DialogFontScale::Options dialogOptions;
    dialogOptions.size = AppearanceSettings::boardColorDialogSize;
    setupFontScale(AppearanceSettings::boardColorsDialogFontSize, dialogOptions);
    DialogFontScale::Options pickerOptions;
    pickerOptions.size = AppearanceSettings::boardColorPickerSize;
    DialogFontScale::install(m_picker, AppearanceSettings::colorPickerDialogFontSize, pickerOptions);
}

BoardAppearanceDialog::~BoardAppearanceDialog()
{
    AppearanceSettings::boardColorDialogTab.set(m_tabs->currentIndex());
    const int section = m_sections->currentIndex();
    if (section >= 0 && section < m_sectionIds.size()) AppearanceSettings::setAppearanceSection(m_sectionIds.at(section));
    AppearanceSettings::appearancePieceFilter.set(m_pieceFilter->currentData().toInt());
}

void BoardAppearanceDialog::createColorPages()
{
    auto page = [this](const QString& title, const QString& note = QString()) {
        auto* widget = new QWidget(m_tabs);
        auto* layout = new QVBoxLayout(widget);
        if (m_tabs->count() == 0) {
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
        m_tabs->addTab(widget, title);
        return form;
    };
    // 色の表（BoardColors::fields）の分類ごとに1つのタブ
    const QString transparentNote = tr("背景や枠線のアルファ値を0にすると透明になります。");
    std::optional<BoardColors::Group> group;
    QFormLayout* form = nullptr;
    for (const BoardColors::Field& field : BoardColors::fields()) {
        if (field.group != group) {
            group = field.group;
            switch (field.group) {
            case BoardColors::Group::Board: form = page(tr("盤・駒台")); break;
            case BoardColors::Group::Card:
                form = page(tr("カード全体"), tr("対局者名と持ち時間を囲むカードの色を設定します。"));
                break;
            case BoardColors::Group::Turn:
                form = page(tr("手番"), tr("「手番」バッジの色を設定します。") + QChar(0x0a) + transparentNote);
                break;
            case BoardColors::Group::Name: form = page(tr("対局者名"), transparentNote); break;
            case BoardColors::Group::Clock: form = page(tr("持ち時間"), transparentNote); break;
            }
        }
        addColorField(form, field);
    }
}

void BoardAppearanceDialog::addColorField(QFormLayout* form, const BoardColors::Field& field)
{
    const BoardColors::Member member = field.member;
    const QString label = QCoreApplication::translate("BoardAppearanceDialog", field.label);
    auto* button = new QPushButton(this);
    button->setObjectName(QString::fromLatin1(field.objectName));
    button->setAccessibleName(label);
    button->setMinimumHeight(36);
    button->setIconSize(QSize(36, 22));
    button->setAutoDefault(false);
    form->addRow(label, button);
    m_fields.append({button, member, label});
    connect(button, &QPushButton::clicked, this, &BoardAppearanceDialog::chooseColor);
}

void BoardAppearanceDialog::chooseColor()
{
    for (const auto& field : std::as_const(m_fields)) {
        if (field.button != sender()) continue;
        m_selectedMember = field.member;
        m_picker->setWindowTitle(tr("%1の色").arg(field.label));
        m_picker->setOption(QColorDialog::ShowAlphaChannel, BoardColors::supportsTransparency(field.member));
        m_picker->setCurrentColor(BoardAppearance::instance().colors().*field.member);
        m_picker->open();
        return;
    }
}

void BoardAppearanceDialog::applyColor(const QColor& color)
{
    if (!m_selectedMember || !color.isValid()) return;
    AppearanceState state = BoardAppearance::instance().state();
    state.colors.*m_selectedMember = color;
    BoardAppearance::instance().apply(state);
}

void BoardAppearanceDialog::refreshButtons()
{
    const auto colors = BoardAppearance::instance().colors();
    for (const auto& field : std::as_const(m_fields)) {
        const QColor color = colors.*field.member;
        field.button->setIcon(Samples::colorSwatch(color, palette().color(QPalette::Mid)));
        field.button->setText(color.name(color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb).toUpper());
    }
    syncPresetSelection();
}

void BoardAppearanceDialog::restoreDefaults()
{
    BoardAppearance::instance().setColors(BoardColors{});
}

void BoardAppearanceDialog::rebuildPresets()
{
    // 配色は駒のセットによらない。見本に描く駒と見出しの駒の名前だけを描き直す
    const QString style = BoardAppearance::instance().pieceStyle();
    m_presetLabel->setText(tr("%1に合うおすすめ配色").arg(PieceStyleCatalog::displayName(style)));
    const QSignalBlocker blocker(m_presetCombo);
    if (m_presetCombo->count() != m_presets.size()) {
        m_presetCombo->clear();
        for (const auto& preset : std::as_const(m_presets)) m_presetCombo->addItem(preset.name);
    }
    for (int i = 0; i < m_presetCombo->count(); ++i)
        m_presetCombo->setItemIcon(i, Samples::paletteSample(m_presets.at(i).colors, style));
    syncPresetSelection();
}

void BoardAppearanceDialog::applyPreset(int index)
{
    if (index < 0 || index >= m_presets.size()) return;
    AppearanceState state = BoardAppearance::instance().state();
    state.colors.setBoardPalette(m_presets.at(index).colors);
    BoardAppearance::instance().apply(state);
}

void BoardAppearanceDialog::syncPresetSelection()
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

// ============================================================
// 外観のページ（木目・影・駒の倍率）
// ============================================================

void BoardAppearanceDialog::createAppearancePage()
{
    auto* page = new QWidget(m_tabs);
    auto* layout = new QVBoxLayout(page);
    auto* description = new QLabel(tr("駒の大きさ・駒の影・木目を設定します。すべての将棋盤に反映・保存されます。"), page);
    description->setWordWrap(true);
    layout->addWidget(description);
    auto* form = new QFormLayout;
    m_pieceScale = new QSpinBox(page);
    m_pieceScale->setObjectName(QStringLiteral("boardPieceScale"));
    m_pieceScale->setRange(BoardVisuals::kMinPieceScale, BoardVisuals::kMaxPieceScale);
    m_pieceScale->setSuffix(QStringLiteral(" %"));
    form->addRow(tr("駒の大きさ"), m_pieceScale);
    layout->addLayout(form);
    m_woodGrain = new QCheckBox(tr("将棋盤の木目を表示する"), page);
    m_woodGrain->setObjectName(QStringLiteral("boardWoodGrain"));
    m_pieceShadow = new QCheckBox(tr("駒の影を表示する"), page);
    m_pieceShadow->setObjectName(QStringLiteral("boardPieceShadow"));
    layout->addWidget(m_woodGrain);
    layout->addWidget(m_pieceShadow);
    m_standWoodGrain = new QCheckBox(tr("駒台の木目を表示する"), page);
    m_standWoodGrain->setObjectName(QStringLiteral("standWoodGrain"));
    layout->addWidget(m_standWoodGrain);
    layout->addStretch();
    // 既存タブの保存済み番号を維持するため末尾に追加する。
    m_tabs->addTab(page, tr("外観"));
    refreshVisuals();
    connect(m_pieceScale, &QSpinBox::valueChanged, this, &BoardAppearanceDialog::applyVisuals);
    connect(m_woodGrain, &QCheckBox::toggled, this, &BoardAppearanceDialog::applyVisuals);
    connect(m_pieceShadow, &QCheckBox::toggled, this, &BoardAppearanceDialog::applyVisuals);
    connect(m_standWoodGrain, &QCheckBox::toggled, this, &BoardAppearanceDialog::applyVisuals);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged,
            this, &BoardAppearanceDialog::refreshVisuals);
}

void BoardAppearanceDialog::applyVisuals()
{
    BoardAppearance::instance().setVisuals({m_woodGrain->isChecked(), m_pieceShadow->isChecked(),
                                          m_pieceScale->value(), m_standWoodGrain->isChecked()});
}

void BoardAppearanceDialog::refreshVisuals()
{
    const auto visuals = BoardAppearance::instance().visuals();
    const QSignalBlocker blockGrain(m_woodGrain), blockShadow(m_pieceShadow), blockScale(m_pieceScale), blockStand(m_standWoodGrain);
    m_woodGrain->setChecked(visuals.woodGrain);
    m_pieceShadow->setChecked(visuals.pieceShadow);
    m_pieceScale->setValue(visuals.pieceScale);
    m_standWoodGrain->setChecked(visuals.standWoodGrain);
}

// ============================================================
// 盤と駒の組み合わせの一覧
// ============================================================

using Component = BoardAppearanceCatalog::Component;

void BoardAppearanceDialog::createWorkspace(QVBoxLayout* layout)
{
    auto* content = new QHBoxLayout;
    m_sections = new QTabWidget(this);
    m_sections->setObjectName(QStringLiteral("appearanceSections"));
    m_sections->setMinimumWidth(382);
    m_sections->setMaximumWidth(490);
    createPieceGalleryPage();
    createComponentGalleryPages();

    auto* details = new QScrollArea(m_sections);
    details->setWidgetResizable(true);
    details->setFrameShape(QFrame::NoFrame);
    details->setWidget(m_tabs);
    addSection(QStringLiteral("details"), details, tr("詳細"));
    // 英語など見出しが長い言語でも、既定の文字サイズでは6つのタブを切らずに並べる
    const int tabsWidth = m_sections->tabBar()->sizeHint().width() + 4;
    m_sections->setMinimumWidth(qMax(m_sections->minimumWidth(), tabsWidth));
    m_sections->setMaximumWidth(qMax(m_sections->maximumWidth(), tabsWidth));
    content->addWidget(m_sections, 2);

    createPreviewPane(content);
    layout->addLayout(content, 1);

    connect(m_pieceList, &QListWidget::currentRowChanged, this, &BoardAppearanceDialog::selectPiece);
    connect(m_pieceFilter, &QComboBox::currentIndexChanged, this, &BoardAppearanceDialog::filterPieces);
    connect(m_combinations, &QComboBox::activated, this, &BoardAppearanceDialog::applyCombination);
    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged, this, &BoardAppearanceDialog::syncCatalog);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged, this, &BoardAppearanceDialog::syncCatalog);
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &BoardAppearanceDialog::refreshCatalogIcons);
    m_sections->setCurrentIndex(qMax(0, static_cast<int>(m_sectionIds.indexOf(AppearanceSettings::appearanceSection()))));
    // 保存した分類（Family の値）の項目を選ぶ。項目の並びは分類の値の順とは限らない
    m_pieceFilter->setCurrentIndex(qMax(0, m_pieceFilter->findData(AppearanceSettings::appearancePieceFilter())));
    syncCatalog();
}

void BoardAppearanceDialog::createPieceGalleryPage()
{
    auto* piecePage = new QWidget(m_sections);
    auto* pieceLayout = new QVBoxLayout(piecePage);
    m_pieceFilter = new QComboBox(piecePage);
    m_pieceFilter->setObjectName(QStringLiteral("appearancePieceFilter"));
    // 項目のデータは PieceStyleCatalog::Family の値（0 は「すべて」）。並びは PieceStyleCatalog::filterFamilies()
    m_pieceFilter->addItem(tr("すべての駒（%1種類）").arg(PieceStyleCatalog::entries().size()), 0);
    for (const PieceStyleCatalog::Family family : PieceStyleCatalog::filterFamilies())
        m_pieceFilter->addItem(PieceStyleCatalog::familyName(family), static_cast<int>(family));
    pieceLayout->addWidget(m_pieceFilter);
    m_pieceList = Samples::createGallery(piecePage, QStringLiteral("appearancePieces"));
    m_pieceList->viewport()->installEventFilter(this);
    m_pieceSampleDelegate = new Samples::LazySampleDelegate([](const QModelIndex& index) {
        return Samples::pieceSample(index.data(Qt::UserRole).toString());
    }, m_pieceList);
    m_pieceList->setItemDelegate(m_pieceSampleDelegate);
    pieceLayout->addWidget(m_pieceList, 1);

    auto* customBar = new QHBoxLayout;
    m_createPieceButton = new QPushButton(tr("制作…"), piecePage);
    m_createPieceButton->setObjectName(QStringLiteral("createCustomPieceButton"));
    m_createPieceButton->setAutoDefault(false);
    connect(m_createPieceButton, &QPushButton::clicked, this, &BoardAppearanceDialog::createCustomPiece);
    customBar->addWidget(m_createPieceButton);

    m_importPieceButton = new QPushButton(tr("取り込み…"), piecePage);
    m_importPieceButton->setObjectName(QStringLiteral("importCustomPieceButton"));
    m_importPieceButton->setAutoDefault(false);
    connect(m_importPieceButton, &QPushButton::clicked, this, &BoardAppearanceDialog::importCustomPiece);
    customBar->addWidget(m_importPieceButton);

    m_managePieceButton = new QPushButton(tr("管理"), piecePage);
    m_managePieceButton->setObjectName(QStringLiteral("manageCustomPieceButton"));
    m_managePieceButton->setAutoDefault(false);
    auto* manageMenu = new QMenu(m_managePieceButton);
    m_editPieceRecipeAction = manageMenu->addAction(tr("駒を編集…"));
    connect(m_editPieceRecipeAction, &QAction::triggered, this, &BoardAppearanceDialog::editCustomPieceRecipe);
    m_duplicatePieceRecipeAction = manageMenu->addAction(tr("複製して編集…"));
    connect(m_duplicatePieceRecipeAction, &QAction::triggered, this, &BoardAppearanceDialog::duplicateCustomPieceRecipe);
    manageMenu->addSeparator();
    m_editCustomPieceAction = manageMenu->addAction(tr("情報を編集…"));
    connect(m_editCustomPieceAction, &QAction::triggered, this, &BoardAppearanceDialog::editCustomPieceMetadata);
    m_exportCustomPieceAction = manageMenu->addAction(tr("書き出し…"));
    connect(m_exportCustomPieceAction, &QAction::triggered, this, &BoardAppearanceDialog::exportCustomPiece);
    m_deleteCustomPieceAction = manageMenu->addAction(tr("削除…"));
    connect(m_deleteCustomPieceAction, &QAction::triggered, this, &BoardAppearanceDialog::deleteCustomPiece);
    manageMenu->addSeparator();
    auto* openFolderAction = manageMenu->addAction(tr("駒フォルダを開く"));
    connect(openFolderAction, &QAction::triggered, this, &BoardAppearanceDialog::openCustomPiecesFolder);
    auto* reloadAction = manageMenu->addAction(tr("再読み込み"));
    connect(reloadAction, &QAction::triggered, this, &BoardAppearanceDialog::reloadPieceStyles);
    manageMenu->addSeparator();
    auto* templateMenu = manageMenu->addMenu(tr("制作テンプレートを書き出す"));
    auto* svgTemplateAction = templateMenu->addAction(tr("SVG テンプレート…"));
    connect(svgTemplateAction, &QAction::triggered, this, &BoardAppearanceDialog::exportSvgTemplate);
    auto* pngTemplateAction = templateMenu->addAction(tr("PNG テンプレート（512px）…"));
    connect(pngTemplateAction, &QAction::triggered, this, &BoardAppearanceDialog::exportPngTemplate);
    m_managePieceButton->setMenu(manageMenu);
    customBar->addWidget(m_managePieceButton);
    customBar->addStretch();
    pieceLayout->addLayout(customBar);

    rebuildPieceGallery();
    addSection(QStringLiteral("pieces"), piecePage, tr("駒"));
}

void BoardAppearanceDialog::createComponentGalleryPages()
{
    struct ComponentSection {
        const char* id;
        Component component;
        QString title;
        QString note;
        const char* listName;
    };
    const auto count = [](Component component) { return BoardAppearanceCatalog::samples(component).size(); };
    const ComponentSection componentSections[] = {
        {"board", Component::Board, tr("将棋盤"), tr("%1の見本（%2種類）").arg(tr("将棋盤")).arg(count(Component::Board)),
         "appearanceBoards"},
        {"background", Component::Background, tr("背景"),
         tr("%1の見本（%2種類）").arg(tr("背景")).arg(count(Component::Background)), "appearanceBackgrounds"},
        {"stand", Component::Stand, tr("駒台"), tr("%1の見本（%2種類）").arg(tr("駒台")).arg(count(Component::Stand)),
         "appearanceStands"},
        {"information", Component::Information, tr("対局者情報"),
         tr("手番・対局者名・持ち時間の見本（%1種類）").arg(count(Component::Information)), "appearanceInformation"},
    };
    const QIcon placeholder = Samples::placeholder();
    for (const auto& section : componentSections) {
        const Component component = section.component;
        auto* page = new QWidget(m_sections);
        auto* column = new QVBoxLayout(page);
        auto* note = new QLabel(section.note, page);
        note->setWordWrap(true);
        column->addWidget(note);
        auto* list = Samples::createGallery(page, QString::fromLatin1(section.listName));
        list->viewport()->installEventFilter(this);
        list->setItemDelegate(new Samples::LazySampleDelegate([component](const QModelIndex& index) {
            return Samples::componentSample(component, BoardAppearanceCatalog::samples(component).at(index.row()),
                                            BoardAppearance::instance().pieceStyle());
        }, list));
        const auto samples = BoardAppearanceCatalog::samples(component);
        for (const auto& sample : samples)
            new QListWidgetItem(placeholder, sample.name, list);
        m_componentLists.at(static_cast<std::size_t>(component)) = list;
        column->addWidget(list);
        addSection(QString::fromLatin1(section.id), page, section.title);
        connect(list, &QListWidget::currentRowChanged, this, &BoardAppearanceDialog::selectComponent);
    }
}

void BoardAppearanceDialog::createPreviewPane(QHBoxLayout* content)
{
    auto* right = new QVBoxLayout;
    auto* recommendations = new QHBoxLayout;
    recommendations->addWidget(new QLabel(tr("おすすめの組み合わせ"), this));
    m_combinations = new QComboBox(this);
    m_combinations->setObjectName(QStringLiteral("appearanceCombination"));
    m_combinations->setPlaceholderText(tr("自由な組み合わせ"));
    for (const auto& combination : BoardAppearanceCatalog::combinations())
        m_combinations->addItem(BoardAppearanceCatalog::combinationName(combination));
    recommendations->addWidget(m_combinations, 1);
    right->addLayout(recommendations);

    auto* toolbar = new QHBoxLayout;
    toolbar->addWidget(new QLabel(tr("プレビュー"), this));
    toolbar->addStretch();
    auto* position = new QComboBox(this);
    position->setObjectName(QStringLiteral("appearancePreviewPosition"));
    position->addItems({tr("初期局面"), tr("成駒・持駒の見本")});
    toolbar->addWidget(position);
    auto* flip = new QPushButton(tr("盤面反転"), this);
    flip->setObjectName(QStringLiteral("appearancePreviewFlip"));
    flip->setCheckable(true);
    flip->setAutoDefault(false);
    toolbar->addWidget(flip);
    right->addLayout(toolbar);

    m_preview = new BoardAppearancePreview(this);
    DialogFontScale::exclude(m_preview);
    right->addWidget(m_preview, 1);
    m_selectionSummary = new QLabel(this);
    m_selectionSummary->setObjectName(QStringLiteral("appearanceSelectionSummary"));
    m_selectionSummary->setWordWrap(true);
    m_selectionSummary->setMinimumHeight(64);
    right->addWidget(m_selectionSummary);
    content->addLayout(right, 3);

    connect(position, &QComboBox::currentIndexChanged, m_preview, &BoardAppearancePreview::setPosition);
    connect(flip, &QPushButton::toggled, m_preview, &BoardAppearancePreview::setFlipped);
}

void BoardAppearanceDialog::selectPiece(int row)
{
    if (row < 0) return;
    BoardAppearance::instance().setPieceStyle(m_pieceList->item(row)->data(Qt::UserRole).toString());
}

void BoardAppearanceDialog::selectComponent(int row)
{
    if (row < 0) return;
    const QObject* source = sender();
    for (std::size_t i = 0; i < m_componentLists.size(); ++i) {
        if (m_componentLists.at(i) != source) continue;
        const auto component = static_cast<Component>(i);
        const auto samples = BoardAppearanceCatalog::samples(component);
        if (row >= samples.size()) return;
        AppearanceState state = BoardAppearance::instance().state();
        BoardAppearanceCatalog::apply(component, samples.at(row), state.colors, state.visuals);
        BoardAppearance::instance().apply(state);
        return;
    }
}

void BoardAppearanceDialog::filterPieces(int index)
{
    // 項目のデータが PieceStyleCatalog::Family の値（0 は「すべて」）
    if (index < 0 || index >= m_pieceFilter->count()) return;
    const int shown = m_pieceFilter->itemData(index).toInt();
    for (int row = 0; row < m_pieceList->count(); ++row) {
        auto* item = m_pieceList->item(row);
        const auto family = PieceStyleCatalog::family(item->data(Qt::UserRole).toString());
        item->setHidden(shown != 0 && static_cast<int>(family) != shown);
    }
}

void BoardAppearanceDialog::refreshCatalogIcons()
{
    // 盤・駒台の見本には選択中の駒を描くので、駒のセットが変わったら描き直す。
    for (auto* list : std::as_const(m_componentLists)) {
        static_cast<Samples::LazySampleDelegate*>(list->itemDelegate())->clear();
        list->viewport()->update();
    }
    syncCatalog();
}

void BoardAppearanceDialog::syncCatalog()
{
    const AppearanceState state = BoardAppearance::instance().state();
    const QSignalBlocker blockPieces(m_pieceList), blockCombinations(m_combinations);
    m_pieceList->setCurrentRow(static_cast<int>(PieceStyleCatalog::ids().indexOf(state.pieceStyle)));
    QString names[BoardAppearanceCatalog::kComponentCount];
    for (int i = 0; i < BoardAppearanceCatalog::kComponentCount; ++i) {
        const auto component = static_cast<Component>(i);
        QListWidget* list = m_componentLists.at(static_cast<std::size_t>(i));
        const QSignalBlocker blocker(list);
        const int selected = BoardAppearanceCatalog::selectedIndex(component, state);
        list->setCurrentRow(selected);
        names[i] = selected < 0 ? tr("カスタム") : BoardAppearanceCatalog::samples(component).at(selected).name;
    }
    QString pieceLabel = PieceStyleCatalog::displayName(state.pieceStyle);
    if (const auto entry = PieceStyleCatalog::findEntry(state.pieceStyle); entry && entry->isCustom) {
        QStringList meta;
        if (!entry->author.isEmpty()) meta.append(entry->author);
        if (!entry->license.isEmpty()) meta.append(entry->license);
        if (!meta.isEmpty()) pieceLabel += QStringLiteral("（%1）").arg(meta.join(QStringLiteral(" / ")));
    }
    m_selectionSummary->setText(tr("駒：%1\n将棋盤：%2　／　背景：%5\n駒台：%3　／　対局者情報：%4")
                                  .arg(pieceLabel,
                                       names[static_cast<int>(Component::Board)],
                                       names[static_cast<int>(Component::Stand)],
                                       names[static_cast<int>(Component::Information)],
                                       names[static_cast<int>(Component::Background)]));
    m_combinations->setCurrentIndex(BoardAppearanceCatalog::combinationIndex(state));
    updateCustomPieceActions();
}

void BoardAppearanceDialog::applyCombination(int index)
{
    const auto& combinations = BoardAppearanceCatalog::combinations();
    if (index < 0 || index >= combinations.size()) return;
    auto& appearance = BoardAppearance::instance();
    appearance.apply(BoardAppearanceCatalog::applied(combinations.at(index), appearance.state()));
}

void BoardAppearanceDialog::restoreOpeningAppearance()
{
    BoardAppearance::instance().apply(m_opening);
}

void BoardAppearanceDialog::rebuildPieceGallery()
{
    const QSignalBlocker blockList(m_pieceList);
    const QSignalBlocker blockFilter(m_pieceFilter);
    m_pieceList->clear();
    if (m_pieceSampleDelegate) m_pieceSampleDelegate->clear();

    const auto& entries = PieceStyleCatalog::entries();
    m_pieceFilter->setItemText(0, tr("すべての駒（%1種類）").arg(entries.size()));

    // 見本は描くときに作る。項目の大きさを揃えるため、同じ大きさの空の画像を全項目で共有する。
    const QIcon placeholder = Samples::placeholder();
    for (const auto& entry : entries) {
        const QString display = PieceStyleCatalog::displayName(entry.id);
        auto* item = new QListWidgetItem(placeholder, display, m_pieceList);
        item->setData(Qt::UserRole, entry.id);
        QStringList tooltipLines{display};
        if (entry.isCustom) {
            if (!entry.author.isEmpty()) tooltipLines.append(tr("作者: %1").arg(entry.author));
            if (!entry.license.isEmpty()) tooltipLines.append(tr("ライセンス: %1").arg(entry.license));
            if (!entry.description.isEmpty()) tooltipLines.append(entry.description);
        }
        item->setToolTip(tooltipLines.join(QLatin1Char('\n')));
    }
    filterPieces(m_pieceFilter->currentIndex());
}

void BoardAppearanceDialog::updateCustomPieceActions()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    const auto entry = PieceStyleCatalog::findEntry(style);
    const bool isCustom = entry.has_value() && entry->isCustom;
    const bool hasRecipe = isCustom && entry->hasGeneratorRecipe;
    if (m_editPieceRecipeAction) m_editPieceRecipeAction->setEnabled(hasRecipe);
    if (m_duplicatePieceRecipeAction) m_duplicatePieceRecipeAction->setEnabled(hasRecipe);
    if (m_editCustomPieceAction) m_editCustomPieceAction->setEnabled(isCustom);
    if (m_exportCustomPieceAction) m_exportCustomPieceAction->setEnabled(isCustom);
    if (m_deleteCustomPieceAction) m_deleteCustomPieceAction->setEnabled(isCustom);
}

void BoardAppearanceDialog::createCustomPiece()
{
    PieceCreatorDialog dialog(PieceSetRecipe::defaultRecipe(), QString(), this);
    if (dialog.exec() != QDialog::Accepted || dialog.savedStyleId().isEmpty()) return;

    rebuildPieceGallery();
    BoardAppearance::instance().setPieceStyle(dialog.savedStyleId());
    syncCatalog();
}

void BoardAppearanceDialog::editCustomPieceRecipe()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    QString error;
    QStringList fixedPieces;
    const auto recipe = PieceSetGenerator::loadRecipeFromPack(style, &error, &fixedPieces);
    if (!recipe) {
        AppNotice::show(this, AppNotice::Kind::Warning, tr("オリジナル駒を編集"), error);
        return;
    }
    noticeFixedImagePieces(this, tr("オリジナル駒を編集"), fixedPieces);

    PieceCreatorDialog dialog(*recipe, style, this);
    if (dialog.exec() != QDialog::Accepted) return;

    rebuildPieceGallery();
    rebuildPresets();
    refreshCatalogIcons();
}

void BoardAppearanceDialog::duplicateCustomPieceRecipe()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    QString error;
    QStringList fixedPieces;
    auto recipe = PieceSetGenerator::loadRecipeFromPack(style, &error, &fixedPieces);
    if (!recipe) {
        AppNotice::show(this, AppNotice::Kind::Warning, tr("オリジナル駒を複製"), error);
        return;
    }
    noticeFixedImagePieces(this, tr("オリジナル駒を複製"), fixedPieces);
    recipe->name = recipe->name.trimmed() + tr("（コピー）");

    PieceCreatorDialog dialog(*recipe, QString(), this);
    if (dialog.exec() != QDialog::Accepted || dialog.savedStyleId().isEmpty()) return;

    rebuildPieceGallery();
    BoardAppearance::instance().setPieceStyle(dialog.savedStyleId());
    syncCatalog();
}

void BoardAppearanceDialog::importCustomPiece()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("カスタム駒フォルダを選択"));
    if (dir.isEmpty()) return;

    QStringList errors;
    QString importedName;
    const QString styleId = CustomPiecePack::importFromDirectory(dir, &errors, &importedName);
    if (styleId.isEmpty()) {
        const QString message = tr("カスタム駒を取り込めませんでした。\n\n%1")
                                    .arg(errors.join(QLatin1Char('\n')));
        AppNotice::show(this, AppNotice::Kind::Warning, tr("カスタム駒の取り込み"), message);
        return;
    }

    rebuildPieceGallery();
    BoardAppearance::instance().setPieceStyle(styleId);
    syncCatalog();
    AppNotice::show(this, AppNotice::Kind::Information, tr("カスタム駒の取り込み"),
                    tr("カスタム駒「%1」を取り込みました。").arg(importedName));
}

void BoardAppearanceDialog::editCustomPieceMetadata()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    const auto entry = PieceStyleCatalog::findEntry(style);
    if (!entry || !entry->isCustom) return;

    CustomPiecePack::Metadata initial;
    initial.name = entry->name;
    initial.author = entry->author;
    initial.license = entry->license;
    initial.description = entry->description;
    initial.hasGeneratorRecipe = entry->hasGeneratorRecipe;

    CustomPieceMetadataDialog dialog(initial, this);
    if (dialog.exec() != QDialog::Accepted) return;

    QString error;
    if (!CustomPiecePack::updateMetadata(style, dialog.metadata(), &error)) {
        AppNotice::show(this, AppNotice::Kind::Warning, tr("カスタム駒の情報編集"), error);
        return;
    }
    rebuildPieceGallery();
    rebuildPresets();
    syncCatalog();
}

void BoardAppearanceDialog::exportCustomPiece()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    if (!CustomPiecePack::isCustomStyleId(style) || !PieceStyleCatalog::contains(style)) return;

    const QString dir = QFileDialog::getExistingDirectory(this, tr("書き出し先のフォルダを選択"));
    if (dir.isEmpty()) return;

    QString error;
    if (!CustomPiecePack::exportToDirectory(style, dir, &error)) {
        AppNotice::show(this, AppNotice::Kind::Warning, tr("カスタム駒の書き出し"), error);
        return;
    }
    const auto entry = PieceStyleCatalog::findEntry(style);
    QString message = tr("カスタム駒を書き出しました。\n%1").arg(dir);
    if (entry && entry->hasGeneratorRecipe) {
        message += QStringLiteral("\n\n")
            + tr("他者へ配布する場合は、使用したフォントと画像の利用条件を確認してください。");
    }
    AppNotice::show(this, AppNotice::Kind::Information, tr("カスタム駒の書き出し"), message);
}

void BoardAppearanceDialog::deleteCustomPiece()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    const auto entry = PieceStyleCatalog::findEntry(style);
    if (!entry || !entry->isCustom) return;

    QMessageBox confirm(QMessageBox::Warning, tr("カスタム駒の削除"),
                        tr("カスタム駒「%1」を削除しますか？\nこの操作は元に戻せません。").arg(entry->name),
                        QMessageBox::Yes | QMessageBox::No, this);
    confirm.setTextFormat(Qt::PlainText);
    confirm.setDefaultButton(QMessageBox::No);
    if (confirm.exec() != QMessageBox::Yes) return;

    QString error;
    if (!CustomPiecePack::removePack(style, &error)) {
        AppNotice::show(this, AppNotice::Kind::Warning, tr("カスタム駒の削除"), error);
        return;
    }
    rebuildPieceGallery();
    rebuildPresets();
    syncCatalog();
}

void BoardAppearanceDialog::openCustomPiecesFolder()
{
    const QString root = PieceStyleCatalog::customPiecesDirectory();
    if (root.isEmpty()) return;
    QDir().mkpath(root);
    QDesktopServices::openUrl(QUrl::fromLocalFile(root));
}

void BoardAppearanceDialog::reloadPieceStyles()
{
    PieceStyleCatalog::reload();
    PieceImageProvider::instance().clearCache();
    BoardAppearance::instance().notifyPieceStyleReloaded();
    rebuildPieceGallery();
    rebuildPresets();
    refreshCatalogIcons();
}

void BoardAppearanceDialog::exportSvgTemplate()
{
    exportTemplateWithFormat(false);
}

void BoardAppearanceDialog::exportPngTemplate()
{
    exportTemplateWithFormat(true);
}

void BoardAppearanceDialog::exportTemplateWithFormat(bool pngFormat)
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("テンプレートの書き出し先フォルダを選択"));
    if (dir.isEmpty()) return;

    QString error;
    const auto fmt = pngFormat ? CustomPiecePack::TemplateFormat::Png : CustomPiecePack::TemplateFormat::Svg;
    if (!CustomPiecePack::exportTemplate(dir, fmt, &error)) {
        AppNotice::show(this, AppNotice::Kind::Warning, tr("制作テンプレートの書き出し"), error);
        return;
    }
    AppNotice::show(this, AppNotice::Kind::Information, tr("制作テンプレートの書き出し"),
                    tr("制作テンプレートを書き出しました。\n%1").arg(dir));
}

void BoardAppearanceDialog::addSection(const QString& id, QWidget* page, const QString& title)
{
    m_sections->addTab(page, title);
    m_sectionIds.append(id);
}

bool BoardAppearanceDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Resize || event->type() == QEvent::FontChange) {
        auto* viewport = qobject_cast<QWidget*>(watched);
        auto* list = viewport ? qobject_cast<QListWidget*>(viewport->parentWidget()) : nullptr;
        if (list) {
            // 言語に依存しないセル最小幅（既定サイズでは 164px、文字拡大時は行高に比例して広げる）
            const int cellWidth = qMax(164, list->fontMetrics().height() * 8 + 32);
            const int columns = qMax(1, viewport->width() / cellWidth);
            const int cellHeight = list->iconSize().height() + list->fontMetrics().lineSpacing() * 2 + 24;
            list->setGridSize(QSize(viewport->width() / columns - 2 * list->spacing(), cellHeight));
        }
    }
    return QDialog::eventFilter(watched, event);
}
