/// @file tst_joseki_tree.cpp
/// @brief 定跡ツリー構築（BFS・合流・循環・上限・オンザフライ・キャンセル）および UI/コントローラ統合テスト

#include <QtTest>

#include "appactivitystate.h"
#include "aperybookcodec.h"
#include "boardinteractioncontroller.h"
#include "boardmovecontroller.h"
#include "branchtreeeditcontroller.h"
#include "elidelabel.h"
#include "enginemovevalidator.h"
#include "gamechannel.h"
#include "gamechannels.h"
#include "gameboard.h"
#include "josekibookfile.h"
#include "josekibookview.h"
#include "josekibooksession.h"
#include "josekisettings.h"
#include "josekitree.h"
#include "josekitreekifubridge.h"
#include "josekitreenodeitem.h"
#include "josekitreerows.h"
#include "josekitreeview.h"
#include "josekitreewindow.h"
#include "josekitreewindowcontroller.h"
#include "kifubranchtree.h"
#include "kifunavigationcontroller.h"
#include "kifunavigationstate.h"
#include "notificationpresenter.h"
#include "operationpolicy.h"
#include "positioneditsession.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "shogiview.h"

#include <QAction>
#include <QDockWidget>
#include <QElapsedTimer>
#include <QFile>
#include <QGraphicsScene>
#include <QGraphicsSimpleTextItem>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>
#include <deque>
#include <functional>
#include <memory>
#include <QSignalSpy>
#include <QTemporaryDir>

namespace {

JosekiMove makeMove(const QString &usi, int frequency, int value = 0, int depth = 0,
                    const QString &comment = QString(), const std::optional<QString> &nextMove = std::nullopt)
{
    JosekiMove m;
    m.move = usi;
    m.nextMove = nextMove;
    m.frequency = frequency;
    m.value = value;
    m.depth = depth;
    m.comment = comment;
    return m;
}

QString sfenAfterMoves(const QString &startSfen, const QStringList &moves)
{
    QString sfen = startSfen;
    for (const QString &m : moves) sfen = Position::sfenAfter(sfen, m);
    return sfen;
}

struct AperyRecordSpec {
    quint64 key = 0;
    quint16 move16 = 0;
    quint16 count = 0;
    qint32 score = 0;
};

QByteArray buildAperyBinBytes(QList<AperyRecordSpec> records)
{
    std::stable_sort(records.begin(), records.end(), [](const AperyRecordSpec &a, const AperyRecordSpec &b) {
        return a.key < b.key;
    });
    QByteArray out(records.size() * 16, Qt::Uninitialized);
    for (qsizetype i = 0; i < records.size(); ++i) {
        uchar *p = reinterpret_cast<uchar *>(out.data()) + i * 16;
        qToLittleEndian<quint64>(records[i].key, p + 0);
        qToLittleEndian<quint16>(records[i].move16, p + 8);
        qToLittleEndian<quint16>(records[i].count, p + 10);
        qToLittleEndian<qint32>(records[i].score, p + 12);
    }
    return out;
}

/// 対局中の人間手番 1 手先着手テスト用の最小フェイク対局窓口
class FakeLocalChannel final : public GameChannel
{
public:
    MoveResult playMove(const UsiMove &move) override
    {
        playedMoves.append(move.toString());
        return MoveResult::Played;
    }
    void resign() override {}
    void breakOff() override {}
    void moveNow() override {}
    bool isInProgress() const override { return inProgress; }
    bool isHumanToMove() const override { return humanToMove; }
    bool canResign() const override { return humanToMove; }
    Turn sideToMove() const override { return Turn::Black; }
    bool acceptsDeclaration() const override { return false; }
    std::optional<NyugyokuJudgement::Result> declareNyugyoku() override { return std::nullopt; }
    bool hasHumanPlayer() const override { return true; }

    bool inProgress = true;
    bool humanToMove = true;
    QStringList playedMoves;
};

QAction *findMenuActionContaining(QMenu &menu, const QString &needle)
{
    for (QAction *action : menu.actions()) {
        if (action->text().contains(needle)) return action;
    }
    return nullptr;
}

} // namespace

class TestJosekiTree : public QObject
{
    Q_OBJECT

private:
    static QString hirate() { return SfenUtils::hirateSfen(); }

    /// 合流を含む標準的な定跡
    /// ▲7六歩(60,+40) / ▲2六歩(30,+20) / ▲5六歩(10,-10) / 非合法 ▲5四歩(5)
    /// ▲7六歩→△3四歩→▲2六歩 と ▲2六歩→△3四歩→▲7六歩 が同一局面へ合流し、その後に △8四歩
    static JosekiBook sampleBook()
    {
        JosekiBook book;
        book.putMove(hirate(), makeMove(QStringLiteral("7g7f"), 60, 40, 20, QStringLiteral("角道を開ける"), QStringLiteral("3c3d")));
        book.putMove(hirate(), makeMove(QStringLiteral("2g2f"), 30, 20, 18, QStringLiteral("飛車先を突く")));
        book.putMove(hirate(), makeMove(QStringLiteral("5g5f"), 10, -10, 14));
        book.putMove(hirate(), makeMove(QStringLiteral("5e5d"), 5, 0, 0)); // 非合法手

        book.putMove(sfenAfterMoves(hirate(), {"7g7f"}), makeMove(QStringLiteral("3c3d"), 50, -30, 20));
        book.putMove(sfenAfterMoves(hirate(), {"2g2f"}), makeMove(QStringLiteral("3c3d"), 25, -15, 18));
        book.putMove(sfenAfterMoves(hirate(), {"5g5f"}), makeMove(QStringLiteral("3c3d"), 8, 15, 14));

        book.putMove(sfenAfterMoves(hirate(), {"7g7f", "3c3d"}), makeMove(QStringLiteral("2g2f"), 40, 35, 22));
        book.putMove(sfenAfterMoves(hirate(), {"2g2f", "3c3d"}), makeMove(QStringLiteral("7g7f"), 20, 35, 22));
        book.putMove(sfenAfterMoves(hirate(), {"7g7f", "3c3d", "2g2f"}), makeMove(QStringLiteral("8c8d"), 35, -25, 22));
        book.putMove(sfenAfterMoves(hirate(), {"7g7f", "3c3d", "2g2f", "8c8d"}), makeMove(QStringLiteral("2f2e"), 30, 30, 24));
        return book;
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    /// 合流検出と明示展開、および循環（千日手ループ）の安全な停止
    void build_transpositionsAndCycles()
    {
        JosekiTree::Options opt;
        opt.rootSfen = hirate();
        opt.maxDepth = 6;
        opt.maxMovesPerPosition = 5;

        const JosekiTree::Snapshot snap = JosekiTree::build(sampleBook(), opt);
        QVERIFY(!snap.canceled);
        QVERIFY(!snap.truncated);
        QCOMPARE(snap.transpositionCount, 1);
        QCOMPARE(snap.cycleCount, 0);

        // 非合法手 5e5d は除外され、1手目は3手
        QCOMPARE(snap.nodes.constFirst().children.size(), 3);

        const int canonicalId = snap.findByPathKey(QStringLiteral("7g7f 3c3d 2g2f"));
        const int transId = snap.findByPathKey(QStringLiteral("2g2f 3c3d 7g7f"));
        QVERIFY(canonicalId > 0);
        QVERIFY(transId > 0);
        QVERIFY(!snap.nodes.at(canonicalId).isTransposition);
        QVERIFY(snap.nodes.at(transId).isTransposition);
        QCOMPARE(snap.nodes.at(transId).transpositionTargetId, canonicalId);
        // 既定では合流先の重複展開を行わない
        QVERIFY(snap.nodes.at(transId).children.isEmpty());
        QCOMPARE(snap.nodes.at(canonicalId).children.size(), 1);

        // expandTranspositionPaths を指定すると合流ノードの先も明示展開できる
        opt.expandTranspositionPaths.insert(QStringLiteral("2g2f 3c3d 7g7f"));
        const JosekiTree::Snapshot expanded = JosekiTree::build(sampleBook(), opt);
        const int expandedTransId = expanded.findByPathKey(QStringLiteral("2g2f 3c3d 7g7f"));
        QVERIFY(expandedTransId > 0);
        QCOMPARE(expanded.nodes.at(expandedTransId).children.size(), 1);

        // 循環（2h3h -> 8b7b -> 3h2h -> 7b8b で初期局面へ戻る）が安全に止まること
        JosekiBook cyclicBook;
        cyclicBook.putMove(hirate(), makeMove(QStringLiteral("2h3h"), 10));
        cyclicBook.putMove(sfenAfterMoves(hirate(), {"2h3h"}), makeMove(QStringLiteral("8b7b"), 10));
        cyclicBook.putMove(sfenAfterMoves(hirate(), {"2h3h", "8b7b"}), makeMove(QStringLiteral("3h2h"), 10));
        cyclicBook.putMove(sfenAfterMoves(hirate(), {"2h3h", "8b7b", "3h2h"}), makeMove(QStringLiteral("7b8b"), 10));

        JosekiTree::Options cycOpt;
        cycOpt.rootSfen = hirate();
        cycOpt.maxDepth = 12;
        const JosekiTree::Snapshot cycSnap = JosekiTree::build(cyclicBook, cycOpt);
        QCOMPARE(cycSnap.cycleCount, 1);
        const int backId = cycSnap.findByPathKey(QStringLiteral("2h3h 8b7b 3h2h 7b8b"));
        QVERIFY(backId > 0);
        QVERIFY(cycSnap.nodes.at(backId).isCycle);
        QVERIFY(cycSnap.nodes.at(backId).children.isEmpty());
    }

    /// 幅優先（BFS）展開＋ハード上限でルート近傍の主要分岐が欠落しないこと
    void build_bfsOrderAndNodeLimit()
    {
        // 初期局面から3分岐し、各枝が深い定跡を作る
        JosekiBook book;
        const QStringList firstMoves = {QStringLiteral("7g7f"), QStringLiteral("2g2f"), QStringLiteral("5g5f")};
        for (const QString &m1 : firstMoves) {
            book.putMove(hirate(), makeMove(m1, 10));
            const QString s1 = Position::sfenAfter(hirate(), m1);
            // 各枝の下に多数の手をぶら下げる
            const QStringList replies = {QStringLiteral("3c3d"), QStringLiteral("8c8d"), QStringLiteral("4c4d"),
                                         QStringLiteral("5c5d"), QStringLiteral("6c6d"), QStringLiteral("7c7d"),
                                         QStringLiteral("9c9d"), QStringLiteral("1c1d")};
            for (const QString &r : replies) {
                book.putMove(s1, makeMove(r, 10));
                const QString s2 = Position::sfenAfter(s1, r);
                const QStringList thirds = {QStringLiteral("1g1f"), QStringLiteral("3g3f"), QStringLiteral("4g4f"),
                                            QStringLiteral("6g6f"), QStringLiteral("9g9f"), QStringLiteral("8g8f")};
                for (const QString &t : thirds) {
                    book.putMove(s2, makeMove(t, 10));
                }
            }
        }

        JosekiTree::Options opt;
        opt.rootSfen = hirate();
        opt.maxDepth = 6;
        opt.maxMovesPerPosition = 10;
        opt.maxNodes = 50; // ハード下限の 50 ノードで打ち切り

        const JosekiTree::Snapshot snap = JosekiTree::build(book, opt);
        QVERIFY(snap.truncated);
        QCOMPARE(snap.moveNodeCount(), 50);
        // BFS なので、深さ1の3分岐は必ずすべて含まれる
        QCOMPARE(snap.nodes.constFirst().children.size(), 3);
        // 深さ2（3×8 = 24手）もすべて含まれる
        int depth2Count = 0;
        for (const JosekiTree::Node &n : snap.nodes) {
            if (n.depth == 2) ++depth2Count;
        }
        QCOMPARE(depth2Count, 24);
    }

    /// 絞り込み（分岐数・比率・ソート順）と showAllMovesPaths による省略解除
    void build_filtersSortAndShowAll()
    {
        JosekiTree::Options opt;
        opt.rootSfen = hirate();
        opt.maxDepth = 1;
        opt.maxMovesPerPosition = 1;
        opt.sortOrder = JosekiTree::SortOrder::Value;

        const JosekiTree::Snapshot limited = JosekiTree::build(sampleBook(), opt);
        QCOMPARE(limited.nodes.constFirst().children.size(), 1);
        QCOMPARE(limited.nodes.at(limited.nodes.constFirst().children.constFirst()).bookMove.move, QStringLiteral("7g7f"));
        QCOMPARE(limited.nodes.constFirst().omittedChildCount, 2);

        // showAllMovesPaths でルートの省略を解除すると3手すべて出る
        opt.showAllMovesPaths.insert(QString());
        const JosekiTree::Snapshot all = JosekiTree::build(sampleBook(), opt);
        QCOMPARE(all.nodes.constFirst().children.size(), 3);
        QCOMPARE(all.nodes.constFirst().omittedChildCount, 0);

        // 比率の下限（合計頻度 = 60+30+10+5 = 105 → 5g5f は 9.5% なので 15% 指定で除外）
        JosekiTree::Options ratioOpt;
        ratioOpt.rootSfen = hirate();
        ratioOpt.maxDepth = 1;
        ratioOpt.maxMovesPerPosition = 10;
        ratioOpt.minRatioPercent = 15.0;
        const JosekiTree::Snapshot byRatio = JosekiTree::build(sampleBook(), ratioOpt);
        QCOMPARE(byRatio.nodes.constFirst().children.size(), 2);
        QCOMPARE(byRatio.nodes.constFirst().omittedChildCount, 1);
    }

    /// 出現頻度を持たない定跡は、出現頻度の下限で省略しない（図・手順のどちらも。対局・暗記ドリルと同じ）
    void build_minFrequencyKeepsBooksWithoutFrequencies()
    {
        JosekiBook book;
        book.putMove(hirate(), makeMove(QStringLiteral("7g7f"), 0));
        book.putMove(hirate(), makeMove(QStringLiteral("2g2f"), 0));
        JosekiTree::Options options;
        options.rootSfen = hirate();
        options.maxDepth = 1;
        options.maxMovesPerPosition = 10;
        options.minFrequency = 1;
        const JosekiTree::Snapshot snapshot = JosekiTree::build(book, options);
        QCOMPARE(snapshot.nodes.constFirst().children.size(), 2);
        QCOMPARE(snapshot.nodes.constFirst().omittedChildCount, 0);

        book.putMove(hirate(), makeMove(QStringLiteral("5g5f"), 5));
        const JosekiTree::Snapshot mixed = JosekiTree::build(book, options);
        QCOMPARE(mixed.nodes.constFirst().children.size(), 1);
        QCOMPARE(mixed.nodes.constFirst().omittedChildCount, 2);
    }

    /// オンデマンド段階展開（extraDepthByPath）と葉の先読み制御
    void build_extraDepthLazyExpansion()
    {
        JosekiTree::Options opt;
        opt.rootSfen = hirate();
        opt.maxDepth = 2;
        opt.maxMovesPerPosition = 5;
        opt.checkLeafContinuation = true;

        const JosekiTree::Snapshot shallow = JosekiTree::build(sampleBook(), opt);
        const int leaf1 = shallow.findByPathKey(QStringLiteral("7g7f 3c3d"));
        const int leaf2 = shallow.findByPathKey(QStringLiteral("5g5f 3c3d"));
        QVERIFY(leaf1 > 0 && leaf2 > 0);
        // 7g7f 3c3d の先には 2g2f があるので hasUnexpandedChildren == true
        QVERIFY(shallow.nodes.at(leaf1).reachedDepthLimit);
        QVERIFY(shallow.nodes.at(leaf1).hasUnexpandedChildren);
        QVERIFY(shallow.nodes.at(leaf1).continuationKnown);
        // 5g5f 3c3d の先には手が無いので hasUnexpandedChildren == false
        QVERIFY(shallow.nodes.at(leaf2).reachedDepthLimit);
        QVERIFY(!shallow.nodes.at(leaf2).hasUnexpandedChildren);
        QVERIFY(shallow.nodes.at(leaf2).continuationKnown);

        // leaf1 だけ深さ 5 まで個別展開
        opt.extraDepthByPath.insert(QStringLiteral("7g7f 3c3d"), 5);
        const JosekiTree::Snapshot deep = JosekiTree::build(sampleBook(), opt);
        QVERIFY(deep.findByPathKey(QStringLiteral("7g7f 3c3d 2g2f 8c8d 2f2e")) > 0);
        // 別の枝（2g2f 3c3d）は深さ2のまま保たれる
        const int otherLeaf = deep.findByPathKey(QStringLiteral("2g2f 3c3d"));
        QVERIFY(otherLeaf > 0);
        QVERIFY(deep.nodes.at(otherLeaf).children.isEmpty());
    }

    /// オンザフライ（読取専用）定跡で葉の先読みを省きつつ安全に構築できること
    void build_onTheFlyReadOnlySource()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("sorted_book.db"));
        const JosekiSaveResult saved = JosekiBookFile::save(dbPath, sampleBook());
        QVERIFY2(saved.success, qPrintable(saved.errorMessage));

        JosekiBookFile::setOnTheFlyThresholdBytesForTesting(1);
        const JosekiLoadResult loaded = JosekiBookFile::load(dbPath);
        JosekiBookFile::setOnTheFlyThresholdBytesForTesting(0);

        QVERIFY2(loaded.success, qPrintable(loaded.errorMessage));
        QVERIFY(loaded.isReadOnly());

        const JosekiBookView view(loaded.readOnlySource);
        JosekiTree::Options opt;
        opt.rootSfen = hirate();
        opt.maxDepth = 2;
        opt.checkLeafContinuation = false;

        const JosekiTree::Snapshot snap = JosekiTree::build(view, opt);
        QVERIFY(snap.bookReadOnly);
        const int leaf = snap.findByPathKey(QStringLiteral("7g7f 3c3d"));
        QVERIFY(leaf > 0);
        // オンザフライ先読み抑制時は continuationKnown == false で推定 true
        QVERIFY(snap.nodes.at(leaf).hasUnexpandedChildren);
        QVERIFY(!snap.nodes.at(leaf).continuationKnown);
    }

    /// キャンセルフラグ・現在棋譜ハイライト・棋譜部分木変換
    void build_cancelHighlightAndSubtreeExport()
    {
        CancelFlag canceled = makeCancelFlag();
        canceled->store(true, std::memory_order_relaxed);
        const JosekiTree::Snapshot cSnap = JosekiTree::build(sampleBook(), {}, canceled);
        QVERIFY(cSnap.canceled);

        JosekiTree::Options opt;
        opt.rootSfen = hirate();
        opt.maxDepth = 5;
        opt.kifuHighlightMoves = {QStringLiteral("7g7f"), QStringLiteral("3c3d")};
        const JosekiTree::Snapshot snap = JosekiTree::build(sampleBook(), opt);
        const int n1 = snap.findByPathKey(QStringLiteral("7g7f"));
        const int n2 = snap.findByPathKey(QStringLiteral("7g7f 3c3d"));
        const int nOther = snap.findByPathKey(QStringLiteral("2g2f"));
        QVERIFY(snap.nodes.at(n1).onCurrentKifuPath);
        QVERIFY(snap.nodes.at(n2).onCurrentKifuPath);
        QVERIFY(!snap.nodes.at(nOther).onCurrentKifuPath);

        const int target = snap.findByPathKey(QStringLiteral("7g7f 3c3d 2g2f"));
        const QList<KifuBranchTree::SubtreeEntry> lineEntries = snap.toSubtreeEntries(target, false);
        QCOMPARE(lineEntries.size(), 3);
        QCOMPARE(lineEntries.at(0).entry.comment, QStringLiteral("角道を開ける"));

        KifuBranchTree kifuTree;
        kifuTree.setRootSfen(hirate());
        QCOMPARE(kifuTree.mergeSubtree(kifuTree.root(), lineEntries), 3);
        QCOMPARE(kifuTree.mergeSubtree(kifuTree.root(), lineEntries), 0);
    }

    /// JosekiTreeView の描画・省略チップ・検索フィルタ・折りたたみ動作
    void view_renderSearchAndCollapse()
    {
        JosekiTree::Options opt;
        opt.rootSfen = hirate();
        opt.maxDepth = 4;
        opt.maxMovesPerPosition = 2; // 1手目で 5g5f が省略される

        const JosekiTree::Snapshot snap = JosekiTree::build(sampleBook(), opt);
        int omittedParents = 0;
        for (const JosekiTree::Node &n : snap.nodes) {
            if (n.omittedChildCount > 0) ++omittedParents;
        }
        QCOMPARE(omittedParents, 1);

        JosekiTreeView view;
        // 長い起点ラベルでも左端（x = 0）で見切れないこと
        view.setSnapshot(snap, QStringLiteral("5手目 ▲７七銀(68)"));
        bool foundRoot = false;
        for (QGraphicsItem *gi : view.scene()->items()) {
            if (auto *ni = dynamic_cast<JosekiTreeNodeItem *>(gi)) {
                if (ni->nodeId() == 0) {
                    QVERIFY2(ni->frame().left() >= 0.0,
                             qPrintable(QStringLiteral("root clipped left: %1").arg(ni->frame().left())));
                    foundRoot = true;
                    break;
                }
            }
        }
        QVERIFY(foundRoot);

        // 全サブ表示モード（特に 出現頻度 の2行表示）でノード上枠が手数見出し帯に重ならないこと
        for (const auto mode : {JosekiTreeView::SubLabelMode::None, JosekiTreeView::SubLabelMode::RatioAndValue,
                                JosekiTreeView::SubLabelMode::ValueAndDepth, JosekiTreeView::SubLabelMode::Frequency}) {
            view.setSubLabelMode(mode);
            qreal headerBottom = 0.0;
            for (QGraphicsItem *gi : view.scene()->items()) {
                if (auto *rect = dynamic_cast<QGraphicsRectItem *>(gi)) {
                    if (qFuzzyCompare(rect->zValue(), 40.0)) headerBottom = rect->sceneBoundingRect().bottom();
                }
            }
            QVERIFY(headerBottom > 0.0);
            for (QGraphicsItem *gi : view.scene()->items()) {
                if (auto *ni = dynamic_cast<JosekiTreeNodeItem *>(gi)) {
                    QVERIFY2(ni->frame().top() >= headerBottom + 4.0,
                             qPrintable(QStringLiteral("node top %1 overlaps header bottom %2")
                                            .arg(ni->frame().top())
                                            .arg(headerBottom)));
                }
            }
        }
        view.setSubLabelMode(JosekiTreeView::SubLabelMode::RatioAndValue);

        view.setSnapshot(snap, QStringLiteral("開始局面"));

        QCOMPARE(view.drawnNodeCount(), snap.nodes.size());
        QCOMPARE(view.drawnOmittedChipCount(), 1);

        // コメント文字列で検索一致
        view.setSearchFilter(QStringLiteral("角道"));
        QCOMPARE(view.searchMatchCount(), 1);
        QCOMPARE(view.selectedNodeId(), snap.findByPathKey(QStringLiteral("7g7f")));

        // 変化の折りたたみ（2手目の変化 2g2f）
        const int varHead = snap.findByPathKey(QStringLiteral("2g2f"));
        QVERIFY(varHead > 0);
        QVERIFY(view.isCollapsible(varHead));
        view.setCollapsed(varHead, true);
        QVERIFY(view.isCollapsed(varHead));
        QVERIFY(!view.isNodeDrawn(snap.findByPathKey(QStringLiteral("2g2f 3c3d"))));
        view.expandAllCollapsed();
        QVERIFY(view.isNodeDrawn(snap.findByPathKey(QStringLiteral("2g2f 3c3d"))));
    }

    /// 折りたたみは手順で覚え、ツリーを作り直しても保ち、隠れた手を選べば解ける
    void rows_collapseSurvivesRebuild()
    {
        const auto build = [](int maxMoves) {
            JosekiTree::Options opt;
            opt.rootSfen = hirate();
            opt.maxDepth = 4;
            opt.maxMovesPerPosition = maxMoves;
            return JosekiTree::build(sampleBook(), opt);
        };
        const JosekiTree::Snapshot full = build(4);
        const QString headKey = QStringLiteral("2g2f");
        const int head = full.findByPathKey(headKey);
        const int hidden = full.findByPathKey(QStringLiteral("2g2f 3c3d"));
        QVERIFY(head > 0 && hidden > 0);

        JosekiTreeRows rows;
        rows.rebuild(full, true);
        QCOMPARE(rows.setCollapsed(0, true), -1); // 本譜は折りたためない
        QCOMPARE(rows.setCollapsed(hidden, true), head);
        QCOMPARE(rows.setCollapsed(head, true), -1); // もう折りたたんである
        QVERIFY(rows.isCollapsed(head));

        // 分岐の数を変えて作り直しても、同じ手順の変化は折りたたまれたまま
        const JosekiTree::Snapshot narrower = build(2);
        rows.rebuild(narrower, false);
        QVERIFY(rows.isCollapsed(narrower.findByPathKey(headKey)));

        // 隠れた手を見せると解け、作り直しても戻らない
        const int hiddenNow = narrower.findByPathKey(QStringLiteral("2g2f 3c3d"));
        QVERIFY(rows.reveal(hiddenNow, narrower.nodes.at(hiddenNow).depth));
        QVERIFY(!rows.hasCollapsed());
        rows.rebuild(full, true);
        QVERIFY(!rows.hasCollapsed());
        QVERIFY(!rows.expandAll());

        // 変化がツリーから消えたら、折りたたみも忘れる
        QCOMPARE(rows.setCollapsed(head, true), head);
        rows.rebuild(build(1), true);
        rows.rebuild(full, true);
        QVERIFY(!rows.hasCollapsed());
    }

    /// コントローラの非同期構築・ドック可視性制御・棋譜反映移動・助言禁止ガード
    void controller_asyncDockAndKifuActivation()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("ctrl_book.db"));
        QVERIFY(JosekiBookFile::save(dbPath, sampleBook()).success);

        QMainWindow mainWindow;
        JosekiBookSession bookSession;
        bookSession.startLoad(dbPath);
        QTRY_VERIFY(!bookSession.isBusy());
        QVERIFY(!bookSession.isEmpty());

        KifuBranchTree kifuTree;
        kifuTree.setRootSfen(hirate());
        KifuNavigationState navState(&kifuTree);
        KifuNavigationController navController(&navState);
        AppActivityState activity;
        GameChannels channels(&activity);
        OperationPolicy policy({&activity, &channels, nullptr});
        BranchTreeEditController branchEdit({&kifuTree, &navState, &navController, &policy, &mainWindow});
        GameBoard gameBoard;
        ShogiView shogiView;
        shogiView.setBoard(gameBoard.board());
        BoardInteractionController boardInteraction(&shogiView, gameBoard.board());
        PositionEditSession positionEdit({&shogiView, &boardInteraction, {}, &activity});
        BoardMoveController boardMoves({&gameBoard, &boardInteraction, &activity, &positionEdit, &branchEdit, &policy, &channels});
        QAction displayAction(QStringLiteral("定跡を表示"));
        displayAction.setCheckable(true);
        displayAction.setChecked(true);

        JosekiTreeWindowController::Deps deps;
        deps.parentWidget = &mainWindow;
        deps.book = &bookSession;
        deps.josekiDisplay = &displayAction;
        deps.navState = &navState;
        deps.operationPolicy = &policy;
        deps.activity = &activity;
        deps.boardMoves = &boardMoves;
        deps.branchEdit = &branchEdit;
        deps.navController = &navController;

        JosekiTreeWindowController controller(deps);
        auto *dock = new QDockWidget(QStringLiteral("定跡ツリー"), &mainWindow);
        dock->setWidget(controller.treeWindow());
        mainWindow.addDockWidget(Qt::BottomDockWidgetArea, dock);
        dock->setVisible(false);
        controller.attachDock(dock);

        // ミニ盤面は BoardRenderer で直接描画し、隠し ShogiView や対局者名ラベル等の子ウィジェット・スクロール枠を持たないこと
        QCOMPARE(controller.treeWindow()->findChild<QWidget *>(QStringLiteral("blackNameLabel")), nullptr);
        QCOMPARE(controller.treeWindow()->findChild<QWidget *>(QStringLiteral("whiteNameLabel")), nullptr);
        auto *scaledPreview = controller.treeWindow()->findChild<QWidget *>(QStringLiteral("scaledBoardPreview"));
        QVERIFY(scaledPreview != nullptr);
        QCOMPARE(scaledPreview->findChild<ShogiView *>(), nullptr);
        QCOMPARE(scaledPreview->findChild<QScrollArea *>(), nullptr);

        // 非表示中は構築しない
        QTest::qWait(150);
        QVERIFY(controller.treeWindow()->treeView()->snapshot().isEmpty());

        // 表示すると非同期構築が走ってツリーが描画される
        mainWindow.show();
        controller.showAndRaiseDock();
        QTRY_VERIFY(controller.treeWindow()->treeView()->snapshot().moveNodeCount() > 0);

        // ツリー上の 3手目ノードを activate すると、棋譜に手順が追加されてそこへ移動する
        const JosekiTree::Snapshot snap = controller.treeWindow()->treeView()->snapshot();
        const int targetId = snap.findByPathKey(QStringLiteral("7g7f 3c3d 2g2f"));
        QVERIFY(targetId > 0);
        controller.treeWindow()->treeView()->selectNode(targetId);
        emit controller.treeWindow()->treeView()->nodeActivated(targetId);
        QCOMPARE(navState.currentPly(), 3);
        QCOMPARE(navState.currentNode()->move().move.toString(), QStringLiteral("2g2f"));

        // 定跡表示停止時はツリーが空表示になる
        displayAction.setChecked(false);
        QTRY_VERIFY(controller.treeWindow()->treeView()->snapshot().isEmpty());
    }

    /// 「この局面へ移動」の前の確認のダイアログの間に、定跡ツリー・棋譜・動作状態が変わっても、古いものを使わない
    void bridge_activateSurvivesChangesDuringConfirm()
    {
        JosekiTree::Options opt;
        opt.rootSfen = hirate();
        opt.maxDepth = 6;
        const JosekiTree::Snapshot built = JosekiTree::build(sampleBook(), opt);
        const int targetId = built.findByPathKey(QStringLiteral("7g7f 3c3d 2g2f"));
        QVERIFY(targetId > 0);

        QWidget parent;
        KifuBranchTree kifuTree;
        kifuTree.setRootSfen(hirate());
        KifuNavigationState navState(&kifuTree);
        std::function<void()> duringConfirm;
        KifuNavigationController::Guards guards;
        guards.leaveGuards.append([&duringConfirm]() {
            if (duringConfirm) duringConfirm();
            return true;
        });
        KifuNavigationController navController(&navState, guards);
        AppActivityState activity;
        GameChannels channels(&activity);
        OperationPolicy policy({&activity, &channels, nullptr});
        BranchTreeEditController branchEdit({&kifuTree, &navState, &navController, &policy, &parent});
        GameBoard gameBoard;
        ShogiView shogiView;
        shogiView.setBoard(gameBoard.board());
        BoardInteractionController boardInteraction(&shogiView, gameBoard.board());
        PositionEditSession positionEdit({&shogiView, &boardInteraction, {}, &activity});
        BoardMoveController boardMoves({&gameBoard, &boardInteraction, &activity, &positionEdit, &branchEdit, &policy, &channels});
        const JosekiTreeKifuBridge bridge({&parent, &navState, &policy, &activity, &boardMoves, &branchEdit, &navController});

        // 棋譜を変えてよい状態でなくなったら、棋譜に手を足さず、移りもしない
        JosekiTree::Snapshot snapshot = built;
        JosekiTreeRootSpec root = bridge.resolveCurrentRoot(JosekiTreeWindow::RootMode::FollowCurrent);
        {
            ActivityLease lease;
            duringConfirm = [&] { lease = activity.begin(AppActivityState::Activity::DuringGame, &parent); };
            bridge.activateNode(root, snapshot, targetId);
            QCOMPARE(kifuTree.root()->childCount(), 0);
            QCOMPARE(navState.currentPly(), 0);
        }

        // 定跡ツリーの構築が終わって中身が差し替わっても、選んだ手へ移る
        duringConfirm = [&] {
            snapshot = {};
            root = {};
        };
        bridge.activateNode(root, snapshot, targetId);
        QCOMPARE(navState.currentPly(), 3);
        QCOMPARE(navState.currentNode()->move().move.toString(), QStringLiteral("2g2f"));

        // 棋譜が別の棋譜に替わったら、起点の局面はもう無いので何もしない
        navController.goToFirst();
        snapshot = built;
        root = bridge.resolveCurrentRoot(JosekiTreeWindow::RootMode::FollowCurrent);
        duringConfirm = [&] { kifuTree.setRootSfen(hirate()); };
        bridge.activateNode(root, snapshot, targetId);
        QCOMPARE(kifuTree.root()->childCount(), 0);
        QCOMPARE(navState.currentPly(), 0);
    }

    /// 巨大擬似定跡（1,500局面・10,000手超）でもノード上限500で安全・高速に打ち切れること
    void build_largeSyntheticBookStressAndCap()
    {
        JosekiBook book;
        struct Frame {
            Position pos;
            int depth = 0;
        };
        std::deque<Frame> queue;
        queue.push_back(Frame{Position::hirate(), 0});
        QSet<QString> visited;
        visited.insert(Position::hirate().positionKey());
        int totalMoves = 0;

        while (!queue.empty() && visited.size() < 2200) {
            const Frame cur = std::move(queue.front());
            queue.pop_front();
            const QString sfen = cur.pos.toSfen();
            const QList<UsiMove> legals = EngineMoveValidator::legalMoves(cur.pos, cur.pos.sideToMove());
            const int branchCap = qMin(static_cast<int>(legals.size()), 8);
            for (int i = 0; i < branchCap; ++i) {
                const UsiMove &mv = legals.at(i);
                book.putMove(sfen, makeMove(mv.toString(), 100 - i * 5, 10 - i));
                ++totalMoves;
                if (cur.depth < 4 && visited.size() < 2200) {
                    Position next = cur.pos;
                    if (next.apply(mv)) {
                        const QString key = next.positionKey();
                        if (!visited.contains(key)) {
                            visited.insert(key);
                            queue.push_back(Frame{std::move(next), cur.depth + 1});
                        }
                    }
                }
            }
        }
        QVERIFY2(book.positionCount() >= 1500, qPrintable(QString::number(book.positionCount())));
        QVERIFY2(totalMoves >= 10000, qPrintable(QString::number(totalMoves)));

        JosekiTree::Options opt;
        opt.rootSfen = hirate();
        opt.maxDepth = 8;
        opt.maxMovesPerPosition = 8;
        opt.maxNodes = 500;

        QElapsedTimer timer;
        timer.start();
        const JosekiTree::Snapshot snap = JosekiTree::build(book, opt);
        QVERIFY(snap.truncated);
        QCOMPARE(snap.moveNodeCount(), 500);
        // BFS のため深さ1の全8分岐が必ず残る
        QCOMPARE(snap.nodes.constFirst().children.size(), 8);
        QVERIFY2(timer.elapsed() < 2000, qPrintable(QStringLiteral("elapsed=%1ms").arg(timer.elapsed())));
    }

    /// P2P対局中の助言禁止ガード（allowsMoveAdvice==false）と対局中の自分手番1手先着手
    void controller_p2pBlocksAdviceAndHumanTurnPlaysOnePly()
    {
        JosekiSettings::josekiTreeMaxDepth.set(6);
        JosekiSettings::josekiTreeMinFrequency.set(0);
        JosekiSettings::josekiTreeMinRatioPercent.set(0.0);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("advice_and_play.db"));
        QVERIFY(JosekiBookFile::save(dbPath, sampleBook()).success);

        QMainWindow mainWindow;
        JosekiBookSession bookSession;
        bookSession.startLoad(dbPath);
        QTRY_VERIFY(!bookSession.isBusy());

        KifuBranchTree kifuTree;
        kifuTree.setRootSfen(hirate());
        KifuNavigationState navState(&kifuTree);
        KifuNavigationController navController(&navState);
        AppActivityState activity;
        auto fakeChannel = std::make_unique<FakeLocalChannel>();
        FakeLocalChannel *channelPtr = fakeChannel.get();
        GameChannels channels(&activity, std::move(fakeChannel));
        OperationPolicy policy({&activity, &channels, nullptr});
        BranchTreeEditController branchEdit({&kifuTree, &navState, &navController, &policy, &mainWindow});
        GameBoard gameBoard;
        gameBoard.newGame(hirate());
        ShogiView shogiView;
        shogiView.setBoard(gameBoard.board());
        BoardInteractionController boardInteraction(&shogiView, gameBoard.board());
        PositionEditSession positionEdit({&shogiView, &boardInteraction, {}, &activity});
        BoardMoveController boardMoves({&gameBoard, &boardInteraction, &activity, &positionEdit, &branchEdit, &policy, &channels});

        JosekiTreeWindowController::Deps deps;
        deps.parentWidget = &mainWindow;
        deps.book = &bookSession;
        deps.navState = &navState;
        deps.operationPolicy = &policy;
        deps.activity = &activity;
        deps.boardMoves = &boardMoves;
        deps.branchEdit = &branchEdit;
        deps.navController = &navController;

        JosekiTreeWindowController controller(deps);
        auto *dock = new QDockWidget(QStringLiteral("定跡ツリー"), &mainWindow);
        dock->setWidget(controller.treeWindow());
        mainWindow.addDockWidget(Qt::BottomDockWidgetArea, dock);
        controller.attachDock(dock);
        mainWindow.show();
        controller.showAndRaiseDock();
        QTRY_VERIFY(controller.treeWindow()->treeView()->snapshot().moveNodeCount() > 0);

        // 1) P2P 対局中は allowsMoveAdvice == false のためツリーが空表示・制限ステータスになる
        ActivityLease p2pLease = activity.begin(AppActivityState::Activity::DuringP2pGame, &mainWindow);
        QTRY_VERIFY(controller.treeWindow()->treeView()->snapshot().isEmpty());
        auto *statusLabel = controller.treeWindow()->findChild<QLabel *>(QStringLiteral("josekiTreeStatus"));
        QVERIFY(statusLabel != nullptr);
        QCOMPARE(statusLabel->text(), QStringLiteral("表示制限中"));

        // 待機へ戻るとツリーが復帰する
        p2pLease.reset();
        QTRY_VERIFY(controller.treeWindow()->treeView()->snapshot().moveNodeCount() > 0);

        // 2) ローカル対局中の自分の手番: 1手先ノードのみ「この手を指す」で着手可能
        ActivityLease gameLease = activity.begin(AppActivityState::Activity::DuringGame, &mainWindow);
        QTRY_VERIFY(controller.treeWindow()->treeView()->snapshot().moveNodeCount() > 0);
        const JosekiTree::Snapshot snap = controller.treeWindow()->treeView()->snapshot();
        const int onePlyId = snap.findByPathKey(QStringLiteral("7g7f"));
        const int twoPlyId = snap.findByPathKey(QStringLiteral("7g7f 3c3d"));
        QVERIFY(onePlyId > 0);
        QVERIFY(twoPlyId > 0);

        auto *activateBtn = controller.treeWindow()->findChild<QPushButton *>(QStringLiteral("josekiTreeActivate"));
        QVERIFY(activateBtn != nullptr);

        controller.treeWindow()->treeView()->selectNode(onePlyId);
        QVERIFY(activateBtn->isEnabled());
        QCOMPARE(activateBtn->text(), QStringLiteral("この手を指す"));
        emit controller.treeWindow()->treeView()->nodeActivated(onePlyId);
        QCOMPARE(channelPtr->playedMoves, QStringList{QStringLiteral("7g7f")});

        // 2手先ノードは対局中に移動・着手できず、通知のみ出てチャネルへは渡らない
        NotificationPresenter::ScopedCapture capture;
        controller.treeWindow()->treeView()->selectNode(twoPlyId);
        QVERIFY(!activateBtn->isEnabled());
        emit controller.treeWindow()->treeView()->nodeActivated(twoPlyId);
        QCOMPARE(channelPtr->playedMoves.size(), 1);
        QVERIFY(!capture.notices().isEmpty());
    }

    /// 横幅に応じた展開深さ自動フィット（オンザフライ定跡含む）・手動深さ変更と復帰・最小出現頻度フィルタ UI 連動
    void controller_onTheFlyAutoDepthAndMinFrequencyFilter()
    {
        JosekiSettings::josekiTreeAutoDepth.set(true);
        JosekiSettings::josekiTreeMaxDepth.set(6);
        JosekiSettings::josekiTreeMinFrequency.set(0);
        JosekiSettings::josekiTreeMinRatioPercent.set(0.0);
        JosekiSettings::josekiTreeMovesPerPosition.set(4);
        JosekiSettings::josekiTreePreviewVisible.set(true);
        JosekiSettings::josekiTreeSplitterState.set(QByteArray());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("normal.db"));
        QVERIFY(JosekiBookFile::save(dbPath, sampleBook()).success);

        // 16手続く本線を持つオンザフライ (.bin) 定跡を構築
        QList<AperyRecordSpec> specs;
        {
            Position pos = Position::hirate();
            QSet<QString> visited{pos.positionKey()};
            for (int ply = 0; ply < 16; ++ply) {
                const QString curSfen = pos.toSfen();
                const std::optional<quint64> key = AperyBookCodec::hashFromSfen(curSfen);
                QVERIFY(key.has_value());
                if (ply == 0) {
                    specs.append({*key, *AperyBookCodec::encodeMove16(QStringLiteral("7g7f")), 120, 40});
                    specs.append({*key, *AperyBookCodec::encodeMove16(QStringLiteral("2g2f")), 10, 20});
                    QVERIFY(pos.apply(*UsiMove::parse(QStringLiteral("7g7f"))));
                    visited.insert(pos.positionKey());
                    continue;
                }
                const QList<UsiMove> legals = EngineMoveValidator::legalMoves(pos, pos.sideToMove());
                bool advanced = false;
                for (const UsiMove &mv : legals) {
                    Position next = pos;
                    if (!next.apply(mv) || visited.contains(next.positionKey())) continue;
                    const std::optional<quint16> m16 = AperyBookCodec::encodeMove16(mv.toString());
                    if (!m16) continue;
                    specs.append({*key, *m16, 90, 10});
                    visited.insert(next.positionKey());
                    pos = std::move(next);
                    advanced = true;
                    break;
                }
                QVERIFY(advanced);
            }
        }
        const QString binPath = dir.filePath(QStringLiteral("on_the_fly.bin"));
        {
            QFile f(binPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(buildAperyBinBytes(specs)), specs.size() * 16);
        }

        QMainWindow mainWindow;
        mainWindow.resize(1920, 760);
        JosekiBookSession bookSession;
        KifuBranchTree kifuTree;
        kifuTree.setRootSfen(hirate());
        KifuNavigationState navState(&kifuTree);
        KifuNavigationController navController(&navState);
        AppActivityState activity;
        GameChannels channels(&activity);
        OperationPolicy policy({&activity, &channels, nullptr});
        BranchTreeEditController branchEdit({&kifuTree, &navState, &navController, &policy, &mainWindow});
        GameBoard gameBoard;
        ShogiView shogiView;
        shogiView.setBoard(gameBoard.board());
        BoardInteractionController boardInteraction(&shogiView, gameBoard.board());
        PositionEditSession positionEdit({&shogiView, &boardInteraction, {}, &activity});
        BoardMoveController boardMoves({&gameBoard, &boardInteraction, &activity, &positionEdit, &branchEdit, &policy, &channels});

        JosekiTreeWindowController::Deps deps;
        deps.parentWidget = &mainWindow;
        deps.book = &bookSession;
        deps.navState = &navState;
        deps.operationPolicy = &policy;
        deps.activity = &activity;
        deps.boardMoves = &boardMoves;
        deps.branchEdit = &branchEdit;
        deps.navController = &navController;

        JosekiTreeWindowController controller(deps);
        auto *dock = new QDockWidget(QStringLiteral("定跡ツリー"), &mainWindow);
        dock->setWidget(controller.treeWindow());
        mainWindow.addDockWidget(Qt::BottomDockWidgetArea, dock);
        controller.attachDock(dock);
        mainWindow.show();
        controller.showAndRaiseDock();
        QVERIFY(QTest::qWaitForWindowExposed(&mainWindow));

        JosekiTreeWindow *win = controller.treeWindow();
        JosekiTreeView *view = win->treeView();

        // 1) ワイド画面でオンザフライ (.bin) を開いても 4 手に制限されず、ビュー横幅に収まる手数が展開される
        bookSession.startLoad(binPath);
        QTRY_VERIFY(!bookSession.isBusy());
        QVERIFY(win->isAutoDepth());
        QTRY_COMPARE(win->filterSettings().maxDepth, view->fittingMaxDepth());
        const int depthWithPreview = win->filterSettings().maxDepth;
        QVERIFY2(depthWithPreview >= 7,
                 qPrintable(QStringLiteral("expected wide auto depth >= 7, got %1 (view width=%2)")
                                .arg(depthWithPreview)
                                .arg(view->width())));
        QTRY_VERIFY(view->snapshot().moveNodeCount() >= depthWithPreview);
        int maxDrawnDepth = 0;
        for (const JosekiTree::Node &n : view->snapshot().nodes) maxDrawnDepth = qMax(maxDrawnDepth, n.depth);
        QCOMPARE(maxDrawnDepth, depthWithPreview);
        // 描画シーン横幅がビューポート幅以内に収まり、不要な横スクロール範囲を生まないこと
        QVERIFY2(view->scene()->sceneRect().width() <= static_cast<qreal>(view->viewport()->width()) + 2.0,
                 qPrintable(QStringLiteral("scene width %1 > viewport width %2")
                                .arg(view->scene()->sceneRect().width())
                                .arg(view->viewport()->width())));

        // 2) ミニ盤面プレビューを隠してツリー領域が広がると、自動的に展開深さ（表示手数）がさらに増える
        auto *previewToggle = win->findChild<QPushButton *>(QStringLiteral("josekiTreePreviewToggle"));
        QVERIFY(previewToggle != nullptr);
        previewToggle->setChecked(false);
        QTRY_VERIFY(win->filterSettings().maxDepth > depthWithPreview);
        const int depthFullWidth = win->filterSettings().maxDepth;
        QTRY_VERIFY([&]() {
            int maxD = 0;
            for (const JosekiTree::Node &n : view->snapshot().nodes) maxD = qMax(maxD, n.depth);
            return maxD == depthFullWidth;
        }());

        // 3) 深さスピンボックスを手動変更すると固定深さになり、「展開リセット」で横幅自動フィットへ戻る
        auto *depthSpin = win->findChild<QSpinBox *>(QStringLiteral("josekiTreeDepth"));
        auto *resetBtn = win->findChild<QPushButton *>(QStringLiteral("josekiTreeResetExpansions"));
        QVERIFY(depthSpin && resetBtn);
        depthSpin->setValue(5);
        QVERIFY(!win->isAutoDepth());
        QVERIFY(!JosekiSettings::josekiTreeAutoDepth());
        QCOMPARE(JosekiSettings::josekiTreeMaxDepth(), 5);
        QTRY_VERIFY([&]() {
            int maxD = 0;
            for (const JosekiTree::Node &n : view->snapshot().nodes) maxD = qMax(maxD, n.depth);
            return maxD == 5;
        }());

        resetBtn->click();
        QVERIFY(win->isAutoDepth());
        QVERIFY(JosekiSettings::josekiTreeAutoDepth());
        QCOMPARE(win->filterSettings().maxDepth, depthFullWidth);
        previewToggle->setChecked(true);
        QTRY_COMPARE(win->filterSettings().maxDepth, depthWithPreview);

        // 4) 通常定跡 (.db) へ切り替えた上での最小出現頻度スピンボックス絞り込み（2g2f=30, 5g5f=10 が除外される）
        bookSession.startLoad(dbPath);
        QTRY_VERIFY(!bookSession.isBusy());
        auto *minFreqSpin = win->findChild<QSpinBox *>(QStringLiteral("josekiTreeMinFreq"));
        QVERIFY(minFreqSpin != nullptr);
        minFreqSpin->setValue(40);
        QTRY_VERIFY(view->snapshot().findByPathKey(QStringLiteral("7g7f")) > 0
                    && view->snapshot().findByPathKey(QStringLiteral("2g2f")) < 0);
        QCOMPARE(JosekiSettings::josekiTreeMinFrequency(), 40);

        minFreqSpin->setValue(0);
    }

    /// 合流先ジャンプおよび右クリックメニューからの定跡手並べ替え操作
    void controller_transpositionJumpAndContextBookEdits()
    {
        JosekiSettings::josekiTreeMaxDepth.set(6);
        JosekiSettings::josekiTreeMinFrequency.set(0);
        JosekiSettings::josekiTreeMinRatioPercent.set(0.0);
        JosekiSettings::josekiTreeSortOrder.set(static_cast<int>(JosekiTree::SortOrder::BookOrder));

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("ctx_edit.db"));
        QVERIFY(JosekiBookFile::save(dbPath, sampleBook()).success);

        QMainWindow mainWindow;
        JosekiBookSession bookSession;
        bookSession.startLoad(dbPath);
        QTRY_VERIFY(!bookSession.isBusy());

        KifuBranchTree kifuTree;
        kifuTree.setRootSfen(hirate());
        KifuNavigationState navState(&kifuTree);
        KifuNavigationController navController(&navState);
        AppActivityState activity;
        GameChannels channels(&activity);
        OperationPolicy policy({&activity, &channels, nullptr});
        BranchTreeEditController branchEdit({&kifuTree, &navState, &navController, &policy, &mainWindow});
        GameBoard gameBoard;
        ShogiView shogiView;
        shogiView.setBoard(gameBoard.board());
        BoardInteractionController boardInteraction(&shogiView, gameBoard.board());
        PositionEditSession positionEdit({&shogiView, &boardInteraction, {}, &activity});
        BoardMoveController boardMoves({&gameBoard, &boardInteraction, &activity, &positionEdit, &branchEdit, &policy, &channels});

        JosekiTreeWindowController::Deps deps;
        deps.parentWidget = &mainWindow;
        deps.book = &bookSession;
        deps.navState = &navState;
        deps.operationPolicy = &policy;
        deps.activity = &activity;
        deps.boardMoves = &boardMoves;
        deps.branchEdit = &branchEdit;
        deps.navController = &navController;

        JosekiTreeWindowController controller(deps);
        auto *dock = new QDockWidget(QStringLiteral("定跡ツリー"), &mainWindow);
        dock->setWidget(controller.treeWindow());
        mainWindow.addDockWidget(Qt::BottomDockWidgetArea, dock);
        controller.attachDock(dock);
        mainWindow.show();
        controller.showAndRaiseDock();

        JosekiTreeView *view = controller.treeWindow()->treeView();
        QTRY_VERIFY(view->snapshot().transpositionCount >= 1);

        // 1) 合流ノードの右クリックメニューから「合流先の局面へジャンプ」を実行
        const JosekiTree::Snapshot snap = view->snapshot();
        const int transId = snap.findByPathKey(QStringLiteral("2g2f 3c3d 7g7f"));
        QVERIFY(transId > 0);
        const JosekiTree::Node *transNode = snap.nodeAt(transId);
        QVERIFY(transNode && transNode->isTransposition && transNode->transpositionTargetId > 0);
        {
            QMenu menu;
            emit view->nodeContextMenuAboutToShow(transId, &menu);
            QAction *jumpAct = findMenuActionContaining(menu, QStringLiteral("合流先の局面へジャンプ"));
            QVERIFY(jumpAct != nullptr);
            jumpAct->trigger();
            QCOMPARE(view->selectedNodeId(), transNode->transpositionTargetId);
        }

        // 2) 右クリックメニューから「この手を先頭へ移動」を実行し定跡順が更新される
        const int move2gId = snap.findByPathKey(QStringLiteral("2g2f"));
        QVERIFY(move2gId > 0);
        {
            QMenu menu;
            emit view->nodeContextMenuAboutToShow(move2gId, &menu);
            QAction *topAct = findMenuActionContaining(menu, QStringLiteral("先頭へ移動"));
            QVERIFY(topAct != nullptr);
            topAct->trigger();
        }
        QCOMPARE(bookSession.movesAt(hirate()).constFirst().move, QStringLiteral("2g2f"));
        QTRY_COMPARE(view->snapshot().nodes.at(view->snapshot().nodes.constFirst().children.constFirst()).bookMove.move,
                     QStringLiteral("2g2f"));

        // 3) 右クリックメニューから「親局面を評価値順に並べる」を実行（7g7f が評価値+40 で先頭に戻る）
        {
            const int cur2gId = view->snapshot().findByPathKey(QStringLiteral("2g2f"));
            QVERIFY(cur2gId > 0);
            QMenu menu;
            emit view->nodeContextMenuAboutToShow(cur2gId, &menu);
            QAction *sortValAct = findMenuActionContaining(menu, QStringLiteral("評価値順に並べる"));
            QVERIFY(sortValAct != nullptr);
            sortValAct->trigger();
        }
        QCOMPARE(bookSession.movesAt(hirate()).constFirst().move, QStringLiteral("7g7f"));

        // 4) 定跡ツリーウィンドウの「元に戻す」ボタンでソート・先頭移動を取り消せる
        auto *treeUndoBtn = controller.treeWindow()->findChild<QPushButton *>(QStringLiteral("josekiTreeUndo"));
        QVERIFY(treeUndoBtn != nullptr);
        QVERIFY(treeUndoBtn->isEnabled());
        treeUndoBtn->click(); // 評価値ソートを取り消し → 2g2f 先頭へ戻る
        QCOMPARE(bookSession.movesAt(hirate()).constFirst().move, QStringLiteral("2g2f"));
        QTRY_COMPARE(view->snapshot().nodes.at(view->snapshot().nodes.constFirst().children.constFirst()).bookMove.move,
                     QStringLiteral("2g2f"));
        treeUndoBtn->click(); // 先頭移動を取り消し → 元の 7g7f 先頭へ戻る
        QCOMPARE(bookSession.movesAt(hirate()).constFirst().move, QStringLiteral("7g7f"));
        QVERIFY(!treeUndoBtn->isEnabled());
        QVERIFY(!bookSession.isModified());
    }

    /// H7: JosekiTreeWindow の詳細ラベルは Qt::PlainText と 2000 文字上限を強制し HTML を解釈しない（監査 2026-12-10）
    void treeWindow_detailLabelsUsePlainTextAndCapLength()
    {
        JosekiTreeWindow win;
        const QString hugeHtml = QStringLiteral("<b>INJECT</b>") + QString(5000, QLatin1Char('Z'));
        win.setSelectionDetail(hugeHtml, QStringLiteral("<i>HEADING</i>"), false, QString());
        const QList<ElideLabel *> labels = win.findChildren<ElideLabel *>();
        QVERIFY(labels.size() >= 2);
        bool sawCapped = false;
        for (const ElideLabel *lbl : labels) {
            QCOMPARE(lbl->textFormat(), Qt::PlainText);
            QVERIFY(lbl->text().isEmpty()); // QLabel::setText() ではなく setFullText() を使うこと（H7）
            QVERIFY(lbl->toolTip().size() <= 2050); // 表示・ツールチップは kMaxShownChars(2000) 以下に制限（V21）
            if (lbl->fullText().startsWith(QStringLiteral("<b>INJECT</b>"))) {
                sawCapped = true;
            }
        }
        QVERIFY(sawCapped);
    }

    /// 合流（⇄）・循環（↻）の印は、2行目の文字が指し手より広い手（英語の表記など）でも文字に重ならず、
    /// 列の間隔も印のない手と同じだけ空く
    void nodeItem_cornerMarkDoesNotOverlapText()
    {
        for (const bool cycle : {false, true}) {
            JosekiTreeNodeItem::Content content;
            content.label = QStringLiteral("△G-3b");
            content.subLabel = QStringLiteral("100.0% 0");
            content.labelFont = JosekiTreeNodeItem::labelFont(true);
            content.subFont = JosekiTreeNodeItem::subFont();
            content.fill = QColor(255, 223, 196);
            content.evalAccent = QColor(76, 175, 80);
            content.isTransposition = !cycle;
            content.isCycle = cycle;
            const JosekiTreeNodeItem item(1, 0, 0, 1, content, QPointF(200.0, 100.0));

            const QGraphicsSimpleTextItem *mark = nullptr;
            const QGraphicsSimpleTextItem *sub = nullptr;
            const QList<QGraphicsItem *> children = item.childItems();
            for (QGraphicsItem *child : children) {
                if (auto *text = dynamic_cast<QGraphicsSimpleTextItem *>(child)) {
                    if (text->text() == content.subLabel) sub = text;
                    if (text->text() == QStringLiteral("⇄") || text->text() == QStringLiteral("↻")) mark = text;
                }
            }
            QVERIFY(mark);
            QVERIFY(sub);
            const QRectF markRect = mark->mapRectToParent(mark->boundingRect());
            const QRectF subRect = sub->mapRectToParent(sub->boundingRect());
            QVERIFY2(subRect.right() + 2.0 <= markRect.left(),
                     qPrintable(QStringLiteral("cycle=%1: text right %2, mark left %3")
                                    .arg(cycle).arg(subRect.right()).arg(markRect.left())));
            QVERIFY(item.frame().contains(markRect.center()));

            const qreal spacing =
                JosekiTreeNodeItem::requiredColumnSpacing(content.label, content.subLabel, true, true);
            QVERIFY2(spacing - item.frame().width() >= 15.0,
                     qPrintable(QStringLiteral("spacing %1, width %2").arg(spacing).arg(item.frame().width())));
        }
    }

    /// パンくずの手のボタンは文字の幅で並び、短い「開始」の後ろだけ間隔が空かない（押すと手数を知らせる）
    void treeWindow_breadcrumbButtonsFitTheirText()
    {
        JosekiTreeWindow win;
        win.resize(900, 500);
        win.setBreadcrumbs({{0, QStringLiteral("開始")},
                            {1, QStringLiteral("▲２六歩(27)")},
                            {2, QStringLiteral("△８四歩(83)")},
                            {3, QStringLiteral("▲２五歩(26)")}});
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));

        QList<QAbstractButton *> buttons;
        const QList<QAbstractButton *> all = win.findChildren<QAbstractButton *>();
        for (QAbstractButton *button : all) {
            if (button->property("breadcrumbPly").isValid()) buttons.append(button);
        }
        QCOMPARE(buttons.size(), 3); // 最後の手は押せない見出し
        std::sort(buttons.begin(), buttons.end(), [](const QAbstractButton *a, const QAbstractButton *b) {
            return a->property("breadcrumbPly").toInt() < b->property("breadcrumbPly").toInt();
        });

        // ボタンの余白（文字の幅を除いた幅）は手の長さによらず同じ。スタイルの最小の幅に広げられない
        const auto padding = [](const QAbstractButton *button) {
            return button->width() - button->fontMetrics().horizontalAdvance(button->text());
        };
        const int startPadding = padding(buttons.constFirst());
        for (const QAbstractButton *button : std::as_const(buttons)) {
            QVERIFY2(qAbs(padding(button) - startPadding) <= 2,
                     qPrintable(QStringLiteral("%1: %2 vs %3").arg(button->text()).arg(padding(button)).arg(startPadding)));
        }

        // 「›」から次の手の文字までの間隔は、押せるボタンの手と最後の見出しで同じ
        QList<QLabel *> separators;
        QLabel *current = nullptr;
        const QList<QLabel *> labels = win.findChildren<QLabel *>();
        for (QLabel *label : labels) {
            if (label->text() == QStringLiteral("›")) separators.append(label);
            if (label->text() == QStringLiteral("▲２五歩(26)")) current = label;
        }
        QVERIFY(current);
        QCOMPARE(separators.size(), 3);
        std::sort(separators.begin(), separators.end(), [](const QLabel *a, const QLabel *b) { return a->x() < b->x(); });
        const auto separatorEnd = [](const QLabel *sep) {
            return sep->x() + sep->contentsRect().left() + sep->fontMetrics().horizontalAdvance(sep->text());
        };
        const QAbstractButton *second = buttons.at(1);
        const int buttonTextStart = second->x() + (second->width() - second->fontMetrics().horizontalAdvance(second->text())) / 2;
        const int gapBeforeButton = buttonTextStart - separatorEnd(separators.at(0));
        const int gapBeforeCurrent = current->x() + current->contentsRect().left() - separatorEnd(separators.at(2));
        QVERIFY2(qAbs(gapBeforeButton - gapBeforeCurrent) <= 2,
                 qPrintable(QStringLiteral("button %1 vs current %2").arg(gapBeforeButton).arg(gapBeforeCurrent)));

        QSignalSpy spy(&win, &JosekiTreeWindow::breadcrumbPlyRequested);
        buttons.at(1)->click();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.constFirst().constFirst().toInt(), 1);
    }

    /// 前方本線トレース（長手数・ソート順・上限打ち切り・循環停止・キャンセル・Snapshot 連携）
    void traceMainLine_longLineSortAndCycle()
    {
        // 平手から 55 手続く合成定跡を作る（1手目のみ 2 候補を登録してソート順を検証）
        JosekiBook book;
        QSet<QString> visited;
        Position pos = Position::hirate();
        visited.insert(pos.positionKey());

        QStringList mainMoves;
        for (int i = 0; i < 55; ++i) {
            const QList<UsiMove> legals = EngineMoveValidator::legalMoves(pos, pos.sideToMove());
            std::optional<UsiMove> picked;
            Position nextPos;
            for (const UsiMove &cand : legals) {
                Position trial = pos;
                if (!trial.apply(cand)) continue;
                if (visited.contains(trial.positionKey())) continue;
                picked = cand;
                nextPos = std::move(trial);
                break;
            }
            QVERIFY2(picked.has_value(), qPrintable(QStringLiteral("failed at ply %1").arg(i)));
            book.putMove(pos.toSfen(), makeMove(picked->toString(), 100, 10));
            mainMoves.append(picked->toString());
            visited.insert(nextPos.positionKey());
            pos = std::move(nextPos);
        }

        // 1手目に高評価だが低頻度の第2候補（別分岐1手のみ）を追加
        const QList<UsiMove> rootLegals = EngineMoveValidator::legalMoves(Position::hirate(), Turn::Black);
        QString altFirst;
        for (const UsiMove &cand : rootLegals) {
            if (cand.toString() != mainMoves.constFirst()) {
                altFirst = cand.toString();
                break;
            }
        }
        QVERIFY(!altFirst.isEmpty());
        book.putMove(hirate(), makeMove(altFirst, 20, 200));

        // BookOrder / Frequency では 55 手の本線を最後まで辿れる
        JosekiTree::MainLineOptions opt;
        opt.startSfen = hirate();
        opt.startPly = 0;
        opt.maxSteps = 100;
        opt.sortOrder = JosekiTree::SortOrder::BookOrder;
        const JosekiTree::MainLineResult full = JosekiTree::traceMainLine(book, opt);
        QVERIFY(!full.canceled);
        QVERIFY(!full.truncated);
        QVERIFY(!full.stoppedByCycle);
        QCOMPARE(full.steps.size(), 55);
        QCOMPARE(full.steps.constFirst().ply, 1);
        QCOMPARE(full.steps.constLast().ply, 55);
        QCOMPARE(full.steps.constLast().move->toString(), mainMoves.constLast());

        // Value 順では評価値 200 の別分岐（1手終端）が選ばれる
        opt.sortOrder = JosekiTree::SortOrder::Value;
        const JosekiTree::MainLineResult byVal = JosekiTree::traceMainLine(book, opt);
        QCOMPARE(byVal.steps.size(), 1);
        QCOMPARE(byVal.steps.constFirst().move->toString(), altFirst);

        // maxSteps 未満で打ち切られた場合は truncated == true
        opt.sortOrder = JosekiTree::SortOrder::BookOrder;
        opt.maxSteps = 20;
        const JosekiTree::MainLineResult capped = JosekiTree::traceMainLine(book, opt);
        QCOMPARE(capped.steps.size(), 20);
        QVERIFY(capped.truncated);

        // JosekiTree::build に mainLineMaxSteps を渡すと forwardMainLine が同時構築される
        JosekiTree::Options buildOpt;
        buildOpt.rootSfen = hirate();
        buildOpt.maxDepth = 4;
        buildOpt.mainLineMaxSteps = 100;
        const JosekiTree::Snapshot snap = JosekiTree::build(book, buildOpt);
        QCOMPARE(snap.forwardMainLine.size(), 55);
        QVERIFY(!snap.forwardMainLineTruncated);

        // 循環定跡（2h3h -> 8b7b -> 3h2h -> 7b8b）は初期局面に戻る直前の 3 手目で安全停止する
        JosekiBook cyclicBook;
        cyclicBook.putMove(hirate(), makeMove(QStringLiteral("2h3h"), 10));
        cyclicBook.putMove(sfenAfterMoves(hirate(), {"2h3h"}), makeMove(QStringLiteral("8b7b"), 10));
        cyclicBook.putMove(sfenAfterMoves(hirate(), {"2h3h", "8b7b"}), makeMove(QStringLiteral("3h2h"), 10));
        cyclicBook.putMove(sfenAfterMoves(hirate(), {"2h3h", "8b7b", "3h2h"}), makeMove(QStringLiteral("7b8b"), 10));
        JosekiTree::MainLineOptions cycOpt;
        cycOpt.startSfen = hirate();
        cycOpt.maxSteps = 50;
        const JosekiTree::MainLineResult cyc = JosekiTree::traceMainLine(cyclicBook, cycOpt);
        QVERIFY(cyc.stoppedByCycle);
        QCOMPARE(cyc.steps.size(), 3);

        // キャンセル対応
        CancelFlag canceled = makeCancelFlag();
        canceled->store(true, std::memory_order_relaxed);
        QVERIFY(JosekiTree::traceMainLine(book, opt, canceled).canceled);
    }

    /// 定跡ツリー内の矢印ボタン・手数入力（案A: 棋譜を動かさず移動）・別分岐ジャンプ・棋譜反映
    void controller_treeNavigationButtonsAndPlyJump()
    {
        JosekiSettings::josekiTreeMaxDepth.set(6);
        JosekiSettings::josekiTreeMinFrequency.set(0);
        JosekiSettings::josekiTreeMinRatioPercent.set(0.0);
        JosekiSettings::josekiTreeMovesPerPosition.set(4);
        JosekiSettings::josekiTreeSortOrder.set(static_cast<int>(JosekiTree::SortOrder::BookOrder));
        JosekiSettings::josekiTreeRootMode.set(static_cast<int>(JosekiTreeWindow::RootMode::FollowCurrent));

        // 50 手続く本線＋1手目の別分岐から 25 手続く定跡を構築する
        JosekiBook book;
        QSet<QString> visited;
        QList<QString> mainSfens{hirate()};
        Position pos = Position::hirate();
        visited.insert(pos.positionKey());
        QString firstMainMove;
        for (int i = 0; i < 50; ++i) {
            const QList<UsiMove> legals = EngineMoveValidator::legalMoves(pos, pos.sideToMove());
            std::optional<UsiMove> picked;
            Position nextPos;
            for (const UsiMove &cand : legals) {
                Position trial = pos;
                if (!trial.apply(cand)) continue;
                if (visited.contains(trial.positionKey())) continue;
                picked = cand;
                nextPos = std::move(trial);
                break;
            }
            QVERIFY(picked.has_value());
            if (i == 0) firstMainMove = picked->toString();
            book.putMove(pos.toSfen(), makeMove(picked->toString(), 100, 10));
            visited.insert(nextPos.positionKey());
            mainSfens.append(nextPos.toSfen());
            pos = std::move(nextPos);
        }

        // 1手目の別分岐（25手続く）
        QList<QString> altSfens{hirate()};
        QString altFirstMove;
        {
            Position altPos = Position::hirate();
            const QList<UsiMove> rootLegals = EngineMoveValidator::legalMoves(altPos, Turn::Black);
            for (const UsiMove &cand : rootLegals) {
                if (cand.toString() == firstMainMove) continue;
                Position trial = altPos;
                if (!trial.apply(cand) || visited.contains(trial.positionKey())) continue;
                altFirstMove = cand.toString();
                book.putMove(altPos.toSfen(), makeMove(altFirstMove, 50, 5));
                visited.insert(trial.positionKey());
                altSfens.append(trial.toSfen());
                altPos = std::move(trial);
                break;
            }
            QVERIFY(!altFirstMove.isEmpty());
            for (int i = 1; i < 25; ++i) {
                const QList<UsiMove> legals = EngineMoveValidator::legalMoves(altPos, altPos.sideToMove());
                std::optional<UsiMove> picked;
                Position nextPos;
                for (const UsiMove &cand : legals) {
                    Position trial = altPos;
                    if (!trial.apply(cand) || visited.contains(trial.positionKey())) continue;
                    picked = cand;
                    nextPos = std::move(trial);
                    break;
                }
                QVERIFY(picked.has_value());
                book.putMove(altPos.toSfen(), makeMove(picked->toString(), 50, 5));
                visited.insert(nextPos.positionKey());
                altSfens.append(nextPos.toSfen());
                altPos = std::move(nextPos);
            }
        }

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("nav_book.db"));
        QVERIFY(JosekiBookFile::save(dbPath, book).success);

        QMainWindow mainWindow;
        JosekiBookSession bookSession;
        bookSession.startLoad(dbPath);
        QTRY_VERIFY(!bookSession.isBusy());

        KifuBranchTree kifuTree;
        kifuTree.setRootSfen(hirate());
        KifuNavigationState navState(&kifuTree);
        KifuNavigationController navController(&navState);
        AppActivityState activity;
        GameChannels channels(&activity);
        OperationPolicy policy({&activity, &channels, nullptr});
        BranchTreeEditController branchEdit({&kifuTree, &navState, &navController, &policy, &mainWindow});
        GameBoard gameBoard;
        ShogiView shogiView;
        shogiView.setBoard(gameBoard.board());
        BoardInteractionController boardInteraction(&shogiView, gameBoard.board());
        PositionEditSession positionEdit({&shogiView, &boardInteraction, {}, &activity});
        BoardMoveController boardMoves({&gameBoard, &boardInteraction, &activity, &positionEdit, &branchEdit, &policy, &channels});

        JosekiTreeWindowController::Deps deps;
        deps.parentWidget = &mainWindow;
        deps.book = &bookSession;
        deps.navState = &navState;
        deps.operationPolicy = &policy;
        deps.activity = &activity;
        deps.boardMoves = &boardMoves;
        deps.branchEdit = &branchEdit;
        deps.navController = &navController;

        JosekiTreeWindowController controller(deps);
        auto *dock = new QDockWidget(QStringLiteral("定跡ツリー"), &mainWindow);
        dock->setWidget(controller.treeWindow());
        mainWindow.addDockWidget(Qt::BottomDockWidgetArea, dock);
        controller.attachDock(dock);
        mainWindow.show();
        controller.showAndRaiseDock();

        JosekiTreeWindow *win = controller.treeWindow();
        JosekiTreeView *view = win->treeView();
        auto *firstBtn = win->findChild<QPushButton *>(QStringLiteral("josekiTreeNavFirst"));
        auto *back10Btn = win->findChild<QPushButton *>(QStringLiteral("josekiTreeNavBack10"));
        auto *prevBtn = win->findChild<QPushButton *>(QStringLiteral("josekiTreeNavPrev"));
        auto *nextBtn = win->findChild<QPushButton *>(QStringLiteral("josekiTreeNavNext"));
        auto *fwd10Btn = win->findChild<QPushButton *>(QStringLiteral("josekiTreeNavFwd10"));
        auto *lastBtn = win->findChild<QPushButton *>(QStringLiteral("josekiTreeNavLast"));
        auto *plySpin = win->findChild<QSpinBox *>(QStringLiteral("josekiTreePlySpin"));
        auto *maxPlyLabel = win->findChild<QLabel *>(QStringLiteral("josekiTreeMaxPly"));
        auto *activateBtn = win->findChild<QPushButton *>(QStringLiteral("josekiTreeActivate"));
        QVERIFY(firstBtn && back10Btn && prevBtn && nextBtn && fwd10Btn && lastBtn);
        QVERIFY(plySpin && maxPlyLabel && activateBtn);

        // 1) 初期状態: 0手目起点、戻る系は無効、進む系と手数入力は有効（最大50手目）
        QTRY_VERIFY(view->snapshot().moveNodeCount() > 0);
        QCOMPARE(view->snapshot().nodes.constFirst().ply, 0);
        QCOMPARE(plySpin->value(), 0);
        QCOMPARE(plySpin->maximum(), 50);
        QCOMPARE(maxPlyLabel->text(), QStringLiteral("/ 50手目"));
        QVERIFY(!firstBtn->isEnabled() && !back10Btn->isEnabled() && !prevBtn->isEnabled());
        QVERIFY(nextBtn->isEnabled() && fwd10Btn->isEnabled() && lastBtn->isEnabled());
        QCOMPARE(navState.currentPly(), 0);

        // 2) 1手進む → 10手進む: 定跡ツリー内だけ 1手目 → 11手目へ進み、棋譜は 0手目のまま
        nextBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 1);
        QCOMPARE(plySpin->value(), 1);
        QCOMPARE(navState.currentPly(), 0);

        fwd10Btn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 11);
        QCOMPARE(plySpin->value(), 11);
        QCOMPARE(navState.currentPly(), 0);

        // 3) 手数入力で 41手目へ直接ジャンプ（棋譜は 0手目のまま）
        plySpin->setValue(41);
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 41);
        QCOMPARE(SfenUtils::normalizeSfenKey(view->snapshot().nodes.constFirst().afterSfen),
                 SfenUtils::normalizeSfenKey(mainSfens.at(41)));
        QCOMPARE(navState.currentPly(), 0);

        // 4) 最後に進む → 終端 50手目（進む系は無効、戻る系は有効）
        lastBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 50);
        QCOMPARE(plySpin->value(), 50);
        QVERIFY(!nextBtn->isEnabled() && !fwd10Btn->isEnabled() && !lastBtn->isEnabled());
        QVERIFY(firstBtn->isEnabled() && back10Btn->isEnabled() && prevBtn->isEnabled());
        QCOMPARE(navState.currentPly(), 0);

        // 5) 1手戻る(49) → 10手戻る(39) → 最初に戻る(0)
        prevBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 49);
        back10Btn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 39);
        firstBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 0);
        QCOMPARE(navState.currentPly(), 0);

        // 6) 別分岐ノードを選択した状態で手数入力 20 → 別分岐の 20手目へジャンプできる
        const int altNodeId = view->snapshot().findByPathKey(altFirstMove);
        QVERIFY(altNodeId > 0);
        view->selectNode(altNodeId);
        plySpin->setValue(20);
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 20);
        QCOMPARE(SfenUtils::normalizeSfenKey(view->snapshot().nodes.constFirst().afterSfen),
                 SfenUtils::normalizeSfenKey(altSfens.at(20)));
        QCOMPARE(plySpin->maximum(), 25);
        QCOMPARE(navState.currentPly(), 0);

        // 7) 探索移動先（20手目）から「この局面へ移動」を押すと棋譜に展開されて 20手目へ移動する
        QVERIFY(activateBtn->isEnabled());
        activateBtn->click();
        QCOMPARE(navState.currentPly(), 20);
        QCOMPARE(SfenUtils::normalizeSfenKey(navState.currentNode()->sfen()),
                 SfenUtils::normalizeSfenKey(altSfens.at(20)));
    }

    /// 次の分岐点まで進む / 前の分岐点へ戻るボタンと別分岐選択時の分岐ジャンプ
    void controller_branchPointNavigation()
    {
        JosekiSettings::josekiTreeMaxDepth.set(6);
        JosekiSettings::josekiTreeMinFrequency.set(0);
        JosekiSettings::josekiTreeMinRatioPercent.set(0.0);
        JosekiSettings::josekiTreeMovesPerPosition.set(4);
        JosekiSettings::josekiTreeSortOrder.set(static_cast<int>(JosekiTree::SortOrder::BookOrder));
        JosekiSettings::josekiTreeRootMode.set(static_cast<int>(JosekiTreeWindow::RootMode::FollowCurrent));

        // 50手本線（15手目と38手目に分岐あり）＋0手目の別分岐（10手目に分岐あり、計18手）を構築
        JosekiBook book;
        QSet<QString> visited;
        QList<Position> mainPositions{Position::hirate()};
        visited.insert(mainPositions.constFirst().positionKey());
        QString firstMainMove;
        for (int i = 0; i < 50; ++i) {
            const Position &cur = mainPositions.constLast();
            const QList<UsiMove> legals = EngineMoveValidator::legalMoves(cur, cur.sideToMove());
            std::optional<UsiMove> picked;
            Position nextPos;
            for (const UsiMove &cand : legals) {
                Position trial = cur;
                if (!trial.apply(cand) || visited.contains(trial.positionKey())) continue;
                picked = cand;
                nextPos = std::move(trial);
                break;
            }
            QVERIFY(picked.has_value());
            if (i == 0) firstMainMove = picked->toString();
            book.putMove(cur.toSfen(), makeMove(picked->toString(), 100, 10));
            visited.insert(nextPos.positionKey());
            mainPositions.append(std::move(nextPos));
        }

        const auto addSideMoveAt = [&](const Position &basePos, const QString &excludeMove) {
            const QList<UsiMove> legals = EngineMoveValidator::legalMoves(basePos, basePos.sideToMove());
            for (const UsiMove &cand : legals) {
                if (cand.toString() == excludeMove) continue;
                Position trial = basePos;
                if (!trial.apply(cand) || visited.contains(trial.positionKey())) continue;
                book.putMove(basePos.toSfen(), makeMove(cand.toString(), 30, 0));
                visited.insert(trial.positionKey());
                return cand.toString();
            }
            return QString();
        };

        // 15手目と38手目に第2候補手を追加して分岐点にする
        QVERIFY(!addSideMoveAt(mainPositions.at(15), book.movesAt(mainPositions.at(15)).constFirst().move).isEmpty());
        QVERIFY(!addSideMoveAt(mainPositions.at(38), book.movesAt(mainPositions.at(38)).constFirst().move).isEmpty());

        // 0手目の第2候補（別分岐）を18手伸ばし、10手目に分岐点を置く
        const QString altFirstMove = addSideMoveAt(Position::hirate(), firstMainMove);
        QVERIFY(!altFirstMove.isEmpty());
        QList<Position> altPositions{Position::hirate()};
        {
            Position p = Position::hirate();
            QVERIFY(p.apply(*UsiMove::parse(altFirstMove)));
            altPositions.append(p);
            for (int i = 1; i < 18; ++i) {
                const Position &cur = altPositions.constLast();
                const QList<UsiMove> legals = EngineMoveValidator::legalMoves(cur, cur.sideToMove());
                std::optional<UsiMove> picked;
                Position nextPos;
                for (const UsiMove &cand : legals) {
                    Position trial = cur;
                    if (!trial.apply(cand) || visited.contains(trial.positionKey())) continue;
                    picked = cand;
                    nextPos = std::move(trial);
                    break;
                }
                QVERIFY(picked.has_value());
                book.putMove(cur.toSfen(), makeMove(picked->toString(), 50, 5));
                visited.insert(nextPos.positionKey());
                altPositions.append(std::move(nextPos));
            }
            QVERIFY(!addSideMoveAt(altPositions.at(10), book.movesAt(altPositions.at(10)).constFirst().move).isEmpty());
        }

        // 単体検証: traceMainLine の分岐点フラグが 0, 15, 38 手目のみ true になること
        JosekiTree::MainLineOptions lineOpt;
        lineOpt.startSfen = hirate();
        lineOpt.maxSteps = 100;
        const JosekiTree::MainLineResult traced = JosekiTree::traceMainLine(book, lineOpt);
        QVERIFY(traced.startIsBranchPoint);
        QCOMPARE(traced.steps.size(), 50);
        for (int i = 0; i < traced.steps.size(); ++i) {
            const int ply = i + 1;
            const bool expectBranch = (ply == 15 || ply == 38);
            QCOMPARE(traced.steps.at(i).isBranchPoint, expectBranch);
        }

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.filePath(QStringLiteral("branch_nav_book.db"));
        QVERIFY(JosekiBookFile::save(dbPath, book).success);

        QMainWindow mainWindow;
        JosekiBookSession bookSession;
        bookSession.startLoad(dbPath);
        QTRY_VERIFY(!bookSession.isBusy());

        KifuBranchTree kifuTree;
        kifuTree.setRootSfen(hirate());
        KifuNavigationState navState(&kifuTree);
        KifuNavigationController navController(&navState);
        AppActivityState activity;
        GameChannels channels(&activity);
        OperationPolicy policy({&activity, &channels, nullptr});
        BranchTreeEditController branchEdit({&kifuTree, &navState, &navController, &policy, &mainWindow});
        GameBoard gameBoard;
        ShogiView shogiView;
        shogiView.setBoard(gameBoard.board());
        BoardInteractionController boardInteraction(&shogiView, gameBoard.board());
        PositionEditSession positionEdit({&shogiView, &boardInteraction, {}, &activity});
        BoardMoveController boardMoves({&gameBoard, &boardInteraction, &activity, &positionEdit, &branchEdit, &policy, &channels});

        JosekiTreeWindowController::Deps deps;
        deps.parentWidget = &mainWindow;
        deps.book = &bookSession;
        deps.navState = &navState;
        deps.operationPolicy = &policy;
        deps.activity = &activity;
        deps.boardMoves = &boardMoves;
        deps.branchEdit = &branchEdit;
        deps.navController = &navController;

        JosekiTreeWindowController controller(deps);
        auto *dock = new QDockWidget(QStringLiteral("定跡ツリー"), &mainWindow);
        dock->setWidget(controller.treeWindow());
        mainWindow.addDockWidget(Qt::BottomDockWidgetArea, dock);
        controller.attachDock(dock);
        mainWindow.show();
        controller.showAndRaiseDock();

        JosekiTreeWindow *win = controller.treeWindow();
        JosekiTreeView *view = win->treeView();
        auto *prevBranchBtn = win->findChild<QPushButton *>(QStringLiteral("josekiTreeNavPrevBranch"));
        auto *nextBranchBtn = win->findChild<QPushButton *>(QStringLiteral("josekiTreeNavNextBranch"));
        QVERIFY(prevBranchBtn && nextBranchBtn);

        QTRY_VERIFY(view->snapshot().moveNodeCount() > 0);
        QVERIFY(!prevBranchBtn->isEnabled());
        QVERIFY(nextBranchBtn->isEnabled());

        // 1) 次の分岐点へ連続移動: 0 → 15 → 38 → 50(終端)、棋譜は 0手目のまま
        nextBranchBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 15);
        QCOMPARE(navState.currentPly(), 0);

        nextBranchBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 38);
        QCOMPARE(navState.currentPly(), 0);

        nextBranchBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 50);
        QVERIFY(!nextBranchBtn->isEnabled());
        QVERIFY(prevBranchBtn->isEnabled());

        // 2) 前の分岐点へ連続移動: 50 → 38 → 15 → 0
        prevBranchBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 38);
        prevBranchBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 15);
        prevBranchBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 0);
        QVERIFY(!prevBranchBtn->isEnabled());
        QCOMPARE(navState.currentPly(), 0);

        // 3) 別分岐ノードを選択して「次の分岐点」→ 別分岐側の 10手目分岐点へジャンプ
        const int altNodeId = view->snapshot().findByPathKey(altFirstMove);
        QVERIFY(altNodeId > 0);
        view->selectNode(altNodeId);
        nextBranchBtn->click();
        QTRY_COMPARE(view->snapshot().nodes.constFirst().ply, 10);
        QCOMPARE(SfenUtils::normalizeSfenKey(view->snapshot().nodes.constFirst().afterSfen),
                 SfenUtils::normalizeSfenKey(altPositions.at(10).toSfen()));
        QCOMPARE(navState.currentPly(), 0);
    }
};

QTEST_MAIN(TestJosekiTree)
#include "tst_joseki_tree.moc"
