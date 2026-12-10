#ifndef SHOGIVIEWHIGHLIGHTING_H
#define SHOGIVIEWHIGHLIGHTING_H

/// @file shogiviewhighlighting.h
/// @brief 将棋盤面のハイライト・矢印の責務を担うクラスの定義

#include <QColor>
#include <QList>
#include <QObject>
#include <QRect>
#include <array>
#include <functional>

#include "boardlocation.h"
#include "boardoverlays.h"
#include "shogitypes.h"

class BoardGeometry;
class QPainter;
class QRegion;
class QVariant;
class QVariantAnimation;

/// 盤面のハイライト描画・矢印描画を担当するクラス（対局者カードの手番表示は BoardChromeWidget）。
/// ShogiView が所有し、描画時やスタイル変更時に委譲する。ハイライトと矢印は ShogiView::highlighting() から
/// これに直接渡す（ShogiView は転送しない）
class ShogiViewHighlighting : public QObject
{
    Q_OBJECT

public:
    static constexpr int kLayerCount = kBoardHighlightLayerCount;
    using Arrow = BoardArrow;

    /// 描画先ビューとの疎結合ホスト（ShogiView 具象型へ逆依存しない）
    struct Host {
        std::function<bool()> hasBoard;
        std::function<const BoardGeometry&()> geometry;
        std::function<QRect(const BoardLocation&)> locationRect;
        std::function<void()> updateAll;
        std::function<void(const QRect&)> updateRect;
        std::function<void(const QRegion&)> updateRegion;
    };

    explicit ShogiViewHighlighting(Host host, QObject* parent = nullptr);

    // ──────────────── ハイライト ────────────────
    /// 層のマスを置き換える（変わったマスだけ描き直す）
    void setHighlights(BoardHighlightLayer layer, const QList<BoardLocation>& locations);
    const QList<BoardLocation>& highlights(BoardHighlightLayer layer) const;
    qreal hintGlow() const { return m_hintGlow; }

    // ──────────────── 矢印管理 ────────────────
    void setArrows(const QList<Arrow>& arrows);
    const QList<Arrow>& arrows() const { return m_arrows; }

    // ──────────────── 描画 ────────────────
    /// dirty（再描画範囲）に掛からないマスは描かない。
    void drawHighlights(QPainter& painter, const QRegion& dirty);
    void drawArrows(QPainter& painter);

private slots:
    /// ヒントの光の明るさを進め、ヒントのマスだけを描き直す
    void onHintPulse(const QVariant& value);

private:
    /// ヒントのマスがあれば光の往復を動かし、無ければ止める
    void updateHintPulse();
    /// 矢印（線・矢じり・順位の丸印）が掛かる範囲。描き直す範囲を矢印の分だけに絞るために使う
    QRegion arrowsPaintRegion(const QList<Arrow>& arrows) const;
    /// 前後に共通の矢印の見た目が変わらないか（変わらなければ、消える矢印と新しい矢印の範囲だけを描き直せる）
    static bool keepsCommonArrows(const QList<Arrow>& before, const QList<Arrow>& after);
    /// 位置を描き直す（範囲外なら盤全体）
    void updateLocations(const QList<BoardLocation>& locations);

    Host m_host;

    // ハイライト/矢印データ
    std::array<QList<BoardLocation>, kLayerCount> m_layers;
    QList<Arrow> m_arrows;
    /// ヒントの光の往復（ヒントを出している間だけ動かす）と、今の明るさ（0〜1）
    QVariantAnimation* m_hintPulse = nullptr;
    qreal m_hintGlow = 1.0;
};

#endif // SHOGIVIEWHIGHLIGHTING_H
