/// @file tst_p2p_endtoend.cpp
/// @brief P2P対局の端から端までの試験（本物の通信プロセス2つを sbq-local-1 で起動し、招待から終局と証跡の保存まで）
///
/// 実装仕様 13章の P2 の完了条件（招待から終局・棋譜と証跡の保存まで）を、同じ PC の2つの部品の組で確かめる。
/// 通信プロセスはビルドした shogiboardq-peer を使う（デバッグビルドの SHOGIBOARDQ_PEER_EXECUTABLE）。

#include <QtTest>

#include <QDeadlineTimer>
#include <QProcess>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTemporaryDir>

#include <memory>

#include "appactivitystate.h"
#include "gameboard.h"
#include "p2pcbor.h"
#include "matchrecordsink.h"
#include "p2pevidenceverifier.h"
#include "p2pfriendpresence.h"
#include "p2pgamecoordinator.h"
#include "p2pidentitystore.h"
#include "p2pknownpeers.h"
#include "p2plobbyservice.h"
#include "p2pplayerprofile.h"
#include "p2precordstore.h"
#include "p2pwindowtext.h"
#include "peerconfinement.h"
#include "shogiboard.h"
#include "shogiclock.h"

using namespace P2p;

namespace {

class RecordingSink final : public MatchRecordSink
{
public:
    void beginRecord(const MatchRecordStart& start) override
    {
        started = start;
        entries.clear();
        finished = false;
    }
    bool canAppendRecord() const override { return !finished; }
    void appendRecord(const RecordEntry& entry) override { entries.append(entry); }
    bool canUndoRecords(int) const override { return false; }
    void undoRecords(int) override {}
    void finishRecord(bool) override { finished = true; }

    MatchRecordStart started;
    QList<RecordEntry> entries;
    bool finished = false;
};

/// アプリ1つ分の部品
struct App {
    explicit App(const QString& root)
        : game(P2pGameCoordinator::Deps{&board, &clock, &activity})
        , profile(root)
        , lobby(P2pLobbyService::Deps{&activity, &game}, &profile)
    {
        game.setRecordSink(&sink);
    }

    GameBoard board;
    ShogiClock clock;
    AppActivityState activity;
    RecordingSink sink;
    P2pGameCoordinator game;
    P2pPlayerProfile profile;
    P2pLobbyService lobby;
};

/// 協力ノード（--service）。空いているポートで起動し、標準エラーの最初の行から PeerId を読む
class ServiceNode
{
public:
    ~ServiceNode() { stop(); }

    /// 起動して、利用者のアプリが接続する宛先（/ip4/127.0.0.1/tcp/<port>/p2p/<PeerId>）を返す。
    /// 起動できなければ空で、理由を error に書く。
    /// 空いているポートを確かめてから協力ノードが開くまでの間に、並行して動くほかの試験の通信プロセスが同じポートを
    /// 取ることがある（macOS の cargo test で、開けずに失敗した）。開けなかったら、別のポートでやり直す
    QString start(const QString& identity, const QStringList& options, QString* error)
    {
        constexpr int kAttempts = 5;
        for (int attempt = 0; attempt < kAttempts; ++attempt) {
            stop();
            QTcpServer probe;
            if (!probe.listen(QHostAddress::LocalHost)) {
                *error = probe.errorString();
                return {};
            }
            const QString listen = QStringLiteral("/ip4/127.0.0.1/tcp/%1").arg(probe.serverPort());
            probe.close();
            m_process = std::make_unique<QProcess>();
            m_process->setProcessEnvironment(QProcessEnvironment());
            m_process->setReadChannel(QProcess::StandardError);
            m_process->start(QStringLiteral(PEER_EXECUTABLE),
                             QStringList{QStringLiteral("--service"), QStringLiteral("--network"),
                                         QStringLiteral("sbq-local-1"), QStringLiteral("--identity"), identity,
                                         QStringLiteral("--listen"), listen}
                                 + options);
            if (!m_process->waitForStarted(5000)) {
                *error = m_process->errorString();
                return {};
            }
            const QDeadlineTimer deadline(10000);
            while (!m_process->canReadLine() && !deadline.hasExpired()) m_process->waitForReadyRead(100);
            const QString line = QString::fromUtf8(m_process->readLine()).trimmed();
            if (line == QStringLiteral("shogiboardq-peer: could not listen on ") + listen) continue;
            if (!line.contains(QStringLiteral("service started"))) {
                *error = line;
                return {};
            }
            return listen + QStringLiteral("/p2p/") + line.section(QLatin1Char(' '), -1);
        }
        *error = QStringLiteral("the cooperating node could not listen on a free port");
        return {};
    }

    void stop()
    {
        if (!m_process) return;
        m_process->kill();
        m_process->waitForFinished(3000);
        m_process.reset();
    }

private:
    std::unique_ptr<QProcess> m_process;
};

/// 自分の条件（表示名・持ち時間・先後の希望。対局者は人間）
P2pGameCoordinator::Conditions conditions(const QString& displayName, const TimeControlTerms& terms = {},
                                          SidePreference side = SidePreference::None)
{
    P2pGameCoordinator::Conditions c;
    c.displayName = displayName;
    c.terms = terms;
    c.side = side;
    return c;
}

} // namespace

class TestP2pEndToEnd : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_dir;

    static bool createIdentity(App& app)
    {
        if (!app.profile.open()) return false;
        app.profile.identity()->create(P2pIdentityStore::Method::Plain);
        return app.profile.identity()->isUnlocked();
    }

    /// 2人が sbq-local-1 に参加し、招待から対局の開始まで進める（招待した側が先手）
    static void startGame(App& host, App& guest)
    {
        QCOMPARE(host.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::None);
        QCOMPARE(guest.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::None);
        QVERIFY(host.activity.is(AppActivityState::Activity::DuringP2pConnection));
        QTRY_COMPARE_WITH_TIMEOUT(host.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(guest.lobby.status(), P2pLobbyService::Status::Online, 15000);
        // 通信プロセスは権限の制限を掛けて動いている
        QVERIFY(host.lobby.sandbox().applied);

        // 招待を作り、相手が読んで接続する（招待文字列は対局・UI側では読まない）
        QSignalSpy created(&host.lobby, &P2pLobbyService::inviteCreated);
        host.lobby.createInvite(conditions(QStringLiteral("招待した側"), TimeControlTerms{60'000, 10'000}, SidePreference::Black));
        QTRY_COMPARE_WITH_TIMEOUT(created.count(), 1, 10000);
        const QString invite = created.first().at(0).toString();
        QVERIFY(invite.startsWith(QStringLiteral("sbqinv1.")));
        QSignalSpy inspected(&guest.lobby, &P2pLobbyService::inviteInspected);
        guest.lobby.inspectInvite(invite);
        QTRY_COMPARE_WITH_TIMEOUT(inspected.count(), 1, 10000);
        guest.lobby.connectInvite(invite, P2pLobbyService::ConnectAttempt::InviteString, false,
                                  conditions(QStringLiteral("招待された側")));

        // 双方が条件確認画面の段階まで進む
        QTRY_VERIFY_WITH_TIMEOUT(guest.game.negotiation()
                                     && guest.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(host.game.negotiation()
                                     && host.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QCOMPARE(guest.game.opponentDisplayName(), QStringLiteral("招待した側"));
        // 招待した側の先手希望が通る
        QVERIFY(host.game.negotiation()->iAmBlack());
        QVERIFY(!guest.game.negotiation()->opponentVerified());

        QSignalSpy hostStarted(&host.game, &P2pGameCoordinator::gameStarted);
        QSignalSpy guestStarted(&guest.game, &P2pGameCoordinator::gameStarted);
        host.game.confirmStart();
        guest.game.confirmStart();
        QTRY_COMPARE_WITH_TIMEOUT(hostStarted.count(), 1, 20000);
        QTRY_COMPARE_WITH_TIMEOUT(guestStarted.count(), 1, 20000);
        QVERIFY(host.activity.is(AppActivityState::Activity::DuringP2pGame));
        QTRY_VERIFY_WITH_TIMEOUT(host.game.isHumanToMove(), 20000);
    }

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::initialize());
        QVERIFY(m_dir.isValid());
        if (!PeerConfinement::isSupported()) QSKIP("the communication process cannot be confined on this OS");
        QVERIFY2(QFileInfo(QStringLiteral(PEER_EXECUTABLE)).isExecutable(), PEER_EXECUTABLE);
        // 通信プロセスは試験の実行ファイルの隣に置いてある（CMake）。デバッグビルドでは差し替えでも同じものを指す
        qputenv("SHOGIBOARDQ_PEER_EXECUTABLE", QByteArrayLiteral(PEER_EXECUTABLE));
    }

    /// ほかの動作（ローカル対局など）の最中は接続を始めず、その動作状態を取り上げない。以前は、開いたままの P2P の
    /// ウィンドウで「接続」を押すと、進行中の対局の動作状態を取り上げ、対局が裏で続いていた（監査 2026-11-13 P15）
    void beginRefusesWhileAnotherActivity()
    {
        App app(m_dir.filePath(QStringLiteral("busy")));
        QVERIFY(createIdentity(app));
        QObject localGame;
        ActivityLease gameLease = app.activity.begin(AppActivityState::Activity::DuringGame, &localGame);
        QVERIFY(!app.lobby.canBegin());
        QCOMPARE(app.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::Busy);
        QVERIFY(gameLease.isCurrent());
        QVERIFY(app.activity.is(AppActivityState::Activity::DuringGame));
        QCOMPARE(app.lobby.status(), P2pLobbyService::Status::Off);
        // 対局を終えれば接続できる（変わったことを statusChanged で知らせる）
        QSignalSpy changed(&app.lobby, &P2pLobbyService::statusChanged);
        gameLease.reset();
        QVERIFY(app.lobby.canBegin());
        QVERIFY(changed.count() > 0);
    }

    void inviteGameOverRealPeers()
    {
        App host(m_dir.filePath(QStringLiteral("host")));
        App guest(m_dir.filePath(QStringLiteral("guest")));
        QVERIFY(createIdentity(host));
        QVERIFY(createIdentity(guest));

        startGame(host, guest);
        if (QTest::currentTestFailed()) return;

        // 着手: 承認を受けてから両方の盤に指す
        const char* moves[] = {"7g7f", "3c3d", "2g2f", "8c8d"};
        int ply = 0;
        for (const char* move : moves) {
            App& mover = ply % 2 == 0 ? host : guest;
            App& other = ply % 2 == 0 ? guest : host;
            QTRY_VERIFY_WITH_TIMEOUT(mover.game.isHumanToMove(), 20000);
            QCOMPARE(mover.game.playMove(UsiMove::fromString(QString::fromLatin1(move))), GameChannel::MoveResult::Sent);
            ++ply;
            QTRY_COMPARE_WITH_TIMEOUT(mover.sink.entries.size(), ply, 20000);
            QTRY_COMPARE_WITH_TIMEOUT(other.sink.entries.size(), ply, 20000);
        }
        QCOMPARE(host.board.board()->position().toSfen(), guest.board.board()->position().toSfen());

        // 回線が切れた: 招待した側が接続を閉じる。招待された側（申込側）が接続し直し、照合して対局を続ける
        const quint64 before = host.game.currentConnection();
        QVERIFY(before != 0);
        host.lobby.closeConnection(before);
        QTRY_VERIFY_WITH_TIMEOUT(guest.game.match()->phase() == Match::Phase::Reconnecting, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(host.game.currentConnection() != 0 && host.game.currentConnection() != before, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(host.game.match()->phase() == Match::Phase::Playing
                                     && guest.game.match()->phase() == Match::Phase::Playing, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(host.game.isHumanToMove(), 20000);
        QCOMPARE(host.game.playMove(UsiMove::fromString(u"2f2e")), GameChannel::MoveResult::Sent);
        QTRY_COMPARE_WITH_TIMEOUT(guest.sink.entries.size(), 5, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(guest.game.isHumanToMove(), 20000);
        QCOMPARE(guest.game.playMove(UsiMove::fromString(u"8d8e")), GameChannel::MoveResult::Sent);
        QTRY_COMPARE_WITH_TIMEOUT(host.sink.entries.size(), 6, 20000);

        // 先手（招待した側）の投了
        QSignalSpy hostFinished(&host.game, &P2pGameCoordinator::gameFinished);
        QSignalSpy guestFinished(&guest.game, &P2pGameCoordinator::gameFinished);
        QTRY_VERIFY_WITH_TIMEOUT(host.game.canResign(), 20000);
        host.game.resign();
        QTRY_COMPARE_WITH_TIMEOUT(hostFinished.count(), 1, 30000);
        QTRY_COMPARE_WITH_TIMEOUT(guestFinished.count(), 1, 30000);
        for (App* app : {&host, &guest}) {
            QCOMPARE(app->game.match()->settlement(), Settlement::MutuallySigned);
            QVERIFY(app->sink.finished);
            QCOMPARE(app->sink.entries.last().terminal, TerminalType::Resign);
            QFile file(app->game.lastEvidencePath());
            QVERIFY(file.open(QIODevice::ReadOnly));
            const EvidenceReport report = EvidenceVerifier::verify(file.readAll());
            QVERIFY2(report.isValid(), qPrintable(report.error));
            QCOMPARE(report.category, EvidenceReport::Category::MutuallySigned);
            QCOMPARE(report.result->outcome, Outcome::WhiteWins);
            // 対局が終わったら P2P接続中に戻る
            QTRY_VERIFY_WITH_TIMEOUT(app->activity.is(AppActivityState::Activity::DuringP2pConnection), 5000);
        }

        host.lobby.end();
        guest.lobby.end();
        QTRY_VERIFY_WITH_TIMEOUT(host.lobby.status() == P2pLobbyService::Status::Off, 10000);
        QVERIFY(host.activity.is(AppActivityState::Activity::Idle));
    }

    /// アプリを終えるとき（end の後はイベントループが回らない）も、対局の相手に中断が届く。以前は通信プロセスに要求を
    /// 書き終える前に終わり、通信プロセスも親の終了で止まるので、相手はつなぎ直しを待ち続けた（監査 2026-11-13）
    void quittingDuringGameTellsTheOpponent()
    {
        auto host = std::make_unique<App>(m_dir.filePath(QStringLiteral("quit-host")));
        App guest(m_dir.filePath(QStringLiteral("quit-guest")));
        QVERIFY(createIdentity(*host));
        QVERIFY(createIdentity(guest));
        startGame(*host, guest);
        if (QTest::currentTestFailed()) return;

        QSignalSpy guestFinished(&guest.game, &P2pGameCoordinator::gameFinished);
        // アプリの終了と同じ順（P2pGameUiController::shutdown）。この後、招待した側のイベントループは回さずに部品を消す
        // （アプリの終了では、通信プロセスも親の終了で止まる）
        host->lobby.end();
        host->lobby.waitForExit(1500);
        host.reset();
        // 招待された側は、つなぎ直しを待たずに中断で終わる
        QTRY_COMPARE_WITH_TIMEOUT(guestFinished.count(), 1, 10000);
        QCOMPARE(guest.game.match()->settlement(), Settlement::Aborted);
        guest.lobby.end();
    }

    /// 開始のジャーナルを書けず、対局が始まった呼び出しの中で終わっても、P2P の接続は続く（監査 2026-11-12 B1）。
    /// 「P2P対局中」を始めたときの、ロビーへの取り上げの知らせは次のイベントループで届く。そのときロビーは
    /// 「P2P接続中」を取り直しているので、古い知らせで通信プロセスを止めない
    void journalFailureAtStartKeepsConnection()
    {
        App host(m_dir.filePath(QStringLiteral("journal-host")));
        App guest(m_dir.filePath(QStringLiteral("journal-guest")));
        QVERIFY(createIdentity(host));
        QVERIFY(createIdentity(guest));
        QCOMPARE(host.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::None);
        QCOMPARE(guest.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::None);
        QTRY_COMPARE_WITH_TIMEOUT(host.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(guest.lobby.status(), P2pLobbyService::Status::Online, 15000);

        QSignalSpy created(&host.lobby, &P2pLobbyService::inviteCreated);
        host.lobby.createInvite(conditions(QStringLiteral("招待した側"), TimeControlTerms{60'000, 10'000}, SidePreference::None));
        QTRY_COMPARE_WITH_TIMEOUT(created.count(), 1, 10000);
        guest.lobby.connectInvite(created.first().at(0).toString(), P2pLobbyService::ConnectAttempt::InviteString, false,
                                  conditions(QStringLiteral("招待された側")));
        QTRY_VERIFY_WITH_TIMEOUT(host.game.negotiation()
                                     && host.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(guest.game.negotiation()
                                     && guest.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);

        // 招待した側のジャーナルの場所にフォルダを置き、開始の件を書けなくする
        const QString journal = QDir(host.profile.records()->root())
                                    .filePath(QStringLiteral("journal/%1.journal")
                                                  .arg(QString::fromLatin1(host.game.negotiation()->gameId().toHex())));
        QVERIFY(QDir().mkpath(journal));

        QSignalSpy hostFinished(&host.game, &P2pGameCoordinator::gameFinished);
        host.game.confirmStart();
        guest.game.confirmStart();
        QTRY_COMPARE_WITH_TIMEOUT(hostFinished.count(), 1, 20000);
        QCOMPARE(host.game.match()->settlement(), Settlement::Aborted);
        QCOMPARE(host.game.match()->endingError(), std::optional<ErrorCode>(ErrorCode::StorageError));

        // 遅れて届く取り上げの知らせを処理させても、接続したまま「P2P接続中」に戻っている
        QTest::qWait(200);
        QCOMPARE(host.lobby.status(), P2pLobbyService::Status::Online);
        QVERIFY(host.activity.is(AppActivityState::Activity::DuringP2pConnection));

        host.lobby.end();
        guest.lobby.end();
        QTRY_VERIFY_WITH_TIMEOUT(host.lobby.status() == P2pLobbyService::Status::Off
                                     && guest.lobby.status() == P2pLobbyService::Status::Off, 10000);
    }

    /// 「直接接続を使わない」: 協力ノード（--service --relay）の中継だけを通って、招待から対局し、合意の引き分けで終える。
    /// 招待された側は相手の直接のアドレスへつながない（通信プロセスの試験 relay_only_* が宛先の規則を確かめる）
    void relayOnlyGameThroughServiceNode()
    {
#if !defined(Q_OS_LINUX) && !defined(Q_OS_MACOS)
        QSKIP("the cooperating node (--service) runs only on Linux and macOS");
#endif
        ServiceNode service;
        QString serviceError;
        const QString bootstrap =
            service.start(m_dir.filePath(QStringLiteral("service.key")), {QStringLiteral("--relay")}, &serviceError);
        QVERIFY2(!bootstrap.isEmpty(), qPrintable(serviceError));

        App host(m_dir.filePath(QStringLiteral("relay-host")));
        App guest(m_dir.filePath(QStringLiteral("relay-guest")));
        QVERIFY(createIdentity(host));
        QVERIFY(createIdentity(guest));
        // 招待する側は直接接続も使う設定、招待される側は「直接接続を使わない」
        QCOMPARE(host.lobby.begin(QStringLiteral("sbq-local-1"), {bootstrap}, false), P2pLobbyService::StartFailure::None);
        QCOMPARE(guest.lobby.begin(QStringLiteral("sbq-local-1"), {bootstrap}, true), P2pLobbyService::StartFailure::None);
        QTRY_COMPARE_WITH_TIMEOUT(host.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(guest.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QVERIFY(guest.lobby.relayOnly());
        // 中継の予約は、直接つなげる側も取る（直接接続を使わない相手が、中継経由でつなげるように）
        QTRY_VERIFY_WITH_TIMEOUT(host.lobby.relayReservations() >= 1 && guest.lobby.relayReservations() >= 1, 20000);

        QSignalSpy created(&host.lobby, &P2pLobbyService::inviteCreated);
        host.lobby.createInvite(conditions(QStringLiteral("招待した側"), TimeControlTerms{300'000, 30'000}, SidePreference::None));
        QTRY_COMPARE_WITH_TIMEOUT(created.count(), 1, 10000);
        const int hostAddresses = created.first().at(3).toInt();
        QVERIFY(hostAddresses >= 2);   // 直接のアドレスと、中継経由のアドレス
        QSignalSpy inspected(&guest.lobby, &P2pLobbyService::inviteInspected);
        guest.lobby.inspectInvite(created.first().at(0).toString());
        QTRY_COMPARE_WITH_TIMEOUT(inspected.count(), 1, 10000);
        guest.lobby.connectInvite(created.first().at(0).toString(), P2pLobbyService::ConnectAttempt::InviteString, false,
                                  conditions(QStringLiteral("招待された側")));

        QTRY_VERIFY_WITH_TIMEOUT(host.game.negotiation()
                                     && host.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(guest.game.negotiation()
                                     && guest.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QVERIFY(guest.game.negotiation()->sidesByCoin());
        host.game.confirmStart();
        guest.game.confirmStart();
        QTRY_VERIFY_WITH_TIMEOUT(host.game.isInProgress() && guest.game.isInProgress(), 20000);
        // どちらから見ても、経路は中継
        QVERIFY(host.game.viaRelay());
        QVERIFY(guest.game.viaRelay());

        App& black = host.game.match()->iAmBlack() ? host : guest;
        App& white = host.game.match()->iAmBlack() ? guest : host;
        QTRY_VERIFY_WITH_TIMEOUT(black.game.isHumanToMove(), 20000);
        QCOMPARE(black.game.playMove(UsiMove::fromString(u"2g2f")), GameChannel::MoveResult::Sent);
        QTRY_VERIFY_WITH_TIMEOUT(white.game.isHumanToMove(), 20000);
        white.game.offerDraw();
        QSignalSpy offered(&black.game, &P2pGameCoordinator::offerReceived);
        QTRY_COMPARE_WITH_TIMEOUT(offered.count(), 1, 20000);
        black.game.answerOffer(true);
        QTRY_VERIFY_WITH_TIMEOUT(black.game.match()->settlement() == Settlement::MutuallySigned
                                     && white.game.match()->settlement() == Settlement::MutuallySigned, 30000);
        QCOMPARE(black.game.match()->agreedResult()->cause, Cause::AgreedDraw);
        QCOMPARE(black.sink.entries.last().terminal, TerminalType::Draw);
        // 対局が終わっても、直接の経路には切り替わっていない
        QVERIFY(host.game.viaRelay());
        QVERIFY(guest.game.viaRelay());

        host.lobby.end();
        guest.lobby.end();
        QTRY_VERIFY_WITH_TIMEOUT(host.lobby.status() == P2pLobbyService::Status::Off
                                     && guest.lobby.status() == P2pLobbyService::Status::Off, 10000);
        service.stop();
    }

    /// 協力ノードを使う合言葉で、招待から対局の開始まで進む。合言葉には接続先が入らず、招待は、合言葉に対応した
    /// 協力ノード（--meet）に預けたものを相手が引き取る。違う合言葉では、招待が見つからないと知らせる
    void nodeCodeInviteStartsAGame()
    {
#if !defined(Q_OS_LINUX) && !defined(Q_OS_MACOS)
        QSKIP("the cooperating node (--service) runs only on Linux and macOS");
#endif
        ServiceNode service;
        QString serviceError;
        const QString bootstrap = service.start(m_dir.filePath(QStringLiteral("meet-service.key")),
                                                {QStringLiteral("--relay"), QStringLiteral("--meet")}, &serviceError);
        QVERIFY2(!bootstrap.isEmpty(), qPrintable(serviceError));

        App host(m_dir.filePath(QStringLiteral("meet-host")));
        App guest(m_dir.filePath(QStringLiteral("meet-guest")));
        QVERIFY(createIdentity(host));
        QVERIFY(createIdentity(guest));
        // 「直接接続を使わない」では、同じ LAN の合言葉（LAN の中の接続先が入る）を出さず、協力ノードを使う合言葉にする
        QCOMPARE(host.lobby.begin(QStringLiteral("sbq-local-1"), {bootstrap}, true), P2pLobbyService::StartFailure::None);
        QCOMPARE(guest.lobby.begin(QStringLiteral("sbq-local-1"), {bootstrap}, true), P2pLobbyService::StartFailure::None);
        QTRY_COMPARE_WITH_TIMEOUT(host.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(guest.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QTRY_VERIFY_WITH_TIMEOUT(host.lobby.relayReservations() >= 1 && guest.lobby.relayReservations() >= 1, 20000);

        QSignalSpy created(&host.lobby, &P2pLobbyService::inviteCreated);
        host.lobby.createInvite(conditions(QStringLiteral("招待した側"), TimeControlTerms{60'000, 10'000}, SidePreference::Black));
        QTRY_COMPARE_WITH_TIMEOUT(created.count(), 1, 15000);
        const QString code = created.first().at(1).toString();
        // 英数字 10 文字を5文字ずつ区切った形
        QVERIFY2(QRegularExpression(QStringLiteral("^[0-9A-Z]{5}-[0-9A-Z]{5}$")).match(code).hasMatch(), qPrintable(code));

        // 文字を1つ変えた合言葉は、検査の文字が合わずに読めない。検査の文字は1文字（32 通り）なので、32 回に
        // 1回は別の合言葉として読めて、協力ノードに招待が見つからない。どちらでも、招待は受け取れない
        QString typo = code;
        typo[0] = typo.at(0) == QLatin1Char('0') ? QLatin1Char('1') : QLatin1Char('0');
        QSignalSpy rejected(&guest.lobby, &P2pLobbyService::inspectRejected);
        guest.lobby.inspectInvite(P2pWindowText::inviteInput(typo));
        QTRY_COMPARE_WITH_TIMEOUT(rejected.count(), 1, 15000);
        const auto typoRejection = rejected.first().at(0).value<PeerIpc::InviteRejection>();
        QVERIFY(typoRejection == PeerIpc::InviteRejection::Unreadable
                || typoRejection == PeerIpc::InviteRejection::NotFound);

        // 相手は小文字・区切りなしで入力する。協力ノードから引き取った招待の中身（相手の PeerId・期限）が分かる
        const QString typed = code.toLower().remove(QLatin1Char('-'));
        QSignalSpy inspected(&guest.lobby, &P2pLobbyService::inviteInspected);
        guest.lobby.inspectInvite(P2pWindowText::inviteInput(typed));
        QTRY_COMPARE_WITH_TIMEOUT(inspected.count(), 1, 15000);
        const P2pLobbyService::InviteInfo info = inspected.first().at(0).value<P2pLobbyService::InviteInfo>();
        QCOMPARE(info.kind, PeerIpc::InviteKind::NodeCode);
        QVERIFY(!info.peerId.isEmpty());
        QCOMPARE(info.expiresAt, created.first().at(2).toULongLong());
        QVERIFY(info.usableAddressCount >= 1);
        guest.lobby.connectInvite(P2pWindowText::inviteInput(typed), P2pLobbyService::ConnectAttempt::NodeCode, false,
                                  conditions(QStringLiteral("招待された側")));

        QTRY_VERIFY_WITH_TIMEOUT(guest.game.negotiation()
                                     && guest.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(host.game.negotiation()
                                     && host.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QCOMPARE(guest.game.opponentDisplayName(), QStringLiteral("招待した側"));
        QCOMPARE(host.game.opponentDisplayName(), QStringLiteral("招待された側"));
        host.game.confirmStart();
        guest.game.confirmStart();
        QTRY_VERIFY_WITH_TIMEOUT(host.game.isInProgress() && guest.game.isInProgress(), 20000);
        QVERIFY(host.game.viaRelay());
        QVERIFY(guest.game.viaRelay());

        // 使った合言葉を、もう一度確かめると、招待が見つからない
        guest.game.leaveGame();
        QTRY_VERIFY_WITH_TIMEOUT(!guest.game.isInProgress(), 20000);
        guest.lobby.inspectInvite(P2pWindowText::inviteInput(code));
        QTRY_COMPARE_WITH_TIMEOUT(rejected.count(), 2, 15000);
        QCOMPARE(rejected.last().at(0).value<PeerIpc::InviteRejection>(), PeerIpc::InviteRejection::NotFound);

        host.lobby.end();
        guest.lobby.end();
        QTRY_VERIFY_WITH_TIMEOUT(host.lobby.status() == P2pLobbyService::Status::Off
                                     && guest.lobby.status() == P2pLobbyService::Status::Off, 10000);
        service.stop();
    }

    /// 友だち一覧: 互いを友だちにした2人のうち、在席を知らせている側が、もう片方に「オンライン」と見える。
    /// 一覧から申し込むと、双方が友だちの交渉として条件確認まで進み、対局を始められる。友だちから外した相手の
    /// 申し込みは受けない。在席の知らせは、協力ノード（--meet）に暗号化して預ける
    void friendsSeeEachOtherAndStartAGame()
    {
#if !defined(Q_OS_LINUX) && !defined(Q_OS_MACOS)
        QSKIP("the cooperating node (--service) runs only on Linux and macOS");
#endif
        ServiceNode service;
        QString serviceError;
        const QString bootstrap = service.start(m_dir.filePath(QStringLiteral("friend-service.key")),
                                                {QStringLiteral("--relay"), QStringLiteral("--meet")}, &serviceError);
        QVERIFY2(!bootstrap.isEmpty(), qPrintable(serviceError));

        App host(m_dir.filePath(QStringLiteral("friend-host")));
        App guest(m_dir.filePath(QStringLiteral("friend-guest")));
        QVERIFY(createIdentity(host));
        QVERIFY(createIdentity(guest));
        QCOMPARE(host.lobby.begin(QStringLiteral("sbq-local-1"), {bootstrap}, false), P2pLobbyService::StartFailure::None);
        QCOMPARE(guest.lobby.begin(QStringLiteral("sbq-local-1"), {bootstrap}, false), P2pLobbyService::StartFailure::None);
        QTRY_COMPARE_WITH_TIMEOUT(host.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(guest.lobby.status(), P2pLobbyService::Status::Online, 15000);
        // 合言葉の待ち合わせに対応した協力ノードにつながったことが分かる
        QTRY_VERIFY_WITH_TIMEOUT(host.lobby.meetNodes() >= 1 && guest.lobby.meetNodes() >= 1, 20000);

        // 互いを既知の相手にして、友だちにする（ふだんは、一度対局した相手が「相手」タブに並ぶ）
        const QByteArray hostKey = host.profile.identity()->publicKey();
        const QByteArray guestKey = guest.profile.identity()->publicKey();
        QVERIFY(host.profile.knownPeers()->recordGameStarted(guestKey, QStringLiteral("申し込む側")));
        QVERIFY(guest.profile.knownPeers()->recordGameStarted(hostKey, QStringLiteral("受ける側")));
        QVERIFY(host.profile.knownPeers()->setFriend(guestKey, true));
        QVERIFY(guest.profile.knownPeers()->setFriend(hostKey, true));

        P2pFriendPresence hostPresence(&host.lobby, &host.game);
        P2pFriendPresence guestPresence(&guest.lobby, &guest.game);
        hostPresence.setConditionsProvider([]() -> std::optional<P2pGameCoordinator::Conditions> {
            return conditions(QStringLiteral("受ける側"), TimeControlTerms{60'000, 10'000}, SidePreference::Black);
        });
        QVERIFY(hostPresence.isAvailable() && guestPresence.isAvailable());
        const auto waitOnline = [](P2pFriendPresence& watcher, const QByteArray& playerKey) {
            // 知らせを預け終えるまで、調べ直しながら待つ（ほかの試験と並べて動かすと、協力ノードとのやり取りが遅れる）
            for (int i = 0; i < 50 && !watcher.isOnline(playerKey); ++i) {
                watcher.refreshNow();
                QTest::qWait(800);
            }
            return watcher.isOnline(playerKey);
        };

        // 在席を知らせていない友だちは、オンラインに見えない。申し込めない
        guestPresence.setSharing(true);
        guestPresence.setWatching(true);
        QTest::qWait(1500);
        QVERIFY(!guestPresence.isOnline(hostKey));
        QCOMPARE(guestPresence.apply(hostKey, conditions(QStringLiteral("申し込む側"))), P2pFriendPresence::ApplyResult::NotOnline);
        // 自分が知らせていなければ、友だちの在席を調べない（知らせている友だちも、オンラインに見えない。調べるだけでも、
        // 協力ノードの運営者に、だれとだれが友だちかが分かるため。監査 2026-11-21 S10）
        hostPresence.setWatching(true);
        QTest::qWait(1500);
        QVERIFY(!hostPresence.isOnline(guestKey));

        // 知らせると、互いに友だちにした相手にオンラインに見え、自分も友だちの在席を調べる
        QSignalSpy changed(&guestPresence, &P2pFriendPresence::presenceChanged);
        hostPresence.setSharing(true);
        QVERIFY(waitOnline(guestPresence, hostKey));
        QVERIFY(changed.count() >= 1);
        QVERIFY(waitOnline(hostPresence, guestKey));

        // 共有をオフにした直後に進行中の meetGet 応答が遅れて返っても、オンライン表示が復活しない
        guestPresence.refreshNow();
        QTest::qWait(350);
        guestPresence.setSharing(false);
        QVERIFY(!guestPresence.isOnline(hostKey));
        QTest::qWait(800);
        QVERIFY(!guestPresence.isOnline(hostKey));
        guestPresence.setSharing(true);
        QVERIFY(waitOnline(guestPresence, hostKey));

        // 友だちから外した相手の申し込みは受けない（預けてあった知らせのトークンを無効にする）
        QVERIFY(host.profile.knownPeers()->setFriend(guestKey, false));
        QTest::qWait(500);
        // 申し込んだ側には、友だちへの申し込みが、開いた後に何も返されずに閉じられたと届く
        QSignalSpy refused(&guest.lobby, &P2pLobbyService::connectAttemptFailed);
        QCOMPARE(guestPresence.apply(hostKey, conditions(QStringLiteral("申し込む側"))), P2pFriendPresence::ApplyResult::Started);
        QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, 20000);
        const auto refusal = refused.first().at(0).value<P2pLobbyService::ConnectFailure>();
        QCOMPARE(refusal.attempt, P2pLobbyService::ConnectAttempt::Friend);
        QCOMPARE(refusal.stage, P2pLobbyService::ConnectFailure::Stage::Refused);
        QVERIFY(!host.game.negotiation() || host.game.negotiation()->stage() == Negotiation::Stage::Failed
                || !host.game.isBusy());

        // 友だちに戻すと、また申し込める。双方が友だちの交渉として、条件確認まで進む
        QVERIFY(host.profile.knownPeers()->setFriend(guestKey, true));
        QTest::qWait(1500);
        guestPresence.refreshNow();
        QTest::qWait(1500);
        QVERIFY(waitOnline(guestPresence, hostKey));
        QTRY_VERIFY_WITH_TIMEOUT(!guest.game.isBusy(), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(guestPresence.apply(hostKey, conditions(QStringLiteral("申し込む側"))),
                                  P2pFriendPresence::ApplyResult::Started, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(guest.game.negotiation()
                                     && guest.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(host.game.negotiation()
                                     && host.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QVERIFY(host.game.isFriendNegotiation() && host.game.isHost());
        QVERIFY(guest.game.isFriendNegotiation() && !guest.game.isHost());
        QCOMPARE(guest.game.opponentDisplayName(), QStringLiteral("受ける側"));
        QCOMPARE(host.game.opponentDisplayName(), QStringLiteral("申し込む側"));
        QCOMPARE(guest.game.opponentPlayerKey(), hostKey);
        QCOMPARE(host.game.opponentPlayerKey(), guestKey);
        // 条件は受ける側のもの（先後の希望も）
        QVERIFY(host.game.negotiation()->iAmBlack());
        host.game.confirmStart();
        guest.game.confirmStart();
        QTRY_VERIFY_WITH_TIMEOUT(host.game.isInProgress() && guest.game.isInProgress(), 20000);
        QVERIFY(!host.game.isFriendNegotiation());
        QTRY_VERIFY_WITH_TIMEOUT(host.game.isHumanToMove(), 20000);
        QCOMPARE(host.game.playMove(UsiMove::fromString(u"7g7f")), GameChannel::MoveResult::Sent);
        QTRY_VERIFY_WITH_TIMEOUT(guest.game.isHumanToMove(), 20000);
        // 対局中は、申し込めない
        QCOMPARE(guestPresence.apply(hostKey, conditions(QStringLiteral("申し込む側"))), P2pFriendPresence::ApplyResult::Busy);

        host.lobby.end();
        guest.lobby.end();
        QTRY_VERIFY_WITH_TIMEOUT(host.lobby.status() == P2pLobbyService::Status::Off
                                     && guest.lobby.status() == P2pLobbyService::Status::Off, 10000);
        // 接続を終えると、在席は分からなくなる
        QVERIFY(!guestPresence.isOnline(hostKey));
        QVERIFY(!guestPresence.isAvailable());
        service.stop();
    }

    /// 合言葉（同じ LAN の招待の短い形）で、招待から対局の開始まで進む。合言葉は招待と一緒にでき、相手は
    /// 全角や小文字で入力しても、画面と同じ直し方（P2pWindowText::inviteInput）で読める
    /// 秘密だけを違えた合言葉（アドレスは同じ。検査の文字は付け直す）
    static QString codeWithWrongSecret(const QString& code)
    {
        static const QByteArray alphabet("0123456789ABCDEFGHJKMNPQRSTVWXYZ");
        QByteArray body = code.toLatin1();
        body.replace('-', QByteArray());
        body.chop(1);   // 検査の文字
        // 最後の文字の最下位のビットは秘密の末尾
        const qsizetype last = body.size() - 1;
        body[last] = alphabet.at(alphabet.indexOf(body.at(last)) ^ 1);
        const QByteArray digest =
            Cbor::hash(CborValue::array({CborValue::text("SBQ-CODE-CHECK"), CborValue::uint(1), CborValue::text(body)}));
        body.append(alphabet.at(static_cast<quint8>(digest.at(0)) >> 3));
        QString out;
        for (qsizetype i = 0; i < body.size(); ++i) {
            if (i > 0 && i % 4 == 0) out += QLatin1Char('-');
            out += QLatin1Char(body.at(i));
        }
        return out;
    }

    /// 秘密の違う合言葉では、招待した側は確認の値を返さないので、つなぐ側は条件確認へ進まず、断られたと知らせる
    /// （通信プロセスの connectionClosed の refused。監査 2026-11-21 S3）。正しい合言葉は、その後も使える
    void codeWithWrongSecretIsRefused()
    {
        App host(m_dir.filePath(QStringLiteral("wrong-code-host")));
        App guest(m_dir.filePath(QStringLiteral("wrong-code-guest")));
        QVERIFY(createIdentity(host));
        QVERIFY(createIdentity(guest));
        QCOMPARE(host.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::None);
        QCOMPARE(guest.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::None);
        QTRY_COMPARE_WITH_TIMEOUT(host.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(guest.lobby.status(), P2pLobbyService::Status::Online, 15000);

        QSignalSpy created(&host.lobby, &P2pLobbyService::inviteCreated);
        host.lobby.createInvite(conditions(QStringLiteral("招待した側")));
        QTRY_COMPARE_WITH_TIMEOUT(created.count(), 1, 10000);
        const QString code = created.first().at(1).toString();
        QVERIFY(!code.isEmpty());
        const QString wrong = codeWithWrongSecret(code);
        QVERIFY(wrong != code);

        QSignalSpy failed(&guest.lobby, &P2pLobbyService::connectAttemptFailed);
        guest.lobby.connectInvite(P2pWindowText::inviteInput(wrong), P2pLobbyService::ConnectAttempt::LanCode, false,
                                  conditions(QStringLiteral("招待された側")));
        QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 20000);
        const auto failure = failed.first().at(0).value<P2pLobbyService::ConnectFailure>();
        QCOMPARE(failure.attempt, P2pLobbyService::ConnectAttempt::LanCode);
        QCOMPARE(failure.stage, P2pLobbyService::ConnectFailure::Stage::Refused);
        QCOMPARE(failure.reason, PeerIpc::CloseReason::Refused);
        // どちらも交渉を始めていない
        QVERIFY(!guest.game.negotiation());
        QVERIFY(!host.game.negotiation());

        // 正しい合言葉は使える
        QTRY_VERIFY_WITH_TIMEOUT(!guest.game.isBusy(), 10000);
        guest.lobby.connectInvite(P2pWindowText::inviteInput(code), P2pLobbyService::ConnectAttempt::LanCode, false,
                                  conditions(QStringLiteral("招待された側")));
        QTRY_VERIFY_WITH_TIMEOUT(guest.game.negotiation()
                                     && guest.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        host.lobby.end();
        guest.lobby.end();
    }

    /// つながる前に切断した・接続していないのに頼んだ試みも、やめたことを1回だけ知らせる（画面の「接続しています…」を
    /// 残さない）
    void disconnectingEndsTheConnectAttempt()
    {
        App host(m_dir.filePath(QStringLiteral("cancel-host")));
        App guest(m_dir.filePath(QStringLiteral("cancel-guest")));
        QVERIFY(createIdentity(host));
        QVERIFY(createIdentity(guest));
        QCOMPARE(host.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::None);
        QCOMPARE(guest.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::None);
        QTRY_COMPARE_WITH_TIMEOUT(host.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(guest.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QSignalSpy created(&host.lobby, &P2pLobbyService::inviteCreated);
        host.lobby.createInvite(conditions(QStringLiteral("招待した側")));
        QTRY_COMPARE_WITH_TIMEOUT(created.count(), 1, 10000);
        const QString invite = created.first().at(0).toString();

        using Attempt = P2pLobbyService::ConnectAttempt;
        QSignalSpy failed(&guest.lobby, &P2pLobbyService::connectAttemptFailed);
        guest.lobby.connectInvite(invite, Attempt::InviteString, true, conditions(QStringLiteral("招待された側")));
        QCOMPARE(failed.count(), 0);
        guest.lobby.end();
        QCOMPARE(failed.count(), 1);
        auto failure = failed.last().at(0).value<P2pLobbyService::ConnectFailure>();
        QCOMPARE(failure.attempt, Attempt::InviteString);
        QCOMPARE(failure.stage, P2pLobbyService::ConnectFailure::Stage::Cancelled);

        guest.lobby.connectInvite(invite, Attempt::NodeCode, true, conditions(QStringLiteral("招待された側")));
        QCOMPARE(failed.count(), 2);
        failure = failed.last().at(0).value<P2pLobbyService::ConnectFailure>();
        QCOMPARE(failure.attempt, Attempt::NodeCode);
        QCOMPARE(failure.stage, P2pLobbyService::ConnectFailure::Stage::Cancelled);
        host.lobby.end();
        QTRY_VERIFY_WITH_TIMEOUT(guest.lobby.status() == P2pLobbyService::Status::Off, 10000);
        QCOMPARE(failed.count(), 2);
    }

    void codeInviteStartsAGame()
    {
        App host(m_dir.filePath(QStringLiteral("code-host")));
        App guest(m_dir.filePath(QStringLiteral("code-guest")));
        QVERIFY(createIdentity(host));
        QVERIFY(createIdentity(guest));
        QCOMPARE(host.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::None);
        QCOMPARE(guest.lobby.begin(QStringLiteral("sbq-local-1"), {}, false), P2pLobbyService::StartFailure::None);
        QTRY_COMPARE_WITH_TIMEOUT(host.lobby.status(), P2pLobbyService::Status::Online, 15000);
        QTRY_COMPARE_WITH_TIMEOUT(guest.lobby.status(), P2pLobbyService::Status::Online, 15000);

        QSignalSpy created(&host.lobby, &P2pLobbyService::inviteCreated);
        host.lobby.createInvite(conditions(QStringLiteral("招待した側"), TimeControlTerms{60'000, 10'000}, SidePreference::Black));
        QTRY_COMPARE_WITH_TIMEOUT(created.count(), 1, 10000);
        const QString code = created.first().at(1).toString();
        QVERIFY2(!code.isEmpty(), "the local network gives a code with the invite");
        // 英数字を4文字ずつ区切った形（招待文字列の接頭辞ではない）
        QVERIFY(QRegularExpression(QStringLiteral("^[0-9A-Z]{1,4}(-[0-9A-Z]{1,4}){2,8}$")).match(code).hasMatch());
        QVERIFY(!P2pWindowText::isInviteString(code));

        // 自分の合言葉は使えない
        QSignalSpy hostRejected(&host.lobby, &P2pLobbyService::inspectRejected);
        host.lobby.inspectInvite(P2pWindowText::inviteInput(code));
        QTRY_COMPARE_WITH_TIMEOUT(hostRejected.count(), 1, 10000);
        QCOMPARE(hostRejected.first().at(0).value<PeerIpc::InviteRejection>(), PeerIpc::InviteRejection::Own);

        // 相手は小文字・空白区切りで入力する
        const QString typed = QStringLiteral("  ") + code.toLower().replace(QLatin1Char('-'), QLatin1Char(' '));
        QSignalSpy inspected(&guest.lobby, &P2pLobbyService::inviteInspected);
        guest.lobby.inspectInvite(P2pWindowText::inviteInput(typed));
        QTRY_COMPARE_WITH_TIMEOUT(inspected.count(), 1, 10000);
        const P2pLobbyService::InviteInfo info = inspected.first().at(0).value<P2pLobbyService::InviteInfo>();
        QCOMPARE(info.kind, PeerIpc::InviteKind::LanCode);
        QVERIFY(info.peerId.isEmpty());
        QVERIFY(info.usableAddressCount >= 1);
        guest.lobby.connectInvite(P2pWindowText::inviteInput(typed), P2pLobbyService::ConnectAttempt::LanCode, false,
                                  conditions(QStringLiteral("招待された側")));

        QTRY_VERIFY_WITH_TIMEOUT(guest.game.negotiation()
                                     && guest.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QTRY_VERIFY_WITH_TIMEOUT(host.game.negotiation()
                                     && host.game.negotiation()->stage() == Negotiation::Stage::Confirming, 20000);
        QCOMPARE(guest.game.opponentDisplayName(), QStringLiteral("招待した側"));
        QCOMPARE(host.game.opponentDisplayName(), QStringLiteral("招待された側"));
        QVERIFY(host.game.negotiation()->iAmBlack());
        host.game.confirmStart();
        guest.game.confirmStart();
        QTRY_VERIFY_WITH_TIMEOUT(host.game.isInProgress() && guest.game.isInProgress(), 20000);
        QVERIFY(!host.game.viaRelay());
        QVERIFY(!guest.game.viaRelay());
        QTRY_VERIFY_WITH_TIMEOUT(host.game.isHumanToMove(), 20000);
        QCOMPARE(host.game.playMove(UsiMove::fromString(u"7g7f")), GameChannel::MoveResult::Sent);
        QTRY_VERIFY_WITH_TIMEOUT(guest.game.isHumanToMove(), 20000);

        host.lobby.end();
        guest.lobby.end();
        QTRY_VERIFY_WITH_TIMEOUT(host.lobby.status() == P2pLobbyService::Status::Off
                                     && guest.lobby.status() == P2pLobbyService::Status::Off, 10000);
    }
};

QTEST_MAIN(TestP2pEndToEnd)
#include "tst_p2p_endtoend.moc"
