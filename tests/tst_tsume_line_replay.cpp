/// @file tst_tsume_line_replay.cpp
/// @brief 詰将棋対局の手順の再生（TsumeLineReplay）: 正解手順・対局で指した手順の上で、玉方の別の応手（変化）の
///        後の詰みまでの手順を確かめる。「応手の一覧」（TsumeReplySurvey）は玉方の手番の局面の応手をすべて確かめる

#include <QtTest>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "kifuloadparser.h"
#include "position.h"
#include "shogiposition.h"
#include "tsumeanalysisservice.h"
#include "tsumecollection.h"
#include "tsumeevaluationcache.h"
#include "tsumegamesession.h"
#include "tsumehint.h"
#include "tsumekifuexport.h"
#include "tsumelinereplay.h"
#include "tsumeprogressrepository.h"
#include "tsumereplysurvey.h"

namespace {

using Reply = TsumeLineReplay::Reply;
using Pending = TsumeLineReplay::Pending;
using Base = TsumeLineReplay::Base;

/// 探索が終わるはずの局面に使う判定時間（負荷のかかった環境でも足りる長さ。普通は数ミリ秒で終わる）
constexpr int kAmpleMs = 60000;

/// 手順 moves を開始局面から指した局面
shogi::Position positionAfter(const QString& sfen, const QStringList& moves)
{
    shogi::Position position;
    position.set_sfen(sfen.toStdString(), true);
    for (const QString& move : moves) position.apply_usi_move(move.toStdString());
    return position;
}

/// 手順の ply 手目の局面で、手順の手と違う合法手（無ければ空）
QString otherLegalMove(const QString& sfen, const QStringList& line, int ply)
{
    const shogi::Position position = positionAfter(sfen, line.mid(0, ply));
    for (const auto& move : position.generate_legal_moves()) {
        const QString usi = QString::fromStdString(position.move_to_usi(move));
        if (ply >= line.size() || usi != line.at(ply)) return usi;
    }
    return {};
}

} // namespace

class TestTsumeLineReplay : public QObject
{
    Q_OBJECT
    QList<TsumeProblem> m_short;                 ///< 5手詰の5問（tests/fixtures）
    QList<TsumeProblem> m_five;                  ///< 同梱の5手詰の問題集
    TsumeCollection::Result m_long;              ///< 同梱の31手詰の問題集
    QByteArray m_longContents;
    QTemporaryDir m_data;
    std::unique_ptr<TsumeProgressRepository> m_repo;
    std::unique_ptr<TsumeEvaluationCache> m_cache; ///< 31手詰の問題集を検証済みとして登録したキャッシュ

    /// 31手詰の第34問。15手目 ▲１三成桂 に、正解手順は △同玉（あと15手）。△１五玉 は ▲２六成桂 までの1手詰
    const TsumeProblem& problem34() const { return m_long.problems[33]; }

    /// 正解手順の ply 手目を表示するまで待つ
    void showSolution(TsumeLineReplay& replay, const QString& sfen, int ply, TsumeEvaluationCache* cache = nullptr)
    {
        replay.configure(sfen, {}, cache ? cache : m_cache.get());
        replay.showSolution(ply, kAmpleMs);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY2(replay.available(), qPrintable(replay.detail()));
        QCOMPARE(replay.currentPly(), ply);
    }

private slots:
    void initTestCase()
    {
        QFile fixtures(QFINDTESTDATA("fixtures/tsume_positions_with_moves.sfen"));
        QVERIFY(fixtures.open(QIODevice::ReadOnly));
        m_short = TsumeCollection::parse(QString::fromUtf8(fixtures.readAll())).problems;
        QCOMPARE(m_short.size(), 5);
        QFile five(QFINDTESTDATA("../data/tsumeshogi/tsume_5ply_1000_20261001.txt"));
        QVERIFY(five.open(QIODevice::ReadOnly));
        m_five = TsumeCollection::parse(QString::fromUtf8(five.readAll())).problems;
        QCOMPARE(m_five.size(), 1000);
        QCOMPARE(m_five[35].referenceMoves.mid(0, 2), (QStringList{QStringLiteral("R*9a"), QStringLiteral("9c8b")}));
        QFile file(QFINDTESTDATA("../data/tsumeshogi/tsume_31ply_1000_20261127.txt"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        m_longContents = file.readAll();
        m_long = TsumeCollection::parse(QString::fromUtf8(m_longContents));
        QCOMPARE(m_long.problems.size(), 1000);
        QVERIFY(m_data.isValid());
        m_repo = std::make_unique<TsumeProgressRepository>(m_data.path());
        m_cache = std::make_unique<TsumeEvaluationCache>(m_data.path());
        QVERIFY(m_repo->open() && m_cache->open());
        m_cache->setVerifiedCollection(m_longContents, m_long);
        QCOMPARE(problem34().referenceMoves.at(14), QStringLiteral("1b1c"));
        QCOMPARE(problem34().referenceMoves.at(15), QStringLiteral("1d1c"));
    }

    void cleanup()
    {
        qunsetenv("SHOGI_TEST_MATE_MODE");
    }

    /// 正解手順の玉方の手番の局面で別の応手を指すと、表示中の手順が「分かれるまでの手＋応手＋詰みまでの手順」になる
    void replyOnSolutionLineShowsMate()
    {
        const TsumeProblem& problem = problem34();
        TsumeLineReplay replay;
        showSolution(replay, problem.sfen, 15);
        QCOMPARE(replay.base(), Base::Solution);
        QCOMPARE(replay.moves(), problem.referenceMoves);
        QVERIFY(replay.canBranch());
        QVERIFY(!replay.variation());
        QVERIFY(!replay.replyMate());   // 正解手順だけでは、別の応手の詰み手順は無い

        QSignalSpy positions(&replay, &TsumeLineReplay::positionChanged);
        const int revision = replay.lineRevision();
        QCOMPARE(replay.playReply(QStringLiteral("1d1e"), kAmpleMs), Reply::Checking);
        // 確かめている間は、応手を指した局面を出し、手順はまだ変えない
        QCOMPARE(replay.pending(), Pending::Reply);
        QVERIFY(!replay.canBranch());
        QVERIFY(!replay.replyMate());
        QCOMPARE(positions.last().at(1).toString(), QStringLiteral("1d1e"));
        const QStringList played = problem.referenceMoves.mid(0, 15) + QStringList{QStringLiteral("1d1e")};
        QCOMPARE(positions.last().at(0).toString(),
                 QString::fromStdString(positionAfter(problem.sfen, played).to_sfen()));
        QCOMPARE(replay.moves(), problem.referenceMoves);

        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY2(replay.variation().has_value(), qPrintable(replay.detail()));
        QCOMPARE(replay.variation()->firstPly, 15);
        QCOMPARE(replay.variation()->replyPly, 15);
        QVERIFY(replay.variation()->mate);
        QCOMPARE(replay.variation()->plies, 1);
        QCOMPARE(replay.moves(), played + QStringList{QStringLiteral("3f2f")});
        QVERIFY(TsumeCollection::validMateLine(problem.sfen, replay.moves()));
        QCOMPARE(replay.baseMoves(), problem.referenceMoves);
        QCOMPARE(replay.currentPly(), 16);
        QVERIFY(replay.lineRevision() != revision);
        QVERIFY(replay.detail().isEmpty());
        // 応手の後の局面からの詰み手順（▲２六成桂 までの1手詰）
        auto mate = replay.replyMate();
        QVERIFY(mate.has_value());
        QCOMPARE(mate->sfen, QString::fromStdString(positionAfter(problem.sfen, played).to_sfen()));
        QCOMPARE(mate->reply, QStringLiteral("1d1e"));
        QCOMPARE(mate->moves, QStringList{QStringLiteral("3f2f")});

        // 変化の中も局面を送れる。詰みの局面と攻め方の手番の局面では指せない
        replay.seek(17);
        QCOMPARE(replay.currentPly(), 17);
        QVERIFY(!replay.canBranch());
        QCOMPARE(replay.playReply(QStringLiteral("1e1d"), kAmpleMs), Reply::Rejected);
        replay.seek(16);
        QVERIFY(!replay.canBranch());
        QCOMPARE(replay.playReply(QStringLiteral("3f2f"), kAmpleMs), Reply::Rejected);
        QVERIFY(replay.replyMate().has_value());   // 局面を送っても変化の詰み手順は変わらない

        // 元の手順に戻ると、分かれた局面を出す
        replay.leaveVariation();
        QVERIFY(!replay.variation());
        QVERIFY(!replay.replyMate());
        QCOMPARE(replay.moves(), problem.referenceMoves);
        QCOMPARE(replay.currentPly(), 15);
        QCOMPARE(positions.last().at(1).toString(), QStringLiteral("1b1c"));

        // 手順の応手を指すと、探索せずに1手進む。合法でない手・攻め方の駒の手は受け付けない
        QCOMPARE(replay.playReply(QStringLiteral("1d5e"), kAmpleMs), Reply::Rejected);
        QCOMPARE(replay.playReply(QStringLiteral("1c1b"), kAmpleMs), Reply::Rejected);
        QCOMPARE(replay.currentPly(), 15);
        QCOMPARE(replay.playReply(QStringLiteral("1d1c"), kAmpleMs), Reply::Shown);
        QVERIFY(!replay.loading());
        QVERIFY(!replay.variation());
        QCOMPARE(replay.currentPly(), 16);

        // 手順を見るだけでは挑戦・正答を記録しない
        const auto id = TsumeCollection::positionId(problem.sfen);
        QCOMPARE(m_repo->progress(id).attempts, 0);
        QCOMPARE(m_repo->progress(id).solves, 0);
    }

    /// 変化の中の玉方の手番でも別の応手を指せる。分かれた局面で元の手順の応手を指すと、元の手順に戻る
    void repliesInsideVariation()
    {
        const TsumeProblem& problem = problem34();
        TsumeLineReplay replay;
        showSolution(replay, problem.sfen, 13);
        // 14手目 △１四玉 の代わりの △１二玉 は、あと15手で詰む（正解手順は、あと17手）
        QCOMPARE(replay.playReply(QStringLiteral("1c1b"), kAmpleMs), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY(replay.variation() && replay.variation()->mate);
        QCOMPARE(replay.variation()->plies, 15);
        QCOMPARE(replay.totalPlies(), 13 + 1 + 15);
        QVERIFY(TsumeCollection::validMateLine(problem.sfen, replay.moves()));

        // 変化の中で、玉方が応手を選べる局面を探して別の応手を指す
        int ply = 15;
        QString other;
        for (; ply < replay.totalPlies(); ply += 2) {
            other = otherLegalMove(problem.sfen, replay.moves(), ply);
            if (!other.isEmpty()) break;
        }
        QVERIFY2(!other.isEmpty(), "the variation has no position with another reply");
        replay.seek(ply);
        QVERIFY(replay.canBranch());
        QVERIFY(replay.replyMate().has_value());
        QCOMPARE(replay.playReply(other, kAmpleMs), Reply::Checking);
        // 確かめている間は、表示中の手順がまだ前の変化なので、詰み手順を出さない
        QVERIFY(!replay.replyMate());
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY2(replay.variation().has_value(), qPrintable(replay.detail()));
        // 元の手順と分かれた所は変わらず、最後に指した応手だけが替わる
        QCOMPARE(replay.variation()->firstPly, 13);
        QCOMPARE(replay.variation()->replyPly, ply);
        QVERIFY(replay.variation()->mate);
        QCOMPARE(replay.moves().at(13), QStringLiteral("1c1b"));
        QCOMPARE(replay.moves().at(ply), other);
        QCOMPARE(replay.totalPlies(), ply + 1 + replay.variation()->plies);
        QVERIFY(TsumeCollection::validMateLine(problem.sfen, replay.moves()));
        QCOMPARE(replay.currentPly(), ply + 1);
        // 詰み手順は、最後に指した応手の後から（分かれた所の応手の後からではない）
        const auto mate = replay.replyMate();
        QVERIFY(mate.has_value());
        QCOMPARE(mate->reply, other);
        QCOMPARE(mate->moves, replay.moves().mid(ply + 1));
        QCOMPARE(mate->sfen, QString::fromStdString(positionAfter(problem.sfen, replay.moves().mid(0, ply + 1)).to_sfen()));

        // 分かれた局面で元の手順の応手を指すと、元の手順に戻って1手進む
        replay.seek(13);
        QCOMPARE(replay.playReply(problem.referenceMoves.at(13), kAmpleMs), Reply::Shown);
        QVERIFY(!replay.variation());
        QCOMPARE(replay.moves(), problem.referenceMoves);
        QCOMPARE(replay.currentPly(), 14);

        // 分かれる前の局面で別の応手を指すと、分かれた所が手前に移る
        replay.seek(15);
        QCOMPARE(replay.playReply(QStringLiteral("1d1e"), kAmpleMs), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        replay.seek(13);
        QCOMPARE(replay.playReply(QStringLiteral("1c1b"), kAmpleMs), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QCOMPARE(replay.variation()->firstPly, 13);
        replay.leaveVariation();
        QCOMPARE(replay.currentPly(), 13);
        QCOMPARE(replay.moves(), problem.referenceMoves);
    }

    /// 対局で指した手順を出すと、玉方が応手を選んだ最後の局面になり、そこで別の応手を調べられる
    void repliesOnGameLine()
    {
        const TsumeProblem& problem = problem34();
        TsumeLineReplay replay;
        replay.configure(problem.sfen, {}, m_cache.get());
        QSignalSpy positions(&replay, &TsumeLineReplay::positionChanged);

        // 16手目（玉方の △同玉）まで指した対局: 15手目の後の局面を出す
        const QStringList game = problem.referenceMoves.mid(0, 16);
        replay.showGame(game);
        QCOMPARE(replay.base(), Base::Game);
        QVERIFY(replay.available() && !replay.loading());
        QCOMPARE(replay.moves(), game);
        QCOMPARE(replay.currentPly(), 15);
        QCOMPARE(positions.last().at(1).toString(), QStringLiteral("1b1c"));
        QVERIFY(replay.canBranch());
        QCOMPARE(replay.playReply(QStringLiteral("1d1e"), kAmpleMs), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY(replay.variation() && replay.variation()->mate);
        QCOMPARE(replay.variation()->plies, 1);
        QCOMPARE(replay.totalPlies(), 17);
        replay.leaveVariation();
        QCOMPARE(replay.moves(), game);
        QCOMPARE(replay.currentPly(), 15);

        // 詰ませた対局: 詰みの局面には応手が無いので、その前の玉方の手番の局面を出す
        replay.showGame(problem.referenceMoves);
        QCOMPARE(replay.currentPly(), 29);
        QVERIFY(replay.canBranch());
        // 1手だけ指した対局（判定を保留した局面）: その局面で応手を調べられる
        replay.showGame(problem.referenceMoves.mid(0, 1));
        QCOMPARE(replay.currentPly(), 1);
        QVERIFY(replay.canBranch());
        // 対局の手順の末尾で指した応手は、手順に足した変化になる
        const QString second = problem.referenceMoves.at(1);
        QCOMPARE(replay.playReply(second, kAmpleMs), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY(replay.variation() && replay.variation()->mate);
        QCOMPARE(replay.variation()->firstPly, 1);
        QCOMPARE(replay.variation()->plies, 29);
        replay.leaveVariation();
        QCOMPARE(replay.totalPlies(), 1);
        QCOMPARE(replay.currentPly(), 1);

        // 手を指していない対局には、出す手順が無い
        replay.showGame({});
        QVERIFY(!replay.available());
        QVERIFY(!replay.canBranch());
        QVERIFY(!replay.canRetry());

        // 正解手順に替えると、対局の手順は捨てる
        replay.showSolution(2, kAmpleMs);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QCOMPARE(replay.base(), Base::Solution);
        QCOMPARE(replay.moves(), problem.referenceMoves);
        QCOMPARE(replay.currentPly(), 2);
    }

    /// 詰まない応手（不正解の手の後の、詰みを防ぐ応手）は、応手までの手順にして「詰まない」と知らせる
    void replyWithoutMate()
    {
        using State = TsumeGameSession::State;
        // 第3問で １九飛 と打つと詰まない。対局の玉方が指す応手を、その手だけを指した手順の上で調べる
        const TsumeProblem& problem = m_short[2];
        TsumeGameSession session;
        session.setTimeLimit(kAmpleMs);
        QVERIFY(session.start(problem.sfen));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), State::Ready, kAmpleMs);
        QVERIFY(session.moves().isEmpty());
        QVERIFY(session.play(QStringLiteral("R*1i")));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), State::Failed, kAmpleMs);
        const QStringList game = session.moves();
        QCOMPARE(game.size(), 2);
        QCOMPARE(game.first(), QStringLiteral("R*1i"));

        TsumeLineReplay replay;
        replay.configure(problem.sfen, {}, nullptr);
        replay.showGame(game.mid(0, 1));
        QCOMPARE(replay.currentPly(), 1);
        QCOMPARE(replay.playReply(game.at(1), kAmpleMs), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY2(replay.variation().has_value(), qPrintable(replay.detail()));
        QVERIFY(!replay.variation()->mate);
        QCOMPARE(replay.variation()->plies, 0);
        QVERIFY(!replay.replyMate());   // 詰まない応手には、見せる詰み手順が無い
        // 詰まない応手の結果も、表示中の手順から分かる
        const auto noMate = replay.lineResult(1);
        QVERIFY(noMate);
        QCOMPARE(noMate->status, TsumeEvaluation::Status::NoMate);
        QCOMPARE(replay.moves(), game);
        QCOMPARE(replay.currentPly(), 2);
        QVERIFY(!replay.canRetry());

        // 対局の手順の応手は、手順のとおりなので探索しない
        replay.showGame(game);
        QCOMPARE(replay.currentPly(), 1);
        QCOMPARE(replay.playReply(game.at(1), kAmpleMs), Reply::Shown);
        QVERIFY(!replay.variation());
        QCOMPARE(replay.currentPly(), 2);
        // 待ったで戻した手は、対局の手順に入らない
        session.undo();
        QVERIFY(session.moves().isEmpty());
    }

    /// 判定時間内に確かめられなかった応手では、手順を変えずに応手の前の局面へ戻す
    void unresolvedReplyKeepsLine()
    {
        // 第348問の2手目 △１四玉（2e1d）の後は、5秒でも詰みを確かめられない
        const TsumeProblem& problem = m_long.problems[347];
        TsumeLineReplay replay;
        showSolution(replay, problem.sfen, 1);
        QSignalSpy positions(&replay, &TsumeLineReplay::positionChanged);
        const int revision = replay.lineRevision();
        QCOMPARE(replay.playReply(QStringLiteral("2e1d"), 100), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY(!replay.variation());
        QVERIFY(replay.canRetry());
        QVERIFY(replay.detail().contains(QStringLiteral("確認できません")));
        QCOMPARE(replay.moves(), problem.referenceMoves);
        QCOMPARE(replay.lineRevision(), revision);
        QCOMPARE(replay.currentPly(), 1);
        QCOMPARE(positions.last().at(1).toString(), problem.referenceMoves.first());
        QVERIFY(replay.canBranch());

        // やり直しても同じ応手を確かめる。局面を移れば、やり直す応手は無くなる
        replay.retry(100);
        QCOMPARE(replay.pending(), Pending::Reply);
        QCOMPARE(positions.last().at(1).toString(), QStringLiteral("2e1d"));
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY(replay.canRetry());
        replay.seek(2);
        QVERIFY(!replay.canRetry());
        QVERIFY(replay.detail().isEmpty());

        // 確かめられる別の応手（△２六玉。あと5手）は、続けて調べられる
        replay.seek(1);
        QCOMPARE(replay.playReply(QStringLiteral("2e2f"), kAmpleMs), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY(replay.variation() && replay.variation()->mate);
        QCOMPARE(replay.variation()->plies, 5);
    }

    /// 登録した詰将棋エンジンでも同じに調べられる。確認を中止すると手順を変えず、やり直せる
    void externalEngineCancelAndRetry()
    {
        const TsumeProblem& problem = m_short[0];
        const QString engine = QStringLiteral(MOCK_MATE_EXECUTABLE);
        QTemporaryDir data;
        TsumeProgressRepository repo(data.path());
        TsumeEvaluationCache cache(data.path());
        QVERIFY(repo.open() && cache.open());
        // 正解手順は判定済みにして、エンジンは別の応手の確認で初めて起動させる（応答を2秒遅らせる）
        const QString id = TsumeCollection::positionId(problem.sfen);
        cache.cache(id, TsumeAnalysisService::computeEngineKey(engine),
                    {TsumeEvaluation::Status::Mate, 5, problem.referenceMoves, {}});
        qputenv("SHOGI_TEST_MATE_MODE", "slow");

        TsumeLineReplay replay;
        replay.configure(problem.sfen, engine, &cache);
        replay.showSolution(1, 10000);
        QTRY_VERIFY(!replay.loading());
        QVERIFY2(replay.available(), qPrintable(replay.detail()));
        QSignalSpy positions(&replay, &TsumeLineReplay::positionChanged);
        // 2手目 △４五玉 の代わりの △３四玉 は、▲４三龍 までの1手詰
        QCOMPARE(replay.playReply(QStringLiteral("4d3d"), 10000), Reply::Checking);
        QTest::qWait(100);
        QVERIFY(replay.loading());
        replay.cancel();
        QVERIFY(!replay.loading());
        QVERIFY(!replay.variation());
        QVERIFY(replay.canRetry());
        QVERIFY(replay.detail().contains(QStringLiteral("中断")));
        QCOMPARE(replay.currentPly(), 1);
        QCOMPARE(replay.moves(), problem.referenceMoves);
        QCOMPARE(positions.last().at(1).toString(), problem.referenceMoves.first());
        // 中止した後で届く答えは使わない
        const qsizetype shown = positions.size();
        QTest::qWait(2300);
        QCOMPARE(positions.size(), shown);
        QVERIFY(!replay.variation());

        replay.retry(10000);
        QCOMPARE(replay.pending(), Pending::Reply);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), 15000);
        QVERIFY2(replay.variation().has_value(), qPrintable(replay.detail()));
        QVERIFY(replay.variation()->mate);
        QCOMPARE(replay.variation()->plies, 1);
        QCOMPARE(replay.moves().mid(0, 2), (QStringList{QStringLiteral("3c5c+"), QStringLiteral("4d3d")}));
        QCOMPARE(replay.totalPlies(), 3);
        QVERIFY(TsumeCollection::validMateLine(problem.sfen, replay.moves()));
        QCOMPARE(repo.progress(id).attempts, 0);
    }

    /// 玉方が最後に応手を選ぶ局面（choicePly）と、表示中の手順から分かる応手の後の結果（lineResult）
    void choicePlyAndLineResult()
    {
        const TsumeProblem& problem = problem34();
        TsumeLineReplay replay;
        showSolution(replay, problem.sfen, 0);
        QCOMPARE(replay.choicePly(), -1);   // 開始局面は攻め方の手番で、その前の局面も無い
        replay.seek(1);
        QCOMPARE(replay.choicePly(), 1);
        replay.seek(16);
        QCOMPARE(replay.choicePly(), 15);
        replay.seek(31);
        QCOMPARE(replay.choicePly(), 29);   // 詰みの局面には応手が無いので、その前の玉方の手番
        QCOMPARE(replay.positionAt(15),
                 QString::fromStdString(positionAfter(problem.sfen, problem.referenceMoves.mid(0, 15)).to_sfen()));
        QVERIFY(replay.positionAt(32).isEmpty());
        // 正解手順の応手の後は、正解手順の残り
        auto result = replay.lineResult(15);
        QVERIFY(result);
        QCOMPARE(result->status, TsumeEvaluation::Status::Mate);
        QCOMPARE(result->plies, 15);
        QCOMPARE(result->pv, problem.referenceMoves.mid(16));
        QVERIFY(!replay.lineResult(31));
        QVERIFY(!replay.lineResult(-1));

        // 変化の応手の後は判定器の手順、分かれる前の応手の後は正解手順の残り
        replay.seek(15);
        QCOMPARE(replay.playReply(QStringLiteral("1d1e"), kAmpleMs), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QCOMPARE(replay.currentPly(), 16);
        QCOMPARE(replay.choicePly(), 15);
        result = replay.lineResult(15);
        QVERIFY(result);
        QCOMPARE(result->plies, 1);
        QCOMPARE(result->pv, QStringList{QStringLiteral("3f2f")});
        result = replay.lineResult(13);
        QVERIFY(result);
        QCOMPARE(result->plies, 17);
        QCOMPARE(result->pv, problem.referenceMoves.mid(14));

        // 対局の手順の応手の後は、最短の詰みとは限らないので分からない
        replay.showGame(problem.referenceMoves.mid(0, 16));
        QCOMPARE(replay.choicePly(), 15);
        QVERIFY(!replay.lineResult(15));
    }

    /// 一覧で選んだ局面の応手を指す（playReplyAt）。結果の分かっている応手は、確かめずにすぐ変化を出す
    void replyAtChosenPositionAndKnownResult()
    {
        const TsumeProblem& problem = problem34();
        TsumeLineReplay replay;
        showSolution(replay, problem.sfen, 16);
        // 攻め方の手番の局面・合法手でない手は指せず、表示中の局面も変えない
        QCOMPARE(replay.playReplyAt(16, problem.referenceMoves.at(16), kAmpleMs), Reply::Rejected);
        QCOMPARE(replay.playReplyAt(15, QStringLiteral("9i9a"), kAmpleMs), Reply::Rejected);
        QCOMPARE(replay.currentPly(), 16);
        QVERIFY(!replay.canBranch());
        // 表示中の局面より前の、玉方の手番の局面で別の応手を指す
        QCOMPARE(replay.playReplyAt(15, QStringLiteral("1d1e"), kAmpleMs), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY(replay.variation() && replay.variation()->mate);
        QCOMPARE(replay.variation()->replyPly, 15);
        QCOMPARE(replay.currentPly(), 16);
        // 元の手順の応手を選ぶと、元の手順に戻って1手進む
        QCOMPARE(replay.playReplyAt(15, problem.referenceMoves.at(15), kAmpleMs), Reply::Shown);
        QVERIFY(!replay.variation());
        QCOMPARE(replay.currentPly(), 16);

        // 結果の分かっている応手は、確かめずにすぐ変化を出す
        QSignalSpy positions(&replay, &TsumeLineReplay::positionChanged);
        const TsumeEvaluation known{TsumeEvaluation::Status::Mate, 1, {QStringLiteral("3f2f")}, {}};
        QCOMPARE(replay.playReplyAt(15, QStringLiteral("1d1e"), kAmpleMs, known), Reply::Branched);
        QVERIFY(!replay.loading());
        QVERIFY(replay.variation() && replay.variation()->mate);
        QCOMPARE(replay.variation()->plies, 1);
        QCOMPARE(replay.moves(), (problem.referenceMoves.mid(0, 15) + QStringList{QStringLiteral("1d1e"), QStringLiteral("3f2f")}));
        QCOMPARE(replay.currentPly(), 16);
        QCOMPARE(positions.last().at(1).toString(), QStringLiteral("1d1e"));
        QVERIFY(replay.replyMate());
        // 確かめられなかった結果は使わずに確かめる
        replay.leaveVariation();
        const TsumeEvaluation unknown{TsumeEvaluation::Status::Unknown, 0, {}, {}};
        QCOMPARE(replay.playReply(QStringLiteral("1d1e"), kAmpleMs, unknown), Reply::Checking);
        QVERIFY(replay.loading());
        // 判定器に頼んでいる間は指せない
        QCOMPARE(replay.playReplyAt(15, problem.referenceMoves.at(15), kAmpleMs), Reply::Rejected);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QVERIFY(replay.variation() && replay.variation()->mate);
    }

    /// 「応手の一覧」: 玉方の手番の局面の応手をすべて確かめ、長く粘る順に並べる
    void surveyListsRepliesLongestFirst()
    {
        // 5手詰の第36問の1手目 ▲９一飛打 の後: 正解手順の △８二玉 はあと3手。△８三玉 と7通りの合駒（９二）は
        // あと1手で、合駒は取られて攻め方の持ち駒に残る
        const TsumeProblem& problem = m_five[35];
        TsumeLineReplay replay;
        showSolution(replay, problem.sfen, 1);
        const QString position = replay.positionAt(1);
        TsumeReplySurvey survey;
        survey.configure({}, nullptr);
        QSignalSpy changes(&survey, &TsumeReplySurvey::changed);
        survey.survey(position, kAmpleMs, replay.moves().at(1), replay.lineResult(1));
        QCOMPARE(survey.position(), position);
        QVERIFY(survey.checking());
        QCOMPARE(survey.entries().size(), 9);
        QCOMPARE(survey.checkedCount(), 1);   // 正解手順の応手は、手順の結果を使う
        QTRY_VERIFY_WITH_TIMEOUT(!survey.checking(), kAmpleMs);
        QCOMPARE(survey.checkedCount(), 9);
        QVERIFY(changes.size() >= 9);
        const QList<TsumeReplySurvey::Entry> entries = survey.entries();
        using State = TsumeReplySurvey::Entry::State;
        QCOMPARE(entries.first().move, QStringLiteral("9c8b"));
        QCOMPARE(entries.first().state, State::Mate);
        QCOMPARE(entries.first().plies, 3);
        QCOMPARE(entries.first().line, problem.referenceMoves.mid(2));
        QCOMPARE(entries.first().surplus, 0);
        // 同じ手数なら、詰んだときに残る持ち駒の少ない応手（玉の移動）を先に
        QCOMPARE(entries.at(1).move, QStringLiteral("9c8c"));
        QCOMPARE(entries.at(1).surplus, 0);
        for (qsizetype index = 1; index < entries.size(); ++index) {
            const TsumeReplySurvey::Entry& entry = entries.at(index);
            QCOMPARE(entry.state, State::Mate);
            QCOMPARE(entry.plies, 1);
            QVERIFY(TsumeCollection::validMateLine(entry.sfen, entry.line));
            QCOMPARE(entry.sfen, QString::fromStdString(positionAfter(position, {entry.move}).to_sfen()));
            QCOMPARE(entry.mateSfen, QString::fromStdString(positionAfter(entry.sfen, entry.line).to_sfen()));
            if (index >= 2) {
                QVERIFY2(entry.move.contains(QLatin1Char('*')), qPrintable(entry.move));
                QCOMPARE(entry.surplus, 1);
            }
        }
        // 覚えた結果は、盤で指す応手にも使える
        const auto known = survey.result(position, QStringLiteral("P*9b"));
        QVERIFY(known);
        QCOMPARE(known->status, TsumeEvaluation::Status::Mate);
        QCOMPARE(known->plies, 1);
        QVERIFY(!survey.result(position, QStringLiteral("1a1b")));
        QVERIFY(!survey.result(replay.positionAt(3), QStringLiteral("9c8c")));

        // 別の局面へ移ってから戻っても、確かめ直さない
        survey.survey(replay.positionAt(3), kAmpleMs, replay.moves().at(3), replay.lineResult(3));
        QTRY_VERIFY_WITH_TIMEOUT(!survey.checking(), kAmpleMs);
        survey.survey(position, kAmpleMs);
        QVERIFY(!survey.checking());
        QCOMPARE(survey.checkedCount(), 9);
        QCOMPARE(survey.entries().first().move, QStringLiteral("9c8b"));
        // 問題を替えると忘れる。やめた所からは、同じ局面を頼まれたら続ける
        survey.configure({}, nullptr);
        QVERIFY(survey.position().isEmpty());
        QVERIFY(!survey.result(position, QStringLiteral("P*9b")));
        survey.survey(position, kAmpleMs);
        QVERIFY(survey.checking());
        survey.cancel();
        QVERIFY(!survey.checking());
        const int checked = survey.checkedCount();
        QVERIFY(checked < 9);
        survey.survey(position, kAmpleMs);
        QVERIFY(survey.checking());
        QTRY_VERIFY_WITH_TIMEOUT(!survey.checking(), kAmpleMs);
        QCOMPARE(survey.checkedCount(), 9);
    }

    /// 判定時間内に確かめられなかった応手は、前より長い判定時間で頼まれたら確かめ直す
    void surveyRetriesUnknownWithLongerTime()
    {
        // 31手詰の第348問の2手目 △１四玉（2e1d）の後は、短い判定時間では詰みを確かめられない
        const TsumeProblem& problem = m_long.problems[347];
        TsumeLineReplay replay;
        showSolution(replay, problem.sfen, 1);
        const QString position = replay.positionAt(1);
        TsumeReplySurvey survey;
        survey.configure({}, nullptr);
        survey.survey(position, 100, replay.moves().at(1), replay.lineResult(1));
        QTRY_VERIFY_WITH_TIMEOUT(!survey.checking(), kAmpleMs);
        const auto entries = survey.entries();
        const auto unresolved = std::find_if(entries.cbegin(), entries.cend(), [](const TsumeReplySurvey::Entry& entry) {
            return entry.move == QStringLiteral("2e1d");
        });
        QVERIFY(unresolved != entries.cend());
        QCOMPARE(unresolved->state, TsumeReplySurvey::Entry::State::Unknown);
        QCOMPARE(unresolved->triedMs, 100);
        // 確かめられなかった応手は最後に並べ、盤で指したときは確かめ直す（結果を渡さない）
        QCOMPARE(entries.last().state, TsumeReplySurvey::Entry::State::Unknown);
        QVERIFY(!survey.result(position, QStringLiteral("2e1d")));
        survey.survey(position, 100);
        QVERIFY(!survey.checking());
        survey.survey(position, 200);
        QVERIFY(survey.checking());
        survey.cancel();
    }

    /// 表示した変化は、問題を替えるまで覚える（「棋譜をコピー」で変化として書き出す）
    void examinedLinesAreRecorded()
    {
        const TsumeProblem& problem = problem34();
        TsumeLineReplay replay;
        showSolution(replay, problem.sfen, 15);
        QVERIFY(replay.examinedLines().isEmpty());
        // 手順の応手は変化ではない
        QCOMPARE(replay.playReply(problem.referenceMoves.at(15), kAmpleMs), Reply::Shown);
        QVERIFY(replay.examinedLines().isEmpty());
        replay.seek(15);
        QCOMPARE(replay.playReply(QStringLiteral("1d1e"), kAmpleMs), Reply::Checking);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        const QStringList variation = problem.referenceMoves.mid(0, 15) + QStringList{QStringLiteral("1d1e"), QStringLiteral("3f2f")};
        QCOMPARE(replay.examinedLines().size(), 1);
        QCOMPARE(replay.examinedLines().first().moves, variation);
        QCOMPARE(replay.examinedLines().first().variation.replyPly, 15);
        QVERIFY(replay.examinedLines().first().variation.mate);
        QCOMPARE(replay.examinedLines().first().variation.plies, 1);
        // 同じ変化をもう一度表示しても1つ（結果を渡して変化に入っても同じ）
        replay.leaveVariation();
        const TsumeEvaluation known{TsumeEvaluation::Status::Mate, 1, {QStringLiteral("3f2f")}, {}};
        QCOMPARE(replay.playReply(QStringLiteral("1d1e"), kAmpleMs, known), Reply::Branched);
        QCOMPARE(replay.examinedLines().size(), 1);
        // 元の手順に戻っても、別の手順を出し直しても覚えている
        replay.leaveVariation();
        replay.showSolution(0, kAmpleMs);
        QCOMPARE(replay.examinedLines().size(), 1);
        // 問題を替えると忘れる
        replay.configure(problem.sfen, {}, m_cache.get());
        QVERIFY(replay.examinedLines().isEmpty());
    }

    /// 「棋譜をコピー」「棋譜を保存…」の棋譜: 本譜と調べた変化を変化付きの棋譜にし、詰んだ手順は「詰み」で終える。
    /// 本体の「棋譜貼り付け」と同じ読み込み（KifuLoadParser::parseText）で読み戻せる。保存では形式を選べる
    void kifuExportRoundTrip()
    {
        const TsumeProblem& problem = problem34();
        const QStringList base = problem.referenceMoves;
        const QStringList variation = base.mid(0, 15) + QStringList{QStringLiteral("1d1e"), QStringLiteral("3f2f")};
        // 同じ手順を2回渡しても1つの変化にまとめ、コメントは最初に足したときのもの
        const QList<TsumeKifuExport::Line> lines{
            {base, -1, {}},
            {variation, 15, QStringLiteral("この応手の後、あと1手で詰み")},
            {variation, 15, QStringLiteral("2回目のコメント")},
        };
        const QList<KifGameInfoItem> info{{QStringLiteral("表題"), QStringLiteral("詰将棋 第34問（31手詰）")},
                                          {QStringLiteral("先手"), QStringLiteral("攻め方")},
                                          {QStringLiteral("後手"), QStringLiteral("玉方")}};
        const TsumeKifuExport::Record record(problem.sfen, lines, info);
        const QString text = record.lines(KifuFormat::Kif).join(QLatin1Char('\n'));
        QVERIFY2(text.contains(QStringLiteral("表題：詰将棋 第34問（31手詰）")) && text.contains(QStringLiteral("先手：攻め方"))
                     && text.contains(QStringLiteral("後手：玉方")) && text.contains(QStringLiteral("変化：16手"))
                     && text.contains(QStringLiteral("*この応手の後、あと1手で詰み")) && !text.contains(QStringLiteral("2回目")),
                 qPrintable(text));

        const KifuLoadResult loaded = KifuLoadParser::parseText(text);
        QVERIFY2(loaded.success, qPrintable(loaded.error));
        QCOMPARE(loaded.format, KifuFormat::Kif);
        const auto start = Position::fromSfen(loaded.startSfen());
        const auto expected = Position::fromSfen(problem.sfen);
        QVERIFY(start && expected);
        QCOMPARE(start->positionKey(), expected->positionKey());
        QCOMPARE(loaded.record.mainline.usiMoves(), base);
        QVERIFY(loaded.record.mainline.terminal());
        QCOMPARE(loaded.record.mainline.terminal()->terminal, TerminalType::Checkmate);
        QCOMPARE(loaded.record.variations.size(), 1);
        const KifVariation& branch = loaded.record.variations.first();
        QCOMPARE(branch.startPly, 16);
        QCOMPARE(branch.line.usiMoves(), (QStringList{QStringLiteral("1d1e"), QStringLiteral("3f2f")}));
        QCOMPARE(branch.line.entries.first().comment.trimmed(), QStringLiteral("この応手の後、あと1手で詰み"));
        QVERIFY(branch.line.terminal());
        QCOMPARE(branch.line.terminal()->terminal, TerminalType::Checkmate);

        // 変化を書ける KI2 でも、本譜・変化・コメントが読み戻せる
        const KifuLoadResult ki2 = KifuLoadParser::parseText(record.lines(KifuFormat::Ki2).join(QLatin1Char('\n')));
        QVERIFY2(ki2.success, qPrintable(ki2.error));
        QCOMPARE(ki2.format, KifuFormat::Ki2);
        QCOMPARE(ki2.record.mainline.usiMoves(), base);
        QCOMPARE(ki2.record.variations.size(), 1);
        QCOMPARE(ki2.record.variations.first().line.entries.first().comment.trimmed(),
                 QStringLiteral("この応手の後、あと1手で詰み"));
        // 保存の確認に使う「失うもの」: KIF は何も失わず、変化を書けない CSA は変化を失う
        QVERIFY(record.lossIn(KifuFormat::Kif).isEmpty());
        QVERIFY(record.lossIn(KifuFormat::Csa).variations);

        // 詰んでいない手順は「詰み」で終えない
        const KifuLoadResult partial = KifuLoadParser::parseText(
            TsumeKifuExport::Record(problem.sfen, {{base.mid(0, 3), -1, {}}}, {}).lines(KifuFormat::Kif).join(QLatin1Char('\n')));
        QVERIFY2(partial.success, qPrintable(partial.error));
        QCOMPARE(partial.record.mainline.usiMoves(), base.mid(0, 3));
        QVERIFY(!partial.record.mainline.terminal());
    }

    /// 「ヒント」: 分かっている手順の次の手は探さずに使い、無ければ今の局面（攻め方の手番）の詰み手順の1手目を求める
    void hintFindsTheMoveToPlay()
    {
        const TsumeProblem& problem = m_five[35];   // 1手目は駒打ち（▲９一飛打）
        TsumeHint hint;
        hint.request(problem.sfen, QStringLiteral("R*9a"), kAmpleMs);
        QCOMPARE(hint.state(), TsumeHint::State::Shown);
        QCOMPARE(hint.move(), QStringLiteral("R*9a"));

        // 分からなければ判定器（内蔵の判定）で求める。正解手順の攻め方の手は一意なので、正解手順の手になる
        hint.request(problem.sfen, std::nullopt, kAmpleMs);
        QCOMPARE(hint.state(), TsumeHint::State::Searching);
        QTRY_VERIFY_WITH_TIMEOUT(hint.state() != TsumeHint::State::Searching, kAmpleMs);
        QCOMPARE(hint.state(), TsumeHint::State::Shown);
        QCOMPARE(hint.move(), problem.referenceMoves.at(0));
        // 玉方が応じた後の攻め方の手番でも、その局面の詰み手順の1手目
        const QString middle = QString::fromStdString(positionAfter(problem.sfen, problem.referenceMoves.mid(0, 2)).to_sfen());
        hint.request(middle, std::nullopt, kAmpleMs);
        QTRY_VERIFY_WITH_TIMEOUT(hint.state() != TsumeHint::State::Searching, kAmpleMs);
        QCOMPARE(hint.move(), problem.referenceMoves.at(2));

        // やめた後に届く答えは使わない
        hint.request(m_long.problems[347].sfen, std::nullopt, kAmpleMs);
        hint.clear();
        QCOMPARE(hint.state(), TsumeHint::State::Idle);
        QSignalSpy changed(&hint, &TsumeHint::changed);
        QTest::qWait(300);
        QVERIFY(changed.isEmpty());

        // 詰まない局面では見つけられない
        hint.request(QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1"), std::nullopt, kAmpleMs);
        QTRY_VERIFY_WITH_TIMEOUT(hint.state() != TsumeHint::State::Searching, kAmpleMs);
        QCOMPARE(hint.state(), TsumeHint::State::Failed);
        QVERIFY(!hint.detail().isEmpty());
    }

    /// 正解手順の上では、対局（TsumeGameSession）が攻め方の次の手を知っている（ヒントは探さずに使う）
    void sessionKnowsNextMoveOnSolutionLine()
    {
        const TsumeProblem& problem = problem34();
        TsumeGameSession session;
        session.configureEngine({}, m_cache.get(), m_repo.get());
        session.setTimeLimit(kAmpleMs);
        QVERIFY(session.start(problem.sfen));
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), TsumeGameSession::State::Ready, kAmpleMs);
        QCOMPARE(session.knownNextMove().value_or(QString()), problem.referenceMoves.at(0));
        QVERIFY(session.play(problem.referenceMoves.at(0)));
        QVERIFY(!session.knownNextMove());   // 玉方の応手を待っている
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), TsumeGameSession::State::Ready, kAmpleMs);
        QCOMPARE(session.moves().size(), 2);
        QCOMPARE(session.knownNextMove().value_or(QString()), problem.referenceMoves.at(2));
        // 手順を戻しても、手順の上なら同じ
        session.undo();
        QTRY_COMPARE_WITH_TIMEOUT(session.state(), TsumeGameSession::State::Ready, kAmpleMs);
        QCOMPARE(session.knownNextMove().value_or(QString()), problem.referenceMoves.at(0));
    }

    /// 王手がかかっていない手詰まり局面を詰み（Checkmate）として出力しない
    void kifuExportDoesNotMarkStalemateAsCheckmate()
    {
        // 後手玉9a、先手銀8a（9aに利かない）、先手金7b（8a・8bに利く）、先手金8c→9c（8b・9bに利く）。
        // 8c9c の後、後手玉9aには王手がかかっておらず、かつ合法手が0（手詰まり）になる。
        const QString stalemateStart = QStringLiteral("kS7/2G6/1G7/9/9/9/9/9/9 b - 1");
        const TsumeKifuExport::Record record(stalemateStart, {{{QStringLiteral("8c9c")}, -1, {}}}, {});
        const KifuLoadResult loaded = KifuLoadParser::parseText(record.lines(KifuFormat::Kif).join(QLatin1Char('\n')));
        QVERIFY2(loaded.success, qPrintable(loaded.error));
        QCOMPARE(loaded.record.mainline.usiMoves(), (QStringList{QStringLiteral("8c9c")}));
        QVERIFY(!loaded.record.mainline.terminal());
    }

    /// 応手調査中に判定時間を延ばした場合、短い時間でタイムアウトした応手が延ばした時間で再試行される
    void replySurveyRetriesAfterExtendingTimeoutInFlight()
    {
        // 31手詰第348問（重い局面）で極短時間（1ms）の調査開始直後に時間延長し、
        // 短い時間での失敗に長い triedMs が誤記録されないことを確認する
        const TsumeProblem& heavy = m_long.problems[347];
        const QString afterFirst = QString::fromStdString(
            positionAfter(heavy.sfen, heavy.referenceMoves.mid(0, 1)).to_sfen());
        TsumeReplySurvey survey;
        survey.configure({}, nullptr);
        survey.survey(afterFirst, 1);
        QVERIFY(survey.checking());
        // 調査進行中に判定時間を延長
        survey.survey(afterFirst, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(!survey.checking(), 20000);
        // 延長後の 5000ms で再試行されているため、少なくとも正解応手は Unknown のまま放置されない
        const auto entries = survey.entries();
        QVERIFY(!entries.isEmpty());
        for (const auto& entry : entries) {
            if (entry.state == TsumeReplySurvey::Entry::State::Unknown) {
                QCOMPARE(entry.triedMs, 5000);
            }
        }
    }

    /// 問題を替えた後に届く答えは、新しい問題の手順に使わない
    void staleReplyIsIgnoredAfterProblemChange()
    {
        const TsumeProblem& heavy = m_long.problems[347];
        TsumeLineReplay replay;
        showSolution(replay, heavy.sfen, 1);
        QCOMPARE(replay.playReply(QStringLiteral("2e1d"), 2000), Reply::Checking);
        QVERIFY(replay.loading());
        replay.configure(m_short[0].sfen, {}, nullptr);
        QVERIFY(!replay.loading());
        QVERIFY(!replay.available());
        QSignalSpy positions(&replay, &TsumeLineReplay::positionChanged);
        QTest::qWait(300);
        QVERIFY(positions.isEmpty());
        replay.showSolution(0, kAmpleMs);
        QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
        QCOMPARE(replay.totalPlies(), 5);
        QVERIFY(!replay.variation());
    }

    /// Phase 4: configureEngine の Thinking 中断、外部応手の PV 引継、不正 known のフォールバック、
    /// Base 別 examinedLines 分離、TsumeKifuExport のムーブと空プレフィックスへのコメント補完を検証する
    void phase4SessionReplayAndExportInvariants()
    {
        // 1. configureEngine() during Thinking transitions cleanly to Paused instead of hanging
        {
            qputenv("SHOGI_TEST_MATE_MODE", "slow");
            TsumeGameSession session;
            session.configureEngine(QStringLiteral(MOCK_MATE_EXECUTABLE));
            session.setTimeLimit(5000);
            QVERIFY(session.start(m_short[0].sfen));
            QCOMPARE(session.state(), TsumeGameSession::State::Thinking);
            QTest::qWait(50);
            qunsetenv("SHOGI_TEST_MATE_MODE");
            session.configureEngine(QStringLiteral(MOCK_MATE_EXECUTABLE));
            QCOMPARE(session.state(), TsumeGameSession::State::Paused);
            session.retry();
            QTRY_COMPARE_WITH_TIMEOUT(session.state(), TsumeGameSession::State::Ready, 10000);
            QCOMPARE(session.remainingPlies(), 5);
        }

        // 2. External defense carries PV over into knownNextMove() even after deviating from initial line
        {
            const TsumeProblem& altProblem = m_short[1];
            TsumeGameSession session;
            session.configureEngine(QStringLiteral(MOCK_MATE_EXECUTABLE));
            session.setTimeLimit(10000);
            QVERIFY(session.start(altProblem.sfen));
            QTRY_COMPARE_WITH_TIMEOUT(session.state(), TsumeGameSession::State::Ready, 15000);
            const QString firstKnown = session.knownNextMove().value_or(QString());
            const QString altMove = (firstKnown == QStringLiteral("R*9g"))
                ? QStringLiteral("G*9g") : QStringLiteral("R*9g");
            QVERIFY(session.play(altMove));
            QTRY_COMPARE_WITH_TIMEOUT(session.state(), TsumeGameSession::State::Ready, 15000);
            QCOMPARE(session.remainingPlies(), 3);
            QVERIFY(session.knownNextMove().has_value());
            // undo() restores the previous knownLine as well
            session.undo();
            QCOMPARE(session.state(), TsumeGameSession::State::Ready);
            QCOMPARE(session.knownNextMove().value_or(QString()), firstKnown);
        }

        // 3. Invalid known evaluation does not falsely return Branched, and examinedLines are separated by Base
        {
            const TsumeProblem& problem = problem34();
            TsumeLineReplay replay;
            showSolution(replay, problem.sfen, 15);
            const TsumeEvaluation bogus{TsumeEvaluation::Status::Mate, 1, {QStringLiteral("9i9a")}, {}};
            QCOMPARE(replay.playReplyAt(15, QStringLiteral("1d1e"), kAmpleMs, bogus), Reply::Checking);
            QTRY_VERIFY_WITH_TIMEOUT(!replay.loading(), kAmpleMs);
            QCOMPARE(replay.examinedLines().size(), 1);
            // Switching to Game base keeps Game's examinedLines separate from Solution's
            replay.showGame(problem.referenceMoves.mid(0, 16));
            QCOMPARE(replay.base(), Base::Game);
            QVERIFY(replay.examinedLines().isEmpty());
            replay.showSolution(15, kAmpleMs);
            QCOMPARE(replay.base(), Base::Solution);
            QCOMPARE(replay.examinedLines().size(), 1);
        }

        // 4. TsumeKifuExport::Record is movable and populates empty shared-prefix comments
        {
            const TsumeProblem& problem = problem34();
            const QStringList base = problem.referenceMoves;
            const QList<TsumeKifuExport::Line> lines{
                {base, -1, {}},
                {base.mid(0, 5), 2, QStringLiteral("共有手順への補完コメント")},
            };
            TsumeKifuExport::Record original(problem.sfen, lines, {});
            TsumeKifuExport::Record moved(std::move(original));
            const QString text = moved.lines(KifuFormat::Kif).join(QLatin1Char('\n'));
            QVERIFY2(text.contains(QStringLiteral("*共有手順への補完コメント")), qPrintable(text));
        }
    }
};

QTEST_GUILESS_MAIN(TestTsumeLineReplay)
#include "tst_tsume_line_replay.moc"
