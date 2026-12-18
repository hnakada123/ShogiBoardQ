#ifndef MAINWINDOWCOMPOSER_H
#define MAINWINDOWCOMPOSER_H

/// @file mainwindowcomposer.h
/// @brief Layer 1（AppCoreServices）と Layer 2（6 モジュール）を 2 層 DAG 順に組み立てる合成ルート

#include <QObject>
#include <functional>
#include <memory>

#include "analysismodule.h"
#include "appactivitystate.h"
#include "appcoreservices.h"
#include "boardmodule.h"
#include "josekimodule.h"
#include "matchmodule.h"
#include "recordmodule.h"
#include "shellmodule.h"

class QMainWindow;
class QString;

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

/**
 * @brief Layer 1（AppCoreServices）と Layer 2（Record / Board / Analysis / Match / Joseki / Shell）を組み立てる合成ルート
 *
 * 各モジュールは単一コンストラクタで自己完結し、宣言順（厳密トポロジカル順）の逆順（LIFO）で破棄されるため、
 * すべての非所有ポインタ参照が破棄時まで有効であることが構造的に保証される。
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
    void startAutomationServer(const QString& socketPath, bool restricted = true);

    AppActivityState& activity() { return m_core->activity(); }
    const AppActivityState& activity() const { return m_core->activity(); }
    AppCoreServices& core() { return *m_core; }
    const AppCoreServices& core() const { return *m_core; }

    RecordModule& record() { return *m_record; }
    const RecordModule& record() const { return *m_record; }
    BoardModule& board() { return *m_board; }
    const BoardModule& board() const { return *m_board; }
    AnalysisModule& analysis() { return *m_analysis; }
    const AnalysisModule& analysis() const { return *m_analysis; }
    MatchModule& match() { return *m_match; }
    const MatchModule& match() const { return *m_match; }
    JosekiModule& joseki() { return *m_joseki; }
    const JosekiModule& joseki() const { return *m_joseki; }
    ShellModule& shell() { return *m_shell; }
    const ShellModule& shell() const { return *m_shell; }

private:
    /// Layer 1 基盤と Layer 2 の 6 モジュールを単一コンストラクタでトポロジカル順に生成する
    void buildModules();
    /// 各モジュールの内部配線・メニュー配線と UI 状態ポリシー投影・モジュール間接続を行う
    void wireModules();
    /// UI 状態ポリシー（UiStatePolicyManager）から各パネルの操作可否への投影を結ぶ
    void wireUiPolicyProjections();
    /// モジュール間をまたぐシグナル接続のみを記述する
    void wireCrossModule();

    QMainWindow& m_window;
    Ui::MainWindow& m_ui;
    std::function<void()> m_quitWithoutConfirmation;

    // Layer 1（共有サービス基盤: 最初に構築され、全 Layer 2 モジュール破棄後に解放）
    std::unique_ptr<AppCoreServices> m_core;

    // Layer 2（6 ドメインモジュール: 厳密トポロジカル順構築、逆順 LIFO 破棄）
    // 構築順: Core -> Record -> Board -> Analysis -> Match -> Joseki -> Shell
    // 破棄順: Shell -> Joseki -> Match -> Analysis -> Board -> Record -> Core
    std::unique_ptr<RecordModule> m_record;
    std::unique_ptr<BoardModule> m_board;
    std::unique_ptr<AnalysisModule> m_analysis;
    std::unique_ptr<MatchModule> m_match;
    std::unique_ptr<JosekiModule> m_joseki;
    std::unique_ptr<ShellModule> m_shell;

    bool m_shutdownDone = false;
};

#endif // MAINWINDOWCOMPOSER_H
