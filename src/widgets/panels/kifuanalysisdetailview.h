#ifndef KIFUANALYSISDETAILVIEW_H
#define KIFUANALYSISDETAILVIEW_H

/// @file kifuanalysisdetailview.h
/// @brief 棋譜解析の結果の表で選んだ手の説明（評価の変わり方・判定の理由・実戦と最善の進行）

#include <QPointer>
#include <QWidget>

class ElideLabel;
class KifuAnalysisBadge;
class KifuAnalysisListModel;
class QFrame;
class QLabel;
class QPushButton;

/**
 * @brief 選んだ手がなぜその判定になったかを出す
 *
 * 「指す前 互角 +64 → 指した後 先手：やや有利 +422」「後手から見て 358 点の損失 → 疑問手（損失 300〜499 点）」と、
 * 実戦の進行（指した手と、指した後の読み筋）と最善の進行（指す前の局面の読み筋。表の読み筋の列と同じ
 * 直前の行の読み筋で、先頭がエンジンの最善手。KifuAnalysisListModel::bestLineRow）を並べる。
 * 「盤面で見る」は boardRequested でその読み筋の行を知らせる。
 */
class KifuAnalysisDetailView : public QWidget
{
    Q_OBJECT

public:
    explicit KifuAnalysisDetailView(QWidget* parent = nullptr);

    void setModel(const KifuAnalysisListModel* model);
    /// 結果の表の row の手を出す（範囲外なら案内の文に戻す）
    void showRow(int row);
    /// 出している行（無ければ -1）
    int row() const { return m_row; }

signals:
    /// 「盤面で見る」が押された（その読み筋を持つ結果の表の行）
    void boardRequested(int row);

protected:
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private slots:
    void onActualBoardClicked();
    void onBestBoardClicked();

private:
    /// 進行の枠（題・評価値・読み筋・盤面で見る）
    struct LineBox {
        QFrame* frame = nullptr;
        QLabel* title = nullptr;
        QLabel* note = nullptr;        ///< 「%1 を指した後」（入る幅のときだけ出す）
        QLabel* evaluation = nullptr;
        ElideLabel* line = nullptr;
        QPushButton* board = nullptr;
    };

    LineBox makeLineBox(const QString& objectName, const QString& background);
    void applyFonts();
    void refresh();
    /// 進行の枠の見出しを幅に合わせる（狭ければ、注記・「盤面で見る」の文字（盤の印は残す）・上の行にもある評価値の順に隠す）
    void fitLineHeaders();

    QPointer<const KifuAnalysisListModel> m_model;
    int m_row = -1;
    int m_bestRow = -1;   ///< 最善の進行の読み筋を持つ行（直前の行。無ければ -1）

    QLabel* m_placeholder = nullptr;
    QWidget* m_content = nullptr;
    QLabel* m_heading = nullptr;
    QLabel* m_move = nullptr;
    KifuAnalysisBadge* m_badge = nullptr;
    QLabel* m_transition = nullptr;
    LineBox m_actual;
    LineBox m_best;
    QLabel* m_bestNote = nullptr;
};

#endif // KIFUANALYSISDETAILVIEW_H
