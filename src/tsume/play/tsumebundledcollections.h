#ifndef TSUMEBUNDLEDCOLLECTIONS_H
#define TSUMEBUNDLEDCOLLECTIONS_H

/// @file tsumebundledcollections.h
/// @brief アプリに付属する詰将棋問題集（手数ごとに1ファイル）の場所と一覧

#include <QList>
#include <QString>

/**
 * 付属の問題集は、実行ファイルの近くの決まった場所（配布の形ごとに違う）に tsume_<手数>ply_<題数>_<日付>.txt で置く。
 * 場所は版や配布の形で変わる（AppImage は起動のたびに変わる）ので、設定にはパスでなく storedName() の名前で覚える。
 */
namespace TsumeBundledCollections {

struct Entry {
    int plies = 0;    ///< 手数（3・5・7…）
    int count = 0;    ///< 題数（ファイル名の値）
    QString path;     ///< 絶対パス
};

/// 付属の問題集のフォルダ（見つからなければ空）
QString directory();
/// 付属の問題集（手数の順。同じ手数が複数あれば新しい日付の1つ）
QList<Entry> list();
/// path が付属の問題集なら、その手数（付属でなければ 0）
int pliesOf(const QString& path);
/// 手数 plies の問題集のパス（無ければ空）
QString pathFor(int plies);

/// 設定に覚える名前（付属なら "bundled:<手数>"、それ以外はパスのまま）
QString storedName(const QString& path);
/// storedName() の名前からパスに戻す（付属の問題集が無くなっていれば空）
QString resolve(const QString& storedName);

/// 試験用: 付属の問題集のフォルダを差し替える（空なら元に戻す）
void setDirectoryOverride(const QString& directory);

} // namespace TsumeBundledCollections

#endif // TSUMEBUNDLEDCOLLECTIONS_H
