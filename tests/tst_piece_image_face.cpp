/// @file tst_piece_image_face.cpp
/// @brief 画像の駒（1つの画像から駒の1種類を作る）: 元画像の読み込み・描画・レシピの JSON・保存と読み戻し

#include <QtTest>
#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QImageReader>
#include <QImageWriter>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>

#include "custompiecepack.h"
#include "pieceimageface.h"
#include "pieceimageprovider.h"
#include "pieceimagesource.h"
#include "piecelettering.h"
#include "piecesetgenerator.h"
#include "piecesetrecipe.h"
#include "piecestylecatalog.h"
#include "settingscommon.h"

namespace {

using ImageFace = PieceSetRecipe::ImageFace;

constexpr int kGin = 3;
constexpr int kKin = 4;
constexpr int kFu = 0;
constexpr int kNarigin = 12;
constexpr int kSize = 256;

const QColor kRed(220, 30, 30);
const QColor kGreen(30, 180, 30);
const QColor kBlue(30, 30, 220);
const QColor kYellow(230, 210, 30);

/// 四隅の色が違う試験画像（左上 赤・右上 緑・左下 青・右下 黄）
QImage quadrantImage(int width, int height, QImage::Format format = QImage::Format_RGB32)
{
    QImage image(width, height, format);
    QPainter painter(&image);
    painter.fillRect(0, 0, width / 2, height / 2, kRed);
    painter.fillRect(width / 2, 0, width - width / 2, height / 2, kGreen);
    painter.fillRect(0, height / 2, width / 2, height - height / 2, kBlue);
    painter.fillRect(width / 2, height / 2, width - width / 2, height - height / 2, kYellow);
    return image;
}

bool isNear(const QColor& color, const QColor& target, int tolerance = 45)
{
    return color.alpha() > 200 && qAbs(color.red() - target.red()) <= tolerance
        && qAbs(color.green() - target.green()) <= tolerance && qAbs(color.blue() - target.blue()) <= tolerance;
}

bool isQuadrantColor(const QColor& color)
{
    return isNear(color, kRed) || isNear(color, kGreen) || isNear(color, kBlue) || isNear(color, kYellow);
}

/// 木地の色（既定の駒面は明るい黄土色）か
bool isWood(const QColor& color)
{
    return color.alpha() > 200 && color.red() > 180 && color.green() > 150 && color.blue() > 90
        && color.red() > color.blue() + 40 && !isQuadrantColor(color);
}

QString colorText(const QColor& color)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)").arg(color.red()).arg(color.green()).arg(color.blue()).arg(color.alpha());
}

/// 条件に合う画素の外接矩形
template <typename Predicate>
QRect boundsWhere(const QImage& image, Predicate predicate)
{
    QRect bounds;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (predicate(image.pixelColor(x, y))) bounds |= QRect(x, y, 1, 1);
        }
    }
    return bounds;
}

template <typename Predicate>
int countWhere(const QImage& image, const QRect& area, Predicate predicate)
{
    int count = 0;
    const QRect clipped = area.intersected(image.rect());
    for (int y = clipped.top(); y <= clipped.bottom(); ++y) {
        for (int x = clipped.left(); x <= clipped.right(); ++x) {
            if (predicate(image.pixelColor(x, y))) ++count;
        }
    }
    return count;
}

/// 標準の駒の輪郭（透過でない範囲）の外接矩形
QRect silhouetteBounds(int pieceIndex, bool gote, int size)
{
    const QString path = QStringLiteral(":/pieces/%1_%2%3.svg")
                             .arg(gote ? QStringLiteral("Gote") : QStringLiteral("Sente"),
                                  PieceSetRecipe::pieceId(pieceIndex), QStringLiteral("45"));
    const QImage image = QIcon(path).pixmap(size, size).toImage();
    return boundsWhere(image, [](const QColor& color) { return color.alpha() > 128; });
}

double meanDifference(const QImage& a, const QImage& b)
{
    if (a.size() != b.size() || a.isNull()) return 255.0;
    qint64 total = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QRgb left = a.pixel(x, y);
            const QRgb right = b.pixel(x, y);
            total += qAbs(qRed(left) - qRed(right)) + qAbs(qGreen(left) - qGreen(right))
                + qAbs(qBlue(left) - qBlue(right)) + qAbs(qAlpha(left) - qAlpha(right));
        }
    }
    return static_cast<double>(total) / (4.0 * a.width() * a.height());
}

/// 銀を画像の駒にしたレシピ（文字は重ねない）
PieceSetRecipe recipeWithImage(int pieceIndex, const QImage& source)
{
    PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
    recipe.name = QStringLiteral("Image Piece");
    ImageFace& face = recipe.imageFaces[static_cast<std::size_t>(pieceIndex)];
    face.source = source;
    face.label = ImageFace::LabelPlace::None;
    return recipe;
}

QImage renderFace(const PieceSetRecipe& recipe, int pieceIndex, bool gote)
{
    return PieceImageFace::render(recipe, pieceIndex, gote, kSize, {});
}

QString savePng(const QTemporaryDir& dir, const QString& name, const QImage& image)
{
    const QString path = dir.filePath(name);
    return image.save(path, "PNG") ? path : QString();
}

} // namespace

class TestPieceImageFace : public QObject
{
    Q_OBJECT
    QTemporaryDir m_config;

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_DATA_HOME", m_config.path().toUtf8());
        PieceStyleCatalog::reload();
    }

    void init()
    {
        SettingsCommon::openSettings().clear();
    }

    // ---- 元画像の読み込み ----

    void sourceRejectsUnsafeInput()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString error;

        // 無いファイル・フォルダ
        QVERIFY(PieceImageSource::load(dir.filePath(QStringLiteral("missing.png")), &error).isNull());
        QVERIFY(!error.isEmpty());
        error.clear();
        QVERIFY(PieceImageSource::load(dir.path(), &error).isNull());
        QVERIFY(!error.isEmpty());

        // 上限より大きいファイルは読まない
        {
            QFile big(dir.filePath(QStringLiteral("big.png")));
            QVERIFY(big.open(QIODevice::WriteOnly));
            QVERIFY(big.resize(PieceImageSource::kMaxInputBytes + 1));
        }
        error.clear();
        QVERIFY(PieceImageSource::load(dir.filePath(QStringLiteral("big.png")), &error).isNull());
        QVERIFY2(error.contains(QStringLiteral("16")), qPrintable(error));

        // 拡張子は信用しない: 中身が SVG・GIF・文字の「.png」は読まない
        const QByteArray svg =
            "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"45\" height=\"45\"><rect width=\"45\" height=\"45\"/></svg>";
        const QByteArray gif = QByteArray::fromHex(
            "47494638396101000100800000ffffff00000021f90401000000002c00000000010001000002024401003b");
        const QList<QByteArray> rejected = {svg, gif, QByteArrayLiteral("not an image")};
        for (const QByteArray& bytes : rejected) {
            QFile file(dir.filePath(QStringLiteral("fake.png")));
            QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
            file.write(bytes);
            file.close();
            error.clear();
            QVERIFY(PieceImageSource::load(file.fileName(), &error).isNull());
            QVERIFY(!error.isEmpty());
        }

        // 1辺の上限を超える画像は復号しない
        QImage wide(PieceImageSource::kMaxInputDimension + 1, 4, QImage::Format_RGB32);
        wide.fill(Qt::white);
        const QString widePath = savePng(dir, QStringLiteral("wide.png"), wide);
        QVERIFY(!widePath.isEmpty());
        error.clear();
        QVERIFY(PieceImageSource::load(widePath, &error).isNull());
        QVERIFY2(error.contains(QString::number(PieceImageSource::kMaxInputDimension)), qPrintable(error));

        // すべて透明の画像は駒にならない
        QImage clear(64, 64, QImage::Format_ARGB32);
        clear.fill(Qt::transparent);
        error.clear();
        QVERIFY(PieceImageSource::load(savePng(dir, QStringLiteral("clear.png"), clear), &error).isNull());
        QVERIFY(!error.isEmpty());

        // 読む間だけ広げた復号の上限は元に戻る
        const int before = QImageReader::allocationLimit();
        QVERIFY(!PieceImageSource::load(savePng(dir, QStringLiteral("ok.png"), quadrantImage(64, 64))).isNull());
        QCOMPARE(QImageReader::allocationLimit(), before);
    }

    void sourceNormalizesImage()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString error;

        // 大きい不透明の画像: 長辺 1024 に縮め、透過なしの形にして JPEG で置く
        const QImage opaque = PieceImageSource::load(savePng(dir, QStringLiteral("opaque.png"), quadrantImage(2000, 1000)),
                                                     &error);
        QVERIFY2(!opaque.isNull(), qPrintable(error));
        QCOMPARE(opaque.size(), QSize(PieceImageSource::kStoredLongSide, PieceImageSource::kStoredLongSide / 2));
        QVERIFY(!opaque.hasAlphaChannel());
        QVERIFY2(isNear(opaque.pixelColor(100, 100), kRed), qPrintable(colorText(opaque.pixelColor(100, 100))));
        QVERIFY(isNear(opaque.pixelColor(900, 400), kYellow));
        QCOMPARE(PieceImageSource::storedFileName(QStringLiteral("gin"), opaque), QStringLiteral("source_gin.jpg"));
        QByteArray stored = PieceImageSource::encode(opaque);
        QVERIFY(!stored.isEmpty() && stored.size() <= PieceImageSource::kMaxStoredBytes);
        {
            QBuffer buffer(&stored);
            QVERIFY(buffer.open(QIODevice::ReadOnly));
            QCOMPARE(QImageReader(&buffer).format(), QByteArray("jpeg"));
        }

        // アルファの形でもすべて不透明なら、透過なしとして扱う
        const QImage opaqueArgb = PieceImageSource::load(
            savePng(dir, QStringLiteral("opaque_argb.png"), quadrantImage(200, 200, QImage::Format_ARGB32)), &error);
        QVERIFY(!opaqueArgb.isNull());
        QVERIFY(!opaqueArgb.hasAlphaChannel());

        // 透過のある画像: 透過を保って PNG で置く
        QImage withHole = quadrantImage(300, 200, QImage::Format_ARGB32);
        for (int y = 0; y < 50; ++y) {
            for (int x = 0; x < 50; ++x) withHole.setPixelColor(x, y, Qt::transparent);
        }
        const QImage translucent = PieceImageSource::load(savePng(dir, QStringLiteral("hole.png"), withHole), &error);
        QVERIFY2(!translucent.isNull(), qPrintable(error));
        QCOMPARE(translucent.size(), QSize(300, 200));
        QVERIFY(translucent.hasAlphaChannel());
        QCOMPARE(translucent.pixelColor(10, 10).alpha(), 0);
        QCOMPARE(PieceImageSource::storedFileName(QStringLiteral("kin"), translucent), QStringLiteral("source_kin.png"));
        const QImage decoded = PieceImageSource::decode(PieceImageSource::encode(translucent), &error);
        QCOMPARE(decoded.size(), translucent.size());
        QCOMPARE(decoded.pixelColor(10, 10).alpha(), 0);
        QVERIFY(isNear(decoded.pixelColor(250, 150), kYellow));
    }

    void sourceAppliesExifOrientation()
    {
        if (!QImageWriter::supportedImageFormats().contains("jpeg")) QSKIP("JPEG を書けない環境");
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        // 記録は横長（左 赤／右 緑…）で、表示は時計回りに90°回す指定。縮めながら読んでも縦横比が保たれる
        const QString path = dir.filePath(QStringLiteral("rotated.jpg"));
        {
            QImageWriter writer(path, "jpeg");
            writer.setQuality(95);
            writer.setTransformation(QImageIOHandler::TransformationRotate90);
            QVERIFY(writer.write(quadrantImage(2400, 1200)));
        }
        QString error;
        const QImage image = PieceImageSource::load(path, &error);
        QVERIFY2(!image.isNull(), qPrintable(error));
        QCOMPARE(image.size(), QSize(PieceImageSource::kStoredLongSide / 2, PieceImageSource::kStoredLongSide));
        // 左上（赤）は右上へ、左下（青）は左上へ回る
        QVERIFY2(isNear(image.pixelColor(100, 100), kBlue), qPrintable(colorText(image.pixelColor(100, 100))));
        QVERIFY2(isNear(image.pixelColor(400, 100), kRed), qPrintable(colorText(image.pixelColor(400, 100))));
        QVERIFY(isNear(image.pixelColor(400, 900), kGreen));
    }

    // ---- 描画 ----

    void coverClipsImageToPentagon()
    {
        PieceSetRecipe recipe = recipeWithImage(kGin, quadrantImage(400, 400));
        const QImage piece = renderFace(recipe, kGin, false);
        QCOMPARE(piece.size(), QSize(kSize, kSize));

        // 五角形の外は透明で、輪郭は標準の駒と同じ
        const QRect outline = silhouetteBounds(kGin, false, kSize);
        const QRect painted = boundsWhere(piece, [](const QColor& color) { return color.alpha() > 128; });
        QVERIFY2(qAbs(painted.left() - outline.left()) <= 1 && qAbs(painted.right() - outline.right()) <= 1
                     && qAbs(painted.top() - outline.top()) <= 1 && qAbs(painted.bottom() - outline.bottom()) <= 1,
                 qPrintable(QStringLiteral("painted %1,%2 %3x%4 / outline %5,%6 %7x%8")
                                .arg(painted.x()).arg(painted.y()).arg(painted.width()).arg(painted.height())
                                .arg(outline.x()).arg(outline.y()).arg(outline.width()).arg(outline.height())));
        QCOMPARE(piece.pixelColor(2, 2).alpha(), 0);
        QCOMPARE(piece.pixelColor(outline.left() + 2, outline.top() + 2).alpha(), 0);   // 肩の外

        // 画像は五角形の中心に合わせて敷かれる
        const QPoint c = outline.center();
        QVERIFY2(isNear(piece.pixelColor(c + QPoint(-20, -20)), kRed), qPrintable(colorText(piece.pixelColor(c + QPoint(-20, -20)))));
        QVERIFY(isNear(piece.pixelColor(c + QPoint(20, -20)), kGreen));
        QVERIFY(isNear(piece.pixelColor(c + QPoint(-20, 20)), kBlue));
        QVERIFY(isNear(piece.pixelColor(c + QPoint(20, 20)), kYellow));
        // 駒の端まで画像（木地は見えない）
        QVERIFY2(isNear(piece.pixelColor(outline.left() + 22, c.y() + 30), kBlue),
                 qPrintable(colorText(piece.pixelColor(outline.left() + 22, c.y() + 30))));

        // 位置: 右へ 25 % 動かすと、中心の右も左上の色になる
        ImageFace& face = recipe.imageFaces[kGin];
        face.offsetXPercent = 25;
        QVERIFY(isNear(renderFace(recipe, kGin, false).pixelColor(c + QPoint(20, -20)), kRed));
        face.offsetXPercent = 0;
        face.offsetYPercent = -25;
        QVERIFY(isNear(renderFace(recipe, kGin, false).pixelColor(c + QPoint(-20, -20)), kBlue));
        face.offsetYPercent = 0;

        // 大きさ: 50 % にすると周りに木地が見える
        face.scalePercent = 50;
        const QImage small = renderFace(recipe, kGin, false);
        QVERIFY(isNear(small.pixelColor(c + QPoint(-20, -20)), kRed));
        QVERIFY2(isWood(small.pixelColor(c + QPoint(-70, 0))), qPrintable(colorText(small.pixelColor(c + QPoint(-70, 0)))));

        // 画素の移動量と位置の割合の換算（五角形の幅だけ動かすと 100 %）
        const QPointF percent = PieceImageFace::offsetPercentForPixels(kGin, QPointF(outline.width(), 0), kSize);
        QVERIFY2(qAbs(percent.x() - 100.0) < 3.0, qPrintable(QString::number(percent.x())));
        QCOMPARE(percent.y(), 0.0);
    }

    void onSurfaceKeepsWoodAroundImage()
    {
        PieceSetRecipe recipe = recipeWithImage(kGin, quadrantImage(400, 400));
        ImageFace& face = recipe.imageFaces[kGin];
        face.fit = ImageFace::Fit::OnSurface;
        const QImage piece = renderFace(recipe, kGin, false);

        const QRect outline = silhouetteBounds(kGin, false, kSize);
        const QRect image = boundsWhere(piece, isQuadrantColor);
        QVERIFY(!image.isEmpty());
        // 画像は駒の内側に収まり、周りは木地
        QVERIFY(image.left() > outline.left() + 15 && image.right() < outline.right() - 15);
        QVERIFY(image.top() > outline.top() + 15 && image.bottom() < outline.bottom());
        QVERIFY2(isWood(piece.pixelColor(image.left() - 8, image.center().y())),
                 qPrintable(colorText(piece.pixelColor(image.left() - 8, image.center().y()))));
        QVERIFY(isNear(piece.pixelColor(image.center() + QPoint(-15, -15)), kRed));
        QVERIFY(isNear(piece.pixelColor(image.center() + QPoint(15, 15)), kYellow));

        // 透過のある画像は、透けた所に木地が見える
        QImage withHole = quadrantImage(400, 400, QImage::Format_ARGB32_Premultiplied);
        {
            QPainter painter(&withHole);
            painter.setCompositionMode(QPainter::CompositionMode_Clear);
            painter.fillRect(0, 0, 200, 200, Qt::transparent);
        }
        face.source = withHole;
        const QImage holed = renderFace(recipe, kGin, false);
        QVERIFY2(isWood(holed.pixelColor(image.center() + QPoint(-15, -15))),
                 qPrintable(colorText(holed.pixelColor(image.center() + QPoint(-15, -15)))));
        QVERIFY(isNear(holed.pixelColor(image.center() + QPoint(15, 15)), kYellow));
    }

    void labelIsOverlaidAndImageAvoidsIt()
    {
        PieceSetRecipe recipe = recipeWithImage(kGin, quadrantImage(400, 400));
        ImageFace& face = recipe.imageFaces[kGin];
        const QRect outline = silhouetteBounds(kGin, false, 140);
        const QRect bottomBand(outline.left(), outline.bottom() - outline.height() / 3, outline.width(),
                               outline.height() / 3);
        const QRect topBand(outline.left(), outline.top(), outline.width(), outline.height() / 3);
        const auto isInk = [](const QColor& color) { return color.alpha() > 200 && color.lightness() < 70; };
        const auto senteGin = [](const PieceSetRecipe& r) {
            return PieceSetGenerator::renderPreviewSet(r, 140).iconFor(Piece::BlackSilver, false).pixmap(140).toImage();
        };

        // 文字なし: 文字の色の画素は無い
        const QImage plain = senteGin(recipe);
        QCOMPARE(countWhere(plain, plain.rect(), isInk), 0);

        // 下: 駒の下の帯に文字の色が出る。上の帯には出ない
        face.label = ImageFace::LabelPlace::Bottom;
        const QImage bottom = senteGin(recipe);
        const int bottomInk = countWhere(bottom, bottomBand, isInk);
        QVERIFY2(bottomInk > 40, qPrintable(QString::number(bottomInk)));
        QCOMPARE(countWhere(bottom, topBand, isInk), 0);

        // 上
        face.label = ImageFace::LabelPlace::Top;
        const QImage top = senteGin(recipe);
        QVERIFY(countWhere(top, topBand, isInk) > 40);
        QCOMPARE(countWhere(top, bottomBand, isInk), 0);

        // 文字の大きさ
        face.label = ImageFace::LabelPlace::Bottom;
        face.labelSizePercent = ImageFace::kMaxLabelSizePercent;
        QVERIFY(countWhere(senteGin(recipe), bottomBand, isInk) > bottomInk * 3 / 2);
        face.labelSizePercent = 100;

        // 成駒の文字は成駒の文字色
        PieceSetRecipe promoted = recipeWithImage(kNarigin, quadrantImage(400, 400));
        promoted.imageFaces[kNarigin].label = ImageFace::LabelPlace::Bottom;
        const QImage narigin = PieceSetGenerator::renderPreviewSet(promoted, 140)
                                   .iconFor(Piece::BlackPromotedSilver, false).pixmap(140).toImage();
        const QColor promotedInk = promoted.promotedColor;
        QVERIFY(countWhere(narigin, bottomBand, [&promotedInk](const QColor& color) {
                    return isNear(color, promotedInk, 30);
                }) > 20);

        // 木地の上に載せる画像は、文字のある側を空ける
        face.fit = ImageFace::Fit::OnSurface;
        face.label = ImageFace::LabelPlace::None;
        const QRect free = boundsWhere(senteGin(recipe), isQuadrantColor);
        face.label = ImageFace::LabelPlace::Bottom;
        const QRect aboveLabel = boundsWhere(senteGin(recipe), isQuadrantColor);
        face.label = ImageFace::LabelPlace::Top;
        const QRect belowLabel = boundsWhere(senteGin(recipe), isQuadrantColor);
        QVERIFY2(aboveLabel.bottom() < free.bottom() - 10, qPrintable(QStringLiteral("%1 / %2").arg(aboveLabel.bottom()).arg(free.bottom())));
        QVERIFY(belowLabel.top() > free.top() + 10);
    }

    void gotePieceIsRotatedAndCanKeepImageUpright()
    {
        PieceSetRecipe recipe = recipeWithImage(kGin, quadrantImage(400, 400));
        ImageFace& face = recipe.imageFaces[kGin];
        const QPoint c = silhouetteBounds(kGin, false, kSize).center();

        // 後手は駒ごと180°回転（画像も逆さ）
        const QImage sente = renderFace(recipe, kGin, false);
        const QImage gote = renderFace(recipe, kGin, true);
        QVERIFY(isNear(gote.pixelColor(c + QPoint(-20, -20)), kYellow));
        QVERIFY(isNear(gote.pixelColor(c + QPoint(20, 20)), kRed));
        const QImage rotated = sente.transformed(QTransform().rotate(180.0));
        QVERIFY2(meanDifference(gote, rotated) < 1.5, qPrintable(QString::number(meanDifference(gote, rotated))));

        // 正立: 画面では先手と同じ絵（位置をずらしていても同じ所が見える）で、輪郭だけ逆さ
        face.uprightForGote = true;
        face.offsetXPercent = 15;
        const QImage senteShifted = renderFace(recipe, kGin, false);
        const QImage upright = renderFace(recipe, kGin, true);
        for (const QPoint& offset : {QPoint(-30, -30), QPoint(30, -30), QPoint(-30, 30), QPoint(30, 30), QPoint(20, 0)}) {
            QVERIFY2(isNear(upright.pixelColor(c + offset), senteShifted.pixelColor(c + offset), 12),
                     qPrintable(colorText(upright.pixelColor(c + offset))));
        }
        const QRect goteOutline = silhouetteBounds(kGin, true, kSize);
        QCOMPARE(upright.pixelColor(goteOutline.left() + 2, goteOutline.bottom() - 2).alpha(), 0);   // 逆さの肩の外
        face.offsetXPercent = 0;

        // 木地の上に載せる画像は、駒の中での位置（文字を避けた位置）を保ったまま正立する
        face.fit = ImageFace::Fit::OnSurface;
        face.offsetYPercent = 10;
        const QRect senteImage = boundsWhere(renderFace(recipe, kGin, false), isQuadrantColor);
        const QImage goteUpright = renderFace(recipe, kGin, true);
        const QRect goteImage = boundsWhere(goteUpright, isQuadrantColor);
        QVERIFY(senteImage.center().y() > c.y() + 10);
        QVERIFY2(qAbs((kSize - 1 - senteImage.center().y()) - goteImage.center().y()) <= 2,
                 qPrintable(QStringLiteral("%1 / %2").arg(senteImage.center().y()).arg(goteImage.center().y())));
        QVERIFY(isNear(goteUpright.pixelColor(goteImage.center() + QPoint(-15, -15)), kRed));
        face.uprightForGote = false;
        QVERIFY(isNear(renderFace(recipe, kGin, true).pixelColor(goteImage.center() + QPoint(-15, -15)), kYellow));
    }

    void fixedFaceIsDrawnAsIs()
    {
        PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
        ImageFace& face = recipe.imageFaces[kGin];
        QVERIFY(!face.hasImage());
        QVERIFY(PieceImageFace::render(recipe, kGin, false, kSize, {}).isNull());

        face.fixedSente = quadrantImage(512, 512, QImage::Format_ARGB32);
        QVERIFY(!face.hasImage());   // 先手・後手の両方がそろって画像の駒
        face.fixedGote = quadrantImage(512, 512, QImage::Format_ARGB32).transformed(QTransform().rotate(180.0));
        QVERIFY(face.hasImage() && face.isFixed() && !face.showsLabel());
        QVERIFY(isNear(renderFace(recipe, kGin, false).pixelColor(60, 60), kRed));
        QVERIFY(isNear(renderFace(recipe, kGin, true).pixelColor(60, 60), kYellow));
    }

    void unitPathsFitUnitSquare()
    {
        const QRawFont font = QRawFont::fromFont(QFont(PieceSetRecipe::defaultFontFamily()));
        QVERIFY(font.isValid());
        const PieceLettering lettering(font);
        const QList<QPainterPath> paths = lettering.unitPaths(QStringLiteral("成 銀"));
        QCOMPARE(paths.size(), 2);
        for (const QPainterPath& path : paths) {
            const QRectF bounds = path.boundingRect();
            QVERIFY(qAbs(qMax(bounds.width(), bounds.height()) - 1.0) < 1e-6);
            QVERIFY(qAbs(bounds.center().x()) < 1e-6 && qAbs(bounds.center().y()) < 1e-6);
        }
        QVERIFY(lettering.unitPaths(QString()).isEmpty());
    }

    // ---- レシピ ----

    void recipeJsonRoundTrip()
    {
        PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
        QVERIFY(!recipe.hasImageFaces());
        QVERIFY(!recipe.toGeneratorJson().contains(QStringLiteral("images")));   // 画像の駒が無ければ書かない

        ImageFace& gin = recipe.imageFaces[kGin];
        gin.source = quadrantImage(64, 64);
        gin.fit = ImageFace::Fit::OnSurface;
        gin.scalePercent = 135;
        gin.offsetXPercent = -12;
        gin.offsetYPercent = 34;
        gin.label = ImageFace::LabelPlace::Top;
        gin.labelSizePercent = 120;
        gin.uprightForGote = true;
        recipe.imageFaces[kKin].scalePercent = 250;   // 画像の無い駒の設定は書かない
        QVERIFY(recipe.hasImageFaces());

        const QJsonObject json = recipe.toGeneratorJson();
        QCOMPARE(json.value(QStringLiteral("version")).toInt(), PieceSetRecipe::kGeneratorVersion);
        const QJsonObject images = json.value(QStringLiteral("images")).toObject();
        QCOMPARE(images.keys(), QStringList{QStringLiteral("gin")});
        QCOMPARE(images.value(QStringLiteral("gin")).toObject().value(QStringLiteral("source")).toString(),
                 QStringLiteral("source_gin.jpg"));

        const auto loaded = PieceSetRecipe::fromGeneratorJson(json, recipe.toMetadata());
        QVERIFY(loaded.has_value());
        const ImageFace& back = loaded->imageFaces[kGin];
        QVERIFY(back.declared);
        QVERIFY(back.source.isNull());   // 画像は manifest に入らない（フォルダから読む）
        QCOMPARE(back.fit, ImageFace::Fit::OnSurface);
        QCOMPARE(back.scalePercent, 135);
        QCOMPARE(back.offsetXPercent, -12);
        QCOMPARE(back.offsetYPercent, 34);
        QCOMPARE(back.label, ImageFace::LabelPlace::Top);
        QCOMPARE(back.labelSizePercent, 120);
        QVERIFY(back.uprightForGote);
        QVERIFY(!loaded->imageFaces[kKin].declared);
        QCOMPARE(loaded->imageFaces[kKin].scalePercent, 100);

        // 範囲の外の値は丸め、知らない値は既定にする
        QJsonObject broken = json;
        QJsonObject brokenImages;
        brokenImages[QStringLiteral("gin")] = QJsonObject{
            {QStringLiteral("fit"), QStringLiteral("unknown")}, {QStringLiteral("scale"), 99999},
            {QStringLiteral("offsetX"), -99999}, {QStringLiteral("label"), 7}, {QStringLiteral("labelSize"), 1}};
        brokenImages[QStringLiteral("../evil")] = QJsonObject{{QStringLiteral("scale"), 200}};
        brokenImages[QStringLiteral("kin")] = QStringLiteral("not an object");
        broken[QStringLiteral("images")] = brokenImages;
        const auto clamped = PieceSetRecipe::fromGeneratorJson(broken, recipe.toMetadata());
        QVERIFY(clamped.has_value());
        QCOMPARE(clamped->imageFaces[kGin].fit, ImageFace::Fit::Cover);
        QCOMPARE(clamped->imageFaces[kGin].scalePercent, ImageFace::kMaxScalePercent);
        QCOMPARE(clamped->imageFaces[kGin].offsetXPercent, ImageFace::kMinOffsetPercent);
        QCOMPARE(clamped->imageFaces[kGin].label, ImageFace::LabelPlace::Bottom);
        QCOMPARE(clamped->imageFaces[kGin].labelSizePercent, ImageFace::kMinLabelSizePercent);
        QVERIFY(!clamped->imageFaces[kKin].declared);

        // images の無い manifest（これまでの駒セット）はそのまま読める
        QJsonObject legacy = json;
        legacy.remove(QStringLiteral("images"));
        const auto old = PieceSetRecipe::fromGeneratorJson(legacy, recipe.toMetadata());
        QVERIFY(old.has_value());
        for (const ImageFace& face : old->imageFaces) QVERIFY(!face.declared && !face.hasImage());
    }

    void labelCheckSkipsUnlabeledImagePieces()
    {
        PieceSetRecipe recipe = recipeWithImage(kGin, quadrantImage(64, 64));
        recipe.labels[kGin].clear();
        QVERIFY(PieceSetGenerator::checkFontAndLabels(recipe).canGenerate());   // 文字を重ねない画像の駒は文字が要らない

        recipe.imageFaces[kGin].label = ImageFace::LabelPlace::Bottom;
        const auto check = PieceSetGenerator::checkFontAndLabels(recipe);
        QVERIFY(!check.canGenerate());
        QCOMPARE(check.emptyLabelPieces, QStringList{PieceSetRecipe::pieceDisplayName(kGin)});

        recipe.imageFaces[kGin].clear();   // 文字の駒に戻すと文字が要る
        QVERIFY(!PieceSetGenerator::checkFontAndLabels(recipe).canGenerate());
    }

    // ---- 保存・読み戻し・上書き・書き出しと取り込み ----

    void saveLoadOverwriteExportImport()
    {
        QTemporaryDir customRoot;
        QTemporaryDir exportDir;
        QVERIFY(customRoot.isValid() && exportDir.isValid());
        const QString originalCustom = PieceStyleCatalog::customPiecesDirectory();
        auto restore = qScopeGuard([&originalCustom]() {
            PieceStyleCatalog::setCustomPiecesDirectoryOverride(originalCustom);
        });
        PieceStyleCatalog::setCustomPiecesDirectoryOverride(customRoot.path());
        auto& provider = PieceImageProvider::instance();
        const QPoint c = silhouetteBounds(kGin, false, kSize).center();
        const auto packDirOf = [&customRoot](const QString& styleId) {
            return QDir(QDir(customRoot.path()).filePath(CustomPiecePack::extractPackId(styleId)));
        };

        // 1. 銀（不透明の画像）と金（透過のある画像・文字なしで文字も空）を画像の駒にして保存
        PieceSetRecipe recipe = recipeWithImage(kGin, quadrantImage(600, 600));
        recipe.imageFaces[kGin].offsetXPercent = 7;
        recipe.imageFaces[kGin].scalePercent = 120;
        QImage logo = quadrantImage(300, 300, QImage::Format_ARGB32_Premultiplied);
        {
            QPainter painter(&logo);
            painter.setCompositionMode(QPainter::CompositionMode_Clear);
            painter.fillRect(0, 0, 60, 60, Qt::transparent);
        }
        recipe.imageFaces[kKin].source = logo;
        recipe.imageFaces[kKin].fit = ImageFace::Fit::OnSurface;
        recipe.imageFaces[kKin].label = ImageFace::LabelPlace::None;
        recipe.labels[kKin].clear();

        QString error;
        const QString styleId = PieceSetGenerator::savePack(recipe, QString(), &error);
        QVERIFY2(!styleId.isEmpty(), qPrintable(error));
        const QDir packDir = packDirOf(styleId);
        QVERIFY(packDir.exists(QStringLiteral("sente_gin.png")) && packDir.exists(QStringLiteral("gote_gin.png")));
        QVERIFY(packDir.exists(QStringLiteral("source_gin.jpg")));
        QVERIFY(!packDir.exists(QStringLiteral("sente_gin.svg")) && !packDir.exists(QStringLiteral("gote_gin.svg")));
        QVERIFY(packDir.exists(QStringLiteral("sente_kin.png")) && packDir.exists(QStringLiteral("source_kin.png")));
        QVERIFY(packDir.exists(QStringLiteral("sente_fu.svg")) && !packDir.exists(QStringLiteral("sente_fu.png")));
        QCOMPARE(QImage(packDir.filePath(QStringLiteral("sente_gin.png"))).size(),
                 QSize(CustomPiecePack::kPngTemplateSize, CustomPiecePack::kPngTemplateSize));

        auto validation = CustomPiecePack::validateDirectory(packDir.path(), true);
        QVERIFY2(validation.valid, qPrintable(validation.errors.isEmpty() ? QString() : validation.errors.first().message));
        QCOMPARE(validation.sourceImages.size(), 2);
        QVERIFY(validation.sourceImages.value(QStringLiteral("gin")).endsWith(QStringLiteral("source_gin.jpg")));

        // 盤に出る駒は PNG から描かれる
        const QImage ginOnBoard = provider.iconForStyle(Piece::BlackSilver, styleId).pixmap(kSize).toImage();
        QVERIFY2(isNear(ginOnBoard.pixelColor(c + QPoint(-30, -30)), kRed),
                 qPrintable(colorText(ginOnBoard.pixelColor(c + QPoint(-30, -30)))));
        const QImage whiteGin = provider.iconForStyle(Piece::WhiteSilver, styleId).pixmap(kSize).toImage();
        QVERIFY(isNear(whiteGin.pixelColor(c + QPoint(-30, -30)), kYellow));

        // 2. 読み戻すと、元画像と配置が戻る
        QStringList fixedPieces;
        auto loaded = PieceSetGenerator::loadRecipeFromPack(styleId, &error, &fixedPieces);
        QVERIFY2(loaded.has_value(), qPrintable(error));
        QVERIFY(fixedPieces.isEmpty());
        QCOMPARE(loaded->imageFaces[kGin].source.size(), QSize(600, 600));
        QVERIFY(!loaded->imageFaces[kGin].source.hasAlphaChannel());
        QCOMPARE(loaded->imageFaces[kGin].offsetXPercent, 7);
        QCOMPARE(loaded->imageFaces[kGin].scalePercent, 120);
        QVERIFY(loaded->imageFaces[kKin].source.hasAlphaChannel());
        QCOMPARE(loaded->imageFaces[kKin].source.pixelColor(10, 10).alpha(), 0);
        QCOMPARE(loaded->imageFaces[kKin].fit, ImageFace::Fit::OnSurface);
        QVERIFY(!loaded->imageFaces[kFu].hasImage());

        // 3. 上書き: 歩を画像の駒に、銀を文字の駒に戻す。前の形式のファイルが残ると古い駒のまま表示される
        loaded->imageFaces[kFu].source = quadrantImage(200, 200);
        loaded->imageFaces[kFu].label = ImageFace::LabelPlace::None;
        loaded->imageFaces[kGin].clear();
        QCOMPARE(PieceSetGenerator::savePack(*loaded, styleId, &error), styleId);
        QVERIFY(packDir.exists(QStringLiteral("sente_fu.png")) && packDir.exists(QStringLiteral("source_fu.jpg")));
        QVERIFY(!packDir.exists(QStringLiteral("sente_fu.svg")) && !packDir.exists(QStringLiteral("gote_fu.svg")));
        QVERIFY(packDir.exists(QStringLiteral("sente_gin.svg")) && packDir.exists(QStringLiteral("gote_gin.svg")));
        QVERIFY(!packDir.exists(QStringLiteral("sente_gin.png")) && !packDir.exists(QStringLiteral("gote_gin.png")));
        QVERIFY(!packDir.exists(QStringLiteral("source_gin.jpg")));
        QVERIFY(packDir.exists(QStringLiteral("source_kin.png")));
        validation = CustomPiecePack::validateDirectory(packDir.path(), true);
        QVERIFY(validation.valid);
        QVERIFY(validation.assets.value(QStringLiteral("Sente_fu")).filePath.endsWith(QStringLiteral("sente_fu.png")));
        QVERIFY(validation.assets.value(QStringLiteral("Sente_gin")).filePath.endsWith(QStringLiteral("sente_gin.svg")));
        const QPoint fuCenter = silhouetteBounds(kFu, false, kSize).center();
        const QImage fuOnBoard = provider.iconForStyle(Piece::BlackPawn, styleId).pixmap(kSize).toImage();
        QVERIFY2(isNear(fuOnBoard.pixelColor(fuCenter + QPoint(-20, -20)), kRed),
                 qPrintable(colorText(fuOnBoard.pixelColor(fuCenter + QPoint(-20, -20)))));
        const QImage textGin = provider.iconForStyle(Piece::BlackSilver, styleId).pixmap(kSize).toImage();
        QVERIFY(!isQuadrantColor(textGin.pixelColor(c + QPoint(-30, -30))));

        // 4. 書き出しには元画像を入れない（切り抜く前の画像を配らない）
        QVERIFY2(CustomPiecePack::exportToDirectory(styleId, exportDir.path(), &error), qPrintable(error));
        const QDir exported(exportDir.path());
        QVERIFY(exported.exists(QStringLiteral("sente_fu.png")) && exported.exists(QStringLiteral("manifest.json")));
        QVERIFY(exported.entryList({QStringLiteral("source_*")}, QDir::Files).isEmpty());

        // 5. 書き出したものを取り込んで編集・保存しても、画像の駒はそのまま残る（位置は変えられない）
        QStringList importErrors;
        const QString importedId = CustomPiecePack::importFromDirectory(exportDir.path(), &importErrors);
        QVERIFY2(!importedId.isEmpty(), qPrintable(importErrors.join(QLatin1Char('\n'))));
        const QDir importedDir = packDirOf(importedId);
        const QImage fuBefore(importedDir.filePath(QStringLiteral("sente_fu.png")));
        auto imported = PieceSetGenerator::loadRecipeFromPack(importedId, &error, &fixedPieces);
        QVERIFY2(imported.has_value(), qPrintable(error));
        QCOMPARE(fixedPieces, (QStringList{PieceSetRecipe::pieceDisplayName(kFu), PieceSetRecipe::pieceDisplayName(kKin)}));
        QVERIFY(imported->imageFaces[kFu].isFixed() && imported->imageFaces[kKin].isFixed());
        QVERIFY(!imported->imageFaces[kGin].hasImage());
        imported->surfaceTop = QColor(QStringLiteral("#40352d"));
        QCOMPARE(PieceSetGenerator::savePack(*imported, importedId, &error), importedId);
        QVERIFY(importedDir.exists(QStringLiteral("sente_fu.png")) && !importedDir.exists(QStringLiteral("sente_fu.svg")));
        QCOMPARE(QImage(importedDir.filePath(QStringLiteral("sente_fu.png"))), fuBefore);
        QVERIFY(importedDir.entryList({QStringLiteral("source_*")}, QDir::Files).isEmpty());

        // 6. 駒セットのフォルダごと取り込めば、元画像も写り、位置を直せる
        const QString copiedId = CustomPiecePack::importFromDirectory(packDir.path(), &importErrors);
        QVERIFY2(!copiedId.isEmpty(), qPrintable(importErrors.join(QLatin1Char('\n'))));
        QVERIFY(packDirOf(copiedId).exists(QStringLiteral("source_fu.jpg")));
        fixedPieces.clear();
        const auto copied = PieceSetGenerator::loadRecipeFromPack(copiedId, &error, &fixedPieces);
        QVERIFY(copied.has_value() && fixedPieces.isEmpty());
        QVERIFY(!copied->imageFaces[kFu].source.isNull());

        // 7. 読めない元画像（中身が JPEG の .png）は警告にして使わない。駒セットは有効のまま
        {
            QFile bad(packDir.filePath(QStringLiteral("source_kin.png")));
            QVERIFY(bad.open(QIODevice::WriteOnly | QIODevice::Truncate));
            QImageWriter writer(&bad, "jpeg");
            QVERIFY(writer.write(quadrantImage(64, 64)));
        }
        validation = CustomPiecePack::validateDirectory(packDir.path(), true);
        QVERIFY(validation.valid);
        QVERIFY(!validation.sourceImages.contains(QStringLiteral("kin")));
        QVERIFY(validation.sourceImages.contains(QStringLiteral("fu")));
        QVERIFY(validation.warnings.join(QLatin1Char('\n')).contains(QStringLiteral("source_kin.png")));
        fixedPieces.clear();
        const auto damaged = PieceSetGenerator::loadRecipeFromPack(styleId, &error, &fixedPieces);
        QVERIFY(damaged.has_value());
        QCOMPARE(fixedPieces, QStringList{PieceSetRecipe::pieceDisplayName(kKin)});
        QVERIFY(damaged->imageFaces[kKin].isFixed());
    }
};

QTEST_MAIN(TestPieceImageFace)
#include "tst_piece_image_face.moc"
