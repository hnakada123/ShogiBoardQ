#ifndef JOSEKITOOLBAR_H
#define JOSEKITOOLBAR_H

/// @file josekitoolbar.h
/// @brief 定跡ウィンドウの操作列（ファイル・定跡の操作・表示の設定）

#include <QString>
#include <QWidget>

class FontSizeHelper;
class JosekiBookSession;
class QAction;
class QCheckBox;
class QHBoxLayout;
class QPushButton;
class QToolButton;
class RecentFilesMenu;

/**
 * @brief 定跡ウィンドウの上端の操作列
 *
 * 押された操作をシグナルで知らせるだけで、定跡もファイルも変えない。ボタンの有効・無効は sync() の
 * 1か所で、開いている定跡の状態と JosekiWindow が渡す表示の状態から決める。
 */
class JosekiToolBar : public QWidget
{
    Q_OBJECT

#ifdef SHOGIBOARDQ_TESTING
    friend class TestJosekiWindow;
#endif

public:
    /// 切り替えの正本（JosekiWindowController・BoardArrowActions が持つ。どれも必須）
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

    /// 開いている定跡からは分からない、表示の状態
    struct View {
        bool hasPosition = false;  ///< 局面を表示している
        bool canExpand = false;    ///< 表示中の定跡手を棋譜に展開できる
    };

    JosekiToolBar(const JosekiBookSession *session, const Actions &actions, FontSizeHelper *fontHelper,
                  QWidget *parent = nullptr);

    /// ボタンの有効・無効と説明を、開いている定跡と view に合わせる
    void sync(const View &view);
    /// ボタンの高さを今の書体でそろえる
    void fitButtonHeights();

signals:
    void newBookRequested();
    void openBookRequested();
    void saveBookRequested();
    void saveBookAsRequested();
    void recentFileRequested(const QString &filePath);
    void clearRecentFilesRequested();
    void addMoveRequested();
    void undoRequested();
    void mergeRequested(JosekiToolBar::MergeSource source);
    void expandRequested();
    void treeRequested();
    void studyRequested();
    void autoLoadToggled(bool enabled);

private slots:
    void onRecentFilesChanged();
    void onMergeMenuTriggered(QAction *action);
    void onStopButtonClicked(bool stopped);

private:
    QWidget *makeGroup(QHBoxLayout **layout);
    QWidget *buildFileGroup();
    QWidget *buildOperationGroup();
    QWidget *buildDisplayGroup(FontSizeHelper *fontHelper);
    void syncUndo();

    const JosekiBookSession *m_session = nullptr;
    Actions m_actions;

    // ファイル
    QPushButton *m_newButton = nullptr;
    QPushButton *m_openButton = nullptr;
    QPushButton *m_saveButton = nullptr;
    QPushButton *m_saveAsButton = nullptr;
    QPushButton *m_recentButton = nullptr;
    RecentFilesMenu *m_recentFilesMenu = nullptr;

    // 定跡の操作
    QPushButton *m_addMoveButton = nullptr;
    QPushButton *m_undoButton = nullptr;
    QToolButton *m_mergeButton = nullptr;
    QPushButton *m_expandButton = nullptr;
    QPushButton *m_treeButton = nullptr;
    QPushButton *m_studyButton = nullptr;
    QCheckBox *m_recordBoardMovesCheckBox = nullptr;
    QPushButton *m_stopButton = nullptr;

    // 表示の設定
    QPushButton *m_fontDecreaseButton = nullptr;
    QPushButton *m_fontIncreaseButton = nullptr;
    QCheckBox *m_autoLoadCheckBox = nullptr;
    QCheckBox *m_boardArrowsCheckBox = nullptr;
};

#endif // JOSEKITOOLBAR_H
