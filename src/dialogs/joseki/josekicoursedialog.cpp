/// @file josekicoursedialog.cpp
/// @brief 定跡学習のコース一覧・進捗表示・レッスン開始ダイアログ実装

#include "josekicoursedialog.h"

#include "appnotice.h"
#include "appsettings.h"
#include "apptheme.h"
#include "dialogutils.h"
#include "enginemovevalidator.h"
#include "josekibookdrillsetupdialog.h"
#include "josekibooksession.h"
#include "josekibookstudysource.h"
#include "josekicourselistdelegate.h"
#include "josekicoursepackstorage.h"
#include "josekisettings.h"
#include "josekistudydialog.h"
#include "josekistudyprogressrepository.h"
#include "notationstyle.h"
#include "plaintooltip.h"
#include "scaledboardpreviewwidget.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QAction>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

JosekiCourseDialog::JosekiCourseDialog(QWidget* parent)
    : AppDialog(parent)
    , m_progressRepo(new JosekiStudyProgressRepository({}, this))
{
    setObjectName(QStringLiteral("josekiCourseDialog"));
    setWindowTitle(tr("定跡学習"));

    m_progressRepo->open();
    connect(m_progressRepo, &JosekiStudyProgressRepository::progressChanged,
            this, &JosekiCourseDialog::onProgressUpdated);
    connect(m_progressRepo, &JosekiStudyProgressRepository::progressReset,
            this, &JosekiCourseDialog::onProgressUpdated);

    buildUi();
    loadSavedFilters();
    reloadCatalog();
}

JosekiCourseDialog::~JosekiCourseDialog()
{
    if (!m_prefsSaved) savePreferences();
}

void JosekiCourseDialog::done(int result)
{
    savePreferences();
    m_prefsSaved = true;
    QDialog::done(result);
}

QString JosekiCourseDialog::currentLocaleCode() const
{
    const QStringList sys = QLocale::system().uiLanguages();
    const QString resolved = NotationStyle::resolveLanguage(
        AppSettings::language(), sys.isEmpty() ? QLocale::system().name() : sys.first());
    if (resolved == QLatin1String("ja_JP")) return QStringLiteral("ja");
    if (resolved == QLatin1String("zh_CN")) return QStringLiteral("zh-CN");
    if (resolved == QLatin1String("zh_TW")) return QStringLiteral("zh-TW");
    return QStringLiteral("en");
}

QString JosekiCourseDialog::categoryLabel(JosekiCourseCategory category)
{
    switch (category) {
    case JosekiCourseCategory::Castle:    return tr("基本の囲い");
    case JosekiCourseCategory::Ibisha:    return tr("居飛車");
    case JosekiCourseCategory::Furibisha: return tr("振り飛車");
    case JosekiCourseCategory::Other:     return tr("その他");
    }
    return tr("その他");
}

QString JosekiCourseDialog::categoryFilterValue(JosekiCourseCategory category)
{
    switch (category) {
    case JosekiCourseCategory::Castle:    return QStringLiteral("castle");
    case JosekiCourseCategory::Ibisha:    return QStringLiteral("ibisha");
    case JosekiCourseCategory::Furibisha: return QStringLiteral("furibisha");
    case JosekiCourseCategory::Other:     return QStringLiteral("other");
    }
    return QStringLiteral("other");
}

QString JosekiCourseDialog::difficultyStars(int difficulty)
{
    switch (difficulty) {
    case 1:  return tr("★ 入門");
    case 2:  return tr("★★ 初級");
    default: return tr("★★★ 中級");
    }
}

void JosekiCourseDialog::buildUi()
{
    QVBoxLayout* root = contentLayout();
    root->addWidget(buildFilterBar());

    auto* summaryRow = new QHBoxLayout();
    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("josekiCourseSummary"));
    m_summaryLabel->setTextFormat(Qt::PlainText);
    m_reviewBtn = new QPushButton(this);
    m_reviewBtn->setObjectName(QStringLiteral("josekiCourseReviewBtn"));
    AppTheme::setRole(m_reviewBtn, AppTheme::Role::PrimaryAction);
    connect(m_reviewBtn, &QPushButton::clicked, this, &JosekiCourseDialog::onReviewClicked);
    summaryRow->addWidget(m_summaryLabel);
    summaryRow->addStretch();
    summaryRow->addWidget(m_reviewBtn);
    root->addLayout(summaryRow);

    m_contentStack = new QStackedWidget(this);
    m_emptyLabel = new QLabel(tr("条件に合う定跡コースが見つかりませんでした。"), m_contentStack);
    m_emptyLabel->setAlignment(Qt::AlignCenter);
    m_emptyLabel->setWordWrap(true);
    m_contentStack->addWidget(m_emptyLabel);

    auto* splitter = new QSplitter(Qt::Horizontal, m_contentStack);
    m_courseList = new QListWidget(splitter);
    m_courseList->setObjectName(QStringLiteral("josekiCourseList"));
    m_courseList->setMinimumWidth(260);
    m_courseList->setItemDelegate(new JosekiCourseListDelegate(m_courseList));
    m_courseList->setUniformItemSizes(false);
    m_courseList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_courseList, &QListWidget::currentRowChanged, this, &JosekiCourseDialog::onCourseSelected);

    splitter->addWidget(m_courseList);
    splitter->addWidget(buildDetailPane());
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    splitter->setSizes({270, 640});
    m_contentStack->addWidget(splitter);
    root->addWidget(m_contentStack, 1);

    auto* footer = new QHBoxLayout();
    auto* btnDecrease = new QPushButton(QStringLiteral("A-"), this);
    auto* btnIncrease = new QPushButton(QStringLiteral("A+"), this);
    btnDecrease->setObjectName(QStringLiteral("josekiCourseFontDecrease"));
    btnIncrease->setObjectName(QStringLiteral("josekiCourseFontIncrease"));

    auto* buttonBox = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    footer->addWidget(btnDecrease);
    footer->addWidget(btnIncrease);
    footer->addStretch();
    footer->addWidget(buttonBox);
    root->addLayout(footer);

    DialogFontScale::exclude(m_preview);
    DialogFontScale::Options fontOpts;
    fontOpts.decrease = btnDecrease;
    fontOpts.increase = btnIncrease;
    fontOpts.size = JosekiSettings::josekiStudyCourseDialogSize;
    setupFontScale(JosekiSettings::josekiStudyCourseFontSize, fontOpts);
    standardizeAppearance();
}

QWidget* JosekiCourseDialog::buildFilterBar()
{
    auto* bar = new QWidget(this);
    auto* row = new QHBoxLayout(bar);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);

    m_categoryCombo = new QComboBox(bar);
    m_categoryCombo->setObjectName(QStringLiteral("josekiCourseCategoryCombo"));
    m_categoryCombo->addItem(tr("カテゴリ: すべて"), QString());
    m_categoryCombo->addItem(tr("基本の囲い"), QStringLiteral("castle"));
    m_categoryCombo->addItem(tr("居飛車"), QStringLiteral("ibisha"));
    m_categoryCombo->addItem(tr("振り飛車"), QStringLiteral("furibisha"));
    m_categoryCombo->addItem(tr("その他"), QStringLiteral("other"));
    m_categoryCombo->addItem(tr("カスタム"), QStringLiteral("custom"));
    connect(m_categoryCombo, &QComboBox::currentIndexChanged, this, &JosekiCourseDialog::onFilterChanged);

    m_difficultyCombo = new QComboBox(bar);
    m_difficultyCombo->setObjectName(QStringLiteral("josekiCourseDifficultyCombo"));
    m_difficultyCombo->addItem(tr("難易度: すべて"), 0);
    m_difficultyCombo->addItem(tr("★ 入門"), 1);
    m_difficultyCombo->addItem(tr("★★ 初級"), 2);
    m_difficultyCombo->addItem(tr("★★★ 中級"), 3);
    connect(m_difficultyCombo, &QComboBox::currentIndexChanged, this, &JosekiCourseDialog::onFilterChanged);

    m_statusCombo = new QComboBox(bar);
    m_statusCombo->setObjectName(QStringLiteral("josekiCourseStatusCombo"));
    m_statusCombo->addItems({tr("学習状況: すべて"), tr("未挑戦"), tr("学習中"), tr("完了"), tr("習得済み"), tr("復習あり")});
    connect(m_statusCombo, &QComboBox::currentIndexChanged, this, &JosekiCourseDialog::onFilterChanged);

    m_bookDrillBtn = new QPushButton(tr("開いている定跡から練習…"), bar);
    m_bookDrillBtn->setObjectName(QStringLiteral("josekiCourseBookDrillBtn"));
    AppTheme::setRole(m_bookDrillBtn, AppTheme::Role::SecondaryAction);
    connect(m_bookDrillBtn, &QPushButton::clicked, this, &JosekiCourseDialog::onBookDrillClicked);

    m_manageBtn = new QPushButton(tr("コース管理"), bar);
    m_manageBtn->setObjectName(QStringLiteral("josekiCourseManageBtn"));
    AppTheme::setRole(m_manageBtn, AppTheme::Role::SecondaryAction);
    m_manageBtn->setMenu(buildManageMenu(m_manageBtn));

    m_reloadBtn = new QPushButton(tr("再読み込み"), bar);
    m_reloadBtn->setObjectName(QStringLiteral("josekiCourseReloadBtn"));
    AppTheme::setRole(m_reloadBtn, AppTheme::Role::SecondaryAction);
    connect(m_reloadBtn, &QPushButton::clicked, this, &JosekiCourseDialog::reloadCatalog);

    row->addWidget(m_categoryCombo);
    row->addWidget(m_difficultyCombo);
    row->addWidget(m_statusCombo);
    row->addStretch();
    row->addWidget(m_bookDrillBtn);
    row->addWidget(m_manageBtn);
    row->addWidget(m_reloadBtn);
    updateBookDrillButton();
    return bar;
}

QMenu* JosekiCourseDialog::buildManageMenu(QWidget* parent)
{
    auto* menu = new QMenu(parent);
    menu->setObjectName(QStringLiteral("josekiCourseManageMenu"));

    m_importAction = menu->addAction(tr("コースフォルダを取り込む…"));
    m_importAction->setObjectName(QStringLiteral("josekiCourseImportAction"));
    connect(m_importAction, &QAction::triggered, this, &JosekiCourseDialog::onImportCourseTriggered);

    m_exportAction = menu->addAction(tr("選択コースを書き出す…"));
    m_exportAction->setObjectName(QStringLiteral("josekiCourseExportAction"));
    connect(m_exportAction, &QAction::triggered, this, &JosekiCourseDialog::onExportCourseTriggered);

    m_deleteAction = menu->addAction(tr("選択カスタムコースを削除…"));
    m_deleteAction->setObjectName(QStringLiteral("josekiCourseDeleteAction"));
    connect(m_deleteAction, &QAction::triggered, this, &JosekiCourseDialog::onDeleteCourseTriggered);

    menu->addSeparator();

    m_openFolderAction = menu->addAction(tr("カスタムコースフォルダを開く"));
    m_openFolderAction->setObjectName(QStringLiteral("josekiCourseOpenFolderAction"));
    connect(m_openFolderAction, &QAction::triggered, this, &JosekiCourseDialog::onOpenCoursesFolderTriggered);

    menu->addSeparator();

    // 取り消せない操作なので、いつも見える所には置かない
    m_resetAllAction = menu->addAction(tr("すべての進捗をリセット…"));
    m_resetAllAction->setObjectName(QStringLiteral("josekiCourseResetAllAction"));
    connect(m_resetAllAction, &QAction::triggered, this, &JosekiCourseDialog::onResetAllProgressClicked);
    return menu;
}

QWidget* JosekiCourseDialog::buildDetailPane()
{
    auto* pane = new QWidget(this);
    auto* layout = new QVBoxLayout(pane);
    layout->setContentsMargins(8, 0, 0, 0);
    layout->setSpacing(8);

    m_detailTitle = new QLabel(pane);
    m_detailTitle->setTextFormat(Qt::PlainText);
    QFont bold = m_detailTitle->font();
    bold.setBold(true);
    m_detailTitle->setFont(bold);
    layout->addWidget(m_detailTitle);

    m_detailMeta = new QLabel(pane);
    m_detailMeta->setTextFormat(Qt::PlainText);
    layout->addWidget(m_detailMeta);

    m_detailSummary = new QLabel(pane);
    m_detailSummary->setTextFormat(Qt::PlainText);
    m_detailSummary->setWordWrap(true);
    layout->addWidget(m_detailSummary);

    m_progressBar = new QProgressBar(pane);
    m_progressBar->setObjectName(QStringLiteral("josekiCourseProgressBar"));
    m_progressBar->setRange(0, 100);
    m_progressBar->setToolTip(tr("ヒントなしで一度で正解し、日をあけた復習でも一度で正解した局面を「習得」と数えます。"));
    layout->addWidget(m_progressBar);

    auto* midSplitter = new QSplitter(Qt::Vertical, pane);
    midSplitter->setObjectName(QStringLiteral("josekiCourseDetailSplitter"));
    midSplitter->setChildrenCollapsible(false);

    m_lessonList = new QListWidget(midSplitter);
    m_lessonList->setObjectName(QStringLiteral("josekiCourseLessonList"));
    m_lessonList->setMinimumHeight(96);
    m_lessonList->setWordWrap(true);
    m_lessonList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_lessonList->setSpacing(2);
    connect(m_lessonList, &QListWidget::currentRowChanged, this, &JosekiCourseDialog::onLessonSelectionChanged);
    connect(m_lessonList, &QListWidget::itemDoubleClicked, this, &JosekiCourseDialog::onLessonDoubleClicked);

    m_preview = new ScaledBoardPreviewWidget(midSplitter);
    m_preview->setObjectName(QStringLiteral("josekiCoursePreview"));
    m_preview->setMinimumSize(280, 220);
    m_preview->setRenderSquareSize(56);
    connect(m_preview, &ScaledBoardPreviewWidget::doubleClicked, this, &JosekiCourseDialog::onStartStudyClicked);

    midSplitter->addWidget(m_lessonList);
    midSplitter->addWidget(m_preview);
    midSplitter->setStretchFactor(0, 1);
    midSplitter->setStretchFactor(1, 3);
    midSplitter->setSizes({120, 320});
    layout->addWidget(midSplitter, 1);

    auto* btnRow = new QHBoxLayout();
    m_startBtn = new QPushButton(tr("学習を開始…"), pane);
    m_startBtn->setObjectName(QStringLiteral("josekiCourseStartBtn"));
    AppTheme::setRole(m_startBtn, AppTheme::Role::PrimaryAction);
    connect(m_startBtn, &QPushButton::clicked, this, &JosekiCourseDialog::onStartStudyClicked);

    m_resetCourseBtn = new QPushButton(tr("このコースの進捗をリセット…"), pane);
    m_resetCourseBtn->setObjectName(QStringLiteral("josekiCourseResetCourseBtn"));
    AppTheme::setRole(m_resetCourseBtn, AppTheme::Role::SecondaryAction);
    connect(m_resetCourseBtn, &QPushButton::clicked, this, &JosekiCourseDialog::onResetCourseProgressClicked);

    btnRow->addWidget(m_resetCourseBtn);
    btnRow->addStretch();
    btnRow->addWidget(m_startBtn);
    layout->addLayout(btnRow);
    return pane;
}

void JosekiCourseDialog::loadSavedFilters()
{
    const QString savedCat = JosekiSettings::josekiStudyCategoryFilter();
    const int savedDiff = JosekiSettings::josekiStudyDifficultyFilter();
    const QSignalBlocker b1(m_categoryCombo);
    const QSignalBlocker b2(m_difficultyCombo);
    const int catIdx = m_categoryCombo->findData(savedCat);
    if (catIdx >= 0) m_categoryCombo->setCurrentIndex(catIdx);
    const int diffIdx = m_difficultyCombo->findData(savedDiff);
    if (diffIdx >= 0) m_difficultyCombo->setCurrentIndex(diffIdx);
}

void JosekiCourseDialog::savePreferences()
{
    JosekiSettings::josekiStudyCategoryFilter.set(m_categoryCombo->currentData().toString());
    JosekiSettings::josekiStudyDifficultyFilter.set(m_difficultyCombo->currentData().toInt());
    if (const JosekiCourse* course = selectedCourse()) {
        JosekiSettings::josekiStudyLastCourseId.set(course->storageId);
    }
}

void JosekiCourseDialog::reloadCatalog()
{
    m_catalog.reload();
    m_coursePositions.clear();
    rebuildCourseList();
    emit catalogChanged();
}

bool JosekiCourseDialog::selectCourseByStorageId(const QString& storageId)
{
    if (storageId.isEmpty() || !m_catalog.findByStorageId(storageId)) return false;

    auto selectInCurrentList = [this, &storageId]() -> bool {
        for (int r = 0; r < m_courseList->count(); ++r) {
            if (m_courseList->item(r)->data(Qt::UserRole).toString() == storageId) {
                m_courseList->setCurrentRow(r);
                updateDetailPane();
                return true;
            }
        }
        return false;
    };

    if (selectInCurrentList()) return true;

    // 現在の絞り込み条件で隠れている場合はフィルタをリセットして確実に選択する
    {
        const QSignalBlocker b1(m_categoryCombo);
        const QSignalBlocker b2(m_difficultyCombo);
        const QSignalBlocker b3(m_statusCombo);
        m_categoryCombo->setCurrentIndex(0);
        m_difficultyCombo->setCurrentIndex(0);
        m_statusCombo->setCurrentIndex(0);
    }
    rebuildCourseList();
    return selectInCurrentList();
}

QString JosekiCourseDialog::dueLabel(int due)
{
    // 狭い一覧で、語と数の間で折り返さないようにする
    return tr("復習 %1").arg(due).replace(QLatin1Char(' '), QChar(QChar::Nbsp));
}

void JosekiCourseDialog::refreshReviewStatus()
{
    m_reviewStatus.clear();
    int due = 0;
    QDateTime nextReview;
    for (const JosekiCourse& course : m_catalog.courses()) {
        auto positions = m_coursePositions.constFind(course.storageId);
        if (positions == m_coursePositions.constEnd()) {
            positions = m_coursePositions.insert(course.storageId, JosekiReview::CoursePositions::of(course));
        }
        const auto status = JosekiReview::CourseStatus::of(course, *positions, *m_progressRepo);
        due += status.total.due;
        if (status.nextReview.isValid() && (!nextReview.isValid() || status.nextReview < nextReview)) {
            nextReview = status.nextReview;
        }
        m_reviewStatus.insert(course.storageId, status);
    }

    m_reviewBtn->setEnabled(due > 0);
    m_reviewBtn->setText(due > 0 ? tr("今日の復習（%1 局面）").arg(due) : tr("今日の復習はありません"));
    QStringList tips{tr("復習の時期が来た局面を、全コースからまとめて出題します。")};
    if (nextReview.isValid()) {
        tips.append(tr("次の復習の予定: %1")
                        .arg(QLocale().toString(nextReview.toLocalTime().date(), QLocale::ShortFormat)));
    }
    m_reviewBtn->setToolTip(tips.join(QLatin1Char('\n')));
}

JosekiReview::CourseStatus JosekiCourseDialog::reviewStatus(const JosekiCourse& course) const
{
    return m_reviewStatus.value(course.storageId);
}

bool JosekiCourseDialog::matchesFilters(const JosekiCourse& course) const
{
    const QString category = m_categoryCombo->currentData().toString();
    if (category == QLatin1String("custom")) {
        if (course.sourceKind != JosekiCourseSourceKind::Custom) return false;
    } else if (!category.isEmpty() && categoryFilterValue(course.category) != category) {
        return false;
    }
    const int difficulty = m_difficultyCombo->currentData().toInt();
    if (difficulty > 0 && course.difficulty != difficulty) return false;

    const auto summary = m_progressRepo->courseSummary(course.storageId);
    const bool cleared = !course.lessons.isEmpty() && summary.clearedLessons >= course.lessons.size();
    const bool attempted = summary.attemptedLessons > 0;
    const JosekiReview::Tally review = reviewStatus(course).total;
    switch (m_statusCombo->currentIndex()) {
    case 1:  return !attempted;
    case 2:  return attempted && !cleared;
    case 3:  return cleared;
    case 4:  return review.isMastered();
    case 5:  return review.due > 0;
    default: return true;
    }
}

int JosekiCourseDialog::fillCourseList()
{
    // 同梱のコースを分類ごとに、その後に利用者が足したコースを並べる
    const auto groupOf = [](const JosekiCourse& course) {
        return course.sourceKind == JosekiCourseSourceKind::Custom ? 4 : static_cast<int>(course.category);
    };
    static_assert(static_cast<int>(JosekiCourseCategory::Other) == 3);

    QList<const JosekiCourse*> shown;
    for (const JosekiCourse& course : m_catalog.courses()) {
        if (matchesFilters(course)) shown.append(&course);
    }
    std::stable_sort(shown.begin(), shown.end(), [&groupOf](const JosekiCourse* a, const JosekiCourse* b) {
        return std::pair(groupOf(*a), a->difficulty) < std::pair(groupOf(*b), b->difficulty);
    });

    const QString locale = currentLocaleCode();
    int group = -1;
    for (const JosekiCourse* course : std::as_const(shown)) {
        if (groupOf(*course) != group) {
            group = groupOf(*course);
            const bool custom = course->sourceKind == JosekiCourseSourceKind::Custom;
            auto* header = new QListWidgetItem(custom ? tr("カスタム") : categoryLabel(course->category), m_courseList);
            header->setFlags(Qt::NoItemFlags);
            header->setData(JosekiCourseListDelegate::IsHeaderRole, true);
        }
        addCourseRow(*course, locale);
    }
    return static_cast<int>(shown.size());
}

void JosekiCourseDialog::addCourseRow(const JosekiCourse& course, const QString& locale)
{
    const QString title = course.translate(course.titleKey, locale);
    // 「カスタム」の見出しの下では分類が分からないので、行に添える
    const QString difficulty = course.sourceKind == JosekiCourseSourceKind::Custom
        ? categoryLabel(course.category) + QLatin1Char(' ') + difficultyStars(course.difficulty)
        : difficultyStars(course.difficulty);
    const QString progress = tr("完了 %1/%2")
                                 .arg(m_progressRepo->courseSummary(course.storageId).clearedLessons)
                                 .arg(course.lessons.size());
    const int due = reviewStatus(course).total.due;
    QStringList parts{title, difficulty, progress};
    if (due > 0) parts.append(dueLabel(due));

    auto* item = new QListWidgetItem(title, m_courseList);
    item->setData(Qt::UserRole, course.storageId);
    item->setData(JosekiCourseListDelegate::DifficultyRole, difficulty);
    item->setData(JosekiCourseListDelegate::ProgressRole, progress);
    if (due > 0) item->setData(JosekiCourseListDelegate::DueRole, dueLabel(due));
    item->setData(Qt::AccessibleTextRole, parts.join(QStringLiteral(", ")));
    item->setToolTip(plainToolTip(parts.join(QLatin1Char('\n'))));
}

void JosekiCourseDialog::rebuildCourseList()
{
    refreshReviewStatus();
    const QString prevSelectedId = selectedCourse()
        ? selectedCourse()->storageId
        : JosekiSettings::josekiStudyLastCourseId();

    int shownCount = 0;
    {
        const QSignalBlocker blocker(m_courseList);
        m_courseList->clear();
        shownCount = fillCourseList();
    }

    const int totalCount = static_cast<int>(m_catalog.courses().size());
    QString summaryText = tr("表示中: %1 / 全 %2 コース").arg(shownCount).arg(totalCount);
    if (!m_catalog.warnings().isEmpty()) {
        summaryText += QStringLiteral("  ") + tr("（読み込みスキップ: %1 件）").arg(m_catalog.warnings().size());
    }
    m_summaryLabel->setText(summaryText);

    if (shownCount == 0) {
        m_contentStack->setCurrentIndex(0);
        m_startBtn->setEnabled(false);
        m_resetCourseBtn->setEnabled(false);
        updateManageActions();
        return;
    }

    m_contentStack->setCurrentIndex(1);
    int selectRow = 1; // 0 行目は最初の分類の見出し
    for (int r = 0; !prevSelectedId.isEmpty() && r < m_courseList->count(); ++r) {
        if (m_courseList->item(r)->data(Qt::UserRole).toString() == prevSelectedId) {
            selectRow = r;
            break;
        }
    }
    m_courseList->setCurrentRow(selectRow);
    updateDetailPane();
}

const JosekiCourse* JosekiCourseDialog::selectedCourse() const
{
    const QListWidgetItem* item = m_courseList ? m_courseList->currentItem() : nullptr;
    const QString storageId = item ? item->data(Qt::UserRole).toString() : QString();
    return storageId.isEmpty() ? nullptr : m_catalog.findByStorageId(storageId);
}

void JosekiCourseDialog::updateDetailPane()
{
    const JosekiCourse* course = selectedCourse();
    if (!course) {
        m_startBtn->setEnabled(false);
        m_resetCourseBtn->setEnabled(false);
        updateManageActions();
        return;
    }

    const QString locale = currentLocaleCode();
    m_detailTitle->setText(course->translate(course->titleKey, locale));
    QStringList metaParts = {
        categoryLabel(course->category),
        difficultyStars(course->difficulty),
        tr("全 %1 レッスン").arg(course->lessons.size()),
    };
    if (course->sourceKind == JosekiCourseSourceKind::Custom) {
        metaParts.prepend(tr("カスタム"));
        if (!course->author.isEmpty()) metaParts.append(tr("制作: %1").arg(course->author));
    }
    m_detailMeta->setText(metaParts.join(QStringLiteral("  ／  ")));
    m_detailSummary->setText(course->translate(course->summaryKey, locale));

    const auto lessonMap = m_progressRepo->courseLessonProgress(course->storageId);
    const JosekiReview::CourseStatus review = reviewStatus(*course);
    {
        const QSignalBlocker blocker(m_lessonList);
        m_lessonList->clear();
        for (qsizetype i = 0; i < course->lessons.size(); ++i) {
            const JosekiLesson& lesson = course->lessons.at(i);
            const auto lp = lessonMap.value(lesson.id);
            const JosekiReview::Tally tally = review.lessons.value(i);
            QString status = tr("未挑戦");
            if (tally.isMastered()) status = tr("習得済み（最高 %1%）").arg(lp.bestAccuracy);
            else if (lp.drillClears > 0) status = tr("完了（最高 %1%）").arg(lp.bestAccuracy);
            else if (lp.guidedViews > 0 || lp.drillAttempts > 0 || tally.due > 0 || tally.mastered > 0) status = tr("学習中");
            if (tally.due > 0) status += QStringLiteral("  ") + dueLabel(tally.due);
            const QString text = QStringLiteral("%1 — %2\n  %3")
                                     .arg(course->translate(lesson.titleKey, locale),
                                          status,
                                          course->translate(lesson.goalKey, locale));
            auto* item = new QListWidgetItem(text, m_lessonList);
            item->setData(Qt::UserRole, lesson.id);
        }
        if (m_lessonList->count() > 0) m_lessonList->setCurrentRow(0);
    }

    m_progressBar->setRange(0, qMax(1, review.total.positions));
    m_progressBar->setValue(review.total.mastered);
    m_progressBar->setFormat(tr("習得した局面 %1 / %2").arg(review.total.mastered).arg(review.total.positions));
    m_startBtn->setEnabled(!course->lessons.isEmpty());
    m_resetCourseBtn->setEnabled(true);
    updateManageActions();
    onLessonSelectionChanged();
}

void JosekiCourseDialog::updatePreviewForLesson(const JosekiCourse& course, const JosekiLesson& lesson)
{
    Q_UNUSED(course);
    Position pos = Position::hirate();
    if (const auto p = Position::fromSfen(lesson.startSfen)) pos = *p;
    std::optional<UsiMove> lastMove;
    Turn lastMover = Turn::Black;
    for (const QString& usi : lesson.mainLine) {
        const auto mv = UsiMove::parse(usi);
        if (!mv) break;
        lastMover = pos.sideToMove();
        if (!EngineMoveValidator::applyIfLegal(pos, *mv)) break;
        lastMove = *mv;
    }
    m_preview->setFlipped(lesson.learnerSide == Turn::White);
    m_preview->setPosition(pos, lastMove, lastMover);
}

void JosekiCourseDialog::onFilterChanged() { rebuildCourseList(); }
void JosekiCourseDialog::onCourseSelected(int) { updateDetailPane(); }

void JosekiCourseDialog::onLessonSelectionChanged()
{
    const JosekiCourse* course = selectedCourse();
    const int row = m_lessonList->currentRow();
    if (!course || row < 0 || row >= course->lessons.size()) return;
    updatePreviewForLesson(*course, course->lessons.at(row));
}

void JosekiCourseDialog::onLessonDoubleClicked(QListWidgetItem*) { onStartStudyClicked(); }

void JosekiCourseDialog::setBookDrillContext(const JosekiBookSession* bookSession,
                                             std::function<QString()> currentSfenProvider)
{
    if (m_bookSession) disconnect(m_bookSession, nullptr, this, nullptr);
    m_bookSession = bookSession;
    m_currentSfenProvider = std::move(currentSfenProvider);
    if (m_bookSession) {
        connect(m_bookSession, &JosekiBookSession::contentChanged, this, &JosekiCourseDialog::onBookSessionChanged);
        connect(m_bookSession, &JosekiBookSession::filePathChanged, this, &JosekiCourseDialog::onBookSessionChanged);
    }
    updateBookDrillButton();
}

void JosekiCourseDialog::setMainWindowHandoff(JosekiStudyDialog::MainWindowHandoff handoff)
{
    m_handoff = std::move(handoff);
    if (m_studyDialog) m_studyDialog->setMainWindowHandoff(m_handoff);
}

void JosekiCourseDialog::updateBookDrillButton()
{
    if (!m_bookDrillBtn) return;
    const bool available = m_bookSession && !m_bookSession->isEmpty();
    m_bookDrillBtn->setEnabled(available);
    m_bookDrillBtn->setToolTip(available
        ? tr("定跡ウィンドウで開いている定跡ファイルから暗記ドリルを行います。")
        : tr("定跡ウィンドウで定跡ファイルを開くと使えます。"));
}

void JosekiCourseDialog::ensureStudyDialog()
{
    if (m_studyDialog) return;
    m_studyDialog = new JosekiStudyDialog(this);
    m_studyDialog->setMainWindowHandoff(m_handoff);
    connect(m_studyDialog, &JosekiStudyDialog::movePlayed, this, &JosekiCourseDialog::movePlayed);
    connect(m_studyDialog, &JosekiStudyDialog::mainWindowHandoffCompleted,
            this, &JosekiCourseDialog::onStudyHandoffCompleted);
}

void JosekiCourseDialog::onStartStudyClicked()
{
    const JosekiCourse* course = selectedCourse();
    if (!course || course->lessons.isEmpty()) return;
    const int row = qBound(0, m_lessonList->currentRow(), static_cast<int>(course->lessons.size()) - 1);
    const QString lessonId = course->lessons.at(row).id;
    JosekiSettings::josekiStudyLastCourseId.set(course->storageId);

    ensureStudyDialog();
    m_studyDialog->setCourse(*course, lessonId, m_progressRepo, currentLocaleCode());
    m_studyDialog->exec();
    rebuildCourseList();
}

void JosekiCourseDialog::onReviewClicked()
{
    QList<JosekiReview::Item> items;
    for (const JosekiCourse& course : m_catalog.courses()) {
        items.append(JosekiReview::items(course, reviewStatus(course).duePositions, currentLocaleCode()));
    }
    if (items.isEmpty()) return;
    // 手順どおりに並べると、前の問題の答えが次の問題の局面から分かってしまう
    std::shuffle(items.begin(), items.end(), *QRandomGenerator::global());

    ensureStudyDialog();
    m_studyDialog->setReview(items, m_progressRepo);
    m_studyDialog->exec();
    rebuildCourseList();
}

void JosekiCourseDialog::onBookDrillClicked()
{
    (void)openBookDrill();
}

bool JosekiCourseDialog::openBookDrill(const QString& overrideStartSfen)
{
    if (!m_bookSession || m_bookSession->isEmpty()) return false;
    const QString path = m_bookSession->filePath();
    const QString title = path.isEmpty() ? tr("開いている定跡") : QFileInfo(path).fileName();
    const QString startSfen = !overrideStartSfen.isEmpty()
        ? overrideStartSfen
        : (m_currentSfenProvider ? m_currentSfenProvider() : QString());

    const JosekiBookView snapshot = m_bookSession->snapshot();
    JosekiBookDrillSetupDialog setup(snapshot, title, startSfen, this);
    if (setup.exec() != QDialog::Accepted) return false;

    auto source = std::make_unique<JosekiBookStudySource>(snapshot, setup.selectedOptions());
    ensureStudyDialog();
    m_studyDialog->setCustomSource(std::move(source), m_progressRepo,
                                   JosekiStudySession::Mode::Drill, setup.selectedReplyMode());
    m_studyDialog->exec();
    rebuildCourseList();
    return true;
}

void JosekiCourseDialog::onStudyHandoffCompleted()
{
    accept();
}

void JosekiCourseDialog::onBookSessionChanged()
{
    updateBookDrillButton();
}

void JosekiCourseDialog::onResetCourseProgressClicked()
{
    const JosekiCourse* course = selectedCourse();
    if (!course) return;
    const QString title = course->translate(course->titleKey, currentLocaleCode());
    if (!DialogUtils::confirmAction(this, tr("進捗のリセット"),
                                    tr("コース「%1」の学習履歴をリセットしますか？").arg(title),
                                    tr("リセット"))) {
        return;
    }
    m_progressRepo->resetCourseProgress(course->storageId);
}

void JosekiCourseDialog::onResetAllProgressClicked()
{
    if (!DialogUtils::confirmAction(this, tr("すべての進捗をリセット"),
                                    tr("すべての定跡コースの学習履歴をリセットしますか？"),
                                    tr("すべてリセット"), QMessageBox::Warning)) {
        return;
    }
    m_progressRepo->resetAllProgress();
}

void JosekiCourseDialog::onProgressUpdated()
{
    // 学習画面を開いている間は 1 手ごとに記録されるので、閉じた後に 1 回だけ作り直す
    if (m_studyDialog && m_studyDialog->isVisible()) return;
    rebuildCourseList();
}

void JosekiCourseDialog::updateManageActions()
{
    const JosekiCourse* course = selectedCourse();
    if (m_exportAction) m_exportAction->setEnabled(course != nullptr);
    if (m_deleteAction) {
        m_deleteAction->setEnabled(course != nullptr && course->sourceKind == JosekiCourseSourceKind::Custom);
    }
}

void JosekiCourseDialog::onImportCourseTriggered()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("取り込む定跡コースフォルダを選択"));
    if (dir.isEmpty()) return;

    QString error;
    QStringList issues;
    const QString importedId = JosekiCoursePackStorage::importFromDirectory(dir, &error, &issues);
    if (importedId.isEmpty()) {
        QString detail = error;
        if (issues.size() > 1) {
            detail = issues.mid(0, qMin<qsizetype>(5, issues.size())).join(QLatin1Char('\n'));
        }
        AppNotice::show(this, AppNotice::Kind::Warning, tr("定跡コースの取り込み"),
                        tr("コースフォルダを取り込めませんでした。\n%1").arg(detail));
        return;
    }

    reloadCatalog();
    selectCourseByStorageId(importedId);
    const JosekiCourse* imported = m_catalog.findByStorageId(importedId);
    const QString title = imported ? imported->translate(imported->titleKey, currentLocaleCode()) : importedId;
    AppNotice::show(this, AppNotice::Kind::Information, tr("定跡コースの取り込み"),
                    tr("カスタム定跡コース「%1」を取り込みました。").arg(title));
}

void JosekiCourseDialog::onExportCourseTriggered()
{
    const JosekiCourse* course = selectedCourse();
    if (!course) return;

    const QString destParent = QFileDialog::getExistingDirectory(this, tr("コースの書き出し先フォルダを選択"));
    if (destParent.isEmpty()) return;

    QString exportedDir;
    QString error;
    if (!JosekiCoursePackStorage::exportCourse(*course, destParent, &exportedDir, &error)) {
        AppNotice::show(this, AppNotice::Kind::Warning, tr("定跡コースの書き出し"), error);
        return;
    }
    AppNotice::show(this, AppNotice::Kind::Information, tr("定跡コースの書き出し"),
                    tr("定跡コースを書き出しました。\n%1").arg(exportedDir));
}

void JosekiCourseDialog::onDeleteCourseTriggered()
{
    const JosekiCourse* course = selectedCourse();
    if (!course || course->sourceKind != JosekiCourseSourceKind::Custom) return;

    const QString storageId = course->storageId;
    const QString title = course->translate(course->titleKey, currentLocaleCode());
    if (!DialogUtils::confirmAction(
            this,
            tr("カスタムコースの削除"),
            tr("カスタムコース「%1」を削除しますか？\nコースフォルダと学習履歴が削除され、元に戻せません。").arg(title),
            tr("削除する"),
            QMessageBox::Warning)) {
        return;
    }

    QString error;
    if (!JosekiCoursePackStorage::removeCustomCourse(storageId, &error)) {
        AppNotice::show(this, AppNotice::Kind::Warning, tr("カスタムコースの削除"), error);
        return;
    }
    m_progressRepo->resetCourseProgress(storageId);
    reloadCatalog();
}

void JosekiCourseDialog::onOpenCoursesFolderTriggered()
{
    QString error;
    const QString canonicalRoot = JosekiCoursePackStorage::ensureCustomCoursesDirectory(&error);
    if (canonicalRoot.isEmpty()) {
        AppNotice::show(this, AppNotice::Kind::Warning, tr("カスタムコースフォルダを開く"), error);
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(canonicalRoot));
}
