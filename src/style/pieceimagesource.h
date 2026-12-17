#ifndef PIECEIMAGESOURCE_H
#define PIECEIMAGESOURCE_H

/// @file pieceimagesource.h
/// @brief 画像の駒の元画像（利用者が選んだ画像）の読み込みと、駒セットのフォルダに置く形

#include <QByteArray>
#include <QCoreApplication>
#include <QImage>
#include <QString>

/**
 * @brief 画像の駒の元画像
 *
 * 利用者が選んだ画像ファイルは外から来たデータなので、通常のファイルだけを上限つきで読み、中身から形式を
 * 判定して PNG・JPEG・WebP・BMP だけを受け付ける（拡張子は信用しない）。画素数を確かめてから復号し、
 * 長辺 `kStoredLongSide` に縮めて持つ。縮めた画像は、透過があれば ARGB、無ければ RGB の形にそろえる。
 *
 * 駒セットのフォルダには `source_<駒ID>.png`（透過あり）か `source_<駒ID>.jpg`（透過なし）で置き、
 * 「駒を編集…」で位置を直すときに読み戻す。
 */
class PieceImageSource
{
    Q_DECLARE_TR_FUNCTIONS(PieceImageSource)

public:
    /// 選べる画像ファイルの上限（16 MiB）
    static constexpr qint64 kMaxInputBytes = 16LL * 1024 * 1024;
    /// 選べる画像の1辺の上限
    static constexpr int kMaxInputDimension = 8192;
    /// 選べる画像の画素数の上限（50 メガピクセル）
    static constexpr qint64 kMaxInputPixels = 50LL * 1000 * 1000;
    /// 持つ画像の長辺（これより大きい画像は縮める）
    static constexpr int kStoredLongSide = 1024;
    /// 駒セットのフォルダに置く元画像の上限（1 MiB。超えるときは縮める）
    static constexpr qint64 kMaxStoredBytes = 1LL * 1024 * 1024;

    /// 利用者が選んだ画像ファイルを読んで整える。読めなければ空の画像を返し、理由を errorOut に入れる
    static QImage load(const QString& path, QString* errorOut = nullptr);

    /// 画像ファイルの中身を読んで整える（load が、上限つきで読んだ中身を渡す）
    static QImage decode(const QByteArray& bytes, QString* errorOut = nullptr);

    /// 駒セットのフォルダの元画像を読む（path は駒パックの検証が確かめたファイル）。拡張子と中身の形式が
    /// 合わなければ読まない
    static QImage loadStored(const QString& path);

    /// 駒セットのフォルダに置くときのファイル名（`source_<駒ID>.png` か `.jpg`）
    static QString storedFileName(const QString& pieceId, const QImage& image);

    /// 駒セットのフォルダに置くバイト列（storedFileName の形式。上限を超えるときは縮めて作り直す）
    static QByteArray encode(const QImage& image);

    /// 画像を選ぶダイアログの絞り込み（この環境で読める形式だけ）
    static QString fileFilter();
};

#endif // PIECEIMAGESOURCE_H
