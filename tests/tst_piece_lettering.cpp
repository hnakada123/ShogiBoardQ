/// @file tst_piece_lettering.cpp
/// @brief 駒字の配置（PieceLettering）と、同梱の楷書体・肉付け・表記プリセットの書体の切り替えのテスト

#include <QtTest>

#include "piecebundledfont.h"
#include "piecelettering.h"
#include "piecesetgenerator.h"
#include "piecesetrecipe.h"
#include "piecestylecatalog.h"

#include <QDirIterator>
#include <QFontDatabase>
#include <QImage>
#include <QJsonObject>
#include <QPainterPath>
#include <QRawFont>

namespace {

using Preset = PieceSetRecipe::LetteringPreset;
using FontSource = PieceSetRecipe::FontSource;

/// 同梱の楷書体と肉付けの2文字駒（成駒1文字）のレシピ
PieceSetRecipe kaishoRecipe()
{
    PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
    recipe.applyLetteringPreset(Preset::TwoCharShinjitaiOneProm);
    return recipe;
}

/// 縦に組んだ文字の、字ごとの外接矩形（上から順）。パスには字の順に部分パスが入るので、
/// 字ごとの部分パスの数（1文字で作ったパスと同じ）で分ける
QList<QRectF> characterBounds(const PieceLettering& lettering, const QString& label, const PieceSetRecipe& recipe)
{
    const QList<QPolygonF> polygons = lettering.path(label, recipe).toSubpathPolygons();
    QList<QRectF> result;
    qsizetype offset = 0;
    for (const QString& character : PieceLettering::characters(label)) {
        const qsizetype count = lettering.path(character, recipe).toSubpathPolygons().size();
        QRectF rect;
        for (qsizetype i = 0; i < count && offset + i < polygons.size(); ++i) {
            rect = rect.isNull() ? polygons.at(offset + i).boundingRect()
                                 : rect.united(polygons.at(offset + i).boundingRect());
        }
        result.append(rect);
        offset += count;
    }
    if (offset != polygons.size()) return {};
    return result;
}

int inkPixels(const QImage& image, const QColor& ink)
{
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor c = image.pixelColor(x, y);
            if (c.alpha() > 200 && qAbs(c.red() - ink.red()) < 40 && qAbs(c.green() - ink.green()) < 40
                && qAbs(c.blue() - ink.blue()) < 40) {
                ++count;
            }
        }
    }
    return count;
}

} // namespace

class TestPieceLettering : public QObject
{
    Q_OBJECT

private slots:
    /// 同梱の楷書体は同梱駒のフォルダにあり、プリセットの字（旧字体を含む）をすべて持つ
    void bundledFontCoversPresetCharacters()
    {
        QVERIFY2(PieceBundledFont::isAvailable(), qPrintable(PieceStyleCatalog::bundledPiecesDirectory()));
        QVERIFY(PieceBundledFont::filePath().endsWith(QStringLiteral("fonts/YujiSyuku-Regular.ttf")));
        const PieceLettering lettering(PieceBundledFont::rawFont());
        for (int i = 0; i < static_cast<int>(Preset::Count); ++i) {
            const auto preset = static_cast<Preset>(i);
            // 簡体字・繁体字のプリセットは同梱の楷書体を使わない（下で確かめるとおり簡体字を持たない）
            if (PieceSetRecipe::isChinesePreset(preset)) continue;
            for (const QString& label : PieceSetRecipe::letteringPresetLabels(preset)) {
                for (const QString& character : PieceLettering::characters(label)) {
                    QVERIFY2(lettering.hasGlyph(character), qPrintable(character));
                }
            }
        }
        QVERIFY(!lettering.hasGlyph(QString(QChar(0xE001))));
        QVERIFY(!lettering.hasGlyph(QStringLiteral("飞")));
    }

    /// 同梱駒のフォルダが無ければ使えず、レシピの検査は読めないと知らせる
    void bundledFontMissing()
    {
        const QString original = PieceStyleCatalog::bundledPiecesDirectory();
        auto restore = qScopeGuard([&original]() { PieceStyleCatalog::setBundledPiecesDirectoryOverride(original); });
        PieceSetRecipe recipe = kaishoRecipe();
        QCOMPARE(recipe.fontSource, FontSource::Bundled);

        PieceStyleCatalog::setBundledPiecesDirectoryOverride(QString());
        QVERIFY(!PieceBundledFont::isAvailable());
        QVERIFY(PieceBundledFont::filePath().isEmpty());
        const auto check = PieceSetGenerator::checkFontAndLabels(recipe);
        QVERIFY(!check.fontValid);
        QVERIFY(!check.errorMessage.isEmpty());

        // 使えない間の2文字駒のプリセットは、書体を変えない
        PieceSetRecipe fallback = PieceSetRecipe::defaultRecipe();
        fallback.applyLetteringPreset(Preset::TwoCharShinjitai);
        QCOMPARE(fallback.fontSource, FontSource::System);
        QCOMPARE(fallback.thickening, 0);

        PieceStyleCatalog::setBundledPiecesDirectoryOverride(original);
        QVERIFY(PieceBundledFont::isAvailable());
    }

    /// 表記プリセットは、2文字駒で同梱の楷書体と肉付けにし、1文字駒で OS の書体に戻す。
    /// フォントファイルを指定しているときは文字だけを替える
    void presetsSwitchLetteringStyle()
    {
        PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
        QCOMPARE(recipe.fontSource, FontSource::System);
        QCOMPARE(recipe.thickening, 0);
        QVERIFY(!PieceSetRecipe::isTwoCharPreset(Preset::OneCharStandard));
        QVERIFY(!PieceSetRecipe::isTwoCharPreset(Preset::OneCharSimplified));

        for (const Preset preset : {Preset::TwoCharShinjitai, Preset::TwoCharShinjitaiOneProm, Preset::TwoCharKyujitai}) {
            QVERIFY(PieceSetRecipe::isTwoCharPreset(preset));
            PieceSetRecipe twoChar = recipe;
            twoChar.applyLetteringPreset(preset);
            QCOMPARE(twoChar.fontSource, FontSource::Bundled);
            QCOMPARE(twoChar.thickening, PieceSetRecipe::kBundledFontThickening);
            QCOMPARE(twoChar.labels, PieceSetRecipe::letteringPresetLabels(preset));
            // OS の書体の選択は残る（「OS の書体を使う」に戻せば元の書体になる）
            QCOMPARE(twoChar.fontFamily, recipe.fontFamily);
            QCOMPARE(twoChar.fontWeight, recipe.fontWeight);

            twoChar.applyLetteringPreset(Preset::OneCharStandard);
            QCOMPARE(twoChar.fontSource, FontSource::System);
            QCOMPARE(twoChar.thickening, 0);
        }

        // 1文字駒のプリセットは、自分で選んだ肉付けを変えない
        PieceSetRecipe thickened = recipe;
        thickened.thickening = 5;
        thickened.applyLetteringPreset(Preset::OneCharSimplified);
        QCOMPARE(thickened.fontSource, FontSource::System);
        QCOMPARE(thickened.thickening, 5);

        PieceSetRecipe fileFont = recipe;
        fileFont.fontSource = FontSource::File;
        fileFont.fontFilePath = QStringLiteral("/tmp/does-not-matter.ttf");
        fileFont.thickening = 2;
        fileFont.applyLetteringPreset(Preset::TwoCharKyujitai);
        QCOMPARE(fileFont.fontSource, FontSource::File);
        QCOMPARE(fileFont.thickening, 2);
        QCOMPARE(fileFont.labels, PieceSetRecipe::letteringPresetLabels(Preset::TwoCharKyujitai));
    }

    /// 簡体字・繁体字のプリセットは、同梱の楷書体（簡体字を持たず「步」を「歩」と同じ形で描く日本語の書体）を
    /// 使わず、OS の中国語の書体にする（あれば）。2文字駒は肉付けも入れる。日本語のプリセットに戻すと、
    /// 中国語のプリセットが選んだ書体を日本語の既定の書体に戻す。フォントファイルを指定しているときは文字だけ
    void chinesePresetsUseChineseFonts()
    {
        const auto idxOf = [](const char* id) {
            return static_cast<std::size_t>(PieceSetRecipe::indexOfPieceId(QString::fromLatin1(id)));
        };
        const auto simplified = PieceSetRecipe::letteringPresetLabels(Preset::OneCharChineseSimplified);
        QCOMPARE(simplified[idxOf("fu")], QStringLiteral("步"));
        QCOMPARE(simplified[idxOf("hi")], QStringLiteral("飞"));
        QCOMPARE(simplified[idxOf("ryuu")], QStringLiteral("龙"));
        QCOMPARE(simplified[idxOf("to")], QStringLiteral("と"));
        const auto simplifiedTwoChar = PieceSetRecipe::letteringPresetLabels(Preset::TwoCharChineseSimplified);
        QCOMPARE(simplifiedTwoChar[idxOf("kyou")], QStringLiteral("香车"));
        QCOMPARE(simplifiedTwoChar[idxOf("uma")], QStringLiteral("马"));
        const auto traditionalTwoChar = PieceSetRecipe::letteringPresetLabels(Preset::TwoCharChineseTraditional);
        QCOMPARE(traditionalTwoChar[idxOf("fu")], QStringLiteral("步兵"));
        QCOMPARE(traditionalTwoChar[idxOf("ou")], QStringLiteral("王將"));
        QCOMPARE(traditionalTwoChar[idxOf("ryuu")], QStringLiteral("龍"));

        QVERIFY(!PieceSetRecipe::isChinesePreset(Preset::TwoCharKyujitai));
        QVERIFY(PieceSetRecipe::chineseFontFamily(Preset::TwoCharKyujitai).isEmpty());
        QVERIFY(!PieceSetRecipe::isTwoCharPreset(Preset::OneCharChineseSimplified));

        const PieceSetRecipe japanese = PieceSetRecipe::defaultRecipe();
        for (const Preset preset : {Preset::OneCharChineseSimplified, Preset::TwoCharChineseSimplified,
                                    Preset::TwoCharChineseTraditional}) {
            QVERIFY(PieceSetRecipe::isChinesePreset(preset));
            const QString family = PieceSetRecipe::chineseFontFamily(preset);
            const int thickening = PieceSetRecipe::isTwoCharPreset(preset) ? PieceSetRecipe::kBundledFontThickening : 0;
            // OS の書体からも、同梱の楷書体からも、OS の書体にする
            for (const PieceSetRecipe& start : {japanese, kaishoRecipe()}) {
                PieceSetRecipe chinese = start;
                chinese.applyLetteringPreset(preset);
                QCOMPARE(chinese.labels, PieceSetRecipe::letteringPresetLabels(preset));
                QCOMPARE(chinese.fontSource, FontSource::System);
                QCOMPARE(chinese.fontFamily, family.isEmpty() ? start.fontFamily : family);
                QCOMPARE(chinese.thickening, thickening);

                chinese.applyLetteringPreset(Preset::OneCharStandard);
                QCOMPARE(chinese.fontSource, FontSource::System);
                QCOMPARE(chinese.fontFamily, family.isEmpty() ? start.fontFamily : PieceSetRecipe::defaultFontFamily());
            }

            PieceSetRecipe fileFont = japanese;
            fileFont.fontSource = FontSource::File;
            fileFont.fontFilePath = QStringLiteral("/tmp/does-not-matter.ttf");
            fileFont.applyLetteringPreset(preset);
            QCOMPARE(fileFont.fontSource, FontSource::File);
            QCOMPARE(fileFont.fontFamily, japanese.fontFamily);
            QCOMPARE(fileFont.thickening, 0);
            QCOMPARE(fileFont.labels, PieceSetRecipe::letteringPresetLabels(preset));
        }

        // 自分で選んだ日本語の書体は、日本語のプリセットで変えない
        PieceSetRecipe chosen = japanese;
        chosen.fontFamily = QStringLiteral("Some Japanese Font");
        chosen.applyLetteringPreset(Preset::OneCharSimplified);
        QCOMPARE(chosen.fontFamily, QStringLiteral("Some Japanese Font"));

        // 同梱の簡体字の1文字駒と同じ書体が入っていれば、それを選ぶ
        if (QFontDatabase::families().contains(QStringLiteral("Noto Serif CJK SC")))
            QCOMPARE(PieceSetRecipe::chineseFontFamily(Preset::OneCharChineseSimplified), QStringLiteral("Noto Serif CJK SC"));
    }

    /// 書体の出どころと肉付けは保存したレシピから戻る。肉付けの無い以前のレシピは 0 になる
    void recipeJsonKeepsFontSourceAndThickening()
    {
        PieceSetRecipe recipe = kaishoRecipe();
        recipe.name = QStringLiteral("楷書二字駒");
        recipe.thickening = 4;
        const QJsonObject json = recipe.toGeneratorJson();
        QCOMPARE(json.value(QStringLiteral("font")).toObject().value(QStringLiteral("source")).toString(),
                 QStringLiteral("bundled"));
        QCOMPARE(json.value(QStringLiteral("layout")).toObject().value(QStringLiteral("thickening")).toInt(), 4);

        const auto restored = PieceSetRecipe::fromGeneratorJson(json, recipe.toMetadata());
        QVERIFY(restored.has_value());
        QCOMPARE(restored->fontSource, FontSource::Bundled);
        QCOMPARE(restored->thickening, 4);
        QCOMPARE(restored->labels, recipe.labels);

        QJsonObject legacy = PieceSetRecipe::defaultRecipe().toGeneratorJson();
        QJsonObject layout = legacy.value(QStringLiteral("layout")).toObject();
        layout[QStringLiteral("thickening")] = 99;
        legacy[QStringLiteral("layout")] = layout;
        QCOMPARE(PieceSetRecipe::fromGeneratorJson(legacy, {})->thickening, PieceSetRecipe::kMaxThickening);
        layout.remove(QStringLiteral("thickening"));
        legacy[QStringLiteral("layout")] = layout;
        QCOMPARE(PieceSetRecipe::fromGeneratorJson(legacy, {})->thickening, 0);

        for (const auto& [key, source] : {std::pair{"system", FontSource::System}, std::pair{"file", FontSource::File},
                                          std::pair{"bundled", FontSource::Bundled}, std::pair{"?", FontSource::System}}) {
            QJsonObject font = legacy.value(QStringLiteral("font")).toObject();
            font[QStringLiteral("source")] = QString::fromLatin1(key);
            legacy[QStringLiteral("font")] = font;
            QCOMPARE(PieceSetRecipe::fromGeneratorJson(legacy, {})->fontSource, source);
        }
    }

    /// 2文字は、駒の幅を使う平たい字で、下の字を大きく、駒の外形の中に組む（採用した楷書の組み方）
    void twoCharactersAreStackedWideAndInsideThePiece()
    {
        const PieceSetRecipe recipe = kaishoRecipe();
        const PieceLettering lettering(PieceBundledFont::rawFont());

        // 標準の駒の外形（45×45）。肩は y=6.7 で幅 24.4、底は y=42.9 で幅 36
        const auto pieceWidthAt = [](qreal y) { return 24.37 + (y - 6.7) * 0.3225; };
        for (const QString& label : {QStringLiteral("王将"), QStringLiteral("歩兵"), QStringLiteral("飛車"),
                                     QStringLiteral("銀将"), QStringLiteral("桂馬"), QStringLiteral("龍王")}) {
            const QPainterPath path = lettering.path(label, recipe);
            QVERIFY2(!path.isEmpty(), qPrintable(label));
            QCOMPARE(path.fillRule(), Qt::WindingFill);
            const QRectF all = path.boundingRect();

            // 文字の領域: 高さは駒の高さ（約 41）の 7〜8 割強で、上下・左右とも駒の中央にある
            QVERIFY2(all.height() > 29.0 && all.height() < 35.0, qPrintable(label));
            QVERIFY2(qAbs(all.center().y() - 24.4) < 1.6, qPrintable(label));
            QVERIFY2(qAbs(all.center().x() - 22.6) < 1.6, qPrintable(label));
            QVERIFY2(all.top() > 6.9 && all.bottom() < 42.3, qPrintable(label));

            const QList<QRectF> chars = characterBounds(lettering, label, recipe);
            QCOMPARE(chars.size(), 2);
            const QRectF& top = chars.at(0);
            const QRectF& bottom = chars.at(1);
            QVERIFY2(!top.isNull() && !bottom.isNull(), qPrintable(label));
            // 字の幅は駒の底辺（36）の半分前後。以前の組み方は 38 % 前後だった
            QVERIFY2(top.width() > 14.5 && bottom.width() > 16.0, qPrintable(label));
            // 駒の外形の内側（左右に 1 以上の余白）
            QVERIFY2(top.width() < pieceWidthAt(top.top()) - 2.0, qPrintable(label));
            QVERIFY2(bottom.width() < pieceWidthAt(bottom.top()) - 2.0, qPrintable(label));
            // 2つの字は重ならず、離れすぎない
            QVERIFY2(bottom.top() - top.bottom() > -0.2 && bottom.top() - top.bottom() < 3.5, qPrintable(label));
        }

        // 下の字の枠が大きい（47:53）: 同じ字を重ねると下が大きく出る
        const QList<QRectF> same = characterBounds(lettering, QStringLiteral("王王"), recipe);
        QCOMPARE(same.size(), 2);
        QVERIFY(qAbs(same.at(1).height() / same.at(0).height() - 0.53 / 0.47) < 0.02);
        QVERIFY(qAbs(same.at(1).width() / same.at(0).width() - 0.53 / 0.47) < 0.02);

        // 字の大きさは書体全体で1つの倍率: 字面の小さい字（王）は、大きい字（車）より小さいまま
        const QList<QRectF> kuruma = characterBounds(lettering, QStringLiteral("車車"), recipe);
        QCOMPARE(kuruma.size(), 2);
        QVERIFY(same.at(0).height() < kuruma.at(0).height() * 0.97);
    }

    /// 調整の欄: 大きさ・縦横比・間隔・上下位置が2文字の組み方に効く
    void slidersAdjustStackedLayout()
    {
        const PieceSetRecipe base = kaishoRecipe();
        const PieceLettering lettering(PieceBundledFont::rawFont());
        const QString label = QStringLiteral("金将");
        const QRectF baseAll = lettering.path(label, base).boundingRect();
        const QList<QRectF> baseChars = characterBounds(lettering, label, base);
        QCOMPARE(baseChars.size(), 2);

        PieceSetRecipe small = base;
        small.fontSizePercent = 90;
        const QRectF smallAll = lettering.path(label, small).boundingRect();
        QVERIFY(qAbs(smallAll.height() / baseAll.height() - 0.9) < 0.01);
        QVERIFY(qAbs(smallAll.center().y() - baseAll.center().y()) < 0.3);

        PieceSetRecipe narrow = base;
        narrow.aspectRatioPercent = 82;   // 122 % × 0.82 = 書体のままの縦横比
        const QList<QRectF> narrowChars = characterBounds(lettering, label, narrow);
        QCOMPARE(narrowChars.size(), 2);
        QVERIFY(qAbs(narrowChars.at(0).width() / baseChars.at(0).width() - 0.82) < 0.01);
        QVERIFY(qAbs(narrowChars.at(0).height() - baseChars.at(0).height()) < 0.01);

        // 平たくしすぎても駒の幅に収める
        PieceSetRecipe wide = base;
        wide.aspectRatioPercent = PieceSetRecipe::kMaxAspectRatioPercent;
        const QList<QRectF> wideChars = characterBounds(lettering, label, wide);
        QCOMPARE(wideChars.size(), 2);
        QVERIFY(wideChars.at(0).width() > baseChars.at(0).width());
        QVERIFY(wideChars.at(0).width() < 24.0);
        QVERIFY(wideChars.at(1).width() < 28.0);

        // 間隔を広げると、文字の領域はそのままで字が小さくなる
        PieceSetRecipe spaced = base;
        spaced.twoCharSpacingPercent = 24;
        const QList<QRectF> spacedChars = characterBounds(lettering, label, spaced);
        QCOMPARE(spacedChars.size(), 2);
        QVERIFY(spacedChars.at(1).top() - spacedChars.at(0).bottom()
                > baseChars.at(1).top() - baseChars.at(0).bottom() + 1.0);
        QVERIFY(spacedChars.at(0).height() < baseChars.at(0).height());
        QVERIFY(qAbs(lettering.path(label, spaced).boundingRect().height() - baseAll.height()) < 0.8);

        PieceSetRecipe raised = base;
        raised.verticalOffsetPercent = -3;
        const QRectF raisedAll = lettering.path(label, raised).boundingRect();
        QVERIFY(qAbs((baseAll.top() - raisedAll.top()) - 0.84) < 0.01);
        QVERIFY(qAbs(raisedAll.height() - baseAll.height()) < 0.01);

        // 3文字・4文字も同じ領域に組む
        for (const QString& longer : {QStringLiteral("成銀将"), QStringLiteral("王将玉将")}) {
            const QRectF all = lettering.path(longer, base).boundingRect();
            QVERIFY2(all.height() > 29.0 && all.height() < 35.0, qPrintable(longer));
            QVERIFY2(all.top() > 6.9 && all.bottom() < 42.3, qPrintable(longer));
        }
    }

    /// 1文字の配置は書体によらず以前のまま: 字形の外接矩形を中央の枠（25.2×24.75）に収める
    void singleCharacterKeepsTheOriginalLayout()
    {
        PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
        const PieceLettering lettering(PieceBundledFont::rawFont());
        const QRectF box(22.0 * 0.45, 27.0 * 0.45, 56.0 * 0.45, 55.0 * 0.45);
        for (const QString& label : {QStringLiteral("歩"), QStringLiteral("と"), QStringLiteral("全"),
                                     QStringLiteral("龍"), QStringLiteral("竜")}) {
            const QRectF bounds = lettering.path(label, recipe).boundingRect();
            QVERIFY2(qAbs(bounds.center().x() - box.center().x()) < 0.01, qPrintable(label));
            QVERIFY2(qAbs(bounds.center().y() - box.center().y()) < 0.01, qPrintable(label));
            // 幅か高さのどちらかが枠いっぱいで、もう片方は枠の中
            QVERIFY2(bounds.width() < box.width() + 0.01 && bounds.height() < box.height() + 0.01, qPrintable(label));
            QVERIFY2(qAbs(bounds.width() - box.width()) < 0.01 || qAbs(bounds.height() - box.height()) < 0.01,
                     qPrintable(label));
        }
        // 角・馬は枠を左へ 0.9 寄せる
        for (const QString& label : {QStringLiteral("角"), QStringLiteral("馬")}) {
            const QRectF bounds = lettering.path(label, recipe).boundingRect();
            QVERIFY2(qAbs(bounds.center().x() - (box.center().x() - 0.9)) < 0.01, qPrintable(label));
        }
        // 空白だけ・字形の無い字はパスを作らない
        QVERIFY(lettering.path(QStringLiteral("  "), recipe).isEmpty());
        QVERIFY(lettering.path(QString(QChar(0xE001)), recipe).isEmpty());
        QCOMPARE(PieceLettering::characters(QStringLiteral(" 王 将 ")), (QStringList{QStringLiteral("王"), QStringLiteral("将")}));
    }

    /// 駒の字を持たない書体（欧文だけのフォントファイル）でも、書く字から大きさを決めて組める
    void fontsWithoutPieceCharactersStillStack()
    {
#ifdef Q_OS_WIN
        QSKIP("looks for a Latin-only font file under /usr/share/fonts");
#else
        // 欧文の字形はあるが駒の字は無いフォントファイルを1つ探す
        PieceSetRecipe recipe = PieceSetRecipe::defaultRecipe();
        recipe.fontSource = FontSource::File;
        recipe.labels.fill(QStringLiteral("KG"));
        QDirIterator it(QStringLiteral("/usr/share/fonts"), {QStringLiteral("*.ttf"), QStringLiteral("*.otf")},
                        QDir::Files, QDirIterator::Subdirectories);
        bool found = false;
        for (int tried = 0; it.hasNext() && tried < 200 && !found; ++tried) {
            const QFileInfo info(it.next());
            if (info.isSymLink() || info.size() <= 0 || info.size() > 4 * 1024 * 1024) continue;
            const QRawFont font(info.filePath(), 1000.0);
            if (!font.isValid()) continue;
            const PieceLettering probe(font);
            if (!probe.hasGlyph(QStringLiteral("K")) || !probe.hasGlyph(QStringLiteral("G"))
                || probe.hasGlyph(QStringLiteral("歩"))) {
                continue;
            }
            recipe.fontFilePath = info.filePath();
            const QRectF all = probe.path(QStringLiteral("KG"), recipe).boundingRect();
            QVERIFY2(all.height() > 25.0 && all.height() < 35.0, qPrintable(info.filePath()));
            QVERIFY2(all.top() > 6.9 && all.bottom() < 42.3, qPrintable(info.filePath()));
            QVERIFY2(qAbs(all.center().x() - 22.6) < 2.0, qPrintable(info.filePath()));
            found = true;
        }
        if (!found) QSKIP("no Latin-only font file under /usr/share/fonts");
        const auto check = PieceSetGenerator::checkFontAndLabels(recipe);
        QVERIFY2(check.canGenerate(), qPrintable(check.errorMessage));
#endif
    }

    /// 肉付けは文字と同じ色の線で、SVG とプレビューの両方に出る。0 なら線を書かない
    void thickeningStrokesTheLettering()
    {
        PieceSetRecipe recipe = kaishoRecipe();
        QCOMPARE(PieceLettering::thickeningWidth(recipe), 0.165);
        const int king = PieceSetRecipe::indexOfPieceId(QStringLiteral("ou"));

        QString error;
        const QByteArray thick = PieceSetGenerator::generateSvg(recipe, king, false, &error);
        QVERIFY2(!thick.isEmpty(), qPrintable(error));
        QVERIFY(thick.contains("fill-rule=\"nonzero\" stroke=\"#252017\" stroke-width=\"0.165\" "
                               "stroke-linejoin=\"round\" stroke-linecap=\"round\""));
        const QImage thickImage =
            PieceSetGenerator::renderPreviewSet(recipe, 200).sente[static_cast<std::size_t>(king)].pixmap(200).toImage();

        recipe.thickening = 0;
        QCOMPARE(PieceLettering::thickeningWidth(recipe), 0.0);
        const QByteArray plain = PieceSetGenerator::generateSvg(recipe, king, false, &error);
        QVERIFY2(!plain.isEmpty(), qPrintable(error));
        QVERIFY(!plain.contains("stroke-linejoin"));
        const QImage plainImage =
            PieceSetGenerator::renderPreviewSet(recipe, 200).sente[static_cast<std::size_t>(king)].pixmap(200).toImage();

        const int thickInk = inkPixels(thickImage, recipe.inkColor);
        const int plainInk = inkPixels(plainImage, recipe.inkColor);
        QVERIFY(plainInk > 1500);
        QVERIFY2(thickInk > plainInk * 1.08, qPrintable(QStringLiteral("%1 vs %2").arg(thickInk).arg(plainInk)));

        // 範囲の外の値は端に寄せる
        recipe.thickening = 50;
        QCOMPARE(PieceLettering::thickeningWidth(recipe), 0.55);
        recipe.thickening = -3;
        QCOMPARE(PieceLettering::thickeningWidth(recipe), 0.0);
    }

    /// 同梱の楷書体の2文字駒を保存でき、保存した SVG は書体なしで描ける
    void kaishoPackSavesAndRenders()
    {
        QTemporaryDir customRoot;
        QVERIFY(customRoot.isValid());
        const QString originalCustom = PieceStyleCatalog::customPiecesDirectory();
        auto restore = qScopeGuard([&originalCustom]() {
            PieceStyleCatalog::setCustomPiecesDirectoryOverride(originalCustom);
        });
        PieceStyleCatalog::setCustomPiecesDirectoryOverride(customRoot.path());

        PieceSetRecipe recipe = kaishoRecipe();
        recipe.name = QStringLiteral("Kaisho TwoChar");
        const auto check = PieceSetGenerator::checkFontAndLabels(recipe);
        QVERIFY2(check.canGenerate(), qPrintable(check.errorMessage));

        QString error;
        const QString styleId = PieceSetGenerator::savePack(recipe, QString(), &error);
        QVERIFY2(!styleId.isEmpty(), qPrintable(error));
        const QString packDir = QDir(customRoot.path()).filePath(CustomPiecePack::extractPackId(styleId));
        const auto validation = CustomPiecePack::validateDirectory(packDir, true);
        QVERIFY2(validation.valid,
                 qPrintable(validation.errors.isEmpty() ? QString() : validation.errors.first().message));

        // 保存した SVG は 2 MiB の上限よりずっと小さく、文字が描かれる
        QFile svg(QDir(packDir).filePath(QStringLiteral("sente_ou.svg")));
        QVERIFY(svg.open(QIODevice::ReadOnly));
        QVERIFY(svg.size() < 64 * 1024);
        const QImage image = QIcon(svg.fileName()).pixmap(180).toImage();
        QVERIFY(inkPixels(image, recipe.inkColor) > 1500);

        const auto loaded = PieceSetGenerator::loadRecipeFromPack(styleId, &error);
        QVERIFY2(loaded.has_value(), qPrintable(error));
        QCOMPARE(loaded->fontSource, FontSource::Bundled);
        QCOMPARE(loaded->thickening, PieceSetRecipe::kBundledFontThickening);
    }
};

QTEST_MAIN(TestPieceLettering)
#include "tst_piece_lettering.moc"
