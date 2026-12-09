#include <QtTest>
#include <QAction>
#include <QClipboard>
#include <QComboBox>
#include <QLineEdit>
#include <QPaintEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QAbstractTextDocumentLayout>
#include <QTextBlock>
#include <QTextCharFormat>

#include "analysissettings.h"
#include "settingscommon.h"
#include "enginestatusmodel.h"
#include "usilogpanel.h"

class TestUsiLogPanel : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_config;

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_config.path());
    }

    void init()
    {
        SettingsCommon::openSettings().clear();
    }

    void appendPreservesReadingPositionAndSelection_data()
    {
        QTest::addColumn<bool>("wrap");
        QTest::newRow("no-wrap") << false;
        QTest::newRow("wrapped") << true;
    }

    void appendPreservesReadingPositionAndSelection()
    {
        QFETCH(bool, wrap);
        AnalysisSettings::usiLogWrapLines.set(wrap);
        UsiLogPanel panel;
        QWidget* page = &panel;
        page->resize(800, 300);
        page->show();
        QVERIFY(QTest::qWaitForWindowExposed(page));
        auto* view = page->findChild<QPlainTextEdit*>("usiLogView");
        QVERIFY(view);
        for (int i = 0; i < 100; ++i) {
            panel.appendColoredLog(QStringLiteral("◀ E1: info depth %1 pv ").arg(i)
                                       + QStringLiteral("7g7f 3c3d ").repeated(40), Qt::blue);
        }
        auto* vertical = view->verticalScrollBar();
        auto* horizontal = view->horizontalScrollBar();
        QVERIFY(vertical->maximum() > 0);
        QCOMPARE(vertical->value(), vertical->maximum());

        vertical->setValue(vertical->maximum() / 2);
        horizontal->setValue(horizontal->maximum() / 2);
        const int y = vertical->value();
        const int x = horizontal->value();
        panel.appendColoredLog(QStringLiteral("◀ E1: bestmove 7g7f"), Qt::blue);
        panel.appendStatus(QStringLiteral("E2: エンジンが起動していません"));
        QCOMPARE(vertical->value(), y);
        QCOMPARE(horizontal->value(), x);

        // 末尾まで選択していても、新着の追記で選択範囲が伸びないこと。
        QTextCursor cursor(view->document());
        cursor.movePosition(QTextCursor::End);
        cursor.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
        view->setTextCursor(cursor);
        vertical->setValue(vertical->maximum());
        const QString selected = view->textCursor().selectedText();
        const int selectedY = vertical->value();
        panel.appendColoredLog(QStringLiteral("▶ E1: isready"), Qt::blue);
        QCOMPARE(view->textCursor().selectedText(), selected);
        QCOMPARE(vertical->value(), selectedY);

        page->findChild<QAction*>("usiLogLatest")->trigger();
        QVERIFY(!view->textCursor().hasSelection());
        QCOMPARE(vertical->value(), vertical->maximum());
        panel.appendColoredLog(QStringLiteral("◀ E1: readyok"), Qt::blue);
        QCOMPARE(vertical->value(), vertical->maximum());
        page->findChild<QAction*>("usiLogWrap")->trigger();
        QCOMPARE(vertical->value(), vertical->maximum());
    }

    // バッチ追記と単一行追記で同じ文書内容・末尾追従になる
    void batchAppendMatchesSingleLineAppend_data()
    {
        QTest::addColumn<bool>("wrap");
        QTest::newRow("no-wrap") << false;
        QTest::newRow("wrapped") << true;
    }

    void batchAppendMatchesSingleLineAppend()
    {
        QFETCH(bool, wrap);
        AnalysisSettings::usiLogWrapLines.set(wrap);
        UsiLogPanel panel;
        QWidget* page = &panel;
        page->resize(700, 300);
        page->show();
        QVERIFY(QTest::qWaitForWindowExposed(page));
        auto* view = page->findChild<QPlainTextEdit*>("usiLogView");
        QVERIFY(view);
        QTextDocument* document = view->document();
        QCOMPARE(document->defaultFont(), view->font());
        QCOMPARE(document->documentMargin(), 6.0);
        QCOMPARE(document->maximumBlockCount(), 5000);

        EngineStatusModel first;
        EngineStatusModel second;
        panel.setModels(&first, &second);
        QStringList expected;
        for (int i = 0; i < 40; ++i) {
            const QString line = QStringLiteral("◀ E1: info depth %1 pv ").arg(i)
                + QStringLiteral("7g7f 3c3d ").repeated(5 + i % 10);
            expected.append(line);
            first.enqueueLogLine(line);
        }
        first.flushPending();
        QCoreApplication::processEvents();
        QCOMPARE(view->toPlainText(), expected.join(QLatin1Char('\n')));
        QCOMPARE(view->verticalScrollBar()->value(), view->verticalScrollBar()->maximum());
    }

    void logHistoryIsBounded()
    {
        UsiLogPanel panel;
        QWidget* page = &panel;
        auto* view = page->findChild<QPlainTextEdit*>("usiLogView");
        for (int i = 0; i < 12000; ++i)
            panel.appendColoredLog(QStringLiteral("info depth %1 pv 7g7f").arg(i), Qt::blue);
        QVERIFY(view->document()->blockCount() <= 5000);
        QCOMPARE(view->document()->lastBlock().text(), QStringLiteral("info depth 11999 pv 7g7f"));
        QVERIFY(!view->document()->isUndoAvailable());
    }

    void trimmingPreservesRetainedSelection_data()
    {
        QTest::addColumn<bool>("reverse");
        QTest::newRow("forward") << false;
        QTest::newRow("reverse") << true;
    }

    void trimmingPreservesRetainedSelection()
    {
        QFETCH(bool, reverse);
        UsiLogPanel panel;
        QWidget* page = &panel;
        auto* view = page->findChild<QPlainTextEdit*>("usiLogView");
        view->setMaximumBlockCount(8);
        for (int i = 0; i < 8; ++i)
            panel.appendColoredLog(QStringLiteral("line %1").arg(i), Qt::blue);
        QTextCursor cursor(view->document());
        const int start = view->document()->findBlockByNumber(5).position();
        const int end = view->document()->characterCount() - 1;
        cursor.setPosition(reverse ? end : start);
        cursor.setPosition(reverse ? start : end, QTextCursor::KeepAnchor);
        view->setTextCursor(cursor);
        const QString selected = cursor.selectedText();
        for (int i = 8; i < 11; ++i) {
            panel.appendColoredLog(QStringLiteral("line %1").arg(i), Qt::blue);
            QCOMPARE(view->document()->blockCount(), 8);
            QCOMPARE(view->textCursor().selectedText(), selected);
        }
        QCOMPARE(view->document()->firstBlock().text(), QStringLiteral("line 3"));
    }

    void copyAndClearKeepRawLog()
    {
        UsiLogPanel panel;
        QWidget* page = &panel;
        auto* view = page->findChild<QPlainTextEdit*>("usiLogView");
        auto* copy = page->findChild<QAction*>("usiLogCopy");
        auto* clear = page->findChild<QAction*>("usiLogClear");
        QVERIFY(!copy->isEnabled());
        QVERIFY(!clear->isEnabled());
        EngineStatusModel first;
        EngineStatusModel second;
        panel.setModels(&first, &second);
        first.enqueueLogLine(QStringLiteral("▶ E1: position startpos moves 7g7f"));
        first.flushPending();
        second.enqueueLogLine(QStringLiteral("◀ E2: info string <test> & ready"));
        second.flushPending();
        const QString expected = QStringLiteral("▶ E1: position startpos moves 7g7f\n"
                                                "◀ E2: info string <test> & ready");
        QCOMPARE(view->toPlainText(), expected);
        QVERIFY(copy->isEnabled());
        copy->trigger();
        QCOMPARE(QApplication::clipboard()->text(), expected);
        clear->trigger();
        QVERIFY(view->toPlainText().isEmpty());
        QVERIFY(!copy->isEnabled());
        QVERIFY(!clear->isEnabled());
        // 表示の消去後もエンジンからの追記が継続する。
        first.enqueueLogLine(QStringLiteral("◀ E1: readyok"));
        first.flushPending();
        QCOMPARE(view->toPlainText(), QStringLiteral("◀ E1: readyok"));

        // 長い行は先頭だけを表示する（行数の上限だけではメモリを使い切る）
        clear->trigger();
        first.enqueueLogLine(QString(20000, QLatin1Char('x')));
        first.flushPending();
        QVERIFY(view->toPlainText().size() < 4200);
        // 文字数の合計でも古い行から捨てる
        for (int i = 0; i < 1000; ++i) first.enqueueLogLine(QString(4000, QLatin1Char('y')));
        first.flushPending();
        QVERIFY(view->toPlainText().size() <= 1000000);
        QVERIFY(view->toPlainText().endsWith(QLatin1Char('y')));
    }

    void commandRoutesFromButtonAndEnter()
    {
        UsiLogPanel panel;
        QWidget* page = &panel;
        auto* input = page->findChild<QLineEdit*>("usiCommandInput");
        auto* send = page->findChild<QPushButton*>("usiCommandSend");
        auto* target = page->findChild<QComboBox*>("usiCommandTarget");
        QSignalSpy spy(&panel, &UsiLogPanel::usiCommandRequested);
        QVERIFY(!send->isEnabled());
        input->setText(QStringLiteral("  "));
        QVERIFY(!send->isEnabled());
        QTest::keyClick(input, Qt::Key_Return);
        QCOMPARE(spy.count(), 0);
        for (int i = 0; i < 3; ++i) {
            target->setCurrentIndex(i);
            input->setText(QStringLiteral("  isready  "));
            QVERIFY(send->isEnabled());
            if (i == 1) QTest::keyClick(input, Qt::Key_Return);
            else QTest::mouseClick(send, Qt::LeftButton);
            QCOMPARE(spy.count(), i + 1);
            QCOMPARE(spy.at(i).at(0).toInt(), i);
            QCOMPARE(spy.at(i).at(1).toString(), QStringLiteral("isready"));
            QVERIFY(input->text().isEmpty());
            QVERIFY(!send->isEnabled());
        }
    }

    // 折り返しの切り替えで標準 QPlainTextEdit の横スクロールバーが表示・非表示に切り替わる
    void wrapToggleUpdatesHorizontalScrollBar()
    {
        AnalysisSettings::usiLogWrapLines.set(false);
        UsiLogPanel panel;
        QWidget* page = &panel;
        page->resize(700, 300);
        page->show();
        QVERIFY(QTest::qWaitForWindowExposed(page));
        auto* view = page->findChild<QPlainTextEdit*>("usiLogView");
        QVERIFY(view);
        const QString longLine = QStringLiteral("◀ E1: info depth 20 pv ") + QStringLiteral("7g7f 3c3d ").repeated(40);
        for (int i = 0; i < 40; ++i) panel.appendColoredLog(longLine, QColor(Qt::blue));
        for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();

        QScrollBar* hbar = view->horizontalScrollBar();
        QVERIFY(hbar->maximum() > 0);
        QVERIFY(hbar->isVisible());
        QVERIFY(view->verticalScrollBar()->isVisible());

        // 折り返すと横スクロールバーは不要になる
        page->findChild<QAction*>("usiLogWrap")->trigger();
        for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
        QCOMPARE(hbar->maximum(), 0);
        QVERIFY(!hbar->isVisible());

        page->findChild<QAction*>("usiLogWrap")->trigger();
        for (int i = 0; i < 5; ++i) QCoreApplication::processEvents();
        QVERIFY(hbar->maximum() > 0);
        QVERIFY(hbar->isVisible());
    }

    void restoresWrapAndTarget()
    {
        {
            UsiLogPanel panel;
            QWidget* page = &panel;
            auto* view = page->findChild<QPlainTextEdit*>("usiLogView");
            QCOMPARE(view->lineWrapMode(), QPlainTextEdit::NoWrap);
            page->findChild<QAction*>("usiLogWrap")->trigger();
            QCOMPARE(view->lineWrapMode(), QPlainTextEdit::WidgetWidth);
            page->findChild<QComboBox*>("usiCommandTarget")->setCurrentIndex(1);
        }
        UsiLogPanel restored;
        QWidget* page = &restored;
        auto* view = page->findChild<QPlainTextEdit*>("usiLogView");
        QCOMPARE(view->lineWrapMode(), QPlainTextEdit::WidgetWidth);
        QVERIFY(page->findChild<QAction*>("usiLogWrap")->isChecked());
        QCOMPARE(page->findChild<QComboBox*>("usiCommandTarget")->currentIndex(), 1);
        page->findChild<QAction*>("usiLogWrap")->trigger();
        QCOMPARE(view->lineWrapMode(), QPlainTextEdit::NoWrap);
    }
};

QTEST_MAIN(TestUsiLogPanel)
#include "tst_usilogpanel.moc"
