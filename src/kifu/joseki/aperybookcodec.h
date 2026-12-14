#ifndef APERYBOOKCODEC_H
#define APERYBOOKCODEC_H

/// @file aperybookcodec.h
/// @brief Apery 定跡形式（.bin）の Zobrist ハッシュ・16bit 指し手変換およびオンザフライ読み込みコーデック

#include "josekibookresults.h"
#include "shogiposition.h"
#include "threadtypes.h"

#include <QString>
#include <QStringView>
#include <cstdint>
#include <optional>

/**
 * @brief Apery 定跡ファイル（.bin）の読み取り専用オンザフライ参照コーデック
 *
 * Apery 形式は 16 バイト固定長レコード（64bit Zobrist ハッシュ昇順・16bit 指し手・16bit 出現回数・32bit 評価値）
 * で構成され、局面文字列（SFEN）を持たないため読み取り専用オンザフライ二分探索で参照する。
 */
class AperyBookCodec
{
public:
    /// 局面から Apery 定跡用の 64bit Zobrist ハッシュ値を計算する
    [[nodiscard]] static std::uint64_t hash(const Position &position);
    /// SFEN 文字列から Apery 定跡用の 64bit Zobrist ハッシュ値を計算する（不正 SFEN は nullopt）
    [[nodiscard]] static std::optional<std::uint64_t> hashFromSfen(QStringView sfen);

    /// USI 指し手文字列を Apery 16bit 指し手値へ符号化する（不正な場合は nullopt）
    [[nodiscard]] static std::optional<std::uint16_t> encodeMove16(QStringView usiMove);
    /// Apery 16bit 指し手値を USI 指し手文字列へ復号する（不正な場合は nullopt）
    [[nodiscard]] static std::optional<QString> decodeMove16(std::uint16_t fromToPro);

    /// .bin ファイルを読み取り専用オンザフライ参照として開く（ファイルサイズ上限なし）
    [[nodiscard]] static JosekiLoadResult openOnTheFly(const QString &filePath, const CancelFlag &cancel = {});
};

#endif // APERYBOOKCODEC_H
