/// @file tst_theme_colors.cpp
/// @brief 画面の配色（明るい・暗い）の色の規則・スタイルシート・アイコンのテスト

#include <QtTest>

#include <QApplication>
#include <QCheckBox>
#include <QPainter>
#include <QRegularExpression>

#include <cmath>

#include "applicationstyle.h"
#include "apptheme.h"
#include "tablestyles.h"
#include "themecolors.h"
#include "themeicons.h"

namespace {

double luminance(const QColor& color)
{
    const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
}

/// WCAG のコントラスト比
double contrast(const QColor& a, const QColor& b)
{
    const double la = luminance(a) + 0.05;
    const double lb = luminance(b) + 0.05;
    return qMax(la, lb) / qMin(la, lb);
}

/// スタイルシートの規則の宣言から、性質 name の #rrggbb を取り出す（無ければ無効な色）
QColor declared(const QString& body, const QString& name)
{
    const QRegularExpression re(QStringLiteral("(?:^|[;{\\s])%1\\s*:\\s*(#[0-9a-fA-F]{6})").arg(name));
    const QRegularExpressionMatch match = re.match(body);
    return match.hasMatch() ? QColor(match.captured(1)) : QColor();
}

} // namespace

class TestThemeColors : public QObject
{
    Q_OBJECT

private slots:
    void cleanup() { AppTheme::setScheme(AppTheme::Scheme::Light); }

    void resolvesSetting()
    {
        QCOMPARE(AppTheme::resolveScheme(QStringLiteral("dark")), AppTheme::Scheme::Dark);
        QCOMPARE(AppTheme::resolveScheme(QStringLiteral("light")), AppTheme::Scheme::Light);
    }

    void lightKeepsColors()
    {
        const QColor color(0x12, 0x34, 0x56, 0x78);
        QCOMPARE(AppTheme::shade(color), color);
        const QString css = QStringLiteral("QLabel { color: #333; background: #FFF9C4; }");
        QCOMPARE(AppTheme::themed(css), css);
    }

    void darkInvertsLightness()
    {
        AppTheme::setScheme(AppTheme::Scheme::Dark);
        const QColor paper = AppTheme::shade(QColor(Qt::white));
        const QColor ink = AppTheme::shade(QColor(Qt::black));
        QVERIFY(luminance(paper) < 0.03);
        QVERIFY(luminance(ink) > 0.75);
        QVERIFY(contrast(paper, ink) > 12.0);
        // 透明度と色合いは保つ
        const QColor red = AppTheme::shade(QColor(0xb7, 0x1c, 0x1c, 0x40));
        QCOMPARE(red.alpha(), 0x40);
        QVERIFY(red.red() > red.green() + 40);
        QVERIFY(!AppTheme::shade(QColor()).isValid());
    }

    void themedReplacesOnlyColors()
    {
        AppTheme::setScheme(AppTheme::Scheme::Dark);
        const QString result = AppTheme::themed(
            QStringLiteral("QWidget#abcdefBox { color: #000; width: 12px; border: 1px solid #ffffff; }"));
        QVERIFY2(result.contains(QStringLiteral("QWidget#abcdefBox")), qPrintable(result));
        QVERIFY(result.contains(AppTheme::shade(QColor(Qt::black)).name()));
        QVERIFY(result.contains(AppTheme::shade(QColor(Qt::white)).name()));
        QVERIFY(!result.contains(QStringLiteral("#ffffff")));
        QVERIFY(result.contains(QStringLiteral("width: 12px")));
    }

    /// 暗い配色の共通スタイルシートは、文字と地を両方決める規則のすべてで文字が読める
    void darkStyleSheetIsReadable()
    {
        AppTheme::setScheme(AppTheme::Scheme::Dark);
        const QString css = AppTheme::styleSheet() + TableStyles::thinking(10);
        QVERIFY(!css.contains(QStringLiteral("{{")));
        const QColor window = AppTheme::paletteFor(AppTheme::Scheme::Dark).color(QPalette::Window);
        const QColor base = AppTheme::paletteFor(AppTheme::Scheme::Dark).color(QPalette::Base);
        static const QRegularExpression rule(QStringLiteral("([^{}]+)\\{([^{}]*)\\}"));
        int checked = 0;
        QRegularExpressionMatchIterator it = rule.globalMatch(css);
        while (it.hasNext()) {
            const QRegularExpressionMatch match = it.next();
            const QString selector = match.captured(1).trimmed();
            const QColor text = declared(match.captured(2), QStringLiteral("color"));
            if (!text.isValid()) continue;
            QColor background = declared(match.captured(2), QStringLiteral("background-color"));
            if (!background.isValid()) background = declared(match.captured(2), QStringLiteral("background"));
            const bool disabled = selector.contains(QStringLiteral(":disabled"));
            const double required = disabled ? 1.8 : 4.5;
            const QList<QColor> grounds = background.isValid() ? QList<QColor>{background}
                                                               : QList<QColor>{window, base};
            for (const QColor& ground : grounds) {
                const double ratio = contrast(text, ground);
                QVERIFY2(ratio >= required,
                         qPrintable(QStringLiteral("%1: %2 on %3 = %4")
                                        .arg(selector, text.name(), ground.name()).arg(ratio, 0, 'f', 2)));
                ++checked;
            }
        }
        QVERIFY(checked > 40);
    }

    void darkPaletteIsReadable()
    {
        const QPalette palette = AppTheme::paletteFor(AppTheme::Scheme::Dark);
        QVERIFY(contrast(palette.color(QPalette::WindowText), palette.color(QPalette::Window)) >= 7.0);
        QVERIFY(contrast(palette.color(QPalette::Text), palette.color(QPalette::Base)) >= 7.0);
        QVERIFY(contrast(palette.color(QPalette::Text), palette.color(QPalette::AlternateBase)) >= 7.0);
        QVERIFY(contrast(palette.color(QPalette::ButtonText), palette.color(QPalette::Button)) >= 7.0);
        QVERIFY(contrast(palette.color(QPalette::HighlightedText), palette.color(QPalette::Highlight)) >= 4.5);
        QVERIFY(contrast(palette.color(QPalette::ToolTipText), palette.color(QPalette::ToolTipBase)) >= 7.0);
        QVERIFY(contrast(palette.color(QPalette::Link), palette.color(QPalette::Window)) >= 4.5);
        QCOMPARE(palette.color(QPalette::Inactive, QPalette::Text), palette.color(QPalette::Active, QPalette::Text));
    }

    /// 線画のアイコンは、暗い配色では明るい線になる。押せない項目は薄い
    void iconsFollowScheme()
    {
        QPixmap drawing(24, 24);
        drawing.fill(Qt::transparent);
        {
            QPainter painter(&drawing);
            painter.fillRect(8, 8, 8, 8, QColor(0x52, 0x60, 0x6d));
        }
        const QIcon source(drawing);
        QCOMPARE(AppTheme::shadedIcon(source).pixmap(24).toImage().pixelColor(12, 12), QColor(0x52, 0x60, 0x6d));

        AppTheme::setScheme(AppTheme::Scheme::Dark);
        const QIcon shaded = AppTheme::shadedIcon(source);
        const QImage normal = shaded.pixmap(QSize(24, 24), 1.0).toImage();
        const QColor base = AppTheme::paletteFor(AppTheme::Scheme::Dark).color(QPalette::Base);
        QVERIFY(contrast(normal.pixelColor(12, 12), base) >= 4.5);
        QCOMPARE(normal.pixelColor(1, 1).alpha(), 0);
        const QImage disabled = shaded.pixmap(QSize(24, 24), 1.0, QIcon::Disabled).toImage();
        QVERIFY(disabled.pixelColor(12, 12).alpha() < normal.pixelColor(12, 12).alpha());
        QVERIFY(AppTheme::shadedIcon(QIcon()).isNull());
        // 端数倍率の画面でも、頼んだ大きさで描く
        const QPixmap scaled = shaded.pixmap(QSize(24, 24), 1.5);
        QCOMPARE(scaled.deviceIndependentSize().toSize(), QSize(24, 24));
    }

    /// チェックの枠は、暗い地の上でも見える
    void checkBoxOutlineIsVisible()
    {
        QApplication::setStyle(ApplicationStyle::create());
        AppTheme::setScheme(AppTheme::Scheme::Dark);
        QCheckBox box;
        QPalette palette = AppTheme::paletteFor(AppTheme::Scheme::Dark);
        const QColor base = palette.color(QPalette::Base);
        palette.setColor(QPalette::Window, base);   // 枠（カード）の中のチェック
        box.setPalette(palette);
        box.resize(box.sizeHint());
        const QImage image = box.grab().toImage();
        double best = 1.0;
        for (int x = 0; x < image.width(); ++x)
            best = qMax(best, contrast(image.pixelColor(x, image.height() / 2), base));
        QVERIFY2(best >= 2.0, qPrintable(QString::number(best)));
    }
};

QTEST_MAIN(TestThemeColors)
#include "tst_theme_colors.moc"
