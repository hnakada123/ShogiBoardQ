/// @file tst_pvmovestrip.cpp
/// @brief 読み筋盤の帯 PvMoveStrip と、帯と盤の結び付きのテスト

#include <QtTest>

#include <QAbstractButton>
#include <QButtonGroup>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>

#include "appsettings.h"
#include "boardviewerwidget.h"
#include "notationstyle.h"
#include "pvboarddialog.h"
#include "pvline.h"
#include "pvmovestrip.h"
#include "pvtext.h"
#include "sfenutils.h"

class TestPvMoveStrip : public QObject
{
    Q_OBJECT

private:
    static QAbstractButton* word(const QWidget& root, int index)
    {
        return root.findChild<QAbstractButton*>(QStringLiteral("pvMove%1").arg(index));
    }
    static int checkedWords(const QWidget& root)
    {
        int count = 0;
        const auto buttons = root.findChildren<QAbstractButton*>(QRegularExpression(QStringLiteral("^pvMove\\d+$")));
        for (const QAbstractButton* button : buttons) count += button->isChecked() ? 1 : 0;
        return count;
    }
    static QStringList moves()
    {
        return {QStringLiteral("開始局面"), QStringLiteral("▲７六歩(77)"), QStringLiteral("△３四歩(33)"),
                QStringLiteral("▲２六歩(27)")};
    }
    static PvText pvOf(const QString& usi) { return PvText::play(SfenUtils::hirateSfen(), usi); }
    /// 同じ幅の語を count 個（先頭は開始局面の代わりの語）
    static QStringList sameWords(int count)
    {
        QStringList labels;
        for (int i = 0; i < count; ++i) labels.append(QStringLiteral("▲２六歩(27)"));
        return labels;
    }
    /// 領域に入れた帯の語が、領域の見える範囲に全部入っているか
    static bool shows(const PvMoveStripArea& area, int index)
    {
        const QAbstractButton* button = word(area, index);
        return button && area.viewport()->rect().contains(QRect(button->mapTo(area.viewport(), QPoint(0, 0)), button->size()));
    }

    /// ウィンドウが盤にちょうど合っているか（スクロールバーが無いときの表示域が盤と同じ大きさ。余白を残さない）
    static bool fitsBoardExactly(const QScrollArea& scroll)
    {
        return scroll.widget() && scroll.maximumViewportSize() == scroll.widget()->size();
    }

private slots:
    void init()
    {
        NotationStyle::configure(QStringLiteral("ja_JP"), QStringLiteral("japanese"), false);
        AppSettings::pvBoardDialogFontSize.remove();   // A+/A- の大きさは保存されるので、テストごとに既定に戻す
    }

    /// 局面ごとに語が1つあり、始めは開始局面の語が今の語
    void oneWordPerPositionStartingAtTheBeginning()
    {
        const PvMoveStrip strip(moves(), QString());
        QCOMPARE(strip.findChildren<QAbstractButton*>().size(), 4);
        QCOMPARE(word(strip, 0)->text(), QStringLiteral("開始局面"));
        QVERIFY(word(strip, 0)->isChecked());
        QCOMPARE(checkedWords(strip), 1);
    }

    /// 語を押すと局面を頼むだけで、今の語は呼び出し側の setCurrent で決まる
    void clickingWordRequestsThatPosition()
    {
        PvMoveStrip strip(moves(), QString());
        strip.show();
        QVERIFY(QTest::qWaitForWindowExposed(&strip));
        QSignalSpy requested(&strip, &PvMoveStrip::positionRequested);
        QTest::mouseClick(word(strip, 2), Qt::LeftButton);
        QCOMPARE(requested.size(), 1);
        QCOMPARE(requested.first().first().toInt(), 2);
    }

    /// 今の語は常に1つだけで、範囲外の番号では変わらない
    void setCurrentKeepsExactlyOneWord()
    {
        PvMoveStrip strip(moves(), QString());
        strip.setCurrent(3);
        QVERIFY(word(strip, 3)->isChecked());
        QCOMPARE(checkedWords(strip), 1);
        strip.setCurrent(1);
        QVERIFY(word(strip, 1)->isChecked());
        QCOMPARE(checkedWords(strip), 1);
        strip.setCurrent(99);
        QVERIFY(word(strip, 1)->isChecked());
        QCOMPARE(checkedWords(strip), 1);
    }

    /// 手のない語は押せず、HTML として読まない。局面と合わない読み筋の語は1語ずつ折り返せる
    void endingWordsArePlainLabels()
    {
        const PvMoveStrip strip({QStringLiteral("開始局面")}, QStringLiteral("<b>a</b> b"));
        QCOMPARE(strip.findChildren<QAbstractButton*>().size(), 1);
        const auto labels = strip.findChildren<QLabel*>(QStringLiteral("pvMoveEnding"));
        QCOMPARE(labels.size(), 2);
        QCOMPARE(labels.first()->text(), QStringLiteral("<b>a</b>"));
        QCOMPARE(labels.first()->textFormat(), Qt::PlainText);
    }

    /// 幅が足りなければ語の途中ではなく語の間で折り返し、どの語も帯の中に収まる
    void wrapsBetweenWordsInsideTheStrip()
    {
        QStringList labels = moves();
        for (int i = 0; i < 20; ++i) labels.append(QStringLiteral("▲２六歩(27)"));
        PvMoveStrip strip(labels, QString());
        strip.show();
        QVERIFY(QTest::qWaitForWindowExposed(&strip));
        const int oneWordHeight = word(strip, 1)->sizeHint().height();

        strip.resize(320, strip.heightForWidth(320));
        QTRY_VERIFY(word(strip, 23)->y() > oneWordHeight);
        QVERIFY(strip.heightForWidth(320) > strip.heightForWidth(4000));
        for (int i = 0; i < labels.size(); ++i) {
            const QAbstractButton* button = word(strip, i);
            QCOMPARE(button->height(), oneWordHeight);   // 1行で描く
            QVERIFY2(strip.rect().contains(button->geometry()), qPrintable(QString::number(i)));
        }
    }

    /// 手順を入れ替えると、語は新しい手順のものだけになり、今の局面は先頭に戻る
    void setLineReplacesTheWords()
    {
        PvMoveStrip strip(moves(), QStringLiteral("(注)"));
        strip.setCurrent(3);
        QSignalSpy currentChanged(&strip, &PvMoveStrip::currentChanged);
        strip.setLine({QStringLiteral("開始局面"), QStringLiteral("▲５五角打")}, QString());
        QCOMPARE(strip.positionCount(), 2);
        QCOMPARE(word(strip, 1)->text(), QStringLiteral("▲５五角打"));
        QVERIFY(!word(strip, 2) && !word(strip, 3));   // 前の手順の語は、消えるのを待たずに名前で見つからなくなる
        QVERIFY(!strip.findChild<QLabel*>(QStringLiteral("pvMoveEnding")));
        QVERIFY(word(strip, 0)->isChecked());
        QCOMPARE(checkedWords(strip), 1);
        QCOMPARE(currentChanged.size(), 1);

        strip.show();
        QVERIFY(QTest::qWaitForWindowExposed(&strip));
        QSignalSpy requested(&strip, &PvMoveStrip::positionRequested);
        QTest::mouseClick(word(strip, 1), Qt::LeftButton);
        QCOMPARE(requested.size(), 1);
        QCOMPARE(requested.first().first().toInt(), 1);
        // 前の手順の語は残らない
        QTRY_COMPARE(strip.findChildren<QAbstractButton*>().size(), 2);

        strip.setLine({}, {});
        QCOMPARE(strip.positionCount(), 0);
        QVERIFY(!word(strip, 0));
        QVERIFY(strip.currentWordRect().isEmpty());
    }

    /// 手順の途中の見出しは、指定した語の直前に置く押せない文字で、語の番号と数を変えない
    void headingIsPlacedBeforeTheWord()
    {
        PvMoveStrip strip(moves(), QString());
        QVERIFY(!strip.findChild<QLabel*>(QStringLiteral("pvMoveHeading")));
        const int words = strip.positionCount();
        strip.setLine(moves(), QString(), PvMoveStrip::Heading{2, QStringLiteral("<i>変化</i>")});
        QCOMPARE(strip.positionCount(), words);
        const auto* heading = strip.findChild<QLabel*>(QStringLiteral("pvMoveHeading"));
        QVERIFY(heading);
        QCOMPARE(heading->text(), QStringLiteral("<i>変化</i>"));
        QCOMPARE(heading->textFormat(), Qt::PlainText);

        strip.resize(4000, strip.heightForWidth(4000));
        strip.show();
        QVERIFY(QTest::qWaitForWindowExposed(&strip));
        // 押せる語は手順の語だけ（前の手順の語は、イベントループに戻ると消える）
        QTRY_COMPARE(strip.findChildren<QAbstractButton*>().size(), words);
        // 1行に並べたとき、見出しは1手目の語と2手目の語の間にある
        QTRY_VERIFY(word(strip, 2)->x() > heading->x());
        QVERIFY(heading->x() > word(strip, 1)->x());
        // 局面を送っても、塗るのは語だけ
        strip.setCurrent(2);
        QVERIFY(word(strip, 2)->isChecked());
        QCOMPARE(checkedWords(strip), 1);

        // 語の番号でない位置・空の文の見出しは置かない。手順を入れ替えると前の見出しは残らない
        strip.setLine(moves(), QString(), PvMoveStrip::Heading{99, QStringLiteral("変化")});
        QVERIFY(!strip.findChild<QLabel*>(QStringLiteral("pvMoveHeading")));
        strip.setLine(moves(), QString(), PvMoveStrip::Heading{1, QString()});
        QVERIFY(!strip.findChild<QLabel*>(QStringLiteral("pvMoveHeading")));
        strip.setLine(moves(), QString(), PvMoveStrip::Heading{1, QStringLiteral("変化")});
        strip.setLine(moves(), QString());
        QVERIFY(!strip.findChild<QLabel*>(QStringLiteral("pvMoveHeading")));
    }

    /// 今の語が替わったときだけ知らせる（同じ語を指定し直しても、利用者がスクロールした位置を動かさない）
    void currentChangedOnlyWhenTheWordChanges()
    {
        PvMoveStrip strip(moves(), QString());
        QSignalSpy currentChanged(&strip, &PvMoveStrip::currentChanged);
        strip.setCurrent(0);
        QCOMPARE(currentChanged.size(), 0);
        strip.setCurrent(2);
        strip.setCurrent(2);
        strip.setCurrent(99);
        QCOMPARE(currentChanged.size(), 1);
    }

    /// 領域に入れた帯: 頼んだ行数がちょうど収まり、それを超えた行だけスクロールする
    void areaShowsTheRequestedRows()
    {
        PvMoveStripArea area;
        area.strip()->setLine(sameWords(3), QString());
        // 1行に1語だけ入る幅（縦のスクロールバーが出ても1語は入る）
        const int wordWidth = word(area, 0)->sizeHint().width();
        area.setFixedHeight(area.heightForRows(3));
        area.resize(wordWidth * 3 / 2, area.height());
        area.show();
        QVERIFY(QTest::qWaitForWindowExposed(&area));
        QTest::qWait(50);
        QCOMPARE(area.verticalScrollBar()->maximum(), 0);
        QCOMPARE(area.viewport()->height(), area.strip()->heightForRows(3));
        for (int i = 0; i < 3; ++i) QVERIFY2(shows(area, i), qPrintable(QString::number(i)));
        QVERIFY(word(area, 2)->y() > word(area, 1)->y() && word(area, 1)->y() > word(area, 0)->y());

        area.strip()->setLine(sameWords(4), QString());
        QTRY_VERIFY(area.verticalScrollBar()->maximum() > 0);
        QVERIFY(!area.horizontalScrollBar()->isVisible());
    }

    /// 領域に入れた帯: 今の語を見える所へ出す（表示の前に決めた語・局面送り・手順の入れ替え・幅の変更）
    void areaKeepsCurrentWordVisible()
    {
        PvMoveStripArea area;
        area.strip()->setLine(sameWords(30), QString());
        area.strip()->setCurrent(29);
        area.setFixedHeight(area.heightForRows(2));
        area.resize(320, area.height());
        area.show();
        QVERIFY(QTest::qWaitForWindowExposed(&area));
        QTest::qWait(50);
        QVERIFY(area.verticalScrollBar()->maximum() > 0);
        QVERIFY(shows(area, 29));
        QVERIFY(!shows(area, 0));
        QCOMPARE(area.verticalScrollBar()->value(), area.verticalScrollBar()->maximum());

        // 1手ずつ戻すと、今の語の行が付いてくる
        for (int index = 28; index >= 0; --index) {
            area.strip()->setCurrent(index);
            QVERIFY2(shows(area, index), qPrintable(QString::number(index)));
        }
        QCOMPARE(area.verticalScrollBar()->value(), 0);

        // 手順を入れ替えてすぐ末尾の語にしても、並べ終えた後で見える所に出る
        area.strip()->setLine(sameWords(60), QString());
        area.strip()->setCurrent(59);
        QTest::qWait(50);
        QVERIFY(shows(area, 59));
        QVERIFY(area.verticalScrollBar()->value() > 0);

        // 幅を変えて並べ直しても見えている
        area.resize(240, area.height());
        QTest::qWait(50);
        QVERIFY(shows(area, 59));
        area.resize(480, area.height());
        QTest::qWait(50);
        QVERIFY(shows(area, 59));
    }

    /// 帯を押すと盤がその局面に移り、局面送りでも帯の今の語が付いてくる
    void dialogKeepsStripAndBoardTogether()
    {
        const PvText pv = pvOf(QStringLiteral("7g7f 3c3d 2g2f"));
        const PvLine line(pv);
        PvBoardDialog dialog(pv);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* viewer = dialog.findChild<BoardViewerWidget*>();
        QVERIFY(viewer);
        QVERIFY(word(dialog, 0)->isChecked());

        QTest::mouseClick(word(dialog, 2), Qt::LeftButton);
        QCOMPARE(viewer->currentIndex(), 2);
        QCOMPARE(viewer->currentSfen(), line.positions().at(2));
        QVERIFY(word(dialog, 2)->isChecked());
        QCOMPARE(checkedWords(dialog), 1);

        viewer->goForward();
        QVERIFY(word(dialog, 3)->isChecked());
        QCOMPARE(checkedWords(dialog), 1);

        QTest::mouseClick(word(dialog, 0), Qt::LeftButton);
        QCOMPARE(viewer->currentIndex(), 0);
        QVERIFY(word(dialog, 0)->isChecked());
    }

    /// 盤を小さくして帯の折り返しが増えても、ウィンドウは盤全体が入る高さになる（スクロールバーを出さない）
    void windowFitsBoardWhenStripWrapsAfterNarrowing()
    {
        PvBoardDialog dialog(pvOf(QStringLiteral("7g7f 3c3d 2g2f 8c8d 2f2e 8d8e 6i7h 4a3b 3i3h 7a7b 9g9f 9c9d 1g1f 1c1d")));
        dialog.setSquareSize(90);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(50);
        const auto* strip = dialog.findChild<PvMoveStrip*>();
        const int wideHeight = strip->height();

        dialog.setSquareSize(30);
        QTest::qWait(50);
        QVERIFY2(strip->height() > wideHeight, "the narrower window should wrap the strip onto more lines");
        const auto* scroll = dialog.findChild<QScrollArea*>(QStringLiteral("boardScrollArea"));
        QVERIFY(scroll);
        QVERIFY(!scroll->verticalScrollBar()->isVisible());
        QVERIFY(!scroll->horizontalScrollBar()->isVisible());
    }

    /// A+/A- で帯やボタンの高さが変わっても、ウィンドウを盤に合わせ直す（スクロールバーを出さず、小さくすれば縮む）。
    /// 盤が入らずにスクロールバーが出た直後に広げても、スクロールバーの太さの分の余白を残さない
    void windowRefitsBoardAfterFontSizeChange()
    {
        // 大きな文字でもウィンドウが offscreen の画面（800×800）に収まる長さの読み筋
        PvBoardDialog dialog(pvOf(QStringLiteral("7g7f 3c3d 2g2f 8c8d")));
        dialog.setSquareSize(30);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(50);
        const int originalHeight = dialog.height();
        auto* increase = dialog.findChild<QAbstractButton*>(QStringLiteral("fontIncrease"));
        auto* decrease = dialog.findChild<QAbstractButton*>(QStringLiteral("fontDecrease"));
        const auto* scroll = dialog.findChild<QScrollArea*>(QStringLiteral("boardScrollArea"));
        QVERIFY(increase && decrease && scroll);
        QVERIFY(fitsBoardExactly(*scroll));

        for (int i = 0; i < 3; ++i) {
            QTest::mouseClick(increase, Qt::LeftButton);
            QTest::qWait(20);
        }
        QTest::qWait(50);
        const int enlargedHeight = dialog.height();
        QVERIFY(enlargedHeight > originalHeight);
        QVERIFY(!scroll->verticalScrollBar()->isVisible());
        QVERIFY(!scroll->horizontalScrollBar()->isVisible());
        QVERIFY(fitsBoardExactly(*scroll));

        for (int i = 0; i < 3; ++i) {
            QTest::mouseClick(decrease, Qt::LeftButton);
            QTest::qWait(20);
        }
        QTest::qWait(50);
        QVERIFY(dialog.height() < enlargedHeight);
        QVERIFY(!scroll->verticalScrollBar()->isVisible());
        QVERIFY(fitsBoardExactly(*scroll));
    }

    /// 注記・投了は語にしても局面を増やさない
    void dialogEndingAddsNoPosition()
    {
        const PvBoardDialog noted(pvOf(QStringLiteral("7g7f (57.54%)")));
        QCOMPARE(noted.findChild<BoardViewerWidget*>()->count(), 2);
        QVERIFY(word(noted, 1));
        QVERIFY(!word(noted, 2));
        QCOMPARE(noted.findChild<QLabel*>(QStringLiteral("pvMoveEnding"))->text(), QStringLiteral("(57.54%)"));

        const PvBoardDialog resigned(pvOf(QStringLiteral("7g7f resign")));
        QCOMPARE(resigned.findChild<QLabel*>(QStringLiteral("pvMoveEnding"))->text(), QStringLiteral("△投了"));
    }
};

QTEST_MAIN(TestPvMoveStrip)

#include "tst_pvmovestrip.moc"
