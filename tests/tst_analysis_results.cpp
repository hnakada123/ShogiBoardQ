/// @file tst_analysis_results.cpp
/// @brief 棋譜解析の1局面の結果のテスト
///
/// PlyAnalysisCollector（info と bestmove から1局面の結果を作る）と
/// KifuAnalysisRowPresenter（結果を表の1行にする）をテストする。

#include <QTest>
#include <QStringList>
#include <cmath>

#include "engineanalysisrunner.h"
#include "kifuanalysisrowpresenter.h"
#include "kifuanalysisfilter.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "kifupresentation.h"
#include "sfenutils.h"
#include "test_replay.h"
#include "usilineparser.h"

namespace {
UsiInfo info(const char* line)
{
    return *UsiLineParser::parseInfo(QString::fromUtf8(line));
}

UsiPosition position(const char* command)
{
    return UsiPosition::parse(QString::fromUtf8(command)).value_or(UsiPosition{});
}

UsiBestMove bestMove(const UsiScore& score)
{
    UsiBestMove result;
    result.move = QStringLiteral("7g7f");
    result.score = score;
    return result;
}

/// USI の「mate 5」「mate +」「mate +0」などから、先手から見た評価値を作る
UsiScore mateScore(const QString& text)
{
    const QString mate = text.mid(QStringLiteral("mate ").size());
    UsiScore score;
    score.kind = UsiScore::Kind::Mate;
    if (mate == QLatin1String("+") || mate == QLatin1String("-")) {
        score.mateWin = mate == QLatin1String("+");
        return score;
    }
    score = UsiScore::mate(mate.toInt());
    if (mate == QLatin1String("+0")) score.mateWin = true;
    return score;
}

/// 手番側から見た評価値の結果
PlyAnalysis result(int ply, const UsiScore& score, const QStringList& pv = {})
{
    PlyAnalysis analysis;
    analysis.ply = ply;
    analysis.blackScore = score;
    // 読み筋は平手の盤の上で、手数の偶奇で決めた手番の側から指す
    QString base = SfenUtils::hirateSfen();
    if (ply % 2 == 1) base.replace(QStringLiteral(" b "), QStringLiteral(" w "));
    analysis.pv = PvText::play(base, pv);
    return analysis;
}
} // namespace

class TestAnalysisResults : public QObject
{
    Q_OBJECT

private slots:
    // --- PlyAnalysisCollector ---

    void collectorFormatsBestLineOnPosition()
    {
        PlyAnalysisCollector collector;
        collector.begin(1, position("position startpos moves 7g7f"));
        collector.addInfo(info("info depth 10 score cp 50 pv 3c3d 2g2f"));
        const PlyAnalysis analysis = collector.finish(bestMove(UsiScore::cp(50)));
        QCOMPARE(analysis.ply, 1);
        QVERIFY(!analysis.book);
        // 後手番の局面の評価値（手番側から見た 50）は、先手から見た -50 にする
        QCOMPARE(analysis.blackScore.value, -50);
        QCOMPARE(analysis.pv.usiMoves(), (QStringList{QStringLiteral("3c3d"), QStringLiteral("2g2f")}));
        QCOMPARE(KifuPresentation::pv(analysis.pv), QStringLiteral("△３四歩(33)▲２六歩(27)"));
        QCOMPARE(analysis.depth, 10);
    }

    /// エンジン設定の MultiPV が2以上でも、1局面の結果は最善の読み筋（multipv 1）で確定する（U1）
    void collectorUsesBestLineWithMultiPv()
    {
        PlyAnalysisCollector collector;
        collector.begin(0, position("position startpos"));
        // 深さごとに multipv 1, 2 の順で届き、bestmove の直前の行は2番目の読み筋
        collector.addInfo(info("info depth 10 multipv 1 score cp 200 pv 7g7f 3c3d"));
        collector.addInfo(info("info depth 11 multipv 2 score cp -300 pv 2g2f 8c8d"));
        const PlyAnalysis analysis = collector.finish(bestMove(UsiScore::cp(200)));
        QCOMPARE(analysis.blackScore.value, 200);
        // 深さも最善の読み筋のもの（定跡に登録するときに使う）
        QCOMPARE(analysis.depth, 10);
        QCOMPARE(analysis.pv.usiText(), QStringLiteral("7g7f 3c3d"));
        QCOMPARE(KifuPresentation::pv(analysis.pv), QStringLiteral("▲７六歩(77)△３四歩(33)"));
    }

    void collectorDropsBookPercentAndResign()
    {
        PlyAnalysisCollector collector;
        collector.begin(0, position("position startpos"));
        collector.addInfo(info("info score cp 120 pv 7g7f 3c3d (100.00%)"));
        QCOMPARE(collector.finish(bestMove(UsiScore::cp(120))).pv.usiText(), QStringLiteral("7g7f 3c3d"));

        // 詰んだ局面ではエンジンが「pv resign」を返す。resign を候補手や読み筋の盤面表示に使わない
        collector.begin(2, position("position startpos moves 7g7f 3c3d"));
        collector.addInfo(info("info score mate -1 pv resign"));
        const PlyAnalysis resigned = collector.finish(bestMove(UsiScore::mate(-1)));
        QVERIFY(resigned.pv.usiMoves().isEmpty());
        QVERIFY(!resigned.pv.firstMove());
        QCOMPARE(KifuPresentation::pv(resigned.pv), QStringLiteral("▲投了"));
    }

    /// info が1つも届かずに bestmove が届いたら定跡
    void collectorMarksBookMove()
    {
        PlyAnalysisCollector collector;
        collector.begin(1, position("position startpos moves 7g7f"));
        const PlyAnalysis book = collector.finish(bestMove(UsiScore{}));
        QCOMPARE(book.ply, 1);
        QVERIFY(book.book);
        QVERIFY(book.pv.isEmpty());
        // 次の局面は前の局面の読み筋を引き継がない
        collector.addInfo(info("info score cp 10 pv 3c3d"));
        collector.begin(2, position("position startpos moves 7g7f 3c3d"));
        QVERIFY(collector.finish(bestMove(UsiScore{})).book);
    }

    // --- KifuAnalysisRowPresenter ---

    void appendAddsRowAndReturnsBlackScore()
    {
        KifuAnalysisListModel model;
        KifuAnalysisRowPresenter::Refs refs;
        refs.analysisModel = &model;
        KifuAnalysisRowPresenter handler(refs);
        // 結果の評価値は先手から見た値（向きは PlyAnalysisCollector が解析した局面の手番で直す）で、表にそのまま出す
        PlyAnalysis first = result(2, UsiScore::cp(200), {QStringLiteral("7g7f")});
        first.depth = 18;
        QCOMPARE(handler.append(first).value, 200);
        QCOMPARE(handler.append(result(3, UsiScore::cp(-80), {QStringLiteral("3c3d")})).value, -80);
        QCOMPARE(model.rowCount(), 2);
        QCOMPARE(model.row(0)->pv.usiText(), QStringLiteral("7g7f"));
        // 行は局面の手数と読み筋の深さも持つ（定跡に登録するときに使う）
        QCOMPARE(model.row(0)->ply, 2);
        QCOMPARE(model.row(0)->depth, 18);
        QCOMPARE(model.row(1)->ply, 3);
    }

    /// 手の列は棋譜の表記（RecordEntry::displayText）から表示のたびに作り、手数と分岐の印を付ける。
    /// 英語表記で解析した後に日本語表記へ切り替えても日本語で出す
    void moveColumnFollowsNotation()
    {
        const QString hirate = SfenUtils::hirateSfen();
        const QStringList moves{QStringLiteral("7g7f")};
        RecordLine line = TestReplay::recordLine(TestReplay::buildSfenRecord(hirate, moves, false),
                                                    TestReplay::buildGameMoves(hirate, moves));
        line.entries[0].displayText = QStringLiteral("▲７六歩(77)");
        NotationStyle::configure(QStringLiteral("en"), QStringLiteral("western"), false);
        KifuAnalysisListModel model;
        KifuAnalysisRowPresenter::Refs refs;
        refs.analysisModel = &model;
        refs.line = line;
        refs.branchPlies = {1};
        KifuAnalysisRowPresenter handler(refs);
        handler.append(result(0, UsiScore::cp(30), {QStringLiteral("7g7f")}));
        handler.append(result(1, UsiScore::cp(10), {QStringLiteral("3c3d")}));
        const auto cell = [&model](int row) { return model.index(row, KifuAnalysisListModel::MoveColumn).data().toString(); };
        QCOMPARE(model.row(1)->move, QStringLiteral("▲７六歩(77)"));
        QCOMPARE(cell(1), QStringLiteral("   1 ▲P-7f [+]"));
        NotationStyle::configure(QStringLiteral("ja_JP"), QStringLiteral("japanese"), false);
        QCOMPARE(cell(1), QStringLiteral("   1 ▲７六歩(77)+"));
        QCOMPARE(cell(0), QStringLiteral("=== 開始局面 ==="));
        NotationStyle::configure(QStringLiteral("ja_JP"), QStringLiteral("auto"), false);
    }

    /// 候補手は前の行の読み筋の最初の手。前の行の局面に至った手と同じマスへの手は「同　」と書く
    void candidateUsesSameSquareNotation()
    {
        const QString hirate = SfenUtils::hirateSfen();
        const QStringList moves{QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("8h2b+"),
                                QStringLiteral("3a2b")};
        const RecordLine line = TestReplay::recordLine(TestReplay::buildSfenRecord(hirate, moves, false),
                                                          TestReplay::buildGameMoves(hirate, moves));
        KifuAnalysisListModel model;
        KifuAnalysisRowPresenter::Refs refs;
        refs.analysisModel = &model;
        refs.line = line;
        KifuAnalysisRowPresenter rows(refs);
        const auto analyzed = [&line](int ply, const QString& pv) {
            PlyAnalysis analysis;
            analysis.ply = ply;
            analysis.blackScore = UsiScore::cp(10);
            analysis.pv = PvText::play(line.sfenAt(ply), QStringList{pv});
            return analysis;
        };
        rows.append(analyzed(2, QStringLiteral("2g2f")));
        rows.append(analyzed(3, QStringLiteral("3a2b")));
        rows.append(analyzed(4, QStringLiteral("2g2f")));
        // 3手目の候補手は2手目の読み筋（▲２六歩）で、指した角成とは違う
        QCOMPARE(model.row(1)->candidateMove, QStringLiteral("▲２六歩(27)"));
        QVERIFY(!model.row(1)->matchesCandidate());
        // 4手目の候補手は角を取り返す手。直前の角成と同じマスなので「同　」
        QCOMPARE(model.row(2)->candidateMove, QStringLiteral("△同　銀(31)"));
        QVERIFY(model.row(2)->matchesCandidate());
    }

    /// 読み筋の列には、その手を指す前の局面（直前の行）の読み筋を出す。先頭の手が「最善手」の列の手で、
    /// 「盤面」のボタンもその読み筋のある行にだけ出す
    void pvColumnShowsLineBeforeTheMove()
    {
        const QString hirate = SfenUtils::hirateSfen();
        const QStringList moves{QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f"),
                                QStringLiteral("8c8d")};
        const RecordLine line = TestReplay::recordLine(TestReplay::buildSfenRecord(hirate, moves, false),
                                                       TestReplay::buildGameMoves(hirate, moves));
        KifuAnalysisListModel model;
        KifuAnalysisRowPresenter::Refs refs;
        refs.analysisModel = &model;
        refs.line = line;
        KifuAnalysisRowPresenter rows(refs);
        const auto analyzed = [&line](int ply, const QStringList& pv) {
            PlyAnalysis analysis;
            analysis.ply = ply;
            analysis.blackScore = UsiScore::cp(10);
            analysis.pv = PvText::play(line.sfenAt(ply), pv);
            return analysis;
        };
        const auto cell = [&model](int row, int column) { return model.index(row, column).data().toString(); };
        rows.append(analyzed(0, {QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
        // 開始局面の行: 指す前の局面が無いので、読み筋も「盤面」も出さない（開始局面からの読み筋は行が持つ）
        QCOMPARE(model.bestLineRow(0), -1);
        QCOMPARE(cell(0, KifuAnalysisListModel::PvColumn), QString());
        QCOMPARE(cell(0, KifuAnalysisListModel::BoardColumn), QString());
        QCOMPARE(model.pvText(0), QStringLiteral("▲７六歩(77)△３四歩(33)"));

        rows.append(analyzed(1, {QStringLiteral("8c8d"), QStringLiteral("2g2f")}));
        rows.append(analyzed(2, {QStringLiteral("2g2f")}));
        // 1手目（最善手と同じ手）: 開始局面からの読み筋で、先頭が指した手
        QCOMPARE(model.bestLineRow(1), 0);
        QCOMPARE(cell(1, KifuAnalysisListModel::CandidateColumn), QStringLiteral("指し手と同じ"));
        QCOMPARE(cell(1, KifuAnalysisListModel::PvColumn), QStringLiteral("▲７六歩(77)△３四歩(33)"));
        QCOMPARE(cell(1, KifuAnalysisListModel::BoardColumn), QStringLiteral("盤面"));
        // 2手目（最善手と違う手）: 1手目を指した後の局面からの読み筋で、先頭が最善手の △８四歩
        QCOMPARE(model.bestLineRow(2), 1);
        QCOMPARE(cell(2, KifuAnalysisListModel::CandidateColumn), QStringLiteral("△８四歩(83)"));
        QCOMPARE(cell(2, KifuAnalysisListModel::PvColumn), QStringLiteral("△８四歩(83)▲２六歩(27)"));
        QCOMPARE(model.bestLineText(2), cell(2, KifuAnalysisListModel::PvColumn));
        QVERIFY(model.bestLineText(2).startsWith(model.candidateText(2)));
        // ツールチップは移動元を省かない読み筋と列の説明
        const QString toolTip = model.index(2, KifuAnalysisListModel::PvColumn).data(Qt::AccessibleTextRole).toString();
        QVERIFY2(toolTip.startsWith(QStringLiteral("△８四歩(83)▲２六歩(27)\n")), qPrintable(toolTip));

        // 定跡の手の行も、指す前の局面に読み筋があればその読み筋を出す
        PlyAnalysis book;
        book.ply = 3;
        book.book = true;
        rows.append(book);
        QCOMPARE(cell(3, KifuAnalysisListModel::PvColumn), QStringLiteral("▲２六歩(27)"));
        // 指す前の局面が定跡（読み筋なし）の行と、直前の行が指す前の局面でない行には出さない
        rows.append(analyzed(4, {QStringLiteral("2f2e")}));
        QCOMPARE(model.bestLineRow(4), -1);
        QCOMPARE(cell(4, KifuAnalysisListModel::PvColumn), QString());
        QCOMPARE(cell(4, KifuAnalysisListModel::BoardColumn), QString());
        KifuAnalysisRow elsewhere = *model.row(2);
        model.appendRow(elsewhere);
        QCOMPARE(model.bestLineRow(5), -1);
        QCOMPARE(cell(5, KifuAnalysisListModel::PvColumn), QString());
    }

    void bookResultHasNoScoreOrPv()
    {
        KifuAnalysisListModel model;
        KifuAnalysisRowPresenter::Refs refs;
        refs.analysisModel = &model;
        KifuAnalysisRowPresenter handler(refs);
        PlyAnalysis book;
        book.ply = 1;
        book.book = true;
        QVERIFY(handler.append(book).isNone());
        QVERIFY(model.row(0)->book);
        QVERIFY(model.row(0)->pv.isEmpty());
        // 定跡の印は表示するときに表示言語で作る（行には書かない）
        QCOMPARE(model.index(0, KifuAnalysisListModel::PvColumn).data().toString(), QStringLiteral("（定跡）"));
        QCOMPARE(model.row(0)->depth, -1);
    }

    /// 詰みの評価値も、解析した局面の手番で先手から見た値にし（PlyAnalysisCollector）、表はそのまま出す
    void mateScoresKeepTheirSide()
    {
        PlyAnalysisCollector collector;
        // 後手番の局面で後手が詰ます手順は、先手から見ると詰まされる側
        collector.begin(1, position("position startpos moves 7g7f"));
        collector.addInfo(info("info score mate 5 pv 3c3d"));
        const PlyAnalysis mated = collector.finish(bestMove(UsiScore::mate(5)));
        QVERIFY(mated.blackScore.isMate());
        QVERIFY(mated.blackScore.mateCountKnown);
        QCOMPARE(mated.blackScore.value, -5);
        QCOMPARE(mated.blackScore.mateSign(), -1);
        // 後手番で手番側（後手）が詰まされる（手数の分からない詰み）は、先手の勝ち
        collector.begin(3, position("position startpos moves 7g7f 3c3d 2g2f"));
        collector.addInfo(info("info score mate - pv 8c8d"));
        const PlyAnalysis winning = collector.finish(bestMove(info("info score mate -").score));
        QVERIFY(winning.blackScore.isMate());
        QVERIFY(!winning.blackScore.mateCountKnown);
        QCOMPARE(winning.blackScore.mateSign(), 1);

        KifuAnalysisListModel model;
        KifuAnalysisRowPresenter::Refs refs;
        refs.analysisModel = &model;
        KifuAnalysisRowPresenter handler(refs);
        const UsiScore appendedMated = handler.append(mated);
        QVERIFY(appendedMated.isMate());
        QCOMPARE(appendedMated.value, -5);
        QVERIFY(handler.append(result(2, UsiScore::cp(120))).isCp());
        const UsiScore appendedWinning = handler.append(winning);
        QVERIFY(appendedWinning.isMate());
        QVERIFY(!appendedWinning.mateCountKnown);
        QCOMPARE(appendedWinning.mateSign(), 1);
    }

    void missingEvaluationAndDifferences()
    {
        KifuAnalysisListModel model;
        KifuAnalysisRowPresenter::Refs refs;
        refs.analysisModel = &model;
        KifuAnalysisRowPresenter handler(refs);
        handler.append(result(0, UsiScore::cp(120), {QStringLiteral("7g7f")}));
        // 開始局面は損失を出さない
        QCOMPARE(model.index(0, KifuAnalysisListModel::LossColumn).data().toString(), QString());
        handler.append(result(1, UsiScore::cp(160), {QStringLiteral("3c3d")}));
        // 先手の手で先手から見た評価値が上がった（損をしていない）ので損失は 0
        QCOMPARE(model.index(1, KifuAnalysisListModel::LossColumn).data().toString(), QStringLiteral("0.0%"));
        QCOMPARE(model.index(1, KifuAnalysisListModel::LossColumn).data(KifuAnalysisListModel::LossRole).toDouble(), 0.0);
        QCOMPARE(model.index(1, KifuAnalysisListModel::EvaluationColumn).data().toString(), QStringLiteral("+160"));
        QCOMPARE(model.index(1, KifuAnalysisListModel::EvaluationColumn).data(KifuAnalysisListModel::JudgementRole).toString(),
                 QStringLiteral("先手：やや有利"));
        QVERIFY(handler.append(result(2, UsiScore{}, {QStringLiteral("2g2f")})).isNone());
        QVERIFY(model.row(2)->evaluation.isNone());
        QCOMPARE(model.index(2, KifuAnalysisListModel::EvaluationColumn).data().toString(), QStringLiteral("-"));
        QVERIFY(!model.index(2, KifuAnalysisListModel::EvaluationColumn).data(KifuAnalysisListModel::BalanceRole).isValid());
        // 比べられない手の損失は「-」
        QCOMPARE(model.index(2, KifuAnalysisListModel::LossColumn).data().toString(), QStringLiteral("-"));
        QVERIFY(!model.index(2, KifuAnalysisListModel::LossColumn).data(KifuAnalysisListModel::LossRole).isValid());
        QVERIFY(model.index(2, KifuAnalysisListModel::EvaluationColumn).data(KifuAnalysisListModel::JudgementRole)
                    .toString().isEmpty());
        handler.append(result(3, UsiScore::cp(-200), {QStringLiteral("8c8d")}));
        handler.append(result(4, UsiScore::mate(-3), {QStringLiteral("7g7f")}));
    }

    void mateJudgement_data()
    {
        QTest::addColumn<QString>("score");
        QTest::addColumn<QString>("display");
        QTest::addColumn<QString>("judgement");
        // 評価値の列は思考の表と同じ表記（手数が無ければ「詰み」）。どちらの勝ちかは形勢の列で示す
        // 評価値の列は符号付きの3桁区切り（cp）か思考の表と同じ詰みの表記
        QTest::newRow("cp-large") << QStringLiteral("cp -1113") << QStringLiteral("-1,113") << QStringLiteral("後手：勝勢");
        QTest::newRow("cp-even") << QStringLiteral("cp 0") << QStringLiteral("0") << QStringLiteral("互角");
        QTest::newRow("cp-edge") << QStringLiteral("cp 101") << QStringLiteral("+101") << QStringLiteral("先手：やや有利");
        QTest::newRow("positive") << QStringLiteral("mate 5") << QStringLiteral("5手詰") << QStringLiteral("先手勝ち");
        QTest::newRow("negative") << QStringLiteral("mate -5") << QStringLiteral("-5手詰") << QStringLiteral("後手勝ち");
        QTest::newRow("positive-sign") << QStringLiteral("mate +") << QStringLiteral("詰み") << QStringLiteral("先手勝ち");
        QTest::newRow("negative-sign") << QStringLiteral("mate -") << QStringLiteral("詰み") << QStringLiteral("後手勝ち");
        QTest::newRow("mated") << QStringLiteral("mate 0") << QStringLiteral("詰み") << QStringLiteral("後手勝ち");
        QTest::newRow("opponent-mated") << QStringLiteral("mate +0") << QStringLiteral("詰み") << QStringLiteral("先手勝ち");
    }

    void mateJudgement()
    {
        QFETCH(QString, score);
        QFETCH(QString, display);
        QFETCH(QString, judgement);
        KifuAnalysisListModel model;
        KifuAnalysisRow row;
        row.evaluation = score.startsWith(QLatin1String("cp ")) ? UsiScore::cp(score.mid(3).toInt()) : mateScore(score);
        model.appendRow(row);
        const QModelIndex cell = model.index(0, KifuAnalysisListModel::EvaluationColumn);
        QCOMPARE(cell.data().toString(), display);
        QCOMPARE(cell.data(KifuAnalysisListModel::JudgementRole).toString(), judgement);
        // 形勢の棒は有利な側へ伸び、詰みと 1000 を超える評価値は端まで
        const double balance = cell.data(KifuAnalysisListModel::BalanceRole).toDouble();
        if (row.evaluation.isMate() || std::abs(row.evaluation.value) > 1000) QCOMPARE(std::abs(balance), 1.0);
        if (judgement.startsWith(QStringLiteral("先手"))) QVERIFY(balance > 0);
        if (judgement.startsWith(QStringLiteral("後手"))) QVERIFY(balance < 0);
    }

    void moveQualityAndSummary()
    {
        const QString hirate = SfenUtils::hirateSfen();
        const QStringList moves{
            QStringLiteral("7g7f"), QStringLiteral("3c3d"),
            QStringLiteral("2g2f"), QStringLiteral("8c8d"),
            QStringLiteral("2f2e"), QStringLiteral("8d8e"),
        };
        const RecordLine line = TestReplay::recordLine(TestReplay::buildSfenRecord(hirate, moves, false),
                                                       TestReplay::buildGameMoves(hirate, moves));
        KifuAnalysisListModel model;
        KifuAnalysisRowPresenter::Refs refs;
        refs.analysisModel = &model;
        refs.line = line;
        KifuAnalysisRowPresenter presenter(refs);

        const auto analyzed = [&line](int ply, const UsiScore& score, const QString& pv) {
            PlyAnalysis analysis;
            analysis.ply = ply;
            analysis.blackScore = score;
            if (!pv.isEmpty()) analysis.pv = PvText::play(line.sfenAt(ply), QStringList{pv});
            return analysis;
        };

        // 0手目（開始局面）：+100、候補手 7g7f
        presenter.append(analyzed(0, UsiScore::cp(100), QStringLiteral("7g7f")));
        // 1手目（先手 7g7f）：候補手と一致 → 評価が下がっても悪手にならない・損失 0 扱い
        presenter.append(analyzed(1, UsiScore::cp(-100), QStringLiteral("8c8d")));
        // 2手目（後手 3c3d）：候補手 8c8d と不一致、先手の勝率 45.8% → 54.2%（後手の損失 8.3%）→ 緩手
        presenter.append(analyzed(2, UsiScore::cp(100), QStringLiteral("5g5f")));
        // 3手目（先手 2g2f）：候補手 5g5f と不一致、先手の勝率 54.2% → 39.7%（先手の損失 14.4%）→ 疑問手
        presenter.append(analyzed(3, UsiScore::cp(-250), QStringLiteral("4c4d")));
        // 4手目（後手 8c8d）：候補手 4c4d と不一致、先手の勝率 39.7% → 62.2%（後手の損失 22.5%）→ 悪手
        presenter.append(analyzed(4, UsiScore::cp(300), QStringLiteral("2f2e")));
        // 5手目（先手 2f2e）：候補手と一致、先手勝ちの詰みを見つけた
        presenter.append(analyzed(5, UsiScore::mate(5), QStringLiteral("4c4d")));
        // 6手目（後手 8d8e）：候補手不一致、先手視点は詰みのまま（既に相手勝ちの詰みだった）→ 悪手扱いしない
        presenter.append(analyzed(6, UsiScore::mate(3), QStringLiteral("2e2d")));

        // 判定は日本語の名前で出し、最善手（候補手）と同じ手は「最善手」
        const auto verdict = [&model](int row) {
            return model.index(row, KifuAnalysisListModel::QualityColumn).data().toString();
        };
        const auto loss = [&model](int row) { return model.index(row, KifuAnalysisListModel::LossColumn).data().toString(); };
        QCOMPARE(verdict(0), QString());
        QCOMPARE(verdict(1), QStringLiteral("最善手"));
        QCOMPARE(verdict(2), QStringLiteral("緩手"));
        QCOMPARE(verdict(3), QStringLiteral("疑問手"));
        QCOMPARE(verdict(4), QStringLiteral("悪手"));
        QCOMPARE(verdict(5), QStringLiteral("最善手"));
        QCOMPARE(verdict(6), QString());
        QCOMPARE(model.index(4, KifuAnalysisListModel::QualityColumn).data(KifuAnalysisListModel::VerdictRole).toInt(),
                 static_cast<int>(KifuAnalysisRow::Verdict::Blunder));
        // 損失は指した側の勝率の下がり幅。最善手と同じ手は 0
        QCOMPARE(loss(1), QStringLiteral("0.0%"));
        QCOMPARE(loss(2), QStringLiteral("8.3%"));
        QCOMPARE(loss(3), QStringLiteral("14.4%"));
        QCOMPARE(loss(4), QStringLiteral("22.5%"));
        // 詰みは勝率 100%・0% として比べる（すでに詰まされる局面なら、それ以上は下がらない）
        QCOMPARE(loss(5), QStringLiteral("0.0%"));
        QCOMPARE(loss(6), QStringLiteral("0.0%"));
        // 最善手と同じ手は「指し手と同じ」、違う手は最善手の表記
        QCOMPARE(model.index(1, KifuAnalysisListModel::CandidateColumn).data().toString(), QStringLiteral("指し手と同じ"));
        QCOMPARE(model.index(2, KifuAnalysisListModel::CandidateColumn).data().toString(), QStringLiteral("△８四歩(83)"));
        // 損失の大きかった手は、勝率の下がり幅の大きい順
        QCOMPARE(model.largestLosses(3), (QList<int>{4, 3, 2}));
        QCOMPARE(model.largestLosses(1), (QList<int>{4}));

        const KifuAnalysisListModel::Summary stats = model.summary();
        // 先手：1手目一致、3手目不一致、5手目一致 → 2/3 (66.7%)、損失は 0・14.4%・0
        QCOMPARE(stats.black.matchCount, 2);
        QCOMPARE(stats.black.matchTotal, 3);
        QCOMPARE(stats.black.lossCount, 3);
        QVERIFY(qAbs(stats.black.lossSum - 14.43) < 0.01);
        QCOMPARE(stats.black.blunderCount, 0);
        QCOMPARE(stats.black.mistakeCount, 1);
        QCOMPARE(stats.black.inaccuracyCount, 0);

        // 後手：2・4・6手目すべて不一致 → 0/3、損失は 8.3%・22.5%・0
        QCOMPARE(stats.white.matchCount, 0);
        QCOMPARE(stats.white.matchTotal, 3);
        QCOMPARE(stats.white.lossCount, 3);
        QVERIFY(qAbs(stats.white.lossSum - 30.83) < 0.01);
        QCOMPARE(stats.white.blunderCount, 1);
        QCOMPARE(stats.white.mistakeCount, 0);
        QCOMPARE(stats.white.inaccuracyCount, 1);

        // 詰み逃し（先手勝ちの詰みから通常評価値に落ちた）→ 勝率 100% → 58.3% なので悪手。損失の列は数字の代わりに理由を出す
        KifuAnalysisRow missedMate;
        missedMate.ply = 7;
        missedMate.previousEvaluation = UsiScore::mate(5);
        missedMate.evaluation = UsiScore::cp(200);
        QCOMPARE(missedMate.moveQuality(), KifuAnalysisRow::MoveQuality::Blunder);
        QCOMPARE(missedMate.mateSwing(), KifuAnalysisRow::MateSwing::MissedMate);
        QCOMPARE(KifuAnalysisListModel::lossText(missedMate), QStringLiteral("詰み逃し"));

        // 被詰み転落（通常評価値から相手勝ちの詰みになった）→ 勝率 45.8% → 0% なので悪手
        KifuAnalysisRow allowedMate;
        allowedMate.ply = 8; // 後手番
        allowedMate.previousEvaluation = UsiScore::cp(100);
        allowedMate.evaluation = UsiScore::mate(3); // 先手勝ち
        QCOMPARE(allowedMate.moveQuality(), KifuAnalysisRow::MoveQuality::Blunder);
        QCOMPARE(allowedMate.mateSwing(), KifuAnalysisRow::MateSwing::AllowedMate);
        QCOMPARE(KifuAnalysisListModel::lossText(allowedMate), QStringLiteral("詰まされる"));

        // 勝敗の決まった局面では、詰みを逃しても詰まされても勝率はほとんど動かないので、緩手にとどめる
        missedMate.evaluation = UsiScore::cp(3000);
        QCOMPARE(missedMate.moveQuality(), KifuAnalysisRow::MoveQuality::Inaccuracy);
        allowedMate.previousEvaluation = UsiScore::cp(3000);
        QCOMPARE(allowedMate.moveQuality(), KifuAnalysisRow::MoveQuality::Inaccuracy);
        // 評価値が大きく動いても、勝率が動かなければ判定を付けない
        KifuAnalysisRow decided;
        decided.ply = 9;
        decided.previousEvaluation = UsiScore::cp(3000);
        decided.evaluation = UsiScore::cp(2000);
        QCOMPARE(decided.moveQuality(), KifuAnalysisRow::MoveQuality::None);
        QCOMPARE(KifuAnalysisListModel::lossText(decided), QStringLiteral("2.8%"));
    }

    /// 絞り込み: 判定のついた手・最善手と違う手・手番・1つの判定（開始局面は絞らないときだけ）
    void filterAcceptsRows()
    {
        const QString hirate = SfenUtils::hirateSfen();
        const QStringList moves{QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f"),
                                QStringLiteral("8c8d")};
        const RecordLine line = TestReplay::recordLine(TestReplay::buildSfenRecord(hirate, moves, false),
                                                       TestReplay::buildGameMoves(hirate, moves));
        KifuAnalysisListModel model;
        KifuAnalysisRowPresenter::Refs refs;
        refs.analysisModel = &model;
        refs.line = line;
        KifuAnalysisRowPresenter presenter(refs);
        const auto analyzed = [&line](int ply, int cp, const QString& pv) {
            PlyAnalysis analysis;
            analysis.ply = ply;
            analysis.blackScore = UsiScore::cp(cp);
            analysis.pv = PvText::play(line.sfenAt(ply), QStringList{pv});
            return analysis;
        };
        presenter.append(analyzed(0, 0, QStringLiteral("7g7f")));     // 開始局面
        presenter.append(analyzed(1, -20, QStringLiteral("8c8d")));   // 先手・最善手
        presenter.append(analyzed(2, 300, QStringLiteral("2g2f")));   // 後手・損失 13.1% → 疑問手
        presenter.append(analyzed(3, 290, QStringLiteral("4c4d")));   // 先手・最善手（2g2f）
        presenter.append(analyzed(4, 400, QStringLiteral("2f2e")));   // 後手・最善手と違う・損失 4.2% → 判定なし

        const auto shown = [&model](const KifuAnalysisFilter& filter) {
            QList<int> rows;
            for (int i = 0; i < model.rowCount(); ++i)
                if (filter.accepts(*model.row(i))) rows.append(i);
            return rows;
        };
        KifuAnalysisFilter filter;
        QVERIFY(filter.isAll());
        QCOMPARE(shown(filter), (QList<int>{0, 1, 2, 3, 4}));
        filter.moves = KifuAnalysisFilter::Moves::Judged;
        QCOMPARE(shown(filter), (QList<int>{2}));
        filter.moves = KifuAnalysisFilter::Moves::NotBest;
        QCOMPARE(shown(filter), (QList<int>{2, 4}));
        filter.moves = KifuAnalysisFilter::Moves::All;
        filter.side = KifuAnalysisFilter::Side::Black;
        QCOMPARE(shown(filter), (QList<int>{1, 3}));
        filter.side = KifuAnalysisFilter::Side::White;
        QCOMPARE(shown(filter), (QList<int>{2, 4}));
        QCOMPARE(shown(KifuAnalysisFilter::onlyQuality(KifuAnalysisFilter::Side::White,
                                                       KifuAnalysisRow::MoveQuality::Mistake)),
                 (QList<int>{2}));
        QCOMPARE(shown(KifuAnalysisFilter::onlyQuality(KifuAnalysisFilter::Side::Black,
                                                       KifuAnalysisRow::MoveQuality::Mistake)),
                 QList<int>{});
        // まとめの平均損失は、最善手と同じ手を 0 にした損失の平均
        const KifuAnalysisListModel::Summary stats = model.summary();
        QVERIFY(qAbs(stats.white.lossSum - 17.30) < 0.01);
        QCOMPARE(stats.white.lossCount, 2);
        QCOMPARE(stats.black.lossSum, 0.0);
        QCOMPARE(stats.white.count(KifuAnalysisRow::MoveQuality::Mistake), 1);
    }

    /// KifuAnalysisRow::evaluate() と各個別アクセサ・KifuAnalysisListModel の判定が一致することを検証
    void evaluateMatchesRowAccessorsAndModel()
    {
        QList<KifuAnalysisRow> cases;

        // 開始局面
        KifuAnalysisRow root;
        root.ply = 0;
        cases.append(root);

        // 定跡手
        KifuAnalysisRow bookRow;
        bookRow.ply = 1;
        bookRow.book = true;
        bookRow.previousEvaluation = UsiScore::cp(0);
        bookRow.evaluation = UsiScore::cp(-500);
        cases.append(bookRow);

        const QString blackTurnSfen = SfenUtils::hirateSfen();
        QString whiteTurnSfen = SfenUtils::hirateSfen();
        whiteTurnSfen.replace(QStringLiteral(" b "), QStringLiteral(" w "));

        // 最善手一致（評価値差があっても損失0・Best）
        KifuAnalysisRow bestRow;
        bestRow.ply = 1;
        bestRow.lastUsiMove = QStringLiteral("7g7f");
        bestRow.candidateUsi = QStringLiteral("7g7f");
        bestRow.beforeSfen = blackTurnSfen;
        bestRow.candidateSfen = blackTurnSfen;
        bestRow.previousEvaluation = UsiScore::cp(0);
        bestRow.evaluation = UsiScore::cp(-400);
        cases.append(bestRow);

        // 疑問手（後手番で +350 悪化）
        KifuAnalysisRow mistakeRow;
        mistakeRow.ply = 2;
        mistakeRow.lastUsiMove = QStringLiteral("3c3d");
        mistakeRow.candidateUsi = QStringLiteral("8c8d");
        mistakeRow.beforeSfen = whiteTurnSfen;
        mistakeRow.candidateSfen = whiteTurnSfen;
        mistakeRow.previousEvaluation = UsiScore::cp(0);
        mistakeRow.evaluation = UsiScore::cp(350);
        cases.append(mistakeRow);

        // 詰み逃し（先手番で詰み評価が消滅）
        KifuAnalysisRow missedMate;
        missedMate.ply = 3;
        missedMate.lastUsiMove = QStringLiteral("2g2f");
        missedMate.candidateUsi = QStringLiteral("5g5f");
        missedMate.beforeSfen = blackTurnSfen;
        missedMate.candidateSfen = blackTurnSfen;
        missedMate.previousEvaluation = UsiScore::mate(5);
        missedMate.evaluation = UsiScore::cp(100);
        cases.append(missedMate);

        KifuAnalysisListModel model;
        for (int i = 0; i < cases.size(); ++i) {
            const KifuAnalysisRow& row = cases.at(i);
            const KifuAnalysisRow::Evaluation ev = row.evaluate();
            QCOMPARE(ev.mover, row.mover());
            QCOMPARE(ev.winRateLoss, row.winRateLoss());
            QCOMPARE(ev.mateSwing, row.mateSwing());
            QCOMPARE(ev.moveQuality, row.moveQuality());
            QCOMPARE(ev.verdict, row.verdict());

            model.appendRow(row);
            const QModelIndex verdictIdx = model.index(i, KifuAnalysisListModel::QualityColumn);
            const QModelIndex lossIdx = model.index(i, KifuAnalysisListModel::LossColumn);
            QCOMPARE(model.data(verdictIdx, KifuAnalysisListModel::VerdictRole).toInt(), static_cast<int>(ev.verdict));
            QCOMPARE(model.data(lossIdx, Qt::DisplayRole).toString(), KifuAnalysisListModel::lossText(row));
        }
    }
};

QTEST_MAIN(TestAnalysisResults)
#include "tst_analysis_results.moc"
