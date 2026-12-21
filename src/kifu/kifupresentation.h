#ifndef KIFUPRESENTATION_H
#define KIFUPRESENTATION_H

/// @file kifupresentation.h
/// @brief 画面に出す棋譜の表記（指し手・読み筋・終局語・対局情報の見出しと値）を表示言語と表記の設定に合わせる

#include <QString>
#include "notationstyle.h"
#include "shogimove.h"

class KifuBranchNode;
class Position;
class PvText;
struct RecordEntry;

// Presentation only. Never use these strings in a file writer or a protocol.
// 駒名・筋・段の表は core の ShogiNotation、日本語の指し手は KifMoveText（中国語の表記は、その駒名を
// 中国語の字形にしたもの。kanji）、英語表記の移動元の要否は KI2 と同じ判定（Ki2MoveNotation::annotate の sources）、
// 手合割の名前は core の Handicaps の表を使う。
namespace KifuPresentation {
using Notation = NotationStyle::Notation;
using Options = NotationStyle::Options;

inline Options options() { return NotationStyle::options(); }
/// 表記の設定（configure）を変えるたびに増える番号。表示用の文字列を覚えた側は、番号が変わったら作り直す
inline int revision() { return NotationStyle::revision(); }
QString rankLabel(int rank);
/**
 * @brief KIF の表記（KifMoveText が作る日本語の駒名と記号）を style の漢字の表記にする
 *
 * 中国語の表記は駒名の字を中国語の字形にする（簡体字は歩→步・飛→飞・銀→银・馬→马・龍→龙、繁体字は歩→步。
 * ほかの字と記号は同じ）。日本語表記と英語表記では何もしない（英語表記の手は KIF の表記から作らない）。
 */
QString kanji(QString kifText, Options style = options());
/// 局面 beforeSfen の上の1手 usi の表記（style の表記。駒のない移動元や読めない手は usi のまま）
QString move(const QString& beforeSfen, const QString& usi, Options style,
             bool includeSide = true);
/// 局面 before の上の1手 move の表記（style の表記。駒のない移動元からは駒を作らず USI のまま）。
/// 同じ局面の手を並べる一覧（定跡手のダイアログの合法手）は、局面を読み直さずにこれを使う
QString move(const Position& before, const UsiMove& move, Options style, bool includeSide = true);
/**
 * @brief 読み筋の表記（fullOrigin なら英語表記で移動元をすべて付ける）
 *
 * 日本語・中国語の表記は棋譜と同じ KIF の表記を続けて書き、同じマスへの手は「同」と書く（開始局面に至った手も見る）。
 * 英語表記は1手ずつ空白で区切る。終局の宣言（resign・win）は手番の印と終局語、末尾の注記はそのまま付ける。
 * 局面と合う手が1つも無ければ、エンジンが送った語のまま返す。
 */
QString pv(const PvText& line, bool fullOrigin = false);
/// 読み筋の ply 手目（1から）の表記（日本語・中国語の表記は「同」も付ける）
QString pvMove(const PvText& line, int ply);
/// 読み筋の手の後に続く語（終局の宣言は手番の印と終局語、末尾の注記はそのまま。局面と合う手が1つも無ければ
/// エンジンが送った語のまま。無ければ空）。局面を伴わないので、読み筋の手数には入らない
QString pvEnding(const PvText& line);
/// 盤上の駒の表記（日本語表記は「▲８三成香」（中国語の表記は駒名が中国語の字形）、英語表記は「▲+L8c」。手番の印は駒の持ち主）
QString piece(Piece piece, BoardSquare square);
/// side の持ち駒（飛・角・金・銀・桂・香・歩の順。日本語表記は「飛 歩二」、中国語（簡体字）表記は「飞 步二」、英語表記は「R, P×2」。無ければ「なし」）
QString hand(const Position& position, Turn side);
/// 1手の表記（手数・分岐の印は付けない）。日本語・中国語の表記なら棋譜の表記 kifText（kanji）、英語表記なら
/// 指す前の局面 beforeSfen と指し手 usi から作る（usi が無ければ kifText のまま）
QString moveLabel(const QString& kifText, const QString& beforeSfen, const QString& usi, bool fullOrigin = false);
/**
 * @brief 棋譜の1行（指した手・終局）の表記（手数・分岐の印は付けない）
 * @param beforeSfen 指す前の局面（英語表記で使う）
 *
 * 指した手は moveLabel と同じ。終局の行は手番の印と、表示言語に合わせた終局語（entry.terminal から作る）。
 * 指し手を読めなかった行は棋譜の表記のまま。
 */
QString entryLabel(const RecordEntry& entry, const QString& beforeSfen, bool fullOrigin = false);
/// 分岐ツリーのノード1つの表記（指す前の局面は親のノード。棋譜欄・分岐候補欄・分岐ツリー・手順の削除の確認で共通）
QString nodeLabel(const KifuBranchNode& node, bool fullOrigin = false);
/// 棋譜欄の1行（手数を4桁に右寄せして前に付け、分岐がある手には branchMark を付ける）
QString numberedLabel(int ply, const QString& label, bool branch);
/// 分岐がある手に付ける印（日本語・中国語の表記は "+"、英語表記は " [+]"）
QString branchMark();
/// 棋譜解析で、読み筋の代わりに出す定跡の印（表示言語に合わせる）
QString bookLabel();
/// 情報欄の「探索手」に出す定跡手の表記（例「▲７六歩(77)（定跡 82.1%）」。出現頻度の無い定跡（ratioPercent が 0 以下）は割合を書かない）
QString bookMove(const QString& move, double ratioPercent);

QString infoKey(const QString& canonical);
QString infoValue(const QString& key, const QString& raw);
}

#endif
