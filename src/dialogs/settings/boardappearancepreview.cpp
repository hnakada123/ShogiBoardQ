#include "boardappearancepreview.h"

#include "boardappearance.h"
#include "boardgeometry.h"
#include "boardrenderer.h"
#include "sfenutils.h"

#include <QPainter>

namespace {
constexpr int kPreviewSquareSize = 70;
} // namespace

BoardAppearancePreview::BoardAppearancePreview(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("appearancePreview"));
    setAccessibleName(tr("選択した組み合わせのプレビュー"));
    setMinimumSize(300, 280);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged, this, &BoardAppearancePreview::refresh);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged, this, &BoardAppearancePreview::refresh);
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged, this, &BoardAppearancePreview::refresh);
    setPosition(0);
}

QSize BoardAppearancePreview::sizeHint() const
{
    return {720, 560};
}

void BoardAppearancePreview::setPieceIconProvider(std::function<QIcon(Piece, bool)> provider)
{
    m_pieceIconProvider = std::move(provider);
    refresh();
}

void BoardAppearancePreview::setPosition(int index)
{
    const QString sfen = (index == 0)
        ? SfenUtils::hirateSfen()
        : QStringLiteral("4k4/9/3+r+b+s+n+l+p/9/9/9/+P+L+N+S+B+R3/9/4K4 b 2GSNL8P2gsnl8p 1");
    m_position = SfenUtils::positionFromSfenLike(sfen).value_or(Position{});
    refresh();
}

void BoardAppearancePreview::setFlipped(bool flipped)
{
    if (m_flipped == flipped) return;
    m_flipped = flipped;
    refresh();
}

void BoardAppearancePreview::refresh()
{
    BoardGeometry::Params params;
    params.squareSize = kPreviewSquareSize;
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
    state.cards.showClocks = true;
    state.cards.showTurnBadge = true;
    state.cards.activeSide = m_position.sideToMove();
    state.cards.blackName = tr("先手");
    state.cards.whiteName = tr("後手");
    state.cards.blackClock = QStringLiteral("09:58");
    state.cards.whiteClock = QStringLiteral("10:00");
    state.pieceIconProvider = m_pieceIconProvider;

    m_image = BoardRenderer::renderToImage(state, m_staticLayer);
    update();
}

void BoardAppearancePreview::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), m_backgroundColor.isValid() ? m_backgroundColor : BoardAppearance::instance().colors().background);
    if (m_image.isNull()) return;
    const QSize fitted = m_image.size().scaled(size() - QSize(16, 16), Qt::KeepAspectRatio);
    const QRect target(QPoint((width() - fitted.width()) / 2, (height() - fitted.height()) / 2), fitted);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.drawImage(target, m_image);
}
