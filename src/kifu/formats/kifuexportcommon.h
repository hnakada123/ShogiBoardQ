#ifndef KIFUEXPORTCOMMON_H
#define KIFUEXPORTCOMMON_H

/// @file kifuexportcommon.h
/// @brief 棋譜エクスポータ（KIF/KI2/CSA/USI/USEN）で共通の文字列処理

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include "kifparsetypes.h"
#include "kifubranchtree.h"
#include "terminaltype.h"
#include "shogitypes.h"

namespace KifuExportCommon {

/**
 * @brief 1行に書く値（対局情報のキーと値・対局者名・定跡のコメント）の改行と制御文字を空白にする
 *
 * 読み込みは CR だけでも改行とみなすので、値に改行が残ると、読み直したときに別の行（手合割・指し手など）
 * として読まれる（通信対局のサーバーや読み込んだ棋譜から来た値でも起きる。セキュリティ監査 S9）。
 */
QString singleLine(const QString& text);

/// 複数行の本文（コメント・しおり）を行に分ける。CR LF・CR・LF のどれも改行とし、行の中の制御文字は空白にする
QStringList splitLines(const QString& text);

/// 「キー：値」の対局情報行（全角コロン。キーと値は singleLine で1行にする）
QString fwColonLine(const QString& key, const QString& value);

/**
 * @brief 書き出しで失う対局情報の見出し（書かれた順、重複なし）
 * @param isWritten その形式の書き出しが項目を書くか
 *
 * 値の無い項目と、棋譜のほかの部分から決まる項目（手合割は開始局面、「バージョン」は読み込んだファイルの形式の版）は
 * 書かなくても失わないので数えない。
 */
QStringList lostGameInfoKeys(const QList<KifGameInfoItem>& gameInfo,
                             const std::function<bool(const KifGameInfoItem&)>& isWritten);

/// 指し手の先頭の手番記号（▲△）を除く
QString removeTurnMarker(const QString& move);

/// しおり（改行区切り）を KIF/KI2 の「&名前」行として足す
void appendKifBookmarks(const QString& bookmark, QStringList& out);

/// コメント（改行区切り）を KIF/KI2 の「*本文」行として足す（後方互換の【しおり】は & 行にする）
void appendKifComments(const QString& comment, QStringList& out);

/**
 * @brief KIF/KI2 の終局行（「まで N手で…」）を作る
 * @param lastActualMoveNo 終局語を除いた最後の指し手の手数
 * @param terminal 終局の種類（Noneなら手数だけの行）
 * @param side 終局を記録した側
 * @param handicapNames 駒落ちの呼び方（下手・上手）で書くか
 *
 * Kifu for Windows と同じく、投了は「まで N手で先手の勝ち」、詰みは「まで N手で詰み」と書き、
 * 時間切れ・反則・入玉宣言・不戦などは終局の種類を明記する（KI2 は終局語の行がないため、
 * この行から終局の種類を読み戻す）。
 */
QString buildEndingLine(int lastActualMoveNo, TerminalType terminal, Turn side,
                        bool handicapNames, const QString& terminalText = {});

/// KIF/KI2 共通の変化ブロック出力（lineIdx = 1..N について空行と「変化：N手」を書き出し、fn(line, nodes) を呼ぶ）
template <typename Fn>
void appendVariationBlocks(const KifuBranchTree& recordTree, QStringList& out, Fn&& writeVariation)
{
    if (recordTree.isEmpty()) return;
    const QList<BranchLine> lines = recordTree.allLines();
    for (qsizetype lineIdx = 1; lineIdx < lines.size(); ++lineIdx) {
        const BranchLine& line = lines.at(lineIdx);
        out << QString();
        out << QStringLiteral("変化：%1手").arg(line.branchPly);
        writeVariation(line, line.nodesFrom(line.branchPly));
    }
}

} // namespace KifuExportCommon

#endif // KIFUEXPORTCOMMON_H
