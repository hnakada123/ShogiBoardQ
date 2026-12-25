#ifndef JOSEKICOURSEDIALOG_H
#define JOSEKICOURSEDIALOG_H

/// @file josekicoursedialog.h
/// @brief 定跡学習のコース一覧と、学習画面を開く操作

#include "appdialog.h"
#include "josekicourselibrary.h"
#include "josekistudydialog.h"

#include <QPointer>
#include <QString>
#include <functional>

class JosekiBookSession;
class JosekiCourseDetailPane;
class JosekiStudyProgressRepository;
class QAction;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QListWidget;
class QMenu;
class QPushButton;
class QStackedWidget;

/**
 * @brief 同梱・ユーザー追加の定跡コースを一覧・絞り込みし、選択レッスンから学習画面を開くダイアログ
 *
 * 学習の状況と絞り込みの規則は JosekiCourseLibrary、選んだコースの表示は JosekiCourseDetailPane。
 * 「コース管理」の取り込み・書き出し・削除は頼むだけで、JosekiCoursePackController（ui）が行う。
 */
class JosekiCourseDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit JosekiCourseDialog(QWidget* parent = nullptr);
    ~JosekiCourseDialog() override;

    /// コース一覧と進捗を再読み込みする
    void reloadCatalog();

    const JosekiCourseLibrary& library() const { return m_library; }
    JosekiStudyProgressRepository& progress() const { return *m_progressRepo; }

    /// 指定 storageId のコースを選択する（フィルタに合わなければ絞り込みを解除して選択）
    bool selectCourseByStorageId(const QString& storageId);

    /// 定跡ファイル暗記ドリルの参照先（開いている定跡セッションと現在局面取得）を設定する
    void setBookDrillContext(const JosekiBookSession* bookSession, std::function<QString()> currentSfenProvider = {});
    /// 学習画面からのメイン画面連携（対局開始・検討）を設定する
    void setMainWindowHandoff(JosekiStudyDialog::MainWindowHandoff handoff);

signals:
    /// 学習画面で盤上の指し手が進んだ（駒音を鳴らすため）
    void movePlayed();
    /// カスタムコースの取り込み・削除・再読み込みによりカタログが更新された
    void catalogChanged();
    void importRequested();
    void exportRequested(const QString& storageId);
    void deleteRequested(const QString& storageId);
    void openFolderRequested();

protected:
    void done(int result) override;

private slots:
    void onFilterChanged();
    void onCourseSelected(int row);
    void onStartRequested(const QString& lessonId);
    void onReviewClicked();
    void onBookDrillClicked();
    void onStudyHandoffCompleted();
    void onBookSessionChanged();
    void onResetCourseProgressClicked();
    void onResetAllProgressClicked();
    void onProgressUpdated();
    void onExportTriggered();
    void onDeleteTriggered();

private:
    void buildUi();
    QWidget* buildFilterBar();
    QMenu* buildManageMenu(QWidget* parent);
    QWidget* buildCourseArea();
    QHBoxLayout* buildSummaryRow();
    void ensureStudyDialog();
    void updateBookDrillButton();
    void updateManageActions();
    JosekiCourseLibrary::Filter currentFilter() const;
    void loadSavedFilters();
    void savePreferences();
    void rebuildCourseList();
    /// 絞り込みに合うコースを、カタログの順に、分類の見出しを付けて並べる（並べたコースの数を返す）
    int fillCourseList();
    void addCourseRow(const JosekiCourse& course, const QString& locale);
    void updateReviewButton();
    void updateDetailPane();
    void execStudyDialog();
    const JosekiCourse* selectedCourse() const;

    JosekiStudyProgressRepository* m_progressRepo = nullptr;
    JosekiCourseLibrary m_library;
    const JosekiBookSession* m_bookSession = nullptr;
    std::function<QString()> m_currentSfenProvider;
    JosekiStudyDialog::MainWindowHandoff m_handoff;
    QPointer<JosekiStudyDialog> m_studyDialog;
    bool m_prefsSaved = false;

    QComboBox* m_categoryCombo = nullptr;
    QComboBox* m_difficultyCombo = nullptr;
    QComboBox* m_statusCombo = nullptr;
    QPushButton* m_bookDrillBtn = nullptr;
    QAction* m_exportAction = nullptr;
    QAction* m_deleteAction = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QPushButton* m_reviewBtn = nullptr;

    QStackedWidget* m_contentStack = nullptr;
    QListWidget* m_courseList = nullptr;
    JosekiCourseDetailPane* m_detail = nullptr;
};

#endif // JOSEKICOURSEDIALOG_H
