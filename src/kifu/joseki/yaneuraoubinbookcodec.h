#ifndef YANEURAOUBINBOOKCODEC_H
#define YANEURAOUBINBOOKCODEC_H

/// @file yaneuraoubinbookcodec.h
/// @brief やねうら王バイナリ定跡形式（.ybb / YANE-BINBOOK-V1）の読み込み・保存コーデック

#include <QString>

#include "josekibookresults.h"
#include "threadtypes.h"

/**
 * @brief やねうら王バイナリ定跡ファイル（.ybb）の読み込み・保存（キャンセル対応）
 */
class YaneuraouBinBookCodec
{
public:
    /// ファイル先頭が YANE-BINBOOK-V1 マジックと一致するか（通常ファイルのみ確認）
    [[nodiscard]] static bool hasYbbMagic(const QString &filePath);

    [[nodiscard]] static JosekiLoadResult load(const QString &filePath, const CancelFlag &cancel = {});
    /// 巨大な .ybb ファイルを全件展開せず読み取り専用オンザフライ二分探索で開く（ファイルサイズ上限なし）
    [[nodiscard]] static JosekiLoadResult openOnTheFly(const QString &filePath, const CancelFlag &cancel = {});
    [[nodiscard]] static JosekiSaveResult save(const QString &filePath, const JosekiBook &book,
                                               const CancelFlag &cancel = {});
};

#endif // YANEURAOUBINBOOKCODEC_H
