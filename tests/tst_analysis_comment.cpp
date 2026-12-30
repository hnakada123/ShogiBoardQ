/// @file tst_analysis_comment.cpp
/// @brief 棋譜解析の結果を棋譜のコメントに残す（AnalysisComment・KifuAnalysisCommentController）のテスト
///
/// コメントの行と解析結果の値の対応、利用者が書いた文を残すこと、保存した棋譜を開くと同じ結果の表に戻ることを確かめる。

#include <QTest>

#include <QAction>
#include <QElapsedTimer>
#include <QLabel>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QStatusBar>
#include <QTimer>

#include <memory>

#include "analysiscomment.h"
#include "analysisresultspanel.h"
#include "appactivitystate.h"
#include "branchtree_test_util.h"
#include "enginedisplaypresenter.h"
#include "engineslots.h"
#include "evaluationchartwidget.h"
#include "evaluationgraphpresenter.h"
#include "evaluationseries.h"
#include "fontsizehelper.h"
#include "kifuanalysiscommentcontroller.h"
#include "kifuanalysiscontroller.h"
#include "kifuanalysiscontrolbar.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysissession.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "kifuexport.h"
#include "kifuexportmetadata.h"
#include "kifuloader.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "operationpolicy.h"
#include "pendingdocumenteditors.h"
#include "settingscommon.h"
#include "sfenutils.h"
#include "usiposition.h"

namespace {

QString hirate() { return SfenUtils::hirateSfen(); }

AnalysisComment sample(const UsiScore& score, const QString& usiPv = QStringLiteral("7g7f 3c3d 8h2b+ 3a2b B*4e"))
{
    AnalysisComment c;
    c.blackScore = score;
    c.pv = PvText::play(hirate(), usiPv);
    c.depth = 24;
    c.engineName = QStringLiteral("Test Engine 1.0");
    return c;
}

UsiScore unknownMate(bool blackWins)
{
    UsiScore s;
    s.kind = UsiScore::Kind::Mate;
    s.mateWin = blackWins;
    return s;
}

/// 棋譜と、棋譜解析の結果のパネル・コメントに残す部品（アプリと同じつなぎ方）
struct Fixture {
    KifuDocument document;
    KifuNavigationState nav{document.tree()};
    KifuNavigationController navController{&nav};
    KifuLoader loader{&document};
    AppActivityState activity;
    EngineSlots engines;
    KifuAnalysisSession session{KifuAnalysisSession::Deps{&engines, &activity, nullptr}};
    KifuAnalysisListModel model;
    AnalysisResultsPanel panel;
    EvaluationChartWidget chart;
    EvaluationGraphPresenter graph{{&chart, &nav, nullptr}};
    PendingDocumentEditors pending;
    QStatusBar statusBar;
    OperationPolicy policy{OperationPolicy::Deps{&activity, nullptr, nullptr}};
    std::unique_ptr<KifuAnalysisController> analysis;
    std::unique_ptr<KifuAnalysisCommentController> comments;
    std::unique_ptr<EngineDisplayPresenter> display;

    Fixture()
    {
        KifuAnalysisController::Deps ad;
        ad.session = &session;
        ad.analysisModel = &model;
        ad.resultsPanel = &panel;
        ad.navState = &nav;
        ad.navController = &navController;
        ad.evalGraph = &graph;
        analysis = std::make_unique<KifuAnalysisController>(ad);

        KifuAnalysisCommentController::Deps cd;
        cd.document = &document;
        cd.analysisModel = &model;
        cd.analysis = analysis.get();
        cd.resultsPanel = &panel;
        cd.policy = &policy;
        cd.pendingEditors = &pending;
        cd.statusBar = &statusBar;
        comments = std::make_unique<KifuAnalysisCommentController>(cd);

        // 前の棋譜の結果を消す部品も本体と同じにする（消す・エンジン名を戻す知らせとの順番を確かめる）
        EngineDisplayPresenter::Deps dd;
        dd.engines = &engines;
        dd.document = &document;
        dd.evalGraph = &graph;
        dd.analysisModel = &model;
        display = std::make_unique<EngineDisplayPresenter>(dd);
        QObject::connect(&document, &KifuDocument::replaced, &graph, &EvaluationGraphPresenter::clear);
        QObject::connect(&document, &KifuDocument::replaced, display.get(), &EngineDisplayPresenter::clearAll);
        QObject::connect(&document, &KifuDocument::recordOpened,
                         comments.get(), &KifuAnalysisCommentController::showRecordedResults);
        QObject::connect(&panel, &AnalysisResultsPanel::recordRequested,
                         comments.get(), &KifuAnalysisCommentController::openMenu);
    }

    /// 8手の棋譜（▲７六歩△１四歩▲２二角成…。途中に悪手・同の手・駒打ちがある）と変化1つを開く
    bool loadRecord()
    {
        return loader.loadText(QStringLiteral(
            "手合割：平手\n"
            "手数----指手---------消費時間--\n"
            "   1 ７六歩(77)   ( 0:01/00:00:01)\n"
            "*自分のコメント\n"
            "   2 ３四歩(33)   ( 0:02/00:00:02)\n"
            "   3 ２二角成(88) ( 0:03/00:00:04)\n"
            "   4 同　銀(31)   ( 0:04/00:00:06)\n"
            "   5 ４五角打     ( 0:05/00:00:09)\n"
            "   6 ６二玉(51)   ( 0:06/00:00:12)\n"
            "   7 ３四角(45)   ( 0:07/00:00:16)\n"
            "   8 投了\n"
            "\n"
            "変化：3手\n"
            "   3 ２六歩(27)   ( 0:01/00:00:02)\n"));
    }

    static PlyAnalysis result(int ply, const RecordLine& line, const UsiScore& score, const QString& pv, int depth = 20)
    {
        PlyAnalysis r;
        r.ply = ply;
        r.blackScore = score;
        r.pv = PvText::play(UsiPosition::sfenOf(line.sfenAt(ply)), pv, line.destinationOf(ply));
        r.depth = depth;
        return r;
    }

    /// 本譜を解析したことにする（定跡・悪手・最善手・詰みの局面を含む）
    void analyzeMainLine()
    {
        const RecordLine line = document.tree()->mainRecordLine();
        QList<PlyAnalysis> results;
        PlyAnalysis opening;
        opening.ply = 0;
        opening.book = true;
        results << opening
                << result(1, line, UsiScore::cp(52), QStringLiteral("3c3d 2g2f 8c8d"))
                << result(2, line, UsiScore::cp(60), QStringLiteral("2g2f 8c8d 2f2e"))
                << result(3, line, UsiScore::cp(-120), QStringLiteral("3a2b B*4e 6a5b"))
                << result(4, line, UsiScore::cp(-130), QStringLiteral("7i8h 6c6d"))
                << result(5, line, UsiScore::cp(-800), QStringLiteral("6a5b 4e3d"))
                << result(6, line, UsiScore::mate(5), QStringLiteral("4e6c+ 7a6b"))
                << result(7, line, UsiScore::cp(40), QStringLiteral("resign"));
        analysis->showStoredResults(line, KifuAnalysisController::LineInfo::of(document.tree()->mainLine()), results,
                                    QStringLiteral("Test Engine 1.0"));
    }

    KifuBranchNode* mainNode(int ply) const { return TestTree::findByPlyOnMainLine(*document.tree(), ply); }

    /// 結果の表の全部のセルと、行の判定
    QStringList table() const
    {
        QStringList cells;
        for (int row = 0; row < model.rowCount(); ++row) {
            for (int column = 0; column < model.columnCount(); ++column)
                cells << model.index(row, column).data().toString();
            const KifuAnalysisRow* r = model.row(row);
            cells << QString::number(static_cast<int>(r->verdict())) << r->pv.usiText() << r->sfen
                  << QString::number(r->depth) << KifuAnalysisListModel::judgementText(r->evaluation);
        }
        return cells;
    }

    QStringList exported(KifuFormat format) const
    {
        KifuExportMetadata ctx;
        ctx.gameInfoItems = document.header();
        ctx.startSfen = document.startSfen();
        return KifuExport::lines(*document.tree(), ctx, format);
    }
};

} // namespace

class TestAnalysisComment : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QVERIFY(SettingsCommon::resetAllSettings()); }

    // ============================================================
    // AnalysisComment（コメントの行と値）
    // ============================================================

    void writesOneItemPerLine()
    {
        AnalysisComment c = sample(UsiScore::cp(-320));
        c.judgement = QStringLiteral("悪手（勝率 -24.0%）");
        c.bestMove = QStringLiteral("▲２四歩(25)");
        QCOMPARE(c.lines(), QStringList({QStringLiteral("#判定=悪手（勝率 -24.0%）"),
                                         QStringLiteral("#最善手=▲２四歩(25)"),
                                         QStringLiteral("#評価値=-320"),
                                         QStringLiteral("#読み筋=▲７六歩(77)△３四歩(33)▲２二角成(88)△同銀(31)▲４五角打"),
                                         QStringLiteral("#深さ=24"),
                                         QStringLiteral("#エンジン=Test Engine 1.0")}));
        QVERIFY(AnalysisComment{}.lines().isEmpty());
    }

    void readsBackWhatItWrote_data()
    {
        QTest::addColumn<UsiScore>("score");
        QTest::addColumn<QString>("line");
        QTest::newRow("cp") << UsiScore::cp(1234) << QStringLiteral("#評価値=1234");
        QTest::newRow("zero") << UsiScore::cp(0) << QStringLiteral("#評価値=0");
        QTest::newRow("black-mates") << UsiScore::mate(5) << QStringLiteral("#詰み=先手勝ち:5手");
        QTest::newRow("white-mates") << UsiScore::mate(-12) << QStringLiteral("#詰み=後手勝ち:12手");
        QTest::newRow("black-mates-unknown") << unknownMate(true) << QStringLiteral("#詰み=先手勝ち");
        QTest::newRow("white-mates-unknown") << unknownMate(false) << QStringLiteral("#詰み=後手勝ち");
        // 手番側（先手）が詰んでいる局面は "mate 0"
        QTest::newRow("mated") << UsiScore::mate(0) << QStringLiteral("#詰み=後手勝ち:0手");
        QTest::newRow("mated-white") << UsiScore::mate(0).negated() << QStringLiteral("#詰み=先手勝ち:0手");
    }

    void readsBackWhatItWrote()
    {
        QFETCH(UsiScore, score);
        QFETCH(QString, line);
        const AnalysisComment written = sample(score);
        QVERIFY2(written.lines().contains(line), qPrintable(written.lines().join(QLatin1Char('\n'))));
        const auto read = AnalysisComment::parse(written.appendedTo(QStringLiteral("一言")), hirate());
        QVERIFY(read);
        QCOMPARE(read->blackScore, score);
        QCOMPARE(read->pv, written.pv);
        QCOMPARE(read->depth, 24);
        QCOMPARE(read->engineName, written.engineName);
        QVERIFY(!read->book);
    }

    void readsBackBookAndDeclarations()
    {
        AnalysisComment book;
        book.book = true;
        book.engineName = QStringLiteral("E");
        QCOMPARE(book.lines(), QStringList({QStringLiteral("#判定=定跡"), QStringLiteral("#エンジン=E")}));
        const auto readBook = AnalysisComment::parse(book.lines().join(QLatin1Char('\n')), hirate());
        QVERIFY(readBook && readBook->book && readBook->blackScore.isNone());

        for (const QString& pv : {QStringLiteral("resign"), QStringLiteral("7g7f win"), QStringLiteral("7g7f 3c3d resign")}) {
            const AnalysisComment written = sample(UsiScore::cp(10), pv);
            const auto read = AnalysisComment::parse(written.lines().join(QLatin1Char('\n')), hirate());
            QVERIFY(read);
            QCOMPARE(read->pv.usiMoves(), written.pv.usiMoves());
            QCOMPARE(read->pv.declaration(), written.pv.declaration());
        }
    }

    /// 書き込む・書き直す・消すで、利用者が書いた文は変わらない
    void keepsTextWrittenByUser_data()
    {
        QTest::addColumn<QString>("own");
        QTest::newRow("empty") << QString();
        QTest::newRow("one-line") << QStringLiteral("ここが敗着");
        QTest::newRow("blank-lines") << QStringLiteral("一行目\n\n三行目");
        // 「#」や「=」で始まる・含む文も、解析の項目でなければ利用者の文
        QTest::newRow("looks-similar") << QStringLiteral("#感想=次は▲２四歩\n#\n=\n評価値=100 と出た\n＃評価値=3");
    }

    void keepsTextWrittenByUser()
    {
        QFETCH(QString, own);
        QVERIFY(!AnalysisComment::isIn(own));
        const QString first = sample(UsiScore::cp(100)).appendedTo(own);
        QVERIFY(AnalysisComment::isIn(first));
        QVERIFY(first.startsWith(own));
        const QString second = sample(UsiScore::cp(-55)).appendedTo(first);
        QCOMPARE(second.count(QStringLiteral("#評価値=")), 1);
        QVERIFY(second.contains(QStringLiteral("#評価値=-55")));
        QCOMPARE(AnalysisComment::removedFrom(first), own);
        QCOMPARE(AnalysisComment::removedFrom(second), own);
    }

    /// ShogiHome が書いた解析のコメント（移動元の無い読み筋・ノード数・形勢の語）を読む
    void readsShogiHomeComment()
    {
        const QString comment = QStringLiteral("互角\n#評価値=78\n#読み筋=▲２六歩△８四歩▲２五歩△８五歩▲７八金\n"
                                               "#深さ=20\n#ノード数=1234567\n#エンジン=Suisho5\n");
        const auto read = AnalysisComment::parse(comment, hirate());
        QVERIFY(read);
        QCOMPARE(read->blackScore, UsiScore::cp(78));
        QCOMPARE(read->pv.usiText(), QStringLiteral("2g2f 8c8d 2f2e 8d8e 6i7h"));
        QCOMPARE(read->depth, 20);
        QCOMPARE(read->engineName, QStringLiteral("Suisho5"));
        QCOMPARE(AnalysisComment::removedFrom(comment), QStringLiteral("互角\n"));

        // 対局者のエンジンの評価値（"*評価値="）は解析の結果ではない
        QVERIFY(!AnalysisComment::parse(QStringLiteral("*評価値=100\n*読み筋=▲７六歩"), hirate()));
    }

    /// 最初の手は、直前の手と同じマスへの手でもマスを書く（ShogiHome は直前の手なしで読む）。読むときは「同」も読む
    void writesFirstMoveWithSquare()
    {
        Position board = *Position::fromSfen(hirate());
        for (const QString& usi : {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("8h2b+")})
            QVERIFY(board.apply(*UsiMove::parse(usi)));
        const QString sfen = board.toSfen();
        const BoardSquare lastTo{2, 2};
        AnalysisComment c;
        c.blackScore = UsiScore::cp(1);
        c.pv = PvText::play(sfen, QStringLiteral("3a2b B*4e"), lastTo);
        QCOMPARE(c.lines().at(1), QStringLiteral("#読み筋=△２二銀(31)▲４五角打"));
        for (const QString& text : {QStringLiteral("△２二銀(31)▲４五角打"), QStringLiteral("△同　銀(31) ▲４五角打"), QStringLiteral("☖同銀☗４五角")}) {
            const auto read = AnalysisComment::parse(QStringLiteral("#読み筋=") + text, sfen, lastTo);
            QVERIFY2(read, qPrintable(text));
            QCOMPARE(read->pv, c.pv);
        }
    }

    /// 同じ駒が2枚動ける手は、移動元のとおりに読む
    void readsMoveFromWrittenSource()
    {
        for (const QString& usi : {QStringLiteral("4i5h"), QStringLiteral("6i5h")}) {
            const AnalysisComment written = sample(UsiScore::cp(1), usi);
            const auto read = AnalysisComment::parse(written.lines().join(QLatin1Char('\n')), hirate());
            QVERIFY(read);
            QCOMPARE(read->pv.usiText(), usi);
        }
    }

    void ignoresBrokenValues()
    {
        for (const QString& comment : {QStringLiteral("#評価値="), QStringLiteral("#評価値=abc"), QStringLiteral("#評価値=nan"),
                                       QStringLiteral("#評価値=1e30"), QStringLiteral("#詰み=5手"), QStringLiteral("#深さ=3"),
                                       QStringLiteral("#読み筋=▲７六歩(99)"), QStringLiteral("#読み筋=△７六歩(77)"),
                                       QStringLiteral("#読み筋=▲７五歩(77)"), QStringLiteral("#読み筋=xyz"), QString()}) {
            QVERIFY2(!AnalysisComment::parse(comment, hirate()), qPrintable(comment));
        }
        // 途中から指せない読み筋は、指せるところまで
        const auto partial = AnalysisComment::parse(QStringLiteral("#読み筋=▲７六歩(77)△５五角打▲２六歩(27)"), hirate());
        QVERIFY(partial);
        QCOMPARE(partial->pv.usiText(), QStringLiteral("7g7f"));
        // 終わりのない読み筋を際限なく指さない
        QString endless = QStringLiteral("#読み筋=");
        for (int i = 0; i < 5000; ++i) endless += QStringLiteral("▲５八玉(59)△５二玉(51)▲５九玉(58)△５一玉(52)");
        const auto bounded = AnalysisComment::parse(endless, hirate());
        QVERIFY(bounded);
        QCOMPARE(bounded->pv.moveCount(), 512);
        QVERIFY(!AnalysisComment::parse(QStringLiteral("#読み筋=▲７六歩(77)"), QStringLiteral("broken")));
    }

    // ============================================================
    // KifuAnalysisCommentController（書き込む・消す・開いた棋譜から戻す）
    // ============================================================

    void writesResultsToAnalyzedLine()
    {
        Fixture f;
        QVERIFY(f.loadRecord());
        QVERIFY(!f.panel.recordButton()->isEnabled());
        QCOMPARE(f.comments->writeToRecord(), 0);
        f.analyzeMainLine();
        QVERIFY(f.panel.recordButton()->isEnabled());
        QVERIFY(!f.document.isModified());
        QCOMPARE(f.comments->recordedCount(), 0);

        QCOMPARE(f.comments->writeToRecord(), 8);
        QCOMPARE(f.comments->recordedCount(), 8);
        QVERIFY(f.document.isModified());
        QCOMPARE(f.mainNode(0)->comment(), QStringLiteral("#判定=定跡\n#エンジン=Test Engine 1.0"));
        // 利用者のコメントの後に書く
        QVERIFY(f.mainNode(1)->comment().startsWith(QStringLiteral("自分のコメント\n#評価値=52\n#読み筋=△３四歩(33)")));
        const QString bad = f.mainNode(3)->comment();
        QVERIFY2(bad.startsWith(QStringLiteral("#判定=緩手（勝率 -7.5%）\n#最善手=▲２六歩(27)\n#評価値=-120\n#読み筋=△２二銀(31)▲４五角打")),
                 qPrintable(bad));
        QVERIFY(f.mainNode(4)->comment().startsWith(QStringLiteral("#判定=最善手\n#評価値=-130")));
        QVERIFY(f.mainNode(5)->comment().startsWith(QStringLiteral("#判定=悪手（勝率 -23.7%）")));
        QVERIFY(f.mainNode(6)->comment().startsWith(QStringLiteral("#判定=悪手（詰まされる）")));
        QVERIFY(f.mainNode(6)->comment().contains(QStringLiteral("#詰み=先手勝ち:5手")));
        QVERIFY(f.mainNode(7)->comment().startsWith(QStringLiteral("#判定=悪手（詰み逃し）")));
        QVERIFY(f.mainNode(7)->comment().contains(QStringLiteral("#読み筋=△投了")));
        // 投了の行と、解析していない変化には書かない
        QVERIFY(f.mainNode(8)->comment().isEmpty());
        QVERIFY(f.mainNode(2)->childAt(1)->comment().isEmpty());

        // もう一度書き込んでも増えない
        const QString before = f.mainNode(3)->comment();
        QCOMPARE(f.comments->writeToRecord(), 8);
        QCOMPARE(f.mainNode(3)->comment(), before);
    }

    /// 書き込んだ棋譜を書き出して開き直すと、解析し直さなくても同じ結果の表と評価値グラフになる
    void savedRecordShowsSameResults_data()
    {
        QTest::addColumn<int>("format");
        QTest::newRow("kif") << static_cast<int>(KifuFormat::Kif);
        QTest::newRow("ki2") << static_cast<int>(KifuFormat::Ki2);
        QTest::newRow("csa") << static_cast<int>(KifuFormat::Csa);
        QTest::newRow("jkf") << static_cast<int>(KifuFormat::Jkf);
    }

    void savedRecordShowsSameResults()
    {
        QFETCH(int, format);
        Fixture f;
        QVERIFY(f.loadRecord());
        f.analyzeMainLine();
        QStringList table = f.table();
        const auto points = f.graph.series()->scores(0);
        f.comments->writeToRecord();
        const QString text = f.exported(static_cast<KifuFormat>(format)).join(QLatin1Char('\n'));

        QVERIFY(f.loader.loadText(QStringLiteral("手合割：平手\n   1 ２六歩(27)\n")));
        QCOMPARE(f.model.rowCount(), 0);
        QCOMPARE(f.panel.runState(), AnalysisResultsPanel::RunState::Idle);

        QVERIFY(f.loader.loadText(text));
        if (static_cast<KifuFormat>(format) == KifuFormat::Csa) {
            // CSA は変化を書けないので、分岐の印だけが無くなる
            QVERIFY(table.removeAll(QStringLiteral("   3 ▲２二角成(88)+")) == 1);
            QStringList withoutMark = f.table();
            QVERIFY(withoutMark.removeAll(QStringLiteral("   3 ▲２二角成(88)")) == 1);
            QCOMPARE(withoutMark, table);
        } else {
            QCOMPARE(f.table(), table);
        }
        QCOMPARE(f.graph.series()->scores(0), points);
        QCOMPARE(f.panel.runState(), AnalysisResultsPanel::RunState::Stored);
        QCOMPARE(f.analysis->engineName(), QStringLiteral("Test Engine 1.0"));
        QCOMPARE(f.graph.series()->name(0), QStringLiteral("Test Engine 1.0"));
        QCOMPARE(f.graph.series()->analysisLineEnd(), f.analysis->lineEndNodeId());
        QVERIFY(!f.document.isModified());
        // 結果の行と棋譜の手が結び付いている
        f.navController.goToPlyOnLine(f.analysis->lineEndNodeId(), 5);
        QCOMPARE(f.panel.view()->currentIndex().row(), 5);
        // 開いた棋譜からも書き直せる
        QCOMPARE(f.comments->writeToRecord(), 8);
        QVERIFY(f.mainNode(1)->comment().startsWith(QStringLiteral("自分のコメント\n#評価値=52")));
    }

    /// 操作列は、狭いドックでは進み具合の棒を先に縮め（入らなければ隠し）、状態の文を読めるままにする
    void statusStaysReadableInNarrowDock()
    {
        FontSizeHelper fontSize(FontSizeHelper::Config{10, 6, 24, 1, {}});
        // ドックの中と同じく、親の中に置く（単体のウィンドウだと、今出している部品の幅が最小になる）
        QWidget host;
        host.resize(1300, 100);
        KifuAnalysisControlBar bar(&fontSize, &host);
        bar.begin(104, QStringLiteral("Test Engine 1.0"), 0);
        bar.finish(true, 104);
        const auto* status = bar.findChild<QLabel*>(QStringLiteral("analysisStatusLabel"));
        const auto* progress = bar.findChild<QProgressBar*>(QStringLiteral("analysisProgressBar"));
        QVERIFY(status && progress);

        bar.resize(1200, bar.sizeHint().height());
        host.show();
        QVERIFY(QTest::qWaitForWindowExposed(&host));
        QCOMPARE(progress->width(), 160);
        // 文は棒のすぐ前に置く（前に出していた長い文の幅を残さない）
        const int textWidth = status->fontMetrics().horizontalAdvance(status->text());
        QVERIFY(status->width() >= textWidth);
        QVERIFY2(status->width() <= textWidth + 8, qPrintable(QStringLiteral("%1 > %2").arg(status->width()).arg(textWidth)));

        const auto* help = bar.findChild<QPushButton*>(QStringLiteral("analysisHelpButton"));
        QVERIFY(help && help->isVisible());
        const int others = bar.width() - progress->width() - bar.findChild<QLabel*>(QStringLiteral("analysisEngineLabel"))->width();
        bar.resize(others + 60, bar.height());
        QTRY_VERIFY(progress->width() < 160);
        QVERIFY(progress->isVisible());
        QVERIFY(progress->width() >= 48);
        QVERIFY(status->width() >= status->sizeHint().width());

        // 最も狭い幅（ドックの最小の幅）では、棒と「判定の基準」（まとめの「?」と同じ）を隠す
        const int minimum = bar.minimumSizeHint().width();
        bar.resize(minimum, bar.height());
        QTRY_VERIFY(!progress->isVisible());
        QVERIFY(!help->isVisible());
        QVERIFY2(status->width() >= qMin(112, status->sizeHint().width()), qPrintable(QString::number(status->width())));
        // 解析を始めても、最小の幅は変わらない
        bar.begin(104, QStringLiteral("Test Engine 1.0"), 0);
        QCOMPARE(bar.minimumSizeHint().width(), minimum);
        QVERIFY2(status->width() >= qMin(112, status->sizeHint().width()), qPrintable(QString::number(status->width())));
    }

    /// 新しい対局・局面の読み込みでは、前の結果が消えたままになる
    void newGameShowsNoResults()
    {
        Fixture f;
        QVERIFY(f.loadRecord());
        f.analyzeMainLine();
        f.comments->writeToRecord();
        f.document.startNew(hirate());
        QCOMPARE(f.model.rowCount(), 0);
        QVERIFY(f.graph.series()->isEmpty());
        QVERIFY(!f.panel.recordButton()->isEnabled());
    }

    /// 途中の手だけに結果のある棋譜は、その範囲を出す（間の結果の無い局面は評価値の無い行）
    void partialResultsAreShownInRange()
    {
        Fixture f;
        QVERIFY(f.loadRecord());
        f.document.setComment(f.mainNode(2), QStringLiteral("#評価値=60\n#読み筋=▲２六歩"));
        f.document.setComment(f.mainNode(3), QStringLiteral("一言"));
        f.document.setComment(f.mainNode(4), QStringLiteral("#評価値=-130"));
        f.comments->showRecordedResults();
        QCOMPARE(f.model.rowCount(), 3);
        QCOMPARE(f.model.row(0)->ply, 2);
        QCOMPARE(f.model.row(0)->pv.usiText(), QStringLiteral("2g2f"));
        QVERIFY(f.model.row(1)->evaluation.isNone());
        QCOMPARE(f.model.row(1)->candidateUsi, QStringLiteral("2g2f"));
        QVERIFY(!f.model.row(2)->winRateLoss());
        // 結果の無い局面には書かず、書いてあった文も変えない
        QCOMPARE(f.comments->writeToRecord(), 2);
        QCOMPARE(f.mainNode(3)->comment(), QStringLiteral("一言"));
    }

    void removesResultsFromWholeRecord()
    {
        Fixture f;
        QVERIFY(f.loadRecord());
        f.analyzeMainLine();
        f.comments->writeToRecord();
        KifuBranchNode* variation = f.mainNode(2)->childAt(1);
        f.document.setComment(variation, QStringLiteral("変化の感想\n#評価値=70"));
        QCOMPARE(f.comments->recordedCount(), 9);
        QCOMPARE(f.comments->removeFromRecord(false), 9);
        QCOMPARE(f.comments->recordedCount(), 0);
        QCOMPARE(f.mainNode(1)->comment(), QStringLiteral("自分のコメント"));
        QCOMPARE(variation->comment(), QStringLiteral("変化の感想"));
        QVERIFY(f.mainNode(3)->comment().isEmpty());
        // 結果の表は残るので、書き直せる
        QCOMPARE(f.model.rowCount(), 8);
        QCOMPARE(f.comments->writeToRecord(), 8);
    }

    /// 解析した変化に書く。変化を消した後は書かない
    void writesToAnalyzedVariation()
    {
        Fixture f;
        QVERIFY(f.loadRecord());
        KifuBranchNode* variation = f.mainNode(2)->childAt(1);
        const QList<KifuBranchNode*> path = f.document.tree()->pathToNode(variation);
        const RecordLine line = KifuBranchTree::toRecordLine(path);
        f.analysis->showStoredResults(line, KifuAnalysisController::LineInfo::of(path),
                                      {Fixture::result(2, line, UsiScore::cp(10), QStringLiteral("2g2f")),
                                       Fixture::result(3, line, UsiScore::cp(20), QStringLiteral("8c8d"))},
                                      QStringLiteral("E"));
        QCOMPARE(f.comments->writeToRecord(), 2);
        QVERIFY(variation->comment().startsWith(QStringLiteral("#判定=最善手\n#評価値=20")));
        QVERIFY(f.mainNode(3)->comment().isEmpty());
        f.document.tree()->removeSubtree(variation);
        QCOMPARE(f.comments->writableCount(), 0);
        QCOMPARE(f.comments->writeToRecord(), 0);
    }

    /// 棋譜を変えられない間は書かない・消さない
    void doesNothingWhileRecordIsLocked()
    {
        Fixture f;
        QVERIFY(f.loadRecord());
        f.analyzeMainLine();
        {
            const ActivityLease game = f.activity.begin(AppActivityState::Activity::DuringGame, nullptr);
            QVERIFY(!f.policy.canEditRecord());
            QCOMPARE(f.comments->writeToRecord(), 0);
            QCOMPARE(f.comments->removeFromRecord(false), 0);
            QVERIFY(f.mainNode(3)->comment().isEmpty());
        }
        QCOMPARE(f.comments->writeToRecord(), 8);
        f.panel.setRecordAllowed(false);
        QVERIFY(!f.panel.recordButton()->isEnabled());
        f.panel.setRecordAllowed(true);
        QVERIFY(f.panel.recordButton()->isEnabled());
    }

    /// コメント欄に書きかけの文は、書き込む前に棋譜に入れる
    void commitsPendingCommentFirst()
    {
        Fixture f;
        QVERIFY(f.loadRecord());
        f.analyzeMainLine();
        bool committed = false;
        f.pending.add(&f.document,
                      [&f, &committed]() {
                          f.document.setComment(f.mainNode(3), QStringLiteral("書きかけ"));
                          committed = true;
                      },
                      [&committed]() { return !committed; });
        QCOMPARE(f.comments->writeToRecord(), 8);
        QVERIFY(f.mainNode(3)->comment().startsWith(QStringLiteral("書きかけ\n#判定=緩手")));
    }

    void buttonOpensMenuWithCounts()
    {
        Fixture f;
        QVERIFY(f.loadRecord());
        f.analyzeMainLine();
        f.panel.resize(1100, 400);
        f.panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&f.panel));
        QStringList texts;
        QList<bool> enabled;
        QTimer::singleShot(100, &f.panel, [&]() {
            auto* menu = f.panel.findChild<QMenu*>(QStringLiteral("analysisRecordMenu"));
            if (!menu) return;
            const QList<QAction*> actions = menu->actions();
            for (const QAction* action : actions) {
                texts << action->text();
                enabled << action->isEnabled();
            }
            menu->findChild<QAction*>(QStringLiteral("analysisWriteComments"))->trigger();
            menu->close();
        });
        f.panel.recordButton()->click();
        QCOMPARE(texts.size(), 2);
        QVERIFY2(texts.first().contains(QLatin1Char('8')), qPrintable(texts.first()));
        QCOMPARE(enabled, QList<bool>({true, false}));
        QCOMPARE(f.comments->recordedCount(), 8);
    }

    /// 長い棋譜でも、開いたときに画面が長く止まらない
    void longRecordOpensQuickly()
    {
        Fixture f;
        QStringList text{QStringLiteral("手合割：平手")};
        const QStringList cycle{QStringLiteral("５八玉(59)"), QStringLiteral("５二玉(51)"), QStringLiteral("５九玉(58)"),
                                QStringLiteral("５一玉(52)")};
        const QStringList replies{QStringLiteral("△５二玉(51)▲５九玉(58)"), QStringLiteral("▲５九玉(58)△５一玉(52)"),
                                  QStringLiteral("△５一玉(52)▲５八玉(59)"), QStringLiteral("▲５八玉(59)△５二玉(51)")};
        for (int ply = 1; ply <= 1000; ++ply) {
            text << QStringLiteral("%1 %2").arg(ply).arg(cycle.at((ply - 1) % 4));
            text << QStringLiteral("*#評価値=%1").arg((ply * 37) % 900) << QStringLiteral("*#読み筋=") + replies.at((ply - 1) % 4);
        }
        QElapsedTimer timer;
        timer.start();
        QVERIFY(f.loader.loadText(text.join(QLatin1Char('\n'))));
        qInfo() << "1000 plies restored in" << timer.elapsed() << "ms";
        QCOMPARE(f.model.rowCount(), 1000);
        QCOMPARE(f.model.row(999)->pv.moveCount(), 2);
    }
};

QTEST_MAIN(TestAnalysisComment)
#include "tst_analysis_comment.moc"
