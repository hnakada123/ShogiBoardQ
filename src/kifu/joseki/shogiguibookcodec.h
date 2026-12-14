#ifndef SHOGIGUIBOOKCODEC_H
#define SHOGIGUIBOOKCODEC_H

/// @file shogiguibookcodec.h
/// @brief ShogiGUI 定跡形式（.sbk / Protocol Buffers）の読み込み・保存コーデック

#include "josekibookresults.h"

#include <QString>

/**
 * @brief ShogiGUI 定跡ファイル（.sbk）の読み込み・保存（外部依存なし・キャンセル対応）
 *
 * 局面グラフ（SBook -> SBookState -> SBookMove）を軽量な Protobuf ワイヤーリーダー／ライターで直接処理する。
 */
class ShogiGuiBookCodec
{
public:
    /// .sbk ファイルを読み込む（ワーカースレッドから呼べる）
    [[nodiscard]] static JosekiLoadResult load(const QString &filePath, const CancelFlag &cancel = {});

    /// 定跡データを .sbk 形式で保存する（QSaveFile によるアトミック書き込み）
    [[nodiscard]] static JosekiSaveResult save(const QString &filePath, const JosekiBook &book,
                                               const CancelFlag &cancel = {});
};

#endif // SHOGIGUIBOOKCODEC_H
