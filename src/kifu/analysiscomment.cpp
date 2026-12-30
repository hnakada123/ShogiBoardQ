/// @file analysiscomment.cpp
/// @brief 棋譜のコメントに書く、1局面の解析結果の実装

#include "analysiscomment.h"

#include "enginemovevalidator.h"
#include "ki2movenotation.h"
#include "kifmovegrammar.h"
#include "kifmovetext.h"
#include "shoginotation.h"
#include "shogiposition.h"
#include "terminaltype.h"

#include <QStringView>

#include <cmath>

namespace {

constexpr QStringView kJudgement = u"判定";
constexpr QStringView kBestMove = u"最善手";
constexpr QStringView kScore = u"評価値";
constexpr QStringView kMate = u"詰み";
constexpr QStringView kPv = u"読み筋";
constexpr QStringView kDepth = u"深さ";
constexpr QStringView kNodes = u"ノード数";   // ShogiHome が書く（読まないが、結果を替えるときに一緒に除く）
constexpr QStringView kEngine = u"エンジン";
constexpr QStringView kKeys[] = {kJudgement, kBestMove, kScore, kMate, kPv, kDepth, kNodes, kEngine};

constexpr QStringView kBookJudgement = u"定跡";
constexpr QStringView kBlackWins = u"先手勝ち";
constexpr QStringView kWhiteWins = u"後手勝ち";

/// 1行の読み筋として読む手の数の上限（ほかの人の棋譜のコメントを、際限なく指さない）
constexpr qsizetype kMaxPvMoves = 512;
/// 読む評価値の大きさの上限（エンジンの評価値の範囲より十分大きい）
constexpr double kMaxScore = 10'000'000;

/// 解析の行「#項目=値」
struct Field {
    QStringView key;
    QStringView value;
};

/// 解析の行なら項目と値に分ける（利用者が書いた文なら nullopt）
std::optional<Field> fieldOf(QStringView line)
{
    if (!line.startsWith(u'#')) return std::nullopt;
    const qsizetype equals = line.indexOf(u'=');
    if (equals < 0) return std::nullopt;
    const QStringView name = line.mid(1, equals - 1);
    for (const QStringView key : kKeys) {
        if (name == key) return Field{key, line.mid(equals + 1).trimmed()};
    }
    return std::nullopt;
}

QString fieldLine(QStringView key, const QString& value)
{
    return QLatin1Char('#') + key.toString() + QLatin1Char('=') + value;
}

// ============================================================
// 詰みの評価値（「先手勝ち:5手」。手数の分からない詰みは「先手勝ち」）
// ============================================================

QString mateText(const UsiScore& score)
{
    const QString winner = (score.mateWin ? kBlackWins : kWhiteWins).toString();
    return score.mateCountKnown ? QStringLiteral("%1:%2手").arg(winner).arg(std::abs(static_cast<qint64>(score.value)))
                                : winner;
}

std::optional<UsiScore> parseMate(QStringView text)
{
    const bool black = text.startsWith(kBlackWins);
    if (!black && !text.startsWith(kWhiteWins)) return std::nullopt;
    UsiScore score;
    score.kind = UsiScore::Kind::Mate;
    score.mateWin = black;
    QStringView plies = text.mid(kBlackWins.size());
    if (!plies.startsWith(u':')) return score;
    plies = plies.mid(1);
    if (plies.endsWith(u'手')) plies.chop(1);
    bool ok = false;
    const int count = plies.toInt(&ok);
    if (!ok || count < 0) return score;
    score.mateCountKnown = true;
    score.value = black ? count : -count;
    return score;
}

std::optional<UsiScore> parseCp(QStringView text)
{
    bool ok = false;
    const double value = text.toDouble(&ok);   // ShogiHome は小数の評価値も読み書きする
    if (!ok || !std::isfinite(value) || std::abs(value) > kMaxScore) return std::nullopt;
    return UsiScore::cp(static_cast<int>(std::lround(value)));
}

// ============================================================
// 読み筋（KIF の表記の手を続けて書く。終局の宣言は「▲投了」）
// ============================================================

QString pvText(const PvText& pv)
{
    QString text;
    // ShogiHome は読み筋を直前の手なしで読むので、最初の手は「同」と書かずにマスを書く
    BoardSquare previousTo;
    for (const PvText::Step& step : pv.steps()) {
        KifMoveText::append(text, step.mover, step.moving, step.move, previousTo, KifMoveText::SameSquare::Compact);
        previousTo = step.move.to;
    }
    const TerminalType declaration = pv.declaration();
    if (declaration == TerminalType::None) return text;
    const std::optional<Position> base = Position::fromSfen(pv.baseSfen());
    if (!base) return text;
    const Turn side = pv.moveCount() % 2 == 0 ? base->sideToMove() : opponent(base->sideToMove());
    return text + QChar(side == Turn::Black ? u'▲' : u'△') + TerminalTypes::label(declaration);
}

PvText parsePv(const QString& text, const QString& sfen, BoardSquare previousTo)
{
    const std::optional<Position> base = Position::fromSfen(sfen);
    if (!base) return {};
    QStringList tokens;
    Position board = *base;
    BoardSquare lastTo = previousTo;
    const QStringView all(text);
    qsizetype begin = 0;
    while (begin < all.size() && tokens.size() < kMaxPvMoves) {
        qsizetype end = begin + 1;
        while (end < all.size() && !ShogiNotation::turnOfMark(all.at(end))) ++end;
        const QStringView section = all.mid(begin, end - begin).trimmed();
        begin = end;

        const std::optional<Turn> marked =
            section.isEmpty() ? std::nullopt : ShogiNotation::turnOfMark(section.front());
        const QStringView body = marked ? section.mid(1) : section;
        // 終局の宣言は、エンジンが送る語に戻す（PvText::declaration）
        const TerminalType declaration = TerminalTypes::fromWord(body);
        if (declaration == TerminalType::Resign) tokens.append(QStringLiteral("resign"));
        else if (declaration == TerminalType::DeclarationWin) tokens.append(QStringLiteral("win"));
        if (declaration != TerminalType::None) break;
        const std::optional<KifMoveGrammar::MoveText> move = KifMoveGrammar::parseMoveText(section);
        // 書かれた手番・駒が局面と違う手は、局面に合わせて読み替えずに、そこで終える（棋譜の指し手の読み込みと同じ）
        const Turn mover = board.sideToMove();
        if (!move || marked.value_or(mover) != mover) break;
        const std::optional<UsiMove> usi = Ki2MoveNotation::resolveMove(*move, board, mover, lastTo);
        if (!usi || (!usi->isDrop() && toBlack(board.pieceAt(usi->from)) != move->piece)) break;
        if (!EngineMoveValidator::applyIfLegal(board, *usi)) break;
        tokens.append(usi->toString());
        lastTo = usi->to;
    }
    return PvText::play(*base, sfen, tokens, previousTo);
}

} // namespace

// ============================================================
// 書く
// ============================================================

QStringList AnalysisComment::lines() const
{
    QStringList out;
    if (isEmpty()) return out;
    if (book) out.append(fieldLine(kJudgement, kBookJudgement.toString()));
    else if (!judgement.isEmpty()) out.append(fieldLine(kJudgement, judgement));
    if (!bestMove.isEmpty()) out.append(fieldLine(kBestMove, bestMove));
    if (blackScore.isMate()) out.append(fieldLine(kMate, mateText(blackScore)));
    else if (blackScore.isCp()) out.append(fieldLine(kScore, QString::number(blackScore.value)));
    if (const QString text = pvText(pv); !text.isEmpty()) out.append(fieldLine(kPv, text));
    if (depth >= 0) out.append(fieldLine(kDepth, QString::number(depth)));
    if (const QString name = engineName.simplified(); !name.isEmpty()) out.append(fieldLine(kEngine, name));
    return out;
}

QString AnalysisComment::appendedTo(const QString& comment) const
{
    const QString own = removedFrom(comment);
    const QString result = lines().join(QLatin1Char('\n'));
    if (own.isEmpty() || result.isEmpty()) return own + result;
    return own.endsWith(QLatin1Char('\n')) ? own + result : own + QLatin1Char('\n') + result;
}

// ============================================================
// 読む・除く
// ============================================================

std::optional<AnalysisComment> AnalysisComment::parse(const QString& comment, const QString& sfen,
                                                      BoardSquare previousTo)
{
    AnalysisComment result;
    QString pvLine;
    const auto lines = QStringView(comment).split(u'\n');
    for (const QStringView line : lines) {
        const std::optional<Field> field = fieldOf(line);
        if (!field) continue;
        if (field->key == kScore) {
            if (const std::optional<UsiScore> score = parseCp(field->value)) result.blackScore = *score;
        } else if (field->key == kMate) {
            if (const std::optional<UsiScore> score = parseMate(field->value)) result.blackScore = *score;
        } else if (field->key == kJudgement) {
            result.book = field->value == kBookJudgement;
        } else if (field->key == kPv) {
            pvLine = field->value.toString();
        } else if (field->key == kDepth) {
            bool ok = false;
            const int depth = field->value.toInt(&ok);
            result.depth = ok && depth >= 0 ? depth : -1;
        } else if (field->key == kEngine) {
            result.engineName = field->value.toString();
        }
    }
    if (!pvLine.isEmpty()) result.pv = parsePv(pvLine, sfen, previousTo);
    if (result.isEmpty()) return std::nullopt;
    return result;
}

bool AnalysisComment::isIn(const QString& comment)
{
    if (!comment.contains(QLatin1Char('#'))) return false;
    const auto lines = QStringView(comment).split(u'\n');
    for (const QStringView line : lines) {
        if (fieldOf(line)) return true;
    }
    return false;
}

QString AnalysisComment::removedFrom(const QString& comment)
{
    if (!isIn(comment)) return comment;
    QStringList own;
    const auto lines = QStringView(comment).split(u'\n');
    for (const QStringView line : lines) {
        if (!fieldOf(line)) own.append(line.toString());
    }
    return own.join(QLatin1Char('\n'));
}
