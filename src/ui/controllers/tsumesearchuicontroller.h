#ifndef TSUMESEARCHUICONTROLLER_H
#define TSUMESEARCHUICONTROLLER_H

/// @file tsumesearchuicontroller.h
/// @brief 詰み探索の開始ダイアログ表示・局面解決・セッション開始コントローラ

#include <QObject>
#include <optional>

#include "analysisoptions.h"

class AnalysisSession;
class KifuNavigationState;
class QWidget;

/**
 * @brief 詰み探索ダイアログの実行と、確定後の非同期探索開始を制御する UI コントローラ
 */
class TsumeSearchUiController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;
        const KifuNavigationState* navState = nullptr;
        AnalysisSession* analysisSession = nullptr;
    };

    explicit TsumeSearchUiController(const Deps& deps, QObject* parent = nullptr);
    ~TsumeSearchUiController() override;

    /// 表示中の局面に対する詰み探索用 position コマンド（局面が無ければ空）
    std::optional<UsiPosition> positionForMate() const;

public slots:
    /// 詰み探索ダイアログを開き、確定後に探索を開始する
    void startTsumeSearch();

private slots:
    void startPendingTsumeSearch();

private:
    Deps m_deps;
    std::optional<AnalysisOptions> m_pendingTsume;
};

#endif // TSUMESEARCHUICONTROLLER_H
