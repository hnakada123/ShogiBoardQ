#ifndef KIFULIBRARYREPOSITORY_H
#define KIFULIBRARYREPOSITORY_H

/// @file kifulibraryrepository.h
/// @brief 棋譜ライブラリ・同一局面索引・個人戦績集計の SQLite リポジトリ

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QSqlDatabase>
#include <QString>
#include <QStringList>

#include <functional>

#include "kifulibraryscanner.h"
#include "kifulibrarytypes.h"

class JosekiOpeningDetector;

/**
 * @brief AppPaths::dataDirectory()/kifu_library.sqlite を管理し、棋譜検索と戦績統計を提供する
 *
 * PrivateSqliteDb により所有者限定権限（0700/0600）・WAL モード・明示カラム＋バインド変数のみで運用する。
 */
class KifuLibraryRepository : public QObject
{
    Q_OBJECT

public:
    explicit KifuLibraryRepository(const QString& dataDirectory = {}, QObject* parent = nullptr);
    ~KifuLibraryRepository() override;

    bool open();
    bool isOpen() const { return m_db.isOpen(); }
    QString lastError() const { return m_error; }

    /// 登録済みの全棋譜件数
    int totalRecordCount();

    /// 差分スキャン用の「ファイルパス → サイズ・更新時刻」辞書を返す
    QHash<QString, KifuLibraryScanner::FileStamp> knownFileStamps();

    /// スキャン済み棋譜群を 1 トランザクションで追加・更新する（局面 BLOB 索引も同期）
    bool upsertGames(const QList<KifuLibraryScannedGame>& games);

    /// 単一ファイルをその場で解析して追加・更新する（対局保存時の自動反映用）
    bool upsertSingleFile(const QString& filePath, const JosekiOpeningDetector& detector);

    /// 対象フォルダ folders のどれの下にもない棋譜を索引から外す（フォルダの登録を解除した後）。外した数を返す
    int removeOutside(const QStringList& folders);

    /// folders をスキャンした後の整理。removeOutside に加えて、ディスクにあるフォルダの下で見つからなかった
    /// （presentPaths に無い）棋譜を外す。今ディスクに無いフォルダ（外したドライブなど）の棋譜は残す。外した数を返す
    int pruneAfterScan(const QStringList& folders, const QSet<QString>& presentPaths);

    /// 条件に一致する棋譜レコードを検索する（対局日の新しい順）
    QList<KifuLibraryRecord> search(const KifuLibraryQuery& query);

    /// DB 内に登場する戦型・囲い storageId の一覧（空文字除く、重複なし）
    QStringList distinctOpeningAndCastleIds();

    /// DB 内に登場する手合割の一覧（空文字除く、重複なし）
    QStringList distinctHandicaps();

    /// DB 内で登場回数が多い対局者名上位 N 件を返す（自分の名前の初期候補用）
    QStringList frequentPlayerNames(int maxCount = 5);

    /// 指定した自分の対局者名リスト（大文字小文字無視・前後空白除去）について個人戦績と戦型別勝率を集計する
    KifuPlayerStats computePlayerStats(const QStringList& playerNames,
                                       const QString& handicapFilter = {});

signals:
    void libraryChanged();

private:
    bool createTables();
    /// 以前の版が "YYYY-MM-DD" にできずに入れた対局日を直す（ファイルは変わっていないので、スキャンでは直らない）
    bool normalizeStoredDates();
    bool upsertOneInTransaction(const KifuLibraryScannedGame& game);
    /// ファイルのパスが isStale を満たす棋譜を 1 トランザクションで外す（外した数。失敗したら何も外さず 0）
    int removeRecordsIf(const std::function<bool(const QString& canonicalPath)>& isStale);

    QString m_dataDirectory;
    QSqlDatabase m_db;
    QString m_error;
};

#endif // KIFULIBRARYREPOSITORY_H
