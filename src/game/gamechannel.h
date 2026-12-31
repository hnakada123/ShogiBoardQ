#ifndef GAMECHANNEL_H
#define GAMECHANNEL_H

/// @file gamechannel.h
/// @brief 対局相手への窓口（ローカル対局と通信対局で同じ操作）

#include <QObject>
#include <QString>

#include <optional>

#include "nyugyokujudgement.h"
#include "shogitypes.h"
#include "usimove.h"
#include "usiscore.h"

class MatchCoordinator;
class MatchRecordSink;

/**
 * @brief 対局中の利用者の操作の送り先
 *
 * ローカル対局（MatchCoordinator）と通信対局（CsaGameCoordinator）・P2P対局（P2pGameCoordinator）の違いは
 * この型の実装に閉じ込め、盤の手・投了・中断・即指し・入玉宣言を受ける側（BoardMoveController・
 * MatchCommandController）と、人間が指せるかを聞く側（OperationPolicy）は、対局の種類で分岐しない。
 * 今の窓口は GameChannels が決める。
 */
class GameChannel : public QObject
{
    Q_OBJECT
public:
    /// 盤で選んだ手を渡した結果
    enum class MoveResult {
        Rejected,   ///< 指せない（人間の手番でない・合法手でない・終局した）
        Played,     ///< 盤で指した（ローカル対局）
        Sent,       ///< 相手・サーバーへ送った（盤は確認を受けてから動かす。それまでは表示だけを指した後にする。通信対局・P2P対局）
    };

    explicit GameChannel(QObject* parent = nullptr) : QObject(parent) {}
    ~GameChannel() override = default;

    /// 手番の人間が盤で選んだ手を指す（合法手かはここで確かめる）
    virtual MoveResult playMove(const UsiMove& move) = 0;

    virtual void resign() = 0;
    virtual void breakOff() = 0;
    /// 手番のエンジンにすぐ指させる
    virtual void moveNow() = 0;

    /// 対局が進行中か（終局しておらず、通信対局は局と局の間でない）
    virtual bool isInProgress() const = 0;
    /// 人間が指す手番で、手を受け付けるか（盤の手・定跡の着手・入玉宣言）
    virtual bool isHumanToMove() const = 0;
    /**
     * @brief 今、投了を受け付けるか
     *
     * ローカル対局は手番の人間だけ（エンジンの手番に押しても、エンジンの代わりには投了しない）。
     * 通信対局は自分の手番なら、エンジンに指させている対局でも人が投了できる。
     */
    virtual bool canResign() const = 0;
    /// 手番
    virtual Turn sideToMove() const = 0;
    /// 入玉宣言を受け付ける対局か（ローカル対局は持将棋ルールを選んだ対局だけ。通信対局は判定するサーバーへ送るので常に）
    virtual bool acceptsDeclaration() const = 0;
    /**
     * @brief 手番の側が入玉宣言する
     * @return こちらで判定したときはその結果（終局済み）。サーバーが判定するときは nullopt
     */
    virtual std::optional<NyugyokuJudgement::Result> declareNyugyoku() = 0;

    /// 対局の棋譜の受け手（MatchRecordSink）を設定する
    virtual void setRecordSink(MatchRecordSink* /*sink*/) {}
    /// 「新規」時の対局後始末（通信対局の切断・終局状態の解除等）
    virtual void abandon() {}
    /// 人間が対局に参加しているか（待った・投了・入玉宣言などの可否）
    virtual bool hasHumanPlayer() const { return false; }
    virtual bool hidesThinking() const { return false; }
    /// 中断した対局を再開できるか
    virtual bool canResume() const { return false; }
    /// エンジンが対局に参加しているか（「すぐ指させる」などの可否）
    virtual bool usesEnginePlayer() const { return false; }

signals:
    /// エンジンが指し手を完了した（評価値グラフへ中継する）
    void engineMovePlayed(Turn side, int ply, const UsiScore& score);
    /// 対局用エンジンが開始された（思考パネル表示へ中継する）
    void matchEngineStarted(Turn side, const QString& engineName);
    /// 対局エンジンの起動開始（ログ初期化へ中継する）
    void engineStarting();
};

/// ローカル対局（人間・エンジン）の窓口
class LocalGameChannel final : public GameChannel
{
public:
    explicit LocalGameChannel(MatchCoordinator* match);

    MoveResult playMove(const UsiMove& move) override;
    void resign() override;
    void breakOff() override;
    void moveNow() override;
    bool isInProgress() const override;
    bool isHumanToMove() const override;
    bool canResign() const override { return isHumanToMove(); }
    Turn sideToMove() const override;
    bool acceptsDeclaration() const override;
    std::optional<NyugyokuJudgement::Result> declareNyugyoku() override;
    void setRecordSink(MatchRecordSink* sink) override;
    void abandon() override;
    bool hasHumanPlayer() const override;
    bool hidesThinking() const override;
    bool canResume() const override;
    bool usesEnginePlayer() const override;

private:
    MatchCoordinator* m_match = nullptr;   ///< 非所有
};

#endif // GAMECHANNEL_H
