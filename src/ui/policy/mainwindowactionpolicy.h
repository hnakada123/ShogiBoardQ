#ifndef MAINWINDOWACTIONPOLICY_H
#define MAINWINDOWACTIONPOLICY_H

/// @file mainwindowactionpolicy.h
/// @brief メインウィンドウの各 QAction に自動化 API の実行可否メタデータを付与する

namespace Ui {
class MainWindow;
}

namespace MainWindowActionPolicy {

/// メインウィンドウの全 QAction へ自動化 API の許可タグを付与する（未タグは既定で拒否）
void apply(Ui::MainWindow& ui);

} // namespace MainWindowActionPolicy

#endif // MAINWINDOWACTIONPOLICY_H
