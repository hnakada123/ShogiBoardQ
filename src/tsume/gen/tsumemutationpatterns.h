#ifndef TSUMEMUTATIONPATTERNS_H
#define TSUMEMUTATIONPATTERNS_H

#include "tsumeedittypes.h"

#include <QHash>
#include <QSet>

#include <random>
#include <utility>

/// 同じ応手列で攻手が2〜4手異なる採択作から、初形の駒配置と持駒の変更を学ぶ。
/// 手順は変更箇所を選ぶためにだけ使い、編集後の局面には解答を引き継がない。
class TsumeMutationPatterns
{
public:
    void observe(const QString& sfen, const QStringList& pv);
    QStringList propose(const QString& sfen, const QStringList& pv, const TsumeEditBoard::Limits& limits,
                        int budget, std::mt19937_64& rng) const;

private:
    struct Example {
        QString sfen;
        QStringList pv;
    };
    struct Change {
        int square;
        int before;
        int after;
    };
    struct Pattern {
        QList<std::pair<int, QString>> moves;
        QList<Change> squares;
        QList<std::pair<int, int>> handDeltas;
    };
    void learn(const Example& from, const Example& to, const QList<int>& different);

    QHash<QString, QList<Example>> m_byReplies;
    QList<Pattern> m_patterns;
    QSet<QString> m_seen;
};

#endif // TSUMEMUTATIONPATTERNS_H
