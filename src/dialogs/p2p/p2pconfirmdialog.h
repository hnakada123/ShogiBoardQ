#ifndef P2PCONFIRMDIALOG_H
#define P2PCONFIRMDIALOG_H

/// @file p2pconfirmdialog.h
/// @brief P2P対局の条件確認画面（相手・先後・持ち時間・ルール・記録に残る内容。実装仕様 5.4節・11章）

#include "appdialog.h"
#include <QByteArray>
#include <QPointer>
#include <QString>
#include <functional>

class P2pGameCoordinator;
struct P2pKnownPeer;
class P2pKnownPeers;
class QGroupBox;
class QLabel;
class QPushButton;
class QTimer;

/**
 * @brief 条件を確かめて開始を押す画面（モードレス）
 *
 * ハッシュ値だけを見せて同意を求めない。相手の開始署名を確かめるまで、相手のプレイヤーID は申告として出し、
 * 手元で付けた名前と確認済みの印は「申告された ID に付けてある名前」として出す。表示名は相手が自由に書ける文
 * なので、かぎ括弧で囲み、PlainText で出し、ウィンドウの題名とボタンに使わない。
 * プレイヤー鍵で開始合意に署名するのは、ここで開始を押したときだけ（司令塔の confirmStart）。
 */
class P2pConfirmDialog : public AppDialog
{
    Q_OBJECT
public:
    /// 条件確認画面の描画用データ（表示テキストと開始ボタンの状態）
    struct ViewModel {
        bool valid = false;
        QString opponentText;
        QString playerIdText;
        QString identityText;
        QString warningText;
        QString playersText;
        QString conditionsText;
        bool canStart = false;
        QString startButtonText;
    };

    P2pConfirmDialog(const P2pGameCoordinator* game, const P2pKnownPeers* knownPeers, bool hideUnknownNames,
                     QWidget* parent = nullptr);

    /// 開いている棋譜が未保存かの調べ方。未保存の間は、「開始」を押すと消えることを出す（友だちからの申し込みは、
    /// 前もって確かめる操作がないまま届く。交渉の途中には、答えを待つダイアログを出さない）
    void setUnsavedRecordCheck(std::function<bool()> hasUnsavedRecord);

    /// 交渉状態から表示用データを構築する（翻訳コンテキストは P2pConfirmDialog に統一）
    static ViewModel buildViewModel(const P2pGameCoordinator* game, const P2pKnownPeers* knownPeers,
                                    bool hideUnknownNames, bool startArmed);

signals:
    /// 「開始」を押した（受け手である P2pGameUiController が司令塔の confirmStart を呼ぶ）
    void confirmStartRequested();
    /// 交渉を取りやめる・閉じた（受け手が交渉中なら司令塔の cancelNegotiation を呼ぶ）
    void cancelNegotiationRequested();

public slots:
    /// 交渉の内容を出し直す
    void refresh();
    /// 閉じたら交渉を取りやめる
    void reject() override;

private slots:
    void onStart();
    void onCancel();
    void onTick();
    /// 友だちからの申し込みで、出してから少し待った後に「開始」を押せるようにする
    void armStart();

private:
    QGroupBox* buildOpponentBox(QWidget* parent);
    QGroupBox* buildConditionBox(QWidget* parent);
    static QString buildIdentityText(const P2pGameCoordinator* game, bool verified, const P2pKnownPeer* known);
    static QString buildWarningText(const P2pKnownPeers* knownPeers, const QString& displayName,
                                    const QByteArray& playerKey);
    static QString buildPlayersText(const P2pGameCoordinator* game);
    static QString buildConditionsText(const P2pGameCoordinator* game);
    /// 未保存の棋譜の注意を出す・隠す
    void updateUnsavedNotice();
    /// 取り消されるまでの残りを出す
    void showRemaining();
    QPointer<const P2pGameCoordinator> m_game;
    const P2pKnownPeers* m_knownPeers = nullptr;   ///< 非所有
    bool m_hideUnknownNames = false;
    QLabel* m_opponent = nullptr;
    QLabel* m_identity = nullptr;
    QLabel* m_warning = nullptr;
    QLabel* m_players = nullptr;   ///< だれが指すか（自分と相手。人間かエンジンか）
    QLabel* m_conditions = nullptr;
    QLabel* m_unsavedNotice = nullptr;   ///< 開いている棋譜が消えることの注意（未保存の間だけ）
    QLabel* m_remaining = nullptr;
    QLabel* m_playerId = nullptr;
    QPushButton* m_start = nullptr;
    QPushButton* m_cancel = nullptr;
    QTimer* m_timer = nullptr;
    /// 「開始」を押せる時間になったか（友だちからの申し込みだけ、出してから少し待つ）
    bool m_startArmed = true;
    std::function<bool()> m_hasUnsavedRecord;
};

#endif // P2PCONFIRMDIALOG_H
