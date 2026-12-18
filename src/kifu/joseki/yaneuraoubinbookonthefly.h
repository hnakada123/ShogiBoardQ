#ifndef YANEURAOU_BIN_BOOK_ON_THE_FLY_H
#define YANEURAOU_BIN_BOOK_ON_THE_FLY_H

/// @file yaneuraoubinbookonthefly.h
/// @brief やねうら王バイナリ定跡（.ybb）のオンザフライ読取専用オープン

#include "josekibookresults.h"
#include "threadtypes.h"

#include <QString>

namespace YaneuraouYbbOnTheFly {

/// 巨大な .ybb ファイルを全件展開せず読み取り専用オンザフライ二分探索で開く（ファイルサイズ上限なし）
JosekiLoadResult open(const QString &filePath, const CancelFlag &cancel = {});

} // namespace YaneuraouYbbOnTheFly

#endif // YANEURAOU_BIN_BOOK_ON_THE_FLY_H
