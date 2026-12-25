/// @file josekistudyboard.cpp
/// @brief 定跡学習の画面の盤の実装

#include "josekistudyboard.h"

#include "boardinteractioncontroller.h"
#include "boardoverlays.h"
#include "josekisettings.h"
#include "josekistudycoordinator.h"
#include "promotedialog.h"
#include "shogiboard.h"
#include "shogiposition.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"

#include <functional>
#include <optional>

namespace {

QColor arrowColorForStyle(JosekiAnnotationStyle style)
{
    switch (style) {
    case JosekiAnnotationStyle::Point:  return QColor(25, 118, 210, 210);
    case JosekiAnnotationStyle::Threat: return QColor(211, 47, 47, 215);
    case JosekiAnnotationStyle::Plan:   return QColor(46, 125, 50, 190);
    }
    return QColor(25, 118, 210, 210);
}

BoardArrow toBoardArrow(const JosekiArrowAnnotation& ann, Turn mover)
{
    BoardArrow arrow;
    if (ann.dropPiece != Piece::None) {
        arrow.dropPiece = (mover == Turn::Black) ? ann.dropPiece : toWhite(ann.dropPiece);
    } else {
        arrow.fromFile = ann.from.file;
        arrow.fromRank = ann.from.rank;
    }
    arrow.toFile = ann.to.file;
    arrow.toRank = ann.to.rank;
    arrow.priority = 0;
    arrow.color = arrowColorForStyle(ann.style);
    arrow.penStyle = (ann.style == JosekiAnnotationStyle::Plan) ? Qt::DashLine : Qt::SolidLine;
    return arrow;
}

} // namespace

JosekiStudyBoard::JosekiStudyBoard(JosekiStudyCoordinator* study, QWidget* parent)
    : BoardViewerWidget(ZoomToolbar | ScrollArea | FitWindowOnZoom, ButtonLabels::Symbols, nullptr, parent)
    , m_study(study)
    // 成り・不成の両方が指せる手は、主画面と同じダイアログで尋ねる
    , m_interaction(new BoardInteractionController(view(), board(), std::bind(&PromoteDialog::ask, this), this))
{
    view()->setObjectName(QStringLiteral("josekiStudyBoardView"));
    view()->setSquareSize(JosekiSettings::josekiStudyBoardSquareSize());
    // 盤の大きさを確定する。ウィンドウは表示時に盤に合わせて自動調整する
    fitToBoard();
    m_interaction->setInputRoute(this);

    connect(view(), &ShogiView::clicked, m_interaction, &BoardInteractionController::onLeftClick);
    connect(view(), &ShogiView::rightClicked, m_interaction, &BoardInteractionController::onRightClick);
    connect(this, &BoardViewerWidget::boardTransformed, this, &JosekiStudyBoard::cancelSelection);

    connect(m_study, &JosekiStudyCoordinator::boardChanged, this, &JosekiStudyBoard::onBoardChanged);
    connect(m_study, &JosekiStudyCoordinator::feedbackChanged, this, &JosekiStudyBoard::updateAnnotations);
    connect(m_study, &JosekiStudyCoordinator::stateChanged, this, &JosekiStudyBoard::updateAnnotations);
}

void JosekiStudyBoard::faceLearner()
{
    setFlipped(m_study->session()->source()->learnerSide() == Turn::White);
}

bool JosekiStudyBoard::acceptsInput() const
{
    return m_study->acceptsBoardInput();
}

void JosekiStudyBoard::submit(const BoardLocation& from, const BoardLocation& to)
{
    const std::optional<UsiMove> move = m_interaction->moveFromClick(from, to);
    m_interaction->onMoveApplied(from, to, move && m_study->submitMove(*move));
}

void JosekiStudyBoard::cancelSelection()
{
    m_interaction->cancelInput();
}

void JosekiStudyBoard::onBoardChanged(const QString& sfen, const QString& lastMoveUsi, bool playSound)
{
    m_interaction->cancelPendingClick();
    board()->setSfen(sfen);
    m_interaction->showLastMove(lastMoveUsi);
    updateAnnotations();
    if (playSound) emit movePlayed();
}

void JosekiStudyBoard::updateAnnotations()
{
    ShogiViewHighlighting* highlighting = view()->highlighting();
    if (!highlighting) return;

    QList<BoardLocation> squares;
    QList<BoardArrow> arrows;
    if (!m_study->refutation().isActive()) {
        const JosekiStudySession& session = *m_study->session();
        const JosekiStudySession::Feedback& feedback = session.currentFeedback();
        const Turn mover = session.currentPosition().sideToMove();
        squares = session.hintLocations();
        for (const BoardSquare& square : feedback.highlights) squares.append(BoardLocation::board(square));
        const QList<JosekiArrowAnnotation> annotations = feedback.arrows + session.hintArrows();
        for (const JosekiArrowAnnotation& annotation : annotations) arrows.append(toBoardArrow(annotation, mover));
    }
    highlighting->setHighlights(BoardHighlightLayer::Hint, squares);
    highlighting->setArrows(arrows);
}
