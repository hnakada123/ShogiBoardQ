/// @file mistakequestions.cpp
/// @brief 実戦の悪手の問題の変換の実装

#include "mistakequestions.h"

#include "josekicoursetypes.h"
#include "josekistudysource.h"
#include "kifuanalysisfilter.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "kifupresentation.h"
#include "movelesson.h"
#include "pvtext.h"
#include "sfenutils.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QCoreApplication>
#include <memory>
#include <utility>

namespace {

inline constexpr char kAnalysisCourseId[] = "practical:kifu_analysis";
inline constexpr char kOkNoteKey[] = "ok";
inline constexpr char kNgNoteKey[] = "ng";

JosekiArrowAnnotation makeMoveArrow(const UsiMove& mv, JosekiAnnotationStyle style)
{
    JosekiArrowAnnotation arrow;
    arrow.to = mv.to;
    arrow.style = style;
    if (mv.isDrop()) {
        arrow.dropPiece = mv.drop;
    } else {
        arrow.from = mv.from;
    }
    return arrow;
}

/// 1 局面分の解析結果データを値コピーで保持するドリル教材ソース
class PracticalMistakeStudySource final : public JosekiStudySource
{
public:
    struct Data {
        QString courseId;
        QString courseTitle;
        QString lessonTitle;
        QString goalText;
        Turn learnerSide = Turn::Black;
        QString startSfen;
        QString normalizedKey;
        QString precedingMoveUsi;
        JosekiPositionNode node;
        QString okNote;
        QString ngNote;
    };

    explicit PracticalMistakeStudySource(Data data)
        : m_data(std::move(data))
    {
    }

    QString courseId() const override { return m_data.courseId; }
    QString lessonId() const override { return {}; }
    QString courseTitle() const override { return m_data.courseTitle; }
    QString lessonTitle() const override { return m_data.lessonTitle; }
    QString goalText() const override { return m_data.goalText; }
    Turn learnerSide() const override { return m_data.learnerSide; }
    QString startSfen() const override { return m_data.startSfen; }
    QString precedingMoveUsi() const override { return m_data.precedingMoveUsi; }
    QStringList mainLine() const override { return {}; }
    int maxPlies() const override { return 1; }

    std::optional<JosekiPositionNode> positionNode(const QString& normalizedSfenKey) const override
    {
        if (normalizedSfenKey == m_data.normalizedKey) return m_data.node;
        return std::nullopt;
    }

    bool isGoal(const QString&) const override { return false; }

    QString translate(const QString& key) const override
    {
        if (key == QLatin1String(kOkNoteKey)) return m_data.okNote;
        if (key == QLatin1String(kNgNoteKey)) return m_data.ngNote;
        return {};
    }

private:
    Data m_data;
};

QString sideText(Turn side)
{
    return side == Turn::Black
        ? QCoreApplication::translate("KifuMistakeDrillController", "▲先手番")
        : QCoreApplication::translate("KifuMistakeDrillController", "△後手番");
}

QString lossText(const MistakeQuestion& question)
{
    return KifuAnalysisListModel::lossText(question.loss, question.swing);
}

QString buildGoalText(const MistakeQuestion& question, Turn side)
{
    const QString turnLabel = sideText(side);
    if (question.swing == MoveJudgement::MateSwing::MissedMate) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "%1手目（%2）：実戦では詰みを逃しました。最善手を盤上で指してください。")
            .arg(question.ply)
            .arg(turnLabel);
    }
    if (question.swing == MoveJudgement::MateSwing::AllowedMate) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "%1手目（%2）：実戦では詰まされる局面になりました。最善手を盤上で指してください。")
            .arg(question.ply)
            .arg(turnLabel);
    }
    if (question.quality != MoveJudgement::Quality::None) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "%1手目（%2）：実戦では%3（損失 %4）でした。最善手を盤上で指してください。")
            .arg(question.ply)
            .arg(turnLabel, KifuAnalysisListModel::qualityName(question.quality), lossText(question));
    }
    return QCoreApplication::translate(
               "KifuMistakeDrillController",
               "%1手目（%2）：エンジンの最善手を盤上で指してください。")
        .arg(question.ply)
        .arg(turnLabel);
}

QString buildOkNote(const MistakeQuestion& question)
{
    const QString scoreText = KifuAnalysisListModel::evaluationText(question.before);
    const auto preceding = UsiMove::parse(question.precedingMove);
    const QString bestLine = KifuPresentation::pv(
        PvText::play(question.sfen, question.bestLine, preceding ? preceding->to : BoardSquare{}));
    if (!bestLine.isEmpty()) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "エンジンの最善手です（直前評価値 %1）。\n想定手順: %2")
            .arg(scoreText, bestLine);
    }
    return QCoreApplication::translate(
               "KifuMistakeDrillController",
               "エンジンの最善手です（直前評価値 %1）。")
        .arg(scoreText);
}

QString buildNgNote(const MistakeQuestion& question)
{
    const QString beforeEval = KifuAnalysisListModel::evaluationText(question.before);
    const QString afterEval = KifuAnalysisListModel::evaluationText(question.after);
    if (question.quality != MoveJudgement::Quality::None) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "実戦で指した手（%1・損失 %2、評価値 %3 → %4）です。")
            .arg(KifuAnalysisListModel::qualityName(question.quality), lossText(question), beforeEval, afterEval);
    }
    return QCoreApplication::translate(
               "KifuMistakeDrillController",
               "実戦で指した手（評価値 %1 → %2）です。より良い手を探してください。")
        .arg(beforeEval, afterEval);
}

} // namespace

namespace MistakeQuestions {

QList<int> collectRows(const KifuAnalysisListModel& model, const KifuAnalysisFilter& filter, bool onlySevere)
{
    QList<int> rows;
    for (int i = 0; i < model.rowCount(); ++i) {
        const KifuAnalysisRow* item = model.row(i);
        if (!item || !item->differsFromCandidate() || !filter.accepts(*item)) continue;
        if (onlySevere) {
            const MoveJudgement::Quality quality = item->moveQuality();
            if (quality != MoveJudgement::Quality::Blunder && quality != MoveJudgement::Quality::Mistake) continue;
        }
        rows.append(i);
    }
    return rows;
}

QList<MistakeQuestion> fromRows(const KifuAnalysisListModel& model, const QList<int>& rows)
{
    QList<MistakeQuestion> questions;
    for (const int index : rows) {
        const KifuAnalysisRow* row = model.row(index);
        if (!row || !row->differsFromCandidate()) continue;
        const KifuAnalysisRow::Evaluation eval = row->evaluate();
        MistakeQuestion question;
        question.sfen = row->beforeSfen;
        question.bestMove = row->candidateUsi;
        question.playedMove = row->lastUsiMove;
        question.playedLine = row->pv.usiMoves();
        question.loss = eval.winRateLoss.value_or(0.0);
        question.before = row->previousEvaluation;
        question.after = row->evaluation;
        question.ply = row->ply;
        question.quality = eval.moveQuality;
        question.swing = eval.mateSwing;
        // 直前の行の読み筋が、この局面の最善手からの手順
        if (const KifuAnalysisRow* previous = model.row(model.bestLineRow(index))) {
            question.precedingMove = previous->lastUsiMove;
            question.bestLine = previous->pv.usiMoves();
        }
        questions.append(question);
    }
    return questions;
}

QList<JosekiReview::Item> items(const QList<MistakeQuestion>& questions, const QString& courseId)
{
    QList<JosekiReview::Item> result;
    for (const MistakeQuestion& question : questions) {
        const std::optional<Position> position = Position::fromSfen(question.sfen);
        if (!position) continue;
        const Turn side = position->sideToMove();
        PracticalMistakeStudySource::Data data;
        data.courseId = courseId.isEmpty() ? QString::fromLatin1(kAnalysisCourseId) : courseId;
        data.learnerSide = side;
        data.startSfen = position->toSfen();
        data.normalizedKey = SfenUtils::normalizeSfenKey(data.startSfen);
        data.precedingMoveUsi = question.precedingMove;
        data.courseTitle = QCoreApplication::translate("KifuMistakeDrillController", "%1手目（%2）")
                               .arg(question.ply).arg(sideText(side));
        data.lessonTitle = question.quality != MoveJudgement::Quality::None
            ? QCoreApplication::translate("KifuMistakeDrillController", "実戦: %1（%2）")
                  .arg(KifuAnalysisListModel::qualityName(question.quality), lossText(question))
            : QCoreApplication::translate("KifuMistakeDrillController", "実戦: 最善手不一致");
        data.goalText = buildGoalText(question, side);
        data.okNote = buildOkNote(question);
        data.ngNote = buildNgNote(question);
        // 問題の目標欄には答えを出さない。解答した手だけに補足を付ける。
        const auto best = question.bestLine.value(0) == question.bestMove
            ? question.bestLine : QStringList{question.bestMove};
        const auto reason = MoveLesson::describe(question.sfen, best);
        const auto reply = MoveLesson::describe(question.sfen, QStringList{question.playedMove} + question.playedLine);
        if (!reason.isEmpty()) data.okNote += QLatin1Char('\n') + reason;
        if (!reply.isEmpty()) data.ngNote += QLatin1Char('\n') + reply;

        JosekiAcceptedMove accepted;
        accepted.move = question.bestMove;
        accepted.primary = true;
        accepted.noteKey = QString::fromLatin1(kOkNoteKey);
        if (const auto move = UsiMove::parse(question.bestMove))
            accepted.arrows.append(makeMoveArrow(*move, JosekiAnnotationStyle::Point));
        data.node.acceptedMoves.append(std::move(accepted));

        JosekiCommonMistake mistake;
        mistake.move = question.playedMove;
        mistake.reasonKey = QString::fromLatin1(kNgNoteKey);
        mistake.refutationPv = question.playedLine.mid(0, JosekiCourseLimits::kMaxRefutationLength);
        if (const auto move = UsiMove::parse(question.playedMove))
            mistake.arrows.append(makeMoveArrow(*move, JosekiAnnotationStyle::Threat));
        data.node.commonMistakes.append(std::move(mistake));

        result.append({std::make_shared<PracticalMistakeStudySource>(std::move(data)), *position,
                       question.precedingMove});
    }
    return result;
}

} // namespace MistakeQuestions
