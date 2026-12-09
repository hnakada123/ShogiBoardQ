/// @file p2pframes.cpp
/// @brief 対局フレームの外枠と payload の実装

#include "p2pframes.h"

#include "p2pdisplayname.h"

namespace P2p {

namespace {

CborValue u(quint64 value) { return CborValue::uint(value); }
CborValue b(const QByteArray& value) { return CborValue::bytes(value); }
CborValue t(const char* value) { return CborValue::text(value); }

bool isSide(quint64 side) { return side == kSideBlack || side == kSideWhite; }

std::optional<ErrorCode> errorCodeOf(quint64 value)
{
    if (value < 1 || value > kMaxErrorCode) return std::nullopt;
    return static_cast<ErrorCode>(value);
}

} // namespace

// ---------------------------------------------------------------- Frame

QByteArray Frame::encode() const
{
    return Cbor::encode(CborValue::array({u(Schema::Frame::kFrameVersion), u(static_cast<quint64>(type)), u(requestId), b(gameId), payload}));
}

namespace {

/**
 * @brief 外枠の規則（protocol/README.md 2章。type は 1〜11）で読む
 *
 * 通信プロセスと同じ判定で、共通の試験入力（protocol/testvectors/frames.txt）で確かめる。本番の読み取り（decode）と
 * 試験（isWellFormedEnvelope）が同じこの関数を通る。
 */
std::optional<Frame> readEnvelope(QByteArrayView bytes, QString* error)
{
    const auto fail = [error](const QString& reason) {
        if (error) *error = reason;
        return std::nullopt;
    };
    if (bytes.isEmpty() || bytes.size() > kMaxFrameBytes) return fail(QStringLiteral("frame size out of range"));
    QString cborError;
    const std::optional<CborValue> root = Cbor::decode(bytes, &cborError);
    if (!root) return fail(QStringLiteral("frame is not deterministic CBOR: %1").arg(cborError));
    CborCursor c(*root, nullptr, 5);
    const quint64 version = c.nextUInt(0xFFFF);
    const quint64 type = c.nextUInt(0xFFFF);
    Frame frame;
    frame.requestId = c.nextUInt(0xFFFFFFFFFFFFFFFFULL);
    frame.gameId = c.nextBytes(kHashSize);
    const CborValue& payload = c.nextItem();
    if (!c.ok() || !payload.isArray()) return fail(QStringLiteral("malformed frame envelope"));
    if (version != Schema::Frame::kFrameVersion) return fail(QStringLiteral("unsupported frame version"));
    if (type < 1 || type > static_cast<quint64>(FrameType::InviteToken)) return fail(QStringLiteral("unknown frame type"));
    frame.type = static_cast<FrameType>(type);
    frame.payload = payload;
    return frame;
}

} // namespace

bool Frame::isWellFormedEnvelope(QByteArrayView bytes)
{
    return readEnvelope(bytes, nullptr).has_value();
}

std::optional<Frame> Frame::decode(QByteArrayView bytes, QString* error)
{
    std::optional<Frame> frame = readEnvelope(bytes, error);
    if (!frame) return std::nullopt;
    // INVITE_TOKEN は通信プロセスが処理し、対局・UI側には届かない
    if (frame->type == FrameType::InviteToken) {
        if (error) *error = QStringLiteral("INVITE_TOKEN is not for the game");
        return std::nullopt;
    }
    return frame;
}

// ---------------------------------------------------------------- HELLO

CborValue HelloPayload::toCbor() const
{
    std::vector<CborValue> conditions;
    // 先後が決まる前なので、Rules は種別を入れない値（v1）。種別は playerKind と START_AGREEMENT の Rules で伝える
    if (timeControl) conditions = {Rules::v1(), timeControl->toCbor(), NetworkPolicy::v1().toCbor()};
    std::vector<CborValue> versions{u(kVersionBase)};
    if (supportsPlayerKinds) versions.push_back(u(kVersionPlayerKinds));
    // 人間なら版 1 と同じ形（版 1 だけの実装も読める）。エンジンなら末尾に種別を足した版 2 の形
    const bool withKind = playerKind != PlayerKind::Human;
    std::vector<CborValue> items{t("SBQ-HELLO"), u(withKind ? kVersionPlayerKinds : kVersionBase), u(role), b(networkId),
                                 CborValue::array(std::move(versions)), b(peerId), b(connectionRandom), b(playerKey),
                                 b(sessionKey), CborValue::text(displayName), u(static_cast<quint64>(sidePreference)),
                                 b(offerId), b(coin), CborValue::array(std::move(conditions))};
    if (withKind) items.push_back(CborValue::text(playerKindLabel(playerKind)));
    return CborValue::array(std::move(items));
}

std::optional<HelloPayload> HelloPayload::fromCbor(const CborValue& value)
{
    // 2番目の要素がこの値の版。版 1 は 14 要素、版 2 は末尾に対局者の種別を足した 15 要素
    const bool withKind = value.isArray() && value.items().size() == 15 && value.items()[1].isUInt()
        && value.items()[1].toUInt() == kVersionPlayerKinds;
    CborCursor c(value, "SBQ-HELLO", withKind ? 15 : 14, withKind ? kVersionPlayerKinds : kVersionBase);
    HelloPayload h;
    h.role = static_cast<quint8>(c.nextUInt(2));
    h.networkId = c.nextBytes(kHashSize);
    const std::vector<CborValue>& versions = c.nextArray(8);
    h.peerId = c.nextBytesUpTo(kMaxPeerIdBytes);
    h.connectionRandom = c.nextBytes(kNonceSize);
    h.playerKey = c.nextBytes(kPublicKeySize);
    h.sessionKey = c.nextBytes(kPublicKeySize);
    const CborValue& displayNameRaw = c.nextItem();
    if (!displayNameRaw.isText() || displayNameRaw.data().size() > DisplayName::kMaxBytes) {
        c.fail();
    } else {
        h.displayName = displayNameRaw.toText();
    }
    const quint64 side = c.nextUInt(2);
    h.offerId = c.nextBytes(kHashSize);
    h.coin = c.nextBytes(kHashSize);
    const std::vector<CborValue>& conditions = c.nextArray(3);
    const std::optional<PlayerKind> kind =
        withKind ? playerKindFromLabel(c.nextAscii(16)) : std::optional<PlayerKind>(PlayerKind::Human);
    if (!c.ok() || h.role < kRoleApplicant || h.peerId.isEmpty() || !kind) return std::nullopt;
    bool supportsV1 = false;
    h.supportsPlayerKinds = false;
    for (const CborValue& v : versions) {
        supportsV1 = supportsV1 || (v.isUInt() && v.toUInt() == kVersionBase);
        h.supportsPlayerKinds = h.supportsPlayerKinds || (v.isUInt() && v.toUInt() == kVersionPlayerKinds);
    }
    // 表示名は受け取ったバイト列のまま判定する（QString にすると先頭の BOM が消える）
    if (!supportsV1 || !DisplayName::isValidUtf8(displayNameRaw.data())) return std::nullopt;
    // 版 2 の形を送れるのは、一覧に版 2 を入れた募集側だけ
    if (withKind && (h.role != kRoleHost || !h.supportsPlayerKinds)) return std::nullopt;
    h.playerKind = *kind;
    h.sidePreference = static_cast<SidePreference>(side);
    if (h.role == kRoleApplicant) {
        if (!conditions.empty()) return std::nullopt;
    } else {
        if (conditions.size() != 3 || !Rules::isV1(conditions[0]) || !NetworkPolicy::fromCbor(conditions[2])) {
            return std::nullopt;
        }
        h.timeControl = TimeControlTerms::fromCbor(conditions[1]);
        if (!h.timeControl) return std::nullopt;
    }
    return h;
}

CborValue ReconnectHello::toCbor() const
{
    return CborValue::array({t("SBQ-RECONNECT"), u(1), u(side), b(connectionRandom)});
}

std::optional<ReconnectHello> ReconnectHello::fromCbor(const CborValue& value)
{
    CborCursor c(value, "SBQ-RECONNECT", 4);
    ReconnectHello h;
    const quint64 side = c.nextUInt(2);
    h.connectionRandom = c.nextBytes(kNonceSize);
    if (!c.ok() || !isSide(side)) return std::nullopt;
    h.side = static_cast<quint8>(side);
    return h;
}

// ---------------------------------------------------------------- 開始

CborValue StartAgreementPayload::toCbor() const
{
    return CborValue::array({agreement.toCbor(), rules.toCbor(), timeControl.toCbor(), NetworkPolicy::v1().toCbor()});
}

std::optional<StartAgreementPayload> StartAgreementPayload::fromCbor(const CborValue& value)
{
    CborCursor c(value, nullptr, 4);
    const std::optional<StartAgreement> agreement = StartAgreement::fromCbor(c.nextItem());
    const std::optional<RulesTerms> rules = RulesTerms::fromCbor(c.nextItem());
    const std::optional<TimeControlTerms> terms = TimeControlTerms::fromCbor(c.nextItem());
    const std::optional<NetworkPolicy> policy = NetworkPolicy::fromCbor(c.nextItem());
    if (!c.ok() || !agreement || !rules || !terms || !policy) return std::nullopt;
    StartAgreementPayload p;
    p.agreement = *agreement;
    p.rules = *rules;
    p.timeControl = *terms;
    // 条件の配列のハッシュが合意と一致すること
    if (p.agreement.rulesHash != p.rules.hash() || p.agreement.timeControlHash != p.timeControl.hash()
        || p.agreement.networkPolicyHash != NetworkPolicy::v1().hash()) {
        return std::nullopt;
    }
    return p;
}

CborValue startSignaturePayload(const SideSignature& s)
{
    return CborValue::array({u(s.side), b(s.signature)});
}

std::optional<SideSignature> parseStartSignature(const CborValue& value)
{
    CborCursor c(value, nullptr, 2);
    SideSignature s;
    const quint64 side = c.nextUInt(2);
    s.signature = c.nextBytes(kSignatureSize);
    if (!c.ok() || !isSide(side)) return std::nullopt;
    s.side = static_cast<quint8>(side);
    return s;
}

// ---------------------------------------------------------------- 着手

CborValue StateProposePayload::toCbor() const
{
    return CborValue::array({state.toCbor(), b(signature)});
}

std::optional<StateProposePayload> StateProposePayload::fromCbor(const CborValue& value)
{
    CborCursor c(value, nullptr, 2);
    const std::optional<GameState> state = GameState::fromCbor(c.nextItem());
    StateProposePayload p;
    p.signature = c.nextBytes(kSignatureSize);
    if (!c.ok() || !state) return std::nullopt;
    p.state = *state;
    return p;
}

CborValue StateAcceptPayload::toCbor() const
{
    return CborValue::array({u(ply), b(stateHash), b(signature)});
}

std::optional<StateAcceptPayload> StateAcceptPayload::fromCbor(const CborValue& value)
{
    CborCursor c(value, nullptr, 3);
    StateAcceptPayload p;
    p.ply = static_cast<quint32>(c.nextUInt(kMaxPly));
    p.stateHash = c.nextBytes(kHashSize);
    p.signature = c.nextBytes(kSignatureSize);
    if (!c.ok()) return std::nullopt;
    return p;
}

// ---------------------------------------------------------------- 制御

CborValue ControlPayload::toCbor() const
{
    return CborValue::array({control.toCbor(), body, b(signature)});
}

std::optional<ControlPayload> ControlPayload::fromCbor(const CborValue& value)
{
    CborCursor c(value, nullptr, 3);
    const std::optional<Control> control = Control::fromCbor(c.nextItem());
    ControlPayload p;
    p.body = c.nextItem();
    p.signature = c.nextBytes(kSignatureSize);
    if (!c.ok() || !control || !p.body.isArray() || Cbor::hash(p.body) != control->bodyHash) return std::nullopt;
    p.control = *control;
    p.parsedBody = ControlBody::parse(p.control.kind, p.body);
    return p;
}

CborValue SyncRequestPayload::toCbor() const
{
    return CborValue::array({u(fromPly), b(previousStateHash)});
}

std::optional<SyncRequestPayload> SyncRequestPayload::fromCbor(const CborValue& value)
{
    CborCursor c(value, nullptr, 2);
    SyncRequestPayload p;
    p.fromPly = static_cast<quint32>(c.nextUInt(kMaxPly));
    p.previousStateHash = c.nextBytes(kHashSize);
    if (!c.ok() || p.fromPly < 1) return std::nullopt;
    return p;
}

CborValue SyncChunkPayload::toCbor() const
{
    std::vector<CborValue> items;
    items.reserve(states.size());
    for (const SignedState& s : states) items.push_back(s.toCbor());
    return CborValue::array({CborValue::array(std::move(items)), u(final ? 1 : 0)});
}

std::optional<SyncChunkPayload> SyncChunkPayload::fromCbor(const CborValue& value)
{
    CborCursor c(value, nullptr, 2);
    const std::vector<CborValue>& items = c.nextArray(kMaxSyncChunkStates);
    const quint64 final = c.nextUInt(1);
    if (!c.ok()) return std::nullopt;
    SyncChunkPayload p;
    p.final = final == 1;
    for (const CborValue& item : items) {
        // 照合で送るのは、双方が承認した状態だけ
        std::optional<SignedState> s = SignedState::fromCbor(item, SignedState::Approvals::Both);
        if (!s) return std::nullopt;
        p.states.push_back(std::move(*s));
    }
    return p;
}

// ---------------------------------------------------------------- 結果

CborValue ResultSignaturePayload::toCbor() const
{
    return CborValue::array({result.toCbor(), u(signature.side), b(signature.signature)});
}

std::optional<ResultSignaturePayload> ResultSignaturePayload::fromCbor(const CborValue& value)
{
    CborCursor c(value, nullptr, 3);
    const std::optional<FinalResult> result = FinalResult::fromCbor(c.nextItem());
    ResultSignaturePayload p;
    const quint64 side = c.nextUInt(2);
    p.signature.signature = c.nextBytes(kSignatureSize);
    if (!c.ok() || !result || !isSide(side)) return std::nullopt;
    p.result = *result;
    p.signature.side = static_cast<quint8>(side);
    return p;
}

CborValue rejectPayload(ErrorCode code)
{
    return CborValue::array({u(static_cast<quint64>(code))});
}

std::optional<ErrorCode> parseReject(const CborValue& value)
{
    CborCursor c(value, nullptr, 1);
    const quint64 code = c.nextUInt(0xFF);
    if (!c.ok()) return std::nullopt;
    return errorCodeOf(code);
}

Frame rejectFrame(ErrorCode code)
{
    Frame frame;
    frame.type = FrameType::Reject;
    frame.requestId = 1;
    frame.gameId = zeroHash();
    frame.payload = rejectPayload(code);
    return frame;
}

// ---------------------------------------------------------------- CONTROL の body

CborValue ControlBody::ready(const QByteArray& state0Hash) { return CborValue::array({b(state0Hash)}); }
CborValue ControlBody::resume(quint32 latestPly, const QByteArray& latestStateHash)
{
    return CborValue::array({u(latestPly), b(latestStateHash)});
}
CborValue ControlBody::abort(const QByteArray& latestStateHash, ErrorCode reason)
{
    return CborValue::array({b(latestStateHash), u(static_cast<quint64>(reason))});
}
CborValue ControlBody::error(ErrorCode code, quint32 relatedPly)
{
    return CborValue::array({u(static_cast<quint64>(code)), u(relatedPly)});
}
CborValue ControlBody::decline(const QByteArray& proposalBodyHash) { return CborValue::array({b(proposalBodyHash)}); }

ControlBody::Parsed ControlBody::parse(ControlKind kind, const CborValue& body)
{
    switch (kind) {
    case ControlKind::Ready:
        if (auto hash = parseReady(body)) return Ready{std::move(*hash)};
        return std::monostate{};
    case ControlKind::Resume:
        if (auto r = parseResume(body)) return std::move(*r);
        return std::monostate{};
    case ControlKind::ResultPropose:
        if (auto res = FinalResult::fromCbor(body)) return std::move(*res);
        return std::monostate{};
    case ControlKind::Abort:
        if (auto reason = parseAbort(body)) return Abort{*reason};
        return std::monostate{};
    case ControlKind::Error:
        if (auto code = parseError(body)) return Error{*code};
        return std::monostate{};
    case ControlKind::ResultDecline:
        if (auto hash = parseDecline(body)) return Decline{std::move(*hash)};
        return std::monostate{};
    }
    return std::monostate{};
}

std::optional<QByteArray> ControlBody::parseReady(const CborValue& body)
{
    CborCursor c(body, nullptr, 1);
    QByteArray hash = c.nextBytes(kHashSize);
    if (!c.ok()) return std::nullopt;
    return hash;
}

std::optional<ControlBody::Resume> ControlBody::parseResume(const CborValue& body)
{
    CborCursor c(body, nullptr, 2);
    Resume resume;
    resume.latestPly = static_cast<quint32>(c.nextUInt(kMaxPly));
    resume.latestStateHash = c.nextBytes(kHashSize);
    if (!c.ok()) return std::nullopt;
    return resume;
}

std::optional<ErrorCode> ControlBody::parseAbort(const CborValue& body)
{
    CborCursor c(body, nullptr, 2);
    c.nextBytes(kHashSize);   // latestStateHash
    const std::optional<ErrorCode> reason = errorCodeOf(c.nextUInt(0xFF));
    if (!c.ok()) return std::nullopt;
    return reason;
}

std::optional<ErrorCode> ControlBody::parseError(const CborValue& body)
{
    CborCursor c(body, nullptr, 2);
    const std::optional<ErrorCode> code = errorCodeOf(c.nextUInt(0xFF));
    c.nextUInt(kMaxPly);   // relatedPly
    if (!c.ok()) return std::nullopt;
    return code;
}

std::optional<QByteArray> ControlBody::parseDecline(const CborValue& body)
{
    CborCursor c(body, nullptr, 1);
    QByteArray hash = c.nextBytes(kHashSize);
    if (!c.ok()) return std::nullopt;
    return hash;
}

} // namespace P2p
