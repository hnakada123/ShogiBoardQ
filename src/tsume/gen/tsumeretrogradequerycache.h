#ifndef TSUMERETROGRADEQUERYCACHE_H
#define TSUMERETROGRADEQUERYCACHE_H

/// @file tsumeretrogradequerycache.h
/// @brief 逆算生成器の 2 層探索キャッシュ（高速 LRU / 厳密証明共有）と余詰免疫フィルタの統合管理

#include "boundedcache.h"
#include "mateoracle.h"
#include "tsumeimmunefilter.h"
#include "tsumematecache.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <cstddef>
#include <string>

/**
 * @brief 逆算生成で使う 2 層キャッシュ（高速 LRU キャッシュ・厳密証明キャッシュ）と免疫フィルタ
 *
 * 局面キーの正規化・厳密キャッシュ登録前の詰み手順検証・免疫エピトープの学習/照合・
 * チェックポイント JSON との入出力を一元管理する。
 */
class TsumeRetrogradeQueryCache
{
public:
    static constexpr std::size_t kDefaultFastCapacity = 100000;
    static constexpr std::size_t kDefaultStrictCapacity = 200000;

    explicit TsumeRetrogradeQueryCache(std::size_t fastCapacity = kDefaultFastCapacity,
                                       std::size_t strictCapacity = kDefaultStrictCapacity);

    /// 全キャッシュ・免疫フィルタ・スキップ件数を初期化する
    void clear();

    /// 高速 LRU キャッシュから評価済み応答を参照する
    const MateAnswer* findFast(const QString& sfen) const;
    /// ローカル事前選別で解けた結果を高速キャッシュへ記録する
    void recordLocalSolved(const QString& sfen, const MateAnswer& answer);
    /// 外部オラクルの応答を記録する（厳密問い合わせ時は手順検証の上で厳密キャッシュへも登録）
    void recordOracleAnswer(const QString& sfen, const MateAnswer& answer, bool wasStrict);

    /// 厳密証明パイプラインへ渡す共有厳密キャッシュ
    TsumeMateCache* strictCache() { return &m_strictCache; }
    const TsumeMateCache& strictCache() const { return m_strictCache; }

    /// 免疫エピトープを追加・照合・学習する
    void addImmuneEpitope(const QString& token);
    bool matchesImmuneLine(const QString& sfen, const QStringList& pv, bool allowFinalMoveAlternatives);
    QString learnImmuneFromLine(const QString& sfen, const QStringList& path,
                                const QString& mainMove, const QString& cookMove);

    int immuneSkipped() const { return m_immuneSkipped; }
    int immuneEpitopeCount() const { return m_immuneLib.size(); }

    /// チェックポイント JSON への書き出し・復元
    void writeCheckpoint(QJsonObject& root) const;
    void readCheckpoint(const QJsonObject& root);

private:
    BoundedCache<std::string, MateAnswer, CacheEvictionPolicy::Lru> m_fastCache;
    TsumeMateCache m_strictCache;
    TsumeImmuneFilter::EpitopeLibrary m_immuneLib;
    int m_immuneSkipped = 0;
};

#endif // TSUMERETROGRADEQUERYCACHE_H
