/// @file tst_joseki_registration.cpp
/// @brief 思考の表・棋譜解析の結果から定跡に登録する操作（JosekiRegistrationController）のテスト

#include <QtTest>
#include <QAction>
#include <QMenu>
#include <QScopeGuard>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QtEndian>

#include "aperybookcodec.h"
#include "josekibooksession.h"
#include "josekiregistrationcontroller.h"
#include "josekitablemodel.h"
#include "notationstyle.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "shogiposition.h"
#include "sfenutils.h"
#include "shogienginethinkingmodel.h"
#include "thinkinginforow.h"

namespace {

/// 解析結果の1行（sfen は解析した局面、beforeSfen はそこに至った手を指す前の局面）
KifuAnalysisRow analysisRow(int ply, const QString &sfen, const QString &usiPv, const UsiScore &blackScore, int depth,
                            const QString &beforeSfen = {})
{
    KifuAnalysisRow row;
    row.ply = ply;
    row.beforeSfen = beforeSfen;
    row.sfen = sfen;
    row.pv = PvText::play(sfen, usiPv);
    row.evaluation = blackScore;
    row.depth = depth;
    return row;
}

} // namespace

class TestJosekiRegistration : public QObject
{
    Q_OBJECT

private:
    static QString hirate() { return SfenUtils::hirateSfen(); }
    static QString afterBlack() { return Position::sfenAfter(hirate(), QStringLiteral("7g7f")); }

    static QString afterWhite() { return Position::sfenAfter(afterBlack(), QStringLiteral("3c3d")); }

    /// 0手目（先手番）・1手目（後手番）・2手目（定跡で読み筋なし）の解析結果。
    /// 表の行には、その手を指す前の局面（直前の行）の読み筋が出る
    static void fillAnalysis(KifuAnalysisListModel &model)
    {
        model.appendRow(analysisRow(0, hirate(), QStringLiteral("7g7f 3c3d"), UsiScore::cp(50), 12));
        model.appendRow(analysisRow(1, afterBlack(), QStringLiteral("3c3d 2g2f"), UsiScore::cp(80), 11, hirate()));
        model.appendRow(analysisRow(2, afterWhite(), QString(), UsiScore{}, -1, afterBlack()));
    }

    QTemporaryDir m_dir;

    /// 前回のファイルの読み込みを待たせる（待っている間は定跡を変えられないので登録できない）
    void waitForDeferredLoad(JosekiBookSession &book)
    {
        const QString path = m_dir.filePath(QStringLiteral("pending.db"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.close();
        book.restore({path}, path, true);
        QVERIFY(!book.canEdit());
    }

    static JosekiRegistrationController::Deps deps(JosekiBookSession *book, const KifuAnalysisListModel *model,
                                                   const QAction *recordBoardMoves = nullptr)
    {
        JosekiRegistrationController::Deps d;
        d.book = book;
        d.recordBoardMoves = recordBoardMoves;
        d.analysisModel = model;
        return d;
    }

private slots:
    /// 結果の表の行は先手から見た評価値なので、後手番の局面では符号を直して登録する
    void analysisRows_registerWithSideToMoveValue()
    {
        KifuAnalysisListModel model;
        fillAnalysis(model);
        JosekiBookSession book;
        JosekiRegistrationController controller(deps(&book, &model));

        const JosekiRegistrationController::BatchResult result = controller.registerAnalysisRows(0, 2, true, true);
        QCOMPARE(result.added, 2);
        QCOMPARE(result.updated, 0);
        const JosekiMove black = book.movesAt(hirate()).constFirst();
        QCOMPARE(black.move, QStringLiteral("7g7f"));
        QCOMPARE(black.nextMove.value_or(QString()), QStringLiteral("3c3d"));
        QCOMPARE(black.value, 50);
        QCOMPARE(black.depth, 12);
        const JosekiMove white = book.movesAt(afterBlack()).constFirst();
        QCOMPARE(white.move, QStringLiteral("3c3d"));
        QCOMPARE(white.nextMove.value_or(QString()), QStringLiteral("2g2f"));
        QCOMPARE(white.value, -80);
        QCOMPARE(white.depth, 11);

        // もう一度登録すると書き換えになる
        const JosekiRegistrationController::BatchResult again = controller.registerAnalysisRows(0, 2, true, true);
        QCOMPARE(again.added, 0);
        QCOMPARE(again.updated, 2);
    }

    /// 手数の範囲と手番で絞る。登録できないとき（定跡ウィンドウの読み込み待ち・読み書き中）は何もしない
    void analysisRows_filterByRangeAndSide()
    {
        KifuAnalysisListModel model;
        fillAnalysis(model);
        JosekiBookSession book;
        JosekiRegistrationController controller(deps(&book, &model));

        QCOMPARE(controller.registerAnalysisRows(1, 2, true, false).added, 0);
        QCOMPARE(controller.registerAnalysisRows(0, 0, false, true).added, 0);
        QVERIFY(book.isEmpty());

        waitForDeferredLoad(book);
        QCOMPARE(controller.registerAnalysisRows(0, 2, true, true).added, 0);
        QVERIFY(book.isEmpty());
        book.newBook();
        QCOMPARE(controller.registerAnalysisRows(1, 2, true, true).added, 1);
        QVERIFY(book.hasPosition(afterBlack()));
        QVERIFY(!book.hasPosition(hirate()));
    }

    /// 思考の表の右クリック: メニューを開いた行の読み筋を登録する（行が入れ替わっても開いたときの値）
    void thinkingRowMenu_registersFirstMove()
    {
        ShogiEngineThinkingModel thinking;
        ThinkingInfoRow info;
        info.depth = 24;
        info.score = UsiScore::cp(-30);
        info.pv = PvText::play(afterBlack(), QStringLiteral("3c3d 2g2f"));
        thinking.enqueuePrependRow(info, 10);
        thinking.flushPending();
        JosekiBookSession book;
        JosekiRegistrationController controller(deps(&book, nullptr));

        QMenu menu;
        controller.onThinkingRowContextMenu(&thinking, 0, &menu);
        auto *action = menu.findChild<QAction *>(QStringLiteral("josekiRegisterPv"));
        QVERIFY(action);
        QVERIFY(action->isEnabled());
        QVERIFY2(action->text().contains(QStringLiteral("△３四歩")), qPrintable(action->text()));
        thinking.clear();
        action->trigger();
        const JosekiMove move = book.movesAt(afterBlack()).constFirst();
        QCOMPARE(move.move, QStringLiteral("3c3d"));
        QCOMPARE(move.nextMove.value_or(QString()), QStringLiteral("2g2f"));
        QCOMPARE(move.value, -30);
        QCOMPARE(move.depth, 24);

        // 登録できないとき・読み筋が無い行は押せない
        waitForDeferredLoad(book);
        thinking.enqueuePrependRow(info, 10);
        thinking.flushPending();
        QMenu disabledMenu;
        controller.onThinkingRowContextMenu(&thinking, 0, &disabledMenu);
        QVERIFY(!disabledMenu.findChild<QAction *>(QStringLiteral("josekiRegisterPv"))->isEnabled());
        book.newBook();
        info.pv = PvText::play(afterBlack(), QStringList{});
        thinking.enqueuePrependRow(info, 10);
        thinking.flushPending();
        QMenu noPvMenu;
        controller.onThinkingRowContextMenu(&thinking, 0, &noPvMenu);   // 新しい行は先頭
        QVERIFY(!noPvMenu.findChild<QAction *>(QStringLiteral("josekiRegisterPv"))->isEnabled());
    }

    /// 定跡手の表記は定跡ウィンドウの表と同じ JosekiTableModel::moveText（表記の設定に合わせる。監査 M3）
    void registrationTextFollowsNotation()
    {
        NotationStyle::configure(QStringLiteral("en"), QStringLiteral("western"), false);
        const auto restore = qScopeGuard([] {
            NotationStyle::configure(QStringLiteral("ja_JP"), QStringLiteral("auto"), false);
        });
        KifuAnalysisListModel model;
        fillAnalysis(model);
        JosekiBookSession book;
        QStatusBar statusBar;
        JosekiRegistrationController::Deps d = deps(&book, &model);
        d.statusBar = &statusBar;
        JosekiRegistrationController controller(d);
        // 1手目の行に出している読み筋は、開始局面の読み筋（先頭が最善手の 7g7f）
        QMenu menu;
        controller.onAnalysisRowContextMenu(1, &menu);
        auto *action = menu.findChild<QAction *>(QStringLiteral("josekiRegisterPv"));
        QVERIFY(action);
        const QString western = JosekiTableModel::moveText(QStringLiteral("7g7f"), hirate());
        QVERIFY2(!western.contains(QStringLiteral("七")) && western.contains(QStringLiteral("7f")), qPrintable(western));
        QVERIFY2(action->text().contains(western), qPrintable(action->text()));
        action->trigger();
        QVERIFY2(statusBar.currentMessage().contains(western), qPrintable(statusBar.currentMessage()));
    }

    /// 棋譜解析の結果の表の右クリックには、行の登録とまとめての登録を出す
    void analysisRowMenu_hasBothActions()
    {
        KifuAnalysisListModel model;
        fillAnalysis(model);
        JosekiBookSession book;
        JosekiRegistrationController controller(deps(&book, &model));
        // 行の登録は、行に出している読み筋（その手を指す前の局面の読み筋）の最初の手。
        // 2手目の行は1手目を指した後の局面（後手番）の読み筋で、評価値は後手から見た値にする
        QMenu menu;
        controller.onAnalysisRowContextMenu(2, &menu);
        QVERIFY(menu.findChild<QAction *>(QStringLiteral("josekiRegisterPv"))->isEnabled());
        QVERIFY(menu.findChild<QAction *>(QStringLiteral("josekiRegisterAnalysis"))->isEnabled());
        menu.findChild<QAction *>(QStringLiteral("josekiRegisterPv"))->trigger();
        QCOMPARE(book.movesAt(afterBlack()).constFirst().move, QStringLiteral("3c3d"));
        QCOMPARE(book.movesAt(afterBlack()).constFirst().value, -80);
        // 1手目の行は開始局面（先手番）の読み筋
        QMenu firstMenu;
        controller.onAnalysisRowContextMenu(1, &firstMenu);
        firstMenu.findChild<QAction *>(QStringLiteral("josekiRegisterPv"))->trigger();
        QCOMPARE(book.movesAt(hirate()).constFirst().move, QStringLiteral("7g7f"));
        QCOMPARE(book.movesAt(hirate()).constFirst().value, 50);

        // 読み筋を出していない行は、行の登録だけ押せない: 開始局面（指す前の局面が無い）と、
        // 指す前の局面に読み筋の無い行（直前の行が定跡）
        model.appendRow(analysisRow(3, Position::sfenAfter(afterWhite(), QStringLiteral("2g2f")),
                                    QStringLiteral("8c8d"), UsiScore::cp(60), 10, afterWhite()));
        for (const int row : {0, 3}) {
            QMenu noLineMenu;
            controller.onAnalysisRowContextMenu(row, &noLineMenu);
            QVERIFY2(!noLineMenu.findChild<QAction *>(QStringLiteral("josekiRegisterPv"))->isEnabled(),
                     qPrintable(QString::number(row)));
            QVERIFY(noLineMenu.findChild<QAction *>(QStringLiteral("josekiRegisterAnalysis"))->isEnabled());
        }
    }

    /// 「盤の手を登録」: オンの間だけ、まだ無い手を予想応手なし・評価値0・深さ0・出現頻度1で登録する（ある手は変えない）。
    /// 定跡を変えられないとき（前回のファイルの読み込み待ち）は登録しない
    void boardMoves_registeredOnlyWhileChecked()
    {
        JosekiBookSession book;
        QVERIFY(book.addMove(hirate(), {QStringLiteral("7g7f"), QStringLiteral("none"), 10, 32, 1, {}}));
        book.setModified(false);
        QAction record;
        record.setCheckable(true);
        JosekiRegistrationController controller(deps(&book, nullptr, &record));

        // オフ（起動したとき）なら登録しない
        controller.recordBoardMove(afterBlack(), QStringLiteral("3c3d"));
        QVERIFY(!book.hasPosition(afterBlack()));
        QVERIFY(!book.isModified());

        record.setChecked(true);
        controller.recordBoardMove(afterBlack(), QStringLiteral("3c3d"));
        QCOMPARE(book.movesAt(afterBlack()).size(), 1);
        const JosekiMove added = book.movesAt(afterBlack()).constFirst();
        QCOMPARE(added.move, QStringLiteral("3c3d"));
        QVERIFY(!added.nextMove);
        QCOMPARE(added.value, 0);
        QCOMPARE(added.depth, 0);
        QCOMPARE(added.frequency, 1);
        QVERIFY(book.isModified());

        // 登録済みの手は変えない
        controller.recordBoardMove(hirate(), QStringLiteral("7g7f"));
        const JosekiMove kept = book.movesAt(hirate()).constFirst();
        QCOMPARE(kept.value, 10);
        QCOMPARE(kept.depth, 32);
        QCOMPARE(kept.frequency, 1);

        // 前回のファイルの読み込みを待っている間（読み込むと定跡を置き換える）は登録しない
        waitForDeferredLoad(book);
        controller.recordBoardMove(afterBlack(), QStringLiteral("8c8d"));
        QVERIFY(!book.hasMove(afterBlack(), QStringLiteral("8c8d")));
    }

    /// 読み取り専用（オンザフライ）定跡を開いている間は盤の手・読み筋・解析結果の登録をすべて抑止する
    void readOnlyBook_blocksRegistrationAndShowsStatus()
    {
        const QString binPath = m_dir.filePath(QStringLiteral("ro.bin"));
        {
            const auto key = AperyBookCodec::hashFromSfen(hirate());
            const auto move16 = AperyBookCodec::encodeMove16(QStringLiteral("7g7f"));
            QVERIFY(key && move16);
            QByteArray raw(16, Qt::Uninitialized);
            uchar *p = reinterpret_cast<uchar *>(raw.data());
            qToLittleEndian<quint64>(*key, p + 0);
            qToLittleEndian<quint16>(*move16, p + 8);
            qToLittleEndian<quint16>(10, p + 10);
            qToLittleEndian<qint32>(20, p + 12);
            QFile f(binPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(raw), 16);
        }

        JosekiBookSession book;
        QVERIFY(book.startLoad(binPath));
        QTRY_VERIFY_WITH_TIMEOUT(!book.isBusy(), 5000);
        QVERIFY(book.isReadOnly());
        QVERIFY(!book.canEdit());

        KifuAnalysisListModel analysis;
        fillAnalysis(analysis);
        QAction record;
        record.setCheckable(true);
        record.setChecked(true);
        QStatusBar statusBar;
        JosekiRegistrationController::Deps d = deps(&book, &analysis, &record);
        d.statusBar = &statusBar;
        JosekiRegistrationController controller(d);

        controller.recordBoardMove(afterBlack(), QStringLiteral("3c3d"));
        QVERIFY(!book.hasMove(afterBlack(), QStringLiteral("3c3d")));
        QVERIFY(statusBar.currentMessage().contains(QStringLiteral("読み取り専用")));

        QMenu analysisMenu;
        controller.onAnalysisRowContextMenu(1, &analysisMenu);
        auto *pvAct = analysisMenu.findChild<QAction *>(QStringLiteral("josekiRegisterPv"));
        auto *allAct = analysisMenu.findChild<QAction *>(QStringLiteral("josekiRegisterAnalysis"));
        QVERIFY(pvAct && allAct);
        QVERIFY(!pvAct->isEnabled());
        QVERIFY(!allAct->isEnabled());
        QVERIFY(pvAct->toolTip().contains(QStringLiteral("読み取り専用")));
        QVERIFY(allAct->toolTip().contains(QStringLiteral("読み取り専用")));

        const auto batch = controller.registerAnalysisRows(0, 2, true, true);
        QCOMPARE(batch.added, 0);
        QCOMPARE(batch.updated, 0);
    }
};

QTEST_MAIN(TestJosekiRegistration)
#include "tst_joseki_registration.moc"
