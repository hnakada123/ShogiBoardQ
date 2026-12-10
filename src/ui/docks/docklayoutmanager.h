#ifndef DOCKLAYOUTMANAGER_H
#define DOCKLAYOUTMANAGER_H

/// @file docklayoutmanager.h
/// @brief ドックレイアウト管理クラスの定義


#include <QObject>
#include <QList>
#include <QPointer>
#include <QDockWidget>

class DockRegistry;
class QAction;
class QMainWindow;
class QMenu;

/**
 * @brief ドックウィジェットのレイアウト管理を担当するクラス
 *
 * 責務:
 * - レイアウトの保存/復元
 * - 起動時レイアウトの設定
 * - ドックのロック/アンロック
 * - 保存済みレイアウトメニューの更新
 */
class DockLayoutManager : public QObject
{
    Q_OBJECT

public:
    /// docks のドックの配置を扱う（ドックの表・規定の配置・状態の保存は DockRegistry）。
    /// savedLayoutsMenu を渡すと、保存済みレイアウトのメニュー項目を初期化して紐づける
    DockLayoutManager(QMainWindow* mainWindow, DockRegistry* docks, QMenu* savedLayoutsMenu = nullptr,
                      QObject* parent = nullptr);


    /**
     * @brief 現在のレイアウトを名前を付けて保存する
     * ダイアログを表示して名前を入力させる
     */
    void saveLayoutAs();

    /**
     * @brief 保存済みレイアウトを復元する
     * @param name レイアウト名
     */
    void restoreLayout(const QString& name);

    /**
     * @brief 保存済みレイアウトを削除する
     * @param name レイアウト名
     */
    void deleteLayout(const QString& name);

    /**
     * @brief 指定したレイアウトを起動時のレイアウトに設定する
     * @param name レイアウト名
     */
    void setAsStartupLayout(const QString& name);

    /**
     * @brief 起動時レイアウト設定をクリアする
     */
    void clearStartupLayout();

    /**
     * @brief 起動時レイアウトが設定されていれば復元する
     */
    void restoreStartupLayoutIfSet();

    /**
     * @brief 保存済みレイアウトメニューを更新する
     */
    void updateSavedLayoutsMenu();

    /**
     * @brief 全ドックのロック状態を一括で切り替えて保存する
     * @param locked true=全ドックを固定、false=全ドックの固定を解除
     */
    void setDocksLocked(bool locked);
    /**
     * @brief 指定したドック 1 つのロック状態を切り替えて保存する
     * 全ドックが固定状態になった／解除された場合は一括固定アクションの表示も同期する
     */
    void setDockLocked(QDockWidget* dock, bool locked);
    /// 指定したドックが固定されているか
    bool isDockLocked(const QDockWidget* dock) const;
    /// 全ドックが固定されているか（「ドックを固定」メニューのチェック状態）
    bool docksLocked() const;
    /// 表示メニューの「ドックを固定」アクションを双方向に紐づける
    void bindLockAction(QAction* action);

signals:
    /// 全ドック固定状態（すべて固定か否か）が変化した
    void docksLockedChanged(bool allLocked);


protected:
    /// 固定中ドックからのメインウィンドウへの内部ドックドラッグ（Wayland の QDrag 経由の hover/drop）を遮断する
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    static void applyLockToDock(QDockWidget* dock, bool locked);
    void restoreDockLocks();
    void syncLockActionState();
    /**
     * @brief すべてのドックを表示状態にする（復元前の準備）
     */
    void showAllDocks();

    /// sender() の QAction::data() からレイアウト名を取得して restoreLayout を呼ぶ
    void onRestoreLayoutTriggered();
    /// sender() の QAction::data() からレイアウト名を取得して setAsStartupLayout を呼ぶ
    void onSetStartupLayoutTriggered();
    /// sender() の QAction::data() からレイアウト名を取得して deleteLayout を呼ぶ
    void onDeleteLayoutTriggered();

    QMainWindow* m_mainWindow = nullptr;
    QMenu* m_savedLayoutsMenu = nullptr;
    DockRegistry* m_docks = nullptr;
    QPointer<QAction> m_lockDocksAction;
    bool m_allDocksLocked = false;
};

#endif // DOCKLAYOUTMANAGER_H
