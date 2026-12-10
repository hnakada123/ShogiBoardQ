/// @file filepickerrow.cpp
/// @brief ファイルパス入力欄＋「参照…」＋「クリア」ボタンをまとめた再利用ウィジェットの実装

#include "filepickerrow.h"
#include "automationmeta.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPushButton>

FilePickerRow::FilePickerRow(const Config& config, QWidget* parent)
    : QWidget(parent)
    , m_config(config)
    , m_saveMode(config.saveMode)
{
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);

    m_edit = new QLineEdit(this);
    if (!config.editObjectName.isEmpty()) m_edit->setObjectName(config.editObjectName);
    if (!config.placeholder.isEmpty()) m_edit->setPlaceholderText(config.placeholder);
    if (!config.toolTip.isEmpty()) m_edit->setToolTip(config.toolTip);

    m_browse = new QPushButton(config.browseLabel, this);
    if (!config.browseObjectName.isEmpty()) m_browse->setObjectName(config.browseObjectName);

    m_clear = new QPushButton(config.clearLabel, this);
    if (!config.clearObjectName.isEmpty()) m_clear->setObjectName(config.clearObjectName);

    // 自動化 API からファイルの場所を変えさせない（ここで選ぶファイルをアプリが読み書きする。
    // 例えば詰将棋生成の途中保存は、選んだ場所にフォルダを作って書く）
    AutomationMeta::setAccess(m_edit, AutomationMeta::Access::Forbidden);
    AutomationMeta::setAccess(m_browse, AutomationMeta::Access::Forbidden);
    AutomationMeta::setAccess(m_clear, AutomationMeta::Access::Forbidden);

    row->addWidget(m_edit, 1);
    row->addWidget(m_browse);
    row->addWidget(m_clear);

    connect(m_browse, &QPushButton::clicked, this, &FilePickerRow::onBrowseClicked);
    connect(m_clear, &QPushButton::clicked, this, &FilePickerRow::onClearClicked);
}

QString FilePickerRow::path() const
{
    return m_edit->text().trimmed();
}

void FilePickerRow::setPath(const QString& path)
{
    m_edit->setText(path);
}

void FilePickerRow::setEditable(bool editable)
{
    m_edit->setEnabled(editable);
    m_browse->setEnabled(editable);
    m_clear->setEnabled(editable);
}

void FilePickerRow::addTrailingWidget(QWidget* widget)
{
    if (!widget) return;
    if (auto* row = qobject_cast<QHBoxLayout*>(layout())) {
        row->addWidget(widget);
    }
}

void FilePickerRow::onBrowseClicked()
{
    const QString current = path();
    const QString initialDir = current.isEmpty()
        ? (m_config.defaultDir ? m_config.defaultDir() : QString())
        : QFileInfo(current).absolutePath();
    const QString title = (m_saveMode && !m_config.saveDialogTitle.isEmpty())
        ? m_config.saveDialogTitle
        : m_config.dialogTitle;
    const QString selected = m_saveMode
        ? QFileDialog::getSaveFileName(this, title, initialDir, m_config.filter)
        : QFileDialog::getOpenFileName(this, title, initialDir, m_config.filter);
    if (!selected.isEmpty()) m_edit->setText(selected);
}

void FilePickerRow::onClearClicked()
{
    m_edit->clear();
    emit cleared();
}
