#ifndef YANEURAOUBOOKCODEC_H
#define YANEURAOUBOOKCODEC_H

/// @file yaneuraoubookcodec.h
/// @brief やねうら王定跡形式（YANEURAOU-DB2016）のバイト列読み込み・保存コーデック

#include <QString>

#include "josekibook.h"
#include "threadtypes.h"

/**
 * @brief やねうら王定跡ファイル（.db）の読み込み・保存（キャンセル対応・バイト列直接パース）
 */
class YaneuraouBookCodec
{
public:
    [[nodiscard]] static JosekiLoadResult load(const QString &filePath, const CancelFlag &cancel = {});
    [[nodiscard]] static JosekiSaveResult save(const QString &filePath, const JosekiBook &book,
                                               const CancelFlag &cancel = {});

private:
    struct Loader;
};

#endif // YANEURAOUBOOKCODEC_H
