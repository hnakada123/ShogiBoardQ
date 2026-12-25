#ifndef ENGINEMOVEVALIDATOR_H
#define ENGINEMOVEVALIDATOR_H

/// @file enginemovevalidator.h
/// @brief 合法手の判定（ビットボードの合法手生成 fmv を使う）

#include <QList>
#include <QStringList>
#include <array>

#include "fmvposition.h"
#include "legalmovestatus.h"
#include "shogitypes.h"
#include "usimove.h"

class Position;

/**
 * @brief 合法手の判定
 *
 * 局面は Context に一度読み込んでから問い合わせる。同じ局面への問い合わせ
 * （行き先の候補・合法手の一覧・王手の数・連続着手適用）は、読み込んだ Context を使い回す。
 * 全クエリは const Context& を非破壊で検証するためコピーを行わない。
 * 1回だけ問い合わせるときは局面（Position）を受け取る省略形を使う。
 */
class EngineMoveValidator
{
public:
    /// 読み込んだ局面と手番・手数
    struct Context {
        Turn turn = Turn::Black;
        int moveNumber = 1;
        bool synced = false;
        fmv::EnginePosition pos{};
    };

    // ---- 局面の読み込み・変換 ----
    /// 局面を手番 turn で読み込む
    static Context load(const Position& position, Turn turn);
    /// 局面をその手番で読み込む
    static Context load(const Position& position);
    /// 読み込んだ Context を Position へ変換する
    static Position toPosition(const Context& ctx);

    // ---- 読み込んだ局面への問い合わせ（すべて局面非破壊） ----

    /// 指し手（成りの指定は見ない）の成り・不成それぞれが合法か
    static LegalMoveStatus legalStatus(const Context& ctx, const UsiMove& move);

    /// 指し手（成りの指定を含む）が合法か
    static bool isLegal(const Context& ctx, const UsiMove& move);

    static int legalMoveCount(const Context& ctx);
    /// 手番側に合法手が 1 手以上存在するか（最初の合法手を見つけた時点で早期終了）
    static bool hasLegalMove(const Context& ctx);

    /// 合法手の一覧。成り・不成のどちらも指せる手は両方を入れる。局面が読めていなければ空
    static QList<UsiMove> legalMoves(const Context& ctx);

    /// 駒の動きだけで決めた指し手の一覧（自玉の安全・二歩・打ち歩詰め・行き所のない駒は見ない）。
    /// 反則手を書いた棋譜を読み書きするときに、合法手で決まらない手の候補にする
    static QList<UsiMove> pseudoLegalMoves(const Context& ctx);

    /// 手番側の玉にかかっている王手の数
    static int checkCount(const Context& ctx);
    /// 指定側の玉にかかっている王手の数（同じ Context で先後両側の王手を調べるときに使う）
    static int checkCount(const Context& ctx, Turn side);

    /// 読み込んだ Context に1手を合法性検証つきで増分適用する（ビットボード再構築なし）
    static bool applyIfLegal(Context& ctx, const UsiMove& move);

    // ---- 1回だけ問い合わせるときの省略形 ----
    static LegalMoveStatus legalStatus(const Position& position, Turn turn, const UsiMove& move);
    static QList<UsiMove> legalMoves(const Position& position, Turn turn);
    static QList<UsiMove> pseudoLegalMoves(const Position& position, Turn turn);
    static bool isInCheck(const Position& position, Turn turn);
    /// 手番側の合法手（成りの指定を含む）なら指して true。合法でなければ局面を変えずに false
    static bool applyIfLegal(Position& position, const UsiMove& move);
    /// start から usiMoves（USI の語）を合法手だけ順に指した各局面。先頭は start で、最初の読めない・合法でない手の
    /// 手前で終わる（指せた手の数は size() - 1）。合法性を見ずに読み筋を指すのは PvText::play
    static QList<Position> legalPositions(const Position& start, const QStringList& usiMoves);

    /// 連続適用・取り消しのシミュレーション用コンテキスト（通常の判定では生成しない）。
    struct SimulationContext {
        Context context;
        static constexpr int kUndoMax = 512;
        std::array<fmv::UndoState, kUndoMax> undoStack{};
        int undoSize = 0;
    };

    [[nodiscard]] static bool syncContext(SimulationContext& simulation, const Position& position, Turn turn);
    [[nodiscard]] static bool tryApplyMove(SimulationContext& simulation, const UsiMove& move);
    [[nodiscard]] static bool undoLastMove(SimulationContext& simulation);
};

#endif // ENGINEMOVEVALIDATOR_H
