/// @file tst_app_capabilities.cpp
/// @brief AppCapabilities::compute の全動作状態・文脈ルールと OperationPolicy 連携の単体テスト

#include <QtTest>

#include "appactivitystate.h"
#include "appcapabilities.h"
#include "operationpolicy.h"

class TestAppCapabilities : public QObject
{
    Q_OBJECT

private:
    using A = AppActivityState::Activity;
    using Ctx = AppCapabilities::Context;
    using BI = AppCapabilities::BoardInput;

private slots:
    void constexprEvaluationWorksAtCompileTime()
    {
        constexpr AppCapabilities idle = AppCapabilities::compute(A::Idle);
        static_assert(idle.canStartNewGame);
        static_assert(idle.canReplaceRecord);
        static_assert(idle.canSaveRecord);
        static_assert(idle.canBrowseRecord);
        static_assert(idle.canEditRecord);
        static_assert(idle.canStartPositionEdit);
        static_assert(!idle.isPositionEditing);
        static_assert(idle.allowsMoveAdvice);
        static_assert(!idle.showsMatchArrows);
        static_assert(!idle.usesActiveMatchNames);
        static_assert(!idle.clearsEngineSideBadges);
        static_assert(idle.boardInput == BI::Variation);

        constexpr AppCapabilities edit = AppCapabilities::compute(A::DuringPositionEdit);
        static_assert(edit.isPositionEditing);
        static_assert(!edit.canStartPositionEdit);
        static_assert(!edit.canBrowseRecord);
        static_assert(!edit.canStartConsideration);
        static_assert(edit.boardInput == BI::Edit);

        QVERIFY(idle.canStartLocalGame);
        QVERIFY(idle.canOpenTsumePlay);
        QVERIFY(idle.canOpenTsumeshogiGenerator);
        QVERIFY(idle.canOpenJosekiStudy);
        QVERIFY(!edit.canOpenTsumePlay);
        QVERIFY(!edit.canOpenJosekiStudy);
        QVERIFY(!AppCapabilities::compute(A::DuringGame).canOpenTsumePlay);
        QVERIFY(!AppCapabilities::compute(A::DuringGame).canOpenJosekiStudy);
        QVERIFY(!AppCapabilities::compute(A::DuringCsaGame).canOpenTsumePlay);
        QVERIFY(!AppCapabilities::compute(A::DuringCsaGame).canOpenJosekiStudy);
        QVERIFY(!AppCapabilities::compute(A::DuringP2pGame).canOpenTsumePlay);
        QVERIFY(!AppCapabilities::compute(A::DuringP2pGame).canOpenJosekiStudy);
        QVERIFY(!AppCapabilities::compute(A::DuringAnalysis).canOpenTsumePlay);
        QVERIFY(!AppCapabilities::compute(A::DuringAnalysis).canOpenJosekiStudy);
        QVERIFY(edit.isPositionEditing);
    }

    /// コメント・しおりは、通信対局の局と局の間だけ書けない（次の局が始まると、確認なしに新しい棋譜になる）
    void annotationsStopOnlyWhileWaitingForTheNextCsaGame()
    {
        for (const A activity : {A::Idle, A::DuringGame, A::DuringAnalysis, A::DuringConsideration, A::DuringTsumeSearch,
                                 A::DuringCsaGame, A::DuringPositionEdit, A::DuringP2pConnection, A::DuringP2pGame}) {
            QVERIFY(AppCapabilities::compute(activity).canAnnotateRecord);
        }
        QVERIFY(!AppCapabilities::compute(A::DuringCsaConnection).canAnnotateRecord);
    }

    void activeMatchesUseActiveNamesAndRespectContextFlags()
    {
        // ローカル対局（人間参加）
        {
            Ctx ctx;
            ctx.activeChannelHasHuman = true;
            ctx.activeChannelHumanToMove = true;
            const auto c = AppCapabilities::compute(A::DuringGame, ctx);
            QVERIFY(c.usesActiveMatchNames);
            QVERIFY(c.showsMatchArrows);
            QVERIFY(c.allowsMoveAdvice);
            QVERIFY(c.canResign);
            QVERIFY(c.canUndoMove);
            QVERIFY(c.canDeclareNyugyoku);
            QVERIFY(c.canMakeImmediateMove);
            QVERIFY(c.canBreakOff);
            QCOMPARE(c.boardInput, BI::Game);
        }

        // ローカル対局（エンジン同士）
        {
            Ctx ctx;
            ctx.activeChannelHasHuman = false;
            const auto c = AppCapabilities::compute(A::DuringGame, ctx);
            QVERIFY(c.usesActiveMatchNames);
            QVERIFY(!c.canResign);
            QVERIFY(!c.canUndoMove);
            QVERIFY(!c.canDeclareNyugyoku);
            QVERIFY(c.canMakeImmediateMove);
            QVERIFY(c.canBreakOff);
            QCOMPARE(c.boardInput, BI::None);
        }

        // CSA 対局
        {
            Ctx ctx;
            ctx.activeChannelHumanToMove = true;
            const auto c = AppCapabilities::compute(A::DuringCsaGame, ctx);
            QVERIFY(c.usesActiveMatchNames);
            QVERIFY(!c.showsMatchArrows);
            QVERIFY(c.allowsMoveAdvice);
            QVERIFY(c.canResign);
            QVERIFY(!c.canUndoMove);
            QVERIFY(c.canDeclareNyugyoku);
            QVERIFY(c.canMakeImmediateMove);
            QCOMPARE(c.boardInput, BI::Game);
        }

        // P2P 対局（人間 vs エンジン）
        {
            Ctx humanCtx;
            humanCtx.activeChannelHumanToMove = true;
            const auto h = AppCapabilities::compute(A::DuringP2pGame, humanCtx);
            QVERIFY(h.usesActiveMatchNames);
            QVERIFY(!h.allowsMoveAdvice);
            QVERIFY(!h.showsMatchArrows);
            QVERIFY(h.canResign);
            QVERIFY(!h.canUndoMove);
            QVERIFY(!h.canDeclareNyugyoku);
            QVERIFY(!h.canMakeImmediateMove);
            QVERIFY(h.canOpenP2pWindow);
            QCOMPARE(h.boardInput, BI::Game);

            Ctx engCtx;
            engCtx.activeChannelUsesEngine = true;
            const auto e = AppCapabilities::compute(A::DuringP2pGame, engCtx);
            QVERIFY(e.canMakeImmediateMove);
            QCOMPARE(e.boardInput, BI::None);
        }
    }

    void analysisAndConnectionStates()
    {
        for (const A state : {A::DuringConsideration, A::DuringTsumeSearch, A::DuringAnalysis}) {
            QVERIFY(AppCapabilities::compute(state).clearsEngineSideBadges);
        }
        QVERIFY(!AppCapabilities::compute(A::Idle).clearsEngineSideBadges);
        QVERIFY(!AppCapabilities::compute(A::DuringGame).clearsEngineSideBadges);

        // 接続待機中は閲覧・保存可だが編集不可
        for (const A conn : {A::DuringCsaConnection, A::DuringP2pConnection}) {
            const auto c = AppCapabilities::compute(conn);
            QVERIFY(c.canBrowseRecord);
            QVERIFY(c.canSaveRecord);
            QVERIFY(!c.canEditRecord);
            QVERIFY(!c.canReplaceRecord);
            QVERIFY(!c.canStartConsideration);
            QCOMPARE(c.boardInput, BI::None);
        }
        QVERIFY(AppCapabilities::compute(A::DuringCsaConnection).canStartNewGame);
        QVERIFY(!AppCapabilities::compute(A::DuringP2pConnection).canStartNewGame);
        QVERIFY(AppCapabilities::compute(A::DuringP2pConnection).canOpenP2pWindow);
    }

    void operationPolicyReflectsDisableAndLiveSession()
    {
        AppActivityState activity;
        Ctx ctx;
        ctx.liveSessionActive = true;
        ctx.canResumeGame = true;
        OperationPolicy policy({&activity, nullptr, nullptr, &ctx});
        QVERIFY(policy.canBrowseRecord());
        QVERIFY(policy.canSaveRecord());
        QVERIFY(policy.canReplaceRecord());
        QVERIFY(!policy.canEditRecord());
        QCOMPARE(policy.boardInput(), BI::None);
        QVERIFY(policy.capabilities().canResumeGame);

        ctx.liveSessionActive = false;
        QVERIFY(policy.canEditRecord());
        QCOMPARE(policy.boardInput(), BI::Variation);

        policy.disable();
        QVERIFY(!policy.canBrowseRecord());
        QVERIFY(!policy.canSaveRecord());
        QVERIFY(!policy.canReplaceRecord());
        QVERIFY(!policy.canEditRecord());
        QCOMPARE(policy.boardInput(), BI::None);
    }
};

QTEST_GUILESS_MAIN(TestAppCapabilities)
#include "tst_app_capabilities.moc"
