#ifndef MENUWINDOWCONTROLLER_H
#define MENUWINDOWCONTROLLER_H

/// @file menuwindowcontroller.h
/// @brief メニューウィンドウ（メニュー項目をボタンで並べる窓）の表示


#include <QObject>
#include <QList>

class MenuWindow;
class QDockWidget;
class QWidget;
class QAction;
class QMenuBar;
class QMenu;

/**
 * @brief メニューバーの項目からメニューウィンドウの分類を作り、そのドックを出し入れする
 *
 * 責務:
 * - MenuWindow の生成（コンストラクタで作る）と、ドックの表示の切り替え（ツールバーの「メニュー」）
 * - メニューバーからのアクション収集と、分類（カテゴリ）の構築
 *
 * ボタンが押されたら MenuWindow が QAction を直接 trigger する（このクラスは知らせを中継しない）。
 */
class MenuWindowController : public QObject
{
    Q_OBJECT

public:
    /**
     * @brief 依存オブジェクト構造体
     */
    struct Deps {
        QWidget* parentWidget = nullptr;
        QMenuBar* menuBar = nullptr;
    };

    /**
     * @brief コンストラクタ
     * @param deps 依存オブジェクト
     * @param parent 親オブジェクト
     */
    explicit MenuWindowController(const Deps& deps, QObject* parent = nullptr);

    /**
     * @brief デストラクタ
     */
    ~MenuWindowController() override = default;

    /**
     * @brief メニューウィンドウを取得
     * @return MenuWindowへのポインタ（コンストラクタで作る。ドックに入れると所有はドックに移る）
     */
    MenuWindow* menuWindow() const { return m_menuWindow; }

    /// メニューウィンドウを入れたドック（表示の切り替えに使う）
    void attachDock(QDockWidget* dock);

public slots:
    /// メニューウィンドウのドックの表示を切り替える。切り替えはドックの toggleViewAction（「表示」メニューの項目と
    /// 同じ）に任せ、出したときは重ねたタブの前面にする
    void toggleWindow();

private slots:
    void onDockVisibilityChanged(bool visible);

private:
    /// メニューバーの静的メニュー項目（objectName を持つ項目）からメニューウィンドウの分類を作る
    void populateIfNeeded();
    void collectCategoriesFromMenuBar();
    /**
     * @brief メニューからアクションを再帰的に収集
     * @param menu 対象メニュー
     * @param actions 収集先リスト
     */
    void collectActionsFromMenu(QMenu* menu, QList<QAction*>& actions);

    // 依存オブジェクト
    QMenuBar* m_menuBar = nullptr;

    // 内部オブジェクト
    MenuWindow* m_menuWindow = nullptr;
    QDockWidget* m_dock = nullptr;   ///< 非所有
    bool m_populated = false;
};

#endif // MENUWINDOWCONTROLLER_H
