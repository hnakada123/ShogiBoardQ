/// @file custompiecetemplate.cpp
/// @brief 外部制作者向けカスタム駒テンプレート（SVG / PNG）書き出しの実装

#include "custompiecepack.h"

#include "imagefilewriter.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextStream>
#include <QTransform>
#include <QXmlStreamReader>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

namespace {

struct TemplatePieceSpec {
    const char* id;
    const char* kanji;
};

constexpr TemplatePieceSpec kTemplatePieces[] = {
    {"fu", "歩"}, {"kyou", "香"}, {"kei", "桂"}, {"gin", "銀"}, {"kin", "金"},
    {"kaku", "角"}, {"hi", "飛"}, {"ou", "王"}, {"gyoku", "玉"},
    {"to", "と"}, {"narikyou", "杏"}, {"narikei", "圭"}, {"narigin", "全"},
    {"uma", "馬"}, {"ryuu", "龍"},
};

struct StandardPieceOutline {
    QString pointsText;
    QPolygonF polygon;
    QString transformAttr;
    QTransform transform;
};

bool isRegularDirNoSymlink(const QString& path)
{
    if (path.isEmpty() || path.contains(QChar(u'\0'))) return false;
    const QFileInfo info(path);
    if (info.isSymLink() || !info.exists() || !info.isDir()) return false;
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(path).constData(), &st) != 0 || !S_ISDIR(st.st_mode)) return false;
#endif
    return true;
}

bool writeFileAtomically(const QString& targetPath, const QByteArray& data, QString* errorOut)
{
    if (QFileInfo(targetPath).isSymLink()) {
        if (errorOut) *errorOut = QStringLiteral("Refusing to overwrite symbolic link: %1").arg(targetPath);
        return false;
    }
    QSaveFile file(targetPath);
    if (!file.open(QIODevice::WriteOnly)) {
        if (errorOut) *errorOut = file.errorString();
        return false;
    }
    if (file.write(data) != data.size() || !file.commit()) {
        if (errorOut) *errorOut = file.errorString();
        file.cancelWriting();
        return false;
    }
    return true;
}

QTransform parseSvgMatrix(const QString& attr)
{
    static const QRegularExpression re(QStringLiteral(
        R"(matrix\(\s*([-+0-9.eE]+)\s*,\s*([-+0-9.eE]+)\s*,\s*([-+0-9.eE]+)\s*,\s*([-+0-9.eE]+)\s*,\s*([-+0-9.eE]+)\s*,\s*([-+0-9.eE]+)\s*\))"));
    const QRegularExpressionMatch m = re.match(attr);
    if (!m.hasMatch()) return {};
    return QTransform(m.captured(1).toDouble(), m.captured(2).toDouble(),
                      m.captured(3).toDouble(), m.captured(4).toDouble(),
                      m.captured(5).toDouble(), m.captured(6).toDouble());
}

bool readStandardPieceOutline(const QString& pieceId, StandardPieceOutline& out)
{
    QFile file(QStringLiteral(":/pieces/Sente_") + pieceId + QStringLiteral("45.svg"));
    if (!file.open(QIODevice::ReadOnly)) return false;
    QXmlStreamReader xml(&file);
    QStringList groupTransforms;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement()) {
            const auto attrs = xml.attributes();
            if (xml.name() == QLatin1String("g")) {
                groupTransforms.append(attrs.value(QLatin1String("transform")).toString());
            } else if (xml.name() == QLatin1String("polygon")) {
                out.pointsText = attrs.value(QLatin1String("points")).toString().trimmed();
                out.polygon.clear();
                const QStringList pairs = out.pointsText.split(
                    QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
                for (const QString& pair : pairs) {
                    const QStringList xy = pair.split(QLatin1Char(','));
                    if (xy.size() == 2) out.polygon.append(QPointF(xy[0].toDouble(), xy[1].toDouble()));
                }
                for (const QString& tr : std::as_const(groupTransforms)) {
                    if (!tr.isEmpty()) {
                        out.transformAttr = tr;
                        out.transform = parseSvgMatrix(tr) * out.transform;
                    }
                }
                return !out.polygon.isEmpty();
            }
        } else if (xml.isEndElement() && xml.name() == QLatin1String("g") && !groupTransforms.isEmpty()) {
            groupTransforms.removeLast();
        }
    }
    return false;
}

QByteArray buildSvgTemplate(const TemplatePieceSpec& piece, const StandardPieceOutline& outline)
{
    QByteArray data;
    QTextStream out(&data);
    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"45\" height=\"45\" viewBox=\"0 0 45 45\">\n"
        << "  <title>" << QString::fromUtf8(piece.kanji) << " (" << piece.id << ")</title>\n"
        << "  <!-- ShogiBoardQ custom piece template (v1). Keep artwork inside the pentagon; shadows are added by the app. -->\n";
    if (!outline.transformAttr.isEmpty()) {
        out << "  <g transform=\"" << outline.transformAttr << "\">\n";
    }
    out << "    <polygon points=\"" << outline.pointsText
        << "\" fill=\"#faf2df\" stroke=\"#9b825c\" stroke-width=\"0.55\"/>\n"
        << "    <!-- Optional guide lines (remove or replace when finalizing your artwork) -->\n"
        << "    <g id=\"guide\" fill=\"none\" stroke=\"#8b7355\" stroke-opacity=\"0.35\" stroke-width=\"0.25\" stroke-dasharray=\"1.0,0.8\">\n"
        << "      <line x1=\"22.5\" y1=\"3.5\" x2=\"22.5\" y2=\"41.5\"/>\n"
        << "      <rect x=\"9.9\" y=\"12.15\" width=\"25.2\" height=\"24.75\"/>\n"
        << "    </g>\n"
        << "    <g id=\"artwork\"/>\n";
    if (!outline.transformAttr.isEmpty()) {
        out << "  </g>\n";
    }
    out << "</svg>\n";
    out.flush();
    return data;
}

QImage buildPngTemplate(const TemplatePieceSpec& piece, const StandardPieceOutline& outline)
{
    const int size = CustomPiecePack::kPngTemplateSize;
    QImage image(size, size, QImage::Format_ARGB32);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const qreal scale = static_cast<qreal>(size) / 45.0;
    painter.scale(scale, scale);
    painter.setTransform(outline.transform, true);

    painter.setBrush(QColor(0xfa, 0xf2, 0xdf));
    painter.setPen(QPen(QColor(0x9b, 0x82, 0x5c), 0.55));
    painter.drawPolygon(outline.polygon);

    painter.setPen(QPen(QColor(0x8b, 0x73, 0x55, 110), 0.28, Qt::DashLine));
    painter.setBrush(Qt::NoBrush);
    painter.drawLine(QPointF(22.5, 3.5), QPointF(22.5, 41.5));
    painter.drawRect(QRectF(9.9, 12.15, 25.2, 24.75));

    QFont font = painter.font();
    font.setPixelSize(11);
    painter.setFont(font);
    painter.setPen(QColor(0x55, 0x44, 0x33, 140));
    painter.drawText(QRectF(9.9, 12.15, 25.2, 24.75), Qt::AlignCenter, QString::fromUtf8(piece.kanji));
    painter.end();
    return image;
}

} // namespace

bool CustomPiecePack::exportTemplate(const QString& destDirPath, TemplateFormat format, QString* errorOut)
{
    if (destDirPath.isEmpty() || destDirPath.contains(QChar(u'\0'))) {
        if (errorOut) *errorOut = tr("書き出し先のフォルダを指定してください。");
        return false;
    }
    if (QFileInfo(destDirPath).isSymLink()) {
        if (errorOut) *errorOut = tr("シンボリックリンクには書き出せません。");
        return false;
    }
    if (!QFileInfo::exists(destDirPath) && !QDir().mkpath(destDirPath)) {
        if (errorOut) *errorOut = tr("書き出し先フォルダを作成できませんでした。");
        return false;
    }
    if (!isRegularDirNoSymlink(destDirPath)) {
        if (errorOut) *errorOut = tr("書き出し先が通常のフォルダではありません。");
        return false;
    }

    const QDir destDir(QFileInfo(destDirPath).canonicalFilePath());
    for (const TemplatePieceSpec& piece : kTemplatePieces) {
        const QString id = QString::fromLatin1(piece.id);
        StandardPieceOutline outline;
        if (!readStandardPieceOutline(id, outline)) {
            if (errorOut) *errorOut = tr("標準の駒の輪郭を読み込めませんでした: %1").arg(id);
            return false;
        }
        if (format == TemplateFormat::Svg) {
            const QByteArray svg = buildSvgTemplate(piece, outline);
            if (!writeFileAtomically(destDir.filePath(QStringLiteral("sente_%1.svg").arg(id)), svg, errorOut)) {
                return false;
            }
        } else {
            const QImage png = buildPngTemplate(piece, outline);
            if (!ImageFileWriter::write(png, destDir.filePath(QStringLiteral("sente_%1.png").arg(id)),
                                        QStringLiteral("png"), errorOut)) {
                return false;
            }
        }
    }

    QJsonObject manifest;
    manifest[QStringLiteral("schemaVersion")] = kSchemaVersion;
    manifest[QStringLiteral("name")] = tr("カスタム駒テンプレート");
    manifest[QStringLiteral("description")] = tr("ShogiBoardQ カスタム駒パック仕様（v1）のひな形");
    const QByteArray manifestBytes = QJsonDocument(manifest).toJson(QJsonDocument::Indented);
    if (!writeFileAtomically(destDir.filePath(QStringLiteral("manifest.json")), manifestBytes, errorOut)) {
        return false;
    }

    const QString ext = format == TemplateFormat::Svg ? QStringLiteral("svg") : QStringLiteral("png");
    const QString readme = QStringLiteral(
        "ShogiBoardQ Custom Piece Pack Template (v1)\n"
        "==========================================\n\n"
        "1. Edit the 15 piece files (sente_<piece>.%1).\n"
        "   - Required 14 pieces: ou, hi, kaku, kin, gin, kei, kyou, fu, ryuu, uma, narigin, narikei, narikyou, to\n"
        "   - Optional: gyoku (falls back to ou if omitted)\n"
        "   - Gote pieces (gote_<piece>.%1) are optional; if omitted, Sente images are rotated 180 degrees.\n"
        "2. Recommended canvas: square (1:1), transparent background, no drop shadow (added by the app).\n"
        "   - For PNG/WebP, 360x360 to 512x512 px is recommended (max 2048x2048 px, max 2 MiB/file).\n"
        "3. Edit manifest.json (optional) to set the display name, author, license, and description.\n"
        "4. Validate via CLI: shogiboardq-cli validate-pieces --directory <this-folder>\n"
        "5. Import from ShogiBoardQ: View -> Board Appearance -> Pieces -> Import...\n").arg(ext);
    return writeFileAtomically(destDir.filePath(QStringLiteral("README.txt")), readme.toUtf8(), errorOut);
}
