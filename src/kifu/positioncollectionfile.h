#ifndef POSITIONCOLLECTIONFILE_H
#define POSITIONCOLLECTIONFILE_H

/// @file positioncollectionfile.h
/// @brief 局面集ファイル（1行1局面）の読み取り。局面集ビューアと詰将棋問題一覧で共有する

#include "shogiposition.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>

/**
 * @brief 局面集ファイルの1行の規則
 *
 * - 空行と `#` で始まる行（詰将棋局面生成が先頭に付けるコメント）は読み飛ばす。行頭の BOM と行末の CR は除く
 * - 局面は SFEN の4語（前に `sfen` を付けてもよい）か `startpos`。前に `position` を付けた USI の
 *   position コマンドも受け付ける
 * - 局面の後には `moves` と USI の指し手を続けられる。position コマンドの指し手は「指した後の局面」を表し、
 *   SFEN だけの行の指し手は「その局面からの参考手順」（詰将棋局面生成が保存した解答手順）を表す
 * - 局面は SfenValidator で確かめる。それ以外の語が続く行・指し手の形でない語がある行は読めない行
 */
namespace PositionCollectionFile {

/// 読めた1行
struct Line {
    int lineNumber = 0;       ///< ファイルの行番号（1始まり）
    QString startSfen;        ///< 書かれた局面（SFEN の4語。手数を省いた行は手数 1。startpos は平手の SFEN）
    QStringList moves;        ///< moves の後の指し手
    bool movesPlayed = false; ///< position コマンドの指し手（true）か、参考手順（false）か

    /// この行が表す局面（position コマンドなら指した後の局面）の正規化した SFEN。指せない手があれば空
    QString position() const;
    /// 参考手順（position コマンドの行では空）
    QStringList referenceMoves() const { return movesPlayed ? QStringList() : moves; }
};

/// 1 パス解析で検証済みの局面を一緒に返す行
///
/// メモリを抑えるため、position コマンドの指し手は resolvedSfen に適用した後で line.moves から除く。
/// 参考手順は、ファイル全体で kMaxReferenceMoves 手までだけを line.moves に残し、それより後の行は
/// 手の数（referenceMoveCount）だけを持つ
struct ParsedLine {
    Line line;
    QString resolvedSfen; ///< position コマンドの手を適用済みの正規化 SFEN（適用失敗なら空）
    Position position;    ///< 検証済み局面（resolvedSfen が非空のとき有効）
    bool blackKing = false;
    bool whiteKing = false;
    bool positionValid = false;
    int referenceMoveCount = 0; ///< 参考手順の手の数（line.moves に残さなかった分も数える）
};

/// 1つの局面集で読む行数の上限（1行ごとに局面を検査するので、行数がそのまま読み込みの時間になる）
inline constexpr qsizetype kMaxLines = 200'000;
/// parseWithPositions が1つの局面集で残す参考手順の手の数の上限（手を1つずつ文字列で持つので、
/// 長い手順の行ばかりのファイルではファイルの大きさの十数倍のメモリになる）
inline constexpr qsizetype kMaxReferenceMoves = 2'000'000;

/// ファイル全体の読み取り結果
struct Contents {
    QList<Line> lines;       ///< 読めた行（ファイルの順）
    QList<int> invalidLines; ///< 局面として読めなかった行の番号
    qsizetype unreadLines = 0; ///< 行数の上限（kMaxLines）を超えて読まなかった行の数
};

/// 1 パス解析の結果（検証済み Position を保持して再パースを避ける）
struct ParsedContents {
    QList<ParsedLine> lines;
    QList<int> invalidLines;
    qsizetype unreadLines = 0;
};

enum class LineKind { Skipped, Position, Invalid };

/// 1行を読む。読めた行なら Position を返して *line に書く
LineKind parseLine(const QString& text, int lineNumber, Line* line);
/// テキスト全体を読む（QStringView による 1 パス行走査）
Contents parse(const QString& text);
/// テキスト全体を 1 パスで読み、検証済み Position を保持した結果を返す。
/// cancel が true になったら、残りの行を読まずに戻る（結果は途中まで）
ParsedContents parseWithPositions(const QString& text, const std::atomic_bool* cancel = nullptr);

/// 局面集ファイルの中身
struct File {
    bool ok = false;
    QByteArray bytes; ///< ファイルの中身（詰将棋問題一覧が確認済みの局面集を見分けるのに使う）
    QString text;     ///< UTF-8 として読んだ文（parse に渡す）
    QString error;    ///< 読めなかった理由（表示言語に訳した文。ok なら空）
};

/// 局面集ファイルを読む。通常のファイルだけを上限（BoundedFile::kMaxCollectionBytes）まで読み、読めなければ
/// 理由を訳した文で返す。局面集ビューアと詰将棋問題一覧（TsumeCollectionSession::load）で共通
File readFile(const QString& path);
/// 局面集ファイルを開くダイアログの絞り込み（訳した文。局面集ビューアと詰将棋問題一覧で共通）
QString fileFilter();

} // namespace PositionCollectionFile

#endif // POSITIONCOLLECTIONFILE_H
