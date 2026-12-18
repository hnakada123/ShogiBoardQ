/// @file automationwidgetadapters.cpp
/// @brief 自動化 API のウィジェットの読み書き（型ごとのアダプタの表）の実装

#include "automationwidgetadapters.h"

#include "automationdispatcher.h"
#include "automationinput.h"
#include "automationmeta.h"
#include "automationparams.h"
#include "branchtreeitemroles.h"
#include "shogiboard.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QCompleter>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QGroupBox>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPersistentModelIndex>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProgressBar>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableView>
#include <QTextEdit>
#include <QTreeWidget>
#include <cmath>

namespace AutomationWidgetAdapters {

namespace {

using Write = std::function<void()>;

[[noreturn]] void fail(ErrorKind kind, const QString& message)
{
    throw AutomationError(kind, message);
}

QJsonValue valueOf(const QJsonObject& params)
{
    return params.value(QStringLiteral("value"));
}

QString requireText(const QJsonObject& params)
{
    const QJsonValue value = valueOf(params);
    if (!value.isString()) fail(ErrorKind::InvalidArgument, QStringLiteral("value must be text"));
    return value.toString();
}

bool requireBool(const QJsonObject& params)
{
    const QJsonValue value = valueOf(params);
    if (!value.isBool()) fail(ErrorKind::InvalidArgument, QStringLiteral("value must be boolean"));
    return value.toBool();
}

int requireIntValue(const QJsonObject& params, int minimum, int maximum)
{
    return AutomationParams::requireInt(params, QStringLiteral("value"), minimum, maximum);
}

QJsonArray tableRows(const QAbstractItemModel* model, int maxRows)
{
    QJsonArray rows;
    if (!model) return rows;
    const int columns = model->columnCount();
    QJsonArray head;
    for (int c = 0; c < columns; ++c) head.append(model->headerData(c, Qt::Horizontal).toString());
    rows.append(head);
    const int count = qMin(model->rowCount(), maxRows);
    for (int r = 0; r < count; ++r) {
        QJsonArray row;
        for (int c = 0; c < columns; ++c) row.append(model->index(r, c).data(Qt::DisplayRole).toString());
        rows.append(row);
    }
    return rows;
}

// ---- 読み（読めなければ false） ----

bool readColorDialog(QColorDialog* picker, int, QJsonObject& obj)
{
    obj[QStringLiteral("color")] = picker->currentColor().name(QColor::HexArgb);
    return true;
}

bool readMenu(QMenu* menu, int, QJsonObject& obj)
{
    obj[QStringLiteral("text")] = menu->title();
    return true;
}

bool readGraphicsView(QGraphicsView* graphics, int maxRows, QJsonObject& obj)
{
    QJsonArray nodes;
    if (graphics->scene()) {
        const auto items = graphics->scene()->items(Qt::AscendingOrder);
        for (auto* item : items) {
            const QVariant id = item->data(BranchTreeItemRoles::NodeId);
            if (!id.isValid() || nodes.size() >= maxRows) continue;
            nodes.append(QJsonObject{{QStringLiteral("id"), id.toInt()},
                                     {QStringLiteral("row"), item->data(BranchTreeItemRoles::Row).toInt()},
                                     {QStringLiteral("ply"), item->data(BranchTreeItemRoles::Ply).toInt()}});
        }
    }
    obj[QStringLiteral("nodes")] = nodes;
    return true;
}

bool readDock(QDockWidget* dock, int, QJsonObject& obj)
{
    obj[QStringLiteral("text")] = dock->windowTitle();
    obj[QStringLiteral("floating")] = dock->isFloating();
    return true;
}

bool readBoard(ShogiView* board, int, QJsonObject& obj)
{
    obj[QStringLiteral("flipped")] = board->flipMode();
    obj[QStringLiteral("square_size")] = board->squareSize();
    if (board->board()) obj[QStringLiteral("board_sfen")] = board->board()->position().boardSfen();
    QJsonArray arrows;
    for (const auto& arrow : board->highlighting()->arrows()) {
        arrows.append(QJsonObject{{QStringLiteral("from_file"), arrow.fromFile},
                                  {QStringLiteral("from_rank"), arrow.fromRank},
                                  {QStringLiteral("to_file"), arrow.toFile},
                                  {QStringLiteral("to_rank"), arrow.toRank},
                                  {QStringLiteral("priority"), arrow.priority},
                                  {QStringLiteral("drop_piece"), QString(pieceLetter(arrow.dropPiece))}});
    }
    obj[QStringLiteral("arrows")] = arrows;
    return true;
}

bool readTable(QTableView* view, int maxRows, QJsonObject& obj)
{
    obj[QStringLiteral("rows")] = tableRows(view->model(), maxRows);
    obj[QStringLiteral("row_count")] = view->model() ? view->model()->rowCount() : 0;
    return true;
}

bool readListWidget(QListWidget* list, int maxRows, QJsonObject& obj)
{
    QJsonArray items;
    for (int i = 0; i < qMin(list->count(), maxRows); ++i) items.append(list->item(i)->text());
    obj[QStringLiteral("items")] = items;
    obj[QStringLiteral("row_count")] = list->count();
    obj[QStringLiteral("current_index")] = list->currentRow();
    return true;
}

bool readTreeWidget(QTreeWidget* tree, int maxRows, QJsonObject& obj)
{
    QJsonArray items;
    for (int i = 0; i < qMin(tree->topLevelItemCount(), maxRows); ++i) {
        QStringList cells;
        for (int c = 0; c < tree->columnCount(); ++c) cells.append(tree->topLevelItem(i)->text(c));
        items.append(cells.join(QStringLiteral(" | ")));
    }
    obj[QStringLiteral("items")] = items;
    return true;
}

bool readCombo(QComboBox* combo, int maxRows, QJsonObject& obj)
{
    QJsonArray items;
    for (int i = 0; i < qMin(combo->count(), maxRows); ++i) items.append(combo->itemText(i));
    obj[QStringLiteral("text")] = combo->currentText();
    obj[QStringLiteral("current_index")] = combo->currentIndex();
    obj[QStringLiteral("items")] = items;
    return true;
}

bool readTabs(QTabWidget* tabs, int, QJsonObject& obj)
{
    QJsonArray items;
    for (int i = 0; i < tabs->count(); ++i) items.append(tabs->tabText(i));
    obj[QStringLiteral("text")] = tabs->tabText(tabs->currentIndex());
    obj[QStringLiteral("current_index")] = tabs->currentIndex();
    obj[QStringLiteral("items")] = items;
    return true;
}

bool readLabel(QLabel* label, int, QJsonObject& obj)
{
    if (AutomationMeta::hasAccessInAncestors(label, AutomationMeta::Access::Sensitive)) {
        obj[QStringLiteral("text")] = QStringLiteral("*****");
        return true;
    }
    const std::optional<QString> fullText = AutomationMeta::fullText(label);
    const QString text = fullText.has_value() ? *fullText : label->text();
    if (text.isEmpty()) return false;
    obj[QStringLiteral("text")] = text;
    return true;
}

bool readLineEdit(QLineEdit* edit, int, QJsonObject& obj)
{
    const bool sensitive = AutomationMeta::hasAccessInAncestors(edit, AutomationMeta::Access::Sensitive)
                           || edit->echoMode() != QLineEdit::Normal;
    obj[QStringLiteral("text")] = !sensitive ? edit->text() : QStringLiteral("*****");
    obj[QStringLiteral("placeholder")] = edit->placeholderText();
    return true;
}

template <typename EditT>
bool readPlainText(EditT* edit, int, QJsonObject& obj)
{
    const bool sensitive = AutomationMeta::hasAccessInAncestors(edit, AutomationMeta::Access::Sensitive);
    obj[QStringLiteral("text")] = !sensitive ? edit->toPlainText() : QStringLiteral("*****");
    return true;
}

template <typename WidgetT>
bool readValueAndText(WidgetT* widget, int, QJsonObject& obj)
{
    obj[QStringLiteral("value")] = widget->value();
    obj[QStringLiteral("text")] = widget->text();
    return true;
}

bool readSlider(QSlider* slider, int, QJsonObject& obj)
{
    obj[QStringLiteral("value")] = slider->value();
    obj[QStringLiteral("minimum")] = slider->minimum();
    obj[QStringLiteral("maximum")] = slider->maximum();
    return true;
}

bool readGroup(QGroupBox* group, int, QJsonObject& obj)
{
    if (group->title().isEmpty()) return false;
    obj[QStringLiteral("text")] = group->title();
    if (group->isCheckable()) obj[QStringLiteral("checked")] = group->isChecked();
    return true;
}

bool readButton(QAbstractButton* button, int, QJsonObject& obj)
{
    obj[QStringLiteral("text")] = button->text();
    if (button->isCheckable()) obj[QStringLiteral("checked")] = button->isChecked();
    return true;
}

// ---- 書き（受付の検査をして、応答の後に行う操作を返す） ----

Write writeColorDialog(QColorDialog* picker, const QJsonObject& params)
{
    const QJsonValue value = valueOf(params);
    const QColor color(value.toString());
    if (!value.isString() || !color.isValid())
        fail(ErrorKind::InvalidArgument, QStringLiteral("value must be a valid color"));
    return [picker, color]() { picker->setCurrentColor(color); };
}

Write writeCombo(QComboBox* combo, const QJsonObject& params)
{
    const QJsonValue value = valueOf(params);
    const int index = value.isString() ? combo->findText(value.toString(), Qt::MatchExactly)
                                       : requireIntValue(params, 0, combo->count() - 1);
    if (index < 0) fail(ErrorKind::InvalidArgument, QStringLiteral("No matching combo item"));
    return [combo, index]() {
        if (index >= combo->count()) fail(ErrorKind::InvalidState, QStringLiteral("The combo item was removed"));
        QPointer<QComboBox> guard(combo);
        // 正規のポップアップ項目クリック経由で選択し、外部 Q_EMIT に頼らず activated / currentIndexChanged を自然に発火させる
        const QModelIndex modelIndex = combo->model()->index(index, combo->modelColumn(), combo->rootModelIndex());
        combo->showPopup();
        if (!guard) return;
        bool clickedPopup = false;
        if (QAbstractItemView* view = combo->view(); view && view->isVisible() && modelIndex.isValid()) {
            view->scrollTo(modelIndex);
            const QRect rect = view->visualRect(modelIndex);
            if (!rect.isEmpty() && view->viewport()) {
                AutomationInput::sendClick(view->viewport(), rect.center());
                clickedPopup = true;
            }
        }
        if (!guard) return;
        if (combo->view() && combo->view()->isVisible()) combo->hidePopup();
        if (guard && (!clickedPopup || combo->currentIndex() != index)) {
            combo->setCurrentIndex(index);
        }
    };
}

Write writeLineEdit(QLineEdit* lineEdit, const QJsonObject& params)
{
    if (lineEdit->isReadOnly()) fail(ErrorKind::InvalidState, QStringLiteral("Text field is read-only or protected"));
    const QString text = requireText(params);
    if (text.size() > lineEdit->maxLength()) fail(ErrorKind::InvalidArgument, QStringLiteral("Text exceeds the field limit"));
    const bool submit = params.value(QStringLiteral("submit")).toBool();
    return [lineEdit, text, submit]() {
        if (lineEdit->isReadOnly()) fail(ErrorKind::InvalidState, QStringLiteral("Text field became read-only"));
        QPointer<QLineEdit> guard(lineEdit);
        lineEdit->selectAll();
        lineEdit->insert(text); // ユーザー編集と同じ textEdited も発行する（色入力等）。
        // 全文を一度に指定する操作では、補完候補が次のボタン操作を遮らないよう閉じる。
        if (guard && lineEdit->completer() && lineEdit->completer()->popup())
            lineEdit->completer()->popup()->hide();
        if (submit && guard) {
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(lineEdit, &enter);
        }
    };
}

template <typename EditT>
Write writePlainText(EditT* edit, const QJsonObject& params)
{
    if (edit->isReadOnly()) fail(ErrorKind::InvalidState, QStringLiteral("Text field is read-only"));
    const QString text = requireText(params);
    return [edit, text]() { edit->setPlainText(text); };
}

Write writeSpin(QSpinBox* spin, const QJsonObject& params)
{
    if (spin->isReadOnly()) fail(ErrorKind::InvalidState, QStringLiteral("Spin box is read-only"));
    const int number = requireIntValue(params, spin->minimum(), spin->maximum());
    return [spin, number]() { spin->setValue(number); };
}

Write writeDoubleSpin(QDoubleSpinBox* spin, const QJsonObject& params)
{
    if (spin->isReadOnly()) fail(ErrorKind::InvalidState, QStringLiteral("Spin box is read-only"));
    const QJsonValue value = valueOf(params);
    const double number = value.toDouble();
    if (!value.isDouble() || !std::isfinite(number) || number < spin->minimum() || number > spin->maximum())
        fail(ErrorKind::InvalidArgument, QStringLiteral("value is outside the spin box range"));
    return [spin, number]() { spin->setValue(number); };
}

Write writeSlider(QSlider* slider, const QJsonObject& params)
{
    const int number = requireIntValue(params, slider->minimum(), slider->maximum());
    return [slider, number]() { slider->setValue(number); };
}

Write writeGroup(QGroupBox* group, const QJsonObject& params)
{
    if (!group->isCheckable()) fail(ErrorKind::InvalidArgument, QStringLiteral("Unsupported widget type"));
    const bool checked = requireBool(params);
    return [group, checked]() { group->setChecked(checked); };
}

template <typename ListT>
Write writeListSelection(ListT* list, const QJsonObject& params)
{
    if (!list->model()) fail(ErrorKind::InvalidArgument, QStringLiteral("Unsupported widget type"));
    const int row = requireIntValue(params, 0, list->model()->rowCount() - 1);
    const QPersistentModelIndex index(list->model()->index(row, 0));
    const auto usable = [list](const QPersistentModelIndex& item) {
        return item.isValid() && (item.flags() & Qt::ItemIsEnabled) && (item.flags() & Qt::ItemIsSelectable)
            && !list->isRowHidden(item.row());
    };
    if (!usable(index)) fail(ErrorKind::InvalidState, QStringLiteral("List item is hidden or disabled"));
    return [list, index, usable]() {
        if (!usable(index)) fail(ErrorKind::InvalidState, QStringLiteral("List item became hidden or disabled"));
        QPointer<QListView> guard(list);
        list->setCurrentIndex(index);
        if (!guard) return;
        if (QItemSelectionModel* sel = list->selectionModel()) {
            sel->select(index, QItemSelectionModel::ClearAndSelect);
        }
        if (guard) list->scrollTo(index);
    };
}

Write writeButton(QAbstractButton* button, const QJsonObject& params)
{
    if (!button->isCheckable()) fail(ErrorKind::InvalidArgument, QStringLiteral("Unsupported widget type"));
    const bool checked = requireBool(params);
    if (!checked && button->autoExclusive())
        fail(ErrorKind::InvalidArgument, QStringLiteral("Select another radio button instead"));
    return [button, checked]() { if (button->isChecked() != checked) button->click(); };
}

Write writeTabs(QTabWidget* tabs, const QJsonObject& params)
{
    const int index = requireIntValue(params, 0, tabs->count() - 1);
    if (!tabs->isTabEnabled(index) || !tabs->isTabVisible(index))
        fail(ErrorKind::InvalidState, QStringLiteral("Tab is hidden or disabled"));
    return [tabs, index]() {
        if (index >= tabs->count() || !tabs->isTabEnabled(index) || !tabs->isTabVisible(index))
            fail(ErrorKind::InvalidState, QStringLiteral("Tab became hidden or disabled"));
        tabs->setCurrentIndex(index);
    };
}

// ---- 型安全なアダプタ表 ----

struct Adapter {
    bool (*matches)(QWidget*);
    bool (*read)(QWidget*, int maxRows, QJsonObject&);   ///< nullptr なら読めない
    Write (*write)(QWidget*, const QJsonObject& params); ///< nullptr なら書けない
};

bool isBranchTreeView(QGraphicsView* view)
{
    return AutomationMeta::isBranchTreeView(view);
}

template <typename T,
          bool (*ReadFn)(T*, int, QJsonObject&) = nullptr,
          Write (*WriteFn)(T*, const QJsonObject&) = nullptr,
          bool (*ExtraPred)(T*) = nullptr>
struct WidgetAdapter {
    static bool matches(QWidget* w)
    {
        auto* typed = qobject_cast<T*>(w);
        if (!typed) return false;
        if constexpr (ExtraPred != nullptr) {
            return ExtraPred(typed);
        } else {
            return true;
        }
    }

    static bool read(QWidget* w, int maxRows, QJsonObject& obj)
    {
        if constexpr (ReadFn != nullptr) {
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
        if constexpr (WriteFn != nullptr) {
            return WriteFn(static_cast<T*>(w), params);
        } else {
            Q_UNUSED(w);
            Q_UNUSED(params);
            return {};
        }
    }

    static constexpr Adapter entry()
    {
        return {&matches, ReadFn != nullptr ? &read : nullptr, WriteFn != nullptr ? &write : nullptr};
    }
};

/// 上から順に当てはめる（QListWidget は QListView より先）
constexpr Adapter kAdapters[] = {
    WidgetAdapter<QColorDialog, &readColorDialog, &writeColorDialog>::entry(),
    WidgetAdapter<QMenu, &readMenu>::entry(),
    WidgetAdapter<QGraphicsView, &readGraphicsView, nullptr, &isBranchTreeView>::entry(),
    WidgetAdapter<QDockWidget, &readDock>::entry(),
    WidgetAdapter<ShogiView, &readBoard>::entry(),
    WidgetAdapter<QTableView, &readTable>::entry(),
    WidgetAdapter<QListWidget, &readListWidget, &writeListSelection<QListWidget>>::entry(),
    WidgetAdapter<QListView, nullptr, &writeListSelection<QListView>>::entry(),
    WidgetAdapter<QTreeWidget, &readTreeWidget>::entry(),
    WidgetAdapter<QComboBox, &readCombo, &writeCombo>::entry(),
    WidgetAdapter<QTabWidget, &readTabs, &writeTabs>::entry(),
    WidgetAdapter<QLabel, &readLabel>::entry(),
    WidgetAdapter<QLineEdit, &readLineEdit, &writeLineEdit>::entry(),
    WidgetAdapter<QTextEdit, &readPlainText<QTextEdit>, &writePlainText<QTextEdit>>::entry(),
    WidgetAdapter<QPlainTextEdit, &readPlainText<QPlainTextEdit>, &writePlainText<QPlainTextEdit>>::entry(),
    WidgetAdapter<QSpinBox, &readValueAndText<QSpinBox>, &writeSpin>::entry(),
    WidgetAdapter<QDoubleSpinBox, &readValueAndText<QDoubleSpinBox>, &writeDoubleSpin>::entry(),
    WidgetAdapter<QSlider, &readSlider, &writeSlider>::entry(),
    WidgetAdapter<QProgressBar, &readValueAndText<QProgressBar>>::entry(),
    WidgetAdapter<QGroupBox, &readGroup, &writeGroup>::entry(),
    WidgetAdapter<QAbstractButton, &readButton, &writeButton>::entry(),
};

const Adapter* adapterFor(QWidget* widget)
{
    for (const Adapter& adapter : kAdapters)
        if (adapter.matches(widget)) return &adapter;
    return nullptr;
}

} // namespace

bool describe(QWidget* widget, int maxRows, QJsonObject& obj)
{
    if (!widget || hasAccessInAncestors(widget, AutomationMeta::Access::Forbidden)) return false;
    const Adapter* adapter = adapterFor(widget);
    return adapter && adapter->read && adapter->read(widget, maxRows, obj);
}

std::function<void()> writer(QWidget* widget, const QJsonObject& params)
{
    const Adapter* adapter = adapterFor(widget);
    if (!adapter || !adapter->write) fail(ErrorKind::InvalidArgument, QStringLiteral("Unsupported widget type"));
    return adapter->write(widget, params);
}

} // namespace AutomationWidgetAdapters
