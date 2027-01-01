#ifndef MAINWINDOWAPPEARANCECONTROLLER_H
#define MAINWINDOWAPPEARANCECONTROLLER_H

/// @file mainwindowappearancecontroller.h
/// @brief UI外観/ウィンドウ表示制御コントローラの定義

#include <QObject>
#include <QPoint>
#include <QSize>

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
 * - セントラルウィジェットに盤を配置し、盤の最小サイズと縦方向の余白抑制を保つ（縦に広げた余剰は下段ドックへ配分する）
 * - 盤の大きさ: 利用者が盤の右下の角のドラッグか Ctrl+ホイールで決め、保存する。メインウィンドウの大きさを
 *   変えても盤の大きさは変えず、ウィンドウは盤と最小の大きさのドックが入る大きさより小さくできないようにする。
 *   ウィンドウを画面いっぱいに広げても入らないときだけ、入る大きさまで小さくして出す（保存した大きさは変えない）
 * - ツールバーの設定と表示の切り替え、ツールバーのボタンのツールチップ
 * - 盤の反転（駒の向きと時計の見た目を合わせる）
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

    // --- 画面の大きさ ---

    /// 起動時の開き方（画面の大きさ・保存した大きさ・利用者が決めた盤の大きさから決める）
    struct StartupLayout {
        QSize windowSize;            ///< ウィンドウの大きさ
        bool compactDocks = false;   ///< 画面が低いので、下の欄を棋譜の下（右の列）へ移す
        bool narrowRecord = false;   ///< 画面が狭いので、棋譜欄を細くできるようにする
    };
    /// ドックを作り、棋譜欄の列の幅を測った後に呼ぶ
    StartupLayout startupLayout() const;
    /// ウィンドウを起動時の大きさにし、盤を収める（ドックの配置を layout に合わせた後に呼ぶ）
    void openAt(const StartupLayout& layout);
    /// 次の起動のために、今のウィンドウの大きさを保存する
    void saveWindowSize() const;

    /// ウィンドウを squareSize の盤と最小の大きさのドックで開くのに要る大きさ
    QSize minimumWindowSizeFor(int squareSize) const;
    /// 盤を画面に収まる大きさにし、ウィンドウの最小の大きさを合わせる（ドック・画面の大きさが変わるたびに
    /// 自動で行う。表示の前に1回呼ぶ）
    void fitBoardToScreen();

    // --- アクセサ ---

    QWidget* central() const { return m_central; }
    /// ツールバーを出すか（保存した設定から始める。「ツールバー」のチェックの初期値）
    bool isToolBarVisible() const;

public slots:
    /// 盤を反転する（手前に表示する側を入れ替え、駒の向きと時計の見た目を合わせる）
    void flipBoard();
    /// 指定の側（先手/後手）が手前に来るように盤の向きを合わせる（すでに合っていれば何もしない）
    void ensureBottomSide(Turn side);

    /// ツールバー表示/非表示切替（設定に保存する）
    void onToolBarVisibilityToggled(bool visible);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    /// 利用者が盤を拡大・縮小した。画面に入る範囲でウィンドウも広げる
    void onBoardZoomed();
    /// 盤の右下の角を corner（画面の座標）へドラッグしている。角がそこにいちばん近くなる大きさにする
    void onBoardCornerDragged(const QPoint& corner);
    /// 角のドラッグを終えた。マスの大きさを保存する
    void onBoardCornerReleased();

private:
    class BoardLayoutItem;

    /// 盤の大きさを決めたときの条件（同じ条件では計算し直さない）
    struct FitInput {
        QSize available;      ///< ウィンドウの中身に使える画面の大きさ
        QSize layoutMinimum;  ///< 今の盤とドックの最小の大きさ
        int squareSize = 0;   ///< 利用者が決めたマスの大きさ
        bool operator==(const FitInput& other) const
        {
            return available == other.available && layoutMinimum == other.layoutMinimum && squareSize == other.squareSize;
        }
        bool operator!=(const FitInput& other) const { return !(*this == other); }
    };

    /// ウィンドウの中身に使える、今の画面の大きさ（タスクバーとウィンドウの枠を除く）
    QSize availableWindowSize() const;
    /// 中央の領域の最小の大きさを、次に使うときに計算し直させる
    void invalidateCentralSize() const;
    FitInput fitInput() const;
    bool hasFloatingDock() const;
    /// ウィンドウを画面いっぱいに広げれば入る、いちばん大きいマスの大きさ（upTo まで）
    int largestSquareOnScreen(int upTo) const;
    /// 盤の右下の角が corner（中央の領域の座標）にいちばん近くなるマスの大きさ
    int squareForCorner(const QPoint& corner) const;
    /// 盤をこれ以上大きくできないことをステータスバーで知らせる
    void showBoardLimit() const;
    void setupCentralWidgetContainer(QWidget* centralWidget);
    void configureToolBar(QToolBar* toolBar);
    void setupBoardInCenter();

    const Deps m_deps;
    QMainWindow* const m_mainWindow;
    QWidget* m_central = nullptr;
    QVBoxLayout* m_centralLayout = nullptr;
    BoardLayoutItem* m_boardItem = nullptr; ///< 中央の領域に置いた盤（m_centralLayout が所有する）
    int m_squareSize = 0;          ///< 利用者が決めたマスの大きさ（盤は、画面に入らない間だけこれより小さい）
    bool m_draggingCorner = false; ///< 盤の右下の角をドラッグしている（保存は終えたときに1回だけ）
    FitInput m_fitted;
};

#endif // MAINWINDOWAPPEARANCECONTROLLER_H
