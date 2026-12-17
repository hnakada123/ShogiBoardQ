/// @file tsumepositionpreview.cpp
/// @brief 詰将棋問題一覧の初期局面の小さな表示の実装

#include "tsumepositionpreview.h"

#include "sfenutils.h"

#include "boardappearance.h"
#include "boardrenderer.h"

#include <QEvent>
#include <QFontMetrics>
#include <QPainter>

TsumePositionPreview::TsumePositionPreview(const QString& sfen, QWidget* parent,
                                           BoardStaticLayer::SharedCache* sharedCache)
    : QWidget(parent)
    , m_position(SfenUtils::positionFromSfenLike(sfen).value_or(Position{}))
    , m_colors(BoardAppearance::instance().colors())
    , m_visuals(BoardAppearance::instance().visuals())
    , m_pieceStyle(BoardAppearance::instance().pieceStyle())
    , m_sharedCache(sharedCache)
{
    m_colors.background = Qt::transparent;
    rebuildGeometry();
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    // 共有キャッシュ利用時は親ダイアログが外観変更を一括通知するため、カードごとの 3 重接続を省く
    if (!m_sharedCache) {
        connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
                this, &TsumePositionPreview::refreshAppearance);
        connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged,
                this, &TsumePositionPreview::refreshAppearance);
        connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged,
                this, &TsumePositionPreview::refreshAppearance);
    }
}

void TsumePositionPreview::setSfen(const QString& sfen)
{
    m_position = SfenUtils::positionFromSfenLike(sfen).value_or(Position{});
    const bool flipped = m_position.sideToMove() == Turn::White;
    if (!m_geometryReady || flipped != m_lastFlipped) {
        rebuildGeometry();
    }
    update();
}

int TsumePositionPreview::headerHeight() const
{
    return qMax(kMinHeaderHeight, QFontMetrics(font()).height() + 4);
}

void TsumePositionPreview::rebuildGeometry()
{
    BoardGeometry::Params params;
    params.squareSize = kSquareSize;
    params.flipped = m_position.sideToMove() == Turn::White;   // 攻方を手前にする
    params.font = font();
    params.standColumns = kStandColumns;
    params.standRows = kStandRows;
    m_geometry = BoardGeometry(params);
    m_geometryReady = true;
    m_lastFlipped = params.flipped;
    setMinimumSize(sizeHint());
    updateGeometry();
}

QSize TsumePositionPreview::sizeHint() const
{
    return m_geometry.viewSize() + QSize(0, headerHeight());
}

void TsumePositionPreview::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event && event->type() == QEvent::FontChange) {
        rebuildGeometry();
        update();
    }
}

void TsumePositionPreview::refreshAppearance()
{
    m_colors = BoardAppearance::instance().colors();
    m_colors.background = Qt::transparent;
    m_visuals = BoardAppearance::instance().visuals();
    m_pieceStyle = BoardAppearance::instance().pieceStyle();
    update();
}

void TsumePositionPreview::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QSize view = m_geometry.viewSize();
    const int hdrHeight = headerHeight();
    painter.translate((width() - view.width()) / 2, 0);

    // 翻訳された役割名は駒台幅に収めず、筋番号と別の行で表示する（玉方の駒台は左、攻方は右）
    painter.setPen(palette().color(QPalette::Text));
    painter.drawText(QRect(2, 0, view.width() / 2 - 2, hdrHeight), Qt::AlignLeft | Qt::AlignVCenter, tr("玉方"));
    painter.drawText(QRect(view.width() / 2, 0, view.width() / 2 - 2, hdrHeight), Qt::AlignRight | Qt::AlignVCenter,
                     tr("攻方"));
    painter.translate(0, hdrHeight);

    // 盤・駒台・駒・持ち駒・座標の描画は BoardRenderer に委譲（カードの背景が透けるよう透明背景）
    BoardRenderState state;
    state.position = m_position;
    state.geometry = m_geometry;
    state.colors = m_colors;
    state.visuals = m_visuals;
    state.pieceStyle = m_pieceStyle;
    state.targetSize = view;
    state.baseFont = font();
    state.compactStand = true;
    state.emptyStandText = tr("なし");
    BoardRenderer::paint(painter, state, {}, m_staticLayer, m_sharedCache);
}
