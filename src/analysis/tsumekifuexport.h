#ifndef TSUMEKIFUEXPORT_H
#define TSUMEKIFUEXPORT_H

/// @file tsumekifuexport.h
/// @brief 詰将棋対局で調べた手順と変化を、変化付きの棋譜にする（「棋譜をコピー」「棋譜を保存…」）

#include "kifuexport.h"
#include "kifparsetypes.h"
#include <QList>
#include <QStringList>
#include <memory>

class KifuBranchTree;

namespace TsumeKifuExport {

/// 開始局面からの手順1本
struct Line {
    QStringList moves;   ///< USI の手
    int commentPly = -1; ///< comment を付ける手（moves の添字。付けなければ -1）
    QString comment;
};

/**
 * @brief 開始局面 startSfen からの手順を分岐ツリーにした棋譜（形式は書き出すときに選ぶ）
 *
 * 最初の手順が本譜で、ほかの手順は本譜（と先に入れた手順）から分かれた所で変化になる。同じ手は1つの手にまとめ、
 * 同じ手に複数のコメントがある場合は最初の非空コメントを採用する。最後の局面で手番の側に指せる手が無ければ
 * （詰み）、「詰み」で終える。局面に合わない手があれば、その手順はその手の前までにする。
 */
class Record
{
public:
    Record(const QString& startSfen, const QList<Line>& lines, const QList<KifGameInfoItem>& gameInfo);
    ~Record();
    Record(const Record&) = delete;
    Record& operator=(const Record&) = delete;
    Record(Record&&) noexcept;
    Record& operator=(Record&&) noexcept;

    /// format の行（先頭行の文字コードの宣言は encoding。保存では KifuSaveFile が拡張子から決めて渡す）
    QStringList lines(KifuFormat format, KifuEncoding encoding = KifuEncoding::Utf8) const;
    /// format で書くと失うもの（変化を書けない形式など。保存の確認に使う）
    KifuExport::Loss lossIn(KifuFormat format) const;

private:
    std::unique_ptr<KifuBranchTree> m_tree;
    KifuExportMetadata m_metadata;
};

} // namespace TsumeKifuExport

#endif
