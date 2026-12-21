/// @file josekiwindow.h
/// @brief 定跡ウィンドウ（ドックのパネル）の定義

#ifndef JOSEKIWINDOW_H
#define JOSEKIWINDOW_H

#include <QList>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <QWidget>
#include <functional>

#include "fontsizehelper.h"
#include "josekibook.h"
#include "josekitableview.h"
#include "josekitypes.h"

class QAction;
class QCheckBox;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QPushButton;
class QShowEvent;
class QToolButton;
class ColumnWidthMemory;
class ElideLabel;
class JosekiBookSession;
class RecentFilesMenu;
class JosekiTableModel;

/**
 * @brief 定跡ウィンドウ（ドックのパネル）
 *
 * 表示中の局面の定跡手を表に出し、利用者の操作を意図のシグナルで知らせる。
 * ドキュメント状態（未選択・遅延読込待ち・新規未保存・ファイル読込済）と
 * 全ボタン・ラベル同期を syncUiState() に一本化する。
 */
class JosekiWindow : public QWidget
{
    Q_OBJECT

#ifdef SHOGIBOARDQ_TESTING
    friend class TestJosekiWindow;
#endif

public:
    struct Actions {
        QAction *display = nullptr;           ///< 定跡を表に出す（外すと「■ 停止」の状態。盤の矢印も出さない）
        QAction *recordBoardMoves = nullptr;  ///< 盤で指した手を登録する（「盤の手を登録」）
        QAction *boardArrows = nullptr;       ///< 盤に定跡手の矢印を出す（「表示」メニューの「盤に定跡手を表示」）
    };

    enum class MergeSource {
        CurrentKifu,
        KifuFile,
        KifuFiles,
        BookFile,
    };
    Q_ENUM(MergeSource)

    JosekiWindow(const JosekiBookSession *session, const Actions &actions, QWidget *parent = nullptr);
    ~JosekiWindow() override;

    void setCurrentSfen(const QString &sfen);
    void setHumanCanPlayProvider(std::function<bool()> provider);
    void updateHumanCanPlay();
    /// 表の指定の指し手行を選択する（並び替え後の選択維持用）
    void selectMove(const QString &usiMove);

    void setBookDeviation(int ply, const QString &moveText);
    void setDeviationEnabled(bool enabled);
    void setExpandEnabled(bool enabled);

public slots:
    /// 状態表示に text を 2 秒間出す（連続呼び出し時はタイマーをリスタートする）
    void showTransientStatus(const QString &text);

signals:
    void newBookRequested();
    void openBookRequested();
    void saveBookRequested();
    void saveBookAsRequested();
    void recentFileRequested(const QString &filePath);
    void clearRecentFilesRequested();
    void deferredLoadRequested();
    void autoLoadToggled(bool enabled);
    void mergeRequested(JosekiWindow::MergeSource source);
    void pathsDropped(const QStringList &paths);

    void addMoveRequested(const QString &sfen);
    void editMoveRequested(const QString &sfen, const JosekiMove &move);
    void deleteMoveRequested(const QString &sfen, const QString &usiMove);
    void undoRequested();
    void moveReorderRequested(const QString &sfen, const QString &usiMove, int targetIndex);
    void sortMovesRequested(const QString &sfen, JosekiBook::SortKey key, const QString &selectedMove);
    void josekiMoveSelected(const QString &usiMove);

    void expandRequested();
    void treeRequested();
    void studyRequested();
    void deviationPlyRequested(int ply);

protected:
    void showEvent(QShowEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private slots:
    void onFilePathChanged();
    void onRecentFilesChanged();
    void onSessionStateChanged();
    void onContentChanged();

    void onAddMoveButtonClicked();
    void onRowActionRequested(JosekiTableView::RowAction action, int row);
    void onMergeMenuTriggered(QAction *action);

    void onCopySfenClicked();
    void onAutoLoadToggled(bool checked);
    void onStopButtonClicked(bool stopped);
    void onDisplayToggled(bool displayed);
    void onExpandButtonClicked();
    void onDeviationClicked();
    void onRestoreStatusDisplay();

private:
    /// 開いている定跡ドキュメントの状態（ファイルパス欄の表記と有効状態を駆動する）
    enum class DocumentState {
        Unselected,  ///< 起動直後でまだ新規も読込もしていない
        Deferred,    ///< 自動読込対象の前回ファイルが読込待ち
        NewUnsaved,  ///< 「新規」で作った未保存定跡
        FileOpened,  ///< ファイルパス付きの定跡を開いている
    };

    void setupUi();
    QWidget *buildToolbar();
    QWidget *buildFileGroup();
    QWidget *buildOperationGroup();
    QWidget *buildDisplayGroup();
    void applyFontSize();
    void loadSettings();
    void updateJosekiDisplay();
    void clearTable();
    void syncUiState();
    void syncUndoState();
    void updatePositionSummary();
    void showBookPosition(const QString &bookLine, const QString &registeredPlies);
    void updateRecentFilesMenu();
    DocumentState resolveDocumentState() const;

    bool canEdit() const;
    bool isDisplayEnabled() const;
    bool humanCanPlayNow() const;
    void playMoveAt(int row);
    bool isRowActionAvailable(JosekiTableView::RowAction action, int row) const;
    void reorderMoveAt(JosekiTableView::RowAction action, int row);

    const JosekiBookSession *m_session = nullptr;
    JosekiTableModel *m_model = nullptr;

    // === ファイルグループ ===
    QPushButton  *m_openButton = nullptr;
    QPushButton  *m_newButton = nullptr;
    QPushButton  *m_saveButton = nullptr;
    QPushButton  *m_saveAsButton = nullptr;
    QPushButton  *m_recentButton = nullptr;
    QPushButton  *m_fontDecreaseButton = nullptr;
    QPushButton  *m_fontIncreaseButton = nullptr;
    RecentFilesMenu *m_recentFilesMenu = nullptr;
    QLabel       *m_filePathLabel = nullptr;
    QLabel       *m_fileStatusLabel = nullptr;

    // === 表示設定グループ ===
    QCheckBox    *m_autoLoadCheckBox = nullptr;
    QCheckBox    *m_boardArrowsCheckBox = nullptr;

    // === 操作グループ ===
    QPushButton  *m_stopButton = nullptr;
    QPushButton  *m_addMoveButton = nullptr;
    QPushButton  *m_undoButton = nullptr;
    QAction      *m_undoShortcutAction = nullptr;
    QToolButton  *m_mergeButton = nullptr;
    QCheckBox    *m_recordBoardMovesCheckBox = nullptr;
    QPushButton  *m_expandButton = nullptr;
    QPushButton  *m_treeButton = nullptr;
    QPushButton  *m_studyButton = nullptr;
    QPushButton  *m_deviationButton = nullptr;
    int           m_deviationPly = -1;
    bool          m_deviationEnabled = true;
    bool          m_expandEnabled = true;
    Actions       m_actions;

    // === 状態表示 ===
    QLabel       *m_statusLabel = nullptr;
    QLabel       *m_positionSummaryLabel = nullptr;
    ElideLabel   *m_sfenLabel = nullptr;
    QPushButton  *m_copySfenButton = nullptr;
    QLabel       *m_registeredPliesLabel = nullptr;
    QLabel       *m_noticeLabel = nullptr;

    // === 表とコンテキストメニュー ===
    JosekiTableView *m_tableView = nullptr;
    ColumnWidthMemory *m_columnWidths = nullptr;

    // === View 状態 ===
    QString       m_currentSfen;
    FontSizeHelper m_fontHelper;
    std::function<bool()> m_humanCanPlayProvider;
    QString       m_displayedSfen;
    DocumentState m_documentState = DocumentState::Unselected;
    QTimer        m_transientStatusTimer;
};

#endif // JOSEKIWINDOW_H
