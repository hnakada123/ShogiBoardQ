/// @file tst_p2p_match.cpp
/// @brief 開始までの交渉と対局の状態機械の試験（2人分を通信プロセスなしでつなぐ。実装仕様 13.1節）

#include <QtTest>

#include <deque>
#include <functional>

#include "matchending.h"
#include "p2p_test_util.h"
#include "p2pcontrolchannel.h"
#include "p2pevidenceverifier.h"
#include "p2pgamerules.h"
#include "p2pmatch.h"
#include "p2pmatchtimer.h"
#include "p2pnegotiation.h"
#include "p2precordkinds.h"
#include "p2psignedline.h"

using namespace P2p;

namespace {

/// 試験の時計（ミリ秒）
struct FakeClock {
    qint64 ms = 1'000'000;
    quint64 seconds() const { return 1'800'000'000ULL + static_cast<quint64>(ms / 1000); }
};

/// 1人分（プレイヤー鍵・交渉・対局・ジャーナル）
struct Side {
    SigningKey playerKey = SigningKey::generate();
    QByteArray peerId;
    std::unique_ptr<Negotiation> negotiation;
    std::unique_ptr<Match> match;
    std::vector<CborValue> journal;
    std::vector<MatchEvent> events;
    bool failPersist = false;
};

QByteArray fakePeerId(char c) { return QByteArray(38, c); }

/// 2人をつなぎ、フレームを互いに渡す
class Pair
{
public:
    FakeClock clock;
    Side applicant;
    Side host;
    bool connected = true;
    std::deque<Frame> toHost;
    std::deque<Frame> toApplicant;
    /// 相手へ渡す直前のフレームを書き換える（版 1 だけの実装・条件を偽る相手を試す）
    std::function<void(Frame&)> rewriteToHost;
    std::function<void(Frame&)> rewriteToApplicant;
    /// 相手へ渡さずに捨てるフレーム（受け取ったフレームを自分の状態機械へ渡さない改造したクライアントに見立てる）
    std::function<bool(const Frame&)> dropToHost;
    std::function<bool(const Frame&)> dropToApplicant;

    Pair(SidePreference applicantSide = SidePreference::None, SidePreference hostSide = SidePreference::None)
    {
        applicant.peerId = fakePeerId('a');
        host.peerId = fakePeerId('h');
        applicant.negotiation = std::make_unique<Negotiation>(config(kRoleApplicant, applicantSide), &applicant.playerKey);
        host.negotiation = std::make_unique<Negotiation>(config(kRoleHost, hostSide), &host.playerKey);
    }

    /// 対局者の種別を決めて、交渉を作り直す
    void setKinds(PlayerKind applicantKind, PlayerKind hostKind, SidePreference hostSide = SidePreference::None)
    {
        NegotiationConfig a = config(kRoleApplicant, SidePreference::None);
        a.myKind = applicantKind;
        NegotiationConfig h = config(kRoleHost, hostSide);
        h.myKind = hostKind;
        applicant.negotiation = std::make_unique<Negotiation>(a, &applicant.playerKey);
        host.negotiation = std::make_unique<Negotiation>(h, &host.playerKey);
    }

    NegotiationConfig config(quint8 role, SidePreference side)
    {
        NegotiationConfig c;
        c.role = role;
        c.networkId = networkId("sbq-local-1");
        c.myPeerId = role == kRoleApplicant ? applicant.peerId : host.peerId;
        c.opponentPeerId = role == kRoleApplicant ? host.peerId : applicant.peerId;
        c.myDisplayName = role == kRoleApplicant ? QStringLiteral("申込") : QStringLiteral("募集");
        c.mySide = side;
        c.hostTerms = TimeControlTerms{60'000, 10'000};
        c.nowSeconds = [this]() { return clock.seconds(); };
        return c;
    }

    /// 送るフレームをバイト列にして読み直してから相手へ渡す（外枠の往復も試す）
    static void collect(std::vector<Frame> frames, std::deque<Frame>& queue)
    {
        for (const Frame& f : frames) {
            const std::optional<Frame> decoded = Frame::decode(f.encode());
            QVERIFY(decoded);
            queue.push_back(*decoded);
        }
    }

    void pump()
    {
        for (int guard = 0; guard < 1000; ++guard) {
            for (Side* s : {&applicant, &host}) {
                std::deque<Frame>& out = s == &applicant ? toHost : toApplicant;
                if (s->match) {
                    collect(s->match->takeOutgoing(), out);
                    for (MatchEvent& e : s->match->takeEvents()) s->events.push_back(std::move(e));
                } else if (s->negotiation) {
                    collect(s->negotiation->takeOutgoing(), out);
                }
            }
            if (!connected) {
                toHost.clear();
                toApplicant.clear();
                return;
            }
            if (toHost.empty() && toApplicant.empty()) return;
            if (!toHost.empty()) {
                Frame f = toHost.front();
                toHost.pop_front();
                if (rewriteToHost) rewriteToHost(f);
                if (!dropToHost || !dropToHost(f)) deliver(host, f);
            }
            if (!toApplicant.empty()) {
                Frame f = toApplicant.front();
                toApplicant.pop_front();
                if (rewriteToApplicant) rewriteToApplicant(f);
                if (!dropToApplicant || !dropToApplicant(f)) deliver(applicant, f);
            }
        }
        QFAIL("frames did not settle");
    }

    static void deliver(Side& side, const Frame& frame)
    {
        if (side.match) side.match->receive(frame);
        else side.negotiation->receive(frame);
    }

    /// 両方の開始署名がそろったら対局へ移る
    /// run が false なら、対局を作るだけで begin しない（開始の手続きの途中を試す）
    void startMatches(bool run = true)
    {
        for (Side* s : {&applicant, &host}) {
            Negotiation& n = *s->negotiation;
            QCOMPARE(n.stage(), Negotiation::Stage::Started);
            const MatchSetup setup = n.matchSetup();
            Side* side = s;
            s->match = std::make_unique<Match>(
                setup, n.takeSessionKey(), &s->playerKey, [this]() { return clock.ms; },
                [side](const CborValue& record) {
                    if (side->failPersist) return false;
                    side->journal.push_back(record);
                    return true;
                });
        }
        if (!run) return;
        applicant.match->begin();
        host.match->begin();
        pump();
    }

    void negotiateAndStart(bool run = true)
    {
        applicant.negotiation->begin();
        pump();
        QCOMPARE(applicant.negotiation->stage(), Negotiation::Stage::Confirming);
        QCOMPARE(host.negotiation->stage(), Negotiation::Stage::Confirming);
        host.negotiation->confirm();
        applicant.negotiation->confirm();
        pump();
        startMatches(run);
    }

    Side& black() { return applicant.match->iAmBlack() ? applicant : host; }
    Side& white() { return applicant.match->iAmBlack() ? host : applicant; }

    bool hasEvent(const Side& s, MatchEvent::Type type) const
    {
        for (const MatchEvent& e : s.events) {
            if (e.type == type) return true;
        }
        return false;
    }

    void play(Side& side, const char* move, qint64 thinkMs = 1000)
    {
        clock.ms += thinkMs;
        QCOMPARE(side.match->playMove(UsiMove::fromString(QString::fromLatin1(move))), Match::MoveError::None);
        pump();
    }
};

/// 自分の対局1つと、相手の鍵。相手のフレームは試験で作る（改造したクライアントに見立てる）
class LoneMatch
{
public:
    explicit LoneMatch(bool iAmBlack)
    {
        const P2pTest::Player& black = iAmBlack ? me : opponent;
        const P2pTest::Player& white = iAmBlack ? opponent : me;
        setup.agreement = P2pTest::makeAgreement(black, white, terms);
        setup.terms = terms;
        setup.iAmBlack = iAmBlack;
        setup.blackStartSignature = black.playerKey.sign(setup.agreement.toCbor());
        setup.whiteStartSignature = white.playerKey.sign(setup.agreement.toCbor());
        setup.myConnectionRandom = Crypto::randomBytes(32);
        setup.opponentConnectionRandom = Crypto::randomBytes(32);
        gameId = setup.agreement.gameId();
        connection = connectionId(gameId, iAmBlack ? setup.myConnectionRandom : setup.opponentConnectionRandom,
                                  iAmBlack ? setup.opponentConnectionRandom : setup.myConnectionRandom);
        match = std::make_unique<Match>(setup, std::move(me.sessionKey), &me.playerKey, [this]() { return clockMs; },
                                        [this](const CborValue& record) {
                                            journal.push_back(record);
                                            return true;
                                        });
    }
    LoneMatch(const LoneMatch&) = delete;
    LoneMatch& operator=(const LoneMatch&) = delete;

    void deliver(FrameType type, const CborValue& payload)
    {
        Frame f;
        f.type = type;
        f.requestId = m_requestId++;
        f.gameId = gameId;
        f.payload = payload;
        match->receive(f);
    }
    QByteArray approval(const GameState& state) const
    {
        return opponent.sessionKey.sign(stateApproval(gameId, state.ply, state.hash()));
    }
    /// 相手が状態を提案する（State0 は先手の相手が提案する）
    void propose(const GameState& state) { deliver(FrameType::StatePropose, StateProposePayload{state, approval(state)}.toCbor()); }
    /// 相手が自分の提案を承認する
    void accept(const GameState& state)
    {
        deliver(FrameType::StateAccept, StateAcceptPayload{state.ply, state.hash(), approval(state)}.toCbor());
    }
    /// 相手が制御メッセージを送る（番号は1から順に）
    void control(ControlKind kind, const CborValue& body)
    {
        ControlPayload payload;
        payload.body = body;
        payload.control.gameId = gameId;
        payload.control.connectionId = connection;
        payload.control.sequence = ++m_controlSequence;
        payload.control.kind = kind;
        payload.control.bodyHash = Cbor::hash(body);
        payload.signature = opponent.sessionKey.sign(payload.control.toCbor());
        deliver(FrameType::Control, payload.toCbor());
    }
    /// 今の最新の状態を指す結果
    FinalResult resultFor(Outcome outcome, Cause cause) const
    {
        std::vector<GameState> states;
        for (const SignedState& s : match->confirmedStates()) states.push_back(s.state);
        FinalResult r;
        r.gameId = gameId;
        r.finalStateHash = states.back().hash();
        r.transcriptHash = transcriptHash(gameId, states);
        r.ply = states.back().ply;
        r.outcome = outcome;
        r.cause = cause;
        return r;
    }
    /// 自分が送ったフレームに、RESULT_DECLINE があり、RESULT_SIGNATURE がないか
    bool declinedWithoutSigning()
    {
        bool declined = false;
        for (const Frame& f : match->takeOutgoing()) {
            if (f.type == FrameType::ResultSignature) return false;
            const std::optional<ControlPayload> sent =
                f.type == FrameType::Control ? ControlPayload::fromCbor(f.payload) : std::nullopt;
            if (sent && sent->control.kind == ControlKind::ResultDecline) declined = true;
        }
        return declined;
    }

    TimeControlTerms terms{60'000, 10'000};
    P2pTest::Player me;
    P2pTest::Player opponent;
    MatchSetup setup;
    QByteArray gameId;
    QByteArray connection;
    qint64 clockMs = 10'000'000;   ///< アプリを起動してから長く経った値（持ち時間＋秒読みの何倍も）
    std::vector<CborValue> journal;
    std::unique_ptr<Match> match;

private:
    quint64 m_requestId = 1;
    quint64 m_controlSequence = 0;
};

/// HELLO の対応する版の一覧から版 2 を外す（版 1 だけの実装の HELLO にする）
void dropPlayerKindSupport(Frame& frame)
{
    if (frame.type != FrameType::Hello) return;
    std::optional<HelloPayload> hello = HelloPayload::fromCbor(frame.payload);
    QVERIFY(hello);
    hello->supportsPlayerKinds = false;
    frame.payload = hello->toCbor();
}

} // namespace

class TestP2pMatch : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { QVERIFY(Crypto::initialize()); }

    /// 計時の記録: 自分の消費時間、相手の手番の観測時間、観測を始めてから切れていた時間（監査 2026-11-12 R6）
    void matchTimerKeepsTurnsAndDisconnections()
    {
        MatchTimer timer;
        // 手番が始まる前の時間は消費時間に数えない（監査 2026-11-13 P1）
        QVERIFY(!timer.myTurnStarted());
        QCOMPARE(timer.mySpentMs(900'000), qint64(0));
        timer.startMyTurn(1000);
        QVERIFY(timer.myTurnStarted());
        QCOMPARE(timer.mySpentMs(3500), qint64(2500));
        QCOMPARE(timer.mySpentMs(500), qint64(0));   // 負にしない

        // 観測の前の切断は、観測の許容に入れない
        timer.disconnected(4000);
        QCOMPARE(timer.currentDisconnectMs(4500), qint64(500));
        timer.disconnected(4200);                    // 切れている間に呼んでも始まりは変わらない
        timer.reconnected(5000);
        QCOMPARE(timer.currentDisconnectMs(5000), qint64(-1));
        QCOMPARE(timer.disconnectedTotalMs(9000), qint64(1000));

        timer.startObserving(6000);
        QCOMPARE(timer.disconnectedSinceObservingMs(6000), qint64(0));
        timer.disconnected(7000);
        // 切れている間も、観測を始めてからの切断の時間に入る
        QCOMPARE(timer.disconnectedSinceObservingMs(7300), qint64(300));
        timer.reconnected(8000);
        QCOMPARE(timer.observedMs(10000), qint64(4000));
        QCOMPARE(timer.disconnectedSinceObservingMs(10000), qint64(1000));
        QCOMPARE(timer.disconnectedTotalMs(10000), qint64(2000));
    }

    void negotiationAgreesOnSidesAndKeys()
    {
        Pair pair(SidePreference::White, SidePreference::None);
        pair.applicant.negotiation->begin();
        pair.pump();
        const Negotiation& a = *pair.applicant.negotiation;
        const Negotiation& h = *pair.host.negotiation;
        QCOMPARE(a.stage(), Negotiation::Stage::Confirming);
        QCOMPARE(h.stage(), Negotiation::Stage::Confirming);
        QVERIFY(!a.iAmBlack());   // 後手希望が通る
        QVERIFY(h.iAmBlack());
        QCOMPARE(a.gameId(), h.gameId());
        QVERIFY(!a.sidesByCoin());
        QCOMPARE(a.terms(), (TimeControlTerms{60'000, 10'000}));
        QCOMPARE(a.opponent()->displayName, QStringLiteral("募集"));
        // 相手の開始署名を確かめるまでは申告
        QVERIFY(!a.opponentVerified());
        QVERIFY(!h.opponentVerified());
    }

    /// 募集側は、先に開始を押していても、申込側の開始署名を確かめるまで署名を送らない
    void hostSignsOnlyAfterApplicant()
    {
        Pair pair;
        pair.applicant.negotiation->begin();
        pair.pump();
        pair.host.negotiation->confirm();
        pair.pump();
        QCOMPARE(pair.host.negotiation->stage(), Negotiation::Stage::AwaitingSignature);
        QVERIFY(pair.toApplicant.empty());
        QVERIFY(pair.host.negotiation->matchSetup().blackStartSignature.isEmpty() || pair.host.negotiation->matchSetup().whiteStartSignature.isEmpty());
        pair.applicant.negotiation->confirm();
        pair.pump();
        QCOMPARE(pair.host.negotiation->stage(), Negotiation::Stage::Started);
        QCOMPARE(pair.applicant.negotiation->stage(), Negotiation::Stage::Started);
        QVERIFY(pair.host.negotiation->opponentVerified());
    }

    void incompatibleSidesAreRejected()
    {
        Pair pair(SidePreference::Black, SidePreference::Black);
        pair.applicant.negotiation->begin();
        pair.pump();
        QCOMPARE(pair.host.negotiation->stage(), Negotiation::Stage::Failed);
        QCOMPARE(pair.applicant.negotiation->stage(), Negotiation::Stage::Failed);
        QVERIFY(pair.applicant.negotiation->failedByPeer());
        QCOMPARE(*pair.applicant.negotiation->failure(), ErrorCode::ConditionMismatch);
    }

    void blockedApplicantGetsBusy()
    {
        Pair pair;
        NegotiationConfig c = pair.config(kRoleHost, SidePreference::None);
        c.isBlocked = [](const QByteArray&) { return true; };
        pair.host.negotiation = std::make_unique<Negotiation>(c, &pair.host.playerKey);
        pair.applicant.negotiation->begin();
        pair.pump();
        QCOMPARE(*pair.applicant.negotiation->failure(), ErrorCode::Busy);
    }

    /// 友だちとの交渉は、相手がその友だちのプレイヤーID を名乗らなければ進めない（受ける側・申し込む側とも）
    void friendNegotiationRequiresTheFriendsPlayerId()
    {
        const SigningKey stranger = SigningKey::generate();
        {
            // 受ける側: 申し込んできた相手が、知らせを預けた友だちの ID を名乗っている
            Pair pair;
            NegotiationConfig c = pair.config(kRoleHost, SidePreference::None);
            c.expectedPlayerKey = pair.applicant.playerKey.publicKey();
            pair.host.negotiation = std::make_unique<Negotiation>(c, &pair.host.playerKey);
            pair.applicant.negotiation->begin();
            pair.pump();
            QVERIFY(!pair.host.negotiation->failure());
            QCOMPARE(pair.host.negotiation->stage(), Negotiation::Stage::Confirming);
        }
        {
            // 受ける側: 別の ID を名乗る相手は断る
            Pair pair;
            NegotiationConfig c = pair.config(kRoleHost, SidePreference::None);
            c.expectedPlayerKey = stranger.publicKey();
            pair.host.negotiation = std::make_unique<Negotiation>(c, &pair.host.playerKey);
            pair.applicant.negotiation->begin();
            pair.pump();
            QCOMPARE(*pair.host.negotiation->failure(), ErrorCode::ConditionMismatch);
            QVERIFY(pair.applicant.negotiation->failure());
        }
        {
            // 申し込む側: 応えた相手が、申し込んだ友だちの ID を名乗っていなければ打ち切る
            Pair pair;
            NegotiationConfig c = pair.config(kRoleApplicant, SidePreference::None);
            c.expectedPlayerKey = stranger.publicKey();
            pair.applicant.negotiation = std::make_unique<Negotiation>(c, &pair.applicant.playerKey);
            pair.applicant.negotiation->begin();
            pair.pump();
            QCOMPARE(*pair.applicant.negotiation->failure(), ErrorCode::ConditionMismatch);
        }
    }

    void expiredAgreementIsNotSigned()
    {
        Pair pair;
        pair.applicant.negotiation->begin();
        pair.pump();
        pair.clock.ms += 181'000;   // 3分を過ぎた
        pair.applicant.negotiation->confirm();
        pair.pump();
        QCOMPARE(pair.applicant.negotiation->stage(), Negotiation::Stage::Failed);
        QCOMPARE(*pair.applicant.negotiation->failure(), ErrorCode::Expired);
    }

    /// 対局者の種別（人間・エンジン）は交渉で相手に伝わり、双方が署名する開始合意の Rules に、決まった先後で入る
    void playerKindsAreAgreedBySide_data()
    {
        QTest::addColumn<bool>("applicantEngine");
        QTest::addColumn<bool>("hostEngine");
        QTest::addColumn<int>("hostSide");
        QTest::newRow("engine-host-black") << false << true << int(SidePreference::Black);
        QTest::newRow("engine-host-white") << false << true << int(SidePreference::White);
        QTest::newRow("engine-applicant-black") << true << false << int(SidePreference::White);
        QTest::newRow("engine-applicant-white") << true << false << int(SidePreference::Black);
        QTest::newRow("both-engines") << true << true << int(SidePreference::None);
        QTest::newRow("both-humans") << false << false << int(SidePreference::None);
    }

    void playerKindsAreAgreedBySide()
    {
        QFETCH(bool, applicantEngine);
        QFETCH(bool, hostEngine);
        QFETCH(int, hostSide);
        const PlayerKind applicantKind = applicantEngine ? PlayerKind::Engine : PlayerKind::Human;
        const PlayerKind hostKind = hostEngine ? PlayerKind::Engine : PlayerKind::Human;
        Pair pair;
        pair.setKinds(applicantKind, hostKind, static_cast<SidePreference>(hostSide));
        pair.applicant.negotiation->begin();
        pair.pump();
        const Negotiation& a = *pair.applicant.negotiation;
        const Negotiation& h = *pair.host.negotiation;
        QCOMPARE(a.stage(), Negotiation::Stage::Confirming);
        QCOMPARE(h.stage(), Negotiation::Stage::Confirming);
        // 条件確認画面を出す時点で、双方が相手の種別を知っている
        QCOMPARE(a.opponentKind(), std::optional<PlayerKind>(hostKind));
        QCOMPARE(h.opponentKind(), std::optional<PlayerKind>(applicantKind));
        const RulesTerms expected = RulesTerms::forSides(a.iAmBlack(), applicantKind, hostKind);
        QCOMPARE(a.rules(), expected);
        QCOMPARE(h.rules(), expected);
        QCOMPARE(a.agreement()->rulesHash, expected.hash());
        QCOMPARE(a.gameId(), h.gameId());
        // 双方人間の対局の開始合意は、版 1 と同じ rulesHash
        QCOMPARE(expected.hash() == RulesTerms{}.hash(), !applicantEngine && !hostEngine);

        // 対局して、証跡に同じ種別が残る
        pair.host.negotiation->confirm();
        pair.applicant.negotiation->confirm();
        pair.pump();
        pair.startMatches();
        pair.play(pair.black(), "7g7f");
        QVERIFY(pair.white().match->resign());
        pair.pump();
        for (Side* s : {&pair.applicant, &pair.host}) {
            QCOMPARE(s->match->settlement(), Settlement::MutuallySigned);
            const EvidenceReport report = EvidenceVerifier::verify(s->match->evidence().encode());
            QVERIFY2(report.isValid(), qPrintable(report.error));
            QCOMPARE(report.rules, expected);
            // ジャーナルを読み戻しても同じ証跡（再起動の後の復旧）
            const std::optional<JournalReplay> replay = RecordKinds::replay(s->journal);
            QVERIFY(replay);
            QCOMPARE(replay->evidence.encode(), s->match->evidence().encode());
        }
    }

    /// 版 1 だけの実装（対局者の種別を扱えない）とは、人間どうしなら今までどおり対局でき、エンジンが指す対局は始めない
    void versionOneOpponentPlaysOnlyHumanGames()
    {
        {
            // 申込側が版 1 だけ: 双方人間なら、双方人間の Rules で合意する
            Pair pair;
            pair.rewriteToHost = &dropPlayerKindSupport;
            pair.applicant.negotiation->begin();
            pair.pump();
            QCOMPARE(pair.host.negotiation->stage(), Negotiation::Stage::Confirming);
            QCOMPARE(pair.applicant.negotiation->stage(), Negotiation::Stage::Confirming);
            QVERIFY(!pair.host.negotiation->opponent()->supportsPlayerKinds);
            QCOMPARE(pair.host.negotiation->agreement()->rulesHash, RulesTerms{}.hash());
        }
        {
            // 募集側が版 1 だけ
            Pair pair;
            pair.rewriteToApplicant = &dropPlayerKindSupport;
            pair.applicant.negotiation->begin();
            pair.pump();
            QCOMPARE(pair.applicant.negotiation->stage(), Negotiation::Stage::Confirming);
            QVERIFY(!pair.applicant.negotiation->opponent()->supportsPlayerKinds);
            QCOMPARE(pair.applicant.negotiation->agreement()->rulesHash, RulesTerms{}.hash());
        }
        {
            // エンジンで指す募集側は、版 1 だけの申込側を、自分の HELLO を返さずに断る（UNSUPPORTED_VERSION）
            Pair pair;
            pair.setKinds(PlayerKind::Human, PlayerKind::Engine);
            pair.rewriteToHost = &dropPlayerKindSupport;
            pair.applicant.negotiation->begin();
            pair.pump();
            QCOMPARE(pair.host.negotiation->stage(), Negotiation::Stage::Failed);
            QCOMPARE(*pair.host.negotiation->failure(), ErrorCode::UnsupportedVersion);
            QVERIFY(!pair.host.negotiation->failedByPeer());
            QVERIFY(!pair.applicant.negotiation->opponent());
            QCOMPARE(*pair.applicant.negotiation->failure(), ErrorCode::UnsupportedVersion);
            QVERIFY(pair.applicant.negotiation->failedByPeer());
        }
        {
            // エンジンで指す申込側は、募集側が版 1 だけだと分かったら断る（開始合意を作らない）
            Pair pair;
            pair.setKinds(PlayerKind::Engine, PlayerKind::Human);
            pair.rewriteToApplicant = &dropPlayerKindSupport;
            pair.applicant.negotiation->begin();
            pair.pump();
            QCOMPARE(pair.applicant.negotiation->stage(), Negotiation::Stage::Failed);
            QCOMPARE(*pair.applicant.negotiation->failure(), ErrorCode::UnsupportedVersion);
            QVERIFY(!pair.applicant.negotiation->failedByPeer());
            QVERIFY(!pair.applicant.negotiation->agreement());
            QCOMPARE(*pair.host.negotiation->failure(), ErrorCode::UnsupportedVersion);
        }
        {
            // 版 2 に対応すると言っていない申込側が、エンジンと書いた Rules を送ってきたら断る
            Pair pair;
            pair.setKinds(PlayerKind::Engine, PlayerKind::Human);
            pair.rewriteToHost = &dropPlayerKindSupport;
            pair.applicant.negotiation->begin();
            pair.pump();
            QCOMPARE(pair.host.negotiation->stage(), Negotiation::Stage::Failed);
            QCOMPARE(*pair.host.negotiation->failure(), ErrorCode::ConditionMismatch);
        }
    }

    /// 募集側は、開始合意の Rules の自分の側が、自分の種別と違えば断る（相手に種別を書き換えさせない）
    void hostRejectsRulesThatMisstateItsKind()
    {
        Pair pair;
        pair.setKinds(PlayerKind::Human, PlayerKind::Human);
        pair.rewriteToHost = [](Frame& frame) {
            if (frame.type != FrameType::StartAgreement) return;
            std::optional<StartAgreementPayload> payload = StartAgreementPayload::fromCbor(frame.payload);
            QVERIFY(payload);
            // 双方をエンジンと書いた Rules と、それに合わせた rulesHash
            payload->rules = RulesTerms{PlayerKind::Engine, PlayerKind::Engine};
            payload->agreement.rulesHash = payload->rules.hash();
            frame.payload = payload->toCbor();
        };
        pair.applicant.negotiation->begin();
        pair.pump();
        QCOMPARE(pair.host.negotiation->stage(), Negotiation::Stage::Failed);
        QCOMPARE(*pair.host.negotiation->failure(), ErrorCode::ConditionMismatch);
    }

    void forgedStartSignatureIsRejected()
    {
        Pair pair;
        pair.applicant.negotiation->begin();
        pair.pump();
        pair.host.negotiation->confirm();
        // 他人の鍵で作った開始署名
        const SigningKey stranger = SigningKey::generate();
        Frame forged;
        forged.type = FrameType::StartSignature;
        forged.requestId = 9;
        forged.gameId = pair.applicant.negotiation->gameId();
        forged.payload = startSignaturePayload(
            SideSignature{pair.applicant.negotiation->iAmBlack() ? kSideBlack : kSideWhite,
                          stranger.sign(pair.applicant.negotiation->agreement()->toCbor())});
        pair.host.negotiation->receive(forged);
        QCOMPARE(pair.host.negotiation->stage(), Negotiation::Stage::Failed);
        QCOMPARE(*pair.host.negotiation->failure(), ErrorCode::InvalidSignature);
        // 自分の開始署名は送っていない
        QVERIFY(pair.host.negotiation->matchSetup().blackStartSignature.isEmpty());
        QVERIFY(pair.host.negotiation->matchSetup().whiteStartSignature.isEmpty());
    }

    void fullGameEndsByResignWithBothSignatures()
    {
        Pair pair;
        pair.negotiateAndStart();
        QVERIFY(pair.hasEvent(pair.black(), MatchEvent::Type::Ready));
        QVERIFY(pair.hasEvent(pair.white(), MatchEvent::Type::Ready));
        pair.play(pair.black(), "7g7f");
        pair.play(pair.white(), "3c3d");
        QCOMPARE(pair.black().match->lastState().ply, quint32(2));
        QCOMPARE(pair.white().match->lastState().ply, quint32(2));
        // 相手の手番の投了はできない
        QVERIFY(!pair.white().match->resign());
        QVERIFY(pair.black().match->resign());
        pair.pump();
        for (Side* s : {&pair.applicant, &pair.host}) {
            QCOMPARE(s->match->phase(), Match::Phase::Finished);
            QCOMPARE(s->match->settlement(), Settlement::MutuallySigned);
            const EvidenceReport report = EvidenceVerifier::verify(s->match->evidence().encode());
            QVERIFY2(report.isValid(), qPrintable(report.error));
            QCOMPARE(report.category, EvidenceReport::Category::MutuallySigned);
            QCOMPARE(report.result->outcome, Outcome::WhiteWins);
            QCOMPARE(report.result->cause, Cause::Resign);
        }
        QCOMPARE(pair.black().match->evidence().encode(), pair.white().match->evidence().encode());
    }

    /// 対局が書いたジャーナルを読み戻すと、対局の証跡と同じになる（監査 2026-11-12 R2。再起動の後の復旧と同じ読み戻し）
    void journalReplaysToTheSameEvidence()
    {
        Pair pair;
        pair.negotiateAndStart();
        pair.play(pair.black(), "7g7f");
        pair.play(pair.white(), "3c3d");
        QVERIFY(pair.black().match->resign());
        pair.pump();
        for (Side* s : {&pair.applicant, &pair.host}) {
            QCOMPARE(s->match->settlement(), Settlement::MutuallySigned);
            const std::optional<JournalReplay> replay = RecordKinds::replay(s->journal);
            QVERIFY(replay);
            QCOMPARE(replay->evidence.encode(), s->match->evidence().encode());
            QCOMPARE(replay->mySide, s->match->iAmBlack() ? kSideBlack : kSideWhite);
            QCOMPARE(replay->opponentDisplayName, s == &pair.applicant ? QStringLiteral("募集") : QStringLiteral("申込"));
            QCOMPARE(replay->settlement, std::optional<Settlement>(s->match->settlement()));
            QVERIFY(!replay->hasConflictProof);
            QVERIFY(!s->match->hasConflictProof());
        }
        // 開始の件がなければ読み戻さない
        QVERIFY(!RecordKinds::replay({}));
        std::vector<CborValue> withoutStart(pair.black().journal.begin() + 1, pair.black().journal.end());
        QVERIFY(!RecordKinds::replay(withoutStart));
    }

    /// 結果の確定のしかたと、ジャーナル・履歴に書く語は1対1（監査 2026-11-12 R3）
    void settlementNamesRoundTrip()
    {
        QSet<QString> names;
        for (const Settlement s : {Settlement::None, Settlement::MutuallySigned, Settlement::SignatureMissing,
                                   Settlement::Aborted, Settlement::Error, Settlement::Disconnected,
                                   Settlement::Interrupted}) {
            names.insert(settlementName(s));
            QCOMPARE(settlementFromName(settlementName(s)), std::optional<Settlement>(s));
        }
        QCOMPARE(names.size(), 7);
        QVERIFY(!settlementFromName(u"resign"));
        QVERIFY(!settlementFromName(u""));
    }

    /// 相手の矛盾した署名の証明の件があれば、読み戻しで分かる（ジャーナルを残す）
    void journalReplayFindsTheConflictProof()
    {
        Pair pair;
        pair.negotiateAndStart();
        pair.play(pair.black(), "7g7f");
        std::vector<CborValue> records = pair.white().journal;
        const SignedState& last = pair.white().match->confirmedStates().back();
        records.push_back(RecordKinds::conflict(last.state, last.blackApproval, last.state, last.blackApproval));
        const std::optional<JournalReplay> replay = RecordKinds::replay(records);
        QVERIFY(replay);
        QVERIFY(replay->hasConflictProof);
        QVERIFY(!replay->settlement);
        QCOMPARE(replay->evidence.states.size(), std::size_t(2));
    }

    void repetitionIsAgreedAutomatically()
    {
        Pair pair;
        pair.negotiateAndStart();
        const QStringList moves = P2pTest::repetitionMoves();
        for (int i = 0; i < moves.size(); ++i) {
            pair.play(i % 2 == 0 ? pair.black() : pair.white(), moves.at(i).toLatin1().constData());
        }
        for (Side* s : {&pair.applicant, &pair.host}) {
            QCOMPARE(s->match->settlement(), Settlement::MutuallySigned);
            QCOMPARE(s->match->agreedResult()->cause, Cause::Repetition);
        }
    }

    void drawOfferNeedsTheOtherUser()
    {
        Pair pair;
        pair.negotiateAndStart();
        pair.play(pair.black(), "7g7f");
        QVERIFY(!pair.black().match->offerAwaitingAnswer());
        QCOMPARE(pair.black().match->offer(Cause::AgreedDraw), Match::OfferResult::Sent);
        // 申し出た側は、相手の答えを待っている申し出が分かる（尋ねられた側のものではない）
        QCOMPARE(pair.black().match->offerAwaitingAnswer(), std::optional<Cause>(Cause::AgreedDraw));
        // 答えを待っている間は送り直さない
        QCOMPARE(pair.black().match->offer(Cause::AgreedDraw), Match::OfferResult::AwaitingAnswer);
        QCOMPARE(pair.black().match->offerAwaitingAnswer(), std::optional<Cause>(Cause::AgreedDraw));
        pair.pump();
        QVERIFY(pair.white().match->hasPendingOffer());
        QVERIFY(!pair.white().match->offerAwaitingAnswer());
        pair.white().match->answerOffer(false);
        pair.pump();
        QVERIFY(pair.hasEvent(pair.black(), MatchEvent::Type::ProposalDeclined));
        QCOMPARE(pair.black().match->phase(), Match::Phase::Playing);
        QVERIFY(!pair.black().match->offerAwaitingAnswer());   // 断られたら、もう待っていない
        // 答えを待つ間に手が進んだら、申し出は無効になる。指した手の確認を待つ間は、別の申し出を送れない
        QCOMPARE(pair.white().match->offer(Cause::AgreedDraw), Match::OfferResult::Sent);
        QVERIFY(pair.white().match->offerAwaitingAnswer());
        pair.clock.ms += 1000;
        QCOMPARE(pair.white().match->playMove(UsiMove::fromString(u"3c3d")), Match::MoveError::None);
        QCOMPARE(pair.white().match->offer(Cause::AgreedAbort), Match::OfferResult::Unavailable);
        pair.pump();
        QCOMPARE(pair.white().match->lastState().ply, quint32(2));
        QVERIFY(!pair.white().match->offerAwaitingAnswer());
        // 後手が中断を申し出て先手が受ける
        pair.play(pair.black(), "2g2f");
        QCOMPARE(pair.white().match->offer(Cause::AgreedAbort), Match::OfferResult::Sent);
        QCOMPARE(pair.white().match->offerAwaitingAnswer(), std::optional<Cause>(Cause::AgreedAbort));
        pair.pump();
        pair.black().match->answerOffer(true);
        pair.pump();
        // 結果が決まった後は、待っている申し出はない
        QVERIFY(!pair.white().match->offerAwaitingAnswer());
        QCOMPARE(pair.black().match->agreedResult()->outcome, Outcome::Aborted);
        QCOMPARE(pair.white().match->settlement(), Settlement::MutuallySigned);
    }

    /// 断られた申し出は、同じ手数でももう一度申し出られる（相手にもう一度尋ねる）。答えを待っている間は送り直さない
    void declinedOfferCanBeMadeAgain()
    {
        Pair pair;
        pair.negotiateAndStart();
        pair.play(pair.black(), "7g7f");
        Side& offerer = pair.white();   // 手番の側が申し出る
        Side& asked = pair.black();
        const auto offersReceived = [&asked]() {
            return std::count_if(asked.events.begin(), asked.events.end(),
                                 [](const MatchEvent& e) { return e.type == MatchEvent::Type::OfferReceived; });
        };
        const auto declines = [&offerer]() {
            return std::count_if(offerer.events.begin(), offerer.events.end(),
                                 [](const MatchEvent& e) { return e.type == MatchEvent::Type::ProposalDeclined; });
        };

        QCOMPARE(offerer.match->offer(Cause::AgreedAbort), Match::OfferResult::Sent);
        pair.pump();
        QCOMPARE(offersReceived(), 1);
        // 答えを待っている間にもう一度押しても、相手に2回は尋ねない
        QCOMPARE(offerer.match->offer(Cause::AgreedAbort), Match::OfferResult::AwaitingAnswer);
        pair.pump();
        QCOMPARE(offersReceived(), 1);
        asked.match->answerOffer(false);
        pair.pump();
        QCOMPARE(declines(), 1);
        QCOMPARE(offerer.match->phase(), Match::Phase::Playing);

        // 断られた後、同じ手数でもう一度申し出る: 相手にもう一度尋ねる
        QCOMPARE(offerer.match->offer(Cause::AgreedAbort), Match::OfferResult::Sent);
        pair.pump();
        QCOMPARE(offersReceived(), 2);
        QVERIFY(asked.match->hasPendingOffer());
        asked.match->answerOffer(false);
        pair.pump();
        QCOMPARE(declines(), 2);
        // 引き分けの申し出も同じ。答えを待つ間に中断へ替えることはできるが、相手が答えるまでは、引き分けと中断を
        // 交互に送り直せない（相手に尋ねるのは、相手が答えるまでの間にそれぞれ1回まで）
        QCOMPARE(offerer.match->offer(Cause::AgreedDraw), Match::OfferResult::Sent);
        pair.pump();
        QCOMPARE(offersReceived(), 3);
        QCOMPARE(offerer.match->offer(Cause::AgreedAbort), Match::OfferResult::Sent);
        pair.pump();
        QCOMPARE(offersReceived(), 4);
        QCOMPARE(offerer.match->offer(Cause::AgreedDraw), Match::OfferResult::AwaitingAnswer);
        QCOMPARE(offerer.match->offer(Cause::AgreedAbort), Match::OfferResult::AwaitingAnswer);
        // 待っているのは、相手が尋ねられている最後の申し出（中断）
        QCOMPARE(offerer.match->offerAwaitingAnswer(), std::optional<Cause>(Cause::AgreedAbort));
        pair.pump();
        QCOMPARE(offersReceived(), 4);
        asked.match->answerOffer(false);
        pair.pump();
        QCOMPARE(declines(), 3);
        QCOMPARE(offerer.match->offer(Cause::AgreedDraw), Match::OfferResult::Sent);
        pair.pump();
        QCOMPARE(offersReceived(), 5);
        asked.match->answerOffer(false);
        pair.pump();
        QCOMPARE(declines(), 4);

        // 3回目の中断の申し出を相手が承諾すれば、合意の中断で終わる
        QCOMPARE(offerer.match->offer(Cause::AgreedAbort), Match::OfferResult::Sent);
        pair.pump();
        asked.match->answerOffer(true);
        pair.pump();
        for (Side* s : {&offerer, &asked}) {
            QCOMPARE(s->match->settlement(), Settlement::MutuallySigned);
            QCOMPARE(s->match->agreedResult()->cause, Cause::AgreedAbort);
            QCOMPARE(s->match->agreedResult()->ply, quint32(1));
        }
    }

    /// 引き分け申し出に続けて中断を申し出た直後、相手から先の引き分け申し出への ResultDecline が入れ違いで
    /// 届いても、引き分け待機フラグが解除されて ProposalDeclined が通知され、中断申し出はそのまま有効
    void supersededOfferDeclineStillClearsItsOfferSlot()
    {
        LoneMatch lone(true);
        Match& match = *lone.match;
        match.begin();
        const GameState state0 = GameRules::initialState(lone.gameId, lone.terms);
        lone.accept(state0);
        lone.control(ControlKind::Ready, ControlBody::ready(state0.hash()));
        (void)match.takeOutgoing();
        (void)match.takeEvents();

        QCOMPARE(match.offer(Cause::AgreedDraw), Match::OfferResult::Sent);
        QCOMPARE(match.offer(Cause::AgreedAbort), Match::OfferResult::Sent);
        QCOMPARE(match.offer(Cause::AgreedDraw), Match::OfferResult::AwaitingAnswer);
        QCOMPARE(match.offerAwaitingAnswer(), std::optional<Cause>(Cause::AgreedAbort));
        (void)match.takeOutgoing();
        (void)match.takeEvents();

        // 相手が先の引き分け申し出（draw）だけを ResultDecline で断る
        const QByteArray drawDigest = lone.resultFor(Outcome::Draw, Cause::AgreedDraw).digest();
        lone.control(ControlKind::ResultDecline, ControlBody::decline(drawDigest));
        const std::vector<MatchEvent> events = match.takeEvents();
        const bool gotDecline = std::any_of(events.begin(), events.end(), [](const MatchEvent& e) {
            return e.type == MatchEvent::Type::ProposalDeclined;
        });
        QVERIFY(gotDecline);
        // 中断申し出は引き続き有効で、引き分けは再び申し出可能になっている
        QCOMPARE(match.offerAwaitingAnswer(), std::optional<Cause>(Cause::AgreedAbort));
        QCOMPARE(match.offer(Cause::AgreedAbort), Match::OfferResult::AwaitingAnswer);
        // 相手が中断申し出を承諾すればそのまま合意成立する
        const CborValue abortBody = lone.resultFor(Outcome::Aborted, Cause::AgreedAbort).toCbor();
        lone.control(ControlKind::ResultPropose, abortBody);
        QCOMPARE(match.phase(), Match::Phase::Finishing);
        QCOMPARE(match.agreedResult()->cause, Cause::AgreedAbort);
    }

    /// 相手（改造したクライアント）が申し出を続けて送っても、利用者に尋ねるのは、答えるまでに2件・1つの手数で8件まで。
    /// 尋ねている申し出の送り直しは尋ね直さない。以前は届くたびに尋ね直し、盤の上に確認の箱を出し直し続けられた
    /// （監査 2026-11-21 S7）
    void repeatedOffersAreAskedAFewTimesOnly()
    {
        LoneMatch lone(true);
        Match& match = *lone.match;
        match.begin();
        const GameState state0 = GameRules::initialState(lone.gameId, lone.terms);
        lone.accept(state0);
        lone.control(ControlKind::Ready, ControlBody::ready(state0.hash()));
        QCOMPARE(match.phase(), Match::Phase::Playing);
        (void)match.takeOutgoing();
        (void)match.takeEvents();
        const auto asked = [&match]() {
            const std::vector<MatchEvent> events = match.takeEvents();
            return std::count_if(events.begin(), events.end(),
                                 [](const MatchEvent& e) { return e.type == MatchEvent::Type::OfferReceived; });
        };
        const CborValue draw = lone.resultFor(Outcome::Draw, Cause::AgreedDraw).toCbor();
        const CborValue abort = lone.resultFor(Outcome::Aborted, Cause::AgreedAbort).toCbor();

        // 同じ申し出の送り直しは、尋ね直さない
        lone.control(ControlKind::ResultPropose, draw);
        lone.control(ControlKind::ResultPropose, draw);
        QCOMPARE(asked(), 1);
        // 答える前に、別の申し出への替えは1回まで（正しい相手と同じ）。それを超える申し出は尋ねずに断る
        lone.control(ControlKind::ResultPropose, abort);
        QCOMPARE(asked(), 1);
        lone.control(ControlKind::ResultPropose, draw);
        QCOMPARE(asked(), 0);
        QVERIFY(lone.declinedWithoutSigning());
        lone.control(ControlKind::ResultPropose, abort);   // 尋ねている申し出と同じ
        QCOMPARE(asked(), 0);
        QVERIFY(match.hasPendingOffer());

        // 答えるたびにもう一度尋ねるが、1つの手数で8件まで
        int total = 2;
        for (int i = 0; i < 10; ++i) {
            match.answerOffer(false);
            lone.control(ControlKind::ResultPropose, i % 2 == 0 ? draw : abort);
            total += static_cast<int>(asked());
        }
        QCOMPARE(total, 8);
        QCOMPARE(match.phase(), Match::Phase::Playing);
    }

    /// 結果が一致して自分が署名した後に相手が離脱しても、終わり方は「相手の署名がない」のまま（中断・エラーにしない。
    /// 監査 2026-11-21 I-17）。結果が一致する前に届いた結果への署名は、確かめずに捨てる（I-18）
    void abortAfterAgreementKeepsTheMissingSignature()
    {
        LoneMatch lone(true);
        Match& match = *lone.match;
        match.begin();
        GameState state = GameRules::initialState(lone.gameId, lone.terms);
        lone.accept(state);
        lone.control(ControlKind::Ready, ControlBody::ready(state.hash()));
        QCOMPARE(match.phase(), Match::Phase::Playing);
        // 自分（先手）が指し、相手が承認する
        lone.clockMs += 1000;
        QCOMPARE(match.playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::None);
        const std::optional<GameState> next = GameRules::nextState(state, UsiMove::fromString(u"7g7f"), 1000, lone.terms);
        QVERIFY(next);
        lone.accept(*next);
        QCOMPARE(match.lastState().ply, quint32(1));

        // 結果が一致する前の、形の合う署名（中身は正しくない）は捨て、対局は続く
        ResultSignaturePayload early;
        early.result = lone.resultFor(Outcome::BlackWins, Cause::Resign);
        early.signature.side = kSideWhite;
        early.signature.signature = QByteArray(64, 'x');
        lone.deliver(FrameType::ResultSignature, early.toCbor());
        QCOMPARE(match.phase(), Match::Phase::Playing);

        // 相手（後手）が投了し、自分が同意して署名する
        lone.control(ControlKind::ResultPropose, lone.resultFor(Outcome::BlackWins, Cause::Resign).toCbor());
        QCOMPARE(match.phase(), Match::Phase::Finishing);
        // 相手は署名を返さずに離脱する
        lone.control(ControlKind::Abort, ControlBody::abort(match.lastState().hash(), ErrorCode::Cancelled));
        QCOMPARE(match.phase(), Match::Phase::Finished);
        QCOMPARE(match.settlement(), Settlement::SignatureMissing);
    }

    /// 相手から受けた制御メッセージだけは、ジャーナルの同期を次の件にまとめる（自分の署名・送る前の約束はすぐ同期する。
    /// 監査 2026-11-21 S7）
    void receivedControlIsSyncedWithTheNextRecord()
    {
        const CborValue body = ControlBody::decline(QByteArray(32, 'h'));
        QVERIFY(!RecordKinds::needsImmediateSync(RecordKinds::control(false, body)));
        QVERIFY(RecordKinds::needsImmediateSync(RecordKinds::control(true, body)));
        QVERIFY(RecordKinds::needsImmediateSync(RecordKinds::resultSignature(kSideBlack, QByteArray(64, 's'))));
        QVERIFY(RecordKinds::needsImmediateSync(RecordKinds::ending(Settlement::Aborted)));
    }

    /// 届くのが許容差より遅れた手（観測 − 申告 > 10秒）は承認せずに中断する
    void clockMismatchStopsTheGame()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        pair.clock.ms += 1000;
        QCOMPARE(black.match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::None);
        const std::vector<Frame> frames = black.match->takeOutgoing();
        pair.clock.ms += 15'000;
        for (const Frame& f : frames) white.match->receive(f);
        QCOMPARE(white.match->phase(), Match::Phase::Finished);
        QCOMPARE(white.match->settlement(), Settlement::Error);
        QCOMPARE(*white.match->endingError(), ErrorCode::ClockMismatch);
        QCOMPARE(white.match->lastState().ply, quint32(0));
    }

    void observedTimeLimitsSelfReport()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        // 先手は 15秒考えて指す。後手の観測は 15秒（許容差 10秒）なので受理する
        pair.play(black, "7g7f", 15'000);
        QCOMPARE(white.match->lastState().ply, quint32(1));
        QCOMPARE(white.match->lastState().spentMs, quint64(15'000));
    }

    void ownTimeoutIsDeclared()
    {
        Pair pair;
        pair.negotiateAndStart();
        // 先手が 60秒 + 秒読み10秒を使い切る
        pair.clock.ms += 70'000;
        pair.black().match->tick();
        pair.pump();
        for (Side* s : {&pair.applicant, &pair.host}) {
            QCOMPARE(s->match->settlement(), Settlement::MutuallySigned);
            QCOMPARE(s->match->agreedResult()->cause, Cause::Timeout);
            QCOMPARE(s->match->agreedResult()->outcome, Outcome::WhiteWins);
        }
        QCOMPARE(pair.black().match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::Finished);
    }

    void reconnectResendsTheUnconfirmedMove()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        // 送った直後に回線が切れる（相手に届かない）
        pair.connected = false;
        pair.clock.ms += 1000;
        QCOMPARE(black.match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::None);
        pair.pump();
        QCOMPARE(white.match->lastState().ply, quint32(0));
        black.match->connectionLost();
        white.match->connectionLost();
        pair.pump();
        QCOMPARE(black.match->phase(), Match::Phase::Reconnecting);
        // 再接続
        pair.clock.ms += 5000;
        pair.connected = true;
        black.match->connectionEstablished();
        white.match->connectionEstablished();
        pair.pump();
        QCOMPARE(black.match->phase(), Match::Phase::Playing);
        QCOMPARE(white.match->phase(), Match::Phase::Playing);
        QCOMPARE(white.match->lastState().ply, quint32(1));
        QCOMPARE(black.match->lastState().ply, quint32(1));
        QVERIFY(pair.hasEvent(black, MatchEvent::Type::Resumed));
    }

    /// 相手（改造したクライアント）が自分の手の承認を返さずに、再接続を繰り返す。承認を待った時間は1局の切断の上限に
    /// 数えるので、上限を超えたところで中断する。以前は再接続のたびに相手の手番の観測を数え直し、相手は1手に何分でも
    /// 考えられた（持ち時間1分の対局で603秒。監査 2026-11-21 S1）
    void withheldAcceptanceCountsTowardTheDisconnectLimit()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        // 後手は先手の提案を読むだけで、自分の状態機械へ渡さない（承認を返さない）
        const auto withhold = [](const Frame& f) { return f.type == FrameType::StatePropose; };
        if (&white == &pair.host) pair.dropToHost = withhold;
        else pair.dropToApplicant = withhold;
        pair.clock.ms += 1000;
        QCOMPARE(black.match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::None);
        pair.pump();
        const qint64 sentAt = pair.clock.ms;
        const auto limit = static_cast<qint64>(NetworkPolicy::v1().disconnectTotalMs);
        for (int cycle = 0; cycle < 40 && black.match->phase() != Match::Phase::Finished; ++cycle) {
            // 先手が切れたと気づく（30秒）前に、後手が新しい接続を開いて照合をやり直させる
            pair.clock.ms += 29'900;
            black.match->tick();
            for (Side* s : {&pair.applicant, &pair.host}) s->match->connectionLost();
            pair.pump();
            for (Side* s : {&pair.applicant, &pair.host}) s->match->connectionEstablished();
            pair.pump();
        }
        QCOMPARE(black.match->phase(), Match::Phase::Finished);
        QCOMPARE(black.match->settlement(), Settlement::Aborted);
        QCOMPARE(black.match->endingError(), std::optional<ErrorCode>(ErrorCode::DisconnectLimit));
        QCOMPARE(black.match->lastState().ply, quint32(0));
        // 後手が承認を待たせられたのは、1局の切断の上限と、照合1回分まで
        QVERIFY(pair.clock.ms - sentAt <= limit + 30'000);
        // 後手にも中断が伝わる
        QCOMPARE(white.match->phase(), Match::Phase::Finished);
    }

    /// 承認を待つ間に本当に回線が切れた手は、送り直してそのまま続く（待った時間は切断の上限に数えるだけ）
    void lostMoveIsResentAndChargedOnce()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        pair.connected = false;
        pair.clock.ms += 1000;
        QCOMPARE(black.match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::None);
        pair.pump();
        // 後手は接続が切れたことに気づき、先手は承認が30秒来ないことで気づく
        white.match->connectionLost();
        pair.clock.ms += 30'001;
        black.match->tick();
        QCOMPARE(black.match->phase(), Match::Phase::Reconnecting);
        pair.clock.ms += 2000;
        pair.connected = true;
        black.match->connectionEstablished();
        white.match->connectionEstablished();
        pair.pump();
        QCOMPARE(black.match->phase(), Match::Phase::Playing);
        QCOMPARE(white.match->lastState().ply, quint32(1));
        // 待った30秒と切れていた2秒を、切断の時間に数える
        QVERIFY(black.match->reconnectTotalMs() >= 32'000);
        // 後手は届いた時点から考えた時間を申告して指せる
        pair.play(white, "3c3d", 5000);
        QCOMPARE(black.match->lastState().ply, quint32(2));
        QCOMPARE(black.match->phase(), Match::Phase::Playing);
    }

    void reconnectSyncsAMissingAcceptance()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        // 先手の手は届き後手が承認したが、承認が先手に届かない
        pair.clock.ms += 1000;
        QCOMPARE(black.match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::None);
        // 後手へだけ渡し、後手の承認は失われる
        for (const Frame& f : black.match->takeOutgoing()) white.match->receive(f);
        white.match->takeOutgoing();
        QCOMPARE(white.match->lastState().ply, quint32(1));
        QCOMPARE(black.match->lastState().ply, quint32(0));
        black.match->connectionLost();
        white.match->connectionLost();
        pair.clock.ms += 2000;
        black.match->connectionEstablished();
        white.match->connectionEstablished();
        pair.pump();
        QCOMPARE(black.match->lastState().ply, quint32(1));
        QVERIFY(!black.match->hasPendingMove());
        QCOMPARE(black.match->phase(), Match::Phase::Playing);
        // 照合の後の SYNC_REQUEST には応えない（全状態を何度でも送り返さない。監査 2026-11-13 P17）
        Frame again;
        again.type = FrameType::SyncRequest;
        again.requestId = 999;
        again.gameId = white.match->gameId();
        again.payload = SyncRequestPayload{1, white.match->confirmedStates().front().state.hash()}.toCbor();
        white.match->receive(again);
        for (const Frame& f : white.match->takeOutgoing()) QVERIFY(f.type != FrameType::SyncChunk);
        QCOMPARE(white.match->phase(), Match::Phase::Playing);
    }

    void reconnectTimeoutLeavesUnconfirmedRecord()
    {
        Pair pair;
        pair.negotiateAndStart();
        pair.play(pair.black(), "7g7f");
        pair.black().match->connectionLost();
        pair.clock.ms += 121'000;
        pair.black().match->tick();
        QCOMPARE(pair.black().match->settlement(), Settlement::Disconnected);
        const EvidenceReport report = EvidenceVerifier::verify(pair.black().match->evidence().encode());
        QVERIFY2(report.isValid(), qPrintable(report.error));
        QCOMPARE(report.category, EvidenceReport::Category::Unconfirmed);
    }

    /// 開始局面（State0）の承認がそろう前に対局が終わっても、最新の状態を読んで落ちない。
    /// 相手が何も送らないまま開始の期限が過ぎたとき・最初に壊れた提案が届いたときに、司令塔は終局の行を書くために
    /// 最新の状態を読む（以前は、空の列の末尾を読んでいた）
    void endingBeforeState0IsHandled()
    {
        {
            // 相手が State0 を送らないまま、開始の期限（30秒）が過ぎる
            Pair pair;
            pair.negotiateAndStart(false);
            Side& white = pair.white();
            white.match->begin();
            pair.clock.ms += 31'000;
            white.match->tick();
            QCOMPARE(white.match->phase(), Match::Phase::Finished);
            QCOMPARE(white.match->settlement(), Settlement::Error);
            QVERIFY(white.match->confirmedStates().empty());
            QCOMPARE(white.match->lastState().ply, 0u);
            QVERIFY(!white.match->isMyTurn());
            // 結果も状態もない記録として読める
            const EvidenceReport report = EvidenceVerifier::verify(white.match->evidence().encode());
            QCOMPARE(report.category, EvidenceReport::Category::Unconfirmed);
        }
        {
            // 最初の対局フレームが、形の合わない STATE_PROPOSE
            Pair pair;
            pair.negotiateAndStart(false);
            Side& white = pair.white();
            white.match->begin();
            Frame bad;
            bad.type = FrameType::StatePropose;
            bad.requestId = 99;
            bad.gameId = white.match->gameId();
            bad.payload = CborValue::array({});
            white.match->receive(bad);
            QCOMPARE(white.match->phase(), Match::Phase::Finished);
            QCOMPARE(white.match->settlement(), Settlement::Error);
            QCOMPARE(white.match->endingError(), std::optional<ErrorCode>(ErrorCode::InvalidMove));
        }
    }

    /// 開始の手続きの途中（先手が READY を待つ間）に後手が「先手の時間切れ」を提案しても、先手は同意しない。
    /// 以前は、READY の前の消費時間を時計の起点（0）から数え、アプリを起動して持ち時間より長く経っていると、
    /// 0手目の時間切れ負けに署名していた（監査 2026-11-13 P1）
    void resultProposalBeforeReadyIsDeclined()
    {
        LoneMatch lone(true);
        Match& match = *lone.match;
        match.begin();
        QVERIFY(!match.takeOutgoing().empty());   // State0 の提案

        // 後手（改造したクライアント）が State0 を承認する。READY は送らない
        const GameState state0 = GameRules::initialState(lone.gameId, lone.terms);
        lone.accept(state0);
        QCOMPARE(match.phase(), Match::Phase::Opening);
        QCOMPARE(match.confirmedStates().size(), size_t(1));

        // READY の代わりに、0手目の「先手の時間切れ」を提案する
        lone.control(ControlKind::ResultPropose, lone.resultFor(Outcome::WhiteWins, Cause::Timeout).toCbor());

        // 同意も署名もせず、断る
        QVERIFY(!match.agreedResult());
        for (const MatchEvent& e : match.takeEvents()) QVERIFY(e.type != MatchEvent::Type::ResultAgreed);
        QVERIFY(lone.declinedWithoutSigning());
        QCOMPARE(match.phase(), Match::Phase::Opening);
    }

    /// 千日手（棋譜から決まる終局）に達した局面では、相手の投了の申し出に同意しない。以前は棋譜を見ずに同意して署名し、
    /// 自分の証跡が「署名した結果が棋譜と食い違う」として検証に通らなくなっていた（監査 2026-11-13 P7）
    void resultConflictingWithRecordIsDeclined()
    {
        LoneMatch lone(false);   // 自分は後手、相手（改造したクライアント）は先手
        Match& match = *lone.match;
        lone.clockMs = 1'000'000;
        match.begin();
        GameState state = GameRules::initialState(lone.gameId, lone.terms);
        lone.propose(state);
        QCOMPARE(match.phase(), Match::Phase::Playing);
        const QStringList moves = P2pTest::repetitionMoves();
        for (int i = 0; i < moves.size(); ++i) {
            lone.clockMs += 1000;
            const UsiMove move = UsiMove::fromString(moves.at(i));
            const bool myMove = i % 2 == 1;
            if (myMove) QCOMPARE(match.playMove(move), Match::MoveError::None);
            const std::optional<GameState> next = GameRules::nextState(state, move, 1000, lone.terms);
            QVERIFY(next);
            state = *next;
            if (myMove) lone.accept(state);
            else lone.propose(state);
            QCOMPARE(match.lastState().ply, quint32(i + 1));
        }
        (void)match.takeOutgoing();
        (void)match.takeEvents();
        // 千日手なので、自分の合意の申し出もできない
        QCOMPARE(match.offer(Cause::AgreedAbort), Match::OfferResult::Unavailable);

        // 相手（先手）が自分の投了を申し出る
        lone.control(ControlKind::ResultPropose, lone.resultFor(Outcome::WhiteWins, Cause::Resign).toCbor());
        QVERIFY(!match.agreedResult());
        QVERIFY(lone.declinedWithoutSigning());
    }

    /// 棋譜から終局（千日手）が決まった局面の後に、相手（改造したクライアント）が結果の提案に答えずに次の手を提案しても、
    /// 承認しない。以前は承認して対局が続き、連続王手の千日手で負けた側が、次の手で負けを消すこともできた。対局は
    /// 不正な手として止め、自分の証跡は千日手の局面で終わって「棋譜から決まる結果」を示す（監査 2026-11-21 U1）
    void moveAfterTheRecordEndedIsRefused()
    {
        LoneMatch lone(false);   // 自分は後手、相手（改造したクライアント）は先手
        Match& match = *lone.match;
        lone.clockMs = 1'000'000;
        match.begin();
        GameState state = GameRules::initialState(lone.gameId, lone.terms);
        lone.propose(state);
        const QStringList moves = P2pTest::repetitionMoves();
        for (int i = 0; i < moves.size(); ++i) {
            lone.clockMs += 1000;
            const UsiMove move = UsiMove::fromString(moves.at(i));
            const bool myMove = i % 2 == 1;
            if (myMove) QCOMPARE(match.playMove(move), Match::MoveError::None);
            const std::optional<GameState> next = GameRules::nextState(state, move, 1000, lone.terms);
            QVERIFY(next);
            state = *next;
            if (myMove) lone.accept(state);
            else lone.propose(state);
        }
        QVERIFY(match.isDecidedByRecord());
        (void)match.takeOutgoing();
        (void)match.takeEvents();

        // 相手が、千日手の後に循環を外れる手を提案する
        lone.clockMs += 1000;
        const std::optional<GameState> after = GameRules::nextState(state, UsiMove::fromString(u"7g7f"), 1000, lone.terms);
        QVERIFY(after);
        lone.propose(*after);
        QCOMPARE(match.lastState().ply, static_cast<quint32>(moves.size()));
        QCOMPARE(match.phase(), Match::Phase::Finished);
        QCOMPARE(match.endingError(), std::optional<ErrorCode>(ErrorCode::InvalidMove));
        for (const Frame& f : match.takeOutgoing()) QVERIFY(f.type != FrameType::StateAccept);
        const EvidenceReport report = EvidenceVerifier::verify(match.evidence().encode());
        QVERIFY2(report.isValid(), qPrintable(report.error));
        QCOMPARE(report.category, EvidenceReport::Category::DeterminedByRecord);
        QVERIFY(report.terminal);
        QCOMPARE(report.terminal->cause, Cause::Repetition);
    }

    /// 形の合わない制御メッセージはジャーナルに書かない。bodyHash が合えば body は任意の配列なので、大きな body で
    /// ジャーナルの上限を使わせない（監査 2026-11-13 P18）
    void malformedControlIsNotJournaled()
    {
        LoneMatch lone(true);
        Match& match = *lone.match;
        match.begin();
        const GameState state0 = GameRules::initialState(lone.gameId, lone.terms);
        lone.accept(state0);
        lone.control(ControlKind::Ready, ControlBody::ready(state0.hash()));
        QCOMPARE(match.phase(), Match::Phase::Playing);
        const size_t before = lone.journal.size();
        // 断りの body は [bodyHash] だが、大きな bytes を入れる
        lone.control(ControlKind::ResultDecline, CborValue::array({CborValue::bytes(QByteArray(60'000, 'x'))}));
        QCOMPARE(lone.journal.size(), before);
        QCOMPARE(match.phase(), Match::Phase::Playing);
        // 形の合う制御メッセージは書く
        lone.control(ControlKind::ResultDecline, ControlBody::decline(QByteArray(32, 'h')));
        QCOMPARE(lone.journal.size(), before + 1);
    }

    /// 承認済みの手に対する承認の再送は、自分に未承認の手があっても無視する。
    /// 提案の再送（5秒）に相手が承認を送り直し、それが、こちらが次の手を提案した後に届くことがある
    void lateDuplicateAcceptanceIsIgnored()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        const auto ofType = [](const std::vector<Frame>& frames, FrameType type) {
            std::vector<Frame> out;
            for (const Frame& f : frames) {
                if (f.type == type) out.push_back(f);
            }
            return out;
        };
        // 先手の初手。後手は、提案を2回（再送）受けて、承認を2回送る
        pair.clock.ms += 1000;
        QCOMPARE(black.match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::None);
        const std::vector<Frame> proposal = black.match->takeOutgoing();
        QCOMPARE(proposal.size(), std::size_t(1));
        white.match->receive(proposal.front());
        white.match->receive(proposal.front());
        const std::vector<Frame> accepts = ofType(white.match->takeOutgoing(), FrameType::StateAccept);
        QCOMPARE(accepts.size(), std::size_t(2));
        black.match->receive(accepts[0]);
        QCOMPARE(black.match->lastState().ply, quint32(1));
        // 後手が指し、先手が受けて、次の手を提案する（未承認の手がある）
        pair.clock.ms += 1000;
        QCOMPARE(white.match->playMove(UsiMove::fromString(u"3c3d")), Match::MoveError::None);
        for (const Frame& f : white.match->takeOutgoing()) black.match->receive(f);
        QCOMPARE(black.match->lastState().ply, quint32(2));
        black.match->takeOutgoing();
        pair.clock.ms += 1000;
        QCOMPARE(black.match->playMove(UsiMove::fromString(u"2g2f")), Match::MoveError::None);
        QVERIFY(black.match->hasPendingMove());
        // 遅れて届いた、初手への2つ目の承認
        black.match->receive(accepts[1]);
        QCOMPARE(black.match->phase(), Match::Phase::Playing);
        QVERIFY(black.match->hasPendingMove());
        // 知らない状態への承認は、これまでどおり止める
        StateAcceptPayload unknown = *StateAcceptPayload::fromCbor(accepts[1].payload);
        unknown.stateHash = QByteArray(32, '\x55');
        Frame bad = accepts[1];
        bad.payload = unknown.toCbor();
        black.match->receive(bad);
        QCOMPARE(black.match->settlement(), Settlement::Error);
        QCOMPARE(black.match->endingError(), std::optional<ErrorCode>(ErrorCode::StateConflict));
    }

    /// 結果が一致した後に届いた着手・承認は取り込まない。引き分けを申し出た側の着手と、相手の承諾が行き違っても、
    /// 双方の記録が、結果の指す手数で終わる（その後の手を承認すると、証跡が検証に通らなくなる）
    void movesCrossingAnAgreementAreNotCommitted()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        pair.play(black, "7g7f");
        // 後手が引き分けを申し出て、答えを待たずに指す
        QCOMPARE(white.match->offer(Cause::AgreedDraw), Match::OfferResult::Sent);
        const std::vector<Frame> offer = white.match->takeOutgoing();
        pair.clock.ms += 1000;
        QCOMPARE(white.match->playMove(UsiMove::fromString(u"3c3d")), Match::MoveError::None);
        const std::vector<Frame> move = white.match->takeOutgoing();
        // 先手は、着手が届く前に承諾する
        for (const Frame& f : offer) black.match->receive(f);
        QVERIFY(black.match->hasPendingOffer());
        black.match->answerOffer(true);
        QVERIFY(black.match->agreedResult().has_value());
        const std::vector<Frame> echo = black.match->takeOutgoing();
        // 行き違った着手が届く
        for (const Frame& f : move) black.match->receive(f);
        QCOMPARE(black.match->lastState().ply, quint32(1));
        for (const Frame& f : black.match->takeOutgoing()) QVERIFY(f.type != FrameType::StateAccept);
        // 後手は承諾を受けて一致し、双方の確定がそろう
        for (const Frame& f : echo) white.match->receive(f);
        pair.pump();
        QCOMPARE(black.match->settlement(), Settlement::MutuallySigned);
        QCOMPARE(white.match->settlement(), Settlement::MutuallySigned);
        for (Side* s : {&black, &white}) {
            const EvidenceReport report = EvidenceVerifier::verify(s->match->evidence().encode());
            QVERIFY2(report.isValid(), qPrintable(report.error));
            QCOMPARE(report.category, EvidenceReport::Category::MutuallySigned);
            QCOMPARE(report.lastMutualPly, 1);
            QCOMPARE(report.result->cause, Cause::AgreedDraw);
        }
    }

    /// 回線が切れている間に相手の申し出へ答えても、結果を一致させない（承諾を相手へ送れないため）。
    /// つなぎ直した後に相手が申し出を送り直すので、そのとき答える
    void offerAnsweredWhileDisconnectedIsAskedAgain()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        pair.play(black, "7g7f");
        QCOMPARE(white.match->offer(Cause::AgreedDraw), Match::OfferResult::Sent);
        pair.pump();
        QVERIFY(black.match->hasPendingOffer());
        pair.connected = false;
        black.match->connectionLost();
        white.match->connectionLost();
        black.match->answerOffer(true);
        QVERIFY(!black.match->agreedResult().has_value());
        QCOMPARE(black.match->phase(), Match::Phase::Reconnecting);
        // つなぎ直すと、後手の申し出がもう一度届く
        black.events.clear();
        pair.clock.ms += 3000;
        pair.connected = true;
        black.match->connectionEstablished();
        white.match->connectionEstablished();
        pair.pump();
        QCOMPARE(black.match->phase(), Match::Phase::Playing);
        QVERIFY(pair.hasEvent(black, MatchEvent::Type::OfferReceived));
        QVERIFY(black.match->hasPendingOffer());
        black.match->answerOffer(true);
        pair.pump();
        QCOMPARE(black.match->settlement(), Settlement::MutuallySigned);
        QCOMPARE(white.match->settlement(), Settlement::MutuallySigned);
    }

    void duplicateProposalIsNotAppliedTwice()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        pair.clock.ms += 1000;
        black.match->playMove(UsiMove::fromString(u"7g7f"));
        std::vector<Frame> frames = black.match->takeOutgoing();
        QCOMPARE(frames.size(), std::size_t(1));
        white.match->receive(frames.front());
        white.match->receive(frames.front());   // 再送
        std::vector<MatchEvent> events = white.match->takeEvents();
        int commits = 0;
        for (const MatchEvent& e : events) commits += e.type == MatchEvent::Type::MoveCommitted ? 1 : 0;
        QCOMPARE(commits, 1);
        QCOMPARE(white.match->phase(), Match::Phase::Playing);
    }

    void storageFailureStopsBeforeSending()
    {
        Pair pair;
        pair.negotiateAndStart();
        pair.black().failPersist = true;
        pair.clock.ms += 1000;
        QCOMPARE(pair.black().match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::Finished);
        QCOMPARE(pair.black().match->settlement(), Settlement::Error);
        QCOMPARE(*pair.black().match->endingError(), ErrorCode::StorageError);
    }

    /// 合意した結果の棋譜の終局の行は、ローカル対局・通信対局と同じ表（MatchEnding）で決める（監査 2026-11-12 R1）。
    /// 最大手数は持将棋と書き、行は終局した局面の手番側にそろえる
    void endingLineFollowsMatchEnding_data()
    {
        QTest::addColumn<int>("cause");
        QTest::addColumn<int>("outcome");
        QTest::addColumn<int>("ply");
        QTest::addColumn<int>("terminal");
        QTest::addColumn<int>("side");
        const auto row = [](const char* name, Cause cause, Outcome outcome, int ply, TerminalType terminal, Turn side) {
            QTest::newRow(name) << int(cause) << int(outcome) << ply << int(terminal) << int(side);
        };
        row("resign", Cause::Resign, Outcome::WhiteWins, 10, TerminalType::Resign, Turn::Black);
        row("checkmate", Cause::Checkmate, Outcome::BlackWins, 11, TerminalType::Checkmate, Turn::White);
        row("timeout", Cause::Timeout, Outcome::WhiteWins, 20, TerminalType::Timeout, Turn::Black);
        row("repetition", Cause::Repetition, Outcome::Draw, 30, TerminalType::Repetition, Turn::Black);
        // 王手を続けた後手の反則負けは、手番の先手の反則勝ちの行にする
        row("perpetual-check", Cause::PerpetualCheck, Outcome::BlackWins, 40, TerminalType::IllegalWin, Turn::Black);
        row("agreed-draw", Cause::AgreedDraw, Outcome::Draw, 5, TerminalType::Draw, Turn::White);
        row("max-ply", Cause::MaxPly, Outcome::Draw, 512, TerminalType::Impasse, Turn::Black);
        row("agreed-abort", Cause::AgreedAbort, Outcome::Aborted, 7, TerminalType::Interrupt, Turn::White);
    }

    void endingLineFollowsMatchEnding()
    {
        QFETCH(int, cause);
        QFETCH(int, outcome);
        QFETCH(int, ply);
        QFETCH(int, terminal);
        QFETCH(int, side);
        FinalResult result;
        result.ply = static_cast<quint32>(ply);
        result.cause = static_cast<Cause>(cause);
        result.outcome = static_cast<Outcome>(outcome);
        const RecordEntry::Ending ending =
            MatchEnding::endingOf(GameRules::endInfo(result), GameRules::sideToMove(result.ply));
        QCOMPARE(int(ending.terminal), terminal);
        QCOMPARE(int(ending.side), side);
    }

    void illegalMoveKeepsTheTurn()
    {
        Pair pair;
        pair.negotiateAndStart();
        QCOMPARE(pair.black().match->playMove(UsiMove::fromString(u"7g7e")), Match::MoveError::Illegal);
        QCOMPARE(pair.white().match->playMove(UsiMove::fromString(u"3c3d")), Match::MoveError::NotMyTurn);
        pair.play(pair.black(), "7g7f");
    }

    /// 千日手が成立した局面で、手番の側が、相手の結果の提案が届く前に次の手を指そうとし、その直後に回線が切れても、
    /// つなぎ直した後に双方が同じ結果（千日手）で終わる。以前は手を作って送り、承認の届き方によって、双方の結果が
    /// 食い違った（千日手を飛ばして対局が続く・一方だけが千日手で終わる。監査 2026-11-21 U1）
    void moveAfterRepetitionAndDisconnect_data()
    {
        QTest::addColumn<int>("delivered");
        // 千日手の手を受けた先手が送ったもの（承認・結果の提案）のうち、切れる前に後手に届いた数（フレームは順に届く）
        QTest::newRow("none") << 0;
        QTest::newRow("accept") << 1;
        QTest::newRow("accept-and-proposal") << 2;
    }

    void moveAfterRepetitionAndDisconnect()
    {
        QFETCH(int, delivered);
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        const QStringList moves = P2pTest::repetitionMoves();
        for (int i = 0; i + 1 < moves.size(); ++i) {
            pair.play(i % 2 == 0 ? black : white, moves.at(i).toLatin1().constData());
        }
        const auto lastPly = static_cast<quint32>(moves.size());

        // 後手の最後の手で千日手が成立する。先手は承認して、千日手を提案する
        pair.clock.ms += 1000;
        QCOMPARE(white.match->playMove(UsiMove::fromString(moves.last())), Match::MoveError::None);
        for (const Frame& f : white.match->takeOutgoing()) black.match->receive(f);
        QCOMPARE(black.match->lastState().ply, lastPly);
        QVERIFY(black.match->isDecidedByRecord());
        const std::vector<Frame> fromBlack = black.match->takeOutgoing();
        QCOMPARE(fromBlack.size(), std::size_t(2));
        for (int k = 0; k < delivered; ++k) white.match->receive(fromBlack[static_cast<std::size_t>(k)]);
        white.match->takeOutgoing();   // 後手の送るものは、先手に届かない
        QVERIFY(!black.match->agreedResult());

        // 手番の先手が、千日手と決まった局面で、循環を外れる手を指そうとする。手は作らない
        pair.clock.ms += 1000;
        QCOMPARE(black.match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::Finished);
        QVERIFY(!black.match->hasPendingMove());
        QVERIFY(black.match->takeOutgoing().empty());

        // 回線が切れて、つなぎ直す
        pair.connected = false;
        black.match->connectionLost();
        white.match->connectionLost();
        pair.pump();
        pair.clock.ms += 3000;
        pair.connected = true;
        black.match->connectionEstablished();
        white.match->connectionEstablished();
        pair.pump();

        // 後手に先手の提案まで届いていたら、後手はその時点で結果が一致し、切れたので相手の署名なしで閉じている
        // （実装仕様 8.2節）。先手はつなぎ直す相手がいないまま、待つ時間を過ぎて閉じる
        const bool whiteAgreedBeforeLoss = delivered == 2;
        if (whiteAgreedBeforeLoss) {
            QCOMPARE(white.match->settlement(), Settlement::SignatureMissing);
            pair.clock.ms += static_cast<qint64>(NetworkPolicy::v1().reconnectWaitMs) + 1000;
            black.match->tick();
            QCOMPARE(black.match->settlement(), Settlement::Disconnected);
        }
        // どの場合も、双方が千日手の成立した手数で終わり、どちらの記録も千日手を示す（対局は続かない）
        for (Side* s : {&black, &white}) {
            QCOMPARE(s->match->lastState().ply, lastPly);
            const EvidenceReport report = EvidenceVerifier::verify(s->match->evidence().encode());
            QVERIFY2(report.isValid(), qPrintable(report.error));
            QVERIFY(report.terminal);
            QCOMPARE(report.terminal->cause, Cause::Repetition);
            if (whiteAgreedBeforeLoss) {
                QCOMPARE(report.category, EvidenceReport::Category::DeterminedByRecord);
                continue;
            }
            QCOMPARE(s->match->settlement(), Settlement::MutuallySigned);
            QCOMPARE(s->match->agreedResult()->cause, Cause::Repetition);
            QCOMPARE(s->match->agreedResult()->ply, lastPly);
            QCOMPARE(report.category, EvidenceReport::Category::MutuallySigned);
        }
        if (!whiteAgreedBeforeLoss) QCOMPARE(black.match->evidence().encode(), white.match->evidence().encode());
    }

    /// 制御メッセージの番号: 接続ごとに1から数え、再送は扱わず、飛び・署名の誤り・1局の上限を見分ける
    void controlChannelChecksSequenceAndSignature()
    {
        const QByteArray gameId(kHashSize, '\x11');
        const QByteArray connection(kHashSize, '\x22');
        const SigningKey mine = SigningKey::generate();
        const SigningKey theirs = SigningKey::generate();
        ControlChannel sender(gameId, connection);
        ControlChannel receiver(gameId, connection);
        const CborValue body = ControlBody::abort(QByteArray(kHashSize, '\x01'), ErrorCode::Cancelled);
        const ControlPayload first = sender.make(ControlKind::Abort, body, mine);
        QCOMPARE(first.control.sequence, quint64(1));
        QCOMPARE(first.control.bodyHash, Cbor::hash(body));
        QCOMPARE(receiver.receive(first, mine.publicKey()), ControlChannel::Receipt::Accepted);
        // 同じ番号の再送は扱わない
        QCOMPARE(receiver.receive(first, mine.publicKey()), ControlChannel::Receipt::Ignored);
        // 別の鍵の署名
        const ControlPayload second = sender.make(ControlKind::Abort, body, theirs);
        QCOMPARE(receiver.receive(second, mine.publicKey()), ControlChannel::Receipt::BadSignature);
        // 番号の飛び（署名を誤った2番は受理していない）
        const ControlPayload third = sender.make(ControlKind::Abort, body, mine);
        QCOMPARE(receiver.receive(third, mine.publicKey()), ControlChannel::Receipt::OutOfOrder);
        // 新しい接続: connectionId が決まるまでは受けず、番号は1から数え直す
        receiver.restart();
        sender.restart();
        QCOMPARE(receiver.receive(first, mine.publicKey()), ControlChannel::Receipt::Ignored);
        const QByteArray next(kHashSize, '\x33');
        receiver.setConnectionId(next);
        sender.setConnectionId(next);
        const ControlPayload again = sender.make(ControlKind::Abort, body, mine);
        QCOMPARE(again.control.sequence, quint64(1));
        QCOMPARE(receiver.receive(again, mine.publicKey()), ControlChannel::Receipt::Accepted);
        // 1局の件数は、送ったものと受けたものを数え続け、上限を超えたら知らせる
        for (quint64 i = 0; i < ControlChannel::kMaxMessages; ++i) sender.make(ControlKind::Abort, body, mine);
        QVERIFY(sender.isOverLimit());
        QVERIFY(!receiver.isOverLimit());
    }

    /// 双方が署名した手順: 終局は手を足したときに求め、結果は最新の状態と手順を指すものだけを今のものとする
    void signedLineKeepsTheTerminalOfTheRecord()
    {
        Pair pair;
        pair.negotiateAndStart();
        const QStringList moves = P2pTest::repetitionMoves();
        for (int i = 0; i + 1 < moves.size(); ++i) {
            pair.play(i % 2 == 0 ? pair.black() : pair.white(), moves.at(i).toLatin1().constData());
        }
        const std::vector<SignedState>& states = pair.black().match->confirmedStates();
        const QByteArray gameId = pair.black().match->gameId();
        SignedLine line(gameId);
        QVERIFY(line.isEmpty());
        QCOMPARE(line.last().ply, quint32(0));
        for (const SignedState& s : states) {
            line.append(s);
            QVERIFY(!line.terminal());
        }
        QCOMPARE(line.last(), states.back().state);
        const FinalResult resign = line.resultFor(Outcome::WhiteWins, Cause::Resign);
        QVERIFY(line.isCurrent(resign));
        QCOMPARE(resign.ply, line.last().ply);
        // 千日手の手を足すと、終局が決まり、それまでの結果は今のものでなくなる
        SignedState repetition = states.back();
        const std::optional<GameState> next =
            GameRules::nextState(line.last(), UsiMove::fromString(moves.last()), 1000, pair.black().match->terms());
        QVERIFY(next);
        repetition.state = *next;
        line.append(repetition);
        QVERIFY(line.terminal());
        QCOMPARE(line.terminal()->cause, Cause::Repetition);
        QCOMPARE(line.terminal()->outcome, Outcome::Draw);
        QVERIFY(!line.isCurrent(resign));
        // 相手の提案の本体のハッシュは、結果の値から求めたもの（断るときにどちらを使っても同じ）
        const FinalResult draw = line.resultFor(Outcome::Draw, Cause::Repetition);
        QCOMPARE(Cbor::hash(draw.toCbor()), draw.digest());
        const std::optional<FinalResult> reread = FinalResult::fromCbor(*Cbor::decode(Cbor::encode(draw.toCbor())));
        QVERIFY(reread);
        QCOMPARE(reread->digest(), draw.digest());
    }

    /// nextDeadline() が全フェーズ（Opening / Playing / Reconnecting / Finishing / Finished）で
    /// tick() が発火する厳密な時刻を返し、1ms 前には発火せず到達時に発火することを確認
    void nextDeadlineTracksEveryPhaseAndBoundary()
    {
        const NetworkPolicy policy = NetworkPolicy::v1();
        // 1. Opening フェーズの期限境界
        {
            Pair pair;
            pair.negotiateAndStart(/*run=*/false);
            pair.black().match->begin();
            const std::optional<qint64> deadline = pair.black().match->nextDeadline();
            QVERIFY(deadline.has_value());
            pair.clock.ms = *deadline - 1;
            pair.black().match->tick();
            QCOMPARE(pair.black().match->phase(), Match::Phase::Opening);
            pair.clock.ms = *deadline;
            pair.black().match->tick();
            QCOMPARE(pair.black().match->phase(), Match::Phase::Finished);
            QCOMPARE(pair.black().match->nextDeadline(), std::nullopt);
        }
        // 2. Playing（再送・自分の時間切れ・相手の時間切れ許容差）と Reconnecting・Finishing
        {
            Pair pair;
            pair.negotiateAndStart();
            // 先手番開始直後: nextDeadline は自分の時間切れ（R + B = 70,000ms）
            const qint64 t0 = pair.clock.ms;
            QCOMPARE(pair.black().match->nextDeadline(), std::optional<qint64>(t0 + 70'000));
            // 後手は相手番観測中: R + B + tolerance + 1
            QCOMPARE(pair.white().match->nextDeadline(),
                     std::optional<qint64>(t0 + 70'000 + static_cast<qint64>(policy.toleranceMs) + 1));

            // 切断中（未承認手なし）: 再接続猶予（reconnectWaitMs + 1）
            pair.connected = false;
            pair.black().match->connectionLost();
            const std::optional<qint64> reconDeadline = pair.black().match->nextDeadline();
            QCOMPARE(reconDeadline, std::optional<qint64>(t0 + static_cast<qint64>(policy.reconnectWaitMs) + 1));
            pair.clock.ms = *reconDeadline - 1;
            pair.black().match->tick();
            QCOMPARE(pair.black().match->phase(), Match::Phase::Reconnecting);
            pair.clock.ms = *reconDeadline;
            pair.black().match->tick();
            QCOMPARE(pair.black().match->phase(), Match::Phase::Finished);
            QCOMPARE(pair.black().match->settlement(), Settlement::Disconnected);
            QCOMPARE(pair.black().match->nextDeadline(), std::nullopt);
        }
        // 3. 着手送信後の再送期限（resendMs）と Finishing（署名待ち期限）
        {
            Pair pair;
            pair.negotiateAndStart();
            const qint64 moveAt = pair.clock.ms + 1000;
            pair.clock.ms = moveAt;
            QCOMPARE(pair.black().match->playMove(UsiMove::fromString(QStringLiteral("7g7f"))), Match::MoveError::None);
            // 承認待ちの間は resendMs が最短の期限
            QCOMPARE(pair.black().match->nextDeadline(),
                     std::optional<qint64>(moveAt + static_cast<qint64>(policy.resendMs)));
            // 配信して承認を完了させ、後手投了で Finishing に入る（相手の ResultSignature を落とす）
            pair.pump();
            pair.dropToHost = [](const Frame& f) { return f.type == FrameType::ResultSignature; };
            pair.dropToApplicant = [](const Frame& f) { return f.type == FrameType::ResultSignature; };
            QVERIFY(pair.white().match->resign());
            pair.pump();
            QCOMPARE(pair.black().match->phase(), Match::Phase::Finishing);
            const std::optional<qint64> finishDeadline = pair.black().match->nextDeadline();
            QVERIFY(finishDeadline.has_value());
            pair.clock.ms = *finishDeadline - 1;
            pair.black().match->tick();
            QCOMPARE(pair.black().match->phase(), Match::Phase::Finishing);
            pair.clock.ms = *finishDeadline;
            pair.black().match->tick();
            QCOMPARE(pair.black().match->phase(), Match::Phase::Finished);
            QCOMPARE(pair.black().match->settlement(), Settlement::SignatureMissing);
            QCOMPARE(pair.black().match->nextDeadline(), std::nullopt);
        }
    }

    /// hasMyTurnRunOutOfTime は P2p::Match 単体で自分の持ち時間＋秒読み消費を判定する
    void hasMyTurnRunOutOfTimeTracksBudgetAndSlack()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        const qint64 budget = static_cast<qint64>(black.match->lastState().mainMs(Turn::Black))
                              + static_cast<qint64>(black.match->terms().byoyomiMs);
        QVERIFY(black.match->isMyTurn());
        QVERIFY(!black.match->hasMyTurnRunOutOfTime(1000));
        // 相手手番側（後手）は常に false
        QVERIFY(!pair.white().match->hasMyTurnRunOutOfTime(1000));
        // 猶予手前では false、猶予内に入ると true
        pair.clock.ms += budget - 1001;
        QVERIFY(!black.match->hasMyTurnRunOutOfTime(1000));
        pair.clock.ms += 1;
        QVERIFY(black.match->hasMyTurnRunOutOfTime(1000));
    }

    /// 未承認着手の待ち中に相手から届く新規の引き分け申し出は断られる（監査 2026-12-06 M11）
    void pendingMoveDeclinesNewOpponentOffer()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        pair.clock.ms += 1000;
        QCOMPARE(black.match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::None);
        (void)black.match->takeOutgoing();
        // 先手の着手が承認される前に、後手から新規に引き分けを申し出る
        QCOMPARE(white.match->offer(Cause::AgreedDraw), Match::OfferResult::Sent);
        const std::vector<Frame> offerFrames = white.match->takeOutgoing();
        for (const Frame& f : offerFrames) black.match->receive(f);
        QVERIFY(!black.match->hasPendingOffer());
        const std::vector<Frame> replies = black.match->takeOutgoing();
        QVERIFY(!replies.empty());
        for (const Frame& f : replies) white.match->receive(f);
        const std::vector<MatchEvent> whiteEvents = white.match->takeEvents();
        QVERIFY(std::any_of(whiteEvents.begin(), whiteEvents.end(), [](const MatchEvent& e) {
            return e.type == MatchEvent::Type::ProposalDeclined;
        }));
    }

    /// 申込側もブロック済み募集相手からの HELLO を拒否する（監査 2026-12-10 L10）
    void applicantRejectsBlockedHost()
    {
        Pair pair;
        NegotiationConfig aCfg = pair.config(kRoleApplicant, SidePreference::None);
        aCfg.isBlocked = [hostKey = pair.host.playerKey.publicKey()](const QByteArray& key) {
            return key == hostKey;
        };
        pair.applicant.negotiation = std::make_unique<Negotiation>(aCfg, &pair.applicant.playerKey);
        pair.applicant.negotiation->begin();
        pair.pump();
        QCOMPARE(pair.applicant.negotiation->stage(), Negotiation::Stage::Failed);
        QCOMPARE(pair.applicant.negotiation->failure(), std::optional<ErrorCode>(ErrorCode::Busy));
    }

    /// 再接続中は canResign() も resign() も false を返す（監査 2026-12-18 H2）
    void resignUnavailableWhileReconnecting()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        QVERIFY(black.match->isMyTurn());
        QVERIFY(black.match->canResign());
        QVERIFY(!white.match->canResign());

        black.match->connectionLost();
        QCOMPARE(black.match->phase(), Match::Phase::Reconnecting);
        QVERIFY(!black.match->canResign());
        QVERIFY(!black.match->resign());

        white.match->connectionLost();
        black.match->connectionEstablished();
        white.match->connectionEstablished();
        pair.pump();
        QCOMPARE(black.match->phase(), Match::Phase::Playing);
        QVERIFY(black.match->canResign());
    }

    /// 結果合意後の署名待ち（Finishing）中に自側から abort しても、合意済み結果を Aborted で上書きせず
    /// SignatureMissing として閉じる（相手にも ABORT を送出する）
    void localAbortDuringFinishingKeepsSignatureMissing()
    {
        Pair pair;
        pair.negotiateAndStart();
        Side& black = pair.black();
        Side& white = pair.white();
        pair.play(black, "7g7f");
        pair.dropToHost = [](const Frame& f) { return f.type == FrameType::ResultSignature; };
        pair.dropToApplicant = [](const Frame& f) { return f.type == FrameType::ResultSignature; };
        QVERIFY(white.match->resign());
        pair.pump();
        QCOMPARE(black.match->phase(), Match::Phase::Finishing);
        QCOMPARE(white.match->phase(), Match::Phase::Finishing);
        QVERIFY(black.match->agreedResult().has_value());

        black.match->abort(ErrorCode::Cancelled);
        QCOMPARE(black.match->phase(), Match::Phase::Finished);
        QCOMPARE(black.match->settlement(), Settlement::SignatureMissing);
        QVERIFY(!black.match->endingError().has_value());
        QVERIFY(black.match->agreedResult().has_value());
        QCOMPARE(black.match->agreedResult()->cause, Cause::Resign);
        QCOMPARE(black.match->agreedResult()->outcome, Outcome::BlackWins);

        // 相手へ ABORT 制御フレームが送出され、相手側も SignatureMissing で閉じる
        const std::vector<Frame> sent = black.match->takeOutgoing();
        bool sentAbort = false;
        for (const Frame& f : sent) {
            if (f.type == FrameType::Control) {
                const std::optional<ControlPayload> ctrl = ControlPayload::fromCbor(f.payload);
                if (ctrl && ctrl->control.kind == ControlKind::Abort) {
                    const auto* body = std::get_if<ControlBody::Abort>(&ctrl->parsedBody);
                    if (body && body->reason == ErrorCode::Cancelled) sentAbort = true;
                }
            }
            white.match->receive(f);
        }
        QVERIFY(sentAbort);
        QCOMPARE(white.match->phase(), Match::Phase::Finished);
        QCOMPARE(white.match->settlement(), Settlement::SignatureMissing);
    }

    /// M9: 引き分け申し出後に時間切れ提案へ切り替えたら、残存申し出枠は解除され相手からの引き分け返答を拒否する
    void timeoutProposalClearsPriorDrawOfferSlot()
    {
        LoneMatch lone(true); // 自分が先手
        lone.match->begin();
        const GameState state0 = GameRules::initialState(lone.gameId, lone.terms);
        lone.accept(state0);
        lone.control(ControlKind::Ready, ControlBody::ready(state0.hash()));
        QCOMPARE(lone.match->phase(), Match::Phase::Playing);
        (void)lone.match->takeOutgoing();

        // 先手が初手を指し、後手が承認する（後手番になる）
        lone.clockMs += 1000;
        QCOMPARE(lone.match->playMove(UsiMove::fromString(u"7g7f")), Match::MoveError::None);
        const std::vector<Frame> moveFrames = lone.match->takeOutgoing();
        QVERIFY(!moveFrames.empty());
        const auto proposed = StateProposePayload::fromCbor(moveFrames.front().payload);
        QVERIFY(proposed.has_value());
        lone.accept(proposed->state);
        QVERIFY(!lone.match->isMyTurn());

        // 後手番の間に先手が引き分けを申し出る
        QCOMPARE(lone.match->offer(Cause::AgreedDraw), Match::OfferResult::Sent);
        (void)lone.match->takeOutgoing();

        // 後手が時間切れになるまで時計を進め、先手側が Timeout を提案する
        lone.clockMs += static_cast<qint64>(lone.terms.mainMs + lone.terms.byoyomiMs) + 60'000;
        lone.match->tick();
        const std::vector<Frame> timeoutFrames = lone.match->takeOutgoing();
        bool proposedTimeout = false;
        for (const Frame& f : timeoutFrames) {
            if (f.type != FrameType::Control) continue;
            const auto ctrl = ControlPayload::fromCbor(f.payload);
            if (ctrl && ctrl->control.kind == ControlKind::ResultPropose) {
                if (const auto* fr = std::get_if<FinalResult>(&ctrl->parsedBody); fr && fr->cause == Cause::Timeout) {
                    proposedTimeout = true;
                }
            }
        }
        QVERIFY(proposedTimeout);
        QVERIFY(!lone.match->offerAwaitingAnswer().has_value());

        // 時間切れとなった後手が過去の引き分け申し出に合わせて AgreedDraw を返送しても自動合意・署名されない
        const FinalResult drawResult = lone.resultFor(Outcome::Draw, Cause::AgreedDraw);
        lone.control(ControlKind::ResultPropose, drawResult.toCbor());
        QVERIFY(!lone.match->agreedResult().has_value());
        QCOMPARE(lone.match->phase(), Match::Phase::Playing);
        for (const Frame& f : lone.match->takeOutgoing()) {
            QVERIFY(f.type != FrameType::ResultSignature);
        }
        QVERIFY(lone.match->hasPendingOffer());
        lone.match->answerOffer(false);
        QVERIFY(lone.declinedWithoutSigning());
    }
};

QTEST_GUILESS_MAIN(TestP2pMatch)
#include "tst_p2p_match.moc"
