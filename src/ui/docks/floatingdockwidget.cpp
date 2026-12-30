/// @file floatingdockwidget.cpp
/// @brief 浮動時に独立ウィンドウ化・個別固定チェック付きタイトルバーを提供する QDockWidget の実装

#include "floatingdockwidget.h"
#include "themecolors.h"
#include "themeicons.h"

#include "dialogutils.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QStyle>
#include <QToolButton>
#include <QWindow>

FloatingDockWidget::FloatingDockWidget(const QString& title, QWidget* parent)
    : QDockWidget(title, parent)
{
    connect(this, &QDockWidget::topLevelChanged, this, &FloatingDockWidget::onTopLevelChanged);
    connect(this, &QDockWidget::featuresChanged, this, &FloatingDockWidget::syncFloatingTitleBar);
    connect(this, &QDockWidget::windowTitleChanged, this, &FloatingDockWidget::syncFloatingTitleText);
}

bool FloatingDockWidget::isLocked(const QDockWidget* dock)
{
    return dock && !dock->features().testFlag(QDockWidget::DockWidgetMovable);
}

void FloatingDockWidget::setVisible(bool visible)
{
    // Qt は切り離し・レイアウト復元のたびに Qt::Tool を設定する。
    // topLevelChanged だけでは、浮動状態を再適用した場合を拾えないので、表示のたびに直す。
    // QWidget の親は残るので、本体による所有・再ドッキング・レイアウト保存は従来どおり行える。
    if (visible && isFloating()) {
        attachFloatingTitleBar();
        DialogUtils::makeIndependentWindow(this);
    }
    QDockWidget::setVisible(visible);
}

bool FloatingDockWidget::event(QEvent* event)
{
    const bool lockedFloating = isFloating() && isLocked(this);
    if (!lockedFloating) {
        m_fallbackDragging = false;
        return QDockWidget::event(event);
    }

    // 固定中の浮動ドックは QDockWidget 内部のドラッグ（initDrag → Wayland QDrag → hover → revert）
    // およびダブルクリックによる再結合を通さず、タイトルバーの左ドラッグは通常のウィンドウ移動
    // （startSystemMove、未対応環境では直接 move）として扱う。
    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        auto* mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::LeftButton
            && titleBarRect().contains(mouseEvent->position().toPoint())) {
            if (QWindow* handle = windowHandle(); handle && handle->startSystemMove()) {
                m_fallbackDragging = false;
            } else {
                m_fallbackDragging = true;
                m_fallbackDragOffset = mouseEvent->globalPosition().toPoint() - pos();
            }
            mouseEvent->accept();
            return true;
        }
        return QWidget::event(event);
    }
    case QEvent::MouseMove:
        if (m_fallbackDragging) {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            if (!mouseEvent->buttons().testFlag(Qt::LeftButton)) {
                m_fallbackDragging = false;
            } else {
                move(mouseEvent->globalPosition().toPoint() - m_fallbackDragOffset);
                mouseEvent->accept();
                return true;
            }
        }
        break;
    case QEvent::MouseButtonRelease:
        if (m_fallbackDragging) {
            m_fallbackDragging = false;
            event->accept();
            return true;
        }
        break;
    case QEvent::Hide:
    case QEvent::WindowDeactivate:
        m_fallbackDragging = false;
        break;
    case QEvent::MouseButtonDblClick:
    case QEvent::NonClientAreaMouseButtonPress:
    case QEvent::NonClientAreaMouseButtonDblClick:
        m_fallbackDragging = false;
        return QWidget::event(event);
    default:
        break;
    }
    return QDockWidget::event(event);
}

void FloatingDockWidget::ensureFloatingTitleBarCreated()
{
    if (m_floatingTitleBar) return;

    m_floatingTitleBar = new QWidget(this);
    m_floatingTitleBar->setObjectName(QStringLiteral("FloatingDockTitleBar"));
    m_floatingTitleBar->setAttribute(Qt::WA_StyledBackground, true);
    m_floatingTitleBar->setStyleSheet(AppTheme::themed(QStringLiteral(
        "#FloatingDockTitleBar { background-color: #edf0f3; }")));

    auto* layout = new QHBoxLayout(m_floatingTitleBar);
    layout->setContentsMargins(8, 4, 6, 4);
    layout->setSpacing(6);

    m_titleLabel = new QLabel(windowTitle(), m_floatingTitleBar);
    m_titleLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(m_titleLabel, 1);

    m_lockCheckBox = new QCheckBox(QCoreApplication::translate("DockRegistry", "ドックを固定"), m_floatingTitleBar);
    m_lockCheckBox->setObjectName(QStringLiteral("dockLockCheckBox"));
    m_lockCheckBox->setFocusPolicy(Qt::NoFocus);
    connect(m_lockCheckBox, &QCheckBox::toggled, this, &FloatingDockWidget::lockToggleRequested);
    layout->addWidget(m_lockCheckBox);

    m_floatButton = new QToolButton(m_floatingTitleBar);
    m_floatButton->setObjectName(QStringLiteral("dockFloatButton"));
    m_floatButton->setAutoRaise(true);
    m_floatButton->setFocusPolicy(Qt::NoFocus);
    m_floatButton->setIcon(AppTheme::shadedIcon(style()->standardIcon(QStyle::SP_TitleBarNormalButton, nullptr, m_floatButton)));
    m_floatButton->setIconSize(QSize(14, 14));
    // 固定時にボタンを非表示にしても幅を保持し、「ドックを固定」チェックボックスが左右に揺れないようにする
    QSizePolicy floatButtonPolicy = m_floatButton->sizePolicy();
    floatButtonPolicy.setRetainSizeWhenHidden(true);
    m_floatButton->setSizePolicy(floatButtonPolicy);
    connect(m_floatButton, &QAbstractButton::clicked, this, &FloatingDockWidget::redockToMainWindow);
    layout->addWidget(m_floatButton);

    m_closeButton = new QToolButton(m_floatingTitleBar);
    m_closeButton->setObjectName(QStringLiteral("dockCloseButton"));
    m_closeButton->setAutoRaise(true);
    m_closeButton->setFocusPolicy(Qt::NoFocus);
    m_closeButton->setIcon(AppTheme::shadedIcon(style()->standardIcon(QStyle::SP_TitleBarCloseButton, nullptr, m_closeButton)));
    m_closeButton->setIconSize(QSize(14, 14));
    connect(m_closeButton, &QAbstractButton::clicked, this, &QWidget::close);
    layout->addWidget(m_closeButton);

    m_floatingTitleBar->hide();
    syncFloatingTitleBar(features());
}

void FloatingDockWidget::attachFloatingTitleBar()
{
    ensureFloatingTitleBarCreated();
    syncFloatingTitleBar(features());
    if (titleBarWidget() != m_floatingTitleBar) {
        m_floatingTitleBar->show();
        setTitleBarWidget(m_floatingTitleBar);
    }
}

void FloatingDockWidget::detachFloatingTitleBar()
{
    if (m_floatingTitleBar && titleBarWidget() == m_floatingTitleBar) {
        setTitleBarWidget(nullptr);
        m_floatingTitleBar->hide();
    }
}

void FloatingDockWidget::onTopLevelChanged(bool floating)
{
    if (floating) {
        attachFloatingTitleBar();
    } else {
        detachFloatingTitleBar();
    }
}

void FloatingDockWidget::redockToMainWindow()
{
    setFloating(false);
}

void FloatingDockWidget::syncFloatingTitleText(const QString& title)
{
    if (m_titleLabel) m_titleLabel->setText(title);
}

void FloatingDockWidget::syncFloatingTitleBar(QDockWidget::DockWidgetFeatures currentFeatures)
{
    if (!m_floatingTitleBar) return;
    const bool locked = !currentFeatures.testFlag(QDockWidget::DockWidgetMovable);
    if (m_lockCheckBox && m_lockCheckBox->isChecked() != locked) {
        const QSignalBlocker blocker(m_lockCheckBox);
        m_lockCheckBox->setChecked(locked);
    }
    if (m_floatButton) {
        m_floatButton->setVisible(currentFeatures.testFlag(QDockWidget::DockWidgetFloatable));
    }
    if (m_closeButton) {
        m_closeButton->setVisible(currentFeatures.testFlag(QDockWidget::DockWidgetClosable));
    }
}

QRect FloatingDockWidget::titleBarRect() const
{
    if (QWidget* custom = titleBarWidget(); custom && custom->isVisible()) {
        return custom->geometry();
    }
    const QWidget* content = widget();
    if (!content) return rect();
    const QRect contentGeom = content->geometry();
    if (features().testFlag(QDockWidget::DockWidgetVerticalTitleBar)) {
        return QRect(0, 0, qMax(0, contentGeom.left()), height());
    }
    return QRect(0, 0, width(), qMax(0, contentGeom.top()));
}
