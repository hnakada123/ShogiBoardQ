#ifndef PIECEBUNDLEDFONT_H
#define PIECEBUNDLEDFONT_H

/// @file piecebundledfont.h
/// @brief 駒の制作に使う同梱の楷書体（同梱駒のフォルダの fonts/ に置いたフォントファイル）

#include <QRawFont>
#include <QString>

/**
 * @brief 同梱の楷書体（Yuji Syuku、SIL Open Font License 1.1）
 *
 * OS の書体としては登録せず、フォントファイルを直接読む（アプリのほかの文字の表示は変えない）。
 * ファイルは同梱駒のフォルダ（`PieceStyleCatalog::bundledPiecesDirectory()`）の `fonts/` にある。
 */
namespace PieceBundledFont {

/// 書体の名前（画面と案内に出す）
QString displayName();

/// フォントファイルの場所（見つからなければ空）
QString filePath();

/// 使えるか（ファイルがあって読める）
bool isAvailable();

/// 字形を取り出すための書体（1000 px。読めなければ無効）。メインスレッドから呼ぶ
QRawFont rawFont();

} // namespace PieceBundledFont

#endif // PIECEBUNDLEDFONT_H
