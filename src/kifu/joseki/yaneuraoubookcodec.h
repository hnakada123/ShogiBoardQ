#ifndef YANEURAOUBOOKCODEC_H
#define YANEURAOUBOOKCODEC_H

/// @file yaneuraoubookcodec.h
/// @brief やねうら王定跡形式（YANEURAOU-DB2016）のバイト列読み込み・保存コーデック

#include <QString>

#include "josekibookresults.h"
#include "threadtypes.h"

/**
 * @brief やねうら王定跡ファイル（.db）の読み込み・保存（キャンセル対応・バイト列直接パース）
 */
class YaneuraouBookCodec
{
public:
    [[nodiscard]] static JosekiLoadResult load(const QString &filePath, const CancelFlag &cancel = {});
    /// 巨大なソート済み .db ファイルを全件展開せず読み取り専用オンザフライ二分探索で開く（ファイルサイズ上限なし）
    /// SFEN 昇順でない場合は *outNotSorted = true を設定して失敗を返す
    [[nodiscard]] static JosekiLoadResult openOnTheFly(const QString &filePath, const CancelFlag &cancel = {},
                                                       bool *outNotSorted = nullptr);
    [[nodiscard]] static JosekiSaveResult save(const QString &filePath, const JosekiBook &book,
                                               const CancelFlag &cancel = {});

private:
    struct Loader;
};

#endif // YANEURAOUBOOKCODEC_H
