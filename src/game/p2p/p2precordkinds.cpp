/// @file p2precordkinds.cpp
/// @brief 対局ジャーナルの件の形の実装

#include "p2precordkinds.h"

namespace P2p {

namespace RecordKinds {

namespace {

// 件のラベル（書き手と読み手で共有する）
constexpr char kStart[] = "J-START";
constexpr char kStartSignature[] = "J-STARTSIG";
constexpr char kState[] = "J-STATE";
constexpr char kResult[] = "J-RESULT";
constexpr char kResultSignature[] = "J-RESULTSIG";
constexpr char kConflict[] = "J-CONFLICT";
constexpr char kControl[] = "J-CONTROL";
constexpr char kEnding[] = "J-END";

} // namespace

CborValue start(const StartAgreement& agreement, const RulesTerms& rules, const TimeControlTerms& terms, quint8 mySide,
                const QString& opponentDisplayName)
{
    std::vector<CborValue> items{CborValue::text(kStart), agreement.toCbor(), terms.toCbor(), CborValue::uint(mySide),
                                 CborValue::text(opponentDisplayName)};
    if (!rules.isHumanOnly()) items.push_back(rules.toCbor());
    return CborValue::array(std::move(items));
}

CborValue startSignature(quint8 side, const QByteArray& signature)
{
    return CborValue::array({CborValue::text(kStartSignature), CborValue::uint(side), CborValue::bytes(signature)});
}

CborValue state(const SignedState& s)
{
    // 件の種類の語の後に、証跡と同じ [State, blackApproval, whiteApproval] の3つの欄を並べる
    const CborValue fields = s.toCbor();
    std::vector<CborValue> items{CborValue::text(kState)};
    items.insert(items.end(), fields.items().begin(), fields.items().end());
    return CborValue::array(std::move(items));
}

CborValue resultDigest(const FinalResult& result)
{
    return CborValue::array({CborValue::text(kResult), CborValue::bytes(result.digest()), result.toCbor()});
}

CborValue resultSignature(quint8 side, const QByteArray& signature)
{
    return CborValue::array({CborValue::text(kResultSignature), CborValue::uint(side), CborValue::bytes(signature)});
}

CborValue conflict(const GameState& first, const QByteArray& firstSignature, const GameState& second,
                   const QByteArray& secondSignature)
{
    return CborValue::array({CborValue::text(kConflict), first.toCbor(), CborValue::bytes(firstSignature),
                             second.toCbor(), CborValue::bytes(secondSignature)});
}

CborValue control(bool sent, const CborValue& controlPayload)
{
    return CborValue::array({CborValue::text(kControl), CborValue::uint(sent ? 1 : 0), controlPayload});
}

CborValue ending(Settlement settlement)
{
    return CborValue::array({CborValue::text(kEnding), CborValue::text(settlementName(settlement).toLatin1())});
}

bool needsImmediateSync(const CborValue& record)
{
    CborCursor c(record, nullptr, 3);
    const bool isReceivedControl = c.expectText(kControl) && c.nextUInt(0) == 0;
    (void)c.nextItem();
    return !(isReceivedControl && c.ok());
}

std::optional<JournalReplay> replay(const std::vector<CborValue>& records)
{
    JournalReplay out;
    Evidence& e = out.evidence;
    bool started = false;
    for (const CborValue& record : records) {
        if (!record.isArray() || record.items().empty() || !record.items()[0].isText()) continue;
        const QByteArray& kind = record.items()[0].data();
        const std::size_t size = record.items().size();
        if (kind == kStart && (size == 5 || size == 6)) {
            CborCursor c(record, nullptr, size);
            c.expectText(kStart);
            const std::optional<StartAgreement> agreement = StartAgreement::fromCbor(c.nextItem());
            const std::optional<TimeControlTerms> terms = TimeControlTerms::fromCbor(c.nextItem());
            const CborValue& sideItem = c.nextItem();
            const CborValue& nameItem = c.nextItem();
            // 対局者の種別の無い件は、双方人間の対局
            const std::optional<RulesTerms> rules = (size == 6) ? RulesTerms::fromCbor(c.nextItem()) : RulesTerms{};
            if (!c.ok() || !agreement || !terms || !rules) return std::nullopt;
            e.agreement = *agreement;
            e.rules = *rules;
            e.timeControl = *terms;
            const std::optional<Turn> mine = sideItem.isUInt() ? sideOfCode(sideItem.toUInt()) : std::nullopt;
            out.mySide = sideCode(mine.value_or(Turn::Black));
            out.opponentDisplayName = nameItem.isText() ? nameItem.toText() : QString();
            started = true;
        } else if (!started) {
            continue;
        } else if (kind == kStartSignature && size == 3) {
            CborCursor c(record, nullptr, 3);
            c.expectText(kStartSignature);
            const quint64 code = c.nextUInt(~quint64(0));
            const CborValue& sigItem = c.nextItem();
            if (c.ok() && sigItem.isBytes()) {
                if (const std::optional<Turn> side = sideOfCode(code)) e.startSignature(*side) = sigItem.data();
            }
        } else if (kind == kState && size == 4) {
            CborCursor c(record, nullptr, 4);
            c.expectText(kState);
            const CborValue& stateItem = c.nextItem();
            const CborValue& blackApp = c.nextItem();
            const CborValue& whiteApp = c.nextItem();
            if (!c.ok()) continue;
            const std::optional<SignedState> s = SignedState::fromCbor(
                CborValue::array({stateItem, blackApp, whiteApp}), SignedState::Approvals::Optional);
            if (!s) continue;
            const quint32 ply = s->state.ply;
            // 同じ手数の記録は新しいもの（署名が足されたもの）で置き換える
            if (ply < e.states.size()) {
                e.states[ply] = *s;
                e.states.resize(ply + 1);
            } else if (ply == e.states.size()) {
                e.states.push_back(*s);
            }
        } else if (kind == kResult && size == 3) {
            CborCursor c(record, nullptr, 3);
            c.expectText(kResult);
            (void)c.nextItem();
            const CborValue& resultItem = c.nextItem();
            if (c.ok()) e.result = FinalResult::fromCbor(resultItem);
        } else if (kind == kResultSignature && size == 3) {
            CborCursor c(record, nullptr, 3);
            c.expectText(kResultSignature);
            const quint64 code = c.nextUInt(~quint64(0));
            const CborValue& sigItem = c.nextItem();
            if (c.ok() && sigItem.isBytes()) {
                if (const std::optional<Turn> side = sideOfCode(code)) e.resultSignature(*side) = sigItem.data();
            }
        } else if (kind == kConflict) {
            out.hasConflictProof = true;
        } else if (kind == kEnding && size == 2) {
            CborCursor c(record, nullptr, 2);
            c.expectText(kEnding);
            const QString name = c.nextUtf8(64);
            if (c.ok()) out.settlement = settlementFromName(name);
        }
    }
    if (!started) return std::nullopt;
    if (!e.result) {
        e.blackResultSignature.clear();
        e.whiteResultSignature.clear();
    }
    return out;
}

} // namespace RecordKinds

} // namespace P2p
