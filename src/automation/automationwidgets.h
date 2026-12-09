#ifndef AUTOMATIONWIDGETS_H
#define AUTOMATIONWIDGETS_H

/// @file automationwidgets.h
/// @brief 自動化 API のウィンドウ列挙・ウィジェット内容取得ヘルパ

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>

class QWidget;
class QObject;
class AutomationSelectorRegistry;
struct AutomationContext;

namespace AutomationWidgets {

QWidget* requireWindow(const AutomationContext& context, const QString& target);
bool isForbidden(const QWidget* widget);
bool isSensitive(const QWidget* widget);
void requireInteractive(QWidget* widget, bool allowPopup = false, bool allowSensitiveWrite = false);
/// 名前がない／重複するQObjectにも、寿命中変わらない識別子を割り当てる。
QString selector(QObject* object, AutomationSelectorRegistry* registry = nullptr);
QWidget* findWidget(QWidget* root, const QString& nameOrSelector, AutomationSelectorRegistry* registry = nullptr);
QWidget* requireWidget(const AutomationContext& context, const QJsonObject& params, bool interactive = true);

/// 表示中のトップレベルウィンドウ（メインウィンドウ・ダイアログ・メッセージボックス）
QList<QWidget*> visibleWindows();

/// objectName の完全一致、次にウィンドウタイトルの部分一致で探す。無ければ nullptr
QWidget* findWindow(const QString& nameOrTitle, AutomationSelectorRegistry* registry = nullptr);

/// ウィンドウの概要（object_name, class, title, visible, modal, active, width, height）
QJsonObject describeWindow(QWidget* window, bool isMain, AutomationSelectorRegistry* registry = nullptr);

/// root 配下（objectName 指定時はその 1 つ）の読み取れるウィジェットを列挙する
QJsonArray describeWidgets(QWidget* root, const QString& objectName, int maxRows, int maxWidgets = 300,
                           bool includeChildren = false, AutomationSelectorRegistry* registry = nullptr);

} // namespace AutomationWidgets

#endif // AUTOMATIONWIDGETS_H
