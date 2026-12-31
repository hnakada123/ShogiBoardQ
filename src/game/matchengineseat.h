#ifndef MATCHENGINESEAT_H
#define MATCHENGINESEAT_H

/// @file matchengineseat.h
/// @brief 対局で指すエンジン1台（枠のリース・持ち時間の出どころ・知らせ・終局の手順）

#include <QList>
#include <QObject>
#include <QPair>
#include <QString>
#include <optional>

#include "engineslots.h"
#include "matchending.h"
#include "usimessages.h"
#include "shogitypes.h"
#include "usimatchhandler.h"
#include "usimove.h"
#include "usiposition.h"

class MatchTimeSource;
class Usi;

/**
 * @brief 対局で指すエンジン1台
 *
 * 人間対エンジン・エンジン同士の Strategy と通信対局（CSA・P2P）の NetworkEnginePlayer が持つ。エンジンの枠
 * （EngineSlots）からエンジンを借り、持ち時間の出どころを渡して起動する。
 * エンジンの初期化・指し手・投了・入玉宣言勝ち・エラーを自分のシグナルで知らせる（ほかの持ち主が枠を
 * 取ったときもエラーとして知らせる）。終局ではローカル対局・通信対局と同じ手順でエンジンに知らせる。
 */
class MatchEngineSeat : public QObject
{
    Q_OBJECT

public:
    struct Params {
        int slot = 1;                           ///< 枠（1=E1、2=E2）
        Turn side = Turn::Black;                ///< このエンジンが指す側（通信ログの見出しの既定の役割。手番は送る局面で決まる）
        QString enginePath;
        QString engineName;                     ///< 画面・通信ログに出す名前
        QString profileName;                    ///< 設定（EngineProfileStore）を引く識別名（空なら engineName を使う）
        QString role;                           ///< 通信ログの見出しの役割（空なら手番 "black"・"white"）
        MatchTimeSource* timeSource = nullptr;  ///< 持ち時間の出どころ（非所有。ローカル対局は対局時計）
        QList<QPair<QString, QString>> sessionOptions; ///< 1対局単位の USI オプション上書き
        EngineMoveDelay moveDelay;              ///< 手番になってから指すまでに置く間
    };

    explicit MatchEngineSeat(EngineSlots* engines, QObject* parent = nullptr);
    ~MatchEngineSeat() override;

    /// エンジンを枠に置いて起動する（前のエンジンは手放す）。初期化の完了は initialized、
    /// 起動の失敗は errorOccurred で、どちらもこの呼び出しから戻った後に届く
    void start(const Params& params);

    /// 使っているエンジン（起動していない・手放した・取り上げられたら nullptr）
    Usi* engine() const;
    /// 起動して初期化（usi〜readyok）している
    bool isInitializing() const;
    /// readyok を受け、指し手を頼める（終局の後は false。次の対局は起動し直す）
    bool isReady() const;

    /// 手番の探索を頼む
    void requestMove(const UsiPosition& position);
    /// 手番の定跡手を頼む
    void requestBookMove(const UsiPosition& position, const UsiMove& move, int delayMs,
                         std::optional<double> bookRatio = std::nullopt);
    /// 思考中の手にすぐ指させる
    void moveNow();
    /// 思考中の結果待ちを取りやめる
    void cancelThinking();
    /// 先読みの局面を忘れる（待った後など）
    void forgetPonder();

    /**
     * @brief 終局をエンジンに知らせる（探索・先読みを止めて gameover と quit を送る）
     *
     * 終局後の bestmove で着手・先読みを再開させない。quit に応答しなくても終了監視が強制終了する。
     * エンジンは枠に残す（思考情報・通信ログの表示を残す）。
     */
    void finish(GameOverResult result);
    /// 終局情報と自陣から MatchEnding::engineResult を解決して終局を知らせる（releaseSeat=true なら枠も空ける）
    void finishMatch(const MatchGameEndInfo& info, Turn side, bool releaseSeat = false);
    /// エンジンを手放して枠を空ける（quit を送る。思考情報・通信ログの表示は残す）
    void release();

signals:
    void initialized();
    void moveReady(const UsiMatchMove& move);
    /// 手番の探索に投了で答えた
    void resigned(Turn side);
    /// 手番の探索に入玉宣言勝ちで答えた
    void declaredWin(Turn side);
    /// 起動の失敗・異常終了・ほかの持ち主が枠を取った
    void errorOccurred(const QString& message);

private slots:
    void onEngineRevoked(QObject* owner);

private:
    EngineSlots* m_engines = nullptr;  ///< 非所有（エンジンは枠が持つ）
    EngineLease m_lease;
    bool m_finished = false;           ///< finish() で終局通知済み（思考表示のため枠に残した後の取り上げは異常にしない）
};

#endif // MATCHENGINESEAT_H
