#ifndef PARSECOMMON_H
#define PARSECOMMON_H

#include <QChar>
#include <QList>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <optional>
#include "kifparsetypes.h"
#include "shogitypes.h"

namespace KifuParseCommon {

// 改行区切りで追記（buf が空でなければ '\n' を挿入してから text を追加）
void appendLine(QString& buf, const QString& text);

// KIF/KI2共通：盤面枠行・ヘッダ行を判定（BODの数字行、罫線行、行頭の持駒見出し等）。
// 筋の数字の行は手数で始まる指し手の行に見えるので、指し手の行かを見る前に判定する
bool isBoardHeaderOrFrame(QStringView line);

// KIF/KI2共通：コメント行判定（先頭が '*' or '＊'）
bool isKifCommentLine(QStringView s);

// KIF/KI2共通：しおり行判定（先頭が '&'）
bool isBookmarkLine(QStringView s);

// KIF/KI2共通：棋譜の内容でない行（先頭が '#'・'＃'・'*'・'＊' のコメントか '&' のしおり）
bool isAnnotationLine(QStringView s);

// KIF/KI2共通：BOD持駒行の見出しが指す側（先手・後手・下手・上手の「持駒」「持ち駒」）。持駒行でなければ nullopt
std::optional<Turn> bodHandsSide(QStringView line);

// KIF/KI2共通：BOD持駒行判定
bool isBodHandsLine(QStringView line);

// KIF/KI2共通：最初の指し手より前の行から対局情報（「見出し：値」）を抽出
QList<KifGameInfoItem> extractHeaderGameInfo(const QStringList& headerLines);

} // namespace KifuParseCommon

#endif // PARSECOMMON_H
