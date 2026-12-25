/// @file josekicoursedialog.cpp
/// @brief 定跡学習のコース一覧の実装

#include "josekicoursedialog.h"

#include "apptheme.h"
#include "dialogutils.h"
#include "josekibookdrillsetupdialog.h"
#include "josekibooksession.h"
#include "josekicoursedetailpane.h"
#include "josekicourselistdelegate.h"
#include "josekicoursetexts.h"
#include "josekisettings.h"
#include "josekistudydialog.h"
#include "josekistudyprogressrepository.h"
#include "plaintooltip.h"

#include <QAction>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {
/// 分類の絞り込みで、利用者が足したコースを表す語（分類の語と並べて設定に保存する）
constexpr QLatin1String kCustomFilterId("custom");
} // namespace

JosekiCourseDialog::JosekiCourseDialog(QWidget* parent)
    : AppDialog(parent)
    , m_progressRepo(new JosekiStudyProgressRepository({}, this))
    , m_library(*m_progressRepo)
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

void JosekiCourseDialog::buildUi()
{
    QVBoxLayout* root = contentLayout();
    root->addWidget(buildFilterBar());

    root->addLayout(buildSummaryRow());
    root->addWidget(buildCourseArea(), 1);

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

    DialogFontScale::Options fontOpts;
    fontOpts.decrease = btnDecrease;
    fontOpts.increase = btnIncrease;
    fontOpts.size = JosekiSettings::josekiStudyCourseDialogSize;
    setupFontScale(JosekiSettings::josekiStudyCourseFontSize, fontOpts);
    standardizeAppearance();
}

QHBoxLayout* JosekiCourseDialog::buildSummaryRow()
{
    auto* row = new QHBoxLayout();
    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setObjectName(QStringLiteral("josekiCourseSummary"));
    m_summaryLabel->setTextFormat(Qt::PlainText);
    m_reviewBtn = new QPushButton(this);
    m_reviewBtn->setObjectName(QStringLiteral("josekiCourseReviewBtn"));
    AppTheme::setRole(m_reviewBtn, AppTheme::Role::PrimaryAction);
    connect(m_reviewBtn, &QPushButton::clicked, this, &JosekiCourseDialog::onReviewClicked);
    row->addWidget(m_summaryLabel);
    row->addStretch();
    row->addWidget(m_reviewBtn);
    return row;
}

QWidget* JosekiCourseDialog::buildCourseArea()
{
    m_contentStack = new QStackedWidget(this);
    auto* empty = new QLabel(tr("条件に合う定跡コースが見つかりませんでした。"), m_contentStack);
    empty->setAlignment(Qt::AlignCenter);
    empty->setWordWrap(true);
    m_contentStack->addWidget(empty);

    auto* splitter = new QSplitter(Qt::Horizontal, m_contentStack);
    m_courseList = new QListWidget(splitter);
    m_courseList->setObjectName(QStringLiteral("josekiCourseList"));
    m_courseList->setMinimumWidth(260);
    m_courseList->setItemDelegate(new JosekiCourseListDelegate(m_courseList));
    m_courseList->setUniformItemSizes(false);
    m_courseList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(m_courseList, &QListWidget::currentRowChanged, this, &JosekiCourseDialog::onCourseSelected);

    m_detail = new JosekiCourseDetailPane(splitter);
    connect(m_detail, &JosekiCourseDetailPane::startRequested, this, &JosekiCourseDialog::onStartRequested);
    connect(m_detail, &JosekiCourseDetailPane::resetProgressRequested,
            this, &JosekiCourseDialog::onResetCourseProgressClicked);

    splitter->addWidget(m_courseList);
    splitter->addWidget(m_detail);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    splitter->setSizes({270, 640});
    m_contentStack->addWidget(splitter);
    return m_contentStack;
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
    for (const auto& [category, id] : JosekiCourseCategories::kIds) {
        m_categoryCombo->addItem(JosekiCourseTexts::category(category), QString::fromLatin1(id));
    }
    m_categoryCombo->addItem(JosekiCourseTexts::custom(), QString(kCustomFilterId));
    connect(m_categoryCombo, &QComboBox::currentIndexChanged, this, &JosekiCourseDialog::onFilterChanged);

    m_difficultyCombo = new QComboBox(bar);
    m_difficultyCombo->setObjectName(QStringLiteral("josekiCourseDifficultyCombo"));
    m_difficultyCombo->addItem(tr("難易度: すべて"), 0);
    for (int difficulty = 1; difficulty <= 3; ++difficulty) {
        m_difficultyCombo->addItem(JosekiCourseTexts::difficulty(difficulty), difficulty);
    }
    connect(m_difficultyCombo, &QComboBox::currentIndexChanged, this, &JosekiCourseDialog::onFilterChanged);

    m_statusCombo = new QComboBox(bar);
    m_statusCombo->setObjectName(QStringLiteral("josekiCourseStatusCombo"));
    using Status = JosekiCourseLibrary::StatusFilter;
    const std::initializer_list<std::pair<Status, QString>> statuses{
        {Status::All, tr("学習状況: すべて")}, {Status::NotStarted, tr("未挑戦")}, {Status::InProgress, tr("学習中")},
        {Status::Cleared, tr("完了")}, {Status::Mastered, tr("習得済み")}, {Status::Due, tr("復習あり")}};
    for (const auto& [status, text] : statuses) m_statusCombo->addItem(text, static_cast<int>(status));
    connect(m_statusCombo, &QComboBox::currentIndexChanged, this, &JosekiCourseDialog::onFilterChanged);

    m_bookDrillBtn = new QPushButton(tr("開いている定跡から練習…"), bar);
    m_bookDrillBtn->setObjectName(QStringLiteral("josekiCourseBookDrillBtn"));
    AppTheme::setRole(m_bookDrillBtn, AppTheme::Role::SecondaryAction);
    connect(m_bookDrillBtn, &QPushButton::clicked, this, &JosekiCourseDialog::onBookDrillClicked);

    auto* manage = new QPushButton(tr("コース管理"), bar);
    manage->setObjectName(QStringLiteral("josekiCourseManageBtn"));
    AppTheme::setRole(manage, AppTheme::Role::SecondaryAction);
    manage->setMenu(buildManageMenu(manage));

    auto* reload = new QPushButton(tr("再読み込み"), bar);
    reload->setObjectName(QStringLiteral("josekiCourseReloadBtn"));
    AppTheme::setRole(reload, AppTheme::Role::SecondaryAction);
    connect(reload, &QPushButton::clicked, this, &JosekiCourseDialog::reloadCatalog);

    row->addWidget(m_categoryCombo);
    row->addWidget(m_difficultyCombo);
    row->addWidget(m_statusCombo);
    row->addStretch();
    row->addWidget(m_bookDrillBtn);
    row->addWidget(manage);
    row->addWidget(reload);
    updateBookDrillButton();
    return bar;
}

QMenu* JosekiCourseDialog::buildManageMenu(QWidget* parent)
{
    auto* menu = new QMenu(parent);
    menu->setObjectName(QStringLiteral("josekiCourseManageMenu"));

    auto* importCourse = menu->addAction(tr("コースフォルダを取り込む…"));
    importCourse->setObjectName(QStringLiteral("josekiCourseImportAction"));
    connect(importCourse, &QAction::triggered, this, &JosekiCourseDialog::importRequested);

    m_exportAction = menu->addAction(tr("選択コースを書き出す…"));
    m_exportAction->setObjectName(QStringLiteral("josekiCourseExportAction"));
    connect(m_exportAction, &QAction::triggered, this, &JosekiCourseDialog::onExportTriggered);

    m_deleteAction = menu->addAction(tr("選択カスタムコースを削除…"));
    m_deleteAction->setObjectName(QStringLiteral("josekiCourseDeleteAction"));
    connect(m_deleteAction, &QAction::triggered, this, &JosekiCourseDialog::onDeleteTriggered);

    menu->addSeparator();

    auto* openFolder = menu->addAction(tr("カスタムコースフォルダを開く"));
    openFolder->setObjectName(QStringLiteral("josekiCourseOpenFolderAction"));
    connect(openFolder, &QAction::triggered, this, &JosekiCourseDialog::openFolderRequested);

    menu->addSeparator();

    // 取り消せない操作なので、いつも見える所には置かない
    auto* resetAll = menu->addAction(tr("すべての進捗をリセット…"));
    resetAll->setObjectName(QStringLiteral("josekiCourseResetAllAction"));
    connect(resetAll, &QAction::triggered, this, &JosekiCourseDialog::onResetAllProgressClicked);
    return menu;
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
    m_library.reload();
    rebuildCourseList();
    emit catalogChanged();
}

bool JosekiCourseDialog::selectCourseByStorageId(const QString& storageId)
{
    if (storageId.isEmpty() || !m_library.find(storageId)) return false;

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

void JosekiCourseDialog::updateReviewButton()
{
    const int due = m_library.dueCount();
    m_reviewBtn->setEnabled(due > 0);
    m_reviewBtn->setText(due > 0 ? tr("今日の復習（%1 局面）").arg(due) : tr("今日の復習はありません"));
    QStringList tips{tr("復習の時期が来た局面を、全コースからまとめて出題します。")};
    if (const QDateTime next = m_library.nextReview(); next.isValid()) {
        tips.append(tr("次の復習の予定: %1").arg(QLocale().toString(next.toLocalTime().date(), QLocale::ShortFormat)));
    }
    m_reviewBtn->setToolTip(tips.join(QLatin1Char('\n')));
}

JosekiCourseLibrary::Filter JosekiCourseDialog::currentFilter() const
{
    JosekiCourseLibrary::Filter filter;
    const QString category = m_categoryCombo->currentData().toString();
    filter.customOnly = category == kCustomFilterId;
    filter.category = JosekiCourseCategories::fromId(category);
    filter.difficulty = m_difficultyCombo->currentData().toInt();
    filter.status = static_cast<JosekiCourseLibrary::StatusFilter>(m_statusCombo->currentData().toInt());
    return filter;
}

int JosekiCourseDialog::fillCourseList()
{
    const QString locale = JosekiCourseText::currentLocaleCode();
    QString heading;
    const JosekiCourseLibrary::Filter filter = currentFilter();
    int shown = 0;
    for (const JosekiCourse& course : m_library.courses()) {
        if (!m_library.matches(course, filter)) continue;
        const bool custom = course.sourceKind == JosekiCourseSourceKind::Custom;
        const QString group = custom ? JosekiCourseTexts::custom() : JosekiCourseTexts::category(course.category);
        if (group != heading) {
            heading = group;
            auto* header = new QListWidgetItem(heading, m_courseList);
            header->setFlags(Qt::NoItemFlags);
            header->setData(JosekiCourseListDelegate::IsHeaderRole, true);
        }
        addCourseRow(course, locale);
        ++shown;
    }
    return shown;
}

void JosekiCourseDialog::addCourseRow(const JosekiCourse& course, const QString& locale)
{
    const QString title = course.translate(course.titleKey, locale);
    // 「カスタム」の見出しの下では分類が分からないので、行に添える
    const QString difficulty = course.sourceKind == JosekiCourseSourceKind::Custom
        ? JosekiCourseTexts::category(course.category) + QLatin1Char(' ') + JosekiCourseTexts::difficulty(course.difficulty)
        : JosekiCourseTexts::difficulty(course.difficulty);
    const JosekiCourseLibrary::CourseState state = m_library.state(course);
    const QString progress = tr("完了 %1/%2")
                                 .arg(state.clearedLessons())
                                 .arg(course.lessons.size());
    const QString due = state.review.due > 0 ? JosekiCourseTexts::due(state.review.due) : QString();
    QStringList parts{title, difficulty, progress};
    if (!due.isEmpty()) parts.append(due);

    auto* item = new QListWidgetItem(title, m_courseList);
    item->setData(Qt::UserRole, course.storageId);
    item->setData(JosekiCourseListDelegate::DifficultyRole, difficulty);
    item->setData(JosekiCourseListDelegate::ProgressRole, progress);
    if (!due.isEmpty()) item->setData(JosekiCourseListDelegate::DueRole, due);
    item->setData(Qt::AccessibleTextRole, parts.join(QStringLiteral(", ")));
    item->setToolTip(plainToolTip(parts.join(QLatin1Char('\n'))));
}

void JosekiCourseDialog::rebuildCourseList()
{
    updateReviewButton();
    const QString prevSelectedId = selectedCourse()
        ? selectedCourse()->storageId
        : JosekiSettings::josekiStudyLastCourseId();

    int shownCount = 0;
    {
        const QSignalBlocker blocker(m_courseList);
        m_courseList->clear();
        shownCount = fillCourseList();
    }

    const int totalCount = static_cast<int>(m_library.courses().size());
    QString summaryText = tr("表示中: %1 / 全 %2 コース").arg(shownCount).arg(totalCount);
    if (m_library.skippedCount() > 0) {
        summaryText += QStringLiteral("  ") + tr("（読み込みスキップ: %1 件）").arg(m_library.skippedCount());
    }
    m_summaryLabel->setText(summaryText);

    if (shownCount == 0) {
        m_contentStack->setCurrentIndex(0);
        updateDetailPane();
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
    return storageId.isEmpty() ? nullptr : m_library.find(storageId);
}

void JosekiCourseDialog::updateDetailPane()
{
    if (const JosekiCourse* course = selectedCourse()) m_detail->showCourse(*course, m_library.state(*course));
    else m_detail->clearCourse();
    updateManageActions();
}

void JosekiCourseDialog::onFilterChanged() { rebuildCourseList(); }
void JosekiCourseDialog::onCourseSelected(int) { updateDetailPane(); }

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

void JosekiCourseDialog::execStudyDialog()
{
    m_studyDialog->exec();
    m_library.refreshProgress();
    rebuildCourseList();
}

void JosekiCourseDialog::onStartRequested(const QString& lessonId)
{
    const JosekiCourse* course = selectedCourse();
    if (!course) return;
    JosekiSettings::josekiStudyLastCourseId.set(course->storageId);
    ensureStudyDialog();
    m_studyDialog->setCourse(*course, lessonId, m_progressRepo, JosekiCourseText::currentLocaleCode());
    execStudyDialog();
}

void JosekiCourseDialog::onReviewClicked()
{
    const QList<JosekiReview::Item> questions = m_library.dueQuestions(JosekiCourseText::currentLocaleCode());
    if (questions.isEmpty()) return;
    ensureStudyDialog();
    m_studyDialog->setReview(questions, m_progressRepo);
    execStudyDialog();
}

void JosekiCourseDialog::onBookDrillClicked()
{
    if (!m_bookSession) return;
    auto drill = JosekiBookDrillSetupDialog::ask(
        *m_bookSession, m_currentSfenProvider ? m_currentSfenProvider() : QString(), this);
    if (!drill) return;

    ensureStudyDialog();
    m_studyDialog->setCustomSource(std::move(drill->source), m_progressRepo,
                                   JosekiStudySession::Mode::Drill, drill->replyMode);
    execStudyDialog();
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
    const QString storageId = course->storageId;
    const QString title = course->translate(course->titleKey, JosekiCourseText::currentLocaleCode());
    if (!DialogUtils::confirmAction(this, tr("進捗のリセット"),
                                    tr("コース「%1」の学習履歴をリセットしますか？").arg(title),
                                    tr("リセット"))) {
        return;
    }
    m_progressRepo->resetCourseProgress(storageId);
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
    m_library.refreshProgress();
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

void JosekiCourseDialog::onExportTriggered()
{
    if (const JosekiCourse* course = selectedCourse()) emit exportRequested(course->storageId);
}

void JosekiCourseDialog::onDeleteTriggered()
{
    if (const JosekiCourse* course = selectedCourse()) emit deleteRequested(course->storageId);
}
