#ifndef JOSEKITREEWINDOW_H
#define JOSEKITREEWINDOW_H

/// @file josekitreewindow.h
/// @brief 定跡ツリードックの中身

#include <QList>
#include <QString>
#include <QWidget>

#include "josekitree.h"
#include "josekitreebreadcrumbbar.h"
#include "josekitreenavigationbar.h"
#include "josekitreetoolbar.h"
#include "josekitreeview.h"

class ElideLabel;
class JosekiTreePreviewPane;
class QAction;
class QLabel;
class QSplitter;

/**
 * @brief 定跡ツリードックのパネル
 *
 * 上から、操作列（JosekiTreeToolBar）・局面送りの列（JosekiTreeNavigationBar）・起点までの手順
 * （JosekiTreeBreadcrumbBar）・図（JosekiTreeView）とミニ盤面の枠（JosekiTreePreviewPane）・選んだ手の説明・
 * 状態を並べる。部品と有効・無効・文はそれぞれが持ち、このクラスは並べることと、ui 層との受け渡しだけを受け持つ。
 *
 * ツリーデータ（JosekiTree::Snapshot）の構築や棋譜・定跡セッションの操作は持たず、
 * UI の設定変更・ノード操作をシグナルでコントローラへ通知する。
 */
class JosekiTreeWindow : public QWidget
{
    Q_OBJECT

public:
    using RootMode = JosekiTreeToolBar::RootMode;
    using FilterSettings = JosekiTreeToolBar::FilterSettings;
    using BreadcrumbItem = JosekiTreeBreadcrumbBar::Item;
    using NavigationState = JosekiTreeNavigationBar::State;

    explicit JosekiTreeWindow(QWidget *parent = nullptr);
    ~JosekiTreeWindow() override;

    JosekiTreeView *treeView() const { return m_treeView; }

    /// 右ペインにミニ盤面プレビュー部品を注入する（所有は本ウィジェットの子になる）
    void setPreviewWidget(QWidget *widget);

    /// 現在のツールバー設定を取得する
    FilterSettings filterSettings() const;

    /// 固定（ピン留め）状態を表示へ反映する
    void setPinned(bool pinned, const QString &pinDescription = QString());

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
    bool isAutoDepth() const { return m_treeView->isAutoDepthEnabled(); }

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
    /// 定跡ツリー内の局面送り（最初・相対手数移動・最後）
    void navigateFirstRequested();
    void navigateStepRequested(int delta);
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
    void onPreviewToggled(bool visible);
    void onSplitterMoved();

private:
    void setupUi();
    void wireParts();

    JosekiTreeToolBar *m_toolBar = nullptr;
    JosekiTreeNavigationBar *m_navigationBar = nullptr;
    JosekiTreeBreadcrumbBar *m_breadcrumbBar = nullptr;
    QSplitter *m_splitter = nullptr;
    JosekiTreeView *m_treeView = nullptr;
    JosekiTreePreviewPane *m_previewPane = nullptr;
    ElideLabel *m_detailLabel = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLabel *m_buildingLabel = nullptr;
    QAction *m_undoShortcutAction = nullptr;
};

#endif // JOSEKITREEWINDOW_H
