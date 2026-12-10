/// @file tsumereplaypresenter.cpp
/// @brief 詰将棋対局の手順再生表示・案内文・変化付き棋譜生成プレゼンタの実装

#include "tsumereplaypresenter.h"

#include "gameinfokeys.h"
#include "kifupresentation.h"
#include "pvtext.h"
#include "sfenvalidator.h"
#include "shogiposition.h"

#include <QCoreApplication>

void TsumeReplayPresenter::reset()
{
    m_lineRevision = -1;
    m_lineLabels.clear();
    m_cachedBaseProblem.clear();
    m_cachedBaseMoves.clear();
    m_cachedBaseMoveLabels.clear();
    m_cachedBaseTerminalHand.clear();
    m_cachedVarHandRev = -1;
    m_cachedVarTerminalHand.clear();
}

TsumeReplayPresenter::LineUpdate TsumeReplayPresenter::syncLine(const QString& problemSfen,
                                                                const TsumeLineReplay& replay)
{
    LineUpdate update;
    if (m_lineRevision == replay.lineRevision()) return update;

    const PvText line = PvText::play(problemSfen, replay.moves());
    m_lineLabels = {QCoreApplication::translate("TsumePlayDialog", "開始局面")};
    m_lineLabels.reserve(line.moveCount() + 1);
    for (int ply = 1; ply <= line.moveCount(); ++ply) {
        m_lineLabels.append(KifuPresentation::pvMove(line, ply));
    }
    if (const auto& variation = replay.variation()) {
        update.heading = {variation->firstPly + 1, QCoreApplication::translate("TsumePlayDialog", "変化")};
        if (!variation->mate) update.ending = QCoreApplication::translate("TsumePlayDialog", "詰みません");
    }
    m_lineRevision = replay.lineRevision();
    m_cachedVarHandRev = -1;
    m_cachedVarTerminalHand.clear();

    update.changed = true;
    update.labels = m_lineLabels;
    return update;
}

QString TsumeReplayPresenter::replayHeading(const TsumeLineReplay& replay) const
{
    const int ply = replay.currentPly();
    const int total = replay.totalPlies();
    if (const auto& variation = replay.variation()) {
        return QCoreApplication::translate("TsumePlayDialog", "変化（%1手目 %2）: %3 / %4手")
            .arg(variation->replyPly + 1)
            .arg(m_lineLabels.value(variation->replyPly + 1))
            .arg(ply)
            .arg(total);
    }
    return replay.base() == TsumeLineReplay::Base::Solution
        ? QCoreApplication::translate("TsumePlayDialog", "正解手順: %1 / %2手").arg(ply).arg(total)
        : QCoreApplication::translate("TsumePlayDialog", "対局の手順: %1 / %2手").arg(ply).arg(total);
}

QString TsumeReplayPresenter::attackerHand(const QString& mateSfen, bool attackerIsBlack)
{
    const std::optional<Position> position = Position::fromSfen(mateSfen);
    if (!position) return {};
    return KifuPresentation::hand(*position, attackerIsBlack ? Turn::Black : Turn::White);
}

void TsumeReplayPresenter::ensureBaseCache(const QString& problemSfen, const QStringList& baseMoves,
                                           bool attackerIsBlack)
{
    if (m_cachedBaseProblem == problemSfen && m_cachedBaseMoves == baseMoves
        && m_cachedBaseAttackerIsBlack == attackerIsBlack) {
        return;
    }
    m_cachedBaseProblem = problemSfen;
    m_cachedBaseMoves = baseMoves;
    m_cachedBaseAttackerIsBlack = attackerIsBlack;
    m_cachedBaseMoveLabels.clear();
    const PvText baseLine = PvText::play(problemSfen, baseMoves);
    m_cachedBaseMoveLabels.reserve(baseLine.moveCount() + 1);
    m_cachedBaseMoveLabels.append(QString());
    for (int ply = 1; ply <= baseLine.moveCount(); ++ply) {
        m_cachedBaseMoveLabels.append(KifuPresentation::pvMove(baseLine, ply));
    }
    m_cachedBaseTerminalHand = attackerHand(SfenValidator::applyUsiMoves(problemSfen, baseMoves), attackerIsBlack);
}

QString TsumeReplayPresenter::replayGuide(const QString& problemSfen, bool attackerIsBlack,
                                          const TsumeLineReplay& replay)
{
    if (replay.pending() == TsumeLineReplay::Pending::Reply) {
        return QCoreApplication::translate(
            "TsumePlayDialog", "この応手の後の詰みを確認しています。探索中止または対局に戻る操作で中断できます。");
    }
    if (!replay.detail().isEmpty()) return replay.detail();

    const bool solution = replay.base() == TsumeLineReplay::Base::Solution;
    if (const auto& variation = replay.variation()) {
        const QString reply = m_lineLabels.value(variation->replyPly + 1);
        if (!variation->mate) {
            return QCoreApplication::translate("TsumePlayDialog", "%1 と応じると詰みません。").arg(reply);
        }

        const QStringList& base = replay.baseMoves();
        if (solution && variation->replyPly == variation->firstPly && variation->firstPly < base.size()) {
            ensureBaseCache(problemSfen, base, attackerIsBlack);
            const QString baseReply = m_cachedBaseMoveLabels.value(variation->firstPly + 1);
            const int basePlies = static_cast<int>(base.size()) - variation->firstPly - 1;
            if (basePlies == variation->plies) {
                if (m_cachedVarHandRev != replay.lineRevision()) {
                    m_cachedVarTerminalHand = attackerHand(replay.positionAt(replay.totalPlies()), attackerIsBlack);
                    m_cachedVarHandRev = replay.lineRevision();
                }
                if (m_cachedVarTerminalHand == m_cachedBaseTerminalHand) {
                    return QCoreApplication::translate(
                               "TsumePlayDialog",
                               "%1 と応じても、正解手順の %2 と同じく、あと%3手で詰みます。"
                               "詰んだときに攻め方に残る持ち駒も同じ（%4）です。")
                        .arg(reply, baseReply).arg(variation->plies).arg(m_cachedVarTerminalHand);
                }
                return QCoreApplication::translate(
                           "TsumePlayDialog",
                           "%1 と応じても、正解手順の %2 と同じく、あと%3手で詰みます。"
                           "詰んだときに攻め方に残る持ち駒は、この変化が %4、正解手順が %5 です。")
                    .arg(reply, baseReply).arg(variation->plies).arg(m_cachedVarTerminalHand, m_cachedBaseTerminalHand);
            }
            return QCoreApplication::translate(
                       "TsumePlayDialog", "%1 と応じると、あと%2手で詰みます（正解手順の %3 は、あと%4手）。")
                .arg(reply).arg(variation->plies).arg(baseReply).arg(basePlies);
        }
        return QCoreApplication::translate("TsumePlayDialog", "%1 と応じると、あと%2手で詰みます。")
            .arg(reply).arg(variation->plies);
    }
    if (replay.canBranch()) {
        return QCoreApplication::translate(
            "TsumePlayDialog",
            "玉方の手番です。盤で別の応手を指すか「応手の一覧」から選ぶと、その後の詰み手順を表示します。");
    }
    return solution
        ? QCoreApplication::translate("TsumePlayDialog",
                                      "正解手順の一例を再生中です。「対局に戻る」で元の局面から続けられます。")
        : QCoreApplication::translate("TsumePlayDialog",
                                      "対局で指した手順を表示しています。玉方の手番の局面では、盤で別の応手を指せます。");
}

QString TsumeReplayPresenter::copyLineText(const QString& problemSfen, const TsumeLineReplay& replay) const
{
    return KifuPresentation::pv(PvText::play(problemSfen, replay.moves()));
}

TsumeKifuExport::Record TsumeReplayPresenter::buildExaminedRecord(const QString& problemSfen, int number,
                                                                  int totalPlies, bool attackerIsBlack,
                                                                  const TsumeLineReplay& replay) const
{
    QList<TsumeKifuExport::Line> lines{{replay.baseMoves(), -1, {}}};
    const QList<TsumeLineReplay::ExaminedLine>& examined = replay.examinedLines();
    for (const TsumeLineReplay::ExaminedLine& line : examined) {
        const TsumeLineReplay::Variation& variation = line.variation;
        lines.append({line.moves, variation.replyPly,
                      variation.mate
                          ? QCoreApplication::translate("TsumePlayDialog", "この応手の後、あと%1手で詰み")
                                .arg(variation.plies)
                          : QCoreApplication::translate("TsumePlayDialog", "この応手の後は詰まない")});
    }
    const QList<KifGameInfoItem> info{
        {GameInfoKeys::kTitle,
         QCoreApplication::translate("TsumePlayDialog", "詰将棋 第%1問（%2手詰）").arg(number).arg(totalPlies)},
        {GameInfoKeys::kBlackPlayer,
         attackerIsBlack ? QCoreApplication::translate("TsumePlayDialog", "攻め方")
                         : QCoreApplication::translate("TsumePlayDialog", "玉方")},
        {GameInfoKeys::kWhitePlayer,
         attackerIsBlack ? QCoreApplication::translate("TsumePlayDialog", "玉方")
                         : QCoreApplication::translate("TsumePlayDialog", "攻め方")},
    };
    return TsumeKifuExport::Record(problemSfen, lines, info);
}
