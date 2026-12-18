/// @file automationwidgetadapters_read.cpp
/// @brief 自動化 API の標準 Qt ウィジェット読取アダプタ実装

#include "automationwidgetadapters_internal.h"

#include "automationmeta.h"
#include "automationwidgetadapters.h"

#include <QAbstractButton>
#include <QAbstractItemModel>
#include <QColorDialog>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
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

namespace AutomationWidgetAdapters::Detail {

namespace {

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

template <typename EditT>
bool readPlainText(EditT* edit, QJsonObject& obj)
{
    obj[QStringLiteral("text")] = !AutomationWidgetAdapters::isSensitive(edit)
                                      ? edit->toPlainText()
                                      : QStringLiteral("*****");
    return true;
}

template <typename WidgetT>
bool readValueAndText(WidgetT* widget, QJsonObject& obj)
{
    obj[QStringLiteral("value")] = widget->value();
    obj[QStringLiteral("text")] = widget->text();
    return true;
}

} // namespace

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

bool readDock(QDockWidget* dock, int, QJsonObject& obj)
{
    obj[QStringLiteral("text")] = dock->windowTitle();
    obj[QStringLiteral("floating")] = dock->isFloating();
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
    if (AutomationWidgetAdapters::isSensitive(label)) {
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
    obj[QStringLiteral("text")] = !AutomationWidgetAdapters::isSensitive(edit)
                                      ? edit->text()
                                      : QStringLiteral("*****");
    obj[QStringLiteral("placeholder")] = edit->placeholderText();
    return true;
}

bool readTextEdit(QTextEdit* edit, int, QJsonObject& obj)
{
    return readPlainText(edit, obj);
}

bool readPlainTextEdit(QPlainTextEdit* edit, int, QJsonObject& obj)
{
    return readPlainText(edit, obj);
}

bool readSpinBox(QSpinBox* widget, int, QJsonObject& obj)
{
    return readValueAndText(widget, obj);
}

bool readDoubleSpinBox(QDoubleSpinBox* widget, int, QJsonObject& obj)
{
    return readValueAndText(widget, obj);
}

bool readProgressBar(QProgressBar* widget, int, QJsonObject& obj)
{
    return readValueAndText(widget, obj);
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

} // namespace AutomationWidgetAdapters::Detail
