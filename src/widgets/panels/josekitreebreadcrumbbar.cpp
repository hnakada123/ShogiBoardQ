/// @file josekitreebreadcrumbbar.cpp
/// @brief 定跡ツリーのパンくずの実装

#include "josekitreebreadcrumbbar.h"

#include "apptheme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>

namespace {

constexpr int kMaxVisibleItems = 6;

/// パンくずの1手のボタン。QPushButton は文字が短くてもスタイルが最小の幅（Fusion・Breeze は80px）に広げ、
/// 「開始」の後ろだけ間隔が空くので、文字の幅で決まる平らな QToolButton にする
QToolButton *makeBreadcrumbButton(const QString &text, int ply, QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setText(text);
    button->setAutoRaise(true);
    button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    button->setCursor(Qt::PointingHandCursor);
    button->setProperty("breadcrumbPly", ply);
    return button;
}

} // namespace

JosekiTreeBreadcrumbBar::JosekiTreeBreadcrumbBar(QWidget *parent)
    : QWidget(parent)
    , m_layout(new QHBoxLayout(this))
{
    m_layout->setContentsMargins(2, 0, 2, 0);
    m_layout->setSpacing(2);
    setVisible(false);
}

void JosekiTreeBreadcrumbBar::setItems(const QList<Item> &items, bool followsKifu)
{
    m_followsKifu = followsKifu;
    // 押したボタンのシグナルの中から呼ばれることがあるので、前の部品は後で消す
    const QList<QWidget *> oldWidgets = findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
    for (QWidget *w : oldWidgets) {
        m_layout->removeWidget(w);
        w->deleteLater();
    }

    if (items.size() <= 1) {
        setVisible(false);
        return;
    }

    m_buttonTextInset = 0;
    const qsizetype last = items.size() - 1;
    const qsizetype start = qMax<qsizetype>(0, items.size() - kMaxVisibleItems);
    if (start > 0) {
        addButton(items.constFirst());
        addSeparator(QStringLiteral("› … ›"));
    }
    for (qsizetype i = start; i < last; ++i) {
        if (i > start) addSeparator(QStringLiteral("›"));
        addButton(items.at(i));
    }
    addSeparator(QStringLiteral("›"));

    // 最後の手は押せない見出し。ボタンの文字の左の余白と同じだけ空け、前の「›」との間隔をそろえる
    auto *current = new QLabel(items.constLast().label, this);
    AppTheme::setRole(current, AppTheme::Role::AccentBoldText);
    current->setContentsMargins(m_buttonTextInset, 0, 0, 0);
    m_layout->addWidget(current);

    auto *spacer = new QWidget(this);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_layout->addWidget(spacer, 1);
    setVisible(true);
}

void JosekiTreeBreadcrumbBar::addButton(const Item &item)
{
    auto *button = makeBreadcrumbButton(item.label, item.ply, this);
    button->setEnabled(isClickable());
    connect(button, &QToolButton::clicked, this, &JosekiTreeBreadcrumbBar::onButtonClicked);
    m_layout->addWidget(button);
    m_buttonTextInset =
        qMax(0, (button->sizeHint().width() - button->fontMetrics().horizontalAdvance(item.label)) / 2);
}

void JosekiTreeBreadcrumbBar::addSeparator(const QString &text)
{
    m_layout->addWidget(new QLabel(text, this));
}

void JosekiTreeBreadcrumbBar::setKifuNavigationEnabled(bool enabled)
{
    if (m_kifuNavigationEnabled == enabled) return;
    m_kifuNavigationEnabled = enabled;
    const QList<QToolButton *> buttons = findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly);
    for (QToolButton *button : buttons) button->setEnabled(isClickable());
}

void JosekiTreeBreadcrumbBar::onButtonClicked()
{
    const auto *button = qobject_cast<QToolButton *>(sender());
    if (!button) return;
    bool ok = false;
    const int ply = button->property("breadcrumbPly").toInt(&ok);
    if (ok) emit plyRequested(ply);
}
