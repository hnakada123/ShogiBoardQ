#ifndef YANEURAOU_BOOK_ON_THE_FLY_H
#define YANEURAOU_BOOK_ON_THE_FLY_H

/// @file yaneuraoubookonthefly.h
/// @brief ソート済みやねうら王定跡（.db）のオンザフライ読取専用オープン

#include "josekibookresults.h"
#include "threadtypes.h"

#include <QString>

namespace YaneuraouDbOnTheFly {

/// ソート済み .db をオンザフライ読取専用ソースとして開く（非ソートなら outNotSorted = true）
JosekiLoadResult open(const QString &filePath, const CancelFlag &cancel = {}, bool *outNotSorted = nullptr);

} // namespace YaneuraouDbOnTheFly

#endif // YANEURAOU_BOOK_ON_THE_FLY_H
