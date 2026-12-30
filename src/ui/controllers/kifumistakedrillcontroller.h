#ifndef KIFUMISTAKEDRILLCONTROLLER_H
#define KIFUMISTAKEDRILLCONTROLLER_H

/// @file kifumistakedrillcontroller.h
/// @brief 棋譜解析結果から悪手・疑問手・詰み逃し局面を抽出し、実戦やり直しドリルとして出題するコントローラ

#include <QList>
#include <QObject>
#include <QString>

#include "josekireview.h"
#include "kifuanalysisfilter.h"

class AnalysisResultsPanel;
class AppActivityState;
class JosekiStudyUiController;
class KifuAnalysisListModel;
class MistakeReviewController;
class OperationPolicy;
class QMenu;
class QWidget;
struct KifuAnalysisRow;

/**
 * @brief 棋譜解析結果モデルから 1 局面 1 問のやり直しドリルを構築し、JosekiStudyUiController 経由で起動する
 *
 * 解析結果パネル上部の「復習ドリル…」ボタン（範囲選択ポップアップメニュー）と、
 * 結果テーブルの右クリックコンテキストメニュー（「この手をドリルで解き直す」等）を受け持つ。
 * 出題データは起動時点で値コピーするため、ドリル中にメイン画面の棋譜を置き換えても安全に動作する。
 */
class KifuMistakeDrillController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;                      ///< メニュー・通知の親
        const KifuAnalysisListModel* analysisModel = nullptr; ///< 解析結果モデル（必須）
        AnalysisResultsPanel* resultsPanel = nullptr;         ///< 解析結果パネル（任意）
        JosekiStudyUiController* studyUi = nullptr;           ///< ドリル画面の起動先（必須）
        MistakeReviewController* review = nullptr;            ///< 復習帳（任意。メニューに復習帳の項目を足す）
        const OperationPolicy* operationPolicy = nullptr;     ///< 動作状態に基づく起動可否判定（任意）
        const AppActivityState* activity = nullptr;           ///< 状態変化の購読元（任意）
    };

    explicit KifuMistakeDrillController(const Deps& deps, QObject* parent = nullptr);

    /// この行がやり直しドリルとして出題可能か（比較可能な最善手があり、実戦手と異なるとき true）
    static bool isDrillableRow(const KifuAnalysisRow& row);

    /// 条件に合う出題可能なソース行番号リストを返す（onlySevere=true なら悪手・疑問手のみ）
    static QList<int> collectRows(const KifuAnalysisListModel& model,
                                  const KifuAnalysisFilter& filter,
                                  bool onlySevere = false);

    /// 指定したソース行リストから 1 局面 1 問のドリル出題リストを値コピーで構築する
    static QList<JosekiReview::Item> buildItems(const KifuAnalysisListModel& model,
                                                const QList<int>& sourceRows);

    /// 指定したソース行リストでドリルを直接起動する（起動できたら true）
    bool startDrillForRows(const QList<int>& sourceRows, const QString& title);

public slots:
    /// 解析結果パネル上部「復習ドリル…」ボタン押下時に範囲選択メニューを出す
    void openDrillMenu();
    /// 解析結果テーブル行の右クリックメニューにドリル項目を追加する
    void onAnalysisRowContextMenu(int sourceRow, QMenu* menu);

private slots:
    void syncAllowedState();
    void onScopeActionTriggered();

private:
    bool canOpenDrill() const;
    void addScopeAction(QMenu* menu, const QString& text, const QString& drillTitle,
                        const QList<int>& rows, const QString& objectName);

    Deps m_deps;
};

#endif // KIFUMISTAKEDRILLCONTROLLER_H
