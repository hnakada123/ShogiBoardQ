#include <QtTest>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QDockWidget>
#include <QLabel>
#include <QMainWindow>
#include <QPaintEvent>
#include <QScreen>
#include <QWindow>
#include <functional>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include "evaluationchartwidget.h"
#include "stepbuttons.h"
#include "evaluationchartsettingsdialog.h"
#include "evaluationchartview.h"
#include "evaluationseries.h"
#include "analysissettings.h"
#include "settingscommon.h"

namespace {
/// エンジンの score mate の表記（"5"・"-5"・"+"・"-"・"0"）から、手番側から見た評価値を作る
UsiScore mateScore(const QString& text)
{
    if (text == QLatin1String("+") || text == QLatin1String("-")) {
        UsiScore score;
        score.kind = UsiScore::Kind::Mate;
        score.mateWin = text == QLatin1String("+");
        return score;
    }
    return UsiScore::mate(text.toInt());
}
/// 評価値グラフと、それが描く点（点は EvaluationSeries に書き、グラフは描くだけ）
class TestChart : public EvaluationChartWidget
{
public:
    TestChart()
    {
        setSeries(&m_points);
        // 主画面では DialogLauncher が表示設定のダイアログを開く
        connect(this, &EvaluationChartWidget::settingsRequested, this, &TestChart::openSettings);
    }
    EvaluationSeries& points() { return m_points; }
    /// 対局のエンジンの手と同じく、点を足して表示中の手をその手にする
    void appendScoreP1(int ply, const UsiScore& blackScore) { m_points.setScore(0, ply, Turn::Black, blackScore); setCurrentPly(ply); }
    void appendScoreP2(int ply, const UsiScore& blackScore) { m_points.setScore(1, ply, Turn::Black, blackScore); setCurrentPly(ply); }
    /// 棋譜解析と同じく、点だけを足す（グラフは少し待ってから描く）
    void appendScoreP1Buffered(int ply, const UsiScore& blackScore) { m_points.setScore(0, ply, Turn::Black, blackScore); }
    void appendScoreP2Buffered(int ply, const UsiScore& blackScore) { m_points.setScore(1, ply, Turn::Black, blackScore); }
    void clearAll() { m_points.clear(); }
    void trimToPly(int maxPly) { m_points.trimToPly(maxPly); }
    int countP1() const { return m_points.count(0); }
    int countP2() const { return m_points.count(1); }
    /// 表示範囲を固定にする（手数の上限は設定のまま）
    void fixYRange(int yLimit)
    {
        EvaluationChartSettings settings = chartSettings();
        settings.automatic = false;
        settings.yLimit = yLimit;
        setChartSettings(settings);
    }

private:
    void openSettings()
    {
        EvaluationChartSettingsDialog dialog(chartSettings(), axes(), this);
        if (dialog.exec() == QDialog::Accepted) setChartSettings(dialog.settings());
    }

    EvaluationSeries m_points;
};
} // namespace

class TestEvaluationChart : public QObject
{
    Q_OBJECT
private:
    QTemporaryDir m_config;
    bool m_accept = true;
    static EvaluationChartView* view(EvaluationChartWidget& widget)
    {
        return static_cast<EvaluationChartView*>(widget.chartViewWidget());
    }
    static const QList<QPointF>& series(EvaluationChartWidget& widget, int side = 0)
    {
        return view(widget)->seriesPoints(side);
    }
    void editSettings()
    {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        QVERIFY(dialog);
        dialog->findChild<QSpinBox*>(QStringLiteral("evalYLimit"))->setValue(32000);
        dialog->findChild<QSpinBox*>(QStringLiteral("evalYInterval"))->setValue(16000);
        dialog->findChild<QSpinBox*>(QStringLiteral("evalXLimit"))->setValue(120);
        dialog->findChild<QSpinBox*>(QStringLiteral("evalFontSize"))->setValue(11);
        dialog->findChild<QComboBox*>()->setCurrentIndex(1);
        dialog->resize(500, 380);
        if (m_accept) dialog->accept();
        else dialog->reject();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        QCoreApplication::setApplicationName(QStringLiteral("evaluationchart-test"));
        QCoreApplication::setOrganizationName(QStringLiteral("ShogiBoardQ-tests"));
    }
    /// 軸と点の位置は評価値の表示で確かめる（既定の勝率の表示は defaultsToWinRate と winRateMode… で確かめる）
    void init()
    {
        SettingsCommon::openSettings().clear();
        EvaluationChartSettings settings;
        settings.winRateMode = false;
        AnalysisSettings::evalChart.set(settings);
    }

    /// 何も保存していなければ、勝敗の見通しが分かる勝率で表示する
    void defaultsToWinRate()
    {
        QVERIFY(EvaluationChartSettings{}.winRateMode);
        SettingsCommon::openSettings().clear();
        TestChart widget;
        QVERIFY(widget.chartSettings().winRateMode);
        QCOMPARE(widget.axes().yLimit, 100);
        widget.appendScoreP1(1, UsiScore::cp(600));
        QVERIFY(qAbs(series(widget).at(0).y() - 73.1058) < 0.05);
    }

    /// ほかのドックの下へ移しても、線を描く場所のある高さで開く（最小の高さは画面の低いPC向けで、見出しだけになる）
    void opensWithUsefulHeightBelowAnotherDock()
    {
        QMainWindow window;
        window.setCentralWidget(new QWidget);
        auto* upper = new QDockWidget(&window);
        upper->setWidget(new QTableWidget(40, 3, upper));
        window.addDockWidget(Qt::RightDockWidgetArea, upper);
        window.resize(1300, 760);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        auto* chart = new TestChart;
        auto* lower = new QDockWidget(&window);
        lower->setWidget(chart);
        window.addDockWidget(Qt::RightDockWidgetArea, lower);
        QTRY_VERIFY2(chart->height() >= 230, qPrintable(QString::number(chart->height())));
        QVERIFY(chart->minimumHeight() < 200);
    }

    /// 棋譜解析の疑問手・悪手に印を付け、文は損失の大きい手から、重ならない所にだけ添える
    void moveMarksFollowJudgedMoves()
    {
        TestChart widget;
        EvaluationChartSettings settings;
        settings.winRateMode = true;
        widget.setChartSettings(settings);
        widget.resize(900, 360);
        widget.show();
        for (int ply = 0; ply <= 40; ++ply)
            widget.appendScoreP1Buffered(ply, UsiScore::cp(ply < 24 ? 100 : (ply < 25 ? 900 : -900)));
        widget.points().setMoveMark(24, {true, 27.0, QStringLiteral("24手目 △１三角 悪手")});
        widget.points().setMoveMark(25, {true, 63.0, QStringLiteral("25手目 ▲４八銀 悪手")});
        widget.points().setMoveMark(60, {false, 12.0, QStringLiteral("評価値のない手")});
        widget.flushPendingScores();
        const QList<EvaluationChartView::MoveMark> marks = view(widget)->moveMarks();
        QCOMPARE(marks.size(), 2);   // 点の無い手には付けない
        QCOMPARE(marks.at(0).value.x(), 24.0);
        QVERIFY(qAbs(marks.at(0).value.y() - UsiScore::cp(900).winRatePercent()) < 0.01);
        const QList<QRectF> labels = view(widget)->moveMarkLabelRects();
        QCOMPARE(labels.size(), 2);
        QVERIFY(!labels.at(1).isEmpty());
        QVERIFY(labels.at(0).isEmpty() || !labels.at(0).intersects(labels.at(1)));
        for (const QRectF& label : labels)
            QVERIFY(label.isEmpty() || view(widget)->plotArea().contains(label));
        // 表示形式を替えると、印も点と一緒に動く
        settings.winRateMode = false;
        widget.setChartSettings(settings);
        QCOMPARE(view(widget)->moveMarks().at(0).value.y(), 900.0);
        // 手を消せば印も消える
        widget.trimToPly(24);
        QCOMPARE(view(widget)->moveMarks().size(), 1);
        widget.clearAll();
        QVERIFY(view(widget)->moveMarks().isEmpty());
    }

    void automaticRangeExcludesMate()
    {
        TestChart widget;
        widget.appendScoreP1(1, UsiScore::cp(120));
        widget.appendScoreP1(10, UsiScore::cp(450));
        widget.appendScoreP1(11, UsiScore::mate(5));
        QCOMPARE(widget.axes().yLimit, 1000);
        QCOMPARE(widget.axes().xLimit, 20);
        QCOMPARE(series(widget).at(2).y(), 1000.0);
        // 詰みの語は思考の表・棋譜解析の表と同じ「5手詰」。どちらの勝ちかを添える
        QVERIFY2(view(widget)->overlay().summary.contains(QStringLiteral("先手勝ち・5手詰")), qPrintable(view(widget)->overlay().summary));
        widget.appendScoreP1(21, UsiScore::cp(1800));
        QCOMPARE(widget.axes().yLimit, 2000);
        QCOMPARE(widget.axes().xLimit, 30);
        // 大きな通常評価値を勝手に詰みへ変換しない。
        widget.appendScoreP1(22, UsiScore::cp(31111));
        QVERIFY(widget.axes().yLimit >= 31111);
        QVERIFY(!view(widget)->overlay().summary.contains(QStringLiteral("詰み")));
        widget.clearAll();
        QCOMPARE(widget.axes().yLimit, 1000);
        QCOMPARE(widget.axes().xLimit, 20);
    }

    // 軸は設定・点の範囲・描く場所の大きさだけで決まる
    void rangeFollowsSettings()
    {
        const QSizeF plot(800, 240);
        EvaluationChartSettings settings;
        settings.winRateMode = false;
        EvaluationChartAxes axes = EvaluationChartRange::compute(settings, 0, 0, plot);
        QCOMPARE(axes.yLimit, 1000);
        QCOMPARE(axes.xLimit, 20);
        axes = EvaluationChartRange::compute(settings, 1800, 21, plot);
        QCOMPARE(axes.yLimit, 2000);
        QCOMPARE(axes.xLimit, 30);

        settings.automatic = false;
        settings.yLimit = 3000;
        settings.xLimit = 300;
        axes = EvaluationChartRange::compute(settings, 1800, 21, plot);
        QCOMPARE(axes.yLimit, 3000);
        QCOMPARE(axes.xLimit, 300);
        // 狭い場所では目盛りを間引く
        QVERIFY(EvaluationChartRange::compute(settings, 0, 0, QSizeF(200, 100)).xInterval > axes.xInterval);
        // 希望の間隔は、文字が重ならない最小の間隔以上の倍数にする
        settings.xInterval = 7;
        const int interval = EvaluationChartRange::compute(settings, 0, 0, plot).xInterval;
        QCOMPARE(interval % 7, 0);
        QVERIFY(interval >= axes.xInterval);
        QVERIFY(interval - 7 < axes.xInterval);
    }

    /// 軸の範囲と間隔を原子的に切り替えるため、途中で目盛りが過大にならない
    void xAxisChangesNeverPassThroughManyTicks()
    {
        TestChart widget;
        widget.resize(800, 300);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        EvaluationChartSettings settings;
        settings.winRateMode = false;
        settings.automatic = false;
        settings.yLimit = 1000;
        settings.xLimit = 100000;
        widget.setChartSettings(settings);
        QCOMPARE(view(widget)->axes().xLimit, EvaluationChartSettings::kMaxXLimit);
        const double highTicks = double(view(widget)->axes().xLimit) / view(widget)->axes().xInterval;
        QVERIFY(highTicks > 0 && highTicks <= 100);
        settings.xLimit = 20;
        widget.setChartSettings(settings);
        QCOMPARE(view(widget)->axes().xLimit, 20);
        const double lowTicks = double(view(widget)->axes().xLimit) / view(widget)->axes().xInterval;
        QVERIFY(lowTicks > 0 && lowTicks <= 100);
    }

    void fixedRangePreservesRawScores()
    {
        TestChart widget;
        EvaluationChartSettings fixed;
        fixed.winRateMode = false;
        fixed.automatic = false;
        fixed.yLimit = 1000;
        fixed.xLimit = 20;
        widget.setChartSettings(fixed);
        widget.appendScoreP1(2, UsiScore::cp(4500));
        widget.appendScoreP2(3, UsiScore::cp(-6500));
        QCOMPARE(widget.axes().yLimit, 1000);
        QCOMPARE(series(widget).at(0).y(), 1000.0);
        QCOMPARE(series(widget, 1).at(0).y(), -1000.0);
        QVERIFY(view(widget)->overlay().summary.contains(QStringLiteral("-6500")));
        QVERIFY(view(widget)->overlay().summary.contains(QStringLiteral("表示範囲外")));
        widget.fixYRange(10000);
        QCOMPARE(series(widget).at(0).y(), 4500.0);
        QCOMPARE(series(widget, 1).at(0).y(), -6500.0);
        widget.appendScoreP1(100, UsiScore::cp(0));
        QCOMPARE(widget.axes().xLimit, 20);
    }

    void matePerspective_data()
    {
        QTest::addColumn<QString>("mate");
        QTest::addColumn<bool>("invert");
        QTest::addColumn<int>("direction");
        QTest::addColumn<QString>("text");
        QTest::newRow("sente-mate") << QStringLiteral("5") << false << 1 << QStringLiteral("先手勝ち・5手詰");
        QTest::newRow("gote-mate") << QStringLiteral("5") << true << -1 << QStringLiteral("後手勝ち・5手詰");
        QTest::newRow("gote-mated") << QStringLiteral("-5") << true << 1 << QStringLiteral("先手勝ち・5手詰");
        QTest::newRow("unknown-win") << QStringLiteral("+") << false << 1 << QStringLiteral("先手勝ち・詰み");
        QTest::newRow("unknown-loss") << QStringLiteral("-") << false << -1 << QStringLiteral("後手勝ち・詰み");
        QTest::newRow("mated-now") << QStringLiteral("0") << false << -1 << QStringLiteral("後手勝ち・詰み");
        QTest::newRow("gote-mated-now") << QStringLiteral("0") << true << 1 << QStringLiteral("先手勝ち・詰み");
    }
    void matePerspective()
    {
        QFETCH(QString, mate);
        QFETCH(bool, invert);
        QFETCH(int, direction);
        QFETCH(QString, text);
        TestChart widget;
        const UsiScore score = mateScore(mate);
        widget.appendScoreP2(12, invert ? score.negated() : score);
        QCOMPARE(series(widget, 1).at(0).y(), double(direction * widget.axes().yLimit));
        QVERIFY2(view(widget)->overlay().summary.contains(text), qPrintable(view(widget)->overlay().summary));
        QVERIFY(view(widget)->overlay().markers.first().edge);
    }

    void resizeKeepsLabelsReadable()
    {
        TestChart widget;
        widget.setRecordLength(120);
        widget.resize(1200, 400);
        widget.show();
        QTest::qWait(30);
        const int wideInterval = widget.axes().xInterval;
        widget.resize(380, 300);
        QTest::qWait(30);
        QVERIFY(widget.axes().xInterval > wideInterval);
        QCOMPARE(widget.axes().xLimit, 120);
        const qreal tickSlots = double(widget.axes().xLimit) / widget.axes().xInterval;
        QVERIFY(view(widget)->plotArea().width() / tickSlots >= 50);
    }

    void pendingScoresRespectUndoAndTrim()
    {
        TestChart widget;
        widget.appendScoreP1Buffered(1, UsiScore::cp(100));
        widget.appendScoreP1Buffered(2, UsiScore::cp(200));
        widget.appendScoreP2Buffered(3, UsiScore::cp(300));
        widget.trimToPly(1);
        widget.flushPendingScores();
        QCOMPARE(widget.countP1(), 1);
        QCOMPARE(widget.countP2(), 0);
        widget.appendScoreP1Buffered(1, UsiScore::cp(500));
        widget.flushPendingScores();
        QCOMPARE(widget.countP1(), 1);
        QCOMPARE(series(widget).at(0).y(), 500.0);
        widget.appendScoreP1Buffered(5, UsiScore::cp(100));
        widget.clearAll();
        widget.flushPendingScores();
        QCOMPARE(widget.countP1(), 0);
    }

    void pendingScoresPreserveNavigation()
    {
        TestChart widget;
        widget.appendScoreP1Buffered(4, UsiScore::cp(100));
        widget.setCurrentPly(5); // 次の局面を解析中。
        widget.flushPendingScores();
        QCOMPARE(widget.currentPly(), 5);
        QCOMPARE(widget.countP1(), 1);
        widget.appendScoreP1Buffered(5, UsiScore::cp(150));
        widget.setCurrentPly(1); // 解析直後にユーザーが過去の手へ移動。
        widget.flushPendingScores();
        QCOMPARE(widget.currentPly(), 1);
        QCOMPARE(widget.countP1(), 2);
    }

    // 棋譜の現在行が動くたび（対局中は1手ごとに2回）に、点と表示範囲が変わらなければ作り直さず、
    // 現在の手の線と表示だけを更新する。結果は作り直した場合と同じ
    void currentPlyMoveKeepsSeries()
    {
        const auto fill = [](TestChart& widget) {
            widget.resize(900, 360);
            for (int ply = 1; ply <= 14; ++ply) widget.appendScoreP1(ply, UsiScore::cp(ply * 173 - 900));
            widget.appendScoreP2(15, mateScore(QStringLiteral("+")));
        };
        TestChart widget;
        fill(widget);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        QSignalSpy replaced(view(widget), &EvaluationChartView::seriesPointsReplaced);
        const auto p1Replacements = [&replaced]() {
            int n = 0;
            for (const auto& args : std::as_const(replaced))
                if (args.at(0).toInt() == 0) ++n;
            return n;
        };
        const EvaluationChartAxes axes = widget.axes();

        widget.setRecordLength(15);
        widget.setCurrentPly(6);
        widget.setRecordLength(15);
        widget.setCurrentPly(9);
        QCOMPARE(p1Replacements(), 0);
        QVERIFY(widget.axes() == axes);
        QCOMPARE(widget.currentPly(), 9);

        // 作り直した場合（新しく作って同じ手へ移動）と、点・現在の手の印・表示・線が同じ
        TestChart rebuilt;
        fill(rebuilt);
        rebuilt.trimToPly(15);
        rebuilt.setCurrentPly(9);
        QCOMPARE(view(widget)->overlay().summary, view(rebuilt)->overlay().summary);
        QCOMPARE(view(widget)->overlay().currentPly, view(rebuilt)->overlay().currentPly);
        QCOMPARE(view(widget)->overlay().markers.size(), view(rebuilt)->overlay().markers.size());
        for (qsizetype i = 0; i < view(widget)->overlay().markers.size(); ++i) {
            QCOMPARE(view(widget)->overlay().markers.at(i).value, view(rebuilt)->overlay().markers.at(i).value);
            QCOMPARE(view(widget)->overlay().markers.at(i).selected, view(rebuilt)->overlay().markers.at(i).selected);
        }
        QCOMPARE(series(widget, 0), series(rebuilt, 0));
        QCOMPARE(series(widget, 1), series(rebuilt, 1));

        // 点を足したときは作り直す。記録が伸びただけ（対局中の棋譜欄の行追加）のときは、
        // 横の表示範囲は広げるが、点は変わらないので系列は作り直さない
        widget.appendScoreP1(16, UsiScore::cp(50));
        QCOMPARE(p1Replacements(), 1);
        QCOMPARE(series(widget).size(), 15);
        widget.setCurrentPly(16);
        QCOMPARE(p1Replacements(), 1);
        widget.setRecordLength(25);
        QCOMPARE(p1Replacements(), 1);
        QCOMPARE(widget.axes().xLimit, 30);
        QCOMPARE(series(widget).size(), 15);
        // 点を収める縦の表示範囲が変わるときは、同じ点でも表示する値が変わるので作り直す
        widget.fixYRange(500);
        QVERIFY(p1Replacements() >= 2);
    }

    // 表示中の手を移すだけなら、グラフは変わった所（見出しの文・「N手目」の札・前と今の点の印・縦の線）だけを
    // 描き直す。全体を描き直した画面と同じになる
    void currentPlyMoveRepaintsOnlyChangedParts()
    {
        TestChart widget;
        widget.resize(900, 360);
        for (int ply = 1; ply <= 14; ++ply) widget.appendScoreP1(ply, UsiScore::cp(ply * 173 - 900));
        widget.setRecordLength(20);
        widget.setCurrentPly(3);
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        QTest::qWait(150);  // 点をまとめて描く待ち
        QWidget* area = view(widget);

        struct PaintSpy : QObject {
            QRegion region;
            int fullPaints = 0;
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Paint) {
                    const QRegion& painted = static_cast<QPaintEvent*>(event)->region();
                    region += painted;
                    if ((QRegion(static_cast<QWidget*>(watched)->rect()) - painted).isEmpty()) ++fullPaints;
                }
                return QObject::eventFilter(watched, event);
            }
        };
        const auto areaOf = [](const QRegion& region) {
            qint64 total = 0;
            for (const QRect& rect : region) total += qint64(rect.width()) * rect.height();
            return total;
        };
        // 画面に出ている絵（部分描画の結果）と、全体を描き直した絵で、違う画素の数（合成の丸めの ±2 は数えない。
        // 線の縁の半透明の画素は、部分描画と全体の描画で丸めが違い、macOS では 2 違うことがある。描き残しなら
        // 線と背景ほど違う）
        constexpr int kRounding = 2;
        const auto stalePixels = [&widget, area]() {
            const auto grab = [&widget] {
                return widget.windowHandle()->screen()->grabWindow(widget.winId()).toImage()
                    .convertToFormat(QImage::Format_ARGB32);
            };
            const QImage partial = grab();
            area->repaint();
            QCoreApplication::processEvents();
            const QImage full = grab();
            if (partial.size() != full.size()) return -1;
            int stale = 0;
            for (int y = 0; y < full.height(); ++y) {
                const auto* a = reinterpret_cast<const QRgb*>(partial.constScanLine(y));
                const auto* b = reinterpret_cast<const QRgb*>(full.constScanLine(y));
                for (int x = 0; x < full.width(); ++x) {
                    if (qAbs(qRed(a[x]) - qRed(b[x])) > kRounding || qAbs(qGreen(a[x]) - qGreen(b[x])) > kRounding
                        || qAbs(qBlue(a[x]) - qBlue(b[x])) > kRounding)
                        ++stale;
                }
            }
            return stale;
        };
        const auto step = [&](const std::function<void()>& change) {
            PaintSpy spy;
            area->installEventFilter(&spy);
            change();
            for (int i = 0; i < 3; ++i) QCoreApplication::processEvents();
            area->removeEventFilter(&spy);
            return std::make_pair(areaOf(spy.region), spy.fullPaints);
        };
        const qint64 whole = qint64(area->width()) * area->height();
        QCOMPARE(stalePixels(), 0);
        // 表示した直後の1回は、Qt Charts が線の位置を決め直して全体を描く
        step([&] { widget.setRecordLength(20); widget.setCurrentPly(5); });
        QCOMPARE(stalePixels(), 0);

        for (const int ply : {9, 10, 2, 14, 17, 0}) {
            const auto [painted, fullPaints] = step([&] {
                widget.setRecordLength(20);
                widget.setCurrentPly(ply);
            });
            QVERIFY2(painted > 0 && painted * 4 < whole && fullPaints == 0,
                     qPrintable(QStringLiteral("ply %1: repainted %2 of %3 px, full %4").arg(ply).arg(painted).arg(whole).arg(fullPaints)));
            QCOMPARE(stalePixels(), 0);
        }
        // 同じ手のままなら描き直さない
        QCOMPARE(step([&] { widget.setRecordLength(20); widget.setCurrentPly(0); }).first, 0);
        // 点が増える・表示範囲が変わるときも、描き残しが無い
        step([&] { widget.appendScoreP1(15, UsiScore::cp(1200)); });
        QTest::qWait(150);
        QCOMPARE(stalePixels(), 0);
        step([&] { widget.appendScoreP2(16, mateScore(QStringLiteral("+"))); });
        QTest::qWait(150);
        QCOMPARE(stalePixels(), 0);
        step([&] { widget.fixYRange(500); });
        QCOMPARE(stalePixels(), 0);
        step([&] { widget.setRecordLength(120); });
        QCOMPARE(stalePixels(), 0);
        step([&] { widget.resize(700, 300); });
        QTest::qWait(50);
        QCOMPARE(stalePixels(), 0);
        step([&] { widget.setCurrentPly(7); });
        QCOMPARE(stalePixels(), 0);
    }

    // ウィンドウが前面になる・後ろに回るだけでは、グラフを描き直さない（見た目は変わらない。
    // Qt はグラフの部品に前面・後ろの知らせを送り、部品は知らせのたびに全体を描き直す）
    void windowActivationDoesNotRepaintChart()
    {
        TestChart widget;
        widget.resize(900, 360);
        for (int ply = 1; ply <= 14; ++ply) widget.appendScoreP1(ply, UsiScore::cp(ply * 173 - 900));
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        QTest::qWait(150);
        struct PaintCounter : QObject {
            int paints = 0;
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Paint) ++paints;
                return QObject::eventFilter(watched, event);
            }
        } counter;
        view(widget)->installEventFilter(&counter);
        for (const QEvent::Type type : {QEvent::WindowDeactivate, QEvent::WindowActivate, QEvent::WindowDeactivate}) {
            QEvent event(type);
            QCoreApplication::sendEvent(&widget, &event);
            for (int i = 0; i < 3; ++i) QCoreApplication::processEvents();
        }
        QCOMPARE(counter.paints, 0);
    }

    void settingsPersistAndCancel()
    {
        {
            TestChart widget;
            widget.resize(1000, 420);
            widget.show();
            QTest::qWait(30);
            m_accept = false;
            QTimer::singleShot(0, this, &TestEvaluationChart::editSettings);
            widget.findChild<QPushButton*>(QStringLiteral("evalDisplaySettings"))->click();
            QCOMPARE(widget.axes().yLimit, 1000);
            QCOMPARE(widget.chartSettings().labelFontSize, 10);
            m_accept = true;
            QTimer::singleShot(0, this, &TestEvaluationChart::editSettings);
            widget.findChild<QPushButton*>(QStringLiteral("evalDisplaySettings"))->click();
            QCOMPARE(widget.axes().yLimit, 32000);
            QCOMPARE(widget.axes().yInterval, 16000);
        }
        EvaluationChartWidget restored;
        restored.resize(1000, 420);
        restored.show();
        QTest::qWait(30);
        QCOMPARE(restored.axes().yLimit, 32000);
        QCOMPARE(restored.axes().yInterval, 16000);
        QCOMPARE(restored.axes().xLimit, 120);
        QCOMPARE(restored.chartSettings().labelFontSize, 11);
        QCOMPARE(AnalysisSettings::evalChartSettingsSize(), QSize(500, 380));
        QVERIFY(!AnalysisSettings::evalChart().automatic);
        QCOMPARE(AnalysisSettings::evalChart().yLimit, 32000);
        restored.findChild<QComboBox*>(QStringLiteral("evalRangeMode"))->setCurrentIndex(0);
        QCOMPARE(restored.axes().yLimit, 1000);
        QVERIFY(AnalysisSettings::evalChart().automatic);
    }

    void navigationAndHover()
    {
        TestChart widget;
        widget.resize(1000, 400);
        widget.appendScoreP1(5, UsiScore::cp(4500));
        widget.fixYRange(1000);
        widget.show();
        QTest::qWait(30);
        auto* chartView = view(widget);
        QSignalSpy spy(&widget, &EvaluationChartWidget::plyClicked);
        // タイトル領域をクリックしても棋譜を移動しない。
        QTest::mouseClick(chartView, Qt::LeftButton, Qt::NoModifier, QPoint(10, 10));
        QCOMPARE(spy.count(), 0);
        const QPoint point = chartView->mapToPosition(QPointF(5, 500)).toPoint();
        QTest::mouseClick(chartView, Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.takeFirst().at(0).toInt(), 5);
        QTest::mouseMove(chartView, point);
        auto* tooltip = chartView->findChild<QLabel*>(QStringLiteral("evalTooltip"));
        QTRY_VERIFY(tooltip->isVisible());
        QVERIFY(tooltip->text().contains(QStringLiteral("4500")));
        widget.setCurrentPly(6);
        QVERIFY(chartView->overlay().summary.contains(QStringLiteral("評価値なし")));
    }

    void disabledNavigationKeepsDisplayControls_data()
    {
        QTest::addColumn<int>("analysisLine");
        QTest::newRow("game-scores") << -1;
        QTest::newRow("analysis-scores") << 2;
    }

    void disabledNavigationKeepsDisplayControls()
    {
        QFETCH(int, analysisLine);
        TestChart widget;
        widget.resize(1000, 400);
        widget.appendScoreP1(5, UsiScore::cp(450));
        widget.points().setAnalysisLine(analysisLine, analysisLine >= 0 ? QStringLiteral("本譜") : QString());
        widget.show();
        QVERIFY(QTest::qWaitForWindowExposed(&widget));
        auto* chartView = view(widget);
        const auto point = [&]() {
            return chartView->mapToPosition(QPointF(5, 450)).toPoint();
        };
        QSignalSpy normal(&widget, &EvaluationChartWidget::plyClicked);
        QSignalSpy analysis(&widget, &EvaluationChartWidget::analysisPlyClicked);
        const QList<QPushButton*> buttons = widget.stepButtons()->buttons();

        widget.setNavigationEnabled(false);
        QTest::mouseClick(chartView, Qt::LeftButton, Qt::NoModifier, point());
        QCOMPARE(normal.count(), 0);
        QCOMPARE(analysis.count(), 0);
        QCOMPARE(widget.currentPly(), 5);
        for (auto* button : buttons) {
            QVERIFY(!button->isEnabled());
            QSignalSpy clicked(button, &QPushButton::clicked);
            button->click();
            QCOMPARE(clicked.count(), 0);
        }

        // 局面移動を止めても、評価値の確認・更新と表示設定は利用できる。
        QTest::mouseMove(chartView, QPoint(10, 10));
        QTest::mouseMove(chartView, point());
        QTRY_VERIFY(chartView->findChild<QLabel*>(QStringLiteral("evalTooltip"))->isVisible());
        widget.appendScoreP1(7, UsiScore::cp(600));
        QCOMPARE(series(widget).size(), 2);
        QCOMPARE(widget.currentPly(), 7);
        auto* settings = widget.findChild<QPushButton*>(QStringLiteral("evalDisplaySettings"));
        auto* range = widget.findChild<QComboBox*>(QStringLiteral("evalRangeMode"));
        QVERIFY(settings && settings->isEnabled());
        QVERIFY(range && range->isEnabled());
        m_accept = true;
        QTimer::singleShot(0, this, &TestEvaluationChart::editSettings);
        settings->click();
        QCOMPARE(widget.axes().yLimit, 32000);
        QCOMPARE(widget.chartSettings().labelFontSize, 11);

        widget.setNavigationEnabled(true);
        for (auto* button : buttons) QVERIFY(button->isEnabled());
        QTest::mouseClick(chartView, Qt::LeftButton, Qt::NoModifier, point());
        if (analysisLine >= 0) {
            QCOMPARE(normal.count(), 0);
            QCOMPARE(analysis.count(), 1);
            QCOMPARE(analysis.at(0).at(0).toInt(), analysisLine);
            QCOMPARE(analysis.at(0).at(1).toInt(), 5);
        } else {
            QCOMPARE(normal.count(), 1);
            QCOMPARE(normal.at(0).at(0).toInt(), 5);
            QCOMPARE(analysis.count(), 0);
        }
    }

    void navigationButtons()
    {
        TestChart widget;
        widget.resize(1000, 400);
        widget.show();
        QTest::qWait(30);
        const QList<QPushButton*> buttons = widget.stepButtons()->buttons();
        auto* settings = widget.findChild<QPushButton*>(QStringLiteral("evalDisplaySettings"));
        auto* range = widget.findChild<QComboBox*>(QStringLiteral("evalRangeMode"));
        QVERIFY(settings && range);
        const auto rect = [&widget](QWidget* child) { return QRect(child->mapTo(&widget, QPoint()), child->size()); };
        for (qsizetype i = 0; i < buttons.size(); ++i) {
            QVERIFY(buttons[i] && buttons[i]->isVisible());
            if (i > 0) QVERIFY(rect(buttons[i - 1]).right() < rect(buttons[i]).left());
        }
        // 横長では表示範囲・表示設定と同じ行の中央に並べる。
        const QRect first = rect(buttons.first());
        const QRect last = rect(buttons.last());
        QVERIFY(qAbs(first.center().y() - rect(settings).center().y()) <= 1);
        QVERIFY(rect(range).right() < first.left());
        QVERIFY(last.right() < rect(settings).left());
        QVERIFY(qAbs((first.left() + last.right()) / 2 - widget.width() / 2) <= 2);
        const int wideChartTop = rect(widget.chartViewWidget()).top();

        // 幅が足りないときは2行目の中央に回し、どのボタンも欠けない。
        widget.resize(340, 300);
        QTest::qWait(30);
        QVERIFY(rect(buttons.first()).top() > rect(settings).bottom());
        QVERIFY(rect(buttons.first()).top() > rect(range).bottom());
        for (auto* button : buttons) QVERIFY(widget.rect().contains(rect(button)));
        QVERIFY(qAbs((rect(buttons.first()).left() + rect(buttons.last()).right()) / 2 - widget.width() / 2) <= 2);
        QVERIFY(rect(widget.chartViewWidget()).top() > rect(buttons.first()).bottom());
        widget.resize(1000, 400);
        // 1行目に戻すと、ツールバーと全体の配置が順に直る（配置の知らせが何回か回る）ので、落ち着くまで待つ
        QTRY_COMPARE(rect(widget.chartViewWidget()).top(), wideChartTop);
    }

    void analysisNavigationKeepsSourceLineUntilCleared()
    {
        TestChart widget;
        widget.resize(1000, 400);
        widget.appendScoreP1(3, UsiScore::cp(50));
        widget.points().setAnalysisLine(2, QStringLiteral("分岐 1"));
        widget.show();
        QTest::qWait(30);
        auto* chartView = view(widget);
        // 見出しに解析した手順の名前を出す
        QVERIFY(chartView->overlay().summary.startsWith(QStringLiteral("分岐 1  |  ")));
        QSignalSpy normal(&widget, &EvaluationChartWidget::plyClicked);
        QSignalSpy analysis(&widget, &EvaluationChartWidget::analysisPlyClicked);
        const QPoint point = chartView->mapToPosition(QPointF(3, 0)).toPoint();
        QTest::mouseClick(chartView, Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(normal.count(), 0);
        QCOMPARE(analysis.count(), 1);
        QCOMPARE(analysis.at(0).at(0).toInt(), 2);
        QCOMPARE(analysis.at(0).at(1).toInt(), 3);
        widget.clearAll();
        QTest::mouseClick(chartView, Qt::LeftButton, Qt::NoModifier, point);
        QCOMPARE(normal.count(), 1);
        QCOMPARE(analysis.count(), 1);
    }

    void winRateModeConvertsScoresAndPersists()
    {
        QVERIFY(qAbs(UsiScore::cp(0).winRatePercent() - 50.0) < 0.01);
        QVERIFY(qAbs(UsiScore::cp(600).winRatePercent() - 73.1058) < 0.05);
        QVERIFY(qAbs(UsiScore::cp(-600).winRatePercent() - 26.8941) < 0.05);
        QCOMPARE(UsiScore::mate(5).winRatePercent(), 100.0);
        QCOMPARE(UsiScore::mate(-5).winRatePercent(), 0.0);

        {
            TestChart widget;
            widget.resize(1000, 400);
            widget.appendScoreP1(1, UsiScore::cp(0));
            widget.appendScoreP1(2, UsiScore::cp(600));
            widget.appendScoreP1(3, UsiScore::mate(5));
            widget.appendScoreP1(4, UsiScore::mate(-3));
            widget.show();
            QTest::qWait(30);

            auto* displayMode = widget.findChild<QComboBox*>(QStringLiteral("evalDisplayMode"));
            QVERIFY(displayMode);
            QCOMPARE(displayMode->currentIndex(), 0);
            displayMode->setCurrentIndex(1);

            QVERIFY(widget.chartSettings().winRateMode);
            QVERIFY(AnalysisSettings::evalChart().winRateMode);
            QCOMPARE(widget.axes().yLimit, 100);
            QVERIFY(qAbs(series(widget).at(0).y() - 50.0) < 0.01);
            QVERIFY(qAbs(series(widget).at(1).y() - 73.1058) < 0.05);
            QCOMPARE(series(widget).at(2).y(), 100.0);
            QCOMPARE(series(widget).at(3).y(), 0.0);

            widget.setCurrentPly(2);
            QVERIFY2(view(widget)->overlay().summary.contains(QStringLiteral("73.1%")),
                     qPrintable(view(widget)->overlay().summary));
            QVERIFY2(view(widget)->overlay().summary.contains(QStringLiteral("+600")),
                     qPrintable(view(widget)->overlay().summary));
            widget.setCurrentPly(3);
            QVERIFY2(view(widget)->overlay().summary.contains(QStringLiteral("100%")),
                     qPrintable(view(widget)->overlay().summary));
        }

        EvaluationChartWidget restored;
        QVERIFY(restored.chartSettings().winRateMode);
        QCOMPARE(restored.axes().yLimit, 100);
        auto* displayMode = restored.findChild<QComboBox*>(QStringLiteral("evalDisplayMode"));
        QVERIFY(displayMode);
        QCOMPARE(displayMode->currentIndex(), 1);
    }

    void renderExamples()
    {
        const QString directory = qEnvironmentVariable("EVAL_CHART_SCREENSHOTS");
        TestChart widget;
        widget.resize(1100, 400);
        widget.points().setName(0, QStringLiteral("Hayanagi 1.5.0"));
        widget.points().setName(1, QStringLiteral("YaneuraOu"));
        const QList<int> scores{50, 90, 30, -100, -220, -120, 80, 350, 270, 500, 850, 600, 250, -80, -330, -570, -420, -800, -900, -750};
        for (qsizetype i = 0; i < scores.size(); ++i) {
            widget.appendScoreP1(static_cast<int>(i * 2 + 1), UsiScore::cp(scores[i]));
            widget.appendScoreP2(static_cast<int>(i * 2 + 2), UsiScore::cp(scores[i] - 100));
        }
        widget.appendScoreP2(42, UsiScore::mate(-7));
        widget.setCurrentPly(25);
        widget.show();
        QTest::qWait(30);
        QVERIFY(view(widget)->plotArea().height() > 150);
        const QPixmap graph = widget.chartViewWidget()->grab();
        QVERIFY(!graph.isNull());
        if (!directory.isEmpty()) {
            QDir().mkpath(directory);
            QVERIFY(widget.grab().save(directory + QStringLiteral("/evaluation-chart.png")));
            widget.setCurrentPly(42);
            QVERIFY(widget.grab().save(directory + QStringLiteral("/evaluation-chart-mate.png")));
            widget.resize(400, 300);
            QTest::qWait(30);
            QVERIFY(widget.grab().save(directory + QStringLiteral("/evaluation-chart-narrow.png")));
        }
    }
};
QTEST_MAIN(TestEvaluationChart)
#include "tst_evaluationchart.moc"
