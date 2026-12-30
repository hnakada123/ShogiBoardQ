#ifndef SHORTCUTLISTDIALOG_H
#define SHORTCUTLISTDIALOG_H

/// @file shortcutlistdialog.h
/// @brief キーボードショートカットの一覧

#include <QList>
#include <QString>

#include "appdialog.h"

/**
 * @brief キーボードショートカットを、メニューごとの見出しで並べて見せるダイアログ
 *
 * 一覧は開く側（DialogLauncher）が主画面の QAction から作って渡すので、キーを変えてもここは直さない。
 */
class ShortcutListDialog : public AppDialog
{
    Q_OBJECT

public:
    struct Row {
        QString text;   ///< 操作の名前（メニューの文字のまま渡してよい。「&」と末尾の「…」は出さない）
        QString keys;   ///< キー（「Ctrl+S」）
    };
    struct Section {
        QString title;
        QList<Row> rows;
    };

    explicit ShortcutListDialog(const QList<Section>& sections, QWidget* parent = nullptr);
};

#endif // SHORTCUTLISTDIALOG_H
