#ifndef OPERATIONPOLICY_H
#define OPERATIONPOLICY_H

/// @file operationpolicy.h
/// @brief 盤を人間が操作できるか・棋譜を移って・変えてよいか・対局が進行中かの判定

#include "appcapabilities.h"

class AppActivityState;
class GameChannels;
class LiveGameSession;

/**
 * @brief 動作状態と対局の窓口から AppCapabilities を計算し、盤・棋譜操作の可否を提供する
 *
 * AppCapabilities を単一の正本とし、UiStatePolicyManager への逆依存を持たない。
 * 棋譜を移る・変える入口（棋譜欄・分岐候補欄・分岐ツリー・評価値グラフ・定跡ウィンドウ・
 * 棋譜解析の結果・自動化 API）はすべてこれを通す。QObject 非継承。
 */
class OperationPolicy
{
public:
    using BoardInput = AppCapabilities::BoardInput;

    struct Deps {
        const AppActivityState* activity = nullptr;
        const GameChannels* channels = nullptr;                  ///< 対局相手の窓口（人間が指せるか・対局が進行中か）
        const LiveGameSession* liveSession = nullptr;            ///< 対局の棋譜を書いている間は、棋譜を変えない
        const AppCapabilities::Context* contextOverride = nullptr; ///< テスト用（非所有。指定時は channels/liveSession より優先）
    };

    /// 依存が無いものは「操作できない」「対局していない」と答える
    explicit OperationPolicy(const Deps& deps) : m_deps(deps) {}

    /// 現在の動作状態・対局文脈から計算した全機能可否を返す（終了処理後はすべて false）
    AppCapabilities capabilities() const;

    /// policy があればその capabilities()、無ければ activity から算出し、どちらも無ければ nullFallback を返す
    static AppCapabilities resolveCapabilities(const OperationPolicy* policy,
                                               const AppActivityState* activity,
                                               AppCapabilities nullFallback = {});

    /// 今の動作状態で、盤で指した手をどう扱うか
    BoardInput boardInput() const;

    /// 利用者の操作で表示中の手を移ってよいか
    bool canBrowseRecord() const;

    /// 棋譜を保存してよいか
    bool canSaveRecord() const;

    /// 棋譜（分岐ツリー）を変えてよいか
    bool canEditRecord() const;

    /// 棋譜のコメント・しおりを書いてよいか
    bool canAnnotateRecord() const;

    /// 開いている棋譜を新しい棋譜（開く・貼り付け・局面集）で置き換えてよいか
    bool canReplaceRecord() const;

    /// 定跡表示・定跡ツリー・定跡矢印などの助言機能を表示してよいか
    bool allowsMoveAdvice() const;

    /// 盤を人間が指せる手番か（対局していなければ、変化の入力を受け付けるか。局面編集は含まない）
    bool isHumanTurnNow() const;

    /// 対局が進行中（終局前）か
    bool isGameActivelyInProgress() const;

    /// 終了処理の後は、盤のクリックが届いても何も受け付けない
    void disable() { m_disabled = true; }

private:
    const Deps m_deps;
    bool m_disabled = false;
};

#endif // OPERATIONPOLICY_H
