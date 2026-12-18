#ifndef YANEURAOU_BOOK_PARSER_H
#define YANEURAOU_BOOK_PARSER_H

/// @file yaneuraoubookparser.h
/// @brief やねうら王定跡形式（YANEURAOU-DB2016）の共通行構文・UTF-8 境界安全パーサ

#include <QByteArray>
#include <QByteArrayView>
#include <QString>

namespace YaneuraouDbParser {

/// 全件読み込みとオンザフライ読み込みで共有する .db 1 行の構文解析結果
struct ParsedLine {
    enum class Kind { Header, Comment, Sfen, Move, InvalidMove };

    Kind kind = Kind::InvalidMove;
    QByteArrayView payload;      ///< Comment は '#' 以降、Sfen は "sfen " 以降
    QByteArrayView move;         ///< 指し手トークン
    QByteArrayView safeNextMove; ///< 有効な予想応手トークン（無効・"none" なら空）
    qint32 value = 0;
    qint32 depth = 0;
    qint32 frequency = 0;
    QByteArrayView inlineComment;
    int fieldCount = 0;
};

/// ASCII 空白を前後から除去したビューを返す
QByteArrayView trimmedBytes(QByteArrayView view);

/// トリム済みの非空 1 行を分類・解析する（全件・オンザフライ共通の唯一の正本）
ParsedLine classifyLine(QByteArrayView trimmed);

/// "sfen " を除いた局面行本体を正規化キーと手数へ解析する
bool parseSfenHeaderBody(QByteArrayView body, QByteArray &outKey, int &outPly);

/// "sfen ..." の 1 行全体を正規化キーと手数へ解析する
bool parseSfenHeaderLine(QByteArrayView line, QByteArray &outKey, int &outPly);

/// マルチバイト UTF-8 文字の途中で切断しないよう安全に上限文字数以内でデコードする
QString decodeUtf8Bounded(QByteArrayView raw, qsizetype maxChars);

/// 既存コメントへ 1 行分の UTF-8 コメントを文字数上限内で追記する
void appendBoundedComment(QString &comment, QByteArrayView rawExtra);

/// 指し手行の 6 フィールド目以降（インラインコメント）を正規化して返す
QString normalizeInlineComment(QByteArrayView rest);

/// 読み込み完了時のヘッダ・SFEN・指し手存在フラグを検証し、不備があれば翻訳済みエラー文を返す
QString validateLoadFlags(const QString &filePath, bool hasValidHeader, bool hasSfenLine, bool hasMoveLine,
                          bool hasContentLine);

} // namespace YaneuraouDbParser

#endif // YANEURAOU_BOOK_PARSER_H
