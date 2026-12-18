#ifndef BOARDRENDERER_H
#define BOARDRENDERER_H

/// @file boardrenderer.h
/// @brief イミュータブルな BoardRenderState から将棋盤全体を描画するステートレス描画器

#include "boardcolors.h"
#include "boardgeometry.h"
#include "boardlocation.h"
#include "boardoverlays.h"
#include "boardstaticlayer.h"
#include "boardvisuals.h"
#include "shogiposition.h"
#include "shogitypes.h"

#include <QFont>
#include <QIcon>
#include <QImage>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QRegion>
#include <QSize>
#include <QString>

#include <functional>
#include <optional>
#include <utility>

class QPainter;

/// ハイライト層1件の描画データ
struct BoardHighlightOverlay {
    BoardHighlightLayer layer = BoardHighlightLayer::LastMoveFrom;
    QList<BoardLocation> locations;
    qreal hintGlow = 1.0;
};

/// ドラッグ中の持ち上げ駒オーバーレイ（盤/駒台/駒箱からの1枚減算元も兼ねる）
struct BoardDragOverlay {
    BoardLocation from;
    Piece piece = Piece::None;
    QPoint pos;
};

/// オフスクリーン／プレビュー描画用の対局者カード情報
struct BoardCardOverlay {
    bool enabled = false;
    bool showClocks = false;
    bool showTurnBadge = true;
    Turn activeSide = Turn::Black;
    QString blackName;
    QString whiteName;
    QString blackClock;
    QString whiteClock;
};

/// 1フレームの盤面描画に必要なイミュータブル状態スナップショット
struct BoardRenderState {
    Position position;
    BoardGeometry geometry;
    BoardColors colors;
    BoardVisuals visuals;
    QString pieceStyle;                     ///< 未設定時は BoardAppearance::instance().pieceStyle() を 1 回だけ解決
    QSize targetSize;                       ///< 空なら geometry.viewSize()
    bool positionEditMode = false;
    Turn pieceBoxSide = Turn::Black;
    int cardHeight = 0;                     ///< 駒箱配置時の対局者カード高さ（0 なら未配置）
    std::optional<BoardDragOverlay> drag;   ///< ドラッグ中の駒（無ければ nullopt）
    QList<BoardHighlightOverlay> highlights;
    QList<BoardArrow> arrows;
    BoardCardOverlay cards;                 ///< プレビュー・画像出力用の対局者カード描画
    QFont baseFont;                         ///< 座標・カード描画の基準書体
    bool compactStand = false;              ///< 詰将棋一覧プレビュー向けの 1 列駒台描画
    QString emptyStandText;                 ///< compactStand 時に持駒 0 枚で表示する文言
    std::function<QIcon(Piece, bool)> pieceIconProvider; ///< 未設定時は PieceImageProvider::instance() を使用
};

/**
 * @brief 将棋盤・駒台・駒箱・ハイライト・矢印・対局者カードのステートレス描画器
 *
 * ShogiView・ScaledBoardPreviewWidget・BoardAppearancePreview・TsumePositionPreview・
 * cli/BoardImageRenderer のすべてが単一の描画パスを共用する。
 * 描画中に状態を変更せず、PieceImageProvider と BoardStaticLayer のみを使用する。
 */
namespace BoardRenderer {

/// 矢印の太さ・矢じり・順位の丸印の大きさ（描画とダーティ領域計算の単一正本）
struct ArrowMetrics {
    explicit ArrowMetrics(int squareSize)
        : width(qMax(3, squareSize / 12))
        , headSize(qMax(10, squareSize / 4))
        , labelFontSize(qMax(10, squareSize / 4))
        , circleRadius(static_cast<int>(labelFontSize * 0.8))
    {
    }
    int width;
    int headSize;
    int labelFontSize;
    int circleRadius;

    int cullMargin() const { return qMax(headSize, circleRadius) + width + 2; }
};

/// 矢印の始点と終点のマス矩形を返す（駒打ちは駒台セル、盤上移動は盤面マス）
std::pair<QRect, QRect> arrowEnds(const BoardGeometry& geometry, const BoardArrow& arrow);

/// 盤・駒台・駒箱の型安全位置の矩形を返す
QRect locationRect(const BoardGeometry& geometry, const BoardLocation& loc,
                   bool positionEditMode = false, int cardHeight = 0, int areaHeight = 0);

/// 盤面・駒台・駒箱の再描画対象矩形（盤上駒の影のはみ出しを含む）
QRect locationPaintRect(const BoardGeometry& geometry, const BoardLocation& loc,
                        const BoardVisuals& visuals, bool positionEditMode = false,
                        int cardHeight = 0, int areaHeight = 0);

/// ドラッグ中の駒が塗る矩形（ウィジェット座標）。drag 無効時は空
QRect draggingPieceRect(const std::optional<BoardDragOverlay>& drag, QSize field, const BoardVisuals& visuals);

/// ハイライト層のみを描画する
void drawHighlights(QPainter& painter, const BoardGeometry& geometry,
                    const QList<BoardHighlightOverlay>& highlights, const QRegion& dirty,
                    bool positionEditMode = false, int cardHeight = 0, int areaHeight = 0);

/// 候補手矢印のみを描画する（dirty が空でなければ、掛かる矢印だけを描く）
void drawArrows(QPainter& painter, const BoardGeometry& geometry,
                const QList<BoardArrow>& arrows, const QRegion& dirty = {});

/// 盤面全体（背景〜最前面ドラッグ駒・任意カード）を painter へ描画する
void paint(QPainter& painter, const BoardRenderState& state, const QRegion& dirtyRegion,
           BoardStaticLayer& staticLayer, BoardStaticLayer::SharedCache* sharedCache = nullptr);

/// 盤面全体をオフスクリーン QImage へ直接描画する（隠し QWidget::grab() 不要）
QImage renderToImage(const BoardRenderState& state, BoardStaticLayer& staticLayer,
                     BoardStaticLayer::SharedCache* sharedCache = nullptr, qreal scale = 1.0);

} // namespace BoardRenderer

#endif // BOARDRENDERER_H
