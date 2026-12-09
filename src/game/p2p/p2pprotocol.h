#ifndef P2PPROTOCOL_H
#define P2PPROTOCOL_H

/// @file p2pprotocol.h
/// @brief P2P対局の条件・状態・開始合意・結果の値と、その決定的CBOR（protocol/game-frames.md 1章）

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <optional>
#include <utility>
#include <vector>

#include "p2pcbor.h"
#include "p2pschema_generated.h"
#include "shogitypes.h"

namespace P2p {

inline constexpr int kHashSize = 32;
inline constexpr int kNonceSize = 32;
inline constexpr int kPublicKeySize = 32;
inline constexpr int kSignatureSize = 64;
/// 1局の手数の上限（512手目を指したら終局）
inline constexpr quint32 kMaxPly = 512;
inline constexpr quint64 kMaxMainMs = 86'400'000;
inline constexpr quint64 kMaxByoyomiMs = 600'000;
inline constexpr int kMaxSfenBytes = 256;
/// 開始合意の期限（作成から）
inline constexpr quint64 kStartWindowSeconds = 180;

/// 先手か（black）を手番の側にする
inline Turn turnOf(bool black) { return black ? Turn::Black : Turn::White; }

/// 自分（me の側）の値と相手の値を、先手・後手の順の組にする
template <typename T>
std::pair<T, T> inSideOrder(Turn me, T mine, T theirs)
{
    return me == Turn::Black ? std::pair<T, T>{std::move(mine), std::move(theirs)}
                             : std::pair<T, T>{std::move(theirs), std::move(mine)};
}

/// ゼロ32バイト（対局ID が決まる前の gameId・State0 の前状態ハッシュ）
QByteArray zeroHash();

// ---------------------------------------------------------------- 条件

/// HELLO の「対応する版」の一覧に入れる版。版 2 は、版 1 に対局者の種別（エンジン）を足したもの
/// （外枠・フレームの形は版 1 と同じ。双方が人間の対局は、版 2 でも版 1 と同じバイト列になる）
inline constexpr quint64 kVersionBase = 1;
inline constexpr quint64 kVersionPlayerKinds = 2;

/// 対局者の種別（Rules の末尾の2つ。指すのが人間かエンジンか）
enum class PlayerKind : quint8 { Human, Engine };
/// Rules に書く語（"human"・"engine"）
QByteArray playerKindLabel(PlayerKind kind);
std::optional<PlayerKind> playerKindFromLabel(const QByteArray& label);

/**
 * @brief ルール（Rules）
 *
 * 平手・512手・千日手は引き分け・連続王手の千日手は負け・入玉宣言なしは固定で、変わるのは先手・後手の対局者の種別だけ。
 * 双方が署名する開始合意にこのハッシュが入るので、エンジンが指す側は、相手にも第三者にも分かる。
 */
struct RulesTerms {
    PlayerKind black = PlayerKind::Human;
    PlayerKind white = PlayerKind::Human;

    CborValue toCbor() const;
    QByteArray hash() const { return Cbor::hash(toCbor()); }
    /// 4つの値（種別の組み合わせ）のどれかと完全に同じときだけ読む
    static std::optional<RulesTerms> fromCbor(const CborValue& value);
    /// 自分の側と種別から作る
    static RulesTerms forSides(bool iAmBlack, PlayerKind mine, PlayerKind opponent)
    {
        return iAmBlack ? RulesTerms{mine, opponent} : RulesTerms{opponent, mine};
    }

    PlayerKind kind(bool blackSide) const { return blackSide ? black : white; }
    /// 双方が人間か（版 1 で使える唯一の値）
    bool isHumanOnly() const { return black == PlayerKind::Human && white == PlayerKind::Human; }

    friend bool operator==(const RulesTerms& a, const RulesTerms& b) { return a.black == b.black && a.white == b.white; }
    friend bool operator!=(const RulesTerms& a, const RulesTerms& b) { return !(a == b); }
};

/// 人間どうしの Rules（版 1 で使える唯一の値）と、どの Rules でも同じ開始局面
namespace Rules {
CborValue v1();
QByteArray v1Hash();
bool isV1(const CborValue& value);
/// 平手の初期局面（State0 の SFEN）
QByteArray initialSfen();
} // namespace Rules

/// 持ち時間（v1 は加算・遅延なし）
struct TimeControlTerms {
    quint64 mainMs = 600'000;
    quint64 byoyomiMs = 30'000;

    CborValue toCbor() const;
    QByteArray hash() const { return Cbor::hash(toCbor()); }
    bool isValid() const;
    static std::optional<TimeControlTerms> fromCbor(const CborValue& value);

    friend bool operator==(const TimeControlTerms& a, const TimeControlTerms& b)
    {
        return a.mainMs == b.mainMs && a.byoyomiMs == b.byoyomiMs;
    }
    friend bool operator!=(const TimeControlTerms& a, const TimeControlTerms& b) { return !(a == b); }
};

/// 通信の決まり（v1 は1つの値だけ）
struct NetworkPolicy {
    quint64 pingIntervalMs = 10'000;
    quint64 disconnectDetectMs = 30'000;
    quint64 reconnectWaitMs = 120'000;
    quint64 resendMs = 5'000;
    quint64 gameLimitMs = 86'400'000;
    quint64 toleranceMs = 10'000;
    quint64 disconnectTotalMs = 600'000;

    CborValue toCbor() const;
    QByteArray hash() const { return Cbor::hash(toCbor()); }
    static NetworkPolicy v1() { return NetworkPolicy{}; }
    /// v1 の値と同じときだけ読む
    static std::optional<NetworkPolicy> fromCbor(const CborValue& value);
};

// ---------------------------------------------------------------- 状態

/// 着手後の状態（State）
struct GameState {
    QByteArray gameId;
    quint32 ply = 0;
    QByteArray previousStateHash;
    QByteArray moveUsi;   ///< State0 は空
    QByteArray sfen;
    quint64 spentMs = 0;
    quint64 blackMainMs = 0;
    quint64 whiteMainMs = 0;

    /// side の残りの持ち時間
    quint64 mainMs(Turn side) const { return side == Turn::Black ? blackMainMs : whiteMainMs; }
    quint64& mainMs(Turn side) { return side == Turn::Black ? blackMainMs : whiteMainMs; }

    CborValue toCbor() const;
    QByteArray hash() const { return Cbor::hash(toCbor()); }
    static std::optional<GameState> fromCbor(const CborValue& value);

    friend bool operator==(const GameState& a, const GameState& b)
    {
        return a.gameId == b.gameId && a.ply == b.ply && a.previousStateHash == b.previousStateHash
            && a.moveUsi == b.moveUsi && a.sfen == b.sfen && a.spentMs == b.spentMs
            && a.blackMainMs == b.blackMainMs && a.whiteMainMs == b.whiteMainMs;
    }
    friend bool operator!=(const GameState& a, const GameState& b) { return !(a == b); }
};

/// 状態と、両方の一局用鍵による承認の署名（まだない署名は空）
struct SignedState {
    GameState state;
    QByteArray blackApproval;
    QByteArray whiteApproval;

    /// side の一局用鍵による承認
    const QByteArray& approval(Turn side) const { return side == Turn::Black ? blackApproval : whiteApproval; }
    QByteArray& approval(Turn side) { return side == Turn::Black ? blackApproval : whiteApproval; }

    /// 読むときに求める承認
    enum class Approvals {
        Both,      ///< 両方とも 64 バイト（再接続の照合で受け取る、双方が承認した状態）
        Optional,  ///< それぞれ 64 バイトか、まだない承認の空（証跡・ジャーナル）
    };

    /// [State, blackApproval, whiteApproval]（再接続の照合の SYNC_CHUNK と証跡で共通の形）
    CborValue toCbor() const;
    static std::optional<SignedState> fromCbor(const CborValue& value, Approvals approvals);
};

/// H(CBOR(Transcript))
QByteArray transcriptHash(const QByteArray& gameId, const std::vector<GameState>& states);

// ---------------------------------------------------------------- 開始合意

struct StartAgreement {
    QByteArray networkId;
    QByteArray blackNonce;
    QByteArray whiteNonce;
    QByteArray blackPlayerKey;
    QByteArray whitePlayerKey;
    QByteArray blackSessionKey;
    QByteArray whiteSessionKey;
    QByteArray blackPeerIdHash;
    QByteArray whitePeerIdHash;
    QByteArray rulesHash;
    QByteArray timeControlHash;
    QByteArray networkPolicyHash;
    quint64 startBefore = 0;

    CborValue toCbor() const;
    /// 対局ID（H(CBOR(StartAgreement))）
    QByteArray gameId() const { return Cbor::hash(toCbor()); }
    /// 4つの公開鍵・2つの PeerId のハッシュがそれぞれ異なるか
    bool hasDistinctKeys() const;
    static std::optional<StartAgreement> fromCbor(const CborValue& value);

    QByteArray playerKey(bool black) const { return black ? blackPlayerKey : whitePlayerKey; }
    QByteArray sessionKey(bool black) const { return black ? blackSessionKey : whiteSessionKey; }
    QByteArray peerIdHash(bool black) const { return black ? blackPeerIdHash : whitePeerIdHash; }
};

// ---------------------------------------------------------------- 署名の対象

/// StateApproval（一局用鍵で署名する）
CborValue stateApproval(const QByteArray& gameId, quint32 ply, const QByteArray& stateHash);

/// 制御メッセージの種類
enum class ControlKind : quint8 { Ready = 1, Resume = 2, ResultPropose = 3, Abort = 4, Error = 5, ResultDecline = 6 };

/// Control（一局用鍵で署名する）
struct Control {
    QByteArray gameId;
    QByteArray connectionId;
    quint64 sequence = 0;
    ControlKind kind = ControlKind::Ready;
    QByteArray bodyHash;

    CborValue toCbor() const;
    static std::optional<Control> fromCbor(const CborValue& value);
};

/// 終局の結果
enum class Outcome : quint8 { BlackWins = 1, WhiteWins = 2, Draw = 3, Aborted = 4 };
/// 終局の原因
enum class Cause : quint8 {
    Resign = 1, Checkmate = 2, Timeout = 3, Repetition = 4, PerpetualCheck = 5,
    AgreedDraw = 6, MaxPly = 7, AgreedAbort = 8
};
/// cause に許される outcome か（実装仕様 8章の表）
bool isAllowedOutcome(Cause cause, Outcome outcome);

/// FinalResult（プレイヤー鍵で署名する）
struct FinalResult {
    QByteArray gameId;
    QByteArray finalStateHash;
    QByteArray transcriptHash;
    quint32 ply = 0;
    Outcome outcome = Outcome::Draw;
    Cause cause = Cause::AgreedDraw;

    CborValue toCbor() const;
    /// 結果の識別子 resultDigest
    QByteArray digest() const { return Cbor::hash(toCbor()); }
    static std::optional<FinalResult> fromCbor(const CborValue& value);

    friend bool operator==(const FinalResult& a, const FinalResult& b)
    {
        return a.gameId == b.gameId && a.finalStateHash == b.finalStateHash && a.transcriptHash == b.transcriptHash
            && a.ply == b.ply && a.outcome == b.outcome && a.cause == b.cause;
    }
    friend bool operator!=(const FinalResult& a, const FinalResult& b) { return !(a == b); }
};

// ---------------------------------------------------------------- 識別子

/// ローカルのネットワーク（同じ PC・同じ LAN）の名前（protocol/README.md 1.1節）
inline constexpr auto& kLocalNetworkName = Schema::Network::kLocalName;
/// インターネットのネットワークの名前
inline constexpr auto& kInternetNetworkName = Schema::Network::kInternetName;

/// このビルドが参加できるネットワーク（protocol/README.md 1.1節）
struct NetworkInfo {
    const char* name;
    bool local;        ///< ローカルのネットワーク（loopback を使う。使用期限なし）
};
/// 参加できるネットワークの一覧
const std::vector<NetworkInfo>& allowedNetworks();
/// 一覧にある名前か
std::optional<NetworkInfo> findNetwork(const QString& name);

/// networkId = H(CBOR(["SBQ-NETWORK", 1, networkName]))
QByteArray networkId(const QByteArray& networkName);

/// 先後の決定の commit = H(CBOR(["SBQ-COMMIT", 1, nonceA]))
QByteArray coinCommit(const QByteArray& nonceA);
/// 申込側が先手か（H(CBOR(["SBQ-COIN", 1, nonceA, nonceB])) の最後のバイトの最下位ビットが0）
bool applicantIsBlack(const QByteArray& nonceA, const QByteArray& nonceB);
/// connectionId = H(CBOR(["SBQ-CONN", 1, gameId, blackRandom, whiteRandom]))
QByteArray connectionId(const QByteArray& gameId, const QByteArray& blackRandom, const QByteArray& whiteRandom);
/// 確認コード（5桁の数字6組）。2つの公開鍵の順によらない（実装仕様 3.4節）
QStringList verificationCode(const QByteArray& keyA, const QByteArray& keyB);

} // namespace P2p

#endif // P2PPROTOCOL_H
