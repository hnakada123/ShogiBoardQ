/// @file shortcutlistdialog.cpp
/// @brief キーボードショートカットの一覧の実装

#include "shortcutlistdialog.h"

#include "appsettings.h"
#include "dialogutils.h"

#include <QDialogButtonBox>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QRegularExpression>
#include <QScrollArea>
#include <QVBoxLayout>

namespace {
/// メニューの文字から、アクセスキーの印（「(&F)」・「&」）と末尾の「…」を除いた名前
QString plainName(QString text)
{
    static const QRegularExpression accessKey(QStringLiteral("\\(&\\w\\)"));
    text.remove(accessKey);
    text.remove(QLatin1Char('&'));
    while (text.endsWith(QChar(0x2026)) || text.endsWith(QLatin1Char('.'))) text.chop(1);
    return text;
}

QLabel* plainLabel(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);
    return label;
}
} // namespace

ShortcutListDialog::ShortcutListDialog(const QList<Section>& sections, QWidget* parent)
    : AppDialog(parent)
{
    setObjectName(QStringLiteral("shortcutListDialog"));
    setWindowTitle(tr("キーボードショートカット一覧"));

    auto* page = new QWidget(this);
    auto* grid = new QGridLayout(page);
    grid->setHorizontalSpacing(24);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(0, 1);
    int row = 0;
    for (const Section& section : sections) {
        if (section.rows.isEmpty()) continue;
        QLabel* title = plainLabel(plainName(section.title), page);
        QFont bold = title->font();
        bold.setBold(true);
        title->setFont(bold);
        if (row > 0) grid->setRowMinimumHeight(row++, 6);
        grid->addWidget(title, row++, 0, 1, 2);
        for (const Row& entry : section.rows) {
            QLabel* name = plainLabel(plainName(entry.text), page);
            name->setIndent(12);
            grid->addWidget(name, row, 0);
            grid->addWidget(plainLabel(entry.keys, page), row, 1);
            ++row;
        }
    }
    grid->setRowStretch(row, 1);

    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("shortcutListScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(page);
    DialogUtils::fitScrollAreaWidth(scroll);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* root = contentLayout();
    root->addWidget(scroll, 1);
    root->addWidget(buttons);
    setupFontScale(AppSettings::shortcutListDialogFontSize, {AppSettings::shortcutListDialogSize});
}
