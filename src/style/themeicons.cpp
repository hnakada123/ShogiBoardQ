/// @file themeicons.cpp
/// @brief 線画のアイコンを今の配色の色で描くアイコンの実装

#include "themeicons.h"

#include "themecolors.h"

#include <QAction>
#include <QIconEngine>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <utility>

namespace {

/// 元のアイコンを描いた画像の、画素ごとの色を今の配色の色に置き換える
class ShadedIconEngine final : public QIconEngine
{
public:
    explicit ShadedIconEngine(QIcon source) : m_source(std::move(source)) {}

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override
    {
        const qreal scale = painter->device() ? painter->device()->devicePixelRatio() : 1.0;
        painter->drawPixmap(rect, scaledPixmap(rect.size() * scale, mode, state, scale));
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return scaledPixmap(size, mode, state, 1.0);
    }

    // size は画素の数（Qt の QIconEngine と同じ）
    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override
    {
        QImage image = m_source.pixmap(size, 1.0, QIcon::Normal, state).toImage()
                           .convertToFormat(QImage::Format_ARGB32);
        // 押せない項目は、同じ絵を薄く出す
        const int opacity = mode == QIcon::Disabled ? 40 : 100;
        QRgb lastSource = 0;
        QRgb lastResult = 0;
        for (int y = 0; y < image.height(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                const int alpha = qAlpha(line[x]);
                if (alpha == 0) continue;
                const QRgb opaque = line[x] | 0xff000000;
                if (opaque != lastSource) {
                    lastSource = opaque;
                    lastResult = AppTheme::shade(QColor::fromRgb(opaque)).rgb();
                }
                line[x] = qRgba(qRed(lastResult), qGreen(lastResult), qBlue(lastResult), alpha * opacity / 100);
            }
        }
        QPixmap result = QPixmap::fromImage(std::move(image));
        result.setDevicePixelRatio(scale);
        return result;
    }

    QSize actualSize(const QSize& size, QIcon::Mode mode, QIcon::State state) override
    {
        return m_source.actualSize(size, mode, state);
    }

    QList<QSize> availableSizes(QIcon::Mode mode, QIcon::State state) override
    {
        return m_source.availableSizes(mode, state);
    }

    QString key() const override { return QStringLiteral("sbqShaded"); }
    QIconEngine* clone() const override { return new ShadedIconEngine(m_source); }
    bool isNull() override { return m_source.isNull(); }

private:
    QIcon m_source;
};

} // namespace

QIcon AppTheme::shadedIcon(const QIcon& source)
{
    // QIcon がエンジンを所有する
    return isDark() && !source.isNull() ? QIcon(new ShadedIconEngine(source)) : source;
}

QIcon AppTheme::icon(const QString& path)
{
    return shadedIcon(QIcon(path));
}

void AppTheme::shadeActionIcons(const QObject* root)
{
    if (!isDark()) return;
    const QList<QAction*> actions = root->findChildren<QAction*>();
    for (QAction* action : actions) action->setIcon(shadedIcon(action->icon()));
}
