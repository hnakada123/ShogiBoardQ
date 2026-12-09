#ifndef PACKEDSFEN_H
#define PACKEDSFEN_H

/// @file packedsfen.h
/// @brief やねうら王 PackedSfen（32バイト局面圧縮）と Move16（2バイト指し手）の相互変換

#include <QByteArray>
#include <QByteArrayView>
#include <QString>
#include <QStringView>
#include <array>
#include <cstdint>
#include <optional>

#include "shogiposition.h"

namespace YaneuraouPacked {

/// やねうら王 PackedSfen（256bit = 32bytes 固定長）
using PackedSfen = std::array<std::uint8_t, 32>;

/// やねうら王 Move16 の特殊値
inline constexpr std::uint16_t kMoveNone = 0x0000u;
inline constexpr std::uint16_t kMoveNull = (1u << 7) + 1u;
inline constexpr std::uint16_t kMoveResign = (2u << 7) + 2u;
inline constexpr std::uint16_t kMoveWin = (3u << 7) + 3u;
inline constexpr std::uint16_t kMoveDropBit = 1u << 14;
inline constexpr std::uint16_t kMovePromoteBit = 1u << 15;

/// 局面を PackedSfen（32バイト）へ圧縮する（双玉・片玉・無玉対応）。駒枚数超過などの不正局面は nullopt
std::optional<PackedSfen> pack(const Position &position, QString *error = nullptr);

/// 手数なしの正規化 SFEN キー（"盤 手番 持ち駒"）から直接 PackedSfen へ圧縮する
std::optional<PackedSfen> packFromSfenKey(QByteArrayView sfenKey, QString *error = nullptr);

/// PackedSfen（32バイト）から局面を復元する。不正なビット列・駒数超過は nullopt
std::optional<Position> unpack(const PackedSfen &packed, int ply = 1, QString *error = nullptr);

/// PackedSfen（32バイト）から手数なしの正規化 SFEN キー（"盤 手番 持ち駒"）へ直接復元する
bool unpackToSfenKey(const PackedSfen &packed, QByteArray &outKey, QString *error = nullptr);

/// USI 指し手文字列（および none / null / 0000 / pass / resign / win）をやねうら王 Move16 へ変換する
std::optional<std::uint16_t> encodeMove16(QStringView text);
std::optional<std::uint16_t> encodeMove16Bytes(QByteArrayView text);

/// やねうら王 Move16 を USI 文字列（および none / null / resign / win）へ変換する。不正な値は nullopt
std::optional<QString> decodeMove16(std::uint16_t move16);
/// やねうら王 Move16 を ASCII バイト列へ書き出す（out に追記）。不正な値は false
bool appendDecodedMove16(std::uint16_t move16, QByteArray &out);

} // namespace YaneuraouPacked

#endif // PACKEDSFEN_H
