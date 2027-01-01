/// @file coachboard.cpp
/// @brief 手順の再生と、ヒントの段階に応じた盤上の表示

#include "coachboard.h"
#include "boardinteractioncontroller.h"
#include "boardoverlays.h"
#include "coachsettings.h"
#include "coachsnapshot.h"
#include "kifupresentation.h"
#include "promotedialog.h"
#include "pvtext.h"
#include "shogiboard.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"

#include <QTimer>
#include <functional>

namespace {
/// 手順を自動で進める間隔
constexpr int kReplayIntervalMs = 1200;

BoardArrow arrowFor(const UsiMove& move, Turn side, QColor color)
{
    BoardArrow a;
    if (move.isDrop()) a.dropPiece = move.dropPieceFor(side);
    else {
        a.fromFile = move.from.file;
        a.fromRank = move.from.rank;
    }
    a.toFile = move.to.file;
    a.toRank = move.to.rank;
    a.priority = 0;
    a.color = color;
    return a;
}
} // namespace

CoachBoard::CoachBoard(QWidget* parent)
    : BoardViewerWidget(ZoomToolbar | Navigation | ScrollArea, ButtonLabels::Symbols, nullptr, parent)
    , m_input(new BoardInteractionController(view(), board(), std::bind(&PromoteDialog::ask, this), this))
    , m_replay(new QTimer(this))
{
    m_replay->setInterval(kReplayIntervalMs);
    connect(m_replay, &QTimer::timeout, this, &CoachBoard::advance);
    view()->setObjectName(QStringLiteral("coachBoard"));
    view()->setSquareSize(CoachSettings::square());
    fitToBoard();
    m_input->setInputRoute(this);
    connect(view(), &ShogiView::clicked, m_input, &BoardInteractionController::onLeftClick);
    connect(view(), &ShogiView::rightClicked, m_input, &BoardInteractionController::onRightClick);
    connect(this, &BoardViewerWidget::currentIndexChanged, this, &CoachBoard::annotate);
    connect(this, &BoardViewerWidget::boardTransformed, this, &CoachBoard::saveZoom);
}

void CoachBoard::saveZoom()
{
    m_input->cancelInput();
    CoachSettings::square.set(view()->squareSize());
    fitToBoard();
}

bool CoachBoard::acceptsInput() const
{
    return m_trial && currentIndex() == 0;
}

void CoachBoard::setTrialEnabled(bool enabled)
{
    m_trial = enabled;
    if (!enabled) m_input->cancelInput();
}

void CoachBoard::submit(const BoardLocation& from, const BoardLocation& to)
{
    const auto start = currentSfen();
    const auto move = m_input->moveFromClick(from, to);
    m_input->onMoveApplied(from, to, false);
    if (move && acceptsInput() && currentSfen() == start) emit trialRequested(move->toString());
}

void CoachBoard::present(const QString& sfen, const MoveLesson* lesson, int level)
{
    stopReplay();
    m_level = level;
    m_lesson = lesson ? std::optional<MoveLesson>(*lesson) : std::nullopt;
    setSfenList(lesson && level >= CoachSnapshot::kAnswerLevel ? lesson->sfens : QStringList{sfen});
}

void CoachBoard::startReplay()
{
    if (currentIndex() + 1 >= count()) goFirst();
    m_replay->start();
    emit replayingChanged(true);
    advance();
}

void CoachBoard::stopReplay()
{
    if (!m_replay->isActive()) return;
    m_replay->stop();
    emit replayingChanged(false);
}

void CoachBoard::toggleReplay()
{
    if (m_replay->isActive()) stopReplay();
    else startReplay();
}

void CoachBoard::advance()
{
    goForward();
    if (currentIndex() + 1 >= count()) stopReplay();
}

void CoachBoard::annotate()
{
    m_input->cancelInput();
    const int ply = currentIndex();
    const Turn turn = board()->position().sideToMove();
    const auto last = m_lesson ? m_lesson->moves.value(ply - 1) : QString();
    m_input->showLastMove(last);
    QList<BoardArrow> arrows;
    QList<BoardLocation> marks;
    QString caption = turn == Turn::Black ? tr("▲ 先手番") : tr("△ 後手番");
    if (m_lesson && ply == 0) {
        const auto& move = m_lesson->effect.move;
        if (m_level == 1 || m_level == CoachSnapshot::kAnswerLevel) {
            for (const auto sq : std::as_const(m_lesson->focus)) marks << BoardLocation::board(sq);
        }
        if (m_level == 2)
            marks << (move.isDrop() ? BoardLocation::stand(turn, move.dropPieceFor(turn)) : BoardLocation::board(move.from));
        if (m_level >= 3) arrows << arrowFor(move, turn, QColor(25, 118, 210, 225));
    } else if (m_lesson && ply > 0) {
        caption = QStringLiteral("%1 / %2   %3").arg(ply).arg(count() - 1)
            .arg(KifuPresentation::pvMove(PvText::play(m_lesson->sfens.first(), m_lesson->moves), ply));
        if (ply == 1) {
            for (const auto sq : std::as_const(m_lesson->focus)) marks << BoardLocation::board(sq);
            const auto& effect = m_lesson->effect;
            if (!effect.rookDefense.isEmpty()) {
                const auto square = UsiMove::fromString(effect.rookDefense.first()).to;
                auto guard = arrowFor({effect.move.to, square}, opponent(turn), QColor(28, 139, 72, 225));
                guard.penStyle = Qt::DashLine;
                arrows << guard;
            }
        }
        if (ply < m_lesson->moves.size()) {
            const auto next = UsiMove::fromString(m_lesson->moves.at(ply));
            arrows << arrowFor(next, turn, ply % 2 ? QColor(211, 47, 47, 215) : QColor(25, 118, 210, 225));
        }
    }
    setPositionText(caption);
    view()->highlighting()->setHighlights(BoardHighlightLayer::Hint, marks);
    view()->highlighting()->setArrows(arrows);
}
