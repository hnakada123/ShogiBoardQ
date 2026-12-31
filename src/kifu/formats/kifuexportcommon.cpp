/// @file kifuexportcommon.cpp
/// @brief 棋譜エクスポータ共通の文字列処理の実装

#include "kifuexportcommon.h"

#include "gameinfokeys.h"
#include "kifutextdecoder.h"
#include "shoginotation.h"

#include <QRegularExpression>

namespace KifuExportCommon {

QString singleLine(const QString& text)
{
    return KifuTextDecoder::sanitizeSingleLine(text);
}

QStringList splitLines(const QString& text)
{
    static const QRegularExpression newlineRe(QStringLiteral("\\r\\n|[\\r\\n]"));
    QStringList lines = text.split(newlineRe, Qt::KeepEmptyParts);
    for (QString& line : lines) line = singleLine(line);
    return lines;
}

QString fwColonLine(const QString& key, const QString& value)
{
    return QStringLiteral("%1：%2").arg(singleLine(key), singleLine(value));
}

QStringList lostGameInfoKeys(const QList<KifGameInfoItem>& gameInfo,
                             const std::function<bool(const KifGameInfoItem&)>& isWritten)
{
    QStringList lost;
    for (const KifGameInfoItem& item : gameInfo) {
        const QString key = item.key.trimmed();
        if (key.isEmpty() || item.value.trimmed().isEmpty() || lost.contains(key)) continue;
        if (key == GameInfoKeys::kHandicap || key == GameInfoKeys::kCsaVersion) continue;
        if (!isWritten({key, item.value.trimmed()})) lost.append(key);
    }
    return lost;
}

QString removeTurnMarker(const QString& move)
{
    if (!move.isEmpty() && ShogiNotation::isTurnMark(move.front())) return move.mid(1);
    return move;
}

void appendKifBookmarks(const QString& bookmark, QStringList& out)
{
    if (bookmark.trimmed().isEmpty()) return;

    const QStringList lines = splitLines(bookmark);
    for (const QString& name : lines) {
        const QString t = name.trimmed();
        if (!t.isEmpty()) out << (QStringLiteral("&") + t);
    }
}

void appendKifComments(const QString& comment, QStringList& out)
{
    if (comment.trimmed().isEmpty()) return;

    const QStringList lines = splitLines(comment);
    for (const QString& raw : lines) {
        const QString t = raw.trimmed();
        // 後方互換: コメント中の【しおり】マーカーを & 行として出力
        if (t.startsWith(QStringLiteral("【しおり】"))) {
            const QString name = t.mid(5).trimmed(); // "【しおり】" は5文字
            if (!name.isEmpty()) out << (QStringLiteral("&") + name);
            continue;
        }
        // モデルのコメントは接頭辞を除いた本文。本文先頭の * も保持する。
        out << (QStringLiteral("*") + t);
    }
}

QString buildEndingLine(int lastActualMoveNo, TerminalType terminal, Turn side, bool handicapNames,
                        const QString& terminalText)
{
    const QString n = QString::number(lastActualMoveNo);
    const QString black = handicapNames ? QStringLiteral("下手") : QStringLiteral("先手");
    const QString white = handicapNames ? QStringLiteral("上手") : QStringLiteral("後手");
    const QString declarer = side == Turn::Black ? black : white;
    const QString opponent = side == Turn::Black ? white : black;
    switch (terminal) {
    case TerminalType::Resign: return QStringLiteral("まで%1手で%2の勝ち").arg(n, opponent);
    case TerminalType::NoCheckmate: return QStringLiteral("まで%1手で不詰").arg(n);
    case TerminalType::Checkmate: return QStringLiteral("まで%1手で詰み").arg(n);
    case TerminalType::Timeout: return QStringLiteral("まで%1手で時間切れにより%2の勝ち").arg(n, opponent);
    case TerminalType::IllegalWin: return QStringLiteral("まで%1手で%2の反則勝ち").arg(n, declarer);
    case TerminalType::IllegalLoss: return QStringLiteral("まで%1手で%2の反則負け").arg(n, declarer);
    case TerminalType::DeclarationWin: return QStringLiteral("まで%1手で%2の入玉勝ち").arg(n, declarer);
    case TerminalType::ForfeitWin: return QStringLiteral("まで%1手で%2の不戦勝").arg(n, declarer);
    case TerminalType::Forfeit: return QStringLiteral("まで%1手で%2の不戦敗").arg(n, declarer);
    case TerminalType::PerpetualCheck: return QStringLiteral("まで%1手で王手千日手").arg(n);
    case TerminalType::Repetition: return QStringLiteral("まで%1手で千日手").arg(n);
    case TerminalType::Impasse: return QStringLiteral("まで%1手で持将棋").arg(n);
    case TerminalType::Interrupt: return QStringLiteral("まで%1手で中断").arg(n);
    case TerminalType::Draw: return QStringLiteral("まで%1手で引き分け").arg(n);
    case TerminalType::MaxMoves: return QStringLiteral("まで%1手で最大手数到達").arg(n);
    case TerminalType::Error: return QStringLiteral("まで%1手でエラー").arg(n);
    case TerminalType::Try: return QStringLiteral("まで%1手で%2のトライ").arg(n, opponent);
    case TerminalType::Custom: return QStringLiteral("まで%1手で%2").arg(n, singleLine(terminalText));
    default: return QStringLiteral("まで%1手").arg(n);
    }
}

} // namespace KifuExportCommon
