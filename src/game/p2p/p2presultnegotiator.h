#ifndef P2PRESULTNEGOTIATOR_H
#define P2PRESULTNEGOTIATOR_H

/// @file p2presultnegotiator.h
/// @brief P2P対局の結果提案・申し出レート制限・拒否・合意署名の状態管理

#include <QByteArray>
#include <QtGlobal>

#include <optional>

#include "p2pframes.h"

namespace P2p {

/**
 * @brief P2p::Match から分離した終局結果ネゴシエーション状態
 *
 * 自分の提案・引き分け/中断申し出の送信済みスロット・相手の申し出・申し出回数制限・
 * 一致した結果および双方のプレイヤー鍵署名を保持し、状態遷移を一元管理する。
 */
class ResultNegotiator
{
public:
    enum class OpponentOfferStatus {
        Duplicate,    ///< 今尋ねている申し出と同じ内容の再送（再通知不要）
        RateLimited,  ///< 尋ねられる上限超過（即拒否）
        Accepted,     ///< 新規申し出として保持（利用者に尋ねる）
    };

    /// 手数が進んだとき、それまでの提案と申し出をすべて無効化する
    void clearProposals();

    /// 自分の提案を登録する。既に同一内容なら false（再送不要）
    bool setMyProposal(const FinalResult& result);
    /// 引き分け・中断申し出スロットが使用中か
    bool hasPendingOfferSlot(Cause cause) const;
    /// 引き分け・中断申し出スロットに送信済み提案を記録する
    void setOfferSlot(Cause cause, const FinalResult& result);
    /// 相手の提案が自分の提案または送信済み申し出スロットと一致するか
    bool matchesMyProposalOrOffer(const FinalResult& result) const;
    /// 相手の現在保持している申し出が result と一致してクリアされたか
    bool consumeMatchingOpponentOffer(const FinalResult& result);

    /// 相手の ResultDecline を反映する。通知すべき対象に該当したら true
    bool applyDecline(const QByteArray& declinedHash);

    /// 相手からの合意引き分け・合意中断申し出を受け付けるか判定し、受け付けるなら保持する
    OpponentOfferStatus receiveOpponentOffer(const FinalResult& result);
    /// 保持している相手の申し出を取り出してクリアする（未応答カウンタもリセット）
    std::optional<FinalResult> takeOpponentOffer();

    /// 結果の一致を確定する
    void setAgreed(const FinalResult& result);
    void setMySignature(const QByteArray& signature) { m_mySignature = signature; }
    void setOpponentSignature(const QByteArray& signature) { m_opponentSignature = signature; }

    /// 再接続後に送り直す自分の提案を取り出してクリアする
    std::optional<FinalResult> takeProposalForResend();

    const std::optional<FinalResult>& myProposal() const { return m_myProposal; }
    const std::optional<FinalResult>& opponentOffer() const { return m_opponentOffer; }
    const std::optional<FinalResult>& agreed() const { return m_agreed; }
    bool hasAgreed() const { return m_agreed.has_value(); }
    bool hasPendingOffer() const { return m_opponentOffer.has_value(); }
    const QByteArray& mySignature() const { return m_mySignature; }
    const QByteArray& opponentSignature() const { return m_opponentSignature; }
    bool hasOpponentSignature() const { return !m_opponentSignature.isEmpty(); }
    /// 相手の答えを待っている自分の合意引き分け・合意中断申し出
    std::optional<Cause> awaitingOfferCause() const;

private:
    static constexpr int kMaxOffersBeforeAnswer = 2;
    static constexpr int kMaxOffersAskedPerPly = 8;

    bool countOfferAsked(quint32 ply);
    std::optional<FinalResult>& offerSlot(Cause cause);
    const std::optional<FinalResult>& offerSlot(Cause cause) const;

    std::optional<FinalResult> m_myProposal;
    std::optional<FinalResult> m_opponentOffer;
    std::optional<FinalResult> m_drawOffer;
    std::optional<FinalResult> m_abortOffer;
    std::optional<FinalResult> m_agreed;
    QByteArray m_mySignature;
    QByteArray m_opponentSignature;
    quint32 m_offersAskedPly = 0;
    int m_offersAsked = 0;
    int m_offersBeforeAnswer = 0;
};

} // namespace P2p

#endif // P2PRESULTNEGOTIATOR_H
