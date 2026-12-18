/// @file tst_joseki_book.cpp
/// @brief 定跡のデータ（JosekiBook）とファイルの読み書き、定跡ウィンドウの表記のテスト

#include <QtTest>
#include <QtEndian>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QProcess>
#include <QProcessEnvironment>
#include "sfenutils.h"
#ifdef Q_OS_UNIX
#include <csignal>
#include <sys/resource.h>
#endif

#include "aperybookcodec.h"
#include "josekibookfile.h"
#include "josekibookio.h"
#include "josekibookview.h"
#include "josekibookregistry.h"
#include "josekilines.h"
#include "josekimovepicker.h"
#include "packedsfen.h"
#include "sbkmove.h"
#include "shogiguibookcodec.h"
#include "shogiposition.h"
#include "josekibooksession.h"
#include "josekitablemodel.h"
#include "josekitypes.h"
#include "plaintooltip.h"
#include "yaneuraoubinbookcodec.h"
#include "yaneuraoubookcodec.h"

class TestJosekiBook : public QObject
{
    Q_OBJECT

private:
    static JosekiMove makeMove(const QString &usi, int value = 0, int depth = 0,
                               int freq = 1, const QString &comment = {})
    {
        JosekiMove m;
        m.move = usi;
        m.nextMove = std::nullopt;
        m.value = value;
        m.depth = depth;
        m.frequency = freq;
        m.comment = comment;
        return m;
    }

    static const QString kHirateSfen;
    static const QString kHirateSfenWithPly;

private slots:
    // --- CRUD ---
    void initialState_isEmpty();
    void addMove_addsToPosition();
    void addMove_multipleMovesToSamePosition();
    void updateMove_changesValues();
    void removeMove_removesMatching();
    void removeMove_removesPositionWhenEmpty();
    void removeMove_byUsi();
    void clear_resetsAll();
    void find_nullForUnknown();
    void movesAt_returnsEmptyForUnknown();
    void leadingMove_ordersLikeYaneuraOu();
    void reorder_moveToAndSort();
    void session_registerEnginePv();
    void session_valueOfScore();

    // --- File I/O ---
    void saveAndLoad_roundTrip();
    void load_invalidPath_failsGracefully();
    void save_writesExpectedFormat();
    void saveAndLoad_emptyBook();
    void failedSave_preservesOriginal();
    void saveFailureChild();
    void session_rejectsEditsWhileBusyOrWaiting();
    void japaneseMove_usesPositionTurn();
    void japaneseMove_noneReply();
    void tableModel_showsFrequencyRatio();
    void tableModel_showsDerivedReplyInGray();
    void tableModel_consistentDuringRowRemoveAndInsert();
    void session_newBookIgnoredWhileBusyAndDestructorWaits();
    void comments_freelistReclaimsSlots();
    void nonUsiTokens_exceedOld16BitLimit();
    void codec_respectsCancelFlag();

    // --- YBB (.ybb) / PackedSfen / Move16 ---
    void packedSfen_matchesYaneuraOuGoldenVectors();
    void packedSfen_rejectsInvalidInputs();
    void move16_roundTripAndRejectsInvalid();
    void ybb_saveAndLoad_roundTrip();
    void ybb_loadsWithoutDepthFlagAndAutoDetectsFormat();
    void ybb_rejectsCorruptFilesAndOutOfRangeValues();
    void bookFileHelpers_supportDbYbbAndSbk();

    // --- SBK (.sbk / ShogiGUI) ---
    void sbkMove_encodeDecodeAndBitLayout();
    void sbk_saveAndLoad_roundTripAndGraphStructures();
    void sbk_loadsShogiGuiAndShogiHomeWireVariants();
    void sbk_rejectsCorruptFilesAndRespectsCancel();

    // --- On-The-Fly Read-Only & Apery (.bin / .ybb / .db) ---
    void apery_zobristHashMatchesGoldenVectors();
    void apery_onTheFlyLoadSearchPickAndExpand();
    void ybb_onTheFlyMatchesInMemoryAndRespectsThreshold();
    void db_onTheFlyMatchesInMemoryAndHandlesMultiPlyAndUnsorted();

    // --- Merge ---
    void addPlayedMove_newEntry_addsWithFrequency1();
    void addPlayedMove_existing_incrementsFrequency();
    void putMove_keepsFirstRegisteredSfen();
    void putMove_replacesInPlace();
    void load_keepsRegistrationsPerPly();
    void load_mergesManyRepeatedLines();
    void mergeFrom_combinesBooks();
    void session_startMergeBook();
    void load_duplicateMoveAndLegacyHands();
    void packedMoves_keepEveryNotation();
    void comments_updateAndRemove();

    // --- 局面のキー・表記・重複（JosekiBookSession・JosekiTableModel） ---
    void normalizeSfen_removesPlyNumber();
    void normalizeSfen_alreadyNormalized();
    void usiMoveToJapanese_promotedPiecesUseRecordNames();
    void hasDuplicateMove_true();
    void hasDuplicateMove_false();

    // --- セキュリティ回帰テスト（監査 2026-12-10） ---
    void securityRegressions_limitsDeadSquaresSymlinkAndIntMin();

    // --- 元に戻す（Undo）・単独所有（CoW 退化防止）・.db UTF-8 境界・フィルタ ---
    void session_undoRestoresEditsDeletesAndCleanState();
    void session_undoPastSavedDepthInvalidatesCleanPointAndGroupDefersSignals();
    void session_editingKeepsBookDetachedWithoutFullCopy();
    void db_onTheFlyMultibyteCommentMatchesInMemoryWithoutReplacementChar();
    void josekiBookFile_filtersAndSuffixesFollowRegistry();

    // --- .ybb 1局面指し手数上限統一・上限超過エラー翻訳（H11） ---
    void ybb_saveEnforcesPerPositionMoveLimit();
    void limitExceededErrors_useLocalizedMessages();
};

const QString TestJosekiBook::kHirateSfen =
    QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b -");

const QString TestJosekiBook::kHirateSfenWithPly =
    QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1");

// =============================================================
// CRUD テスト
// =============================================================

void TestJosekiBook::initialState_isEmpty()
{
    JosekiBook repo;
    QVERIFY(repo.isEmpty());
    QCOMPARE(repo.positionCount(), 0);
}

void TestJosekiBook::addMove_addsToPosition()
{
    JosekiBook repo;
    JosekiMove m = makeMove(QStringLiteral("7g7f"), 30, 10, 5);

    repo.putMove(kHirateSfen, m);

    QVERIFY(!repo.isEmpty());
    QCOMPARE(repo.positionCount(), 1);
    QVERIFY(repo.contains(kHirateSfen));

    const QList<JosekiMove> &moves = repo.movesAt(kHirateSfen);
    QCOMPARE(moves.size(), 1);
    QCOMPARE(moves[0].move, QStringLiteral("7g7f"));
    QCOMPARE(moves[0].value, 30);
    QCOMPARE(moves[0].depth, 10);
    QCOMPARE(moves[0].frequency, 5);
}

void TestJosekiBook::addMove_multipleMovesToSamePosition()
{
    JosekiBook repo;
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f")));
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("2g2f")));
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("5g5f")));

    QCOMPARE(repo.positionCount(), 1);

    const QList<JosekiMove> &moves = repo.movesAt(kHirateSfen);
    QCOMPARE(moves.size(), 3);
    QCOMPARE(moves[0].move, QStringLiteral("7g7f"));
    QCOMPARE(moves[1].move, QStringLiteral("2g2f"));
    QCOMPARE(moves[2].move, QStringLiteral("5g5f"));
}

void TestJosekiBook::updateMove_changesValues()
{
    JosekiBook repo;
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 10, 5, 1, QStringLiteral("old")));

    QVERIFY(repo.updateMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 100, 20, 50, QStringLiteral("new comment"))));

    const QList<JosekiMove> &moves = repo.movesAt(kHirateSfen);
    QCOMPARE(moves.size(), 1);
    QCOMPARE(moves[0].value, 100);
    QCOMPARE(moves[0].depth, 20);
    QCOMPARE(moves[0].frequency, 50);
    QCOMPARE(moves[0].comment, QStringLiteral("new comment"));
}

void TestJosekiBook::removeMove_removesMatching()
{
    JosekiBook repo;
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f")));
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("2g2f")));
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("5g5f")));

    QVERIFY(repo.removeMove(kHirateSfen, QStringLiteral("2g2f")));

    const QList<JosekiMove> &moves = repo.movesAt(kHirateSfen);
    QCOMPARE(moves.size(), 2);
    QCOMPARE(moves[0].move, QStringLiteral("7g7f"));
    QCOMPARE(moves[1].move, QStringLiteral("5g5f"));
}

void TestJosekiBook::removeMove_removesPositionWhenEmpty()
{
    JosekiBook repo;
    repo.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f")));

    QVERIFY(repo.removeMove(kHirateSfen, QStringLiteral("7g7f")));

    // 最後の定跡手を消すと局面（登録したときの SFEN も）も消える
    QVERIFY(!repo.contains(kHirateSfen));
    QVERIFY(repo.isEmpty());
    QVERIFY(!repo.removeMove(kHirateSfen, QStringLiteral("7g7f")));
}

void TestJosekiBook::removeMove_byUsi()
{
    JosekiBook repo;
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f")));
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("2g2f")));

    QVERIFY(repo.removeMove(kHirateSfen, QStringLiteral("7g7f")));

    const QList<JosekiMove> &moves = repo.movesAt(kHirateSfen);
    QCOMPARE(moves.size(), 1);
    QCOMPARE(moves[0].move, QStringLiteral("2g2f"));
}

void TestJosekiBook::clear_resetsAll()
{
    JosekiBook repo;
    repo.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f")));
    repo.addPlayedMove(kHirateSfenWithPly, QStringLiteral("2g2f"));

    repo.clear();

    QVERIFY(repo.isEmpty());
    QCOMPARE(repo.positionCount(), 0);
    QVERIFY(!repo.contains(kHirateSfen));
}

void TestJosekiBook::find_nullForUnknown()
{
    JosekiBook repo;
    QVERIFY(!repo.contains(QStringLiteral("unknown/sfen b -")));
}

void TestJosekiBook::movesAt_returnsEmptyForUnknown()
{
    JosekiBook repo;
    const QList<JosekiMove> &moves = repo.movesAt(QStringLiteral("unknown/sfen b -"));
    QVERIFY(moves.isEmpty());
}

/// 定跡手の並べ替え: 位置を移す・出現頻度や評価値の順に並べる（同じなら元の順）。並びが変わらなければ false
void TestJosekiBook::reorder_moveToAndSort()
{
    JosekiBook book;
    const auto order = [&book](const QString &sfen) {
        QStringList moves;
        const QList<JosekiMove> found = book.movesAt(sfen);
        for (const JosekiMove &move : found) moves << move.move;
        return moves;
    };
    book.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 10, 0, 5));
    book.putMove(kHirateSfen, makeMove(QStringLiteral("2g2f"), 30, 0, 9));
    book.putMove(kHirateSfen, makeMove(QStringLiteral("5g5f"), 30, 0, 1));
    book.putMove(kHirateSfen, makeMove(QStringLiteral("6g6f"), -5, 0, 9));

    QVERIFY(book.moveTo(kHirateSfen, QStringLiteral("5g5f"), 0));
    QCOMPARE(order(kHirateSfen), (QStringList{"5g5f", "7g7f", "2g2f", "6g6f"}));
    QVERIFY(!book.moveTo(kHirateSfen, QStringLiteral("5g5f"), -3));  // 先頭より前は先頭
    QVERIFY(book.moveTo(kHirateSfen, QStringLiteral("7g7f"), 99));   // 末尾より後は末尾
    QCOMPARE(order(kHirateSfen), (QStringList{"5g5f", "2g2f", "6g6f", "7g7f"}));
    QVERIFY(!book.moveTo(kHirateSfen, QStringLiteral("8h2b+"), 0));

    // 出現頻度の順（同じなら評価値の高い順）
    QVERIFY(book.sortMoves(kHirateSfen, JosekiBook::SortKey::Frequency));
    QCOMPARE(order(kHirateSfen), (QStringList{"2g2f", "6g6f", "7g7f", "5g5f"}));
    QVERIFY(!book.sortMoves(kHirateSfen, JosekiBook::SortKey::Frequency));
    // 評価値の順（同じなら出現頻度の高い順）
    QVERIFY(book.sortMoves(kHirateSfen, JosekiBook::SortKey::Value));
    QCOMPARE(order(kHirateSfen), (QStringList{"2g2f", "5g5f", "7g7f", "6g6f"}));
    QVERIFY(!book.sortMoves(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b -"), JosekiBook::SortKey::Value));

    // 手数違いの登録は、引いた登録だけを並べ替える
    const QString at21 = kHirateSfen + QStringLiteral(" 21");
    const QString after = Position::sfenAfter(kHirateSfenWithPly, QStringLiteral("7g7f"));
    book.putMove(after, makeMove(QStringLiteral("3c3d"), 0, 0, 1));
    book.putMove(after, makeMove(QStringLiteral("8c8d"), 0, 0, 2));
    QVERIFY(book.sortMoves(after, JosekiBook::SortKey::Frequency));
    QCOMPARE(order(after), (QStringList{"8c8d", "3c3d"}));
    QCOMPARE(order(at21), (QStringList{"2g2f", "5g5f", "7g7f", "6g6f"}));
}

/// エンジンの読み筋の登録: 新しい手は出現頻度1、登録済みの手は評価値・深さ・予想応手だけを書き換える
void TestJosekiBook::session_registerEnginePv()
{
    using Result = JosekiBookSession::EngineRegistration;
    JosekiBookSession session;
    const QString sfen = kHirateSfen + QStringLiteral(" 1");
    QCOMPARE(session.registerEnginePv(sfen, {}, UsiScore::cp(10), 5), Result::Invalid);
    QVERIFY(!session.isModified());

    QCOMPARE(session.registerEnginePv(sfen, {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f")},
                                      UsiScore::cp(45), 20),
             Result::Added);
    JosekiMove added = session.movesAt(sfen).constFirst();
    QCOMPARE(added.move, QStringLiteral("7g7f"));
    QCOMPARE(added.nextMove.value_or(QString()), QStringLiteral("3c3d"));
    QCOMPARE(added.value, 45);
    QCOMPARE(added.depth, 20);
    QCOMPARE(added.frequency, 1);
    QVERIFY(session.isModified());

    // 出現頻度とコメントは残し、評価値・深さ・予想応手を書き換える
    added.frequency = 7;
    added.comment = QStringLiteral("角道を開ける");
    QVERIFY(session.updateMove(sfen, added));
    QCOMPARE(session.registerEnginePv(sfen, {QStringLiteral("7g7f"), QStringLiteral("8c8d")}, UsiScore::cp(-12), -1),
             Result::Updated);
    JosekiMove updated = session.movesAt(sfen).constFirst();
    QCOMPARE(updated.nextMove.value_or(QString()), QStringLiteral("8c8d"));
    QCOMPARE(updated.value, -12);
    QCOMPARE(updated.depth, 0);
    QCOMPARE(updated.frequency, 7);
    QCOMPARE(updated.comment, QStringLiteral("角道を開ける"));

    // 読み筋が1手だけなら、登録済みの予想応手は残す。新しい手は「なし」
    QCOMPARE(session.registerEnginePv(sfen, {QStringLiteral("7g7f")}, UsiScore::cp(3), 9), Result::Updated);
    QCOMPARE(session.movesAt(sfen).constFirst().nextMove.value_or(QString()), QStringLiteral("8c8d"));
    QCOMPARE(session.registerEnginePv(sfen, {QStringLiteral("2g2f")}, UsiScore::cp(3), 9), Result::Added);
    QVERIFY(!session.movesAt(sfen).constLast().nextMove);
}

/// 定跡の評価値: 詰みはやねうら王と同じく ±(32000 − 手数)
void TestJosekiBook::session_valueOfScore()
{
    QCOMPARE(JosekiBookSession::valueOf(UsiScore::cp(-345)), -345);
    QCOMPARE(JosekiBookSession::valueOf(UsiScore{}), 0);
    QCOMPARE(JosekiBookSession::valueOf(UsiScore::mate(5)), 31995);
    QCOMPARE(JosekiBookSession::valueOf(UsiScore::mate(-4)), -31996);
    QCOMPARE(JosekiBookSession::valueOf(UsiScore::mate(0)), -32000);
    UsiScore winning;
    winning.kind = UsiScore::Kind::Mate;
    winning.mateWin = true;
    QCOMPARE(JosekiBookSession::valueOf(winning), 32000);
}

/// 予想応手が "none" のときにやねうら王が先読みに使う手は、出現頻度、次に評価値の高い手。
/// それも同じならファイルで先の手で、深さは見ない（やねうら王 9.10 で確かめた並び）
void TestJosekiBook::leadingMove_ordersLikeYaneuraOu()
{
    JosekiBook book;
    QVERIFY(book.leadingMove(kHirateSfen).isEmpty());

    // 出現頻度は評価値・ファイルの順より先に比べる
    book.putMove(kHirateSfen, makeMove(QStringLiteral("8h2b+"), 100, 32, 1));
    book.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 0, 32, 5));
    QCOMPARE(book.leadingMove(kHirateSfen), QStringLiteral("7g7f"));

    // 出現頻度が同じなら評価値の高い手
    book.putMove(kHirateSfen, makeMove(QStringLiteral("2g2f"), 50, 32, 5));
    QCOMPARE(book.leadingMove(kHirateSfen), QStringLiteral("2g2f"));

    // 出現頻度・評価値が同じならファイルで先の手（深さは見ない）
    book.putMove(kHirateSfen, makeMove(QStringLiteral("2g2f"), 0, 0, 5));
    book.putMove(kHirateSfen, makeMove(QStringLiteral("5g5f"), 0, 99, 5));
    QCOMPARE(book.leadingMove(kHirateSfen), QStringLiteral("7g7f"));

    // 手数は区別しない
    QCOMPARE(book.leadingMove(kHirateSfen + QStringLiteral(" 9")), QStringLiteral("7g7f"));
}

// =============================================================
// ファイル I/O テスト
// =============================================================

void TestJosekiBook::saveAndLoad_roundTrip()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString filePath = tmpDir.path() + QStringLiteral("/test_joseki.db");

    // 保存用データを準備
    JosekiBook repoSave;
    repoSave.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 30, 10, 100, QStringLiteral("角道")));
    repoSave.putMove(kHirateSfen, makeMove(QStringLiteral("2g2f"), -10, 8, 50));

    // 別の局面も追加
    const QString secondSfen = QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w -");
    repoSave.putMove(secondSfen, makeMove(QStringLiteral("3c3d"), 0, 5, 20));

    // 保存
    const JosekiSaveResult saved = JosekiBookFile::save(filePath, repoSave);
    QVERIFY(saved.success);
    QVERIFY(saved.errorMessage.isEmpty());

    // 読み込み
    const JosekiLoadResult loaded = JosekiBookFile::load(filePath);
    QVERIFY(loaded.success);
    const JosekiBook &repoLoad = loaded.book;
    QCOMPARE(repoLoad.registeredSfen(kHirateSfen), kHirateSfen + QStringLiteral(" 1"));

    // 検証
    QCOMPARE(repoLoad.positionCount(), 2);
    QVERIFY(repoLoad.contains(kHirateSfen));
    QVERIFY(repoLoad.contains(secondSfen));

    const QList<JosekiMove> &hirateMoves = repoLoad.movesAt(kHirateSfen);
    QCOMPARE(hirateMoves.size(), 2);
    QCOMPARE(hirateMoves[0].move, QStringLiteral("7g7f"));
    QCOMPARE(hirateMoves[0].value, 30);
    QCOMPARE(hirateMoves[0].depth, 10);
    QCOMPARE(hirateMoves[0].frequency, 100);
    QCOMPARE(hirateMoves[0].comment, QStringLiteral("角道"));
    QCOMPARE(hirateMoves[1].move, QStringLiteral("2g2f"));
    QCOMPARE(hirateMoves[1].value, -10);
    QCOMPARE(hirateMoves[1].frequency, 50);

    const QList<JosekiMove> &secondMoves = repoLoad.movesAt(secondSfen);
    QCOMPARE(secondMoves.size(), 1);
    QCOMPARE(secondMoves[0].move, QStringLiteral("3c3d"));
}

void TestJosekiBook::load_invalidPath_failsGracefully()
{
    JosekiLoadResult result = JosekiBookFile::load(QStringLiteral("/nonexistent/path/joseki.db"));
    QVERIFY(!result.success);
    QVERIFY(!result.errorMessage.isEmpty());
}

void TestJosekiBook::save_writesExpectedFormat()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString filePath = tmpDir.path() + QStringLiteral("/format_test.db");

    JosekiBook book;
    book.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 30, 10, 100));

    JosekiSaveResult result = JosekiBookFile::save(filePath, book);
    QVERIFY(result.success);
    QCOMPARE(result.savedCount, 1);

    // ファイル内容を検証
    QFile file(filePath);
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString content = file.readAll();
    file.close();

    // ヘッダー確認
    QVERIFY(content.startsWith(QStringLiteral("#YANEURAOU-DB2016")));
    // SFEN行確認
    QVERIFY(content.contains(QStringLiteral("sfen ") + kHirateSfenWithPly));
    // 指し手行確認
    QVERIFY(content.contains(QStringLiteral("7g7f none 30 10 100")));
}

// =============================================================
// マージ操作テスト
// =============================================================

void TestJosekiBook::addPlayedMove_newEntry_addsWithFrequency1()
{
    JosekiBook repo;

    QVERIFY(repo.addPlayedMove(kHirateSfenWithPly, QStringLiteral("7g7f")));

    QVERIFY(repo.contains(kHirateSfen));
    const QList<JosekiMove> &moves = repo.movesAt(kHirateSfen);
    QCOMPARE(moves.size(), 1);
    QCOMPARE(moves[0].move, QStringLiteral("7g7f"));
    QCOMPARE(moves[0].frequency, 1);
    QVERIFY(!moves[0].nextMove);

    // 局面は登録したときの手数付きの SFEN で覚える
    QCOMPARE(repo.registeredSfen(kHirateSfen), kHirateSfenWithPly);
}

void TestJosekiBook::addPlayedMove_existing_incrementsFrequency()
{
    JosekiBook repo;
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 30, 10, 5));

    QVERIFY(!repo.addPlayedMove(kHirateSfenWithPly, QStringLiteral("7g7f")));

    const QList<JosekiMove> &moves = repo.movesAt(kHirateSfen);
    QCOMPARE(moves.size(), 1);
    QCOMPARE(moves[0].frequency, 6);  // 5 + 1
}

void TestJosekiBook::putMove_keepsFirstRegisteredSfen()
{
    JosekiBook repo;
    const QString ply1 = kHirateSfenWithPly;
    const QString ply2 = kHirateSfen + QStringLiteral(" 99");

    repo.putMove(ply1, makeMove(QStringLiteral("7g7f")));
    repo.putMove(ply2, makeMove(QStringLiteral("2g2f")));  // 手数は区別せず、最初の登録に足す

    QCOMPARE(repo.registeredSfen(ply2), ply1);
    QCOMPARE(repo.registeredPlies(kHirateSfen), QList<int>{1});
    QCOMPARE(repo.movesAt(ply2).size(), 2);
}

/// 既にある指し手を足し直すと、その場で置き換える（表の順を変えない）
void TestJosekiBook::putMove_replacesInPlace()
{
    JosekiBook repo;
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 10));
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("2g2f"), 20));
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 30));

    const QList<JosekiMove> moves = repo.movesAt(kHirateSfen);
    QCOMPARE(moves.size(), 2);
    QCOMPARE(moves[0].move, QStringLiteral("7g7f"));
    QCOMPARE(moves[0].value, 30);
    QCOMPARE(moves[1].move, QStringLiteral("2g2f"));
}

/// 同じ局面を手数違いで別々に登録したファイルは、手数ごとの登録のまま読み、保存しても残す
/// （やねうら王は既定では手数まで一致する登録だけを使うので、まとめると使えない局面が出る）
namespace {
/// 足す定跡: ▲７六歩の後の局面（△３四歩・読めない予想応手の△８四歩）、初期局面（▲７六歩・▲２六歩）、
/// 今の定跡に無い局面（▲２六歩の後。21手目と23手目に別々の登録）
QByteArray incomingBookText(const QString &hirate)
{
    const QString after76 = Position::sfenAfter(hirate + QStringLiteral(" 1"), QStringLiteral("7g7f"));
    const QString after26 = Position::sfenAfter(hirate + QStringLiteral(" 1"), QStringLiteral("2g2f"));
    const QString board26 = after26.section(QLatin1Char(' '), 0, 2);
    return "#YANEURAOU-DB2016 1.00\n"
           "sfen " + after76.toUtf8() + "\n"
           "3c3d none 10 20 5\n"
           "#受け\n"
           "8c8d abc 0 0 1\n"
           "sfen " + hirate.toUtf8() + " 1\n"
           "7g7f 8c8d 99 40 4\n"
           "2g2f none 5 5 2\n"
           "sfen " + board26.toUtf8() + " 21\n"
           "8c8d none 0 0 1\n"
           "sfen " + board26.toUtf8() + " 23\n"
           "3c3d none 0 0 1\n";
}

JosekiBook currentBook(const QString &hirateWithPly)
{
    JosekiBook book;
    JosekiMove first;
    first.move = QStringLiteral("7g7f");
    first.nextMove = QStringLiteral("3c3d");
    first.value = 30;
    first.depth = 20;
    first.frequency = 10;
    first.comment = QStringLiteral("今の定跡");
    book.putMove(hirateWithPly, first);
    JosekiMove reply;
    reply.move = QStringLiteral("3c3d");
    reply.nextMove = std::nullopt;
    reply.frequency = 1;
    book.putMove(Position::sfenAfter(hirateWithPly, QStringLiteral("7g7f")), reply);
    return book;
}
} // namespace

/// 別の定跡を足す: 無い局面は手数違いの登録もそのまま写し、同じ指し手は選んだ扱いで合わせる
void TestJosekiBook::mergeFrom_combinesBooks()
{
    // 出現頻度の和は桁あふれさせない
    {
        JosekiBook first;
        first.addPlayedMove(kHirateSfenWithPly, QStringLiteral("7g7f"), std::numeric_limits<qint32>::max());
        first.addPlayedMove(kHirateSfenWithPly, QStringLiteral("7g7f"), std::numeric_limits<qint32>::max());
        QCOMPARE(first.movesAt(kHirateSfenWithPly).first().frequency, std::numeric_limits<qint32>::max());
        JosekiBook second = first;
        first.mergeFrom(second, {});
        QCOMPARE(first.movesAt(kHirateSfenWithPly).first().frequency, std::numeric_limits<qint32>::max());
    }

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("incoming.db"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(incomingBookText(kHirateSfen));
    }
    const JosekiLoadResult incoming = JosekiBookFile::load(path);
    QVERIFY(incoming.success);
    const QString after76 = Position::sfenAfter(kHirateSfenWithPly, QStringLiteral("7g7f"));
    const QString board26 = Position::sfenAfter(kHirateSfenWithPly, QStringLiteral("2g2f")).section(QLatin1Char(' '), 0, 2);

    // 既定: 今の定跡の値を残し、出現頻度を足し合わせる
    JosekiBook book = currentBook(kHirateSfenWithPly);
    const JosekiBook::MergeStats stats = book.mergeFrom(incoming.book, {});
    QCOMPARE(stats.addedPositions, 1);
    QCOMPARE(stats.addedMoves, 4);
    QCOMPARE(stats.updatedMoves, 2);
    const JosekiMove kept = book.movesAt(kHirateSfenWithPly).at(0);
    QCOMPARE(kept.frequency, 14);
    QCOMPARE(kept.value, 30);
    QCOMPARE(kept.nextMove.value_or(QString()), QStringLiteral("3c3d"));
    QCOMPARE(kept.comment, QStringLiteral("今の定跡"));
    QCOMPARE(book.movesAt(kHirateSfenWithPly).at(1).move, QStringLiteral("2g2f"));
    QCOMPARE(book.movesAt(after76).at(0).frequency, 6);
    QVERIFY(book.movesAt(after76).at(0).comment.isEmpty());
    // 読めない予想応手の文字列も失わない
    QCOMPARE(book.movesAt(after76).at(1).nextMove.value_or(QString()), QStringLiteral("abc"));
    QCOMPARE(book.registeredPlies(board26), (QList<int>{21, 23}));
    QCOMPARE(book.movesAt(board26 + QStringLiteral(" 23")).constFirst().move, QStringLiteral("3c3d"));

    // 足す定跡の値にし、出現頻度は足さない（足す側にコメントがあればそれにする）
    JosekiBook preferred = currentBook(kHirateSfenWithPly);
    JosekiBook::MergeOptions options;
    options.preferIncoming = true;
    options.sumFrequency = false;
    (void)preferred.mergeFrom(incoming.book, options);
    const JosekiMove replaced = preferred.movesAt(kHirateSfenWithPly).at(0);
    QCOMPARE(replaced.frequency, 4);
    QCOMPARE(replaced.value, 99);
    QCOMPARE(replaced.depth, 40);
    QCOMPARE(replaced.nextMove.value_or(QString()), QStringLiteral("8c8d"));
    QCOMPARE(replaced.comment, QStringLiteral("今の定跡"));
    QCOMPARE(preferred.movesAt(after76).at(0).comment, QStringLiteral("受け"));
    QCOMPARE(preferred.movesAt(after76).at(0).value, 10);
}

/// 定跡ファイルを足すのはワーカースレッドで行い、終わったら変更ありにする（保存はしない）
void TestJosekiBook::session_startMergeBook()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("incoming.db"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(incomingBookText(kHirateSfen));
    }
    JosekiBookSession session;
    session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 30, 20, 10));
    session.setModified(false);
    QSignalSpy merged(&session, &JosekiBookSession::bookMerged);
    QSignalSpy changed(&session, &JosekiBookSession::contentChanged);
    QVERIFY(session.startMergeBook(path, {}));
    QVERIFY(session.isBusy());
    QCOMPARE(session.activity(), JosekiBookSession::Activity::Merging);
    // 足している間は別の読み書きを始めない
    QVERIFY(!session.startMergeBook(path, {}));
    QVERIFY(merged.wait(5000));
    QVERIFY(!session.isBusy());
    QVERIFY(session.isModified());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(merged.constFirst().at(0).toString(), path);
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().frequency, 14);
    QCOMPARE(session.positionCount(), 3);

    QSignalSpy failed(&session, &JosekiBookSession::bookMergeFailed);
    QVERIFY(session.startMergeBook(dir.filePath(QStringLiteral("missing.db")), {}));
    QVERIFY(failed.wait(5000));
    QCOMPARE(session.positionCount(), 3);
}

void TestJosekiBook::load_mergesManyRepeatedLines()
{
    // 同じ局面の sfen 行が何度もある定跡。手数ごとの登録は読み終えてからまとめて表に入れる
    // （行ごとに表の中を探し直すと、行の数の二乗の時間になっていた。セキュリティ監査 S6）
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("repeated.db"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QByteArray text = "#YANEURAOU-DB2016 1.00\n";
        for (int ply = 1; ply <= 5000; ++ply) text += "sfen " + kHirateSfen.toUtf8() + " " + QByteArray::number(ply) + "\n7g7f 3c3d 0 1 1\n";
        // 3手目の登録に、もう1度同じ手（読み捨てる）と新しい手を足す
        text += "sfen " + kHirateSfen.toUtf8() + " 3\n7g7f 8c8d 9 9 9\n2g2f 8c8d 5 16 2\n#3手目の続き\n";
        file.write(text);
    }
    const JosekiLoadResult loaded = JosekiBookFile::load(path);
    QVERIFY(loaded.success);
    const JosekiBook& book = loaded.book;
    QCOMPARE(book.positionCount(), 1);
    QCOMPARE(book.registeredPlies(kHirateSfen).size(), 5000);
    QCOMPARE(book.registeredPlies(kHirateSfen).first(), 1);
    QCOMPARE(book.registeredPlies(kHirateSfen).last(), 5000);
    const QString at3 = kHirateSfen + QStringLiteral(" 3");
    const QList<JosekiMove> moves = book.movesAt(at3);
    QCOMPARE(moves.size(), 2);
    QCOMPARE(moves.at(0).move, QStringLiteral("7g7f"));
    QCOMPARE(moves.at(0).nextMove.value_or(QString()), QStringLiteral("3c3d"));   // 先の行を使う
    QCOMPARE(moves.at(1).move, QStringLiteral("2g2f"));
    QCOMPARE(moves.at(1).comment, QStringLiteral("3手目の続き"));
    QCOMPARE(book.movesAt(kHirateSfen + QStringLiteral(" 4")).size(), 1);
}

void TestJosekiBook::load_keepsRegistrationsPerPly()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("plies.db"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        // 21手目と23手目に別々に登録（CRLF の行も読む）。23手目の 6g6f は値が違う
        file.write("#YANEURAOU-DB2016 1.00\r\n"
                   "sfen " + kHirateSfen.toUtf8() + " 21\r\n"
                   "6g6f 1c1d 0 32 2\r\n"
                   "5i6h 6b6c 0 32 1\r\n"
                   "#21手目のコメント\r\n"
                   "sfen " + kHirateSfen.toUtf8() + " 23\r\n"
                   "4i5h 6b6c 0 32 1\r\n"
                   "6g6f 4a3b 5 16 3\r\n");
    }
    const JosekiLoadResult loaded = JosekiBookFile::load(path);
    QVERIFY(loaded.success);
    JosekiBook book = loaded.book;
    QCOMPARE(book.positionCount(), 1);
    QCOMPARE(book.registeredPlies(kHirateSfen), (QList<int>{21, 23}));

    // 引くときは同じ手数の登録、無ければ最初の登録
    const QString at21 = kHirateSfen + QStringLiteral(" 21");
    const QString at23 = kHirateSfen + QStringLiteral(" 23");
    QCOMPARE(book.movesAt(at21).size(), 2);
    QCOMPARE(book.movesAt(at21).at(1).comment, QStringLiteral("21手目のコメント"));
    QCOMPARE(book.movesAt(at23).size(), 2);
    QCOMPARE(book.movesAt(at23).at(1).nextMove.value_or(QString()), QStringLiteral("4a3b"));
    QCOMPARE(book.movesAt(kHirateSfen + QStringLiteral(" 1")).first().move, QStringLiteral("6g6f"));
    // 局面の値で引いても同じ（手数で登録を選ぶ）
    QCOMPARE(book.movesAt(*Position::fromSfen(at23)).at(1).nextMove.value_or(QString()), QStringLiteral("4a3b"));
    QCOMPARE(book.movesAt(*Position::fromSfen(at21)).at(1).comment, QStringLiteral("21手目のコメント"));
    QCOMPARE(book.registeredSfen(at23), at23);
    QCOMPARE(book.registeredSfen(kHirateSfen), at21);

    // 編集は引いた登録だけを変える。最後の手を消すとその登録だけが消える
    QVERIFY(book.updateMove(at23, makeMove(QStringLiteral("4i5h"), 7, 20, 4)));
    QCOMPARE(book.movesAt(at21).size(), 2);
    book.addPlayedMove(at23, QStringLiteral("6g6f"));
    QCOMPARE(book.movesAt(at23).at(1).frequency, 4);
    QCOMPARE(book.movesAt(at21).at(0).frequency, 2);

    const QString savedPath = dir.filePath(QStringLiteral("saved.db"));
    const JosekiSaveResult saved = JosekiBookFile::save(savedPath, book);
    QVERIFY(saved.success);
    QCOMPARE(saved.savedCount, 2);
    QFile file(savedPath);
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    QCOMPARE(QString::fromUtf8(file.readAll()),
             QStringLiteral("#YANEURAOU-DB2016 1.00\n"
                            "sfen %1 21\n"
                            "6g6f 1c1d 0 32 2\n"
                            "5i6h 6b6c 0 32 1\n"
                            "#21手目のコメント\n"
                            "sfen %1 23\n"
                            "4i5h none 7 20 4\n"
                            "6g6f 4a3b 5 16 4\n").arg(kHirateSfen));

    QVERIFY(book.removeMove(at23, QStringLiteral("4i5h")));
    QVERIFY(book.removeMove(at23, QStringLiteral("6g6f")));
    QCOMPARE(book.registeredPlies(kHirateSfen), QList<int>{21});
    QCOMPARE(book.movesAt(at23).size(), 2);  // 23手目の登録が無くなったので最初の登録を引く
}

/// 1つの登録に同じ指し手が重なっていれば最初の行を使い、後の行のコメントは付けない。
/// 以前のこのアプリが書いた持ち駒の並び（先後交互）は、標準の並びで書き直す
void TestJosekiBook::load_duplicateMoveAndLegacyHands()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("dup.db"));
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("#YANEURAOU-DB2016 1.00\n"
                   "sfen 4k4/9/9/9/9/9/9/9/4K4 b BbPp 1\n"
                   "7g7f none 10 1 1\n"
                   "#最初\n"
                   "7g7f none 20 2 2\n"
                   "#重なった行\n");
    }
    const JosekiLoadResult loaded = JosekiBookFile::load(path);
    QVERIFY(loaded.success);
    const QList<JosekiMove> moves = loaded.book.movesAt(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b BPbp 1"));
    QCOMPARE(moves.size(), 1);
    QCOMPARE(moves.first().value, 10);
    QCOMPARE(moves.first().comment, QStringLiteral("最初"));

    const QString savedPath = dir.filePath(QStringLiteral("saved.db"));
    QVERIFY(JosekiBookFile::save(savedPath, loaded.book).success);
    QFile file(savedPath);
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    QVERIFY(QString::fromUtf8(file.readAll()).contains(QStringLiteral("sfen 4k4/9/9/9/9/9/9/9/4K4 b BPbp 1\n")));
}

// =============================================================
// 局面のキー・表記・重複のテスト
// =============================================================

void TestJosekiBook::normalizeSfen_removesPlyNumber()
{
    const QString input = QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1");
    const QString expected = QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b -");
    QCOMPARE(SfenUtils::normalizeSfenKey(input), expected);
}

void TestJosekiBook::normalizeSfen_alreadyNormalized()
{
    const QString input = QStringLiteral("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b -");
    QCOMPARE(SfenUtils::normalizeSfenKey(input), input);
}

void TestJosekiBook::usiMoveToJapanese_promotedPiecesUseRecordNames()
{
    // 成香・成桂・成銀は棋譜欄と同じく2文字で書く
    QCOMPARE(JosekiTableModel::moveText(QStringLiteral("4f5e"), QStringLiteral("4k4/9/9/9/9/5+L3/9/9/4K4 b - 1")),
             QStringLiteral("▲５五成香(46)"));
    QCOMPARE(JosekiTableModel::moveText(QStringLiteral("S*5e"), QStringLiteral("4k4/9/9/9/9/9/9/4S4/4K4 w s 1")),
             QStringLiteral("△５五銀打"));
    QCOMPARE(JosekiTableModel::moveText(QStringLiteral("7c6b+"), QStringLiteral("4k4/9/2S6/9/9/9/9/9/4K4 b - 1")),
             QStringLiteral("▲６二銀成(73)"));
}

void TestJosekiBook::hasDuplicateMove_true()
{
    JosekiBookSession session;
    session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f")));
    QVERIFY(session.hasMove(kHirateSfen, QStringLiteral("7g7f")));
    QVERIFY(session.isModified());
}

void TestJosekiBook::hasDuplicateMove_false()
{
    JosekiBookSession session;
    session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f")));
    QVERIFY(!session.hasMove(kHirateSfen, QStringLiteral("2g2f")));
    // 未登録局面でも false
    QVERIFY(!session.hasMove(QStringLiteral("unknown b -"), QStringLiteral("7g7f")));
}

void TestJosekiBook::saveAndLoad_emptyBook()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    JosekiBook repo;
    const QString path = dir.filePath(QStringLiteral("empty.db"));
    QVERIFY(JosekiBookFile::save(path, repo).success);
    QVERIFY(JosekiBookFile::load(path).success);
    QVERIFY(JosekiBookFile::load(path).book.isEmpty());
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f")));
    QVERIFY(repo.removeMove(kHirateSfen, QStringLiteral("7g7f")));
    QVERIFY(JosekiBookFile::save(path, repo).success);
    QVERIFY(JosekiBookFile::load(path).book.isEmpty());

    QFile invalid(dir.filePath(QStringLiteral("invalid.db")));
    QVERIFY(invalid.open(QIODevice::WriteOnly));
    invalid.write("#YANEURAOU-DB2016 1.00\ninvalid data\n");
    invalid.close();
    QVERIFY(!JosekiBookFile::load(invalid.fileName()).success);
}

void TestJosekiBook::failedSave_preservesOriginal()
{
#ifdef Q_OS_UNIX
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("book.db"));
    JosekiBook repo;
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 30, 10, 5, QString(8192, QLatin1Char('a'))));
    QVERIFY(JosekiBookFile::save(path, repo).success);
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray original = file.readAll();
    file.close();

    QProcess child;
    auto environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("SHOGIBOARDQ_SAVE_FAILURE_PATH"), path);
    child.setProcessEnvironment(environment);
    child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("saveFailureChild")});
    QVERIFY(child.waitForFinished(10000));
    QCOMPARE(child.exitStatus(), QProcess::NormalExit);
    QVERIFY2(child.exitCode() == 0, child.readAllStandardOutput().constData());
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), original);
#else
    QSKIP("RLIMIT_FSIZE is only available on Unix");
#endif
}

void TestJosekiBook::saveFailureChild()
{
#ifdef Q_OS_UNIX
    const QString path = qEnvironmentVariable("SHOGIBOARDQ_SAVE_FAILURE_PATH");
    if (path.isEmpty()) QSKIP("Only run in the write-failure subprocess");
    struct rlimit originalLimit;
    QVERIFY(getrlimit(RLIMIT_FSIZE, &originalLimit) == 0);
    struct rlimit limit = originalLimit;
    limit.rlim_cur = 4096;
    const auto originalHandler = std::signal(SIGXFSZ, SIG_IGN);
    QVERIFY(setrlimit(RLIMIT_FSIZE, &limit) == 0);
    JosekiBook repo;
    repo.putMove(kHirateSfen, makeMove(QStringLiteral("2g2f"), 99, 32, 1, QString(8192, QLatin1Char('b'))));
    const JosekiSaveResult result = JosekiBookFile::save(path, repo);
    const bool saved = result.success;
    const QString error = result.errorMessage;
    const int restored = setrlimit(RLIMIT_FSIZE, &originalLimit);
    std::signal(SIGXFSZ, originalHandler);
    QCOMPARE(restored, 0);
    QVERIFY(!saved);
    QVERIFY(!error.isEmpty());
#else
    QSKIP("RLIMIT_FSIZE is only available on Unix");
#endif
}

/// 読み書き中と前回のファイルの読み込み待ちの間は、定跡を変えない（保存する写し・読み込む定跡と食い違うため）
void TestJosekiBook::session_rejectsEditsWhileBusyOrWaiting()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("book.db"));
    JosekiBookSession session;
    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 30, 10, 5)));
    const QList<JosekiImport::Move> played{{kHirateSfenWithPly, QStringLiteral("7g7f"), 1, {}}};

    QVERIFY(session.startSave(path));
    QVERIFY(!session.canEdit());
    QVERIFY(!session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("2g2f"))));
    QCOMPARE(session.importMoves(played).updated, 0);
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QVERIFY(session.canEdit());
    QCOMPARE(session.movesAt(kHirateSfen).size(), 1);
    QCOMPARE(session.movesAt(kHirateSfen).first().frequency, 5);

    // 前回のファイルを読み込むまで（初めて使うまで）も変えない。別の定跡を作れば待つのをやめる
    JosekiBookSession restored;
    QSignalSpy waiting(&restored, &JosekiBookSession::deferredLoadChanged);
    restored.restore({path}, path, true);
    QCOMPARE(restored.deferredLoadPath(), path);
    QCOMPARE(waiting.count(), 1);
    QVERIFY(!restored.canEdit());
    QVERIFY(!restored.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("2g2f"))));
    QCOMPARE(restored.importMoves(played).added, 0);
    QVERIFY(restored.isEmpty());
    restored.startDeferredLoad();
    QVERIFY(restored.deferredLoadPath().isEmpty());
    QTRY_VERIFY_WITH_TIMEOUT(!restored.isBusy(), 5000);
    QVERIFY(restored.canEdit());
    QCOMPARE(restored.importMoves(played).updated, 1);
    QCOMPARE(restored.movesAt(kHirateSfen).first().frequency, 6);
    QVERIFY(restored.isModified());

    JosekiBookSession abandoned;
    abandoned.restore({path}, path, true);
    abandoned.newBook();
    QVERIFY(abandoned.deferredLoadPath().isEmpty());
    QVERIFY(abandoned.canEdit());
    QCOMPARE(abandoned.lastFilePath(), path);  // 新しい定跡はファイルではないので、前回のファイルは覚えておく
}

void TestJosekiBook::japaneseMove_usesPositionTurn()
{
    const QString start = QStringLiteral("lnsgkgsnl/1r7/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1");
    QCOMPARE(JosekiTableModel::moveText(QStringLiteral("3c3d"), start), QStringLiteral("△３四歩(33)"));
    const QString next = Position::sfenAfter(start, QStringLiteral("3c3d"));
    QVERIFY(!next.isEmpty());
    QCOMPARE(JosekiTableModel::moveText(QStringLiteral("7g7f"), next), QStringLiteral("▲７六歩(77)"));
}

void TestJosekiBook::japaneseMove_noneReply()
{
    const QString hirate = SfenUtils::hirateSfen();
    QVERIFY(JosekiTableModel::moveText(QString(), hirate).isEmpty());
    // 予想応手の無い行は「なし」と出す
    JosekiTableModel model;
    JosekiMove move;
    move.move = QStringLiteral("7g7f");
    model.setMoves(hirate, {move}, false);
    QCOMPARE(model.index(0, JosekiTableModel::NextMove).data().toString(), QStringLiteral("なし"));
    move.nextMove = QStringLiteral("3c3d");
    model.setMoves(hirate, {move}, false);
    QCOMPARE(model.index(0, JosekiTableModel::NextMove).data().toString(), QStringLiteral("△３四歩(33)"));
}

/// 定跡手は詰めた形（指し手の番号）で持つ。駒打ち・成り・すべてのマスの指し手と、USI として読めない文字列
/// （小文字の駒打ちを含む）を、読み込み・保存の後も元の文字のまま返す
void TestJosekiBook::packedMoves_keepEveryNotation()
{
    JosekiBook book;
    const QStringList moves = {QStringLiteral("1a9i"), QStringLiteral("9i1a+"), QStringLiteral("8h2b+"),
                               QStringLiteral("P*5e"), QStringLiteral("R*1a"), QStringLiteral("L*9i"),
                               QStringLiteral("p*5e"), QStringLiteral("resign"), QStringLiteral("(none)")};
    for (const QString &move : moves) {
        JosekiMove entry = makeMove(move, -12, 3, 4);
        entry.nextMove = move == QStringLiteral("8h2b+") ? QStringLiteral("win") : QStringLiteral("G*4b");
        book.putMove(kHirateSfen, entry);
    }
    QVERIFY(book.hasMove(kHirateSfen, QStringLiteral("p*5e")));
    QVERIFY(!book.hasMove(kHirateSfen, QStringLiteral("S*5e")));
    QVERIFY(!book.hasMove(kHirateSfen, QStringLiteral("unknown")));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("notation.db"));
    QVERIFY(JosekiBookFile::save(path, book).success);
    const JosekiLoadResult loaded = JosekiBookFile::load(path);
    QVERIFY(loaded.success);
    const JosekiBook *sources[] = {&book, &loaded.book};
    for (const JosekiBook *source : sources) {
        const QList<JosekiMove> stored = source->movesAt(kHirateSfen);
        QCOMPARE(stored.size(), moves.size());
        for (qsizetype i = 0; i < moves.size(); ++i) {
            QCOMPARE(stored.at(i).move, moves.at(i));
            QCOMPARE(stored.at(i).nextMove.value_or(QString()),
                     moves.at(i) == QStringLiteral("8h2b+") ? QStringLiteral("win") : QStringLiteral("G*4b"));
            QCOMPARE(stored.at(i).value, -12);
            QCOMPARE(stored.at(i).frequency, 4);
        }
    }
    QVERIFY(book.removeMove(kHirateSfen, QStringLiteral("resign")));
    QCOMPARE(book.movesAt(kHirateSfen).size(), moves.size() - 1);
}

/// コメントの書き換え・消去・別の手のコメントが混ざらないこと
void TestJosekiBook::comments_updateAndRemove()
{
    JosekiBook book;
    book.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 0, 0, 1, QStringLiteral("角道")));
    book.putMove(kHirateSfen, makeMove(QStringLiteral("2g2f"), 0, 0, 1, QStringLiteral("飛車先")));
    QVERIFY(book.updateMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 0, 0, 1, QStringLiteral("角道を開ける"))));
    QVERIFY(book.updateMove(kHirateSfen, makeMove(QStringLiteral("2g2f"), 0, 0, 1)));
    book.putMove(kHirateSfen, makeMove(QStringLiteral("5g5f"), 0, 0, 1, QStringLiteral("中央")));
    const QList<JosekiMove> moves = book.movesAt(kHirateSfen);
    QCOMPARE(moves.at(0).comment, QStringLiteral("角道を開ける"));
    QVERIFY(moves.at(1).comment.isEmpty());
    QCOMPARE(moves.at(2).comment, QStringLiteral("中央"));

    // 予想応手を変えない（Keep）更新は予想応手を変えない
    JosekiMove withReply = makeMove(QStringLiteral("8h7g"));
    withReply.nextMove = QStringLiteral("3c3d");
    book.putMove(kHirateSfen, withReply);
    JosekiMove keepReply = makeMove(QStringLiteral("8h7g"), 5);
    keepReply.nextMove = std::nullopt;
    QVERIFY(book.updateMove(kHirateSfen, keepReply, JosekiBook::NextMoveUpdate::Keep));
    QCOMPARE(book.movesAt(kHirateSfen).last().nextMove.value_or(QString()), QStringLiteral("3c3d"));
    QCOMPARE(book.movesAt(kHirateSfen).last().value, 5);
}

/// 比率の列は、この局面の出現頻度の合計に対する割合（合計が0なら空）
void TestJosekiBook::tableModel_showsFrequencyRatio()
{
    JosekiTableModel model;
    const QString hirate = SfenUtils::hirateSfen();
    model.setMoves(hirate, {makeMove(QStringLiteral("7g7f"), 0, 0, 3), makeMove(QStringLiteral("2g2f"), 0, 0, 1)}, true);
    QLocale locale = QLocale::system();
    locale.setNumberOptions(QLocale::DefaultNumberOptions);
    QCOMPARE(model.index(0, JosekiTableModel::Ratio).data().toString(), locale.toString(75.0, 'f', 1) + QLatin1Char('%'));
    QCOMPARE(model.index(1, JosekiTableModel::Ratio).data().toString(), locale.toString(25.0, 'f', 1) + QLatin1Char('%'));
    QCOMPARE(model.headerData(JosekiTableModel::Ratio, Qt::Horizontal).toString(), QStringLiteral("比率"));

    model.setMoves(hirate, {makeMove(QStringLiteral("7g7f"), 0, 0, 0)}, true);
    QVERIFY(model.index(0, JosekiTableModel::Ratio).data().toString().isEmpty());
}

/// 予想応手が「なし」の手には、指した後の局面の定跡から導いた応手を灰色の括弧付きで出す。予想応手を書いた手には出さない
void TestJosekiBook::tableModel_showsDerivedReplyInGray()
{
    JosekiTableModel model;
    const QString hirate = SfenUtils::hirateSfen();
    JosekiMove written = makeMove(QStringLiteral("2g2f"));
    written.nextMove = QStringLiteral("8c8d");
    // 7g7f と 2g2f の後の局面にだけ定跡手がある（5g5f の後には無い）
    const QStringList withBook = {Position::sfenAfter(hirate, QStringLiteral("7g7f")),
                                  Position::sfenAfter(hirate, QStringLiteral("2g2f"))};
    const auto leadingMoveAt = [&withBook](const QString &sfen) {
        return withBook.contains(sfen) ? QStringLiteral("3c3d") : QString();
    };
    model.setMoves(hirate, {makeMove(QStringLiteral("7g7f")), written, makeMove(QStringLiteral("5g5f"))}, true,
                   leadingMoveAt);
    const auto next = [&model](int row, int role) { return model.index(row, JosekiTableModel::NextMove).data(role); };

    QCOMPARE(next(0, Qt::DisplayRole).toString(), QStringLiteral("（△３四歩(33)）"));
    QCOMPARE(next(0, Qt::ForegroundRole).value<QColor>(), QColor(Qt::darkGray));
    QVERIFY(next(0, Qt::ToolTipRole).toString().endsWith(QStringLiteral("\n3c3d</qt>")));

    QCOMPARE(next(1, Qt::DisplayRole).toString(), QStringLiteral("△８四歩(83)"));
    QVERIFY(!next(1, Qt::ForegroundRole).isValid());
    QCOMPARE(next(1, Qt::ToolTipRole).toString(), plainToolTip(QStringLiteral("8c8d")));

    // 定跡ファイルのコメントは HTML として描かせない（セキュリティ監査 S12）
    JosekiMove commented = makeMove(QStringLiteral("6g6f"));
    commented.comment = QStringLiteral("<img src=\"/dev/zero\">注意");
    JosekiTableModel commentModel;
    commentModel.setMoves(hirate, {commented}, true);
    QCOMPARE(commentModel.index(0, JosekiTableModel::Comment).data(Qt::ToolTipRole).toString(),
             QStringLiteral("<qt style='white-space:pre-wrap'>&lt;img src=&quot;/dev/zero&quot;&gt;注意</qt>"));

    QCOMPARE(next(2, Qt::DisplayRole).toString(), QStringLiteral("なし"));
    QVERIFY(!next(2, Qt::ForegroundRole).isValid());

    // 導いた応手を渡さなければ「なし」のまま
    model.setMoves(hirate, {makeMove(QStringLiteral("7g7f"))}, true);
    QCOMPARE(next(0, Qt::DisplayRole).toString(), QStringLiteral("なし"));
}

/// rowsAboutToBeRemoved / rowsAboutToBeInserted 通知中に data() を呼ばれても範囲外アクセスや不整合が起きない
void TestJosekiBook::tableModel_consistentDuringRowRemoveAndInsert()
{
    JosekiTableModel model;
    const QString hirate = SfenUtils::hirateSfen();
    const QList<JosekiMove> three = {
        makeMove(QStringLiteral("7g7f"), 10, 12, 3),
        makeMove(QStringLiteral("2g2f"), 20, 14, 2),
        makeMove(QStringLiteral("5g5f"), 30, 16, 1),
    };
    model.setMoves(hirate, three, true);

    int checkedOnRemove = 0;
    QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeRemoved, &model,
                     [&model, &checkedOnRemove](const QModelIndex &, int first, int last) {
                         QCOMPARE(model.rowCount(), 3);
                         QCOMPARE(first, 1);
                         QCOMPARE(last, 2);
                         for (int row = 0; row < model.rowCount(); ++row) {
                             for (int col = 0; col < JosekiTableModel::ColumnCount; ++col) {
                                 (void)model.index(row, col).data(Qt::DisplayRole);
                                 (void)model.index(row, col).data(Qt::ToolTipRole);
                             }
                             ++checkedOnRemove;
                         }
                     });
    int checkedOnInsert = 0;
    QObject::connect(&model, &QAbstractItemModel::rowsAboutToBeInserted, &model,
                     [&model, &checkedOnInsert](const QModelIndex &, int first, int last) {
                         QCOMPARE(model.rowCount(), 1);
                         QCOMPARE(first, 1);
                         QCOMPARE(last, 2);
                         for (int row = 0; row < model.rowCount(); ++row) {
                             for (int col = 0; col < JosekiTableModel::ColumnCount; ++col) {
                                 (void)model.index(row, col).data(Qt::DisplayRole);
                             }
                             ++checkedOnInsert;
                         }
                     });

    // 3行 → 1行（減少時の契約検証）
    model.setMoves(hirate, {makeMove(QStringLiteral("7g7f"), 50, 20, 10)}, false);
    QCOMPARE(checkedOnRemove, 3);
    QCOMPARE(model.rowCount(), 1);

    // 1行 → 3行（増加時の契約検証）
    model.setMoves(hirate, three, true);
    QCOMPARE(checkedOnInsert, 1);
    QCOMPARE(model.rowCount(), 3);
}

/// 非同期読み書き中は newBook() を無視し、破棄時は実行中ワーカーの完了を待って安全終了する
void TestJosekiBook::session_newBookIgnoredWhileBusyAndDestructorWaits()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("busy.db"));

    JosekiBookSession writer;
    QVERIFY(writer.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 10, 5)));
    QVERIFY(writer.save(path));

    // startSave 実行中に newBook() を呼んでも現在の内容とパスが壊れない
    QVERIFY(writer.startSave(path));
    QVERIFY(writer.isBusy());
    writer.newBook();
    QVERIFY(!writer.isEmpty());
    QCOMPARE(writer.filePath(), path);
    QTRY_VERIFY_WITH_TIMEOUT(!writer.isBusy(), 5000);
    QVERIFY(!writer.isBusy());
    QCOMPARE(writer.movesAt(kHirateSfen).size(), 1);

    // 非同期読み込み開始直後に破棄してもデストラクタが安全に完了を待つ
    {
        JosekiBookSession transient;
        QVERIFY(transient.startLoad(path));
    }
}

/// コメントの削除・空更新でフリーリストへ返却され、後続の登録で再利用される（メモリリーク防止）
void TestJosekiBook::comments_freelistReclaimsSlots()
{
    JosekiBook book;
    for (int i = 0; i < 50; ++i) {
        JosekiMove move = makeMove(QStringLiteral("7g7f"), i, 10, 1);
        move.comment = QStringLiteral("コメント%1").arg(i);
        book.putMove(kHirateSfenWithPly, move);
        QVERIFY(book.removeMove(kHirateSfenWithPly, QStringLiteral("7g7f")));
    }
    // 初期の空要素[0] + 再利用スロット1個のみに収まる
    QCOMPARE(book.commentPoolSizeForTesting(), 2);
    QCOMPARE(book.freeCommentCountForTesting(), 1);
}

/// 32,767 件を超える非 USI トークンを登録しても "none" へ破壊されない（32bit 符号化）
void TestJosekiBook::nonUsiTokens_exceedOld16BitLimit()
{
    JosekiBook book;
    constexpr int kCount = 33000;
    for (int i = 0; i < kCount; ++i) {
        JosekiMove move = makeMove(QStringLiteral("tok_%1").arg(i), 0, 0, 1);
        book.putMove(kHirateSfenWithPly, move);
    }
    const QList<JosekiMove> moves = book.movesAt(kHirateSfenWithPly);
    QCOMPARE(moves.size(), kCount);
    QCOMPARE(moves.first().move, QStringLiteral("tok_0"));
    QCOMPARE(moves.last().move, QStringLiteral("tok_%1").arg(kCount - 1));
}

/// YaneuraouBookCodec::load / save が CancelFlag を即座に尊重する
void TestJosekiBook::codec_respectsCancelFlag()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("cancel.db"));

    JosekiBook book;
    book.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 10, 1));
    QVERIFY(JosekiBookFile::save(path, book).success);

    CancelFlag canceled = makeCancelFlag();
    canceled->store(true, std::memory_order_relaxed);
    const JosekiLoadResult loadRes = JosekiBookFile::load(path, canceled);
    QVERIFY(!loadRes.success);
    QVERIFY(loadRes.canceled);

    const JosekiSaveResult saveRes = JosekiBookFile::save(dir.filePath(QStringLiteral("out.db")), book, canceled);
    QVERIFY(!saveRes.success);
    QVERIFY(saveRes.canceled);
}

// =============================================================
// YBB (.ybb) / PackedSfen / Move16 テスト
// =============================================================

/// やねうら王 sfen_packer.cpp の仕様とビット完全一致することを黄金テストベクターで検証する
void TestJosekiBook::packedSfen_matchesYaneuraOuGoldenVectors()
{
    struct Vector {
        const char *name;
        const char *sfen;
        const char *expectedHex;
    };
    const Vector vectors[] = {
        {"hirate",
         "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1",
         "58a451220ceb67227e9653221caf447824c22b119e53221ceb6f223e9651220c"},
        {"after_7g7f",
         "lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL w - 2",
         "59a451220ceb67227e9653221caf447824c22b119e53121ceb6f223e9651220c"},
        {"handicap_2pc",
         "lnsgkgsnl/9/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL w - 1",
         "59a451220cab44fc2ca744385e89f0488457223ca744385689f858468930bc7e"},
        {"rich_all_pieces",
         "+P+L+N+Sk+B+R1G/9/9/9/9/9/9/9/+p+l+n+sKg3 w RBGSNL8Pgsnl8p 50",
         "59a40700c01fc017e0055c807b03ec13602e400300008432cee343922419ebbc"},
        {"single_king_black_missing",
         "4k4/9/4P4/9/9/9/9/9/9 b G 1",
         "a224000000000800000000008e244992244992524aa9b5d6d65a6beffd7afd7e"},
        {"single_king_white_missing",
         "9/9/4p4/9/9/9/9/9/4K4 w g 1",
         "585200000000900000000000ae244992244992524aa9b5d6d65a6beffd7afd7e"},
        {"no_king",
         "9/9/9/9/4P4/9/9/9/9 w r 1",
         "a35100000000200000000000be9224499224494a29a5d65a5b6badbdf77ebd7e"},
    };

    for (const Vector &v : vectors) {
        const QString sfen = QString::fromLatin1(v.sfen);
        const std::optional<Position> pos = Position::fromSfen(sfen);
        QVERIFY2(pos.has_value(), v.name);

        const std::optional<YaneuraouPacked::PackedSfen> packedFromPos = YaneuraouPacked::pack(*pos);
        QVERIFY2(packedFromPos.has_value(), v.name);

        const QByteArray actualHex =
            QByteArray(reinterpret_cast<const char *>(packedFromPos->data()), static_cast<qsizetype>(packedFromPos->size())).toHex();
        QCOMPARE(actualHex, QByteArray(v.expectedHex));

        const QByteArray keyBytes = pos->positionKey().toUtf8();
        const std::optional<YaneuraouPacked::PackedSfen> packedFromKey = YaneuraouPacked::packFromSfenKey(keyBytes);
        QVERIFY2(packedFromKey.has_value(), v.name);
        QCOMPARE(*packedFromKey, *packedFromPos);

        const std::optional<Position> unpacked = YaneuraouPacked::unpack(*packedFromPos, pos->moveNumber());
        QVERIFY2(unpacked.has_value(), v.name);
        QCOMPARE(*unpacked, *pos);

        QByteArray unpackedKey;
        QVERIFY2(YaneuraouPacked::unpackToSfenKey(*packedFromPos, unpackedKey), v.name);
        QCOMPARE(unpackedKey, keyBytes);
    }
}

void TestJosekiBook::packedSfen_rejectsInvalidInputs()
{
    // 歩19枚（上限超過）
    QVERIFY(!YaneuraouPacked::packFromSfenKey("ppppppppp/ppppppppp/P8/9/9/9/9/9/4K4 b -"));
    // 持ち駒上限超過（飛3枚）
    QVERIFY(!YaneuraouPacked::packFromSfenKey("4k4/9/9/9/9/9/9/9/4K4 b 3R"));
    // 同側玉2枚
    QVERIFY(!YaneuraouPacked::packFromSfenKey("4k4/9/9/9/9/9/9/9/3KK4 b -"));
    // 不正 SFEN
    QVERIFY(!YaneuraouPacked::packFromSfenKey("not-a-sfen"));

    // 破損 PackedSfen: 玉位置が 83（範囲外）
    YaneuraouPacked::PackedSfen badKing{};
    badKing[0] = static_cast<std::uint8_t>(83u << 1);
    QVERIFY(!YaneuraouPacked::unpack(badKing));

    // 破損 PackedSfen: 先手玉と後手玉が同じ升（0 と 0）
    YaneuraouPacked::PackedSfen sameKing{};
    QVERIFY(!YaneuraouPacked::unpack(sameKing));

    // 破損 PackedSfen: 全ビット 1（玉位置 127 で範囲外）
    YaneuraouPacked::PackedSfen allOnes{};
    allOnes.fill(0xFFu);
    QVERIFY(!YaneuraouPacked::unpack(allOnes));
}

void TestJosekiBook::move16_roundTripAndRejectsInvalid()
{
    // 特殊手
    QCOMPARE(YaneuraouPacked::encodeMove16(QStringLiteral("none")), std::optional<std::uint16_t>(YaneuraouPacked::kMoveNone));
    QCOMPARE(YaneuraouPacked::encodeMove16(QStringLiteral("null")), std::optional<std::uint16_t>(YaneuraouPacked::kMoveNull));
    QCOMPARE(YaneuraouPacked::encodeMove16(QStringLiteral("0000")), std::optional<std::uint16_t>(YaneuraouPacked::kMoveNull));
    QCOMPARE(YaneuraouPacked::encodeMove16(QStringLiteral("pass")), std::optional<std::uint16_t>(YaneuraouPacked::kMoveNull));
    QCOMPARE(YaneuraouPacked::encodeMove16(QStringLiteral("resign")), std::optional<std::uint16_t>(YaneuraouPacked::kMoveResign));
    QCOMPARE(YaneuraouPacked::encodeMove16(QStringLiteral("win")), std::optional<std::uint16_t>(YaneuraouPacked::kMoveWin));
    QCOMPARE(YaneuraouPacked::decodeMove16(YaneuraouPacked::kMoveNone), std::optional<QString>(QStringLiteral("none")));
    QCOMPARE(YaneuraouPacked::decodeMove16(YaneuraouPacked::kMoveNull), std::optional<QString>(QStringLiteral("null")));
    QCOMPARE(YaneuraouPacked::decodeMove16(YaneuraouPacked::kMoveResign), std::optional<QString>(QStringLiteral("resign")));
    QCOMPARE(YaneuraouPacked::decodeMove16(YaneuraouPacked::kMoveWin), std::optional<QString>(QStringLiteral("win")));

    // 盤上移動と成り（7g=(6*9+6)=60, 7f=(6*9+5)=59）
    const auto m7g7f = YaneuraouPacked::encodeMove16(QStringLiteral("7g7f"));
    QVERIFY(m7g7f.has_value());
    QCOMPARE(*m7g7f, static_cast<std::uint16_t>(59u | (60u << 7)));
    QCOMPARE(YaneuraouPacked::decodeMove16(*m7g7f), std::optional<QString>(QStringLiteral("7g7f")));

    const auto m8h2bP = YaneuraouPacked::encodeMove16(QStringLiteral("8h2b+"));
    QVERIFY(m8h2bP.has_value());
    // 8h = 7*9+7 = 70, 2b = 1*9+1 = 10
    QCOMPARE(*m8h2bP, static_cast<std::uint16_t>(10u | (70u << 7) | YaneuraouPacked::kMovePromoteBit));
    QCOMPARE(YaneuraouPacked::decodeMove16(*m8h2bP), std::optional<QString>(QStringLiteral("8h2b+")));

    // 全7種の駒打ち（やねうら王 PieceType 順: P=1, L=2, N=3, S=4, B=5, R=6, G=7）
    struct DropCase {
        const char *usi;
        unsigned pt;
        unsigned toSq;
    };
    const DropCase drops[] = {
        {"P*1a", 1u, 0u},
        {"L*1i", 2u, 8u},
        {"N*5e", 3u, 40u},
        {"S*9a", 4u, 72u},
        {"B*4d", 5u, 30u},
        {"R*2h", 6u, 16u},
        {"G*9i", 7u, 80u},
    };
    for (const DropCase &dc : drops) {
        const auto encoded = YaneuraouPacked::encodeMove16(QString::fromLatin1(dc.usi));
        QVERIFY2(encoded.has_value(), dc.usi);
        QCOMPARE(*encoded, static_cast<std::uint16_t>(dc.toSq | (dc.pt << 7) | YaneuraouPacked::kMoveDropBit));
        QCOMPARE(YaneuraouPacked::decodeMove16(*encoded), std::optional<QString>(QString::fromLatin1(dc.usi)));
    }

    // 不正入力の拒否
    QVERIFY(!YaneuraouPacked::encodeMove16(QStringLiteral("7g7g")));
    QVERIFY(!YaneuraouPacked::encodeMove16(QStringLiteral("P*5e+")));
    QVERIFY(!YaneuraouPacked::encodeMove16(QStringLiteral("K*5e")));
    QVERIFY(!YaneuraouPacked::encodeMove16(QStringLiteral("p*5e")));
    QVERIFY(!YaneuraouPacked::encodeMove16(QStringLiteral("invalid")));
    // 不正 Move16 の拒否（drop で pt=0 / pt=8 / promote 付き、盤外マス、同升移動）
    QVERIFY(!YaneuraouPacked::decodeMove16(static_cast<std::uint16_t>(YaneuraouPacked::kMoveDropBit)));
    QVERIFY(!YaneuraouPacked::decodeMove16(static_cast<std::uint16_t>(YaneuraouPacked::kMoveDropBit | (8u << 7))));
    QVERIFY(!YaneuraouPacked::decodeMove16(static_cast<std::uint16_t>(YaneuraouPacked::kMoveDropBit | YaneuraouPacked::kMovePromoteBit | (1u << 7))));
    QVERIFY(!YaneuraouPacked::decodeMove16(static_cast<std::uint16_t>(81u)));
    QVERIFY(!YaneuraouPacked::decodeMove16(static_cast<std::uint16_t>(10u | (10u << 7))));
}

void TestJosekiBook::ybb_saveAndLoad_roundTrip()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const QString ybbPath = tmpDir.filePath(QStringLiteral("test_book.ybb"));

    const QString after7g7f = Position::sfenAfter(kHirateSfenWithPly, QStringLiteral("7g7f"));
    const QString richSfen = QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b RBGSNLP 15");

    JosekiBook saveBook;
    // 平手に手数違い登録を2つ入れる（保存時は主登録の手数へ1レコードに統合される）
    saveBook.putMove(kHirateSfen + QStringLiteral(" 1"), makeMove(QStringLiteral("7g7f"), 120, 32, 50, QStringLiteral("角道")));
    saveBook.putMove(kHirateSfen + QStringLiteral(" 1"), makeMove(QStringLiteral("2g2f"), -32768, 0, 10));
    saveBook.putMove(after7g7f, makeMove(QStringLiteral("3c3d"), 32767, 65535, 30));
    saveBook.putMove(after7g7f, makeMove(QStringLiteral("8c8d"), -45, 24, 20));
    saveBook.putMove(richSfen, makeMove(QStringLiteral("B*5e"), 500, 18, 1));
    saveBook.putMove(richSfen, makeMove(QStringLiteral("G*5b"), 750, 22, 1));
    saveBook.putMove(richSfen, makeMove(QStringLiteral("R*2h"), 300, 14, 1));

    const JosekiSaveResult saved = JosekiBookFile::save(ybbPath, saveBook);
    QVERIFY2(saved.success, qPrintable(saved.errorMessage));
    QCOMPARE(saved.savedCount, 3);

    // 書き出されたバイナリレイアウトを直接検証（32B ヘッダー + 3*44B インデックス + 7*6B 指し手 = 206B）
    QFile rawFile(ybbPath);
    QVERIFY(rawFile.open(QIODevice::ReadOnly));
    const QByteArray bytes = rawFile.readAll();
    QCOMPARE(bytes.size(), 32 + 3 * 44 + 7 * 6);
    QCOMPARE(bytes.left(16), QByteArray("YANE-BINBOOK-V1\0", 16));
    // record_count = 3, flags = 1 (LE)
    QCOMPARE(static_cast<unsigned char>(bytes.at(16)), 3u);
    QCOMPARE(static_cast<unsigned char>(bytes.at(24)), 1u);
    // インデックスの packed_sfen が厳密昇順であること
    const QByteArray p0 = bytes.mid(32, 32);
    const QByteArray p1 = bytes.mid(32 + 44, 32);
    const QByteArray p2 = bytes.mid(32 + 88, 32);
    QVERIFY(p0 < p1);
    QVERIFY(p1 < p2);

    // 読み込み検証
    const JosekiLoadResult loaded = JosekiBookFile::load(ybbPath);
    QVERIFY2(loaded.success, qPrintable(loaded.errorMessage));
    QCOMPARE(loaded.book.positionCount(), 3);

    const QList<JosekiMove> hMoves = loaded.book.movesAt(kHirateSfen);
    QCOMPARE(hMoves.size(), 2);
    QCOMPARE(hMoves[0].move, QStringLiteral("7g7f"));
    QCOMPARE(hMoves[0].nextMove, std::nullopt);
    QCOMPARE(hMoves[0].value, 120);
    QCOMPARE(hMoves[0].depth, 32);
    QCOMPARE(hMoves[0].frequency, 0);
    QVERIFY(hMoves[0].comment.isEmpty());
    QCOMPARE(hMoves[1].move, QStringLiteral("2g2f"));
    QCOMPARE(hMoves[1].value, -32768);
    QCOMPARE(hMoves[1].depth, 0);

    const QList<JosekiMove> aMoves = loaded.book.movesAt(after7g7f);
    QCOMPARE(aMoves.size(), 2);
    QCOMPARE(aMoves[0].move, QStringLiteral("3c3d"));
    QCOMPARE(aMoves[0].value, 32767);
    QCOMPARE(aMoves[0].depth, 65535);
    QCOMPARE(aMoves[1].move, QStringLiteral("8c8d"));
    QCOMPARE(aMoves[1].value, -45);
    QCOMPARE(aMoves[1].depth, 24);
    QCOMPARE(loaded.book.registeredSfen(richSfen), SfenUtils::normalizeSfenKey(richSfen) + QStringLiteral(" 15"));

    const QList<JosekiMove> rMoves = loaded.book.movesAt(richSfen);
    QCOMPARE(rMoves.size(), 3);
    QCOMPARE(rMoves[0].move, QStringLiteral("B*5e"));
    QCOMPARE(rMoves[1].move, QStringLiteral("G*5b"));
    QCOMPARE(rMoves[2].move, QStringLiteral("R*2h"));

    // 空の定跡の .ybb 保存・読み込み（32バイトヘッダーのみ）
    const QString emptyPath = tmpDir.filePath(QStringLiteral("empty.ybb"));
    JosekiBook emptyBook;
    const JosekiSaveResult emptySaved = JosekiBookFile::save(emptyPath, emptyBook);
    QVERIFY(emptySaved.success);
    QCOMPARE(emptySaved.savedCount, 0);
    QCOMPARE(QFileInfo(emptyPath).size(), 32);
    const JosekiLoadResult emptyLoaded = JosekiBookFile::load(emptyPath);
    QVERIFY(emptyLoaded.success);
    QVERIFY(emptyLoaded.book.isEmpty());
}

void TestJosekiBook::ybb_loadsWithoutDepthFlagAndAutoDetectsFormat()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    // flags = 0 (depth なし: 4バイト/手) の .ybb を手動構築
    const auto packed = YaneuraouPacked::packFromSfenKey(kHirateSfen.toUtf8());
    QVERIFY(packed.has_value());
    const auto move16 = YaneuraouPacked::encodeMove16(QStringLiteral("7g7f"));
    QVERIFY(move16.has_value());

    QByteArray raw;
    raw.append("YANE-BINBOOK-V1\0", 16);
    const auto appendU64 = [&raw](std::uint64_t v) {
        for (int i = 0; i < 8; ++i) raw.append(static_cast<char>((v >> (i * 8)) & 0xFFu));
    };
    const auto appendU16 = [&raw](std::uint16_t v) {
        raw.append(static_cast<char>(v & 0xFFu));
        raw.append(static_cast<char>((v >> 8) & 0xFFu));
    };
    appendU64(1); // record_count
    appendU64(0); // flags = 0 (no depth)
    raw.append(reinterpret_cast<const char *>(packed->data()), 32);
    appendU64(0); // moves_offset
    appendU16(1); // ply
    appendU16(1); // move_count
    appendU16(*move16);
    appendU16(static_cast<std::uint16_t>(static_cast<std::int16_t>(-250)));

    const QString noDepthPath = tmpDir.filePath(QStringLiteral("nodepth.ybb"));
    {
        QFile f(noDepthPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(raw), raw.size());
    }

    const JosekiLoadResult loaded = JosekiBookFile::load(noDepthPath);
    QVERIFY2(loaded.success, qPrintable(loaded.errorMessage));
    const QList<JosekiMove> moves = loaded.book.movesAt(kHirateSfen);
    QCOMPARE(moves.size(), 1);
    QCOMPARE(moves[0].move, QStringLiteral("7g7f"));
    QCOMPARE(moves[0].value, -250);
    QCOMPARE(moves[0].depth, 0);

    // 拡張子が .db でもマジックが YANE-BINBOOK-V1 なら .ybb として自動判別読み込みできる
    const QString disguisedPath = tmpDir.filePath(QStringLiteral("disguised.db"));
    {
        QFile f(disguisedPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(raw), raw.size());
    }
    QVERIFY(YaneuraouBinBookCodec::hasYbbMagic(disguisedPath));
    const JosekiLoadResult disguised = JosekiBookFile::load(disguisedPath);
    QVERIFY2(disguised.success, qPrintable(disguised.errorMessage));
    QCOMPARE(disguised.book.movesAt(kHirateSfen).constFirst().value, -250);

    // .ybb 形式との能力差（usedCapabilities & ~codec.capabilities()）の検証
    const JosekiCapabilities ybbCaps = JosekiBookFormatRegistry::instance().codecForSave(QStringLiteral("book.ybb")).capabilities();
    JosekiBook lossless;
    lossless.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 20, 0));
    QCOMPARE(lossless.usedCapabilities() & ~ybbCaps, JosekiCapabilities{});

    JosekiBook withNext = lossless;
    JosekiMove mNext = makeMove(QStringLiteral("7g7f"), 10, 20, 0);
    mNext.nextMove = QStringLiteral("3c3d");
    withNext.putMove(kHirateSfenWithPly, mNext);
    const JosekiCapabilities nextLoss = withNext.usedCapabilities() & ~ybbCaps;
    QVERIFY(nextLoss.testFlag(JosekiCapability::NextMove));
    QVERIFY(!nextLoss.testFlag(JosekiCapability::Frequency));
    QVERIFY(!nextLoss.testFlag(JosekiCapability::Comment));
    QVERIFY(!nextLoss.testFlag(JosekiCapability::MultiplePlies));

    JosekiBook withFreq = lossless;
    withFreq.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 20, 5));
    QVERIFY((withFreq.usedCapabilities() & ~ybbCaps).testFlag(JosekiCapability::Frequency));

    JosekiBook withComment = lossless;
    withComment.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 20, 0, QStringLiteral("メモ")));
    QVERIFY((withComment.usedCapabilities() & ~ybbCaps).testFlag(JosekiCapability::Comment));

    // 手数違いの同一局面登録を含む .db を読み込んだあと、.ybb に保存すると1レコードに統合される
    const QString multiPlyDb = tmpDir.filePath(QStringLiteral("multiply.db"));
    {
        QFile f(multiPlyDb);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("#YANEURAOU-DB2016 1.00\n");
        f.write("sfen lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1\n");
        f.write("7g7f 3c3d 10 20 0\n");
        f.write("sfen lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 3\n");
        f.write("2g2f none 5 16 0\n");
    }
    const JosekiLoadResult multiLoaded = JosekiBookFile::load(multiPlyDb);
    QVERIFY(multiLoaded.success);
    const JosekiCapabilities multiYbbLoss = multiLoaded.book.usedCapabilities() & ~ybbCaps;
    QVERIFY(multiYbbLoss.testFlag(JosekiCapability::MultiplePlies));
    QVERIFY(multiYbbLoss.testFlag(JosekiCapability::NextMove));

    const JosekiPositionLookup multiLookup = multiLoaded.book.lookupPosition(kHirateSfen + QStringLiteral(" 3"));
    QVERIFY(multiLookup.found);
    QCOMPARE(multiLookup.registeredSfen, kHirateSfen + QStringLiteral(" 3"));
    QCOMPARE(multiLookup.registeredPlies, (QList<int>{1, 3}));
    QCOMPARE(multiLookup.moves.size(), 1);
    QCOMPARE(multiLookup.moves.constFirst().move, QStringLiteral("2g2f"));

    const QString mergedYbb = tmpDir.filePath(QStringLiteral("merged.ybb"));
    QVERIFY(JosekiBookFile::save(mergedYbb, multiLoaded.book).success);
    const JosekiLoadResult mergedLoaded = JosekiBookFile::load(mergedYbb);
    QVERIFY(mergedLoaded.success);
    QCOMPARE(mergedLoaded.book.registeredPlies(kHirateSfen), QList<int>{1});
    const QList<JosekiMove> mergedMoves = mergedLoaded.book.movesAt(kHirateSfen);
    QCOMPARE(mergedMoves.size(), 2);
    QCOMPARE(mergedMoves[0].move, QStringLiteral("7g7f"));
    QCOMPARE(mergedMoves[1].move, QStringLiteral("2g2f"));
}

void TestJosekiBook::ybb_rejectsCorruptFilesAndOutOfRangeValues()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const auto writeBytes = [&](const QString &name, const QByteArray &data) {
        const QString path = tmpDir.filePath(name);
        QFile f(path);
        const bool opened = f.open(QIODevice::WriteOnly);
        Q_ASSERT(opened);
        f.write(data);
        return path;
    };

    // 1. 切り詰めヘッダー
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("short.ybb"), QByteArray("YANE-BINBOOK-V1"))).success);

    // 2. 不正マジック
    QByteArray badMagic(32, '\0');
    badMagic.replace(0, 15, "YANE-BINBOOK-V2");
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("badmagic.ybb"), badMagic)).success);

    // 3. 未知フラグ (flags = 2)
    QByteArray badFlags(32, '\0');
    badFlags.replace(0, 16, QByteArray("YANE-BINBOOK-V1\0", 16));
    badFlags[24] = 2;
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("badflags.ybb"), badFlags)).success);

    // 4. 切り詰めインデックス（record_count = 1 なのに 32 バイトしかない）
    QByteArray truncIndex(32, '\0');
    truncIndex.replace(0, 16, QByteArray("YANE-BINBOOK-V1\0", 16));
    truncIndex[16] = 1;
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("truncindex.ybb"), truncIndex)).success);

    // 5. 非ソート / 重複 packed_sfen
    const auto pHirate = YaneuraouPacked::packFromSfenKey(kHirateSfen.toUtf8());
    QVERIFY(pHirate.has_value());
    QByteArray dupIndex;
    dupIndex.append("YANE-BINBOOK-V1\0", 16);
    dupIndex.append(QByteArray("\x02\0\0\0\0\0\0\0", 8));
    dupIndex.append(QByteArray("\x00\0\0\0\0\0\0\0", 8));
    for (int i = 0; i < 2; ++i) {
        dupIndex.append(reinterpret_cast<const char *>(pHirate->data()), 32);
        dupIndex.append(QByteArray(8, '\0'));
        dupIndex.append(QByteArray("\x01\0\x00\0", 4));
    }
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("dup.ybb"), dupIndex)).success);

    // 6. 範囲外 moves_offset
    QByteArray badOffset;
    badOffset.append("YANE-BINBOOK-V1\0", 16);
    badOffset.append(QByteArray("\x01\0\0\0\0\0\0\0", 8));
    badOffset.append(QByteArray("\x00\0\0\0\0\0\0\0", 8));
    badOffset.append(reinterpret_cast<const char *>(pHirate->data()), 32);
    badOffset.append(QByteArray("\x10\0\0\0\0\0\0\0", 8)); // offset=16 なのに moves 領域は 0 bytes
    badOffset.append(QByteArray("\x01\0\x01\0", 4));
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("badoffset.ybb"), badOffset)).success);

    // 7. 範囲外の評価値・深さ・非 USI トークンの保存拒否
    {
        JosekiBook b;
        b.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 40000, 10, 0));
        QVERIFY(!JosekiBookFile::save(tmpDir.filePath(QStringLiteral("badval.ybb")), b).success);
    }
    {
        JosekiBook b;
        b.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, -1, 0));
        QVERIFY(!JosekiBookFile::save(tmpDir.filePath(QStringLiteral("baddepth.ybb")), b).success);
    }
    {
        JosekiBook b;
        b.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 70000, 0));
        QVERIFY(!JosekiBookFile::save(tmpDir.filePath(QStringLiteral("baddepth2.ybb")), b).success);
    }
    {
        JosekiBook b;
        b.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("not_usi"), 10, 10, 0));
        QVERIFY(!JosekiBookFile::save(tmpDir.filePath(QStringLiteral("badmove.ybb")), b).success);
    }

    // 8. CancelFlag の尊重
    JosekiBook valid;
    valid.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 10, 0));
    const QString cancelPath = tmpDir.filePath(QStringLiteral("cancel.ybb"));
    QVERIFY(JosekiBookFile::save(cancelPath, valid).success);
    CancelFlag canceled = makeCancelFlag();
    canceled->store(true, std::memory_order_relaxed);
    const JosekiLoadResult loadRes = JosekiBookFile::load(cancelPath, canceled);
    QVERIFY(!loadRes.success);
    QVERIFY(loadRes.canceled);
    const JosekiSaveResult saveRes = JosekiBookFile::save(tmpDir.filePath(QStringLiteral("cancel_out.ybb")), valid, canceled);
    QVERIFY(!saveRes.success);
    QVERIFY(saveRes.canceled);
}

void TestJosekiBook::bookFileHelpers_supportDbYbbAndSbk()
{
    QVERIFY(JosekiBookFile::isYbbSuffix(QStringLiteral("book.ybb")));
    QVERIFY(JosekiBookFile::isYbbSuffix(QStringLiteral("BOOK.YBB")));
    QVERIFY(!JosekiBookFile::isYbbSuffix(QStringLiteral("book.db")));
    QVERIFY(!JosekiBookFile::isYbbSuffix(QStringLiteral("book.sbk")));

    QVERIFY(JosekiBookFile::isSbkSuffix(QStringLiteral("book.sbk")));
    QVERIFY(JosekiBookFile::isSbkSuffix(QStringLiteral("BOOK.SBK")));
    QVERIFY(!JosekiBookFile::isSbkSuffix(QStringLiteral("book.db")));
    QVERIFY(!JosekiBookFile::isSbkSuffix(QStringLiteral("book.ybb")));

    QVERIFY(JosekiBookFile::isBinSuffix(QStringLiteral("book.bin")));
    QVERIFY(JosekiBookFile::isBinSuffix(QStringLiteral("BOOK.BIN")));
    QVERIFY(!JosekiBookFile::isBinSuffix(QStringLiteral("book.db")));
    QVERIFY(!JosekiBookFile::isBinSuffix(QStringLiteral("book.ybb")));

    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("book.db")));
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("book.DB")));
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("book.ybb")));
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("book.YBB")));
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("book.sbk")));
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("book.SBK")));
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("book.bin")));
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("book.BIN")));
    QVERIFY(!JosekiBookFile::hasBookSuffix(QStringLiteral("game.kif")));

    const QString dbFilter = JosekiBookFile::saveFilterFor(QStringLiteral("a.db"));
    const QString ybbFilter = JosekiBookFile::saveFilterFor(QStringLiteral("a.ybb"));
    const QString sbkFilter = JosekiBookFile::saveFilterFor(QStringLiteral("a.sbk"));
    QVERIFY(dbFilter.endsWith(QStringLiteral("(*.db)")));
    QVERIFY(ybbFilter.endsWith(QStringLiteral("(*.ybb)")));
    QVERIFY(sbkFilter.endsWith(QStringLiteral("(*.sbk)")));
    QCOMPARE(JosekiBookFile::pathForSaving(QStringLiteral("/tmp/out"), dbFilter), QStringLiteral("/tmp/out.db"));
    QCOMPARE(JosekiBookFile::pathForSaving(QStringLiteral("/tmp/out"), ybbFilter), QStringLiteral("/tmp/out.ybb"));
    QCOMPARE(JosekiBookFile::pathForSaving(QStringLiteral("/tmp/out"), sbkFilter), QStringLiteral("/tmp/out.sbk"));
    QCOMPARE(JosekiBookFile::pathForSaving(QStringLiteral("/tmp/out.ybb"), dbFilter), QStringLiteral("/tmp/out.ybb"));
    QCOMPARE(JosekiBookFile::pathForSaving(QStringLiteral("/tmp/out.sbk"), dbFilter), QStringLiteral("/tmp/out.sbk"));
    QCOMPARE(JosekiBookFile::pathForSaving(QStringLiteral("/tmp/out.db"), sbkFilter), QStringLiteral("/tmp/out.db"));
    QVERIFY(JosekiBookFile::fileFilter().contains(QStringLiteral("*.db")));
    QVERIFY(JosekiBookFile::fileFilter().contains(QStringLiteral("*.ybb")));
    QVERIFY(JosekiBookFile::fileFilter().contains(QStringLiteral("*.sbk")));
    QVERIFY(JosekiBookFile::fileFilter().contains(QStringLiteral("*.bin")));
    QVERIFY(JosekiBookFile::mergeFileFilter().contains(QStringLiteral("*.db")));
    QVERIFY(JosekiBookFile::mergeFileFilter().contains(QStringLiteral("*.ybb")));
    QVERIFY(JosekiBookFile::mergeFileFilter().contains(QStringLiteral("*.sbk")));
    QVERIFY(!JosekiBookFile::mergeFileFilter().contains(QStringLiteral("*.bin")));
    QVERIFY(JosekiBookFile::saveFileFilter().contains(QStringLiteral("*.db")));
    QVERIFY(JosekiBookFile::saveFileFilter().contains(QStringLiteral("*.ybb")));
    QVERIFY(JosekiBookFile::saveFileFilter().contains(QStringLiteral("*.sbk")));
    QVERIFY(!JosekiBookFile::saveFileFilter().contains(QStringLiteral("*.bin")));

    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    JosekiBook dummy;
    dummy.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 12, 3));
    const JosekiSaveResult binSave = JosekiBookFile::save(tmpDir.filePath(QStringLiteral("readonly.bin")), dummy);
    QVERIFY(!binSave.success);
    QVERIFY(!binSave.errorMessage.isEmpty());
}

// =============================================================
// SBK (.sbk / ShogiGUI) テスト
// =============================================================

void TestJosekiBook::sbkMove_encodeDecodeAndBitLayout()
{
    // 1. 先手通常移動: 平手から 7g7f（from=(7,7), to=(7,6), piece=BlackPawn(1), color=0）
    const Position hirate = Position::hirate();
    const auto u7g7f = UsiMove::parse(QStringLiteral("7g7f"));
    QVERIFY(u7g7f.has_value());
    const auto e7g7f = SbkMove::encode(hirate, *u7g7f);
    QVERIFY(e7g7f.has_value());
    const std::uint32_t expected7g7f = (1u << 24) | (7u << 12) | (6u << 8) | (7u << 4) | 7u;
    QCOMPARE(static_cast<std::uint32_t>(*e7g7f), expected7g7f);
    QVERIFY(*e7g7f > 0);
    QCOMPARE(SbkMove::decode(*e7g7f, Turn::Black), u7g7f);
    QVERIFY(!SbkMove::decode(*e7g7f, Turn::White).has_value());

    // 2. 後手通常移動: 7g7f の後の 3c3d（bit 31 = 1 なので int32_t は負数、piece = Pawn(1) | 0x10 = 0x11）
    Position after7g7f = hirate;
    QVERIFY(after7g7f.apply(*u7g7f));
    const auto u3c3d = UsiMove::parse(QStringLiteral("3c3d"));
    QVERIFY(u3c3d.has_value());
    const auto e3c3d = SbkMove::encode(after7g7f, *u3c3d);
    QVERIFY(e3c3d.has_value());
    const std::uint32_t expected3c3d = (1u << 31) | (0x11u << 24) | (3u << 12) | (4u << 8) | (3u << 4) | 3u;
    QCOMPARE(static_cast<std::uint32_t>(*e3c3d), expected3c3d);
    QVERIFY(*e3c3d < 0);
    QCOMPARE(SbkMove::decode(*e3c3d, Turn::White), u3c3d);
    QVERIFY(!SbkMove::decode(*e3c3d, Turn::Black).has_value());

    // 3. 成り＋成駒取り: 先手の角(8h -> 2b+) が後手の馬(+b, SBK=14) を取る
    const auto capPos = Position::fromSfen(QStringLiteral("4k4/7+b1/9/9/9/9/9/1B7/4K4 b - 1"));
    QVERIFY(capPos.has_value());
    const auto u8h2bP = UsiMove::parse(QStringLiteral("8h2b+"));
    QVERIFY(u8h2bP.has_value());
    const auto e8h2bP = SbkMove::encode(*capPos, *u8h2bP);
    QVERIFY(e8h2bP.has_value());
    const std::uint32_t expected8h2bP =
        (6u << 24) | (14u << 20) | (1u << 19) | (2u << 12) | (2u << 8) | (8u << 4) | 8u;
    QCOMPARE(static_cast<std::uint32_t>(*e8h2bP), expected8h2bP);
    QCOMPARE(SbkMove::decode(*e8h2bP, Turn::Black), u8h2bP);

    // 4. 成駒（馬=14, 龍=15, と=9, 成香=10, 成桂=11, 成銀=12）の移動
    const auto promPos = Position::fromSfen(QStringLiteral("4k4/9/9/9/+P+L+N+S+B+R3/9/9/9/4K4 b - 1"));
    QVERIFY(promPos.has_value());
    struct PromCase {
        const char *usi;
        std::uint32_t sbkPiece;
    };
    const PromCase promCases[] = {
        {"9e9d", 9u},
        {"8e8d", 10u},
        {"7e7d", 11u},
        {"6e6d", 12u},
        {"5e5d", 14u},
        {"4e4d", 15u},
    };
    for (const PromCase &pc : promCases) {
        const auto m = UsiMove::parse(QString::fromLatin1(pc.usi));
        QVERIFY(m.has_value());
        const auto enc = SbkMove::encode(*promPos, *m);
        QVERIFY2(enc.has_value(), pc.usi);
        QCOMPARE((static_cast<std::uint32_t>(*enc) >> 24) & 0x1Fu, pc.sbkPiece);
        QCOMPARE(SbkMove::decode(*enc, Turn::Black), m);
    }

    // 5. 先手・後手の全7種駒打ち
    struct DropCase {
        const char *usi;
        std::uint32_t sbkPiece;
    };
    const DropCase dropCases[] = {
        {"P*5e", 1u}, {"L*5e", 2u}, {"N*5e", 3u}, {"S*5e", 4u},
        {"G*5e", 5u}, {"B*5e", 6u}, {"R*5e", 7u},
    };
    const auto dropBlack = Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b RBGSNLP 1"));
    const auto dropWhite = Position::fromSfen(QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 w rbgsnlp 2"));
    QVERIFY(dropBlack.has_value() && dropWhite.has_value());
    for (const DropCase &dc : dropCases) {
        const auto m = UsiMove::parse(QString::fromLatin1(dc.usi));
        QVERIFY(m.has_value());
        const auto eb = SbkMove::encode(*dropBlack, *m);
        QVERIFY2(eb.has_value(), dc.usi);
        QCOMPARE(static_cast<std::uint32_t>(*eb), (dc.sbkPiece << 24) | (5u << 12) | (5u << 8));
        QCOMPARE(SbkMove::decode(*eb, Turn::Black), m);

        const auto ew = SbkMove::encode(*dropWhite, *m);
        QVERIFY2(ew.has_value(), dc.usi);
        QCOMPARE(static_cast<std::uint32_t>(*ew), (1u << 31) | ((dc.sbkPiece | 0x10u) << 24) | (5u << 12) | (5u << 8));
        QCOMPARE(SbkMove::decode(*ew, Turn::White), m);
    }

    // 6. 不正ケースの拒否
    QVERIFY(!SbkMove::encode(hirate, *UsiMove::parse(QStringLiteral("5e5d"))).has_value());   // 空升から移動
    QVERIFY(!SbkMove::encode(hirate, *UsiMove::parse(QStringLiteral("3c3d"))).has_value());   // 相手駒を移動
    QVERIFY(!SbkMove::encode(hirate, *UsiMove::parse(QStringLiteral("8h7g"))).has_value());   // 自駒を取る
    QVERIFY(!SbkMove::encode(hirate, *UsiMove::parse(QStringLiteral("5i5h+"))).has_value());  // 玉を成る
    QVERIFY(!SbkMove::encode(hirate, *UsiMove::parse(QStringLiteral("P*7g"))).has_value());   // 駒がある升に打つ
    QVERIFY(!SbkMove::encode(*dropBlack, *UsiMove::parse(QStringLiteral("P*5a"))).has_value()); // 行き所のない段に打つ

    // 破損ビットの復号拒否（欠番駒種13、色ビット不一致、片方だけ0のfrom、駒打ちに成り付き）
    QVERIFY(!SbkMove::decode(static_cast<std::int32_t>((13u << 24) | (5u << 12) | (5u << 8) | (5u << 4) | 6u), Turn::Black).has_value());
    QVERIFY(!SbkMove::decode(static_cast<std::int32_t>((0x11u << 24) | (5u << 12) | (5u << 8) | (5u << 4) | 6u), Turn::Black).has_value());
    QVERIFY(!SbkMove::decode(static_cast<std::int32_t>((1u << 24) | (5u << 12) | (5u << 8) | (5u << 4)), Turn::Black).has_value());
    QVERIFY(!SbkMove::decode(static_cast<std::int32_t>((1u << 24) | (1u << 19) | (5u << 12) | (5u << 8)), Turn::Black).has_value());
}

void TestJosekiBook::sbk_saveAndLoad_roundTripAndGraphStructures()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    // 1. 複数手ツリー＋手順前後（DAG合流）＋非連結ルート＋駒打ち・成り・駒取り
    const QString s0 = kHirateSfenWithPly;
    const QString s7g = Position::sfenAfter(s0, QStringLiteral("7g7f"));
    const QString s2g = Position::sfenAfter(s0, QStringLiteral("2g2f"));
    const QString s7g3c = Position::sfenAfter(s7g, QStringLiteral("3c3d"));
    const QString s2g8c = Position::sfenAfter(s2g, QStringLiteral("8c8d"));
    const QString s7g3c2g = Position::sfenAfter(s7g3c, QStringLiteral("2g2f"));
    const QString s2g8c7g = Position::sfenAfter(s2g8c, QStringLiteral("7g7f"));
    // 手順前後合流: 7g7f->3c3d->2g2f->8c8d == 2g2f->8c8d->7g7f->3c3d
    const QString mergedPos = Position::sfenAfter(s7g3c2g, QStringLiteral("8c8d"));
    QCOMPARE(SfenUtils::normalizeSfenKey(mergedPos),
             SfenUtils::normalizeSfenKey(Position::sfenAfter(s2g8c7g, QStringLiteral("3c3d"))));

    // 平手とは非連結の別ルート局面（駒打ち・成り＋駒取りを含む）
    const QString isolatedRoot = QStringLiteral("4k4/7+b1/9/9/9/9/9/1B7/4K4 b P 1");

    JosekiBook book;
    book.putMove(s0, makeMove(QStringLiteral("7g7f"), 50, 20, 120, QStringLiteral("角道")));
    book.putMove(s0, makeMove(QStringLiteral("2g2f"), 30, 18, 80));
    book.putMove(s7g, makeMove(QStringLiteral("3c3d"), -10, 16, 100));
    book.putMove(s2g, makeMove(QStringLiteral("8c8d"), 0, 14, 70));
    book.putMove(s7g3c, makeMove(QStringLiteral("2g2f"), 25, 22, 60));
    book.putMove(s2g8c, makeMove(QStringLiteral("7g7f"), 15, 20, 55));
    book.putMove(s7g3c2g, makeMove(QStringLiteral("8c8d"), -5, 19, 45));
    book.putMove(s2g8c7g, makeMove(QStringLiteral("3c3d"), -8, 19, 40));
    book.putMove(mergedPos, makeMove(QStringLiteral("2f2e"), 40, 24, 35)); // 遷移先はリーフ局面になる
    book.putMove(isolatedRoot, makeMove(QStringLiteral("8h2b+"), 200, 15, 12));
    book.putMove(isolatedRoot, makeMove(QStringLiteral("P*5e"), 100, 10, 0)); // Weight == 0 も保持される

    const QString sbkPath = tmpDir.filePath(QStringLiteral("tree_dag.sbk"));
    const JosekiSaveResult saved = JosekiBookFile::save(sbkPath, book);
    QVERIFY2(saved.success, qPrintable(saved.errorMessage));
    QCOMPARE(saved.savedCount, book.positionCount());

    const JosekiLoadResult loaded = JosekiBookFile::load(sbkPath);
    QVERIFY2(loaded.success, qPrintable(loaded.errorMessage));
    QCOMPARE(loaded.book.positionCount(), book.positionCount());

    // 重み（frequency）が完全一致し、.sbk 非対応項目は既定値になる
    const QList<JosekiMove> m0 = loaded.book.movesAt(s0);
    QCOMPARE(m0.size(), 2);
    QCOMPARE(m0[0].move, QStringLiteral("7g7f"));
    QCOMPARE(m0[0].frequency, 120);
    QCOMPARE(m0[0].value, 0);
    QCOMPARE(m0[0].depth, 0);
    QCOMPARE(m0[0].nextMove, std::nullopt);
    QVERIFY(m0[0].comment.isEmpty());
    QCOMPARE(m0[1].move, QStringLiteral("2g2f"));
    QCOMPARE(m0[1].frequency, 80);

    QCOMPARE(loaded.book.movesAt(s7g).constFirst().move, QStringLiteral("3c3d"));
    QCOMPARE(loaded.book.movesAt(s7g).constFirst().frequency, 100);
    QCOMPARE(loaded.book.movesAt(mergedPos).constFirst().move, QStringLiteral("2f2e"));
    QCOMPARE(loaded.book.movesAt(mergedPos).constFirst().frequency, 35);

    const QList<JosekiMove> mIso = loaded.book.movesAt(isolatedRoot);
    QCOMPARE(mIso.size(), 2);
    QCOMPARE(mIso[0].move, QStringLiteral("8h2b+"));
    QCOMPARE(mIso[0].frequency, 12);
    QCOMPARE(mIso[1].move, QStringLiteral("P*5e"));
    QCOMPARE(mIso[1].frequency, 0);

    // 2. 純粋な閉ループ（全ノードの入次数 >= 1、平手なし）でも全局面が復元される
    const QString c0 = QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b - 1");
    const QString c1 = Position::sfenAfter(c0, QStringLiteral("5i4i"));
    const QString c2 = Position::sfenAfter(c1, QStringLiteral("5a4a"));
    const QString c3 = Position::sfenAfter(c2, QStringLiteral("4i5i"));
    QCOMPARE(SfenUtils::normalizeSfenKey(Position::sfenAfter(c3, QStringLiteral("4a5a"))),
             SfenUtils::normalizeSfenKey(c0));

    JosekiBook cycleBook;
    cycleBook.putMove(c0, makeMove(QStringLiteral("5i4i"), 0, 0, 10));
    cycleBook.putMove(c1, makeMove(QStringLiteral("5a4a"), 0, 0, 20));
    cycleBook.putMove(c2, makeMove(QStringLiteral("4i5i"), 0, 0, 30));
    cycleBook.putMove(c3, makeMove(QStringLiteral("4a5a"), 0, 0, 40));

    const QString cyclePath = tmpDir.filePath(QStringLiteral("cycle.sbk"));
    QVERIFY2(JosekiBookFile::save(cyclePath, cycleBook).success, "cycle save failed");
    const JosekiLoadResult cycleLoaded = JosekiBookFile::load(cyclePath);
    QVERIFY2(cycleLoaded.success, qPrintable(cycleLoaded.errorMessage));
    QCOMPARE(cycleLoaded.book.positionCount(), 4);
    QCOMPARE(cycleLoaded.book.movesAt(c0).constFirst().frequency, 10);
    QCOMPARE(cycleLoaded.book.movesAt(c1).constFirst().frequency, 20);
    QCOMPARE(cycleLoaded.book.movesAt(c2).constFirst().frequency, 30);
    QCOMPARE(cycleLoaded.book.movesAt(c3).constFirst().frequency, 40);

    // 3. 空の定跡の保存・読み込み & 0 バイトの空 .sbk 読み込み
    const QString emptyPath = tmpDir.filePath(QStringLiteral("empty.sbk"));
    JosekiBook emptyBook;
    const JosekiSaveResult emptySaved = JosekiBookFile::save(emptyPath, emptyBook);
    QVERIFY(emptySaved.success);
    QCOMPARE(emptySaved.savedCount, 0);
    const JosekiLoadResult emptyLoaded = JosekiBookFile::load(emptyPath);
    QVERIFY(emptyLoaded.success);
    QVERIFY(emptyLoaded.book.isEmpty());

    const QString zeroPath = tmpDir.filePath(QStringLiteral("zero.sbk"));
    {
        QFile f(zeroPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
    }
    const JosekiLoadResult zeroLoaded = JosekiBookFile::load(zeroPath);
    QVERIFY(zeroLoaded.success);
    QVERIFY(zeroLoaded.book.isEmpty());

    // 4. .sbk 形式との能力差の検証と手数違い重複登録の統合
    const JosekiCapabilities sbkCaps = JosekiBookFormatRegistry::instance().codecForSave(QStringLiteral("book.sbk")).capabilities();
    JosekiBook lossless;
    lossless.putMove(s0, makeMove(QStringLiteral("7g7f"), 0, 0, 5));
    QCOMPARE(lossless.usedCapabilities() & ~sbkCaps, JosekiCapabilities{});

    JosekiBook withValue = lossless;
    withValue.putMove(s0, makeMove(QStringLiteral("7g7f"), -15, 0, 5));
    const JosekiCapabilities valueLoss = withValue.usedCapabilities() & ~sbkCaps;
    QVERIFY(valueLoss.testFlag(JosekiCapability::Value));
    QVERIFY(!valueLoss.testFlag(JosekiCapability::Depth));
    QVERIFY(!valueLoss.testFlag(JosekiCapability::NextMove));
    QVERIFY(!valueLoss.testFlag(JosekiCapability::Comment));
    QVERIFY(!valueLoss.testFlag(JosekiCapability::MultiplePlies));

    JosekiBook withDepth = lossless;
    withDepth.putMove(s0, makeMove(QStringLiteral("7g7f"), 0, 18, 5));
    QVERIFY((withDepth.usedCapabilities() & ~sbkCaps).testFlag(JosekiCapability::Depth));

    JosekiBook withNext = lossless;
    JosekiMove mNext = makeMove(QStringLiteral("7g7f"), 0, 0, 5);
    mNext.nextMove = QStringLiteral("3c3d");
    withNext.putMove(s0, mNext);
    QVERIFY((withNext.usedCapabilities() & ~sbkCaps).testFlag(JosekiCapability::NextMove));

    JosekiBook withComment = lossless;
    withComment.putMove(s0, makeMove(QStringLiteral("7g7f"), 0, 0, 5, QStringLiteral("メモ")));
    QVERIFY((withComment.usedCapabilities() & ~sbkCaps).testFlag(JosekiCapability::Comment));

    const QString multiPlyDb = tmpDir.filePath(QStringLiteral("multiply_sbk.db"));
    {
        QFile f(multiPlyDb);
        QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Text));
        f.write("#YANEURAOU-DB2016 1.00\n");
        f.write("sfen lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1\n");
        f.write("7g7f none 0 0 10\n");
        f.write("sfen lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 3\n");
        f.write("2g2f none 0 0 20\n");
    }
    const JosekiLoadResult multiLoaded = JosekiBookFile::load(multiPlyDb);
    QVERIFY(multiLoaded.success);
    QVERIFY((multiLoaded.book.usedCapabilities() & ~sbkCaps).testFlag(JosekiCapability::MultiplePlies));

    const QString mergedSbk = tmpDir.filePath(QStringLiteral("merged.sbk"));
    QVERIFY(JosekiBookFile::save(mergedSbk, multiLoaded.book).success);
    const JosekiLoadResult mergedLoaded = JosekiBookFile::load(mergedSbk);
    QVERIFY(mergedLoaded.success);
    QCOMPARE(mergedLoaded.book.registeredPlies(kHirateSfen), QList<int>{1});
    QCOMPARE(mergedLoaded.book.movesAt(kHirateSfen).size(), 2);
}

void TestJosekiBook::sbk_loadsShogiGuiAndShogiHomeWireVariants()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const auto appendVarint = [](QByteArray &out, std::uint64_t v) {
        while (v >= 0x80u) {
            out.append(static_cast<char>((v & 0x7Fu) | 0x80u));
            v >>= 7;
        }
        out.append(static_cast<char>(v));
    };
    const auto appendI32 = [&](QByteArray &out, std::uint32_t field, std::int32_t v) {
        appendVarint(out, (static_cast<std::uint64_t>(field) << 3) | 0u);
        appendVarint(out, static_cast<std::uint64_t>(static_cast<std::int64_t>(v)));
    };
    const auto appendU64 = [&](QByteArray &out, std::uint32_t field, std::uint64_t v) {
        appendVarint(out, (static_cast<std::uint64_t>(field) << 3) | 0u);
        appendVarint(out, v);
    };
    const auto appendBytes = [&](QByteArray &out, std::uint32_t field, const QByteArray &payload) {
        appendVarint(out, (static_cast<std::uint64_t>(field) << 3) | 2u);
        appendVarint(out, static_cast<std::uint64_t>(payload.size()));
        out.append(payload);
    };

    // 1. ShogiGUI / BookConv 風バイナリ:
    //    - BookStates[0] は Position を省略（平手初期局面とみなされる）
    //    - BoardKey / HandKey / Games / WonBlack / WonWhite / Comment / Evals / Evaluation を含む
    //    - 未知フィールド（wire types 0, 1, 2, 5）も含む
    //    - NextStateId = -1（遷移先なし）の手も含む
    const Position hirate = Position::hirate();
    const auto raw7g7f = SbkMove::encode(hirate, *UsiMove::parse(QStringLiteral("7g7f")));
    const auto raw2g2f = SbkMove::encode(hirate, *UsiMove::parse(QStringLiteral("2g2f")));
    QVERIFY(raw7g7f.has_value() && raw2g2f.has_value());
    Position after7g7f = hirate;
    QVERIFY(after7g7f.apply(*UsiMove::parse(QStringLiteral("7g7f"))));
    const auto raw3c3d = SbkMove::encode(after7g7f, *UsiMove::parse(QStringLiteral("3c3d")));
    QVERIFY(raw3c3d.has_value());

    QByteArray evalPayload;
    appendI32(evalPayload, 1u, 123);
    appendI32(evalPayload, 2u, 22);
    appendI32(evalPayload, 3u, 30);
    appendU64(evalPayload, 4u, 500000u);
    appendBytes(evalPayload, 5u, "7g7f 3c3d");
    appendBytes(evalPayload, 6u, "TestEngine");

    QByteArray move0;
    appendI32(move0, 1u, *raw7g7f);
    appendI32(move0, 2u, 2); // Good
    appendI32(move0, 3u, 77);
    appendI32(move0, 4u, 1);

    QByteArray move1;
    appendI32(move1, 1u, *raw2g2f);
    appendI32(move1, 2u, 1); // Forced
    appendI32(move1, 3u, 33);
    appendI32(move1, 4u, -1); // 遷移先なし

    QByteArray state0;
    appendI32(state0, 1u, 0);
    appendU64(state0, 2u, 0x123456789ABCDEF0ULL);
    appendU64(state0, 3u, 0xCAFEBABEu);
    appendI32(state0, 4u, 100);
    appendI32(state0, 5u, 55);
    appendI32(state0, 6u, 45);
    // field 7 (Position) を意図的に省略！
    appendBytes(state0, 8u, "局面コメント");
    appendBytes(state0, 9u, move0);
    appendBytes(state0, 9u, move1);
    appendBytes(state0, 10u, evalPayload);
    // 未知フィールド（wire 0, 1, 2, 5）
    appendU64(state0, 20u, 42u);
    appendVarint(state0, (21u << 3) | 1u);
    state0.append(QByteArray(8, '\x55'));
    appendBytes(state0, 22u, "extra");
    appendVarint(state0, (23u << 3) | 5u);
    state0.append(QByteArray(4, '\xAA'));

    QByteArray move2;
    appendI32(move2, 1u, *raw3c3d);
    appendI32(move2, 2u, 0);
    appendI32(move2, 3u, 44);
    appendI32(move2, 4u, -1);

    QByteArray state1;
    appendI32(state1, 1u, 1);
    appendBytes(state1, 9u, move2);

    QByteArray sbookGui;
    appendBytes(sbookGui, 1u, "AuthorName");
    appendBytes(sbookGui, 2u, "DescriptionText");
    appendBytes(sbookGui, 3u, state0);
    appendBytes(sbookGui, 3u, state1);

    const QString guiPath = tmpDir.filePath(QStringLiteral("shogigui_variant.sbk"));
    {
        QFile f(guiPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(sbookGui), sbookGui.size());
    }
    const JosekiLoadResult guiLoaded = JosekiBookFile::load(guiPath);
    QVERIFY2(guiLoaded.success, qPrintable(guiLoaded.errorMessage));
    QCOMPARE(guiLoaded.book.positionCount(), 2);
    QCOMPARE(guiLoaded.book.movesAt(kHirateSfen).size(), 2);
    QCOMPARE(guiLoaded.book.movesAt(kHirateSfen)[0].move, QStringLiteral("7g7f"));
    QCOMPARE(guiLoaded.book.movesAt(kHirateSfen)[0].frequency, 77);
    QCOMPARE(guiLoaded.book.movesAt(kHirateSfen)[1].move, QStringLiteral("2g2f"));
    QCOMPARE(guiLoaded.book.movesAt(kHirateSfen)[1].frequency, 33);
    const QString after7g7fSfen = Position::sfenAfter(kHirateSfenWithPly, QStringLiteral("7g7f"));
    QCOMPARE(guiLoaded.book.movesAt(after7g7fSfen).size(), 1);
    QCOMPARE(guiLoaded.book.movesAt(after7g7fSfen)[0].move, QStringLiteral("3c3d"));
    QCOMPARE(guiLoaded.book.movesAt(after7g7fSfen)[0].frequency, 44);

    // 2. ShogiHome proto3 風バイナリ（0 / 空文字列をすべて省略、NextStateId == 0 も省略される！）
    const QString loop0 = QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b - 1");
    const auto posLoop0 = Position::fromSfen(loop0);
    QVERIFY(posLoop0.has_value());
    const auto mLoop0 = SbkMove::encode(*posLoop0, *UsiMove::parse(QStringLiteral("5i4i")));
    Position posLoop1 = *posLoop0;
    QVERIFY(posLoop1.apply(*UsiMove::parse(QStringLiteral("5i4i"))));
    const auto mLoop1 = SbkMove::encode(posLoop1, *UsiMove::parse(QStringLiteral("5a4a")));
    Position posLoop2 = posLoop1;
    QVERIFY(posLoop2.apply(*UsiMove::parse(QStringLiteral("5a4a"))));
    const auto mLoop2 = SbkMove::encode(posLoop2, *UsiMove::parse(QStringLiteral("4i5i")));
    Position posLoop3 = posLoop2;
    QVERIFY(posLoop3.apply(*UsiMove::parse(QStringLiteral("4i5i"))));
    const auto mLoop3 = SbkMove::encode(posLoop3, *UsiMove::parse(QStringLiteral("4a5a")));
    QVERIFY(mLoop0 && mLoop1 && mLoop2 && mLoop3);

    QByteArray p3m0;
    appendI32(p3m0, 1u, *mLoop0);
    appendI32(p3m0, 4u, 1); // Weight=0 省略
    QByteArray p3s0;
    appendBytes(p3s0, 7u, loop0.toUtf8()); // Id=0 省略
    appendBytes(p3s0, 9u, p3m0);

    QByteArray p3m1;
    appendI32(p3m1, 1u, *mLoop1);
    appendI32(p3m1, 3u, 5);
    appendI32(p3m1, 4u, 2);
    QByteArray p3s1;
    appendI32(p3s1, 1u, 1);
    appendBytes(p3s1, 9u, p3m1);

    QByteArray p3m2;
    appendI32(p3m2, 1u, *mLoop2);
    appendI32(p3m2, 4u, 3);
    QByteArray p3s2;
    appendI32(p3s2, 1u, 2);
    appendBytes(p3s2, 9u, p3m2);

    QByteArray p3m3;
    appendI32(p3m3, 1u, *mLoop3);
    appendI32(p3m3, 3u, 9);
    // NextStateId == 0 を省略（proto3 エンコーダ仕様）
    QByteArray p3s3;
    appendI32(p3s3, 1u, 3);
    appendBytes(p3s3, 9u, p3m3);

    QByteArray sbookP3; // Author / Description も省略
    appendBytes(sbookP3, 3u, p3s0);
    appendBytes(sbookP3, 3u, p3s1);
    appendBytes(sbookP3, 3u, p3s2);
    appendBytes(sbookP3, 3u, p3s3);

    const QString p3Path = tmpDir.filePath(QStringLiteral("shogihome_proto3.sbk"));
    {
        QFile f(p3Path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(sbookP3), sbookP3.size());
    }
    const JosekiLoadResult p3Loaded = JosekiBookFile::load(p3Path);
    QVERIFY2(p3Loaded.success, qPrintable(p3Loaded.errorMessage));
    QCOMPARE(p3Loaded.book.positionCount(), 4);
    QCOMPARE(p3Loaded.book.movesAt(loop0).constFirst().frequency, 0);
    QCOMPARE(p3Loaded.book.movesAt(posLoop3.toSfen()).constFirst().frequency, 9);

    // 3. .db -> .sbk -> .ybb 形式間変換の検証
    const QString convYbb = tmpDir.filePath(QStringLiteral("from_sbk.ybb"));
    QVERIFY2(JosekiBookFile::save(convYbb, guiLoaded.book).success, "sbk->ybb failed");
    const JosekiLoadResult fromYbb = JosekiBookFile::load(convYbb);
    QVERIFY(fromYbb.success);
    QCOMPARE(fromYbb.book.positionCount(), 2);
}

void TestJosekiBook::sbk_rejectsCorruptFilesAndRespectsCancel()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const auto writeBytes = [&](const QString &name, const QByteArray &data) {
        const QString path = tmpDir.filePath(name);
        QFile f(path);
        const bool opened = f.open(QIODevice::WriteOnly);
        Q_ASSERT(opened);
        f.write(data);
        return path;
    };

    // 1. テキスト形式 (.db) を .sbk 拡張子で読ませると拒否される
    QVERIFY(!JosekiBookFile::load(
        writeBytes(QStringLiteral("text_as.sbk"), QByteArray("#YANEURAOU-DB2016 1.00\nsfen startpos\n"))).success);

    // 2. 切り詰め varint
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("trunc_varint.sbk"), QByteArray("\x80\x80", 2))).success);

    // 3. 10 バイト超過 varint
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("long_varint.sbk"), QByteArray(11, '\x80'))).success);

    // 4. 不正 wire type (3 = StartGroup)
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("bad_wire.sbk"), QByteArray("\x0B", 1))).success);

    // 5. 切り詰め length-delimited payload（field 3, len=100 だが本体 2 バイト）
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("trunc_len.sbk"), QByteArray("\x1A\x64\x08\x00", 4))).success);

    // 6. 既知フィールドの無い未知フィールドのみのバイナリ（field 99 varint=1）
    QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("unknown_only.sbk"), QByteArray("\x98\x06\x01", 3))).success);

    // 7. 範囲外の NextStateId（stateCount=1 に対して NextStateId=5）
    {
        const auto raw7g7f = SbkMove::encode(Position::hirate(), *UsiMove::parse(QStringLiteral("7g7f")));
        QVERIFY(raw7g7f.has_value());
        QByteArray mv;
        mv.append('\x08');
        std::uint64_t v = static_cast<std::uint64_t>(static_cast<std::int64_t>(*raw7g7f));
        while (v >= 0x80u) {
            mv.append(static_cast<char>((v & 0x7Fu) | 0x80u));
            v >>= 7;
        }
        mv.append(static_cast<char>(v));
        mv.append("\x20\x05", 2); // field 4 (NextStateId) = 5

        QByteArray st;
        st.append('\x4A');
        st.append(static_cast<char>(mv.size()));
        st.append(mv);

        QByteArray sb;
        sb.append('\x1A');
        sb.append(static_cast<char>(st.size()));
        sb.append(st);

        QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("bad_next_id.sbk"), sb)).success);
    }

    // 8. 不正な Position SFEN
    {
        QByteArray st;
        st.append('\x3A');
        const QByteArray badSfen("invalid-sfen");
        st.append(static_cast<char>(badSfen.size()));
        st.append(badSfen);
        QByteArray sb;
        sb.append('\x1A');
        sb.append(static_cast<char>(st.size()));
        sb.append(st);
        QVERIFY(!JosekiBookFile::load(writeBytes(QStringLiteral("bad_sfen.sbk"), sb)).success);
    }

    // 9. 保存拒否: 非 USI トークン・盤面矛盾手
    {
        JosekiBook b;
        b.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("resign"), 0, 0, 1));
        QVERIFY(!JosekiBookFile::save(tmpDir.filePath(QStringLiteral("non_usi.sbk")), b).success);
    }
    {
        JosekiBook b;
        b.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("5e5d"), 0, 0, 1)); // 空升から移動
        QVERIFY(!JosekiBookFile::save(tmpDir.filePath(QStringLiteral("empty_src.sbk")), b).success);
    }
    {
        JosekiBook b;
        b.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("3c3d"), 0, 0, 1)); // 先手番で後手の駒
        QVERIFY(!JosekiBookFile::save(tmpDir.filePath(QStringLiteral("opp_piece.sbk")), b).success);
    }

    // 10. CancelFlag の尊重
    JosekiBook valid;
    valid.putMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 0, 0, 10));
    const QString cancelPath = tmpDir.filePath(QStringLiteral("cancel.sbk"));
    QVERIFY(JosekiBookFile::save(cancelPath, valid).success);
    CancelFlag canceled = makeCancelFlag();
    canceled->store(true, std::memory_order_relaxed);
    const JosekiLoadResult loadRes = JosekiBookFile::load(cancelPath, canceled);
    QVERIFY(!loadRes.success);
    QVERIFY(loadRes.canceled);
    const JosekiSaveResult saveRes = JosekiBookFile::save(tmpDir.filePath(QStringLiteral("cancel_out.sbk")), valid, canceled);
    QVERIFY(!saveRes.success);
    QVERIFY(saveRes.canceled);
}

// =============================================================
// 読み取り専用・オンザフライ参照 & Apery (.bin) テスト
// =============================================================

namespace {

bool movesEqual(const QList<JosekiMove> &a, const QList<JosekiMove> &b)
{
    if (a.size() != b.size()) return false;
    for (qsizetype i = 0; i < a.size(); ++i) {
        if (a[i].move != b[i].move || a[i].nextMove != b[i].nextMove || a[i].value != b[i].value
            || a[i].depth != b[i].depth || a[i].frequency != b[i].frequency || a[i].comment != b[i].comment) {
            return false;
        }
    }
    return true;
}

struct AperyRecordSpec {
    std::uint64_t key = 0;
    std::uint16_t move16 = 0;
    std::uint16_t count = 0;
    std::int32_t score = 0;
};

QByteArray buildAperyBinBytes(QList<AperyRecordSpec> records, bool sortByKey = true)
{
    if (sortByKey) {
        std::stable_sort(records.begin(), records.end(), [](const AperyRecordSpec &a, const AperyRecordSpec &b) {
            return a.key < b.key;
        });
    }
    QByteArray out(records.size() * 16, Qt::Uninitialized);
    for (qsizetype i = 0; i < records.size(); ++i) {
        uchar *p = reinterpret_cast<uchar *>(out.data()) + i * 16;
        qToLittleEndian<quint64>(records[i].key, p + 0);
        qToLittleEndian<quint16>(records[i].move16, p + 8);
        qToLittleEndian<quint16>(records[i].count, p + 10);
        qToLittleEndian<qint32>(records[i].score, p + 12);
    }
    return out;
}

} // namespace

void TestJosekiBook::apery_zobristHashMatchesGoldenVectors()
{
    // 上流 HiraokaTakuya/apery の mt19937_64(5489) 定義と照合済みのゴールデンベクタ
    const Position hirate = Position::hirate();
    QCOMPARE(AperyBookCodec::hash(hirate), static_cast<std::uint64_t>(0xeebe8ee7e1ad7e15ULL));
    QCOMPARE(AperyBookCodec::hashFromSfen(kHirateSfenWithPly),
             std::optional<std::uint64_t>(0xeebe8ee7e1ad7e15ULL));

    const QString after7g7f = Position::sfenAfter(kHirateSfenWithPly, QStringLiteral("7g7f"));
    QCOMPARE(AperyBookCodec::hashFromSfen(after7g7f),
             std::optional<std::uint64_t>(0x3e7b1f82567220d5ULL));

    const QString handsBlack = QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b 2R1B3G2S2N2L5Prb 1");
    QCOMPARE(AperyBookCodec::hashFromSfen(handsBlack),
             std::optional<std::uint64_t>(0x2d8f4eba89a1c2aeULL));

    const QString handsWhiteProm =
        QStringLiteral("+P+L+N+Sk+B+R1G/9/9/9/9/9/9/9/+p+l+n+sKg3 w RBGSNL8P2g1s3n4l10p 50");
    QCOMPARE(AperyBookCodec::hashFromSfen(handsWhiteProm),
             std::optional<std::uint64_t>(0x2f600df4299d00c2ULL));

    // 不正 SFEN は nullopt
    QVERIFY(!AperyBookCodec::hashFromSfen(QStringLiteral("invalid-sfen")).has_value());

    // 16bit 指し手の往復変換（通常・成り・全7種駒打ち）
    const QStringList normalMoves = {
        QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("1a9i"), QStringLiteral("9i1a"),
        QStringLiteral("8h2b+"), QStringLiteral("2c2b+"),
    };
    for (const QString &usi : normalMoves) {
        const auto enc = AperyBookCodec::encodeMove16(usi);
        QVERIFY2(enc.has_value(), qPrintable(usi));
        QCOMPARE(AperyBookCodec::decodeMove16(*enc), std::optional<QString>(usi));
    }

    // Apery 駒打ち順序: P=81, L=82, N=83, S=84, B=85, R=86, G=87（YBB/PieceKind の G/B/R 順と異なる点を確認）
    const struct {
        const char *usi;
        std::uint16_t expectedFrom;
    } dropCases[] = {
        {"P*5e", 81}, {"L*5e", 82}, {"N*5e", 83}, {"S*5e", 84},
        {"B*5e", 85}, {"R*5e", 86}, {"G*5e", 87},
    };
    const std::uint16_t to5e = (5 - 1) * 9 + (5 - 1); // 40
    for (const auto &dc : dropCases) {
        const auto enc = AperyBookCodec::encodeMove16(QString::fromLatin1(dc.usi));
        QVERIFY2(enc.has_value(), dc.usi);
        QCOMPARE(*enc, static_cast<std::uint16_t>((dc.expectedFrom << 7) | to5e));
        QCOMPARE(AperyBookCodec::decodeMove16(*enc), std::optional<QString>(QString::fromLatin1(dc.usi)));
    }

    // 不正指し手の拒否
    QVERIFY(!AperyBookCodec::encodeMove16(QStringLiteral("P*5e+")).has_value());
    QVERIFY(!AperyBookCodec::encodeMove16(QStringLiteral("resign")).has_value());
    QVERIFY(!AperyBookCodec::decodeMove16(static_cast<std::uint16_t>(0x8000u)).has_value());             // bit 15 立
    QVERIFY(!AperyBookCodec::decodeMove16(static_cast<std::uint16_t>((88u << 7) | to5e)).has_value());    // from 範囲外
    QVERIFY(!AperyBookCodec::decodeMove16(static_cast<std::uint16_t>((10u << 7) | 81u)).has_value());     // to 範囲外
    QVERIFY(!AperyBookCodec::decodeMove16(static_cast<std::uint16_t>((1u << 14) | (81u << 7) | to5e)).has_value()); // 打ち成り
}

void TestJosekiBook::apery_onTheFlyLoadSearchPickAndExpand()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const QString s0 = kHirateSfenWithPly;
    const QString s7g = Position::sfenAfter(s0, QStringLiteral("7g7f"));
    const QString s7g3c = Position::sfenAfter(s7g, QStringLiteral("3c3d"));
    const QString sDrop = QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b G 1");

    const auto k0 = AperyBookCodec::hashFromSfen(s0);
    const auto k7g = AperyBookCodec::hashFromSfen(s7g);
    const auto k7g3c = AperyBookCodec::hashFromSfen(s7g3c);
    const auto kDrop = AperyBookCodec::hashFromSfen(sDrop);
    QVERIFY(k0 && k7g && k7g3c && kDrop);

    const QList<AperyRecordSpec> specs = {
        {*k0, *AperyBookCodec::encodeMove16(QStringLiteral("7g7f")), 120, 45},
        {*k0, *AperyBookCodec::encodeMove16(QStringLiteral("2g2f")), 80, 60},
        {*k7g, *AperyBookCodec::encodeMove16(QStringLiteral("3c3d")), 90, -25},
        {*k7g, *AperyBookCodec::encodeMove16(QStringLiteral("8c8d")), 90, -10}, // 同頻度で評価値が高い方が leadingMove
        {*k7g3c, *AperyBookCodec::encodeMove16(QStringLiteral("2g2f")), 50, 30},
        {*kDrop, *AperyBookCodec::encodeMove16(QStringLiteral("G*5e")), 15, 250},
    };
    const QString binPath = tmpDir.filePath(QStringLiteral("apery_sample.bin"));
    {
        QFile f(binPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(buildAperyBinBytes(specs)), specs.size() * 16);
    }

    const JosekiLoadResult loaded = JosekiBookFile::load(binPath);
    QVERIFY2(loaded.success, qPrintable(loaded.errorMessage));
    QVERIFY(loaded.isReadOnly());
    QVERIFY(loaded.book.isEmpty());
    QVERIFY(loaded.readOnlySource != nullptr);
    QVERIFY(!loaded.readOnlySource->isEmpty());
    QVERIFY(!loaded.readOnlySource->positionCount().has_value());

    // 局面照合（SFEN / Position 両方）
    QVERIFY(loaded.readOnlySource->contains(s0));
    const QList<JosekiMove> m0 = loaded.readOnlySource->movesAt(s0);
    QCOMPARE(m0.size(), 2);
    QCOMPARE(m0[0].move, QStringLiteral("7g7f"));
    QCOMPARE(m0[0].frequency, 120);
    QCOMPARE(m0[0].value, 45);
    QCOMPARE(m0[0].depth, 0);
    QCOMPARE(m0[0].nextMove, std::nullopt);
    QVERIFY(m0[0].comment.isEmpty());
    QCOMPARE(m0[1].move, QStringLiteral("2g2f"));
    QCOMPARE(m0[1].frequency, 80);
    QCOMPARE(m0[1].value, 60);
    QVERIFY(movesEqual(loaded.readOnlySource->movesAt(Position::hirate()), m0));

    // leadingMove（頻度優先、同頻度なら評価値優先）
    QCOMPARE(loaded.readOnlySource->leadingMove(s0), QStringLiteral("7g7f"));
    QCOMPARE(loaded.readOnlySource->leadingMove(s7g), QStringLiteral("8c8d"));
    QVERIFY(loaded.readOnlySource->hasMove(sDrop, QStringLiteral("G*5e")));
    QCOMPARE(loaded.readOnlySource->movesAt(sDrop).constFirst().value, 250);
    QVERIFY(!loaded.readOnlySource->contains(Position::sfenAfter(s0, QStringLiteral("5g5f"))));
    QVERIFY(loaded.readOnlySource->movesAt(Position::sfenAfter(s0, QStringLiteral("5g5f"))).isEmpty());

    // JosekiBookView 経由で JosekiMovePicker / JosekiLines が透過動作する
    const JosekiBookView view(loaded.readOnlySource);
    QVERIFY(view.isReadOnly());
    QVERIFY(!view.isEmpty());

    JosekiPlayOptions playOpts;
    playOpts.enabled = true;
    playOpts.method = JosekiPlayOptions::FirstMove;
    playOpts.maxPly = 20;
    QRandomGenerator rng(12345u);
    const auto picked = JosekiMovePicker::pick(view, s0, playOpts, rng);
    QVERIFY(picked.has_value());
    QCOMPARE(picked->move.move, QStringLiteral("7g7f"));
    QCOMPARE(qRound(picked->ratioPercent), 60);

    JosekiLines::ExpandOptions expOpts;
    expOpts.maxPlies = 4;
    expOpts.maxMovesPerPosition = 2;
    const JosekiLines::ExpandResult expanded = JosekiLines::expand(view, s0, 1, std::nullopt, expOpts);
    QCOMPARE(expanded.moveCount, 5); // 7g7f, 3c3d, 2g2f, 8c8d, 2g2f(from s0)

    const QStringList sfens = {s0, s7g, s7g3c};
    QCOMPARE(JosekiLines::firstDeviation(view, sfens, {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("2g2f")}),
             std::nullopt);
    QCOMPARE(JosekiLines::firstDeviation(view, sfens, {QStringLiteral("7g7f"), QStringLiteral("3c3d"), QStringLiteral("5g5f")}),
             std::optional<int>(2));

    // loadInMemory（マージ用）は .bin を明示拒否する
    const JosekiLoadResult inMem = JosekiBookFile::loadInMemory(binPath);
    QVERIFY(!inMem.success);
    QVERIFY(!inMem.errorMessage.isEmpty());

    // 0 バイトの空 .bin は空の読み取り専用定跡として開ける
    const QString emptyBin = tmpDir.filePath(QStringLiteral("empty.bin"));
    {
        QFile f(emptyBin);
        QVERIFY(f.open(QIODevice::WriteOnly));
    }
    const JosekiLoadResult emptyRes = JosekiBookFile::load(emptyBin);
    QVERIFY(emptyRes.success);
    QVERIFY(emptyRes.isReadOnly());
    QVERIFY(emptyRes.readOnlySource->isEmpty());

    // 破損・非ソート・不正指し手・CancelFlag の検証
    const QString badSize = tmpDir.filePath(QStringLiteral("bad_size.bin"));
    {
        QFile f(badSize);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QByteArray(15, '\0'));
    }
    QVERIFY(!JosekiBookFile::load(badSize).success);

    const QString unsortedBin = tmpDir.filePath(QStringLiteral("unsorted.bin"));
    {
        QFile f(unsortedBin);
        QVERIFY(f.open(QIODevice::WriteOnly));
        const QList<AperyRecordSpec> badOrder = {
            {0x2000ULL, *AperyBookCodec::encodeMove16(QStringLiteral("7g7f")), 10, 0},
            {0x1000ULL, *AperyBookCodec::encodeMove16(QStringLiteral("2g2f")), 10, 0},
        };
        f.write(buildAperyBinBytes(badOrder, false));
    }
    QVERIFY(!JosekiBookFile::load(unsortedBin).success);

    const QString badMoveBin = tmpDir.filePath(QStringLiteral("bad_move.bin"));
    {
        QFile f(badMoveBin);
        QVERIFY(f.open(QIODevice::WriteOnly));
        const QList<AperyRecordSpec> badMove = {
            {0x1000ULL, static_cast<std::uint16_t>(0x8000u), 10, 0},
        };
        f.write(buildAperyBinBytes(badMove, false));
    }
    QVERIFY(!JosekiBookFile::load(badMoveBin).success);

    CancelFlag canceled = makeCancelFlag();
    canceled->store(true, std::memory_order_relaxed);
    const JosekiLoadResult cancelRes = JosekiBookFile::load(binPath, canceled);
    QVERIFY(!cancelRes.success);
    QVERIFY(cancelRes.canceled);
}

void TestJosekiBook::ybb_onTheFlyMatchesInMemoryAndRespectsThreshold()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const auto restoreThreshold = qScopeGuard([] {
        JosekiBookFile::setOnTheFlyThresholdBytesForTesting(0);
    });

    const QString s0 = kHirateSfenWithPly;
    const QString s7g = Position::sfenAfter(s0, QStringLiteral("7g7f"));
    const QString s7g3c = Position::sfenAfter(s7g, QStringLiteral("3c3d"));
    const QString s2g = Position::sfenAfter(s0, QStringLiteral("2g2f"));
    const QString sDrop = QStringLiteral("4k4/9/9/9/9/9/9/9/4K4 b P 1");
    const QStringList allSfens = {s0, s7g, s7g3c, s2g, sDrop};

    JosekiBook seed;
    seed.putMove(s0, makeMove(QStringLiteral("7g7f"), 55, 22, 0));
    seed.putMove(s0, makeMove(QStringLiteral("2g2f"), 40, 20, 0));
    seed.putMove(s7g, makeMove(QStringLiteral("3c3d"), -15, 18, 0));
    seed.putMove(s7g, makeMove(QStringLiteral("8c8d"), -5, 19, 0));
    seed.putMove(s7g3c, makeMove(QStringLiteral("2g2f"), 30, 21, 0));
    seed.putMove(s2g, makeMove(QStringLiteral("8c8d"), -10, 16, 0));
    seed.putMove(sDrop, makeMove(QStringLiteral("P*5e"), 120, 14, 0));

    const QString ybbPath = tmpDir.filePath(QStringLiteral("sample_otf.ybb"));
    QVERIFY2(JosekiBookFile::save(ybbPath, seed).success, "save ybb failed");

    // 既定閾値（64MB）以下は通常の編集可能インメモリ読み込み
    const JosekiLoadResult memLoaded = JosekiBookFile::load(ybbPath);
    QVERIFY(memLoaded.success);
    QVERIFY(!memLoaded.isReadOnly());

    // 閾値を 1 バイトにすると自動でオンザフライ読み取り専用へ切り替わる
    JosekiBookFile::setOnTheFlyThresholdBytesForTesting(1);
    const JosekiLoadResult otfLoaded = JosekiBookFile::load(ybbPath);
    QVERIFY2(otfLoaded.success, qPrintable(otfLoaded.errorMessage));
    QVERIFY(otfLoaded.isReadOnly());
    QVERIFY(otfLoaded.book.isEmpty());
    QVERIFY(otfLoaded.readOnlySource != nullptr);
    QCOMPARE(otfLoaded.readOnlySource->positionCount(), std::optional<int>(memLoaded.book.positionCount()));

    // 全局面でインメモリと完全一致
    for (const QString &sfen : allSfens) {
        QCOMPARE(otfLoaded.readOnlySource->contains(sfen), memLoaded.book.contains(sfen));
        QVERIFY2(movesEqual(otfLoaded.readOnlySource->movesAt(sfen), memLoaded.book.movesAt(sfen)), qPrintable(sfen));
        const auto pos = Position::fromSfen(sfen);
        QVERIFY(pos.has_value());
        QVERIFY(movesEqual(otfLoaded.readOnlySource->movesAt(*pos), memLoaded.book.movesAt(*pos)));
        QCOMPARE(otfLoaded.readOnlySource->registeredSfen(sfen), memLoaded.book.registeredSfen(sfen));
        QCOMPARE(otfLoaded.readOnlySource->registeredPlies(sfen), memLoaded.book.registeredPlies(sfen));
        QCOMPARE(otfLoaded.readOnlySource->leadingMove(sfen), memLoaded.book.leadingMove(sfen));
    }
    const QString absent = Position::sfenAfter(s0, QStringLiteral("5g5f"));
    QVERIFY(!otfLoaded.readOnlySource->contains(absent));
    QVERIFY(otfLoaded.readOnlySource->movesAt(absent).isEmpty());

    // loadInMemory は閾値を超えていても編集可能インメモリで読む（マージ用）
    const JosekiLoadResult inMemOverThreshold = JosekiBookFile::loadInMemory(ybbPath);
    QVERIFY(inMemOverThreshold.success);
    QVERIFY(!inMemOverThreshold.isReadOnly());
    QCOMPARE(inMemOverThreshold.book.positionCount(), memLoaded.book.positionCount());

    // JosekiBookView 経由で MovePicker / JosekiLines が動作
    const JosekiBookView view(otfLoaded.readOnlySource);
    JosekiPlayOptions playOpts;
    playOpts.enabled = true;
    playOpts.method = JosekiPlayOptions::ByValue;
    playOpts.valueDiff = 0;
    QRandomGenerator rng(7u);
    const auto picked = JosekiMovePicker::pick(view, s0, playOpts, rng);
    QVERIFY(picked.has_value());
    QCOMPARE(picked->move.move, QStringLiteral("7g7f"));

    JosekiLines::ExpandOptions expOpts;
    expOpts.maxPlies = 3;
    expOpts.maxMovesPerPosition = 2;
    QCOMPARE(JosekiLines::expand(view, s0, 1, std::nullopt, expOpts).moveCount,
             JosekiLines::expand(memLoaded.book, s0, 1, std::nullopt, expOpts).moveCount);

    // flags = 0（深さなし 4B Move レコード）の .ybb もオンザフライで正しく読める
    const QString noDepthPath = tmpDir.filePath(QStringLiteral("nodepth_otf.ybb"));
    {
        const auto packed = YaneuraouPacked::packFromSfenKey(kHirateSfen.toUtf8());
        const auto move16 = YaneuraouPacked::encodeMove16(QStringLiteral("7g7f"));
        QVERIFY(packed.has_value() && move16.has_value());
        QByteArray raw;
        raw.append("YANE-BINBOOK-V1\0", 16);
        const auto appendU64 = [&raw](std::uint64_t v) {
            for (int i = 0; i < 8; ++i) raw.append(static_cast<char>((v >> (i * 8)) & 0xFFu));
        };
        const auto appendU16 = [&raw](std::uint16_t v) {
            raw.append(static_cast<char>(v & 0xFFu));
            raw.append(static_cast<char>((v >> 8) & 0xFFu));
        };
        appendU64(1); // record_count
        appendU64(0); // flags = 0 (no depth)
        raw.append(reinterpret_cast<const char *>(packed->data()), 32);
        appendU64(0); // moves_offset
        appendU16(1); // ply
        appendU16(1); // move_count
        appendU16(*move16);
        appendU16(static_cast<std::uint16_t>(static_cast<std::int16_t>(55)));

        QFile dst(noDepthPath);
        QVERIFY(dst.open(QIODevice::WriteOnly));
        QCOMPARE(dst.write(raw), raw.size());
    }
    const JosekiLoadResult noDepthOtf = YaneuraouBinBookCodec::openOnTheFly(noDepthPath);
    QVERIFY2(noDepthOtf.success, qPrintable(noDepthOtf.errorMessage));
    QVERIFY(noDepthOtf.isReadOnly());
    QCOMPARE(noDepthOtf.readOnlySource->movesAt(s0).constFirst().move, QStringLiteral("7g7f"));
    QCOMPARE(noDepthOtf.readOnlySource->movesAt(s0).constFirst().value, 55);
    QCOMPARE(noDepthOtf.readOnlySource->movesAt(s0).constFirst().depth, 0);

    // 破損 .ybb とキャンセルの拒否
    const QString badYbb = tmpDir.filePath(QStringLiteral("bad.ybb"));
    {
        QFile f(badYbb);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("NOT-YBB-HEADER");
    }
    QVERIFY(!YaneuraouBinBookCodec::openOnTheFly(badYbb).success);

    CancelFlag canceled = makeCancelFlag();
    canceled->store(true, std::memory_order_relaxed);
    const JosekiLoadResult cancelRes = YaneuraouBinBookCodec::openOnTheFly(ybbPath, canceled);
    QVERIFY(!cancelRes.success);
    QVERIFY(cancelRes.canceled);
}

void TestJosekiBook::db_onTheFlyMatchesInMemoryAndHandlesMultiPlyAndUnsorted()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());
    const auto restoreThreshold = qScopeGuard([] {
        JosekiBookFile::setOnTheFlyThresholdBytesForTesting(0);
    });

    // 1. BOM + CRLF + 連続手数違いブロック + コメント行 + インラインコメントを含む昇順ソート済み .db
    const QString sHirate = kHirateSfen;
    const QString sAfter7g = SfenUtils::normalizeSfenKey(Position::sfenAfter(kHirateSfenWithPly, QStringLiteral("7g7f")));
    const QString sAfter2g = SfenUtils::normalizeSfenKey(Position::sfenAfter(kHirateSfenWithPly, QStringLiteral("2g2f")));
    const QString sAfter7g3c = SfenUtils::normalizeSfenKey(
        Position::sfenAfter(Position::sfenAfter(kHirateSfenWithPly, QStringLiteral("7g7f")), QStringLiteral("3c3d")));

    struct Block {
        QString key;
        QByteArray body;
    };
    QList<Block> blocks = {
        {sHirate,
         "sfen " + sHirate.toUtf8() + " 1\r\n"
         "7g7f 3c3d 40 20 100 角道\r\n"
         "#補足行1\r\n"
         "2g2f none 25 18 50\r\n"
         "sfen " + sHirate.toUtf8() + " 3\r\n"
         "5g5f none 10 15 20 3手目の登録\r\n"
         "sfen " + sHirate.toUtf8() + " 1\r\n"
         "7g7f 8c8d 999 99 999 重複は無視\r\n"
         "6g6f none 5 12 10\r\n"},
        {sAfter7g,
         "sfen " + sAfter7g.toUtf8() + " 2\r\n"
         "3c3d 2g2f -10 19 80\r\n"
         "8c8d none -5 19 80\r\n"},
        {sAfter2g,
         "sfen " + sAfter2g.toUtf8() + " 2\r\n"
         "8c8d 2f2e -12 17 60\r\n"},
        {sAfter7g3c,
         "sfen " + sAfter7g3c.toUtf8() + " 3\r\n"
         "2g2f 8c8d 35 21 70\r\n"},
    };
    std::sort(blocks.begin(), blocks.end(), [](const Block &a, const Block &b) { return a.key < b.key; });

    const QString sortedDb = tmpDir.filePath(QStringLiteral("sorted_otf.db"));
    {
        QFile f(sortedDb);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("\xEF\xBB\xBF#YANEURAOU-DB2016 1.00\r\n");
        for (const Block &b : blocks) f.write(b.body);
    }

    const JosekiLoadResult memRes = YaneuraouBookCodec::load(sortedDb);
    QVERIFY2(memRes.success, qPrintable(memRes.errorMessage));

    JosekiBookFile::setOnTheFlyThresholdBytesForTesting(1);
    const JosekiLoadResult otfRes = JosekiBookFile::load(sortedDb);
    QVERIFY2(otfRes.success, qPrintable(otfRes.errorMessage));
    QVERIFY(otfRes.isReadOnly());
    QVERIFY(otfRes.readOnlySource != nullptr);
    QVERIFY(!otfRes.readOnlySource->positionCount().has_value());

    const QStringList queries = {
        sHirate + QStringLiteral(" 1"),
        sHirate + QStringLiteral(" 3"),
        sHirate + QStringLiteral(" 9"), // 該当手数なし -> 最初の登録（ply 1）を返す
        sAfter7g + QStringLiteral(" 2"),
        sAfter2g + QStringLiteral(" 2"),
        sAfter7g3c + QStringLiteral(" 3"),
        Position::sfenAfter(kHirateSfenWithPly, QStringLiteral("5g5f")), // 未登録
    };
    for (const QString &q : queries) {
        QCOMPARE(otfRes.readOnlySource->contains(q), memRes.book.contains(q));
        QCOMPARE(otfRes.readOnlySource->registeredPlies(q), memRes.book.registeredPlies(q));
        QCOMPARE(otfRes.readOnlySource->registeredSfen(q), memRes.book.registeredSfen(q));
        QVERIFY2(movesEqual(otfRes.readOnlySource->movesAt(q), memRes.book.movesAt(q)), qPrintable(q));
        QCOMPARE(otfRes.readOnlySource->leadingMove(q), memRes.book.leadingMove(q));
    }

    // 2. 非ソート .db は openOnTheFly が notSorted=true で拒否し、512MB 以下なら load() が自動でインメモリへフォールバックする
    const QString unsortedDb = tmpDir.filePath(QStringLiteral("unsorted.db"));
    {
        QFile f(unsortedDb);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#YANEURAOU-DB2016 1.00\n");
        // 逆順（blocks.last() -> blocks.first()）
        f.write(blocks.constLast().body);
        f.write(blocks.constFirst().body);
    }
    bool notSorted = false;
    const JosekiLoadResult directUnsorted = YaneuraouBookCodec::openOnTheFly(unsortedDb, {}, &notSorted);
    QVERIFY(!directUnsorted.success);
    QVERIFY(notSorted);

    const JosekiLoadResult fallbackRes = JosekiBookFile::load(unsortedDb);
    QVERIFY2(fallbackRes.success, qPrintable(fallbackRes.errorMessage));
    QVERIFY(!fallbackRes.isReadOnly());
    QVERIFY(fallbackRes.book.contains(sHirate + QStringLiteral(" 1")));

    // 3. 実データ（Shidare/book/shidare_book.db、3,711 局面）が存在すれば全件オンザフライ vs インメモリ完全一致照合
    const QString realBookPath = QStringLiteral(SOURCE_DIR "/Shidare/book/shidare_book.db");
    if (QFileInfo::exists(realBookPath)) {
        const JosekiLoadResult realMem = YaneuraouBookCodec::load(realBookPath);
        QVERIFY2(realMem.success, qPrintable(realMem.errorMessage));
        const JosekiLoadResult realOtf = YaneuraouBookCodec::openOnTheFly(realBookPath);
        QVERIFY2(realOtf.success, qPrintable(realOtf.errorMessage));
        QVERIFY(realOtf.isReadOnly());

        QFile rf(realBookPath);
        QVERIFY(rf.open(QIODevice::ReadOnly));
        int verifiedCount = 0;
        while (!rf.atEnd()) {
            const QByteArray raw = rf.readLine().trimmed();
            if (!raw.startsWith("sfen ")) continue;
            const QString sfen = QString::fromUtf8(raw.mid(5).trimmed());
            QVERIFY2(realOtf.readOnlySource->contains(sfen), qPrintable(sfen));
            QVERIFY2(movesEqual(realOtf.readOnlySource->movesAt(sfen), realMem.book.movesAt(sfen)), qPrintable(sfen));
            QCOMPARE(realOtf.readOnlySource->registeredPlies(sfen), realMem.book.registeredPlies(sfen));
            QCOMPARE(realOtf.readOnlySource->leadingMove(sfen), realMem.book.leadingMove(sfen));
            ++verifiedCount;
        }
        QVERIFY(verifiedCount >= 3000);
    }
}

void TestJosekiBook::securityRegressions_limitsDeadSquaresSymlinkAndIntMin()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    // 1. L1: .ybb PackedSfen::unpack は行き所のない駒（1段目の先手歩）を拒否する
    {
        // 平手の 1a (sq=0) にある後手香を先手歩へ置換したような不正配置を構築
        // 平手では 1a は後手香だが、SFEN から直接 1段目先手歩の pack が弾かれること、および unpack も弾くことを確認
        const QByteArray deadPawnSfen = "Pnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPP1/1B5R1/LNSGKGSNL b -";
        const auto packed = YaneuraouPacked::packFromSfenKey(deadPawnSfen);
        if (packed.has_value()) {
            QByteArray unpackedKey;
            QVERIFY(!YaneuraouPacked::unpackToSfenKey(*packed, unpackedKey));
        }
    }

    // 2. H1 / H3: .db の 4 KiB 超コメントは切り詰められ、1 MiB 超の改行付き行は確実に拒否される
    {
        const QString commentDb = tmpDir.filePath(QStringLiteral("comment_cap.db"));
        {
            QFile f(commentDb);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#YANEURAOU-DB2016 1.00\n");
            f.write("sfen " + kHirateSfen.toUtf8() + " 1\n");
            f.write("7g7f 3c3d 10 15 100\n");
            f.write("#" + QByteArray(6000, 'C') + "\n");
        }
        const JosekiLoadResult memRes = YaneuraouBookCodec::load(commentDb);
        QVERIFY2(memRes.success, qPrintable(memRes.errorMessage));
        QCOMPARE(memRes.book.movesAt(kHirateSfenWithPly).size(), 1);
        QVERIFY(memRes.book.movesAt(kHirateSfenWithPly).constFirst().comment.size() <= 4096);

        const JosekiLoadResult otfRes = YaneuraouBookCodec::openOnTheFly(commentDb);
        QVERIFY2(otfRes.success, qPrintable(otfRes.errorMessage));
        QCOMPARE(otfRes.readOnlySource->movesAt(kHirateSfenWithPly).size(), 1);
        QVERIFY(otfRes.readOnlySource->movesAt(kHirateSfenWithPly).constFirst().comment.size() <= 4096);

        // H1: kMaxBookLineBytes (1 MiB) 超過 + 改行付き行が readLine off-by-one をすり抜けずに拒否される
        const QString oversizedLineDb = tmpDir.filePath(QStringLiteral("oversized_line.db"));
        {
            QFile f(oversizedLineDb);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#YANEURAOU-DB2016 1.00\n");
            f.write("sfen " + kHirateSfen.toUtf8() + " 1\n");
            f.write("#" + QByteArray(1024 * 1024 + 64, 'X') + "\n");
        }
        QVERIFY(!YaneuraouBookCodec::load(oversizedLineDb).success);

        // H3: .db の sfen 行に "moves ..." を埋め込んだ展開攻撃は拒否される
        const QString movesSfenDb = tmpDir.filePath(QStringLiteral("sfen_moves.db"));
        {
            QFile f(movesSfenDb);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#YANEURAOU-DB2016 1.00\n");
            f.write("sfen startpos moves 7g7f 3c3d\n");
            f.write("2g2f none 0 0 1\n");
        }
        const JosekiLoadResult movesRes = YaneuraouBookCodec::load(movesSfenDb);
        QVERIFY(movesRes.book.isEmpty());

        // L-4: .db の不正・長大な move トークンは拒否し、不正な nextMove は破棄する（load / openOnTheFly 双方）
        const QString badMoveDb = tmpDir.filePath(QStringLiteral("bad_move_token.db"));
        {
            QFile f(badMoveDb);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#YANEURAOU-DB2016 1.00\n");
            f.write("sfen " + kHirateSfen.toUtf8() + " 1\n");
            f.write(QByteArray(4096, 'Z') + " none 10 10 1\n");
            f.write("7g7f " + QByteArray(1024, 'Q') + " 20 12 5\n");
            f.write("bad_token 3c3d 1 1 1\n");
        }
        const JosekiLoadResult badMem = YaneuraouBookCodec::load(badMoveDb);
        QVERIFY2(badMem.success, qPrintable(badMem.errorMessage));
        const QList<JosekiMove> memMoves = badMem.book.movesAt(kHirateSfenWithPly);
        QCOMPARE(memMoves.size(), 1);
        QCOMPARE(memMoves.constFirst().move, QStringLiteral("7g7f"));
        QVERIFY(!memMoves.constFirst().nextMove.has_value());

        const JosekiLoadResult badOtf = YaneuraouBookCodec::openOnTheFly(badMoveDb);
        QVERIFY2(badOtf.success, qPrintable(badOtf.errorMessage));
        const QList<JosekiMove> otfMoves = badOtf.readOnlySource->movesAt(kHirateSfenWithPly);
        QCOMPARE(otfMoves.size(), 1);
        QCOMPARE(otfMoves.constFirst().move, QStringLiteral("7g7f"));
        QVERIFY(!otfMoves.constFirst().nextMove.has_value());
    }

    // 3. H2 / M3: .ybb の 1 局面 move_count 上限超過を拒否する
    {
        const QString hugeMoveCountYbb = tmpDir.filePath(QStringLiteral("huge_moves.ybb"));
        const auto packed = YaneuraouPacked::packFromSfenKey(kHirateSfen.toUtf8());
        const auto move16 = YaneuraouPacked::encodeMove16(QStringLiteral("7g7f"));
        QVERIFY(packed.has_value() && move16.has_value());
        constexpr std::uint16_t kTooMany = 2000;
        QByteArray raw;
        raw.append("YANE-BINBOOK-V1\0", 16);
        const auto appendU64 = [&raw](std::uint64_t v) {
            for (int i = 0; i < 8; ++i) raw.append(static_cast<char>((v >> (i * 8)) & 0xFFu));
        };
        const auto appendU16 = [&raw](std::uint16_t v) {
            raw.append(static_cast<char>(v & 0xFFu));
            raw.append(static_cast<char>((v >> 8) & 0xFFu));
        };
        appendU64(1);
        appendU64(0);
        raw.append(reinterpret_cast<const char *>(packed->data()), 32);
        appendU64(0);
        appendU16(1);
        appendU16(kTooMany);
        for (std::uint16_t i = 0; i < kTooMany; ++i) {
            appendU16(*move16);
            appendU16(static_cast<std::uint16_t>(i));
        }
        QFile f(hugeMoveCountYbb);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(raw), raw.size());
        f.close();

        QVERIFY(!YaneuraouBinBookCodec::load(hugeMoveCountYbb).success);
        const JosekiLoadResult otf = YaneuraouBinBookCodec::openOnTheFly(hugeMoveCountYbb);
        if (otf.success) {
            QVERIFY(otf.readOnlySource->movesAt(kHirateSfenWithPly).size() <= 1024);
        }
    }

    // 4. H4: Apery .bin オンザフライの重複レコード大量投入で上限走査して即復帰する
    {
        const QString dupBin = tmpDir.filePath(QStringLiteral("dup_apery.bin"));
        const auto pos = Position::fromSfen(kHirateSfenWithPly);
        QVERIFY(pos.has_value());
        const quint64 key = AperyBookCodec::hash(*pos);
        const auto move16 = YaneuraouPacked::encodeMove16(QStringLiteral("7g7f"));
        QVERIFY(move16.has_value());
        QByteArray raw;
        raw.reserve(5000 * 16);
        for (int i = 0; i < 5000; ++i) {
            char rec[16];
            qToLittleEndian<quint64>(key, reinterpret_cast<uchar *>(rec));
            qToLittleEndian<quint16>(*move16, reinterpret_cast<uchar *>(rec + 8));
            qToLittleEndian<quint16>(1u, reinterpret_cast<uchar *>(rec + 10));
            qToLittleEndian<qint32>(10, reinterpret_cast<uchar *>(rec + 12));
            raw.append(rec, 16);
        }
        QFile f(dupBin);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(raw), raw.size());
        f.close();

        const JosekiLoadResult binOtf = AperyBookCodec::openOnTheFly(dupBin);
        QVERIFY2(binOtf.success, qPrintable(binOtf.errorMessage));
        const QList<JosekiMove> moves = binOtf.readOnlySource->movesAt(*pos);
        QCOMPARE(moves.size(), 1);
    }

    // 5. H5: .sbk の positionUtf8 長超過（> 512 バイト）を拒否する
    {
        const QString bigPosSbk = tmpDir.filePath(QStringLiteral("big_pos.sbk"));
        QByteArray statePayload;
        // field 7 (positionUtf8), wire type 2 (length-delimited): tag = (7<<3)|2 = 0x3a
        statePayload.append(char(0x3a));
        // varint 600 = 0xd8 0x04
        statePayload.append(char(0xd8));
        statePayload.append(char(0x04));
        statePayload.append(QByteArray(600, 'A'));
        QByteArray root;
        // field 3 (states), wire type 2: tag = (3<<3)|2 = 0x1a
        root.append(char(0x1a));
        const int len = static_cast<int>(statePayload.size());
        root.append(static_cast<char>((len & 0x7f) | 0x80));
        root.append(static_cast<char>(len >> 7));
        root.append(statePayload);
        QFile f(bigPosSbk);
        QVERIFY(f.open(QIODevice::WriteOnly));
        QCOMPARE(f.write(root), root.size());
        f.close();

        QVERIFY(!ShogiGuiBookCodec::load(bigPosSbk).success);
    }

    // 6. L3: INT_MIN 評価値の絶対値・符号反転が UB を起こさず安全に処理される
    {
        QCOMPARE(JosekiBookSession::valueOf(UsiScore::cp(std::numeric_limits<int>::min())),
                 std::numeric_limits<int>::min());
        const int minMate = JosekiBookSession::valueOf(UsiScore::mate(std::numeric_limits<int>::min()));
        QCOMPARE(minMate, 0);
    }

#ifdef Q_OS_UNIX
    // 7. M1: 定跡保存はシンボリックリンク先を上書きせず拒否する
    {
        const QString target = tmpDir.filePath(QStringLiteral("victim.db"));
        {
            QFile f(target);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("KEEP-ME");
        }
        const QString link = tmpDir.filePath(QStringLiteral("book_link.db"));
        QVERIFY(QFile::link(target, link));

        JosekiBook book;
        book.putMove(kHirateSfen, makeMove(QStringLiteral("7g7f"), 10, 5, 1));
        QVERIFY(!JosekiBookFile::save(link, book).success);

        QFile verify(target);
        QVERIFY(verify.open(QIODevice::ReadOnly));
        QCOMPARE(verify.readAll(), QByteArray("KEEP-ME"));
    }
#endif
}

void TestJosekiBook::session_undoRestoresEditsDeletesAndCleanState()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("undo_test.db"));

    JosekiBookSession session;
    QVERIFY(!session.canUndo());
    QVERIFY(session.undoText().isEmpty());

    // 1) 追加・編集・削除（最後の1手を消して局面消滅）→ 保存後の clean point 追跡
    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 20, 5, QStringLiteral("初手"))));
    QVERIFY(session.canUndo());
    QVERIFY(session.isModified());
    QVERIFY(session.save(path));
    QVERIFY(!session.isModified());
    // 保存後も Undo 履歴は残る
    QVERIFY(session.canUndo());

    // 2) 編集 → 削除 → Undo で削除・編集を順番に元へ戻すと保存時点（isModified == false）へ復帰
    JosekiMove edited = makeMove(QStringLiteral("7g7f"), 99, 30, 8, QStringLiteral("編集後"));
    edited.nextMove = QStringLiteral("3c3d");
    QVERIFY(session.updateMove(kHirateSfenWithPly, edited));
    QVERIFY(session.isModified());
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().value, 99);

    QVERIFY(session.removeMove(kHirateSfenWithPly, QStringLiteral("7g7f")));
    QVERIFY(session.isEmpty());
    QCOMPARE(session.undoText(), QStringLiteral("定跡手の削除"));

    QVERIFY(session.undo()); // 削除を取り消し → 編集後の状態へ
    QCOMPARE(session.movesAt(kHirateSfenWithPly).size(), 1);
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().value, 99);
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().comment, QStringLiteral("編集後"));
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().nextMove.value_or(QString()), QStringLiteral("3c3d"));
    QVERIFY(session.isModified());

    QVERIFY(session.undo()); // 編集を取り消し → 保存時点へ戻るため isModified == false
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().value, 10);
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().comment, QStringLiteral("初手"));
    QVERIFY(!session.isModified());

    QVERIFY(session.undo()); // 保存前の追加まで戻すとファイルと異なるため再び isModified == true
    QVERIFY(session.isEmpty());
    QVERIFY(session.isModified());
    QVERIFY(!session.canUndo());

    // 3) 並び替え・ソート・Undo グループ（複数操作を1回の Undo で戻す）
    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 10, 5)));
    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("2g2f"), 50, 10, 2)));
    QVERIFY(session.moveMoveTo(kHirateSfenWithPly, QStringLiteral("2g2f"), 0));
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().move, QStringLiteral("2g2f"));
    QVERIFY(session.undo());
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().move, QStringLiteral("7g7f"));

    QVERIFY(session.sortMoves(kHirateSfenWithPly, JosekiBook::SortKey::Value));
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().move, QStringLiteral("2g2f"));
    QVERIFY(session.undo());
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().move, QStringLiteral("7g7f"));

    session.beginUndoGroup(QStringLiteral("まとめ登録"));
    QCOMPARE(session.registerEnginePv(kHirateSfenWithPly, {QStringLiteral("5g5f"), QStringLiteral("3c3d")},
                                      UsiScore::cp(15), 18),
             JosekiBookSession::EngineRegistration::Added);
    QCOMPARE(session.registerEnginePv(kHirateSfenWithPly, {QStringLiteral("7g7f"), QStringLiteral("8c8d")},
                                      UsiScore::cp(42), 22),
             JosekiBookSession::EngineRegistration::Updated);
    session.endUndoGroup();
    QCOMPARE(session.movesAt(kHirateSfenWithPly).size(), 3);
    QCOMPARE(session.undoText(), QStringLiteral("まとめ登録"));
    QVERIFY(session.undo());
    QCOMPARE(session.movesAt(kHirateSfenWithPly).size(), 2);
    QCOMPARE(session.movesAt(kHirateSfenWithPly).constFirst().value, 10);

    // 4) newBook() / startLoad() で Undo 履歴がクリアされる
    session.newBook();
    QVERIFY(!session.canUndo());
    QVERIFY(!session.isModified());
}

void TestJosekiBook::session_undoPastSavedDepthInvalidatesCleanPointAndGroupDefersSignals()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("undo_branch.db"));

    JosekiBookSession session;
    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 10, 1)));
    QVERIFY(session.startSave(path));
    QTRY_VERIFY_WITH_TIMEOUT(!session.isBusy(), 5000);
    QVERIFY(!session.isModified()); // saved depth = 1

    // 保存時点より前に Undo（depth = 0）してから別の変更を積む（depth = 1 になるが保存内容とは異なる）
    QVERIFY(session.undo());
    QVERIFY(session.isModified());
    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("2g2f"), 20, 10, 1)));
    QVERIFY(session.isModified()); // 旧 saved depth = 1 と一致しても clean 扱いにしてはいけない

    // もう1手積んで Undo しても、やはり保存時点とは別分岐なので isModified は true のまま
    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("5g5f"), 30, 10, 1)));
    QVERIFY(session.undo());
    QVERIFY(session.isModified());

    // Undo グループ中は contentChanged を遅延させ、endUndoGroup() で 1 回だけ通知する
    QSignalSpy contentSpy(&session, &JosekiBookSession::contentChanged);
    session.beginUndoGroup(QStringLiteral("一括変更"));
    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("3g3f"), 5, 8, 1)));
    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("4g4f"), 6, 8, 1)));
    QCOMPARE(contentSpy.count(), 0);
    session.endUndoGroup();
    QCOMPARE(contentSpy.count(), 1);
    QCOMPARE(session.movesAt(kHirateSfenWithPly).size(), 3);
    QVERIFY(session.undo());
    QCOMPARE(session.movesAt(kHirateSfenWithPly).size(), 1);
}

void TestJosekiBook::session_editingKeepsBookDetachedWithoutFullCopy()
{
    JosekiBookSession session;
    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 10, 12, 3)));
    QVERIFY(session.isEditableBookDetachedForTesting());

    QVERIFY(session.addMove(kHirateSfenWithPly, makeMove(QStringLiteral("2g2f"), 25, 14, 2)));
    QVERIFY(session.isEditableBookDetachedForTesting());

    QVERIFY(session.updateMove(kHirateSfenWithPly, makeMove(QStringLiteral("7g7f"), 15, 16, 4)));
    QVERIFY(session.isEditableBookDetachedForTesting());

    QVERIFY(session.moveMoveTo(kHirateSfenWithPly, QStringLiteral("2g2f"), 0));
    QVERIFY(session.isEditableBookDetachedForTesting());

    QVERIFY(session.sortMoves(kHirateSfenWithPly, JosekiBook::SortKey::Frequency));
    QVERIFY(session.isEditableBookDetachedForTesting());

    QVERIFY(session.removeMove(kHirateSfenWithPly, QStringLiteral("2g2f")));
    QVERIFY(session.isEditableBookDetachedForTesting());

    QVERIFY(session.undo());
    QVERIFY(session.isEditableBookDetachedForTesting());

    // snapshot() 生存中のみ一時的に CoW 共有し、破棄後は単独所有（detached）へ戻る
    {
        const JosekiBookView view = session.snapshot();
        QCOMPARE(view.movesAt(kHirateSfenWithPly).size(), 2);
        QVERIFY(!session.isEditableBookDetachedForTesting());
    }
    QVERIFY(session.isEditableBookDetachedForTesting());
}

void TestJosekiBook::db_onTheFlyMultibyteCommentMatchesInMemoryWithoutReplacementChar()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dbPath = dir.filePath(QStringLiteral("multibyte_comment.db"));

    // 1 行目コメントで上限付近まで埋め、2 行目の長い 3 バイト日本語コメントで境界切断を誘発する
    const QString headComment(JosekiBookLimits::kMaxCommentChars - 4, QChar(u'あ'));
    const QString tailComment(200, QChar(u'漢'));
    {
        QFile file(dbPath);
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        QByteArray content;
        content += "#YANEURAOU-DB2016 1.00\n";
        content += "sfen " + kHirateSfenWithPly.toUtf8() + "\n";
        content += "7g7f 3c3d 10 20 5\n";
        content += "#" + headComment.toUtf8() + "\n";
        content += "#" + tailComment.toUtf8() + "\n";
        QCOMPARE(file.write(content), content.size());
    }

    const JosekiLoadResult inMem = JosekiBookFile::loadInMemory(dbPath);
    QVERIFY2(inMem.success, qPrintable(inMem.errorMessage));
    const QList<JosekiMove> inMemMoves = inMem.book.movesAt(kHirateSfenWithPly);
    QCOMPARE(inMemMoves.size(), 1);

    JosekiBookFile::setOnTheFlyThresholdBytesForTesting(1);
    const auto resetThreshold = qScopeGuard([]() {
        JosekiBookFile::setOnTheFlyThresholdBytesForTesting(0);
    });
    const JosekiLoadResult otf = JosekiBookFile::load(dbPath);
    QVERIFY2(otf.success, qPrintable(otf.errorMessage));
    QVERIFY(otf.readOnlySource != nullptr);
    const QList<JosekiMove> otfMoves = otf.readOnlySource->movesAt(kHirateSfenWithPly);
    QCOMPARE(otfMoves.size(), 1);

    // マルチバイト文字の途中切断による U+FFFD が発生せず、全件読込とオンザフライが完全一致すること
    QVERIFY(!inMemMoves.constFirst().comment.contains(QChar(0xFFFD)));
    QVERIFY(!otfMoves.constFirst().comment.contains(QChar(0xFFFD)));
    QCOMPARE(otfMoves.constFirst().comment.size(), JosekiBookLimits::kMaxCommentChars);
    QCOMPARE(otfMoves.constFirst().comment, inMemMoves.constFirst().comment);
}

void TestJosekiBook::josekiBookFile_filtersAndSuffixesFollowRegistry()
{
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("a.db")));
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("a.YBB")));
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("a.sbk")));
    QVERIFY(JosekiBookFile::hasBookSuffix(QStringLiteral("a.bin")));
    QVERIFY(!JosekiBookFile::hasBookSuffix(QStringLiteral("a.kif")));
    QVERIFY(JosekiBookFile::isYbbSuffix(QStringLiteral("a.ybb")));
    QVERIFY(JosekiBookFile::isSbkSuffix(QStringLiteral("a.sbk")));
    QVERIFY(JosekiBookFile::isBinSuffix(QStringLiteral("a.bin")));

    QCOMPARE(JosekiBookFile::fileFilter(),
             QStringLiteral("定跡ファイル (*.db *.ybb *.sbk *.bin);;やねうら王定跡ファイル (*.db);;"
                            "やねうら王バイナリ定跡ファイル (*.ybb);;ShogiGUI定跡ファイル (*.sbk);;"
                            "Apery定跡ファイル (*.bin);;すべてのファイル (*)"));
    QCOMPARE(JosekiBookFile::mergeFileFilter(),
             QStringLiteral("定跡ファイル (*.db *.ybb *.sbk);;やねうら王定跡ファイル (*.db);;"
                            "やねうら王バイナリ定跡ファイル (*.ybb);;ShogiGUI定跡ファイル (*.sbk);;"
                            "すべてのファイル (*)"));
    QCOMPARE(JosekiBookFile::saveFileFilter(),
             QStringLiteral("やねうら王定跡ファイル (*.db);;やねうら王バイナリ定跡ファイル (*.ybb);;"
                            "ShogiGUI定跡ファイル (*.sbk);;すべてのファイル (*)"));
    QCOMPARE(JosekiBookFile::saveFilterFor(QStringLiteral("foo.ybb")),
             QStringLiteral("やねうら王バイナリ定跡ファイル (*.ybb)"));
    QCOMPARE(JosekiBookFile::saveFilterFor(QStringLiteral("foo.sbk")),
             QStringLiteral("ShogiGUI定跡ファイル (*.sbk)"));
    QCOMPARE(JosekiBookFile::saveFilterFor(QStringLiteral("foo.bin")),
             QStringLiteral("やねうら王定跡ファイル (*.db)"));
    QCOMPARE(JosekiBookFile::pathForSaving(QStringLiteral("book"), QStringLiteral("ShogiGUI定跡ファイル (*.sbk)")),
             QStringLiteral("book.sbk"));
    QCOMPARE(JosekiBookFile::pathForSaving(QStringLiteral("book"), QStringLiteral("やねうら王バイナリ定跡ファイル (*.ybb)")),
             QStringLiteral("book.ybb"));
    QCOMPARE(JosekiBookFile::pathForSaving(QStringLiteral("book"), QStringLiteral("すべてのファイル (*)")),
             QStringLiteral("book.db"));
}

void TestJosekiBook::ybb_saveEnforcesPerPositionMoveLimit()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    const auto makeDistinctUsiMove = [](int idx) -> QString {
        const int fromSq = idx / 80;
        int toSq = idx % 80;
        if (toSq >= fromSq) ++toSq;
        QString usi;
        usi.reserve(4);
        usi.append(QLatin1Char(static_cast<char>('1' + fromSq / 9)));
        usi.append(QLatin1Char(static_cast<char>('a' + fromSq % 9)));
        usi.append(QLatin1Char(static_cast<char>('1' + toSq / 9)));
        usi.append(QLatin1Char(static_cast<char>('a' + toSq % 9)));
        return usi;
    };

    JosekiBook book;
    for (int i = 0; i < JosekiBookLimits::kMaxMovesPerPosition; ++i) {
        book.putMove(kHirateSfenWithPly, makeMove(makeDistinctUsiMove(i), i, 10, 0));
    }

    // 上限ちょうど（1024手）は .ybb 保存でき、読み込みとも整合する
    const QString exactPath = tmpDir.filePath(QStringLiteral("exact_1024.ybb"));
    const JosekiSaveResult exactSaved = YaneuraouBinBookCodec::save(exactPath, book);
    QVERIFY2(exactSaved.success, qPrintable(exactSaved.errorMessage));
    QCOMPARE(exactSaved.savedCount, 1);

    const JosekiLoadResult exactLoaded = YaneuraouBinBookCodec::load(exactPath);
    QVERIFY2(exactLoaded.success, qPrintable(exactLoaded.errorMessage));
    QCOMPARE(exactLoaded.book.movesAt(kHirateSfen).size(),
             static_cast<qsizetype>(JosekiBookLimits::kMaxMovesPerPosition));

    // 上限超過（1025手）は .ybb 保存時にエラーで拒否される
    book.putMove(kHirateSfenWithPly, makeMove(makeDistinctUsiMove(JosekiBookLimits::kMaxMovesPerPosition), 0, 10, 0));
    const QString overPath = tmpDir.filePath(QStringLiteral("over_1025.ybb"));
    const JosekiSaveResult overSaved = YaneuraouBinBookCodec::save(overPath, book);
    QVERIFY(!overSaved.success);
    QVERIFY(!overSaved.errorMessage.isEmpty());
    QVERIFY(!overSaved.errorMessage.contains(QStringLiteral("Joseki book exceeds")));
    QCOMPARE(overSaved.errorMessage,
             QStringLiteral("1局面の指し手数が .ybb 形式の上限（%1手）を超えています。")
                 .arg(JosekiBookLimits::kMaxMovesPerPosition));
    QVERIFY(!QFileInfo::exists(overPath));
}

void TestJosekiBook::limitExceededErrors_useLocalizedMessages()
{
    QTemporaryDir tmpDir;
    QVERIFY(tmpDir.isValid());

    // 1. ファイルサイズ上限超過（openReadOnly / readBounded）
    {
        constexpr qint64 kOneMiB = qint64(1024) * 1024;
        const QString bigPath = tmpDir.filePath(QStringLiteral("over_1mib.db"));
        {
            QFile f(bigPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QVERIFY(f.resize(kOneMiB + 1));
        }

        QFile opened;
        qint64 outSize = 0;
        QString openErr;
        QVERIFY(!JosekiRegularFile::openReadOnly(bigPath, kOneMiB, opened, outSize, &openErr));
        QCOMPARE(openErr, JosekiBookLimits::fileSizeExceededMessage(kOneMiB, bigPath));
        QVERIFY(!openErr.contains(QStringLiteral("Joseki book exceeds")));
        QVERIFY(openErr.contains(QStringLiteral("1 MB")));
        QVERIFY(openErr.contains(bigPath));

        QByteArray buf;
        bool canceled = false;
        QString readErr;
        QVERIFY(!JosekiRegularFile::readBounded(bigPath, kOneMiB, {}, buf, canceled, readErr));
        QVERIFY(!canceled);
        QCOMPARE(readErr, JosekiBookLimits::fileSizeExceededMessage(kOneMiB, bigPath));
        QVERIFY(!readErr.contains(QStringLiteral("Joseki book exceeds")));
    }

    // 2. 1行長上限超過（.db 読み込み）
    {
        const QString linePath = tmpDir.filePath(QStringLiteral("over_line.db"));
        {
            QFile f(linePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("#YANEURAOU-DB2016 1.00\n");
            f.write("sfen " + kHirateSfen.toUtf8() + " 1\n");
            f.write("#" + QByteArray(static_cast<qsizetype>(JosekiBookLimits::kMaxBookLineBytes) + 64, 'X') + "\n");
        }
        const JosekiLoadResult lineRes = YaneuraouBookCodec::load(linePath);
        QVERIFY(!lineRes.success);
        QCOMPARE(lineRes.errorMessage,
                 JosekiBookLimits::lineSizeExceededMessage(JosekiBookLimits::kMaxBookLineBytes, linePath));
        QVERIFY(!lineRes.errorMessage.contains(QStringLiteral("Joseki book")));
        QVERIFY(lineRes.errorMessage.contains(QStringLiteral("1024 KB")));
        QVERIFY(lineRes.errorMessage.contains(linePath));
    }

    // 3. 登録数上限超過（.ybb ヘッダ record_count 超過および 1 局面 move_count 超過）
    {
        const auto appendU64 = [](QByteArray &out, std::uint64_t v) {
            for (int i = 0; i < 8; ++i) out.append(static_cast<char>((v >> (i * 8)) & 0xFFu));
        };
        const auto appendU16 = [](QByteArray &out, std::uint16_t v) {
            out.append(static_cast<char>(v & 0xFFu));
            out.append(static_cast<char>((v >> 8) & 0xFFu));
        };

        const QString tooManyPosPath = tmpDir.filePath(QStringLiteral("too_many_positions.ybb"));
        {
            QByteArray raw;
            raw.append("YANE-BINBOOK-V1\0", 16);
            appendU64(raw, static_cast<std::uint64_t>(JosekiBookLimits::kMaxBookPositions) + 1u);
            appendU64(raw, 0u);
            QFile f(tooManyPosPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(raw), raw.size());
        }
        const JosekiLoadResult posRes = YaneuraouBinBookCodec::load(tooManyPosPath);
        QVERIFY(!posRes.success);
        QCOMPARE(posRes.errorMessage, JosekiBookLimits::entryLimitExceededMessage(tooManyPosPath));
        QVERIFY(!posRes.errorMessage.contains(QStringLiteral("Joseki book exceeds")));
        QVERIFY(posRes.errorMessage.contains(tooManyPosPath));

        const QString tooManyMovesPath = tmpDir.filePath(QStringLiteral("too_many_moves.ybb"));
        {
            const auto packed = YaneuraouPacked::packFromSfenKey(kHirateSfen.toUtf8());
            const auto move16 = YaneuraouPacked::encodeMove16(QStringLiteral("7g7f"));
            QVERIFY(packed.has_value() && move16.has_value());
            const auto overMoves = static_cast<std::uint16_t>(JosekiBookLimits::kMaxMovesPerPosition + 1);
            QByteArray raw;
            raw.append("YANE-BINBOOK-V1\0", 16);
            appendU64(raw, 1u);
            appendU64(raw, 0u);
            raw.append(reinterpret_cast<const char *>(packed->data()), 32);
            appendU64(raw, 0u);
            appendU16(raw, 1u);
            appendU16(raw, overMoves);
            for (std::uint16_t i = 0; i < overMoves; ++i) {
                appendU16(raw, *move16);
                appendU16(raw, i);
            }
            QFile f(tooManyMovesPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(raw), raw.size());
        }
        const JosekiLoadResult moveRes = YaneuraouBinBookCodec::load(tooManyMovesPath);
        QVERIFY(!moveRes.success);
        QCOMPARE(moveRes.errorMessage, JosekiBookLimits::entryLimitExceededMessage(tooManyMovesPath));
        QVERIFY(!moveRes.errorMessage.contains(QStringLiteral("Joseki book exceeds")));
        QVERIFY(moveRes.errorMessage.contains(tooManyMovesPath));
    }
}

QTEST_MAIN(TestJosekiBook)
#include "tst_joseki_book.moc"
