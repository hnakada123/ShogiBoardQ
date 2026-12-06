/// @file tsumepositionpreview.cpp
/// @brief 詰将棋問題一覧の初期局面の小さな表示の実装

#include "tsumepositionpreview.h"

#include "sfenutils.h"

#include "boardappearance.h"
#include "pieceimageprovider.h"
#include "piecepainter.h"

#include <QEvent>
#include <QFontMetrics>
#include <QPainter>

TsumePositionPreview::TsumePositionPreview(const QString& sfen, QWidget* parent,
                                           BoardStaticLayer::SharedCache* sharedCache)
    : QWidget(parent)
    , m_position(SfenUtils::positionFromSfenLike(sfen).value_or(Position{}))
    , m_sharedCache(sharedCache)
{
    rebuildGeometry();
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    setAttribute(Qt::WA_TransparentForMouseEvents);
    // 共有キャッシュ利用時は親ダイアログが外観変更を一括通知するため、カードごとの 3 重接続を省く
    if (!m_sharedCache) {
        connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
                this, &TsumePositionPreview::appearanceChanged);
        connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged,
                this, &TsumePositionPreview::appearanceChanged);
        connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged,
                this, &TsumePositionPreview::appearanceChanged);
    }
}

void TsumePositionPreview::setSfen(const QString& sfen)
{
    m_position = SfenUtils::positionFromSfenLike(sfen).value_or(Position{});
    rebuildGeometry();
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

void TsumePositionPreview::appearanceChanged()
{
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

    // 盤・駒台は盤と同じ配色と木目。周りは盤の背景色で塗らず、カードの地のままにする
    BoardColors colors = BoardAppearance::instance().colors();
    colors.background = Qt::transparent;
    const BoardVisuals visuals = BoardAppearance::instance().visuals();
    m_staticLayer.draw(painter, view, m_geometry, colors, visuals, m_sharedCache);

    const bool flipped = m_geometry.flipped();
    for (int rank = 1; rank <= Position::kRanks; ++rank) {
        for (int file = 1; file <= Position::kFiles; ++file) {
            const Piece piece = m_position.pieceAt(file, rank);
            if (piece != Piece::None)
                PiecePainter::draw(painter, PieceImageProvider::instance().icon(piece, flipped),
                                   m_geometry.square(file, rank), visuals);
        }
    }
    for (const Turn side : {Turn::Black, Turn::White}) drawHand(painter, side, colors, visuals);

    // 筋・段の文字（盤と同じ帯・同じ描き方）
    BoardStaticLayer::drawCoordinates(painter, m_geometry, colors.grid);
}

void TsumePositionPreview::drawHand(QPainter& painter, Turn side, const BoardColors& colors, const BoardVisuals& visuals)
{
    const QRect stand = m_geometry.stand(side);
    const QSize field = m_geometry.fieldSize();
    QFont font = painter.font();
    font.setPixelSize(qRound(field.width() * 0.58));
    font.setBold(true);
    painter.setFont(font);
    painter.setPen(colors.grid);
    int row = 0;
    for (const Piece piece : BoardGeometry::standPieces(side)) {
        const int count = m_position.handCount(piece);
        if (count <= 0) continue;
        const QRect line(stand.left(), stand.top() + row * field.height(), stand.width(), field.height());
        const QRect pieceRect(line.left(), line.top(), field.width(), field.height());
        PiecePainter::draw(painter, PieceImageProvider::instance().icon(piece, m_geometry.flipped()),
                           pieceRect.adjusted(1, 1, -1, -1), visuals);
        painter.drawText(line.adjusted(field.width(), 0, -1, 0), Qt::AlignCenter, QString::number(count));
        ++row;
    }
    if (row == 0) painter.drawText(QRect(stand.topLeft(), QSize(stand.width(), field.height())), Qt::AlignCenter, tr("なし"));
}
