#ifndef TSUMEPROBLEMLINE_H
#define TSUMEPROBLEMLINE_H

/// @file tsumeproblemline.h
/// @brief パース済み詰将棋局面＋PV の値型（スプライス・逆算・メトリクス間の反復パースを廃止）

#include <position.h>

#include <QString>
#include <QStringList>

#include <optional>

/**
 * @brief 正規化済み SFEN・パース済み shogi::Position・PV・攻め駒数を束ねる値型
 *
 * 1 ラウンド内で "<SFEN> moves <PV>" を文字列再連結・反復パースする無駄をなくすため、
 * パース結果を構造体として受け渡す。
 */
struct TsumeProblemLine {
    QString sfen;
    shogi::Position startPosition;
    QStringList pv;
    int attackPieces = 0;

    int plies() const { return static_cast<int>(pv.size()); }
    bool hasOddMoves() const { return !pv.isEmpty() && (pv.size() % 2 == 1); }

    /// "<SFEN> moves <PV>"（PV が空なら "<SFEN>"）へ整形する
    QString toSfenMovesString() const;

    /// "<SFEN> moves <PV>" または "<SFEN>" 文字列から 1 回だけパースして構築する
    static std::optional<TsumeProblemLine> parse(const QString& rawLine, bool requireMoves = true);

    /// 分離済みの sfen と pv から開始局面を 1 回だけパースして構築する
    static std::optional<TsumeProblemLine> fromSfenAndPv(const QString& sfen, const QStringList& pv);

    /// 既にパース済みの shogi::Position から再パースなしで構築する
    static TsumeProblemLine fromPositionAndPv(const QString& sfen, const shogi::Position& pos, const QStringList& pv);
};

#endif // TSUMEPROBLEMLINE_H
