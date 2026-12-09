#ifndef GAMECHANNELS_H
#define GAMECHANNELS_H

/// @file gamechannels.h
/// @brief ローカル対局・通信対局・P2P対局の窓口の組と、今の窓口

#include <QObject>
#include <QString>

#include <memory>

#include "gamechannel.h"

class AppActivityState;

/**
 * @brief 対局相手の窓口の組。今の動作状態で使う窓口は active() の1か所で決める
 *
 * 盤の手・投了・中断・人間が指せるかを受ける部品は、対局の種類で分岐せず active() の窓口に聞く。
 * 司令塔の直後に作り、Deps で渡す。司令塔が無ければ、その対局の窓口は無い。
 * また、全チャネル（ローカル・CSA・P2P）の共通ライフサイクルシグナルを集約中継する。
 */
class GameChannels : public QObject
{
    Q_OBJECT
public:
    GameChannels(const AppActivityState* activity,
                 std::unique_ptr<GameChannel> localChannel = nullptr,
                 std::unique_ptr<GameChannel> csaChannel = nullptr,
                 std::unique_ptr<GameChannel> p2pChannel = nullptr,
                 QObject* parent = nullptr);

    /// 対局相手の窓口（対局していなければ nullptr）。通信対局はサーバーに接続している間（局と局の間も）、
    /// P2P対局は対局中だけ
    GameChannel* active() const;

    /// 登録されているすべての対局窓口へ棋譜の受け手（MatchRecordSink）を一括設定する
    void setRecordSinkAll(MatchRecordSink* sink);
    /// 登録されているすべての対局窓口へ「新規」時の後始末を一括指示する
    void abandonAll();

    /// 進行中の対局窓口に人間が参加しているか
    bool activeHasHumanPlayer() const;
    /// 中断した対局を再開できる窓口があるか
    bool canResumeGame() const;
    /// 進行中の対局窓口でエンジンが参加しているか
    bool activeUsesEnginePlayer() const;

signals:
    void engineMovePlayed(Turn side, int ply, const UsiScore& score);
    void matchEngineStarted(Turn side, const QString& engineName);
    void engineStarting();

private:
    void forwardChannelSignals(GameChannel* channel);

    const AppActivityState* m_activity = nullptr;
    std::unique_ptr<GameChannel> m_local;
    std::unique_ptr<GameChannel> m_csa;
    std::unique_ptr<GameChannel> m_p2p;
};

#endif // GAMECHANNELS_H
