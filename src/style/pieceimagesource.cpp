/// @file pieceimagesource.cpp
/// @brief 画像の駒の元画像の読み込みと、駒セットのフォルダに置く形

#include "pieceimagesource.h"

#include "boundedfile.h"
#include "custompiecepack.h"

#include <QBuffer>
#include <QColorSpace>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QStringList>

namespace {

/// 復号に使ってよいメモリ（MB）。50 メガピクセルの画像（4バイト/画素で 200 MB）が読める値
constexpr int kDecodeAllocationLimitMb = 256;

/// 受け付ける形式（QImageReader::format() の名前）と、開くダイアログに出す拡張子
struct AcceptedFormat {
    const char* format;
    const char* patterns;
};

constexpr AcceptedFormat kAcceptedFormats[] = {
    {"png", "*.png"},
    {"jpeg", "*.jpg *.jpeg"},
    {"webp", "*.webp"},
    {"bmp", "*.bmp"},
};

/// QImageReader の復号の上限はプロセスで1つなので、読む間だけ広げて戻す
class AllocationLimitScope
{
public:
    explicit AllocationLimitScope(int megabytes)
        : m_previous(QImageReader::allocationLimit())
    {
        QImageReader::setAllocationLimit(megabytes);
    }
    ~AllocationLimitScope() { QImageReader::setAllocationLimit(m_previous); }
    Q_DISABLE_COPY_MOVE(AllocationLimitScope)

private:
    int m_previous;
};

/// 透けている画素・見える画素があるか
struct AlphaUse {
    bool translucent = false;
    bool visible = false;
};

AlphaUse alphaUseOf(const QImage& image)
{
    AlphaUse use;
    if (!image.hasAlphaChannel()) {
        use.visible = !image.isNull();
        return use;
    }
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < argb.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x) {
            const int alpha = qAlpha(line[x]);
            if (alpha > 0) use.visible = true;
            if (alpha < 255) use.translucent = true;
        }
        if (use.visible && use.translucent) break;
    }
    return use;
}

bool writesPng(const QImage& image)
{
    static const bool s_canWriteJpeg = QImageWriter::supportedImageFormats().contains("jpeg");
    return image.hasAlphaChannel() || !s_canWriteJpeg;
}

/// 中身を読んで整える。requiredFormat が空でなければ、その形式の中身だけを読む
QImage decodeImage(const QByteArray& bytes, const QByteArray& requiredFormat, QString* errorOut)
{
    const auto fail = [errorOut](const QString& message) {
        if (errorOut) *errorOut = message;
        return QImage();
    };

    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly)) return fail(PieceImageSource::tr("画像を読み込めませんでした。"));

    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    const QByteArray format = reader.format().toLower();
    bool accepted = false;
    for (const AcceptedFormat& candidate : kAcceptedFormats) {
        if (format == candidate.format) accepted = true;
    }
    if (!accepted || (!requiredFormat.isEmpty() && format != requiredFormat)) {
        return fail(PieceImageSource::tr("対応していない画像形式です。PNG・JPEG・WebP・BMP の画像を選んでください。"));
    }

    const QSize size = reader.size();
    if (!size.isValid() || size.width() <= 0 || size.height() <= 0) {
        return fail(PieceImageSource::tr("画像を読み込めませんでした。"));
    }
    const qint64 pixels = static_cast<qint64>(size.width()) * static_cast<qint64>(size.height());
    if (size.width() > PieceImageSource::kMaxInputDimension || size.height() > PieceImageSource::kMaxInputDimension
        || pixels > PieceImageSource::kMaxInputPixels) {
        return fail(PieceImageSource::tr("画像が大きすぎます（1辺 %1 ピクセル、%2 メガピクセルまで）。")
                        .arg(PieceImageSource::kMaxInputDimension)
                        .arg(PieceImageSource::kMaxInputPixels / 1000000));
    }
    // 大きい画像は縮めながら読む（JPEG は復号の段階で縮むので、使うメモリも小さい）
    if (qMax(size.width(), size.height()) > PieceImageSource::kStoredLongSide) {
        reader.setScaledSize(size.scaled(PieceImageSource::kStoredLongSide, PieceImageSource::kStoredLongSide,
                                         Qt::KeepAspectRatio));
    }

    QImage image;
    {
        const AllocationLimitScope limit(kDecodeAllocationLimitMb);
        image = reader.read();
    }
    if (image.isNull()) return fail(PieceImageSource::tr("画像を読み込めませんでした。"));

    if (image.colorSpace().isValid() && image.colorSpace() != QColorSpace(QColorSpace::SRgb)) {
        image.convertToColorSpace(QColorSpace(QColorSpace::SRgb));
    }
    const AlphaUse alpha = alphaUseOf(image);
    if (!alpha.visible) return fail(PieceImageSource::tr("画像がすべて透明です。"));
    return image.convertToFormat(alpha.translucent ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
}

} // namespace

QImage PieceImageSource::load(const QString& path, QString* errorOut)
{
    QByteArray bytes;
    const BoundedFile::Result result = BoundedFile::read(path, kMaxInputBytes, bytes);
    if (result == BoundedFile::Result::TooLarge) {
        if (errorOut) *errorOut = tr("画像ファイルが大きすぎます（16 MB まで）。");
        return {};
    }
    if (result != BoundedFile::Result::Ok || bytes.isEmpty()) {
        if (errorOut) *errorOut = tr("画像ファイルを開けませんでした。");
        return {};
    }
    return decode(bytes, errorOut);
}

QImage PieceImageSource::decode(const QByteArray& bytes, QString* errorOut)
{
    return decodeImage(bytes, QByteArray(), errorOut);
}

QImage PieceImageSource::loadStored(const QString& path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    const QByteArray required = suffix == QLatin1String("png") ? QByteArrayLiteral("png")
        : suffix == QLatin1String("jpg") ? QByteArrayLiteral("jpeg")
        : QByteArray();
    if (required.isEmpty()) return {};
    QByteArray bytes;
    if (BoundedFile::read(path, CustomPiecePack::kMaxImageBytes, bytes) != BoundedFile::Result::Ok) return {};
    return decodeImage(bytes, required, nullptr);
}

QString PieceImageSource::storedFileName(const QString& pieceId, const QImage& image)
{
    return QStringLiteral("source_") + pieceId + (writesPng(image) ? QStringLiteral(".png") : QStringLiteral(".jpg"));
}

QByteArray PieceImageSource::encode(const QImage& image)
{
    if (image.isNull()) return {};
    const bool png = writesPng(image);
    QImage work = image;
    for (int attempt = 0; attempt < 10; ++attempt) {
        QByteArray bytes;
        QBuffer buffer(&bytes);
        if (!buffer.open(QIODevice::WriteOnly) || !work.save(&buffer, png ? "PNG" : "JPEG", png ? -1 : 90)) {
            return {};
        }
        if (bytes.size() <= kMaxStoredBytes) return bytes;
        const QSize smaller(qMax(1, work.width() * 4 / 5), qMax(1, work.height() * 4 / 5));
        work = work.scaled(smaller, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return {};
}

QString PieceImageSource::fileFilter()
{
    const QList<QByteArray> readable = QImageReader::supportedImageFormats();
    QStringList patterns;
    for (const AcceptedFormat& candidate : kAcceptedFormats) {
        if (readable.contains(candidate.format)) patterns.append(QString::fromLatin1(candidate.patterns));
    }
    return tr("画像ファイル (%1)").arg(patterns.join(QLatin1Char(' ')));
}
