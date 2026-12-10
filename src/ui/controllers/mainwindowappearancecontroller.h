#ifndef MAINWINDOWAPPEARANCECONTROLLER_H
#define MAINWINDOWAPPEARANCECONTROLLER_H

/// @file mainwindowappearancecontroller.h
/// @brief UI外観/ウィンドウ表示制御コントローラの定義

#include <QObject>

#include "shogitypes.h"

class ShogiView;
class TimeDisplayPresenter;
class QWidget;
class QVBoxLayout;
class QToolBar;
class QMainWindow;

/**
 * @brief UI外観/ウィンドウ表示制御を集約するコントローラ
 *
 * 責務:
 * - セントラルウィジェットに盤を配置し、盤の最小サイズと縦方向の余白抑制を保つ（メインウィンドウは通常リサイズ可能で、縦に広げた余剰は下段ドックへ配分する）
 * - ツールバーの設定と表示の切り替え、ツールバーのボタンのツールチップ
 * - 盤の反転（駒の向きと時計の見た目を合わせる）と、メニューからの拡大・縮小
 *   （Ctrl+ホイールは ShogiView が自分で受ける）
 */
class MainWindowAppearanceController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QMainWindow* window = nullptr;                  ///< メインウィンドウ（必須）
        QWidget* centralWidget = nullptr;               ///< 盤を置くセントラルウィジェット（必須）
        QToolBar* toolBar = nullptr;                    ///< ツールバー
        ShogiView* shogiView = nullptr;                 ///< 盤（必須）
        TimeDisplayPresenter* timePresenter = nullptr;  ///< 盤を反転したときに時計を描き直す
    };

    /// セントラルウィジェットに盤を置き、ツールバーを設定する
    explicit MainWindowAppearanceController(const Deps& deps, QObject* parent = nullptr);

    /// ツールバーのボタンにアプリのツールチップを付ける（全部品ができてから1回呼ぶ）
    void installAppToolTips();

    // --- アクセサ ---

    QWidget* central() const { return m_central; }
    /// ツールバーを出すか（保存した設定から始める。「ツールバー」のチェックの初期値）
    bool isToolBarVisible() const;

public slots:
    /// 盤を反転する（手前に表示する側を入れ替え、駒の向きと時計の見た目を合わせる）
    void flipBoard();
    /// 指定の側（先手/後手）が手前に来るように盤の向きを合わせる（すでに合っていれば何もしない）
    void ensureBottomSide(Turn side);

    /// 盤拡大アクション
    void onActionEnlargeBoardTriggered();

    /// 盤縮小アクション
    void onActionShrinkBoardTriggered();

    /// ツールバー表示/非表示切替（設定に保存する）
    void onToolBarVisibilityToggled(bool visible);

private slots:
    /// 盤の大きさが変わったらセントラルウィジェットの最小サイズを更新し、マスの大きさを保存する
    void onBoardZoomed();

private:
    void fitCentralToBoard();
    void setupCentralWidgetContainer(QWidget* centralWidget);
    void configureToolBar(QToolBar* toolBar);
    void setupBoardInCenter();

    const Deps m_deps;
    QMainWindow* const m_mainWindow;
    QWidget* m_central = nullptr;
    QVBoxLayout* m_centralLayout = nullptr;
};

#endif // MAINWINDOWAPPEARANCECONTROLLER_H
