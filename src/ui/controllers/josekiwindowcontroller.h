#ifndef JOSEKIWINDOWCONTROLLER_H
#define JOSEKIWINDOWCONTROLLER_H

/// @file josekiwindowcontroller.h
/// @brief 定跡ウィンドウの表示・更新と、定跡手の着手


#include <QObject>
#include <QPointer>
#include <functional>
#include <utility>
#include <QString>
#include <QStringList>
#include <QPoint>

#include "josekilines.h"

class AppActivityState;
class OperationPolicy;
class BoardMoveController;
class BranchTreeEditController;
class JosekiBookController;
class JosekiBookSession;
class KifuNavigationController;
class JosekiWindow;
class KifuNavigationState;
class QAction;
class QDockWidget;

/**
 * @brief 定跡ウィンドウを作って表示中の手の局面に合わせ、選んだ定跡手を盤への着手として要求する
 *
 * 表示中の手（KifuNavigationState）が変わるたびに、定跡ウィンドウが前面にあれば局面と、表示中の手順が定跡を
 * 外れた手を合わせる。定跡ウィンドウの「棋譜に展開...」で条件のダイアログを出し、表示中の局面から定跡を
 * 棋譜の変化に展開する。定跡そのものの操作（ファイル・定跡手・マージ・ドロップ・閉じるときの確認）は、
 * ここが作る JosekiBookController が受け持つ。
 *
 * 定跡の表示の切り替え（displayAction。保存する）と「盤の手を登録」（recordBoardMovesAction。保存しない）の
 * QAction を持ち、「盤に定跡手を表示」（正本と保存は BoardArrowActions）と合わせて定跡ウィンドウに渡す。
 * 盤の矢印（CandidateArrowPresenter）と盤の手の登録（JosekiRegistrationController）もこの QAction を読む。
 */
class JosekiWindowController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;
        JosekiBookSession* book = nullptr;               ///< 開いている定跡（必須・非所有）
        QAction* boardArrows = nullptr;                  ///< 「盤に定跡手を表示」（BoardArrowActions::joseki。必須）
        /// 表示中の手。定跡ウィンドウの局面と、棋譜のマージに使う（非所有）
        const KifuNavigationState* navState = nullptr;
        /// 盤面クリックと同じ「人間が今指せるか」の判定
        const OperationPolicy* operationPolicy = nullptr;   ///< 人間が今指せるか（定跡手を指せるか）
        /// 動作状態。変わると指せるかも変わるので、表の「着手」を合わせる（必須・非所有）
        const AppActivityState* activity = nullptr;
        /// 定跡手を盤に指す（盤の操作と同じ処理。必須）
        BoardMoveController* boardMoves = nullptr;
        /// 定跡を棋譜の変化に展開する（変えてよいかもここに聞く。必須）
        BranchTreeEditController* branchEdit = nullptr;
        /// 定跡を外れた手へ移る（利用者の操作として、移る前の確認を通す。必須）
        KifuNavigationController* navController = nullptr;
    };

    explicit JosekiWindowController(const Deps& deps, QObject* parent = nullptr);

    /**
     * @brief デストラクタ
     */
    ~JosekiWindowController() override;

    /**
     * @brief 定跡ウィンドウを更新する
     *
     * 現在の局面と手番情報を反映する。
     */
    void updateJosekiWindow();

    /**
     * @brief 定跡ウィンドウを取得
     * @return JosekiWindowへのポインタ（コンストラクタで作る。ドックに入れると所有はドックに移る）
     */
    JosekiWindow* josekiWindow() const;

    /// 定跡を表に出し、盤に矢印を出すか（「■ 停止」で外す。設定に保存する）
    QAction* displayAction() const { return m_displayAction; }
    /// 盤で指した手・対局で指された手を定跡に登録するか（「盤の手を登録」。起動するとオフ）
    QAction* recordBoardMovesAction() const { return m_recordBoardMovesAction; }

    /**
     * @brief 定跡ウィンドウを入れたドックを登録する
     *
     * タブにまとめたドックは裏に回っても Qt では表示中のままなので、ドックの
     * visibilityChanged で前面にあるかを覚え、前面にある間だけ更新する。ドックを閉じるときの確認と
     * 題名の未保存の印は JosekiBookController に任せる。
     */
    void attachDock(QDockWidget* dock);

    /// 定跡の未保存の変更を確かめる（アプリを閉じるとき）。続けてよければ true
    [[nodiscard]] bool confirmClose();
    /// アプリを終えるときに呼ぶ。終了の確認を済ませた後は、ドックが閉じられても確かめ直さない
    void releaseDock();

private slots:
    /**
     * @brief 定跡手選択時の処理
     * @param usiMove USI形式の指し手
     */
    void onJosekiMoveSelected(const QString& usiMove);

    /// ドックが前面に出た・裏に回った・閉じたときの処理
    void onDockVisibilityChanged(bool visible);

    /// 展開の条件を選び、表示中の局面から定跡を棋譜の変化に展開する
    void onExpandRequested();
    /// 定跡の表示を止めた・再開した（保存し、定跡を外れた手の表示を合わせる）
    void onDisplayToggled(bool displayed);
    /// 定跡内容が変わったときに定跡外れキャッシュを無効化して表示を更新する
    void onBookContentChanged();

private:
    /// 人間が今指せるか（盤面クリックと同じ判定）
    bool determineHumanCanPlay() const;
    /// 表示中の手順が定跡を外れた手を定跡ウィンドウに出す
    void updateBookDeviation();
    /// 棋譜を変えられない状態なので展開しないと知らせる
    void showExpandRefused() const;
    /// 定跡手を盤に指せなかったことを知らせる
    void showMoveFailed(const QString& usiMove) const;

    // 依存オブジェクト
    QWidget* m_parentWidget = nullptr;
    const JosekiBookSession* m_book = nullptr;
    BranchTreeEditController* m_branchEdit = nullptr;
    const KifuNavigationState* m_navState = nullptr;
    const AppActivityState* m_activity = nullptr;   ///< P2P対局中は定跡手を出さない
    const OperationPolicy* m_operationPolicy = nullptr;  ///< 人間が今指せるか
    BoardMoveController* m_boardMoves = nullptr;

    // 内部オブジェクト
    QAction* m_displayAction = nullptr;
    QAction* m_recordBoardMovesAction = nullptr;
    QPointer<JosekiWindow> m_josekiWindow;
    JosekiBookController* m_bookController = nullptr;
    /// 定跡ウィンドウを入れたドック（無ければ nullptr。単独のウィンドウとして使う場合）
    QDockWidget* m_dockWidget = nullptr;
    /// ドックが前面に出ているか（visibilityChanged で更新）
    bool m_dockShown = false;

    // 同一手順内のカーソル移動で定跡外れ探索を繰り返さないためのキャッシュ
    quint64 m_bookRevision = 1;
    quint64 m_cachedDeviationBookRev = 0;
    quint64 m_cachedDeviationTreeRev = 0;
    int m_cachedDeviationLeafId = -1;
    bool m_cachedDeviationValid = false;
    int m_cachedDeviationPly = -1;
    QString m_cachedDeviationMove;
};

#endif // JOSEKIWINDOWCONTROLLER_H
