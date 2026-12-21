#include <QtTest>
#include <QTranslator>
#include "kifupresentation.h"
#include "pvtext.h"
#include "recordentry.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "test_replay.h"

Q_DECLARE_METATYPE(KifuPresentation::Notation)

using namespace KifuPresentation;

class TestKifuPresentation : public QObject
{
    Q_OBJECT
private slots:
    void cleanup() { NotationStyle::configure(QStringLiteral("ja_JP"), QStringLiteral("auto"), false); }

    void languageAndCoordinates()
    {
        QCOMPARE(NotationStyle::resolveLanguage("system", "zh_Hant_HK"), QStringLiteral("zh_TW"));
        QCOMPARE(NotationStyle::resolveLanguage("system", "zh_CN"), QStringLiteral("zh_CN"));
        QCOMPARE(NotationStyle::resolveLanguage("system", "en_US"), QStringLiteral("en"));
        QCOMPARE(NotationStyle::resolveLanguage("system", "fr_FR"), QStringLiteral("en"));
        NotationStyle::configure("en", "auto", false);
        QCOMPARE(rankLabel(1), QStringLiteral("a"));
        QCOMPARE(rankLabel(9), QStringLiteral("i"));
        NotationStyle::configure("zh_CN", "auto", false);
        QCOMPARE(rankLabel(6), QStringLiteral("六"));
        NotationStyle::configure("ja_JP", "western", false);
        QCOMPARE(rankLabel(6), QStringLiteral("f"));
        NotationStyle::configure("en", "japanese", false);
        QCOMPARE(rankLabel(6), QStringLiteral("六"));
    }

    /// 持ち駒の表記（飛・角・金・銀・桂・香・歩の順。2枚からは枚数を書く）
    void handPieces()
    {
        const auto position = Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b G2Pr2s 1"));
        QVERIFY(position);
        QCOMPARE(hand(*position, Turn::Black), QStringLiteral("金 歩二"));
        QCOMPARE(hand(*position, Turn::White), QStringLiteral("飛 銀二"));
        const auto empty = Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b - 1"));
        QVERIFY(empty);
        QCOMPARE(hand(*empty, Turn::Black), QStringLiteral("なし"));
        NotationStyle::configure("en", "auto", false);
        QCOMPARE(hand(*position, Turn::Black), QStringLiteral("G, P×2"));
        QCOMPARE(hand(*position, Turn::White), QStringLiteral("R, S×2"));
    }

    void westernMoves()
    {
        const Options compact{Notation::Western, false};
        const Options full{Notation::Western, true};
        QString sfen = SfenUtils::hirateSfen();
        QCOMPARE(move(sfen, "7g7f", compact), QStringLiteral("▲P-7f"));
        QCOMPARE(move(sfen, "7g7f", full), QStringLiteral("▲P7g-7f"));
        sfen = Position::sfenAfter(sfen, u"7g7f");
        QCOMPARE(move(sfen, "3c3d", compact), QStringLiteral("△P-3d"));
        sfen = Position::sfenAfter(sfen, u"3c3d");
        QCOMPARE(move(sfen, "8h2b+", compact), QStringLiteral("▲Bx2b+"));
        QCOMPARE(move(sfen, "8h2b", compact), QStringLiteral("▲Bx2b="));
        const QString promoted = "4k4/9/9/4+B4/9/9/9/9/4K4 b P 1";
        QCOMPARE(move(promoted, "5d4d", compact), QStringLiteral("▲+B-4d"));
        QCOMPARE(move(promoted, "P*7f", compact), QStringLiteral("▲P*7f"));
        const QString ambiguous = "4k4/9/9/9/9/9/9/9/3GKG3 b - 1";
        QCOMPARE(move(ambiguous, "6i5h", compact), QStringLiteral("▲G6i-5h"));
        // 移動元の要否は KI2 の修飾語と同じく合法手で決める。ピンされて動けない金は数えない
        const QString pinned = "4r3k/9/9/9/9/9/5G3/4G4/4K4 b - 1";
        QCOMPARE(move(pinned, "4g4h", compact), QStringLiteral("▲G-4h"));
        // 日本語表記は棋譜と同じ KifMoveText（手番の印は includeSide で付け外しする）
        const Options japanese{Notation::Japanese, false};
        QCOMPARE(move(SfenUtils::hirateSfen(), "7g7f", japanese), QStringLiteral("▲７六歩(77)"));
        QCOMPARE(move(SfenUtils::hirateSfen(), "7g7f", japanese, false), QStringLiteral("７六歩(77)"));
    }

    void handicapPvAndCanonicalPreservation()
    {
        NotationStyle::configure("en", "auto", false);
        const QString hirate = SfenUtils::hirateSfen();
        QString whiteStart = hirate;
        whiteStart.replace(" b ", " w ");
        QCOMPARE(pv(PvText::play(whiteStart, QStringLiteral("3c3d 7g7f"))), QStringLiteral("△P-3d ▲P-7f"));
        QCOMPARE(numberedLabel(1, moveLabel("▲７六歩(77)", hirate, "7g7f"), true), QStringLiteral("   1 ▲P-7f [+]"));
        // 棋譜の1行は値から作る（手・終局の種類・指した側。表示の文字列を読み直さない）
        const auto moves = TestReplay::buildGameMoves(hirate, {"7g7f", "3c3d", "8h2b+"});
        const RecordEntry first = RecordEntry::played(moves.at(0), QStringLiteral("▲７六歩(77)"), QString());
        QCOMPARE(entryLabel(first, hirate), QStringLiteral("▲P-7f"));
        QCOMPARE(entryLabel(RecordEntry::ending(TerminalType::Resign, Turn::White), hirate), QStringLiteral("△投了"));
        QCOMPARE(entryLabel(RecordEntry::ending(TerminalType::Try, Turn::White), hirate), QStringLiteral("△トライ"));
        QCOMPARE(entryLabel(RecordEntry::ending(TerminalType::Custom, Turn::White, {}, QStringLiteral("独自の結果")), hirate),
                 QStringLiteral("△独自の結果"));
        NotationStyle::configure("zh_TW", "japanese", false);
        const QString canonical = QStringLiteral("▲同　飛成(28)");
        QCOMPARE(moveLabel(canonical, hirate, "2h2b+"), canonical);
        QCOMPARE(entryLabel(first, hirate), QStringLiteral("▲７六歩(77)"));
        // 日本語表記で棋譜の表記が無ければ指し手から作る
        QCOMPARE(entryLabel(RecordEntry::played(moves.at(0), QString(), QString()), hirate), QStringLiteral("▲７六歩(77)"));
        // 簡体字中国語の画面は、棋譜の表記の駒名を簡体字にする（棋譜の表記そのものは変えない）
        NotationStyle::configure("zh_CN", "auto", false);
        QCOMPARE(moveLabel(canonical, hirate, "2h2b+"), QStringLiteral("▲同　飞成(28)"));
        QCOMPARE(entryLabel(first, hirate), QStringLiteral("▲７六步(77)"));
        QCOMPARE(first.displayText, QStringLiteral("▲７六歩(77)"));
        QCOMPARE(entryLabel(RecordEntry::played(moves.at(0), QString(), QString()), hirate), QStringLiteral("▲７六步(77)"));
        QCOMPARE(numberedLabel(1, entryLabel(first, hirate), true), QStringLiteral("   1 ▲７六步(77)+"));
        // 終局の行と読めない行は、訳した終局語・棋譜の表記のまま
        QCOMPARE(entryLabel(RecordEntry::ending(TerminalType::Custom, Turn::White, {}, QStringLiteral("独自の結果")), hirate),
                 QStringLiteral("△独自の結果"));
    }

    /// 表記の設定: 「言語に合わせる」は英語なら英語表記、簡体字・繁体字中国語なら中国語（簡体字・繁体字）表記、
    /// 日本語なら日本語表記。
    /// 日本語表記・英語表記を選べば、どの言語でもその表記
    void notationFollowsLanguage_data()
    {
        QTest::addColumn<QString>("language");
        QTest::addColumn<QString>("notation");
        QTest::addColumn<Notation>("expected");
        QTest::newRow("ja-auto") << "ja_JP" << "auto" << Notation::Japanese;
        QTest::newRow("en-auto") << "en" << "auto" << Notation::Western;
        QTest::newRow("zh_CN-auto") << "zh_CN" << "auto" << Notation::SimplifiedChinese;
        QTest::newRow("zh_TW-auto") << "zh_TW" << "auto" << Notation::TraditionalChinese;
        QTest::newRow("zh_TW-japanese") << "zh_TW" << "japanese" << Notation::Japanese;
        QTest::newRow("zh_CN-japanese") << "zh_CN" << "japanese" << Notation::Japanese;
        QTest::newRow("zh_CN-western") << "zh_CN" << "western" << Notation::Western;
        QTest::newRow("en-japanese") << "en" << "japanese" << Notation::Japanese;
    }
    void notationFollowsLanguage()
    {
        QFETCH(QString, language);
        QFETCH(QString, notation);
        QFETCH(Notation, expected);
        NotationStyle::configure(language, notation, false);
        QCOMPARE(options().notation, expected);
    }

    /// 中国語（簡体字）表記は日本語表記と同じ形で、駒名を簡体字にする（步・飞・银・马・龙。ほかの字と記号は同じ）
    void simplifiedChineseMoves()
    {
        const Options chinese{Notation::SimplifiedChinese, false};
        const QString hirate = SfenUtils::hirateSfen();
        QCOMPARE(move(hirate, "7g7f", chinese), QStringLiteral("▲７六步(77)"));
        QCOMPARE(move(hirate, "7g7f", chinese, false), QStringLiteral("７六步(77)"));
        const QString pieces = "4k4/9/9/9/4+B4/9/9/9/4K4 b RSP 1";
        QCOMPARE(move(pieces, "R*5b", chinese), QStringLiteral("▲５二飞打"));
        QCOMPARE(move(pieces, "S*4b", chinese), QStringLiteral("▲４二银打"));
        QCOMPARE(move(pieces, "5e1a", chinese), QStringLiteral("▲１一马(55)"));
        QCOMPARE(move("4k4/9/9/9/4+R4/9/9/9/4K4 b - 1", "5e5b", chinese), QStringLiteral("▲５二龙(55)"));
        QCOMPARE(move("4k4/9/9/9/9/9/9/9/4K4 b - 1", "5i4h", chinese), QStringLiteral("▲４八玉(59)"));
        QCOMPARE(kanji(QStringLiteral("▲同　竜(28)△８八成銀(79)▲同　と(87)"), chinese),
                 QStringLiteral("▲同　龙(28)△８八成银(79)▲同　と(87)"));
        QCOMPARE(kanji(QStringLiteral("▲７六歩(77)"), {Notation::Japanese, false}), QStringLiteral("▲７六歩(77)"));

        NotationStyle::configure("zh_CN", "auto", false);
        // 読み筋も同じ（同じマスへの手は「同」）
        const PvText line = PvText::play(hirate, QStringLiteral("7g7f 3c3d 8h2b+ 3a2b"));
        QCOMPARE(pv(line), QStringLiteral("▲７六步(77)△３四步(33)▲２二角成(88)△同银(31)"));
        QCOMPARE(pvMove(line, 4), QStringLiteral("△同银(31)"));
        // 終局の宣言は訳した終局語を手に続けて書く
        const PvText resign = PvText::play(hirate, QStringLiteral("2g2f resign"));
        QCOMPARE(pv(resign), QStringLiteral("▲２六步(27)") + pvEnding(resign));
        // 持ち駒と盤上の駒
        const auto position = Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b G2Pr2s 1"));
        QVERIFY(position);
        QCOMPARE(hand(*position, Turn::Black), QStringLiteral("金 步二"));
        QCOMPARE(hand(*position, Turn::White), QStringLiteral("飞 银二"));
        QCOMPARE(piece(Piece::WhiteDragon, BoardSquare{8, 3}), QStringLiteral("△８三龙"));
        QCOMPARE(piece(Piece::BlackPromotedSilver, BoardSquare{8, 3}), QStringLiteral("▲８三成银"));
        QCOMPARE(rankLabel(6), QStringLiteral("六"));
        QCOMPARE(branchMark(), QStringLiteral("+"));
    }

    /// 中国語（繁体字）表記は日本語表記と同じ形で、「歩」を「步」にする（飛・銀・馬・龍は日本語と同じ字）
    void traditionalChineseMoves()
    {
        const Options chinese{Notation::TraditionalChinese, false};
        const QString hirate = SfenUtils::hirateSfen();
        QCOMPARE(move(hirate, "7g7f", chinese), QStringLiteral("▲７六步(77)"));
        const QString pieces = "4k4/9/9/9/4+B4/9/9/9/4K4 b RSP 1";
        QCOMPARE(move(pieces, "R*5b", chinese), QStringLiteral("▲５二飛打"));
        QCOMPARE(move(pieces, "S*4b", chinese), QStringLiteral("▲４二銀打"));
        QCOMPARE(move(pieces, "5e1a", chinese), QStringLiteral("▲１一馬(55)"));
        QCOMPARE(move(pieces, "P*5d", chinese), QStringLiteral("▲５四步打"));
        QCOMPARE(move("4k4/9/9/9/4+R4/9/9/9/4K4 b - 1", "5e5b", chinese), QStringLiteral("▲５二龍(55)"));
        QCOMPARE(kanji(QStringLiteral("▲同　竜(28)△８八成銀(79)▲同　と(87)"), chinese),
                 QStringLiteral("▲同　龍(28)△８八成銀(79)▲同　と(87)"));

        NotationStyle::configure("zh_TW", "auto", false);
        const PvText line = PvText::play(hirate, QStringLiteral("7g7f 3c3d 8h2b+ 3a2b"));
        QCOMPARE(pv(line), QStringLiteral("▲７六步(77)△３四步(33)▲２二角成(88)△同銀(31)"));
        QCOMPARE(pvMove(line, 1), QStringLiteral("▲７六步(77)"));
        const auto moves = TestReplay::buildGameMoves(hirate, {"7g7f"});
        const RecordEntry first = RecordEntry::played(moves.at(0), QStringLiteral("▲７六歩(77)"), QString());
        QCOMPARE(entryLabel(first, hirate), QStringLiteral("▲７六步(77)"));
        QCOMPARE(first.displayText, QStringLiteral("▲７六歩(77)"));
        const auto position = Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b G2Pr2s 1"));
        QVERIFY(position);
        QCOMPARE(hand(*position, Turn::Black), QStringLiteral("金 步二"));
        QCOMPARE(hand(*position, Turn::White), QStringLiteral("飛 銀二"));
        QCOMPARE(piece(Piece::BlackPawn, BoardSquare{8, 3}), QStringLiteral("▲８三步"));
    }

    void metadataPreservesUserContent()
    {
        QCOMPARE(infoKey("独自タグ"), QStringLiteral("独自タグ"));
        QCOMPARE(infoValue("先手", "佐藤 一郎"), QStringLiteral("佐藤 一郎"));
        QCOMPARE(infoValue("棋戦", "平手"), QStringLiteral("平手"));
        QCOMPARE(infoValue("手合割", "独自ルール"), QStringLiteral("独自ルール"));
        QCOMPARE(infoValue("持ち時間", "10:00+10"), QStringLiteral("10:00+10"));
        QCOMPARE(infoValue("持ち時間", "05:00+10秒加算"), QStringLiteral("05:00+10秒加算"));
        QCOMPARE(infoValue("持ち時間", "各10分"), QStringLiteral("各10分"));
        QCOMPARE(infoValue("持ち時間", "下手 01:00+2 / 上手 05:00+10秒加算"),
                 QStringLiteral("下手 01:00+2 / 上手 05:00+10秒加算"));
    }
};
QTEST_GUILESS_MAIN(TestKifuPresentation)
#include "tst_kifupresentation.moc"
