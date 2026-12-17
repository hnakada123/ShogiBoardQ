/// @file scaledboardpreviewwidget.cpp
/// @brief 領域サイズに合わせて盤面全体を自動縮小表示するプレビュー部品の実装

#include "scaledboardpreviewwidget.h"

#include "boardappearance.h"
#include "boardcoordinates.h"
#include "boardgeometry.h"
#include "boardrenderer.h"
#include "sfenutils.h"

#include <QMouseEvent>
#include <QPainter>
#include <QSizePolicy>

namespace {
constexpr int kRenderSquareSize = 56;
constexpr int kOuterMargin = 4;
} // namespace

ScaledBoardPreviewWidget::ScaledBoardPreviewWidget(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("scaledBoardPreview"));
    setMinimumSize(140, 120);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged,
            this, &ScaledBoardPreviewWidget::onAppearanceChanged);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged,
            this, &ScaledBoardPreviewWidget::onAppearanceChanged);
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &ScaledBoardPreviewWidget::onAppearanceChanged);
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
    m_position = *parsed;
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

QSize ScaledBoardPreviewWidget::sizeHint() const
{
    return {300, 240};
}

void ScaledBoardPreviewWidget::onAppearanceChanged()
{
    if (!m_hasPosition) return;
    m_dirty = true;
    update();
}

void ScaledBoardPreviewWidget::renderImage()
{
    m_dirty = false;
    if (!m_hasPosition) {
        m_image = QImage();
        return;
    }
    BoardGeometry::Params params;
    params.squareSize = kRenderSquareSize;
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
    state.cards.showClocks = false;
    state.cards.showTurnBadge = true;
    state.cards.activeSide = m_position.sideToMove();
    state.cards.blackName = tr("先手");
    state.cards.whiteName = tr("後手");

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

void ScaledBoardPreviewWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    if (m_dirty) renderImage();

    QPainter painter(this);
    const QColor bg = (m_hasPosition && m_backgroundColor.isValid())
        ? m_backgroundColor
        : palette().color(QPalette::Window);
    painter.fillRect(rect(), bg);

    if (m_image.isNull()) return;

    const QSize avail = (size() - QSize(kOuterMargin * 2, kOuterMargin * 2)).expandedTo(QSize(1, 1));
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
