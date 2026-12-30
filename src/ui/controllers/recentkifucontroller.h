#ifndef RECENTKIFUCONTROLLER_H
#define RECENTKIFUCONTROLLER_H

/// @file recentkifucontroller.h
/// @brief 「ファイル」→「最近開いた棋譜」のメニュー

#include <QObject>

#include "recentfilelist.h"

class KifuFileController;
class QMenu;
class QWidget;
class RecentFilesMenu;

/**
 * @brief 利用者が開いた・保存した棋譜ファイルを覚え、メニューから開き直せるようにする
 *
 * 一覧（新しい順に kLimit 件）は設定に保存する。終局の自動保存は数えない（棋譜ライブラリで探せる。
 * 連続対局で一覧が入れ替わらないように）。
 */
class RecentKifuController : public QObject
{
    Q_OBJECT

public:
    static constexpr int kLimit = 10;

    /// menu の中身を作り、files の知らせを受けて更新する（どれも必須。所有しない）
    RecentKifuController(QMenu* menu, KifuFileController* files, QWidget* dialogParent, QObject* parent = nullptr);

private slots:
    void onFileUsed(const QString& filePath);
    void onFileTriggered(const QString& filePath);
    void onClearTriggered();

private:
    void publish();

    KifuFileController* m_files;
    QWidget* m_dialogParent;
    RecentFilesMenu* m_menu;
    RecentFileList m_recent{kLimit};
};

#endif // RECENTKIFUCONTROLLER_H
