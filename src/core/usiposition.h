#ifndef USIPOSITION_H
#define USIPOSITION_H

/// @file usiposition.h
/// @brief エンジンに探索させる局面（開始局面と指し手の列）の値

#include <QMetaType>
#include <algorithm>
#include <QString>
#include <QStringList>
#include <QStringView>
#include <optional>

#include "shogiposition.h"
#include "usimove.h"

/**
 * @brief エンジンに探索させる局面
 *
 * 開始局面・そこから指した手の列（position コマンドの moves）・指した後の局面・局面に至った直前の手を持つ。
 * 直前の手は読み筋の「同」の基準と盤の強調に使う。開始局面だけを送る局面（"position sfen ..."）でも、
 * そこに至った手が分かっていれば持てる。
 * 手番・探索する局面・先読みの当たり外れは、position コマンドの文字列を読み直さずにこの値から求める。
 */
class UsiPosition
{
public:
    /// 空（エンジンに局面を送らない）
    UsiPosition() = default;
    /// 開始局面だけの局面（lastMove はその局面に至った手。分からなければ省く）
    explicit UsiPosition(const Position& start, std::optional<UsiMove> lastMove = std::nullopt);

    /// 完全な SFEN か "startpos" の局面。読めなければ nullopt
    static std::optional<UsiPosition> fromSfen(QStringView sfen, std::optional<UsiMove> lastMove = std::nullopt);
    /// 開始局面（完全な SFEN）から手を順に指した局面。読めない・指せない手があれば nullopt
    static std::optional<UsiPosition> fromMoves(QStringView startSfen, const QList<UsiMove>& moves);
    /**
     * @brief 開始局面から moves を順に指した手順の、fromPly〜toPly 手目の後の各局面
     *
     * 指した手の列は全部の局面で共有する（局面ごとに手順を複製すると、手数の二乗のメモリになる）。
     * 範囲が手順の外か、読めない・指せない手があれば nullopt
     */
    static std::optional<QList<UsiPosition>> alongMoves(QStringView startSfen, const QList<UsiMove>& moves,
                                                        int fromPly, int toPly);
    /// position コマンドを語に分けた値（局面・指し手として読めるかは確かめない）
    struct Words {
        /// 開始局面（"startpos" は平手の SFEN。ほかは書かれた SFEN の3つか4つの欄を空白1つでつないだもの）
        QString start;
        /// 開始局面の後の語（"moves" は除く）
        QStringList moves;
        /// 前に "position" を書いた（position コマンドの行。局面集はその指し手を指した後の局面にする）
        bool positionCommand = false;
        /// 開始局面を "startpos" で書いた
        bool startpos = false;
        /// maxMoves 上限により後続の指し手トークンを切り捨てた
        bool movesTruncated = false;
        /// 手数の欄を省いた開始局面に手数 1 を補った SFEN
        QString completeStart() const;
    };
    /**
     * @brief position コマンド（"position startpos moves ..." / "position sfen ... moves ..."）を語に分ける
     *
     * position コマンド・局面の文字列の読み方はここだけで決める（parse・sfenOf・棋譜の USI 形式の読み込み・
     * 局面集ファイルの行 PositionCollectionFile::parseLine が使う）。
     * "position"・"sfen"・"moves" は省け、"position"・"sfen"・"startpos"・"moves" は大文字と小文字を区別しない。
     * SFEN は盤・手番・持ち駒の3つの欄と、数字だけなら手数の欄。開始局面の欄が3つに足りなければ nullopt。
     * maxMoves >= 0 のときは指し手を最大 maxMoves 手までで打ち切り、残余があれば movesTruncated を true にする。
     */
    static std::optional<Words> split(QStringView text, qsizetype maxMoves = -1);
    /**
     * @brief position コマンドを読む（split で分け、開始局面から手を順に指す）
     *
     * 読めない・指せない手があれば nullopt を返し、error に理由を入れる
     */
    static std::optional<UsiPosition> parse(QStringView text, QString* error = nullptr);
    /**
     * @brief 局面の文字列（"position"・"sfen" の接頭辞・"startpos" を含んでよい）の SFEN
     *
     * "startpos" は平手の SFEN にし、手数を省いた形はそのまま返す。指し手を含むか語に分けられなければ、
     * 前後の空白を除いた文字列のまま返す（局面として読めるかは確かめない）
     */
    static QString sfenOf(QStringView text);

    bool isEmpty() const { return !m_valid; }

    /// 開始局面（完全な SFEN）
    QString startSfen() const { return m_valid ? m_start.toSfen() : QString(); }
    /// 開始局面から指した手（USI 形式）
    QStringList moves() const { return m_moves.first(m_moveCount); }
    /// 指した後の局面（探索する局面）
    const Position& position() const { return m_position; }
    /// 探索する局面の SFEN
    QString sfen() const { return m_valid ? m_position.toSfen() : QString(); }
    /// 探索する局面の手番
    Turn sideToMove() const { return m_position.sideToMove(); }
    /// 探索する局面に至った直前の手（開始局面で、至った手が分からなければ nullopt）
    const std::optional<UsiMove>& lastMove() const { return m_lastMove; }

    /// この局面から1手指した局面（指せなければ nullopt）
    std::optional<UsiPosition> withMove(const UsiMove& move) const;
    /// この局面をインプレースで1手進める（指せなければ false。連続更新時の O(N^2) コピーを避ける）
    bool applyMove(const UsiMove& move) { return advance(move); }

    /// エンジンに送る position コマンド（空なら空文字）
    QString command() const;

    /**
     * @brief 開始局面と指し手の列を position コマンドの文字列にする（指し手が指せるかは確かめない）
     *
     * 開始局面が空か平手（手数 1）なら "position startpos"、それ以外は書かれた SFEN のまま
     * "position sfen ..." にする。command() と棋譜の USI 形式の書き出しが共有する。
     */
    static QString commandFor(const QString& startSfen, const QStringList& moves);

    friend bool operator==(const UsiPosition& a, const UsiPosition& b)
    {
        if (a.m_valid != b.m_valid) return false;
        if (!a.m_valid) return true;
        return a.m_start == b.m_start && a.m_moveCount == b.m_moveCount
               && std::equal(a.m_moves.cbegin(), a.m_moves.cbegin() + a.m_moveCount, b.m_moves.cbegin())
               && a.m_lastMove == b.m_lastMove;
    }
    friend bool operator!=(const UsiPosition& a, const UsiPosition& b) { return !(a == b); }

private:
    /// この局面から1手指す（指せなければ false。そのときは使わない）
    bool advance(const UsiMove& move);

    bool m_valid = false;
    Position m_start;
    QStringList m_moves;          ///< 指した手。先頭の m_moveCount 手がこの局面の手順（alongMoves の局面どうしで共有する）
    qsizetype m_moveCount = 0;
    Position m_position;
    std::optional<UsiMove> m_lastMove;
};

Q_DECLARE_METATYPE(UsiPosition)

#endif // USIPOSITION_H
