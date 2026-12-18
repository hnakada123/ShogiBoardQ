/// @file boardappearancedialog.cpp
/// @brief 対局画面の外観ダイアログの実装

#include "boardappearancedialog.h"

#include "appearancedetailstab.h"
#include "appearancepiecetab.h"
#include "appearancesettings.h"
#include "boardappearance.h"
#include "boardappearancesamples.h"
#include "boardpreviewpane.h"
#include "dialogfontscale.h"
#include "piecestylecatalog.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

namespace Samples = BoardAppearanceSamples;
using Component = BoardAppearanceCatalog::Component;

BoardAppearanceDialog::BoardAppearanceDialog(QWidget* parent)
    : AppDialog(parent)
    , m_picker(new QColorDialog(this))
{
    setWindowTitle(tr("対局画面の外観"));
    m_opening = BoardAppearance::instance().state();
    setMinimumSize(960, 640);

    m_picker->setObjectName(QStringLiteral("boardColorPicker"));
    m_picker->setOption(QColorDialog::DontUseNativeDialog);
    m_picker->setWindowModality(Qt::WindowModal);

    auto* layout = new QVBoxLayout(this);
    auto* description = new QLabel(
        tr("駒・将棋盤・背景・駒台・対局者情報を自由に組み合わせられます。選択はすべての盤面に反映・保存されます。"),
        this);
    description->setWordWrap(true);
    layout->addWidget(description);

    createWorkspace(layout);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    auto* undo = buttons->addButton(tr("開いたときの外観に戻す"), QDialogButtonBox::ResetRole);
    undo->setObjectName(QStringLiteral("restoreOpeningAppearanceButton"));
    connect(undo, &QPushButton::clicked, this, &BoardAppearanceDialog::restoreOpeningAppearance);
    auto* reset = buttons->addButton(tr("標準色に戻す"), QDialogButtonBox::ResetRole);
    reset->setObjectName(QStringLiteral("resetBoardColorsButton"));
    connect(reset, &QPushButton::clicked, this, &BoardAppearanceDialog::restoreDefaults);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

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
    AppearanceSettings::boardColorDialogTab.set(m_detailsTab->currentIndex());
    const int section = m_sections->currentIndex();
    if (section >= 0 && section < m_sectionIds.size()) {
        AppearanceSettings::setAppearanceSection(m_sectionIds.at(section));
    }
    AppearanceSettings::appearancePieceFilter.set(m_pieceTab->currentFilterFamilyValue());
}

void BoardAppearanceDialog::restoreDefaults()
{
    BoardAppearance::instance().setColors(BoardColors{});
}

void BoardAppearanceDialog::createWorkspace(QVBoxLayout* layout)
{
    auto* content = new QHBoxLayout;
    m_sections = new QTabWidget(this);
    m_sections->setObjectName(QStringLiteral("appearanceSections"));
    m_sections->setMinimumWidth(382);
    m_sections->setMaximumWidth(490);

    m_pieceTab = new AppearancePieceTab(m_sections);
    addSection(QStringLiteral("pieces"), m_pieceTab, tr("駒"));
    createComponentGalleryPages();

    auto* details = new QScrollArea(m_sections);
    details->setWidgetResizable(true);
    details->setFrameShape(QFrame::NoFrame);
    m_detailsTab = new AppearanceDetailsTab(m_picker, details);
    m_detailsTab->setCurrentIndex(qBound(0, AppearanceSettings::boardColorDialogTab(), m_detailsTab->count() - 1));
    details->setWidget(m_detailsTab);
    addSection(QStringLiteral("details"), details, tr("詳細"));

    // 英語など見出しが長い言語でも、既定の文字サイズでは6つのタブを切らずに並べる
    const int tabsWidth = m_sections->tabBar()->sizeHint().width() + 4;
    m_sections->setMinimumWidth(qMax(m_sections->minimumWidth(), tabsWidth));
    m_sections->setMaximumWidth(qMax(m_sections->maximumWidth(), tabsWidth));
    content->addWidget(m_sections, 2);

    createPreviewPane(content);
    layout->addLayout(content, 1);

    connect(m_combinations, &QComboBox::activated, this, &BoardAppearanceDialog::applyCombination);
    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged, this, &BoardAppearanceDialog::syncCatalog);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged, this, &BoardAppearanceDialog::syncCatalog);
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &BoardAppearanceDialog::refreshCatalogIcons);

    m_sections->setCurrentIndex(
        qMax(0, static_cast<int>(m_sectionIds.indexOf(AppearanceSettings::appearanceSection()))));
    // 保存した分類（Family の値）の項目を選ぶ。項目の並びは分類の値の順とは限らない
    m_pieceTab->setFilterFamilyValue(AppearanceSettings::appearancePieceFilter());
    syncCatalog();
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
        Samples::installResponsiveGrid(list);
        list->setItemDelegate(new Samples::LazySampleDelegate([component](const QModelIndex& index) {
            return Samples::componentSample(component, BoardAppearanceCatalog::samples(component).at(index.row()),
                                            BoardAppearance::instance().pieceStyle());
        }, list));
        const auto samples = BoardAppearanceCatalog::samples(component);
        for (const auto& sample : samples) {
            new QListWidgetItem(placeholder, sample.name, list);
        }
        m_componentLists.at(static_cast<std::size_t>(component)) = list;
        column->addWidget(list);
        addSection(QString::fromLatin1(section.id), page, section.title);
        connect(list, &QListWidget::currentRowChanged, this, &BoardAppearanceDialog::selectComponent);
    }
}

void BoardAppearanceDialog::createPreviewPane(QHBoxLayout* content)
{
    BoardPreviewPane::Config config;
    config.previewLabel = tr("プレビュー");
    config.initialPositionLabel = tr("初期局面");
    config.samplePositionLabel = tr("成駒・持駒の見本");
    config.flipLabel = tr("盤面反転");
    config.positionObjectName = QStringLiteral("appearancePreviewPosition");
    config.flipObjectName = QStringLiteral("appearancePreviewFlip");
    m_previewPane = new BoardPreviewPane(config, this);

    auto* recommendations = new QHBoxLayout;
    recommendations->addWidget(new QLabel(tr("おすすめの組み合わせ"), m_previewPane));
    m_combinations = new QComboBox(m_previewPane);
    m_combinations->setObjectName(QStringLiteral("appearanceCombination"));
    m_combinations->setPlaceholderText(tr("自由な組み合わせ"));
    for (const auto& combination : BoardAppearanceCatalog::combinations()) {
        m_combinations->addItem(BoardAppearanceCatalog::combinationName(combination));
    }
    recommendations->addWidget(m_combinations, 1);
    m_previewPane->insertTopLayout(recommendations);

    m_selectionSummary = new QLabel(m_previewPane);
    m_selectionSummary->setObjectName(QStringLiteral("appearanceSelectionSummary"));
    m_selectionSummary->setWordWrap(true);
    m_selectionSummary->setMinimumHeight(64);
    m_previewPane->addFooterWidget(m_selectionSummary);

    content->addWidget(m_previewPane, 3);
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
    m_pieceTab->syncSelection();
    const QSignalBlocker blockCombinations(m_combinations);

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

void BoardAppearanceDialog::addSection(const QString& id, QWidget* page, const QString& title)
{
    m_sections->addTab(page, title);
    m_sectionIds.append(id);
}
