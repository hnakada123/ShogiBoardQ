#ifndef KIFULIBRARYSCANNER_H
#define KIFULIBRARYSCANNER_H

/// @file kifulibraryscanner.h
/// @brief 棋譜ファイル・フォルダを走査し、メタデータ・自動戦型判定・圧縮局面列を抽出するスレッドセーフスキャナ

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <optional>

#include "kifulibrarytypes.h"
#include "threadtypes.h"

class JosekiOpeningDetector;

/**
 * @brief GUI・SQL 非依存の棋譜スキャナ
 *
 * KifuLoadParser・JosekiOpeningDetector・YaneuraouPacked を組み合わせ、ワーカースレッド上で
 * 安全に差分フォルダスキャンを実行できる。
 */
namespace KifuLibraryScanner {

/// 差分スキャン判定用のファイルサイズ・更新時刻
struct FileStamp {
    qint64 fileSize = 0;
    qint64 fileMtimeMs = 0;

    bool operator==(const FileStamp& other) const
    {
        return fileSize == other.fileSize && fileMtimeMs == other.fileMtimeMs;
    }
};

/// 複数フォルダ一括スキャンの結果
struct BatchResult {
    QList<KifuLibraryScannedGame> updated; ///< 新規または更新された棋譜の解析結果
    QStringList presentPaths;              ///< フォルダ配下に現在存在する全対象棋譜パス
    int unchangedCount = 0;                ///< 未変更のため再解析を省略した件数
    int skippedCount = 0;                  ///< 読み込み失敗・局面のみ等で除外した件数
    bool canceled = false;
};

/// 1 局面の SFEN を同一局面検索用の 32 バイト PackedSfen BLOB に変換する（不正局面は空 QByteArray）
QByteArray packPositionBlob(const QString& sfen);

/// 単一の棋譜ファイルを解析して索引データを構築する（局面のみファイルや不正棋譜は nullopt）
std::optional<KifuLibraryScannedGame> scanFile(const QString& filePath,
                                               const JosekiOpeningDetector& detector,
                                               const CancelFlag& cancel = {});

/// 指定フォルダ群を再帰走査し、knownStamps から変化があったファイルのみ解析する
BatchResult scanDirectories(const QStringList& directories,
                            const QHash<QString, FileStamp>& knownStamps,
                            const JosekiOpeningDetector& detector,
                            const CancelFlag& cancel = {},
                            const std::function<void(int current, int total)>& onProgress = {});

} // namespace KifuLibraryScanner

#endif // KIFULIBRARYSCANNER_H
