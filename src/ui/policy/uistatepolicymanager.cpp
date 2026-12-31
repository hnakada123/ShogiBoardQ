/// @file uistatepolicymanager.cpp
/// @brief AppCapabilities を各 UI 要素へ投影するマネージャの実装

#include "uistatepolicymanager.h"

#include "appcapabilities.h"
#include "operationpolicy.h"
#include "ui_mainwindow.h"

#include <QAction>

namespace {

using E = UiStatePolicyManager::UiElement;
using Cap = AppCapabilities;

enum class Off { Disable, Hide };

/// 各 UI 要素と AppCapabilities フラグの 1 対 1 投影定義
struct Projection {
    E element;
    bool Cap::* flag;
    Off off;
};

// 並びは UiElement の宣言順（下の static_assert で確かめる）
constexpr Projection kProjections[] = {
    // --- ファイルメニュー ---
    {E::FileNew,                 &Cap::canStartNewGame,           Off::Disable},
    {E::FileOpen,                &Cap::canReplaceRecord,          Off::Disable},
    {E::FileKifuLibrary,         &Cap::canBrowseRecord,           Off::Disable},
    {E::FileSave,                &Cap::canSaveRecord,             Off::Disable},
    {E::FileSaveAs,              &Cap::canSaveRecord,             Off::Disable},
    {E::FileSaveBoardImage,      &Cap::canExportImage,            Off::Disable},
    {E::FileSaveEvalGraph,       &Cap::canExportImage,            Off::Disable},
    {E::FileQuit,                &Cap::canQuit,                   Off::Disable},
    // --- 編集メニュー ---
    {E::EditCopyKifu,            &Cap::canCopyKifu,               Off::Disable},
    {E::EditCopyPosition,        &Cap::canCopyPosition,           Off::Disable},
    {E::EditPasteKifu,           &Cap::canReplaceRecord,          Off::Disable},
    {E::EditSfenViewer,          &Cap::canReplaceRecord,          Off::Disable},
    {E::EditCopyBoardImage,      &Cap::canExportImage,            Off::Disable},
    {E::EditCopyEvalGraphImage,  &Cap::canExportImage,            Off::Disable},
    {E::EditStartPosition,       &Cap::canStartPositionEdit,      Off::Hide},
    {E::EditEndPosition,         &Cap::isPositionEditing,         Off::Hide},
    {E::EditSetHirate,           &Cap::isPositionEditing,         Off::Hide},
    {E::EditSetTsume,            &Cap::isPositionEditing,         Off::Hide},
    {E::EditReturnAllToStand,    &Cap::isPositionEditing,         Off::Hide},
    {E::EditChangeTurn,          &Cap::isPositionEditing,         Off::Hide},
    // --- 対局メニュー ---
    {E::GameStart,               &Cap::canStartLocalGame,         Off::Disable},
    {E::GameCoach,               &Cap::canCoach,                  Off::Disable},
    {E::GameCsa,                 &Cap::canStartCsaGame,           Off::Disable},
    {E::GameP2p,                 &Cap::canOpenP2pWindow,          Off::Disable},
    {E::GameResign,              &Cap::canResign,                 Off::Disable},
    {E::GameUndo,                &Cap::canUndoMove,               Off::Disable},
    {E::GameMakeImmediate,       &Cap::canMakeImmediateMove,      Off::Disable},
    {E::GameBreakOff,            &Cap::canBreakOff,               Off::Disable},
    {E::GameResume,              &Cap::canResumeGame,             Off::Disable},
    {E::GameAnalyzeKifu,         &Cap::canStartKifuAnalysis,      Off::Disable},
    {E::GameCancelAnalysis,      &Cap::canCancelKifuAnalysis,     Off::Disable},
    {E::GameTsumeSearch,         &Cap::canStartTsumeSearch,       Off::Disable},
    {E::GameStopTsumeSearch,     &Cap::canStopTsumeSearch,        Off::Disable},
    {E::GameTsumePlay,           &Cap::canOpenTsumePlay,          Off::Disable},
    {E::GameTsumeshogiGenerator, &Cap::canOpenTsumeshogiGenerator, Off::Disable},
    {E::GameJosekiStudy,         &Cap::canOpenJosekiStudy,        Off::Disable},
    {E::GameMistakeReview,       &Cap::canOpenJosekiStudy,        Off::Disable},
    {E::GameJishogiScore,        &Cap::canShowJishogiScore,       Off::Disable},
    {E::GameNyugyokuDeclaration, &Cap::canDeclareNyugyoku,        Off::Disable},
    // --- 設定メニュー ---
    {E::SettingsEngine,          &Cap::canEditEngineSettings,     Off::Disable},
    {E::SettingsReset,           &Cap::canResetSettings,          Off::Disable},
    // --- ウィジェット ---
    {E::WidgetNavigation,        &Cap::canBrowseRecord,           Off::Disable},
    {E::WidgetConsiderationStart,&Cap::canStartConsideration,     Off::Disable},
    {E::WidgetJosekiExpand,      &Cap::canEditRecord,             Off::Disable},
    {E::WidgetRecordAnnotation,  &Cap::canAnnotateRecord,         Off::Disable},
};

constexpr bool projectionsFollowDeclarationOrder()
{
    constexpr int count = static_cast<int>(E::Count);
    if (static_cast<int>(sizeof(kProjections) / sizeof(kProjections[0])) != count) return false;
    for (int i = 0; i < count; ++i) {
        if (static_cast<int>(kProjections[i].element) != i) return false;
    }
    return true;
}
static_assert(projectionsFollowDeclarationOrder(),
              "kProjections must list every UiElement in declaration order");

/// メニュー項目と UI 要素の対応（1 つの要素が複数の項目をまとめることがある）
struct ActionBinding {
    E element;
    QAction* Ui::MainWindow::* action;
};

constexpr ActionBinding kActions[] = {
    {E::FileNew,                 &Ui::MainWindow::actionNewGame},
    {E::FileOpen,                &Ui::MainWindow::actionOpenKifuFile},
    {E::FileKifuLibrary,         &Ui::MainWindow::actionKifuLibrary},
    {E::FileSave,                &Ui::MainWindow::actionSave},
    {E::FileSaveAs,              &Ui::MainWindow::actionSaveAs},
    {E::FileSaveBoardImage,      &Ui::MainWindow::actionSaveBoardImage},
    {E::FileSaveEvalGraph,       &Ui::MainWindow::actionSaveEvaluationGraph},
    {E::FileQuit,                &Ui::MainWindow::actionQuit},
    {E::EditCopyKifu,            &Ui::MainWindow::actionCopyKIF},
    {E::EditCopyKifu,            &Ui::MainWindow::actionCopyKI2},
    {E::EditCopyKifu,            &Ui::MainWindow::actionCopyCSA},
    {E::EditCopyKifu,            &Ui::MainWindow::actionCopyJKF},
    {E::EditCopyKifu,            &Ui::MainWindow::actionCopyUSIAll},
    {E::EditCopyKifu,            &Ui::MainWindow::actionCopyUSEN},
    {E::EditCopyPosition,        &Ui::MainWindow::actionCopyUSICurrent},
    {E::EditCopyPosition,        &Ui::MainWindow::actionCopySFEN},
    {E::EditCopyPosition,        &Ui::MainWindow::actionCopyBOD},
    {E::EditPasteKifu,           &Ui::MainWindow::actionPasteKifu},
    {E::EditSfenViewer,          &Ui::MainWindow::actionSfenCollectionViewer},
    {E::EditCopyBoardImage,      &Ui::MainWindow::actionCopyBoardToClipboard},
    {E::EditCopyEvalGraphImage,  &Ui::MainWindow::actionCopyEvalGraphToClipboard},
    {E::EditStartPosition,       &Ui::MainWindow::actionStartEditPosition},
    {E::EditEndPosition,         &Ui::MainWindow::actionEndEditPosition},
    {E::EditSetHirate,           &Ui::MainWindow::actionSetHiratePosition},
    {E::EditSetTsume,            &Ui::MainWindow::actionSetTsumePosition},
    {E::EditReturnAllToStand,    &Ui::MainWindow::actionReturnAllPiecesToStand},
    {E::EditChangeTurn,          &Ui::MainWindow::actionChangeTurn},
    {E::GameStart,               &Ui::MainWindow::actionStartGame},
    {E::GameCoach,               &Ui::MainWindow::actionCoach},
    {E::GameCsa,                 &Ui::MainWindow::actionCSA},
    {E::GameP2p,                 &Ui::MainWindow::actionP2pGame},
    {E::GameResign,              &Ui::MainWindow::actionResign},
    {E::GameUndo,                &Ui::MainWindow::actionUndoMove},
    {E::GameMakeImmediate,       &Ui::MainWindow::actionMakeImmediateMove},
    {E::GameBreakOff,            &Ui::MainWindow::actionBreakOffGame},
    {E::GameResume,              &Ui::MainWindow::actionResumeGame},
    {E::GameAnalyzeKifu,         &Ui::MainWindow::actionAnalyzeKifu},
    {E::GameCancelAnalysis,      &Ui::MainWindow::actionCancelAnalyzeKifu},
    {E::GameTsumeSearch,         &Ui::MainWindow::actionTsumeShogiSearch},
    {E::GameStopTsumeSearch,     &Ui::MainWindow::actionStopTsumeSearch},
    {E::GameTsumePlay,           &Ui::MainWindow::actionTsumePlay},
    {E::GameTsumeshogiGenerator, &Ui::MainWindow::actionTsumeshogiGenerator},
    {E::GameJosekiStudy,         &Ui::MainWindow::actionJosekiStudy},
    {E::GameMistakeReview,       &Ui::MainWindow::actionMistakeReview},
    {E::GameJishogiScore,        &Ui::MainWindow::actionJishogiScore},
    {E::GameNyugyokuDeclaration, &Ui::MainWindow::actionNyugyokuDeclaration},
    {E::SettingsEngine,          &Ui::MainWindow::actionEngineSettings},
    {E::SettingsReset,           &Ui::MainWindow::actionResetSettings},
};

void applyActionPolicy(QAction* action, UiStatePolicyManager::Policy policy)
{
    if (!action) return;
    action->setVisible(policy != UiStatePolicyManager::Policy::Hidden);
    if (policy != UiStatePolicyManager::Policy::Hidden)
        action->setEnabled(policy == UiStatePolicyManager::Policy::Enabled);
}

} // namespace

UiStatePolicyManager::UiStatePolicyManager(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.activity);
    connect(m_deps.activity, &AppActivityState::changed, this, &UiStatePolicyManager::refreshActivity);
    refreshActivity();
}

AppCapabilities UiStatePolicyManager::computeCapabilities() const
{
    return OperationPolicy::resolveCapabilities(m_deps.policy, m_deps.activity);
}

UiStatePolicyManager::Policy UiStatePolicyManager::policyFor(UiElement element) const
{
    return policyFor(element, computeCapabilities());
}

UiStatePolicyManager::Policy UiStatePolicyManager::policyFor(UiElement element, const AppCapabilities& caps) const
{
#ifndef SBQ_ENABLE_P2P
    // P2P対局を含まないビルドでは項目を出さない
    if (element == UiElement::GameP2p) return Policy::Hidden;
#endif
    if (element == UiElement::Count) return Policy::Disabled;
    const Projection& proj = kProjections[static_cast<int>(element)];
    if (caps.*(proj.flag)) return Policy::Enabled;
    return proj.off == Off::Hide ? Policy::Hidden : Policy::Disabled;
}

bool UiStatePolicyManager::isEnabled(UiElement element) const
{
    return policyFor(element) == Policy::Enabled;
}

void UiStatePolicyManager::syncWidgetPolicies()
{
    const AppCapabilities caps = computeCapabilities();
    for (const UiElement element : {UiElement::WidgetNavigation,
                                    UiElement::WidgetConsiderationStart,
                                    UiElement::WidgetJosekiExpand}) {
        applyPolicy(element, policyFor(element, caps));
    }
}

void UiStatePolicyManager::refreshActivity()
{
    const AppCapabilities caps = computeCapabilities();
    for (int i = 0; i < static_cast<int>(UiElement::Count); ++i) {
        const auto element = static_cast<UiElement>(i);
        applyPolicy(element, policyFor(element, caps));
    }
}

void UiStatePolicyManager::refreshResumeAvailability()
{
    applyPolicy(UiElement::GameResume, policyFor(UiElement::GameResume));
}

void UiStatePolicyManager::refreshRecordEditAvailability()
{
    applyPolicy(UiElement::WidgetJosekiExpand, policyFor(UiElement::WidgetJosekiExpand));
}

void UiStatePolicyManager::applyPolicy(UiElement element, Policy policy)
{
    if (m_deps.ui) {
        for (const ActionBinding& binding : kActions) {
            if (binding.element == element) applyActionPolicy(m_deps.ui->*(binding.action), policy);
        }
    }

    const bool enabled = (policy == Policy::Enabled);
    switch (element) {
    case UiElement::WidgetNavigation:
        emit navigationEnabledChanged(enabled);
        break;
    case UiElement::WidgetConsiderationStart:
        emit considerationStartEnabledChanged(enabled);
        break;
    case UiElement::WidgetJosekiExpand:
        emit recordEditEnabledChanged(enabled);
        break;
    case UiElement::WidgetRecordAnnotation:
        emit recordAnnotationEnabledChanged(enabled);
        break;
    default:
        break;
    }
}
