/// @file automationwidgetadapters.cpp
/// @brief 自動化 API のウィジェットの読み書き（型ごとのアダプタの表と公開 API）

#include "automationwidgetadapters.h"

#include "automationmeta.h"
#include "automationwidgetadapters_internal.h"
#include "shogiview.h"

#include <QAbstractButton>
#include <QColorDialog>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QGraphicsView>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableView>
#include <QTextEdit>
#include <QTreeWidget>

#include <cstddef>
#include <type_traits>

namespace AutomationWidgetAdapters {

namespace {

using Detail::Write;

// ---- 型安全なアダプタ表 ----

struct Adapter {
    bool (*matches)(QWidget*);
    bool (*read)(QWidget*, int maxRows, QJsonObject&);   ///< nullptr なら読めない
    Write (*write)(QWidget*, const QJsonObject& params); ///< nullptr なら書けない
};

/// 使わない関数は nullptr。渡されたかは型で見分ける（関数の番地と nullptr の比較は、
/// UBSan を付けた GCC が定数式と認めない）
template <typename T, auto ReadFn = nullptr, auto WriteFn = nullptr, auto ExtraPred = nullptr>
struct WidgetAdapter {
    static constexpr bool kReads = !std::is_same_v<decltype(ReadFn), std::nullptr_t>;
    static constexpr bool kWrites = !std::is_same_v<decltype(WriteFn), std::nullptr_t>;
    static constexpr bool kHasExtraPred = !std::is_same_v<decltype(ExtraPred), std::nullptr_t>;

    static bool matches(QWidget* w)
    {
        auto* typed = qobject_cast<T*>(w);
        if (!typed) return false;
        if constexpr (kHasExtraPred) {
            return ExtraPred(typed);
        } else {
            return true;
        }
    }

    static bool read(QWidget* w, int maxRows, QJsonObject& obj)
    {
        if constexpr (kReads) {
            return ReadFn(static_cast<T*>(w), maxRows, obj);
        } else {
            Q_UNUSED(w);
            Q_UNUSED(maxRows);
            Q_UNUSED(obj);
            return false;
        }
    }

    static Write write(QWidget* w, const QJsonObject& params)
    {
        if constexpr (kWrites) {
            return WriteFn(static_cast<T*>(w), params);
        } else {
            Q_UNUSED(w);
            Q_UNUSED(params);
            return {};
        }
    }

    static constexpr Adapter entry()
    {
        return {&matches, kReads ? &read : nullptr, kWrites ? &write : nullptr};
    }
};

/// 上から順に当てはめる（QListWidget は QListView より先）
constexpr Adapter kAdapters[] = {
    WidgetAdapter<QColorDialog, &Detail::readColorDialog, &Detail::writeColorDialog>::entry(),
    WidgetAdapter<QMenu, &Detail::readMenu>::entry(),
    WidgetAdapter<QGraphicsView, &Detail::readGraphicsView, nullptr, &Detail::isBranchTreeView>::entry(),
    WidgetAdapter<QDockWidget, &Detail::readDock>::entry(),
    WidgetAdapter<ShogiView, &Detail::readBoard>::entry(),
    WidgetAdapter<QTableView, &Detail::readTable>::entry(),
    WidgetAdapter<QListWidget, &Detail::readListWidget, &Detail::writeListWidget>::entry(),
    WidgetAdapter<QListView, nullptr, &Detail::writeListView>::entry(),
    WidgetAdapter<QTreeWidget, &Detail::readTreeWidget>::entry(),
    WidgetAdapter<QComboBox, &Detail::readCombo, &Detail::writeCombo>::entry(),
    WidgetAdapter<QTabWidget, &Detail::readTabs, &Detail::writeTabs>::entry(),
    WidgetAdapter<QLabel, &Detail::readLabel>::entry(),
    WidgetAdapter<QLineEdit, &Detail::readLineEdit, &Detail::writeLineEdit>::entry(),
    WidgetAdapter<QTextEdit, &Detail::readTextEdit, &Detail::writeTextEdit>::entry(),
    WidgetAdapter<QPlainTextEdit, &Detail::readPlainTextEdit, &Detail::writePlainTextEdit>::entry(),
    WidgetAdapter<QSpinBox, &Detail::readSpinBox, &Detail::writeSpin>::entry(),
    WidgetAdapter<QDoubleSpinBox, &Detail::readDoubleSpinBox, &Detail::writeDoubleSpin>::entry(),
    WidgetAdapter<QSlider, &Detail::readSlider, &Detail::writeSlider>::entry(),
    WidgetAdapter<QProgressBar, &Detail::readProgressBar>::entry(),
    WidgetAdapter<QGroupBox, &Detail::readGroup, &Detail::writeGroup>::entry(),
    WidgetAdapter<QAbstractButton, &Detail::readButton, &Detail::writeButton>::entry(),
};

const Adapter* adapterFor(QWidget* widget)
{
    for (const Adapter& adapter : kAdapters) {
        if (adapter.matches(widget)) return &adapter;
    }
    return nullptr;
}

} // namespace

bool isForbidden(const QWidget* widget)
{
    // 親コンテナに Forbidden が付与されている場合も配下ウィジェットへのアクセスを遮断する（L6）
    return AutomationMeta::hasAccessInAncestors(widget, AutomationMeta::Access::Forbidden);
}

bool isSensitive(const QWidget* widget)
{
    if (!widget) return false;
    if (AutomationMeta::hasAccessInAncestors(widget, AutomationMeta::Access::Sensitive)) return true;
    const auto* edit = qobject_cast<const QLineEdit*>(widget);
    return edit && edit->echoMode() != QLineEdit::Normal;
}

bool describe(QWidget* widget, int maxRows, QJsonObject& obj)
{
    if (!widget || isForbidden(widget)) return false;
    const Adapter* adapter = adapterFor(widget);
    return adapter && adapter->read && adapter->read(widget, maxRows, obj);
}

std::function<void()> writer(QWidget* widget, const QJsonObject& params)
{
    const Adapter* adapter = adapterFor(widget);
    if (!adapter || !adapter->write) Detail::fail(ErrorKind::InvalidArgument, QStringLiteral("Unsupported widget type"));
    return adapter->write(widget, params);
}

} // namespace AutomationWidgetAdapters
