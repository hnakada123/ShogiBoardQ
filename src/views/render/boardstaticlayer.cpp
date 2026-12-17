/// @file boardstaticlayer.cpp
/// @brief 盤面のうち局面によらない部分を画像にして貼るクラスの実装

#include "boardstaticlayer.h"

#include "boardgeometry.h"
#include "boardsurfacepainter.h"
#include "movefont.h"
#include "notationstyle.h"

#include <QPaintDevice>
#include <QPainter>
#include <QPen>
#include <QtMath>

#include <cmath>
#include <tuple>
#include <utility>

namespace {
bool rectLess(const QRect& a, const QRect& b)
{
    return std::tuple{a.x(), a.y(), a.width(), a.height()}
        < std::tuple{b.x(), b.y(), b.width(), b.height()};
}
} // namespace

bool BoardStaticLayer::Key::operator==(const Key& other) const
{
    const auto fields = [](const Key& k) {
        return std::tie(k.size, k.dpr, k.phase, k.surface, k.standA, k.standB, k.fieldSize,
                        k.cells, k.background, k.board, k.stand, k.grid, k.woodGrain, k.standWoodGrain);
    };
    return fields(*this) == fields(other);
}

const QPixmap* BoardStaticLayer::SharedCache::find(const Key& key)
{
    for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
        if (it->first == key) {
            if (it != m_entries.begin()) {
                m_entries.splice(m_entries.begin(), m_entries, it);
            }
            return &m_entries.front().second;
        }
    }
    return nullptr;
}

const QPixmap& BoardStaticLayer::SharedCache::insert(const Key& key, const QPixmap& pixmap)
{
    if (const QPixmap* existing = find(key)) {
        m_entries.front().second = pixmap;
        return *existing;
    }
    while (m_entries.size() >= m_maxEntries && !m_entries.empty()) {
        m_entries.pop_back();
    }
    m_entries.emplace_front(key, pixmap);
    return m_entries.front().second;
}

QPixmap BoardStaticLayer::renderPixmap(const Key& key, const BoardGeometry& geometry)
{
    // 端数の分だけ右下へずらすため、1物理画素の余白を持たせる。
    QPixmap image(qCeil(key.size.width() * key.dpr) + 1, qCeil(key.size.height() * key.dpr) + 1);
    image.setDevicePixelRatio(key.dpr);
    image.fill(key.background);
    QPainter imagePainter(&image);
    imagePainter.translate(key.phase / key.dpr);
    imagePainter.setRenderHint(QPainter::Antialiasing, false);
    imagePainter.setRenderHint(QPainter::TextAntialiasing, true);
    imagePainter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    paint(imagePainter, key, geometry);
    imagePainter.end();
    return image;
}

void BoardStaticLayer::draw(QPainter& painter, QSize widgetSize, const BoardGeometry& geometry,
                            const BoardColors& colors, const BoardVisuals& visuals,
                            SharedCache* sharedCache)
{
    // 端数倍率（125% など）では盤の左上が物理画素の途中に来る。画像もその端数だけずらして描き、
    // 物理画素の境目に合わせて貼ることで、直接描いたときと同じ画素にする。
    const QTransform device = painter.deviceTransform();
    const qreal dpr = painter.device()->devicePixelRatioF();
    const QPointF phase(device.dx() - std::floor(device.dx()), device.dy() - std::floor(device.dy()));

    QRect standA = geometry.stand(Turn::Black);
    QRect standB = geometry.stand(Turn::White);
    // 駒台の描画は左右の位置だけで決まるため、通常表示と反転表示で同一の静的レイヤーを共有する。
    if (rectLess(standB, standA)) std::swap(standA, standB);

    const Key key{widgetSize, dpr, phase, geometry.surface(),
                  standA, standB,
                  geometry.fieldSize(), geometry.board(),
                  colors.background, colors.board, colors.stand, colors.grid,
                  visuals.woodGrain, visuals.standWoodGrain};

    const QPixmap* targetPixmap = nullptr;
    if (sharedCache) {
        targetPixmap = sharedCache->find(key);
        if (!targetPixmap) {
            targetPixmap = &sharedCache->insert(key, renderPixmap(key, geometry));
        }
    } else {
        if (!m_image.isNull() && !(m_key == key)) {
            // 今の画像を1つ前の画像として残し、1つ前の画像が条件に合えば今の画像に戻す
            std::swap(m_image, m_spareImage);
            std::swap(m_key, m_spareKey);
        }
        if (m_image.isNull() || !(m_key == key)) {
            m_image = renderPixmap(key, geometry);
            m_key = key;
        }
        targetPixmap = &m_image;
    }

    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, false);
    painter.drawPixmap(-phase / dpr, *targetPixmap);
    painter.restore();
}

void BoardStaticLayer::paint(QPainter& painter, const Key& key, const BoardGeometry& geometry)
{
    const QSize fs = key.fieldSize;
    const int files = geometry.files();
    const int ranks = geometry.ranks();
    // 背景（畳）は renderPixmap() の image.fill(key.background) で 1px 余白込みで塗り済み。
    BoardSurfacePainter::draw(painter, key.surface, key.board, key.woodGrain, fs.width());

    // 罫線
    const QRectF grid(key.cells);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal dpr = painter.device()->devicePixelRatioF();
    const int physicalWidth = qMax(1, qRound(qMax(1.0, fs.width() / 60.0) * dpr));
    const qreal alignment = physicalWidth % 2 ? 0.5 / dpr : 0;
    painter.translate(alignment, alignment);
    painter.setPen(QPen(key.grid, physicalWidth / dpr));
    for (int c = 1; c < files; ++c) {
        const qreal x = grid.left() + c * fs.width();
        painter.drawLine(QPointF(x, grid.top()), QPointF(x, grid.bottom()));
    }
    for (int r = 1; r < ranks; ++r) {
        const qreal y = grid.top() + r * fs.height();
        painter.drawLine(QPointF(grid.left(), y), QPointF(grid.right(), y));
    }
    painter.setPen(QPen(key.grid, qMax(1.0, fs.width() / 40.0)));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(grid);
    painter.restore();

    // 駒台。持駒の配置・当たり判定はセルのまま、木肌は駒台全体を通して描く
    for (const QRect& stand : {key.standA, key.standB}) {
        BoardSurfacePainter::draw(painter, geometry.standSurface(stand), key.stand, key.standWoodGrain,
                                  fs.width());
    }

    // 星（罫線と同じ色）
    painter.save();
    painter.setBrush(key.grid);
    painter.setPen(Qt::NoPen);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal starRadius = qMax(1.5, fs.width() * 0.05);
    for (const int column : {3, 6}) {
        for (const int row : {3, 6}) {
            painter.drawEllipse(QPointF(key.cells.left() + fs.width() * column, key.cells.top() + fs.height() * row),
                                starRadius, starRadius);
        }
    }
    painter.restore();
}

void BoardStaticLayer::drawCoordinates(QPainter& painter, const BoardGeometry& geometry, const QColor& color,
                                       const QRegion& region)
{
    const int files = geometry.files();
    const int ranks = geometry.ranks();
    if (files <= 0 || ranks <= 0) return;

    const bool drawAll = region.isEmpty();
    const bool needRanks = drawAll
        || region.intersects(geometry.rankLabel(1).united(geometry.rankLabel(ranks)));
    const bool needFiles = drawAll
        || region.intersects(geometry.fileLabel(1).united(geometry.fileLabel(files)));
    if (!needRanks && !needFiles) return;

    const auto visible = [drawAll, &region](const QRect& rect) { return drawAll || region.intersects(rect); };
    painter.save();
    QFont font = painter.font();
    font.setPixelSize(geometry.labelPixelSize());
    font.setBold(false);
    painter.setPen(color);
    if (needRanks) {
        painter.setFont(MoveFont::font(font));   // 段の漢数字は指し手と同じ書体
        for (int rank = 1; rank <= ranks; ++rank) {
            const QRect label = geometry.rankLabel(rank);
            if (visible(label)) painter.drawText(label, Qt::AlignCenter, NotationStyle::rankLabel(rank));
        }
    }
    if (needFiles) {
        painter.setFont(font);
        for (int file = 1; file <= files; ++file) {
            const QRect label = geometry.fileLabel(file);
            if (visible(label)) painter.drawText(label, Qt::AlignCenter, QString::number(file));
        }
    }
    painter.restore();
}
