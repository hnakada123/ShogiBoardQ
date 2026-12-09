#include <QtTest>
#include <QAction>
#include <QFile>
#include <QImage>
#include <QMenu>
#include <QPaintEvent>
#include <QDialog>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QTemporaryDir>
#include <QWindow>
#include <QtMath>
#include <memory>

#include "positioneditrules.h"
#include "piecestylecatalog.h"
#include "pvtext.h"
#include "appsettings.h"
#include "boardappearance.h"
#include "boardappearancecatalog.h"
#include "boardconstants.h"
#include "boardcoordinates.h"
#include "boardinputroute.h"
#include "boardinteractioncontroller.h"
#include "gamesettings.h"
#include "pieceimageprovider.h"
#include "pvboarddialog.h"
#include "boardviewerwidget.h"
#include "sfencollectiondialog.h"
#include "sfenvalidator.h"
#include "shogiboard.h"
#include "gameboard.h"
#include "boardchromewidget.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"

/// 駒をつまんで動かすときの部分再描画を検証する。
/// ドラッグ中は駒の周囲だけを描き直し、それでも画面が全体を描き直したときと一致すること。
/// 盤面の変わらない部分を描いた画像が、盤の反転・大きさ・配色・質感の変更に追従すること。
/// 対局画面の外観（駒・将棋盤・背景・駒台・対局者情報）をどれに変えても、描き残しが出ないこと。
/// 読み筋ウィンドウ・局面集ビューアで局面を替えても、変わった所だけを描き直すこと。
/// 盤のクリック（移動元・移動先）の手を指す（主画面と同じく盤の操作の moveFromClick で決めてから指す）。指せなければ nullopt
static std::optional<RecordEntry> clickMove(const BoardInteractionController& interaction, GameBoard& gameBoard,
                                            const BoardLocation& from, const BoardLocation& to)
{
    const std::optional<UsiMove> move = interaction.moveFromClick(from, to);
    return move ? gameBoard.applyRecordedMove(*move, {}) : std::nullopt;
}

class TestBoardDragRepaint : public QObject
{
    Q_OBJECT
    QTemporaryDir m_config;

    /// ShogiView が受け取った再描画範囲を記録する
    class PaintSpy : public QObject
    {
    public:
        QList<QRect> rects;        // 再描画範囲の外接矩形
        QList<QRect> regionRects;  // 再描画範囲を構成する矩形

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (event->type() == QEvent::Paint) {
                const auto* paint = static_cast<QPaintEvent*>(event);
                rects.append(paint->rect());
                for (const QRect& rect : paint->region()) regionRects.append(rect);
            }
            return QObject::eventFilter(watched, event);
        }
    };

    /// 盤で指した手の行き先（指した手はテストが盤に反映する）
    struct TestRoute : BoardInputRoute {
        bool editing = false;
        /// 行き先が決まったときの処理（無ければ何もしない）
        std::function<void(const BoardLocation&, const BoardLocation&)> onSubmit;
        bool acceptsInput() const override { return true; }
        bool isEditing() const override { return editing; }
        void submit(const BoardLocation& from, const BoardLocation& to) override
        {
            if (onSubmit) onSubmit(from, to);
        }
        void cycle(BoardSquare) override {}
    };

    struct BoardUi {
        TestRoute route;
        GameBoard gc;
        ShogiView view;
        std::unique_ptr<BoardInteractionController> controller;

        BoardUi(QString sfen, bool flipped)
        {
            gc.newGame(sfen);
            view.setBoard(gc.board());
            view.setFlipMode(flipped);
            view.setFixedSize(view.sizeHint());
            controller = std::make_unique<BoardInteractionController>(&view, gc.board());
            controller->setLegalMovesVisible(true);
            controller->setInputRoute(&route);
            // 対局中と同じく、対局者名・時計・手番表示・直前の指し手を表示する
            view.chrome()->card(Turn::Black)->setName(QStringLiteral("先手"));
            view.chrome()->card(Turn::White)->setName(QStringLiteral("後手"));
            view.chrome()->card(Turn::Black)->setClockText(QStringLiteral("00:08:31"));
            view.chrome()->card(Turn::White)->setClockText(QStringLiteral("00:07:12"));
            controller->showMoveHighlights(BoardLocation::board(3, 3), BoardLocation::board(3, 4));
            view.show();
        }

        ~BoardUi() { controller->clearAllHighlights(); }

        /// 全ての層のハイライトのマスの数
        int highlightCount() const
        {
            int count = 0;
            for (const auto layer : {BoardHighlightLayer::LastMoveFrom, BoardHighlightLayer::LastMoveTo,
                                     BoardHighlightLayer::Selection, BoardHighlightLayer::LegalDestinations})
                count += static_cast<int>(view.highlighting()->highlights(layer).size());
            return count;
        }

        void moveTo(const QPointF& pos)
        {
            QMouseEvent move(QEvent::MouseMove, pos, view.mapToGlobal(pos), Qt::NoButton,
                             Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(&view, &move);
            QCoreApplication::processEvents();
        }
    };

    /// 実際に画面に出ている内容と、全体を描き直した内容とで違う画素の数。
    /// 部分描画での半透明の合成は、全体を描いたときと丸めが1だけ違うことがあるため、それは数えない。
    static int stalePixels(BoardUi& ui) { return stalePixels(ui.view); }

    static QImage screenImage(QWidget& widget)
    {
        QWindow* window = widget.window()->windowHandle();
        return window->screen()->grabWindow(widget.window()->winId()).toImage()
            .convertToFormat(QImage::Format_ARGB32);
    }

    static int stalePixels(QWidget& view)
    {
        const QImage partial = screenImage(view);
        view.repaint();
        QCoreApplication::processEvents();
        const QImage full = screenImage(view);
        if (partial.size() != full.size()) return -1;
        int stale = 0;
        for (int y = 0; y < full.height(); ++y) {
            const auto* a = reinterpret_cast<const QRgb*>(partial.constScanLine(y));
            const auto* b = reinterpret_cast<const QRgb*>(full.constScanLine(y));
            for (int x = 0; x < full.width(); ++x) {
                if (qAbs(qRed(a[x]) - qRed(b[x])) > 1 || qAbs(qGreen(a[x]) - qGreen(b[x])) > 1
                    || qAbs(qBlue(a[x]) - qBlue(b[x])) > 1)
                    ++stale;
            }
        }
        return stale;
    }

    /// 同じ状態の盤面を新しく作って描いた絵と比べる
    static bool sameAsNewBoard(ShogiView& view)
    {
        BoardUi fresh(sfen(), view.flipMode());
        fresh.view.setSquareSize(view.squareSize());
        fresh.view.setFixedSize(fresh.view.sizeHint());
        if (fresh.view.size() != view.size()) return false;
        return view.grab().toImage() == fresh.view.grab().toImage();
    }

    static QString sfen()
    {
        // 両方の駒台に持駒（枚数表示を含む）がある局面
        return QStringLiteral("ln1g3nl/1r1s1kg2/p2ppp1pp/2p3p2/1p7/2P1P1P2/PPSP1P2P/2G1G2R1/LN2K2NL b B2Sb3p 41");
    }

    /// 遅れて届く描き直しの要求まで処理する
    static void settle()
    {
        for (int i = 0; i < 3; ++i) QCoreApplication::processEvents();
    }

    /// 読み筋ウィンドウ・局面集ビューアで試す局面。sfen() と同じ配置で、局面集が読み込めるよう
    /// 駒の数を正しくしてある（sfen() は歩が19枚ある）
    static QString validSfen()
    {
        return QStringLiteral("ln1g3nl/1r1s1kg2/p2ppp1pp/2p3p2/1p7/2P1P1P2/PPSP1P2P/2G1G2R1/LN2K2NL b B2Sbp 41");
    }

    /// 角打ち・歩の突き・歩で取る・歩打ちの着手（USI 形式）と、各着手の後の局面
    static QStringList pvMoves()
    {
        return {QStringLiteral("B*5e"), QStringLiteral("8e8f"), QStringLiteral("8g8f"), QStringLiteral("P*8e")};
    }

    static QStringList positionsAfterPvMoves()
    {
        GameBoard gc;
        QString start = validSfen();
        gc.newGame(start);
        ShogiView view;
        view.setBoard(gc.board());
        const BoardInteractionController interaction(&view, gc.board());
        QStringList history{validSfen()};
        const QList<QPair<BoardLocation, BoardLocation>> game = {
            {BoardLocation::stand(Piece::BlackBishop), BoardLocation::board(5, 5)},
            {BoardLocation::board(8, 5), BoardLocation::board(8, 6)},
            {BoardLocation::board(8, 7), BoardLocation::board(8, 6)},
            {BoardLocation::stand(Piece::WhitePawn), BoardLocation::board(8, 5)},
        };
        for (const auto& [from, to] : game) {
            const std::optional<RecordEntry> played = clickMove(interaction, gc, from, to);
            if (!played) return {};
            history.append(played->sfen);
        }
        return history;
    }

    /// step の間に盤（ShogiView）が描き直した範囲
    static QRegion repaintedDuring(ShogiView& view, const std::function<void()>& step)
    {
        PaintSpy spy;
        view.installEventFilter(&spy);
        step();
        settle();
        view.removeEventFilter(&spy);
        QRegion repainted;
        for (const QRect& rect : std::as_const(spy.regionRects)) repainted += rect;
        return repainted;
    }

    /// 局面を替える操作の後、盤が描き直した範囲が盤の4分の1未満で、描き残しが無いこと
    static void verifyPartialStep(ShogiView& view, const std::function<void()>& step, const QString& label)
    {
        const QRegion repainted = repaintedDuring(view, step);
        qint64 area = 0;
        for (const QRect& rect : repainted) area += qint64(rect.width()) * rect.height();
        const qint64 whole = qint64(view.width()) * view.height();
        QVERIFY2(area > 0, qPrintable(label));
        QVERIFY2(area * 4 < whole, qPrintable(QStringLiteral("%1: repainted %2 of %3 px").arg(label).arg(area).arg(whole)));
        QVERIFY2(stalePixels(view) == 0, qPrintable(label));
    }

    // ---- 外観を切り替えて試す（appearanceVariantsLeaveNoStalePixels） ----
    // 行の種類: 0〜3 は将棋盤・駒台・対局者情報・背景の見本（BoardAppearanceCatalog::Component の順）、
    // 4 は駒、5 は駒の大きさ・影・木目
    static constexpr int kComponentKinds = 4;
    static constexpr int kPieceKind = 4;
    static constexpr int kVisualsKind = 5;
    static constexpr int kPieceScales[] = {90, 100, 112};
    static constexpr int kVisualsCount = 12;  // 駒の大きさ3通り×影の有無×木目の有無

    BoardColors m_defaultColors;
    BoardVisuals m_defaultVisuals;
    QString m_defaultPieceStyle;
    std::unique_ptr<BoardUi> m_appearanceBoard;  // 行ごとに作り直さず使い回す盤

    static BoardVisuals visualsVariant(BoardVisuals visuals, int index)
    {
        visuals.pieceScale = kPieceScales[index / 4];
        visuals.pieceShadow = (index / 2) % 2 == 0;
        visuals.woodGrain = index % 2 == 0;
        visuals.standWoodGrain = visuals.woodGrain;
        return visuals;
    }

    /// 外観を既定に戻してから、行で指定された1つだけを変える
    void applyAppearance(int kind, int index) const
    {
        BoardColors colors = m_defaultColors;
        BoardVisuals visuals = m_defaultVisuals;
        QString style = m_defaultPieceStyle;
        if (kind == kPieceKind) {
            style = PieceStyleCatalog::ids().at(index);
        } else if (kind == kVisualsKind) {
            visuals = visualsVariant(visuals, index);
        } else {
            const auto component = static_cast<BoardAppearanceCatalog::Component>(kind);
            BoardAppearanceCatalog::apply(component, BoardAppearanceCatalog::samples(component).at(index),
                                          colors, visuals);
        }
        BoardAppearance::instance().setPieceStyle(style);
        BoardAppearance::instance().setColors(colors);
        BoardAppearance::instance().setVisuals(visuals);
    }

    /// 外観を試す盤。向きが変わるときだけ作り直す（2枚を同時に出すと画面の上で重なる）
    BoardUi& appearanceBoard(bool flipped)
    {
        if (!m_appearanceBoard || m_appearanceBoard->view.flipMode() != flipped) {
            m_appearanceBoard.reset();
            m_appearanceBoard = std::make_unique<BoardUi>(sfen(), flipped);
        }
        return *m_appearanceBoard;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        m_defaultColors = BoardAppearance::instance().colors();
        m_defaultVisuals = BoardAppearance::instance().visuals();
        m_defaultPieceStyle = BoardAppearance::instance().pieceStyle();
    }

    void cleanupTestCase()
    {
        m_appearanceBoard.reset();
        BoardAppearance::instance().setPieceStyle(m_defaultPieceStyle);
        BoardAppearance::instance().setColors(m_defaultColors);
        BoardAppearance::instance().setVisuals(m_defaultVisuals);
    }

    void dragRepaintsOnlyAroundPiece()
    {
        BoardUi ui(sfen(), false);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));

        // 7七の銀をつまみ、盤の上を少しずつ動かす。
        // クリックを直接送っているため、つまんだ位置はマウスカーソルの位置と一致しない。
        // 最初の移動は計測から外す。
        ui.controller->onLeftClick(BoardLocation::board(7, 7));
        QVERIFY(ui.highlightCount() > 0);
        const QPointF start(ui.view.width() * 0.4, ui.view.height() * 0.5);
        ui.moveTo(start);

        PaintSpy spy;
        ui.view.installEventFilter(&spy);
        const QSize fs = ui.view.fieldSize();
        for (int i = 1; i < 40; ++i)
            ui.moveTo(start + QPointF(i * 4, i * 2));
        ui.view.removeEventFilter(&spy);

        QVERIFY(!spy.rects.isEmpty());
        for (const QRect& rect : std::as_const(spy.rects)) {
            QVERIFY2(rect.width() <= fs.width() * 2 && rect.height() <= fs.height() * 2,
                     qPrintable(QStringLiteral("repaint rect %1x%2 is larger than the dragged piece")
                                    .arg(rect.width()).arg(rect.height())));
        }
        ui.controller->onRightClick(BoardLocation::board(7, 7));
    }

    // 駒をつまむと、選択・合法な移動先・つまんだマス・持ち上げた駒のマスだけを描き直す
    void pickRepaintsOnlyChangedSquares()
    {
        BoardUi ui(sfen(), false);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));
        QCoreApplication::processEvents();

        PaintSpy spy;
        ui.view.installEventFilter(&spy);
        ui.controller->onLeftClick(BoardLocation::board(7, 7));
        QCoreApplication::processEvents();
        ui.view.removeEventFilter(&spy);
        QVERIFY(ui.highlightCount() > 2);

        // 銀の選択・移動先4マス・つまんだマス・持ち上げた駒で、マス10個分に収まる
        QVERIFY(!spy.regionRects.isEmpty());
        QRegion repainted;
        for (const QRect& rect : std::as_const(spy.regionRects)) repainted += rect;
        qint64 area = 0;
        for (const QRect& rect : repainted) area += qint64(rect.width()) * rect.height();
        const QSize fs = ui.view.fieldSize();
        QVERIFY2(area < qint64(fs.width()) * fs.height() * 10,
                 qPrintable(QStringLiteral("repainted %1 px for %2 px squares")
                                .arg(area).arg(fs.width() * fs.height())));
        ui.controller->onLeftClick(BoardLocation::board(7, 7));
    }

    // 変わらない部分の画像を使い回しても、新しく作った盤面と同じ絵になる
    void staticLayerFollowsBoardChanges()
    {
        const BoardColors originalColors = BoardAppearance::instance().colors();
        const BoardVisuals originalVisuals = BoardAppearance::instance().visuals();
        BoardUi ui(sfen(), false);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));
        QVERIFY(sameAsNewBoard(ui.view));

        ui.view.setFlipMode(true);
        QVERIFY2(sameAsNewBoard(ui.view), "flip");

        ui.view.setSquareSize(ui.view.squareSize() + 7);
        ui.view.setFixedSize(ui.view.sizeHint());
        QVERIFY2(sameAsNewBoard(ui.view), "square size");

        BoardColors colors = originalColors;
        colors.background = QColor(40, 60, 90);
        colors.board = QColor(200, 150, 90);
        colors.stand = QColor(120, 80, 40);
        colors.grid = QColor(20, 20, 20);
        BoardAppearance::instance().setColors(colors);
        QVERIFY2(sameAsNewBoard(ui.view), "colors");

        BoardVisuals visuals = originalVisuals;
        visuals.woodGrain = !visuals.woodGrain;
        visuals.standWoodGrain = !visuals.standWoodGrain;
        BoardAppearance::instance().setVisuals(visuals);
        QVERIFY2(sameAsNewBoard(ui.view), "visuals");

        BoardAppearance::instance().setColors(originalColors);
        BoardAppearance::instance().setVisuals(originalVisuals);
    }

    void dragLeavesNoTrails_data()
    {
        QTest::addColumn<bool>("flipped");
        QTest::addColumn<QPoint>("from");
        QTest::newRow("board") << false << QPoint(7, 7);
        QTest::newRow("stand") << false << QPoint(10, 6);
        QTest::newRow("board-flipped") << true << QPoint(7, 7);
        QTest::newRow("stand-flipped") << true << QPoint(10, 6);
    }

    void dragLeavesNoTrails()
    {
        QFETCH(bool, flipped);
        QFETCH(QPoint, from);
        BoardUi ui(sfen(), flipped);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));

        ui.controller->onLeftClick(BoardCoordinates::locationFromSquare(from));
        QCoreApplication::processEvents();
        // 速さを変えながら盤・駒台・座標・対局者情報の上を動かす
        const QPointF center(ui.view.width() / 2.0, ui.view.height() / 2.0);
        const qreal radius = qMin(ui.view.width(), ui.view.height()) * 0.45;
        for (int i = 0; i < 300; ++i) {
            const qreal angle = i * (0.03 + 0.05 * (i % 7));
            ui.moveTo(center + QPointF(qCos(angle) * radius * (0.3 + 0.07 * (i % 11)),
                                       qSin(angle * 1.3) * radius));
        }
        QCOMPARE(stalePixels(ui), 0);
        ui.controller->onRightClick(BoardCoordinates::locationFromSquare(from));
    }

    // setBoard は同じ盤なら何もせず（盤を描き直さない）、別の盤を渡したときは全体を描き直す
    void setBoardRepaintsOnlyWhenNeeded()
    {
        BoardUi ui(sfen(), false);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));
        QCoreApplication::processEvents();

        PaintSpy spy;
        ui.view.installEventFilter(&spy);
        ui.view.setBoard(ui.gc.board());
        QCoreApplication::processEvents();
        QVERIFY(spy.rects.isEmpty());

        ShogiBoard other;
        other.setSfen(sfen());
        ui.view.setBoard(&other);
        QCoreApplication::processEvents();
        ui.view.removeEventFilter(&spy);
        QVERIFY(!spy.rects.isEmpty());
        QCOMPARE(spy.rects.last(), ui.view.rect());
        ui.view.setBoard(ui.gc.board());
    }

    // 局面を丸ごと替えたとき（棋譜をたどる・待った・読み込みなど）は、画面に出ている駒と違うマスだけを
    // 描き直し、それでも全体を描き直した画面と一致する
    void boardResetRepaintsOnlyChangedSquares()
    {
        BoardUi ui(sfen(), false);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));
        QCoreApplication::processEvents();
        // 7七の銀を6六へ上がった局面
        const QString after = QStringLiteral(
            "ln1g3nl/1r1s1kg2/p2ppp1pp/2p3p2/1p7/2PSP1P2/PP1P1P2P/2G1G2R1/LN2K2NL w B2Sb3p 42");

        PaintSpy spy;
        ui.view.installEventFilter(&spy);
        ui.gc.board()->setSfen(after);
        QCoreApplication::processEvents();
        ui.view.removeEventFilter(&spy);
        QRegion repainted;
        for (const QRect& rect : std::as_const(spy.regionRects)) repainted += rect;
        // 手番が替わる局面なので、対局者のカード（手番の印）は描き直してよい
        for (const bool black : {true, false}) {
            const QRect card = ui.view.chrome()->card(black ? Turn::Black : Turn::White)->geometry();
            repainted -= QRect(ui.view.chrome()->mapTo(&ui.view, card.topLeft()), card.size());
        }
        qint64 area = 0;
        for (const QRect& rect : repainted) area += qint64(rect.width()) * rect.height();
        const QSize fs = ui.view.fieldSize();
        QVERIFY(area > 0);
        QVERIFY2(area < qint64(fs.width()) * fs.height() * 4,
                 qPrintable(QStringLiteral("repainted %1 px for %2 px squares")
                                .arg(area).arg(fs.width() * fs.height())));
        QCOMPARE(stalePixels(ui), 0);

        // 戻す
        ui.gc.board()->setSfen(sfen());
        QCoreApplication::processEvents();
        QCOMPARE(stalePixels(ui), 0);

        // 全部の駒を駒箱へ戻した後でも、違うマスを描き直す
        PositionEditRules::clear(*ui.gc.board());
        QCoreApplication::processEvents();
        ui.gc.board()->setSfen(sfen());
        QCoreApplication::processEvents();
        QCOMPARE(stalePixels(ui), 0);

        // 駒を持ち上げている途中で局面が替わる
        ui.controller->onLeftClick(BoardLocation::board(7, 7));
        QCoreApplication::processEvents();
        ui.gc.board()->setSfen(after);
        QCoreApplication::processEvents();
        QCOMPARE(stalePixels(ui), 0);

        // 持駒が違う局面
        ui.gc.board()->setSfen(QStringLiteral(
            "ln1g3nl/1r1s1kg2/p2ppp1pp/2p3p2/1p7/2PSP1P2/PP1P1P2P/2G1G2R1/LN2K2NL b RB2S2Pb3pg 43"));
        QCoreApplication::processEvents();
        QCOMPARE(stalePixels(ui), 0);
    }

    // 着手や局面編集で盤・駒台・駒箱が変わったとき、変わった所だけを描き直しても
    // 全体を描き直した画面と一致する（ShogiBoard の変更通知だけで描き直せること）
    void boardChangesLeaveNoStalePixels()
    {
        BoardUi ui(sfen(), false);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));
        QCoreApplication::processEvents();

        // 対局の着手: 角打ち・歩の突き・歩で取る・歩打ち
        const QList<QPair<QPoint, QPoint>> game = {
            {QPoint(10, 6), QPoint(5, 5)}, {QPoint(8, 5), QPoint(8, 6)},
            {QPoint(8, 7), QPoint(8, 6)}, {QPoint(11, 9), QPoint(8, 5)},
        };
        for (const auto& [from, to] : game) {
            const BoardLocation f = BoardCoordinates::locationFromSquare(from);
            const BoardLocation t = BoardCoordinates::locationFromSquare(to);
            ui.controller->onLeftClick(f);
            QCoreApplication::processEvents();
            ui.controller->onLeftClick(t);
            const bool ok = clickMove(*ui.controller, ui.gc, f, t).has_value();
            QVERIFY(ok);
            ui.controller->onMoveApplied(f, t, ok);
            QCoreApplication::processEvents();
            QCOMPARE(stalePixels(ui), 0);
        }
        QCOMPARE(ui.gc.board()->pieceStandCount(Piece::BlackPawn), 1);
        QCOMPARE(ui.gc.board()->pieceStandCount(Piece::WhitePawn), 2);

        // 局面編集: 盤→駒台、駒台→相手の駒台、駒箱→盤、盤→駒箱、成りの切り替え
        ui.view.setPositionEditMode(true);
        ui.route.editing = true;
        QCoreApplication::processEvents();
        // 5五に打った角を駒箱へ入れてから、別のマスへ出す
        int bishopRank = 0;
        for (int rank = 1; rank <= 8 && bishopRank == 0; ++rank) {
            if (ui.gc.board()->pieceAt(BoardCoordinates::locationFromSquare(BoardConstants::kPieceBoxFile, rank)) == Piece::BlackBishop)
                bishopRank = rank;
        }
        QVERIFY(bishopRank > 0);
        const QPoint box(BoardConstants::kPieceBoxFile, bishopRank);
        const QList<QPair<QPoint, QPoint>> edits = {
            {QPoint(9, 7), QPoint(10, 1)}, {QPoint(10, 1), QPoint(11, 9)},
            {QPoint(5, 5), box}, {box, QPoint(5, 4)},
        };
        for (const auto& [from, to] : edits) {
            const BoardLocation f = BoardCoordinates::locationFromSquare(from);
            const BoardLocation t = BoardCoordinates::locationFromSquare(to);
            ui.view.startDrag(f);
            QVERIFY2(PositionEditRules::apply(*ui.gc.board(), f, t, ui.view.pieceBoxSide()),
                     qPrintable(QStringLiteral("edit %1,%2 -> %3,%4").arg(from.x()).arg(from.y())
                                    .arg(to.x()).arg(to.y())));
            ui.view.endDrag();
            QCoreApplication::processEvents();
            QCOMPARE(stalePixels(ui), 0);
        }
        PositionEditRules::cyclePiece(*ui.gc.board(), BoardSquare{7, 7});
        QCoreApplication::processEvents();
        QCOMPARE(stalePixels(ui), 0);
    }

    // 通信対局・P2P対局で送って確認を待つ手は、盤を変えずに指した後の表示にする。表示するとき・確認が届かない
    // ままやめたときは、変わった所だけを描き直して描き残しが無い。確認を受けて盤が動いたときは、もう指した後の駒を
    // 出しているので、盤のマスも駒台も描き直さない（通常の対局より多く描かない）
    void sentMoveRepaintsOnlyChangedSquares()
    {
        BoardUi ui(sfen(), false);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));
        settle();
        // 行き先は主画面の通信対局と同じく、クリックを手にして「送った」と盤の操作へ返す
        std::optional<UsiMove> sent;
        ui.route.onSubmit = [&ui, &sent](const BoardLocation& from, const BoardLocation& to) {
            sent = ui.controller->moveFromClick(from, to);
            if (sent) ui.controller->showSentMove(*sent);
        };
        const QString start = ui.gc.board()->toSfen();

        // 角打ち・歩の突き・歩で取る・歩打ち（送る → 確認を受けて盤に指す）
        const QList<QPair<QPoint, QPoint>> game = {
            {QPoint(10, 6), QPoint(5, 5)}, {QPoint(8, 5), QPoint(8, 6)},
            {QPoint(8, 7), QPoint(8, 6)}, {QPoint(11, 9), QPoint(8, 5)},
        };
        for (const auto& [from, to] : game) {
            const QString label = QStringLiteral("%1,%2 -> %3,%4").arg(from.x()).arg(from.y()).arg(to.x()).arg(to.y());
            const QString before = ui.gc.board()->toSfen();
            const BoardLocation f = BoardCoordinates::locationFromSquare(from);
            const BoardLocation t = BoardCoordinates::locationFromSquare(to);
            ui.controller->onLeftClick(f);
            settle();
            if (f.isOffBoard()) {
                // 駒打ちは、合法な移動先（空きマスのほとんど）のハイライトも消すので描き直す範囲が広い
                ui.controller->onLeftClick(t);
                settle();
                QVERIFY2(stalePixels(ui) == 0, qPrintable(label));
            } else {
                verifyPartialStep(ui.view, [&ui, target = t] { ui.controller->onLeftClick(target); },
                                  QStringLiteral("sent ") + label);
            }
            QVERIFY2(sent.has_value(), qPrintable(label));
            QVERIFY2(ui.view.hasPendingPosition(), qPrintable(label));
            QCOMPARE(ui.gc.board()->toSfen(), before);
            const QRegion confirmed =
                repaintedDuring(ui.view, [&ui, &sent] { QVERIFY(ui.gc.applyMove(*sent, {}).has_value()); });
            const BoardGeometry& geometry = ui.view.boardGeometry();
            QVERIFY2(!confirmed.intersects(geometry.board()), qPrintable(QStringLiteral("confirmed (board) ") + label));
            QVERIFY2(!confirmed.intersects(geometry.stand(Turn::Black)) && !confirmed.intersects(geometry.stand(Turn::White)),
                     qPrintable(QStringLiteral("confirmed (stands) ") + label));
            QVERIFY2(stalePixels(ui) == 0, qPrintable(QStringLiteral("confirmed ") + label));
            QVERIFY2(!ui.view.hasPendingPosition(), qPrintable(label));
            QVERIFY(ui.gc.board()->toSfen() != before);
        }
        QVERIFY(ui.gc.board()->toSfen() != start);

        // 確認が届かないままやめる（終局・切断）: 駒が移動元へ戻る
        const QString before = ui.gc.board()->toSfen();
        ui.controller->onLeftClick(BoardLocation::board(7, 7));
        settle();
        verifyPartialStep(ui.view, [&ui] { ui.controller->onLeftClick(BoardLocation::board(6, 6)); }, QStringLiteral("sent 7,7 -> 6,6"));
        QVERIFY(ui.view.hasPendingPosition());
        verifyPartialStep(ui.view, [&ui] { ui.controller->cancelPendingClick(); }, QStringLiteral("cancelled"));
        QVERIFY(!ui.view.hasPendingPosition());
        QCOMPARE(ui.gc.board()->toSfen(), before);
    }

    // 盤を回転して戻したとき・拡大して縮小し戻したときは、盤面の変わらない部分の画像を
    // 作り直さずに使い回す。使い回した画像でも、新しく作った盤と同じ絵になる
    void staticLayerReusedWhenSwitchingBack()
    {
        BoardUi ui(sfen(), false);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));
        settle();
        const auto repaintAndKey = [&ui] {
            ui.view.repaint();
            return ui.view.m_staticLayer.cacheKey();
        };
        const qint64 normal = repaintAndKey();
        QVERIFY(normal != 0);

        ui.view.setFlipMode(true);
        const qint64 flipped = repaintAndKey();
        QVERIFY(flipped != normal);
        QVERIFY(sameAsNewBoard(ui.view));
        ui.view.setFlipMode(false);
        QCOMPARE(repaintAndKey(), normal);
        QVERIFY(sameAsNewBoard(ui.view));
        ui.view.setFlipMode(true);
        QCOMPARE(repaintAndKey(), flipped);
        QVERIFY(sameAsNewBoard(ui.view));
        ui.view.setFlipMode(false);
        QCOMPARE(repaintAndKey(), normal);

        const int square = ui.view.squareSize();
        ui.view.setSquareSize(square + 4);
        ui.view.setFixedSize(ui.view.sizeHint());
        settle();
        const qint64 enlarged = repaintAndKey();
        QVERIFY(enlarged != normal);
        QVERIFY(sameAsNewBoard(ui.view));
        ui.view.setSquareSize(square);
        ui.view.setFixedSize(ui.view.sizeHint());
        settle();
        QCOMPARE(repaintAndKey(), normal);
        QVERIFY(sameAsNewBoard(ui.view));
        QCOMPARE(stalePixels(ui), 0);

        // 配色が変わったときは、どちらの画像も使わずに作り直す
        BoardColors colors = BoardAppearance::instance().colors();
        const BoardColors original = colors;
        colors.board = QColor(200, 160, 100);
        BoardAppearance::instance().setColors(colors);
        const qint64 recolored = repaintAndKey();
        QVERIFY(recolored != normal && recolored != flipped && recolored != enlarged);
        QVERIFY(sameAsNewBoard(ui.view));
        BoardAppearance::instance().setColors(original);
        settle();
    }

    // 読み筋ウィンドウ（対局中・検討中・棋譜解析・詰将棋生成で共通）で手を進め・戻しても、
    // 盤は変わった所（駒・持駒・直前の指し手の強調・手番の表示）だけを描き直す
    void pvBoardWindowRepaintsOnlyChangedSquares()
    {
        const QStringList positions = positionsAfterPvMoves();
        QCOMPARE(positions.size(), 5);
        PvBoardDialog dialog(PvText::play(validSfen(), pvMoves()));
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* view = dialog.findChild<ShogiView*>();
        auto* viewer = dialog.findChild<BoardViewerWidget*>();
        QVERIFY(view != nullptr && viewer != nullptr);
        settle();

        int ply = 0;
        const QList<QPair<const char*, int>> steps = {
            {"goForward", 1}, {"goForward", 2}, {"goForward", 3}, {"goForward", 4},
            {"goBack", 3}, {"goFirst", 0}, {"goLast", 4},
        };
        for (const auto& step : steps) {
            const char* slot = step.first;  // ラムダで捕捉するため（構造化束縛の捕捉は C++20）
            verifyPartialStep(*view, [&] { QVERIFY(QMetaObject::invokeMethod(viewer, slot)); },
                              QStringLiteral("%1 from ply %2").arg(QLatin1String(slot)).arg(ply));
            if (QTest::currentTestFailed()) return;
            ply = step.second;
            QCOMPARE(view->board()->position().boardSfen(), positions.at(ply).section(QLatin1Char(' '), 0, 0));
        }
    }

    // 局面集ビューアで局面を進め・戻しても、盤は変わった所だけを描き直す
    void sfenCollectionRepaintsOnlyChangedSquares()
    {
        const QStringList positions = positionsAfterPvMoves();
        QCOMPARE(positions.size(), 5);
        // 読めない局面があると、局面集ビューアがエラーを出して止まる
        for (const QString& position : positions)
            QVERIFY2(SfenValidator::validate(position).valid, qPrintable(position));
        QTemporaryDir dir;
        QFile file(dir.filePath(QStringLiteral("positions.sfen")));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        file.write(positions.join(QLatin1Char('\n')).toUtf8());
        file.close();
        // 最近使ったファイルから開く（ファイルを選ぶ画面を出さずに読み込む）
        GameSettings::sfenCollectionRecentFiles.set({file.fileName()});
        SfenCollectionDialog dialog;
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* view = dialog.findChild<ShogiView*>();
        auto* viewer = dialog.findChild<BoardViewerWidget*>();
        auto* menu = dialog.findChild<QMenu*>(QStringLiteral("sfenCollectionRecentMenu"));
        QVERIFY(view != nullptr && viewer != nullptr && menu != nullptr && !menu->actions().isEmpty());
        menu->actions().constFirst()->trigger();
        QTRY_COMPARE(view->board()->position().boardSfen(), positions.at(0).section(QLatin1Char(' '), 0, 0));
        settle();
        QCOMPARE(stalePixels(*view), 0);

        int index = 0;
        const QList<QPair<const char*, int>> steps = {
            {"goForward", 1}, {"goForward", 2}, {"goForward", 3}, {"goForward", 4},
            {"goBack", 3}, {"goFirst", 0}, {"goLast", 4},
        };
        for (const auto& step : steps) {
            const char* slot = step.first;  // ラムダで捕捉するため（構造化束縛の捕捉は C++20）
            verifyPartialStep(*view, [&] { QVERIFY(QMetaObject::invokeMethod(viewer, slot)); },
                              QStringLiteral("%1 from %2").arg(QLatin1String(slot)).arg(index));
            if (QTest::currentTestFailed()) return;
            index = step.second;
            QCOMPARE(view->board()->position().boardSfen(), positions.at(index).section(QLatin1Char(' '), 0, 0));
        }
        GameSettings::sfenCollectionRecentFiles.set({});
    }

    // 矢印（検討の候補手・対局のエンジンの読み・定跡手）が替わるとき、盤は消える矢印と新しい矢印の周りだけを
    // 描き直す（前後の矢印をまとめて1つの矩形で囲むと、候補手が1つ替わるだけで盤の半分を描き直す）
    void arrowChangeRepaintsOnlyChangedArrows()
    {
        BoardUi ui(sfen(), false);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));
        settle();
        using Arrow = ShogiViewHighlighting::Arrow;
        const auto arrow = [](int fromFile, int fromRank, int toFile, int toRank, int priority) {
            Arrow result;
            result.fromFile = fromFile;
            result.fromRank = fromRank;
            result.toFile = toFile;
            result.toRank = toRank;
            result.priority = priority;
            return result;
        };
        const auto areaOf = [](const QRegion& region) {
            qint64 total = 0;
            for (const QRect& rect : region) total += qint64(rect.width()) * rect.height();
            return total;
        };
        const BoardGeometry& geometry = ui.view.boardGeometry();
        ShogiViewHighlighting* highlighting = ui.view.highlighting();
        const Arrow left = arrow(9, 7, 9, 6, 1);     // 盤の左端
        const Arrow right = arrow(1, 7, 1, 6, 2);    // 盤の右端
        const Arrow middle = arrow(5, 9, 5, 5, 3);   // 中央の筋
        highlighting->setArrows({left, right, middle});
        settle();
        QCOMPARE(stalePixels(ui.view), 0);

        // 3本目だけが別の手に替わる: 1本目・2本目の周りは描き直さない
        QRegion repainted = repaintedDuring(ui.view, [&] { highlighting->setArrows({left, right, arrow(5, 9, 4, 8, 3)}); });
        QVERIFY(!repainted.isEmpty());
        for (const QRect& kept : {geometry.square(9, 7), geometry.square(9, 6), geometry.square(1, 7), geometry.square(1, 6)})
            QVERIFY2(!repainted.intersects(kept), "an unchanged arrow was repainted");
        QVERIFY2(repainted.contains(geometry.square(5, 5).center()), "the removed arrow was not repainted");
        QVERIFY2(repainted.contains(geometry.square(4, 8).center()), "the new arrow was not repainted");
        QCOMPARE(stalePixels(ui.view), 0);

        // 同じ矢印を渡しても描き直さない
        repainted = repaintedDuring(ui.view, [&] { highlighting->setArrows({left, right, arrow(5, 9, 4, 8, 3)}); });
        QVERIFY(repainted.isEmpty());

        // 斜めの長い矢印は、線に沿った範囲だけを描き直す（始点と終点を囲む矩形の半分未満）
        highlighting->setArrows({});
        settle();
        const Arrow diagonal = arrow(8, 8, 3, 3, 1);
        repainted = repaintedDuring(ui.view, [&] { highlighting->setArrows({diagonal}); });
        const QRect bounds = geometry.square(8, 8) | geometry.square(3, 3);
        QVERIFY2(areaOf(repainted) * 2 < qint64(bounds.width()) * bounds.height(),
                 qPrintable(QStringLiteral("repainted %1 of bounds %2x%3").arg(areaOf(repainted)).arg(bounds.width()).arg(bounds.height())));
        QCOMPARE(stalePixels(ui.view), 0);
        repainted = repaintedDuring(ui.view, [&] { highlighting->setArrows({}); });
        QVERIFY(!repainted.isEmpty());
        QCOMPARE(stalePixels(ui.view), 0);

        // 1本から2本になると、順位の数字が元の矢印にも付く（元の矢印も描き直す）。逆も同じ
        highlighting->setArrows({left});
        settle();
        const QPoint leftLabel = (geometry.square(9, 7).center() + geometry.square(9, 6).center()) / 2;
        repainted = repaintedDuring(ui.view, [&] { highlighting->setArrows({left, right}); });
        QVERIFY2(repainted.contains(leftLabel), "the first arrow did not get its number");
        QCOMPARE(stalePixels(ui.view), 0);
        repainted = repaintedDuring(ui.view, [&] { highlighting->setArrows({left}); });
        QVERIFY2(repainted.contains(leftLabel), "the first arrow kept its number");
        QCOMPARE(stalePixels(ui.view), 0);

        // 重なる矢印の順が入れ替わる・同じ矢印が2本あるときも、描き残しが無い
        const Arrow crossing = arrow(9, 6, 1, 6, 2);
        highlighting->setArrows({left, crossing, right});
        settle();
        QCOMPARE(stalePixels(ui.view), 0);
        highlighting->setArrows({crossing, right, left});
        settle();
        QCOMPARE(stalePixels(ui.view), 0);
        highlighting->setArrows({left, left, crossing});
        settle();
        QCOMPARE(stalePixels(ui.view), 0);
        highlighting->setArrows({left, crossing});
        settle();
        QCOMPARE(stalePixels(ui.view), 0);
        // 駒打ちの矢印（駒台から）
        Arrow drop = arrow(0, 0, 5, 5, 1);
        drop.dropPiece = Piece::BlackBishop;
        highlighting->setArrows({drop, crossing});
        settle();
        QCOMPARE(stalePixels(ui.view), 0);
        highlighting->setArrows({});
        settle();
        QCOMPARE(stalePixels(ui.view), 0);
    }

    // 読み筋ウィンドウ・局面集ビューアは、開いたときから盤に合った大きさで、盤を全体では1回だけ描く
    // （表示の前は部品の配置が決まっておらず、外れた大きさで1度描いてから合わせ直していた）
    void boardWindowsOpenAtTheirFinalSize_data()
    {
        QTest::addColumn<bool>("pv");
        QTest::newRow("pv") << true;
        QTest::newRow("sfen") << false;
    }

    void boardWindowsOpenAtTheirFinalSize()
    {
        QFETCH(bool, pv);
        // テストの小さい画面（offscreen は 800x800）でも盤全体が入るマスの大きさにする
        constexpr int kSmallSquare = 30;
        const int savedSquare = GameSettings::sfenCollectionSquareSize();
        std::unique_ptr<QDialog> dialog;
        if (pv) {
            auto pvDialog = std::make_unique<PvBoardDialog>(PvText::play(validSfen(), pvMoves()));
            pvDialog->setSquareSize(kSmallSquare);
            dialog = std::move(pvDialog);
        } else {
            GameSettings::sfenCollectionSquareSize.set(kSmallSquare);
            dialog = std::make_unique<SfenCollectionDialog>();
        }
        auto* view = dialog->findChild<ShogiView*>();
        auto* viewer = dialog->findChild<BoardViewerWidget*>();
        QVERIFY(view != nullptr && viewer != nullptr);
        // 盤とウィンドウが描かれたときの大きさを記録する
        struct SizeSpy : QObject {
            QList<QSize> sizes;
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Paint) sizes.append(static_cast<QWidget*>(watched)->window()->size());
                return QObject::eventFilter(watched, event);
            }
        } spy;
        view->installEventFilter(&spy);
        dialog->show();
        QVERIFY(QTest::qWaitForWindowExposed(dialog.get()));
        QTest::qWait(100);
        view->removeEventFilter(&spy);
        QVERIFY(!spy.sizes.isEmpty());
        // 描いたときのウィンドウは、どれも落ち着いた後の大きさ
        for (const QSize& size : std::as_const(spy.sizes)) QCOMPARE(size, dialog->size());
        // 盤はスクロール領域に収まっている（スクロールバーは出ない）
        QCOMPARE(view->size(), view->sizeHint());
        auto* scroll = dialog->findChild<QScrollArea*>(QStringLiteral("boardScrollArea"));
        QVERIFY(scroll);
        QVERIFY(!scroll->horizontalScrollBar()->isVisible() && !scroll->verticalScrollBar()->isVisible());
        QVERIFY(view->updatesEnabled());

        // 拡大: ウィンドウを先に広げてから盤を合わせるので、盤を全体で描くのは1回だけ
        PaintSpy zoom;
        view->installEventFilter(&zoom);
        viewer->enlargeBoard();
        QTRY_COMPARE(view->size(), view->sizeHint());
        settle();
        QTest::qWait(50);
        view->removeEventFilter(&zoom);
        int fullPaints = 0;
        for (const QRect& rect : std::as_const(zoom.rects))
            if (rect == view->rect()) ++fullPaints;
        QCOMPARE(fullPaints, 1);
        QVERIFY(view->updatesEnabled());
        QVERIFY(!scroll->horizontalScrollBar()->isVisible() && !scroll->verticalScrollBar()->isVisible());
        QCOMPARE(stalePixels(*view), 0);
        // 縮小しても盤に合う
        viewer->reduceBoard();
        viewer->reduceBoard();
        QTRY_COMPARE(view->size(), view->sizeHint());
        settle();
        QVERIFY(view->updatesEnabled());
        QCOMPARE(stalePixels(*view), 0);
        dialog->reject();
        dialog.reset();
        GameSettings::sfenCollectionSquareSize.set(savedSquare);
    }

    // 対局画面の外観（将棋盤・駒台・対局者情報・背景の見本、駒、駒の大きさ・影・木目）を1つずつ変え、
    // 外観の変更直後、着手と時計・手番の更新、局面の差し替え、ドラッグで、変わった所だけを
    // 描き直した画面が全体を描き直した画面と一致することを、通常と反転の向きで確かめる。
    // 盤を使い回すので、ほかのテストの盤と画面の上で重ならないよう最後に置く。
    void appearanceVariantsLeaveNoStalePixels_data()
    {
        QTest::addColumn<bool>("flipped");
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("index");
        static const char* const kComponentTags[] = {"board", "stand", "information", "background"};
        const QStringList styles = PieceStyleCatalog::ids();
        for (const bool flipped : {false, true}) {
            const char* suffix = flipped ? "-flipped" : "";
            for (int kind = 0; kind < kComponentKinds; ++kind) {
                const auto component = static_cast<BoardAppearanceCatalog::Component>(kind);
                const auto count = BoardAppearanceCatalog::samples(component).size();
                for (int index = 0; index < count; ++index)
                    QTest::addRow("%s-%02d%s", kComponentTags[kind], index, suffix) << flipped << kind << index;
            }
            for (int index = 0; index < styles.size(); ++index)
                QTest::addRow("piece-%s%s", qPrintable(styles.at(index)), suffix) << flipped << kPieceKind << index;
            for (int index = 0; index < kVisualsCount; ++index) {
                const BoardVisuals visuals = visualsVariant(BoardVisuals(), index);
                QTest::addRow("scale%d-%s-%s%s", visuals.pieceScale, visuals.pieceShadow ? "shadow" : "noshadow",
                              visuals.woodGrain ? "grain" : "nograin", suffix)
                    << flipped << kVisualsKind << index;
            }
        }
    }

    void appearanceVariantsLeaveNoStalePixels()
    {
        QFETCH(bool, flipped);
        QFETCH(int, kind);
        QFETCH(int, index);
        BoardUi& ui = appearanceBoard(flipped);
        QVERIFY(QTest::qWaitForWindowExposed(&ui.view));

        // 前の行で動かした局面から始めても同じになるよう、局面と表示を戻してから外観を変える
        ui.gc.board()->setSfen(sfen());
        ui.controller->showMoveHighlights(BoardLocation::board(3, 3), BoardLocation::board(3, 4));
        ui.view.chrome()->card(Turn::Black)->setClockText(QStringLiteral("00:08:31"));
        ui.view.chrome()->card(Turn::White)->setClockText(QStringLiteral("00:07:12"));
        applyAppearance(kind, index);
        settle();
        QCOMPARE(stalePixels(ui), 0);
        // 使い回す画像（盤面の変わらない部分・駒）が古いままだと、全体を描き直しても同じ誤りが
        // 出るので、新しく作った盤とも比べる
        QVERIFY(sameAsNewBoard(ui.view));

        // 着手（角打ち・歩の突き・歩で取る・歩打ち）と、時計・手番・直前の指し手の表示の更新
        int ply = 41;
        const QList<QPair<QPoint, QPoint>> game = {
            {QPoint(10, 6), QPoint(5, 5)}, {QPoint(8, 5), QPoint(8, 6)},
            {QPoint(8, 7), QPoint(8, 6)}, {QPoint(11, 9), QPoint(8, 5)},
        };
        for (const auto& [from, to] : game) {
            const BoardLocation f = BoardCoordinates::locationFromSquare(from);
            const BoardLocation t = BoardCoordinates::locationFromSquare(to);
            ui.controller->onLeftClick(f);
            settle();
            ui.controller->onLeftClick(t);
            const bool ok = clickMove(*ui.controller, ui.gc, f, t).has_value();
            QVERIFY(ok);
            ++ply;
            ui.controller->onMoveApplied(f, t, ok);
            ui.controller->showMoveHighlights(f, t);
            const QString seconds = QStringLiteral("%1").arg(ply % 60, 2, 10, QLatin1Char('0'));
            ui.view.chrome()->card(Turn::Black)->setClockText(QStringLiteral("00:08:") + seconds);
            ui.view.chrome()->card(Turn::White)->setClockText(QStringLiteral("00:07:") + seconds);
            settle();
            QCOMPARE(stalePixels(ui), 0);
        }

        // 局面を丸ごと替える（棋譜をたどる・待ったと同じ経路）
        ui.gc.board()->setSfen(QStringLiteral(
            "ln1g3nl/1r1s1kg2/p2ppp1pp/2p3p2/1p7/2PSP1P2/PP1P1P2P/2G1G2R1/LN2K2NL w B2Sb3p 42"));
        settle();
        QCOMPARE(stalePixels(ui), 0);
        ui.gc.board()->setSfen(sfen());
        settle();
        QCOMPARE(stalePixels(ui), 0);

        // 盤・駒台・座標・対局者情報の上をドラッグしてから取り消す
        ui.controller->onLeftClick(BoardLocation::board(7, 7));
        settle();
        const QPointF center(ui.view.width() / 2.0, ui.view.height() / 2.0);
        const qreal radius = qMin(ui.view.width(), ui.view.height()) * 0.45;
        for (int i = 0; i < 40; ++i) {
            const qreal angle = i * (0.03 + 0.05 * (i % 7));
            ui.moveTo(center + QPointF(qCos(angle) * radius * (0.3 + 0.07 * (i % 11)),
                                       qSin(angle * 1.3) * radius));
        }
        settle();
        QCOMPARE(stalePixels(ui), 0);
        ui.controller->onRightClick(BoardLocation::board(7, 7));
        settle();
        QCOMPARE(stalePixels(ui), 0);
    }
};

QTEST_MAIN(TestBoardDragRepaint)
#include "tst_board_drag_repaint.moc"
