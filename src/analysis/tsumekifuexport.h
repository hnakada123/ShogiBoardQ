#ifndef TSUMEKIFUEXPORT_H
#define TSUMEKIFUEXPORT_H

/// @file tsumekifuexport.h
/// @brief 詰将棋対局で調べた手順と変化を、変化付きの KIF にする（「棋譜をコピー」）

#include "kifparsetypes.h"
#include <QList>
#include <QStringList>

namespace TsumeKifuExport {

/// 開始局面からの手順1本
struct Line {
    QStringList moves;   ///< USI の手
    int commentPly = -1; ///< comment を付ける手（moves の添字。付けなければ -1）
    QString comment;
};

/**
 * @brief 開始局面 startSfen からの手順を、分岐ツリーにして KIF の行にする
 *
 * 最初の手順が本譜で、ほかの手順は本譜（と先に入れた手順）から分かれた所で変化になる。同じ手は1つの手にまとめ、
 * コメントは新しく足した手にだけ付ける。最後の局面で手番の側に指せる手が無ければ（詰み）、「詰み」で終える。
 * 局面に合わない手があれば、その手順はその手の前までにする。書き出しは本体の保存・コピーと同じ KifuExport。
 */
QStringList kifLines(const QString& startSfen, const QList<Line>& lines, const QList<KifGameInfoItem>& gameInfo);

} // namespace TsumeKifuExport

#endif
