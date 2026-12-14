#ifndef JOSEKIBOOKRESULTS_H
#define JOSEKIBOOKRESULTS_H

/// @file josekibookresults.h
/// @brief 定跡ファイルの読み込み・保存結果の値型（コーデック・レジストリ・ファサード間の共通契約）

#include <QString>
#include <memory>

#include "josekibook.h"
#include "josekibooksource.h"

/// 定跡ファイルの読み込み結果（ワーカースレッドで作り、メインスレッドで使う値）
struct JosekiLoadResult {
    bool success = false;
    bool canceled = false;
    QString errorMessage;
    JosekiBook book;
    /// オンザフライ／読み取り専用で開いた場合の参照元（非 null のとき book は空）
    std::shared_ptr<const JosekiBookSource> readOnlySource;

    bool isReadOnly() const { return readOnlySource != nullptr; }
};

/// 定跡ファイルの保存結果
struct JosekiSaveResult {
    bool success = false;
    bool canceled = false;
    QString errorMessage;
    int savedCount = 0;  ///< 書いた局面の登録（sfen 行）の数
};

#endif // JOSEKIBOOKRESULTS_H
