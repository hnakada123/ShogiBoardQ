/// @file p2pevidence.cpp
/// @brief 検証用証跡の値と読み書きの実装

#include "p2pevidence.h"

namespace P2p {

namespace {

/// 署名の欄（64バイトか、まだない署名の空）
QByteArray signatureField(CborCursor& c)
{
    const QByteArray value = c.nextBytesUpTo(kSignatureSize);
    if (!value.isEmpty() && value.size() != kSignatureSize) c.fail();
    return value;
}

} // namespace

CborValue Evidence::toCbor() const
{
    std::vector<CborValue> stateItems;
    stateItems.reserve(states.size());
    for (const SignedState& s : states) stateItems.push_back(s.toCbor());
    return CborValue::array({
        CborValue::text("SBQ-MATCH"),
        CborValue::uint(1),
        agreement.toCbor(),
        CborValue::bytes(blackStartSignature),
        CborValue::bytes(whiteStartSignature),
        rules.toCbor(),
        timeControl.toCbor(),
        NetworkPolicy::v1().toCbor(),
        CborValue::array(std::move(stateItems)),
        result ? result->toCbor() : CborValue::array({}),
        CborValue::bytes(blackResultSignature),
        CborValue::bytes(whiteResultSignature),
    });
}

std::optional<Evidence> Evidence::decode(QByteArrayView bytes, QString* error)
{
    const auto fail = [error](const QString& reason) {
        if (error) *error = reason;
        return std::nullopt;
    };
    if (bytes.size() > kMaxBytes) return fail(QStringLiteral("file too large"));
    QString cborError;
    const std::optional<CborValue> root = Cbor::decode(bytes, &cborError);
    if (!root) return fail(QStringLiteral("not deterministic CBOR: %1").arg(cborError));

    CborCursor c(*root, "SBQ-MATCH", 12);
    if (c.hasError()) return fail(QStringLiteral("not an evidence file"));
    Evidence e;
    const std::optional<StartAgreement> agreement = StartAgreement::fromCbor(c.nextItem());
    if (!agreement) return fail(QStringLiteral("invalid start agreement"));
    e.agreement = *agreement;
    e.blackStartSignature = signatureField(c);
    e.whiteStartSignature = signatureField(c);
    const std::optional<RulesTerms> rules = RulesTerms::fromCbor(c.nextItem());
    if (!rules) return fail(QStringLiteral("unsupported rules"));
    e.rules = *rules;
    const std::optional<TimeControlTerms> terms = TimeControlTerms::fromCbor(c.nextItem());
    if (!terms) return fail(QStringLiteral("invalid time control"));
    e.timeControl = *terms;
    if (!NetworkPolicy::fromCbor(c.nextItem())) return fail(QStringLiteral("unsupported network policy"));

    const std::vector<CborValue>& stateItems = c.nextArray(kMaxStates);
    if (c.hasError()) return fail(QStringLiteral("too many states"));
    e.states.reserve(stateItems.size());
    for (const CborValue& item : stateItems) {
        std::optional<SignedState> s = SignedState::fromCbor(item, SignedState::Approvals::Optional);
        if (!s) return fail(QStringLiteral("invalid state %1").arg(e.states.size()));
        e.states.push_back(std::move(*s));
    }

    const CborValue& resultItem = c.nextItem();
    if (resultItem.isArray() && resultItem.items().empty()) {
        e.result.reset();
    } else {
        e.result = FinalResult::fromCbor(resultItem);
        if (!e.result) return fail(QStringLiteral("invalid final result"));
    }
    e.blackResultSignature = signatureField(c);
    e.whiteResultSignature = signatureField(c);
    if (!c.ok()) return fail(QStringLiteral("invalid signature field"));
    if (!e.result && (!e.blackResultSignature.isEmpty() || !e.whiteResultSignature.isEmpty())) {
        return fail(QStringLiteral("result signature without result"));
    }
    return e;
}

} // namespace P2p
