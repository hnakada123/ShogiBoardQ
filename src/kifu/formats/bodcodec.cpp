/// @file bodcodec.cpp
/// @brief BOD 形式（局面図）の生成・解析コーデックの実装

#include "bodcodec.h"

#include "parsecommon.h"
#include "piecerules.h"
#include "shoginotation.h"

#include <QRegularExpression>
#include <utility>

namespace BodCodec {

namespace {

bool isSpaceLike(QChar ch)
{
    return ch.isSpace() || ch == QChar(0x3000);
}

int parseKanjiNumberString(const QString& s)
{
    if (s.isEmpty()) return -1;
    qsizetype idx = s.indexOf(QChar(u'十'));
    if (idx >= 0) {
        int tens = 1;
        if (idx > 0) {
            int d = ShogiNotation::kanjiNumeralValue(s.at(0));
            if (d <= 0) return -1;
            tens = d;
        }
        int ones = 0;
        if (idx + 1 < s.size()) {
            int d = ShogiNotation::kanjiNumeralValue(s.at(idx + 1));
            if (d < 0) return -1;
            ones = d;
        }
        return tens * 10 + ones;
    }
    if (s.size() == 1) {
        int d = ShogiNotation::kanjiNumeralValue(s.at(0));
        return (d >= 0) ? d : -1;
    }
    return -1;
}

int parseCountSuffixFlexible(const QString& token)
{
    if (token.size() <= 1) return 1;
    QString rest = token.mid(1).trimmed();
    if (rest.isEmpty()) return 1;
    static const QRegularExpression reAscii(QStringLiteral("^(?:[×x*]?)(\\d+)$"));
    QRegularExpressionMatch m = reAscii.match(rest);
    if (m.hasMatch()) {
        bool ok = false;
        const int n = m.captured(1).toInt(&ok);
        return (ok && n > 0 && n <= 1000) ? n : 1;
    }
    int n = parseKanjiNumberString(rest);
    return (n > 0) ? n : 1;
}

QString zenk2ascii(QString s)
{
    for (qsizetype i = 0; i < s.size(); ++i) {
        const ushort u = s.at(i).unicode();
        if (u >= 0xFF10 && u <= 0xFF19) s[i] = QChar(u'0' + (u - 0xFF10));
    }
    return s;
}

bool extractFramedContent(const QString& line, QString& inner, QChar& rankKanji)
{
    static const QRegularExpression rowRe(QStringLiteral("^\\s*\\|(.+)\\|\\s*([一二三四五六七八九])\\s*$"));
    QRegularExpressionMatch m = rowRe.match(line);
    if (!m.hasMatch()) return false;
    inner = m.captured(1);
    rankKanji = m.captured(2).at(0);
    return true;
}

/// 局面図の1段を9マスの駒の名前にする（"v" は後手、"・" は空き）。読めない文字があるか9マスでなければ nullopt
std::optional<QStringList> tokenizeBodRowContent(const QString& inner)
{
    static const QString promotedSingles = QStringLiteral("と杏圭全馬龍竜");
    static const QString baseSingles = QStringLiteral("歩香桂銀金角飛玉王") + promotedSingles;

    QStringList tokens;
    qsizetype i = 0;
    const qsizetype n = inner.size();
    while (true) {
        while (i < n && isSpaceLike(inner.at(i))) ++i;
        if (i >= n) break;
        if (tokens.size() == 9) return std::nullopt;

        QChar ch = inner.at(i++);
        if (ch == QChar(0xFF65) || ch == QChar(0x30FB)) {
            tokens << QStringLiteral("・");
            continue;
        }
        if (ch == QChar(0xFF56)) ch = QLatin1Char('v');
        if (ch == QLatin1Char('v')) {
            while (i < n && isSpaceLike(inner.at(i))) ++i;
            if (i >= n || !baseSingles.contains(inner.at(i))) return std::nullopt;
            tokens << (QStringLiteral("v") + inner.at(i++));
            continue;
        }
        if (!baseSingles.contains(ch)) return std::nullopt;
        tokens << QString(ch);
    }
    if (tokens.size() != 9) return std::nullopt;
    return tokens;
}

/// 局面図の1段（9筋から1筋の順の9つの駒の名前。"v" は後手、"・" は空き）を局面に置く
void placeBodRow(const QStringList& tokens, int rank, Position& out)
{
    for (qsizetype i = 0; i < tokens.size() && i < 9; ++i) {
        const QString& token = tokens.at(i);
        const bool gote = token.startsWith(QLatin1Char('v'));
        const Piece piece = ShogiNotation::pieceFromName(gote ? QStringView(token).mid(1) : QStringView(token));
        out.setPieceAt({9 - static_cast<int>(i), rank}, piece == Piece::None ? piece : (gote ? toWhite(piece) : piece));
    }
}

/// 持駒の行（「先手の持駒：飛　角　歩三」。駒落ちは下手・上手）を局面の持ち駒に足す。読めない駒があれば false
bool addBodHands(const QString& line, Position& out)
{
    const QString t = line.trimmed();
    const std::optional<Turn> side = KifuParseCommon::bodHandsSide(t);
    if (!side) return true;

    qsizetype idx = t.indexOf(QChar(u'：'));
    if (idx < 0) idx = t.indexOf(QLatin1Char(':'));
    if (idx < 0) return true;

    QString rhs = t.mid(idx + 1).trimmed();
    if (rhs == QStringLiteral("なし")) return true;

    rhs.replace(QChar(u'、'), QLatin1Char(' '));
    rhs.replace(QChar(0x3000), QLatin1Char(' '));
    static const QRegularExpression kWhitespaceRe(QStringLiteral("\\s+"));
    const QStringList toks = rhs.split(kWhitespaceRe, Qt::SkipEmptyParts);

    for (QString tok : toks) {
        tok = tok.trimmed();
        if (tok.isEmpty()) continue;

        QChar head = tok.at(0);
        const Piece piece = demote(ShogiNotation::pieceFromName(QStringView(&head, 1)));
        if (piece == Piece::None || piece == Piece::BlackKing) return false;
        out.addToHand(*side == Turn::Black ? piece : toWhite(piece), parseCountSuffixFlexible(tok));
    }
    return true;
}

} // namespace

QString generate(const Position& position, int moveIndex, const QString& lastMoveStr, bool handicapNames)
{
    // 持ち駒を日本語文字列にする（飛・角・金・銀・桂・香・歩の順。2枚以上は漢数字を添える）
    auto handToString = [&position](Turn side) -> QString {
        QString result;
        for (const PieceKind kind : PieceRules::kHandOrder) {
            const Piece piece = makePiece(side, kind);
            const int count = position.handCount(piece);
            if (count <= 0) continue;
            result += ShogiNotation::movePieceName(toBlack(piece));
            if (count > 1) result += ShogiNotation::kanjiNumber(count);
            result += QStringLiteral("　");
        }
        return result.isEmpty() ? QStringLiteral("なし") : result.trimmed();
    };

    // 盤の各段（9筋から1筋）。後手の駒は "v"、局面図の駒は1文字（成香は杏、成桂は圭、成銀は全）
    auto rankText = [&position](int rank) {
        QString line;
        for (int file = 9; file >= 1; --file) {
            const Piece piece = position.pieceAt(file, rank);
            if (piece == Piece::None) {
                line += QStringLiteral(" ・");
                continue;
            }
            line += isBlackPiece(piece) ? QStringLiteral(" ") : QStringLiteral("v");
            line += ShogiNotation::boardPieceName(toBlack(piece));
        }
        return line;
    };

    const QString blackName = handicapNames ? QStringLiteral("下手") : QStringLiteral("先手");
    const QString whiteName = handicapNames ? QStringLiteral("上手") : QStringLiteral("後手");
    QStringList bodLines;
    bodLines << QStringLiteral("%1の持駒：%2").arg(whiteName, handToString(Turn::White));
    bodLines << QStringLiteral("  ９ ８ ７ ６ ５ ４ ３ ２ １");
    bodLines << QStringLiteral("+---------------------------+");

    for (int rank = 0; rank < 9; ++rank) {
        const QString line = QStringLiteral("|") + rankText(rank + 1) + QStringLiteral("|")
                             + ShogiNotation::rankKanji(rank + 1);
        bodLines << line;
    }

    bodLines << QStringLiteral("+---------------------------+");
    bodLines << QStringLiteral("%1の持駒：%2").arg(blackName, handToString(Turn::Black));
    bodLines << (position.sideToMove() == Turn::Black ? blackName : whiteName) + QStringLiteral("番");

    if (moveIndex > 0) {
        const int displayMoveNum = position.moveNumber() - 1;
        if (!lastMoveStr.isEmpty()) {
            bodLines << QStringLiteral("手数＝%1  %2  まで").arg(displayMoveNum).arg(lastMoveStr);
        } else {
            bodLines << QStringLiteral("手数＝%1  まで").arg(displayMoveNum);
        }
    }

    return bodLines.join(QStringLiteral("\n"));
}

std::optional<Turn> sideToMoveLine(QStringView line)
{
    line = line.trimmed();
    if (line == u"先手番" || line == u"下手番") return Turn::Black;
    if (line == u"後手番" || line == u"上手番") return Turn::White;
    return std::nullopt;
}

ReadResult readPosition(const QStringList& lines, Position& out)
{
    Position position;
    int rows = 0;
    int placementStart = -1;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        // 「配置：」は次の行から9段が続く見出しで、後ろに何も書かない
        const QString heading = lines.at(i).trimmed();
        if (heading.endsWith(QStringLiteral("配置：")) || heading.endsWith(QStringLiteral("配置:"))) {
            placementStart = static_cast<int>(i);
            break;
        }
    }

    if (placementStart >= 0) {
        for (qsizetype i = placementStart + 1; i < lines.size() && rows < 9; ++i) {
            const QString raw = lines.at(i).trimmed();
            if (raw.isEmpty()) continue;
            const std::optional<QStringList> tokens = tokenizeBodRowContent(raw);
            if (!tokens) return ReadResult::Unreadable;
            placeBodRow(*tokens, ++rows, position);
        }
    } else {
        // 段の漢数字で段を決める（同じ段が2度あれば後の行）
        QList<int> seen;
        for (const QString& raw : std::as_const(lines)) {
            QString inner;
            QChar rankKanji;
            if (!extractFramedContent(raw, inner, rankKanji)) continue;
            const std::optional<QStringList> tokens = tokenizeBodRowContent(inner);
            if (!tokens) return ReadResult::Unreadable;
            const int rank = ShogiNotation::rankFromKanji(rankKanji);
            placeBodRow(*tokens, rank, position);
            if (!seen.contains(rank)) seen.append(rank);
        }
        rows = static_cast<int>(seen.size());
    }
    if (rows == 0) return ReadResult::NotFound;
    if (rows != 9) return ReadResult::Unreadable;

    for (const QString& line : std::as_const(lines)) {
        if (!addBodHands(line, position)) return ReadResult::Unreadable;
    }

    for (const QString& l : std::as_const(lines)) {
        if (const std::optional<Turn> side = sideToMoveLine(l)) {
            position.setSideToMove(*side);
            break;
        }
    }
    static const QRegularExpression reTeSu(QStringLiteral("^\\s*手数\\s*[=＝]\\s*([0-9０-９]+)"));
    for (const QString& l : std::as_const(lines)) {
        auto mt = reTeSu.match(l);
        if (mt.hasMatch()) {
            bool ok = false;
            const qint64 played = zenk2ascii(mt.captured(1)).toLongLong(&ok);
            const int moveNumber = !ok
                ? Position::kMaxMoveNumber
                : static_cast<int>(qBound(qint64(0), played, qint64(Position::kMaxMoveNumber - 1)) + 1);
            position.setMoveNumber(moveNumber);
            break;
        }
    }
    out = position;
    return ReadResult::Read;
}

} // namespace BodCodec
