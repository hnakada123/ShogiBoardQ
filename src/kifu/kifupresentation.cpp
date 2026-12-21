#include "kifupresentation.h"

#include "kifubranchnode.h"
#include "gameinfo.h"
#include "gameinfokeys.h"
#include "handicaps.h"
#include "ki2movenotation.h"
#include "kifmovetext.h"
#include "piecerules.h"
#include "pvtext.h"
#include "recordentry.h"
#include "shoginotation.h"
#include "shogiposition.h"
#include "terminaltype.h"
#include "timecontroltext.h"

#include <QCoreApplication>

#include <utility>

namespace KifuPresentation {
namespace {
QString translated(const char* source)
{
    return QCoreApplication::translate("KifuPresentation", source);
}

/// 語の定数（GameInfoKeys・TimeControlText。原文が QT_TRANSLATE_NOOP で訳の一覧に載っている）の訳
QString translated(const QString& source)
{
    return translated(source.toUtf8().constData());
}

/// KIF の表記に使う駒名の字（KifMoveText・ShogiNotation::movePieceName）の簡体字（同じ字なら 0）
char16_t simplifiedChar(char16_t ch)
{
    switch (ch) {
    case u'歩': return u'步';
    case u'飛': return u'飞';
    case u'銀': return u'银';
    case u'馬': return u'马';
    case u'龍':
    case u'竜': return u'龙';
    default:    return 0;
    }
}

/// KIF の表記に使う駒名の字の繁体字（同じ字なら 0。飛・銀・馬・龍は日本語と同じ字）
char16_t traditionalChar(char16_t ch)
{
    switch (ch) {
    case u'歩': return u'步';
    case u'竜': return u'龍';
    default:    return 0;
    }
}

/// 漢字の表記（日本語・中国語）か
bool usesKanji(Options style)
{
    return style.notation != Notation::Western;
}

/// 英語表記の1手（board は指す前の局面、moving は動かす駒）
QString western(const Position& board, const UsiMove& move, Piece moving, Options style, bool side)
{
    const Turn mover = board.sideToMove();
    QString result = side ? QString(QChar(mover == Turn::Black ? u'▲' : u'△')) : QString();
    result += pieceSfen(toBlack(moving));
    const QString text = move.toString();
    const QStringView to = QStringView(text).mid(2, 2);
    if (move.isDrop()) {
        result += QLatin1Char('*');
        result += to;
        return result;
    }
    // 同じ駒で同じマスへ動ける駒がほかにあれば移動元を付ける（KI2 の修飾語と同じ判定）
    if (style.alwaysOrigin || Ki2MoveNotation::annotate(board, mover, move).sources.size() > 1)
        result += QStringView(text).left(2);
    result += board.pieceAt(move.to) == Piece::None ? QLatin1Char('-') : QLatin1Char('x');
    result += to;
    if (move.promote) result += QLatin1Char('+');
    else if (KifMoveText::couldPromote(moving, move)) result += QLatin1Char('=');
    return result;
}

/// 局面の上の1手の表記。読めない手はそのまま返し、駒のない移動元からは駒を作らない
QString format(const Position& board, const QString& usi, Options style, bool side)
{
    const std::optional<UsiMove> parsed = UsiMove::parse(usi.trimmed());
    if (!parsed) return usi;
    return move(board, *parsed, style, side);
}

/// 読み筋の表記の設定（fullOrigin なら移動元をすべて付ける）
Options pvStyle(bool fullOrigin)
{
    Options style = options();
    style.alwaysOrigin = fullOrigin || style.alwaysOrigin;
    return style;
}
} // namespace

QString rankLabel(int rank)
{
    return NotationStyle::rankLabel(rank);
}

QString kanji(QString kifText, Options style)
{
    const bool simplified = style.notation == Notation::SimplifiedChinese;
    if (!simplified && style.notation != Notation::TraditionalChinese) return kifText;
    for (qsizetype i = 0; i < kifText.size(); ++i) {
        const char16_t ch = kifText.at(i).unicode();
        if (const char16_t replaced = simplified ? simplifiedChar(ch) : traditionalChar(ch)) kifText[i] = QChar(replaced);
    }
    return kifText;
}

QString move(const Position& before, const UsiMove& move, Options style, bool includeSide)
{
    const Turn mover = before.sideToMove();
    const Piece moving = move.isDrop() ? move.dropPieceFor(mover) : before.pieceAt(move.from);
    if (moving == Piece::None) return move.toString(); // Incomplete input: never invent a piece.

    if (usesKanji(style)) {
        const QString text = kanji(KifMoveText::format(mover, moving, move), style);
        return includeSide ? text : text.mid(1);
    }
    return western(before, move, moving, style, includeSide);
}

QString move(const QString& beforeSfen, const QString& usi, Options style, bool includeSide)
{
    Position board;
    if (beforeSfen.isEmpty() || !board.assignSfen(beforeSfen)) return usi;
    return format(board, usi, style, includeSide);
}

QString pvEnding(const PvText& line)
{
    const QList<PvText::Step>& steps = line.steps();
    const TerminalType declaration = line.declaration();
    if (declaration != TerminalType::None) {
        // resign・win は指せた手の次の手番の終局の宣言
        Turn side = Turn::Black;
        if (!steps.isEmpty()) side = opponent(steps.constLast().mover);
        else if (const std::optional<Position> base = Position::fromSfen(line.baseSfen())) side = base->sideToMove();
        return QChar(side == Turn::Black ? u'▲' : u'△') + TerminalTypes::displayLabel(declaration);
    }
    // 局面と合う手が無ければ、エンジンが送った語のまま出す
    return steps.isEmpty() ? line.rest().join(QLatin1Char(' ')) : line.annotation();
}

QString pv(const PvText& line, bool fullOrigin)
{
    const QList<PvText::Step>& steps = line.steps();
    QString ending = pvEnding(line);
    if (steps.isEmpty()) return ending;

    const Options style = pvStyle(fullOrigin);
    const bool kanjiStyle = usesKanji(style);
    QString text;
    if (kanjiStyle) {
        // 日本語・中国語の表記は棋譜と同じ KIF の表記を続けて書き、同じマスへの手は「同」と書く
        text.reserve(steps.size() * 10);
        BoardSquare previousTo = line.previousTo();
        for (const PvText::Step& step : steps) {
            KifMoveText::append(text, step.mover, step.moving, step.move, previousTo, KifMoveText::SameSquare::Compact);
            previousTo = step.move.to;
        }
        text = kanji(std::move(text), style);
    } else {
        Position board;
        board.assignSfen(line.baseSfen());
        QStringList moves;
        moves.reserve(steps.size());
        for (const PvText::Step& step : steps) {
            moves.append(western(board, step.move, step.moving, style, true));
            board.apply(step.move);
        }
        text = moves.join(QLatin1Char(' '));
    }
    if (!ending.isEmpty()) {
        // 日本語・中国語の表記の終局の宣言だけは手に続けて書き、ほかは空白で区切る
        if (!kanjiStyle || line.declaration() == TerminalType::None) text += QLatin1Char(' ');
        text += ending;
    }
    return text;
}

QString pvMove(const PvText& line, int ply)
{
    const QList<PvText::Step>& steps = line.steps();
    if (ply < 1 || ply > steps.size()) return {};
    const PvText::Step& step = steps.at(ply - 1);
    const Options style = options();
    if (usesKanji(style)) {
        const BoardSquare previousTo = ply == 1 ? line.previousTo() : steps.at(ply - 2).move.to;
        QString text;
        KifMoveText::append(text, step.mover, step.moving, step.move, previousTo, KifMoveText::SameSquare::Compact);
        return kanji(std::move(text), style);
    }
    Position board;
    board.assignSfen(line.baseSfen());
    for (int i = 0; i < ply - 1; ++i) board.apply(steps.at(i).move);
    return western(board, step.move, step.moving, style, true);
}

QString moveLabel(const QString& kifText, const QString& beforeSfen, const QString& usi, bool fullOrigin)
{
    const Options style = pvStyle(fullOrigin);
    if (usesKanji(style)) return kanji(kifText, style);
    if (usi.isEmpty()) return kifText;
    return move(beforeSfen, usi, style);
}

QString entryLabel(const RecordEntry& entry, const QString& beforeSfen, bool fullOrigin)
{
    if (entry.isTerminal())
        return QChar(entry.mover == Turn::Black ? u'▲' : u'△') + entry.terminalLabel(true);
    if (entry.move.movingPiece == Piece::None) return entry.displayText;
    const QString usi = entry.move.move.toString();
    // 日本語・中国語の表記は棋譜の表記（無ければ指し手から作る）
    if (entry.displayText.isEmpty() && usesKanji(options()))
        return kanji(KifMoveText::format(entry.mover, entry.move.movingPiece, entry.move.move));
    return moveLabel(entry.displayText, beforeSfen, usi, fullOrigin);
}

QString nodeLabel(const KifuBranchNode& node, bool fullOrigin)
{
    if (node.isTerminal()) {
        return QChar(node.mover() == Turn::Black ? u'▲' : u'△') + node.terminalLabel(true);
    }
    const ShogiMove mv = node.move();
    if (mv.movingPiece == Piece::None) return node.displayText();
    if (usesKanji(options())) {
        if (!node.displayText().isEmpty()) return kanji(node.displayText());
        return kanji(KifMoveText::format(node.mover(), mv.movingPiece, mv.move));
    }
    const KifuBranchNode* parent = node.parent();
    if (parent) {
        if (const std::optional<Position> before = parent->position()) return move(*before, mv.move, pvStyle(fullOrigin));
    }
    return moveLabel(node.displayText(), parent ? parent->sfen() : QString(), mv.move.toString(), fullOrigin);
}

QString numberedLabel(int ply, const QString& label, bool branch)
{
    return QString::number(ply).rightJustified(4, QLatin1Char(' ')) + QLatin1Char(' ') + label
        + (branch ? branchMark() : QString());
}

QString branchMark()
{
    return options().notation == Notation::Western ? QStringLiteral(" [+]") : QStringLiteral("+");
}

QString piece(Piece piece, BoardSquare square)
{
    if (piece == Piece::None || !square.isValid()) return {};
    const QChar side(isBlackPiece(piece) ? u'▲' : u'△');
    if (!usesKanji(options()))
        return side + pieceSfen(toBlack(piece)) + QString::number(square.file) + rankLabel(square.rank);
    return kanji(side + ShogiNotation::fileZenkaku(square.file) + ShogiNotation::rankKanji(square.rank)
        + ShogiNotation::movePieceName(piece));
}

QString hand(const Position& position, Turn side)
{
    const bool western = !usesKanji(options());
    QStringList pieces;
    for (const PieceKind kind : PieceRules::kHandOrder) {
        const int count = position.handCount(makePiece(side, kind));
        if (count <= 0) continue;
        const Piece piece = makePiece(Turn::Black, kind);
        if (western) pieces.append(count > 1 ? QStringLiteral("%1×%2").arg(pieceSfen(piece)).arg(count) : pieceSfen(piece));
        else pieces.append(kanji(ShogiNotation::movePieceName(piece)) + (count > 1 ? ShogiNotation::kanjiNumber(count) : QString()));
    }
    if (pieces.isEmpty()) return translated(QT_TRANSLATE_NOOP("KifuPresentation", "なし"));
    return pieces.join(western ? QStringLiteral(", ") : QStringLiteral(" "));
}

QString bookLabel()
{
    return translated(QT_TRANSLATE_NOOP("KifuPresentation", "（定跡）"));
}

QString bookMove(const QString& move, double ratioPercent)
{
    if (ratioPercent <= 0.0) return QCoreApplication::translate("KifuPresentation", "%1（定跡）").arg(move);
    return QCoreApplication::translate("KifuPresentation", "%1（定跡 %2%）")
        .arg(move, QString::number(ratioPercent, 'f', 1));
}

QString infoKey(const QString& canonical)
{
    for (const QString* key : GameInfoKeys::kTranslated)
        if (canonical == *key) return translated(*key);
    return canonical;
}

QString infoValue(const QString& key, const QString& raw)
{
    if (key == GameInfoKeys::kHandicap) {
        // 手合割の名前は core の表（Handicaps::kAll）と同じ語。表にない「その他」（このアプリが書く）と
        // 「局面指定」（ほかのソフトが書く）もここで訳す
        for (const Handicaps::Handicap& handicap : Handicaps::kAll)
            if (raw == Handicaps::labelOf(handicap)) return translated(handicap.label);
        if (raw == GameInfoKeys::kHandicapOther) return translated(GameInfoKeys::kHandicapOther);
        static const char* const positionSpecified = QT_TRANSLATE_NOOP("KifuPresentation", "局面指定");
        if (raw == QString::fromUtf8(positionSpecified)) return translated(positionSpecified);
    }
    if (key == GameInfoKeys::kTimeControl) {
        // このアプリの持ち時間の書式（TimeControlText）を表示言語に合わせる。先後で違えば見出しと各側を訳す
        if (const std::optional<TimeControlText::Parsed> parsed = TimeControlText::parse(raw)) {
            if (parsed->unlimited) return translated(TimeControlText::kUnlimited);
            const auto side = [](const TimeControlSide& value) {
                if (value.incrementMs < 1000 || value.byoyomiMs >= 1000) return TimeControlText::format(value);
                TimeControlSide main = value;
                main.incrementMs = 0;
                return translated(QT_TRANSLATE_NOOP("KifuPresentation", "%1+%2秒加算"))
                    .arg(TimeControlText::format(main)).arg(value.incrementMs / 1000);
            };
            const TimeControl& tc = parsed->timeControl;
            if (!parsed->perSide) return side(tc.black);
            const bool handicap = parsed->handicapNames;
            return QStringLiteral("%1 %2 / %3 %4")
                .arg(infoKey(GameInfo::playerKey(Turn::Black, handicap)), side(tc.black),
                     infoKey(GameInfo::playerKey(Turn::White, handicap)), side(tc.white));
        }
    }
    return raw;
}
}
