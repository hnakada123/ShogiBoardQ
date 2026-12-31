/// @file kifulibrarydialog.cpp
/// @brief SQLite＋戦型自動判定による棋譜ライブラリ・同一局面検索・個人戦績ダイアログの実装

#include "kifulibrarydialog.h"

#include "apptheme.h"
#include "automationmeta.h"
#include "columnwidthmemory.h"
#include "dialogfontscale.h"
#include "dialogutils.h"
#include "fontsizehelper.h"
#include "gamesettings.h"
#include "kifulibrarysession.h"
#include "kifulibrarystatswidget.h"
#include "kifulibrarytablemodel.h"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableView>
#include <QVBoxLayout>

namespace {
constexpr QSize kMinimumDialogSize{640, 440};
} // namespace

KifuLibraryDialog::KifuLibraryDialog(KifuLibrarySession* library, QWidget* parent)
    : AppDialog(parent)
    , m_library(library)
{
    Q_ASSERT(m_library);
    setObjectName(QStringLiteral("kifuLibraryDialog"));
    setWindowTitle(tr("棋譜ライブラリ・個人戦績"));
    setMinimumSize(kMinimumDialogSize);

    buildUi();
    connect(m_library, &KifuLibrarySession::libraryChanged, this, &KifuLibraryDialog::refreshAll);
    connect(m_library, &KifuLibrarySession::scanningChanged, this, &KifuLibraryDialog::refreshFolderControls);
    connect(m_library, &KifuLibrarySession::progressChanged, this, &KifuLibraryDialog::refreshScanProgress);
    connect(m_library, &KifuLibrarySession::openingTitlesChanged, this, &KifuLibraryDialog::refreshOpeningTitles);

    m_statsWidget->setPlayerNamesText(GameSettings::kifuLibraryPlayerNames());
    refreshOpeningTitles();
    refreshAll();
    applyTableMetrics();
}

void KifuLibraryDialog::buildUi()
{
    QVBoxLayout* root = contentLayout();
    root->setSpacing(8);

    root->addWidget(buildFolderSection());

    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("kifuLibraryTabs"));
    m_tabs->addTab(buildSearchTab(), tr("棋譜一覧・検索"));

    m_statsWidget = new KifuLibraryStatsWidget(&m_library->index(), this);
    connect(m_statsWidget, &KifuLibraryStatsWidget::openingFilterRequested,
            this, &KifuLibraryDialog::onOpeningFilterRequestedFromStats);
    m_tabs->addTab(m_statsWidget, tr("個人戦績・戦型別勝率"));
    root->addWidget(m_tabs, 1);

    buildFooter(root);
    standardizeAppearance();
}

QWidget* KifuLibraryDialog::buildFolderSection()
{
    auto* box = new QFrame(this);
    AppTheme::setRole(box, AppTheme::Role::PlainBox);
    auto* layout = new QHBoxLayout(box);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(6);

    auto* label = new QLabel(tr("対象フォルダ:"), box);
    m_folderBar.combo = new QComboBox(box);
    m_folderBar.combo->setObjectName(QStringLiteral("kifuLibraryFolderCombo"));
    m_folderBar.combo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    AutomationMeta::setAccess(m_folderBar.combo, AutomationMeta::Access::Forbidden);
    label->setBuddy(m_folderBar.combo);

    m_folderBar.addBtn = new QPushButton(tr("フォルダを追加…"), box);
    m_folderBar.addBtn->setObjectName(QStringLiteral("kifuLibraryAddFolderBtn"));
    AutomationMeta::setAccess(m_folderBar.addBtn, AutomationMeta::Access::Forbidden);
    AppTheme::setRole(m_folderBar.addBtn, AppTheme::Role::SecondaryAction);
    connect(m_folderBar.addBtn, &QPushButton::clicked, this, &KifuLibraryDialog::onAddFolderClicked);

    m_folderBar.removeBtn = new QPushButton(tr("解除"), box);
    m_folderBar.removeBtn->setObjectName(QStringLiteral("kifuLibraryRemoveFolderBtn"));
    m_folderBar.removeBtn->setToolTip(tr("選択中のフォルダを監視対象から外し、その配下の索引を整理します"));
    AutomationMeta::setAccess(m_folderBar.removeBtn, AutomationMeta::Access::Forbidden);
    AppTheme::setRole(m_folderBar.removeBtn, AppTheme::Role::SecondaryAction);
    connect(m_folderBar.removeBtn, &QPushButton::clicked, this, &KifuLibraryDialog::onRemoveFolderClicked);

    m_folderBar.rescanBtn = new QPushButton(tr("再スキャン"), box);
    m_folderBar.rescanBtn->setObjectName(QStringLiteral("kifuLibraryRescanBtn"));
    m_folderBar.rescanBtn->setToolTip(tr("登録フォルダ内の新規・更新棋譜を差分解析して索引を更新します"));
    AppTheme::setRole(m_folderBar.rescanBtn, AppTheme::Role::PrimaryAction);
    connect(m_folderBar.rescanBtn, &QPushButton::clicked, m_library, &KifuLibrarySession::startScan);

    m_folderBar.statusLabel = new QLabel(box);
    m_folderBar.statusLabel->setObjectName(QStringLiteral("kifuLibraryStatusLabel"));
    m_folderBar.statusLabel->setTextFormat(Qt::PlainText);

    m_folderBar.progressBar = new QProgressBar(box);
    m_folderBar.progressBar->setObjectName(QStringLiteral("kifuLibraryProgressBar"));
    m_folderBar.progressBar->setFixedWidth(120);
    m_folderBar.progressBar->hide();

    layout->addWidget(label);
    layout->addWidget(m_folderBar.combo, 1);
    layout->addWidget(m_folderBar.addBtn);
    layout->addWidget(m_folderBar.removeBtn);
    layout->addWidget(m_folderBar.rescanBtn);
    layout->addSpacing(6);
    layout->addWidget(m_folderBar.statusLabel);
    layout->addWidget(m_folderBar.progressBar);
    return box;
}

void KifuLibraryDialog::buildSearchFilters(QVBoxLayout* layout, QWidget* page)
{
    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(4);
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);

    auto* playerLabel = new QLabel(tr("対局者:"), page);
    m_filters.playerEdit = new QLineEdit(page);
    m_filters.playerEdit->setObjectName(QStringLiteral("kifuLibraryPlayerEdit"));
    m_filters.playerEdit->setPlaceholderText(tr("先手・後手の名前"));
    m_filters.playerEdit->setClearButtonEnabled(true);
    playerLabel->setBuddy(m_filters.playerEdit);
    connect(m_filters.playerEdit, &QLineEdit::textChanged, this, &KifuLibraryDialog::runSearch);

    auto* keywordLabel = new QLabel(tr("検索語:"), page);
    m_filters.keywordEdit = new QLineEdit(page);
    m_filters.keywordEdit->setObjectName(QStringLiteral("kifuLibraryKeywordEdit"));
    m_filters.keywordEdit->setPlaceholderText(tr("棋戦名・ファイル名など"));
    m_filters.keywordEdit->setClearButtonEnabled(true);
    keywordLabel->setBuddy(m_filters.keywordEdit);
    connect(m_filters.keywordEdit, &QLineEdit::textChanged, this, &KifuLibraryDialog::runSearch);

    grid->addWidget(playerLabel, 0, 0);
    grid->addWidget(m_filters.playerEdit, 0, 1);
    grid->addWidget(keywordLabel, 0, 2);
    grid->addWidget(m_filters.keywordEdit, 0, 3);

    auto* row2 = new QHBoxLayout();
    row2->setSpacing(6);

    auto* openingLabel = new QLabel(tr("戦型・囲い:"), page);
    m_filters.openingCombo = new QComboBox(page);
    m_filters.openingCombo->setObjectName(QStringLiteral("kifuLibraryOpeningCombo"));
    openingLabel->setBuddy(m_filters.openingCombo);
    connect(m_filters.openingCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &KifuLibraryDialog::runSearch);

    auto* handicapLabel = new QLabel(tr("手合割:"), page);
    m_filters.handicapCombo = new QComboBox(page);
    m_filters.handicapCombo->setObjectName(QStringLiteral("kifuLibraryHandicapCombo"));
    handicapLabel->setBuddy(m_filters.handicapCombo);
    connect(m_filters.handicapCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &KifuLibraryDialog::runSearch);

    auto* resultLabel = new QLabel(tr("結果:"), page);
    m_filters.resultCombo = new QComboBox(page);
    m_filters.resultCombo->setObjectName(QStringLiteral("kifuLibraryResultCombo"));
    m_filters.resultCombo->addItem(tr("すべて"), static_cast<int>(KifuLibraryQuery::ResultFilter::All));
    m_filters.resultCombo->addItem(tr("▲先手／下手勝ち"), static_cast<int>(KifuLibraryQuery::ResultFilter::BlackWin));
    m_filters.resultCombo->addItem(tr("△後手／上手勝ち"), static_cast<int>(KifuLibraryQuery::ResultFilter::WhiteWin));
    m_filters.resultCombo->addItem(tr("引分・その他"), static_cast<int>(KifuLibraryQuery::ResultFilter::DrawOrOther));
    resultLabel->setBuddy(m_filters.resultCombo);
    connect(m_filters.resultCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &KifuLibraryDialog::runSearch);

    m_filters.samePositionCheck = new QCheckBox(tr("現在の盤面と同一局面を含む"), page);
    m_filters.samePositionCheck->setObjectName(QStringLiteral("kifuLibrarySamePosCheck"));
    m_filters.samePositionCheck->setToolTip(tr("メイン画面で現在表示している局面が本譜に現れる棋譜だけを検索します"));
    m_filters.samePositionCheck->setEnabled(!m_currentBoardSfen.isEmpty());
    connect(m_filters.samePositionCheck, &QCheckBox::toggled, this, &KifuLibraryDialog::runSearch);

    m_filters.clearBtn = new QPushButton(tr("条件クリア"), page);
    m_filters.clearBtn->setObjectName(QStringLiteral("kifuLibraryClearFilterBtn"));
    AppTheme::setRole(m_filters.clearBtn, AppTheme::Role::SecondaryAction);
    connect(m_filters.clearBtn, &QPushButton::clicked, this, &KifuLibraryDialog::clearFilters);

    row2->addWidget(openingLabel);
    row2->addWidget(m_filters.openingCombo);
    row2->addWidget(handicapLabel);
    row2->addWidget(m_filters.handicapCombo);
    row2->addWidget(resultLabel);
    row2->addWidget(m_filters.resultCombo);
    row2->addWidget(m_filters.samePositionCheck);
    row2->addStretch();
    row2->addWidget(m_filters.clearBtn);

    layout->addLayout(grid);
    layout->addLayout(row2);
}

QWidget* KifuLibraryDialog::buildSearchTab()
{
    auto* page = new QWidget(this);
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 6, 6, 6);
    layout->setSpacing(6);
    buildSearchFilters(layout, page);

    m_emptyHint = DialogUtils::wrappedLabel(
        tr("まだ棋譜がありません。対局が終わると、自動保存した棋譜がここに載ります。\n"
           "手元の棋譜は「フォルダを追加…」で登録できます。"), page);
    m_emptyHint->setObjectName(QStringLiteral("kifuLibraryEmptyHint"));
    AppTheme::setRole(m_emptyHint, AppTheme::Role::InfoBanner);
    layout->addWidget(m_emptyHint);

    m_tableModel = new KifuLibraryTableModel(this);
    m_tableView = new QTableView(page);
    m_tableView->setObjectName(QStringLiteral("kifuLibraryTableView"));
    AutomationMeta::setAccess(m_tableView, AutomationMeta::Access::Forbidden);
    m_tableView->setModel(m_tableModel);
    m_tableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_tableView->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tableView->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_tableView->setAlternatingRowColors(true);
    m_tableView->verticalHeader()->setVisible(false);

    QHeaderView* header = m_tableView->horizontalHeader();
    header->setSectionResizeMode(QHeaderView::Interactive);
    header->setStretchLastSection(true);
    m_columnWidths = new ColumnWidthMemory(header, GameSettings::kifuLibraryColumnWidths(),
                                           KifuLibraryTableModel::ColumnCount);
    connect(m_tableView->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &KifuLibraryDialog::onTableSelectionChanged);
    connect(m_tableView, &QTableView::doubleClicked, this, &KifuLibraryDialog::onTableDoubleClicked);
    layout->addWidget(m_tableView, 1);
    return page;
}

void KifuLibraryDialog::buildFooter(QVBoxLayout* root)
{
    auto* footer = new QHBoxLayout();
    auto* btnDec = new QPushButton(QStringLiteral("A-"), this);
    auto* btnInc = new QPushButton(QStringLiteral("A+"), this);
    btnDec->setObjectName(QStringLiteral("kifuLibraryFontDecrease"));
    btnInc->setObjectName(QStringLiteral("kifuLibraryFontIncrease"));

    m_openRecordBtn = new QPushButton(tr("メイン画面で開く"), this);
    m_openRecordBtn->setObjectName(QStringLiteral("kifuLibraryOpenBtn"));
    AutomationMeta::setAccess(m_openRecordBtn, AutomationMeta::Access::Forbidden);
    AppTheme::setRole(m_openRecordBtn, AppTheme::Role::PrimaryAction);
    m_openRecordBtn->setEnabled(false);
    connect(m_openRecordBtn, &QPushButton::clicked, this, &KifuLibraryDialog::onOpenSelectedClicked);

    auto* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    footer->addWidget(btnDec);
    footer->addWidget(btnInc);
    footer->addStretch();
    footer->addWidget(m_openRecordBtn);
    footer->addWidget(buttonBox);
    root->addLayout(footer);

    DialogFontScale::Options fontOpts;
    fontOpts.decrease = btnDec;
    fontOpts.increase = btnInc;
    fontOpts.size = GameSettings::kifuLibraryDialogSize;
    if (DialogFontScale* scale = setupFontScale(GameSettings::kifuLibraryDialogFontSize, fontOpts)) {
        connect(scale->fontSize(), &FontSizeHelper::fontSizeChanged,
                this, &KifuLibraryDialog::applyTableMetrics);
    }
}

void KifuLibraryDialog::applyTableMetrics()
{
    if (!m_tableView || !m_columnWidths) return;
    const QFontMetrics fm(m_tableView->font());
    m_tableView->verticalHeader()->setDefaultSectionSize(qMax(24, fm.height() + 8));
    for (int col = 0; col < KifuLibraryTableModel::ColumnCount - 1; ++col) {
        const QString headerText = m_tableModel->headerData(col, Qt::Horizontal).toString();
        const int autoWidth = qMax(fm.horizontalAdvance(headerText),
                                   fm.horizontalAdvance(KifuLibraryTableModel::sampleText(col))) + 24;
        m_tableView->setColumnWidth(col, m_columnWidths->widthOr(col, autoWidth));
    }
}

void KifuLibraryDialog::refreshOpeningTitles()
{
    m_tableModel->setOpeningTitles(m_library->openingTitles());
    m_statsWidget->setOpeningTitles(m_library->openingTitles());
    refreshFilterCombos();
}

void KifuLibraryDialog::setCurrentBoardSfen(const QString& sfen)
{
    m_currentBoardSfen = sfen;
    if (m_filters.samePositionCheck) {
        m_filters.samePositionCheck->setEnabled(!m_currentBoardSfen.isEmpty());
        if (m_filters.samePositionCheck->isChecked()) runSearch();
    }
}

void KifuLibraryDialog::setOpenRecordAllowed(bool allowed)
{
    m_openRecordAllowed = allowed;
    updateOpenButtonState();
}

void KifuLibraryDialog::refreshAll()
{
    refreshFolderControls();
    refreshFilterCombos();
    runSearch();
    refreshStats();
}

void KifuLibraryDialog::refreshFolderControls()
{
    const QStringList folders = m_library->folders();
    {
        const QSignalBlocker blocker(m_folderBar.combo);
        const QString selected = m_folderBar.combo->currentData().toString();
        m_folderBar.combo->clear();
        for (const QString& folder : folders) {
            m_folderBar.combo->addItem(folder, folder);
        }
        if (folders.isEmpty()) {
            m_folderBar.combo->addItem(tr("（フォルダ未登録 — 「フォルダを追加…」で棋譜保存先を選んでください）"), QString());
        }
        m_folderBar.combo->setCurrentIndex(qMax(0, m_folderBar.combo->findData(selected)));
    }
    const bool scanning = m_library->isScanning();
    m_folderBar.addBtn->setEnabled(!scanning);
    m_folderBar.removeBtn->setEnabled(!scanning && !folders.isEmpty());
    m_folderBar.rescanBtn->setEnabled(!scanning && !folders.isEmpty());
    m_folderBar.progressBar->setVisible(scanning);
    if (scanning) {
        m_folderBar.statusLabel->setText(tr("スキャン中…"));
        refreshScanProgress();
    } else {
        m_folderBar.statusLabel->setText(tr("索引済み: %1 局").arg(m_library->index().totalRecordCount()));
    }
}

void KifuLibraryDialog::refreshScanProgress()
{
    const KifuLibrarySession::Progress progress = m_library->progress();
    m_folderBar.progressBar->setRange(0, progress.total);
    m_folderBar.progressBar->setValue(progress.done);
}

void KifuLibraryDialog::refreshFilterCombos()
{
    const QHash<QString, QString>& titles = m_library->openingTitles();
    KifuLibraryRepository& index = m_library->index();
    {
        const QSignalBlocker blocker(m_filters.openingCombo);
        const QString prev = m_filters.openingCombo->currentData().toString();
        m_filters.openingCombo->clear();
        m_filters.openingCombo->addItem(tr("すべて"), QString());
        const QStringList ids = index.distinctOpeningAndCastleIds();
        for (const QString& id : ids) {
            m_filters.openingCombo->addItem(titles.value(id, id), id);
        }
        const int idx = m_filters.openingCombo->findData(prev);
        m_filters.openingCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    {
        const QSignalBlocker blocker(m_filters.handicapCombo);
        const QString prev = m_filters.handicapCombo->currentData().toString();
        m_filters.handicapCombo->clear();
        m_filters.handicapCombo->addItem(tr("すべて"), QString());
        const QStringList handicaps = index.distinctHandicaps();
        for (const QString& h : handicaps) {
            m_filters.handicapCombo->addItem(
                QCoreApplication::translate("KifuPresentation", h.toUtf8().constData()), h);
        }
        const int idx = m_filters.handicapCombo->findData(prev);
        m_filters.handicapCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    }
}

void KifuLibraryDialog::onAddFolderClicked()
{
    if (m_library->isScanning()) return;
    const QStringList folders = m_library->folders();
    QString initialDir = !folders.isEmpty() ? folders.constLast() : GameSettings::lastKifuDirectory();
    if (initialDir.isEmpty()) initialDir = GameSettings::StartGame::kifuSaveDir();

    const QString chosen = QFileDialog::getExistingDirectory(
        this, tr("棋譜フォルダを追加"), initialDir,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks);
    const QString added = m_library->addFolder(chosen);
    if (!added.isEmpty()) m_folderBar.combo->setCurrentIndex(m_folderBar.combo->findData(added));
}

void KifuLibraryDialog::onRemoveFolderClicked()
{
    m_library->removeFolder(m_folderBar.combo->currentData().toString());
}

void KifuLibraryDialog::setOwnPlayerName(const QString& name)
{
    m_statsWidget->setOwnName(name);
}

void KifuLibraryDialog::refreshStats()
{
    constexpr int kSuggestedNames = 5;
    m_statsWidget->refresh(m_library->index().distinctHandicaps(), m_library->frequentHumanNames(kSuggestedNames));
}

void KifuLibraryDialog::runSearch()
{
    KifuLibraryQuery query;
    query.playerText = m_filters.playerEdit->text();
    query.keyword = m_filters.keywordEdit->text();
    query.openingOrCastleId = m_filters.openingCombo->currentData().toString();
    query.handicap = m_filters.handicapCombo->currentData().toString();
    query.result = static_cast<KifuLibraryQuery::ResultFilter>(m_filters.resultCombo->currentData().toInt());
    if (m_filters.samePositionCheck->isEnabled() && m_filters.samePositionCheck->isChecked()) {
        query.positionBlob = KifuLibraryScanner::packPositionBlob(m_currentBoardSfen);
    }

    const QList<KifuLibraryRecord> rows = m_library->index().search(query);
    const int total = m_library->index().totalRecordCount();
    m_tableModel->setRecords(rows);
    m_emptyHint->setVisible(total == 0);
    if (!m_library->isScanning()) {
        m_folderBar.statusLabel->setText(rows.size() == total
                                             ? tr("索引済み: %1 局").arg(total)
                                             : tr("表示: %1 / %2 局").arg(rows.size()).arg(total));
    }
    updateOpenButtonState();
}

void KifuLibraryDialog::clearFilters()
{
    const QSignalBlocker b1(m_filters.playerEdit);
    const QSignalBlocker b2(m_filters.keywordEdit);
    const QSignalBlocker b3(m_filters.openingCombo);
    const QSignalBlocker b4(m_filters.handicapCombo);
    const QSignalBlocker b5(m_filters.resultCombo);
    const QSignalBlocker b6(m_filters.samePositionCheck);
    m_filters.playerEdit->clear();
    m_filters.keywordEdit->clear();
    m_filters.openingCombo->setCurrentIndex(0);
    m_filters.handicapCombo->setCurrentIndex(0);
    m_filters.resultCombo->setCurrentIndex(0);
    m_filters.samePositionCheck->setChecked(false);
    runSearch();
}

void KifuLibraryDialog::onTableSelectionChanged()
{
    updateOpenButtonState();
}

void KifuLibraryDialog::updateOpenButtonState()
{
    if (!m_openRecordBtn || !m_tableView || !m_tableView->selectionModel()) return;
    const bool hasSelection = m_tableView->selectionModel()->currentIndex().isValid()
        && m_tableModel->recordAt(m_tableView->selectionModel()->currentIndex().row()) != nullptr;
    m_openRecordBtn->setEnabled(m_openRecordAllowed && hasSelection);
}

void KifuLibraryDialog::onTableDoubleClicked(const QModelIndex& index)
{
    if (!m_openRecordAllowed || !index.isValid()) return;
    if (const KifuLibraryRecord* rec = m_tableModel->recordAt(index.row())) {
        emit kifuOpenRequested(rec->filePath);
    }
}

void KifuLibraryDialog::onOpenSelectedClicked()
{
    if (!m_openRecordAllowed || !m_tableView || !m_tableView->selectionModel()) return;
    const QModelIndex current = m_tableView->selectionModel()->currentIndex();
    if (const KifuLibraryRecord* rec = m_tableModel->recordAt(current.row())) {
        emit kifuOpenRequested(rec->filePath);
    }
}

void KifuLibraryDialog::onOpeningFilterRequestedFromStats(const QString& openingId)
{
    const int idx = m_filters.openingCombo->findData(openingId);
    if (idx < 0) return;
    m_tabs->setCurrentIndex(0);
    m_filters.openingCombo->setCurrentIndex(idx);
}

void KifuLibraryDialog::done(int result)
{
    if (m_statsWidget) {
        const QString names = m_statsWidget->playerNamesText();
        if (names.isEmpty()) GameSettings::kifuLibraryPlayerNames.remove();
        else GameSettings::kifuLibraryPlayerNames.set(names);
    }
    QDialog::done(result);
}
