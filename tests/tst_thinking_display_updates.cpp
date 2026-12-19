#include <QtTest>
#include <limits>
#include <QSignalSpy>
#include <QDockWidget>
#include <QFontMetrics>
#include <QGraphicsView>
#include <QHeaderView>
#include <QLabel>
#include <QMainWindow>
#include <QTableView>
#include <QTemporaryDir>
#include <QVBoxLayout>

#include "applicationfonts.h"
#include "elidelabel.h"
#include "engineinfowidget.h"
#include "kifubranchlistmodel.h"
#include "record_rows_helper.h"
#include "kifumovedelegate.h"
#include "kifupresentation.h"
#include "kifurecordlistmodel.h"
#include "movefont.h"
#include "numericrightaligncommadelegate.h"
#include "tablebuttondelegate.h"
#include "pvtextdelegate.h"
#include "recordhighlightdelegate.h"
#include "recordpane.h"
#include "shogienginethinkingmodel.h"
#include "shogiinforecord.h"
#include "tablestyles.h"
#include "thinkingtableview.h"
#include "enginestatusmodel.h"

/// 思考情報が届くたびの表示の更新が、余計な描き直しやレイアウトの再計算を起こさないことを検証する。

/// 思考の表の1行（時間・深さ・ノード数・評価値・読み筋）
/// 思考の表に足すときに、古い行を消さない
inline constexpr int kUnlimitedRows = std::numeric_limits<int>::max();

/// 読み筋の欄には pv をそのまま出す（開始局面の無い読み筋は、エンジンが送った語のまま表示する）
inline ThinkingInfoRow thinkingRow(qint64 timeMs, int depth, qint64 nodes, const UsiScore& score, const QString& pv)
{
    ThinkingInfoRow row;
    row.timeMs = timeMs;
    row.depth = depth;
    row.nodes = nodes;
    row.score = score;
    row.pv = PvText::play(QString(), QStringList{pv});
    return row;
}

/// 情報欄の全部の項目がある探索状況
static EngineSearchStatus fullStatus()
{
    EngineSearchStatus status;
    status.searchedMove.move = PvText::play(QStringLiteral("k8/9/9/7P1/9/9/9/9/9 b - 1"), {QStringLiteral("2d2c+")});
    status.depth = 12;
    status.seldepth = 18;
    status.nodes = 123456789;
    status.nps = 1234567;
    status.hashfull = 125;
    return status;
}

class TestThinkingDisplayUpdates : public QObject
{
    Q_OBJECT
    QTemporaryDir m_config;

    /// 受け取った描画・レイアウトの再計算の要求を数える
    class EventCounter : public QObject
    {
    public:
        explicit EventCounter(QEvent::Type type) : m_type(type) {}
        int count = 0;

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (event->type() == m_type) ++count;
            return QObject::eventFilter(watched, event);
        }

    private:
        QEvent::Type m_type;
    };

    /// 情報の帯の値（ElideLabel）
    static ElideLabel* bandValue(const EngineInfoWidget& info, const char* name)
    {
        return info.findChild<ElideLabel*>(QString::fromLatin1(name));
    }

    /// 情報の帯の表示中の文字の部品の位置（作った順）
    static QList<QRect> labelGeometries(const EngineInfoWidget& info)
    {
        QList<QRect> rects;
        const auto labels = info.findChildren<QLabel*>();
        for (const QLabel* label : labels) {
            if (!label->isHidden()) rects.append(label->geometry());
        }
        return rects;
    }

    /// 情報の帯の文字の部品が、帯の中に重ならずに並んでいるか
    static bool labelsFitBand(const EngineInfoWidget& info)
    {
        const QList<QRect> rects = labelGeometries(info);
        for (qsizetype i = 0; i < rects.size(); ++i) {
            if (!info.rect().contains(rects.at(i))) return false;
            for (qsizetype j = i + 1; j < rects.size(); ++j) {
                if (rects.at(i).intersects(rects.at(j))) return false;
            }
        }
        return true;
    }

    static QString longPv(int moves)
    {
        static const QStringList kMoves = {
            QStringLiteral("▲７六歩(77)"), QStringLiteral("△３四歩(33)"), QStringLiteral("▲２六歩(27)"),
            QStringLiteral("△８四歩(83)"), QStringLiteral("▲２五歩(26)"), QStringLiteral("△同　歩(24)"),
            QStringLiteral("▲６八銀(79)"), QStringLiteral("△３三角打"), QStringLiteral("▲２三歩成(24)")};
        QString pv;
        for (int i = 0; i < moves; ++i) pv += kMoves.at(i % kMoves.size());
        return pv;
    }

    // 比べる基準: 文字まで Qt に描かせる（QStyledItemDelegate::paint）
    class QtNumericDelegate : public NumericRightAlignCommaDelegate
    {
    public:
        using NumericRightAlignCommaDelegate::NumericRightAlignCommaDelegate;
        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QStyledItemDelegate::paint(painter, option, index);
        }
    };
    // 棋譜欄の現在行の目印は RecordHighlightDelegate と同じに描く
    class QtRecordHighlightDelegate : public RecordHighlightDelegate
    {
    public:
        using RecordHighlightDelegate::RecordHighlightDelegate;
        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            QStyledItemDelegate::paint(painter, option, index);
            if (index.column() != 0) return;
            const auto* recordModel = qobject_cast<const KifuRecordListModel*>(index.model());
            const bool current = recordModel && recordModel->currentHighlightRow() == index.row();
            if (current || (option.state & QStyle::State_Selected)) {
                painter->fillRect(QRect(option.rect.left(), option.rect.top(), 3, option.rect.height()),
                                  TableStyles::selectionAccent());
            }
        }
    };

    enum class CellState { Plain, Selected, Hover, Focus, Disabled, Active };

    /// 表を状態 state にして撮る（ウィンドウが前面かどうかで色が変わるので、1つずつ前面にして撮る）
    static QImage grabInState(QWidget* window, QTableView* view, CellState state, const QModelIndex& target)
    {
        if (state != CellState::Plain && state != CellState::Hover) view->selectRow(0);
        if (state == CellState::Disabled) view->setEnabled(false);
        view->setMouseTracking(true);
        window->show();
        if (!QTest::qWaitForWindowExposed(window)) return QImage();
        if (state == CellState::Focus || state == CellState::Active) {
            window->activateWindow();
            if (!QTest::qWaitForWindowActive(window)) return QImage();
        }
        if (state == CellState::Focus) {
            view->setFocus();
            view->setCurrentIndex(target);
        }
        if (state == CellState::Hover) QTest::mouseMove(view->viewport(), view->visualRect(target).center());
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        return view->grab().toImage();
    }

    /// 思考タブの表と同じ設定の表（読み筋の列だけ delegate を変えられる）
    static void setUpThinkingView(QTableView& view, ShogiEngineThinkingModel* model, bool pvDelegate)
    {
        view.setModel(model);
        view.setStyleSheet(TableStyles::thinking());
        view.setShowGrid(false);
        // 本体の思考の表と同じく、「盤面」のボタンは盤の印
        view.setItemDelegateForColumn(ShogiEngineThinkingModel::BoardColumn,
                                      new TableButtonDelegate(&view, TableButtonDelegate::Face::BoardIcon));
        auto* numeric = new NumericRightAlignCommaDelegate(&view);
        for (int column = 0; column < 4; ++column) view.setItemDelegateForColumn(column, numeric);
        if (pvDelegate) view.setItemDelegateForColumn(ShogiEngineThinkingModel::PvColumn, new PvTextDelegate(&view));
        view.horizontalHeader()->setStretchLastSection(true);
        view.verticalHeader()->setVisible(false);
        view.verticalHeader()->setDefaultSectionSize(KifuMoveDelegate::textHeight(view.font()) + 4);
        view.setWordWrap(false);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        // 本体と同じく、表の行高を計算する前に共通の書体を確定する。
        ApplicationFonts::initialize();
    }

    // 思考モデルのバッチ更新は 40ms 間隔でまとまり、高頻度 info 受信時の通知回数を抑える
    void thinkingModelCoalescesPrependAndMultipvUpdates()
    {
        ShogiEngineThinkingModel thinkingModel;
        QSignalSpy inserted(&thinkingModel, &QAbstractItemModel::rowsInserted);
        for (int i = 1; i <= 10; ++i) {
            thinkingModel.enqueuePrependRow(thinkingRow(i * 10, i, i * 100, UsiScore::cp(i * 10), QStringLiteral("7g7f")),
                                            kUnlimitedRows);
        }
        QCOMPARE(thinkingModel.rowCount(), 0);
        QCOMPARE(inserted.count(), 0);
        thinkingModel.flushPending();
        QCOMPARE(thinkingModel.rowCount(), 10);
        QCOMPARE(inserted.count(), 1);
        QCOMPARE(thinkingModel.recordAt(0)->depth(), 10);
        QCOMPARE(thinkingModel.recordAt(9)->depth(), 1);

        ShogiEngineThinkingModel multipvModel;
        QSignalSpy mpInserted(&multipvModel, &QAbstractItemModel::rowsInserted);
        QSignalSpy mpChanged(&multipvModel, &QAbstractItemModel::dataChanged);
        for (int d = 1; d <= 5; ++d) {
            ThinkingInfoRow row = thinkingRow(d * 10, d, d * 100, UsiScore::cp(d * 20), QStringLiteral("7g7f"));
            row.multipv = 1;
            multipvModel.enqueueMultipvUpdate(row, 3);
        }
        QTRY_COMPARE(multipvModel.rowCount(), 1);
        QCOMPARE(mpInserted.count(), 1);
        QCOMPARE(mpChanged.count(), 0);
        QCOMPARE(multipvModel.recordAt(0)->depth(), 5);
    }

    // EngineStatusModel のバッチ更新は探索状況・通信ログをまとめて通知する
    void engineStatusModelCoalescesStatusAndLogLines()
    {
        EngineStatusModel model;
        QSignalSpy statusSpy(&model, &EngineStatusModel::statusChanged);
        QSignalSpy linesSpy(&model, &EngineStatusModel::logLinesAppended);

        EngineSearchStatus first;
        first.depth = 10;
        first.nodes = 1000;
        first.nps = 50000;
        EngineSearchStatus second;
        second.depth = 12;
        second.seldepth = 16;
        second.nodes = 2500;
        model.enqueueStatusUpdate(first);
        model.enqueueStatusUpdate(second);
        model.enqueueLogLine(QStringLiteral("◀ E1: info depth 10"));
        model.enqueueLogLine(QStringLiteral("◀ E1: info depth 11"));

        QCOMPARE(statusSpy.count(), 0);
        QCOMPARE(linesSpy.count(), 0);
        QTRY_COMPARE(statusSpy.count(), 1);
        QCOMPARE(linesSpy.count(), 1);
        QCOMPARE(model.status().depth, 12);
        QCOMPARE(model.status().seldepth, 16);
        QCOMPARE(model.status().nodes, 2500);
        QCOMPARE(model.status().nps, 50000);
        QCOMPARE(linesSpy.at(0).at(0).toStringList(),
                 QStringList({QStringLiteral("◀ E1: info depth 10"), QStringLiteral("◀ E1: info depth 11")}));
    }

    // 読み筋は表示幅より十分先で切って描く。短い文字列や改行を含む文字列はそのまま
    void pvTextIsCutBeyondVisibleWidth()
    {
        PvTextDelegate delegate;
        QFont font;
        const QString text = longPv(30);
        const int width = 200;
        const QString cut = delegate.textForWidth(text, font, width);
        QVERIFY(cut.size() < text.size());
        QVERIFY(text.startsWith(cut));
        QVERIFY(QFontMetrics(font).horizontalAdvance(cut) > width);
        // 2回目は覚えた位置を使う
        QCOMPARE(delegate.textForWidth(text, font, width), cut);
        // 幅が変われば切る位置も変わる
        QVERIFY(delegate.textForWidth(text, font, width * 2).size() > cut.size());

        const QString shortText = longPv(2);
        QCOMPARE(delegate.textForWidth(shortText, font, width), shortText);
        const QString multiLine = text + QLatin1Char('\n') + text;
        QCOMPARE(delegate.textForWidth(multiLine, font, width), multiLine);
        // 全文が表示幅に収まるなら切らない
        QCOMPARE(delegate.textForWidth(text, font, 100000), text);
    }

    // 切った文字列で描いても、省略表示（…）を含めて見た目は全文で描いた場合と同じ
    void pvTextRendersSameAsFullText()
    {
        ShogiEngineThinkingModel model;
        for (int row = 0; row < 12; ++row) {
            model.enqueuePrependRow(thinkingRow(row * 13, row, row * 12345, UsiScore::cp(row * 37 - 200),
                                                longPv(2 + row * 3)), kUnlimitedRows);
        }
        model.flushPending();
        for (const int pvWidth : {60, 180, 420, 900}) {
            QTableView plain;
            QTableView cut;
            setUpThinkingView(plain, &model, false);
            setUpThinkingView(cut, &model, true);
            for (QTableView* view : {&plain, &cut}) {
                view->resize(pvWidth + 620, 320);
                view->horizontalHeader()->setStretchLastSection(false);
                view->horizontalHeader()->resizeSection(ShogiEngineThinkingModel::PvColumn, pvWidth);
                view->selectRow(2);
                view->show();
                QVERIFY(QTest::qWaitForWindowExposed(view));
            }
            // 選択色とフォーカスの描画条件を揃え、両方とも前面にしてから比較する。
            plain.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&plain));
            plain.setFocus();
            QTRY_VERIFY(plain.hasFocus());
            const QImage expected = plain.grab().toImage();
            cut.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&cut));
            cut.setFocus();
            QTRY_VERIFY(cut.hasFocus());
            const QImage actual = cut.grab().toImage();
            QCOMPARE(actual.size(), expected.size());
            QVERIFY2(actual == expected, qPrintable(QStringLiteral("PV column width %1").arg(pvWidth)));
        }
    }

    // 読み筋の文字は自分で描く（枠・背景は Qt）。選択・マウスを乗せた行・フォーカス・無効・
    // ウィンドウが前面かどうか・英語表記（欧文と記号の混在）でも、Qt が全文を描いた場合と同じ画素になる
    void pvTextRendersSameInEveryState()
    {
        ShogiEngineThinkingModel model;
        const QStringList western = {QStringLiteral("▲P-7f △P-3d ▲Bx2b+ △Sx2b ▲B*4e △S-3c "),
                                     QStringLiteral("△N-3c ▲R-2f △P*2e ▲R-2h △K-6b ")};
        for (int row = 0; row < 14; ++row) {
            const QString pv = row % 3 == 2 ? western.at(row % 2).repeated(1 + row % 4) : longPv(1 + row * 3);
            model.enqueuePrependRow(thinkingRow(row * 13, row, row * 12345, UsiScore::cp(row * 37 - 200), pv), kUnlimitedRows);
        }
        model.flushPending();
        enum State { Plain, Hover, Focus, Disabled, Active };
        for (const State state : {Plain, Hover, Focus, Disabled, Active}) {
            for (const int pvWidth : {50, 230, 700}) {
                // ウィンドウが前面かどうかで色が変わるので、1つずつ前面にして撮る
                const auto render = [&](bool pvDelegate) {
                    QTableView view;
                    setUpThinkingView(view, &model, pvDelegate);
                    view.setMouseTracking(true);
                    view.resize(pvWidth + 620, 340);
                    view.horizontalHeader()->setStretchLastSection(false);
                    view.horizontalHeader()->resizeSection(ShogiEngineThinkingModel::PvColumn, pvWidth);
                    view.setSelectionBehavior(QAbstractItemView::SelectRows);
                    view.selectRow(2);
                    if (state == Disabled) view.setEnabled(false);
                    view.show();
                    if (!QTest::qWaitForWindowExposed(&view)) return QImage();
                    if (state == Focus || state == Active) {
                        view.activateWindow();
                        if (!QTest::qWaitForWindowActive(&view)) return QImage();
                    }
                    if (state == Focus) {
                        view.setFocus();
                        view.setCurrentIndex(model.index(4, ShogiEngineThinkingModel::PvColumn));
                    }
                    if (state == Hover) QTest::mouseMove(view.viewport(), view.visualRect(model.index(5, ShogiEngineThinkingModel::PvColumn)).center());
                    QCoreApplication::processEvents();
                    return view.grab().toImage();
                };
                const QImage expected = render(false);
                const QImage actual = render(true);
                QVERIFY(!expected.isNull());
                QCOMPARE(actual.size(), expected.size());
                QVERIFY2(actual == expected,
                         qPrintable(QStringLiteral("state %1, PV column width %2").arg(int(state)).arg(pvWidth)));
            }
        }
    }

    // 数値の列・エンジン情報の表・棋譜欄も、文字は配置を覚えて自分で描く（ItemTextDelegate）。
    // 選択・マウスを乗せた行・フォーカス・無効・ウィンドウが前面かどうか・表記で、Qt が描いた場合と同じ画素になる
    void cellTextRendersSameInEveryState()
    {
        const QString startSfen = QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1");
        const QList<CellState> states = {CellState::Plain, CellState::Selected, CellState::Hover,
                                         CellState::Focus, CellState::Disabled, CellState::Active};
        for (const QString& notation : {QStringLiteral("japanese"), QStringLiteral("western")}) {
            NotationStyle::configure(QStringLiteral("ja_JP"), notation, false);
            for (const CellState state : states) {
                const QString where = QStringLiteral("%1, state %2").arg(notation).arg(int(state));

                // 思考表の数値の列（右寄せ・3桁区切り。負の数・文字列の評価値を含む）
                ShogiEngineThinkingModel thinking;
                for (int row = 0; row < 12; ++row) {
                    const UsiScore score = row == 5 ? UsiScore::mate(15) : UsiScore::cp(row * 397 - 1800);
                    thinking.enqueuePrependRow(thinkingRow(row * 1370, row * 3, qint64(row) * 98765432, score, longPv(3)), kUnlimitedRows);
                }
                thinking.flushPending();
                const auto renderThinking = [&](bool qtNumeric) {
                    QTableView view;
                    setUpThinkingView(view, &thinking, true);
                    if (qtNumeric) {
                        auto* numeric = new QtNumericDelegate(&view);
                        for (int column = 0; column < 4; ++column) view.setItemDelegateForColumn(column, numeric);
                    }
                    view.resize(620, 300);
                    return grabInState(&view, &view, state, thinking.index(3, 2));
                };
                const QImage thinkingExpected = renderThinking(true);
                QVERIFY(!thinkingExpected.isNull());
                QVERIFY2(renderThinking(false) == thinkingExpected, qPrintable(QStringLiteral("thinking: ") + where));

                // 棋譜欄（指し手の書体・分岐の背景色・現在行・中央寄せの消費時間・しおり・長いコメント）
                RecordRows rows(startSfen);
                KifuRecordListModel& record = rows.model;
                KifuBranchListModel branch(&rows.tree);
                for (int ply = 1; ply <= 14; ++ply) {
                    rows.append(QStringLiteral("▲７六歩(77)"), QStringLiteral("0:%1/0:00:%1").arg(ply, 2, 10, QLatin1Char('0')),
                                ply % 4 == 1 ? longPv(8) : QString(),
                                ply % 5 == 2 ? QStringLiteral("しおり%1").arg(ply) : QString(),
                                ShogiMove(UsiMove::fromString(u"7g7f"), Piece::BlackPawn));
                }
                rows.markBranch(3);
                rows.markBranch(7);
                record.setCurrentHighlightRow(5);
                const auto renderRecord = [&](bool qtText) {
                    RecordPane pane;
                    pane.setModels(&record, &branch);
                    pane.resize(560, 420);
                    QTableView* view = pane.kifuView();
                    if (qtText) view->setItemDelegate(new QtRecordHighlightDelegate(view));
                    return grabInState(&pane, view, state, record.index(4, 0));
                };
                const QImage recordExpected = renderRecord(true);
                QVERIFY(!recordExpected.isNull());
                QVERIFY2(renderRecord(false) == recordExpected, qPrintable(QStringLiteral("record: ") + where));
            }
        }
        NotationStyle::configure(QStringLiteral("ja_JP"), QStringLiteral("auto"), false);
    }

    // 思考情報は1秒に何度も届く。値が変わっても帯の配置を変えず、レイアウトの再計算も起こさない。
    // 同じ値なら描き直さない
    void engineBandUpdatesDoNotLayOutAgain()
    {
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* info = new EngineInfoWidget(&window);
        layout->addWidget(info);
        layout->addStretch();
        EngineStatusModel log;
        info->setModel(&log);
        window.resize(1600, 120);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        log.setEngineName(QStringLiteral("Engine"));
        log.setStatus(fullStatus());
        QCoreApplication::processEvents();

        auto* nodes = bandValue(*info, "engineInfoNodes");
        const QList<QRect> geometryBefore = labelGeometries(*info);
        const int heightBefore = info->height();

        EventCounter layouts(QEvent::LayoutRequest);
        EventCounter resizes(QEvent::Resize);
        EventCounter paints(QEvent::Paint);
        window.installEventFilter(&layouts);
        info->installEventFilter(&layouts);
        nodes->installEventFilter(&resizes);
        nodes->installEventFilter(&paints);

        log.enqueueStatusUpdate(fullStatus());
        log.flushPending();
        QCoreApplication::processEvents();
        QCOMPARE(paints.count, 0);

        // 想定の桁数を超える値でも配置は変えない（省略し、全文はツールチップで読める）
        EngineSearchStatus large = fullStatus();
        large.depth = 12345;
        large.seldepth = 123456;
        large.nodes = 1234567890123456789LL;
        large.nps = 1234567890123LL;
        log.setStatus(large);
        log.setPredictedMove(QStringLiteral("△同　歩(23)"));
        QCoreApplication::processEvents();
        QCOMPARE(nodes->fullText(), QStringLiteral("1,234,567,890,123,456,789"));
        QVERIFY(nodes->toolTip().contains(nodes->fullText()));
        QVERIFY(QFontMetrics(nodes->font()).horizontalAdvance(nodes->fullText()) > nodes->width());
        QCOMPARE(labelGeometries(*info), geometryBefore);
        QCOMPARE(info->height(), heightBefore);
        QCOMPARE(layouts.count, 0);
        QCOMPARE(resizes.count, 0);

        // 値が消えても配置は変えない
        log.clear();
        info->setModel(nullptr);
        QCoreApplication::processEvents();
        QVERIFY(nodes->fullText().isEmpty());
        QCOMPARE(labelGeometries(*info), geometryBefore);
    }

    // 2つのエンジンの帯は、エンジン名の長さや値によらず、どの幅でもすべての項目が同じ位置に並ぶ
    void engineBandsAlignWhateverTheyShow()
    {
        EngineStatusModel log1;
        EngineStatusModel log2;
        log1.setEngineName(QStringLiteral("YaneuraOu NNUE 9.10git 64ZEN2 with a very long display name"));
        log2.setEngineName(QStringLiteral("H"));
        log1.setPredictedMove(QStringLiteral("△９四歩(93)"));
        EngineSearchStatus status = fullStatus();
        status.nodes = std::numeric_limits<qint64>::max();
        log1.setStatus(status);
        EngineSearchStatus few;
        few.nodes = 1;
        log2.setStatus(few);

        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* first = new EngineInfoWidget(&window);
        auto* second = new EngineInfoWidget(&window);
        layout->addWidget(first);
        layout->addWidget(second);
        layout->addStretch();
        first->setModel(&log1);
        second->setModel(&log2);
        first->setSide(Turn::Black);
        second->setSide(Turn::White);
        window.resize(1600, 300);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        for (const int width : {1600, 1300, 1100, 900, 700, 500, 320}) {
            window.resize(width, 300);
            QCoreApplication::processEvents();
            QCOMPARE(first->width(), second->width());
            QCOMPARE(first->height(), second->height());
            QCOMPARE(labelGeometries(*first), labelGeometries(*second));
        }
    }

    // 1行に収まらなければ、エンジン名と指し手の行と数値の行に分ける。どの幅でも項目は帯の中に重ならずに並ぶ
    void engineBandWrapsWhenNarrow()
    {
        EngineInfoWidget info;
        info.setSide(Turn::Black);
        info.resize(2000, info.height());
        info.show();
        QVERIFY(QTest::qWaitForWindowExposed(&info));
        QCoreApplication::processEvents();
        const int oneRow = info.height();
        const auto* name = bandValue(info, "engineInfoName");
        const auto* searched = bandValue(info, "engineInfoSearched");
        const auto* depth = bandValue(info, "engineInfoDepth");
        QCOMPARE(depth->y(), name->y());

        bool twoRows = false;
        int previousHeight = oneRow;
        for (int width = 2000; width >= 300; width -= 13) {
            info.resize(width, info.height());
            // 行を増やすのは画面に描いた後なので、配置が整うのを待つ
            QTRY_VERIFY2(labelsFitBand(info), qPrintable(QStringLiteral("width %1").arg(width)));
            QVERIFY2(info.height() >= previousHeight, qPrintable(QString::number(width)));
            previousHeight = info.height();
            // エンジン名の行には、狭くなるまで指し手を置き、数値は別の行に送る
            if (info.height() > oneRow && !twoRows) {
                twoRows = true;
                QCOMPARE(searched->y(), name->y());
                QVERIFY(depth->y() > name->y());
            }
        }
        QVERIFY(twoRows);
        info.resize(2000, info.height());
        QCoreApplication::processEvents();
        QCOMPARE(info.height(), oneRow);
    }

    // 隠れている帯（ドックのタブの裏）は幅が決まっていないので、折り返した高さを親に求めない。
    // 高さを固定するので、求めるとドックの最小の高さが膨らみ、盤を拡大するとウィンドウまで伸びていた
    void hiddenEngineBandStaysOneRowHigh()
    {
        QWidget window;
        auto* layout = new QVBoxLayout(&window);
        auto* info = new EngineInfoWidget(&window);
        layout->addWidget(info);
        window.resize(2000, 200);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCoreApplication::processEvents();
        const int oneRow = info->height();

        // 見えていて狭ければ折り返す
        window.resize(320, 400);
        QCoreApplication::processEvents();
        QTRY_VERIFY(info->height() > oneRow);

        // 隠れたら狭いままでも1行の高さに戻り、また出せば折り返す
        window.hide();
        QCoreApplication::processEvents();
        QCOMPARE(info->height(), oneRow);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTRY_VERIFY(info->height() > oneRow);

        // 一度も表示していない帯は、既定の小さな幅でも1行の高さ
        QWidget tabPage;
        EngineInfoWidget neverShown(&tabPage);
        QCoreApplication::processEvents();
        QCOMPARE(neverShown.height(), oneRow);
    }

    // ドックのタブの裏の帯は isVisible() でも見えている扱いのまま、起動時の仮の狭い幅で残っている。そこで行を増やすと
    // 高さが親の最小の高さになり、メインウィンドウを押し広げていた（簡体字・繁体字で高さ 980 が 1011 になった）。
    // 画面に描かれない帯は行を増やさず、前に出て描かれたら増やす
    void coveredEngineBandDoesNotGrow()
    {
        QWidget window;
        auto* info = new EngineInfoWidget(&window);
        info->setGeometry(0, 0, 230, info->height());
        const int oneRow = info->height();
        auto* cover = new QWidget(&window);   // タブの手前のドック
        cover->setAutoFillBackground(true);
        cover->setGeometry(0, 0, 600, 300);
        cover->raise();
        window.resize(600, 300);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QVERIFY(info->isVisible());
        QTest::qWait(50);
        QCOMPARE(info->height(), oneRow);

        // 手前に出たら折り返す（幅が同じで大きさの変更の知らせが来なくても）
        info->raise();
        QTRY_VERIFY(info->height() > oneRow);
    }

    // 表示された瞬間の幅が仮の値で、すぐ本来の幅になるなら、行は増やさない
    void engineBandDoesNotGrowForTransientWidth()
    {
        QWidget window;
        auto* info = new EngineInfoWidget(&window);
        info->setGeometry(0, 0, 230, info->height());
        const int oneRow = info->height();

        EventCounter resizes(QEvent::Resize);
        class HeightWatcher : public QObject {
        public:
            int tallest = 0;
        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Resize) tallest = qMax(tallest, static_cast<QWidget*>(watched)->height());
                return QObject::eventFilter(watched, event);
            }
        } watcher;
        info->installEventFilter(&watcher);

        // 表示された瞬間の幅は狭い。同じ処理の中で本来の幅になる
        window.resize(1600, 200);
        window.show();
        QCOMPARE(info->height(), oneRow);
        info->resize(1500, info->height());
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QTest::qWait(20);
        QCOMPARE(info->height(), oneRow);
        QCOMPARE(watcher.tallest, oneRow);

        // 幅が決まっていて狭ければ、次のイベントループで行を増やす
        info->resize(420, info->height());
        QCOMPARE(info->height(), oneRow);
        QTRY_VERIFY(info->height() > oneRow);
        const int wrapped = info->height();

        // 同じ処理の中で何度狭めても、増やすのは1回だけ
        info->resize(1500, info->height());
        QCoreApplication::processEvents();
        QCOMPARE(info->height(), oneRow);
        for (const int width : {500, 450, 420}) info->resize(width, info->height());
        QTRY_COMPARE(info->height(), wrapped);

        // 待っている間に広げれば増やさない
        info->resize(1500, info->height());
        QCoreApplication::processEvents();
        info->resize(420, info->height());
        info->resize(1500, info->height());
        QTest::qWait(20);
        QCOMPARE(info->height(), oneRow);
    }

    // 手番の印はエンジン名の前に出す。印の有無で項目の位置は変わらない
    void engineBandShowsSideMark()
    {
        EngineInfoWidget info;
        info.resize(1600, info.height());
        info.show();
        QVERIFY(QTest::qWaitForWindowExposed(&info));
        QCoreApplication::processEvents();
        auto* mark = info.findChild<QLabel*>(QStringLiteral("engineInfoSide"));
        const auto* name = bandValue(info, "engineInfoName");
        const auto* nodes = bandValue(info, "engineInfoNodes");
        QVERIFY(mark);
        QVERIFY(!mark->isVisible());
        const int nameLeft = name->x();
        const QRect nodesGeometry = nodes->geometry();

        info.setSide(Turn::Black);
        QVERIFY(mark->isVisible());
        QCOMPARE(mark->text(), QStringLiteral("▲"));
        QCOMPARE(mark->accessibleName(), EngineInfoWidget::tr("先手"));
        QVERIFY(mark->geometry().right() < name->x());
        QVERIFY(name->x() > nameLeft);
        QCOMPARE(nodes->geometry(), nodesGeometry);

        info.setSide(Turn::White);
        QCOMPARE(mark->text(), QStringLiteral("△"));
        QCOMPARE(mark->accessibleName(), EngineInfoWidget::tr("後手"));

        info.setSide(std::nullopt);
        QVERIFY(!mark->isVisible());
        QCOMPARE(name->x(), nameLeft);
        QCOMPARE(nodes->geometry(), nodesGeometry);
    }

    // 定跡手の探索手は長くなる。余裕のある幅なら省略しない（狭ければ省略し、エンジン名を優先する）
    void bookMoveFitsWhenThereIsRoom()
    {
        const QString move = QStringLiteral("△８四歩(83)");
        QCOMPARE(KifuPresentation::bookMove(move, 0.0), QCoreApplication::translate("KifuPresentation", "%1（定跡）").arg(move));
        QCOMPARE(KifuPresentation::bookMove(move, 39.94), QCoreApplication::translate("KifuPresentation", "%1（定跡 %2%）").arg(move, QStringLiteral("39.9")));

        EngineStatusModel log;
        const QString engineName = QStringLiteral("YaneuraOu NNUE 9.10git 64ZEN2");
        log.setEngineName(engineName);
        EngineSearchStatus status;
        const PvText bookPv = PvText::play(QStringLiteral("k8/9/S8/9/9/9/9/9/9 b - 1"), {QStringLiteral("9c9b")});
        status.searchedMove = EngineSearchStatus::SearchedMove{bookPv, 99.9};
        log.setStatus(status);
        EngineInfoWidget info;
        info.setModel(&log);
        info.setSide(Turn::Black);
        info.setFontSize(10);
        info.resize(2400, info.height());
        info.show();
        QVERIFY(QTest::qWaitForWindowExposed(&info));
        QCoreApplication::processEvents();
        const auto* searched = bandValue(info, "engineInfoSearched");
        const auto* name = bandValue(info, "engineInfoName");
        const QString expectedText = KifuPresentation::bookMove(KifuPresentation::pvMove(bookPv, 1), 99.9);
        const int fullWidth = QFontMetrics(searched->font()).horizontalAdvance(expectedText);
        QVERIFY(searched->width() >= fullWidth);
        QVERIFY(name->width() >= QFontMetrics(name->font()).horizontalAdvance(engineName));

        // 幅を狭めていくと先に探索手の余分が無くなり、エンジン名は残る
        int width = 2400;
        while (searched->width() >= fullWidth && width > 300) {
            width -= 10;
            info.resize(width, info.height());
            QCoreApplication::processEvents();
        }
        QVERIFY(width > 300);
        QVERIFY(name->width() >= QFontMetrics(name->font()).horizontalAdvance(engineName));
    }

    // ラベルが書体の一部をアプリの設定から受けても（指定した書体と描く書体が違っても）、実際に描く書体で測る
    void engineBandMeasuresTheFontLabelsDraw()
    {
        const QFont before = QApplication::font("QLabel");
        QFont wider = before;
        wider.setLetterSpacing(QFont::AbsoluteSpacing, 3);
        QApplication::setFont(wider, "QLabel");
        {
            EngineStatusModel log;
            const QString engineName = QStringLiteral("YaneuraOu NNUE 9.10git 64ZEN2");
            log.setEngineName(engineName);
            EngineInfoWidget info;
            info.setModel(&log);
            info.setSide(Turn::Black);
            info.setFontSize(10);
            info.resize(3000, info.height());
            info.show();
            QVERIFY(QTest::qWaitForWindowExposed(&info));
            QCoreApplication::processEvents();
            const auto* name = bandValue(info, "engineInfoName");
            const auto* nodes = bandValue(info, "engineInfoNodes");
            QCOMPARE(name->font().letterSpacing(), 3.0);
            QVERIFY(name->width() >= name->fontMetrics().horizontalAdvance(engineName));
            QVERIFY(nodes->width() >= nodes->fontMetrics().horizontalAdvance(QStringLiteral("999,999,999,999")));
        }
        QApplication::setFont(before, "QLabel");
    }

    // 文字の大きさを変えると、項目の幅と行の高さを測り直す
    void engineBandFollowsFontSize()
    {
        EngineInfoWidget info;
        info.setFontSize(10);
        info.resize(2400, info.height());
        info.show();
        QVERIFY(QTest::qWaitForWindowExposed(&info));
        QCoreApplication::processEvents();
        const auto* nodes = bandValue(info, "engineInfoNodes");
        const auto* searched = bandValue(info, "engineInfoSearched");
        const int smallWidth = nodes->width();
        const int smallHeight = info.height();

        info.setFontSize(16);
        QCoreApplication::processEvents();
        QCOMPARE(info.fontSize(), 16);
        QCOMPARE(nodes->font().pointSize(), 16);
        QCOMPARE(searched->font().pointSize(), 16);
        QVERIFY(nodes->width() > smallWidth);
        QVERIFY(info.height() > smallHeight);
        QVERIFY(nodes->width() >= QFontMetrics(nodes->font()).horizontalAdvance(QStringLiteral("999,999,999,999")));

        info.setFontSize(10);
        QCoreApplication::processEvents();
        QCOMPARE(nodes->width(), smallWidth);
        QCOMPARE(info.height(), smallHeight);
    }

    // 指し手の値は指し手の書体で書く。検討タブの帯は予想手を出さない
    void engineBandMoveFieldsUseMoveFont()
    {
        EngineInfoWidget info;
        QCOMPARE(bandValue(info, "engineInfoSearched")->font(), MoveFont::font(info.font()));
        QCOMPARE(bandValue(info, "engineInfoNodes")->font(), info.font());

        EngineInfoWidget withoutPrediction(nullptr, false);
        withoutPrediction.resize(1600, withoutPrediction.height());
        withoutPrediction.show();
        QVERIFY(QTest::qWaitForWindowExposed(&withoutPrediction));
        QVERIFY(!bandValue(withoutPrediction, "engineInfoPredicted")->isVisible());
        QVERIFY(bandValue(withoutPrediction, "engineInfoSearched")->isVisible());
    }

    // 検討の MultiPV 更新は実際に変わった列区間だけを dataChanged で知らせ、固定の盤面列や未変更の読み筋列を省く
    void multipvUpdateNotifiesOnlyChangedColumns()
    {
        ShogiEngineThinkingModel model;
        ThinkingInfoRow base = thinkingRow(100, 10, 1000, UsiScore::cp(50), QStringLiteral("7g7f"));
        base.multipv = 1;
        model.updateByMultipv(base, 3);

        QSignalSpy spy(&model, &QAbstractItemModel::dataChanged);

        // 時間・ノード数・評価値だけ更新（深さ・上下限・盤面・読み筋はそのまま）
        ThinkingInfoRow numericOnly = base;
        numericOnly.timeMs = 200;
        numericOnly.nodes = 2500;
        numericOnly.score = UsiScore::cp(80);
        model.updateByMultipv(numericOnly, 3);

        QSet<int> cols;
        for (int i = 0; i < spy.count(); ++i) {
            const int left = spy.at(i).at(0).toModelIndex().column();
            const int right = spy.at(i).at(1).toModelIndex().column();
            for (int c = left; c <= right; ++c) cols.insert(c);
        }
        QCOMPARE(cols, QSet<int>({ShogiEngineThinkingModel::TimeColumn,
                                  ShogiEngineThinkingModel::NodesColumn,
                                  ShogiEngineThinkingModel::ScoreColumn}));
        QVERIFY(!cols.contains(ShogiEngineThinkingModel::BoardColumn));
        QVERIFY(!cols.contains(ShogiEngineThinkingModel::PvColumn));

        // 読み筋と上下限だけ変更した場合も、盤面列は通知しない
        spy.clear();
        ThinkingInfoRow pvAndBound = numericOnly;
        pvAndBound.score.bound = UsiScore::Bound::Lower;
        pvAndBound.pv = PvText::play(QString(), QStringList{QStringLiteral("2g2f")});
        model.updateByMultipv(pvAndBound, 3);

        cols.clear();
        for (int i = 0; i < spy.count(); ++i) {
            const int left = spy.at(i).at(0).toModelIndex().column();
            const int right = spy.at(i).at(1).toModelIndex().column();
            for (int c = left; c <= right; ++c) cols.insert(c);
        }
        QCOMPARE(cols, QSet<int>({ShogiEngineThinkingModel::BoundColumn, ShogiEngineThinkingModel::PvColumn}));
    }

    // ThinkingTableView（ヘッダのみ CSS + 直接背景描画 + ボタンキャッシュ）は不透明な表示領域を持ち、
    // 整数倍率で従来の TableStyles::thinking() と画素が一致し、状態・文字サイズ変更に追従する
    void thinkingTableViewMatchesStyledAppearanceAndCachesButtons()
    {
        ShogiEngineThinkingModel model;
        for (int row = 0; row < 8; ++row) {
            UsiScore score = UsiScore::cp(row * 50 - 150);
            if (row == 1) score.bound = UsiScore::Bound::Lower;
            if (row == 3) score.bound = UsiScore::Bound::Upper;
            model.enqueuePrependRow(thinkingRow(row * 100, 10 + row, row * 12345, score, longPv(3 + row * 2)),
                                    kUnlimitedRows);
        }
        model.flushPending();

        ThinkingTableView optimized(AnalysisSettings::ThinkingTable::Match);
        optimized.setThinkingModel(&model);
        optimized.setFontPointSize(10);
        optimized.resize(720, 260);
        optimized.selectRow(2);
        optimized.show();
        QVERIFY(QTest::qWaitForWindowExposed(&optimized));
        QVERIFY(optimized.viewport()->autoFillBackground());
        QVERIFY(optimized.styleSheet().isEmpty());

        const qreal dpr = optimized.devicePixelRatioF();
        if (qFuzzyCompare(dpr, std::round(dpr))) {
            QTableView styled;
            setUpThinkingView(styled, &model, true);
            styled.setStyleSheet(TableStyles::thinking(10));
            QFont f = styled.font();
            f.setPointSize(10);
            styled.setFont(f);
            styled.setSelectionBehavior(QAbstractItemView::SelectRows);
            styled.setSelectionMode(QAbstractItemView::SingleSelection);
            styled.setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
            styled.verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
            styled.verticalHeader()->setDefaultSectionSize(optimized.verticalHeader()->defaultSectionSize());
            for (int c = 0; c < ShogiEngineThinkingModel::PvColumn; ++c)
                styled.setColumnWidth(c, optimized.columnWidth(c));
            styled.resize(720, 260);
            styled.selectRow(2);
            styled.show();
            QVERIFY(QTest::qWaitForWindowExposed(&styled));

            const QImage expected = styled.viewport()->grab().toImage().convertToFormat(QImage::Format_ARGB32);
            const QImage actual = optimized.viewport()->grab().toImage().convertToFormat(QImage::Format_ARGB32);
            QCOMPARE(actual, expected);
        }

        // フォントサイズ変更・無効化でもキャッシュ済みボタンとセル表示が正しく更新される
        const QImage beforeFont = optimized.viewport()->grab().toImage();
        optimized.setFontPointSize(13);
        QCoreApplication::processEvents();
        QVERIFY(optimized.viewport()->grab().toImage() != beforeFont);

        const QImage beforeDisable = optimized.viewport()->grab().toImage();
        optimized.setEnabled(false);
        QCoreApplication::processEvents();
        QVERIFY(optimized.viewport()->grab().toImage() != beforeDisable);
    }

    // 文字が低い書体（macOS の日本語の画面）や小さな文字でも、盤の印は格子に見える大きさを保つ
    // （以前は行の高さを文字だけで決めていたので、マスの幅が2ピクセルになり、線で埋まって見えた）
    void boardIconStaysLegibleWithSmallText()
    {
        constexpr int kButtonInset = 4; // ボタンの上と下に空ける分（TableButtonDelegate::paint）
        constexpr int kLegibleSide = 9; // マスの幅3ピクセル
        ThinkingTableView view(AnalysisSettings::ThinkingTable::Match);
        const TableButtonDelegate button(nullptr, TableButtonDelegate::Face::BoardIcon);
        for (int pointSize = 6; pointSize <= 12; ++pointSize) {
            view.setFontPointSize(pointSize);
            // 行の高さを自分で決める表（思考・検討・棋譜解析の結果）
            const int rowHeight = view.verticalHeader()->defaultSectionSize();
            QVERIFY2(TableButtonDelegate::boardIconSide(QSize(80, rowHeight - kButtonInset)) >= kLegibleSide,
                     qPrintable(QStringLiteral("%1 pt: row %2").arg(pointSize).arg(rowHeight)));
            QVERIFY(rowHeight >= KifuMoveDelegate::textHeight(view.font()) + 4);
            // 行の高さを内容に合わせる表（詰将棋の応手の一覧・駒の働き）
            QStyleOptionViewItem option;
            option.font = view.font();
            option.fontMetrics = QFontMetrics(view.font());
            const int hint = button.sizeHint(option, QModelIndex()).height();
            QVERIFY2(TableButtonDelegate::boardIconSide(QSize(80, hint - kButtonInset)) >= kLegibleSide,
                     qPrintable(QStringLiteral("%1 pt: hint %2").arg(pointSize).arg(hint)));
        }
    }

    // 「盤面」の列の盤の印は、行の高さが1ピクセル違うだけで大きさが変わらない
    // （英語の画面は日本語より行が1ピクセル低く、余白を引いて四捨五入する決め方では印が1段小さくなっていた）
    void boardIconKeepsItsSizeAcrossLanguages()
    {
        // 思考の表のボタンの高さは日本語 19・英語 18、棋譜解析の結果の表は 25・24
        QCOMPARE(TableButtonDelegate::boardIconSide(QSize(47, 18)), 12);
        QCOMPARE(TableButtonDelegate::boardIconSide(QSize(33, 19)), 12);
        QCOMPARE(TableButtonDelegate::boardIconSide(QSize(45, 24)), 18);
        QCOMPARE(TableButtonDelegate::boardIconSide(QSize(46, 25)), 18);

        // どの高さでも、マスの幅は整数で、枠との間に3ピクセル以上を残し、高くなって小さくなることはない
        int previous = 0;
        for (int height = 12; height <= 60; ++height) {
            const int side = TableButtonDelegate::boardIconSide(QSize(80, height));
            QCOMPARE(side % 3, 0);
            QVERIFY2(side <= height - 6, qPrintable(QStringLiteral("height %1: side %2").arg(height).arg(side)));
            QVERIFY2(side > height - 6 - 3, qPrintable(QStringLiteral("height %1: side %2").arg(height).arg(side)));
            QVERIFY(side >= previous);
            previous = side;
        }
        // 幅の方が狭いボタンは幅で決まる
        QCOMPARE(TableButtonDelegate::boardIconSide(QSize(18, 40)), 12);

        // 描いた印も同じ大きさになる（行の高さ 22 と 23 の表で、印の濃い画素の範囲を比べる）
        ShogiEngineThinkingModel model;
        model.enqueuePrependRow(thinkingRow(100, 10, 12345, UsiScore::cp(50), longPv(4)), kUnlimitedRows);
        model.flushPending();
        QList<QSize> drawn;
        for (const int rowHeight : {22, 23}) {
            QTableView view;
            setUpThinkingView(view, &model, false);
            view.verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
            view.verticalHeader()->setDefaultSectionSize(rowHeight);
            view.setColumnWidth(ShogiEngineThinkingModel::BoardColumn, 48);
            view.resize(720, 120);
            view.show();
            QVERIFY(QTest::qWaitForWindowExposed(&view));
            if (!qFuzzyCompare(view.devicePixelRatioF(), 1.0)) QSKIP("the icon is measured in device pixels at 1x");
            const QRect cell = view.visualRect(model.index(0, ShogiEngineThinkingModel::BoardColumn));
            const QImage image = view.viewport()->grab(cell).toImage().convertToFormat(QImage::Format_ARGB32);
            // 印の線の色（TableStyles::selectionText）に近い画素の範囲
            const QColor ink = TableStyles::selectionText();
            QRect bounds;
            for (int y = 0; y < image.height(); ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    const QColor c = image.pixelColor(x, y);
                    if (qAbs(c.red() - ink.red()) + qAbs(c.green() - ink.green()) + qAbs(c.blue() - ink.blue()) < 60)
                        bounds |= QRect(x, y, 1, 1);
                }
            }
            QVERIFY2(!bounds.isEmpty(), "the board icon was not drawn");
            drawn.append(bounds.size());
        }
        QCOMPARE(drawn.at(0), drawn.at(1));
        // 一辺 12 の印に線の太さの分が加わる
        QCOMPARE(drawn.at(0), QSize(13, 13));
    }

    // ItemTextPainter の直接省略経路は、後半に別文字種が混ざる場合や2世代キャッシュ切替後でも Qt と画素が一致する
    void itemTextPainterHandlesMixedFontTailAndTwoGenCache()
    {
        ShogiEngineThinkingModel model;
        // 省略される後半にだけ非 ASCII 文字が出る文字列（先頭は ASCII のみ）
        const QString asciiHeadCjkTail = QString(80, QLatin1Char('a')) + QStringLiteral(" ▲７六歩(77) △３四歩(33)");
        model.enqueuePrependRow(thinkingRow(10, 1, 100, UsiScore::cp(0), asciiHeadCjkTail), kUnlimitedRows);
        for (int i = 0; i < 6; ++i) {
            model.enqueuePrependRow(thinkingRow(20 + i, 2 + i, 200 + i, UsiScore::cp(i * 10), longPv(15 + i)),
                                    kUnlimitedRows);
        }
        model.flushPending();

        QTableView plain;
        QTableView optimized;
        setUpThinkingView(plain, &model, false);
        setUpThinkingView(optimized, &model, true);
        for (QTableView* view : {&plain, &optimized}) {
            view->resize(800, 240);
            view->horizontalHeader()->setStretchLastSection(false);
            view->horizontalHeader()->resizeSection(ShogiEngineThinkingModel::PvColumn, 160);
            view->show();
            QVERIFY(QTest::qWaitForWindowExposed(view));
        }
        QCOMPARE(optimized.viewport()->grab().toImage(), plain.viewport()->grab().toImage());
    }
};

QTEST_MAIN(TestThinkingDisplayUpdates)
#include "tst_thinking_display_updates.moc"
