/// @file tst_tsumeshogi_export_header.cpp
/// @brief 詰将棋局面生成のファイル保存コメントヘッダ (TsumeshogiExportHeaderBuilder) テスト

#include <QtTest>

#include "tsumecollectionwriter.h"
#include "tsumeshogiexportheaderbuilder.h"

#include <QTemporaryDir>

class TestTsumeshogiExportHeader : public QObject
{
    Q_OBJECT

private:
    static TsumeshogiGenerator::Settings sampleSettings()
    {
        TsumeshogiGenerator::Settings s;
        s.engineName = QStringLiteral("KomoringHeights 1.1.0 64ZEN2");
        s.targetMoves = 5;
        s.timeoutMs = 7000;
        s.maxPositionsToFind = 20;
        s.allowFinalMoveAlternatives = true;
        s.posGenSettings.maxAttackPieces = 6;
        s.posGenSettings.maxDefendPieces = 2;
        s.posGenSettings.attackRange = 4;
        return s;
    }

    static QDateTime sampleDateTime()
    {
        return QDateTime(QDate(2026, 9, 25), QTime(8, 21, 54));
    }

private slots:
    void build_allLinesAreSingleLineComments()
    {
        const QStringList lines = TsumeshogiExportHeaderBuilder::build(
            QStringLiteral("2026.09.25"), sampleDateTime(), sampleSettings());
        QCOMPARE(lines.size(), 10);
        for (const QString& line : lines) {
            QVERIFY2(line.startsWith(QStringLiteral("# ")), qPrintable(line));
            QVERIFY2(!line.contains(QLatin1Char('\n')), qPrintable(line));
        }
    }

    void build_recordsVersionDateAndSettings()
    {
        const QStringList lines = TsumeshogiExportHeaderBuilder::build(
            QStringLiteral("2026.09.25"), sampleDateTime(), sampleSettings());
        QCOMPARE(lines.at(0), QStringLiteral("# ShogiBoardQ 2026.09.25 詰将棋局面生成"));
        QCOMPARE(lines.at(1), QStringLiteral("# 生成日時: 2026/09/25 08:21:54"));
        QCOMPARE(lines.at(2), QStringLiteral("# エンジン: KomoringHeights 1.1.0 64ZEN2"));
        QCOMPARE(lines.at(3), QStringLiteral("# 目標手数: 5 手詰"));
        QCOMPARE(lines.at(4), QStringLiteral("# 攻め駒上限: 6 枚"));
        QCOMPARE(lines.at(5), QStringLiteral("# 守り駒上限: 2 枚"));
        QCOMPARE(lines.at(6), QStringLiteral("# 配置範囲: 4 マス（玉中心）"));
        QCOMPARE(lines.at(7), QStringLiteral("# 探索時間/局面: 7 秒"));
        QCOMPARE(lines.at(8), QStringLiteral("# 生成上限: 20"));
        QCOMPARE(lines.at(9), QStringLiteral("# 余詰検査: 最終手の複数解を許容する"));
    }

    void build_unlimitedPositionsAndStrictFinalMove()
    {
        TsumeshogiGenerator::Settings s = sampleSettings();
        s.maxPositionsToFind = 0;
        s.allowFinalMoveAlternatives = false;
        s.timeoutMs = 2500;
        const QStringList lines = TsumeshogiExportHeaderBuilder::build(
            QStringLiteral("2026.09.25"), sampleDateTime(), s);
        QCOMPARE(lines.at(7), QStringLiteral("# 探索時間/局面: 2.5 秒"));
        QCOMPARE(lines.at(8), QStringLiteral("# 生成上限: 無制限"));
        QCOMPARE(lines.at(9), QStringLiteral("# 余詰検査: 最終手の複数解を許容しない"));
    }

    void build_retrogradeHeaderRecordsSettings()
    {
        TsumeRetrogradeSettings s;
        s.engineName = QStringLiteral("KomoringHeights");
        s.targetMoves = 101;
        s.maxAttackPieces = 20;
        s.maxDefendPieces = 14;
        s.beamWidth = 16;
        s.branchFactor = 32;
        s.stepTimeoutMs = 3000;
        s.verifyBudgetMs = 600000;
        s.maxPositionsToFind = 5;
        s.allowFinalMoveAlternatives = false;
        s.requireNoSurplus = true;
        const QStringList lines = TsumeshogiExportHeaderBuilder::build(
            QStringLiteral("2026.11.27"), sampleDateTime(), s);
        QCOMPARE(lines.size(), 10);
        for (const QString& line : lines) {
            QVERIFY2(line.startsWith(QStringLiteral("# ")), qPrintable(line));
            QVERIFY2(!line.contains(QLatin1Char('\n')), qPrintable(line));
        }
        QCOMPARE(lines.at(0), QStringLiteral("# ShogiBoardQ 2026.11.27 詰将棋局面生成（逆算・編集）"));
        QCOMPARE(lines.at(3), QStringLiteral("# 目標手数: 101 手詰"));
        QCOMPARE(lines.at(6), QStringLiteral("# ビーム幅: 16 / 分岐数: 32"));
        QCOMPARE(lines.at(9), QStringLiteral("# 厳密検査: 最終手の複数解を許容しない / 駒余りを禁止する"));
    }

    void build_spliceHeaderRecordsSettings()
    {
        TsumeSpliceRunner::Config cfg;
        cfg.targetMoves = 53;
        cfg.limits.maxAttackPieces = 18;
        cfg.limits.maxDefendPieces = 12;
        cfg.iterations = 3;
        cfg.verifyTimeoutMs = 4000;
        cfg.maxPositions = 10;
        cfg.allowFinalMoveAlternatives = false;
        cfg.requireNoSurplus = true;
        const QStringList lines = TsumeshogiExportHeaderBuilder::build(
            QStringLiteral("2026.12.06"), sampleDateTime(), cfg);
        QCOMPARE(lines.size(), 10);
        for (const QString& line : lines) {
            QVERIFY2(line.startsWith(QStringLiteral("# ")), qPrintable(line));
            QVERIFY2(!line.contains(QLatin1Char('\n')), qPrintable(line));
        }
        QCOMPARE(lines.at(0), QStringLiteral("# ShogiBoardQ 2026.12.06 詰将棋局面生成（手順接合）"));
        QCOMPARE(lines.at(2), QStringLiteral("# エンジン: 内蔵詰み探索（df-pn）"));
        QCOMPARE(lines.at(3), QStringLiteral("# 目標手数: 53 手詰"));
        QCOMPARE(lines.at(6), QStringLiteral("# 反復段数: 3 段"));
        QCOMPARE(lines.at(7), QStringLiteral("# 探索時間/問い合わせ: 4 秒"));
        QCOMPARE(lines.at(9), QStringLiteral("# 厳密検査: 最終手の複数解を許容しない / 駒余りを禁止する"));
    }

    /// 手順を付けると USI の position 構文に合わせて " moves " の後に並べる。手順が無ければ局面だけ
    void writerLineAppendsPvOnlyWhenRequested()
    {
        const QString sfen = QStringLiteral("4k4/9/4P4/9/9/9/9/9/9 b G 1");
        const QStringList pv{QStringLiteral("G*5b")};
        QCOMPARE(TsumeCollectionWriter::line(sfen, pv, false), sfen);
        QCOMPARE(TsumeCollectionWriter::line(sfen, pv, true), sfen + QStringLiteral(" moves G*5b"));
        QCOMPARE(TsumeCollectionWriter::line(sfen, {}, true), sfen);
    }

    /// コメント行の後に局面を1行ずつ書き、空の行は書かない。書けない場所では理由を返し、ファイルを作らない
    void writerSavesHeaderAndLines()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("positions.txt"));
        QVERIFY(TsumeCollectionWriter::save(path, {QStringLiteral("# header")},
                                            {QStringLiteral("a"), QString(), QStringLiteral("b")}));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
        QCOMPARE(QString::fromUtf8(file.readAll()), QStringLiteral("# header\na\nb\n"));

        const QString missing = dir.filePath(QStringLiteral("no-such-dir/positions.txt"));
        QString error;
        QVERIFY(!TsumeCollectionWriter::save(missing, {}, {QStringLiteral("a")}, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!QFile::exists(missing));
    }

    /// 1項目は必ず1行に書く（エンジン名・途中保存の局面に改行があっても、読み直したときに行が増えない）
    void writerKeepsEachItemOnOneLine()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString saved = dir.filePath(QStringLiteral("saved.txt"));
        QVERIFY(TsumeCollectionWriter::save(saved, {QStringLiteral("# engine=a\nposition startpos")},
                                            {QStringLiteral("x\r\ny")}));
        QFile savedFile(saved);
        QVERIFY(savedFile.open(QIODevice::ReadOnly | QIODevice::Text));
        QCOMPARE(QString::fromUtf8(savedFile.readAll()), QStringLiteral("# engine=a position startpos\nx  y\n"));

        const QString appended = dir.filePath(QStringLiteral("appended.txt"));
        {
            TsumeCollectionWriter::Appender appender;
            QVERIFY(appender.open(appended, {QStringLiteral("# header\ninjected")}));
            QVERIFY(appender.append(QStringLiteral("4k4/9/9/9/9/9/9/9/9 b G 1\n# injected"),
                                    {QStringLiteral("G*5b")}));
        }
        QFile appendedFile(appended);
        QVERIFY(appendedFile.open(QIODevice::ReadOnly | QIODevice::Text));
        QCOMPARE(QString::fromUtf8(appendedFile.readAll()),
                 QStringLiteral("# header injected\n4k4/9/9/9/9/9/9/9/9 b G 1 # injected moves G*5b\n"));
    }
};

QTEST_MAIN(TestTsumeshogiExportHeader)
#include "tst_tsumeshogi_export_header.moc"
