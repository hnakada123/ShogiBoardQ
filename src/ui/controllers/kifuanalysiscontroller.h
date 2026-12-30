#ifndef KIFUANALYSISCONTROLLER_H
#define KIFUANALYSISCONTROLLER_H

/// @file kifuanalysiscontroller.h
/// @brief 棋譜解析（メニューの「棋譜解析」「解析中止」と、解析の進み具合の表示）

#include <QObject>
#include <QPointer>
#include <QSet>
#include <memory>
#include <optional>
#include <utility>

#include "evaluationseries.h"
#include "kifuanalysissession.h"

class AnalysisResultsPanel;
class KifuAnalysisRowPresenter;
class QDockWidget;
class EvaluationGraphPresenter;
class KifuAnalysisDialog;
class KifuAnalysisHelpDialog;
class KifuAnalysisListModel;
class KifuBranchNode;
class KifuNavigationController;
class KifuNavigationState;
class PvBoardController;
class QWidget;

/**
 * @brief 表示中の手順を棋譜解析し、結果を表・評価値グラフ・棋譜欄に出す
 *
 * 解析の実行（エンジン・動作状態「棋譜解析中」）は KifuAnalysisSession が画面と独立に進める（検討の
 * ConsiderationUiController と AnalysisSession と同じ形）。このクラスは利用者の操作（条件ダイアログ・中止・
 * 結果の行の選択）を受け、解析の進み具合を結果の表・評価値グラフ・棋譜欄（解析中の手へ移る）に反映する。
 * エラーは NotificationPresenter で知らせる。評価値グラフの解析の点のクリックは、合成ルートが棋譜の移動につなぐ。
 */
class KifuAnalysisController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;                    ///< 条件ダイアログと知らせの親
        KifuAnalysisSession* session = nullptr;             ///< 解析の実行（必須）
        KifuAnalysisListModel* analysisModel = nullptr;     ///< 解析結果の表（必須）
        AnalysisResultsPanel* resultsPanel = nullptr;   ///< 解析結果の表（必須。モデルは作るときに結ぶ）
        // --- 解析する手順と、結果の反映先（無くてもよい） ---
        const KifuNavigationState* navState = nullptr;      ///< 解析する手順（表示中の手順）
        PvBoardController* pvBoards = nullptr;              ///< 結果の行のダブルクリックで読み筋盤を開く
        KifuNavigationController* navController = nullptr;  ///< 解析中・結果の行を選んだ手へ棋譜を移す
        EvaluationGraphPresenter* evalGraph = nullptr;      ///< 評価値グラフの点（解析した局面の評価値）
    };

    /// 解析する手順の、画面だけが使う値
    struct LineInfo {
        /// 手順の末尾の手（KifuBranchTree のノード ID。結果の行・グラフの点から棋譜を移すときに使う。-1 は移さない）
        int lineEndNodeId = -1;
        QSet<int> branchPlies;  ///< 分岐がある手の手数（結果の表で分岐の印を付ける）

        /// 開始局面から path の最後の手までの手順
        static LineInfo of(const QList<KifuBranchNode*>& path);
    };

    explicit KifuAnalysisController(const Deps& deps, QObject* parent = nullptr);
    ~KifuAnalysisController() override;

    /// 解析結果パネルを収めるドックを後から結び付ける（ドック生成後に 1 回呼ぶ）
    void attachDocks(QDockWidget* resultsDock, QDockWidget* graphDock);

    /// 解析を始める（前の解析は止める）。始められなければ知らせて false
    bool start(KifuAnalysisRequest request, const LineInfo& lineInfo);
    bool start(KifuAnalysisRequest request) { return start(std::move(request), LineInfo()); }
    /// 表示中の手順と条件ダイアログの値から解析の依頼を作る（エンジンが選ばれていなければ nullopt）
    /// ダイアログの条件で、表示中の手順の解析を始める
    bool startFromDialog(const KifuAnalysisDialog& dialog);

    bool isRunning() const { return m_deps.session->isRunning(); }

    /**
     * @brief 棋譜に残してあった解析結果を、解析したときと同じ表と評価値グラフに出す
     * @param results 手数の続いた局面の結果（空なら何もしない。結果の無い局面は評価値も読み筋も無い値）
     *
     * 判定・損失は、解析したときと同じく並んだ局面の評価値と読み筋から決め直す。ドックは出さない。
     */
    void showStoredResults(const RecordLine& line, const LineInfo& lineInfo, const QList<PlyAnalysis>& results,
                           const QString& engineName);
    /// 結果の表に出している解析の手順の、末尾の手（ノード ID。-1 は棋譜の手と結び付かない）
    int lineEndNodeId() const { return m_lineEndNodeId; }
    /// 結果の表に出している解析のエンジン名
    QString engineName() const { return m_engineName; }

public slots:
    /// メニューの「棋譜解析」: 条件ダイアログを出し、選んだ条件で表示中の手順を解析する
    void showDialogAndStart();
    /// メニューの「解析中止」・結果の表の「中止」
    void stop();
    /// 結果の表の「判定の基準」・まとめの「?」: 判定の基準と用語を開く（開いていれば前に出す）
    void showHelp();

private slots:
    void onPlyStarted(int ply);
    void onPlyAnalyzed(const PlyAnalysis& result);
    void onFinished(bool completed);
    void onEngineError(const QString& message);
    void onResultRowSelected(int row);
    void onResultRowDoubleClicked(int row);
    /// 表示中の手が変わった。解析中に利用者が移ったのなら、解析を追うのをやめる
    void onDisplayedMoveChanged();
    /// 棋譜欄・グラフなどから移った局面に結果の選択を合わせる
    void syncResultSelection();
    /// 「解析を追う」を利用者が替えた（オンなら解析している局面へ戻る）
    void onFollowingChosen(bool on);

private:
    /// 解析する手順（表示中の手順。分岐を選んでいればその分岐。終局の行は含まない）
    std::optional<KifuAnalysisRequest> requestFromDialog(const KifuAnalysisDialog& dialog) const;
    RecordLine displayedLine() const;
    /// 表示中の手順の LineInfo
    LineInfo displayedLineInfo() const;
    /// 前の結果を消し、startPly の局面から始まる結果の表とグラフを用意する
    void beginResults(const LineInfo& lineInfo, int startPly, const QString& engineName);
    /// line の結果を表の行にする部品を作る
    void createRows(const RecordLine& line, const LineInfo& lineInfo);
    void showError(const QString& message) const;
    /// 最後の行の手が疑問手・悪手なら、グラフに出す印
    std::optional<EvaluationSeries::MoveMark> lastMoveMark() const;
    /// 直前の局面の確定した評価値をグラフに足す
    void publishCommittedEvaluation();
    /// 解析している局面を棋譜欄・盤に出す
    void showAnalyzedMove();
    /// 解析を終えた（completed なら最後まで解析した）ことを結果の表に知らせる
    void finishRun(bool completed);

    Deps m_deps;
    QPointer<AnalysisResultsPanel> m_resultsPanel;
    QPointer<QDockWidget> m_resultsDock;   ///< 結果の表のドック（解析を始めたときに出す）
    QPointer<QDockWidget> m_graphDock;     ///< 評価値グラフのドック（出してあれば、解析を始めたときに前に出す）
    QPointer<KifuAnalysisHelpDialog> m_help;   ///< 判定の基準と用語（開いている間だけ）
    std::unique_ptr<KifuAnalysisRowPresenter> m_rows;   ///< 解析1回分の結果を表の行にする
    /// 解析を終えた局面の評価値（先手から見た値）。次の局面に移るときにグラフに足す
    struct PendingPlot {
        int ply = 0;
        UsiScore score;
        std::optional<EvaluationSeries::MoveMark> mark;   ///< 疑問手・悪手の印（それ以外の手は無し）
    };
    std::optional<PendingPlot> m_pendingPlot;
    int m_lineEndNodeId = -1;   ///< 解析した手順の末尾の手（手順の番号は分岐を足すと変わるので手で覚える）
    int m_startPly = 0;
    int m_analyzingPly = -1;    ///< 解析している局面の手数
    bool m_movingToAnalyzed = false;   ///< 解析している局面へ棋譜を移している（利用者の移動と見分ける）
    QString m_engineName;       ///< 解析したエンジンの表示名
    bool m_displaying = false;  ///< 解析の進み具合を結果の表に出している（start から finishRun まで）
};

#endif // KIFUANALYSISCONTROLLER_H
