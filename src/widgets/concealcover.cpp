/// @file concealcover.cpp
/// @brief パネルの中身を隠す覆いの実装

#include "concealcover.h"

#include <QApplication>
#include <QEvent>
#include <QLabel>
#include <QVBoxLayout>

#include "apptheme.h"

ConcealCover::ConcealCover(const QString& text, QWidget* target)
    : QFrame(target)
    , m_target(target)
{
    setObjectName(QStringLiteral("concealCover"));
    setAutoFillBackground(true);
    setFocusPolicy(Qt::StrongFocus);
    auto* label = new QLabel(text, this);
    label->setObjectName(QStringLiteral("concealCoverText"));
    label->setAlignment(Qt::AlignCenter);
    label->setWordWrap(true);
    AppTheme::setRole(label, AppTheme::Role::MutedText);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(label);
    m_target->installEventFilter(this);
    hide();
}

void ConcealCover::setConcealed(bool concealed)
{
    if (concealed) {
        setGeometry(m_target->rect());
        raise();
        // 覆った部品がキー入力を受け続けないようにする
        if (const QWidget* focused = QApplication::focusWidget(); focused && m_target->isAncestorOf(focused)) setFocus();
    }
    setVisible(concealed);
}

bool ConcealCover::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_target && event->type() == QEvent::Resize) setGeometry(m_target->rect());
    return QFrame::eventFilter(watched, event);
}
