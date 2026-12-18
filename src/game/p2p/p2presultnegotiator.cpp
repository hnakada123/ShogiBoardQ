/// @file p2presultnegotiator.cpp
/// @brief P2P対局の結果提案・申し出レート制限・拒否・合意署名の状態管理実装

#include "p2presultnegotiator.h"

namespace P2p {

void ResultNegotiator::clearProposals()
{
    m_myProposal.reset();
    m_opponentOffer.reset();
    m_drawOffer.reset();
    m_abortOffer.reset();
}

bool ResultNegotiator::setMyProposal(const FinalResult& result)
{
    if (m_myProposal && *m_myProposal == result) return false;
    m_myProposal = result;
    // 時間切れ・投了・盤面終局など非合意系の提案へ切り替えた時点で、先行する合意引き分け・合意中断の申し出枠を無効化する（M9）
    if (result.cause != Cause::AgreedDraw && result.cause != Cause::AgreedAbort) {
        m_drawOffer.reset();
        m_abortOffer.reset();
    }
    return true;
}

std::optional<FinalResult>& ResultNegotiator::offerSlot(Cause cause)
{
    return cause == Cause::AgreedDraw ? m_drawOffer : m_abortOffer;
}

const std::optional<FinalResult>& ResultNegotiator::offerSlot(Cause cause) const
{
    return cause == Cause::AgreedDraw ? m_drawOffer : m_abortOffer;
}

bool ResultNegotiator::hasPendingOfferSlot(Cause cause) const
{
    return offerSlot(cause).has_value();
}

void ResultNegotiator::setOfferSlot(Cause cause, const FinalResult& result)
{
    offerSlot(cause) = result;
}

bool ResultNegotiator::matchesMyProposalOrOffer(const FinalResult& result) const
{
    return (m_myProposal && *m_myProposal == result)
        || (m_drawOffer && *m_drawOffer == result)
        || (m_abortOffer && *m_abortOffer == result);
}

bool ResultNegotiator::consumeMatchingOpponentOffer(const FinalResult& result)
{
    if (!m_opponentOffer || *m_opponentOffer != result) return false;
    m_opponentOffer.reset();
    return true;
}

bool ResultNegotiator::applyDecline(const QByteArray& declinedHash)
{
    if (m_myProposal && declinedHash == m_myProposal->digest()) {
        // 相手側は常に最新の申し出 1 件（m_opponentOffer）のみ保持するため、最新提案が拒否された時点で
        // 先行する別種別の申し出枠も同時に応答済みとして解除する（TestP2pMatch::declinedOfferCanBeMadeAgain 参照）。
        m_myProposal.reset();
        m_drawOffer.reset();
        m_abortOffer.reset();
        return true;
    }
    if (m_drawOffer && declinedHash == m_drawOffer->digest()) {
        m_drawOffer.reset();
        return true;
    }
    if (m_abortOffer && declinedHash == m_abortOffer->digest()) {
        m_abortOffer.reset();
        return true;
    }
    return false;
}

bool ResultNegotiator::countOfferAsked(quint32 ply)
{
    if (ply != m_offersAskedPly) {
        m_offersAskedPly = ply;
        m_offersAsked = 0;
        m_offersBeforeAnswer = 0;
    }
    if (m_offersAsked >= kMaxOffersAskedPerPly || m_offersBeforeAnswer >= kMaxOffersBeforeAnswer) return false;
    ++m_offersAsked;
    ++m_offersBeforeAnswer;
    return true;
}

ResultNegotiator::OpponentOfferStatus ResultNegotiator::receiveOpponentOffer(const FinalResult& result)
{
    if (m_opponentOffer && *m_opponentOffer == result) return OpponentOfferStatus::Duplicate;
    if (!countOfferAsked(result.ply)) return OpponentOfferStatus::RateLimited;
    m_opponentOffer = result;
    return OpponentOfferStatus::Accepted;
}

std::optional<FinalResult> ResultNegotiator::takeOpponentOffer()
{
    if (!m_opponentOffer) return std::nullopt;
    std::optional<FinalResult> offered = std::move(m_opponentOffer);
    m_opponentOffer.reset();
    m_offersBeforeAnswer = 0;
    return offered;
}

void ResultNegotiator::setAgreed(const FinalResult& result)
{
    m_agreed = result;
}

std::optional<FinalResult> ResultNegotiator::takeProposalForResend()
{
    if (!m_myProposal) return std::nullopt;
    std::optional<FinalResult> proposal = std::move(m_myProposal);
    m_myProposal.reset();
    return proposal;
}

std::optional<Cause> ResultNegotiator::awaitingOfferCause() const
{
    if (m_agreed || !m_myProposal) return std::nullopt;
    const Cause cause = m_myProposal->cause;
    if (cause != Cause::AgreedDraw && cause != Cause::AgreedAbort) return std::nullopt;
    return cause;
}

} // namespace P2p
