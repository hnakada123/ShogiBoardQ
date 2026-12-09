/// @file scaledboardpreviewwidget.cpp
/// @brief 領域サイズに合わせて盤面全体を自動縮小表示するプレビュー部品の実装

#include "scaledboardpreviewwidget.h"

#include "apptheme.h"
#include "boardappearance.h"
#include "boardcoordinates.h"
#include "shogiboard.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"

#include <QMouseEvent>
#include <QPainter>
#include <QSizePolicy>

namespace {
/// オフスクリーン描画時の1マス幅（縮小描画時も駒文字・罫線が鮮明になる解像度）
constexpr int kRenderSquareSize = 56;
constexpr int kOuterMargin = 4;
} // namespace

ScaledBoardPreviewWidget::ScaledBoardPreviewWidget(QWidget *parent)
    : QWidget(parent)
    , m_board(new ShogiBoard(this))
    , m_view(new ShogiView(this))
{
    setObjectName(QStringLiteral("scaledBoardPreview"));
    setMinimumSize(140, 120);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    m_view->hide();
    m_view->setProperty(AppTheme::kFontScaleExcludedProperty, true);
    m_view->setSquareSize(kRenderSquareSize);
    m_view->setBoard(m_board);
    m_view->chrome()->setClockEnabled(false);
    m_view->chrome()->card(Turn::Black)->setName(tr("先手"));
    m_view->chrome()->card(Turn::White)->setName(tr("後手"));
    prefixInternalObjectNames();

    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged,
            this, &ScaledBoardPreviewWidget::onAppearanceChanged);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged,
            this, &ScaledBoardPreviewWidget::onAppearanceChanged);
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &ScaledBoardPreviewWidget::onAppearanceChanged);
}

ScaledBoardPreviewWidget::~ScaledBoardPreviewWidget() = default;

void ScaledBoardPreviewWidget::prefixInternalObjectNames()
{
    // MainWindow 内のメイン盤面（blackNameLabel 等）と objectName が衝突しないよう接頭辞を付ける
    m_view->setObjectName(QStringLiteral("scaledPreview_shogiView"));
    const QList<QObject *> children = m_view->findChildren<QObject *>();
    for (QObject *child : children) {
        const QString name = child->objectName();
        if (!name.isEmpty() && !name.startsWith(QLatin1String("qt_"))
            && !name.startsWith(QLatin1String("scaledPreview_"))) {
            child->setObjectName(QStringLiteral("scaledPreview_") + name);
        }
    }
}

void ScaledBoardPreviewWidget::setPosition(const QString &sfen, const std::optional<UsiMove> &lastMove, Turn mover)
{
    if (sfen.isEmpty()) {
        clearPosition();
        return;
    }
    m_board->setSfen(sfen);
    ShogiViewHighlighting *hl = m_view->highlighting();
    if (lastMove) {
        hl->setHighlights(BoardHighlightLayer::LastMoveFrom,
                          lastMove->isDrop() ? QList<QPoint>{}
                                             : QList<QPoint>{BoardCoordinates::fromSquare(*lastMove, mover)});
        hl->setHighlights(BoardHighlightLayer::LastMoveTo, {BoardCoordinates::toSquare(*lastMove)});
    } else {
        hl->setHighlights(BoardHighlightLayer::LastMoveFrom, {});
        hl->setHighlights(BoardHighlightLayer::LastMoveTo, {});
    }
    m_hasPosition = true;
    m_dirty = true;
    update();
}

void ScaledBoardPreviewWidget::clearPosition()
{
    m_hasPosition = false;
    m_dirty = false;
    m_image = QImage();
    update();
}

void ScaledBoardPreviewWidget::setFlipped(bool flipped)
{
    if (m_view->flipMode() == flipped) return;
    m_view->setFlipMode(flipped);
    if (m_hasPosition) {
        m_dirty = true;
        update();
    }
}

bool ScaledBoardPreviewWidget::isFlipped() const
{
    return m_view->flipMode();
}

void ScaledBoardPreviewWidget::toggleFlip()
{
    setFlipped(!isFlipped());
    emit flipToggled(isFlipped());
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
    const QSize targetSize = m_view->sizeHint();
    if (m_view->size() != targetSize) m_view->resize(targetSize);
    m_image = m_view->toImage();
}

void ScaledBoardPreviewWidget::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event)
    if (m_dirty) renderImage();

    QPainter painter(this);
    const QColor bg = m_hasPosition ? BoardAppearance::instance().colors().background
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
