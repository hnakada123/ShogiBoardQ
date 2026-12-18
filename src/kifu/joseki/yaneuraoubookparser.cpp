/// @file yaneuraoubookparser.cpp
/// @brief やねうら王定跡形式（YANEURAOU-DB2016）の共通行構文・UTF-8 境界安全パーサ実装

#include "yaneuraoubookparser.h"

#include "josekibook.h"
#include "josekibookio.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QCoreApplication>

#include <array>
#include <charconv>
#include <limits>

namespace YaneuraouDbParser {

namespace {

constexpr qsizetype kMaxSfenHeaderBytes = 512;
constexpr qsizetype kMaxBookMoveTokenBytes = 16;

QString translated(const char *source)
{
    return QCoreApplication::translate("JosekiBook", source);
}

bool isAsciiSpace(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f';
}

bool containsCaseInsensitive(QByteArrayView haystack, QByteArrayView needle)
{
    if (needle.isEmpty() || haystack.size() < needle.size()) return false;
    const auto upper = [](char c) { return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 'a' + 'A') : c; };
    for (qsizetype i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (qsizetype j = 0; j < needle.size(); ++j) {
            if (upper(haystack.at(i + j)) != upper(needle.at(j))) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

qint32 parseInt32OrZero(QByteArrayView token)
{
    qint32 value = 0;
    const char *first = token.data();
    const char *last = first + token.size();
    const auto res = std::from_chars(first, last, value);
    return (res.ec == std::errc() && res.ptr == last) ? value : 0;
}

/// 空白区切りで先頭 5 フィールドと残り（6 フィールド目以降）を切り出す
int splitMoveFields(QByteArrayView line, std::array<QByteArrayView, 5> &fields, QByteArrayView &rest)
{
    int count = 0;
    qsizetype i = 0;
    const qsizetype n = line.size();
    while (i < n && count < 5) {
        while (i < n && line.at(i) == ' ') ++i;
        if (i >= n) break;
        const qsizetype start = i;
        while (i < n && line.at(i) != ' ') ++i;
        fields[static_cast<size_t>(count++)] = line.sliced(start, i - start);
    }
    while (i < n && line.at(i) == ' ') ++i;
    rest = (i < n) ? line.sliced(i) : QByteArrayView{};
    return count;
}

/// .db の nextMove トークンとして安全な長さ・印字可能 ASCII か検証する（L-4。マージ互換のため短い ASCII 語を許可）
bool isSafeBookNextMoveToken(QByteArrayView token)
{
    if (token.isEmpty() || token.size() > kMaxBookMoveTokenBytes) return false;
    for (const char ch : token) {
        const auto u = static_cast<unsigned char>(ch);
        if (u < 0x21 || u > 0x7E) return false;
    }
    return true;
}

/// .db の move トークンとして受理可能な USI 指し手・小文字駒打ち・既知特殊トークンか検証する（L-4）
bool isValidBookMoveToken(QByteArrayView token)
{
    if (!isSafeBookNextMoveToken(token)) return false;
    if (UsiMove::parseBytes(token).has_value()) return true;
    // 小文字の駒打ち表記（例: p*5e）
    if (token.size() == 4 && token.at(1) == '*'
        && (token.at(0) == 'p' || token.at(0) == 'l' || token.at(0) == 'n'
            || token.at(0) == 's' || token.at(0) == 'g' || token.at(0) == 'b' || token.at(0) == 'r')
        && token.at(2) >= '1' && token.at(2) <= '9'
        && token.at(3) >= 'a' && token.at(3) <= 'i') {
        return true;
    }
    return token == "none" || token == "(none)" || token == "resign" || token == "win"
        || token == "pass" || token == "0000"
        || token == "rep_draw" || token == "rep_win" || token == "rep_lose"
        || token == "rep_sup" || token == "rep_inf";
}

} // namespace

QByteArrayView trimmedBytes(QByteArrayView view)
{
    qsizetype begin = 0;
    qsizetype end = view.size();
    while (begin < end && isAsciiSpace(view.at(begin))) ++begin;
    while (end > begin && isAsciiSpace(view.at(end - 1))) --end;
    return view.sliced(begin, end - begin);
}

QString decodeUtf8Bounded(QByteArrayView raw, qsizetype maxChars)
{
    if (maxChars <= 0 || raw.isEmpty()) return {};
    qsizetype limit = raw.size();
    const qsizetype byteCap = maxChars <= (std::numeric_limits<qsizetype>::max() - 3) / 4
        ? maxChars * 4 + 3
        : limit;
    if (limit > byteCap) {
        limit = byteCap;
        // 切断位置が UTF-8 継続バイト（10xxxxxx）なら先頭バイト手前まで巻き戻し、U+FFFD 発生を防ぐ
        while (limit > 0 && (static_cast<unsigned char>(raw.at(limit)) & 0xC0u) == 0x80u) {
            --limit;
        }
    }
    QString text = QString::fromUtf8(raw.sliced(0, limit));
    if (text.size() > maxChars) {
        qsizetype cut = maxChars;
        if (cut > 0 && text.at(cut - 1).isHighSurrogate()) --cut;
        text.truncate(cut);
    }
    return text;
}

void appendBoundedComment(QString &comment, QByteArrayView rawExtra)
{
    if (rawExtra.isEmpty() || comment.size() >= JosekiBookLimits::kMaxCommentChars) return;
    const qsizetype remain = JosekiBookLimits::kMaxCommentChars - comment.size();
    if (comment.isEmpty()) {
        comment = decodeUtf8Bounded(rawExtra, remain);
        return;
    }
    if (remain <= 1) return;
    const QString extra = decodeUtf8Bounded(rawExtra, remain - 1);
    if (!extra.isEmpty()) {
        comment += QLatin1Char(' ');
        comment += extra;
    }
}

QString normalizeInlineComment(QByteArrayView rest)
{
    QByteArray joined;
    const qsizetype maxUtf8Bytes = JosekiBookLimits::kMaxCommentChars * 4 + 3;
    joined.reserve(qMin(rest.size(), maxUtf8Bytes));
    qsizetype i = 0;
    while (i < rest.size() && joined.size() < maxUtf8Bytes) {
        while (i < rest.size() && rest.at(i) == ' ') ++i;
        if (i >= rest.size()) break;
        const qsizetype start = i;
        while (i < rest.size() && rest.at(i) != ' ') ++i;
        const qsizetype tokLen = i - start;
        const qsizetype need = tokLen + (joined.isEmpty() ? 0 : 1);
        if (joined.size() + need > maxUtf8Bytes) {
            if (!joined.isEmpty() && joined.size() < maxUtf8Bytes) joined += ' ';
            qsizetype avail = maxUtf8Bytes - joined.size();
            if (avail > 0) {
                while (avail > 0 && (static_cast<unsigned char>(rest.at(start + avail)) & 0xC0u) == 0x80u) {
                    --avail;
                }
                if (avail > 0) joined.append(rest.data() + start, avail);
            }
            break;
        }
        if (!joined.isEmpty()) joined += ' ';
        joined.append(rest.data() + start, tokLen);
    }
    return decodeUtf8Bounded(joined, JosekiBookLimits::kMaxCommentChars);
}

ParsedLine classifyLine(QByteArrayView trimmed)
{
    ParsedLine out;
    if (trimmed.at(0) == '#') {
        if (containsCaseInsensitive(trimmed, "YANEURAOU")) {
            out.kind = ParsedLine::Kind::Header;
        } else {
            out.kind = ParsedLine::Kind::Comment;
            out.payload = trimmed.sliced(1);
        }
        return out;
    }
    if (trimmed.startsWith("sfen ")) {
        out.kind = ParsedLine::Kind::Sfen;
        out.payload = trimmed.sliced(5);
        return out;
    }

    std::array<QByteArrayView, 5> fields;
    out.fieldCount = splitMoveFields(trimmed, fields, out.inlineComment);
    if (out.fieldCount < 5 || !isValidBookMoveToken(fields[0])) {
        out.kind = ParsedLine::Kind::InvalidMove;
        return out;
    }

    out.kind = ParsedLine::Kind::Move;
    out.move = fields[0];
    if (!fields[1].isEmpty() && fields[1] != "none" && isSafeBookNextMoveToken(fields[1])) {
        out.safeNextMove = fields[1];
    }
    out.value = parseInt32OrZero(fields[2]);
    out.depth = parseInt32OrZero(fields[3]);
    out.frequency = parseInt32OrZero(fields[4]);
    return out;
}

bool parseSfenHeaderBody(QByteArrayView body, QByteArray &outKey, int &outPly)
{
    outKey.clear();
    outPly = 1;
    const QByteArrayView trimmed = trimmedBytes(body);
    if (trimmed.isEmpty() || trimmed.size() > kMaxSfenHeaderBytes) return false;
    // "sfen startpos moves ..." のような手順展開（DoS 要因）は受け付けず、
    // "startpos" または 盤・手番・持ち駒[・手数]（3〜4フィールド）のみを受理する
    if (trimmed == "startpos") {
        outKey = JosekiBook::positionKeyOf(Position::hirate());
        return !outKey.isEmpty();
    }
    std::array<QByteArrayView, 5> fields{};
    QByteArrayView rest;
    const int count = splitMoveFields(trimmed, fields, rest);
    if (count < 3 || count > 4 || !rest.isEmpty()) return false;
    if (fields[0] == "startpos" || fields[0] == "moves" || fields[1] == "moves" || fields[2] == "moves") {
        return false;
    }
    if (count == 4 && fields[3] == "moves") return false;
    const QString sfen = QString::fromUtf8(trimmed);
    outKey = JosekiBook::positionKeyOf(sfen);
    outPly = JosekiBook::plyOf(sfen).value_or(1);
    return !outKey.isEmpty();
}

bool parseSfenHeaderLine(QByteArrayView line, QByteArray &outKey, int &outPly)
{
    const QByteArrayView trimmed = trimmedBytes(line);
    if (trimmed.isEmpty()) return false;
    const ParsedLine parsed = classifyLine(trimmed);
    return parsed.kind == ParsedLine::Kind::Sfen && parseSfenHeaderBody(parsed.payload, outKey, outPly);
}

QString validateLoadFlags(const QString &filePath, bool hasValidHeader, bool hasSfenLine, bool hasMoveLine,
                          bool hasContentLine)
{
    if (!hasValidHeader) {
        return translated(QT_TRANSLATE_NOOP("JosekiBook",
            "このファイルはやねうら王定跡フォーマット(YANEURAOU-DB2016)ではありません。\n"
            "ヘッダー行（#YANEURAOU-DB2016 等）が見つかりませんでした。\n\n"
            "ファイル: %1")).arg(filePath);
    }
    if (!hasSfenLine && hasContentLine) {
        return translated(QT_TRANSLATE_NOOP("JosekiBook",
            "定跡ファイルにSFEN行が見つかりませんでした。\n\n"
            "やねうら王定跡フォーマットでは「sfen 」で始まる局面行が必要です。\n\n"
            "ファイル: %1")).arg(filePath);
    }
    if (hasSfenLine && !hasMoveLine) {
        return translated(QT_TRANSLATE_NOOP("JosekiBook",
            "定跡ファイルに有効な指し手行が見つかりませんでした。\n\n"
            "やねうら王定跡フォーマットでは指し手行に少なくとも5つのフィールド\n"
            "（指し手 予想応手 評価値 深さ 出現頻度）が必要です。\n\n"
            "ファイル: %1")).arg(filePath);
    }
    return {};
}

} // namespace YaneuraouDbParser
