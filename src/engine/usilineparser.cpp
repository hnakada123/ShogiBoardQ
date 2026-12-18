/// @file usilineparser.cpp
/// @brief USI エンジンからの受信行の解析

#include "usilineparser.h"


#include <QJsonArray>
#include <QStringView>

// ============================================================
// UsiInfo
// ============================================================

QJsonObject UsiInfo::toJson() const
{
    QJsonObject obj;
    obj[QStringLiteral("multipv")] = multipv;
    if (depth >= 0) obj[QStringLiteral("depth")] = depth;
    if (seldepth >= 0) obj[QStringLiteral("seldepth")] = seldepth;
    if (score.isCp()) obj[QStringLiteral("score_cp")] = score.value;
    if (score.isMate()) obj[QStringLiteral("score_mate")] = score.value;
    if (score.bound == UsiScore::Bound::Lower) obj[QStringLiteral("bound")] = QStringLiteral("lower");
    if (score.bound == UsiScore::Bound::Upper) obj[QStringLiteral("bound")] = QStringLiteral("upper");
    if (nodes >= 0) obj[QStringLiteral("nodes")] = static_cast<double>(nodes);
    if (nps >= 0) obj[QStringLiteral("nps")] = static_cast<double>(nps);
    if (timeMs >= 0) obj[QStringLiteral("time_ms")] = static_cast<double>(timeMs);
    if (hashfull >= 0) obj[QStringLiteral("hashfull")] = hashfull;
    if (!currmove.isEmpty()) obj[QStringLiteral("currmove")] = currmove;
    if (!pv.isEmpty()) obj[QStringLiteral("pv")] = QJsonArray::fromStringList(pv);
    if (!string.isEmpty()) obj[QStringLiteral("string")] = string;
    return obj;
}

// ============================================================
// 解析
// ============================================================

namespace {

bool isUsiSpace(QChar ch)
{
    return ch.isSpace();
}

/// rest の先頭から空白を飛ばして次の1トークンを切り出し、rest を残りの位置へ進める
QStringView nextToken(QStringView& rest)
{
    qsizetype start = 0;
    const qsizetype len = rest.size();
    while (start < len && isUsiSpace(rest.at(start))) ++start;
    if (start >= len) {
        rest = {};
        return {};
    }
    qsizetype end = start;
    while (end < len && !isUsiSpace(rest.at(end))) ++end;
    const QStringView token = rest.sliced(start, end - start);
    rest = rest.sliced(end);
    return token;
}

/// 次の1トークンを整数として out に入れ、rest を進める。数でなければ値を変えずに語だけ飛ばす
void takeInt(QStringView& rest, int& out)
{
    const QStringView tok = nextToken(rest);
    if (tok.isEmpty()) return;
    bool ok = false;
    const int v = tok.toInt(&ok);
    if (ok) out = v;
}

void takeLongLong(QStringView& rest, qint64& out)
{
    const QStringView tok = nextToken(rest);
    if (tok.isEmpty()) return;
    bool ok = false;
    const qint64 v = tok.toLongLong(&ok);
    if (ok) out = v;
}

/// "score cp <v> [lowerbound|upperbound]" / "score mate <v|+|-> [bound]" を読む
void takeScore(QStringView& rest, UsiScore& out)
{
    QStringView cursor = rest;
    const QStringView kind = nextToken(cursor);
    if (kind.isEmpty()) {
        rest = {};
        return;
    }
    const QStringView value = nextToken(cursor);
    if (value.isEmpty()) {
        rest = {};
        return;
    }
    bool ok = false;
    const int v = value.toInt(&ok);

    UsiScore score;
    if (kind == u"cp" && ok) {
        score.kind = UsiScore::Kind::Cp;
        score.value = v;
    } else if (kind == u"mate") {
        if (ok) {
            score.kind = UsiScore::Kind::Mate;
            score.value = v;
            score.mateCountKnown = true;
            score.mateWin = v > 0 || (v == 0 && value.startsWith(u'+'));
        } else if (value == u"+" || value == u"-") {
            // 手数を省くエンジンもある
            score.kind = UsiScore::Kind::Mate;
            score.mateWin = value == u"+";
        }
    }
    if (score.kind == UsiScore::Kind::None) {
        // 読めない score は飛ばす（"score cp" の kind だけ消費し、次の語から通常解析へ戻す）
        nextToken(rest);
        return;
    }
    rest = cursor;
    QStringView peek = rest;
    const QStringView boundTok = nextToken(peek);
    if (boundTok == u"lowerbound") {
        score.bound = UsiScore::Bound::Lower;
        rest = peek;
    } else if (boundTok == u"upperbound") {
        score.bound = UsiScore::Bound::Upper;
        rest = peek;
    }
    out = score;
}

} // namespace

QStringView UsiLineParser::firstToken(QStringView line)
{
    return nextToken(line);
}

std::optional<UsiInfo> UsiLineParser::parseInfo(const QString& line)
{
    QStringView rest(line);
    if (nextToken(rest) != u"info") return std::nullopt;

    UsiInfo info;
    while (true) {
        const QStringView key = nextToken(rest);
        if (key.isEmpty()) break;
        if (key == u"depth") {
            takeInt(rest, info.depth);
        } else if (key == u"seldepth") {
            takeInt(rest, info.seldepth);
        } else if (key == u"multipv") {
            int parsedMultiPv = 0;
            takeInt(rest, parsedMultiPv);
            if (parsedMultiPv >= 1) {
                info.multipv = parsedMultiPv;
            }
        } else if (key == u"nodes") {
            takeLongLong(rest, info.nodes);
        } else if (key == u"nps") {
            takeLongLong(rest, info.nps);
        } else if (key == u"time") {
            takeLongLong(rest, info.timeMs);
        } else if (key == u"hashfull") {
            takeInt(rest, info.hashfull);
        } else if (key == u"currmove") {
            const QStringView mv = nextToken(rest);
            if (!mv.isEmpty()) info.currmove = mv.toString();
        } else if (key == u"score") {
            takeScore(rest, info.score);
        } else if (key == u"pv") {
            // pv より後ろはすべて読み筋（悪意ある長大 PV による UI フリーズ防止のため上限付き・M14）
            constexpr qsizetype kMaxInfoPvMoves = 512;
            while (info.pv.size() < kMaxInfoPvMoves) {
                const QStringView mv = nextToken(rest);
                if (mv.isEmpty()) break;
                info.pv.append(mv.toString());
            }
            break;
        } else if (key == u"string") {
            // string より後ろは行末までが本文（中に pv などの語があっても読まない。上限付き・M14）
            constexpr qsizetype kMaxInfoStringChars = 4096;
            QString text;
            while (text.size() < kMaxInfoStringChars) {
                const QStringView word = nextToken(rest);
                if (word.isEmpty()) break;
                if (!text.isEmpty()) text.append(QLatin1Char(' '));
                const qsizetype remaining = kMaxInfoStringChars - text.size();
                if (word.size() <= remaining) {
                    text.append(word);
                } else {
                    text.append(word.left(remaining));
                    break;
                }
            }
            info.string = std::move(text);
            break;
        }
        // currmovenumber など知らない語は飛ばす
    }
    return info;
}

namespace {

/// 空白で区切った語（連続する空白は1つとみなす）
QStringList words(const QString& line)
{
    return line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

/// その種類の option に書ける属性か
bool isOptionAttribute(const QString& type, const QString& key)
{
    if (type == QLatin1String(EngineOption::kTypeSpin))
        return key == u"default" || key == u"min" || key == u"max";
    if (type == QLatin1String(EngineOption::kTypeCombo)) return key == u"default" || key == u"var";
    if (type == QLatin1String(EngineOption::kTypeButton)) return false;
    if (type == QLatin1String(EngineOption::kTypeCheck) || type == QLatin1String(EngineOption::kTypeString)
        || type == QLatin1String(EngineOption::kTypeFilename))
        return key == u"default";
    return key == u"default" || key == u"min" || key == u"max" || key == u"var";
}

std::optional<QString> parseIdField(const QString& line, QLatin1String field)
{
    if (UsiLineParser::firstToken(line) != u"id") return std::nullopt;
    const QStringList tokens = words(line);
    if (tokens.size() < 3 || tokens.at(0) != u"id" || tokens.at(1) != field) return std::nullopt;
    return tokens.mid(2).join(QLatin1Char(' '));
}

} // namespace

std::optional<EngineOption> UsiLineParser::parseOption(const QString& line, QString* error)
{
    const auto fail = [error](const QString& message) -> std::optional<EngineOption> {
        if (error) *error = message;
        return std::nullopt;
    };
    const QStringList tokens = words(line);
    if (tokens.size() < 4) return fail(QStringLiteral("Too few tokens"));
    if (tokens.at(0) != u"option" || tokens.at(1) != u"name")
        return fail(QStringLiteral("Command must start with 'option name'"));
    const qsizetype typeIndex = tokens.indexOf(QStringLiteral("type"), 2);
    if (typeIndex <= 2 || typeIndex + 1 >= tokens.size()) return fail(QStringLiteral("Missing 'type' section"));

    EngineOption option;
    option.name = tokens.mid(2, typeIndex - 2).join(QLatin1Char(' '));
    option.type = tokens.at(typeIndex + 1);

    // string / filename は "default" より後ろをそのまま値にする（空白を含むパスなど）
    if (option.type == QLatin1String(EngineOption::kTypeString) || option.type == QLatin1String(EngineOption::kTypeFilename)) {
        const qsizetype defaultIndex = tokens.indexOf(QStringLiteral("default"), typeIndex + 2);
        if (defaultIndex >= 0) option.defaultValue = tokens.mid(defaultIndex + 1).join(QLatin1Char(' '));
        option.currentValue = option.defaultValue;
        return option;
    }

    // 属性ごとに、次の属性の語までを値にする。種類に合わない語より後ろは読まない
    for (qsizetype i = typeIndex + 2; i < tokens.size();) {
        const QString key = tokens.at(i);
        if (!isOptionAttribute(option.type, key)) break;
        qsizetype j = i + 1;
        while (j < tokens.size() && !isOptionAttribute(option.type, tokens.at(j))) ++j;
        const QString value = tokens.mid(i + 1, j - (i + 1)).join(QLatin1Char(' '));
        if (value.isEmpty()) return fail(QStringLiteral("%1 value is missing").arg(key));
        if (key == u"default") option.defaultValue = value;
        else if (key == u"min") option.min = value;
        else if (key == u"max") option.max = value;
        else option.valueList.append(value);
        i = j;
    }
    if (option.type == QLatin1String(EngineOption::kTypeSpin)) {
        const auto parseInt = [](const QString& s, qint64* out) -> bool {
            if (s.isEmpty()) return true;
            bool ok = false;
            const qint64 v = s.toLongLong(&ok);
            if (ok && out) *out = v;
            return ok;
        };
        qint64 defVal = 0;
        qint64 minVal = 0;
        qint64 maxVal = 0;
        if (!parseInt(option.defaultValue, &defVal) || !parseInt(option.min, &minVal)
            || !parseInt(option.max, &maxVal)) {
            return fail(QStringLiteral("Spin option attributes must be integers"));
        }
        if (!option.min.isEmpty() && !option.max.isEmpty() && minVal > maxVal) {
            return fail(QStringLiteral("Spin option min exceeds max"));
        }
    }
    option.currentValue = option.defaultValue;
    return option;
}

std::optional<QString> UsiLineParser::parseIdName(const QString& line)
{
    return parseIdField(line, QLatin1String("name"));
}

std::optional<QString> UsiLineParser::parseIdAuthor(const QString& line)
{
    return parseIdField(line, QLatin1String("author"));
}

std::optional<UsiBestMove> UsiLineParser::parseBestMove(const QString& line)
{
    if (firstToken(line) != u"bestmove") return std::nullopt;
    const QStringList tokens = words(line);
    if (tokens.size() < 2 || tokens.at(0) != u"bestmove") return std::nullopt;
    UsiBestMove result;
    result.move = tokens.at(1);
    result.special = parseSpecialMove(result.move);
    const qsizetype ponderIndex = tokens.indexOf(QStringLiteral("ponder"), 2);
    if (ponderIndex >= 0 && ponderIndex + 1 < tokens.size()) result.ponder = tokens.at(ponderIndex + 1);
    return result;
}

std::optional<UsiCheckmate> UsiLineParser::parseCheckmate(const QString& line)
{
    if (firstToken(line) != u"checkmate") return std::nullopt;
    const QStringList tokens = words(line);
    if (tokens.isEmpty() || tokens.at(0) != u"checkmate") return std::nullopt;
    UsiCheckmate result;
    const QString first = tokens.size() > 1 ? tokens.at(1) : QString();
    if (first.compare(QStringLiteral("nomate"), Qt::CaseInsensitive) == 0) {
        result.result = UsiCheckmate::Result::NoMate;
    } else if (first.compare(QStringLiteral("notimplemented"), Qt::CaseInsensitive) == 0) {
        result.result = UsiCheckmate::Result::NotImplemented;
    } else if (first.isEmpty() || first.compare(QStringLiteral("unknown"), Qt::CaseInsensitive) == 0
               || first.compare(QStringLiteral("timeout"), Qt::CaseInsensitive) == 0) {
        // "checkmate timeout"（時間切れ）は指し手列ではないので結果不明として扱う
        result.result = UsiCheckmate::Result::Unknown;
    } else {
        constexpr qsizetype kMaxCheckmatePvMoves = 2048;
        result.result = UsiCheckmate::Result::Mate;
        result.pv = tokens.mid(1, kMaxCheckmatePvMoves);
    }
    return result;
}
