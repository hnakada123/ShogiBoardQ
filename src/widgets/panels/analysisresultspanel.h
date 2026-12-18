#ifndef ANALYSISRESULTSPANEL_H
#define ANALYSISRESULTSPANEL_H

/// @file analysisresultspanel.h
/// @brief 棋譜解析の結果ドックの中身（まとめ・絞り込み・結果の表・選んだ手の説明・停止ボタン・文字の大きさ）

#include <QWidget>
#include "pvtableview.h"
#include <QHeaderView>

#include "fontsizehelper.h"
#include "kifuanalysisfilter.h"
class QAbstractItemModel;
class QButtonGroup;
class QHBoxLayout;
class QTimer;
class QPushButton;
class QLabel;
class QMenu;
class QScrollArea;
class QSplitter;
class QToolButton;
class ElideLabel;
class QProgressBar;
class KifuAnalysisDetailView;
class KifuAnalysisFilterProxyModel;
class KifuAnalysisListModel;
class KifuAnalysisSummaryView;
class ColumnWidthMemory;

/**
 * @brief 棋譜解析の結果ドックの中身を作り、結果の表を表示する
 *
 * 先手・後手のまとめ（KifuAnalysisSummaryView）・表に出す手の絞り込み（KifuAnalysisFilterProxyModel）・
 * 結果の表・選んだ手の説明（KifuAnalysisDetailView）・進み具合・停止ボタン・文字の大きさの操作を持つ。
 * 外部へ通知する行番号は常にソースモデル（KifuAnalysisListModel）の行番号に変換して渡す。
 */
class AnalysisResultsPanel : public QWidget
{
    Q_OBJECT
public:
    explicit AnalysisResultsPanel(QWidget* parent = nullptr);

    /// 結果の表のモデルを出す（同じモデルなら何もしない）
    void setModel(KifuAnalysisListModel* model);

    /// 結果テーブルビューを返す
    PvTableView* view() const { return m_view; }

    /// 解析の進み（進み具合の文・中止ボタン・行の選択を受け付けるかを決める）
    enum class RunState {
        Idle,       ///< まだ解析していない
        Running,
        Stopped,    ///< 途中で止めた
        Completed,  ///< 最後まで解析した
    };

    /// 対象局面数と使用エンジンを表示して解析中にする
    void beginAnalysis(int totalPositions, const QString& engineName);
    /// 解析を終えた（completed なら最後まで解析した、そうでなければ途中で止めた）
    void finishAnalysis(bool completed);
    RunState runState() const { return m_runState; }

    /// 表示中の局面に合わせて行を選ぶ（ソース行番号。通知しない。範囲外や絞り込み除外時は選択解除、解析中は変更しない）
    void selectRow(int row);

    /// 表に出す手の条件（プロキシモデルで絞り込む）
    KifuAnalysisFilter filter() const;
    void setFilter(const KifuAnalysisFilter& filter);

signals:
    /// 中止ボタン押下時に発行（→ KifuAnalysisController::stop）
    void stopRequested();

    /// 「盤面」列・選んだ手の説明の「盤面で見る」で発行（開く読み筋を持つ行のソース行番号。「盤面」列は
    /// 読み筋の列と同じく直前の行 → KifuAnalysisController がその行の局面からの読み筋の盤を出す）
    void boardRequested(int row);

    /// 行選択時に発行（ソース行番号 → KifuAnalysisController が棋譜をその手へ移す）
    void rowSelected(int row);

    /// 行を右クリックした（ソース行番号 → 受け手が menu に項目を足す）
    void rowContextMenuAboutToShow(int row, QMenu* menu);

    /// 「判定の基準」・まとめの「?」が押された（→ KifuAnalysisController が判定の基準と用語を開く）
    void helpRequested();

private slots:
    /// 列幅再計算を遅延実行する
    void reflowNow();

    /// モデル再初期化時に表示状態を整える
    void onModelReset();

    /// 行追加時にスクロール/選択を更新する
    void onRowsInserted(const QModelIndex&, int, int);

    /// モデルデータ更新時に再描画を調整する
    void onDataChanged(const QModelIndex&, const QModelIndex&, const QList<int>&);

    /// レイアウト変更時に再配置を行う
    void onLayoutChanged();

    /// 「盤面」が押された（その行の読み筋の列の読み筋を持つ行のソース行番号を通知）
    void onViewBoardRequested(int proxyRow);

    /// 行のコンテキストメニュー要求（ビューの行番号をソース行番号に変換して通知）
    void onViewRowContextMenu(int proxyRow, QMenu* menu);

    /// 選んだ手の説明から「盤面」が押された（すでにソース行番号）
    void onDetailBoardRequested(int sourceRow);

    /// 選択行変更時に通知を行う
    void onTableSelectionChanged(const QModelIndex& current, const QModelIndex& previous);

    /// 「表示する手」・「手番」のボタンが押された
    void onMovesFilterChosen(int id);
    void onSideFilterChosen(int id);
    /// まとめの判定の数が押された（その手番のその判定の手だけを出す）
    void onQualityRequested(Turn side, KifuAnalysisRow::MoveQuality quality);
    /// まとめの損失の大きかった手が押された（絞り込みを解いてその行を選ぶ）
    void onLargestLossRequested(int sourceRow);
    /// 絞り込みを解く
    void clearFilter();
    /// 表と説明の境目を動かした（保存する）
    void onSplitterMoved();
    /// 利用者が境目を決めるまでは、表と説明の高さを領域の高さから決める
    void fitSplitter();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void buildTableView();
    QHBoxLayout* buildControlBar();
    void buildSplitterArea();
    QWidget* createFilterBar();

    int mapToSourceRow(int proxyRow) const;
    QModelIndex mapFromSourceRow(int sourceRow, int column = 0) const;

    /// 表と説明の高さを決め直す（次のイベントループで1回）
    void scheduleSplitterFit();
    /// ヘッダー列設定を適用する
    void setupHeaderConfiguration();

    /// モデル更新シグナルを接続する
    void connectSourceModelSignals(KifuAnalysisListModel* model);

    /// 表の文字の大きさを変える（A-/A+）
    void applyFontSize(int size);
    void updateProgress();
    void updateSummary();
    /// 絞り込みの帯（ボタンの押下・解除の札）を今の条件に合わせる
    void updateFilterBar();

    KifuAnalysisFilterProxyModel* m_proxyModel = nullptr;
    KifuAnalysisListModel* m_sourceModel = nullptr;
    PvTableView* m_view = nullptr;          ///< 解析結果テーブル（読み筋の表）
    QHeaderView* m_header = nullptr;        ///< テーブルヘッダー
    QPushButton* m_stopButton = nullptr;    ///< 中止ボタン
    QPushButton* m_fontDecrease = nullptr;
    QPushButton* m_fontIncrease = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_helpButton = nullptr;    ///< 判定の基準と用語を開く
    KifuAnalysisSummaryView* m_summary = nullptr;   ///< 先手・後手のまとめと損失の大きかった手
    QButtonGroup* m_movesGroup = nullptr;   ///< 表示する手（KifuAnalysisFilter::Moves の番号）
    QButtonGroup* m_sideGroup = nullptr;    ///< 手番（KifuAnalysisFilter::Side の番号）
    QLabel* m_filterPill = nullptr;         ///< 絞り込んでいるときの説明と出している手の数
    QToolButton* m_clearFilter = nullptr;   ///< 絞り込みを解く
    QWidget* m_filterPillBox = nullptr;
    QSplitter* m_splitter = nullptr;        ///< 結果の表と選んだ手の説明
    QScrollArea* m_detailArea = nullptr;    ///< 選んだ手の説明を入れる領域（高さが足りなければスクロールする）
    KifuAnalysisDetailView* m_detail = nullptr;
    bool m_splitterAuto = true;             ///< 境目を保存していない（領域の高さから配分する）
    bool m_splitterFitPending = false;
    bool m_suppressSelectionSignal = false; ///< 同期選択中は rowSelected を再通知しない
    ElideLabel* m_engineLabel = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QTimer* m_reflowTimer;              ///< 再レイアウト遅延実行タイマー（thisが所有）
    FontSizeHelper m_fontSize;          ///< 表の文字の大きさ（変更のたびに保存する）

    ColumnWidthMemory* m_columnWidths = nullptr;   ///< 利用者が決めた列幅（0 は自動。見出しが親）
    bool m_reflowAllRows = true;   ///< 次の列幅合わせで全行を測り直す（リセット・書体の変更）
    int m_reflowFromRow = -1;      ///< 次の列幅合わせで測り始めるプロキシ行（足した・変わった行。-1 は無し）
    int m_totalPositions = 0;

    RunState m_runState = RunState::Idle;   ///< 解析中は最後に確定した行を選び、行選択による棋譜の移動は通知しない
};

#endif // ANALYSISRESULTSPANEL_H
