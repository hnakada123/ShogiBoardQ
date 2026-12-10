/// @file tsumesearchuicontroller.cpp
/// @brief 詰み探索の開始ダイアログ表示・局面解決・セッション開始コントローラの実装

#include "tsumesearchuicontroller.h"

#include <QCoreApplication>
#include <QTimer>

#include "analysissession.h"
#include "kifunavigationstate.h"
#include "matesearchposition.h"
#include "notificationpresenter.h"
#include "tsumeshogisearchdialog.h"

TsumeSearchUiController::TsumeSearchUiController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
}

TsumeSearchUiController::~TsumeSearchUiController() = default;

std::optional<UsiPosition> TsumeSearchUiController::positionForMate() const
{
    if (!m_deps.navState) return std::nullopt;
    return MateSearchPosition::forLine(m_deps.navState->currentRecordLine(), m_deps.navState->currentSfen());
}

void TsumeSearchUiController::startTsumeSearch()
{
    if (m_pendingTsume.has_value()) return;
    const std::optional<UsiPosition> position = positionForMate();
    if (!position) {
        NotificationPresenter::warning(
            m_deps.parentWidget,
            QCoreApplication::translate("AnalysisModule", "詰み探索"),
            QCoreApplication::translate(
                "AnalysisModule",
                "詰み探索用の局面（SFEN）が取得できません。棋譜を読み込むか局面を指定してください。"));
        return;
    }

    AnalysisOptions options;
    {
        TsumeShogiSearchDialog dialog(m_deps.parentWidget);
        if (dialog.exec() != QDialog::Accepted) return;
        const std::optional<EngineEntry> engine = dialog.engine();
        if (!engine) {
            NotificationPresenter::warning(
                m_deps.parentWidget,
                QCoreApplication::translate("AnalysisModule", "詰み探索"),
                QCoreApplication::translate("AnalysisModule", "詰み探索エンジンの選択が不正です。"));
            return;
        }
        options.mode = AnalysisOptions::Mode::Tsume;
        options.enginePath = engine->path;
        options.engineName = engine->name;
        options.position = *position;
        options.byoyomiMs = dialog.timeLimitMs();
    }
    m_pendingTsume = std::move(options);
    QTimer::singleShot(0, this, &TsumeSearchUiController::startPendingTsumeSearch);
}

void TsumeSearchUiController::startPendingTsumeSearch()
{
    if (!m_pendingTsume.has_value()) return;
    AnalysisOptions options = std::move(*m_pendingTsume);
    m_pendingTsume.reset();
    if (const std::optional<UsiPosition> livePosition = positionForMate()) {
        options.position = *livePosition;
    }
    if (m_deps.analysisSession) m_deps.analysisSession->start(options);
}
