/// @file tsumeproblemcard.cpp
/// @brief 詰将棋問題一覧の 1 問カードの実装

#include "tsumeproblemcard.h"

#include "apptheme.h"
#include "plaintooltip.h"
#include "tsumepositionpreview.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPalette>
#include <QVBoxLayout>

TsumeProblemCard::TsumeProblemCard(BoardStaticLayer::SharedCache* sharedCache, QWidget* parent)
    : QPushButton(parent)
    , m_title(new QLabel(this))
    , m_preview(new TsumePositionPreview(QString(), this, sharedCache))
    , m_length(new QLabel(this))
    , m_progress(new QLabel(this))
{
    setObjectName(QStringLiteral("tsumeProblemCard"));
    setMinimumWidth(kMinCardWidth);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    setAutoDefault(false);

    // カードの下に見える入れ物の背景色で不透明に塗り、ページ切替時の下地再描画を抑える
    QPalette cardPalette = palette();
    cardPalette.setBrush(QPalette::Disabled, QPalette::Window,
                         cardPalette.brush(QPalette::Active, QPalette::Window));
    setPalette(cardPalette);
    setBackgroundRole(QPalette::Window);
    setAutoFillBackground(true);

    auto* contents = new QVBoxLayout(this);
    contents->addWidget(m_preview);

    m_title->setAttribute(Qt::WA_TransparentForMouseEvents);
    AppTheme::setRole(m_title, AppTheme::Role::BoldText);
    m_progress->setObjectName(QStringLiteral("cardProgress"));
    m_progress->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto* titleRow = new QHBoxLayout;
    titleRow->addWidget(m_title);
    titleRow->addStretch(1);
    titleRow->addWidget(m_progress);
    contents->addLayout(titleRow);

    m_length->setObjectName(QStringLiteral("cardLength"));
    m_length->setWordWrap(true);
    m_length->setAttribute(Qt::WA_TransparentForMouseEvents);
    AppTheme::setRole(m_length, AppTheme::Role::MutedText);
    contents->addWidget(m_length);
}

void TsumeProblemCard::setProblem(int index, const QString& title, const QString& sfen)
{
    m_problemIndex = index;
    setProperty("problemIndex", index);
    setToolTip(plainToolTip(sfen));
    m_title->setText(title);
    m_preview->setSfen(sfen);
    syncMinimumHeight();
}

void TsumeProblemCard::setStatus(const QString& lengthText, const QString& lengthToolTip,
                                 State state, const QString& progressToolTip,
                                 const QString& accessibleName, bool playable)
{
    bool heightMayChange = false;
    if (m_length->text() != lengthText) {
        m_length->setText(lengthText);
        heightMayChange = true;
    }
    if (m_length->toolTip() != lengthToolTip) m_length->setToolTip(lengthToolTip);

    // 色だけで区別しないよう、正解には印も付ける
    const QString progressText = state == State::Solved ? QStringLiteral("✓ ") + tr("正解")
        : state == State::Unsolved                      ? tr("未正解")
                                                        : tr("まだ");
    if (m_progress->text() != progressText) {
        m_progress->setText(progressText);
        AppTheme::setRole(m_progress, state == State::Solved     ? AppTheme::Role::SuccessBoldText
                                          : state == State::Unsolved ? AppTheme::Role::WarningText
                                                                     : AppTheme::Role::MutedText);
        heightMayChange = true;
    }
    if (m_progress->toolTip() != progressToolTip) m_progress->setToolTip(progressToolTip);

    setAccessibleName(accessibleName);
    setEnabled(playable);
    if (heightMayChange) syncMinimumHeight();
}

void TsumeProblemCard::refreshPreview()
{
    m_preview->refreshAppearance();
}

QSize TsumeProblemCard::sizeHint() const
{
    const QSize lay = layout() ? layout()->sizeHint() : QPushButton::sizeHint();
    return QSize(qMax(kMinCardWidth, lay.width()), lay.height());
}

QSize TsumeProblemCard::minimumSizeHint() const
{
    const QSize lay = layout() ? layout()->minimumSize() : QPushButton::minimumSizeHint();
    return QSize(qMax(kMinCardWidth, lay.width()), lay.height());
}

void TsumeProblemCard::changeEvent(QEvent* event)
{
    QPushButton::changeEvent(event);
    if (event && event->type() == QEvent::FontChange) {
        syncMinimumHeight();
    }
}

void TsumeProblemCard::syncMinimumHeight()
{
    if (!layout()) return;
    layout()->invalidate();
    const int minH = layout()->minimumSize().height();
    if (minimumHeight() != minH) {
        setMinimumHeight(minH);
        updateGeometry();
    }
}
