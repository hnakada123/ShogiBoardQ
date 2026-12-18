/// @file automationwidgetadapters_write.cpp
/// @brief 自動化 API の標準 Qt ウィジェット書込アダプタ実装

#include "automationwidgetadapters_internal.h"

#include "automationinput.h"
#include "automationparams.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QApplication>
#include <QColorDialog>
#include <QComboBox>
#include <QCompleter>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPersistentModelIndex>
#include <QPlainTextEdit>
#include <QPointer>
#include <QSlider>
#include <QSpinBox>
#include <QTabWidget>
#include <QTextEdit>

#include <cmath>

namespace AutomationWidgetAdapters::Detail {

namespace {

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

template <typename EditT>
Write writePlainText(EditT* edit, const QJsonObject& params)
{
    if (edit->isReadOnly()) fail(ErrorKind::InvalidState, QStringLiteral("Text field is read-only"));
    const QString text = requireText(params);
    if (text.size() > kMaxPlainTextLength) {
        fail(ErrorKind::InvalidArgument, QStringLiteral("Text exceeds the field limit"));
    }
    return [edit, text]() {
        if (edit->isReadOnly()) fail(ErrorKind::InvalidState, QStringLiteral("Text field became read-only"));
        edit->setPlainText(text);
    };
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

} // namespace

Write writeColorDialog(QColorDialog* picker, const QJsonObject& params)
{
    const QJsonValue value = valueOf(params);
    const QColor color(value.toString());
    if (!value.isString() || !color.isValid()) {
        fail(ErrorKind::InvalidArgument, QStringLiteral("value must be a valid color"));
    }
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
        if (guard && lineEdit->completer() && lineEdit->completer()->popup()) {
            lineEdit->completer()->popup()->hide();
        }
        if (submit && guard) {
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(lineEdit, &enter);
        }
    };
}

Write writeTextEdit(QTextEdit* edit, const QJsonObject& params)
{
    return writePlainText(edit, params);
}

Write writePlainTextEdit(QPlainTextEdit* edit, const QJsonObject& params)
{
    return writePlainText(edit, params);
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
    if (!value.isDouble() || !std::isfinite(number) || number < spin->minimum() || number > spin->maximum()) {
        fail(ErrorKind::InvalidArgument, QStringLiteral("value is outside the spin box range"));
    }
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

Write writeListWidget(QListWidget* list, const QJsonObject& params)
{
    return writeListSelection(list, params);
}

Write writeListView(QListView* list, const QJsonObject& params)
{
    return writeListSelection(list, params);
}

Write writeButton(QAbstractButton* button, const QJsonObject& params)
{
    if (!button->isCheckable()) fail(ErrorKind::InvalidArgument, QStringLiteral("Unsupported widget type"));
    const bool checked = requireBool(params);
    if (!checked && button->autoExclusive()) {
        fail(ErrorKind::InvalidArgument, QStringLiteral("Select another radio button instead"));
    }
    return [button, checked]() { if (button->isChecked() != checked) button->click(); };
}

Write writeTabs(QTabWidget* tabs, const QJsonObject& params)
{
    const int index = requireIntValue(params, 0, tabs->count() - 1);
    if (!tabs->isTabEnabled(index) || !tabs->isTabVisible(index)) {
        fail(ErrorKind::InvalidState, QStringLiteral("Tab is hidden or disabled"));
    }
    return [tabs, index]() {
        if (index >= tabs->count() || !tabs->isTabEnabled(index) || !tabs->isTabVisible(index)) {
            fail(ErrorKind::InvalidState, QStringLiteral("Tab became hidden or disabled"));
        }
        tabs->setCurrentIndex(index);
    };
}

} // namespace AutomationWidgetAdapters::Detail
