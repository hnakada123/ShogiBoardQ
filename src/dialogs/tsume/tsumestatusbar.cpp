/// @file tsumestatusbar.cpp
/// @brief 詰将棋対局の盤の下の案内の実装

#include "tsumestatusbar.h"

#include "apptheme.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

#include <algorithm>

namespace {
constexpr int kMargin = 6;

QPushButton* createButton(const QString& text, const char* name, QWidget* parent)
{
    auto* button = new QPushButton(text, parent);
    button->setObjectName(QLatin1String(name));
    button->setAutoDefault(false);
    button->hide();
    AppTheme::setRole(button, AppTheme::Role::PrimaryAction);
    return button;
}
} // namespace

TsumeStatusBar::TsumeStatusBar(QWidget* parent)
    : QFrame(parent)
    , m_text(new QLabel(this))
{
    setObjectName(QStringLiteral("tsumeStatusBar"));
    m_text->setObjectName(QStringLiteral("tsumeStatus"));
    m_text->setTextFormat(Qt::PlainText);
    m_text->setWordWrap(true);
    m_undo = createButton(tr("一手戻す"), "tsumeOutcomeUndo", this);
    m_next = createButton(tr("次の問題"), "tsumeOutcomeNext", this);
    connect(m_undo, &QPushButton::clicked, this, &TsumeStatusBar::undoRequested);
    connect(m_next, &QPushButton::clicked, this, &TsumeStatusBar::nextRequested);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(kMargin, kMargin, kMargin, kMargin);
    layout->addWidget(m_text, 1);
    layout->addWidget(m_undo);
    layout->addWidget(m_next);
}

void TsumeStatusBar::showMessage(Kind kind, const QString& text)
{
    m_text->setText(text);
    if (m_kind != kind) {
        m_kind = kind;
        AppTheme::setRole(this, kind == Kind::Solved   ? AppTheme::Role::SuccessBanner
                                    : kind == Kind::Failed ? AppTheme::Role::ErrorBanner
                                    : kind == Kind::Notice ? AppTheme::Role::WarningBanner
                                                           : AppTheme::Role::None);
        updateButtons();
    }
}

void TsumeStatusBar::setActions(bool canUndo, bool hasNext)
{
    m_canUndo = canUndo;
    m_hasNext = hasNext;
    updateButtons();
}

void TsumeStatusBar::updateButtons()
{
    const bool undo = m_kind == Kind::Failed && m_canUndo;
    const bool next = m_kind == Kind::Solved && m_hasNext;
    m_undo->setVisible(undo);
    m_next->setVisible(next);
    // Enter だけで次へ進めるようにする（結果の出ていない間は、Enter で何も起こさない）
    m_undo->setDefault(undo);
    m_next->setDefault(next);
}

void TsumeStatusBar::reserveRows(int rows)
{
    const int text = QFontMetrics(font()).lineSpacing() * rows;
    setMinimumHeight(std::max(text, m_undo->sizeHint().height()) + 2 * kMargin);
}
