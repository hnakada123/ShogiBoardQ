/// @file tst_tsume_piece_role.cpp
/// @brief 詰将棋対局の「この駒の働きを調べる」（TsumePieceRole）: 開始局面の駒1枚を除いた局面と正解手順に沿って比べ、
///        その駒が効いている変化を見つける

#include <QtTest>
#include <QSignalSpy>

#include <algorithm>

#include "kifupresentation.h"
#include "shogiposition.h"
#include "tsumecollection.h"
#include "tsumeevaluationcache.h"
#include "tsumelinereplay.h"
#include "tsumepiecerole.h"
#include "tsumeplaycoordinator.h"
#include "tsumepiecerolewindow.h"

#include <QFile>
#include <QLabel>
#include <QTableView>
#include <QTemporaryDir>

namespace {

/// 探索が終わるはずの局面に使う判定時間（負荷のかかった環境でも足りる長さ。普通は数ミリ秒で終わる）
constexpr int kAmpleMs = 60000;

/// 5手詰: ▲７一角成 △９一玉 ▲８一飛 △９二玉 ▲８二飛成 まで。６一の成香が７一の馬に利いているので、
/// 初手の後に △同玉 と取れない
const QString kLanceProblem = QStringLiteral("1k1+L5/9/4B4/9/9/9/9/9/9 b Rrb4g4s4n3l18p 1");
/// 同じ問題に、詰みに関わらない１九の歩を足した局面（玉方の持駒の歩を1枚減らす）
const QString kSparePawnProblem = QStringLiteral("1k1+L5/9/4B4/9/9/9/9/9/8P b Rrb4g4s4n3l17p 1");
const QStringList kSolution{QStringLiteral("5c7a+"), QStringLiteral("8a9a"), QStringLiteral("R*8a"),
                            QStringLiteral("9a9b"), QStringLiteral("8a8b+")};

using Kind = TsumePieceRole::Outcome::Kind;

/// 調べ終えるまで待つ
#define WAIT_DONE(role)                                                      QTRY_VERIFY_WITH_TIMEOUT(!(role).running(), kAmpleMs * 4);               QCOMPARE((role).stage(), TsumePieceRole::Stage::Done)

} // namespace

class TestTsumePieceRole : public QObject
{
    Q_OBJECT

private slots:
    void originFollowsSolution()
    {
        // 動かしていない駒はそのマス
        QVERIFY((TsumePieceRole::originOf(kSolution, 0, BoardSquare{6, 1}) == BoardSquare{6, 1}));
        QVERIFY((TsumePieceRole::originOf(kSolution, 4, BoardSquare{6, 1}) == BoardSquare{6, 1}));
        // 動かした駒は開始局面のマス（玉方の玉も同じ）
        QVERIFY((TsumePieceRole::originOf(kSolution, 1, BoardSquare{7, 1}) == BoardSquare{5, 3}));
        QVERIFY((TsumePieceRole::originOf(kSolution, 4, BoardSquare{9, 2}) == BoardSquare{8, 1}));
        // 打った駒は開始局面に無い（成った後も）
        QVERIFY(!TsumePieceRole::originOf(kSolution, 3, BoardSquare{8, 1}));
        QVERIFY(!TsumePieceRole::originOf(kSolution, 5, BoardSquare{8, 2}));
        // 駒が離れたマス
        QVERIFY(!TsumePieceRole::originOf(kSolution, 1, BoardSquare{5, 3}));
        // 読めない手
        QVERIFY(!TsumePieceRole::originOf({QStringLiteral("xx")}, 1, BoardSquare{6, 1}));
    }

    void pieceLabel()
    {
        QCOMPARE(KifuPresentation::piece(Piece::BlackPromotedLance, BoardSquare{8, 3}), QStringLiteral("▲８三成香"));
        QCOMPARE(KifuPresentation::piece(Piece::WhiteKing, BoardSquare{1, 2}), QStringLiteral("△１二玉"));
        QCOMPARE(KifuPresentation::piece(Piece::None, BoardSquare{1, 2}), QString());
    }

    void rejectsDefenderKingAndEmptySquare()
    {
        TsumePieceRole role;
        role.configure({}, nullptr);
        QVERIFY(!role.start(kLanceProblem, kSolution, BoardSquare{8, 1}, kAmpleMs));
        QVERIFY(!role.start(kLanceProblem, kSolution, BoardSquare{1, 1}, kAmpleMs));
        QVERIFY(!role.start(kLanceProblem, {QStringLiteral("1a1b")}, BoardSquare{6, 1}, kAmpleMs));
        QVERIFY(!role.running());
    }

    /// ６一の成香を除くと詰まず、初手 ▲７一角成 の後に △同玉 と取る変化ができる
    void findsVariationWherePieceGuards()
    {
        TsumePieceRole role;
        role.configure({}, nullptr);
        QVERIFY(role.start(kLanceProblem, kSolution, BoardSquare{6, 1}, kAmpleMs));
        QVERIFY(role.running());
        WAIT_DONE(role);
        const TsumePieceRole::Report& report = role.report();
        QCOMPARE(report.piece, Piece::BlackPromotedLance);
        QVERIFY(report.movedAt.isEmpty());
        QCOMPARE(report.capturedAt, 0);
        QVERIFY(report.toDefenderHand.applicable);
        QVERIFY(!report.toDefenderHand.exposesKing);
        QCOMPARE(report.toDefenderHand.outcome.kind, Kind::NoMate);
        QVERIFY(report.removed.applicable);
        QCOMPARE(report.removed.outcome.kind, Kind::NoMate);
        QVERIFY(!report.sameLength);
        QVERIFY(report.lineChecked);
        QCOMPARE(report.comparablePlies, static_cast<int>(kSolution.size()));
        QCOMPARE(report.lastFailingPly, 0);
        QVERIFY(report.repliesChecked);
        QCOMPARE(report.unknownCount, 0);

        // 原図の応手はどれも正解手順と同じ所で詰むので、成香の有無で変わるのは △同玉 だけ
        QCOMPARE(report.findings.size(), 1);
        const TsumePieceRole::Finding& found = report.findings.constFirst();
        QCOMPARE(found.ply, 1);
        QCOMPARE(found.move, QStringLiteral("8a7a"));
        QCOMPARE(found.original.kind, Kind::Illegal);   // 成香があると取れない
        QCOMPARE(found.removed.kind, Kind::NoMate);     // 成香が無いと取って詰まない
        QVERIFY(!found.originalEvaluation().has_value());
    }

    /// 詰みに関わらない駒は、除いて玉方の持駒にしても同じ手数で詰むので、そこで終える
    void stopsWhenPieceIsSpare()
    {
        TsumePieceRole role;
        role.configure({}, nullptr);
        QVERIFY(role.start(kSparePawnProblem, kSolution, BoardSquare{1, 9}, kAmpleMs));
        WAIT_DONE(role);
        const TsumePieceRole::Report& report = role.report();
        QCOMPARE(report.piece, Piece::BlackPawn);
        QCOMPARE(report.toDefenderHand.outcome.kind, Kind::Mate);
        QCOMPARE(report.toDefenderHand.outcome.plies, 5);
        QVERIFY(report.sameLength);
        QVERIFY(!report.lineChecked);
        QVERIFY(!report.repliesChecked);
        QVERIFY(report.findings.isEmpty());
    }

    /// 正解手順で動かす駒は、動かす手の前までしか比べない
    void comparesUntilPieceMoves()
    {
        TsumePieceRole role;
        role.configure({}, nullptr);
        QVERIFY(role.start(kLanceProblem, kSolution, BoardSquare{5, 3}, kAmpleMs));
        WAIT_DONE(role);
        const TsumePieceRole::Report& report = role.report();
        QCOMPARE(report.piece, Piece::BlackBishop);
        QCOMPARE(report.movedAt, QList<int>{1});
        QCOMPARE(report.comparablePlies, 0);
        QVERIFY(report.findings.isEmpty());
    }

    /// 結果のウィンドウ: 見出し・まとめ・変化の行。駒がある局面では指せない応手の行は押せない
    void windowListsFindings()
    {
        TsumePieceRole role;
        role.configure({}, nullptr);
        TsumePieceRoleWindow window(&role);
        auto* heading = window.findChild<QLabel*>(QStringLiteral("tsumePieceRoleHeading"));
        auto* summary = window.findChild<QLabel*>(QStringLiteral("tsumePieceRoleSummary"));
        auto* status = window.findChild<QLabel*>(QStringLiteral("tsumePieceRoleStatus"));
        auto* table = window.findChild<QTableView*>(QStringLiteral("tsumePieceRoleTable"));
        QVERIFY(heading && summary && status && table);
        QVERIFY(heading->text().isEmpty());

        QVERIFY(role.start(kLanceProblem, kSolution, BoardSquare{6, 1}, kAmpleMs));
        QCOMPARE(heading->text(), QStringLiteral("▲６一成香 の働き"));
        QVERIFY2(status->text().contains(QStringLiteral("確かめています")), qPrintable(status->text()));
        WAIT_DONE(role);
        QCOMPARE(status->text(), QStringLiteral("調べ終えました。"));
        QVERIFY2(summary->text().contains(QStringLiteral("除いて玉方の持駒にすると: 詰みません。")), qPrintable(summary->text()));
        QVERIFY2(summary->text().contains(QStringLiteral("開始局面だけです")), qPrintable(summary->text()));
        QVERIFY2(summary->text().contains(QStringLiteral("変化）: 1通り。薄い行は")), qPrintable(summary->text()));

        QAbstractItemModel* model = table->model();
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(model->index(0, TsumePieceRoleModel::Ply).data().toString(), QStringLiteral("2手目"));
        QCOMPARE(model->index(0, TsumePieceRoleModel::Reply).data().toString(), QStringLiteral("△同玉(81)"));
        QCOMPARE(model->index(0, TsumePieceRoleModel::WithPiece).data().toString(), QStringLiteral("指せない"));
        QCOMPARE(model->index(0, TsumePieceRoleModel::WithoutPiece).data().toString(), QStringLiteral("詰まない"));
        QCOMPARE(model->index(0, TsumePieceRoleModel::Note).data().toString(), QStringLiteral("この駒が無いときだけ指せる応手"));
        QVERIFY(!(model->flags(model->index(0, 0)) & Qt::ItemIsEnabled));
        // 盤に出せない行には「盤面」のボタンを出さない
        QVERIFY(model->index(0, TsumePieceRoleModel::Board).data().toString().isEmpty());
        QVERIFY(!model->index(0, TsumePieceRoleModel::Board).data(Qt::ToolTipRole).isValid());
        QSignalSpy chosen(&window, &TsumePieceRoleWindow::findingChosen);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, table->visualRect(model->index(0, 1)).center());
        QVERIFY(chosen.isEmpty());
    }

    /// 結果のウィンドウを開いてから見つかった行も、列が中身の幅に広がる（行を足しても、見出しの幅のまま
    /// 「△…」と切れない）
    void windowFitsColumnsToRowsAddedWhileShown()
    {
        TsumePieceRole role;
        role.configure({}, nullptr);
        TsumePieceRoleWindow window(&role);
        auto* table = window.findChild<QTableView*>(QStringLiteral("tsumePieceRoleTable"));
        QVERIFY(table);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCOMPARE(table->model()->rowCount(), 0);

        QVERIFY(role.start(kLanceProblem, kSolution, BoardSquare{6, 1}, kAmpleMs));
        WAIT_DONE(role);
        QCOMPARE(table->model()->rowCount(), 1);
        // 最後の列（備考）は残りの幅まで伸ばす
        for (int column = 0; column < TsumePieceRoleModel::ColumnCount - 1; ++column) {
            const QString text = table->model()->index(0, column).data().toString();
            const int needed = table->fontMetrics().horizontalAdvance(text);
            QTRY_VERIFY2(table->columnWidth(column) > needed,
                         qPrintable(QStringLiteral("column %1 (%2): %3 <= %4")
                                        .arg(column)
                                        .arg(text)
                                        .arg(table->columnWidth(column))
                                        .arg(needed)));
        }
        const int last = TsumePieceRoleModel::ColumnCount - 1;
        QCOMPARE(table->columnViewportPosition(last) + table->columnWidth(last), table->viewport()->width());
    }

    /// 解く画面の司令塔: 正解手順を再生している間だけ調べ、見つけた変化を盤に出す
    void coordinatorShowsFinding()
    {
        QFile file(QFINDTESTDATA("../data/tsumeshogi/tsume_5ply_1000_20261001.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray contents = file.readAll();
        const TsumeCollection::Result parsed = TsumeCollection::parse(QString::fromUtf8(contents));
        QTemporaryDir data;
        TsumeEvaluationCache cache(data.path());
        QVERIFY(cache.open());
        cache.setVerifiedCollection(contents, parsed);
        // 第15問。８一の駒が無ければ、初手の後の △７一玉・△７三玉 で詰まない
        const TsumeProblem& problem = parsed.problems.at(14);
        const std::optional<Position> start = Position::fromSfen(problem.sfen);
        QVERIFY(start);
        const BoardSquare piece{8, 1};
        QVERIFY(start->pieceAt(piece) != Piece::None);
        BoardSquare king;
        BoardSquare empty;
        for (int column = 1; column <= 9; ++column) {
            for (int rank = 1; rank <= 9; ++rank) {
                const Piece at = start->pieceAt(BoardSquare{column, rank});
                if (at == makePiece(opponent(start->sideToMove()), PieceKind::King)) king = {column, rank};
                if (at == Piece::None && !empty.isValid()) empty = {column, rank};
            }
        }
        QVERIFY(king.isValid() && empty.isValid());

        using Check = TsumePlayCoordinator::PieceRoleCheck;
        TsumePlayCoordinator coordinator(nullptr);
        // sharedService 未注入時でも 5 子が単一の TsumeAnalysisService を共有すること
        QCOMPARE(coordinator.findChildren<TsumeAnalysisService*>().size(), 1);
        coordinator.configureProblem(problem, 15, {}, &cache, nullptr, kAmpleMs);
        TsumeLineReplay* replay = coordinator.replay();
        TsumePieceRole* role = coordinator.pieceRole();
        // 対局中は調べない（手順を見せない）
        QCOMPARE(coordinator.pieceRoleCheck(piece), Check::NotOnSolution);
        QCOMPARE(coordinator.pieceRoleCheck(empty), Check::NoPiece);
        QVERIFY(!coordinator.examinePiece(piece));
        QTRY_VERIFY_WITH_TIMEOUT(coordinator.canReview(), kAmpleMs);
        QVERIFY(coordinator.enterSolutionReview());
        QTRY_VERIFY_WITH_TIMEOUT(!replay->loading(), kAmpleMs);
        QVERIFY(replay->available());
        QCOMPARE(replay->baseMoves(), problem.referenceMoves);
        QCOMPARE(coordinator.pieceRoleCheck(piece), Check::Available);
        QCOMPARE(coordinator.pieceRoleCheck(king), Check::DefenderKing);
        QCOMPARE(coordinator.pieceRoleCheck(BoardSquare{10, 1}), Check::NoPiece);   // 駒台

        QVERIFY(coordinator.examinePiece(piece));
        WAIT_DONE(*role);
        const TsumePieceRole::Report& report = role->report();
        QCOMPARE(report.square, piece);
        const auto findingOf = [&report](const QString& move) {
            return std::find_if(report.findings.cbegin(), report.findings.cend(),
                                [&move](const TsumePieceRole::Finding& f) { return f.ply == 1 && f.move == move; });
        };
        const auto first = findingOf(QStringLiteral("8b7a"));
        QVERIFY(first != report.findings.cend());
        QCOMPARE(first->original.kind, Kind::Mate);
        QCOMPARE(first->removed.kind, Kind::NoMate);
        QVERIFY(first->originalEvaluation().has_value());
        QVERIFY(findingOf(QStringLiteral("8b7c")) != report.findings.cend());

        // 結果のウィンドウ: 盤に出せる行には「盤面」のボタン（盤の印）を出し、押すとその変化を知らせる
        {
            TsumePieceRoleWindow window(role);
            auto* table = window.findChild<QTableView*>(QStringLiteral("tsumePieceRoleTable"));
            auto* summary = window.findChild<QLabel*>(QStringLiteral("tsumePieceRoleSummary"));
            QVERIFY(table && summary);
            auto* model = qobject_cast<TsumePieceRoleModel*>(table->model());
            QVERIFY(model);
            int row = -1;
            for (int index = 0; index < model->rowCount(); ++index) {
                if (model->rows().at(index).ply == 1 && model->rows().at(index).move == QStringLiteral("8b7a")) row = index;
            }
            QVERIFY(row >= 0);
            const QModelIndex button = model->index(row, TsumePieceRoleModel::Board);
            QCOMPARE(button.data().toString(), QStringLiteral("盤面"));
            QCOMPARE(button.data(Qt::ToolTipRole).toString(), QStringLiteral("この変化を盤に出します。"));
            QCOMPARE(model->headerData(TsumePieceRoleModel::Board, Qt::Horizontal).toString(), QStringLiteral("盤面"));
            // ボタンがあるので、押せることを文では知らせない
            QVERIFY2(!summary->text().contains(QStringLiteral("行を押すと")), qPrintable(summary->text()));
            QSignalSpy chosen(&window, &TsumePieceRoleWindow::findingChosen);
            window.show();
            QVERIFY(QTest::qWaitForWindowExposed(&window));
            QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, table->visualRect(button).center());
            QCOMPARE(chosen.count(), 1);
            QCOMPARE(chosen.constFirst().at(0).toInt(), 1);
            QCOMPARE(chosen.constFirst().at(1).toString(), QStringLiteral("8b7a"));
        }

        // 見つけた変化を盤に出す（確かめた結果を使うので、探索を待たない）
        QVERIFY(coordinator.choosePieceRoleFinding(1, QStringLiteral("8b7a")));
        QVERIFY(!replay->loading());
        QCOMPARE(replay->currentPly(), 2);
        QCOMPARE(replay->moves().value(1), QStringLiteral("8b7a"));
        QVERIFY(replay->variation().has_value());
        QCOMPARE(replay->totalPlies(), 2 + first->original.plies);
        // 変化を出している間も、同じ局面の別の変化へ移れる
        QVERIFY(coordinator.choosePieceRoleFinding(1, QStringLiteral("8b7c")));
        QCOMPARE(replay->moves().value(1), QStringLiteral("8b7c"));
        // 見つけていない応手は出さない
        QVERIFY(!coordinator.choosePieceRoleFinding(1, QStringLiteral("8b8c")));

        // 対局に戻ると、調べた結果は使わない
        coordinator.returnToGame();
        QCOMPARE(coordinator.pieceRoleCheck(piece), Check::NotOnSolution);
        QVERIFY(!coordinator.choosePieceRoleFinding(1, QStringLiteral("8b7a")));
    }

    void cancelStops()
    {
        TsumePieceRole role;
        role.configure({}, nullptr);
        QSignalSpy changed(&role, &TsumePieceRole::changed);
        QVERIFY(role.start(kLanceProblem, kSolution, BoardSquare{6, 1}, kAmpleMs));
        role.cancel();
        QCOMPARE(role.stage(), TsumePieceRole::Stage::Cancelled);
        QVERIFY(!changed.isEmpty());
        // 中止した後に届く判定の知らせで、結果を変えない
        QTest::qWait(50);
        QCOMPARE(role.stage(), TsumePieceRole::Stage::Cancelled);
        // 問題を替えると結果を忘れる
        role.configure({}, nullptr);
        QCOMPARE(role.stage(), TsumePieceRole::Stage::Idle);
        QCOMPARE(role.report().piece, Piece::None);
    }
};

QTEST_MAIN(TestTsumePieceRole)
#include "tst_tsume_piece_role.moc"
