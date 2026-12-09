#ifndef BOARDINTERACTIONCONTROLLER_H
#define BOARDINTERACTIONCONTROLLER_H

/// @file boardinteractioncontroller.h
/// @brief 盤面上のクリック・ドラッグ操作とハイライト管理を担うコントローラ（単一状態機械・BoardLocation 統一）

#include <QList>
#include <QObject>
#include <functional>
#include <optional>
#include <variant>

#include "appsettings.h"
#include "boardlocation.h"
#include "shogiposition.h"
#include "shogiview.h"
#include "usimove.h"

class BoardInputRoute;
class ShogiBoard;

/**
 * @brief 盤面上のマウス操作（駒選択・ドラッグ・移動先指定・送信待ち表示）とハイライトを制御する
 *
 * 選択・ドラッグ・送信確認待ちを単一の排他的状態（std::variant）で管理し、
 * 入力検証を通過した駒のみドラッグを開始する。位置表現はすべて型安全な BoardLocation。
 */
class BoardInteractionController : public QObject
{
    Q_OBJECT
public:
    /// 成り・不成を対局者に選ばせる関数（成るなら true）。無ければ成らない
    using PromotionChooser = std::function<bool()>;

    BoardInteractionController(ShogiView* view, ShogiBoard* board, PromotionChooser chooser = {},
                               QObject* parent = nullptr);

    /// 盤で指した手の行き先（非所有。無ければクリックを受け付けない）
    void setInputRoute(BoardInputRoute* route);

    /// 盤のクリック（型安全位置の移動元・移動先）を手番の側の手にする（盤は変えない）
    std::optional<UsiMove> moveFromClick(const BoardLocation& from, const BoardLocation& to) const;

    /// 選択した駒の合法な移動先を表示し、設定を保存する
    void setLegalMovesVisible(bool visible);
    bool legalMovesVisible() const { return m_legalMovesVisible; }
    /// 駒をつまんで移動先を待っている（右クリックは、つまんだ駒を放すのに使う）
    bool hasPendingInput() const { return std::holds_alternative<StateSelected>(m_state); }

    // --- ハイライト操作 ---
    void clearSelectionHighlight();
    void showMoveHighlights(const BoardLocation& from, const BoardLocation& to);
    void clearAllHighlights();

    /// 相手・サーバーへ送って確認を待つ手を、指した後の表示にする（盤は変えない）
    void showSentMove(const UsiMove& move);

public slots:
    /// 2クリック入力の途中状態と、確認待ちの手の表示をやめる
    void cancelPendingClick();
    /// つまんでいた駒を放し、選択を消す（盤の拡大・縮小・回転のとき）
    void cancelInput();
    /// 今の手番の相手が指した手 usiMove を直前の手として示す（空や読めない手なら消す）
    void showLastMove(const QString& usiMove);

    /// 左クリック: 駒選択→移動先指定の2クリック処理
    void onLeftClick(const BoardLocation& loc);
    /// 右クリック: 駒をつまんでいればやめる。局面編集中は行き先へ渡す
    void onRightClick(const BoardLocation& loc);
    /// 着手適用結果の通知を受けてハイライトを更新する
    void onMoveApplied(const BoardLocation& from, const BoardLocation& to, bool success);

private:
    struct StateIdle {};
    struct StateSelected {
        BoardLocation from;
    };
    struct StateAwaitingConfirm {
        Position next;
        QList<BoardLocation> previousFrom;
        QList<BoardLocation> previousTo;
    };
    using InteractionState = std::variant<StateIdle, StateSelected, StateAwaitingConfirm>;

    bool acceptsInput() const;
    bool isEditing() const;
    bool canSelect(const BoardLocation& loc) const;
    void finalizeDrag();
    void refreshLegalMoveHighlights();
    void clearLegalMoveHighlights();
    void clearSentMove();

    ShogiView* m_view = nullptr;         ///< 盤面ビュー（非所有）
    ShogiBoard* m_board = nullptr;       ///< 表示している盤（非所有）
    BoardInputRoute* m_route = nullptr;  ///< 指した手の行き先（非所有）
    PromotionChooser m_promotionChooser; ///< 成り・不成の選び方
    bool m_legalMovesVisible = AppSettings::legalMovesVisible();

    InteractionState m_state = StateIdle{};
};

#endif // BOARDINTERACTIONCONTROLLER_H
