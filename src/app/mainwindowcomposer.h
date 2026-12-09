#ifndef MAINWINDOWCOMPOSER_H
#define MAINWINDOWCOMPOSER_H

/// @file mainwindowcomposer.h
/// @brief MainWindow の 6 モジュールを依存順に組み立てる合成ルート

#include <QObject>
#include <functional>
#include <memory>

#include "analysismodule.h"
#include "appactivitystate.h"
#include "boardmodule.h"
#include "josekimodule.h"
#include "matchmodule.h"
#include "pendingdocumenteditors.h"
#include "recordmodule.h"
#include "shellmodule.h"

class EngineSlots;
class QMainWindow;
class QString;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief 6 つのドメインモジュール（Record / Board / Match / Analysis / Joseki / Shell）を組み立てる合成ルート
 *
 * 各モジュールは自身のサブシステム部品を std::unique_ptr で所有し、内部配線・メニュー配線を自己完結させる。
 * MainWindowComposer は宣言順（構築順）の逆順（LIFO）でモジュールを破棄することで、
 * ダミー QObject 親に頼らずコンパイル時に破棄順序を保証する。
 */
class MainWindowComposer : public QObject
{
    Q_OBJECT

public:
    MainWindowComposer(QMainWindow& window, Ui::MainWindow& ui, std::function<void()> quitWithoutConfirmation = {});
    ~MainWindowComposer() override;

    /// 起動手順を一括実行する（MainWindow コンストラクタから1回だけ呼ぶ）
    void compose();

    /// 終了手順（設定保存・エンジン終了）。2回目以降は何もしない
    void shutdown();

    /// 未保存の棋譜・定跡について閉じてよいか確認する
    [[nodiscard]] bool confirmClose();

    /// 自動化 API のサーバーを作って待ち受けを始める（1回だけ）
    void startAutomationServer(const QString& socketPath, bool restricted = false);

    AppActivityState& activity() { return m_activity; }
    const AppActivityState& activity() const { return m_activity; }

    RecordModule& record() { return *m_record; }
    const RecordModule& record() const { return *m_record; }
    BoardModule& board() { return *m_board; }
    const BoardModule& board() const { return *m_board; }
    MatchModule& match() { return *m_match; }
    const MatchModule& match() const { return *m_match; }
    AnalysisModule& analysis() { return *m_analysis; }
    const AnalysisModule& analysis() const { return *m_analysis; }
    JosekiModule& joseki() { return *m_joseki; }
    const JosekiModule& joseki() const { return *m_joseki; }
    ShellModule& shell() { return *m_shell; }
    const ShellModule& shell() const { return *m_shell; }

private:
    /// 6 モジュール本体とドックを生成する
    void buildModules();
    /// 各モジュールの UI コントローラと内部・メニュー配線を仕上げる
    void finishModuleSetup();
    /// モジュール間をまたぐシグナル接続のみを記述する
    void wireCrossModule();

    QMainWindow& m_window;
    Ui::MainWindow& m_ui;
    std::function<void()> m_quitWithoutConfirmation;

    // 共有基盤（最も長く生存し、全モジュール破棄後に解放される）
    AppActivityState m_activity;
    PendingDocumentEditors m_pendingEditors;
    std::unique_ptr<EngineSlots> m_engines;

    // 6 ドメインモジュール（構築順 = 依存の低い順、破棄順 = 逆順 LIFO: Shell -> Joseki -> Analysis -> Match -> Board -> Record）
    std::unique_ptr<RecordModule> m_record;
    std::unique_ptr<BoardModule> m_board;
    std::unique_ptr<MatchModule> m_match;
    std::unique_ptr<AnalysisModule> m_analysis;
    std::unique_ptr<JosekiModule> m_joseki;
    std::unique_ptr<ShellModule> m_shell;

    bool m_shutdownDone = false;
};

#endif // MAINWINDOWCOMPOSER_H
