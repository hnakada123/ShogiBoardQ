#ifndef ANALYSISRESULTSPANEL_H
#define ANALYSISRESULTSPANEL_H

/// @file analysisresultspanel.h
/// @brief 棋譜解析の結果ドックの中身（操作列・まとめ・絞り込み・結果の表・選んだ手の説明を並べる）

#include <QWidget>

#include "fontsizehelper.h"
#include "kifuanalysiscontrolbar.h"
#include "kifuanalysisfilter.h"
#include "pvtableview.h"

class KifuAnalysisDetailView;
class KifuAnalysisFilterBar;
class KifuAnalysisListModel;
class KifuAnalysisSplitter;
class KifuAnalysisSummaryView;
class KifuAnalysisTableView;
class QMenu;

/**
 * @brief 棋譜解析の結果ドックの中身
 *
 * 進み具合と中止などの操作列（KifuAnalysisControlBar）・先手と後手のまとめ（KifuAnalysisSummaryView）・
 * 絞り込みの帯（KifuAnalysisFilterBar）・結果の表（KifuAnalysisTableView）・選んだ手の説明
 * （KifuAnalysisDetailView）を並べ、選んだ行と絞り込みを部品の間で受け渡す。
 * 外部へ通知する行番号は常にソースモデル（KifuAnalysisListModel）の行番号に変換して渡す。
 */
class AnalysisResultsPanel : public QWidget
{
    Q_OBJECT
public:
    /// 解析の進み（進み具合の文・中止ボタン・行の選択を受け付けるかを決める）
    using RunState = KifuAnalysisControlBar::RunState;

    explicit AnalysisResultsPanel(QWidget* parent = nullptr);

    /// 結果の表のモデルを出す（同じモデルなら何もしない）
    void setModel(KifuAnalysisListModel* model);

    /// 結果テーブルビューを返す
    PvTableView* view() const;

    /// 対象局面数と使用エンジンを表示して解析中にする
    void beginAnalysis(int totalPositions, const QString& engineName);
    /// 解析を終えた（completed なら最後まで解析した、そうでなければ途中で止めた）
    void finishAnalysis(bool completed);
    /// 棋譜のコメントに書き込まれていた結果を表に入れた（engineName は書いてあったエンジン名）
    void showStoredResults(const QString& engineName);
    RunState runState() const { return m_controlBar->runState(); }
    /// 解析している局面を追っているか（オフなら、解析中も行を選んで済んだ局面を見られる）
    bool isFollowing() const { return m_controlBar->isRunning() && m_controlBar->isFollowing(); }
    /// 解析を追うのをやめる・また追う（追うときは最後に確定した行を選ぶ）
    void setFollowing(bool on);

    /// 表示中の局面に合わせて行を選ぶ（ソース行番号。通知しない。範囲外や絞り込み除外時は選択解除、
    /// 解析を追っている間は変更しない）
    void selectRow(int row);

    /// 表に出す手の条件
    KifuAnalysisFilter filter() const;
    void setFilter(const KifuAnalysisFilter& filter);

    /// アプリの動作状態に基づき、復習ドリルの起動可否（待機中のみ true）を反映する
    void setDrillAllowed(bool allowed);
    QPushButton* drillButton() const { return m_controlBar->drillButton(); }

    QPushButton* recordButton() const { return m_controlBar->recordButton(); }

public slots:
    /// 棋譜を変えてよいか（「棋譜に残す…」を押せるか。UiStatePolicyManager::recordEditEnabledChanged）
    void setRecordAllowed(bool allowed);

signals:
    /// 中止ボタン押下時に発行（→ KifuAnalysisController::stop）
    void stopRequested();

    /// 「復習ドリル…」ボタン押下時に発行（→ KifuMistakeDrillController）
    void drillRequested();

    /// 「棋譜に残す…」ボタン押下時に発行（→ KifuAnalysisCommentController）
    void recordRequested();

    /// 「盤面」列・選んだ手の説明の「盤面で見る」で発行（開く読み筋を持つ行のソース行番号。「盤面」列は
    /// 読み筋の列と同じく直前の行 → KifuAnalysisController がその行の局面からの読み筋の盤を出す）
    void boardRequested(int row);

    /// 「解析を追う」を利用者が替えた（→ KifuAnalysisController が解析中の局面へ棋譜を移す）
    void followingChosen(bool on);

    /// 行選択時に発行（ソース行番号 → KifuAnalysisController が棋譜をその手へ移す）
    void rowSelected(int row);

    /// 行を右クリックした（ソース行番号 → 受け手が menu に項目を足す）
    void rowContextMenuAboutToShow(int row, QMenu* menu);

    /// 「判定の基準」・まとめの「?」が押された（→ KifuAnalysisController が判定の基準と用語を開く）
    void helpRequested();

private slots:
    void onModelReset();
    void onRowsInserted();
    /// まとめと、絞り込みの帯の手の数を今の結果に合わせる
    void updateSummary();
    /// 表と、選んだ手の説明の文字の大きさを変える（A-/A+）
    void applyFontSize(int size);

    /// 「盤面」が押された（その行の読み筋の列の読み筋を持つ行のソース行番号を通知）
    void onViewBoardRequested(int viewRow);
    /// 選んだ手の説明の「盤面で見る」が押された（すでにソース行番号）
    void onDetailBoardRequested(int sourceRow);
    void onViewRowContextMenu(int viewRow, QMenu* menu);
    void onCurrentRowChanged(const QModelIndex& current);
    /// 解析を追っている間に、選んである行（最後に確定した行）が押された（選択は変わらないので、ここで知らせる）
    void onRowClicked(const QModelIndex& index);

    /// まとめの判定の数が押された（その手番のその判定の手だけを出す）
    void onQualityRequested(Turn side, KifuAnalysisRow::MoveQuality quality);
    /// まとめの損失の大きかった手が押された（絞り込みを解いてその行を選ぶ）
    void onLargestLossRequested(int sourceRow);

private:
    /// 結果の行の数（解析の済んだ局面の数）
    int analyzedCount() const;
    /// 最後に確定した行を選んで見せる（利用者の選択としては知らせない）
    void showLastRow();
    bool hasDrillableRows() const;
    /// 結果の行と動作状態に合わせて「棋譜に残す…」「復習ドリル…」を押せるようにする
    void updateActionButtons();
    void updateFilterBar();

    FontSizeHelper m_fontSize;                 ///< 表の文字の大きさ（変更のたびに保存する）
    KifuAnalysisTableView* m_table = nullptr;
    KifuAnalysisControlBar* m_controlBar = nullptr;
    KifuAnalysisSummaryView* m_summary = nullptr;
    KifuAnalysisFilterBar* m_filterBar = nullptr;
    KifuAnalysisDetailView* m_detail = nullptr;
    KifuAnalysisSplitter* m_splitter = nullptr;
    bool m_suppressSelectionSignal = false;    ///< 同期選択中は rowSelected を再通知しない
    bool m_drillAllowed = true;                ///< 動作状態がドリル起動を許可しているか
    bool m_recordAllowed = true;               ///< 棋譜を変えてよいか
};

#endif // ANALYSISRESULTSPANEL_H
