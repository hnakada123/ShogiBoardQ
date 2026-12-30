/// @file shogiview.cpp
/// @brief 将棋盤ビュー（盤・駒台・駒箱の入力とステートレス描画委譲）

#include "shogiview.h"

#include "boardappearance.h"
#include "boardcoordinates.h"
#include "logcategories.h"
#include "pieceimageprovider.h"
#include "shogiboard.h"
#include "shogiviewhighlighting.h"

#include <QCursor>
#include <QEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QSizePolicy>
#include <QWheelEvent>

#include <algorithm>

ShogiView::ShogiView(QWidget *parent)
    : QWidget(parent)
    , m_highlighting(new ShogiViewHighlighting(
          ShogiViewHighlighting::Host{
              [this]() { return m_board != nullptr; },
              [this]() -> const BoardGeometry& { return m_geometry; },
              [this](const BoardLocation& loc) { return locationRect(loc); },
              [this]() { update(); },
              [this](const QRect& r) { update(r); },
              [this](const QRegion& r) { update(r); },
          },
          this))
    , m_chrome(new BoardChromeWidget(this))
{
    m_boardColors = BoardAppearance::instance().colors();
    m_boardVisuals = BoardAppearance::instance().visuals();
    m_pieceStyle = BoardAppearance::instance().pieceStyle();
    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged,
            this, &ShogiView::refreshBoardColors);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged,
            this, &ShogiView::refreshBoardVisuals);
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &ShogiView::refreshPieceImages);

    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    rebuildGeometry(BoardSquareSize::kDefault, false);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    relayoutChrome();
}

// ─────────────────────────────────────────────────────────────────────────────
// ボード接続
// ─────────────────────────────────────────────────────────────────────────────

void ShogiView::setBoard(ShogiBoard* board)
{
    qCDebug(lcView) << "setBoard called, old:" << m_board << "new:" << board;
    if (m_board == board) return;

    if (m_board) {
        QObject::disconnect(m_board, nullptr, this, nullptr);
    }

    m_board = board;
    m_pendingPosition.reset();
    m_drag.reset();
    rebuildGeometry(squareSize(), flipMode());
    m_displayedPosition = board ? std::optional<Position>(board->position()) : std::nullopt;

    if (board) {
        connect(board, &ShogiBoard::dataChanged, this, &ShogiView::clearPendingPosition);
        connect(board, &ShogiBoard::standChanged, this, &ShogiView::clearPendingPosition);
        connect(board, &ShogiBoard::boardReset, this, &ShogiView::clearPendingPosition);
        connect(board, &ShogiBoard::turnChanged, this, &ShogiView::clearPendingPosition);
        connect(board, &ShogiBoard::dataChanged, this, &ShogiView::onBoardSquareChanged);
        connect(board, &ShogiBoard::standChanged, this, &ShogiView::onBoardStandChanged);
        connect(board, &ShogiBoard::boardReset, this, &ShogiView::onBoardReset);
        connect(board, &ShogiBoard::dataChanged, this, &ShogiView::positionChanged);
        connect(board, &ShogiBoard::boardReset, this, &ShogiView::positionChanged);
        connect(board, &ShogiBoard::turnChanged, m_chrome, &BoardChromeWidget::setActiveSide);
        m_chrome->setActiveSide(board->currentPlayer());
    }

    updateGeometry();
    relayoutChrome();
    update();
    emit positionChanged();
}

ShogiBoard* ShogiView::board() const
{
    return m_board;
}

// ─────────────────────────────────────────────────────────────────────────────
// サイズ・幾何
// ─────────────────────────────────────────────────────────────────────────────

QSize ShogiView::sizeHint() const
{
    if (!m_board) return QSize(100, 100);
    return m_geometry.viewSize();
}

QSize ShogiView::minimumSizeHint() const
{
    return sizeForSquareSize(BoardSquareSize::kMin);
}

QSize ShogiView::sizeForSquareSize(int squareSize) const
{
    BoardGeometry::Params params = m_geometry.params();
    params.squareSize = squareSize;
    return BoardGeometry(params).viewSize();
}

void ShogiView::rebuildGeometry(int squareSize, bool flipped)
{
    BoardGeometry::Params params;
    params.squareSize = squareSize;
    params.flipped = flipped;
    params.files = m_board ? m_board->files() : 9;
    params.ranks = m_board ? m_board->ranks() : 9;
    params.font = font();
    m_geometry = BoardGeometry(params);
    relayoutChrome();
}

void ShogiView::applyBoardScaleChange(int squareSize)
{
    rebuildGeometry(squareSize, flipMode());
    updateGeometry();
    update();
}

void ShogiView::zoomTo(int size)
{
    if (size < BoardSquareSize::kMin || size > BoardSquareSize::kMax || size == squareSize()) return;
    endDrag();
    applyBoardScaleChange(size);
    emit fieldSizeChanged(fieldSize());
}

void ShogiView::setSquareSize(int size)
{
    applyBoardScaleChange(std::clamp(size, BoardSquareSize::kMin, BoardSquareSize::kMax));
}

void ShogiView::enlargeBoard() { zoomTo(squareSize() + 1); }
void ShogiView::reduceBoard() { zoomTo(squareSize() - 1); }

void ShogiView::setPositionEditMode(bool positionEditMode)
{
    if (m_positionEditMode == positionEditMode) return;
    m_positionEditMode = positionEditMode;
    relayoutChrome();
    update();
}

void ShogiView::setFlipMode(bool newFlipMode)
{
    if (flipMode() == newFlipMode) return;
    rebuildGeometry(squareSize(), newFlipMode);
    update();
}

QIcon ShogiView::piece(Piece p) const
{
    return PieceImageProvider::instance().iconForStyle(p, m_pieceStyle, flipMode());
}

void ShogiView::refreshPieceImages()
{
    m_pieceStyle = BoardAppearance::instance().pieceStyle();
    update();
}

void ShogiView::refreshBoardVisuals()
{
    m_boardVisuals = BoardAppearance::instance().visuals();
    update();
}

void ShogiView::refreshBoardColors()
{
    m_boardColors = BoardAppearance::instance().colors();
    update();
}

void ShogiView::relayoutChrome()
{
    m_chrome->setGeometry(rect());
    m_chrome->setBoardGeometry(m_board ? std::optional<BoardGeometry>(m_geometry) : std::nullopt);
    relayoutPieceBoxSideSelector();
}

void ShogiView::setEditExitButtonVisible(bool visible)
{
    if (visible) relayoutChrome();
    m_chrome->setEditExitButtonVisible(visible);
}

QRect ShogiView::pieceBoxRect() const
{
    if (!m_positionEditMode || !m_board) return {};
    return m_geometry.pieceBox(m_chrome->cardHeight(), height());
}

QRect ShogiView::pieceBoxCellRect(int rank) const
{
    return BoardGeometry::pieceBoxCell(pieceBoxRect(), rank);
}

void ShogiView::setPieceBoxSide(Turn side)
{
    m_pieceBoxSide = side;
    if (m_drag && m_drag->from.isPieceBox()) {
        m_drag->piece = side == Turn::Black ? toBlack(m_drag->piece) : toWhite(m_drag->piece);
    }
    m_chrome->setPieceBoxSide(side);
    update();
}

void ShogiView::relayoutPieceBoxSideSelector()
{
    m_chrome->placePieceBoxSelector(BoardGeometry::pieceBoxSideSelector(pieceBoxRect()));
    m_chrome->setPieceBoxSide(m_pieceBoxSide);
}

// ─────────────────────────────────────────────────────────────────────────────
// 座標・矩形
// ─────────────────────────────────────────────────────────────────────────────

QRect ShogiView::locationRect(const BoardLocation& loc) const
{
    if (!m_board || !loc.isValid()) return {};
    return BoardRenderer::locationRect(m_geometry, loc, m_positionEditMode, m_chrome->cardHeight(), height());
}

QRect ShogiView::locationPaintRect(const BoardLocation& loc) const
{
    if (!m_board || !loc.isValid()) return {};
    return BoardRenderer::locationPaintRect(m_geometry, loc, m_boardVisuals,
                                            m_positionEditMode, m_chrome->cardHeight(), height());
}

BoardLocation ShogiView::locationAt(const QPoint& clickPosition) const
{
    if (!m_board) return BoardLocation::none();

    const QRect box = pieceBoxRect();
    if (box.contains(clickPosition)) {
        if (BoardGeometry::pieceBoxSideSelector(box).contains(clickPosition)) return BoardLocation::none();
        for (int rank = 1; rank <= 8; ++rank) {
            const Piece boxPiece = BoardCoordinates::pieceBoxPieceAt(rank);
            const bool matches = m_drag.has_value()
                ? boxPiece == toBlack(demote(m_drag->piece))
                : pieceBoxCellRect(rank).contains(clickPosition);
            if (matches) return BoardLocation::pieceBox(boxPiece);
        }
        return BoardLocation::none();
    }

    const QPoint square = m_geometry.squareAt(clickPosition);
    if (!square.isNull()) return BoardLocation::board(square.x(), square.y());

    for (const Turn side : {Turn::Black, Turn::White}) {
        if (!m_geometry.stand(side).contains(clickPosition)) continue;
        if (m_positionEditMode && m_drag.has_value()) {
            const Piece dragged = demote(m_drag->piece);
            if (dragged == Piece::None) return BoardLocation::none();
            return BoardLocation::stand(side, dragged);
        }
        for (const Piece p : BoardGeometry::standPieces(side)) {
            if (m_geometry.standCell(p).contains(clickPosition)) return BoardLocation::stand(side, p);
        }
    }
    return BoardLocation::none();
}

// ─────────────────────────────────────────────────────────────────────────────
// 入力・ドラッグ表示
// ─────────────────────────────────────────────────────────────────────────────

void ShogiView::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_drag.has_value() && event->button() == Qt::RightButton) {
        endDrag();
        emit rightClicked(locationAt(event->pos()));
        return;
    }

    const BoardLocation loc = locationAt(event->pos());
    if (!loc.isValid()) return;
    if (event->button() == Qt::LeftButton) {
        emit clicked(loc);
    } else if (event->button() == Qt::RightButton) {
        emit rightClicked(loc);
    }
}

void ShogiView::mouseMoveEvent(QMouseEvent* event)
{
    if (m_drag.has_value()) {
        const QRect before = BoardRenderer::draggingPieceRect(m_drag, fieldSize(), m_boardVisuals);
        m_drag->pos = event->pos();
        update(before);
        update(BoardRenderer::draggingPieceRect(m_drag, fieldSize(), m_boardVisuals));
    }
    QWidget::mouseMoveEvent(event);
}

void ShogiView::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);
    relayoutChrome();
}

void ShogiView::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) applyBoardScaleChange(squareSize());
}

void ShogiView::wheelEvent(QWheelEvent* e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        const int delta = e->angleDelta().y();
        if (delta > 0) enlargeBoard();
        else if (delta < 0) reduceBoard();
        e->accept();
        return;
    }
    QWidget::wheelEvent(e);
}

void ShogiView::startDrag(const BoardLocation& from)
{
    if (!m_board || !from.isValid()) return;
    if (from.isOffBoard() && !m_board->isPieceAvailable(from)) return;
    Piece dragged = m_board->pieceAt(from);
    if (from.isPieceBox() && m_pieceBoxSide == Turn::White) dragged = toWhite(dragged);
    if (dragged == Piece::None) return;

    m_drag = BoardDragOverlay{from, dragged, mapFromGlobal(QCursor::pos())};
    update(locationPaintRect(from));
    update(BoardRenderer::draggingPieceRect(m_drag, fieldSize(), m_boardVisuals));
}

void ShogiView::endDrag()
{
    if (!m_drag) return;
    const QRect lifted = BoardRenderer::draggingPieceRect(m_drag, fieldSize(), m_boardVisuals);
    const BoardLocation from = m_drag->from;
    m_drag.reset();
    update(lifted);
    update(locationPaintRect(from));
}

// ─────────────────────────────────────────────────────────────────────────────
// 局面差分による部分再描画
// ─────────────────────────────────────────────────────────────────────────────

const Position& ShogiView::shownPosition() const
{
    return m_pendingPosition ? *m_pendingPosition : m_board->position();
}

void ShogiView::onBoardSquareChanged(int file, int rank)
{
    if (!m_board) return;
    const Piece current = shownPosition().pieceAt(file, rank);
    if (!m_displayedPosition || m_displayedPosition->pieceAt(file, rank) != current) {
        update(locationPaintRect(BoardLocation::board(file, rank)));
        if (m_displayedPosition) m_displayedPosition->setPieceAt({file, rank}, current);
    }
    if (m_positionEditMode) update(pieceBoxRect());
}

void ShogiView::onBoardStandChanged(Piece pieceKey)
{
    if (!m_board) return;
    const QRect cell = standPieceRect(pieceKey);
    const int current = shownPosition().handCount(pieceKey);
    if (cell.isEmpty()) {
        update(m_geometry.stand(Turn::Black));
        update(m_geometry.stand(Turn::White));
        m_displayedPosition = shownPosition();
    } else if (!m_displayedPosition || m_displayedPosition->handCount(pieceKey) != current) {
        update(cell);
        if (m_displayedPosition) m_displayedPosition->setHandCount(pieceKey, current);
    }
    if (m_positionEditMode) update(pieceBoxRect());
}

void ShogiView::onBoardReset()
{
    if (!m_board) return;
    m_chrome->setActiveSide(m_board->currentPlayer());
    diffAndUpdatePosition();
    if (m_positionEditMode) update(pieceBoxRect());
}

void ShogiView::diffAndUpdatePosition()
{
    if (!m_board) return;
    const Position& current = shownPosition();
    if (!m_displayedPosition) {
        m_displayedPosition = current;
        update();
        return;
    }
    const int files = m_board->files();
    const int ranks = m_board->ranks();
    for (int rank = 1; rank <= ranks; ++rank) {
        for (int file = 1; file <= files; ++file) {
            if (m_displayedPosition->pieceAt(file, rank) != current.pieceAt(file, rank)) {
                update(locationPaintRect(BoardLocation::board(file, rank)));
            }
        }
    }
    for (const Turn side : {Turn::Black, Turn::White}) {
        for (const Piece pieceKey : BoardGeometry::standPieces(side)) {
            if (m_displayedPosition->handCount(pieceKey) != current.handCount(pieceKey)) {
                update(standPieceRect(pieceKey));
            }
        }
    }
    m_displayedPosition = current;
}

void ShogiView::showPendingPosition(const Position& position)
{
    if (!m_board) return;
    m_pendingPosition = position;
    m_chrome->setActiveSide(position.sideToMove());
    diffAndUpdatePosition();
}

void ShogiView::clearPendingPosition()
{
    if (!m_pendingPosition) return;
    m_pendingPosition.reset();
    if (!m_board) return;
    m_chrome->setActiveSide(m_board->currentPlayer());
    diffAndUpdatePosition();
}

// ─────────────────────────────────────────────────────────────────────────────
// ステートレス描画委譲
// ─────────────────────────────────────────────────────────────────────────────

BoardRenderState ShogiView::buildRenderState(bool includeCards) const
{
    BoardRenderState state;
    state.position = shownPosition();
    state.geometry = m_geometry;
    state.colors = m_boardColors;
    state.visuals = m_boardVisuals;
    state.pieceStyle = m_pieceStyle;
    state.targetSize = size().isEmpty() ? m_geometry.viewSize() : size();
    state.positionEditMode = m_positionEditMode;
    state.pieceBoxSide = m_pieceBoxSide;
    state.cardHeight = m_chrome->cardHeight();
    state.drag = m_drag;
    state.baseFont = font();

    state.highlights.reserve(ShogiViewHighlighting::kLayerCount);
    const qreal glow = m_highlighting->hintGlow();
    for (int i = 0; i < ShogiViewHighlighting::kLayerCount; ++i) {
        const auto layer = static_cast<BoardHighlightLayer>(i);
        const auto& locs = m_highlighting->highlights(layer);
        if (!locs.isEmpty()) state.highlights.append({layer, locs, glow});
    }
    state.arrows = m_highlighting->arrows();

    if (includeCards) {
        state.cards.enabled = true;
        state.cards.showClocks = m_chrome->isClockEnabled();
        state.cards.showTurnBadge = m_chrome->isTurnHighlightActive();
        state.cards.activeSide = m_chrome->activeSide();
        state.cards.blackName = m_chrome->card(Turn::Black)->baseName();
        state.cards.whiteName = m_chrome->card(Turn::White)->baseName();
        state.cards.blackClock = m_chrome->card(Turn::Black)->clockLabel()->text();
        state.cards.whiteClock = m_chrome->card(Turn::White)->clockLabel()->text();
    }
    return state;
}

QImage ShogiView::toImage(qreal scale)
{
    if (!m_board) return {};
    return BoardRenderer::renderToImage(buildRenderState(true), m_staticLayer, nullptr, scale);
}

void ShogiView::paintEvent(QPaintEvent* event)
{
    if (!m_board) {
        QPainter(this).fillRect(event->rect(), palette().color(QPalette::Window));
        return;
    }
    QPainter painter(this);
    BoardRenderer::paint(painter, buildRenderState(false), event->region(), m_staticLayer);
}
