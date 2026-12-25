/// @file josekiwindow.h
/// @brief 定跡ウィンドウ（ドックのパネル）の定義

#ifndef JOSEKIWINDOW_H
#define JOSEKIWINDOW_H

#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>

#include "fontsizehelper.h"
#include "josekibook.h"
#include "josekitableview.h"
#include "josekitoolbar.h"
#include "josekitypes.h"

class QAction;
class QDragEnterEvent;
class QDropEvent;
class QLabel;
class QShowEvent;
class ColumnWidthMemory;
class JosekiBookSession;
class JosekiPositionBar;
class JosekiStatusBar;
class JosekiTableModel;

/**
 * @brief 定跡ウィンドウ（ドックのパネル）
 *
 * 表示中の局面の定跡手を表に出し、利用者の操作を意図のシグナルで知らせる。
 * 操作列（JosekiToolBar）・局面の行（JosekiPositionBar）・状態表示（JosekiStatusBar）は、それぞれが
 * 自分の部品を持つ。ここは表と、いつ合わせるか（syncUiState()）を受け持つ。
 */
class JosekiWindow : public QWidget
{
    Q_OBJECT

#ifdef SHOGIBOARDQ_TESTING
    friend class TestJosekiWindow;
#endif

public:
    using Actions = JosekiToolBar::Actions;
    using MergeSource = JosekiToolBar::MergeSource;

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
    void mergeRequested(JosekiToolBar::MergeSource source);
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
    /// 操作列・状態表示・表の案内と有効・無効を、開いている定跡と表示の状態に合わせる（合わせるのはここだけ）
    void syncUiState();
    void onContentChanged();
    void onAddMoveRequested();
    void onExpandRequested();
    void onRowActionRequested(JosekiTableView::RowAction action, int row);
    void onDisplayToggled(bool displayed);

private:
    void setupUi();
    void wireToolBar();
    void applyFontSize();
    void updateJosekiDisplay();
    void clearTable();
    /// 定跡手の無い表に出す案内（定跡手があれば空）
    QString emptyGuideText() const;

    bool canEdit() const;
    bool canExpand() const;
    bool isDisplayEnabled() const;
    bool humanCanPlayNow() const;
    void playMoveAt(int row);
    bool isRowActionAvailable(JosekiTableView::RowAction action, int row) const;
    void reorderMoveAt(JosekiTableView::RowAction action, int row);

    const JosekiBookSession *m_session = nullptr;
    JosekiTableModel *m_model = nullptr;
    Actions m_actions;
    FontSizeHelper m_fontHelper;

    JosekiToolBar *m_toolBar = nullptr;
    JosekiPositionBar *m_positionBar = nullptr;
    JosekiTableView *m_tableView = nullptr;
    ColumnWidthMemory *m_columnWidths = nullptr;
    JosekiStatusBar *m_statusBar = nullptr;
    QLabel *m_noticeLabel = nullptr;             ///< 変更した後の「保存」の案内
    QAction *m_undoShortcutAction = nullptr;

    QString m_currentSfen;
    QString m_displayedSfen;                     ///< 表に出している局面（変更の後・停止中は空）
    bool m_expandEnabled = true;
    std::function<bool()> m_humanCanPlayProvider;
};

#endif // JOSEKIWINDOW_H
