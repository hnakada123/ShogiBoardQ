#ifndef AUTOMATIONWIDGETADAPTERS_INTERNAL_H
#define AUTOMATIONWIDGETADAPTERS_INTERNAL_H

/// @file automationwidgetadapters_internal.h
/// @brief 自動化 API のウィジェットアダプタ内部宣言（読取・書込・アプリ固有アダプタ共有）

#include "automationdispatcher.h"

#include <QJsonObject>
#include <QString>
#include <QtGlobal>

#include <functional>

class QAbstractButton;
class QColorDialog;
class QComboBox;
class QDockWidget;
class QDoubleSpinBox;
class QGraphicsView;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListView;
class QListWidget;
class QMenu;
class QPlainTextEdit;
class QProgressBar;
class QSlider;
class QSpinBox;
class QTabWidget;
class QTableView;
class QTextEdit;
class QTreeWidget;
class ShogiView;

namespace AutomationWidgetAdapters::Detail {

using Write = std::function<void()>;

/// 複数行テキスト入力欄（QTextEdit / QPlainTextEdit）への書き込み文字数上限（128 Ki 文字）
inline constexpr qsizetype kMaxPlainTextLength = 131072;

[[noreturn]] inline void fail(ErrorKind kind, const QString& message)
{
    throw AutomationError(kind, message);
}

// ---- 標準ウィジェット読取（automationwidgetadapters_read.cpp） ----
bool readColorDialog(QColorDialog* picker, int maxRows, QJsonObject& obj);
bool readMenu(QMenu* menu, int maxRows, QJsonObject& obj);
bool readDock(QDockWidget* dock, int maxRows, QJsonObject& obj);
bool readTable(QTableView* view, int maxRows, QJsonObject& obj);
bool readListWidget(QListWidget* list, int maxRows, QJsonObject& obj);
bool readTreeWidget(QTreeWidget* tree, int maxRows, QJsonObject& obj);
bool readCombo(QComboBox* combo, int maxRows, QJsonObject& obj);
bool readTabs(QTabWidget* tabs, int maxRows, QJsonObject& obj);
bool readLabel(QLabel* label, int maxRows, QJsonObject& obj);
bool readLineEdit(QLineEdit* edit, int maxRows, QJsonObject& obj);
bool readTextEdit(QTextEdit* edit, int maxRows, QJsonObject& obj);
bool readPlainTextEdit(QPlainTextEdit* edit, int maxRows, QJsonObject& obj);
bool readSpinBox(QSpinBox* widget, int maxRows, QJsonObject& obj);
bool readDoubleSpinBox(QDoubleSpinBox* widget, int maxRows, QJsonObject& obj);
bool readProgressBar(QProgressBar* widget, int maxRows, QJsonObject& obj);
bool readSlider(QSlider* slider, int maxRows, QJsonObject& obj);
bool readGroup(QGroupBox* group, int maxRows, QJsonObject& obj);
bool readButton(QAbstractButton* button, int maxRows, QJsonObject& obj);

// ---- 標準ウィジェット書込（automationwidgetadapters_write.cpp） ----
Write writeColorDialog(QColorDialog* picker, const QJsonObject& params);
Write writeCombo(QComboBox* combo, const QJsonObject& params);
Write writeLineEdit(QLineEdit* lineEdit, const QJsonObject& params);
Write writeTextEdit(QTextEdit* edit, const QJsonObject& params);
Write writePlainTextEdit(QPlainTextEdit* edit, const QJsonObject& params);
Write writeSpin(QSpinBox* spin, const QJsonObject& params);
Write writeDoubleSpin(QDoubleSpinBox* spin, const QJsonObject& params);
Write writeSlider(QSlider* slider, const QJsonObject& params);
Write writeGroup(QGroupBox* group, const QJsonObject& params);
Write writeListWidget(QListWidget* list, const QJsonObject& params);
Write writeListView(QListView* list, const QJsonObject& params);
Write writeButton(QAbstractButton* button, const QJsonObject& params);
Write writeTabs(QTabWidget* tabs, const QJsonObject& params);

// ---- アプリ固有アダプタ（automationwidgetadapters_app.cpp） ----
bool isBranchTreeView(QGraphicsView* view);
bool readGraphicsView(QGraphicsView* graphics, int maxRows, QJsonObject& obj);
bool readBoard(ShogiView* board, int maxRows, QJsonObject& obj);

} // namespace AutomationWidgetAdapters::Detail

#endif // AUTOMATIONWIDGETADAPTERS_INTERNAL_H
