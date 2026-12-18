/// @file automationwidgets.cpp
/// @brief 自動化 API のウィンドウ列挙・ウィジェット内容取得ヘルパの実装

#include "automationwidgets.h"
#include "automationactionpolicy.h"
#include "automationcontext.h"
#include "automationdispatcher.h"
#include "automationmeta.h"
#include "automationparams.h"
#include "automationselectorregistry.h"
#include "automationwidgetadapters.h"
#include "plaintooltip.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCompleter>
#include <QDialog>
#include <QLineEdit>
#include <QMainWindow>
#include <QToolButton>

namespace {

QAction* widgetAction(QWidget* widget)
{
    if (auto* button = qobject_cast<QToolButton*>(widget); button && button->defaultAction())
        return button->defaultAction();
    return qobject_cast<QAction*>(AutomationMeta::boundAction(widget));
}

QString widgetActionName(QWidget* widget)
{
    if (QAction* action = widgetAction(widget)) return action->objectName();
    return AutomationMeta::actionName(widget);
}

AutomationSelectorRegistry& resolveRegistry(AutomationSelectorRegistry* registry)
{
    return registry ? *registry : AutomationSelectorRegistry::instance();
}

} // namespace

QList<QWidget*> AutomationWidgets::visibleWindows()
{
    QList<QWidget*> result;
    const QWidgetList windows = QApplication::topLevelWidgets();
    for (QWidget* w : windows) {
        if (!w->isVisible() || w->isHidden()) continue;
        if (qobject_cast<QMainWindow*>(w) || qobject_cast<QDialog*>(w) || w->isWindow()) {
            // ツールチップやメニューのポップアップは除外する
            if (w->windowType() == Qt::ToolTip || w->windowType() == Qt::Popup) continue;
            result.append(w);
        }
    }
    return result;
}

QWidget* AutomationWidgets::findWindow(const QString& nameOrTitle, AutomationSelectorRegistry* registry)
{
    const QList<QWidget*> windows = visibleWindows();
    if (AutomationSelectorRegistry::isSelector(nameOrTitle)) {
        auto* candidate = qobject_cast<QWidget*>(resolveRegistry(registry).lookup(nameOrTitle));
        if (candidate && windows.contains(candidate)) return candidate;
    }
    for (QWidget* w : windows) {
        if (w->objectName() == nameOrTitle) return w;
    }
    for (QWidget* w : windows) {
        if (!nameOrTitle.isEmpty() && w->windowTitle().contains(nameOrTitle, Qt::CaseInsensitive)) return w;
    }
    return nullptr;
}

QJsonObject AutomationWidgets::describeWindow(QWidget* window, bool isMain, AutomationSelectorRegistry* registry)
{
    QJsonObject obj;
    obj[QStringLiteral("object_name")] = window->objectName();
    obj[QStringLiteral("selector")] = selector(window, registry);
    obj[QStringLiteral("class")] = QString::fromLatin1(window->metaObject()->className());
    obj[QStringLiteral("title")] = window->windowTitle();
    obj[QStringLiteral("visible")] = window->isVisible();
    obj[QStringLiteral("modal")] = window->isModal();
    obj[QStringLiteral("active")] = QApplication::activeWindow() == window;
    obj[QStringLiteral("main")] = isMain;
    obj[QStringLiteral("width")] = window->width();
    obj[QStringLiteral("height")] = window->height();
    return obj;
}

QJsonArray AutomationWidgets::describeWidgets(QWidget* root, const QString& objectName, int maxRows, int maxWidgets,
                                             bool includeChildren, AutomationSelectorRegistry* registry)
{
    QJsonArray array;
    if (!root) return array;
    QList<QWidget*> targets;
    if (!objectName.isEmpty()) {
        if (auto* child = findWidget(root, objectName, registry)) {
            targets.append(child);
            if (includeChildren) targets.append(child->findChildren<QWidget*>());
        }
    } else {
        targets = root->findChildren<QWidget*>();
    }
    for (QWidget* w : std::as_const(targets)) {
        if (array.size() >= maxWidgets) break;
        // 別ウィンドウ（子ダイアログやフローティングドック）の部品は対象ウィンドウに混ぜない（A4）
        if (w->window() != root) continue;
        if (objectName.isEmpty() && !w->isVisible()) continue;
        // 完全禁止（Forbidden）の部品は読み取り・列挙ともに除外する（セキュリティ監査 V26 / S8）
        if (isForbidden(w)) continue;
        QJsonObject obj;
        if (!AutomationWidgetAdapters::describe(w, maxRows, obj)) continue;
        obj[QStringLiteral("object_name")] = w->objectName();
        obj[QStringLiteral("selector")] = selector(w, registry);
        obj[QStringLiteral("parent_selector")] = w->parent() ? selector(w->parent(), registry) : QString();
        obj[QStringLiteral("tooltip")] = shownToolTipText(w->toolTip());   // HTML で包んだツールチップも見える文字で返す
        obj[QStringLiteral("accessible_name")] = w->accessibleName();
        const QString actionName = widgetActionName(w);
        if (!actionName.isEmpty()) obj[QStringLiteral("action_name")] = actionName;
        obj[QStringLiteral("class")] = QString::fromLatin1(w->metaObject()->className());
        obj[QStringLiteral("enabled")] = w->isEnabled();
        obj[QStringLiteral("font_point_size")] = w->font().pointSize();
        const QPoint pos = w->mapTo(root, QPoint());
        obj[QStringLiteral("geometry")] = QJsonObject{{QStringLiteral("x"), pos.x()}, {QStringLiteral("y"), pos.y()},
                                                      {QStringLiteral("width"), w->width()}, {QStringLiteral("height"), w->height()}};
        if (!w->isVisible()) obj[QStringLiteral("visible")] = false;
        array.append(obj);
    }
    return array;
}

QString AutomationWidgets::selector(QObject* object, AutomationSelectorRegistry* registry)
{
    return resolveRegistry(registry).selectorFor(object);
}

QWidget* AutomationWidgets::findWidget(QWidget* root, const QString& nameOrSelector, AutomationSelectorRegistry* registry)
{
    if (!root) return nullptr;
    if (AutomationSelectorRegistry::isSelector(nameOrSelector)) {
        auto* candidate = qobject_cast<QWidget*>(resolveRegistry(registry).lookup(nameOrSelector));
        if (candidate && (candidate == root || root->isAncestorOf(candidate))) return candidate;
        return nullptr;
    }
    QList<QWidget*> candidates = root->findChildren<QWidget*>();
    candidates.prepend(root);
    QWidget* found = nullptr;
    for (auto* widget : std::as_const(candidates)) {
        if (widget->objectName() != nameOrSelector) continue;
        if (found) throw AutomationError(ErrorKind::InvalidArgument,
            QStringLiteral("Ambiguous widget name; use its selector from widget.text"));
        found = widget;
    }
    return found;
}

QWidget* AutomationWidgets::requireWidget(const AutomationContext& context, const QJsonObject& params, bool interactive)
{
    QWidget* window = requireWindow(context, params.value(QStringLiteral("target")).toString());
    const QString name = AutomationParams::requireString(params, QStringLiteral("widget"));
    QWidget* widget = findWidget(window, name, context.selectorRegistry);
    if (!widget || (interactive && widget->window() != window))
        throw AutomationError(ErrorKind::NotFound, QStringLiteral("No widget in target window: %1").arg(name));
    if (interactive) requireInteractive(widget);
    return widget;
}

QWidget* AutomationWidgets::requireWindow(const AutomationContext& context, const QString& target)
{
    if (target.isEmpty() || target == QLatin1String("main")) return context.mainWindow;
    QWidget* window = AutomationWidgets::findWindow(target, context.selectorRegistry);
    if (!window) {
        throw AutomationError(ErrorKind::NotFound, QStringLiteral("No open window matches \"%1\"").arg(target),
                              QStringLiteral("Use dialog.list to see the open windows"));
    }
    return window;
}

bool AutomationWidgets::isForbidden(const QWidget* widget)
{
    // 親コンテナに Forbidden が付与されている場合も配下ウィジェットへのアクセスを遮断する（L6）
    return AutomationMeta::hasAccessInAncestors(widget, AutomationMeta::Access::Forbidden);
}

bool AutomationWidgets::isSensitive(const QWidget* widget)
{
    if (!widget) return false;
    if (AutomationMeta::hasAccessInAncestors(widget, AutomationMeta::Access::Sensitive)) return true;
    const auto* edit = qobject_cast<const QLineEdit*>(widget);
    return edit && edit->echoMode() != QLineEdit::Normal;
}

void AutomationWidgets::requireInteractive(QWidget* widget, bool allowPopup, bool allowSensitiveWrite)
{
    // エンジンへ生のコマンドを送る欄・ファイルの置き場所・エンジン追加ボタンは、読みも書きもさせない（セキュリティ監査 V26 / S8）
    if (isForbidden(widget))
        throw AutomationError(ErrorKind::NotAllowed, QStringLiteral("This control is not available through automation"));
    if (isSensitive(widget) && !(allowSensitiveWrite && qobject_cast<QLineEdit*>(widget)))
        throw AutomationError(ErrorKind::NotAllowed, QStringLiteral("Sensitive controls are not accessible through automation"));
    if (widget) {
        QAction* action = widgetAction(widget);
        const QString actionName = widgetActionName(widget);
        const bool bound = AutomationMeta::boundAction(widget) != nullptr;
        if ((bound || !actionName.isEmpty()) && !AutomationActionPolicy::isAllowed(action))
            throw AutomationError(ErrorKind::NotAllowed, QStringLiteral("Menu button action is not allowed"));
    }
    QWidget* modal = QApplication::activeModalWidget();
    bool blocked = modal != nullptr;
    for (QWidget* parent = widget; parent; parent = parent->parentWidget()) {
        if (parent == modal) { blocked = false; break; }
    }
    if (!widget || !widget->isVisible() || !widget->isEnabled() || blocked) {
        throw AutomationError(ErrorKind::InvalidState,
                              QStringLiteral("The target is hidden, disabled or blocked by another dialog"));
    }
    // QFileDialogの補完はディレクトリ読込後にも開く。同じウィンドウ内の操作なら、
    // 通常のクリックと同じようにその入力欄の候補だけを閉じる。
    if (!allowPopup && QApplication::activePopupWidget()) {
        const auto edits = widget->window()->findChildren<QLineEdit*>();
        for (auto* edit : edits) {
            if (edit->window() == widget->window() && edit->completer()
                && edit->completer()->popup() == QApplication::activePopupWidget()) {
                edit->completer()->popup()->hide();
                break;
            }
        }
        if (QApplication::activePopupWidget())
            throw AutomationError(ErrorKind::InvalidState, QStringLiteral("Another popup is active"));
    }
}
