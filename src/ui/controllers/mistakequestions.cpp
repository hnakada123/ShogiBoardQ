/// @file mistakequestions.cpp
/// @brief 実戦の悪手の問題の変換の実装

#include "mistakequestions.h"

#include "josekicoursetypes.h"
#include "josekistudysource.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "kifupresentation.h"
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

KifuAnalysisRow::MateSwing swingOf(const MistakeQuestion& question)
{
    switch (question.swing) {
    case MistakeQuestion::Swing::MissedMate: return KifuAnalysisRow::MateSwing::MissedMate;
    case MistakeQuestion::Swing::AllowedMate: return KifuAnalysisRow::MateSwing::AllowedMate;
    case MistakeQuestion::Swing::None: break;
    }
    return KifuAnalysisRow::MateSwing::None;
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

/// 損失（詰みが絡む手はその名前、ほかは勝率の下がり幅）
QString lossText(const MistakeQuestion& question)
{
    const QString swing = KifuAnalysisListModel::mateSwingName(swingOf(question));
    return swing.isEmpty() ? KifuAnalysisListModel::percentText(question.loss) : swing;
}

QString buildGoalText(const MistakeQuestion& question, Turn side)
{
    const QString turnLabel = sideText(side);
    if (question.swing == MistakeQuestion::Swing::MissedMate) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "%1手目（%2）：実戦では詰みを逃しました。最善手を盤上で指してください。")
            .arg(question.ply)
            .arg(turnLabel);
    }
    if (question.swing == MistakeQuestion::Swing::AllowedMate) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "%1手目（%2）：実戦では詰まされる局面になりました。最善手を盤上で指してください。")
            .arg(question.ply)
            .arg(turnLabel);
    }
    if (question.quality != MistakeQuestion::Quality::None) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "%1手目（%2）：実戦では%3（損失 %4）でした。最善手を盤上で指してください。")
            .arg(question.ply)
            .arg(turnLabel, MistakeQuestions::qualityName(question), lossText(question));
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
    if (question.quality != MistakeQuestion::Quality::None) {
        return QCoreApplication::translate(
                   "KifuMistakeDrillController",
                   "実戦で指した手（%1・損失 %2、評価値 %3 → %4）です。")
            .arg(MistakeQuestions::qualityName(question), lossText(question), beforeEval, afterEval);
    }
    return QCoreApplication::translate(
               "KifuMistakeDrillController",
               "実戦で指した手（評価値 %1 → %2）です。より良い手を探してください。")
        .arg(beforeEval, afterEval);
}

} // namespace

namespace MistakeQuestions {

bool isUsable(const KifuAnalysisRow& row)
{
    return row.hasComparableCandidate() && !row.matchesCandidate();
}

QList<MistakeQuestion> fromRows(const KifuAnalysisListModel& model, const QList<int>& rows)
{
    using RowQuality = KifuAnalysisRow::MoveQuality;
    using RowSwing = KifuAnalysisRow::MateSwing;
    QList<MistakeQuestion> questions;
    for (const int index : rows) {
        const KifuAnalysisRow* row = model.row(index);
        if (!row || !isUsable(*row)) continue;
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
        switch (eval.moveQuality) {
        case RowQuality::None: break;
        case RowQuality::Inaccuracy: question.quality = MistakeQuestion::Quality::Inaccuracy; break;
        case RowQuality::Mistake: question.quality = MistakeQuestion::Quality::Mistake; break;
        case RowQuality::Blunder: question.quality = MistakeQuestion::Quality::Blunder; break;
        }
        switch (eval.mateSwing) {
        case RowSwing::None: break;
        case RowSwing::MissedMate: question.swing = MistakeQuestion::Swing::MissedMate; break;
        case RowSwing::AllowedMate: question.swing = MistakeQuestion::Swing::AllowedMate; break;
        }
        // 直前の行の読み筋が、この局面の最善手からの手順
        if (const KifuAnalysisRow* previous = model.row(model.bestLineRow(index))) {
            question.precedingMove = previous->lastUsiMove;
            question.bestLine = previous->pv.usiMoves();
        }
        questions.append(question);
    }
    return questions;
}

QString qualityName(const MistakeQuestion& question)
{
    switch (question.quality) {
    case MistakeQuestion::Quality::Inaccuracy:
        return KifuAnalysisListModel::qualityName(KifuAnalysisRow::MoveQuality::Inaccuracy);
    case MistakeQuestion::Quality::Mistake:
        return KifuAnalysisListModel::qualityName(KifuAnalysisRow::MoveQuality::Mistake);
    case MistakeQuestion::Quality::Blunder:
        return KifuAnalysisListModel::qualityName(KifuAnalysisRow::MoveQuality::Blunder);
    case MistakeQuestion::Quality::None: break;
    }
    return {};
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
        data.lessonTitle = question.quality != MistakeQuestion::Quality::None
            ? QCoreApplication::translate("KifuMistakeDrillController", "実戦: %1（%2）")
                  .arg(qualityName(question), lossText(question))
            : QCoreApplication::translate("KifuMistakeDrillController", "実戦: 最善手不一致");
        data.goalText = buildGoalText(question, side);
        data.okNote = buildOkNote(question);
        data.ngNote = buildNgNote(question);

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
