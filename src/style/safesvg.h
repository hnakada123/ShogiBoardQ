#ifndef SAFESVG_H
#define SAFESVG_H

/// @file safesvg.h
/// @brief 非信頼 SVG の静的安全性検証およびメモリ上レンダリング（ファイル再オープン TOCTOU 排除）

#include <QByteArray>
#include <QIcon>
#include <QImage>
#include <QSize>
#include <QString>

namespace SafeSvg {

/// SVG 検証ポリシー
enum class Policy {
    StrictCustom, ///< 非信頼カスタム駒パック向け（<image> を含め外部/データ参照を一律拒否）
    BundledPiece, ///< 公式同梱駒向け（検証済み有界 PNG の data: URI <image> のみ例外許容）
};

inline constexpr int kMaxElements = 4096;
inline constexpr int kMaxNestingDepth = 32;
inline constexpr int kMaxAttributesPerElement = 64;
inline constexpr int kMaxEmbeddedImages = 2;
inline constexpr qint64 kMaxEmbeddedRasterBytes = 2LL * 1024 * 1024;
inline constexpr int kMaxEmbeddedRasterDimension = 2048;
inline constexpr int kAllocationLimitMb = 32;

/// 読み込み済み SVG バイト列の安全性を検証する（DTD・危険要素・外部参照・<use>・過大構造を拒否）
bool validateSvgBytes(const QByteArray& bytes, Policy policy, QString& errorMessage);

/// 検証済み SVG バイト列をファイル再オープンなしで指定ピクセル寸法へ描画する
QImage renderSvgBytes(const QByteArray& bytes, const QSize& pixelSize);

/// 検証済み SVG バイト列をメモリ保持し、任意解像度・HiDPI で描画できる QIcon を生成する
QIcon createMemorySvgIcon(const QByteArray& bytes);

} // namespace SafeSvg

#endif // SAFESVG_H
