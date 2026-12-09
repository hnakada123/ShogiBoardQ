#ifndef P2PFRAMES_H
#define P2PFRAMES_H

/// @file p2pframes.h
/// @brief 対局フレームの外枠と payload（protocol/README.md 2章・protocol/game-frames.md 2章・3章）

#include <QByteArray>
#include <QByteArrayView>
#include <QString>

#include <optional>
#include <variant>
#include <vector>

#include "p2pprotocol.h"
#include "p2pschema_generated.h"

namespace P2p {

/// フレーム1件の上限（64 KiB）
inline constexpr qsizetype kMaxFrameBytes = Schema::Frame::kMaxFrameBytes;
/// PeerId のバイナリの長さの上限
inline constexpr int kMaxPeerIdBytes = 64;
/// SYNC_CHUNK 1回の状態の数の上限
inline constexpr std::size_t kMaxSyncChunkStates = 64;

enum class FrameType : quint16 {
    Hello = Schema::Frame::kTypeHello,
    StartAgreement = Schema::Frame::kTypeStartAgreement,
    StartSignature = Schema::Frame::kTypeStartSignature,
    StatePropose = Schema::Frame::kTypeStatePropose,
    StateAccept = Schema::Frame::kTypeStateAccept,
    Control = Schema::Frame::kTypeControl,
    SyncRequest = Schema::Frame::kTypeSyncRequest,
    SyncChunk = Schema::Frame::kTypeSyncChunk,
    ResultSignature = Schema::Frame::kTypeResultSignature,
    Reject = Schema::Frame::kTypeReject,
    InviteToken = Schema::Frame::kTypeInviteToken,
};

/// 開始前の拒否・対局中のエラー・中断の理由（protocol/game-frames.md 2章）
enum class ErrorCode : quint8 {
    UnsupportedVersion = 1, WrongNetwork = 2, Busy = 3, Expired = 4, ConditionMismatch = 5,
    InvalidSignature = 6, InvalidMove = 7, StateConflict = 8, ClockMismatch = 9, LimitExceeded = 10,
    StorageError = 11, Cancelled = 12, DisconnectLimit = 13, GameTimeLimit = 14, ClockDiscontinuity = 15,
};
inline constexpr quint8 kMaxErrorCode = 15;

/// 先後（フレームの side。1=先手、2=後手）
inline constexpr quint8 kSideBlack = 1;
inline constexpr quint8 kSideWhite = 2;

/// 手番の側を、フレーム・記録に書く数（kSideBlack・kSideWhite）にする
inline quint8 sideCode(Turn side) { return side == Turn::Black ? kSideBlack : kSideWhite; }
/// フレーム・記録の数を手番の側にする（どちらでもなければ nullopt）
inline std::optional<Turn> sideOfCode(quint64 code)
{
    if (code == kSideBlack) return Turn::Black;
    if (code == kSideWhite) return Turn::White;
    return std::nullopt;
}
/// 申込側・募集側（HELLO の role）
inline constexpr quint8 kRoleApplicant = 1;
inline constexpr quint8 kRoleHost = 2;
/// 先後の希望（0=指定なし、1=先手、2=後手）
enum class SidePreference : quint8 { None = 0, Black = 1, White = 2 };

/// フレームの外枠
struct Frame {
    FrameType type = FrameType::Hello;
    quint64 requestId = 0;
    QByteArray gameId;
    CborValue payload;   ///< 配列

    QByteArray encode() const;
    /// 上限・決定的CBOR・外枠を確かめて読む。INVITE_TOKEN は対局・UI側に届かないはずなので拒否する
    static std::optional<Frame> decode(QByteArrayView bytes, QString* error = nullptr);
    /// 外枠の規則（protocol/README.md 2章。type は 1〜11）に合うか。通信プロセスと同じ判定で、decode も同じ規則で読む
    static bool isWellFormedEnvelope(QByteArrayView bytes);
};

/// HELLO（開始前）
struct HelloPayload {
    quint8 role = kRoleApplicant;
    QByteArray networkId;
    QByteArray peerId;
    QByteArray connectionRandom;
    QByteArray playerKey;
    QByteArray sessionKey;
    QString displayName;
    SidePreference sidePreference = SidePreference::None;
    QByteArray offerId;      ///< 招待ではゼロ32バイト
    QByteArray coin;         ///< 申込側は commitA、募集側は nonceB
    /// 募集側だけが入れる持ち時間（Rules と NetworkPolicy は v1 の値）
    std::optional<TimeControlTerms> timeControl;
    /// 対応する版の一覧に版 2（対局者の種別）があるか。版 1 だけの実装（2026-11-20 より前の ShogiBoardQ）の HELLO では false
    bool supportsPlayerKinds = true;
    /**
     * @brief 募集側の対局者の種別
     *
     * 人間なら版 1 と同じ形の HELLO、エンジンなら末尾に種別を足した版 2 の形の HELLO になる（版 2 の形は、申込側の
     * 一覧に版 2 があるときだけ送る）。申込側は最初に送るので常に版 1 の形で、種別は START_AGREEMENT の Rules で伝える。
     */
    PlayerKind playerKind = PlayerKind::Human;

    CborValue toCbor() const;
    /// 形・表示名の規則・条件を確かめて読む（role に合わない条件の有無・申込側の版 2 の形も拒否する）
    static std::optional<HelloPayload> fromCbor(const CborValue& value);
};

/// HELLO（再接続）
struct ReconnectHello {
    quint8 side = kSideBlack;
    QByteArray connectionRandom;

    CborValue toCbor() const;
    static std::optional<ReconnectHello> fromCbor(const CborValue& value);
};

struct StartAgreementPayload {
    StartAgreement agreement;
    RulesTerms rules;   ///< 先手・後手の対局者の種別（申込側が、先後と双方の種別から作る）
    TimeControlTerms timeControl;

    CborValue toCbor() const;
    static std::optional<StartAgreementPayload> fromCbor(const CborValue& value);
};

/// START_SIGNATURE・RESULT_SIGNATURE の側と署名
struct SideSignature {
    quint8 side = kSideBlack;
    QByteArray signature;
};

CborValue startSignaturePayload(const SideSignature& s);
std::optional<SideSignature> parseStartSignature(const CborValue& value);

struct StateProposePayload {
    GameState state;
    QByteArray signature;

    CborValue toCbor() const;
    static std::optional<StateProposePayload> fromCbor(const CborValue& value);
};

struct StateAcceptPayload {
    quint32 ply = 0;
    QByteArray stateHash;
    QByteArray signature;

    CborValue toCbor() const;
    static std::optional<StateAcceptPayload> fromCbor(const CborValue& value);
};

/// CONTROL の body の型付き表現（ControlPayload::fromCbor で1回だけパースされる）
namespace ControlBody {
struct Ready { QByteArray state0Hash; };
struct Resume { quint32 latestPly = 0; QByteArray latestStateHash; };
struct Abort { ErrorCode reason = ErrorCode::Cancelled; };
struct Error { ErrorCode code = ErrorCode::ConditionMismatch; };
struct Decline { QByteArray proposalBodyHash; };
using Parsed = std::variant<std::monostate, Ready, Resume, FinalResult, Abort, Error, Decline>;

CborValue ready(const QByteArray& state0Hash);
CborValue resume(quint32 latestPly, const QByteArray& latestStateHash);
CborValue abort(const QByteArray& latestStateHash, ErrorCode reason);
CborValue error(ErrorCode code, quint32 relatedPly);
CborValue decline(const QByteArray& proposalBodyHash);

/// ControlKind に応じた body の1回パース（形が合わなければ std::monostate）
Parsed parse(ControlKind kind, const CborValue& body);

std::optional<QByteArray> parseReady(const CborValue& body);
std::optional<Resume> parseResume(const CborValue& body);
/// ABORT の reasonCode（latestStateHash は形だけ確かめる。受けた側は使わない）
std::optional<ErrorCode> parseAbort(const CborValue& body);
/// ERROR の errorCode（relatedPly は形だけ確かめる。受けた側は使わない）
std::optional<ErrorCode> parseError(const CborValue& body);
std::optional<QByteArray> parseDecline(const CborValue& body);
} // namespace ControlBody

struct ControlPayload {
    Control control;
    CborValue body;
    ControlBody::Parsed parsedBody;
    QByteArray signature;

    bool hasKnownBodyShape() const { return !std::holds_alternative<std::monostate>(parsedBody); }

    CborValue toCbor() const;
    /// 形と bodyHash の一致を確かめ、body を1回だけ型付きパースして読む（署名は呼ぶ側が確かめる）
    static std::optional<ControlPayload> fromCbor(const CborValue& value);
};

struct SyncRequestPayload {
    quint32 fromPly = 0;
    QByteArray previousStateHash;

    CborValue toCbor() const;
    static std::optional<SyncRequestPayload> fromCbor(const CborValue& value);
};

struct SyncChunkPayload {
    std::vector<SignedState> states;
    bool final = true;

    CborValue toCbor() const;
    static std::optional<SyncChunkPayload> fromCbor(const CborValue& value);
};

struct ResultSignaturePayload {
    FinalResult result;
    SideSignature signature;

    CborValue toCbor() const;
    static std::optional<ResultSignaturePayload> fromCbor(const CborValue& value);
};

CborValue rejectPayload(ErrorCode code);
std::optional<ErrorCode> parseReject(const CborValue& value);
/// 交渉を始める前の接続を断るフレーム（REJECT。対局ID が決まる前なのでゼロの gameId、その接続で最初のフレームなので
/// requestId は 1）
Frame rejectFrame(ErrorCode code);

} // namespace P2p

#endif // P2PFRAMES_H
