#ifndef APPCAPABILITIES_H
#define APPCAPABILITIES_H

/// @file appcapabilities.h
/// @brief 動作状態（AppActivityState::Activity）と対局文脈から決まるアプリ全体の機能可否・表示ルールの一元定義

#include "appactivitystate.h"

/**
 * @brief 動作状態と対局文脈から計算される純粋値型の機能可否テーブル
 *
 * UI 要素の有効/無効（UiStatePolicyManager）、盤・棋譜操作の可否（OperationPolicy）、
 * 助言・矢印・対局者名・エンジン欄表示の分岐をすべてこの 1 か所へ集約し、
 * AppCapabilities → OperationPolicy → UiStatePolicyManager の一方向依存を保つ。
 */
struct AppCapabilities {
    using Activity = AppActivityState::Activity;

    /// 盤で指した手の行き先
    enum class BoardInput {
        None,       ///< 指せない（相手の手番・終局後・検討中・終了処理の後など）
        Edit,       ///< 局面編集: 駒の配置を変える
        Variation,  ///< 待機中: 表示中の手の次の手（変化）として棋譜に記録する（canEditRecord のときだけ）
        Game,       ///< 対局で人間の手番（ローカル・通信・P2P）: 対局相手の窓口（GameChannel::playMove）へ渡す
    };

    /// 動作状態だけでは決まらない動的な対局文脈
    struct Context {
        bool activeChannelHasHuman = false;   ///< 進行中の対局に人間が参加しているか
        bool canResumeGame = false;           ///< 中断した対局を再開できるか
        bool activeChannelUsesEngine = false; ///< 進行中の対局でエンジンが参加しているか
        bool activeChannelHumanToMove = false; ///< 進行中の対局で人間の手番か
        bool liveSessionActive = false;       ///< 対局の棋譜をツリーへ追記中か
        bool hidesThinking = false;
    };

    // --- ファイルメニュー ---
    bool canStartNewGame = false;
    bool canReplaceRecord = false;
    bool canSaveRecord = false;
    bool canExportImage = false;
    bool canQuit = false;

    // --- 編集メニュー ---
    bool canCopyKifu = false;
    bool canCopyPosition = false;
    bool canStartPositionEdit = false;
    bool isPositionEditing = false;

    // --- 対局メニュー ---
    bool canStartLocalGame = false;
    bool canCoach = false;
    bool canStartCsaGame = false;
    bool canOpenP2pWindow = false;
    bool canResign = false;
    bool canUndoMove = false;
    bool canMakeImmediateMove = false;
    bool canBreakOff = false;
    bool canResumeGame = false;
    bool canStartKifuAnalysis = false;
    bool canCancelKifuAnalysis = false;
    bool canStartTsumeSearch = false;
    bool canStopTsumeSearch = false;
    bool canOpenTsumePlay = false;
    bool canOpenTsumeshogiGenerator = false;
    bool canOpenJosekiStudy = false;
    bool canShowJishogiScore = false;
    bool canDeclareNyugyoku = false;

    // --- 設定メニュー ---
    bool canEditEngineSettings = false;
    bool canResetSettings = false;

    // --- 棋譜・検討・表示ルール ---
    bool canBrowseRecord = false;
    bool canEditRecord = false;
    /// コメント・しおりを書いてよいか。通信対局（CSA）の接続中で対局していない間は、次の局が始まると確認なしに
    /// 新しい棋譜になり、書いたものが消えるので書けない（対局情報の棋戦・場所・備考は次の局に引き継ぐので書ける）
    bool canAnnotateRecord = false;
    bool canStartConsideration = false;
    bool allowsMoveAdvice = false;       ///< 定跡手・定跡矢印などの助言を表示してよいか（P2P 対局中は不可）
    bool showsMatchArrows = false;       ///< 対局中エンジンの候補手・先読み矢印を出すか（ローカル対局中のみ）
    bool usesActiveMatchNames = false;   ///< 盤の対局者名に対局者情報（KifuDocument::players）を優先するか
    bool clearsEngineSideBadges = false; ///< 検討・詰み探索・棋譜解析の開始時に先後バッジを外すか
    BoardInput boardInput = BoardInput::None;

    /// 動作状態（空の文脈）から全機能可否を一括計算する（純粋 constexpr）
    static constexpr AppCapabilities compute(Activity activity)
    {
        return compute(activity, Context{});
    }

    /// 動作状態と文脈から全機能可否を一括計算する（純粋 constexpr）
    static constexpr AppCapabilities compute(Activity activity, const Context& ctx)
    {
        AppCapabilities c;
        const bool idle = (activity == Activity::Idle);
        const bool playingLocal = (activity == Activity::DuringGame);
        const bool playingCsa = (activity == Activity::DuringCsaGame);
        const bool playingP2p = (activity == Activity::DuringP2pGame);
        const bool playing = playingLocal || playingCsa;
        const bool csaConnection = (activity == Activity::DuringCsaConnection);
        const bool p2pConnection = (activity == Activity::DuringP2pConnection);
        const bool p2p = p2pConnection || playingP2p;
        const bool editing = (activity == Activity::DuringPositionEdit);
        const bool browsing = idle
            || activity == Activity::DuringTsumeSearch
            || activity == Activity::DuringConsideration
            || csaConnection
            || p2pConnection;

        // ファイル
        c.canStartNewGame = idle || csaConnection;
        c.canReplaceRecord = idle;
        c.canSaveRecord = browsing;
        c.canExportImage = true;
        c.canQuit = true;

        // 編集
        c.canCopyKifu = browsing;
        c.canCopyPosition = true;
        c.canStartPositionEdit = idle;
        c.isPositionEditing = editing;

        // 対局
        c.canStartLocalGame = idle;
        c.canStartCsaGame = idle;
        c.canOpenP2pWindow = idle || p2p;
        c.canResign = (playingLocal && ctx.activeChannelHasHuman) || playingCsa || playingP2p;
        c.canUndoMove = playingLocal && ctx.activeChannelHasHuman;
        c.canMakeImmediateMove = playing || (playingP2p && ctx.activeChannelUsesEngine);
        c.canBreakOff = playing || csaConnection || playingP2p;
        c.canResumeGame = idle && ctx.canResumeGame;
        c.canStartKifuAnalysis = idle;
        c.canCancelKifuAnalysis = (activity == Activity::DuringAnalysis);
        c.canStartTsumeSearch = idle;
        c.canStopTsumeSearch = (activity == Activity::DuringTsumeSearch);
        c.canOpenTsumePlay = idle;
        c.canOpenTsumeshogiGenerator = idle;
        c.canOpenJosekiStudy = idle;
        c.canCoach = idle || activity == Activity::DuringAnalysis || activity == Activity::DuringConsideration
            || (playingLocal && ctx.activeChannelHasHuman && ctx.activeChannelUsesEngine && !ctx.hidesThinking);
        c.canShowJishogiScore = true;
        c.canDeclareNyugyoku = (playingLocal && ctx.activeChannelHasHuman) || playingCsa;

        // 設定
        c.canEditEngineSettings = idle || (activity == Activity::DuringConsideration);
        c.canResetSettings = idle;

        // 棋譜・検討・表示ルール
        // 棋譜解析は手順の写しを解析するので、解析中も棋譜を移って済んだ局面を見られる（変える・保存するのは終わってから）
        c.canBrowseRecord = browsing || activity == Activity::DuringAnalysis;
        c.canEditRecord = browsing && !ctx.liveSessionActive && !csaConnection && !p2pConnection;
        c.canAnnotateRecord = !csaConnection;
        c.canStartConsideration = !playing && !editing && !csaConnection && !p2p;
        c.allowsMoveAdvice = !playingP2p;
        c.showsMatchArrows = playingLocal;
        c.usesActiveMatchNames = playingLocal || playingCsa || playingP2p;
        c.clearsEngineSideBadges = (activity == Activity::DuringConsideration)
            || (activity == Activity::DuringTsumeSearch)
            || (activity == Activity::DuringAnalysis);

        if (editing) {
            c.boardInput = BoardInput::Edit;
        } else if (idle) {
            c.boardInput = c.canEditRecord ? BoardInput::Variation : BoardInput::None;
        } else if (playingLocal || playingCsa || playingP2p) {
            c.boardInput = ctx.activeChannelHumanToMove ? BoardInput::Game : BoardInput::None;
        } else {
            c.boardInput = BoardInput::None;
        }

        return c;
    }
};

#endif // APPCAPABILITIES_H
