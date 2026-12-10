#ifndef BOARDSTATICLAYER_H
#define BOARDSTATICLAYER_H

/// @file boardstaticlayer.h
/// @brief 盤面のうち局面によらない部分を画像にして貼るクラスの定義

#include "boardcolors.h"
#include "boardvisuals.h"

#include <QColor>
#include <QPixmap>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QRegion>
#include <QSize>

#include <cstddef>
#include <list>
#include <utility>

class QPainter;
class BoardGeometry;

/**
 * @brief 背景・盤の木肌と縁・影・罫線・星・駒台の木肌を描いた画像
 *
 * これらは局面によらず変わらないため、画像にしておいて貼る。
 * 影の角丸の塗りや罫線のアンチエイリアスは盤全体の大きさで計算されるので、
 * 駒を動かすたびに描き直すと全面の再描画が重くなる。
 * 寸法・配色・質感・物理画素に対する位置が変わったときだけ作り直す。
 * 駒台矩形は正規化してキーに含めるため、先手・後手の向きが異なる盤面同士でも
 * SharedCache を通じて 1 枚の Pixmap を共有できる。
 */
class BoardStaticLayer
{
public:
    /// 画像を作った条件（駒台は左右順で正規化）
    struct Key {
        QSize size;
        qreal dpr = 0;
        QPointF phase;      // 物理画素に対する描画位置の端数
        QRectF surface;
        QRect standA;
        QRect standB;
        QSize fieldSize;
        QRect cells;        // 盤のマス目
        QColor background;
        QColor board;
        QColor stand;
        QColor grid;
        bool woodGrain = false;
        bool standWoodGrain = false;
        bool operator==(const Key& other) const;
    };

    /**
     * @brief 複数のプレビューウィジェット間で盤面静的レイヤー Pixmap を共有する非静的 LRU キャッシュ
     *
     * ダイアログ等の寿命に紐づけて所有することで、QGuiApplication 終了前に安全に破棄される。
     * 端数 DPR 環境で各カードの物理画素位相（phase）が異なっても最大 maxEntries 件まで共有できる。
     */
    class SharedCache
    {
    public:
        explicit SharedCache(std::size_t maxEntries = 16) : m_maxEntries(maxEntries) {}
        const QPixmap* find(const Key& key);
        const QPixmap& insert(const Key& key, const QPixmap& pixmap);
        void clear() { m_entries.clear(); }

    private:
        std::size_t m_maxEntries = 16;
        std::list<std::pair<Key, QPixmap>> m_entries;
    };

    /// 画像を貼る（sharedCache があればそこから共有し、無ければ自前の 2 スロットキャッシュを使う）
    void draw(QPainter& painter, QSize widgetSize, const BoardGeometry& geometry,
              const BoardColors& colors, const BoardVisuals& visuals,
              SharedCache* sharedCache = nullptr);
    /// 今の画像の識別子。作り直すと変わり、1つ前の画像に戻すと元の値に戻る
    qint64 cacheKey() const { return m_image.cacheKey(); }

    /// 筋・段の文字を描く（盤の外側の帯。段の漢数字は指し手と同じ書体）。画像には入れず、ハイライトの上に描く。
    /// region が空でなければ、掛かる文字だけを描く（盤 ShogiView と詰将棋問題一覧のプレビューで共通）
    static void drawCoordinates(QPainter& painter, const BoardGeometry& geometry, const QColor& color,
                                const QRegion& region = {});

private:
    static QPixmap renderPixmap(const Key& key, const BoardGeometry& geometry);
    static void paint(QPainter& painter, const Key& key, const BoardGeometry& geometry);

    QPixmap m_image;
    Key m_key;
    // 1つ前の条件で作った画像。盤の回転・拡大と縮小を行き来するときに作り直さず使い回す
    QPixmap m_spareImage;
    Key m_spareKey;
};

#endif // BOARDSTATICLAYER_H
