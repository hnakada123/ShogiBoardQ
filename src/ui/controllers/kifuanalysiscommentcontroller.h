#ifndef KIFUANALYSISCOMMENTCONTROLLER_H
#define KIFUANALYSISCOMMENTCONTROLLER_H

/// @file kifuanalysiscommentcontroller.h
/// @brief 棋譜解析の結果を棋譜のコメントに書き込む・消す、開いた棋譜のコメントから結果の表に戻す

#include <QList>
#include <QObject>
#include <QString>

#include "analysiscomment.h"

class AnalysisResultsPanel;
class KifuAnalysisController;
class KifuAnalysisListModel;
class KifuBranchNode;
class KifuDocument;
class OperationPolicy;
class PendingDocumentEditors;
class QStatusBar;
class QWidget;
struct KifuAnalysisRow;

/**
 * @brief 棋譜解析の結果を棋譜に残す利用者操作（結果のパネルの「棋譜に残す…」）
 *
 * 結果の表の行を、解析した手順の各手のコメントに書き込む（行の形は AnalysisComment）。利用者が書いた文は残し、
 * 前に書き込んだ結果だけを新しい結果に替える。ファイルに残すのは棋譜の保存（書き込むと未保存になる）。
 * 棋譜を開いたら、本譜のコメントに書き込まれていた結果を、解析したときと同じ表と評価値グラフに戻す
 * （棋譜は変えない）。棋譜を変えてよいかは OperationPolicy::canEditRecord だけで決める。
 */
class KifuAnalysisCommentController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;                       ///< 確認の箱の親
        KifuDocument* document = nullptr;                      ///< コメントを書く棋譜（必須）
        const KifuAnalysisListModel* analysisModel = nullptr;  ///< 解析結果の表（必須）
        KifuAnalysisController* analysis = nullptr;            ///< 解析した手順と、結果の表への表示（必須）
        AnalysisResultsPanel* resultsPanel = nullptr;          ///< メニューを出すボタン（必須）
        const OperationPolicy* policy = nullptr;               ///< 棋譜を変えてよいか（無ければいつでもよい）
        const PendingDocumentEditors* pendingEditors = nullptr;  ///< 書く前に確定する、書きかけのコメント（無くてもよい）
        QStatusBar* statusBar = nullptr;                       ///< 結果を出す（無くてもよい）
    };

    explicit KifuAnalysisCommentController(const Deps& deps, QObject* parent = nullptr);

    /// 書き込める手（開始局面を含む）の数
    int writableCount() const { return static_cast<int>(writableNodes().size()); }
    /// 解析結果が書き込まれている手の数（変化を含む棋譜全体）
    int recordedCount() const { return static_cast<int>(recordedNodeIds().size()); }

    /// 結果の表の全部の行をコメントに書き込む。書き込んだ手の数（書き込めなければ 0）
    int writeToRecord();
    /// 棋譜全体のコメントから解析結果の行を消す（confirm なら確認する）。消した手の数
    int removeFromRecord(bool confirm = true);

public slots:
    /// 「棋譜に残す…」: 書き込む・消すのメニューを出す
    void openMenu();
    /// 棋譜を開いた（KifuDocument::recordOpened）: 本譜のコメントに解析結果があれば、結果の表と評価値グラフに出す
    void showRecordedResults();

private slots:
    void onWriteTriggered();
    void onRemoveTriggered();

private:
    /// 結果の表の行と、書き込む手
    struct Target {
        KifuBranchNode* node = nullptr;
        int row = -1;
    };

    bool canEdit() const;
    /// 書き込む手（棋譜が変わるまで使える）
    QList<Target> writableNodes() const;
    QList<int> recordedNodeIds() const;
    AnalysisComment commentOf(const KifuAnalysisRow& row) const;
    /// 棋譜に書く判定の文（「悪手（勝率 -21.3%）」。判定の無い手は空）
    static QString judgementOf(const KifuAnalysisRow& row);
    void showStatus(const QString& text) const;

    Deps m_deps;
};

#endif // KIFUANALYSISCOMMENTCONTROLLER_H
