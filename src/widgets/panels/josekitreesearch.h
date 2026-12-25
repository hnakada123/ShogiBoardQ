#ifndef JOSEKITREESEARCH_H
#define JOSEKITREESEARCH_H

/// @file josekitreesearch.h
/// @brief 定跡ツリーの図の検索（検索の語・一致した手・順に移る位置）

#include <QList>
#include <QString>

#include "josekitree.h"

class JosekiTreeDiagram;

/// 図に描いてある手から検索の語に一致するものを探し、印を付けて順にたどる
class JosekiTreeSearch
{
public:
    /// 検索の語を替える（前後の空白は除く）。変わったら true
    bool setQuery(const QString &query);
    /// 一致する手を探し直して印を付ける（図を描き直したときも呼ぶ）
    void apply(const JosekiTree::Snapshot &snapshot, const JosekiTreeDiagram &diagram);
    /// 一致を忘れる（検索の語は残す）
    void clearMatches();

    int matchCount() const { return static_cast<int>(m_matches.size()); }
    /// 次に一致した手へ進む（末尾の次は先頭）。一致が無ければ -1
    int next();

private:
    QString m_query;
    QList<int> m_matches;
    int m_cursor = -1;
};

#endif // JOSEKITREESEARCH_H
