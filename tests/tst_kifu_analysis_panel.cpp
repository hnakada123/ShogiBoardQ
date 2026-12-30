/// @file tst_kifu_analysis_panel.cpp
/// @brief 棋譜解析の結果ドック（まとめ・絞り込み・選んだ手の説明・列幅の引き継ぎ）のテスト

#include <QAbstractProxyModel>
#include <QTest>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QHeaderView>
#include <QSplitter>
#include <QToolButton>

#include "analysisresultspanel.h"
#include "analysissettings.h"
#include "elidelabel.h"
#include "kifuanalysisdetailview.h"
#include "kifuanalysishelpdialog.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrowpresenter.h"
#include "kifuanalysisstyle.h"
#include "kifuanalysissummaryview.h"
#include "sfenutils.h"
#include "test_replay.h"
#include "uisettingsmigrator.h"

namespace {
/// 平手から4手を解析した結果（開始局面・先手の最善手・後手の疑問手（損失 13.1%）・先手の最善手・後手の最善手と違う手）
class Fixture
{
public:
    Fixture()
    {
        const QString hirate = SfenUtils::hirateSfen();
        const QStringList moves{QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f"),
                                QStringLiteral("8c8d")};
        line = TestReplay::recordLine(TestReplay::buildSfenRecord(hirate, moves, false),
                                      TestReplay::buildGameMoves(hirate, moves));
        const QStringList kif{QStringLiteral("▲７六歩(77)"), QStringLiteral("△３四歩(33)"), QStringLiteral("▲２六歩(27)"),
                              QStringLiteral("△８四歩(83)")};
        for (int i = 0; i < kif.size(); ++i) line.entries[i].displayText = kif.at(i);
        KifuAnalysisRowPresenter::Refs refs;
        refs.analysisModel = &model;
        refs.line = line;
        KifuAnalysisRowPresenter presenter(refs);
        presenter.append(analyzed(0, 0, {QStringLiteral("7g7f"), QStringLiteral("3c3d")}));
        presenter.append(analyzed(1, -20, {QStringLiteral("8c8d"), QStringLiteral("2g2f")}));
        presenter.append(analyzed(2, 300, {QStringLiteral("2g2f"), QStringLiteral("8c8d")}));
        presenter.append(analyzed(3, 290, {QStringLiteral("4c4d")}));
        presenter.append(analyzed(4, 400, {QStringLiteral("2f2e")}));
    }

    PlyAnalysis analyzed(int ply, int cp, const QStringList& pv) const
    {
        PlyAnalysis analysis;
        analysis.ply = ply;
        analysis.blackScore = UsiScore::cp(cp);
        analysis.pv = PvText::play(line.sfenAt(ply), pv);
        return analysis;
    }

    RecordLine line;
    KifuAnalysisListModel model;
};

QList<int> visibleRows(const AnalysisResultsPanel& panel)
{
    QList<int> rows;
    QAbstractItemModel* model = panel.view()->model();
    const auto* proxy = qobject_cast<const QAbstractProxyModel*>(model);
    for (int row = 0; row < model->rowCount(); ++row) {
        if (panel.view()->isRowHidden(row)) continue;
        rows.append(proxy ? proxy->mapToSource(proxy->index(row, 0)).row() : row);
    }
    return rows;
}

QModelIndex viewIndexForSourceRow(const AnalysisResultsPanel& panel, int sourceRow, int column = 0)
{
    QAbstractItemModel* model = panel.view()->model();
    if (const auto* proxy = qobject_cast<const QAbstractProxyModel*>(model)) {
        return proxy->mapFromSource(proxy->sourceModel()->index(sourceRow, column));
    }
    return model->index(sourceRow, column);
}
} // namespace

class TestKifuAnalysisPanel : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        AnalysisSettings::kifuAnalysisColumnWidths().set({});
        AnalysisSettings::kifuAnalysisSplitterState.remove();
    }

    /// 「表示する手」「手番」のボタンで行を隠し、絞り込んでいる間は手の数と解除の札を出す
    void filterButtonsHideRows()
    {
        Fixture f;
        AnalysisResultsPanel panel;
        panel.setModel(&f.model);
        panel.resize(1200, 700);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* pillBox = panel.findChild<QWidget*>(QStringLiteral("analysisFilterPillBox"));
        auto* pill = panel.findChild<QLabel*>(QStringLiteral("analysisFilterPill"));
        QVERIFY(pillBox && pill);
        QVERIFY(!pillBox->isVisible());
        QCOMPARE(visibleRows(panel), (QList<int>{0, 1, 2, 3, 4}));

        panel.findChild<QToolButton*>(QStringLiteral("analysisFilterJudged"))->click();
        QCOMPARE(visibleRows(panel), (QList<int>{2}));
        QVERIFY(pillBox->isVisible());
        QCOMPARE(pill->text(), QStringLiteral("1手を表示"));

        panel.findChild<QToolButton*>(QStringLiteral("analysisFilterNotBest"))->click();
        QCOMPARE(visibleRows(panel), (QList<int>{2, 4}));
        panel.findChild<QToolButton*>(QStringLiteral("analysisSideBlack"))->click();
        QCOMPARE(visibleRows(panel), QList<int>{});
        QCOMPARE(pill->text(), QStringLiteral("0手を表示"));

        panel.findChild<QToolButton*>(QStringLiteral("analysisFilterClear"))->click();
        QVERIFY(panel.filter().isAll());
        QCOMPARE(visibleRows(panel), (QList<int>{0, 1, 2, 3, 4}));
        QVERIFY(!pillBox->isVisible());
        QVERIFY(panel.findChild<QToolButton*>(QStringLiteral("analysisFilterAll"))->isChecked());
        QVERIFY(panel.findChild<QToolButton*>(QStringLiteral("analysisSideBoth"))->isChecked());
    }

    /// まとめの判定の数を押すと、その手番のその判定の手だけを出す（「表示する手」のボタンはどれも押さない）
    void summaryChipsFilterOneQuality()
    {
        Fixture f;
        AnalysisResultsPanel panel;
        panel.setModel(&f.model);
        panel.resize(1200, 700);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* summary = panel.findChild<KifuAnalysisSummaryView*>();
        QVERIFY(summary && summary->isVisible());
        const QString mistake = QString::number(static_cast<int>(KifuAnalysisRow::MoveQuality::Mistake));
        auto* whiteMistake = panel.findChild<QToolButton*>(QStringLiteral("analysisWhiteQuality") + mistake);
        auto* blackMistake = panel.findChild<QToolButton*>(QStringLiteral("analysisBlackQuality") + mistake);
        QVERIFY(whiteMistake && blackMistake);
        QCOMPARE(whiteMistake->text(), QStringLiteral("疑問手 1"));
        QVERIFY(whiteMistake->isEnabled());
        // 1手もない判定は押せない
        QCOMPARE(blackMistake->text(), QStringLiteral("疑問手 0"));
        QVERIFY(!blackMistake->isEnabled());
        // 一致率と平均損失（最善手と同じ手は 0、後手は 13.1% と 4.2% の平均）
        QCOMPARE(panel.findChild<QLabel*>(QStringLiteral("analysisBlackMatchRate"))->text(), QStringLiteral("100.0%"));
        QCOMPARE(panel.findChild<QLabel*>(QStringLiteral("analysisWhiteMatchRate"))->text(), QStringLiteral("0.0%"));
        QVERIFY(panel.findChild<QLabel*>(QStringLiteral("analysisWhiteAverageLoss"))->text().startsWith(QStringLiteral("8.7%")));

        whiteMistake->click();
        QCOMPARE(panel.filter(), KifuAnalysisFilter::onlyQuality(KifuAnalysisFilter::Side::White,
                                                                 KifuAnalysisRow::MoveQuality::Mistake));
        QCOMPARE(visibleRows(panel), (QList<int>{2}));
        QCOMPARE(panel.findChild<QLabel*>(QStringLiteral("analysisFilterPill"))->text(),
                 QStringLiteral("後手の疑問手だけを表示（1手）"));
        QVERIFY(!panel.findChild<QToolButton*>(QStringLiteral("analysisFilterAll"))->isChecked());
        QVERIFY(panel.findChild<QToolButton*>(QStringLiteral("analysisSideWhite"))->isChecked());
    }

    /// 損失の大きかった手を押すと、隠れていても絞り込みを解いてその行を選ぶ（選んだ行は棋譜の移動に知らせる）
    void largestLossSelectsRow()
    {
        Fixture f;
        AnalysisResultsPanel panel;
        panel.setModel(&f.model);
        panel.resize(1400, 700);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* item = panel.findChild<QAbstractButton*>(QStringLiteral("analysisLargestLoss0"));
        QVERIFY(item);
        QTRY_VERIFY(item->isVisible());
        QVERIFY(!panel.findChild<QAbstractButton*>(QStringLiteral("analysisLargestLoss1"))->isVisible());
        KifuAnalysisFilter blackOnly;
        blackOnly.side = KifuAnalysisFilter::Side::Black;
        panel.setFilter(blackOnly);
        QVERIFY(!viewIndexForSourceRow(panel, 2).isValid());
        QSignalSpy selected(&panel, &AnalysisResultsPanel::rowSelected);
        item->click();
        QVERIFY(panel.filter().isAll());
        QVERIFY(viewIndexForSourceRow(panel, 2).isValid());
        QCOMPARE(panel.view()->currentIndex().row(), 2);
        QCOMPARE(selected.count(), 1);
        QCOMPARE(selected.constFirst().constFirst().toInt(), 2);
    }

    /// 選んだ手の説明: 評価値の変わり方・指した側から見た損失・判定の基準、実戦の進行と最善の進行（直前の行の読み筋）
    void detailExplainsSelectedMove()
    {
        Fixture f;
        AnalysisResultsPanel panel;
        panel.setModel(&f.model);
        panel.resize(1200, 700);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        auto* detail = panel.findChild<KifuAnalysisDetailView*>();
        QVERIFY(detail);

        panel.view()->selectionModel()->setCurrentIndex(viewIndexForSourceRow(panel, 2),
                                                        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        QCOMPARE(detail->row(), 2);
        QCOMPARE(panel.findChild<QLabel*>(QStringLiteral("analysisDetailHeading"))->text(), QStringLiteral("2手目・後手の手"));
        QCOMPARE(panel.findChild<QLabel*>(QStringLiteral("analysisDetailMove"))->text(), QStringLiteral("△３四歩(33)"));
        const QLabel* transition = panel.findChild<QLabel*>(QStringLiteral("analysisDetailTransition"));
        QVERIFY(transition);
        const QString text = transition->text();
        QVERIFY2(text.contains(QStringLiteral("後手の勝率が 13.1% 下がりました")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("疑問手（勝率が 10〜20% 下がった）")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("+300")) && text.contains(QStringLiteral("-20")), qPrintable(text));
        QCOMPARE(panel.findChild<KifuAnalysisBadge*>(QStringLiteral("analysisDetailBadge"))->verdict(),
                 KifuAnalysisRow::Verdict::Mistake);
        // 実戦の進行は指した手と指した後の読み筋、最善の進行は直前の行の読み筋（先頭が最善手の △８四歩）
        auto* actual = panel.findChild<ElideLabel*>(QStringLiteral("analysisDetailActualLine"));
        auto* best = panel.findChild<ElideLabel*>(QStringLiteral("analysisDetailBestLine"));
        QVERIFY(actual && best);
        QVERIFY(best->isVisible());
        QCOMPARE(best->fullText(), f.model.pvText(1));
        QCOMPARE(actual->fullText(), f.model.moveText(2) + f.model.pvText(2));
        QVERIFY(f.model.pvText(1).startsWith(f.model.candidateText(2)));
        // 表の読み筋の列も最善の進行（指す前の局面の読み筋）で、先頭が「最善手」の列の手
        QCOMPARE(viewIndexForSourceRow(panel, 2).siblingAtColumn(KifuAnalysisListModel::PvColumn).data().toString(),
                 best->fullText());
        QSignalSpy boards(&panel, &AnalysisResultsPanel::boardRequested);
        panel.findChild<QPushButton*>(QStringLiteral("analysisDetailBestBoard"))->click();
        panel.findChild<QPushButton*>(QStringLiteral("analysisDetailActualBoard"))->click();
        QCOMPARE(boards.count(), 2);
        QCOMPARE(boards.at(0).constFirst().toInt(), 1);
        QCOMPARE(boards.at(1).constFirst().toInt(), 2);

        // 最善手と同じ手は、最善の進行の代わりに「同じ」と書く
        panel.view()->selectionModel()->setCurrentIndex(viewIndexForSourceRow(panel, 3),
                                                        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        QVERIFY(!panel.findChild<QFrame*>(QStringLiteral("analysisDetailBest"))->isVisible());
        QVERIFY(panel.findChild<QLabel*>(QStringLiteral("analysisDetailBestNote"))->text().contains(QStringLiteral("同じ")));
        QVERIFY(transition->text().contains(QStringLiteral("エンジンの最善手と同じ手です。")));

        // 選択を外すと案内の文に戻る
        panel.selectRow(-1);
        QCOMPARE(detail->row(), -1);
    }

    /// 最も狭いドックでも、判定の札・絞り込みのボタン・進行の見出しの文字を切らない
    void narrowDockKeepsTextReadable()
    {
        Fixture f;
        AnalysisResultsPanel panel;
        panel.setModel(&f.model);
        panel.resize(1300, 900);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        panel.view()->selectionModel()->setCurrentIndex(viewIndexForSourceRow(panel, 2),
                                                        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        panel.setFilter(KifuAnalysisFilter::onlyQuality(KifuAnalysisFilter::Side::White,
                                                        KifuAnalysisRow::MoveQuality::Mistake));
        const int wide = panel.width();
        const int minimum = panel.minimumSizeHint().width();
        QVERIFY2(minimum < 620, qPrintable(QString::number(minimum)));
        for (const int width : {wide, 900, 760, minimum}) {
            panel.resize(width, 900);
            QCOMPARE(panel.width(), width);
            QCoreApplication::processEvents();
            QStringList cut;
            const auto check = [&cut](const QWidget* widget, const QString& name) {
                const int needed = qMin(widget->sizeHint().width(), widget->maximumWidth());
                if (widget->isVisible() && widget->width() < needed)
                    cut.append(QStringLiteral("%1 %2 < %3").arg(name).arg(widget->width()).arg(needed));
            };
            for (const QString& bar : {QStringLiteral("analysisSummaryView"), QStringLiteral("analysisFilterBar")}) {
                const auto* parent = panel.findChild<QWidget*>(bar);
                QVERIFY(parent);
                for (const QToolButton* button : parent->findChildren<QToolButton*>()) check(button, button->objectName());
                QVERIFY(parent->rect().right() + 1 <= panel.width());
            }
            for (const QString& frame : {QStringLiteral("analysisDetailActual"), QStringLiteral("analysisDetailBest")}) {
                const auto* parent = panel.findChild<QFrame*>(frame);
                QVERIFY(parent && parent->isVisible());
                for (const QLabel* label : parent->findChildren<QLabel*>()) {
                    if (!qobject_cast<const ElideLabel*>(label)) check(label, frame + label->text());
                }
                const auto* board = parent->findChild<QPushButton*>();
                QVERIFY(board && board->isVisible());
                QVERIFY(parent->rect().contains(board->geometry()));
                QCOMPARE(board->accessibleName(), QStringLiteral("盤面で見る"));
            }
            QVERIFY2(cut.isEmpty(), qPrintable(QStringLiteral("幅 %1: %2").arg(width).arg(cut.join(QStringLiteral(", ")))));
            // 判定の数が増えても、最小の幅は変わらない
            QCOMPARE(panel.minimumSizeHint().width(), minimum);
        }
    }

    /// 表の「盤面」は、行に出している読み筋（その手を指す前の局面＝直前の行の読み筋）を持つ行を知らせる
    void boardButtonOpensLineShownInRow()
    {
        Fixture f;
        AnalysisResultsPanel panel;
        panel.setModel(&f.model);
        panel.resize(1200, 700);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        QSignalSpy boards(&panel, &AnalysisResultsPanel::boardRequested);
        const auto click = [&panel](int sourceRow) {
            const QModelIndex index = viewIndexForSourceRow(panel, sourceRow, KifuAnalysisListModel::BoardColumn);
            panel.view()->scrollTo(index);
            QTest::mouseClick(panel.view()->viewport(), Qt::LeftButton, Qt::NoModifier,
                              panel.view()->visualRect(index).center());
        };
        click(2);
        QCOMPARE(boards.count(), 1);
        QCOMPARE(boards.constFirst().constFirst().toInt(), 1);
        // 開始局面の行には指す前の局面の読み筋が無いので、開かない
        click(0);
        QCOMPARE(boards.count(), 1);
        // 絞り込みで直前の行が隠れていても、同じ読み筋を開く
        panel.setFilter(KifuAnalysisFilter::onlyQuality(KifuAnalysisFilter::Side::White,
                                                        KifuAnalysisRow::MoveQuality::Mistake));
        QVERIFY(!viewIndexForSourceRow(panel, 1).isValid());
        click(2);
        QCOMPARE(boards.count(), 2);
        QCOMPARE(boards.at(1).constFirst().toInt(), 1);
    }

    /// 下段のドックで主画面を高くさせない: 畳んだ説明の最小の高さを数えず、表は見出しと2行あれば足りる
    void collapsedDetailDoesNotRaiseMinimumHeight()
    {
        Fixture f;
        AnalysisResultsPanel panel;
        panel.setModel(&f.model);
        panel.resize(1200, 700);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        panel.view()->selectionModel()->setCurrentIndex(viewIndexForSourceRow(panel, 2),
                                                        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        auto* splitter = panel.findChild<QSplitter*>(QStringLiteral("analysisResultsSplitter"));
        QVERIFY(splitter);
        const int rowHeight = panel.view()->verticalHeader()->defaultSectionSize();
        QVERIFY2(splitter->minimumSizeHint().height()
                     <= panel.view()->minimumHeight() + splitter->handleWidth(),
                 qPrintable(QStringLiteral("splitter %1, table %2").arg(splitter->minimumSizeHint().height())
                                .arg(panel.view()->minimumHeight())));
        QVERIFY(panel.view()->minimumHeight() <= panel.view()->horizontalHeader()->sizeHint().height() + 3 * rowHeight);
    }

    /// 境目を保存していなければ、表に数行入るときだけ説明を出し、入らなければ畳む
    void detailFollowsAvailableHeight()
    {
        Fixture f;
        AnalysisResultsPanel panel;
        panel.setModel(&f.model);
        panel.resize(1200, 900);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        panel.view()->selectionModel()->setCurrentIndex(viewIndexForSourceRow(panel, 2),
                                                        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        auto* splitter = panel.findChild<QSplitter*>(QStringLiteral("analysisResultsSplitter"));
        QVERIFY(splitter);
        QTRY_VERIFY(splitter->sizes().value(1) > 0);
        panel.resize(1200, panel.minimumSizeHint().height());
        QTRY_COMPARE(splitter->sizes().value(1), 0);
        panel.resize(1200, 900);
        QTRY_VERIFY(splitter->sizes().value(1) > 0);
        QVERIFY(!AnalysisSettings::kifuAnalysisSplitterState.isSaved());
    }

    /// 説明が開いて表が低くなっても、選んだ行は表の見える所に残る
    void currentRowStaysVisibleWhenTableShrinks()
    {
        Fixture f;
        AnalysisResultsPanel panel;
        panel.setModel(&f.model);
        panel.resize(1200, 700);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        QTableView* table = panel.view();
        auto* splitter = panel.findChild<QSplitter*>(QStringLiteral("analysisResultsSplitter"));
        QVERIFY(splitter);
        const int total = splitter->sizes().at(0) + splitter->sizes().at(1);
        splitter->setSizes({total, 0});
        const QModelIndex last = viewIndexForSourceRow(panel, 4);
        table->selectionModel()->setCurrentIndex(last, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
        splitter->setSizes({1, total});
        QTRY_VERIFY(table->viewport()->height() < 4 * table->rowHeight(0));
        QTRY_VERIFY(table->visualRect(last).intersected(table->viewport()->rect()).height() >= table->rowHeight(4) - 2);
    }

    /// 結果の表と説明の境目は動かすと保存し、次に作る表で戻す
    void splitterStateIsSaved()
    {
        Fixture f;
        QByteArray saved;
        {
            AnalysisResultsPanel panel;
            panel.setModel(&f.model);
            panel.resize(1000, 700);
            panel.show();
            QVERIFY(QTest::qWaitForWindowExposed(&panel));
            auto* splitter = panel.findChild<QSplitter*>(QStringLiteral("analysisResultsSplitter"));
            QVERIFY(splitter);
            QList<int> sizes = splitter->sizes();
            const int total = sizes.at(0) + sizes.at(1);
            splitter->setSizes({total - 50, 50});
            // 利用者が境目を動かしたときと同じ知らせ
            emit splitter->splitterMoved(total - 50, 1);
            saved = AnalysisSettings::kifuAnalysisSplitterState();
            QVERIFY(!saved.isEmpty());
        }
        AnalysisResultsPanel restored;
        restored.resize(1000, 700);
        restored.show();
        QVERIFY(QTest::qWaitForWindowExposed(&restored));
        auto* splitter = restored.findChild<QSplitter*>(QStringLiteral("analysisResultsSplitter"));
        QCOMPARE(splitter->saveState(), saved);
    }

    /// 列を組み替える前の保存（8列と7列）は、指し手と候補手（エンジンの最善手）の幅だけを引き継ぐ
    void legacyColumnWidthsMoveToNewColumns_data()
    {
        QTest::addColumn<QList<int>>("legacy");
        QTest::newRow("with-quality") << QList<int>{150, 90, 40, 80, 100, 60, 50, 70};
        QTest::newRow("before-quality") << QList<int>{150, 90, 40, 80, 100, 60, 70};
    }

    void legacyColumnWidthsMoveToNewColumns()
    {
        QFETCH(QList<int>, legacy);
        ListSetting<int>{QStringLiteral("KifuAnalysis/columnWidths"), "width"}.set(legacy);
        UiSettingsMigrator::migrateAll();
        const QList<int> widths = AnalysisSettings::kifuAnalysisColumnWidths()();
        QCOMPARE(widths.size(), int(KifuAnalysisListModel::PvColumn));
        QCOMPARE(widths.value(KifuAnalysisListModel::MoveColumn), 150);
        QCOMPARE(widths.value(KifuAnalysisListModel::CandidateColumn), 90);
        for (const int column : {KifuAnalysisListModel::QualityColumn, KifuAnalysisListModel::LossColumn,
                                 KifuAnalysisListModel::EvaluationColumn, KifuAnalysisListModel::BoardColumn})
            QCOMPARE(widths.value(column), 0);
    }

    /// 「判定の基準」とまとめの「?」は、判定の基準と用語を開くよう知らせる
    void helpButtonsRequestCriteria()
    {
        Fixture f;
        AnalysisResultsPanel panel;
        panel.setModel(&f.model);
        panel.resize(1200, 700);
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        QSignalSpy help(&panel, &AnalysisResultsPanel::helpRequested);
        panel.findChild<QPushButton*>(QStringLiteral("analysisHelpButton"))->click();
        panel.findChild<QToolButton*>(QStringLiteral("analysisMatchRateHelp"))->click();
        panel.findChild<QToolButton*>(QStringLiteral("analysisAverageLossHelp"))->click();
        QCOMPARE(help.count(), 3);
    }

    /// 判定の基準と用語は、判定の札と形勢の段階の境目をモデルの定数から出す
    void criteriaDialogShowsThresholds()
    {
        KifuAnalysisHelpDialog dialog;
        const QList<KifuAnalysisBadge*> badges = dialog.findChildren<KifuAnalysisBadge*>();
        QCOMPARE(badges.size(), 5);
        QString texts;
        const QList<QLabel*> labels = dialog.findChildren<QLabel*>();
        for (const QLabel* label : labels) texts += label->text() + QLatin1Char('\n');
        QVERIFY(texts.contains(QStringLiteral("勝率が 5〜10% 下がった")));
        QVERIFY(texts.contains(QStringLiteral("勝率が 10〜20% 下がった")));
        QVERIFY(texts.contains(QStringLiteral("勝率が 20% 以上下がった")));
        QVERIFY(texts.contains(QStringLiteral("-100 〜 +100 点")));
        QVERIFY(texts.contains(QStringLiteral("601 〜 1,000 点")));
        QVERIFY(texts.contains(QStringLiteral("1,001 点以上")));
    }
};

QTEST_MAIN(TestKifuAnalysisPanel)
#include "tst_kifu_analysis_panel.moc"
