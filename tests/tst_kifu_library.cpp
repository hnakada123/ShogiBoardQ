/// @file tst_kifu_library.cpp
/// @brief SQLite＋戦型自動判定による棋譜ライブラリ・同一局面検索・個人戦績集計の単体テスト

#include <QtTest>

#include "applicationfonts.h"
#include "applicationtranslations.h"
#include "appsettings.h"
#include "gamesettings.h"
#include "josekicoursecatalog.h"
#include "josekiopeningdetector.h"
#include "kifulibrarydialog.h"
#include "kifulibraryfolders.h"
#include "kifulibraryrepository.h"
#include "kifulibraryscanner.h"
#include "kifulibrarysession.h"
#include "kifulibrarystatswidget.h"
#include "kifulibrarytablemodel.h"
#include "ownplayernames.h"
#include "settingscommon.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalSpy>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QThreadPool>

namespace {

bool writeUtf8File(const QString& path, const QString& content)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) return false;
    f.write(content.toUtf8());
    f.close();
    return true;
}

Position replayUsiMoves(const QStringList& moves)
{
    Position pos = Position::hirate();
    for (const QString& u : moves) {
        const auto mv = UsiMove::parse(u);
        Q_ASSERT(mv.has_value());
        const bool ok = pos.apply(*mv);
        Q_ASSERT(ok);
    }
    return pos;
}

/// 第1局（CSA）: 先手「あなた」四間飛車（furibisha_shiken）で勝利
QString makeGame1ShikenWinCsa()
{
    return QStringLiteral(
        "V2.2\n"
        "N+あなた\n"
        "N-OpponentA\n"
        "$EVENT:王座戦予選\n"
        "$START_TIME:2026/12/20 10:00:00\n"
        "PI\n"
        "+\n"
        "+7776FU\n"
        "-3334FU\n"
        "+6766FU\n"
        "-8384FU\n"
        "+2868HI\n"
        "-7162GI\n"
        "+5948OU\n"
        "-8485FU\n"
        "+8877KA\n"
        "-5142OU\n"
        "+4838OU\n"
        "-4232OU\n"
        "+7978GI\n"
        "%TORYO\n");
}

/// 第2局（CSA）: 先手「あなた」本美濃囲い（castle_mino）を組むが敗北
QString makeGame2MinoLossCsa()
{
    return QStringLiteral(
        "V2.2\n"
        "N+あなた\n"
        "N-OpponentA\n"
        "$EVENT:竜王戦ランキング\n"
        "$START_TIME:2026/12/21 14:00:00\n"
        "PI\n"
        "+\n"
        "+7776FU\n"
        "-3334FU\n"
        "+6766FU\n"
        "-8384FU\n"
        "+2868HI\n"
        "-7162GI\n"
        "+5948OU\n"
        "-5142OU\n"
        "+4838OU\n"
        "-4232OU\n"
        "+3828OU\n"
        "-6152KI\n"
        "+3938GI\n"
        "-5354FU\n"
        "+6958KI\n"
        "-8485FU\n"
        "%TORYO\n");
}

/// 第3局（CSA）: 後手「You」（別名義）が先手「OpponentB」の原始棒銀（ibisha_bogin）を受け止めて勝利
QString makeGame3VsBoginWinCsa()
{
    return QStringLiteral(
        "V2.2\n"
        "N+OpponentB\n"
        "N-You\n"
        "$EVENT:名人戦順位戦\n"
        "$START_TIME:2026/12/22 09:00:00\n"
        "PI\n"
        "+\n"
        "+2726FU\n"
        "-8384FU\n"
        "+2625FU\n"
        "-8485FU\n"
        "+6978KI\n"
        "-4132KI\n"
        "+3938GI\n"
        "-7172GI\n"
        "+3827GI\n"
        "-3334FU\n"
        "+2726GI\n"
        "-5142OU\n"
        "+2615GI\n"
        "-6152KI\n"
        "+2524FU\n"
        "-2324FU\n"
        "+1524GI\n"
        "-8586FU\n"
        "%TORYO\n");
}

/// 第4局（KIF）: 先手「あなた」対「OpponentC」千日手引き分け
QString makeGame4DrawKif()
{
    return QStringLiteral(
        "開始日時：2026/12/23 19:00:00\n"
        "棋戦：練習対局\n"
        "手合割：平手\n"
        "先手：あなた\n"
        "後手：OpponentC\n"
        "手数----指手---------消費時間--\n"
        "   1 ７六歩(77)\n"
        "   2 ３四歩(33)\n"
        "   3 千日手\n");
}

/// 第5局（KIF）: 自分同士の検討棋譜（「あなた」対「You」→ 個人戦績では除外される）
QString makeGame5SelfStudyKif()
{
    return QStringLiteral(
        "開始日時：2026/12/24 20:00:00\n"
        "棋戦：自戦研究\n"
        "手合割：平手\n"
        "先手：あなた\n"
        "後手：You\n"
        "手数----指手---------消費時間--\n"
        "   1 ２六歩(27)\n"
        "   2 ８四歩(83)\n"
        "   3 投了\n");
}

/// 対局者の名前だけが違う短い棋譜（どの棋譜が索引に残ったかを名前で見分ける）
bool writeNamedGame(const QString& path, const QString& blackPlayer)
{
    return writeUtf8File(path, QStringLiteral(
        "手合割：平手\n先手：%1\n後手：相手\n手数----指手---------消費時間--\n"
        "   1 ７六歩(77)\n   2 ３四歩(33)\n   3 投了\n").arg(blackPlayer));
}

/// 索引に入っている棋譜の先手の名前（名前順）
QStringList indexedBlackPlayers(const QString& dataDirectory)
{
    KifuLibraryRepository repo(dataDirectory);
    QStringList names;
    const QList<KifuLibraryRecord> records = repo.search({});
    for (const KifuLibraryRecord& record : records) names.append(record.blackPlayer);
    names.sort();
    return names;
}

/// 「対象フォルダ」で folder を選んで「解除」を押す
void unregisterFolder(KifuLibraryDialog& dialog, const QString& folder)
{
    auto* combo = dialog.findChild<QComboBox*>(QStringLiteral("kifuLibraryFolderCombo"));
    auto* removeBtn = dialog.findChild<QPushButton*>(QStringLiteral("kifuLibraryRemoveFolderBtn"));
    QVERIFY(combo && removeBtn);
    const int index = combo->findData(folder);
    QVERIFY(index >= 0);
    combo->setCurrentIndex(index);
    removeBtn->click();
}

} // namespace

class TestKifuLibrary : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_customCoursesDir;

private slots:
    void initTestCase()
    {
        QVERIFY(m_customCoursesDir.isValid());
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride(QStringLiteral(SOURCE_DIR "/data/courses"));
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride(m_customCoursesDir.path());
    }

    void cleanupTestCase()
    {
        JosekiCourseCatalog::setBundledCoursesDirectoryOverride({});
        JosekiCourseCatalog::setCustomCoursesDirectoryOverride({});
    }

    void init()
    {
        QVERIFY(SettingsCommon::resetAllSettings());
        ApplicationFonts::initialize();
    }

    void scannerRepositorySearchSamePositionAndPlayerStats()
    {
        QTemporaryDir kifuDir;
        QTemporaryDir dbDir;
        QVERIFY(kifuDir.isValid());
        QVERIFY(dbDir.isValid());

        const QString g1 = kifuDir.filePath(QStringLiteral("game1_shiken.csa"));
        const QString g2 = kifuDir.filePath(QStringLiteral("game2_mino.csa"));
        const QString g3 = kifuDir.filePath(QStringLiteral("game3_bogin.csa"));
        const QString g4 = kifuDir.filePath(QStringLiteral("game4_draw.kif"));
        const QString g5 = kifuDir.filePath(QStringLiteral("game5_self.kif"));
        const QString invalidKif = kifuDir.filePath(QStringLiteral("empty_diagram.kif"));

        QVERIFY(writeUtf8File(g1, makeGame1ShikenWinCsa()));
        QVERIFY(writeUtf8File(g2, makeGame2MinoLossCsa()));
        QVERIFY(writeUtf8File(g3, makeGame3VsBoginWinCsa()));
        QVERIFY(writeUtf8File(g4, makeGame4DrawKif()));
        QVERIFY(writeUtf8File(g5, makeGame5SelfStudyKif()));
        QVERIFY(writeUtf8File(invalidKif, QString()));

        JosekiCourseCatalog catalog;
        catalog.reload();
        JosekiOpeningDetector detector;
        detector.buildFromCatalog(catalog);
        QVERIFY(detector.indexedCourseCount() > 0);

        KifuLibraryRepository repo(dbDir.path());
        QVERIFY(repo.open());

        // 初回スキャン: 5 局が解析され、局面のみの .sfen 1 件は skippedCount に入る
        const KifuLibraryScanner::BatchResult scan1 =
            KifuLibraryScanner::scanDirectories({kifuDir.path()}, repo.knownFileStamps(), detector);
        QCOMPARE(scan1.updated.size(), 5);
        QCOMPARE(scan1.unchangedCount, 0);
        QCOMPARE(scan1.skippedCount, 1);
        QVERIFY2(repo.upsertGames(scan1.updated), qPrintable(repo.lastError()));
        QCOMPARE(repo.totalRecordCount(), 5);

        // 差分再スキャン: 変更がないため全 5 局が unchangedCount に入り再パースされない
        const KifuLibraryScanner::BatchResult scan2 =
            KifuLibraryScanner::scanDirectories({kifuDir.path()}, repo.knownFileStamps(), detector);
        QCOMPARE(scan2.updated.size(), 0);
        QCOMPARE(scan2.unchangedCount, 5);
        QCOMPARE(scan2.skippedCount, 1);

        // 戦型・囲いの自動判定確認（第1局・第2局とも四間飛車＋美濃囲い、対局日の新しい順）
        KifuLibraryQuery shikenQuery;
        shikenQuery.openingOrCastleId = QStringLiteral("furibisha_shiken");
        const QList<KifuLibraryRecord> shikenGames = repo.search(shikenQuery);
        QCOMPARE(shikenGames.size(), 2);
        QCOMPARE(shikenGames.at(0).event, QStringLiteral("竜王戦ランキング"));
        QCOMPARE(shikenGames.at(0).winnerCode, KifuLibraryWinner::kWhite);
        QCOMPARE(shikenGames.at(1).event, QStringLiteral("王座戦予選"));
        QCOMPARE(shikenGames.at(1).winnerCode, KifuLibraryWinner::kBlack);

        KifuLibraryQuery minoQuery;
        minoQuery.openingOrCastleId = QStringLiteral("castle_mino");
        const QList<KifuLibraryRecord> minoGames = repo.search(minoQuery);
        QCOMPARE(minoGames.size(), 2);
        QCOMPARE(minoGames.at(0).event, QStringLiteral("竜王戦ランキング"));
        QCOMPARE(minoGames.at(1).event, QStringLiteral("王座戦予選"));

        // 同一局面検索（PackedSfen 32 バイト BLOB 索引）: 四間飛車に振った5手目局面を含む第1局・第2局だけがヒット
        const Position shikenRookSwingPos = replayUsiMoves({
            QStringLiteral("7g7f"),
            QStringLiteral("3c3d"),
            QStringLiteral("6g6f"),
            QStringLiteral("8c8d"),
            QStringLiteral("2h6h"),
        });
        KifuLibraryQuery samePosQuery;
        samePosQuery.positionBlob = KifuLibraryScanner::packPositionBlob(shikenRookSwingPos.toSfen());
        QCOMPARE(samePosQuery.positionBlob.size(), 32);
        const QList<KifuLibraryRecord> samePosGames = repo.search(samePosQuery);
        QCOMPARE(samePosGames.size(), 2);

        // 個人戦績集計（「あなた」と「You」を同一プレイヤーとして合算、自戦研究の第5局は自動除外）
        const KifuPlayerStats stats = repo.computePlayerStats({QStringLiteral("あなた"), QStringLiteral("you")});
        QCOMPARE(stats.total.games, 4);
        QCOMPARE(stats.total.wins, 2);
        QCOMPARE(stats.total.losses, 1);
        QCOMPARE(stats.total.draws, 1);
        QCOMPARE(stats.asBlack.games, 3);
        QCOMPARE(stats.asBlack.wins, 1);
        QCOMPARE(stats.asBlack.losses, 1);
        QCOMPARE(stats.asBlack.draws, 1);
        QCOMPARE(stats.asWhite.games, 1);
        QCOMPARE(stats.asWhite.wins, 1);
        QCOMPARE(stats.asWhite.losses, 0);

        bool foundMyShiken = false;
        for (const auto& row : stats.byMyOpening) {
            if (row.id == QStringLiteral("furibisha_shiken")) {
                foundMyShiken = true;
                QCOMPARE(row.tally.games, 2);
                QCOMPARE(row.tally.wins, 1);
                QCOMPARE(row.tally.losses, 1);
            }
        }
        QVERIFY(foundMyShiken);

        bool foundMyMino = false;
        for (const auto& row : stats.byMyCastle) {
            if (row.id == QStringLiteral("castle_mino")) {
                foundMyMino = true;
                QCOMPARE(row.tally.games, 2);
                QCOMPARE(row.tally.wins, 1);
                QCOMPARE(row.tally.losses, 1);
            }
        }
        QVERIFY(foundMyMino);

        bool foundOppBogin = false;
        for (const auto& row : stats.byOpponentOpening) {
            if (row.id == QStringLiteral("ibisha_bogin")) {
                foundOppBogin = true;
                QCOMPARE(row.tally.wins, 1);
            }
        }
        QVERIFY(foundOppBogin);

        // ファイル削除後の pruneAfterScan で孤立レコードが自動除去される
        QVERIFY(QFile::remove(g5));
        const KifuLibraryScanner::BatchResult scan3 =
            KifuLibraryScanner::scanDirectories({kifuDir.path()}, repo.knownFileStamps(), detector);
        const QSet<QString> present(scan3.presentPaths.cbegin(), scan3.presentPaths.cend());
        QCOMPARE(repo.pruneAfterScan({kifuDir.path()}, present), 1);
        QCOMPARE(repo.totalRecordCount(), 4);
    }

    /// 「自分の対局者名」は対局開始ダイアログの名前にし、エンジンの名前は候補にも出さない
    void statsUseOwnNameAndIgnoreEngineNames()
    {
        QTemporaryDir kifuDir;
        QTemporaryDir dbDir;
        QVERIFY(kifuDir.isValid() && dbDir.isValid());
        for (int i = 0; i < 2; ++i) {
            QVERIFY(writeUtf8File(kifuDir.filePath(QStringLiteral("g%1.kifu").arg(i)), QStringLiteral(
                "手合割：平手\n先手：あなた\n後手：Shidare 1.0.10（5級）\n手数----指手---------消費時間--\n"
                "   1 %1歩(%2)\n   2 投了\n").arg(i == 0 ? QStringLiteral("７六") : QStringLiteral("２六"))
                    .arg(i == 0 ? 77 : 27)));
        }
        GameSettings::kifuLibraryPlayerNames.remove();
        KifuLibrarySession library(dbDir.path());
        KifuLibraryDialog dialog(&library);
        dialog.setOwnPlayerName(QStringLiteral("あなた"));
        library.addFolder(kifuDir.path());
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);

        auto* names = dialog.findChild<QLineEdit*>(QStringLiteral("kifuStatsPlayerNamesEdit"));
        auto* total = dialog.findChild<QLabel*>(QStringLiteral("kifuStatsTotalLabel"));
        auto* suggest = dialog.findChild<QPushButton*>(QStringLiteral("kifuStatsSuggestBtn"));
        QVERIFY(names && total && suggest && suggest->menu());
        QCOMPARE(names->text(), QStringLiteral("あなた"));
        QVERIFY2(total->text().contains(QStringLiteral("2勝 0敗")), qPrintable(total->text()));
        const QList<QAction*> suggested = suggest->menu()->actions();
        QCOMPARE(suggested.size(), 1);
        QCOMPARE(suggested.constFirst()->data().toString(), QStringLiteral("あなた"));

        // 自分の名前のままなら保存しない（対局開始ダイアログの名前に従い続ける）。替えた名前は保存する
        dialog.reject();
        QVERIFY(!GameSettings::kifuLibraryPlayerNames.isSaved());
        names->setText(QStringLiteral("別の名前"));
        dialog.reject();
        QCOMPARE(GameSettings::kifuLibraryPlayerNames(), QStringLiteral("別の名前"));
        GameSettings::kifuLibraryPlayerNames.remove();
        GameSettings::kifuLibraryFolders.remove();
    }

    /// 一度も追加・解除していなければ、対局の自動保存先（あるとき）を対象にする
    void autoSaveFolderIsDefaultLibraryFolder()
    {
        QTemporaryDir dir;
        const QString saved = QFileInfo(dir.path()).canonicalFilePath();
        GameSettings::kifuLibraryFolders.remove();
        GameSettings::StartGame::kifuSaveDir.set(dir.filePath(QStringLiteral("まだ無い")));
        QVERIFY(GameSettings::kifuLibraryFolderList().isEmpty());
        GameSettings::StartGame::kifuSaveDir.set(dir.path());
        QCOMPARE(GameSettings::kifuLibraryFolderList(), QStringList{saved});
        // 解除した後は、自動保存先を勝手に戻さない
        GameSettings::kifuLibraryFolders.set({});
        QVERIFY(GameSettings::kifuLibraryFolderList().isEmpty());
        GameSettings::kifuLibraryFolders.remove();
        GameSettings::StartGame::kifuSaveDir.remove();
    }

    void dialogAsyncScanFilteringStatsJumpAndOpenSignal()
    {
        QTemporaryDir kifuDir;
        QTemporaryDir dbDir;
        QVERIFY(kifuDir.isValid());
        QVERIFY(dbDir.isValid());

        QVERIFY(writeUtf8File(kifuDir.filePath(QStringLiteral("g1.csa")), makeGame1ShikenWinCsa()));
        QVERIFY(writeUtf8File(kifuDir.filePath(QStringLiteral("g2.csa")), makeGame2MinoLossCsa()));
        QVERIFY(writeUtf8File(kifuDir.filePath(QStringLiteral("g3.csa")), makeGame3VsBoginWinCsa()));

        KifuLibrarySession library(dbDir.path());
        KifuLibraryDialog dialog(&library);
        library.addFolder(kifuDir.path());
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);

        auto* table = dialog.findChild<QTableView*>(QStringLiteral("kifuLibraryTableView"));
        auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("kifuLibraryTabs"));
        auto* samePosCheck = dialog.findChild<QCheckBox*>(QStringLiteral("kifuLibrarySamePosCheck"));
        auto* openBtn = dialog.findChild<QPushButton*>(QStringLiteral("kifuLibraryOpenBtn"));
        auto* statsNamesEdit = dialog.findChild<QLineEdit*>(QStringLiteral("kifuStatsPlayerNamesEdit"));
        auto* statsRefreshBtn = dialog.findChild<QPushButton*>(QStringLiteral("kifuStatsRefreshBtn"));
        auto* myCastleTable = dialog.findChild<QTableWidget*>(QStringLiteral("kifuStatsMyCastleTable"));
        QVERIFY(table && tabs && samePosCheck && openBtn && statsNamesEdit && statsRefreshBtn && myCastleTable);

        QCOMPARE(table->model()->rowCount(), 3);

        // メイン画面の現在局面を渡して「現在の盤面と同一局面を含む」を ON にすると該当局だけに絞られる
        const Position boginStartPos = replayUsiMoves({
            QStringLiteral("2g2f"),
            QStringLiteral("8c8d"),
            QStringLiteral("2f2e"),
            QStringLiteral("8d8e"),
            QStringLiteral("6i7h"),
            QStringLiteral("4a3b"),
        });
        dialog.setCurrentBoardSfen(boginStartPos.toSfen());
        QVERIFY(samePosCheck->isEnabled());
        samePosCheck->setChecked(true);
        QCOMPARE(table->model()->rowCount(), 1);
        samePosCheck->setChecked(false);
        QCOMPARE(table->model()->rowCount(), 3);

        // 個人戦績タブで集計し、囲い行をダブルクリックすると一覧タブへ切り替わって該当囲いで絞り込まれる
        tabs->setCurrentIndex(1);
        statsNamesEdit->setText(QStringLiteral("あなた, You"));
        statsRefreshBtn->click();
        QVERIFY(myCastleTable->rowCount() >= 1);

        int minoRow = -1;
        for (int r = 0; r < myCastleTable->rowCount(); ++r) {
            if (myCastleTable->item(r, 0)->data(Qt::UserRole).toString() == QStringLiteral("castle_mino")) {
                minoRow = r;
                break;
            }
        }
        QVERIFY(minoRow >= 0);
        QMetaObject::invokeMethod(myCastleTable, "cellDoubleClicked",
                                  Q_ARG(int, minoRow), Q_ARG(int, 0));
        QCOMPARE(tabs->currentIndex(), 0);
        QCOMPARE(table->model()->rowCount(), 2);

        // 行を選択して「メイン画面で開く」を押すと kifuOpenRequested が発行される
        QSignalSpy openSpy(&dialog, &KifuLibraryDialog::kifuOpenRequested);
        table->selectRow(0);
        QVERIFY(openBtn->isEnabled());

        dialog.setOpenRecordAllowed(false);
        QVERIFY(!openBtn->isEnabled());
        dialog.setOpenRecordAllowed(true);
        QVERIFY(openBtn->isEnabled());

        openBtn->click();
        QCOMPARE(openSpy.count(), 1);
        QVERIFY(openSpy.first().first().toString().endsWith(QStringLiteral("g2.csa")));
    }

    /// 対局日は、ソフトによる書き方の違いによらず、新しい順に並ぶ
    void gameDatesSortAcrossFormats()
    {
        QTemporaryDir base;
        QTemporaryDir dbDir;
        QVERIFY(base.isValid() && dbDir.isValid());
        const QList<QStringList> games{
            {QStringLiteral("a"), QStringLiteral("2024/03/01 10:00:00"), QStringLiteral("2024-03-01")},
            {QStringLiteral("b"), QStringLiteral("2024年05月05日（日）15時05分40秒"), QStringLiteral("2024-05-05")},
            {QStringLiteral("c"), QStringLiteral("2024-11-20"), QStringLiteral("2024-11-20")},
            {QStringLiteral("d"), QStringLiteral("2024年7月9日"), QStringLiteral("2024-07-09")},
        };
        KifuLibraryRepository repo(dbDir.path());
        const JosekiOpeningDetector detector;
        for (const QStringList& game : games) {
            const QString path = base.filePath(game.at(0) + QStringLiteral(".kif"));
            QVERIFY(writeUtf8File(path, QStringLiteral("開始日時：%1\n手合割：平手\n先手：%2\n後手：相手\n"
                                                       "手数----指手---------消費時間--\n   1 ７六歩(77)\n   2 投了\n")
                                            .arg(game.at(1), game.at(0))));
            QVERIFY(repo.upsertSingleFile(path, detector));
        }
        QStringList order;
        const QList<KifuLibraryRecord> records = repo.search({});
        for (const KifuLibraryRecord& record : records) order.append(record.blackPlayer + record.gameDate);
        QCOMPARE(order, (QStringList{QStringLiteral("c2024-11-20"), QStringLiteral("d2024-07-09"),
                                     QStringLiteral("b2024-05-05"), QStringLiteral("a2024-03-01")}));
    }

    /// 以前の版が読めずにそのまま入れた対局日は、開いたときに直す（ファイルは変わらないので、スキャンでは直らない）
    void storedDatesOfEarlierVersionAreNormalized()
    {
        QTemporaryDir base;
        QTemporaryDir dbDir;
        QVERIFY(base.isValid() && dbDir.isValid());
        const JosekiOpeningDetector detector;
        const QStringList stored{QStringLiteral("2024年05月05日（日）15"), QStringLiteral("2023-01-02"),
                                 QStringLiteral("令和6年春")};
        {
            KifuLibraryRepository repo(dbDir.path());
            for (int i = 0; i < stored.size(); ++i) {
                const QString path = base.filePath(QStringLiteral("%1.kif").arg(i));
                QVERIFY(writeNamedGame(path, QString::number(i)));
                QVERIFY(repo.upsertSingleFile(path, detector));
            }
        }
        const QString connection = QStringLiteral("earlier_version");
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
            db.setDatabaseName(dbDir.filePath(QStringLiteral("kifu_library.sqlite")));
            QVERIFY(db.open());
            QSqlQuery query(db);
            query.prepare(QStringLiteral("UPDATE kifu_records SET game_date = ? WHERE black_player = ?"));
            for (int i = 0; i < stored.size(); ++i) {
                query.bindValue(0, stored.at(i));
                query.bindValue(1, QString::number(i));
                QVERIFY(query.exec());
            }
            QVERIFY(query.exec(QStringLiteral("PRAGMA user_version=1")));
        }
        QSqlDatabase::removeDatabase(connection);

        KifuLibraryRepository repo(dbDir.path());
        QHash<QString, QString> dates;
        const QList<KifuLibraryRecord> records = repo.search({});
        for (const KifuLibraryRecord& record : records) dates.insert(record.blackPlayer, record.gameDate);
        QCOMPARE(dates.value(QStringLiteral("0")), QStringLiteral("2024-05-05"));
        QCOMPARE(dates.value(QStringLiteral("1")), stored.at(1));
        QCOMPARE(dates.value(QStringLiteral("2")), stored.at(2));
    }

    /// 「対象フォルダの下の棋譜か」の規則
    void foldersCoverOnlyFilesBelowThem()
    {
        QTemporaryDir base;
        QVERIFY(base.isValid() && QDir(base.path()).mkpath(QStringLiteral("kifu")));
        const QString root = QFileInfo(base.path()).canonicalFilePath();
        QVERIFY(writeNamedGame(root + QStringLiteral("/kifu/1.kif"), QStringLiteral("a")));
        QVERIFY(writeNamedGame(root + QStringLiteral("/2.kif"), QStringLiteral("b")));

        const KifuLibraryFolders folders({root + QStringLiteral("/kifu"), root + QStringLiteral("/unplugged")});
        QVERIFY(folders.covers(root + QStringLiteral("/kifu/sub/1.kif")));
        QVERIFY(folders.coversOnDisk(root + QStringLiteral("/kifu/sub/1.kif")));
        QVERIFY(folders.covers(root + QStringLiteral("/unplugged/1.kif")));
        QVERIFY(!folders.coversOnDisk(root + QStringLiteral("/unplugged/1.kif")));
        // 名前の始まりが同じだけのフォルダは別のフォルダ
        QVERIFY(!folders.covers(root + QStringLiteral("/kifu2/1.kif")));

        QVERIFY(folders.coversFile(root + QStringLiteral("/kifu/../kifu/1.kif")));
        QVERIFY(!folders.coversFile(root + QStringLiteral("/kifu/../2.kif")));
        QVERIFY(!folders.coversFile(root + QStringLiteral("/kifu/無い.kif")));
        QVERIFY(!KifuLibraryFolders({}).coversFile(root + QStringLiteral("/2.kif")));
    }

    /// スキャンの後の整理は、今ディスクに無い対象フォルダの棋譜を残し、対象でないフォルダの棋譜を外す
    void pruneAfterScanKeepsFoldersThatAreNotOnDisk()
    {
        QTemporaryDir base;
        QTemporaryDir dbDir;
        QVERIFY(base.isValid() && dbDir.isValid());
        const QString root = QFileInfo(base.path()).canonicalFilePath();
        QStringList paths;
        for (const QString& name : {QStringLiteral("unplugged"), QStringLiteral("unregistered")}) {
            QVERIFY(QDir(root).mkpath(name));
            paths.append(root + QLatin1Char('/') + name + QStringLiteral("/1.kif"));
            QVERIFY(writeNamedGame(paths.constLast(), name));
        }
        KifuLibraryRepository repo(dbDir.path());
        const JosekiOpeningDetector detector;
        for (const QString& path : std::as_const(paths)) QVERIFY(repo.upsertSingleFile(path, detector));
        QVERIFY(QDir(root + QStringLiteral("/unplugged")).removeRecursively());

        QCOMPARE(repo.pruneAfterScan({root + QStringLiteral("/unplugged")}, {}), 1);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), QStringList{QStringLiteral("unplugged")});
    }

    /// ディスクから消えたフォルダを解除しても、その棋譜は索引に残らない
    void unregisteringFolderDeletedFromDiskRemovesItsGames()
    {
        QTemporaryDir base;
        QTemporaryDir dbDir;
        QVERIFY(base.isValid() && dbDir.isValid());
        QVERIFY(QDir(base.path()).mkpath(QStringLiteral("gone")) && QDir(base.path()).mkpath(QStringLiteral("kept")));
        QVERIFY(writeNamedGame(base.filePath(QStringLiteral("gone/1.kif")), QStringLiteral("gone")));
        QVERIFY(writeNamedGame(base.filePath(QStringLiteral("kept/2.kif")), QStringLiteral("kept")));
        const QString gone = QFileInfo(base.filePath(QStringLiteral("gone"))).canonicalFilePath();

        GameSettings::kifuLibraryFolders.set({});
        KifuLibrarySession library(dbDir.path());
        KifuLibraryDialog dialog(&library);
        library.addFolder(gone);
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);
        library.addFolder(base.filePath(QStringLiteral("kept")));
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), QStringList({QStringLiteral("gone"), QStringLiteral("kept")}));

        QVERIFY(QDir(gone).removeRecursively());
        unregisterFolder(dialog, gone);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), QStringList{QStringLiteral("kept")});
    }

    /// 親子のフォルダの片方を解除しても、もう片方の対象の棋譜は索引に残る
    void unregisteringNestedFolderKeepsGamesOfTheOther()
    {
        QTemporaryDir base;
        QTemporaryDir dbDir;
        QVERIFY(base.isValid() && dbDir.isValid());
        QVERIFY(QDir(base.path()).mkpath(QStringLiteral("parent/child")));
        QVERIFY(writeNamedGame(base.filePath(QStringLiteral("parent/1.kif")), QStringLiteral("parent")));
        QVERIFY(writeNamedGame(base.filePath(QStringLiteral("parent/child/2.kif")), QStringLiteral("child")));
        const QString parent = QFileInfo(base.filePath(QStringLiteral("parent"))).canonicalFilePath();
        const QString child = QFileInfo(base.filePath(QStringLiteral("parent/child"))).canonicalFilePath();
        const QStringList both{QStringLiteral("child"), QStringLiteral("parent")};

        GameSettings::kifuLibraryFolders.set({});
        KifuLibrarySession library(dbDir.path());
        KifuLibraryDialog dialog(&library);
        library.addFolder(parent);
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);
        library.addFolder(child);
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), both);

        unregisterFolder(dialog, child);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), both);

        library.addFolder(child);
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);
        unregisterFolder(dialog, parent);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), QStringList{QStringLiteral("child")});

        unregisterFolder(dialog, child);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), QStringList());
    }

    /// スキャン中に保存した棋譜はその場で索引に入り、保存の前に読んだスキャンの結果で消えも戻りもしない
    void gameSavedDuringScanIsIndexed()
    {
        QTemporaryDir kifuDir;
        QTemporaryDir dbDir;
        QVERIFY(kifuDir.isValid() && dbDir.isValid());
        const QString overwritten = kifuDir.filePath(QStringLiteral("1.kif"));
        const QString added = kifuDir.filePath(QStringLiteral("2.kif"));
        QVERIFY(writeNamedGame(overwritten, QStringLiteral("before")));

        GameSettings::kifuLibraryFolders.set({});
        KifuLibrarySession library(dbDir.path());
        KifuLibraryDialog dialog(&library);
        library.addFolder(kifuDir.path());
        // 走査のスレッドは終わり、結果はまだ届いていない（イベントループを回していない）
        QVERIFY(QThreadPool::globalInstance()->waitForDone(10000));
        QVERIFY(library.isScanning());

        QVERIFY(writeNamedGame(overwritten, QStringLiteral("after")));
        library.addSavedFile(overwritten);
        QVERIFY(writeNamedGame(added, QStringLiteral("added")));
        library.addSavedFile(added);
        const QStringList saved{QStringLiteral("added"), QStringLiteral("after")};
        QCOMPARE(indexedBlackPlayers(dbDir.path()), saved);

        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), saved);

        // 次のスキャンでは、消したファイルとして普通に整理される
        QVERIFY(QFile::remove(added));
        library.addFolder(kifuDir.path());
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), QStringList{QStringLiteral("after")});
    }

    /// スキャン中に画面を閉じても、スキャンは続いて索引に入る。画面を閉じている間に保存した棋譜も入り、次に開くと出る
    void scanAndSavingContinueWithoutDialog()
    {
        QTemporaryDir kifuDir;
        QTemporaryDir dbDir;
        QVERIFY(kifuDir.isValid() && dbDir.isValid());
        QVERIFY(writeNamedGame(kifuDir.filePath(QStringLiteral("1.kif")), QStringLiteral("scanned")));

        GameSettings::kifuLibraryFolders.set({});
        KifuLibrarySession library(dbDir.path());
        {
            KifuLibraryDialog dialog(&library);
            library.addFolder(kifuDir.path());
            QVERIFY(library.isScanning());
            auto* rescan = dialog.findChild<QPushButton*>(QStringLiteral("kifuLibraryRescanBtn"));
            QVERIFY(rescan && !rescan->isEnabled());
            dialog.reject();
        }
        // スキャン中に開き直しても、進行中のスキャンが見える
        {
            KifuLibraryDialog reopened(&library);
            QVERIFY(!reopened.findChild<QPushButton*>(QStringLiteral("kifuLibraryRescanBtn"))->isEnabled());
            QVERIFY(reopened.findChild<QProgressBar*>(QStringLiteral("kifuLibraryProgressBar"))->isVisibleTo(&reopened));
        }
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), QStringList{QStringLiteral("scanned")});

        const QString saved = kifuDir.filePath(QStringLiteral("2.kif"));
        QVERIFY(writeNamedGame(saved, QStringLiteral("saved")));
        library.addSavedFile(saved);
        KifuLibraryDialog dialog(&library);
        QCOMPARE(dialog.findChild<QTableView*>(QStringLiteral("kifuLibraryTableView"))->model()->rowCount(), 2);
        QVERIFY(dialog.findChild<QPushButton*>(QStringLiteral("kifuLibraryRescanBtn"))->isEnabled());
        GameSettings::kifuLibraryFolders.remove();
    }

    /// 作っただけでは索引のファイルを作らない（起動時に作られる）。スキャンの間に対象フォルダが変わったら整理はしない
    void sessionIsLazyAndKeepsGamesWhenFoldersChange()
    {
        QTemporaryDir base;
        QTemporaryDir dbDir;
        QVERIFY(base.isValid() && dbDir.isValid());
        QVERIFY(QDir(base.path()).mkpath(QStringLiteral("a")) && QDir(base.path()).mkpath(QStringLiteral("b")));
        const QString folderA = QFileInfo(base.filePath(QStringLiteral("a"))).canonicalFilePath();
        const QString folderB = QFileInfo(base.filePath(QStringLiteral("b"))).canonicalFilePath();
        QVERIFY(writeNamedGame(folderA + QStringLiteral("/1.kif"), QStringLiteral("a")));
        QVERIFY(writeNamedGame(folderB + QStringLiteral("/2.kif"), QStringLiteral("b")));

        GameSettings::kifuLibraryFolders.set({folderB});
        KifuLibrarySession library(dbDir.path());
        QVERIFY(QDir(dbDir.path()).isEmpty());
        library.startScan();
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);

        GameSettings::kifuLibraryFolders.set({folderA});
        library.startScan();
        GameSettings::kifuLibraryFolders.set({folderA, folderB});
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);
        QCOMPARE(indexedBlackPlayers(dbDir.path()), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
        GameSettings::kifuLibraryFolders.remove();
    }

    /// 自分の名前の規則（戦績と復習帳で共通）
    void ownPlayerNamesDecideTheSide()
    {
        const OwnPlayerNames own({QStringLiteral(" Taro "), QStringLiteral("taro"), QString(), QStringLiteral("花子")});
        QCOMPARE(own.list(), (QStringList{QStringLiteral("Taro"), QStringLiteral("花子")}));
        const QString other = QStringLiteral("相手");
        QCOMPARE(own.sides(QStringLiteral("TARO "), other), QList<Turn>{Turn::Black});
        QCOMPARE(own.soleSide(other, QStringLiteral("花子")), std::optional<Turn>(Turn::White));
        // 1人で両側を指した棋譜: 手はどちらも自分の手だが、勝ち負けには数えない
        QCOMPARE(own.sides(QStringLiteral("Taro"), QStringLiteral("花子")).size(), 2);
        QVERIFY(!own.soleSide(QStringLiteral("Taro"), QStringLiteral("花子")));
        QVERIFY(own.sides(other, QString()).isEmpty());
        QVERIFY(!OwnPlayerNames().contains(QString()));
        QCOMPARE(OwnPlayerNames::split(QStringLiteral("あなた, You,, you")),
                 (QStringList{QStringLiteral("あなた"), QStringLiteral("You")}));
    }

    /// 環境変数 SHOGIBOARDQ_GUIDE_SHOTS_OUT 指定時のみ、公開ガイド用 4 言語スクリーンショットを撮影する
    void captureGuideScreenshotsIfRequested()
    {
        const QString outDir = qEnvironmentVariable("SHOGIBOARDQ_GUIDE_SHOTS_OUT");
        if (outDir.isEmpty()) return;

        const QString lang = qEnvironmentVariable("SHOGIBOARDQ_GUIDE_SHOTS_LANG", QStringLiteral("ja_JP"));
        AppSettings::language.set(lang);
        QLocale::setDefault(QLocale(lang));
        ApplicationTranslations translations(QStringLiteral(TRANSLATION_DIR));
        ApplicationFonts::initialize(AppSettings::uiFontFamily(), translations.language());
        GameSettings::kifuLibraryDialogFontSize.set(10);

        const bool isEn = (lang == QLatin1String("en"));
        const bool isCn = (lang == QLatin1String("zh_CN"));
        const QString hero = isEn ? QStringLiteral("Suzuki") : (isCn ? QStringLiteral("铃木") : QStringLiteral("鈴木"));
        const QString oppA = isEn ? QStringLiteral("Yamada") : QStringLiteral("山田");
        const QString oppB = isEn ? QStringLiteral("Sato") : QStringLiteral("佐藤");
        const QString oppC = isEn ? QStringLiteral("Takahashi")
                                  : (isCn ? QStringLiteral("高桥") : QStringLiteral("高橋"));
        const QString ev1 = isEn ? QStringLiteral("Club League R1")
                                 : (isCn ? QStringLiteral("研究会联赛 第1局")
                                         : (lang == QLatin1String("zh_TW") ? QStringLiteral("研究會聯賽 第1局")
                                                                           : QStringLiteral("研究会リーグ 第1局")));
        const QString ev2 = isEn ? QStringLiteral("Club League R2")
                                 : (isCn ? QStringLiteral("研究会联赛 第2局")
                                         : (lang == QLatin1String("zh_TW") ? QStringLiteral("研究會聯賽 第2局")
                                                                           : QStringLiteral("研究会リーグ 第2局")));
        const QString ev3 = isEn ? QStringLiteral("Weekend Match")
                                 : (isCn ? QStringLiteral("周末练习赛")
                                         : (lang == QLatin1String("zh_TW") ? QStringLiteral("週末練習賽")
                                                                           : QStringLiteral("週末練習対局")));
        const QString ev4 = isEn ? QStringLiteral("Evening Match")
                                 : (isCn ? QStringLiteral("晚间快棋赛")
                                         : (lang == QLatin1String("zh_TW") ? QStringLiteral("晚間快棋賽")
                                                                           : QStringLiteral("夜間早指し戦")));

        QTemporaryDir workDir;
        QTemporaryDir dbDir;
        QVERIFY(workDir.isValid() && dbDir.isValid());
        const QString kifuFolder = QDir(workDir.path()).filePath(QStringLiteral("kifu"));
        QVERIFY(QDir().mkpath(kifuFolder));

        auto replaceMeta = [](QString csa, const QString& black, const QString& white, const QString& event,
                              const QString& date) {
            csa.replace(QStringLiteral("N+あなた"), QStringLiteral("N+") + black);
            csa.replace(QStringLiteral("N+OpponentB"), QStringLiteral("N+") + black);
            csa.replace(QStringLiteral("N-OpponentA"), QStringLiteral("N-") + white);
            csa.replace(QStringLiteral("N-You"), QStringLiteral("N-") + white);
            csa.replace(QRegularExpression(QStringLiteral("\\$EVENT:[^\n]+")), QStringLiteral("$EVENT:") + event);
            csa.replace(QRegularExpression(QStringLiteral("\\$START_TIME:[^\n]+")),
                        QStringLiteral("$START_TIME:") + date);
            return csa;
        };

        QVERIFY(writeUtf8File(QDir(kifuFolder).filePath(QStringLiteral("2026-12-20_game1.csa")),
                              replaceMeta(makeGame1ShikenWinCsa(), hero, oppA, ev1,
                                          QStringLiteral("2026/12/20 10:00:00"))));
        QVERIFY(writeUtf8File(QDir(kifuFolder).filePath(QStringLiteral("2026-12-21_game2.csa")),
                              replaceMeta(makeGame2MinoLossCsa(), hero, oppB, ev2,
                                          QStringLiteral("2026/12/21 14:00:00"))));
        QVERIFY(writeUtf8File(QDir(kifuFolder).filePath(QStringLiteral("2026-12-22_game3.csa")),
                              replaceMeta(makeGame3VsBoginWinCsa(), oppC, hero, ev3,
                                          QStringLiteral("2026/12/22 19:30:00"))));
        QVERIFY(writeUtf8File(QDir(kifuFolder).filePath(QStringLiteral("2026-12-24_game4.csa")),
                              replaceMeta(makeGame1ShikenWinCsa(), hero, oppC, ev4,
                                          QStringLiteral("2026/12/24 21:00:00"))));

        QVERIFY(QDir().mkpath(outDir));
        KifuLibrarySession library(dbDir.path());
        KifuLibraryDialog dialog(&library);
        dialog.setCurrentBoardSfen(Position::hirate().toSfen());
        dialog.resize(1220, 620);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));

        library.addFolder(kifuFolder);
        QTRY_VERIFY_WITH_TIMEOUT(!library.isScanning(), 10000);

        // スクリーンショットに一時フォルダの実パスが残らないよう表示テキストを見本パスに整える
        if (auto* folderCombo = dialog.findChild<QComboBox*>(QStringLiteral("kifuLibraryFolderCombo"))) {
            if (folderCombo->count() > 0) {
                folderCombo->setItemText(0, QStringLiteral("~/Documents/Shogi/kifu"));
            }
        }
        if (auto* table = dialog.findChild<QTableView*>(QStringLiteral("kifuLibraryTableView"))) {
            table->selectRow(0);
        }
        QApplication::processEvents();
        QTest::qWait(80);
        QVERIFY(dialog.grab().save(QDir(outDir).filePath(QStringLiteral("library-search.png"))));

        auto* tabs = dialog.findChild<QTabWidget*>(QStringLiteral("kifuLibraryTabs"));
        auto* statsNamesEdit = dialog.findChild<QLineEdit*>(QStringLiteral("kifuStatsPlayerNamesEdit"));
        auto* statsRefreshBtn = dialog.findChild<QPushButton*>(QStringLiteral("kifuStatsRefreshBtn"));
        QVERIFY(tabs && statsNamesEdit && statsRefreshBtn);
        tabs->setCurrentIndex(1);
        statsNamesEdit->setText(hero);
        statsRefreshBtn->click();
        QApplication::processEvents();
        QTest::qWait(80);
        QVERIFY(dialog.grab().save(QDir(outDir).filePath(QStringLiteral("library-stats.png"))));
        dialog.reject();
    }
};

QTEST_MAIN(TestKifuLibrary)
#include "tst_kifu_library.moc"
