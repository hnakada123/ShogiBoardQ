#include <QtTest>
#include <QCoreApplication>

#include "kifu_file_helper.h"
#include "usitosfenconverter.h"
#include "kifparsetypes.h"
#include "terminalcodes.h"
#include "kifu_test_helper.h"

static const QString kHirateSfen =
    QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1");

static const QStringList kExpectedUsiMoves = {
    QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f"),
    QStringLiteral("8c8d"), QStringLiteral("2f2e"), QStringLiteral("8d8e"),
    QStringLiteral("6i7h")
};

class TestUsiConverter : public QObject
{
    Q_OBJECT

private:
    QString fixturePath(const QString& name) const
    {
        return QCoreApplication::applicationDirPath() + QStringLiteral("/fixtures/") + name;
    }

private slots:
    // ========================================
    // Existing tests
    // ========================================

    void detectInitialSfen()
    {
        QString sfen = KifuFile::initialSfen<KifuFormat::Usi>(
            fixturePath(QStringLiteral("test_basic.usi")));
        QCOMPARE(sfen, kHirateSfen);
    }

    void convertFile_sevenMoves()
    {
        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(
            fixturePath(QStringLiteral("test_basic.usi")), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(moves.size(), 7);
        QCOMPARE(moves, kExpectedUsiMoves);
    }

    // ========================================
    // Normal: piece move (7g7f)
    // ========================================

    void convertFile_pieceMove()
    {
        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(
            fixturePath(QStringLiteral("test_basic.usi")), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(moves.size() >= 1);
        QCOMPARE(moves.at(0), QStringLiteral("7g7f"));
    }

    // ========================================
    // Normal: piece drop (B*5e)
    // ========================================

    void convertFile_pieceDrop()
    {
        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(
            fixturePath(QStringLiteral("test_drops.usi")), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        // Moves: 7g7f 3c3d 8h2b+ 3a2b B*5e（角交換で持った角を打つ）
        QCOMPARE(moves.size(), 5);
        QCOMPARE(moves.at(4), QStringLiteral("B*5e"));
    }

    // ========================================
    // Normal: promotion (8h2b+)
    // ========================================

    void convertFile_promotion()
    {
        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(
            fixturePath(QStringLiteral("test_drops.usi")), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(moves.size() >= 3);
        QCOMPARE(moves.at(2), QStringLiteral("8h2b+"));
    }

    // ========================================
    // Normal: non-promotion (8h2b without +)
    // ========================================

    void convertFile_nonPromotion()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_noprom_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("position startpos moves 7g7f 3c3d 8h2b\n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(moves.size(), 3);
        QCOMPARE(moves.at(2), QStringLiteral("8h2b"));
    }

    // ========================================
    // Normal: various piece drops
    // ========================================

    void convertFile_variousDrops()
    {
        // Test each drop piece type individually (black holds every kind, so each drop is legal and reads without a warning)
        struct DropCase {
            const char* moveStr;
            QString expected;
        };
        DropCase cases[] = {
            {"position sfen 4k4/9/9/9/9/9/9/9/4K4 b RBGSNLP 1 moves 5i4h 5a4b P*5e", QStringLiteral("P*5e")},
            {"position sfen 4k4/9/9/9/9/9/9/9/4K4 b RBGSNLP 1 moves 5i4h 5a4b L*1e", QStringLiteral("L*1e")},
            {"position sfen 4k4/9/9/9/9/9/9/9/4K4 b RBGSNLP 1 moves 5i4h 5a4b N*3e", QStringLiteral("N*3e")},
            {"position sfen 4k4/9/9/9/9/9/9/9/4K4 b RBGSNLP 1 moves 5i4h 5a4b S*5e", QStringLiteral("S*5e")},
            {"position sfen 4k4/9/9/9/9/9/9/9/4K4 b RBGSNLP 1 moves 5i4h 5a4b G*4d", QStringLiteral("G*4d")},
            {"position sfen 4k4/9/9/9/9/9/9/9/4K4 b RBGSNLP 1 moves 5i4h 5a4b B*5e", QStringLiteral("B*5e")},
            {"position sfen 4k4/9/9/9/9/9/9/9/4K4 b RBGSNLP 1 moves 5i4h 5a4b R*5e", QStringLiteral("R*5e")},
        };

        for (const auto& tc : cases) {
            QTemporaryFile tmp;
            tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_drop_XXXXXX.usi"));
            QVERIFY(tmp.open());
            tmp.write(tc.moveStr);
            tmp.write("\n");
            tmp.close();

            QString error;
            QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
            QVERIFY2(error.isEmpty(), qPrintable(error));
            QCOMPARE(moves.size(), 3);
            QCOMPARE(moves.last(), tc.expected);
        }
    }

    // ========================================
    // Normal: sfen position + moves
    // ========================================

    void convertFile_sfenPosition()
    {
        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(
            fixturePath(QStringLiteral("test_sfen.usi")), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(moves.size(), 3);
        QCOMPARE(moves.at(0), QStringLiteral("7g7f"));
        QCOMPARE(moves.at(1), QStringLiteral("3c3d"));
        QCOMPARE(moves.at(2), QStringLiteral("2g2f"));
    }

    void detectSfen_sfenPosition()
    {
        QString sfen = KifuFile::initialSfen<KifuFormat::Usi>(
            fixturePath(QStringLiteral("test_sfen.usi")));
        QCOMPARE(sfen, kHirateSfen);
    }

    // ========================================
    // Normal: terminal code (resign)
    // ========================================

    void parseWithVariations_resign()
    {
        KifParseResult result;
        QString error;
        bool ok = KifuFile::parse<KifuFormat::Usi>(
            fixturePath(QStringLiteral("test_resign.usi")), result, &error);
        QVERIFY(ok);
        QCOMPARE(result.mainline.usiMoves().size(), 2);
        QCOMPARE(result.mainline.usiMoves().at(0), QStringLiteral("7g7f"));
        QCOMPARE(result.mainline.usiMoves().at(1), QStringLiteral("3c3d"));
    }

    // ========================================
    // Normal: terminal code to Japanese
    // ========================================

    void terminalFromCode()
    {
        QCOMPARE(TerminalCodes::fromUsi(QStringLiteral("resign")), TerminalType::Resign);
        QCOMPARE(TerminalCodes::fromUsi(QStringLiteral("break")), TerminalType::Interrupt);
        QCOMPARE(TerminalCodes::fromUsi(QStringLiteral("rep_draw")), TerminalType::Repetition);
        QCOMPARE(TerminalCodes::fromUsi(QStringLiteral("timeout")), TerminalType::Timeout);
        QCOMPARE(TerminalCodes::fromUsi(QStringLiteral("win")), TerminalType::DeclarationWin);
    }

    // ========================================
    // Error: non-existent file
    // ========================================

    void convertFile_nonExistentFile()
    {
        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(
            fixturePath(QStringLiteral("nonexistent.usi")), &error);
        QVERIFY(moves.isEmpty());
    }

    // ========================================
    // Error: empty file
    // ========================================

    void convertFile_emptyFile()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_empty_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QVERIFY(moves.isEmpty());
    }

    // ========================================
    // Error: short string (only "7g")
    // ========================================

    void convertFile_shortString()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_short_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("position startpos moves 7g\n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        // "7g" is not a valid move, should be skipped
        QCOMPARE(moves.size(), 0);
    }

    // ========================================
    // Error: invalid drop piece (X*5e)
    // ========================================

    void convertFile_invalidDropPiece()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_baddrop_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("position startpos moves X*5e\n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        // "X*5e" has invalid piece, should be skipped
        QCOMPARE(moves.size(), 0);
    }

    // ========================================
    // Error: out-of-range coordinate (0a1b)
    // ========================================

    void convertFile_outOfRange()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_oor_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("position startpos moves 0a1b\n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        // "0a1b" has column 0 which is invalid, should be skipped
        QCOMPARE(moves.size(), 0);
    }

    // ========================================
    // Normal: position keyword omitted
    // ========================================

    void convertFile_noPositionKeyword()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_nopos_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("startpos moves 7g7f 3c3d\n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(moves.size(), 2);
        QCOMPARE(moves.at(0), QStringLiteral("7g7f"));
        QCOMPARE(moves.at(1), QStringLiteral("3c3d"));
    }

    // ========================================
    // Error: parseWithVariations on non-existent file
    // ========================================

    void parseWithVariations_nonExistentFile()
    {
        KifParseResult result;
        QString error;
        bool ok = KifuFile::parse<KifuFormat::Usi>(
            fixturePath(QStringLiteral("nonexistent.usi")), result, &error);
        QVERIFY(!ok);
    }

    // ========================================
    // Error: only whitespace content
    // ========================================

    void convertFile_whitespaceOnly()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_ws_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("   \n  \n  \n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QCOMPARE(moves.size(), 0);
    }

    // ========================================
    // Error: position keyword only, no moves
    // ========================================

    void convertFile_positionOnly()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_posonly_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("position startpos\n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QCOMPARE(moves.size(), 0);

        // 指し手も終局コードもなければ、局面だけの棋譜として読む
        const KifuParseOutcome outcome = KifuFile::parseFile<KifuFormat::Usi>(tmp.fileName());
        QVERIFY2(outcome.success, qPrintable(outcome.warning));
        QVERIFY(outcome.positionOnly);
        QCOMPARE(outcome.record.mainline.startSfen, kHirateSfen);
        QCOMPARE(outcome.startKind, StartKind::Handicap);
        QVERIFY(outcome.record.mainline.entries.isEmpty());
    }

    // ========================================
    // .sfen / position-only files (bare SFEN)
    // ========================================

    void parseUsiFile_bareSfenPositionOnly()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_bare_XXXXXX.sfen"));
        QVERIFY(tmp.open());
        tmp.write("lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL w - 2\n");
        tmp.close();

        QString baseSfen;
        QStringList moves;
        QString terminal;
        QString warn;
        QVERIFY2(KifuFile::parseUsi(tmp.fileName(), baseSfen, moves, &terminal, &warn),
                 qPrintable(warn));
        QCOMPARE(baseSfen, QStringLiteral(
            "lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL w - 2"));
        QVERIFY(moves.isEmpty());
        QVERIFY(terminal.isEmpty());
        QVERIFY2(warn.isEmpty(), qPrintable(warn));

        StartKind kind = StartKind::Default;
        QCOMPARE(KifuFile::initialSfen<KifuFormat::Usi>(tmp.fileName(), &kind), baseSfen);
        QCOMPARE(kind, StartKind::Specified);
    }

    void parseUsiFile_bareSfenWithoutMoveNumber()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_noply_XXXXXX.sfen"));
        QVERIFY(tmp.open());
        tmp.write("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b -\n");
        tmp.close();

        QString baseSfen;
        QStringList moves;
        QString terminal;
        QString warn;
        QVERIFY2(KifuFile::parseUsi(tmp.fileName(), baseSfen, moves, &terminal, &warn),
                 qPrintable(warn));
        // 手数は 1 で補完される
        QCOMPARE(baseSfen, kHirateSfen);
        QVERIFY(moves.isEmpty());
    }

    void convertFile_sfenPrefixWithoutPosition()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_sfenonly_XXXXXX.sfen"));
        QVERIFY(tmp.open());
        tmp.write("sfen lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1 moves 7g7f 3c3d\n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(moves, QStringList({QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
        QCOMPARE(KifuFile::initialSfen<KifuFormat::Usi>(tmp.fileName()), kHirateSfen);
    }

    void convertFile_sfenWithoutMoveNumberAndMoves()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_noplymoves_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("position sfen lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - moves 7g7f\n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(moves, QStringList({QStringLiteral("7g7f")}));
        QCOMPARE(KifuFile::initialSfen<KifuFormat::Usi>(tmp.fileName()), kHirateSfen);
    }

    void convertFile_extraWhitespace()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_ws2_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("position  sfen   lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL  b  -  1   moves  7g7f   3c3d \n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(moves, QStringList({QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
    }

    void readUsiFile_skipsNonPositionLines()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_comment_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("# exported by some tool\n\nposition startpos moves 7g7f 3c3d\n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(moves, QStringList({QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
    }

    void parseWithVariations_unknownFormat()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_unknown_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("hello world\n");
        tmp.close();

        KifParseResult result;
        QString error;
        QVERIFY(!KifuFile::parse<KifuFormat::Usi>(tmp.fileName(), result, &error));
        QVERIFY2(error.contains(QStringLiteral("Unknown USI position format")), qPrintable(error));
    }

    void parseUsiFile_collectionFixtureUsesFirstLine()
    {
        QString baseSfen;
        QStringList moves;
        QString terminal;
        QString warn;
        QVERIFY2(KifuFile::parseUsi(
                     fixturePath(QStringLiteral("test_collection.sfen")),
                     baseSfen, moves, &terminal, &warn),
                 qPrintable(warn));
        QCOMPARE(baseSfen, kHirateSfen);
        QVERIFY(moves.isEmpty());
    }

    // ========================================
    // Boundary: detect SFEN from empty file
    // ========================================

    void detectInitialSfen_emptyFile()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_empty_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.close();

        QString sfen = KifuFile::initialSfen<KifuFormat::Usi>(tmp.fileName());
        QCOMPARE(sfen, kHirateSfen);
    }

    // ========================================
    // Normal: terminal codes
    // ========================================

    void terminalFromCode_unknownIsError()
    {
        QCOMPARE(TerminalCodes::fromUsi(QStringLiteral("unknown_code")), TerminalType::Error);
        QCOMPARE(TerminalCodes::fromUsi(QString()), TerminalType::Error);
    }

    // ========================================
    // Boundary: multiple moves on one line
    // ========================================

    void convertFile_manyMoves()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_many_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write("position startpos moves 7g7f 3c3d 2g2f 8c8d 2f2e 8d8e 6i7h 4a3b 2e2d 2c2d 2h2d\n");
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(moves.size(), 11);
    }

    // ========================================
    // Boundary: extractGameInfo
    // ========================================

    void extractGameInfo_emptyFile()
    {
        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_empty_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.close();

        auto info = KifuFile::gameInfo<KifuFormat::Usi>(tmp.fileName());
        QVERIFY(info.isEmpty());
    }

    // ========================================
    // Error: extractMovesWithTimes on non-existent file
    // ========================================

    void extractMovesWithTimes_nonExistentFile()
    {
        QString error;
        const RecordLine line = KifuFile::mainline<KifuFormat::Usi>(
            fixturePath(QStringLiteral("nonexistent.usi")), &error);
        QVERIFY(line.isEmpty());
        QVERIFY(line.entries.isEmpty());
    }

    // ========================================
    // Table-driven: abnormal USI move tokens
    // ========================================

    void convertFile_abnormalMoves_data()
    {
        QTest::addColumn<QByteArray>("fileContent");
        QTest::addColumn<int>("expectedMoveCount");

        QTest::newRow("single_char_move")
            << QByteArray("position startpos moves a\n") << 0;
        QTest::newRow("three_char_move")
            << QByteArray("position startpos moves 7g7\n") << 0;
        QTest::newRow("invalid_rank_char")
            << QByteArray("position startpos moves 7z7f\n") << 0;
        QTest::newRow("double_star_drop")
            << QByteArray("position startpos moves P**5e\n") << 0;
        QTest::newRow("promotion_on_drop")
            << QByteArray("position startpos moves P*5e+\n") << 0;
        QTest::newRow("reversed_coords_format")
            << QByteArray("position startpos moves g7f7\n") << 0;
    }

    void convertFile_abnormalMoves()
    {
        QFETCH(QByteArray, fileContent);
        QFETCH(int, expectedMoveCount);

        QTemporaryFile tmp;
        tmp.setFileTemplate(QDir::tempPath() + QStringLiteral("/test_abnormal_XXXXXX.usi"));
        QVERIFY(tmp.open());
        tmp.write(fileContent);
        tmp.close();

        QString error;
        QStringList moves = KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);
        QCOMPARE(moves.size(), expectedMoveCount);
    }
    // ========================================
    // 境界値テスト: 全APIに対する異常入力耐性
    // ========================================

    void boundaryInput_doesNotCrash_data()
    {
        QTest::addColumn<QByteArray>("fileContent");
        KifuTestHelper::addBoundaryInputRows();
    }

    void boundaryInput_doesNotCrash()
    {
        QFETCH(QByteArray, fileContent);

        QTemporaryFile tmp;
        QVERIFY(KifuTestHelper::writeToTempFile(tmp, fileContent, QStringLiteral("usi")));

        QString error;
        (void)KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);

        KifParseResult result;
        const bool success = KifuFile::parse<KifuFormat::Usi>(tmp.fileName(), result, &error);

        (void)KifuFile::initialSfen<KifuFormat::Usi>(tmp.fileName());
        (void)KifuFile::gameInfo<KifuFormat::Usi>(tmp.fileName());
        (void)KifuFile::mainline<KifuFormat::Usi>(tmp.fileName(), &error);

        KifuTestHelper::verifyParsedRecord(success, result, error);
    }

    // ========================================
    // 境界値テスト: 極端な手数 (1500手)
    // ========================================

    void longMoveSequence_doesNotCrash()
    {
        QTemporaryFile tmp;
        QVERIFY(KifuTestHelper::writeToTempFile(
            tmp, KifuTestHelper::generateLongUsiContent(1500), QStringLiteral("usi")));

        QString error;
        (void)KifuFile::usiMoves<KifuFormat::Usi>(tmp.fileName(), &error);

        KifParseResult result;
        QVERIFY2(KifuFile::parse<KifuFormat::Usi>(tmp.fileName(), result, &error), qPrintable(error));

        QCOMPARE(result.mainline.moveCount(), 1500);
        KifuTestHelper::verifyParsedRecord(true, result, error);
    }

    /// H6: ParseContext::kMaxMoves を大幅に超える単一行 USI 手列でも早期打ち切りで安全に処理される（監査 2026-12-10）
    void excessiveSingleLineMoves_isBounded()
    {
        QByteArray content("position startpos moves");
        content.reserve(600000);
        for (int i = 0; i < 120000; ++i) {
            content.append(" 7g7f");
        }
        content.append('\n');

        QTemporaryFile tmp;
        QVERIFY(KifuTestHelper::writeToTempFile(tmp, content, QStringLiteral("usi")));

        QString error;
        KifParseResult result;
        (void)KifuFile::parse<KifuFormat::Usi>(tmp.fileName(), result, &error);
        QVERIFY(result.mainline.moveCount() <= ParseContext::kMaxMoves);
    }
};

QTEST_MAIN(TestUsiConverter)
#include "tst_usiconverter.moc"
