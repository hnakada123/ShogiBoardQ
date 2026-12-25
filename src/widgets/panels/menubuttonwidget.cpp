/// @file menubuttonwidget.cpp
/// @brief メニューボタンウィジェットクラスの実装

#include "menubuttonwidget.h"

#include <QDragEnterEvent>
#include <QMouseEvent>
#include <QPushButton>
#include <QVBoxLayout>

#include "apptheme.h"
#include "automationmeta.h"
#include "menufavoritedrag.h"

MenuButtonWidget::MenuButtonWidget(QAction* action, QWidget* parent)
    : MenuButtonWidget(action, 104, 12, 24, parent)
{
}

MenuButtonWidget::MenuButtonWidget(QAction* action, int buttonSize, int fontSize, int iconSize, QWidget* parent)
    : QWidget(parent)
    , m_action(action)
    , m_mainButton(new QPushButton(this))
    , m_face(m_mainButton)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(2, 2, 2, 2);
    AutomationMeta::bindAction(m_mainButton, m_action);
    m_mainButton->setFlat(true);
    AppTheme::setRole(m_mainButton, AppTheme::Role::MenuMain);
    m_drag = new MenuFavoriteDrag(m_mainButton, this);
    setFocusProxy(m_mainButton);
    layout->addWidget(m_mainButton);

    m_addButton = new QPushButton(QStringLiteral("+"), this);
    m_addButton->setObjectName(QStringLiteral("menuAddFavorite"));
    m_addButton->setToolTip(tr("お気に入りに追加"));
    m_addButton->setAccessibleName(m_addButton->toolTip());
    m_addButton->setFixedSize(22, 22);
    AppTheme::setRole(m_addButton, AppTheme::Role::MenuAdd);
    m_addButton->hide();

    m_removeButton = new QPushButton(QStringLiteral("×"), this);
    m_removeButton->setObjectName(QStringLiteral("menuRemoveFavorite"));
    m_removeButton->setToolTip(tr("お気に入りから削除"));
    m_removeButton->setAccessibleName(m_removeButton->toolTip());
    m_removeButton->setFixedSize(22, 22);
    AppTheme::setRole(m_removeButton, AppTheme::Role::MenuRemove);
    m_removeButton->hide();

    connect(m_drag, &MenuFavoriteDrag::dragRequested, this, &MenuButtonWidget::startDrag);
    connect(m_mainButton, &QPushButton::clicked, this, &MenuButtonWidget::onMainButtonClicked);
    connect(m_addButton, &QPushButton::clicked, this, &MenuButtonWidget::onAddButtonClicked);
    connect(m_removeButton, &QPushButton::clicked, this, &MenuButtonWidget::onRemoveButtonClicked);
    if (m_action) {
        connect(m_action, &QAction::changed, this, &MenuButtonWidget::onActionChanged);
        connect(m_action, &QObject::destroyed, this, &MenuButtonWidget::onActionChanged);
    }
    updateSizes(buttonSize, fontSize, iconSize);
    setAcceptDrops(true);
}

QString MenuButtonWidget::actionName() const
{
    return m_action ? m_action->objectName() : QString();
}

void MenuButtonWidget::setCustomizeMode(bool enabled, bool isFavoriteTab, bool isInFavorites)
{
    m_customizeMode = enabled;
    m_isFavoriteTab = isFavoriteTab;
    m_isInFavorites = isInFavorites;
    m_drag->setEnabled(enabled && isFavoriteTab);
    updateButtonState();
}

QSize MenuButtonWidget::sizeHint() const
{
    return m_face.cardSize();
}

void MenuButtonWidget::updateSizes(int buttonSize, int fontSize, int iconSize)
{
    m_face.setSizes(buttonSize, fontSize, iconSize, font());
    applyActionState();
}

void MenuButtonWidget::updateGeometryForText()
{
    if (!m_face.updateGeometry()) return;
    setFixedSize(m_face.cardSize());
    updateGeometry();
}

void MenuButtonWidget::setRowHeight(int height)
{
    if (m_face.setRowHeight(height)) updateGeometryForText();
}

void MenuButtonWidget::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    if (m_actionDirty) {
        applyActionState();
    }
}

void MenuButtonWidget::updateButtonState()
{
    m_addButton->setVisible(m_customizeMode && !m_isFavoriteTab && !m_isInFavorites);
    m_removeButton->setVisible(m_customizeMode && m_isFavoriteTab);
    m_addButton->move(width() - m_addButton->width(), 0);
    m_removeButton->move(width() - m_removeButton->width(), 0);
    m_addButton->raise();
    m_removeButton->raise();
    m_mainButton->setEnabled(m_action && (m_customizeMode || m_action->isEnabled()));
    m_mainButton->setCursor(m_customizeMode && m_isFavoriteTab ? Qt::OpenHandCursor : Qt::ArrowCursor);
}

void MenuButtonWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateButtonState();
}

void MenuButtonWidget::onMainButtonClicked()
{
    // QPushButton 自身のトグルは採用せず、QAction の状態に従う。
    m_mainButton->setChecked(m_action && m_action->isChecked());
    if (m_action && !m_customizeMode && m_action->isEnabled()) {
        Q_EMIT actionTriggered(m_action);
    } else if (m_action && m_customizeMode && !m_isFavoriteTab && !m_isInFavorites) {
        Q_EMIT addToFavorites(actionName());
    }
}

void MenuButtonWidget::onAddButtonClicked()
{
    if (m_action) Q_EMIT addToFavorites(actionName());
}

void MenuButtonWidget::onRemoveButtonClicked()
{
    if (m_action) Q_EMIT removeFromFavorites(actionName());
}

void MenuButtonWidget::onActionChanged()
{
    // 非表示中の QAction::changed は表示時にまとめて反映する
    if (!isVisible()) {
        m_actionDirty = true;
        return;
    }
    applyActionState();
}

void MenuButtonWidget::applyActionState()
{
    m_actionDirty = false;
    if (!m_action) {
        m_mainButton->setEnabled(false);
        return;
    }
    m_face.showAction(*m_action);
    setToolTip(m_mainButton->toolTip());
    updateGeometryForText();
    updateButtonState();
}

void MenuButtonWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) m_drag->press(event->pos());
    QWidget::mousePressEvent(event);
}

void MenuButtonWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (event->buttons() & Qt::LeftButton) m_drag->move(event->pos());
}

void MenuButtonWidget::startDrag()
{
    MenuFavoriteDrag::exec(this, actionName());
}

void MenuButtonWidget::dragEnterEvent(QDragEnterEvent* event)
{
    if (m_drag->isEnabled() && MenuFavoriteDrag::canDecode(event->mimeData())) {
        event->acceptProposedAction();
        m_mainButton->setDown(true);
    }
}

void MenuButtonWidget::dragLeaveEvent(QDragLeaveEvent* event)
{
    m_mainButton->setDown(false);
    event->accept();
}

void MenuButtonWidget::dropEvent(QDropEvent* event)
{
    m_mainButton->setDown(false);
    if (m_drag->isEnabled() && MenuFavoriteDrag::canDecode(event->mimeData())) {
        const QString sourceAction = MenuFavoriteDrag::actionName(event->mimeData());
        event->acceptProposedAction();
        if (sourceAction != actionName()) Q_EMIT dropReceived(sourceAction, actionName());
    }
}
