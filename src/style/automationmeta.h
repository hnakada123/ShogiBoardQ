#ifndef AUTOMATIONMETA_H
#define AUTOMATIONMETA_H

/// @file automationmeta.h
/// @brief 自動化 API 向けメタデータ付与・参照の型安全なユーティリティ
///
/// ウィジェット層・ダイアログ層が生の QObject::setProperty 文字列リテラルを散在させずに、
/// アクセス制御・公開メニュー・アクション紐付け・省略前全文・分岐ツリー識別を宣言するための共通ヘッダ。

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariant>

#include <optional>

namespace AutomationMeta {

/// 自動化 API からの操作・読み取り可否
enum class Access {
    Normal = 0,     ///< 通常（読み書き可）
    Sensitive = 1,  ///< 機密（読み取り・スクリーンショット不可。パスワード入力欄のみ書き込み専用で許可）
    Forbidden = 2,  ///< 完全禁止（読み取り・書き込みともに不可。任意ファイル指定・エンジンコマンド・実行ファイル登録など）
};

/// QAction の自動化 API からの実行可否（未設定は既定で Denied）
enum class ActionAccess {
    Denied = 0,         ///< 実行不可（既定）
    Allowed = 1,        ///< 実行可
    P2pDocsLabOnly = 2, ///< 撮影用ビルド＋明示環境変数のときのみ実行可
};

namespace detail {
inline constexpr char kAccessProp[] = "_sbqAutomationAccess";
inline constexpr char kActionAccessProp[] = "_sbqAutomationActionAccess";
inline constexpr char kMenuExposedProp[] = "_sbqAutomationMenu";
inline constexpr char kActionNameProp[] = "_sbqAutomationAction";
inline constexpr char kBoundActionProp[] = "_sbqAutomationBoundAction";
inline constexpr char kFullTextProp[] = "_sbqAutomationFullText";
inline constexpr char kBranchTreeViewProp[] = "_sbqAutomationBranchTree";
} // namespace detail

/// ウィジェットの自動化アクセス区分を設定する
inline void setAccess(QObject* object, Access access)
{
    if (!object) return;
    object->setProperty(detail::kAccessProp, static_cast<int>(access));
}

/// ウィジェットの自動化アクセス区分を取得する（未設定は Access::Normal）
inline Access access(const QObject* object)
{
    if (!object) return Access::Normal;
    const QVariant value = object->property(detail::kAccessProp);
    if (!value.isValid()) return Access::Normal;
    switch (value.toInt()) {
    case static_cast<int>(Access::Sensitive): return Access::Sensitive;
    case static_cast<int>(Access::Forbidden): return Access::Forbidden;
    default: return Access::Normal;
    }
}

/// 自身または祖先ウィジェットに指定アクセス区分が付与されているか
template <typename WidgetT>
inline bool hasAccessInAncestors(const WidgetT* widget, Access target)
{
    if (!widget) return false;
    if (access(widget) == target) return true;
    for (const auto* w = widget->parentWidget(); w; w = w->parentWidget()) {
        if (access(w) == target) return true;
    }
    return false;
}

/// QAction の自動化実行可否を設定する
inline void setActionAccess(QObject* action, ActionAccess access)
{
    if (!action) return;
    action->setProperty(detail::kActionAccessProp, static_cast<int>(access));
}

/// QAction の自動化実行を許可する
inline void allowAction(QObject* action)
{
    setActionAccess(action, ActionAccess::Allowed);
}

/// QAction の自動化実行可否を取得する（未設定は ActionAccess::Denied）
inline ActionAccess actionAccess(const QObject* action)
{
    if (!action) return ActionAccess::Denied;
    const QVariant value = action->property(detail::kActionAccessProp);
    if (!value.isValid()) return ActionAccess::Denied;
    switch (value.toInt()) {
    case static_cast<int>(ActionAccess::Allowed): return ActionAccess::Allowed;
    case static_cast<int>(ActionAccess::P2pDocsLabOnly): return ActionAccess::P2pDocsLabOnly;
    default: return ActionAccess::Denied;
    }
}

/// 動的メニューを自動化 API へ明示公開する
inline void exposeMenu(QObject* menu)
{
    if (!menu) return;
    menu->setProperty(detail::kMenuExposedProp, true);
}

/// 自動化 API へ明示公開されたメニューか
inline bool isMenuExposed(const QObject* object)
{
    return object && object->property(detail::kMenuExposedProp).toBool();
}

/// メニューウィンドウのボタン等に、対応する QAction とその objectName を紐付ける
inline void bindAction(QObject* object, QObject* action)
{
    if (!object) return;
    object->setProperty(detail::kBoundActionProp, QVariant::fromValue(QPointer<QObject>(action)));
    object->setProperty(detail::kActionNameProp, action ? action->objectName() : QString());
}

/// 紐付けられた QAction（QObject として返す。未設定または破棄済みなら nullptr）
inline QObject* boundAction(const QObject* object)
{
    if (!object) return nullptr;
    const QVariant value = object->property(detail::kBoundActionProp);
    if (!value.isValid()) return nullptr;
    return value.value<QPointer<QObject>>().data();
}

/// メニューウィンドウのボタン等に、対応する QAction の objectName を紐付ける
inline void bindActionName(QObject* object, const QString& actionName)
{
    if (!object) return;
    object->setProperty(detail::kActionNameProp, actionName);
}

/// 紐付けられた QAction の objectName（未設定なら空）
inline QString actionName(const QObject* object)
{
    return object ? object->property(detail::kActionNameProp).toString() : QString();
}

/// 省略表示ラベル（ElideLabel）の省略前全文を登録する
inline void setFullText(QObject* object, const QString& text)
{
    if (!object) return;
    object->setProperty(detail::kFullTextProp, text);
}

/// 登録済みの省略前全文を取得する（未設定なら std::nullopt）
inline std::optional<QString> fullText(const QObject* object)
{
    if (!object) return std::nullopt;
    const QVariant value = object->property(detail::kFullTextProp);
    if (!value.isValid()) return std::nullopt;
    return value.toString();
}

/// 分岐ツリービュー（BranchTreeView）であることを明示タグ付けする（他の QGraphicsView との誤認防止）
inline void markBranchTreeView(QObject* view)
{
    if (!view) return;
    view->setProperty(detail::kBranchTreeViewProp, true);
}

/// 明示タグ付けされた分岐ツリービューか
inline bool isBranchTreeView(const QObject* object)
{
    return object && object->property(detail::kBranchTreeViewProp).toBool();
}

} // namespace AutomationMeta

#endif // AUTOMATIONMETA_H
