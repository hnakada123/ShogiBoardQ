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
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QSplitter;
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

    /// パンくずバーを更新する（空ならバーを隠す）
    void setBreadcrumbs(const QList<BreadcrumbItem> &items);

    /// 構築中の表示を切り替える
    void setBuilding(bool building);

    /// スナップショットとステータス文を反映する
    void setSnapshot(const JosekiTree::Snapshot &snapshot, const QString &rootLabel,
                     const QString &statusText, const QString &emptyMessage = QString());

    /// 選択中ノードの詳細欄と「この局面へ移動」ボタンの有効状態を更新する
    void setSelectionDetail(const QString &detailText, const QString &previewHeading,
                            bool canActivateSelected, const QString &activateButtonText);

    /// オンザフライ定跡切替時などに深さを反映する（temporaryOverride=true の間は設定ファイルへ上書き保存しない）
    void setMaxDepth(int depth, bool temporaryOverride = false);
    bool isDepthTemporarilyOverridden() const { return m_depthAutoOverridden; }

    /// ミニ盤面プレビューが開いているか
    bool isPreviewVisible() const;

signals:
    /// フィルタ・ルートモードの変更
    void filterSettingsChanged();
    /// ルート固定（ピン留め）の切替
    void pinToggled(bool pinned);
    /// 個別展開・省略解除のリセット
    void resetExpansionsRequested();
    /// パンくずの手数ボタンをクリックした
    void breadcrumbPlyRequested(int ply);
    /// プレビュー欄の「この局面へ移動 / この手を指す」ボタンを押した
    void activateSelectedRequested();
    /// プレビュー欄の盤面反転ボタンを押した
    void previewFlipRequested();
    /// ミニ盤面プレビューの表示切替
    void previewVisibilityChanged(bool visible);

private slots:
    void onRootModeChanged(int index);
    void onDepthSpinChanged();
    void onFilterControlChanged();
    void onSortOrderChanged(int index);
    void onSubLabelModeChanged(int index);
    void onPinButtonToggled(bool checked);
    void onSearchTextChanged(const QString &text);
    void onSearchReturnPressed();
    void onPreviewToggled(bool checked);
    void onSplitterMoved(int pos, int index);
    void onBreadcrumbButtonClicked();

private:
    void setupUi();
    QWidget *buildToolbar();
    void addFilterControls(QWidget *toolbar, QLayout *flow);
    void addDisplayControls(QWidget *toolbar, QLayout *flow);
    QWidget *buildPreviewPane();
    void loadSettings();
    void saveFilterSettings() const;
    void applyPreviewVisibility(bool visible);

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
    bool m_depthAutoOverridden = false;
    bool m_pinned = false;
};

#endif // JOSEKITREEWINDOW_H
