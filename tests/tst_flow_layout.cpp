/// @file tst_flow_layout.cpp
/// @brief FlowLayout: 既定は推奨の幅のまま左から詰め、setUniformColumns(true) では同じ幅の列を行いっぱいに広げる

#include <QtTest>

#include <QWidget>

#include "flowlayout.h"

namespace {

/// 推奨の大きさが決まった項目
class FixedHintWidget : public QWidget
{
public:
    FixedHintWidget(QSize hint, QWidget* parent)
        : QWidget(parent)
        , m_hint(hint)
    {
    }
    QSize sizeHint() const override { return m_hint; }
    QSize minimumSizeHint() const override { return m_hint; }

private:
    QSize m_hint;
};

constexpr int kMargin = 8;
constexpr int kSpacing = 8;
constexpr QSize kItem{350, 100};

} // namespace

class TestFlowLayout : public QObject
{
    Q_OBJECT

private:
    /// 幅 width の入れ物に kItem の項目を count 個並べる
    static std::unique_ptr<QWidget> container(int width, int count, bool uniform)
    {
        auto widget = std::make_unique<QWidget>();
        auto* flow = new FlowLayout(widget.get(), kMargin, kSpacing, kSpacing);
        flow->setUniformColumns(uniform);
        for (int i = 0; i < count; ++i) flow->addWidget(new FixedHintWidget(kItem, widget.get()));
        flow->setGeometry(QRect(0, 0, width, flow->heightForWidth(width)));
        return widget;
    }
    static QList<QRect> geometries(const QWidget& widget)
    {
        QList<QRect> rects;
        for (int i = 0; i < widget.layout()->count(); ++i) rects.append(widget.layout()->itemAt(i)->geometry());
        return rects;
    }

private slots:
    /// 既定は推奨の幅のまま並べ、右の余りはそのまま残す（メニューのボタンなど）
    void defaultKeepsHintWidth()
    {
        const auto widget = container(1100, 3, false);
        const QList<QRect> rects = geometries(*widget);
        QCOMPARE(rects.at(0), QRect(kMargin, kMargin, kItem.width(), kItem.height()));
        QCOMPARE(rects.at(1).width(), kItem.width());
        QCOMPARE(rects.at(1).left(), kMargin + kItem.width() + kSpacing);
        QCOMPARE(rects.at(2).width(), kItem.width());
    }

    /// 同じ幅の列: 入るだけの列に分け、余った幅を列に配って行いっぱいにする
    void uniformColumnsFillTheRow_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("columns");
        // 入れ物の幅 = 余白2つ + 列の数×項目の幅 + 間隔。ちょうど入る幅・1px 足りない幅・余る幅
        const int two = 2 * kMargin + 2 * kItem.width() + kSpacing;
        QTest::newRow("two exactly") << two << 2;
        QTest::newRow("one short of three") << two + kItem.width() + kSpacing - 1 << 2;
        QTest::newRow("three") << two + kItem.width() + kSpacing << 3;
        QTest::newRow("wide three") << 1100 << 3;
        QTest::newRow("wide two") << 1050 << 2;
        QTest::newRow("narrow one") << 500 << 1;
    }
    void uniformColumnsFillTheRow()
    {
        QFETCH(int, width);
        QFETCH(int, columns);
        const auto widget = container(width, 5, true);
        const QList<QRect> rects = geometries(*widget);
        const int columnWidth = (width - 2 * kMargin - (columns - 1) * kSpacing) / columns;
        QVERIFY(columnWidth >= kItem.width());
        for (int i = 0; i < rects.size(); ++i) {
            const int column = i % columns;
            const int row = i / columns;
            QCOMPARE(rects.at(i), QRect(kMargin + column * (columnWidth + kSpacing), kMargin + row * (kItem.height() + kSpacing),
                                        columnWidth, kItem.height()));
        }
        // 行の右端は入れ物の右の余白の手前（割り切れない端数の分だけ手前になる）
        const QRect& lastInRow = rects.at(columns - 1);
        QVERIFY(width - kMargin - (lastInRow.right() + 1) < columns);
        // 高さは並べた行の数で決まる
        const int rows = (5 + columns - 1) / columns;
        QCOMPARE(widget->layout()->heightForWidth(width), 2 * kMargin + rows * kItem.height() + (rows - 1) * kSpacing);
    }

    /// 1列に入らない幅では、項目の幅のまま並べる（縮めない）
    void uniformColumnsDoNotShrinkItems()
    {
        const auto widget = container(200, 2, true);
        const QList<QRect> rects = geometries(*widget);
        QCOMPARE(rects.at(0), QRect(kMargin, kMargin, kItem.width(), kItem.height()));
        QCOMPARE(rects.at(1), QRect(kMargin, kMargin + kItem.height() + kSpacing, kItem.width(), kItem.height()));
    }
};

QTEST_MAIN(TestFlowLayout)
#include "tst_flow_layout.moc"
