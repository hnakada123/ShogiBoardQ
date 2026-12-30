#ifndef SHOGITREEGRAPHICSVIEW_H
#define SHOGITREEGRAPHICSVIEW_H

/// @file shogitreegraphicsview.h
/// @brief 分岐ツリー・定跡ツリーが共有する QGraphicsView 共通基底（固定ヘッダ帯・ズーム・スクロール・ヒットテスト）

#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsView>

class QAction;
class QGraphicsRectItem;
class QMenu;
class QPainter;

/**
 * @brief 左→右ツリー図（BranchTreeView / JosekiTreeView）の共通 QGraphicsView 基盤
 *
 * シーン生成・上端固定の手数見出し帯・拡大縮小（Ctrl+ホイール / ネイティブピンチ）・
 * 自動スクロール・FontChange 時のスクロール位置保持再構築・ヘッダ除外ヒットテスト・
 * 6 キー移動判定・ズーム共通コンテキストメニュー項目を一元提供する。
 */
class ShogiTreeGraphicsView : public QGraphicsView
{
    Q_OBJECT

public:
    static constexpr int kZoomStep = 10;

    explicit ShogiTreeGraphicsView(QWidget *parent = nullptr);
    ~ShogiTreeGraphicsView() override;

    /// 表示倍率（%）
    int zoomPercent() const { return m_zoomPercent; }
    virtual void setZoomPercent(int percent) = 0;

protected:
    /// 6 キー移動（左右上下・Home・End）か
    static bool isNavigationKey(int key);
    /// 6 キー移動は、主画面のショートカット（棋譜の局面送り）より先に受け取る
    bool event(QEvent *event) override;

    void configureZoom(int minPercent, int maxPercent, int defaultPercent, int initialPercent);
    /// ズーム値をクランプして適用する（変化があれば true）
    bool setZoomClamped(int percent);
    void applyZoomTransform();

    /// 上端固定の手数見出し帯の高さを設定する（0 で非表示。ラベルは前景描画で可視範囲のみ描く）
    void setStickyHeaderHeight(qreal height);
    /// シーンクリア時にヘッダ帯参照をリセットする
    void resetStickyHeader();
    /// シーン範囲と見出し帯の高さを更新し、上端へ追従させる
    void updateSceneRectAndHeader(qreal width, qreal height, qreal headerHeight);
    void updateStickyHeader();
    qreal stickyHeaderTop() const;
    bool isPointInHeaderBand(const QPointF &scenePt) const;
    /// 固定見出し帯に手数・深さラベルを描くフック（可視水平範囲のみ描画）
    virtual void drawStickyHeaderLabels(QPainter *painter, const QRectF &visibleRect, qreal headerTop);

    /// 対象アイテムが見える位置へスクロールする（非表示時は何もしない）
    void scrollToGraphicsItem(const QGraphicsItem *item, bool center, bool snapLeftToOrigin = false);

    /// ヘッダ帯を除いて viewportPos 上の最前面 ItemT を取得する
    template <typename ItemT>
    ItemT *itemAtViewport(const QPoint &viewportPos) const
    {
        const QPointF scenePt = mapToScene(viewportPos);
        if (isPointInHeaderBand(scenePt)) return nullptr;
        const QList<QGraphicsItem *> hits = m_scene->items(scenePt);
        for (QGraphicsItem *hit : hits) {
            for (; hit; hit = hit->parentItem()) {
                if (auto *item = qgraphicsitem_cast<ItemT *>(hit)) return item;
            }
        }
        return nullptr;
    }

    struct ZoomMenuActions {
        QAction *zoomIn = nullptr;
        QAction *zoomOut = nullptr;
        QAction *zoomReset = nullptr;
    };
    /// 右クリックメニュー末尾へ「拡大・縮小・標準の大きさ（100%）」を追加する
    ZoomMenuActions appendZoomMenuActions(QMenu &menu) const;
    /// ズームメニュー項目が選ばれた場合に処理して true を返す
    bool handleZoomMenuAction(QAction *chosen, const ZoomMenuActions &actions);

    /// show / resize 後の遅延スクロール先
    virtual void scrollToFocusItem() = 0;
    /// FontChange 時に呼ばれる再構築フック
    virtual void rebuildForFontChange() = 0;

    void wheelEvent(QWheelEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;
    void drawForeground(QPainter *painter, const QRectF &rect) override;

    QGraphicsScene *m_scene = nullptr;
    QGraphicsRectItem *m_headerBand = nullptr;
    qreal m_stickyHeaderHeight = 0.0;
    int m_zoomPercent = 100;
    int m_minZoomPercent = 50;
    int m_maxZoomPercent = 200;
    int m_defaultZoomPercent = 100;
    bool m_rebuilding = false;

private slots:
    void onDeferredScrollToFocus();
};

#endif // SHOGITREEGRAPHICSVIEW_H
