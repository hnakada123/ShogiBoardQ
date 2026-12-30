/// @file tst_ponder_flow.cpp
/// @brief 実GUI・CSAコントローラと模擬USIエンジンによる先読みの回帰テスト
#include <QtTest>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QSpinBox>
#include <QFile>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QCheckBox>
#include <QLabel>
#include <QDockWidget>
#include <QToolButton>
#include "mainwindow.h"
#include "startgamedialog.h"
#include "promotedialog.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"
#include "shogiboard.h"
#include "recordpane.h"
#include "stepbuttons.h"
#include "settingscommon.h"
#include "engineprofilestore.h"
#include "engineslots.h"
#include "matchengineseat.h"
#include "matchtimesource.h"
#include "usi.h"
#include "shogiclock.h"
#include "gameboard.h"
#include "thinkingpanel.h"
#include "engineinfowidget.h"

class TestPonderFlow : public QObject
{
    Q_OBJECT
    std::unique_ptr<MainWindow> m_window;
    QTemporaryDir m_logs;
    QString m_logPath;
    QTimer m_dialogTimer;
    QTimer m_immediateTimer;
    bool m_humanBlack = true;
    bool m_bothEngines = false;
    const QString m_initial = QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1");

    ShogiView* view() const { return m_window->findChild<ShogiView*>(); }
    RecordPane* record() const { return m_window->findChild<RecordPane*>(); }
    int rows() const { return record()->kifuView()->model()->rowCount(); }
    QStringList commands() const
    {
        QFile file(m_logPath);
        if (!file.open(QIODevice::ReadOnly)) return {};
        QStringList result;
        for (const auto& line : QString::fromUtf8(file.readAll()).split('\n', Qt::SkipEmptyParts))
            result.append(line.section(' ', 1)); // プロセスIDを除く
        return result;
    }
    void trigger(const char* name)
    {
        auto* action = m_window->findChild<QAction*>(QString::fromLatin1(name));
        QVERIFY(action);
        QVERIFY(action->isEnabled());
        action->trigger();
        QCoreApplication::processEvents();
    }
    QPoint square(int file, int rank) const
    {
        for (int y = 0; y < view()->height(); y += 8)
            for (int x = 0; x < view()->width(); x += 8)
                if (view()->locationAt(QPoint(x, y)) == BoardLocation::board(file, rank))
                    return QPoint(x, y) + QPoint(view()->fieldSize().width()/3, view()->fieldSize().height()/3);
        return {};
    }
    void move(const QPoint& from, const QPoint& to)
    {
        QTest::mouseClick(view(), Qt::LeftButton, Qt::NoModifier, square(from.x(), from.y()));
        QTest::mouseClick(view(), Qt::LeftButton, Qt::NoModifier, square(to.x(), to.y()));
    }
    void start()
    {
        m_window = std::make_unique<MainWindow>();
        m_window->resize(1400, 1000);
        m_window->show();
        QTest::qWait(50);
        m_dialogTimer.start(20);
        trigger("actionStartGame");
        QVERIFY(record()->isNavigationDisabled());
    }
    void finish()
    {
        trigger("actionBreakOffGame");
        QTRY_VERIFY(!record()->isNavigationDisabled());
    }

public slots:
    void forceEngineMove()
    {
        if (!commands().join('\n').contains("go btime ")) return;
        m_immediateTimer.stop();
        trigger("actionMakeImmediateMove");
    }
    void handleDialog()
    {
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (!widget->isVisible()) continue;
            if (auto* dialog = qobject_cast<StartGameDialog*>(widget)) {
                dialog->findChild<QComboBox*>("comboBoxPlayer1")->setCurrentIndex(m_bothEngines || !m_humanBlack ? 1 : 0);
                dialog->findChild<QComboBox*>("comboBoxPlayer2")->setCurrentIndex(m_bothEngines || m_humanBlack ? 1 : 0);
                // エンジンが参加する対局は時間無制限では開始できないため、十分な持ち時間を入れる。
                dialog->findChild<QSpinBox*>("basicTimeMinutes1")->setValue(10);
                dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok)->click();
            } else if (auto* promotion = qobject_cast<PromoteDialog*>(widget)) {
                promotion->accept();
            } else if (auto* message = qobject_cast<QMessageBox*>(widget)) {
                if (auto* discard = message->button(QMessageBox::Discard)) discard->click();
                else if (auto* yes = message->button(QMessageBox::Yes)) yes->click();
                else message->accept();
            }
        }
    }
private slots:
    void arrowsDuringMatch_data()
    {
        QTest::addColumn<bool>("humanBlack");
        QTest::addColumn<bool>("bothEngines");
        QTest::newRow("human-black") << true << false;
        QTest::newRow("human-white") << false << false;
        QTest::newRow("both-engines") << true << true;
    }
    void arrowsDuringMatch()
    {
        QFETCH(bool, humanBlack);
        QFETCH(bool, bothEngines);
        m_humanBlack = humanBlack;
        m_bothEngines = bothEngines;
        qputenv("AUDIT_ENGINE_WAIT_FOR_STOP", "1");
        qputenv("AUDIT_ENGINE_DELAY", "0.8");
        start();
        auto* master = m_window->findChild<QCheckBox*>("matchArrows");
        auto* ponder = m_window->findChild<QCheckBox*>("ponderArrows");
        auto* description = m_window->findChild<QLabel*>("matchArrowDescription");
        QVERIFY(master && ponder && description);
        for (auto* dock : m_window->findChildren<QDockWidget*>()) {
            if (dock->windowTitle() == QStringLiteral("思考")) { dock->show(); dock->raise(); }
        }
        QTest::qWait(30);
        auto* thinkingPanel = m_window->findChild<ThinkingPanel*>();
        QVERIFY(thinkingPanel);
        QVERIFY(thinkingPanel->info1()->isVisible());
        QCOMPARE(thinkingPanel->info2()->isVisible(), bothEngines);
        const auto thinkingViews = thinkingPanel->info1()->parentWidget()
            ->findChildren<QTableView*>(QString(), Qt::FindDirectChildrenOnly);
        QCOMPARE(thinkingViews.size(), 2);
        QCOMPARE(thinkingViews.at(1)->isVisible(), bothEngines);
        QVERIFY(thinkingViews.at(0)->model() != thinkingViews.at(1)->model());
        QVERIFY(!master->isChecked());
        QVERIFY(!ponder->isEnabled());
        if (humanBlack && !bothEngines) move(QPoint(7, 7), QPoint(7, 6));
        QTRY_VERIFY(commands().join('\n').contains("go btime "));
        QTest::qWait(100);
        QVERIFY(view()->highlighting()->arrows().isEmpty());
        master->setChecked(true);
        QTRY_COMPARE(view()->highlighting()->arrows().size(), 1);
        QCOMPARE(view()->highlighting()->arrows().first().penStyle, Qt::SolidLine);
        QVERIFY(view()->highlighting()->arrows().first().color.red() > view()->highlighting()->arrows().first().color.blue());

        const int before = rows();
        trigger("actionMakeImmediateMove");
        QTRY_COMPARE(rows(), before + 1);
        QTRY_VERIFY(commands().join('\n').contains("go ponder "));
        QTRY_COMPARE(view()->highlighting()->arrows().size(), bothEngines ? 1 : 0);
        ponder->setChecked(true);
        QTRY_COMPARE(view()->highlighting()->arrows().size(), bothEngines ? 2 : 1);
        if (bothEngines) {
            QTRY_VERIFY(thinkingViews.at(0)->model()->rowCount() > 0);
            QTRY_VERIFY(thinkingViews.at(1)->model()->rowCount() > 0);
        }
        int dashed = 0;
        for (const auto& arrow : view()->highlighting()->arrows()) {
            if (arrow.penStyle != Qt::DashLine) continue;
            ++dashed;
            QVERIFY(arrow.color.blue() > arrow.color.red());
        }
        QCOMPARE(dashed, 1);
        QVERIFY(description->text().contains(QStringLiteral("先読み：")));
        view()->setFlipMode(true);
        QTest::qWait(30);
        QVERIFY(view()->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/match-arrows-%1.png")
                                       .arg(QString::fromLatin1(QTest::currentDataTag()))));
        if (bothEngines)
            QVERIFY(m_window->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/match-arrows-window.png")));
        master->setChecked(false);
        QTRY_VERIFY(view()->highlighting()->arrows().isEmpty());
        QVERIFY(ponder->isChecked());
        QVERIFY(!ponder->isEnabled());
        master->setChecked(true);
        QTRY_COMPARE(view()->highlighting()->arrows().size(), bothEngines ? 2 : 1);

        if (!bothEngines) {
            // 予想手が当たれば、新たなinfoを待たず先読み候補が赤の実線になる。
            view()->setFlipMode(false);
            move(humanBlack ? QPoint(2, 7) : QPoint(3, 3),
                 humanBlack ? QPoint(2, 6) : QPoint(3, 4));
            QTRY_VERIFY(commands().join('\n').contains("ponderhit"));
            QTRY_COMPARE(view()->highlighting()->arrows().size(), 1);
            QCOMPARE(view()->highlighting()->arrows().first().penStyle, Qt::SolidLine);
        }
        finish();
        QTRY_VERIFY(view()->highlighting()->arrows().isEmpty());
    }

    void arrowsPonderMiss()
    {
        qputenv("AUDIT_ENGINE_WAIT_FOR_STOP", "1");
        start();
        m_window->findChild<QCheckBox*>("matchArrows")->setChecked(true);
        m_window->findChild<QCheckBox*>("ponderArrows")->setChecked(true);
        move(QPoint(7, 7), QPoint(7, 6));
        QTRY_COMPARE(view()->highlighting()->arrows().size(), 1);
        trigger("actionMakeImmediateMove");
        QTRY_COMPARE(rows(), 3);
        QTRY_VERIFY(view()->highlighting()->arrows().size() == 1 && view()->highlighting()->arrows().first().penStyle == Qt::DashLine);
        move(QPoint(9, 7), QPoint(9, 6));
        QTRY_VERIFY(view()->highlighting()->arrows().size() == 1 && view()->highlighting()->arrows().first().penStyle == Qt::SolidLine);
        QVERIFY(!commands().contains("ponderhit"));
        finish();
        QTRY_VERIFY(view()->highlighting()->arrows().isEmpty());
    }

    void arrowsConsiderationExclusive()
    {
        qputenv("AUDIT_ENGINE_WAIT_FOR_STOP", "1");
        start();
        auto* master = m_window->findChild<QCheckBox*>("matchArrows");
        auto* ponder = m_window->findChild<QCheckBox*>("ponderArrows");
        master->setChecked(true);
        ponder->setChecked(true);
        move(QPoint(7, 7), QPoint(7, 6));
        QTRY_COMPARE(view()->highlighting()->arrows().size(), 1);
        finish();
        QTRY_VERIFY(view()->highlighting()->arrows().isEmpty());
        auto* toggle = m_window->findChild<QCheckBox*>("considerationArrows");
        auto* startStop = m_window->findChild<QToolButton*>("considerationStartStop");
        QVERIFY(toggle && startStop);
        record()->stepButtons()->firstButton()->click();
        QCoreApplication::processEvents();
        startStop->click();
        QTRY_COMPARE(startStop->text(), QStringLiteral("検討中止"));
        QTRY_COMPARE(view()->highlighting()->arrows().size(), 1);
        QVERIFY(!master->isEnabled());
        QVERIFY(!ponder->isEnabled());
        toggle->setChecked(false);
        QTRY_VERIFY(view()->highlighting()->arrows().isEmpty());
        QTest::qWait(100);
        QVERIFY(view()->highlighting()->arrows().isEmpty());
        toggle->setChecked(true);
        QTRY_COMPARE(view()->highlighting()->arrows().size(), 1);
        startStop->click();
        QTRY_COMPARE(startStop->text(), QStringLiteral("検討開始"));
        QTRY_VERIFY(view()->highlighting()->arrows().isEmpty());
        QVERIFY(master->isEnabled());
        QVERIFY(master->isChecked());
        QVERIFY(ponder->isChecked());
    }

    void initTestCase()
    {
        QVERIFY(m_logs.isValid());
        connect(&m_dialogTimer, &QTimer::timeout, this, &TestPonderFlow::handleDialog);
        connect(&m_immediateTimer, &QTimer::timeout, this, &TestPonderFlow::forceEngineMove);
    }
    void init()
    {
        m_humanBlack = true;
        m_bothEngines = false;
        m_logPath = m_logs.filePath(QString::fromLatin1(QTest::currentTestFunction()) + ".log");
        QFile file(m_logPath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        qputenv("AUDIT_USI_LOG", m_logPath.toUtf8());
        qputenv("AUDIT_ENGINE_PONDER", "1");
        qunsetenv("AUDIT_PONDER_PROMOTION");
        qunsetenv("AUDIT_ENGINE_DELAY");
        qunsetenv("AUDIT_ENGINE_WAIT_FOR_STOP");
        auto& settings = SettingsCommon::openSettings();
        settings.clear();
        settings.beginWriteArray("Engines", 1);
        settings.setArrayIndex(0);
        settings.setValue("name", "Audit USI");
        settings.setValue("path", QStringLiteral(AUDIT_DIR "/mock_usi.py"));
        settings.endArray();
        settings.sync();
        EngineProfileStore::savePonder("Audit USI", true, true);
    }
    void cleanup()
    {
        m_immediateTimer.stop();
        qInfo().noquote() << commands().join('\n');
        if (m_window) {
            if (QTest::currentTestFailed())
                m_window->grab().save(QStringLiteral(AUDIT_DIR "/screenshots/ponder-failure.png"));
            m_window->close();
            m_window.reset();
        }
        m_dialogTimer.stop();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        qunsetenv("AUDIT_ENGINE_PONDER");
        qunsetenv("AUDIT_PONDER_PROMOTION");
        qunsetenv("AUDIT_ENGINE_WAIT_FOR_STOP");
    }
    void humanPromotion_data()
    {
        QTest::addColumn<bool>("humanBlack");
        QTest::addColumn<bool>("hit");
        QTest::newRow("black-hit") << true << true;
        QTest::newRow("black-miss") << true << false;
        QTest::newRow("white-hit") << false << true;
        QTest::newRow("white-miss") << false << false;
    }
    void humanPromotion()
    {
        QFETCH(bool, humanBlack);
        QFETCH(bool, hit);
        m_humanBlack = humanBlack;
        if (hit) qputenv("AUDIT_PONDER_PROMOTION", "1");
        start();
        if (!humanBlack) QTRY_COMPARE_WITH_TIMEOUT(rows(), 2, 5000);
        move(humanBlack ? QPoint(7, 7) : QPoint(3, 3), humanBlack ? QPoint(7, 6) : QPoint(3, 4));
        QTRY_COMPARE_WITH_TIMEOUT(rows(), humanBlack ? 3 : 4, 5000);
        const auto before = commands().size();
        move(humanBlack ? QPoint(8, 8) : QPoint(2, 2), humanBlack ? QPoint(2, 2) : QPoint(8, 8));
        QTRY_COMPARE_WITH_TIMEOUT(rows(), humanBlack ? 5 : 6, 5000);
        const auto sent = commands().mid(before);
        const QString position = humanBlack ? QStringLiteral("position startpos moves 7g7f 3c3d 8h2b+")
            : QStringLiteral("position startpos moves 7g7f 3c3d 2g2f 2b8h+");
        if (hit) {
            QVERIFY(sent.contains("ponderhit"));
            QVERIFY(!sent.contains("stop"));
        } else {
            QVERIFY(sent.contains("stop"));
            QVERIFY(sent.contains(position));
        }
        QVERIFY(!commands().join('\n').contains("ERROR"));
        finish();
        trigger("actionCopyUSIAll");
        QVERIFY(QApplication::clipboard()->text().contains(humanBlack ? "8h2b+ 3a2b" : "2b8h+ 7i8h"));
    }
    void immediateDuringHumanTurn_data()
    {
        humanPromotion_data();
    }
    void immediateDuringHumanTurn()
    {
        QFETCH(bool, humanBlack);
        QFETCH(bool, hit);
        m_humanBlack = humanBlack;
        start();
        if (humanBlack) move(QPoint(7, 7), QPoint(7, 6));
        const int initialRows = humanBlack ? 3 : 2;
        QTRY_COMPARE_WITH_TIMEOUT(rows(), initialRows, 5000);
        QTRY_VERIFY(commands().join('\n').contains("go ponder "));
        trigger("actionMakeImmediateMove");
        QTest::qWait(100);
        QVERIFY(!commands().contains("stop"));
        QCOMPARE(rows(), initialRows);
        const int file = humanBlack ? (hit ? 2 : 5) : (hit ? 3 : 4);
        move(QPoint(file, humanBlack ? 7 : 3), QPoint(file, humanBlack ? 6 : 4));
        QTRY_COMPARE_WITH_TIMEOUT(rows(), initialRows + 2, 5000);
        QVERIFY(commands().contains(hit ? "ponderhit" : "stop"));
        QVERIFY(!commands().join('\n').contains("ERROR"));
        for (int row = 0; row < rows(); ++row)
            QVERIFY(!record()->kifuView()->model()->index(row, 0).data().toString().contains("-1"));
        finish();
    }
    void immediateDuringEngineTurn_data()
    {
        QTest::addColumn<bool>("humanBlack");
        QTest::newRow("black-engine") << false;
        QTest::newRow("white-engine") << true;
    }
    void immediateDuringEngineTurn()
    {
        QFETCH(bool, humanBlack);
        m_humanBlack = humanBlack;
        qputenv("AUDIT_ENGINE_WAIT_FOR_STOP", "1");
        m_immediateTimer.start(20);
        start();
        if (humanBlack) move(QPoint(7, 7), QPoint(7, 6));
        QTRY_COMPARE_WITH_TIMEOUT(rows(), humanBlack ? 3 : 2, 5000);
        QVERIFY(commands().contains("stop"));
        QVERIFY(!commands().join('\n').contains("ERROR"));
        finish();
    }
    void engineVsEngine()
    {
        m_bothEngines = true;
        start();
        QTRY_VERIFY_WITH_TIMEOUT(!record()->isNavigationDisabled(), 7000);
        QVERIFY(rows() >= 6);
        QVERIFY(commands().count("ponderhit") >= 2);
        QVERIFY(!commands().join('\n').contains("ERROR"));
    }
    void csaPonder_data()
    {
        QTest::addColumn<bool>("hit");
        QTest::newRow("hit") << true;
        QTest::newRow("miss") << false;
    }
    void csaPonder()
    {
        QFETCH(bool, hit);
        EngineSlots engines;
        MatchEngineSeat seat(&engines);
        // 通信対局の残り時間の代わりに、決まった残り時間を読ませる
        UsiGoTimeInput timing;
        timing.timeControl.black.mainMs = timing.timeControl.white.mainMs = 60000;
        timing.btimeMs = timing.wtimeMs = 60000;
        FixedTimeSource matchTime(timing);
        MatchEngineSeat::Params params;
        params.enginePath = QStringLiteral(AUDIT_DIR "/mock_usi.py");
        params.engineName = "Audit USI";
        params.role = QStringLiteral("CSA");
        params.timeSource = &matchTime;
        QSignalSpy results(&seat, &MatchEngineSeat::moveReady);
        QSignalSpy resigned(&seat, &MatchEngineSeat::resigned);
        seat.start(params);
        QVERIFY(seat.isInitializing());
        QTRY_VERIFY(seat.isReady());
        UsiPosition position = *UsiPosition::parse(u"position startpos");
        seat.engine()->requestMatchMove(position);
        QTRY_COMPARE(results.size(), 1);
        auto result = qvariant_cast<UsiMatchMove>(results.takeFirst().first());
        QCOMPARE(result.move.to, (BoardSquare{7, 6}));
        QTRY_VERIFY(commands().join('\n').contains("go ponder "));
        const auto before = commands().size();
        const QString opponent = hit ? QStringLiteral("3c3d") : QStringLiteral("4c4d");
        position = *UsiPosition::parse(QStringLiteral("position startpos moves 7g7f ") + opponent);
        seat.engine()->requestMatchMove(position);
        QTRY_COMPARE(results.size(), 1);
        result = qvariant_cast<UsiMatchMove>(results.takeFirst().first());
        QVERIFY(resigned.isEmpty());
        QCOMPARE(result.move.to, (BoardSquare{2, 6}));
        const auto sent = commands().mid(before);
        if (hit) {
            QCOMPARE(sent.first(), QStringLiteral("ponderhit"));
            QVERIFY(!sent.contains("stop"));
        } else {
            QCOMPARE(sent.first(), QStringLiteral("stop"));
            QVERIFY(sent.contains(position.command()));
        }
        // 起動し直したエンジンには前局の予測を引き継がない。
        seat.release();
        seat.start(params);
        QTRY_VERIFY(seat.isReady());
        position = *UsiPosition::parse(u"position startpos");
        const auto restart = commands().size();
        seat.engine()->requestMatchMove(position);
        QTRY_COMPARE(results.size(), 1);
        QVERIFY(!commands().mid(restart).contains("ponderhit"));
        seat.release();
        QVERIFY(!commands().join('\n').contains("ERROR"));
    }
};

int main(int argc, char** argv)
{
    QTemporaryDir settingsDir;
    if (!settingsDir.isValid()) return 1;
    qputenv("XDG_CONFIG_HOME", (settingsDir.path() + "/config").toUtf8());
    qputenv("XDG_DATA_HOME", (settingsDir.path() + "/data").toUtf8());
    // 自動保存の棋譜（書類のフォルダ）も隔離する
    qputenv("SHOGIBOARDQ_DATA_HOME", (settingsDir.path() + "/data").toUtf8());
    qputenv("XDG_CACHE_HOME", (settingsDir.path() + "/cache").toUtf8());
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setApplicationName("ShogiBoardQ-PonderTest");
    app.setQuitOnLastWindowClosed(false);
    TestPonderFlow test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_ponder_flow.moc"
