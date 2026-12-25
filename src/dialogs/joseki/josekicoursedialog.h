#ifndef JOSEKICOURSEDIALOG_H
#define JOSEKICOURSEDIALOG_H

/// @file josekicoursedialog.h
/// @brief 定跡学習のコース一覧・進捗表示・レッスン開始ダイアログ

#include "appdialog.h"
#include "josekicoursecatalog.h"
#include "josekireview.h"
#include "josekistudydialog.h"

#include <QList>
#include <QPointer>
#include <QString>
#include <functional>

class JosekiBookSession;
class JosekiStudyProgressRepository;
class QAction;
class QComboBox;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QMenu;
class QProgressBar;
class QPushButton;
class QStackedWidget;
class ScaledBoardPreviewWidget;

/**
 * @brief 同梱・ユーザー追加の定跡コースを一覧・絞り込みし、選択レッスンから学習画面を開くダイアログ
 */
class JosekiCourseDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit JosekiCourseDialog(QWidget* parent = nullptr);
    ~JosekiCourseDialog() override;

    /// コース一覧と進捗を再読み込みする
    void reloadCatalog();

    /// 指定 storageId のコースを選択する（フィルタに合わなければ絞り込みを解除して選択）
    bool selectCourseByStorageId(const QString& storageId);

    /// 定跡ファイル暗記ドリルの参照先（開いている定跡セッションと現在局面取得）を設定する
    void setBookDrillContext(const JosekiBookSession* bookSession, std::function<QString()> currentSfenProvider = {});
    /// 学習画面からのメイン画面連携（対局開始・検討）を設定する
    void setMainWindowHandoff(JosekiStudyDialog::MainWindowHandoff handoff);

    /// 開いている定跡から暗記練習条件ダイアログを開き、確定したら学習画面を起動する
    bool openBookDrill(const QString& overrideStartSfen = {});

signals:
    /// 学習画面で盤上の指し手が進んだ（駒音を鳴らすため）
    void movePlayed();
    /// カスタムコースの取り込み・削除・再読み込みによりカタログが更新された
    void catalogChanged();

protected:
    void done(int result) override;

private slots:
    void onFilterChanged();
    void onCourseSelected(int row);
    void onLessonSelectionChanged();
    void onLessonDoubleClicked(QListWidgetItem* item);
    void onStartStudyClicked();
    void onReviewClicked();
    void onBookDrillClicked();
    void onStudyHandoffCompleted();
    void onBookSessionChanged();
    void onResetCourseProgressClicked();
    void onResetAllProgressClicked();
    void onProgressUpdated();
    void onImportCourseTriggered();
    void onExportCourseTriggered();
    void onDeleteCourseTriggered();
    void onOpenCoursesFolderTriggered();

private:
    void buildUi();
    QWidget* buildFilterBar();
    QMenu* buildManageMenu(QWidget* parent);
    QWidget* buildDetailPane();
    void ensureStudyDialog();
    void updateBookDrillButton();
    void updateManageActions();
    void loadSavedFilters();
    void savePreferences();
    void rebuildCourseList();
    /// 絞り込みに合うコースを、分類の見出しの下に易しい順で並べる（並べたコースの数を返す）
    int fillCourseList();
    void addCourseRow(const JosekiCourse& course, const QString& locale);
    bool matchesFilters(const JosekiCourse& course) const;
    /// 全コースの習得と復習の状況を数え直し、「今日の復習」のボタンに出す
    void refreshReviewStatus();
    JosekiReview::CourseStatus reviewStatus(const JosekiCourse& course) const;
    void updateDetailPane();
    void updatePreviewForLesson(const JosekiCourse& course, const JosekiLesson& lesson);
    const JosekiCourse* selectedCourse() const;
    QString currentLocaleCode() const;
    static QString categoryLabel(JosekiCourseCategory category);
    static QString difficultyStars(int difficulty);
    static QString dueLabel(int due);
    static QString categoryFilterValue(JosekiCourseCategory category);

    JosekiCourseCatalog m_catalog;
    JosekiStudyProgressRepository* m_progressRepo = nullptr;
    const JosekiBookSession* m_bookSession = nullptr;
    std::function<QString()> m_currentSfenProvider;
    JosekiStudyDialog::MainWindowHandoff m_handoff;
    QHash<QString, JosekiReview::CoursePositions> m_coursePositions; ///< storageId → 手を問われる局面（教材を読み直すまで変わらない）
    QHash<QString, JosekiReview::CourseStatus> m_reviewStatus;       ///< storageId → 習得と復習の状況
    QPointer<JosekiStudyDialog> m_studyDialog;
    bool m_prefsSaved = false;

    QComboBox* m_categoryCombo = nullptr;
    QComboBox* m_difficultyCombo = nullptr;
    QComboBox* m_statusCombo = nullptr;
    QPushButton* m_bookDrillBtn = nullptr;
    QPushButton* m_manageBtn = nullptr;
    QPushButton* m_reloadBtn = nullptr;
    QAction* m_importAction = nullptr;
    QAction* m_exportAction = nullptr;
    QAction* m_deleteAction = nullptr;
    QAction* m_openFolderAction = nullptr;
    QAction* m_resetAllAction = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QPushButton* m_reviewBtn = nullptr;

    QStackedWidget* m_contentStack = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QListWidget* m_courseList = nullptr;

    QLabel* m_detailTitle = nullptr;
    QLabel* m_detailMeta = nullptr;
    QLabel* m_detailSummary = nullptr;
    QProgressBar* m_progressBar = nullptr;
    ScaledBoardPreviewWidget* m_preview = nullptr;
    QListWidget* m_lessonList = nullptr;
    QPushButton* m_startBtn = nullptr;
    QPushButton* m_resetCourseBtn = nullptr;
};

#endif // JOSEKICOURSEDIALOG_H
