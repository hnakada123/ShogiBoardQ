#ifndef PVVARIATIONCONTROLLER_H
#define PVVARIATIONCONTROLLER_H

/// @file pvvariationcontroller.h
/// @brief 思考の表・検討の表・棋譜解析の結果の表の右クリックから、エンジンの読み筋を棋譜の変化として足す

#include <QList>
#include <QObject>
#include <QString>

#include <optional>

#include "kifubranchtree.h"
#include "pvtext.h"

class BranchTreeEditController;
class KifuAnalysisListModel;
class KifuBranchNode;
class KifuNavigationState;
class QMenu;
class QStatusBar;
class ShogiEngineThinkingModel;

/**
 * @brief エンジンの読み筋を棋譜（分岐ツリー）に足す利用者操作
 *
 * 足す所は、エンジンが読んだ局面の手（棋譜の中から局面と手数で探す。表示中の手とは限らない）の後。棋譜にすでに
 * ある手はたどるだけで、その先の手だけを足す。合法手だけを足し、指せない手の手前で止める。表示中の手は変えない
 * （検討中に足しても、エンジンの探索をやり直させない）。
 * 棋譜を変えてよいかと、手を足す処理は BranchTreeEditController（定跡の展開と同じ）。
 * メニューを開いた時点の読み筋を覚えて足す（思考の表は探索中に行が入れ替わるため）。足す所は、選んだときに探し直す。
 */
class PvVariationController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        BranchTreeEditController* branchEdit = nullptr;       ///< 棋譜を変えてよいかと、手を足す処理（必須）
        const KifuNavigationState* navState = nullptr;        ///< 棋譜と表示中の手順（必須）
        const KifuAnalysisListModel* analysisModel = nullptr; ///< 棋譜解析の結果（必須）
        QStatusBar* statusBar = nullptr;                      ///< 足した結果を出す（無くてもよい）
    };

    /// 読み筋を棋譜のどこへ何手足すか
    struct Plan {
        /// 足せない理由
        enum class Refusal {
            None,             ///< 足せる
            NoMoves,          ///< 局面に合った読み筋がない
            NotEditable,      ///< 棋譜を変えられない（対局中・棋譜解析中・局面編集中・通信対局の接続中）
            PositionNotFound, ///< 読み筋の局面が棋譜にない（先読みの読み筋・消した変化）
            AlreadyInRecord,  ///< 読み筋の手がすべて棋譜にある
        };
        Refusal refusal = Refusal::NoMoves;
        KifuBranchNode* base = nullptr;             ///< 読み筋の局面の手（entries の先頭の手の親）
        QList<KifuBranchTree::SubtreeEntry> entries; ///< 読み筋の手（棋譜にすでにある手も含む）
        int newMoves = 0;                           ///< 足す手の数
        int attachPly = 0;                          ///< 足す手の直前の手数（0 は開始局面）
        bool continuesLine = false;                 ///< 直前の手が手順の末尾で、変化ではなく続きになる
    };

    explicit PvVariationController(const Deps& deps, QObject* parent = nullptr);

    /// 今の棋譜に pv を足すとどうなるか（棋譜は変えない。base は棋譜が変わるまで使える）
    Plan planFor(const PvText& pv) const;
    /// pv を棋譜に足す。足した手の数（足せなければ 0）
    int addToRecord(const PvText& pv);

public slots:
    /// 思考の表・検討の表の行の右クリック（ThinkingPanel・ConsiderationPanel::rowContextMenuAboutToShow）
    void onThinkingRowContextMenu(ShogiEngineThinkingModel* model, int row, QMenu* menu);
    /// 棋譜解析の結果の表の行の右クリック（AnalysisResultsPanel::rowContextMenuAboutToShow）。足すのは、
    /// 行に出している読み筋（指す前の局面の読み筋。KifuAnalysisListModel::bestLineRow）
    void onAnalysisRowContextMenu(int row, QMenu* menu);

private slots:
    /// メニューを開いた行の読み筋を足す
    void addMenuPv();

private:
    /// 読み筋の局面の手（手数も同じ手を先に探す。無ければ nullptr）
    KifuBranchNode* findBase(const PvText& pv) const;
    /// 局面（と、指定があれば手数）の同じ手を、表示中の手・表示中の手順・棋譜全体の順に探す
    KifuBranchNode* findPosition(const QString& positionKey, std::optional<int> ply) const;
    /// menu に「読み筋を棋譜に追加」を足す（pv を覚える）
    void addMenuAction(QMenu* menu, const PvText& pv);
    static QString toolTipOf(const Plan& plan);

    Deps m_deps;
    PvText m_menuPv;  ///< 開いているメニューの行の読み筋
};

#endif // PVVARIATIONCONTROLLER_H
