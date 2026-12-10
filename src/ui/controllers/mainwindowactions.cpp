/// @file mainwindowactions.cpp
/// @brief 複数の部品にまたがる利用者の操作

#include "mainwindowactions.h"

#include "analysissession.h"
#include "engineslots.h"
#include "kifufilecontroller.h"
#include "localgameuicontroller.h"
#include "matchcommandcontroller.h"
#include "positioneditsession.h"
#include "sessionresetcoordinator.h"
#include "sfenutils.h"

#include <QCoreApplication>
#include <QWidget>

MainWindowActions::MainWindowActions(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.window && m_deps.matchCommands && m_deps.localGameUi && m_deps.positionEdit
             && m_deps.kifuFileController && m_deps.reset && m_deps.analysis);
}

void MainWindowActions::beginPositionEditing()
{
    // 編集を始めると棋譜は開始局面だけになるため、未保存の棋譜は先に保存するか確認する。
    // やめたときは中断した対局も残す
    if (!m_deps.kifuFileController->confirmDiscardUnsaved()) return;
    m_deps.localGameUi->discardInterruptedGame();
    m_deps.positionEdit->begin();
}

void MainWindowActions::resetRecordForEditedPosition(const QString& sfen)
{
    m_deps.reset->resetToNewRecord(sfen);
}

void MainWindowActions::resetToInitialState()
{
    if (!m_deps.kifuFileController->confirmDiscardUnsaved()) return;
    startNewRecord();
}

void MainWindowActions::startNewRecord()
{
    // 動作状態は、止めた検討・通信対局・解析がそれぞれ手放す（「新規」は待機中と、通信対局の局と局の間だけ）
    if (m_deps.analysis) m_deps.analysis->stop();
    m_deps.matchCommands->abandonChannels();
    m_deps.localGameUi->abandonLocalGame();
    // 対局・棋譜解析のエンジンも止める（思考情報の表示は作り直しで消す）
    if (m_deps.engines) m_deps.engines->destroyEngines(false);
    // 前の対局者・持ち時間・上書き保存先も残さない（対局情報の対局者名は空になり、盤には「先手」「後手」と補って出す）
    m_deps.reset->resetToNewRecord(SfenUtils::hirateSfen());
}

void MainWindowActions::requestQuit()
{
    // 閉じる確認と終了処理は MainWindow::closeEvent が行う
    if (m_deps.window->close()) QCoreApplication::quit();
}
