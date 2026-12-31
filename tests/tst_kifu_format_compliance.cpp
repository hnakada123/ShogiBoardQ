/// @file tst_kifu_format_compliance.cpp
/// @brief 公開仕様の局面・終局・コメントを読み込み、他形式への保存後も保持する。

#include <QtTest>
#include <QStringEncoder>
#include "shogiposition.h"
#include "csaformatter.h"
#include "csalexer.h"
#include "handicaps.h"
#include "kiflinebuilder.h"

#include "kifuconversionservice.h"
#include "kifuloadparser.h"
#include "kifubranchtree.h"
#include "kifubranchtreebuilder.h"
#include "kifubranchnode.h"
#include "bodtextgenerator.h"
#include "parsecommon.h"
#include "csatosfenconverter.h"
#include "jkftosfenconverter.h"
#include "kiftextparser.h"
#include "usencodec.h"
#include "usentosfenconverter.h"
#include "usitosfenconverter.h"
#include "sfenutils.h"

using Format = KifuFormat;

class TestKifuFormatCompliance : public QObject
{
    Q_OBJECT

    static KifuConversionService::Result convert(const QString& text, Format output,
                                                  std::optional<KifuFormat> input = std::nullopt)
    {
        KifuConversionService::Request request;
        request.text = text;
        request.inputFormat = input;
        request.outputFormat = output;
        return KifuConversionService::convert(request);
    }

    /// 本譜の最後の行の表記（終局の行があればその表記。行がなければ空）
    static QString lastText(const KifuConversionService::Result& result)
    {
        const QList<RecordEntry>& entries = result.mainline.entries;
        return entries.isEmpty() ? QString() : entries.last().displayText;
    }

private slots:
    void ki2GoldRetreat_data()
    {
        QTest::addColumn<QString>("piece");
        QTest::addColumn<bool>("black");
        for (const auto* piece : {"G", "+P", "+L", "+N", "+S"}) {
            QTest::newRow(qPrintable(QString::fromLatin1(piece) + "-black")) << QString::fromLatin1(piece) << true;
            QTest::newRow(qPrintable(QString::fromLatin1(piece) + "-white")) << QString::fromLatin1(piece).toLower() << false;
        }
    }

    void ki2GoldRetreat()
    {
        QFETCH(QString, piece);
        QFETCH(bool, black);
        const QString sfen = QStringLiteral("4k4/9/9/9/4") + piece + QStringLiteral("4/9/9/9/4K4 ")
            + (black ? QStringLiteral("b") : QStringLiteral("w")) + QStringLiteral(" - 1");
        const QString move = black ? QStringLiteral("5e5f") : QStringLiteral("5e5d");
        const auto saved = convert(QStringLiteral("position sfen %1 moves %2").arg(sfen, move), Format::Ki2);
        QVERIFY2(saved.ok, qPrintable(saved.failure.message));
        const auto reread = convert(saved.lines.join(QLatin1Char('\n')), Format::Usi);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        QCOMPARE(reread.usiMoves, QStringList{move});
    }

    void ki2DirectionalNotation()
    {
        // 日本将棋連盟の「竜は動作を優先」の例（２三竜・５二竜→４三）。
        const QString sfen = QStringLiteral("4k4/4+R4/7+R1/9/9/9/9/9/4K4 b - 1");
        const auto saved = convert(QStringLiteral("position sfen %1 moves 2c4c").arg(sfen), Format::Ki2);
        QVERIFY2(saved.ok, qPrintable(saved.failure.message));
        QVERIFY(saved.lines.join(QLatin1Char('\n')).contains(QStringLiteral("４三龍寄")));
        const auto resaved = convert(saved.lines.join(QLatin1Char('\n')), Format::Ki2);
        QVERIFY2(resaved.ok, qPrintable(resaved.failure.message));
        QVERIFY(!resaved.lines.join(QLatin1Char('\n')).contains(QStringLiteral("寄寄")));
        QCOMPARE(resaved.usiMoves, QStringList{QStringLiteral("2c4c")});
    }

    /// 修飾語・打・成・不成は日本将棋連盟の棋譜の表記方法に合わせ、読み込むと同じ手に戻る
    void ki2ModifierNotation_data()
    {
        QTest::addColumn<QString>("sfen");
        QTest::addColumn<QString>("usi");
        QTest::addColumn<QString>("ki2");
        const auto add = [](const char* name, const char* sfen, const char* usi, const QString& ki2) {
            QTest::newRow(name) << QString::fromLatin1(sfen) << QString::fromLatin1(usi) << ki2;
        };
        // 図「上・寄・引」：動作で区別できれば動作を書く
        add("action-A-up", "8k/2G6/G8/9/9/9/9/9/4K4 b - 1", "9c8b", QStringLiteral("▲８二金上"));
        add("action-A-side", "8k/2G6/G8/9/9/9/9/9/4K4 b - 1", "7b8b", QStringLiteral("▲８二金寄"));
        add("action-B-up", "6G1k/9/5G3/9/9/9/9/9/4K4 b - 1", "4c3b", QStringLiteral("▲３二金上"));
        add("action-B-back", "6G1k/9/5G3/9/9/9/9/9/4K4 b - 1", "3a3b", QStringLiteral("▲３二金引"));
        add("action-C-up", "8k/9/9/9/5G3/4G4/9/9/4K4 b - 1", "5f5e", QStringLiteral("▲５五金上"));
        add("action-C-side", "8k/9/9/9/5G3/4G4/9/9/4K4 b - 1", "4e5e", QStringLiteral("▲５五金寄"));
        add("action-D-up", "8k/9/9/9/9/9/2S6/9/1S2K4 b - 1", "8i8h", QStringLiteral("▲８八銀上"));
        add("action-D-back", "8k/9/9/9/9/9/2S6/9/1S2K4 b - 1", "7g8h", QStringLiteral("▲８八銀引"));
        add("action-E-up", "8k/9/9/9/9/9/7S1/9/4KS3 b - 1", "4i3h", QStringLiteral("▲３八銀上"));
        add("action-E-back", "8k/9/9/9/9/9/7S1/9/4KS3 b - 1", "2g3h", QStringLiteral("▲３八銀引"));
        // 図「右・左1」：動作が同じなら位置。金・銀が真っ直ぐ1段上がるときは「直」
        add("side-A-left", "8k/G1G6/9/9/9/9/9/9/4K4 b - 1", "9b8a", QStringLiteral("▲８一金左"));
        add("side-A-right", "8k/G1G6/9/9/9/9/9/9/4K4 b - 1", "7b8a", QStringLiteral("▲８一金右"));
        add("side-B-left", "k8/6G1G/9/9/9/9/9/9/4K4 b - 1", "3b2b", QStringLiteral("▲２二金左"));
        add("side-B-right", "k8/6G1G/9/9/9/9/9/9/4K4 b - 1", "1b2b", QStringLiteral("▲２二金右"));
        add("side-C-left", "8k/9/9/9/3S1S3/9/9/9/4K4 b - 1", "6e5f", QStringLiteral("▲５六銀左"));
        add("side-C-right", "8k/9/9/9/3S1S3/9/9/9/4K4 b - 1", "4e5f", QStringLiteral("▲５六銀右"));
        add("side-D-left", "8k/9/9/9/9/9/9/9/1GG1K4 b - 1", "8i7h", QStringLiteral("▲７八金左"));
        add("side-D-straight", "8k/9/9/9/9/9/9/9/1GG1K4 b - 1", "7i7h", QStringLiteral("▲７八金直"));
        add("side-E-straight", "8k/9/9/9/9/9/9/9/4K1SS1 b - 1", "3i3h", QStringLiteral("▲３八銀直"));
        add("side-E-right", "8k/9/9/9/9/9/9/9/4K1SS1 b - 1", "2i3h", QStringLiteral("▲３八銀右"));
        // 図「右・左2」：3枚以上。1字で区別できなければ位置・動作の2字
        add("three-A-left", "8k/9/3GGG3/9/9/9/9/9/4K4 b - 1", "6c5b", QStringLiteral("▲５二金左"));
        add("three-A-straight", "8k/9/3GGG3/9/9/9/9/9/4K4 b - 1", "5c5b", QStringLiteral("▲５二金直"));
        add("three-A-right", "8k/9/3GGG3/9/9/9/9/9/4K4 b - 1", "4c5b", QStringLiteral("▲５二金右"));
        const char* tokins = "8k/9/9/9/9/9/1+P7/+P8/+P+P+P1K4 b - 1";
        add("three-B-right", tokins, "7i8h", QStringLiteral("▲８八と右"));
        add("three-B-straight", tokins, "8i8h", QStringLiteral("▲８八と直"));
        add("three-B-left-up", tokins, "9i8h", QStringLiteral("▲８八と左上"));
        add("three-B-side", tokins, "9h8h", QStringLiteral("▲８八と寄"));
        add("three-B-back", tokins, "8g8h", QStringLiteral("▲８八と引"));
        const char* silvers = "8k/9/9/9/9/9/6S1S/9/4K1SS1 b - 1";
        add("three-C-straight", silvers, "2i2h", QStringLiteral("▲２八銀直"));
        add("three-C-right", silvers, "1g2h", QStringLiteral("▲２八銀右"));
        add("three-C-left-up", silvers, "3i2h", QStringLiteral("▲２八銀左上"));
        add("three-C-left-back", silvers, "3g2h", QStringLiteral("▲２八銀左引"));
        // 図「竜」：動作を優先し、「直」は使わず右・左
        add("dragon-A-back", "+R8/9/9/1+R7/9/9/9/9/4K3k b - 1", "9a8b", QStringLiteral("▲８二龍引"));
        add("dragon-A-up", "+R8/9/9/1+R7/9/9/9/9/4K3k b - 1", "8d8b", QStringLiteral("▲８二龍上"));
        add("dragon-B-side", "8k/4+R4/7+R1/9/9/9/9/9/4K4 b - 1", "2c4c", QStringLiteral("▲４三龍寄"));
        add("dragon-B-back", "8k/4+R4/7+R1/9/9/9/9/9/4K4 b - 1", "5b4c", QStringLiteral("▲４三龍引"));
        add("dragon-C-left", "k8/9/9/9/4+R3+R/9/9/9/4K4 b - 1", "5e3e", QStringLiteral("▲３五龍左"));
        add("dragon-C-right", "k8/9/9/9/4+R3+R/9/9/9/4K4 b - 1", "1e3e", QStringLiteral("▲３五龍右"));
        add("dragon-D-left", "8k/9/9/9/9/9/9/9/+R+R2K4 b - 1", "9i8h", QStringLiteral("▲８八龍左"));
        add("dragon-D-right", "8k/9/9/9/9/9/9/9/+R+R2K4 b - 1", "8i8h", QStringLiteral("▲８八龍右"));
        add("dragon-E-left", "k8/9/9/9/9/9/9/7+R1/4K3+R b - 1", "2h1g", QStringLiteral("▲１七龍左"));
        add("dragon-E-right", "k8/9/9/9/9/9/9/7+R1/4K3+R b - 1", "1i1g", QStringLiteral("▲１七龍右"));
        // 図「馬」
        add("horse-A-left", "+B+B6k/9/9/9/9/9/9/9/4K4 b - 1", "9a8b", QStringLiteral("▲８二馬左"));
        add("horse-A-right", "+B+B6k/9/9/9/9/9/9/9/4K4 b - 1", "8a8b", QStringLiteral("▲８二馬右"));
        add("horse-B-side", "8k/9/3+B5/9/+B8/9/9/9/4K4 b - 1", "9e8e", QStringLiteral("▲８五馬寄"));
        add("horse-B-back", "8k/9/3+B5/9/+B8/9/9/9/4K4 b - 1", "6c8e", QStringLiteral("▲８五馬引"));
        add("horse-C-back", "k7+B/9/9/6+B2/9/9/9/9/4K4 b - 1", "1a1b", QStringLiteral("▲１二馬引"));
        add("horse-C-up", "k7+B/9/9/6+B2/9/9/9/9/4K4 b - 1", "3d1b", QStringLiteral("▲１二馬上"));
        add("horse-D-left", "8k/9/9/9/9/9/9/9/+B3+B3K b - 1", "9i7g", QStringLiteral("▲７七馬左"));
        add("horse-D-right", "8k/9/9/9/9/9/9/9/+B3+B3K b - 1", "5i7g", QStringLiteral("▲７七馬右"));
        add("horse-E-left", "8k/9/9/9/9/9/5+B3/8+B/4K4 b - 1", "4g2i", QStringLiteral("▲２九馬左"));
        add("horse-E-right", "8k/9/9/9/9/9/5+B3/8+B/4K4 b - 1", "1h2i", QStringLiteral("▲２九馬右"));
        // 後手は後手から見た右・左・上・引
        add("white-left", "4k4/9/9/9/9/9/3ggg3/9/K8 w - 1", "4g5h", QStringLiteral("△５八金左"));
        add("white-straight", "4k4/9/9/9/9/9/3ggg3/9/K8 w - 1", "5g5h", QStringLiteral("△５八金直"));
        add("white-right", "4k4/9/9/9/9/9/3ggg3/9/K8 w - 1", "6g5h", QStringLiteral("△５八金右"));
        add("white-knight-left", "1k3n1n1/9/9/9/9/9/9/9/4K4 w - 1", "2a3c", QStringLiteral("△３三桂左"));
        add("white-knight-right", "1k3n1n1/9/9/9/9/9/9/9/4K4 w - 1", "4a3c", QStringLiteral("△３三桂右"));
        // 桂は直を使わず右・左
        add("knight-left", "8k/9/9/9/9/9/9/9/N1N1K4 b - 1", "9i8g", QStringLiteral("▲８七桂左"));
        add("knight-right", "8k/9/9/9/9/9/9/9/N1N1K4 b - 1", "7i8g", QStringLiteral("▲８七桂右"));
        // 成・不成は成れる手だけに書き、修飾語の後に置く
        add("promote-with-modifier", "k8/9/9/S1S6/9/9/9/9/4K4 b - 1", "9d8c+", QStringLiteral("▲８三銀左成"));
        add("not-promote-with-modifier", "k8/9/9/S1S6/9/9/9/9/4K4 b - 1", "7d8c", QStringLiteral("▲８三銀右不成"));
        add("not-promote", "8k/9/9/4S4/9/9/9/9/4K4 b - 1", "5d5c", QStringLiteral("▲５三銀不成"));
        add("no-promotion-outside-zone", "8k/9/9/9/4S4/9/9/9/4K4 b - 1", "5e5d", QStringLiteral("▲５四銀"));
        // 書き出しでは、ピンを判定しない読み手でも移動元・駒打ちが一意になる。
        add("pinned-keeps-modifier", "4r3k/9/9/9/9/9/9/4G1G2/4K4 b G 1", "3h4g", QStringLiteral("▲４七金右"));
        add("drop-needs-marker", "4r3k/9/9/9/9/9/9/4G1G2/4K4 b G 1", "G*4g", QStringLiteral("▲４七金打"));
        add("pinned-keeps-drop-marker", "4r3k/9/9/9/9/9/9/4G1G2/4K4 b G 1", "G*6g", QStringLiteral("▲６七金打"));
        add("pinned-along-the-pin", "4r3k/9/9/9/9/9/9/4G1G2/4K4 b G 1", "5h5g", QStringLiteral("▲５七金"));
        // 反則手（二歩・王手放置）も書き、駒の動きだけで読み戻す
        add("illegal-double-pawn", "4k4/9/9/9/9/9/4P4/9/4K4 b P 1", "P*5e", QStringLiteral("▲５五歩"));
        add("illegal-double-pawn-marker", "4k4/9/9/9/9/4P4/9/9/4K4 b P 1", "P*5e", QStringLiteral("▲５五歩打"));
        add("illegal-king-in-check", "4k4/9/9/9/4r4/9/9/9/4K3G b - 1", "1i1h", QStringLiteral("▲１八金"));
        add("illegal-missing-hand", "4k4/9/9/9/9/9/9/9/4K4 b - 1", "P*5e", QStringLiteral("▲５五歩打"));
        add("illegal-blocked-bishop", "4k4/9/9/9/9/9/2P6/1B7/4K4 b - 1", "8h5e", QStringLiteral("▲５五角(88)"));
    }

    void ki2ModifierNotation()
    {
        QFETCH(QString, sfen);
        QFETCH(QString, usi);
        QFETCH(QString, ki2);
        const auto saved = convert(QStringLiteral("position sfen %1 moves %2").arg(sfen, usi), Format::Ki2);
        QVERIFY2(saved.ok, qPrintable(saved.failure.message));
        QVERIFY2(saved.lines.contains(ki2), qPrintable(saved.lines.join(QLatin1Char('\n'))));
        const auto reread = convert(saved.lines.join(QLatin1Char('\n')), Format::Usi, Format::Ki2);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        QCOMPARE(reread.usiMoves, QStringList{usi});
    }

    /// 「同」は直前の手と同じマスへの手。変化の最初の手でも分岐する前の手を見る
    void ki2SameSquareRoundTrip()
    {
        const QString kif = QStringLiteral(
            "手合割：平手\n"
            "手数----指手---------消費時間--\n"
            "   1 ７六歩(77)\n   2 ３四歩(33)\n   3 ２二角成(88)+\n   4 同　銀(31)\n"
            "\n変化：3手\n   3 ２二角不成(88)\n   4 同　飛(82)\n");
        const auto saved = convert(kif, Format::Ki2, Format::Kif);
        QVERIFY2(saved.ok, qPrintable(saved.failure.message));
        const QString text = saved.lines.join(QLatin1Char('\n'));
        QVERIFY2(text.contains(QStringLiteral("▲２二角成    △同　銀")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("▲２二角不成    △同　飛")), qPrintable(text));
        const auto reread = convert(text, Format::Kif, Format::Ki2);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        QCOMPARE(reread.usiMoves, QStringList({"7g7f", "3c3d", "8h2b+", "3a2b"}));
        const QString rereadKif = reread.lines.join(QLatin1Char('\n'));
        QVERIFY2(rereadKif.contains(QStringLiteral("２二角(88)")), qPrintable(rereadKif));
        QVERIFY2(!rereadKif.contains(QStringLiteral("不成")), qPrintable(rereadKif));
        QVERIFY2(rereadKif.contains(QStringLiteral("同　飛(82)")), qPrintable(rereadKif));
        const auto reloaded = KifuLoadParser::parseText(rereadKif);
        QVERIFY(reloaded.success);
        QVERIFY(reloaded.warning.isEmpty());
        QCOMPARE(reloaded.record.variations.size(), 1);
        QCOMPARE(reloaded.record.variations.first().line.usiMoves(),
                 (QStringList{QStringLiteral("8h2b"), QStringLiteral("8b2b")}));
    }

    void ki2PieceSymbolsAreDetected()
    {
        const auto loaded = KifuLoadParser::parseText(QStringLiteral("☗７六歩 ☖３四歩\n"));
        QVERIFY2(loaded.success, qPrintable(loaded.error));
        QCOMPARE(loaded.record.mainline.usiMoves(), QStringList({QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
    }

    void csaHeaderRoundTrip()
    {
        const QString text = QStringLiteral("V3.0\n$TIME:900+0+5\n$TIME+:450+0+5\n$TIME-:900+0+5\n"
            "$JISHOGI:27\n$NOTE:first\\nsecond\\\\path\nPI\n+\n");
        const auto saved = convert(text, Format::Csa);
        QVERIFY2(saved.ok, qPrintable(saved.failure.message));
        for (const auto& field : {QStringLiteral("$TIME:900+0+5"), QStringLiteral("$TIME+:450+0+5"),
                                  QStringLiteral("$TIME-:900+0+5"), QStringLiteral("$JISHOGI:27"),
                                  QStringLiteral("$NOTE:first\\nsecond\\\\path")}) {
            QVERIFY2(saved.lines.contains(field), qPrintable(field));
        }
    }

    void csaMillisecondTimesRoundTrip()
    {
        const auto saved = convert(QStringLiteral("V3.0\nPI\n+\n+7776FU,T1.125\n-3334FU,T62.500\n%TORYO,T0.250\n"), Format::Csa);
        QVERIFY2(saved.ok, qPrintable(saved.failure.message));
        QVERIFY(saved.lines.contains(QStringLiteral("T1.125")));
        QVERIFY(saved.lines.contains(QStringLiteral("T62.500")));
        QVERIFY(saved.lines.contains(QStringLiteral("T0.250")));
        const auto reread = convert(saved.lines.join(QLatin1Char('\n')), Format::Csa);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        QVERIFY(reread.mainline.endsWithTerminal());
        QCOMPARE(reread.mainline.entries.last().time.toText(), QStringLiteral("00:00.250/00:00:01.375"));
        const auto kif = convert(saved.lines.join(QLatin1Char('\n')), Format::Kif);
        QVERIFY(kif.lines.join(QLatin1Char('\n')).contains(QStringLiteral("1:02/00:01:02")));
    }

    void csaV3TerminalRoundTrip_data()
    {
        QTest::addColumn<QString>("code");
        for (const auto* code : {"MAX_MOVES", "HIKIWAKE", "ERROR"})
            QTest::newRow(code) << QString::fromLatin1(code);
    }

    void csaV3TerminalRoundTrip()
    {
        QFETCH(QString, code);
        const auto result = convert(QStringLiteral("V3.0\nPI\n+\n+7776FU\n%") + code, Format::Csa);
        QVERIFY2(result.ok, qPrintable(result.failure.message));
        QVERIFY(result.lines.contains(QLatin1Char('%') + code));
        const auto loaded = KifuLoadParser::parseText(result.lines.join(QLatin1Char('\n')));
        QVERIFY2(loaded.success, qPrintable(loaded.error));
        // 棋譜の正本（分岐ツリー）では、終局行は直前の局面を持つ終局ノードになる
        KifuBranchTree tree;
        KifuBranchTreeBuilder::buildFromKifParseResult(&tree, loaded.record);
        const QList<KifuBranchNode*> mainLine = tree.mainLine();
        QCOMPARE(mainLine.size(), 3);
        QVERIFY(mainLine.last()->isTerminal());
        QCOMPARE(mainLine.last()->sfen(), mainLine.at(1)->sfen());
    }

    void noMateIsNotCheckmate()
    {
        QString terminal;
        QCOMPARE(TerminalTypes::findWord(u"▲不詰", &terminal), TerminalType::NoCheckmate);
        QCOMPARE(terminal, QStringLiteral("不詰"));
    }

    void csaIllegalActionWinner_data()
    {
        QTest::addColumn<QString>("code");
        QTest::addColumn<QString>("label");
        QTest::newRow("side-to-move-loses") << QStringLiteral("-ILLEGAL_ACTION") << QStringLiteral("△反則負け");
        QTest::newRow("other-side-loses") << QStringLiteral("+ILLEGAL_ACTION") << QStringLiteral("△反則勝ち");
    }

    void csaIllegalActionWinner()
    {
        QFETCH(QString, code);
        QFETCH(QString, label);
        const QString text = QStringLiteral("V2.2\nPI\n+\n+7776FU\n%") + code;
        for (const Format fmt : {Format::Csa, Format::Jkf, Format::Usi}) {
            const auto saved = convert(text, fmt);
            QVERIFY2(saved.ok, qPrintable(saved.failure.message));
            QCOMPARE(lastText(saved), label);
            const auto reread = convert(saved.lines.join(QLatin1Char('\n')), Format::Kif);
            QVERIFY2(reread.ok, qPrintable(reread.failure.message));
            QCOMPARE(lastText(reread), label);
        }
    }

    /// KI2 の結果行が手番でない側を名指しした終局は、勝敗を変えずに手番側の行にする。どの形式に書いて読み直しても
    /// 勝敗が変わらない（監査 2026-11-01 F3。USEN は反則の終局を書かないので除く）
    void ki2NamedEndingKeepsTheWinner_data()
    {
        QTest::addColumn<QString>("resultLine");
        QTest::addColumn<QString>("label");
        QTest::addColumn<int>("winner");
        // 3手目の後は後手番
        QTest::newRow("先手の反則負け") << QStringLiteral("まで3手で先手の反則負け") << QStringLiteral("△反則勝ち")
                                         << int(Turn::White);
        QTest::newRow("先手の反則勝ち") << QStringLiteral("まで3手で先手の反則勝ち") << QStringLiteral("△反則負け")
                                         << int(Turn::Black);
    }

    void ki2NamedEndingKeepsTheWinner()
    {
        QFETCH(QString, resultLine);
        QFETCH(QString, label);
        QFETCH(int, winner);
        const QString text = QStringLiteral("手合割：平手\n▲７六歩 △３四歩 ▲２六歩\n") + resultLine + QStringLiteral("\n");
        for (const Format fmt : {Format::Kif, Format::Ki2, Format::Csa, Format::Jkf, Format::Usi}) {
            const auto saved = convert(text, fmt, Format::Ki2);
            QVERIFY2(saved.ok, qPrintable(saved.failure.message));
            QVERIFY2(saved.warnings.isEmpty(), qPrintable(saved.warnings.join(QLatin1Char('\n'))));
            QCOMPARE(lastText(saved), label);
            const auto reread = convert(saved.lines.join(QLatin1Char('\n')), Format::Kif, fmt);
            QVERIFY2(reread.ok, qPrintable(reread.failure.message));
            QVERIFY(reread.mainline.endsWithTerminal());
            QCOMPARE(lastText(reread), label);
            QCOMPARE(int(reread.mainline.terminal()->winner().value_or(Turn::Black)), winner);
            // KIF の結果行も、手数の行と同じ勝敗を書く
            if (fmt == Format::Kif) {
                const QString written = saved.lines.join(QLatin1Char('\n'));
                QVERIFY2(written.contains(QStringLiteral("4 ") + label.mid(1)), qPrintable(written));
                QVERIFY2(written.contains(QStringLiteral("まで3手で後手の") + label.mid(1)), qPrintable(written));
            }
        }
    }

    /// 手番でない側の投了・入玉宣言勝ちなど、手番側の行にできない KI2 の結果行は、名指しのまま読んで警告する
    void ki2NamedEndingThatCannotBeAlignedWarns()
    {
        const auto result = convert(QStringLiteral("手合割：平手\n▲７六歩 △３四歩 ▲２六歩\nまで3手で後手の勝ち\n"),
                                    Format::Ki2, Format::Ki2);
        QVERIFY2(result.ok, qPrintable(result.failure.message));
        QCOMPARE(lastText(result), QStringLiteral("▲投了"));
        QVERIFY2(result.warnings.join(QLatin1Char('\n')).contains(QStringLiteral("side not to move")),
                 qPrintable(result.warnings.join(QLatin1Char('\n'))));
        QVERIFY(result.lines.contains(QStringLiteral("まで3手で後手の勝ち")));
    }

    void whiteToMoveTerminalRoundTrip()
    {
        const QString sfen = QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 w - 1");
        const QString text = BodTextGenerator::generate(*Position::fromSfen(sfen), 0, {})
            + QStringLiteral("\n手数----指手---------消費時間--\n1 ４一玉(51)\n2 投了\n");
        for (const Format fmt : {Format::Usi, Format::Usen}) {
            const auto saved = convert(text, fmt);
            QVERIFY2(saved.ok, qPrintable(saved.failure.message));
            const auto reread = convert(saved.lines.join(QLatin1Char('\n')), Format::Kif);
            QVERIFY2(reread.ok, qPrintable(reread.failure.message));
            QCOMPARE(lastText(reread), QStringLiteral("▲投了"));
        }
    }

    void csaInitialPosition_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("sfen");
        QTest::addColumn<QStringList>("moves");
        const QString handicap = QStringLiteral("lnsgkgsnl/9/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1");
        QTest::newRow("PI-handicap") << QStringLiteral("V2.2\nPI82HI22KA\n-\n-3334FU\n")
                                   << handicap << QStringList{QStringLiteral("3c3d")};
        QTest::newRow("multi-statement") << QStringLiteral("V2.2\nPI82HI22KA,-,-3334FU,T2\n")
                                       << handicap << QStringList{QStringLiteral("3c3d")};
        QTest::newRow("piece-position") << QStringLiteral("V3.0\nP-51OU\nP+59OU00HI\n+\n+0055HI\n")
                                      << QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b R 1")
                                      << QStringList{QStringLiteral("R*5e")};
        QTest::newRow("no-board") << QStringLiteral("V3.0\n+\n")
                                 << QStringLiteral("9/9/9/9/9/9/9/9/9 b - 1") << QStringList{};
        QTest::newRow("all-in-hand") << QStringLiteral("V3.0\nP+00AL\n+\n")
                                    << QStringLiteral("9/9/9/9/9/9/9/9/9 b 2R2B4G4S4N4L18P 1") << QStringList{};
    }

    void csaInitialPosition()
    {
        QFETCH(QString, text);
        QFETCH(QString, sfen);
        QFETCH(QStringList, moves);
        const auto loaded = KifuLoadParser::parseText(text);
        QVERIFY2(loaded.success, qPrintable(loaded.error));
        QCOMPARE(loaded.startSfen(), sfen);
        QCOMPARE(loaded.record.mainline.startSfen, sfen);
        QCOMPARE(loaded.record.mainline.usiMoves(), moves);
        KifuBranchTree tree;
        KifuBranchTreeBuilder::buildFromKifParseResult(&tree, loaded.record);
        QCOMPARE(tree.root()->sfen(), sfen);
    }

    void csaPromotionSurvivesKifConversion()
    {
        const auto kif = convert(QStringLiteral("V2.2\nPI\n+\n+7776FU\n-3334FU\n+8822UM\n"), Format::Kif);
        QVERIFY2(kif.ok, qPrintable(kif.failure.message));
        QVERIFY(kif.lines.join(QLatin1Char('\n')).contains(QStringLiteral("２二角成(88)")));
        const auto reread = convert(kif.lines.join(QLatin1Char('\n')), Format::Usi);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        QCOMPARE(reread.usiMoves, QStringList({QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("8h2b+")}));
    }

    void csaMultipleGamesAreNotConcatenated()
    {
        const auto result = convert(QStringLiteral("V2.2\nPI\n+\n+7776FU\n%TORYO\n/\nPI\n+\n+2726FU\n%TORYO\n"), Format::Usi);
        QVERIFY2(result.ok, qPrintable(result.failure.message));
        QCOMPARE(result.usiMoves, QStringList{QStringLiteral("7g7f")});
        QVERIFY(!result.warnings.isEmpty());
    }

    void usenPublishedExample_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("count");
        QTest::newRow("published") << QStringLiteral("~0.7ku36e8uc.") << 3;
        QTest::newRow("empty") << QStringLiteral("~0..") << 0;
        QTest::newRow("legacy-without-result-field") << QStringLiteral("~0.7ku36e8uc") << 3;
    }

    void usenPublishedExample()
    {
        QFETCH(QString, text);
        QFETCH(int, count);
        const auto result = convert(text, Format::Usi);
        QVERIFY2(result.ok, qPrintable(result.failure.message));
        QCOMPARE(result.inputFormat, Format::Usen);
        QCOMPARE(result.usiMoves.size(), count);
        // 終局の行は作らない（結果の欄が空でも、欄がなくても）
        QCOMPARE(result.mainline.moveCount(), count);
        QVERIFY(!result.mainline.endsWithTerminal());
    }

    void usenDoesNotInventResignation()
    {
        const auto result = convert(QStringLiteral("position startpos moves 7g7f 3c3d"), Format::Usen);
        QVERIFY2(result.ok, qPrintable(result.failure.message));
        QVERIFY(!result.lines.first().endsWith(QStringLiteral(".r")));
        const auto reread = convert(result.lines.first(), Format::Usi);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        QCOMPARE(reread.mainline.entries.size(), 2);
        QVERIFY(!reread.mainline.endsWithTerminal());
        QCOMPARE(reread.usiMoves, result.usiMoves);
    }

    /// 行内コメントに対局情報の語があっても、指し手の行は読む。コメントはその行の最後の手に付ける（監査 2026-11-01 F6）
    void moveLineWithGameInfoWordInComment_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("moves");
        QTest::addColumn<int>("commentPly");
        QTest::addColumn<QString>("comment");
        const QString kifHead = QStringLiteral("手合割：平手\n手数----指手---------消費時間--\n");
        const QStringList three{QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f")};
        QTest::newRow("kif-figure") << kifHead + QStringLiteral("   1 ７六歩(77)   ( 0:00/00:00:00) *第1図\n"
                                                                "   2 ３四歩(33)   ( 0:00/00:00:00)\n   3 ２六歩(27)\n")
                                    << three << 1 << QStringLiteral("第1図");
        QTest::newRow("kif-side-to-move") << kifHead + QStringLiteral("   1 ７六歩(77) *ここで先手番\n   2 ３四歩(33)\n"
                                                                      "   3 ２六歩(27)\n")
                                          << three << 1 << QStringLiteral("ここで先手番");
        QTest::newRow("kif-place") << kifHead + QStringLiteral("   1 ７六歩(77)\n   2 ３四歩(33) *場所：東京\n   3 ２六歩(27)\n")
                                   << three << 2 << QStringLiteral("場所：東京");
        QTest::newRow("kif-hands") << kifHead + QStringLiteral("   1 ７六歩(77) *先手の持駒はなし\n   2 ３四歩(33)\n"
                                                               "   3 ２六歩(27)\n")
                                   << three << 1 << QStringLiteral("先手の持駒はなし");
        QTest::newRow("ki2-figure") << QStringLiteral("手合割：平手\n▲７六歩    △３四歩 *第1図\n▲２六歩\n")
                                    << three << 2 << QStringLiteral("第1図");
        // コメントの中の手番の印を指し手と読まない
        QTest::newRow("ki2-mark-in-comment") << QStringLiteral("手合割：平手\n▲７六歩 *次は△３四歩\n△８四歩\n")
                                             << QStringList{QStringLiteral("7g7f"), QStringLiteral("8c8d")} << 1
                                             << QStringLiteral("次は△３四歩");
    }

    void moveLineWithGameInfoWordInComment()
    {
        QFETCH(QString, text);
        QFETCH(QStringList, moves);
        QFETCH(int, commentPly);
        QFETCH(QString, comment);
        const auto result = convert(text, Format::Usi);
        QVERIFY2(result.ok, qPrintable(result.failure.message));
        QCOMPARE(result.usiMoves, moves);
        QVERIFY2(result.warnings.isEmpty(), qPrintable(result.warnings.join(QLatin1Char('\n'))));
        QCOMPARE(result.mainline.entries.at(commentPly - 1).comment, comment);
    }

    /// USEN の i は手番側の反則で、反則勝ちの符号は無い。反則負けも反則手を持たないので書かない（監査 2026-11-01 F4・F31）
    void usenDoesNotWriteIllegalTerminals_data()
    {
        QTest::addColumn<QString>("terminal");
        QTest::newRow("illegal-win") << QStringLiteral("反則勝ち");
        QTest::newRow("illegal-loss") << QStringLiteral("反則負け");
    }

    void usenDoesNotWriteIllegalTerminals()
    {
        QFETCH(QString, terminal);
        const auto saved = convert(QStringLiteral("手合割：平手\n1 ７六歩(77)\n2 ３四歩(33)\n3 %1\n").arg(terminal),
                                   Format::Usen);
        QVERIFY2(saved.ok, qPrintable(saved.failure.message));
        QCOMPARE(saved.lines, QStringList{QStringLiteral("~0.7ku2jm.")});
        const auto reread = convert(saved.lines.first(), Format::Kif);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        QCOMPARE(reread.usiMoves, (QStringList{QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
        QVERIFY(!reread.mainline.endsWithTerminal());
    }

    /// 作者の実装が書く反則手つきの i を、形式の判別でも USEN と読み、手番側の反則負けにする。反則手は警告して捨てる
    /// （監査 2026-11-01 F32）。以前の ShogiBoardQ が書いた i だけの欄も読む
    void usenReadsIllegalMoveTerminal_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("warns");
        QTest::newRow("with-illegal-move") << QStringLiteral("~0.7ku2jm.i7bq") << true;
        QTest::newRow("legacy-without-move") << QStringLiteral("~0.7ku2jm.i") << false;
    }

    void usenReadsIllegalMoveTerminal()
    {
        QFETCH(QString, text);
        QFETCH(bool, warns);
        const auto result = convert(text, Format::Kif);
        QVERIFY2(result.ok, qPrintable(result.failure.message));
        QCOMPARE(result.inputFormat, Format::Usen);
        QCOMPARE(result.usiMoves, (QStringList{QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
        QVERIFY(result.mainline.endsWithTerminal());
        QCOMPARE(result.mainline.entries.last().terminal, TerminalType::IllegalLoss);
        QCOMPARE(lastText(result), QStringLiteral("▲反則負け"));
        const QString warnings = result.warnings.join(QLatin1Char('\n'));
        QCOMPARE(warnings.contains(QStringLiteral("USEN: The illegal move 5g5f at move 3 is not kept")), warns);
    }

    /// 終局コードの欄が読めない USEN は、棋譜全体を読めなかったことにする
    void usenRejectsMalformedTerminal_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("message");
        QTest::newRow("unknown-code") << QStringLiteral("~0.7ku2jm.x") << QStringLiteral("Unknown terminal code 'x'");
        QTest::newRow("trailing-after-resign") << QStringLiteral("~0.7ku2jm.r7bq")
                                               << QStringLiteral("Unexpected characters after the terminal code 'r7bq'");
        QTest::newRow("short-illegal-move") << QStringLiteral("~0.7ku2jm.i7b")
                                            << QStringLiteral("The illegal move '7b' could not be decoded");
    }

    void usenRejectsMalformedTerminal()
    {
        QFETCH(QString, text);
        QFETCH(QString, message);
        const auto result = convert(text, Format::Kif);
        QVERIFY(!result.ok);
        QCOMPARE(result.inputFormat, Format::Usen);
        QVERIFY2(result.failure.message.contains(message), qPrintable(result.failure.message));
    }

    /// 指し手も開始局面の指定もない入力は、空の棋譜にせず失敗にする。GUI の読み込みと同じ規則（監査 2026-11-01 F32）。
    /// 開始局面を書いた棋譜は、指し手が無くても読める
    void textWithoutMovesOrStartFails_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<bool>("ok");
        QTest::newRow("plain-text") << QStringLiteral("hello world") << false;
        QTest::newRow("tilde-text") << QStringLiteral("see ~0.7ku later") << false;
        QTest::newRow("players-only") << QStringLiteral("先手：甲\n後手：乙\n") << false;
        QTest::newRow("handicap-only") << QStringLiteral("手合割：香落ち\n") << true;
        QTest::newRow("usen-no-moves") << QStringLiteral("~0..") << true;
    }

    void textWithoutMovesOrStartFails()
    {
        QFETCH(QString, text);
        QFETCH(bool, ok);
        const auto result = convert(text, Format::Usi);
        QCOMPARE(result.ok, ok);
        if (!ok) {
            QCOMPARE(result.failure.kind, ErrorKind::InvalidContent);
            QVERIFY2(result.failure.message.contains(QStringLiteral("指し手を取得できませんでした")),
                     qPrintable(result.failure.message));
        }
    }

    /// 別の形式から来た対局情報のキーが、KIF の指し手・局面図・手合割の行にならない
    void kifHeaderKeysCannotChangeTheRecord()
    {
        const QString jkf = QString::fromUtf8(
            R"json({"header":{"1 ２六歩(27)":"x","手合割":"飛車落ち","先手の持駒":"飛","配置":"y","備考":"ok"},)json"
            R"json("moves":[{},{"move":{"from":{"x":7,"y":7},"to":{"x":7,"y":6},"piece":"FU","color":0}},)json"
            R"json({"move":{"from":{"x":3,"y":3},"to":{"x":3,"y":4},"piece":"FU","color":1}}]})json");
        const auto saved = convert(jkf, Format::Kif, Format::Jkf);
        QVERIFY2(saved.ok, qPrintable(saved.failure.message));
        const QString text = saved.lines.join(QLatin1Char('\n'));
        QVERIFY2(text.contains(QStringLiteral("備考：ok")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("手合割：平手")), qPrintable(text));
        QVERIFY2(!text.contains(QStringLiteral("飛車落ち")), qPrintable(text));
        QVERIFY2(!text.contains(QStringLiteral("２六歩")), qPrintable(text));
        const auto reread = convert(text, Format::Kif, Format::Kif);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        QCOMPARE(reread.usiMoves, QStringList({"7g7f", "3c3d"}));
        const auto loaded = KifuLoadParser::parseText(text);
        QVERIFY2(loaded.success, qPrintable(loaded.error));
        QVERIFY(Handicaps::isHirate(loaded.record.mainline.startSfen));
    }

    /// 手数の上限を超える棋譜は、メモリを使い切る前に読み込みを失敗にする
    void tooManyMovesFailsToLoad()
    {
        const QString usi = QStringLiteral("position startpos moves ")
            + QStringLiteral("5i5h 5a5b 5h5i 5b5a ").repeated(ParseContext::kMaxMoves / 4 + 1);
        const auto loaded = KifuLoadParser::parseText(usi);
        QVERIFY(!loaded.success);
        QVERIFY2(loaded.error.contains(QString::number(ParseContext::kMaxMoves)), qPrintable(loaded.error));
    }

    /// 指した後の局面の文字列は必ず読める（手数の上限で止め、行き所のない段には打たせない）
    void appliedPositionsStayReadable()
    {
        Position droppable = *Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b P 1"));
        QVERIFY(!droppable.apply(*UsiMove::parse(u"P*5a"), Position::DropRule::Lenient));
        Position capped = Position::hirate();
        capped.setMoveNumber(Position::kMaxMoveNumber);
        QVERIFY(capped.apply(*UsiMove::parse(u"7g7f")));
        QCOMPARE(capped.moveNumber(), Position::kMaxMoveNumber);
        QVERIFY(Position::fromSfen(capped.toSfen()).has_value());
    }

    /// 開始日時は、どのソフトの書き方でも CSA の書式にする。読めない値はそのまま書く
    void csaStartTimeFormats_data()
    {
        QTest::addColumn<QString>("value");
        QTest::addColumn<QString>("expected");
        const auto row = [](const char* name, const char16_t* value, const char16_t* expected) {
            QTest::newRow(name) << QString::fromUtf16(value) << QString::fromUtf16(expected);
        };
        row("csa", u"2024/05/05 15:05:40", u"2024/05/05 15:05:40");
        row("csa-date", u"2024/05/05", u"2024/05/05");
        row("csa-minutes", u"2024/5/5 15:05", u"2024/5/5 15:05");
        row("kanji", u"2024年05月05日（日）15時05分40秒", u"2024/05/05 15:05:40");
        row("kanji-one-digit", u"2024年5月5日 9時5分4秒", u"2024/05/05 09:05:04");
        row("kanji-date", u"2024年5月5日", u"2024/05/05");
        row("iso", u"2024-05-05T15:05:40", u"2024/05/05 15:05:40");
        row("iso-date", u"2024-05-05", u"2024/05/05");
        row("dots", u"2024.05.05", u"2024/05/05");
        row("unreadable", u"令和6年春", u"令和6年春");
    }

    void csaStartTimeFormats()
    {
        QFETCH(QString, value);
        QFETCH(QString, expected);
        QCOMPARE(CsaFormatter::convertToCsaDateTime(value), expected);
    }

    /// 既知の書式でない持ち時間を $TIME_LIMIT に書くとき、改行を残さない（別の CSA の行にならない）
    void csaTimeLimitStaysOnOneLine()
    {
        const QStringList lines = CsaFormatter::convertToCsaTimeLines(QStringLiteral("x\nP1 * \r+2726FU"));
        QCOMPARE(lines.size(), 1);
        QVERIFY(lines.first().startsWith(QStringLiteral("$TIME_LIMIT:")));
        QVERIFY(!lines.first().contains(QLatin1Char('\n')));
        QVERIFY(!lines.first().contains(QLatin1Char('\r')));
    }

    /// CSA V2.2 の $TIME_LIMIT は「時:分+秒読み」。持ち時間の書式（分:秒）と取り違えない（監査 2026-11-01 F5）
    void csaTimeLimitIsHoursAndMinutes_data()
    {
        QTest::addColumn<QString>("limit");
        QTest::addColumn<QString>("kif");
        QTest::addColumn<QString>("csa");
        QTest::newRow("byoyomi") << QStringLiteral("01:30+30") << QStringLiteral("持ち時間：90:00+30")
                                 << QStringLiteral("$TIME:5400+30+0");
        QTest::newRow("no-byoyomi") << QStringLiteral("00:25+00") << QStringLiteral("持ち時間：25:00")
                                    << QStringLiteral("$TIME:1500+0+0");
        QTest::newRow("unknown-format") << QStringLiteral("1h") << QStringLiteral("持ち時間：1h")
                                        << QStringLiteral("$TIME_LIMIT:1h");
    }

    void csaTimeLimitIsHoursAndMinutes()
    {
        QFETCH(QString, limit);
        QFETCH(QString, kif);
        QFETCH(QString, csa);
        const QString text = QStringLiteral("V2.2\nN+甲\nN-乙\n$TIME_LIMIT:%1\nPI\n+\n+7776FU\n").arg(limit);
        const auto asKif = convert(text, Format::Kif);
        QVERIFY2(asKif.ok, qPrintable(asKif.failure.message));
        QVERIFY2(asKif.lines.contains(kif), qPrintable(asKif.lines.join(QLatin1Char('\n'))));
        const auto asCsa = convert(text, Format::Csa);
        QVERIFY2(asCsa.ok, qPrintable(asCsa.failure.message));
        QVERIFY2(asCsa.lines.contains(csa), qPrintable(asCsa.lines.join(QLatin1Char('\n'))));
        // KIF に書いたものを CSA にしても同じ持ち時間
        const auto viaKif = convert(asKif.lines.join(QLatin1Char('\n')), Format::Csa);
        QVERIFY2(viaKif.ok, qPrintable(viaKif.failure.message));
        QVERIFY2(viaKif.lines.contains(csa), qPrintable(viaKif.lines.join(QLatin1Char('\n'))));
    }

    void jkfHandicapAndNullPromotion()
    {
        const QString text = QStringLiteral(R"({"header":{},"initial":{"preset":"6"},"moves":[{},
            {"move":{"color":1,"piece":"OU","from":{"x":5,"y":1},"to":{"x":4,"y":2},"promote":null}},
            {"move":{"color":0,"piece":"FU","from":{"x":7,"y":7},"to":{"x":7,"y":6}}}]})");
        const auto result = convert(text, Format::Kif);
        QVERIFY2(result.ok, qPrintable(result.failure.message));
        QCOMPARE(result.mainline.entries.size(), 2);
        QCOMPARE(result.mainline.entries.at(0).displayText, QStringLiteral("△４二玉(51)"));
        QCOMPARE(result.mainline.entries.at(1).displayText, QStringLiteral("▲７六歩(77)"));
        const auto reread = convert(result.lines.join(QLatin1Char('\n')), Format::Usi);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        QCOMPARE(reread.initialSfen, result.initialSfen);
        QCOMPARE(reread.usiMoves, result.usiMoves);
    }

    /// 読めない手の扱いは全形式で同じ（ParseOptions）。既定はその手の手前で打ち切って警告し、後の手を詰めて
    /// 読まない（USI は読めない語を飛ばして後の手が1手ずれていた）。FailRecord なら棋譜全体を読めない（監査 2026-11-01 F2）
    void unreadableMoveIsTreatedTheSameInEveryFormat_data()
    {
        QTest::addColumn<int>("format");
        QTest::addColumn<QString>("text");
        QTest::newRow("kif") << int(Format::Kif)
                             << QStringLiteral("手数----指手---------消費時間--\n   1 ７六歩(77)\n   2 ３四謎(33)\n   3 ２六歩(27)\n");
        QTest::newRow("ki2") << int(Format::Ki2) << QStringLiteral("手合割：平手\n▲７六歩    △３四謎    ▲２六歩\n");
        QTest::newRow("csa") << int(Format::Csa) << QStringLiteral("V2.2\nPI\n+\n+7776FU\n-3334XX\n+2726FU\n");
        QTest::newRow("usi") << int(Format::Usi) << QStringLiteral("position startpos moves 7g7f 3c3x 2g2f");
        QTest::newRow("jkf") << int(Format::Jkf) << QStringLiteral(
            R"({"moves":[{},{"move":{"from":{"x":7,"y":7},"to":{"x":7,"y":6},"piece":"FU","color":0}},)"
            R"({"move":{"to":{"x":0,"y":6},"piece":"FU","color":1}},)"
            R"({"move":{"from":{"x":2,"y":7},"to":{"x":2,"y":6},"piece":"FU","color":0}}]})");
        QTest::newRow("usen") << int(Format::Usen)
                              << QStringLiteral("~0.%1zzz%2.").arg(UsenCodec::encodeMove(UsiMove::fromString(QStringLiteral("7g7f"))),
                                                                   UsenCodec::encodeMove(UsiMove::fromString(QStringLiteral("2g2f"))));
    }

    void unreadableMoveIsTreatedTheSameInEveryFormat()
    {
        QFETCH(int, format);
        QFETCH(QString, text);
        using Parse = KifuParseOutcome (*)(QStringView, const ParseOptions&);
        Parse parse = nullptr;
        switch (static_cast<Format>(format)) {
        case Format::Kif: parse = &KifTextParser::parseKif; break;
        case Format::Ki2: parse = &KifTextParser::parseKi2; break;
        case Format::Csa: parse = &CsaToSfenConverter::parse; break;
        case Format::Usi: parse = &UsiToSfenConverter::parse; break;
        case Format::Jkf: parse = &JkfToSfenConverter::parse; break;
        case Format::Usen: parse = &UsenToSfenConverter::parse; break;
        default: QFAIL("unexpected format");
        }
        const KifuParseOutcome truncated = parse(text, ParseOptions{});
        QVERIFY2(truncated.success, qPrintable(truncated.warning));
        QCOMPARE(truncated.record.mainline.usiMoves(), QStringList{QStringLiteral("7g7f")});
        QVERIFY2(truncated.warning.contains(QStringLiteral("read up to move 1")), qPrintable(truncated.warning));

        const KifuParseOutcome failed = parse(text, ParseOptions{ParseOptions::UnreadableMove::FailRecord});
        QVERIFY(!failed.success);
        QVERIFY(!failed.warning.isEmpty());
        QVERIFY2(!failed.warning.contains(QStringLiteral("read up to move")), qPrintable(failed.warning));
    }

    /// 局面に合わない手（自分の駒を取る手、書かれた駒・手番が局面と違う手）は、全形式で同じく読まずに手前で打ち切る。
    /// 以前は CSA・KI2 だけが断り、USI の 7g8h は自分の角を取って後手の持ち駒にしていた（監査 2026-11-01 F1）
    void moveNotFittingThePositionIsRejected_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QString>("reason");
        const QString kifHead = QStringLiteral("手合割：平手\n手数----指手---------消費時間--\n   1 ７六歩(77)\n");
        const QString ownCapture = QStringLiteral("The move captures a piece of the side to move: 3c2b");
        QTest::newRow("usi-own-capture") << QStringLiteral("position startpos moves 7g7f 3c2b") << ownCapture;
        QTest::newRow("usen-own-capture")
            << QStringLiteral("~0.%1%2.").arg(UsenCodec::encodeMove(UsiMove::fromString(QStringLiteral("7g7f"))),
                                             UsenCodec::encodeMove(UsiMove::fromString(QStringLiteral("3c2b"))))
            << ownCapture;
        QTest::newRow("kif-own-capture") << kifHead + QStringLiteral("   2 ２二歩(33)\n") << ownCapture;
        QTest::newRow("kif-written-piece") << kifHead + QStringLiteral("   2 ３四飛(33)\n")
                                           << QStringLiteral("The written piece is not the piece on the source square: 3c3d");
        const QString jkfFirst = QStringLiteral(R"({"moves":[{},{"move":{"from":{"x":7,"y":7},"to":{"x":7,"y":6},"piece":"FU","color":0}},)");
        QTest::newRow("jkf-color")
            << jkfFirst + QStringLiteral(R"({"move":{"from":{"x":3,"y":3},"to":{"x":3,"y":4},"piece":"FU","color":0}}]})")
            << QStringLiteral("The move is written for the side not to move: 3c3d");
        QTest::newRow("jkf-written-piece")
            << jkfFirst + QStringLiteral(R"({"move":{"from":{"x":3,"y":3},"to":{"x":3,"y":4},"piece":"KA","color":1}}]})")
            << QStringLiteral("The written piece is not the piece on the source square: 3c3d");
        QTest::newRow("csa-own-capture") << QStringLiteral("V2.2\nPI\n+\n+7776FU\n-3322FU\n") << ownCapture;
    }

    void moveNotFittingThePositionIsRejected()
    {
        QFETCH(QString, text);
        QFETCH(QString, reason);
        const auto result = convert(text, Format::Usi);
        QVERIFY2(result.ok, qPrintable(result.failure.message));
        QCOMPARE(result.usiMoves, QStringList{QStringLiteral("7g7f")});
        const QString warnings = result.warnings.join(QLatin1Char('\n'));
        QVERIFY2(warnings.contains(reason), qPrintable(warnings));
        QVERIFY2(warnings.contains(QStringLiteral("read up to move 1")), qPrintable(warnings));
    }

    /// 指し手の語が1つも読めない USI も、局面だけの読み込みにして警告を捨てない（監査 2026-11-01 F2）
    void usiWithOnlyUnreadableMovesWarns()
    {
        const auto result = convert(QStringLiteral("position startpos moves 7g7x"), Format::Usi);
        QVERIFY2(result.ok, qPrintable(result.failure.message));
        QVERIFY(result.usiMoves.isEmpty());
        QVERIFY2(result.warnings.join(QLatin1Char('\n')).contains(QStringLiteral("USI: Invalid USI move 1: 7g7x")),
                 qPrintable(result.warnings.join(QLatin1Char('\n'))));
    }

    void malformedJkfIsRejected_data()
    {
        QTest::addColumn<QString>("json");
        QTest::newRow("moves-type") << QStringLiteral(R"({"moves":{}})");
        QTest::newRow("move-entry") << QStringLiteral(R"({"moves":[{},42]})");
        QTest::newRow("initial-board") << QStringLiteral(R"({"initial":{"preset":"OTHER","data":{"board":[],"hands":[{},{}],"color":0}},"moves":[{}]})");
        QTest::newRow("fork-type") << QStringLiteral(R"({"moves":[{},{"forks":[{}]}]})");
    }

    void malformedJkfIsRejected()
    {
        QFETCH(QString, json);
        const auto result = KifuLoadParser::parseText(json);
        QVERIFY(!result.success);
        QVERIFY(!result.error.isEmpty());
    }

    void commentsRoundTrip_data()
    {
        QTest::addColumn<int>("format");
        for (const Format fmt : {Format::Kif, Format::Ki2, Format::Csa, Format::Jkf}) {
            QTest::newRow(qPrintable(KifuFormats::name(fmt))) << static_cast<int>(fmt);
        }
    }

    void commentsRoundTrip()
    {
        const QString source = QStringLiteral("手合割：平手\n*開始局面\n*\n**先頭の記号\n"
            "手数----指手---------消費時間--\n1 ７六歩(77)\n*first, second\n*\n*次の段落\n"
            "2 投了\n*終局コメント\n");
        QFETCH(int, format);
        const auto original = convert(source, Format::Kif);
        const auto saved = convert(source, static_cast<Format>(format));
        QVERIFY2(saved.ok, qPrintable(saved.failure.message));
        const auto reread = convert(saved.lines.join(QLatin1Char('\n')), Format::Kif);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        // 開始局面のコメントと、各行（終局の行を含む）のコメント
        QCOMPARE(reread.mainline.openingComment, original.mainline.openingComment);
        QCOMPARE(reread.mainline.entries.size(), original.mainline.entries.size());
        for (qsizetype i = 0; i < original.mainline.entries.size(); ++i) {
            QCOMPARE(reread.mainline.entries.at(i).comment, original.mainline.entries.at(i).comment);
        }
    }

    void terminalRoundTrip_data()
    {
        QTest::addColumn<QString>("terminal");
        for (const auto& terminal : {QStringLiteral("投了"), QStringLiteral("切れ負け"),
                                    QStringLiteral("詰み"), QStringLiteral("反則負け"),
                                    QStringLiteral("持将棋"), QStringLiteral("引き分け")}) {
            QTest::newRow(qPrintable(terminal)) << terminal;
        }
    }

    void terminalRoundTrip()
    {
        QFETCH(QString, terminal);
        const auto saved = convert(QStringLiteral("手合割：平手\n手数----指手---------消費時間--\n"
                                                  "1 ７六歩(77)\n2 %1\n").arg(terminal), Format::Usi);
        QVERIFY2(saved.ok, qPrintable(saved.failure.message));
        const auto reread = convert(saved.lines.join(QLatin1Char('\n')), Format::Kif);
        QVERIFY2(reread.ok, qPrintable(reread.failure.message));
        QCOMPARE(reread.mainline.entries.size(), 2);
        // USI の draw は持将棋と一般の引き分けを区別しない。読み戻す際は引き分けに統一する。
        const QString expected = terminal == QStringLiteral("持将棋") ? QStringLiteral("引き分け") : terminal;
        QVERIFY(reread.mainline.endsWithTerminal());
        QCOMPARE(reread.mainline.terminal()->terminal, TerminalTypes::fromWord(expected));
        QCOMPARE(TerminalTypes::findWord(lastText(reread)), TerminalTypes::fromWord(expected));
        QVERIFY(reread.lines.join(QLatin1Char('\n')).contains(expected));
    }

    // 貼り付けたテキストは一時ファイルを作らず、各形式のテキスト版の入口で読む
    void parseTextEveryFormat_data()
    {
        QTest::addColumn<QString>("text");
        QTest::addColumn<QStringList>("moves");
        const QStringList two{QStringLiteral("7g7f"), QStringLiteral("3c3d")};
        QTest::newRow("kif") << QStringLiteral("手数----指手---------消費時間--\n1 ７六歩(77)\n2 ３四歩(33)\n") << two;
        QTest::newRow("ki2") << QStringLiteral("▲７六歩 △３四歩\n") << two;
        QTest::newRow("csa") << QStringLiteral("V2.2\nPI\n+\n+7776FU\n-3334FU\n") << two;
        QTest::newRow("jkf") << QStringLiteral(R"({"header":{},"moves":[{},)"
            R"({"move":{"from":{"x":7,"y":7},"to":{"x":7,"y":6},"piece":"FU","color":0}},)"
            R"({"move":{"from":{"x":3,"y":3},"to":{"x":3,"y":4},"piece":"FU","color":1}}]})") << two;
        QTest::newRow("usi") << QStringLiteral("position startpos moves 7g7f 3c3d") << two;
        QTest::newRow("usen") << QStringLiteral("~0.7ku2jm.") << two;
    }

    void parseTextEveryFormat()
    {
        QFETCH(QString, text);
        QFETCH(QStringList, moves);
        const auto loaded = KifuLoadParser::parseText(text);
        QVERIFY2(loaded.success, qPrintable(loaded.error + loaded.warning));
        QVERIFY(loaded.filePath.isEmpty());
        QCOMPARE(loaded.record.mainline.usiMoves(), moves);
    }

    // テキストの読み込みに失敗したときのメッセージに一時ファイル名を出さない
    void parseTextFailureHasNoFileName()
    {
        const auto loaded = KifuLoadParser::parseText(QStringLiteral(R"({"moves":42})"));
        QVERIFY(!loaded.success);
        QVERIFY2(!loaded.error.contains(QStringLiteral("shogi_paste")), qPrintable(loaded.error));
        QVERIFY2(!loaded.error.contains(QStringLiteral(".jkf")), qPrintable(loaded.error));
    }

    // ファイルは1回読んでテキスト版に渡す（同じ内容なら同じ結果）
    void parseFileMatchesParseContent()
    {
        const QString text = QStringLiteral("手合割：平手\n先手：A\n手数----指手---------消費時間--\n"
            "1 ７六歩(77)\n2 ３四歩(33)\n3 投了\n\n変化：2手\n2 ８四歩(83)\n");
        QTemporaryFile file(QDir::tempPath() + QStringLiteral("/parse_XXXXXX.kif"));
        QVERIFY(file.open());
        file.write(text.toUtf8());
        file.close();
        const auto fromFile = KifuLoadParser::parseFile(file.fileName());
        const auto fromText = KifuLoadParser::parseContent(text, KifuFormat::Kif);
        QVERIFY2(fromFile.success, qPrintable(fromFile.error));
        QVERIFY2(fromText.success, qPrintable(fromText.error));
        QCOMPARE(fromFile.filePath, file.fileName());
        QCOMPARE(fromText.record.mainline.usiMoves(), fromFile.record.mainline.usiMoves());
        QCOMPARE(fromText.record.variations.size(), 1);
        QCOMPARE(fromText.gameInfo.size(), fromFile.gameInfo.size());
        QCOMPARE(fromText.startSfen(), fromFile.startSfen());
    }

    // ファイルの文字コードは形式によらず1つの規則（BOM → 先頭の宣言（宣言どおりに読めるとき）→ 判別）で決める。
    // CSA だけが自分でファイルを読んでいた頃は、UTF-8 と宣言した Shift_JIS のファイルを文字化けして読んでいた
    void fileEncodingFollowsOneRule_data()
    {
        QTest::addColumn<QByteArray>("content");
        QTest::addColumn<QString>("expectedName");

        const QByteArray moves("\nN-B\nPI\n+\n+7776FU\n-3334FU\n%TORYO\n");
        QTest::newRow("declared shift_jis")
            << QByteArray("'CSA encoding=Shift_JIS\nV3.0\nN+") + QByteArray::fromHex("eaa18e71") + moves
            << QStringLiteral("遙子");
        QTest::newRow("declared utf-8 but shift_jis")
            << QByteArray("'CSA encoding=UTF-8\nV3.0\nN+") + QByteArray::fromHex("894890b691508ea1") + moves
            << QStringLiteral("羽生善治");
        QTest::newRow("bom before declaration")
            << QByteArray("\xEF\xBB\xBF'CSA encoding=Shift_JIS\nV3.0\nN+") + QStringLiteral("羽生善治").toUtf8() + moves
            << QStringLiteral("羽生善治");
    }

    void fileEncodingFollowsOneRule()
    {
        QFETCH(QByteArray, content);
        QFETCH(QString, expectedName);

        QTemporaryFile file(QDir::tempPath() + QStringLiteral("/parse_XXXXXX.csa"));
        QVERIFY(file.open());
        QCOMPARE(file.write(content), content.size());
        file.close();
        const auto loaded = KifuLoadParser::parseFile(file.fileName());
        QVERIFY2(loaded.success, qPrintable(loaded.error));
        QCOMPARE(loaded.record.mainline.usiMoves(), QStringList({QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
        QString blackName;
        for (const auto& item : loaded.gameInfo) {
            if (item.key == QStringLiteral("先手")) blackName = item.value;
        }
        QCOMPARE(blackName, expectedName);
    }

    // 文字コードの宣言の無い CSA も、ほかの形式と同じ順（BOM・UTF-8・CP932・EUC-JP）で判別する
    void csaWithoutDeclarationDetectsUtf16Bom()
    {
        const QString text = QStringLiteral("V2.2\nN+先手太郎\nN-後手花子\nPI\n+\n+7776FU\n-3334FU\n%TORYO\n");
        QTemporaryFile file(QDir::tempPath() + QStringLiteral("/parse_XXXXXX.csa"));
        QVERIFY(file.open());
        QStringEncoder encoder(QStringConverter::Utf16LE);
        file.write(QByteArray("\xFF\xFE") + QByteArray(encoder(text)));
        file.close();
        const auto loaded = KifuLoadParser::parseFile(file.fileName());
        QVERIFY2(loaded.success, qPrintable(loaded.error));
        QCOMPARE(loaded.record.mainline.usiMoves(), QStringList({QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
        bool foundName = false;
        for (const auto& item : loaded.gameInfo) foundName = foundName || item.value == QStringLiteral("先手太郎");
        QVERIFY(foundName);
    }

    /// ParseContext のキャンセルフラグがパーサ内部ループへ伝播して即座に中断する
    void parseContextCancelsDuringParsing()
    {
        const QString usi = QStringLiteral("position startpos moves ")
            + QStringLiteral("5i5h 5a5b 5h5i 5b5a ").repeated(500);
        CancelFlag cancel = makeCancelFlag();
        cancel->store(true, std::memory_order_relaxed);
        ParseContext ctx;
        ctx.cancel = cancel;
        ParseOptions opts;
        opts.context = &ctx;
        const KifuParseOutcome out = UsiToSfenConverter::parse(usi, opts);
        QVERIFY(!out.success);
        QVERIFY(ctx.canceled);
        QCOMPARE(ctx.movesUsed, 0);
    }

    /// CSA 消費時間トークンの小数部に符号や非数字がある場合は無効として拒否する
    void csaTimeTokenRejectsMalformedFraction()
    {
        QCOMPARE(CsaLexer::parseTimeTokenMs(QStringLiteral("T1.-5")), std::nullopt);
        QCOMPARE(CsaLexer::parseTimeTokenMs(QStringLiteral("T1.+5")), std::nullopt);
        QCOMPARE(CsaLexer::parseTimeTokenMs(QStringLiteral("T1.5a")), std::nullopt);
        QCOMPARE(CsaLexer::parseTimeTokenMs(QStringLiteral("T+1")), std::nullopt);
        QCOMPARE(CsaLexer::parseTimeTokenMs(QStringLiteral("T1.25")), std::optional<qint64>(1250));
    }
};

QTEST_GUILESS_MAIN(TestKifuFormatCompliance)
#include "tst_kifu_format_compliance.moc"
