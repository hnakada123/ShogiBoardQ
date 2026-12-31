#ifndef GAMEDATETEXT_H
#define GAMEDATETEXT_H

/// @file gamedatetext.h
/// @brief 対局情報の日付・日時の読み取り（棋譜ライブラリの対局日・CSA への変換で同じ規則を使う）

#include <QString>
#include <optional>

/**
 * @brief 対局情報の「対局日」「開始日時」「終了日時」の値を読む
 *
 * 書式はソフトによって違う。年月日は「2024/05/05」「2024-05-05」「2024.05.05」「2024年05月05日」（1桁の月日も）、
 * 時刻は「15:05:40」「15時05分40秒」を読み、間の曜日や「T」は読み飛ばす。秒まで無い時刻は読まない。
 */
namespace GameDateText {

struct Parsed {
    QString year;    ///< 4桁
    QString month;   ///< 2桁
    QString day;     ///< 2桁
    QString time;    ///< "HH:MM:SS"（無ければ空）
};

/// 値の中の最初の日付を読む（年月日のそろった日付が無ければ空）
std::optional<Parsed> parse(const QString& text);

/// 並べ替えのできる日付 "YYYY-MM-DD"（読めなければ空の文字列）
QString isoDate(const QString& text);

} // namespace GameDateText

#endif // GAMEDATETEXT_H
