#ifndef JOSEKITREEWINDOW_H
#define JOSEKITREEWINDOW_H

/// @file josekitreewindow.h
/// @brief 定跡ツリードックの中身（ツールバー・パンくず・ツリー図・ミニ盤面枠・詳細フッター）

#include <QList>
#include <QPair>
#include <QString>
#include <QWidget>

#include "josekitree.h"
#include "josekitreeview.h"

class ElideLabel;
class QHBoxLayout;
class QAction;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QSplitter;
class StepButtons;
class QVBoxLayout;

/**
 * @brief 定跡ツリードックのパネル
 *
 * ツリーデータ（JosekiTree::Snapshot）の構築や棋譜・定跡セッションの操作は持たず、
 * UI の設定変更・ノード操作をシグナルでコントローラへ通知する。
 * ミニ盤面プレビュー部品（ScaledBoardPreviewWidget）はレイヤ分離（widgets → views 禁止）のため
 * setPreviewWidget() で ui 層から注入する。
 */
class JosekiTreeWindow : public QWidget
{
    Q_OBJECT

public:
    enum class RootMode {
        FollowCurrent = 0,  ///< 現在の局面に追従
        StartPosition = 1,  ///< 棋譜の開始局面（または平手初期局面）から表示
    };

    /// パンくずバーの1項目（手数と表示文字）
    struct BreadcrumbItem {
        int ply = 0;
        QString label;
    };

    /// 定跡ツリー内ナビゲーションバー（矢印ボタン・手数入力）の状態
    struct NavigationState {
        bool enabled = false;         ///< 定跡が有効でナビゲーション欄を表示できるか
        int minPly = 0;               ///< 基準局面の手数（これより前へは戻れない）
        int currentPly = 0;           ///< 現在の表示起点の手数
        int maxPly = 0;               ///< 現在の本線で到達できる手数
        int inputMaxPly = 0;          ///< 手数入力の上限（別分岐選択時や上限到達時は広めに許可）
        bool maxPlyTruncated = false; ///< 本線が探索上限手数で打ち切られているか
        bool canGoBack = false;       ///< 戻る系ボタンが有効か
        bool canGoForward = false;    ///< 進む系ボタンが有効か
    };

    /// ツールバーから取得するフィルタ設定
    struct FilterSettings {
        RootMode rootMode = RootMode::FollowCurrent;
        int maxDepth = JosekiTree::Options::kDefaultMaxDepth;
        int maxMovesPerPosition = JosekiTree::Options::kDefaultMovesPerPosition;
        double minRatioPercent = 0.0;
        int minFrequency = 0;
        int maxNodes = JosekiTree::Options::kDefaultMaxNodes;
        JosekiTree::SortOrder sortOrder = JosekiTree::SortOrder::BookOrder;
    };

    explicit JosekiTreeWindow(QWidget *parent = nullptr);
    ~JosekiTreeWindow() override;

    JosekiTreeView *treeView() const { return m_treeView; }

    /// 右ペインにミニ盤面プレビュー部品を注入する（所有は本ウィジェットの子になる）
    void setPreviewWidget(QWidget *widget);

    /// 現在のツールバー設定を取得する
    FilterSettings filterSettings() const;

    /// 固定（ピン留め）状態を表示へ反映する
    void setPinned(bool pinned, const QString &pinDescription = QString());
    bool isPinned() const { return m_pinned; }

    /// パンくずバーを更新する（空ならバーを隠す。followsKifu が true のときは棋譜ナビゲーション可否に従う）
    void setBreadcrumbs(const QList<BreadcrumbItem> &items, bool followsKifu = true);

    /// 棋譜ナビゲーション（棋譜パンくずクリック）の有効・無効を切り替える
    void setNavigationEnabled(bool enabled);

    /// 定跡ツリー内ナビゲーションバー（矢印ボタン・手数入力）の表示を更新する
    void setNavigationState(const NavigationState &state);

    /// 定跡編集の「元に戻す」ボタンの有効状態と説明文を更新する
    void setUndoState(bool canUndo, const QString &undoText = QString());

    /// 構築中の表示を切り替える
    void setBuilding(bool building);

    /// スナップショットとステータス文を反映する
    void setSnapshot(const JosekiTree::Snapshot &snapshot, const QString &rootLabel,
                     const QString &statusText, const QString &emptyMessage = QString());

    /// 選択中ノードの詳細欄と「この局面へ移動」ボタンの有効状態を更新する
    void setSelectionDetail(const QString &detailText, const QString &previewHeading,
                            bool canActivateSelected, const QString &activateButtonText);

    /// 深さを表示領域の横幅に合わせて自動調整するモードか
    bool isAutoDepth() const { return m_autoDepth; }
    void setAutoDepth(bool enabled);

    /// 自動深さモード時に現在のビュー横幅から深さスピンボックスを同期する（値が変化したら true）
    bool syncAutoDepth();

    /// ミニ盤面プレビューが開いているか
    bool isPreviewVisible() const;

signals:
    /// フィルタ・ルートモードの変更
    void filterSettingsChanged();
    /// ルート固定（ピン留め）の切替
    void pinToggled(bool pinned);
    /// 個別展開・省略解除のリセット
    void resetExpansionsRequested();
    /// 直前の定跡変更を元に戻す
    void undoRequested();
    /// パンくずの手数ボタンをクリックした
    void breadcrumbPlyRequested(int ply);
    /// 定跡ツリー内の局面送り（最初・10手戻る・1手戻る・1手進む・10手進む・最後）
    void navigateFirstRequested();
    void navigateBack10Requested();
    void navigatePrevRequested();
    void navigateNextRequested();
    void navigateFwd10Requested();
    void navigateLastRequested();
    /// 定跡ツリー内で前後の分岐点へ移動する
    void navigatePrevBranchRequested();
    void navigateNextBranchRequested();
    /// 手数スピンボックスで移動先の手数を指定した
    void navigateToPlyRequested(int ply);
    /// プレビュー欄の「この局面へ移動 / この手を指す」ボタンを押した
    void activateSelectedRequested();
    /// プレビュー欄の盤面反転ボタンを押した
    void previewFlipRequested();
    /// ミニ盤面プレビューの表示切替
    void previewVisibilityChanged(bool visible);

private slots:
    void onRootModeChanged(int index);
    void onDepthSpinChanged();
    void onFittingMaxDepthChanged(int maxDepth);
    void onAutoDepthToggled(bool enabled);
    void onResetButtonClicked();
    void onFilterControlChanged();
    void onSortOrderChanged(int index);
    void onSubLabelModeChanged(int index);
    void onPinButtonToggled(bool checked);
    void onSearchTextChanged(const QString &text);
    void onSearchReturnPressed();
    void onPreviewToggled(bool checked);
    void onSplitterMoved(int pos, int index);
    void onBreadcrumbButtonClicked();
    void onPlySpinValueChanged(int value);

private:
    void setupUi();
    QWidget *buildToolbar();
    QWidget *buildNavigationBar();
    void addFilterControls(QWidget *toolbar, QLayout *flow);
    void addDisplayControls(QWidget *toolbar, QLayout *flow);
    QWidget *buildPreviewPane();
    void loadSettings();
    void saveFilterSettings() const;
    void applyPreviewVisibility(bool visible);
    void updateDepthSpinToolTip();
    void updateBreadcrumbEnabledState();

    QComboBox *m_rootModeCombo = nullptr;
    QPushButton *m_pinButton = nullptr;
    QSpinBox *m_depthSpin = nullptr;
    QSpinBox *m_movesSpin = nullptr;
    QDoubleSpinBox *m_minRatioSpin = nullptr;
    QSpinBox *m_minFreqSpin = nullptr;
    QSpinBox *m_maxNodesSpin = nullptr;
    QComboBox *m_sortCombo = nullptr;
    QComboBox *m_subLabelCombo = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QLabel *m_searchCountLabel = nullptr;
    QPushButton *m_previewButton = nullptr;
    QPushButton *m_resetButton = nullptr;
    QPushButton *m_undoButton = nullptr;
    QAction *m_undoShortcutAction = nullptr;

    StepButtons *m_stepButtons = nullptr;
    QPushButton *m_prevBranchButton = nullptr;
    QPushButton *m_nextBranchButton = nullptr;
    QSpinBox *m_plySpin = nullptr;
    QLabel *m_maxPlyLabel = nullptr;

    QWidget *m_breadcrumbBar = nullptr;
    QHBoxLayout *m_breadcrumbLayout = nullptr;

    QSplitter *m_splitter = nullptr;
    JosekiTreeView *m_treeView = nullptr;
    QWidget *m_previewContainer = nullptr;
    QVBoxLayout *m_previewHostLayout = nullptr;
    ElideLabel *m_previewHeadingLabel = nullptr;
    QPushButton *m_flipPreviewButton = nullptr;
    QPushButton *m_activateButton = nullptr;

    ElideLabel *m_detailLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_buildingLabel = nullptr;

    bool m_loadingSettings = false;
    bool m_updatingNavigation = false;
    bool m_autoDepth = true;
    bool m_pinned = false;
    bool m_navigationEnabled = true;
    bool m_breadcrumbsFollowKifu = true;
};

#endif // JOSEKITREEWINDOW_H
