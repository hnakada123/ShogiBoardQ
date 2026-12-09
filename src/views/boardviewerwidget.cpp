/// @file boardviewerwidget.cpp
/// @brief 盤と、拡大・縮小・回転・局面送りの操作をまとめた部品の実装

#include "boardviewerwidget.h"
#include "apptheme.h"
#include "shogiboard.h"
#include "shogiview.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QShowEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

namespace {
QPushButton* makeButton(const QString& text, const QString& toolTip, AppTheme::Role role, QWidget* parent)
{
    auto* button = new QPushButton(text, parent);
    button->setToolTip(toolTip);
    button->setAccessibleName(toolTip);
    AppTheme::setRole(button, role);
    button->setAutoDefault(false);
    return button;
}
} // namespace

BoardViewerWidget::BoardViewerWidget(Features features, ButtonLabels labels, ShogiBoard* externalBoard,
                                     QWidget* parent)
    : QWidget(parent)
    , m_features(features)
    , m_board(externalBoard ? externalBoard : new ShogiBoard(this))
    , m_view(new ShogiView(this))
{
    setObjectName(QStringLiteral("boardViewer"));
    // 盤上の文字・対局者名は ShogiView がマスの大きさに合わせて調整する（ダイアログの文字サイズの対象外）
    m_view->setProperty(AppTheme::kFontScaleExcludedProperty, true);
    m_view->chrome()->card(Turn::Black)->setName(tr("先手"));
    m_view->chrome()->card(Turn::White)->setName(tr("後手"));

    // 部品を何も持たない見本用は、盤とモデルだけを持つ。配置は呼び出し側が決め、
    // ShogiView::setBoard() で局面を渡して画像に描いて使う
    const bool bare = !(features & (ZoomToolbar | Navigation | ScrollArea));
    if (bare) return;

    m_view->setBoard(m_board);
    m_view->chrome()->setClockEnabled(false);
    // 拡大・縮小（ボタン・Ctrl+ホイール）で盤の大きさが変わったら、ウィンドウを盤に合わせる
    connect(m_view, &ShogiView::fieldSizeChanged, this, &BoardViewerWidget::onBoardZoomed);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    if (features & ZoomToolbar) buildToolbar(labels);
    if (features & ScrollArea) {
        m_scroll = new QScrollArea(this);
        m_scroll->setObjectName(QStringLiteral("boardScrollArea"));
        m_scroll->setFrameShape(QFrame::NoFrame);
        m_scroll->setAlignment(Qt::AlignCenter);
        m_scroll->setMinimumSize(300, 300);
        m_scroll->setWidget(m_view);
        layout->addWidget(m_scroll, 1);
    } else {
        layout->addWidget(m_view, 1, Qt::AlignHCenter);
    }
    if (features & Navigation) buildNavigation(labels);
}

void BoardViewerWidget::buildToolbar(ButtonLabels labels)
{
    m_toolbar = new QHBoxLayout;
    m_toolbar->setSpacing(4);
    const bool symbols = labels == ButtonLabels::Symbols;
    const AppTheme::Role role = AppTheme::Role::SecondaryAction;
    // 絵文字の ➖➕ はカラー絵文字フォントにしか無く、Qt 6.7（Linux 版の AppImage）では
    // 代替されずに ☒ で表示される。通常の日本語フォントにある全角の －＋ を使う。
    m_reduce = makeButton(symbols ? QStringLiteral("－") : tr("縮小"), tr("将棋盤を縮小する"), role, this);
    m_enlarge = makeButton(symbols ? QStringLiteral("＋") : tr("拡大"), tr("将棋盤を拡大する"), role, this);
    m_flip = makeButton(tr("盤面の回転"), tr("盤面を回転する"), role, this);
    connect(m_reduce, &QPushButton::clicked, this, &BoardViewerWidget::reduceBoard);
    connect(m_enlarge, &QPushButton::clicked, this, &BoardViewerWidget::enlargeBoard);
    connect(m_flip, &QPushButton::clicked, this, &BoardViewerWidget::toggleFlip);
    m_toolbar->addWidget(m_reduce);
    m_toolbar->addWidget(m_enlarge);
    m_toolbar->addWidget(m_flip);
    m_toolbar->addStretch();
    static_cast<QVBoxLayout*>(layout())->addLayout(m_toolbar);
}

void BoardViewerWidget::buildNavigation(ButtonLabels labels)
{
    auto* mainLayout = static_cast<QVBoxLayout*>(layout());
    m_positionLabel = new QLabel(this);
    m_positionLabel->setObjectName(QStringLiteral("boardViewerPosition"));
    m_positionLabel->setWordWrap(true);
    m_positionLabel->setAlignment(Qt::AlignCenter);
    m_positionLabel->setStyleSheet(QStringLiteral("QLabel { font-weight: bold; padding: 4px; }"));
    mainLayout->addWidget(m_positionLabel);

    // ⏮⏭ は多くの日本語フォントに無く、代替フォントで小さく（環境によっては絵文字で）描かれるため、
    // ◀▶ と縦棒を組み合わせて4つのボタンの記号の大きさを揃える（棋譜欄の ▲| ▼| と同じ考え方）
    const bool symbols = labels == ButtonLabels::Symbols;
    const AppTheme::Role role = AppTheme::Role::SecondaryAction;
    m_first = makeButton(symbols ? QStringLiteral("|◀") : tr("最初"), tr("最初の局面に移動"), role, this);
    m_back = makeButton(symbols ? QStringLiteral("◀") : tr("前へ"), tr("前の局面に移動"), role, this);
    m_forward = makeButton(symbols ? QStringLiteral("▶") : tr("次へ"), tr("次の局面に移動"), role, this);
    m_last = makeButton(symbols ? QStringLiteral("▶|") : tr("最後"), tr("最後の局面に移動"), role, this);
    m_first->setMinimumWidth(80);
    m_back->setMinimumWidth(symbols ? 100 : 80);
    m_forward->setMinimumWidth(symbols ? 100 : 80);
    m_last->setMinimumWidth(80);
    connect(m_first, &QPushButton::clicked, this, &BoardViewerWidget::goFirst);
    connect(m_back, &QPushButton::clicked, this, &BoardViewerWidget::goBack);
    connect(m_forward, &QPushButton::clicked, this, &BoardViewerWidget::goForward);
    connect(m_last, &QPushButton::clicked, this, &BoardViewerWidget::goLast);
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    for (auto* button : {m_first, m_back, m_forward, m_last}) row->addWidget(button);
    mainLayout->addLayout(row);
    updateNavigationButtons();
}

void BoardViewerWidget::setNavigationToolTips(const QString& first, const QString& back,
                                              const QString& forward, const QString& last)
{
    if (!m_first) return;
    const QList<QPair<QPushButton*, QString>> tips = {{m_first, first}, {m_back, back}, {m_forward, forward}, {m_last, last}};
    for (const auto& tip : tips) {
        tip.first->setToolTip(tip.second);
        tip.first->setAccessibleName(tip.second);
    }
}

void BoardViewerWidget::setSfenList(const QStringList& sfens)
{
    m_sfens = sfens;
    m_index = 0;
    showCurrent();
}

QString BoardViewerWidget::currentSfen() const
{
    return (m_index >= 0 && m_index < m_sfens.size()) ? m_sfens.at(m_index) : QString();
}

void BoardViewerWidget::setCurrentIndex(int index)
{
    if (m_sfens.isEmpty()) return;
    const int clamped = qBound(0, index, count() - 1);
    if (clamped == m_index) return;
    m_index = clamped;
    showCurrent();
}

void BoardViewerWidget::goFirst() { setCurrentIndex(0); }
void BoardViewerWidget::goBack() { setCurrentIndex(m_index - 1); }
void BoardViewerWidget::goForward() { setCurrentIndex(m_index + 1); }
void BoardViewerWidget::goLast() { setCurrentIndex(count() - 1); }

void BoardViewerWidget::showCurrent()
{
    const QString sfen = currentSfen();
    if (!sfen.isEmpty()) {
        // 盤は変わったマスだけを描き直すので、全体の描き直しは頼まない
        // 手番の印は盤の手番に従う
        m_board->setSfen(sfen);
    }
    updateNavigationButtons();
    if (!sfen.isEmpty()) emit currentIndexChanged(m_index);
}

void BoardViewerWidget::updateNavigationButtons()
{
    if (!m_first) return;
    const bool canGoBack = !m_sfens.isEmpty() && m_index > 0;
    const bool canGoForward = !m_sfens.isEmpty() && m_index < count() - 1;
    m_first->setEnabled(canGoBack);
    m_back->setEnabled(canGoBack);
    m_forward->setEnabled(canGoForward);
    m_last->setEnabled(canGoForward);
}

void BoardViewerWidget::setPositionText(const QString& text)
{
    if (m_positionLabel) m_positionLabel->setText(text);
}

void BoardViewerWidget::setFlipped(bool flipped)
{
    m_view->setFlipMode(flipped);
    m_view->update();
}

bool BoardViewerWidget::isFlipped() const
{
    return m_view->flipMode();
}

void BoardViewerWidget::toggleFlip()
{
    setFlipped(!isFlipped());
    emit boardTransformed();
    emit flipToggled(isFlipped());
}

void BoardViewerWidget::enlargeBoard() { m_view->enlargeBoard(); }
void BoardViewerWidget::reduceBoard() { m_view->reduceBoard(); }

void BoardViewerWidget::onBoardZoomed()
{
    if (m_features & FitWindowOnZoom) fitToBoard();
    emit boardTransformed();
}

void BoardViewerWidget::fitToBoard()
{
    if (!m_scroll) {
        if (m_features & FitWindowOnZoom) window()->adjustSize();
        return;
    }
    const QSize boardSize = m_view->sizeHint();
    m_view->resize(boardSize);
    if (!(m_features & FitWindowOnZoom) || !m_shown) return;

    QWidget* top = window();
    if (top->isMaximized() || top->isFullScreen()) return;
    QLayout* topLayout = top->layout();
    if (topLayout) topLayout->activate();
    const QSize controls = top->size() - m_scroll->size();
    QSize target = boardSize + controls;
    if (topLayout && topLayout->hasHeightForWidth())
        target.rheight() += topLayout->totalHeightForWidth(target.width()) - topLayout->totalHeightForWidth(top->width());
    target = target.boundedTo(availableWindowSize()).expandedTo(top->minimumSize());
    if (target != top->size()) top->resize(target);
    if (topLayout) topLayout->activate();
    const QSize deficit = (boardSize - m_scroll->viewport()->size()).expandedTo(QSize(0, 0));
    if (!deficit.isNull()) {
        const QSize adjusted = (top->size() + deficit).boundedTo(availableWindowSize()).expandedTo(top->minimumSize());
        if (adjusted != top->size()) {
            top->resize(adjusted);
            if (topLayout) topLayout->activate();
        }
    }
}

QSize BoardViewerWidget::availableWindowSize() const
{
    return window()->screen()->availableGeometry().size() - QSize(40, 80);
}

void BoardViewerWidget::fitToBoardLater()
{
    QTimer::singleShot(0, this, &BoardViewerWidget::fitToBoard);
}

void BoardViewerWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (event->spontaneous() || m_shown) return;
    m_shown = true;
    if (m_scroll && (m_features & FitWindowOnZoom)) fitToBoard();
}
