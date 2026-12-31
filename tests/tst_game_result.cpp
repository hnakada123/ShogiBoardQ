/// @file tst_game_result.cpp
/// @brief 終局の結果の帯・強さの提案・「対局中は形勢と読みを隠す」のテスト

#include <QtTest>
#include <QAction>
#include <QLabel>
#include <QPushButton>
#include <QTemporaryDir>

#include "appactivitystate.h"
#include "boardarrowactions.h"
#include "builtinengines.h"
#include "candidatearrowpresenter.h"
#include "concealcover.h"
#include "enginestrengthpreset.h"
#include "gameresultpanel.h"
#include "gameresultpresenter.h"
#include "gamesettings.h"
#include "gamestartoptionsbuilder.h"
#include "kifudocument.h"
#include "localgameresulttext.h"
#include "shogiboard.h"
#include "shogiview.h"
#include "strengthadvisor.h"
#include "thinkingconcealpresenter.h"

class TestGameResult : public QObject
{
    Q_OBJECT
    QTemporaryDir m_settings;

    static MatchPlayers players(bool blackEngine, bool whiteEngine)
    {
        MatchPlayers result;
        result.seat(Turn::Black).engine = blackEngine;
        result.seat(Turn::White).engine = whiteEngine;
        return result;
    }
    static MatchGameEndInfo end(MatchCause cause, Turn loser)
    {
        MatchGameEndInfo info;
        info.cause = cause;
        info.loser = loser;
        return info;
    }
    static EngineStrengthPreset::Capability shidareRange()
    {
        EngineStrengthPreset::Capability cap;
        cap.supported = true;
        cap.minStrength = -15;
        cap.maxStrength = 6;
        return cap;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_settings.isValid());
        qputenv("XDG_CONFIG_HOME", m_settings.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_settings.path().toUtf8());
    }
    void cleanup() { GameSettings::strengthResults.set({}); }

    // ------------------------------------------------------------
    // 強さの提案
    // ------------------------------------------------------------

    /// 記録がなければはじめての強さ、同じ強さで2局続けて勝てば1つ上、負ければ1つ下を勧める
    void adviceFollowsStreaks()
    {
        using Reason = StrengthAdvisor::Advice::Reason;
        const auto cap = shidareRange();
        auto advice = StrengthAdvisor::advice(cap);
        QVERIFY(advice);
        QCOMPARE(advice->reason, Reason::FirstGame);
        QCOMPARE(advice->preset, QStringLiteral("10k"));

        StrengthAdvisor::addResult(QStringLiteral("10k"), true);
        QVERIFY(!StrengthAdvisor::advice(cap));
        StrengthAdvisor::addResult(QStringLiteral("10k"), true);
        advice = StrengthAdvisor::advice(cap);
        QVERIFY(advice);
        QCOMPARE(advice->reason, Reason::Winning);
        QCOMPARE(advice->preset, QStringLiteral("9k"));
        QCOMPARE(advice->streak, 2);

        // 勝ちと負けが混じれば勧めない。2局続けて負ければ1つ下
        StrengthAdvisor::addResult(QStringLiteral("9k"), false);
        QVERIFY(!StrengthAdvisor::advice(cap));
        StrengthAdvisor::addResult(QStringLiteral("9k"), false);
        advice = StrengthAdvisor::advice(cap);
        QVERIFY(advice);
        QCOMPARE(advice->reason, Reason::Losing);
        QCOMPARE(advice->preset, QStringLiteral("10k"));
        QCOMPARE(advice->playedPreset, QStringLiteral("9k"));
    }

    /// 1級の上は初段（0 は無い）。範囲の端・全力・段級位に対応しないエンジンでは勧めない
    void adviceStaysInRange()
    {
        const auto cap = shidareRange();
        QCOMPARE(StrengthAdvisor::stronger(QStringLiteral("1k"), cap), QStringLiteral("1d"));
        QCOMPARE(StrengthAdvisor::weaker(QStringLiteral("1d"), cap), QStringLiteral("1k"));
        QVERIFY(StrengthAdvisor::stronger(QStringLiteral("6d"), cap).isEmpty());
        QVERIFY(StrengthAdvisor::weaker(QStringLiteral("15k"), cap).isEmpty());
        QVERIFY(StrengthAdvisor::stronger(QStringLiteral("max"), cap).isEmpty());
        QVERIFY(!StrengthAdvisor::advice(EngineStrengthPreset::Capability{}));

        StrengthAdvisor::addResult(QStringLiteral("max"), true);
        StrengthAdvisor::addResult(QString(), true);
        QVERIFY(GameSettings::strengthResults().isEmpty());
        for (int i = 0; i < 25; ++i) StrengthAdvisor::addResult(QStringLiteral("6d"), true);
        QCOMPARE(GameSettings::strengthResults().size(), 20);
        QVERIFY(!StrengthAdvisor::advice(cap));
    }

    /// 数えない対局（駒落ち・すぐに終わった対局）で負けても、前に指した別の強さの連敗をもとに勧めない
    void uncountedLossDoesNotUseEarlierResults()
    {
        const auto cap = shidareRange();
        const QString five = QStringLiteral("5k");
        const QString ten = QStringLiteral("10k");
        QVERIFY(StrengthAdvisor::adviseAfterGame(five, false, true, cap).isEmpty());
        QCOMPARE(StrengthAdvisor::adviseAfterGame(five, false, true, cap), QStringLiteral("6k"));

        QVERIFY(StrengthAdvisor::adviseAfterGame(ten, false, false, cap).isEmpty());
        QCOMPARE(GameSettings::strengthResults().size(), 2);
        // 勝ったときは、数えない対局でも今の強さの1つ上
        QCOMPARE(StrengthAdvisor::adviseAfterGame(ten, true, false, cap), QStringLiteral("9k"));
        QCOMPARE(GameSettings::strengthResults().size(), 2);
        // 数える対局の1局目の負けでは、まだ下げない
        QVERIFY(StrengthAdvisor::adviseAfterGame(ten, false, true, cap).isEmpty());
        QCOMPARE(StrengthAdvisor::adviseAfterGame(ten, true, true, cap), QStringLiteral("9k"));
    }

    // ------------------------------------------------------------
    // 結果の文と帯
    // ------------------------------------------------------------

    /// 人間が1人なら自分から見た勝ち負け、ほかは先手・後手（駒落ちは下手・上手）の勝ち
    void titlesTellTheResult()
    {
        const auto resign = end(MatchCause::Resignation, Turn::White);
        QCOMPARE(LocalGameResultText::title(resign, players(false, true), false), QStringLiteral("あなたの勝ち"));
        QCOMPARE(LocalGameResultText::title(resign, players(true, false), false), QStringLiteral("あなたの負け"));
        QCOMPARE(LocalGameResultText::title(resign, players(false, false), false), QStringLiteral("先手の勝ち"));
        QCOMPARE(LocalGameResultText::title(resign, players(true, true), true), QStringLiteral("下手の勝ち"));
        QCOMPARE(LocalGameResultText::title(end(MatchCause::Sennichite, Turn::Black), players(false, true), false),
                 QStringLiteral("引き分け"));
        QCOMPARE(LocalGameResultText::reason(end(MatchCause::Timeout, Turn::White), false), QStringLiteral("後手の時間切れ"));
        QCOMPARE(LocalGameResultText::reason(end(MatchCause::NyugyokuWin, Turn::White), false),
                 QStringLiteral("先手の入玉宣言"));
    }

    void contentHasToneAndUsedTime()
    {
        RecordLine line;
        RecordEntry move;
        move.mover = Turn::Black;
        move.time.valid = true;
        move.time.totalMs = 125000;
        line.entries.append(move);
        const GameResultContent win = LocalGameResultText::content(
            end(MatchCause::Resignation, Turn::White), players(false, true), line, false);
        QCOMPARE(win.tone, GameResultContent::Tone::Win);
        QVERIFY2(win.detail.contains(QStringLiteral("後手の投了")), qPrintable(win.detail));
        QVERIFY2(win.detail.contains(QStringLiteral("2分05秒")), qPrintable(win.detail));
        // 人間同士では、だれの時間か分からないので出さない
        const GameResultContent both = LocalGameResultText::content(
            end(MatchCause::Resignation, Turn::White), players(false, false), line, false);
        QCOMPARE(both.tone, GameResultContent::Tone::Neutral);
        QVERIFY(!both.detail.contains(QStringLiteral("消費時間")));
    }

    /// 棋譜欄が見えていなければ出さない（呼び出し側がダイアログで知らせる）。棋譜を置き換えると消える
    void panelShowsAndClears()
    {
        QWidget pane;
        GameResultPanel panel(&pane);
        panel.hide();
        KifuDocument document;
        GameResultPresenter presenter({&panel, &document});
        GameResultContent content;
        content.title = QStringLiteral("あなたの勝ち");
        content.suggestion = QStringLiteral("9級と指す");
        content.canRematch = true;
        QVERIFY(!presenter.present(content));
        QVERIFY(panel.isHidden());

        pane.show();
        QVERIFY(presenter.present(content));
        QVERIFY(!panel.isHidden());
        QCOMPARE(panel.findChild<QLabel*>(QStringLiteral("gameResultTitle"))->text(), content.title);
        auto* suggestion = panel.findChild<QPushButton*>(QStringLiteral("gameResultSuggestion"));
        auto* rematch = panel.findChild<QPushButton*>(QStringLiteral("gameResultRematch"));
        QVERIFY(suggestion->isVisibleTo(&panel));
        QVERIFY(rematch->isVisibleTo(&panel));
        QSignalSpy asked(&panel, &GameResultPanel::suggestionRequested);
        suggestion->click();
        QCOMPARE(asked.count(), 1);

        // もう一局できない対局（連続対局の途中など）では、強さの案内も出さない
        content.canRematch = false;
        QVERIFY(presenter.present(content));
        QVERIFY(!rematch->isVisibleTo(&panel));
        QVERIFY(!suggestion->isVisibleTo(&panel));

        presenter.clear();
        QVERIFY(panel.isHidden());
    }

    // ------------------------------------------------------------
    // 対局の条件（間を置く・形勢を隠す）
    // ------------------------------------------------------------

    /// 段級位を選んだエンジンは、人間が相手のときだけ間を置く。形勢を隠すのは人間とエンジンの対局だけ
    void startOptionsForHumans()
    {
        StartGameDialogData data;
        data.hideThinking = true;
        data.players[1].kind = PlayerChoice::Kind::Engine;
        data.players[1].engine.name = QString::fromLatin1(BuiltinEngines::kShidareName);
        data.players[1].strengthPreset = QStringLiteral("10k");
        MatchStartOptions options = GameStartOptionsBuilder::buildStartOptions(data);
        QVERIFY(options.engine(Turn::White).moveDelay.isEnabled());
        QCOMPARE(options.engine(Turn::White).moveDelay.minMs, 1000);
        QCOMPARE(options.engine(Turn::White).moveDelay.maxMs, 3000);
        QVERIFY(options.hideThinking);

        data.players[1].strengthPreset = QStringLiteral("max");
        QVERIFY(!GameStartOptionsBuilder::buildStartOptions(data).engine(Turn::White).moveDelay.isEnabled());

        data.players[1].strengthPreset = QStringLiteral("10k");
        data.players[0] = data.players[1];
        options = GameStartOptionsBuilder::buildStartOptions(data);
        QVERIFY(!options.engine(Turn::Black).moveDelay.isEnabled());
        QVERIFY(!options.hideThinking);

        data.players[0] = data.players[1] = PlayerChoice{};
        QVERIFY(!GameStartOptionsBuilder::buildStartOptions(data).hideThinking);
    }

    /// 隠すのは対局の間だけ。中の部品は覆いの下で更新され続け、終局すると見える
    void concealsOnlyDuringGame()
    {
        ShogiBoard board;
        ShogiView view;
        view.setBoard(&board);
        AppActivityState activity;
        BoardArrowActions toggles(nullptr);
        CandidateArrowPresenter::Deps arrowDeps;
        arrowDeps.view = &view;
        arrowDeps.activity = &activity;
        arrowDeps.arrows = &toggles;
        CandidateArrowPresenter arrows(arrowDeps);
        QWidget panel;
        panel.resize(300, 200);
        panel.show();
        bool hides = true;
        ThinkingConcealPresenter presenter({&activity, &arrows, {&panel}}, {[&hides] { return hides; }});
        const auto* cover = panel.findChild<ConcealCover*>();
        QVERIFY(cover && cover->isHidden());
        {
            const ActivityLease game = activity.begin(AppActivityState::Activity::DuringGame, this);
            QVERIFY(presenter.isConcealing());
            QVERIFY(cover->isVisible());
            QCOMPARE(cover->geometry(), panel.rect());
            panel.resize(420, 260);
            QCOMPARE(cover->geometry(), panel.rect());
        }
        QVERIFY(!presenter.isConcealing());
        QVERIFY(cover->isHidden());

        hides = false;
        const ActivityLease game = activity.begin(AppActivityState::Activity::DuringGame, this);
        QVERIFY(cover->isHidden());
    }
};

QTEST_MAIN(TestGameResult)
#include "tst_game_result.moc"
