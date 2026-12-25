/// @file josekistudydialog.cpp
/// @brief 定跡学習ダイアログのセッション・盤面・反撃再生・Shidare 解析制御実装

#include "josekistudydialog.h"

#include "apptheme.h"
#include "boardicon.h"
#include "boardinteractioncontroller.h"
#include "boardoverlays.h"
#include "boardviewerwidget.h"
#include "enginemovevalidator.h"
#include "josekidrillstrip.h"
#include "josekisettings.h"
#include "josekistudyprogressrepository.h"
#include "kifupresentation.h"
#include "pvmovestrip.h"
#include "shogiboard.h"
#include "shogiposition.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QShortcut>
#include <QShowEvent>
#include <QSignalBlocker>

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

QString formatSignedCp(int cp)
{
    return (cp > 0) ? QStringLiteral("+%1").arg(cp) : QString::number(cp);
}

} // namespace

JosekiStudyDialog::JosekiStudyDialog(QWidget* parent)
    : AppDialog(parent)
    , m_session(new JosekiStudySession(this))
    , m_deviationAnalyzer(new JosekiDeviationAnalyzer(this))
{
    setObjectName(QStringLiteral("josekiStudyDialog"));
    setWindowTitle(tr("定跡学習"));

    m_replyTimer.setSingleShot(true);
    m_replyTimer.setInterval(350);
    connect(&m_replyTimer, &QTimer::timeout, this, &JosekiStudyDialog::onOpponentReplyTimer);

    buildUi();

    connect(m_session, &JosekiStudySession::boardUpdated, this, &JosekiStudyDialog::onBoardUpdated);
    connect(m_session, &JosekiStudySession::feedbackChanged, this, &JosekiStudyDialog::onFeedbackChanged);
    connect(m_session, &JosekiStudySession::stateChanged, this, &JosekiStudyDialog::onSessionStateChanged);
    connect(m_session, &JosekiStudySession::guidedLineChanged, this, &JosekiStudyDialog::rebuildMoveStrip);
    connect(m_session, &JosekiStudySession::opponentReplyPending, this, &JosekiStudyDialog::onOpponentReplyPending);
    connect(m_session, &JosekiStudySession::lessonCompleted, this, &JosekiStudyDialog::onLessonCompleted);

    connect(m_deviationAnalyzer, &JosekiDeviationAnalyzer::analysisStarted,
            this, &JosekiStudyDialog::onDeviationAnalysisStarted);
    connect(m_deviationAnalyzer, &JosekiDeviationAnalyzer::analysisReady,
            this, &JosekiStudyDialog::onDeviationAnalysisReady);
    connect(m_deviationAnalyzer, &JosekiDeviationAnalyzer::analysisFailed,
            this, &JosekiStudyDialog::onDeviationAnalysisFailed);

    const int savedReplyMode = JosekiSettings::josekiStudyReplyMode();
    {
        const QSignalBlocker blocker(m_replyModeCombo);
        m_replyModeCombo->setCurrentIndex(savedReplyMode);
    }
    m_session->setReplySelectionMode(static_cast<JosekiStudySession::ReplySelectionMode>(savedReplyMode));
    updateControlStates();
}

JosekiStudyDialog::~JosekiStudyDialog()
{
    m_replyTimer.stop();
    if (m_deviationAnalyzer) m_deviationAnalyzer->cancel();
    if (!m_prefsSaved) savePreferences();
}

void JosekiStudyDialog::showEvent(QShowEvent* event)
{
    AppDialog::showEvent(event);
    if (!event->spontaneous()) {
        // DialogFontScale による折り返し再計算の後やダイアログ再利用時にも盤全体が収まるよう合わせ直す
        m_viewer->fitToBoardLater();
    }
}

void JosekiStudyDialog::done(int result)
{
    m_replyTimer.stop();
    if (m_deviationAnalyzer) m_deviationAnalyzer->cancel();
    savePreferences();
    m_prefsSaved = true;
    QDialog::done(result);
}

void JosekiStudyDialog::savePreferences()
{
    if (m_viewer && m_viewer->view()) {
        JosekiSettings::josekiStudyBoardSquareSize.set(m_viewer->view()->squareSize());
    }
    if (m_replyModeCombo) {
        JosekiSettings::josekiStudyReplyMode.set(m_replyModeCombo->currentIndex());
    }
}

void JosekiStudyDialog::setMainWindowHandoff(MainWindowHandoff handoff)
{
    m_handoff = std::move(handoff);
    if (m_playFromHereBtn) m_playFromHereBtn->setVisible(static_cast<bool>(m_handoff.playFromPosition));
    if (m_considerFromHereBtn) m_considerFromHereBtn->setVisible(static_cast<bool>(m_handoff.considerPosition));
}

void JosekiStudyDialog::setDeviationEngineOverrideForTesting(const QString& enginePath, int thinkMs)
{
    if (!m_deviationAnalyzer) return;
    m_deviationAnalyzer->setEnginePathOverride(enginePath);
    m_deviationAnalyzer->setThinkMs(thinkMs);
    updateControlStates();
}

void JosekiStudyDialog::setCourse(const JosekiCourse& course, const QString& lessonId,
                                  JosekiStudyProgressRepository* progressRepo, const QString& localeCode)
{
    m_replyTimer.stop();
    clearOffBookState();
    exitRefutationInternal(false);
    m_usingCustomSource = false;
    m_review.reset();
    m_course = course;
    m_progressRepo = progressRepo;
    m_localeCode = localeCode;

    const QString title = m_course.translate(m_course.titleKey, m_localeCode);
    setWindowTitle(tr("定跡学習 - %1").arg(title));
    m_courseLabel->setText(title);

    {
        const QSignalBlocker blocker(m_lessonCombo);
        m_lessonCombo->clear();
        m_lessonCombo->setEnabled(true);
        int initialIndex = 0;
        for (int i = 0; i < m_course.lessons.size(); ++i) {
            const JosekiLesson& lesson = m_course.lessons.at(i);
            m_lessonCombo->addItem(m_course.translate(lesson.titleKey, m_localeCode), lesson.id);
            if (lesson.id == lessonId) initialIndex = i;
        }
        m_lessonCombo->setCurrentIndex(initialIndex);
    }
    // 画面は使い回すので、前回ドリルで終えていても解説から始める
    m_session->setMode(JosekiStudySession::Mode::Guided);
    loadSelectedLesson();
    // レッスンの一覧にフォーカスがあると、↑↓ キーでレッスンが替わってしまう
    m_nextBtn->setFocus();
}

void JosekiStudyDialog::setCustomSource(std::unique_ptr<JosekiStudySource> source,
                                        JosekiStudyProgressRepository* progressRepo,
                                        JosekiStudySession::Mode initialMode, int replyMode)
{
    if (!source) return;
    m_replyTimer.stop();
    clearOffBookState();
    exitRefutationInternal(false);
    m_usingCustomSource = true;
    m_review.reset();
    m_progressRepo = progressRepo;

    const QString title = source->courseTitle();
    setWindowTitle(tr("定跡学習 - %1").arg(title));
    m_courseLabel->setText(title);
    {
        const QSignalBlocker blocker(m_lessonCombo);
        m_lessonCombo->clear();
        m_lessonCombo->addItem(source->lessonTitle(), source->lessonId());
        m_lessonCombo->setCurrentIndex(0);
        m_lessonCombo->setEnabled(false);
    }

    if (replyMode >= 0 && replyMode < m_replyModeCombo->count()) {
        const QSignalBlocker blocker(m_replyModeCombo);
        m_replyModeCombo->setCurrentIndex(replyMode);
        m_session->setReplySelectionMode(static_cast<JosekiStudySession::ReplySelectionMode>(replyMode));
    }

    m_viewer->setFlipped(source->learnerSide() == Turn::White);
    m_goalLabel->setText(tr("目標: %1").arg(source->goalText()));
    m_session->setMode(initialMode);
    m_session->setSource(std::move(source), m_progressRepo);
    rebuildMoveStrip();
    updateControlStates();
    if (isVisible()) m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::setReview(const QList<JosekiReview::Item>& items, JosekiStudyProgressRepository* progressRepo)
{
    if (items.isEmpty()) return;
    m_usingCustomSource = true;
    m_reviewedLesson.reset();
    m_progressRepo = progressRepo;
    m_review.emplace(items);
    setWindowTitle(tr("定跡学習 - %1").arg(tr("今日の復習")));
    m_courseLabel->setText(tr("今日の復習"));
    showReviewQuestion();
}

void JosekiStudyDialog::showReviewQuestion()
{
    if (!m_review || m_review->isFinished()) return;
    m_replyTimer.stop();
    clearOffBookState();
    exitRefutationInternal(false);
    m_review->next();

    const JosekiReview::Item& item = m_review->current();
    if (!m_reviewedLesson) {
        // コースをまたいで出題するので、どの教材の局面かを一覧の欄に出す
        const QSignalBlocker blocker(m_lessonCombo);
        m_lessonCombo->clear();
        m_lessonCombo->addItem(tr("%1 ／ %2", "コースとレッスン")
                                   .arg(item.lesson->courseTitle(), item.lesson->lessonTitle()));
        m_lessonCombo->setEnabled(false);
    }
    auto source = std::make_shared<JosekiReview::QuestionSource>(item);
    m_viewer->setFlipped(source->learnerSide() == Turn::White);
    // レッスンの目標には答えの手が書かれているので出さない
    m_goalLabel->setText(tr("復習: 残り %1 問。この局面の定跡手を盤上で指してください。").arg(m_review->remaining()));
    m_session->setMode(JosekiStudySession::Mode::Drill);
    m_session->setSource(std::move(source), m_progressRepo);
    updateControlStates();
    if (isVisible()) m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::loadSelectedLesson()
{
    if (m_usingCustomSource) return;
    m_review.reset();
    m_replyTimer.stop();
    clearOffBookState();
    exitRefutationInternal(false);
    const QString lessonId = m_lessonCombo->currentData().toString();
    if (lessonId.isEmpty()) return;

    auto source = std::make_unique<CoursePackStudySource>(m_course, lessonId, m_localeCode);
    m_viewer->setFlipped(source->learnerSide() == Turn::White);
    m_goalLabel->setText(tr("目標: %1").arg(source->goalText()));
    m_session->setSource(std::move(source), m_progressRepo);
    rebuildMoveStrip();
    updateControlStates();
    if (isVisible()) m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::rebuildMoveStrip()
{
    QStringList labels;
    if (!m_session->hasSource()) {
        m_moveStrip->strip()->setLine({}, {});
        return;
    }
    labels.append(tr("開始"));
    Position pos = Position::hirate();
    if (const auto parsed = Position::fromSfen(m_session->source()->startSfen())) pos = *parsed;
    const QStringList& moves = m_session->guidedLine();
    const QList<Position> positions = EngineMoveValidator::legalPositions(pos, moves);
    for (qsizetype i = 0; i + 1 < positions.size(); ++i) {
        labels.append(formatMoveLabel(positions.at(i).toSfen(), moves.at(i)));
    }
    PvMoveStrip::Heading heading;
    if (m_session->isInBranch()) {
        heading.index = m_session->branchPly() + 1;
        heading.text = tr("変化");
    }
    m_moveStrip->strip()->setLine(labels, {}, heading);
    m_moveStrip->strip()->setCurrent(m_session->isInBranch() ? m_session->currentPly() : 0);
}

QString JosekiStudyDialog::formatMoveLabel(const QString& beforeSfen, const QString& usiMove) const
{
    return KifuPresentation::move(beforeSfen, usiMove, KifuPresentation::options(), true);
}

bool JosekiStudyDialog::acceptsInput() const
{
    return !m_inRefutation && m_session->acceptsLearnerMove();
}

void JosekiStudyDialog::submit(const BoardLocation& from, const BoardLocation& to)
{
    const std::optional<UsiMove> move = m_interaction->moveFromClick(from, to);
    if (!move) {
        m_interaction->onMoveApplied(from, to, false);
        return;
    }
    const QString beforeSfen = m_session->currentSfen();
    clearOffBookState();
    const auto fb = m_session->submitMove(*move);
    const bool accepted = (fb.outcome == JosekiStudySession::MoveOutcome::Correct
                           || fb.outcome == JosekiStudySession::MoveOutcome::CorrectAlternative
                           || fb.outcome == JosekiStudySession::MoveOutcome::Transposition);
    m_interaction->onMoveApplied(from, to, accepted);

    if (fb.outcome == JosekiStudySession::MoveOutcome::OffBook) {
        m_lastOffBookBeforeSfen = beforeSfen;
        m_lastOffBookMoveUsi = move->toString();
        updateControlStates();
        if (m_autoAnalyzeCheck && m_autoAnalyzeCheck->isChecked() && m_deviationAnalyzer->isAvailable()) {
            onAnalyzeOffBookClicked();
        }
    }
}

void JosekiStudyDialog::clearOffBookState()
{
    m_lastOffBookBeforeSfen.clear();
    m_lastOffBookMoveUsi.clear();
    m_bestMoveText.clear();
    m_revealBestBtn->hide();
    if (m_deviationAnalyzer && m_deviationAnalyzer->isRunning()) {
        m_deviationAnalyzer->cancel();
    }
}

void JosekiStudyDialog::onLessonComboChanged(int) { loadSelectedLesson(); }

void JosekiStudyDialog::onGuidedModeClicked()
{
    m_replyTimer.stop();
    clearOffBookState();
    exitRefutationInternal(false);
    m_session->setMode(JosekiStudySession::Mode::Guided);
    updateControlStates();
    if (isVisible()) m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::onDrillModeClicked()
{
    m_replyTimer.stop();
    clearOffBookState();
    exitRefutationInternal(false);
    m_session->setMode(JosekiStudySession::Mode::Drill);
    updateControlStates();
    if (isVisible()) m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::onReplyModeChanged(int index)
{
    JosekiSettings::josekiStudyReplyMode.set(index);
    m_session->setReplySelectionMode(static_cast<JosekiStudySession::ReplySelectionMode>(index));
}

void JosekiStudyDialog::onBoardUpdated(const QString& sfen, const QString& lastMoveUsi, bool playSound)
{
    if (m_inRefutation) return;
    m_interaction->cancelPendingClick();
    m_viewer->board()->setSfen(sfen);
    m_interaction->showLastMove(lastMoveUsi);
    applyBoardAnnotations();
    if (playSound) emit movePlayed();
}

void JosekiStudyDialog::setRefutationSequence(const QString& startSfen, const QStringList& pv,
                                              const QString& labelText)
{
    m_refutationMoves = pv;
    m_refutationSfens.clear();
    m_refutationSfens.append(startSfen);
    Position sim = Position::hirate();
    if (const auto p = Position::fromSfen(startSfen)) sim = *p;
    const QList<Position> positions = EngineMoveValidator::legalPositions(sim, pv);
    for (qsizetype i = 1; i < positions.size(); ++i) m_refutationSfens.append(positions.at(i).toSfen());
    m_refutationIndex = 0;
    m_refutationLabel->setText(labelText);
    m_refutationBox->show();
}

void JosekiStudyDialog::onFeedbackChanged(const JosekiStudySession::Feedback& feedback)
{
    updateStatusBanner(feedback);
    QString note = feedbackNote(feedback);
    if (note.isEmpty()) {
        note = (m_session->mode() == JosekiStudySession::Mode::Guided)
            ? tr("「次へ」・→ キー・手順バーで、1手ずつ解説を確認できます。")
            : tr("迷ったときは「ヒント」ボタンで動かす駒や移動先を確認できます。");
    }
    m_noteLabel->setText(note);

    if (!feedback.refutationPv.isEmpty() && !feedback.refutationStartSfen.isEmpty()) {
        setRefutationSequence(
            feedback.refutationStartSfen, feedback.refutationPv,
            tr("この悪手に対する反撃手順（%1手）を確認できます。").arg(feedback.refutationPv.size()));
    } else if (!m_inRefutation) {
        m_refutationBox->hide();
    }
    applyBoardAnnotations();
}

QString JosekiStudyDialog::feedbackNote(const JosekiStudySession::Feedback& feedback) const
{
    // 手順前後の手には教材の解説がないので、コースで先に指す手を示す
    const auto noteOf = [this](const QString& message, const QString& fromSfen, const QString& usualMoveUsi) {
        if (usualMoveUsi.isEmpty()) return message;
        return tr("手順前後です。このコースでは %1 を先に指しますが、残りの手を指せば同じ形になります。")
            .arg(formatMoveLabel(fromSfen, usualMoveUsi));
    };
    const QString playedNote = noteOf(feedback.message, feedback.playedFromSfen, feedback.usualMoveUsi);
    const QString learnerNote =
        noteOf(feedback.learnerMessage, feedback.learnerFromSfen, feedback.learnerUsualMoveUsi);
    if (learnerNote.isEmpty()) return playedNote;
    QStringList notes{tr("あなたの手 %1: %2")
                          .arg(formatMoveLabel(feedback.learnerFromSfen, feedback.learnerMoveUsi),
                               learnerNote)};
    if (!playedNote.isEmpty()) {
        notes.append(tr("相手の手 %1: %2")
                         .arg(formatMoveLabel(feedback.playedFromSfen, feedback.playedMoveUsi), playedNote));
    }
    return notes.join(QLatin1Char('\n'));
}

bool JosekiStudyDialog::hasNextLesson() const
{
    return !m_usingCustomSource && m_lessonCombo->currentIndex() + 1 < m_lessonCombo->count();
}

void JosekiStudyDialog::updateStatusBanner(const JosekiStudySession::Feedback& feedback)
{
    if (m_session->mode() == JosekiStudySession::Mode::Guided) {
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
        if (m_session->isInDetour()) {
            m_bannerLabel->setText(tr("変化・ワナを確認中（%1手目）").arg(m_session->currentPly()));
        } else if (m_session->isInBranch()) {
            m_bannerLabel->setText(tr("変化の手順: %1 / %2 手")
                                       .arg(m_session->currentPly())
                                       .arg(m_session->guidedLineLength()));
        } else {
            m_bannerLabel->setText(tr("解説モード: %1 / %2 手")
                                       .arg(m_session->currentPly())
                                       .arg(m_session->mainLineLength()));
        }
        return;
    }

    if (m_review && m_session->isCompleted()) {
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::SuccessBanner);
        if (m_review->isFinished()) {
            m_bannerLabel->setText(tr("復習完了！ %1 問中 %2 問を一度で正解しました。")
                                       .arg(m_review->total())
                                       .arg(m_review->firstTryCorrect()));
        } else {
            m_bannerLabel->setText(m_session->missedPositions().isEmpty()
                                       ? tr("正解！")
                                       : tr("正解！ この問題は最後にもう一度出します。"));
        }
        return;
    }

    if (m_session->isCompleted()) {
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::SuccessBanner);
        m_bannerLabel->setText(tr("レッスン完了！ 正答率: %1%").arg(m_session->drillAccuracyPercent()));
        return;
    }

    const bool learnerWasRight = feedback.outcome == JosekiStudySession::MoveOutcome::Correct
        || feedback.outcome == JosekiStudySession::MoveOutcome::CorrectAlternative
        || feedback.outcome == JosekiStudySession::MoveOutcome::Transposition;
    if (learnerWasRight && m_session->acceptsLearnerMove()) {
        // 相手が応じた後。正解の知らせのままだと、次に何をするかが分からない
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
        m_bannerLabel->setText(tr("あなたの番です。次の手を指してください。"));
        return;
    }

    switch (feedback.outcome) {
    case JosekiStudySession::MoveOutcome::Correct:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::SuccessBanner);
        m_bannerLabel->setText(tr("正解！ 本筋の定跡手です。"));
        break;
    case JosekiStudySession::MoveOutcome::CorrectAlternative:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::SuccessBanner);
        m_bannerLabel->setText(tr("正解（別解）！ 有力な手順です。"));
        break;
    case JosekiStudySession::MoveOutcome::Transposition:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::SuccessBanner);
        m_bannerLabel->setText(tr("正解（手順前後）！ 同じ形に合流できます。"));
        break;
    case JosekiStudySession::MoveOutcome::CommonMistake:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::ErrorBanner);
        m_bannerLabel->setText(tr("%1 は悪手です。\n手は戻してあります。指し直してください。")
                                   .arg(formatMoveLabel(feedback.playedFromSfen, feedback.playedMoveUsi)));
        break;
    case JosekiStudySession::MoveOutcome::OffBook:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::WarningBanner);
        m_bannerLabel->setText(tr("%1 は定跡にない手です。\n手は戻してあります。別の手を指してください。")
                                   .arg(formatMoveLabel(feedback.playedFromSfen, feedback.playedMoveUsi)));
        break;
    default:
        AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
        m_bannerLabel->setText(m_session->acceptsLearnerMove()
                                   ? tr("あなたの番です。定跡手を盤上で指してください。")
                                   : tr("相手の応手を待っています…"));
        break;
    }
}

void JosekiStudyDialog::applyBoardAnnotations()
{
    ShogiViewHighlighting* hl = m_viewer->view()->highlighting();
    if (!hl) return;

    if (m_inRefutation) {
        hl->setHighlights(BoardHighlightLayer::Hint, {});
        hl->setArrows({});
        return;
    }

    QList<BoardLocation> hintLocs = m_session->hintLocations();
    const auto& fb = m_session->currentFeedback();
    for (const BoardSquare& sq : fb.highlights) {
        hintLocs.append(BoardLocation::board(sq));
    }
    hl->setHighlights(BoardHighlightLayer::Hint, hintLocs);

    QList<BoardArrow> arrows;
    const Turn mover = m_session->currentPosition().sideToMove();
    for (const JosekiArrowAnnotation& ann : fb.arrows) {
        arrows.append(toBoardArrow(ann, mover));
    }
    for (const JosekiArrowAnnotation& ann : m_session->hintArrows()) {
        arrows.append(toBoardArrow(ann, mover));
    }
    hl->setArrows(arrows);
}

void JosekiStudyDialog::onSessionStateChanged()
{
    applyBoardAnnotations();
    refreshDetourList();
    updateControlStates();
}

void JosekiStudyDialog::refreshDetourList()
{
    m_detourList->clear();
    const auto options = m_session->detourOptions();
    const QString curSfen = m_session->currentSfen();
    for (const auto& opt : options) {
        const QString prefix = opt.isMistake ? tr("[ワナ] ") : tr("[変化] ");
        // 選ぶ前に比べられるように、理由も並べる。押すと盤で見られることは、ほかの画面と同じ盤の印で示す
        QString label = prefix + formatMoveLabel(curSfen, opt.usiMove);
        if (!opt.note.isEmpty()) label += QLatin1Char('\n') + opt.note;
        auto* item = new QListWidgetItem(BoardIcon::forDialogButton(), label, m_detourList);
        item->setData(Qt::UserRole, opt.usiMove);
        item->setToolTip(tr("この手を盤で見ます。"));
    }
    const bool hasOptions = !options.isEmpty();
    const bool showDetour = (m_session->mode() == JosekiStudySession::Mode::Guided)
        && (hasOptions || m_session->isInDetour() || m_session->isInBranch());
    m_detourBox->setVisible(showDetour);
    m_detourHeader->setVisible(showDetour);
    m_detourList->setVisible(hasOptions);
    if (hasOptions) m_detourList->doItemsLayout(); // 描く前に、理由の行数に合わせた高さにする
    m_leaveDetourBtn->setVisible(m_session->isInDetour() || m_session->isInBranch());
}

void JosekiStudyDialog::updateControlStates()
{
    const bool isGuided = (m_session->mode() == JosekiStudySession::Mode::Guided);
    const bool forwardHadFocus = m_nextBtn->hasFocus() || m_lastBtn->hasFocus();
    m_guidedBtn->setChecked(isGuided);
    m_drillBtn->setChecked(!isGuided);
    const bool reviewing = m_review.has_value();
    m_guidedBtn->setVisible(!reviewing);
    m_drillBtn->setVisible(!reviewing);
    m_replyModeCombo->setVisible(!isGuided && !reviewing);
    // レッスンの目標には答えの手が書かれているので、ドリルでは出さない
    m_goalLabel->setVisible(isGuided || m_usingCustomSource || reviewing);
    m_guidedBox->setVisible(isGuided);
    if (!isGuided && m_detourBox) m_detourBox->hide();
    m_drillBox->setVisible(!isGuided);

    if (isGuided) {
        const int ply = m_session->currentPly();
        const int len = m_session->guidedLineLength();
        m_firstBtn->setEnabled(!m_inRefutation && (ply > 0 || m_session->isInDetour()));
        m_prevBtn->setEnabled(!m_inRefutation && (ply > 0 || m_session->isInDetour()));
        m_nextBtn->setEnabled(!m_inRefutation && !m_session->isInDetour() && ply < len);
        m_lastBtn->setEnabled(!m_inRefutation && (ply < len || m_session->isInDetour()));
        if (!m_session->isInDetour()) m_moveStrip->strip()->setCurrent(ply);
    } else {
        // 手持ちの定跡は手順の終わりが決まっていないので、帯と残りの手数はレッスンだけに出す
        const bool inLesson = !reviewing && !m_usingCustomSource;
        m_drillStrip->setVisible(inLesson);
        if (reviewing) {
            m_drillStatsLabel->setText(tr("一度で正解: %1 ／ 全 %2 問")
                                           .arg(m_review->firstTryCorrect())
                                           .arg(m_review->total()));
        } else if (inLesson) {
            const auto steps = m_session->drillSteps();
            m_drillStrip->setSteps(steps);
            const auto remaining = steps.count(JosekiStudySession::DrillStep::Current)
                + steps.count(JosekiStudySession::DrillStep::Upcoming);
            m_drillStatsLabel->setText(tr("残り %1 手 ／ 初回正答率: %2%")
                                           .arg(remaining)
                                           .arg(m_session->drillAccuracyPercent()));
        } else {
            m_drillStatsLabel->setText(tr("手数: %1 ／ 初回正答率: %2%")
                                           .arg(m_session->currentPly())
                                           .arg(m_session->drillAccuracyPercent()));
        }
        // 復習は 1 問 1 手で、間違えた問題は最後にもう一度出るので、やり直すは要らない
        m_restartBtn->setVisible(!reviewing);
        m_hintBtn->setEnabled(!m_inRefutation && m_session->acceptsLearnerMove() && m_session->hintLevel() < 2);
        m_restartBtn->setEnabled(m_session->hasSource());

        const bool engineAvailable = m_deviationAnalyzer && m_deviationAnalyzer->isAvailable();
        const bool canAnalyze = engineAvailable && !m_inRefutation
            && !m_lastOffBookBeforeSfen.isEmpty() && !m_lastOffBookMoveUsi.isEmpty()
            && !m_deviationAnalyzer->isRunning();
        m_analyzeOffBookBtn->setVisible(engineAvailable);
        m_autoAnalyzeCheck->setVisible(engineAvailable);
        m_analyzeOffBookBtn->setEnabled(canAnalyze);
    }

    updateLessonEndButtons();
    // 最後の手まで進むと「次へ」が押せなくなり、フォーカスが離れた所へ移るので、次の操作へ渡す
    if (forwardHadFocus && !m_nextBtn->isEnabled() && m_startDrillBtn->isVisible()) m_startDrillBtn->setFocus();

    m_firstKey->setEnabled(isGuided && m_firstBtn->isEnabled());
    m_lastKey->setEnabled(isGuided && m_lastBtn->isEnabled());
    m_prevKey->setEnabled(isGuided || m_inRefutation);
    m_nextKey->setEnabled(isGuided || m_inRefutation || canGoToNextQuestion());

    if (m_playFromHereBtn) m_playFromHereBtn->setEnabled(m_session->hasSource());
    if (m_considerFromHereBtn) m_considerFromHereBtn->setEnabled(m_session->hasSource());

    m_refutationPlayBtn->setVisible(!m_inRefutation);
    m_refutationPrevBtn->setVisible(m_inRefutation);
    m_refutationNextBtn->setVisible(m_inRefutation);
    m_refutationExitBtn->setVisible(m_inRefutation);
    if (m_inRefutation) {
        m_refutationPrevBtn->setEnabled(m_refutationIndex > 0);
        m_refutationNextBtn->setEnabled(m_refutationIndex + 1 < m_refutationSfens.size());
    }
}

bool JosekiStudyDialog::canGoToNextQuestion() const
{
    return m_review && m_review->isAnswered() && !m_review->isFinished();
}

void JosekiStudyDialog::updateLessonEndButtons()
{
    const bool lessonEnded = m_session->mode() == JosekiStudySession::Mode::Guided
        ? (!m_session->isInDetour() && !m_session->isInBranch() && m_session->mainLineLength() > 0
           && m_session->currentPly() == m_session->mainLineLength())
        : m_session->isCompleted();
    const bool ended = lessonEnded && !m_inRefutation && (!m_review || m_review->isFinished());

    // 解説を見終えたら、次のレッスンより先に、同じ手順を盤で指す練習を勧める
    const bool showStartDrill = ended && m_session->mode() == JosekiStudySession::Mode::Guided;
    const bool startDrillHadFocus = m_startDrillBtn->hasFocus();
    m_startDrillBtn->setVisible(showStartDrill);
    if (startDrillHadFocus && !showStartDrill) {
        (m_nextBtn->isVisible() && m_nextBtn->isEnabled() ? m_nextBtn : m_hintBtn)->setFocus();
    }

    const bool showNextLesson = ended && hasNextLesson();
    AppTheme::setRole(m_nextLessonBtn, showStartDrill ? AppTheme::Role::SecondaryAction : AppTheme::Role::PrimaryAction);
    if (showNextLesson) m_nextLessonBtn->setToolTip(m_lessonCombo->itemText(m_lessonCombo->currentIndex() + 1));
    m_nextLessonBtn->setVisible(showNextLesson);

    const qsizetype missed = (ended && !m_review) ? m_session->missedPositions().size() : 0;
    if (missed > 0) m_retryMissedBtn->setText(tr("間違えた手をもう一度（%1 問）").arg(missed));
    m_retryMissedBtn->setVisible(missed > 0);

    m_nextQuestionBtn->setVisible(!m_inRefutation && canGoToNextQuestion());
    m_leaveReviewBtn->setVisible(m_review && m_reviewedLesson && !m_inRefutation);
}

void JosekiStudyDialog::onOpponentReplyPending()
{
    if (!m_inRefutation) m_replyTimer.start();
}

void JosekiStudyDialog::onOpponentReplyTimer()
{
    if (!m_inRefutation) m_session->applyOpponentReply();
}

void JosekiStudyDialog::onLessonCompleted(int)
{
    if (m_review) {
        m_review->answer(m_session->missedPositions().isEmpty());
        m_goalLabel->setText(m_review->isFinished() ? tr("復習: すべての問題を終えました。")
                                                    : tr("復習: 残り %1 問。").arg(m_review->remaining()));
    }
    updateStatusBanner(m_session->currentFeedback());
    updateControlStates();
    if (canGoToNextQuestion()) m_nextQuestionBtn->setFocus();
}

void JosekiStudyDialog::onNextLessonClicked()
{
    if (!hasNextLesson()) return;
    m_review.reset();
    // 初めてのレッスンなので解説から始める
    m_session->setMode(JosekiStudySession::Mode::Guided);
    m_lessonCombo->setCurrentIndex(m_lessonCombo->currentIndex() + 1);
    m_nextBtn->setFocus();
}

void JosekiStudyDialog::onRetryMissedClicked()
{
    const auto lesson = m_session->sharedSource();
    QList<JosekiReview::Item> items;
    for (const JosekiStudySession::MissedPosition& missed : m_session->missedPositions()) {
        items.append({lesson, missed.position, missed.precedingMoveUsi});
    }
    if (items.isEmpty()) return;
    m_reviewedLesson = lesson;
    m_review.emplace(items);
    showReviewQuestion();
}

void JosekiStudyDialog::onNextQuestionClicked()
{
    if (canGoToNextQuestion()) showReviewQuestion();
}

void JosekiStudyDialog::onLeaveReviewClicked()
{
    if (!m_review || !m_reviewedLesson) return;
    m_review.reset();
    clearOffBookState();
    exitRefutationInternal(false);
    m_goalLabel->setText(tr("目標: %1").arg(m_reviewedLesson->goalText()));
    m_session->setSource(std::move(m_reviewedLesson), m_progressRepo);
    m_reviewedLesson.reset();
    updateControlStates();
}

void JosekiStudyDialog::onPreviousKey()
{
    if (m_inRefutation) onRefutationPrevClicked();
    else if (m_prevBtn->isEnabled()) onGoPrevious();
}

void JosekiStudyDialog::onNextKey()
{
    if (m_inRefutation) onRefutationNextClicked();
    else if (m_review) onNextQuestionClicked();
    else if (m_nextBtn->isEnabled()) onGoNext();
}

void JosekiStudyDialog::onBoardTransformed() { m_interaction->cancelInput(); }
void JosekiStudyDialog::onBoardSizeChanged() { savePreferences(); }

void JosekiStudyDialog::onFontSizeChanged()
{
    fitSidePanelMetrics();
    m_viewer->fitToBoardLater();
}

void JosekiStudyDialog::onMoveStripRequested(int index) { exitRefutationInternal(false); m_session->seekPly(index); }

void JosekiStudyDialog::onDetourItemActivated(QListWidgetItem* item)
{
    if (!item) return;
    exitRefutationInternal(false);
    m_session->enterDetour(item->data(Qt::UserRole).toString());
}

void JosekiStudyDialog::onLeaveDetourClicked() { exitRefutationInternal(false); m_session->leaveDetour(); }
void JosekiStudyDialog::onGoFirst() { exitRefutationInternal(false); m_session->goFirst(); }
void JosekiStudyDialog::onGoPrevious() { exitRefutationInternal(false); m_session->goPrevious(); }
void JosekiStudyDialog::onGoNext() { exitRefutationInternal(false); m_session->goNext(); }
void JosekiStudyDialog::onGoLast() { exitRefutationInternal(false); m_session->goLast(); }
void JosekiStudyDialog::onHintClicked() { m_session->requestHint(); }

void JosekiStudyDialog::onRestartClicked()
{
    m_replyTimer.stop();
    clearOffBookState();
    exitRefutationInternal(false);
    m_session->restart();
}

void JosekiStudyDialog::onAnalyzeOffBookClicked()
{
    if (m_lastOffBookBeforeSfen.isEmpty() || m_lastOffBookMoveUsi.isEmpty()) return;
    m_deviationAnalyzer->start(m_lastOffBookBeforeSfen, m_lastOffBookMoveUsi);
}

void JosekiStudyDialog::onAutoAnalyzeToggled(bool checked)
{
    JosekiSettings::josekiStudyAutoAnalyzeDeviation.set(checked);
}

void JosekiStudyDialog::onDeviationAnalysisStarted()
{
    m_noteLabel->setText(tr("Shidare で定跡外の手を調べています…"));
    m_bestMoveText.clear();
    m_revealBestBtn->hide();
    updateControlStates();
}

void JosekiStudyDialog::onDeviationAnalysisReady(const JosekiDeviationAnalyzer::Result& result)
{
    const QString playedText = formatMoveLabel(result.beforeSfen, result.playedMoveUsi);
    QStringList lines;
    lines.append(tr("[%1 簡易解析] %2").arg(result.engineDisplayName, playedText));
    if (result.scoreDiffCp.has_value()) {
        const int diff = *result.scoreDiffCp;
        QString verdict;
        if (diff <= -200) verdict = tr("（大きく悪化）");
        else if (diff <= -80) verdict = tr("（やや疑問）");
        else verdict = tr("（有力・一局）");
        lines.append(tr("評価値差: %1 cp %2").arg(formatSignedCp(diff), verdict));
    }
    if (!result.bestMoveUsi.isEmpty()) {
        // 答えになることが多いので、見るかどうかは利用者が決める
        m_bestMoveText = tr("おすすめの手: %1").arg(formatMoveLabel(result.beforeSfen, result.bestMoveUsi));
    }
    if (!result.refutationPv.isEmpty()) {
        lines.append(tr("相手の最善応手: %1").arg(formatMoveLabel(result.afterSfen, result.refutationPv.first())));
        setRefutationSequence(
            result.afterSfen, result.refutationPv,
            tr("Shidare の反撃読み筋（%1手）を盤上で確認できます。").arg(result.refutationPv.size()));
    }
    m_noteLabel->setText(lines.join(QLatin1Char('\n')));
    m_revealBestBtn->setVisible(!m_bestMoveText.isEmpty());
    updateControlStates();
}

void JosekiStudyDialog::onRevealBestClicked()
{
    m_noteLabel->setText(m_noteLabel->text() + QLatin1Char('\n') + m_bestMoveText);
    m_revealBestBtn->hide();
}

void JosekiStudyDialog::onDeviationAnalysisFailed(const QString& reason)
{
    m_noteLabel->setText(tr("Shidare 解析を実行できませんでした: %1").arg(reason));
    updateControlStates();
}

void JosekiStudyDialog::onPlayFromHereClicked()
{
    if (!m_session->hasSource() || !m_handoff.playFromPosition) return;
    if (m_handoff.playFromPosition(m_session->currentSfen(), m_session->source()->learnerSide())) {
        emit mainWindowHandoffCompleted();
        accept();
    }
}

void JosekiStudyDialog::onConsiderFromHereClicked()
{
    if (!m_session->hasSource() || !m_handoff.considerPosition) return;
    if (m_handoff.considerPosition(m_session->currentSfen())) {
        emit mainWindowHandoffCompleted();
        accept();
    }
}

void JosekiStudyDialog::onPlayRefutationClicked()
{
    if (m_refutationSfens.isEmpty()) return;
    m_replyTimer.stop();
    m_inRefutation = true;
    showRefutationStep(0, false);
    if (m_refutationSfens.size() > 1) showRefutationStep(1, true);
    updateControlStates();
}

void JosekiStudyDialog::onRefutationPrevClicked()
{
    if (m_inRefutation && m_refutationIndex > 0) showRefutationStep(m_refutationIndex - 1, false);
}

void JosekiStudyDialog::onRefutationNextClicked()
{
    if (m_inRefutation && m_refutationIndex + 1 < m_refutationSfens.size()) showRefutationStep(m_refutationIndex + 1, true);
}

void JosekiStudyDialog::onExitRefutationClicked()
{
    exitRefutationInternal(true);
    updateControlStates();
}

void JosekiStudyDialog::showRefutationStep(int index, bool playSound)
{
    m_refutationIndex = qBound(0, index, static_cast<int>(m_refutationSfens.size()) - 1);
    const QString sfen = m_refutationSfens.at(m_refutationIndex);
    const QString lastMove = (m_refutationIndex > 0 && m_refutationIndex <= m_refutationMoves.size())
        ? m_refutationMoves.at(m_refutationIndex - 1)
        : QString();
    m_interaction->cancelPendingClick();
    m_viewer->board()->setSfen(sfen);
    m_interaction->showLastMove(lastMove);
    applyBoardAnnotations();
    m_refutationLabel->setText(tr("反撃手順を確認中: %1 / %2 手")
                                   .arg(m_refutationIndex)
                                   .arg(m_refutationMoves.size()));
    if (playSound) emit movePlayed();
    updateControlStates();
}

void JosekiStudyDialog::exitRefutationInternal(bool restoreBoard)
{
    if (!m_inRefutation) return;
    m_inRefutation = false;
    if (restoreBoard && m_session->hasSource()) {
        m_viewer->board()->setSfen(m_session->currentSfen());
        m_interaction->showLastMove(m_session->lastMoveUsi());
        applyBoardAnnotations();
    }
}
