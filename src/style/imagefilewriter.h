#ifndef IMAGEFILEWRITER_H
#define IMAGEFILEWRITER_H

/// @file imagefilewriter.h
/// @brief QImage のファイル書き出し（フォーマット正規化・JPEG/WebP 品質統一・エラー整形）の共通ヘルパ

#include <QImage>
#include <QSet>
#include <QString>

namespace ImageFileWriter {

/// 書き出し可能なフォーマット一覧（小文字）を返す
QSet<QString> supportedFormats();

/// フォーマット名（または拡張子）を正規化する（小文字化、"jpg" → "jpeg"、空なら defaultFormat）
QString normalizeFormat(const QString& formatOrSuffix,
                        const QString& defaultFormat = QStringLiteral("png"));

/// 指定フォーマットが supportedFormats 内に含まれるか（"jpeg"/"jpg" を同値扱い）
bool isFormatAvailable(const QSet<QString>& formats, const QString& formatKey);

/// 画像を filePath へ書き出す（format が空なら拡張子から推定し正規化。jpeg/webp は品質 95 を適用）。
/// ownerOnly が true のときは最初から所有者限定（0600）で原子的に書き出す。
/// 失敗時は false を返し、errorOut へエラー文字列を設定する
bool write(const QImage& image, const QString& filePath,
           const QString& format = {}, QString* errorOut = nullptr, bool ownerOnly = false);

} // namespace ImageFileWriter

#endif // IMAGEFILEWRITER_H
