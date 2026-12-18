/// @file scaledboardpreviewwidget.cpp
/// @brief 領域サイズに合わせて盤面全体を自動縮小表示するプレビュー部品の実装

#include "scaledboardpreviewwidget.h"

#include "boardappearance.h"
#include "boardcoordinates.h"
#include "boardgeometry.h"
#include "boardrenderer.h"
#include "sfenutils.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSizePolicy>

#include <utility>

ScaledBoardPreviewWidget::ScaledBoardPreviewWidget(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("scaledBoardPreview"));
    setMinimumSize(140, 120);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged,
            this, &ScaledBoardPreviewWidget::refresh);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged,
            this, &ScaledBoardPreviewWidget::refresh);
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &ScaledBoardPreviewWidget::refresh);
}

ScaledBoardPreviewWidget::~ScaledBoardPreviewWidget() = default;

void ScaledBoardPreviewWidget::setPosition(const QString &sfen, const std::optional<UsiMove> &lastMove, Turn mover)
{
    if (sfen.isEmpty()) {
        clearPosition();
        return;
    }
    const auto parsed = SfenUtils::positionFromSfenLike(sfen);
    if (!parsed) {
        clearPosition();
        return;
    }
    setPosition(*parsed, lastMove, mover);
}

void ScaledBoardPreviewWidget::setPosition(const Position &position, const std::optional<UsiMove> &lastMove, Turn mover)
{
    m_position = position;
    m_lastMove = lastMove;
    m_lastMover = mover;
    m_hasPosition = true;
    m_dirty = true;
    update();
}

void ScaledBoardPreviewWidget::clearPosition()
{
    m_hasPosition = false;
    m_dirty = false;
    m_lastMove.reset();
    m_image = QImage();
    update();
}

const QImage &ScaledBoardPreviewWidget::image() const
{
    ensureRendered();
    return m_image;
}

void ScaledBoardPreviewWidget::ensureRendered() const
{
    // 初回描画中に ApplicationFonts::initialize() 等が FontChange を発火させた場合でも
    // 変更後の書体で確定した画像を返す（通常時は 1 回で終了する）。
    for (int pass = 0; m_dirty && pass < 2; ++pass) {
        renderImage();
    }
}

void ScaledBoardPreviewWidget::setRenderSquareSize(int squareSize)
{
    const int clamped = qMax(1, squareSize);
    if (m_renderSquareSize == clamped) return;
    m_renderSquareSize = clamped;
    if (m_hasPosition) {
        m_dirty = true;
        update();
    }
}

void ScaledBoardPreviewWidget::setOuterMargin(int margin)
{
    const int clamped = qMax(0, margin);
    if (m_outerMargin == clamped) return;
    m_outerMargin = clamped;
    update();
}

void ScaledBoardPreviewWidget::setShowClocks(bool show, const QString &blackClock, const QString &whiteClock)
{
    if (m_showClocks == show && m_blackClock == blackClock && m_whiteClock == whiteClock) return;
    m_showClocks = show;
    m_blackClock = blackClock;
    m_whiteClock = whiteClock;
    if (m_hasPosition) {
        m_dirty = true;
        update();
    }
}

void ScaledBoardPreviewWidget::setPieceIconProvider(std::function<QIcon(Piece, bool)> provider)
{
    m_pieceIconProvider = std::move(provider);
    if (m_hasPosition) {
        m_dirty = true;
        update();
    }
}

void ScaledBoardPreviewWidget::setFlipped(bool flipped)
{
    if (m_flipped == flipped) return;
    m_flipped = flipped;
    if (m_hasPosition) {
        m_dirty = true;
        update();
    }
}

void ScaledBoardPreviewWidget::toggleFlip()
{
    setFlipped(!m_flipped);
    emit flipToggled(m_flipped);
}

void ScaledBoardPreviewWidget::refresh()
{
    if (!m_hasPosition) return;
    m_dirty = true;
    update();
}

QSize ScaledBoardPreviewWidget::sizeHint() const
{
    return {300, 240};
}

void ScaledBoardPreviewWidget::renderImage() const
{
    m_dirty = false;
    if (!m_hasPosition) {
        m_image = QImage();
        return;
    }
    BoardGeometry::Params params;
    params.squareSize = m_renderSquareSize;
    params.flipped = m_flipped;
    params.font = font();

    BoardRenderState state;
    state.position = m_position;
    state.geometry = BoardGeometry(params);
    state.colors = BoardAppearance::instance().colors();
    m_backgroundColor = state.colors.background;
    state.visuals = BoardAppearance::instance().visuals();
    state.pieceStyle = BoardAppearance::instance().pieceStyle();
    state.baseFont = font();
    state.cards.enabled = true;
    state.cards.showClocks = m_showClocks;
    state.cards.showTurnBadge = true;
    state.cards.activeSide = m_position.sideToMove();
    state.cards.blackName = tr("先手");
    state.cards.whiteName = tr("後手");
    if (m_showClocks) {
        state.cards.blackClock = m_blackClock;
        state.cards.whiteClock = m_whiteClock;
    }
    state.pieceIconProvider = m_pieceIconProvider;

    if (m_lastMove) {
        if (!m_lastMove->isDrop()) {
            state.highlights.append({BoardHighlightLayer::LastMoveFrom,
                                     {BoardCoordinates::fromLocation(*m_lastMove, m_lastMover)}, 1.0});
        }
        state.highlights.append({BoardHighlightLayer::LastMoveTo,
                                 {BoardCoordinates::toLocation(*m_lastMove)}, 1.0});
    }
    m_image = BoardRenderer::renderToImage(state, m_staticLayer);
}

void ScaledBoardPreviewWidget::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event && event->type() == QEvent::FontChange) {
        refresh();
    }
}

void ScaledBoardPreviewWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    ensureRendered();

    QPainter painter(this);
    const QColor bg = (m_hasPosition && m_backgroundColor.isValid())
        ? m_backgroundColor
        : palette().color(QPalette::Window);
    painter.fillRect(rect(), bg);

    if (m_image.isNull()) return;

    const int margin2 = m_outerMargin * 2;
    const QSize avail = (size() - QSize(margin2, margin2)).expandedTo(QSize(1, 1));
    const QSize fitted = m_image.size().scaled(avail, Qt::KeepAspectRatio);
    const QRect target(QPoint((width() - fitted.width()) / 2, (height() - fitted.height()) / 2), fitted);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(target, m_image);
}

void ScaledBoardPreviewWidget::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_hasPosition) {
        emit doubleClicked();
        event->accept();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}
