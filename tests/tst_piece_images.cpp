#include <QtTest>
#include <QDir>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QFile>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QProcess>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "piecestylecatalog.h"
#include "appearancesettings.h"
#include "bundled_chinese_pieces.h"
#include "bundled_two_char_pieces.h"
#include "boardappearance.h"
#include "custompiecepack.h"
#include "piececatalogmeta.h"
#include "pieceimageprovider.h"
#include "piecepackrepository.h"
#include "piecesetgenerator.h"
#include "piecesetrecipe.h"
#include "safepackstorage.h"
#include "safesvg.h"
#include "settingscommon.h"

namespace {
/// 駒のセットを保存するキー
constexpr char kPieceStyleKey[] = "UI/pieceStyle";

/// SVG を size の大きさで描いた画像（画素を行ごとに読むので、透過のある32ビットの形にそろえる）
QImage renderPiece(const QString& path, int size)
{
    return QIcon(path).pixmap(size, size).toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

/// 輪郭の画像で、(x, y) の隣（8方向）に輪郭の中の画素があるか
bool touchesSilhouette(const QImage& silhouette, int x, int y)
{
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (silhouette.valid(x + dx, y + dy) && qAlpha(silhouette.pixel(x + dx, y + dy)) != 0) return true;
        }
    }
    return false;
}

/// 駒の画像が標準の駒の輪郭からはみ出していないか。matchOutline なら透過の範囲も一致させる
/// （境界の合成による1段階の丸め差は許容する）。問題があれば最初の画素の説明を返す。
/// rasterBleed は、PNG の駒（絵の駒）を縮めたときに輪郭のすぐ外の画素に出る、ごく薄いにじみの上限（alpha）
QString outlineProblem(const QImage& image, const QImage& silhouette, bool matchOutline, int rasterBleed = 0)
{
    if (image.size() != silhouette.size())
        return QStringLiteral("size %1x%2 differs from %3x%4")
            .arg(image.width()).arg(image.height()).arg(silhouette.width()).arg(silhouette.height());
    for (int y = 0; y < image.height(); ++y) {
        const auto* pixels = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        const auto* outline = reinterpret_cast<const QRgb*>(silhouette.constScanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const int alpha = qAlpha(pixels[x]);
            const int standardAlpha = qAlpha(outline[x]);
            if (matchOutline && ((alpha == 0) != (standardAlpha == 0) || qAbs(alpha - standardAlpha) > 1))
                return QStringLiteral("alpha %1 differs from the standard %2 at (%3,%4)")
                    .arg(alpha).arg(standardAlpha).arg(x).arg(y);
            if (standardAlpha == 0 && alpha != 0) {
                if (alpha <= rasterBleed && touchesSilhouette(silhouette, x, y)) continue;
                return QStringLiteral("outside (%1,%2) alpha %3").arg(x).arg(y).arg(alpha);
            }
        }
    }
    return {};
}

/// 2つの画像の、画素の成分ごとの差の平均（0〜255）。大きさが違えば 255
double meanDifference(const QImage& a, const QImage& b)
{
    if (a.size() != b.size() || a.isNull()) return 255.0;
    qint64 total = 0;
    for (int y = 0; y < a.height(); ++y) {
        const auto* left = reinterpret_cast<const QRgb*>(a.constScanLine(y));
        const auto* right = reinterpret_cast<const QRgb*>(b.constScanLine(y));
        for (int x = 0; x < a.width(); ++x) {
            total += qAbs(qRed(left[x]) - qRed(right[x])) + qAbs(qGreen(left[x]) - qGreen(right[x]))
                + qAbs(qBlue(left[x]) - qBlue(right[x])) + qAbs(qAlpha(left[x]) - qAlpha(right[x]));
        }
    }
    return static_cast<double>(total) / (4.0 * a.width() * a.height());
}

/// 同梱の駒の画像と、生成器が recipe で書き出す画像の違い（合っていれば空）。generatedPath に書き出して比べる
QString generatorMismatch(const PieceSetRecipe& recipe, const QString& style, int piece, bool gote,
                          const QString& generatedPath)
{
    QString error;
    const QByteArray generated = PieceSetGenerator::generateSvg(recipe, piece, gote, &error);
    if (generated.isEmpty()) return style + QLatin1Char(' ') + error;
    QFile file(generatedPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(generated) != generated.size())
        return QStringLiteral("cannot write ") + generatedPath;
    file.close();
    const QString bundled = PieceStyleCatalog::resolvePiece(style, PieceSetRecipe::pieceId(piece), gote).filePath;
    if (bundled.startsWith(QLatin1String(":/"))) return QStringLiteral("%1 is not bundled").arg(style);
    // 字形の取り出しは OS の書体エンジンで端数が変わるので、画像の差で比べる
    const double difference = meanDifference(renderPiece(bundled, 180), renderPiece(generatedPath, 180));
    if (difference < 1.0) return {};
    return QStringLiteral("%1 differs from the generator by %2").arg(bundled).arg(difference);
}

/// 簡体字の2文字駒の書体のファイル（環境変数で渡し、SHA-256 が合うときだけ。無ければ空）
/// 試験に環境変数で渡された書体のファイル（無い・版が違えば空）
QString fontFileFromEnvironment(const BundledChinesePieces::FontFile& font)
{
    const QString path = qEnvironmentVariable(font.environmentVariable);
    QFile file(path);
    if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file) || hash.result().toHex() != QByteArray(font.sha256)) return {};
    return path;
}
}

class TestPieceImages : public QObject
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

    void variantSelectionAndPersistence_data()
    {
        QTest::addColumn<QString>("selectedStyle");
        for (const auto& style : PieceStyleCatalog::ids()) {
            if (style != QStringLiteral("standard")) QTest::newRow(qPrintable(style)) << style;
        }
    }

    void variantSelectionAndPersistence()
    {
        QFETCH(QString, selectedStyle);
        auto& provider = PieceImageProvider::instance();
        auto& appearance = BoardAppearance::instance();
        QSignalSpy changed(&appearance, &BoardAppearance::pieceStyleChanged);
        const auto standardPawn = provider.icon(Piece::BlackPawn).pixmap(90).toImage();
        appearance.setPieceStyle(selectedStyle);
        QCOMPARE(changed.count(), 1);
        QCOMPARE(appearance.pieceStyle(), selectedStyle);
        QVERIFY(provider.icon(Piece::BlackPawn).pixmap(90).toImage() != standardPawn);
        SettingsCommon::openSettings().sync();
        QSettings restored(SettingsCommon::settingsFilePath(), QSettings::IniFormat);
        QCOMPARE(restored.value(kPieceStyleKey).toString(), selectedStyle);
        appearance.setPieceStyle(selectedStyle);
        QCOMPARE(changed.count(), 1);
        appearance.setPieceStyle(QStringLiteral("standard"));
        QCOMPARE(changed.count(), 2);
        QCOMPARE(appearance.pieceStyle(), QStringLiteral("standard"));
        QCOMPARE(provider.icon(Piece::BlackPawn).pixmap(90).toImage(), standardPawn);
    }

    void legacySettingsMigrate_data()
    {
        QTest::addColumn<QString>("legacyStyle");
        for (const auto& style : {"standard", "wood_straight", "clear", "wood", "ivory", "dark", "unknown"})
            QTest::newRow(style) << QString::fromLatin1(style);
    }

    void legacySettingsMigrate()
    {
        QFETCH(QString, legacyStyle);
        const BoardColors colors = AppearanceSettings::boardColors();
        SettingsCommon::openSettings().setValue(kPieceStyleKey, legacyStyle);
        // getter は書き込み副作用を持たず標準 ID を返す
        QCOMPARE(AppearanceSettings::pieceStyle(), QStringLiteral("standard"));
        QCOMPARE(SettingsCommon::openSettings().value(kPieceStyleKey).toString(), legacyStyle);
        // 起動時マイグレータが旧値を標準 ID へ書き換える
        AppearanceSettings::migrateLegacy();
        auto& provider = PieceImageProvider::instance();
        auto& appearance = BoardAppearance::instance();
        QSignalSpy changed(&appearance, &BoardAppearance::pieceStyleChanged);
        QCOMPARE(appearance.pieceStyle(), QStringLiteral("standard"));
        QCOMPARE(SettingsCommon::openSettings().value(kPieceStyleKey).toString(),
                 QStringLiteral("standard"));
        QVERIFY(AppearanceSettings::boardColors() == colors);
        const auto pawn = QIcon(":/pieces/Sente_fu45.svg").pixmap(90).toImage();
        QVERIFY(!pawn.isNull());
        QCOMPARE(provider.icon(Piece::BlackPawn).pixmap(90).toImage(), pawn);
        QCOMPARE(provider.iconForStyle(Piece::BlackPawn, legacyStyle).pixmap(90).toImage(), pawn);
        appearance.setPieceStyle(QStringLiteral("standard"));
        appearance.setPieceStyle(QStringLiteral("../unknown"));
        QCOMPARE(appearance.pieceStyle(), QStringLiteral("standard"));
        QCOMPARE(changed.count(), 0);
        SettingsCommon::openSettings().sync();
        const QSettings restored(SettingsCommon::settingsFilePath(), QSettings::IniFormat);
        QCOMPARE(restored.value(kPieceStyleKey).toString(), QStringLiteral("standard"));
    }

    void standardAndVariantsAreAvailable()
    {
        QCOMPARE(AppearanceSettings::pieceStyle(), QStringLiteral("standard"));
        QCOMPARE(PieceStyleCatalog::ids().size(), 123);
        QVERIFY(PieceStyleCatalog::ids().contains(QStringLiteral("sengoku")));
        QCOMPARE(PieceStyleCatalog::ids().first(), QStringLiteral("standard"));
        for (const auto& removed : {"clear", "wood", "ivory", "dark"})
            QVERIFY(!QFile::exists(QStringLiteral(":/pieces/%1/Sente_fu45.svg").arg(QLatin1String(removed))));
    }

    /// 駒のセットの表は、ID と表示名が重ならず、どの分類にも1つ以上あり、標準の駒だけが「すべて」にだけ出る
    void catalogIsConsistent()
    {
        using Family = PieceStyleCatalog::Family;
        QSet<QString> ids;
        QSet<QString> names;
        int perFamily[static_cast<int>(Family::Count)] = {};
        for (const auto& entry : PieceStyleCatalog::entries()) {
            const QString id = entry.id;
            QVERIFY2(!ids.contains(id), qPrintable(id));
            ids.insert(id);
            const QString name = PieceStyleCatalog::displayName(id);
            QVERIFY2(!names.contains(name), qPrintable(name));
            names.insert(name);
            QCOMPARE(PieceStyleCatalog::family(id), entry.family);
            ++perFamily[static_cast<int>(entry.family)];
            QVERIFY2(QFile::exists(PieceStyleCatalog::resolvePiece(id, QStringLiteral("fu"), false).filePath),
                     qPrintable(id));
        }
        QCOMPARE(perFamily[static_cast<int>(Family::Standard)], 1);
        for (int family = 1; family < static_cast<int>(Family::Count); ++family) {
            if (family != static_cast<int>(Family::Custom)) {
                QVERIFY(perFamily[family] > 0);
            }
            QVERIFY(!PieceStyleCatalog::familyName(static_cast<Family>(family)).isEmpty());
        }
        // 絞り込みには標準を除くすべての分類が1度ずつ出て、一覧の駒のセットもその分類の順に並ぶ
        const QList<Family> filterFamilies = PieceStyleCatalog::filterFamilies();
        QCOMPARE(filterFamilies.size(), static_cast<int>(Family::Count) - 1);
        QSet<int> shownFamilies;
        for (const Family family : filterFamilies) {
            QVERIFY(family != Family::Standard);
            shownFamilies.insert(static_cast<int>(family));
        }
        QCOMPARE(shownFamilies.size(), filterFamilies.size());
        qsizetype previous = -1;
        for (const auto& entry : PieceStyleCatalog::entries()) {
            const qsizetype position = filterFamilies.indexOf(entry.family);
            QVERIFY2(position >= previous, qPrintable(entry.id));
            previous = position;
        }
        QCOMPARE(PieceStyleCatalog::displayName(QStringLiteral("unknown")),
                 PieceStyleCatalog::displayName(PieceStyleCatalog::standardId()));
        QCOMPARE(PieceStyleCatalog::resourcePrefix(QStringLiteral("../unknown")), QStringLiteral(":/pieces/"));
    }

    void allResourcesRender()
    {
        const QStringList names = {"fu", "kyou", "kei", "gin", "kin", "kaku", "hi", "ou",
                                   "gyoku", "to", "narikyou", "narikei", "narigin", "uma", "ryuu"};
        // 標準の駒の輪郭は駒のセットによらないので、1度だけ描く
        // （画素ごとに QCOMPARE で比べると、Debug ビルドでは試験の制限時間を超える）
        QHash<QString, QImage> silhouettes;
        for (const auto& style : PieceStyleCatalog::ids()) {
            // 境界の合成による1段階の丸め差は許容し、透過領域は完全一致させる。
            const bool matchOutline = style == QStringLiteral("sengoku") || style.startsWith(QLatin1String("chess_"))
                || style.startsWith(QLatin1String("alphabet_"));
            for (const QString& side : {QStringLiteral("Sente_"), QStringLiteral("Gote_")}) {
                for (const auto& name : names) {
                    // 絵の駒（picture_*）は駒パックの形の PNG なので、画像の場所は表から引く
                    const QString path =
                        PieceStyleCatalog::resolvePiece(style, name, side == QLatin1String("Gote_")).filePath;
                    QVERIFY2(QFile::exists(path), qPrintable(path));
                    // PNG は縮めるときの丸めで、輪郭のすぐ外の画素に alpha 2 までのにじみが出る（実測）
                    const int rasterBleed = path.endsWith(QLatin1String(".png")) ? 4 : 0;
                    for (const int size : {20, 45, 128}) {
                        const QImage image = renderPiece(path, size);
                        QVERIFY2(!image.isNull(), qPrintable(path));
                        QVERIFY2(image.pixelColor(size / 2, size / 2).alpha() > 0, qPrintable(path));
                        const QString standardPath = QStringLiteral(":/pieces/") + side + name + QStringLiteral("45.svg");
                        const QString key = standardPath + QLatin1Char('@') + QString::number(size);
                        if (!silhouettes.contains(key)) silhouettes.insert(key, renderPiece(standardPath, size));
                        const QString problem =
                            outlineProblem(image, silhouettes.value(key), matchOutline, rasterBleed);
                        QVERIFY2(problem.isEmpty(),
                                 qPrintable(QStringLiteral("%1 size=%2 %3").arg(path).arg(size).arg(problem)));
                    }
                }
            }
        }
    }

    /// 同梱の2文字駒（twochar_*）は、駒の制作の生成器が今のレシピで書き出す画像と合っている。
    /// 文字の組み方（PieceLettering）や木肌のプリセットを変えたら、tests/generate_two_char_pieces で書き出し直す
    void bundledTwoCharPiecesMatchGenerator()
    {
        QTemporaryDir scratch;
        QVERIFY(scratch.isValid());
        const QString generatedPath = scratch.filePath(QStringLiteral("generated.svg"));
        const auto surfaces = BundledTwoCharPieces::surfaces();
        QCOMPARE(surfaces.size(), 20);
        bool allPieces = true;
        for (const auto& surface : surfaces) {
            const QString style = BundledTwoCharPieces::styleId(surface);
            QVERIFY2(PieceStyleCatalog::contains(style), qPrintable(style));
            QCOMPARE(PieceStyleCatalog::family(style), PieceStyleCatalog::Family::TwoChar);
            const PieceSetRecipe recipe = BundledTwoCharPieces::recipeFor(surface);
            QCOMPARE(recipe.fontSource, PieceSetRecipe::FontSource::Bundled);
            // 文字はどのセットも同じなので、全部の駒を比べるのは1つ目のセットだけにし、残りは歩と龍で木肌を比べる
            for (int piece = 0; piece < PieceSetRecipe::kPieceCount; ++piece) {
                if (!allPieces && piece != 0 && piece != PieceSetRecipe::kPieceCount - 1) continue;
                for (const bool gote : {false, true}) {
                    const QString problem = generatorMismatch(recipe, style, piece, gote, generatedPath);
                    QVERIFY2(problem.isEmpty(), qPrintable(problem));
                }
            }
            allPieces = false;
        }
    }

    /// 同梱の中国語の字の駒（simplified_*・traditional_twochar_*）は、駒の制作の生成器が今のレシピで書き出す画像と
    /// 合っている。書体は同梱していないので、簡体字の1文字駒は OS に Noto Serif CJK SC の Black があるとき、2文字駒は
    /// 環境変数（簡体字は SHOGIBOARDQ_LXGW_WENKAI_MEDIUM、繁体字は SHOGIBOARDQ_LXGW_WENKAI_TC_MEDIUM）に書体の
    /// ファイルを渡したときだけ比べる。文字の組み方（PieceLettering）や木肌のプリセットを変えたら、
    /// tests/generate_chinese_pieces で書き出し直す
    void bundledChinesePiecesMatchGenerator()
    {
        using BundledChinesePieces::Kind;
        QTemporaryDir scratch;
        QVERIFY(scratch.isValid());
        const QString generatedPath = scratch.filePath(QStringLiteral("generated.svg"));
        const auto surfaces = BundledChinesePieces::surfaces();
        QCOMPARE(surfaces.size(), 20);
        for (const Kind kind : BundledChinesePieces::kKinds) {
            for (const auto& surface : surfaces) {
                const QString style = BundledChinesePieces::styleId(kind, surface);
                QVERIFY2(PieceStyleCatalog::contains(style), qPrintable(style));
                QCOMPARE(PieceStyleCatalog::family(style), BundledChinesePieces::family(kind));
            }
        }
        int compared = 0;
        for (const Kind kind : BundledChinesePieces::kKinds) {
            const auto font = BundledChinesePieces::fontFile(kind);
            const QString fontPath = font ? fontFileFromEnvironment(*font) : QString();
            const bool available =
                font ? !fontPath.isEmpty() : BundledChinesePieces::hasSystemFont();
            if (!available) {
                qInfo("skipped %s: font not available",
                      qPrintable(BundledChinesePieces::styleId(kind, surfaces.constFirst())));
                continue;
            }
            ++compared;
            bool allPieces = true;
            for (const auto& surface : surfaces) {
                const QString style = BundledChinesePieces::styleId(kind, surface);
                const PieceSetRecipe recipe = BundledChinesePieces::recipe(kind, surface, fontPath);
                // 2文字駒と同じく、全部の駒を比べるのは1つ目のセットだけにし、残りは歩と龍で木肌を比べる
                for (int piece = 0; piece < PieceSetRecipe::kPieceCount; ++piece) {
                    if (!allPieces && piece != 0 && piece != PieceSetRecipe::kPieceCount - 1) continue;
                    for (const bool gote : {false, true}) {
                        const QString problem = generatorMismatch(recipe, style, piece, gote, generatedPath);
                        QVERIFY2(problem.isEmpty(), qPrintable(problem));
                    }
                }
                allPieces = false;
            }
        }
        if (compared == 0) QSKIP("Noto Serif CJK SC, LXGW WenKai Medium and LXGW WenKai TC Medium are not available");
    }

    /// 2文字駒は、表の駒が2文字、成駒が1文字（歩兵と「と」など、同じ木肌の1文字の駒とは違う画像）
    void twoCharPiecesDifferFromOneChar()
    {
        auto& provider = PieceImageProvider::instance();
        for (const Piece piece : {Piece::BlackPawn, Piece::WhiteKing, Piece::BlackPromotedPawn, Piece::WhiteDragon}) {
            const QImage oneChar = provider.iconForStyle(piece, QStringLiteral("torafu_light")).pixmap(90).toImage();
            const QImage twoChar =
                provider.iconForStyle(piece, QStringLiteral("twochar_torafu_light")).pixmap(90).toImage();
            QVERIFY(!twoChar.isNull());
            QVERIFY(oneChar != twoChar);
        }
    }

    /// 絵の駒（picture_*）は、駒パックの形で同梱した PNG（駒の制作の「画像の駒」が保存する駒画像と同じ大きさ）。
    /// 30枚とも別の画像で、絵が読み込めずに同じ画像になる退行も検出する
    void picturePiecesAreBundledPacks()
    {
        const QString bundledDir = PieceStyleCatalog::bundledPiecesDirectory();
        int count = 0;
        for (const auto& style : PieceStyleCatalog::ids()) {
            if (!style.startsWith(QLatin1String("picture_"))) continue;
            ++count;
            QCOMPARE(PieceStyleCatalog::family(style), PieceStyleCatalog::Family::Design);
            const auto entry = PieceStyleCatalog::findEntry(style);
            QVERIFY(entry.has_value());
            QVERIFY(!entry->isCustom);
            QVERIFY(!entry->hasGeneratorRecipe);
            QList<QImage> images;
            for (int piece = 0; piece < PieceSetRecipe::kPieceCount; ++piece) {
                for (const bool gote : {false, true}) {
                    const auto resolved = PieceStyleCatalog::resolvePiece(style, PieceSetRecipe::pieceId(piece), gote);
                    QVERIFY2(resolved.filePath.startsWith(bundledDir + QLatin1Char('/') + style + QLatin1Char('/')),
                             qPrintable(resolved.filePath));
                    QVERIFY2(resolved.filePath.endsWith(QLatin1String(".png")), qPrintable(resolved.filePath));
                    QVERIFY(!resolved.rotate180);
                    const QImage image(resolved.filePath);
                    QCOMPARE(image.size(), QSize(CustomPiecePack::kPngTemplateSize, CustomPiecePack::kPngTemplateSize));
                    QVERIFY2(!images.contains(image), qPrintable(resolved.filePath));
                    images.append(image);
                }
            }
        }
        QCOMPARE(count, 3);
    }

    void symbolsAndPromotionsRender_data()
    {
        QTest::addColumn<QString>("family");
        QTest::newRow("chess") << QStringLiteral("chess_");
        QTest::newRow("alphabet") << QStringLiteral("alphabet_");
    }

    void symbolsAndPromotionsRender()
    {
        QFETCH(QString, family);
        auto& provider = PieceImageProvider::instance();
        int count = 0;
        for (const auto& style : PieceStyleCatalog::ids()) {
            if (!style.startsWith(family)) continue;
            ++count;
            // 絵柄・欧文が読み込めず、五角形だけ表示される退行も検出する。
            static constexpr Piece plain[] = {Piece::BlackPawn, Piece::BlackLance, Piece::BlackKnight,
                                              Piece::BlackSilver, Piece::BlackBishop, Piece::BlackRook};
            for (const Piece blackBase : plain) {
                for (const bool gote : {false, true}) {
                    const Piece base = gote ? toWhite(blackBase) : blackBase;
                    const Piece promotedPiece = promote(base);
                    const auto normal = provider.iconForStyle(base, style).pixmap(90).toImage();
                    const auto red = provider.iconForStyle(promotedPiece, style).pixmap(90).toImage();
                    QVERIFY(normal != red);
                    int inkPixels = 0;
                    int redPixels = 0;
                    for (int y = 0; y < 90; ++y) {
                        for (int x = 0; x < 90; ++x) {
                            const auto a = normal.pixelColor(x, y);
                            const auto b = red.pixelColor(x, y);
                            if (a.alpha() > 200 && a.lightness() < 160) ++inkPixels;
                            if (b.alpha() > 200 && b.red() > b.green() * 1.5
                                && b.red() > b.blue() * 1.5) ++redPixels;
                        }
                    }
                    QVERIFY2(inkPixels > 30, qPrintable(style));
                    QVERIFY2(redPixels > 80, qPrintable(style));
                }
            }
        }
        QCOMPARE(count, 9);
    }

    void flippedKingsKeepIdentity()
    {
        auto& provider = PieceImageProvider::instance();
        QList<Piece> types;
        for (const Turn side : {Turn::Black, Turn::White})
            for (int kind = 0; kind < kPieceKindCount; ++kind) types << makePiece(side, static_cast<PieceKind>(kind));
        for (const auto& style : PieceStyleCatalog::ids()) {
            BoardAppearance::instance().setPieceStyle(style);
            for (const Piece type : std::as_const(types)) {
                QVERIFY(!provider.icon(type).pixmap(45).isNull());
                QVERIFY(!provider.icon(type, true).pixmap(45).isNull());
                QVERIFY(provider.icon(type).pixmap(45).toImage()
                        != provider.icon(type, true).pixmap(45).toImage());
            }
            QCOMPARE(provider.icon(Piece::BlackKing, true).pixmap(90).toImage(),
                     QIcon(PieceStyleCatalog::resolvePiece(style, QStringLiteral("ou"), true).filePath)
                         .pixmap(90).toImage());
            QCOMPARE(provider.icon(Piece::WhiteKing, true).pixmap(90).toImage(),
                     QIcon(PieceStyleCatalog::resolvePiece(style, QStringLiteral("gyoku"), false).filePath)
                         .pixmap(90).toImage());
            QVERIFY(provider.icon(Piece::None).isNull());
        }
    }

    void externalPiecesAreNotEmbeddedInQrc()
    {
        QVERIFY(!PieceStyleCatalog::bundledPiecesDirectory().isEmpty());
        QCOMPARE(PieceStyleCatalog::resourcePrefix(PieceStyleCatalog::standardId()), QStringLiteral(":/pieces/"));
        for (const auto& style : PieceStyleCatalog::ids()) {
            if (style == PieceStyleCatalog::standardId()) continue;
            const QString prefix = PieceStyleCatalog::resourcePrefix(style);
            QVERIFY2(!prefix.startsWith(QLatin1String(":/")), qPrintable(prefix));
            QVERIFY2(!QFile::exists(QStringLiteral(":/pieces/%1/Sente_fu45.svg").arg(style)), qPrintable(style));
            const QString pawn = PieceStyleCatalog::resolvePiece(style, QStringLiteral("fu"), false).filePath;
            QVERIFY2(pawn.startsWith(prefix) && QFile::exists(pawn), qPrintable(pawn));
        }
    }

    void missingBundledDirectoryFallsBackToStandard()
    {
        const QString originalDir = PieceStyleCatalog::bundledPiecesDirectory();
        QVERIFY(!originalDir.isEmpty());
        auto restore = qScopeGuard([&originalDir]() {
            PieceStyleCatalog::setBundledPiecesDirectoryOverride(originalDir);
        });

        auto& provider = PieceImageProvider::instance();
        const QImage standardPawn = provider.iconForStyle(Piece::BlackPawn, QStringLiteral("standard")).pixmap(90).toImage();
        const QImage ebonyPawn = provider.iconForStyle(Piece::BlackPawn, QStringLiteral("deep_ebony")).pixmap(90).toImage();
        QVERIFY(ebonyPawn != standardPawn);

        // 外部フォルダが無い状態では標準の駒のみ有効になり、追加セット要求は標準へフォールバックする
        PieceStyleCatalog::setBundledPiecesDirectoryOverride(QString());
        QCOMPARE(PieceStyleCatalog::ids(), QStringList{QStringLiteral("standard")});
        QVERIFY(!PieceStyleCatalog::contains(QStringLiteral("deep_ebony")));
        QCOMPARE(PieceStyleCatalog::resourcePrefix(QStringLiteral("deep_ebony")), QStringLiteral(":/pieces/"));
        QCOMPARE(PieceStyleCatalog::resolvePieceFile(QStringLiteral("deep_ebony"), QStringLiteral("Sente_fu45.svg")),
                 QStringLiteral(":/pieces/Sente_fu45.svg"));
        QCOMPARE(provider.iconForStyle(Piece::BlackPawn, QStringLiteral("deep_ebony")).pixmap(90).toImage(),
                 standardPawn);

        // 元のフォルダを戻すとキャッシュが自動無効化され、外部の駒が再び描画される
        PieceStyleCatalog::setBundledPiecesDirectoryOverride(originalDir);
        QCOMPARE(PieceStyleCatalog::ids().size(), 123);
        QCOMPARE(provider.iconForStyle(Piece::BlackPawn, QStringLiteral("deep_ebony")).pixmap(90).toImage(),
                 ebonyPawn);
    }

    void incompleteCorruptAndSymlinkExternalPiecesAreRejected()
    {
        const QString originalDir = PieceStyleCatalog::bundledPiecesDirectory();
        QVERIFY(!originalDir.isEmpty());
        auto restore = qScopeGuard([&originalDir]() {
            PieceStyleCatalog::setBundledPiecesDirectoryOverride(originalDir);
        });

        auto copyStyle = [&originalDir](const QString& destRoot, const QString& style) {
            const QDir src(QDir(originalDir).filePath(style));
            const QDir dst(QDir(destRoot).filePath(style));
            if (!QDir().mkpath(dst.path())) return false;
            const auto files = src.entryList({QStringLiteral("*.svg"), QStringLiteral("*.png")}, QDir::Files);
            for (const QString& name : files) {
                if (!QFile::copy(src.filePath(name), dst.filePath(name))) return false;
            }
            return true;
        };

        // 1. 1枚でも欠けた同梱セットは一覧に出さない
        {
            QTemporaryDir temp;
            QVERIFY(temp.isValid());
            QVERIFY(copyStyle(temp.path(), QStringLiteral("deep_ebony")));
            QVERIFY(QFile::remove(QDir(temp.path()).filePath(QStringLiteral("deep_ebony/Gote_ryuu45.svg"))));
            PieceStyleCatalog::setBundledPiecesDirectoryOverride(temp.path());
            QVERIFY(!PieceStyleCatalog::contains(QStringLiteral("deep_ebony")));
            QCOMPARE(PieceStyleCatalog::ids(), QStringList{QStringLiteral("standard")});
        }

        // 2. 上限サイズを超えるファイルを含むセットは拒否する
        {
            QTemporaryDir temp;
            QVERIFY(temp.isValid());
            QVERIFY(copyStyle(temp.path(), QStringLiteral("deep_ebony")));
            QFile oversized(QDir(temp.path()).filePath(QStringLiteral("deep_ebony/Sente_fu45.svg")));
            QVERIFY(oversized.open(QIODevice::WriteOnly | QIODevice::Truncate));
            oversized.write(QByteArray(PieceStyleCatalog::kMaxPieceImageBytes + 1, ' '));
            oversized.close();
            PieceStyleCatalog::setBundledPiecesDirectoryOverride(temp.path());
            QVERIFY(!PieceStyleCatalog::contains(QStringLiteral("deep_ebony")));
        }

#ifndef Q_OS_WIN
        // 3. シンボリックリンクを含むセットは拒否する
        {
            QTemporaryDir temp;
            QVERIFY(temp.isValid());
            QVERIFY(copyStyle(temp.path(), QStringLiteral("deep_ebony")));
            const QString target = QDir(temp.path()).filePath(QStringLiteral("deep_ebony/Sente_fu45.svg"));
            QVERIFY(QFile::remove(target));
            QVERIFY(QFile::link(QDir(originalDir).filePath(QStringLiteral("deep_ebony/Sente_fu45.svg")), target));
            PieceStyleCatalog::setBundledPiecesDirectoryOverride(temp.path());
            QVERIFY(!PieceStyleCatalog::contains(QStringLiteral("deep_ebony")));
        }
#endif

        // 4. 有効登録後に外部ファイルが破損した場合も標準の駒へ安全にフォールバックする
        {
            QTemporaryDir temp;
            QVERIFY(temp.isValid());
            QVERIFY(copyStyle(temp.path(), QStringLiteral("deep_ebony")));
            PieceStyleCatalog::setBundledPiecesDirectoryOverride(temp.path());
            QVERIFY(PieceStyleCatalog::contains(QStringLiteral("deep_ebony")));

            QFile corrupt(QDir(temp.path()).filePath(QStringLiteral("deep_ebony/Sente_fu45.svg")));
            QVERIFY(corrupt.open(QIODevice::WriteOnly | QIODevice::Truncate));
            corrupt.write("not valid svg content");
            corrupt.close();

            auto& provider = PieceImageProvider::instance();
            provider.clearCache();
            const QImage standardPawn = provider.iconForStyle(Piece::BlackPawn, QStringLiteral("standard")).pixmap(90).toImage();
            const QImage resolved = provider.iconForStyle(Piece::BlackPawn, QStringLiteral("deep_ebony")).pixmap(90).toImage();
            QCOMPARE(resolved, standardPawn);
        }
    }

    /// 駒パックの形の同梱セット（絵の駒）も、30枚そろっているときだけ一覧に出す
    void incompleteBundledPackIsRejected()
    {
        const QString originalDir = PieceStyleCatalog::bundledPiecesDirectory();
        QVERIFY(!originalDir.isEmpty());
        auto restore = qScopeGuard([&originalDir]() {
            PieceStyleCatalog::setBundledPiecesDirectoryOverride(originalDir);
        });
        const QString style = QStringLiteral("picture_sushi");
        auto& provider = PieceImageProvider::instance();
        const QImage standardPawn =
            provider.iconForStyle(Piece::BlackPawn, PieceStyleCatalog::standardId()).pixmap(90).toImage();
        QVERIFY(provider.iconForStyle(Piece::BlackPawn, style).pixmap(90).toImage() != standardPawn);

        // 1枚欠けたセットは、カスタム駒のように後手を先手の回転で・玉を王で代えず、一覧に出さない
        for (const char* missing : {"gote_ryuu.png", "sente_gyoku.png", "sente_fu.png"}) {
            QTemporaryDir temp;
            QVERIFY(temp.isValid());
            const QDir src(QDir(originalDir).filePath(style));
            const QDir dst(QDir(temp.path()).filePath(style));
            QVERIFY(QDir().mkpath(dst.path()));
            const auto files = src.entryList({QStringLiteral("*.png")}, QDir::Files);
            QCOMPARE(files.size(), 30);
            for (const QString& name : files) QVERIFY(QFile::copy(src.filePath(name), dst.filePath(name)));

            PieceStyleCatalog::setBundledPiecesDirectoryOverride(temp.path());
            QCOMPARE(PieceStyleCatalog::ids(), (QStringList{PieceStyleCatalog::standardId(), style}));
            QVERIFY(QFile::remove(dst.filePath(QLatin1String(missing))));
            PieceStyleCatalog::reload();
            QVERIFY2(!PieceStyleCatalog::contains(style), missing);
            QCOMPARE(PieceStyleCatalog::ids(), QStringList{PieceStyleCatalog::standardId()});
            QCOMPARE(provider.iconForStyle(Piece::BlackPawn, style).pixmap(90).toImage(), standardPawn);
        }
    }

    void pathTraversalInResolvePieceFileIsRejected()
    {
        QCOMPARE(PieceStyleCatalog::resolvePieceFile(QStringLiteral("deep_ebony"),
                                                     QStringLiteral("../wood_classic/Sente_fu45.svg")),
                 QString());
        QCOMPARE(PieceStyleCatalog::resolvePieceFile(QStringLiteral("deep_ebony"),
                                                     QStringLiteral("sub/Sente_fu45.svg")),
                 QString());
        QCOMPARE(PieceStyleCatalog::resolvePieceFile(QStringLiteral("../deep_ebony"),
                                                     QStringLiteral("Sente_fu45.svg")),
                 QStringLiteral(":/pieces/Sente_fu45.svg"));
    }

    void customPackPngSimpleModeAutoRotatesGoteAndFallsBackGyoku()
    {
        QTemporaryDir customRoot;
        QTemporaryDir sourceRoot;
        QVERIFY(customRoot.isValid() && sourceRoot.isValid());
        PieceStyleCatalog::setCustomPiecesDirectoryOverride(customRoot.path());
        auto restore = qScopeGuard([]() {
            BoardAppearance::instance().setPieceStyle(PieceStyleCatalog::standardId());
            PieceStyleCatalog::clearCustomPiecesDirectoryOverride();
        });

        // 必須14種のみ（gyoku 省略・gote 省略）の上下非対称な PNG パックを作成
        const QString packDir = QDir(sourceRoot.path()).filePath(QStringLiteral("My Asymmetric Pack"));
        QVERIFY(QDir().mkpath(packDir));
        const QStringList required14 = {
            "fu", "kyou", "kei", "gin", "kin", "kaku", "hi", "ou",
            "to", "narikyou", "narikei", "narigin", "uma", "ryuu",
        };
        for (int i = 0; i < required14.size(); ++i) {
            QImage img(64, 64, QImage::Format_ARGB32);
            img.fill(Qt::transparent);
            QPainter p(&img);
            // 上半分に赤（駒種ごとに色味を変える）、下半分に青を塗り、180° 回転を画素で判別可能にする
            p.fillRect(10, 6, 44, 24, QColor(200, (i * 15) % 200, 30, 255));
            p.fillRect(10, 34, 44, 24, QColor(20, 80, 220, 255));
            p.end();
            QVERIFY(img.save(QDir(packDir).filePath(required14.at(i) + QStringLiteral(".png")), "PNG"));
        }

        const auto validation = CustomPiecePack::validateDirectory(packDir, true);
        QVERIFY2(validation.valid, qPrintable(validation.errors.isEmpty() ? QString() : validation.errors.first().message));
        QVERIFY(validation.autoRotatedGote);
        QVERIFY(validation.gyokuFallsBackToOu);

        QStringList errors;
        QString importedName;
        const QString styleId = CustomPiecePack::importFromDirectory(packDir, &errors, &importedName);
        QVERIFY2(!styleId.isEmpty(), qPrintable(errors.join('\n')));
        QVERIFY(CustomPiecePack::isCustomStyleId(styleId));
        QCOMPARE(importedName, QStringLiteral("My Asymmetric Pack"));
        QVERIFY(PieceStyleCatalog::contains(styleId));
        QCOMPARE(PieceStyleCatalog::family(styleId), PieceStyleCatalog::Family::Custom);

        auto& provider = PieceImageProvider::instance();
        const QImage sentePawn = provider.iconForStyle(Piece::BlackPawn, styleId).pixmap(QSize(64, 64), 2.0).toImage();
        const QImage gotePawn = provider.iconForStyle(Piece::WhitePawn, styleId).pixmap(QSize(64, 64), 2.0).toImage();
        QVERIFY(!sentePawn.isNull() && !gotePawn.isNull());
        // 先手の上部は赤、後手（180°回転）の上部は青になっていることを確認
        const QColor senteTop = sentePawn.pixelColor(sentePawn.width() / 2, sentePawn.height() / 4);
        const QColor goteTop = gotePawn.pixelColor(gotePawn.width() / 2, gotePawn.height() / 4);
        QVERIFY(senteTop.red() > 150 && senteTop.blue() < 80);
        QVERIFY(goteTop.blue() > 150 && goteTop.red() < 80);

        // gyoku 省略時は ou の画像が（向きに応じて）使われる
        const QImage senteKing = provider.iconForStyle(Piece::BlackKing, styleId).pixmap(64, 64).toImage();
        const QImage flippedWhiteKing = provider.iconForStyle(Piece::WhiteKing, styleId, true).pixmap(64, 64).toImage();
        QCOMPARE(flippedWhiteKing, senteKing);
    }

    void customPackMetadataEditExportAndDelete()
    {
        QTemporaryDir customRoot;
        QTemporaryDir templateDir;
        QTemporaryDir exportDir;
        QVERIFY(customRoot.isValid() && templateDir.isValid() && exportDir.isValid());
        PieceStyleCatalog::setCustomPiecesDirectoryOverride(customRoot.path());
        auto restore = qScopeGuard([]() {
            BoardAppearance::instance().setPieceStyle(PieceStyleCatalog::standardId());
            PieceStyleCatalog::clearCustomPiecesDirectoryOverride();
        });

        QString error;
        QVERIFY2(CustomPiecePack::exportTemplate(templateDir.path(), CustomPiecePack::TemplateFormat::Svg, &error),
                 qPrintable(error));
        // generator レシピを含めた manifest.json を用意して取り込む
        {
            QFile mf(QDir(templateDir.path()).filePath(QStringLiteral("manifest.json")));
            QVERIFY(mf.open(QIODevice::WriteOnly | QIODevice::Truncate));
            mf.write(R"({"schemaVersion":1,"name":"Initial Pack","author":"Alice","license":"CC0-1.0","generator":{"version":1,"font":"Test"}})");
            mf.close();
        }
        QStringList importErrors;
        const QString styleId = CustomPiecePack::importFromDirectory(templateDir.path(), &importErrors);
        QVERIFY2(!styleId.isEmpty(), qPrintable(importErrors.join('\n')));

        auto entry = PieceStyleCatalog::findEntry(styleId);
        QVERIFY(entry.has_value());
        QVERIFY(entry->isCustom);
        QVERIFY(entry->hasGeneratorRecipe);
        QCOMPARE(entry->name, QStringLiteral("Initial Pack"));
        QCOMPARE(entry->author, QStringLiteral("Alice"));
        QCOMPARE(entry->license, QStringLiteral("CC0-1.0"));

        // メタデータ更新後も既存の generator レシピが維持される
        CustomPiecePack::Metadata updated;
        updated.name = QStringLiteral("Renamed Pack");
        updated.author = QStringLiteral("Bob");
        updated.license = QStringLiteral("CC-BY-4.0");
        updated.description = QStringLiteral("Updated description");
        QVERIFY2(CustomPiecePack::updateMetadata(styleId, updated, &error), qPrintable(error));

        entry = PieceStyleCatalog::findEntry(styleId);
        QVERIFY(entry.has_value());
        QCOMPARE(entry->name, QStringLiteral("Renamed Pack"));
        QCOMPARE(entry->author, QStringLiteral("Bob"));
        QCOMPARE(entry->license, QStringLiteral("CC-BY-4.0"));
        QCOMPARE(entry->description, QStringLiteral("Updated description"));
        QVERIFY(entry->hasGeneratorRecipe);
        const auto recipeOf = [&styleId]() {
            const QString dir = QDir(PieceStyleCatalog::customPiecesDirectory()).filePath(styleId.section(QLatin1Char(':'), 1));
            return CustomPiecePack::validateDirectory(dir, false).metadata.generator;
        };
        const QJsonObject recipe{{QStringLiteral("version"), 1}, {QStringLiteral("font"), QStringLiteral("Test")}};
        QCOMPARE(recipeOf(), std::optional<QJsonObject>(recipe));

        // 渡した値がレシピを持っていても、名前などだけを書き換えて今のレシピを残す（空のレシピで書き換えると、
        // オリジナル駒を再編集できなくなる。監査 2027-01-01）
        updated.generator = QJsonObject();
        QVERIFY2(CustomPiecePack::updateMetadata(styleId, updated, &error), qPrintable(error));
        QCOMPARE(recipeOf(), std::optional<QJsonObject>(recipe));

        // 書き出し先が有効なカスタム駒パックとして再検証できる
        QVERIFY2(CustomPiecePack::exportToDirectory(styleId, exportDir.path(), &error), qPrintable(error));
        const auto exportedValidation = CustomPiecePack::validateDirectory(exportDir.path(), true);
        QVERIFY(exportedValidation.valid);
        QCOMPARE(exportedValidation.metadata.name, QStringLiteral("Renamed Pack"));

        // 選択中のカスタム駒を削除すると標準の駒へ安全に切り替わる
        BoardAppearance::instance().setPieceStyle(styleId);
        QCOMPARE(BoardAppearance::instance().pieceStyle(), styleId);
        QVERIFY2(CustomPiecePack::removePack(styleId, &error), qPrintable(error));
        QVERIFY(!PieceStyleCatalog::contains(styleId));
        QCOMPARE(BoardAppearance::instance().pieceStyle(), PieceStyleCatalog::standardId());
    }

    void customPackSecurityValidationRejectsInvalidPacks()
    {
        auto makeValidDir = [](QTemporaryDir& dir) {
            QString err;
            return dir.isValid() && CustomPiecePack::exportTemplate(dir.path(), CustomPiecePack::TemplateFormat::Png, &err);
        };

        // 1. 必須駒欠損
        {
            QTemporaryDir dir;
            QVERIFY(makeValidDir(dir));
            QVERIFY(QFile::remove(QDir(dir.path()).filePath(QStringLiteral("sente_fu.png"))));
            const auto res = CustomPiecePack::validateDirectory(dir.path(), true);
            QVERIFY(!res.valid);
            QVERIFY(!res.errors.isEmpty());
            QCOMPARE(res.errors.first().code, QStringLiteral("missing_piece"));
            QCOMPARE(res.errors.first().piece, QStringLiteral("fu"));
        }

        // 2. 不正な schemaVersion の manifest.json
        {
            QTemporaryDir dir;
            QVERIFY(makeValidDir(dir));
            QFile mf(QDir(dir.path()).filePath(QStringLiteral("manifest.json")));
            QVERIFY(mf.open(QIODevice::WriteOnly | QIODevice::Truncate));
            mf.write(R"({"schemaVersion":2,"name":"Future"})");
            mf.close();
            const auto res = CustomPiecePack::validateDirectory(dir.path(), true);
            QVERIFY(!res.valid);
            QCOMPARE(res.errors.first().code, QStringLiteral("unsupported_schema"));
        }

        // 3. 2048px を超える巨大ラスター画像
        {
            QTemporaryDir dir;
            QVERIFY(makeValidDir(dir));
            QImage huge(2049, 64, QImage::Format_ARGB32);
            huge.fill(QColor(10, 20, 30, 255));
            QVERIFY(huge.save(QDir(dir.path()).filePath(QStringLiteral("sente_fu.png")), "PNG"));
            const auto res = CustomPiecePack::validateDirectory(dir.path(), true);
            QVERIFY(!res.valid);
            QCOMPARE(res.errors.first().code, QStringLiteral("invalid_image"));
        }

        // 4. 拡張子偽装（PNG 拡張子に非画像テキスト）
        {
            QTemporaryDir dir;
            QVERIFY(makeValidDir(dir));
            QFile fake(QDir(dir.path()).filePath(QStringLiteral("sente_fu.png")));
            QVERIFY(fake.open(QIODevice::WriteOnly | QIODevice::Truncate));
            fake.write("not a png");
            fake.close();
            const auto res = CustomPiecePack::validateDirectory(dir.path(), true);
            QVERIFY(!res.valid);
            QCOMPARE(res.errors.first().code, QStringLiteral("invalid_image"));
        }

#ifndef Q_OS_WIN
        // 5. シンボリックリンク
        {
            QTemporaryDir dir;
            QVERIFY(makeValidDir(dir));
            const QString target = QDir(dir.path()).filePath(QStringLiteral("sente_fu.png"));
            QVERIFY(QFile::remove(target));
            QVERIFY(QFile::link(QDir(dir.path()).filePath(QStringLiteral("sente_ou.png")), target));
            const auto res = CustomPiecePack::validateDirectory(dir.path(), true);
            QVERIFY(!res.valid);
            QCOMPARE(res.errors.first().code, QStringLiteral("symlink_rejected"));
        }
#endif
    }

    void templateExportSvgAndPngPassValidation()
    {
        for (const auto fmt : {CustomPiecePack::TemplateFormat::Svg, CustomPiecePack::TemplateFormat::Png}) {
            QTemporaryDir dir;
            QVERIFY(dir.isValid());
            QString error;
            QVERIFY2(CustomPiecePack::exportTemplate(dir.path(), fmt, &error), qPrintable(error));
            QVERIFY(QFile::exists(QDir(dir.path()).filePath(QStringLiteral("manifest.json"))));
            QVERIFY(QFile::exists(QDir(dir.path()).filePath(QStringLiteral("README.txt"))));
            const auto res = CustomPiecePack::validateDirectory(dir.path(), true);
            QVERIFY2(res.valid, qPrintable(res.errors.isEmpty() ? QString() : res.errors.first().message));
            QVERIFY(res.autoRotatedGote);
            QVERIFY(!res.gyokuFallsBackToOu);
        }
    }

    void cliValidatePiecesCommand()
    {
        QTemporaryDir validDir;
        QVERIFY(validDir.isValid());
        QString err;
        QVERIFY2(CustomPiecePack::exportTemplate(validDir.path(), CustomPiecePack::TemplateFormat::Svg, &err),
                 qPrintable(err));

        const auto runCli = [](const QString& targetDir) {
            QProcess proc;
            proc.start(QStringLiteral(SHOGIBOARDQ_CLI_PATH),
                       {QStringLiteral("validate-pieces"), QStringLiteral("--directory"), targetDir});
            proc.waitForFinished(15000);
            return QPair<int, QByteArray>{proc.exitCode(), proc.readAllStandardOutput()};
        };

        const auto [okCode, okOut] = runCli(validDir.path());
        QCOMPARE(okCode, 0);
        const QJsonObject okJson = QJsonDocument::fromJson(okOut).object();
        QCOMPARE(okJson.value(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(okJson.value(QStringLiteral("valid")).toBool(), true);
        QVERIFY(okJson.value(QStringLiteral("errors")).toArray().isEmpty());

        // 必須駒を 1 枚消すと exit=0, valid=false, errors に missing_piece が出る（validate-sfen / verify-match と統一）
        QVERIFY(QFile::remove(QDir(validDir.path()).filePath(QStringLiteral("sente_fu.svg"))));
        const auto [badCode, badOut] = runCli(validDir.path());
        QCOMPARE(badCode, 0);
        const QJsonObject badJson = QJsonDocument::fromJson(badOut).object();
        QCOMPARE(badJson.value(QStringLiteral("ok")).toBool(), true);
        QCOMPARE(badJson.value(QStringLiteral("valid")).toBool(), false);
        QVERIFY(!badJson.value(QStringLiteral("errors")).toArray().isEmpty());
    }

    void pieceSetRecipePresetsAndJsonRoundtrip()
    {
        // 全 8 種の文字表記プリセットが 15 駒すべて非空で期待どおりの文字を持つ
        for (int i = 0; i < static_cast<int>(PieceSetRecipe::LetteringPreset::Count); ++i) {
            const auto preset = static_cast<PieceSetRecipe::LetteringPreset>(i);
            const auto labels = PieceSetRecipe::letteringPresetLabels(preset);
            QVERIFY(!PieceSetRecipe::letteringPresetName(preset).isEmpty());
            for (const QString& label : labels) QVERIFY(!label.isEmpty());
        }
        const auto idxOf = [](const char* id) {
            return static_cast<std::size_t>(PieceSetRecipe::indexOfPieceId(QString::fromLatin1(id)));
        };
        const auto twoChar = PieceSetRecipe::letteringPresetLabels(PieceSetRecipe::LetteringPreset::TwoCharShinjitai);
        QCOMPARE(twoChar[idxOf("ou")], QStringLiteral("王将"));
        QCOMPARE(twoChar[idxOf("fu")], QStringLiteral("歩兵"));
        QCOMPARE(twoChar[idxOf("to")], QStringLiteral("と金"));
        const auto kyujitai = PieceSetRecipe::letteringPresetLabels(PieceSetRecipe::LetteringPreset::TwoCharKyujitai);
        QCOMPARE(kyujitai[idxOf("ou")], QStringLiteral("王將"));
        QCOMPARE(kyujitai[idxOf("fu")], QStringLiteral("步兵"));

        // 全 21 種の木肌プリセット（20 種木肌＋無地）が有効な色を持つ
        const auto surfaces = PieceSetRecipe::surfacePresets();
        QCOMPARE(surfaces.size(), 21);
        for (const auto& sp : surfaces) {
            QVERIFY(!sp.id.isEmpty());
            QVERIFY(!sp.name.isEmpty());
            QVERIFY(sp.surfaceTop.isValid() && sp.surfaceBottom.isValid());
            QVERIFY(sp.edgeColor.isValid() && sp.inkColor.isValid() && sp.promotedColor.isValid());
        }

        // JSON シリアライズ・デシリアライズ往復一致
        PieceSetRecipe orig = PieceSetRecipe::defaultRecipe();
        orig.name = QStringLiteral("自作二字駒");
        orig.author = QStringLiteral("テスト作者");
        orig.license = QStringLiteral("CC-BY-4.0");
        orig.description = QStringLiteral("往復テスト");
        orig.fontWeight = 700;
        orig.applyLetteringPreset(PieceSetRecipe::LetteringPreset::TwoCharShinjitai);
        orig.applySurfacePreset(surfaces.at(1)); // 淡虎斑
        orig.fontSizePercent = 112;
        orig.aspectRatioPercent = 92;
        orig.twoCharSpacingPercent = 8;
        orig.verticalOffsetPercent = -4;
        orig.edgeWidth = 0.75;
        orig.promotedColor = QColor(QStringLiteral("#1a1a1a"));

        const QJsonObject json = orig.toGeneratorJson();
        QCOMPARE(json.value(QStringLiteral("version")).toInt(), PieceSetRecipe::kGeneratorVersion);
        const auto restored = PieceSetRecipe::fromGeneratorJson(json, orig.toMetadata());
        QVERIFY(restored.has_value());
        QCOMPARE(restored->name, orig.name);
        QCOMPARE(restored->author, orig.author);
        QCOMPARE(restored->license, orig.license);
        QCOMPARE(restored->description, orig.description);
        QCOMPARE(restored->fontWeight, orig.fontWeight);
        QCOMPARE(restored->labels, orig.labels);
        QCOMPARE(restored->fontSizePercent, orig.fontSizePercent);
        QCOMPARE(restored->aspectRatioPercent, orig.aspectRatioPercent);
        QCOMPARE(restored->twoCharSpacingPercent, orig.twoCharSpacingPercent);
        QCOMPARE(restored->verticalOffsetPercent, orig.verticalOffsetPercent);
        QCOMPARE(restored->useGradient, orig.useGradient);
        QCOMPARE(restored->surfaceTop, orig.surfaceTop);
        QCOMPARE(restored->surfaceBottom, orig.surfaceBottom);
        QCOMPARE(restored->edgeColor, orig.edgeColor);
        QCOMPARE(restored->inkColor, orig.inkColor);
        QCOMPARE(restored->promotedColor, orig.promotedColor);
        QCOMPARE(restored->grainPattern, orig.grainPattern);
        QCOMPARE(restored->grainColor, orig.grainColor);
        QVERIFY(qAbs(restored->grainDensity - orig.grainDensity) < 0.0001);

        // 未知バージョンは拒否
        QJsonObject badJson = json;
        badJson[QStringLiteral("version")] = 99;
        QVERIFY(!PieceSetRecipe::fromGeneratorJson(badJson, orig.toMetadata()).has_value());
    }

    void pieceSetGeneratorEndToEndOneCharTwoCharAndOverwrite()
    {
        QTemporaryDir customRoot;
        QVERIFY(customRoot.isValid());
        const QString originalCustom = PieceStyleCatalog::customPiecesDirectory();
        const QString originalStyle = BoardAppearance::instance().pieceStyle();
        auto restore = qScopeGuard([&originalCustom, &originalStyle]() {
            BoardAppearance::instance().setPieceStyle(originalStyle);
            PieceStyleCatalog::setCustomPiecesDirectoryOverride(originalCustom);
        });
        PieceStyleCatalog::setCustomPiecesDirectoryOverride(customRoot.path());

        // 1. 全 6 木目パターンと先後グラデーション方向統一（y1="0%" vs y1="100%"）の SVG 生成
        PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
        recipe.name = QStringLiteral("Generated TwoChar");
        recipe.author = QStringLiteral("UnitTest");
        recipe.license = QStringLiteral("CC0-1.0");
        recipe.applyLetteringPreset(PieceSetRecipe::LetteringPreset::TwoCharShinjitai);
        recipe.promotedColor = QColor(QStringLiteral("#222222")); // 黒字成駒

        const auto check = PieceSetGenerator::checkFontAndLabels(recipe);
        QVERIFY2(check.canGenerate(), qPrintable(check.errorMessage));

        for (int p = 0; p < static_cast<int>(PieceSetRecipe::GrainPattern::Count); ++p) {
            recipe.grainPattern = static_cast<PieceSetRecipe::GrainPattern>(p);
            recipe.grainDensity = (recipe.grainPattern == PieceSetRecipe::GrainPattern::None) ? 0.0 : 0.10;
            QString err;
            const QByteArray senteSvg = PieceSetGenerator::generateSvg(recipe, 0, false, &err);
            const QByteArray goteSvg = PieceSetGenerator::generateSvg(recipe, 0, true, &err);
            QVERIFY2(!senteSvg.isEmpty() && !goteSvg.isEmpty(), qPrintable(err));
            QVERIFY(senteSvg.contains("y1=\"0%\" x2=\"0%\" y2=\"100%\""));
            QVERIFY(goteSvg.contains("y1=\"100%\" x2=\"0%\" y2=\"0%\""));
            QVERIFY(senteSvg.contains("fill-rule=\"nonzero\""));
        }

        // 2. ライブプレビューセット描画が全駒種で非空・先後別画像を生成すること
        recipe.grainPattern = PieceSetRecipe::GrainPattern::Curl;
        recipe.grainDensity = 0.09;
        const auto preview = PieceSetGenerator::renderPreviewSet(recipe, 96);
        QVERIFY(preview.valid);
        const QImage senteKingImg = preview.iconFor(Piece::BlackKing, false).pixmap(96).toImage();
        const QImage goteKingImg = preview.iconFor(Piece::WhiteKing, false).pixmap(96).toImage();
        QVERIFY(!senteKingImg.isNull() && !goteKingImg.isNull());
        QVERIFY(senteKingImg != goteKingImg);

        // 3. パック保存 → 公開仕様検証合格 → カタログ登録 → PieceImageProvider 描画
        QString saveErr;
        const QString styleId = PieceSetGenerator::savePack(recipe, QString(), &saveErr);
        QVERIFY2(!styleId.isEmpty(), qPrintable(saveErr));
        QVERIFY(CustomPiecePack::isCustomStyleId(styleId));
        QVERIFY(PieceStyleCatalog::contains(styleId));
        const auto entry = PieceStyleCatalog::findEntry(styleId);
        QVERIFY(entry.has_value());
        QVERIFY(entry->isCustom);
        QVERIFY(entry->hasGeneratorRecipe);
        QCOMPARE(entry->name, QStringLiteral("Generated TwoChar"));
        QCOMPARE(entry->author, QStringLiteral("UnitTest"));

        const QString packDir = QDir(customRoot.path()).filePath(CustomPiecePack::extractPackId(styleId));
        const auto validation = CustomPiecePack::validateDirectory(packDir, true);
        QVERIFY2(validation.valid, qPrintable(validation.errors.isEmpty() ? QString() : validation.errors.first().message));
        QVERIFY(!validation.autoRotatedGote);
        QVERIFY(!validation.gyokuFallsBackToOu);
        QVERIFY(validation.metadata.generator.has_value());

        auto& provider = PieceImageProvider::instance();
        const QImage beforePawn = provider.iconForStyle(Piece::BlackPawn, styleId).pixmap(90).toImage();
        QVERIFY(!beforePawn.isNull());
        QVERIFY(beforePawn.pixelColor(45, 45).alpha() > 0);

        // 4. レシピ復元 → 上書き再編集 → 同じ ID のまま更新され選択中通知も飛ぶ
        BoardAppearance::instance().setPieceStyle(styleId);
        QSignalSpy changedSpy(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged);

        QString loadErr;
        auto loaded = PieceSetGenerator::loadRecipeFromPack(styleId, &loadErr);
        QVERIFY2(loaded.has_value(), qPrintable(loadErr));
        QCOMPARE(loaded->labels, recipe.labels);
        QCOMPARE(loaded->grainPattern, PieceSetRecipe::GrainPattern::Curl);

        loaded->name = QStringLiteral("Generated Ebony");
        loaded->surfaceTop = QColor(QStringLiteral("#40352d"));
        loaded->surfaceBottom = QColor(QStringLiteral("#201a16"));
        loaded->inkColor = QColor(QStringLiteral("#f5e3ba"));
        const QString updatedId = PieceSetGenerator::savePack(*loaded, styleId, &saveErr);
        QCOMPARE(updatedId, styleId);
        QCOMPARE(changedSpy.count(), 1);

        const QImage afterPawn = provider.iconForStyle(Piece::BlackPawn, styleId).pixmap(90).toImage();
        QVERIFY(afterPawn != beforePawn);
        QCOMPARE(PieceStyleCatalog::displayName(styleId), QStringLiteral("Generated Ebony"));
    }

    void pieceSetGeneratorValidationAndExternalFontSecurity()
    {
        QTemporaryDir customRoot;
        QTemporaryDir tempFonts;
        QVERIFY(customRoot.isValid() && tempFonts.isValid());
        const QString originalCustom = PieceStyleCatalog::customPiecesDirectory();
        auto restore = qScopeGuard([&originalCustom]() {
            PieceStyleCatalog::setCustomPiecesDirectoryOverride(originalCustom);
        });
        PieceStyleCatalog::setCustomPiecesDirectoryOverride(customRoot.path());

        // 1. 未収録グリフ（私用領域文字）の検出と保存拒否
        PieceSetRecipe missingGlyph = PieceSetRecipe::defaultRecipe();
        missingGlyph.name = QStringLiteral("MissingGlyph");
        missingGlyph.labels[0] = QString(QChar(0xE001));
        const auto checkMissing = PieceSetGenerator::checkFontAndLabels(missingGlyph);
        QVERIFY(checkMissing.fontValid);
        QVERIFY(!checkMissing.missingGlyphs.isEmpty());
        QCOMPARE(checkMissing.missingGlyphs.first().pieceId, QStringLiteral("fu"));
        QString err;
        QVERIFY(PieceSetGenerator::savePack(missingGlyph, QString(), &err).isEmpty());
        QVERIFY(!err.isEmpty());

        // 2. 空文字ラベルの検出と保存拒否
        PieceSetRecipe emptyLabel = PieceSetRecipe::defaultRecipe();
        emptyLabel.name = QStringLiteral("EmptyLabel");
        emptyLabel.labels[0] = QStringLiteral("   ");
        const auto checkEmpty = PieceSetGenerator::checkFontAndLabels(emptyLabel);
        QVERIFY(!checkEmpty.canGenerate());
        QVERIFY(!checkEmpty.emptyLabelPieces.isEmpty());
        QVERIFY(PieceSetGenerator::savePack(emptyLabel, QString(), &err).isEmpty());

        // 3. 外部フォントの拡張子・破損・シンボリックリンク拒否
        PieceSetRecipe badExt = PieceSetRecipe::defaultRecipe();
        badExt.name = QStringLiteral("BadExt");
        badExt.fontSource = PieceSetRecipe::FontSource::File;
        badExt.fontFilePath = QDir(tempFonts.path()).filePath(QStringLiteral("notfont.txt"));
        {
            QFile f(badExt.fontFilePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("hello");
        }
        QVERIFY(!PieceSetGenerator::checkFontAndLabels(badExt).fontValid);

        PieceSetRecipe corruptFont = badExt;
        corruptFont.fontFilePath = QDir(tempFonts.path()).filePath(QStringLiteral("corrupt.ttf"));
        {
            QFile f(corruptFont.fontFilePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("not a real ttf file");
        }
        QVERIFY(!PieceSetGenerator::checkFontAndLabels(corruptFont).fontValid);

#ifndef Q_OS_WIN
        // 実システムフォントが 1 つ見つかれば直接読み込み成功とシンボリックリンク拒否も検証
        QString realFontPath;
        QDirIterator it(QStringLiteral("/usr/share/fonts"),
                        {QStringLiteral("*.ttf"), QStringLiteral("*.otf")},
                        QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString candidate = it.next();
            const QFileInfo fi(candidate);
            if (!fi.isSymLink() && fi.size() > 0 && fi.size() < PieceSetGenerator::kMaxFontFileBytes) {
                realFontPath = candidate;
                break;
            }
        }
        if (!realFontPath.isEmpty()) {
            PieceSetRecipe fileFont = PieceSetRecipe::defaultRecipe();
            fileFont.fontSource = PieceSetRecipe::FontSource::File;
            fileFont.fontFilePath = realFontPath;
            const auto realRes = PieceSetGenerator::checkFontAndLabels(fileFont);
            QVERIFY2(realRes.fontValid, qPrintable(realRes.errorMessage));

            const QString symlinkPath = QDir(tempFonts.path()).filePath(QStringLiteral("link.ttf"));
            QVERIFY(QFile::link(realFontPath, symlinkPath));
            fileFont.fontFilePath = symlinkPath;
            QVERIFY(!PieceSetGenerator::checkFontAndLabels(fileFont).fontValid);
        }
#endif
    }

    void piecePackRepositoryUnidirectionalSyncAndMetaHelpers()
    {
        // 1. PieceCatalogMeta: O(1) 変換・境界チェック・15 駒種の一貫性
        QCOMPARE(PieceCatalogMeta::entries().size(), static_cast<std::size_t>(PieceCatalogMeta::kPieceCount));
        QCOMPARE(PieceCatalogMeta::indexForPiece(Piece::BlackPawn), 0);
        QCOMPARE(PieceCatalogMeta::indexForPiece(Piece::BlackKing), 7);
        QCOMPARE(PieceCatalogMeta::indexForPiece(Piece::WhiteKing), 8);
        QCOMPARE(PieceCatalogMeta::indexForPiece(Piece::BlackDragon), 14);
        QCOMPARE(PieceCatalogMeta::indexForPiece(Piece::None), -1);
        QCOMPARE(QLatin1String(PieceCatalogMeta::idForPiece(Piece::BlackKing)), QLatin1String("ou"));
        QCOMPARE(QLatin1String(PieceCatalogMeta::idForPiece(Piece::WhiteKing)), QLatin1String("gyoku"));
        QCOMPARE(PieceCatalogMeta::indexOfId(QStringLiteral("gyoku")), 8);
        QCOMPARE(PieceCatalogMeta::indexOfId(QStringLiteral("unknown")), -1);
        QVERIFY(PieceCatalogMeta::isRequired(7));
        QVERIFY(!PieceCatalogMeta::isRequired(8));
        QVERIFY(PieceCatalogMeta::isPromoted(9));
        QVERIFY(!PieceCatalogMeta::isPromoted(8));

        // 2. SafePackStorage: ID サニタイズと危険名拒否
        QVERIFY(SafePackStorage::isSafePackId(QStringLiteral("my_pack-1")));
        QVERIFY(!SafePackStorage::isSafePackId(QStringLiteral("../escape")));
        QVERIFY(!SafePackStorage::isSafePackId(QStringLiteral("a/b")));
        QCOMPARE(SafePackStorage::sanitizePackId(QStringLiteral("  My Custom Pack!  ")),
                 QStringLiteral("my_custom_pack"));
        QCOMPARE(SafePackStorage::sanitizePackId(QStringLiteral("日本語だけ"), QStringLiteral("fallback_id")),
                 QStringLiteral("fallback_id"));

        // 3. PiecePackRepository: packsInvalidated -> packsChanged の順序保証と単方向同期
        QTemporaryDir customRoot;
        QTemporaryDir templateDir;
        QVERIFY(customRoot.isValid() && templateDir.isValid());
        PiecePackRepository::instance().setCustomPiecesDirectoryOverride(customRoot.path());
        auto restore = qScopeGuard([]() {
            BoardAppearance::instance().setPieceStyle(PieceStyleCatalog::standardId());
            PiecePackRepository::instance().clearCustomPiecesDirectoryOverride();
        });

        QString err;
        QVERIFY2(CustomPiecePack::exportTemplate(templateDir.path(), CustomPiecePack::TemplateFormat::Svg, &err),
                 qPrintable(err));

        auto& repo = PiecePackRepository::instance();
        auto& appearance = BoardAppearance::instance();
        (void)PieceImageProvider::instance(); // キャッシュ購読を確実に初期化

        QStringList order;
        const auto c1 = connect(&repo, &PiecePackRepository::packsInvalidated, this, [&order]() {
            order.append(QStringLiteral("invalidated"));
        });
        const auto c2 = connect(&repo, &PiecePackRepository::packsChanged, this, [&order]() {
            order.append(QStringLiteral("changed"));
        });
        auto disconnectOrder = qScopeGuard([&]() {
            disconnect(c1);
            disconnect(c2);
        });

        // Added では不要な pieceStyleChanged を飛ばさない
        QSignalSpy styleSpy(&appearance, &BoardAppearance::pieceStyleChanged);
        QStringList importErrors;
        const QString styleId = CustomPiecePack::importFromDirectory(templateDir.path(), &importErrors);
        QVERIFY2(!styleId.isEmpty(), qPrintable(importErrors.join('\n')));
        QCOMPARE(order, (QStringList{QStringLiteral("invalidated"), QStringLiteral("changed")}));
        QCOMPARE(styleSpy.count(), 0);
        QVERIFY(PieceStyleCatalog::contains(styleId));

        // 選択中パックを削除すると standard へ戻り、pieceStyleChanged が 1 回飛ぶ
        appearance.setPieceStyle(styleId);
        styleSpy.clear();
        order.clear();
        QVERIFY2(CustomPiecePack::removePack(styleId, &err), qPrintable(err));
        QCOMPARE(order, (QStringList{QStringLiteral("invalidated"), QStringLiteral("changed")}));
        QCOMPARE(appearance.pieceStyle(), PieceStyleCatalog::standardId());
        QCOMPARE(AppearanceSettings::rawPieceStyle(), PieceStyleCatalog::standardId());
        QCOMPARE(styleSpy.count(), 1);
    }

    /// H1: 非信頼カスタム SVG の危険要素・外部参照・<use> 増幅・DTD・過大データ画像を拒否し、
    /// 同梱駒（chess_*）の検証済み PNG data: URI は描画できることを検証する
    void safeSvgRejectsDangerousConstructsAndRendersBundled()
    {
        QString err;
        const QByteArray safeVector = QByteArrayLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 100 100\">"
            "<rect x=\"10\" y=\"10\" width=\"80\" height=\"80\" fill=\"#d0b080\"/></svg>");
        QVERIFY2(SafeSvg::validateSvgBytes(safeVector, SafeSvg::Policy::StrictCustom, err), qPrintable(err));
        const QImage rendered = SafeSvg::renderSvgBytes(safeVector, QSize(45, 45));
        QVERIFY(!rendered.isNull());
        QVERIFY(SafePackStorage::hasVisiblePixels(rendered));

        // 外部 <image> / data: URI <image> / <use> 増幅 / DTD / ペイントサーバー / イベント属性を拒否
        const QList<QByteArray> rejected = {
            QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\">"
                              "<image xlink:href=\"file:///etc/hostname\" width=\"10\" height=\"10\"/></svg>"),
            QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\">"
                              "<defs><g id=\"a\"><rect width=\"10\" height=\"10\"/></g></defs><use href=\"#a\"/></svg>"),
            QByteArrayLiteral("<!DOCTYPE svg [<!ENTITY x \"xx\">]>"
                              "<svg xmlns=\"http://www.w3.org/2000/svg\"><rect width=\"10\" height=\"10\"/></svg>"),
            QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\">"
                              "<pattern id=\"p\" width=\"10\" height=\"10\"/><rect fill=\"url(#p)\"/></svg>"),
            QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\">"
                              "<mask id=\"m\"/><rect mask=\"url(#m)\"/></svg>"),
            QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\">"
                              "<marker id=\"mk\"/><path marker-end=\"url(#mk)\"/></svg>"),
            QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\">"
                              "<rect fill=\"url(https://example.invalid/x.svg#g)\"/></svg>"),
            QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\">"
                              "<rect onload=\"alert(1)\" width=\"10\" height=\"10\"/></svg>"),
            QByteArrayLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\">"
                              "<image href=\"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==\" width=\"10\" height=\"10\"/></svg>"),
        };
        for (const QByteArray& payload : rejected) {
            err.clear();
            QVERIFY2(!SafeSvg::validateSvgBytes(payload, SafeSvg::Policy::StrictCustom, err), payload.constData());
            QVERIFY(!err.isEmpty());
        }

        // BundledPiece ポリシーでは有界 PNG data: URI は許可し、非 PNG / 外部 URI は拒否する
        const QByteArray valid1x1PngSvg = QByteArrayLiteral(
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 10 10\">"
            "<image href=\"data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==\" width=\"10\" height=\"10\"/></svg>");
        QVERIFY2(SafeSvg::validateSvgBytes(valid1x1PngSvg, SafeSvg::Policy::BundledPiece, err), qPrintable(err));
        QVERIFY(!SafeSvg::validateSvgBytes(rejected.first(), SafeSvg::Policy::BundledPiece, err));

        // 実同梱の chess_white 駒が描画可能であることを確認
        const QImage chessPawn =
            PieceImageProvider::instance().iconForStyle(Piece::BlackPawn, QStringLiteral("chess_white")).pixmap(45).toImage();
        QVERIFY(!chessPawn.isNull());
        QVERIFY(SafePackStorage::hasVisiblePixels(chessPawn));
    }

    /// H2 / M3 / L2: 外部フォント filePath の書き出し・取り込み除去、UNC 拒否、/. symlink 迂回・予約 ID 拒否、ラベル長上限
    void customPackSecurityHardeningH2M3L2()
    {
        // M3: 隠し ID・末尾ドット・Windows 予約名拒否
        for (const auto* badId : {".hidden", ".backup_1", "pack.", "CON", "nul", "Com1", "lpt9", "a\\b"}) {
            QVERIFY2(!SafePackStorage::isSafePackId(QString::fromLatin1(badId)), badId);
        }

        // H2 / L2: fromGeneratorJson は UNC / .. の font.filePath を拒否し System へフォールバック、ラベル長上限適用
        QJsonObject gen = PieceSetRecipe::defaultRecipe().toGeneratorJson();
        QJsonObject font = gen.value(QStringLiteral("font")).toObject();
        font[QStringLiteral("source")] = QStringLiteral("file");
        font[QStringLiteral("filePath")] = QStringLiteral("\\\\attacker.invalid\\share\\evil.ttf");
        gen[QStringLiteral("font")] = font;
        QJsonObject labels = gen.value(QStringLiteral("labels")).toObject();
        labels[QStringLiteral("fu")] = QStringLiteral("歩\x07兵王将長すぎる文字列");
        gen[QStringLiteral("labels")] = labels;
        const auto restored = PieceSetRecipe::fromGeneratorJson(gen, {});
        QVERIFY(restored.has_value());
        QCOMPARE(restored->fontSource, PieceSetRecipe::FontSource::System);
        QVERIFY(restored->fontFilePath.isEmpty());
        QVERIFY(restored->labels[0].size() <= PieceSetRecipe::kMaxPieceLabelLength);
        QVERIFY(!restored->labels[0].contains(QChar(0x07)));

        // H2 / M3: import/export 時の font.filePath 除去と /. symlink 拒否
        QTemporaryDir customRoot;
        QTemporaryDir srcDir;
        QTemporaryDir exportDir;
        QVERIFY(customRoot.isValid() && srcDir.isValid() && exportDir.isValid());
        PiecePackRepository::instance().setCustomPiecesDirectoryOverride(customRoot.path());
        auto restore = qScopeGuard([]() {
            BoardAppearance::instance().setPieceStyle(PieceStyleCatalog::standardId());
            PiecePackRepository::instance().clearCustomPiecesDirectoryOverride();
        });

        QString err;
        QVERIFY2(CustomPiecePack::exportTemplate(srcDir.path(), CustomPiecePack::TemplateFormat::Svg, &err),
                 qPrintable(err));
        // manifest.json へ外部 font.filePath を混入させたパックを取り込む
        const QString srcManifestPath = QDir(srcDir.path()).filePath(QStringLiteral("manifest.json"));
        QFile mf(srcManifestPath);
        QVERIFY(mf.open(QIODevice::ReadOnly));
        QJsonObject rootObj = QJsonDocument::fromJson(mf.readAll()).object();
        mf.close();
        rootObj[QStringLiteral("generator")] = gen;
        QVERIFY(mf.open(QIODevice::WriteOnly | QIODevice::Truncate));
        mf.write(QJsonDocument(rootObj).toJson(QJsonDocument::Indented));
        mf.close();

        QStringList importErrs;
        const QString styleId = CustomPiecePack::importFromDirectory(srcDir.path(), &importErrs);
        QVERIFY2(!styleId.isEmpty(), qPrintable(importErrs.join('\n')));
        const QString importedManifestPath = QDir(customRoot.path()).filePath(
            CustomPiecePack::extractPackId(styleId) + QStringLiteral("/manifest.json"));
        QFile imf(importedManifestPath);
        QVERIFY(imf.open(QIODevice::ReadOnly));
        const QJsonObject importedFont =
            QJsonDocument::fromJson(imf.readAll()).object().value(QStringLiteral("generator")).toObject()
                .value(QStringLiteral("font")).toObject();
        QVERIFY(!importedFont.contains(QStringLiteral("filePath")));
        QCOMPARE(importedFont.value(QStringLiteral("source")).toString(), QStringLiteral("system"));

        // 取り込み済みパックの manifest にローカル filePath を書いても exportToDirectory は除去する
        QVERIFY2(CustomPiecePack::exportToDirectory(styleId, exportDir.path(), &err), qPrintable(err));
        QFile emf(QDir(exportDir.path()).filePath(QStringLiteral("manifest.json")));
        QVERIFY(emf.open(QIODevice::ReadOnly));
        const QJsonObject exportedFont =
            QJsonDocument::fromJson(emf.readAll()).object().value(QStringLiteral("generator")).toObject()
                .value(QStringLiteral("font")).toObject();
        QVERIFY(!exportedFont.contains(QStringLiteral("filePath")));

#ifndef Q_OS_WIN
        // M3: シンボリックリンク末尾 "/." 迂回を拒否する
        QTemporaryDir linkHolder;
        QVERIFY(linkHolder.isValid());
        const QString linkPath = linkHolder.filePath(QStringLiteral("sym_pack"));
        QVERIFY(QFile::link(srcDir.path(), linkPath));
        const auto res = CustomPiecePack::validateDirectory(linkPath + QStringLiteral("/."), true);
        QVERIFY(!res.valid);
#endif
    }
};

QTEST_MAIN(TestPieceImages)
#include "tst_piece_images.moc"
