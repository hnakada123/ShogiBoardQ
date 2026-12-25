/// @file josekistudysidepanel.cpp
/// @brief 定跡学習の画面の右側の実装

#include "josekistudysidepanel.h"

#include "apptheme.h"
#include "dialoglayout.h"
#include "enginemovevalidator.h"
#include "josekisettings.h"
#include "josekistudypanels.h"
#include "josekistudystatuspresenter.h"
#include "shogiposition.h"

#include <QFontMetrics>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

using Texts = JosekiStudyStatusPresenter;

JosekiStudySidePanel::JosekiStudySidePanel(JosekiStudyCoordinator* study, QWidget* parent)
    : QWidget(parent)
    , m_study(study)
{
    buildUi();
    m_drillPanel->setAutoAnalyze(JosekiSettings::josekiStudyAutoAnalyzeDeviation());
    connectStudy();
    connectPanels();
}

// ---- 組み立て ----

void JosekiStudySidePanel::buildUi()
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    m_goalLabel = DialogUtils::wrappedLabel(QString(), this);
    m_goalLabel->setObjectName(QStringLiteral("josekiStudyGoalLabel"));
    layout->addWidget(m_goalLabel);

    m_bannerFrame = new QFrame(this);
    m_bannerFrame->setObjectName(QStringLiteral("josekiStudyBanner"));
    m_bannerFrame->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    AppTheme::setRole(m_bannerFrame, AppTheme::Role::InfoBanner);
    auto* bannerLayout = new QVBoxLayout(m_bannerFrame);
    bannerLayout->setContentsMargins(10, 6, 10, 6);
    m_bannerLabel = DialogUtils::wrappedLabel(QString(), m_bannerFrame);
    m_bannerLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    bannerLayout->addWidget(m_bannerLabel);
    layout->addWidget(m_bannerFrame);

    // 操作ボタンは解説文・反撃手順・変化リストより上に固定配置し、局面送り中に位置が動かないようにする
    m_guidedPanel = new JosekiStudyGuidedPanel(this);
    m_drillPanel = new JosekiStudyDrillPanel(this);
    m_nextStepPanel = new JosekiStudyNextStepPanel(this);
    layout->addWidget(m_guidedPanel);
    layout->addWidget(m_drillPanel);
    layout->addWidget(m_nextStepPanel);

    auto* noteBox = new QFrame(this);
    noteBox->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    AppTheme::setRole(noteBox, AppTheme::Role::PlainBox);
    auto* noteLayout = new QVBoxLayout(noteBox);
    noteLayout->setContentsMargins(10, 8, 10, 8);
    m_noteLabel = DialogUtils::wrappedLabel(QString(), noteBox);
    m_noteLabel->setObjectName(QStringLiteral("josekiStudyNoteLabel"));
    m_noteLabel->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    noteLayout->addWidget(m_noteLabel);
    layout->addWidget(noteBox);

    m_revealBestBtn = new QPushButton(tr("おすすめの手を見る"), this);
    m_revealBestBtn->setObjectName(QStringLiteral("josekiStudyRevealBestBtn"));
    AppTheme::setRole(m_revealBestBtn, AppTheme::Role::SecondaryAction);
    m_revealBestBtn->hide();
    layout->addWidget(m_revealBestBtn);

    m_refutationBar = new JosekiStudyRefutationBar(this);
    m_variationPanel = new JosekiStudyVariationPanel(this);
    layout->addWidget(m_refutationBar);
    layout->addWidget(m_variationPanel);
    layout->addStretch(1);
}

void JosekiStudySidePanel::connectStudy()
{
    using Study = JosekiStudyCoordinator;
    connect(m_study, &Study::feedbackChanged, this, &JosekiStudySidePanel::onFeedbackChanged);
    connect(m_study, &Study::stateChanged, this, &JosekiStudySidePanel::onStateChanged);
    connect(m_study, &Study::analysisStarted, this, &JosekiStudySidePanel::onAnalysisStarted);
    connect(m_study, &Study::analysisReady, this, &JosekiStudySidePanel::onAnalysisReady);
    connect(m_study, &Study::analysisFailed, this, &JosekiStudySidePanel::onAnalysisFailed);
    connect(m_study->session(), &JosekiStudySession::guidedLineChanged, this, &JosekiStudySidePanel::rebuildMoveStrip);
}

void JosekiStudySidePanel::connectPanels()
{
    using Study = JosekiStudyCoordinator;
    connect(m_guidedPanel, &JosekiStudyGuidedPanel::positionRequested, m_study, &Study::seekPly);
    connect(m_guidedPanel, &JosekiStudyGuidedPanel::firstRequested, m_study, &Study::goFirst);
    connect(m_guidedPanel, &JosekiStudyGuidedPanel::previousRequested, m_study, &Study::goPrevious);
    connect(m_guidedPanel, &JosekiStudyGuidedPanel::nextRequested, m_study, &Study::goNext);
    connect(m_guidedPanel, &JosekiStudyGuidedPanel::lastRequested, m_study, &Study::goLast);

    connect(m_drillPanel, &JosekiStudyDrillPanel::hintRequested, m_study->session(), &JosekiStudySession::requestHint);
    connect(m_drillPanel, &JosekiStudyDrillPanel::restartRequested, m_study, &Study::restart);
    connect(m_drillPanel, &JosekiStudyDrillPanel::analyzeRequested, m_study, &Study::analyzeOffBookMove);
    connect(m_drillPanel, &JosekiStudyDrillPanel::autoAnalyzeToggled, this, &JosekiStudySidePanel::onAutoAnalyzeToggled);

    connect(m_nextStepPanel, &JosekiStudyNextStepPanel::nextQuestionRequested, m_study, &Study::goToNextQuestion);
    connect(m_nextStepPanel, &JosekiStudyNextStepPanel::retryMissedRequested, m_study, &Study::retryMissed);
    connect(m_nextStepPanel, &JosekiStudyNextStepPanel::leaveReviewRequested, m_study, &Study::leaveReview);
    connect(m_nextStepPanel, &JosekiStudyNextStepPanel::startDrillRequested, this, &JosekiStudySidePanel::drillModeRequested);
    connect(m_nextStepPanel, &JosekiStudyNextStepPanel::nextLessonRequested, this, &JosekiStudySidePanel::nextLessonRequested);

    connect(m_revealBestBtn, &QPushButton::clicked, this, &JosekiStudySidePanel::onRevealBestClicked);
    connect(m_refutationBar, &JosekiStudyRefutationBar::playRequested, m_study, &Study::playRefutation);
    connect(m_refutationBar, &JosekiStudyRefutationBar::backRequested, m_study, &Study::refutationBack);
    connect(m_refutationBar, &JosekiStudyRefutationBar::forwardRequested, m_study, &Study::refutationForward);
    connect(m_refutationBar, &JosekiStudyRefutationBar::leaveRequested, m_study, &Study::leaveRefutation);
    connect(m_variationPanel, &JosekiStudyVariationPanel::variationRequested, m_study, &Study::enterDetour);
    connect(m_variationPanel, &JosekiStudyVariationPanel::leaveRequested, m_study, &Study::leaveDetour);
}

void JosekiStudySidePanel::fitMetrics(const QFontMetrics& metrics)
{
    m_bannerLabel->setMinimumHeight(metrics.lineSpacing() * 2);
    m_noteLabel->setMinimumHeight(qMax(64, metrics.lineSpacing() * 3));
    m_guidedPanel->fitMetrics();
    const int width = std::max({320, m_guidedPanel->buttonsWidth(), m_drillPanel->buttonsWidth(),
                                m_refutationBar->buttonsWidth()});
    setMinimumWidth(width);
    setMaximumWidth(qMax(380, width));
}

// ---- 今の状態に合わせる ----

void JosekiStudySidePanel::showSource()
{
    rebuildMoveStrip();
    updateBanner();
}

void JosekiStudySidePanel::rebuildMoveStrip()
{
    const JosekiStudySession& session = *m_study->session();
    if (!session.hasSource()) {
        m_guidedPanel->setLine({}, {});
        return;
    }
    QStringList labels{tr("開始")};
    const Position start = Position::fromSfen(session.source()->startSfen()).value_or(Position::hirate());
    const QStringList& moves = session.guidedLine();
    const QList<Position> positions = EngineMoveValidator::legalPositions(start, moves);
    for (qsizetype i = 0; i + 1 < positions.size(); ++i) {
        labels.append(Texts::moveLabel(positions.at(i).toSfen(), moves.at(i)));
    }
    PvMoveStrip::Heading heading;
    if (session.isInBranch()) {
        heading.index = session.branchPly() + 1;
        heading.text = tr("変化");
    }
    m_guidedPanel->setLine(labels, heading);
    m_guidedPanel->setCurrentPly(session.isInBranch() ? session.currentPly() : 0);
}

void JosekiStudySidePanel::updateBanner()
{
    const Texts::Banner banner = Texts::banner(*m_study);
    AppTheme::setRole(m_bannerFrame, banner.role);
    m_bannerLabel->setText(banner.text);
}

void JosekiStudySidePanel::refresh(const QString& nextLessonTitle)
{
    const JosekiStudySession& session = *m_study->session();
    const JosekiStudyCoordinator::ControlStates states = m_study->controlStates();
    const bool guided = session.mode() == JosekiStudySession::Mode::Guided;
    // 押せなくなる・隠れるボタンからフォーカスが離れた所へ移るので、次の操作へ渡す
    const bool forwardHadFocus = m_guidedPanel->hasForwardFocus();
    const bool startDrillHadFocus = m_nextStepPanel->hasStartDrillFocus();

    // レッスンの目標には答えの手が書かれているので、ドリルでは出さない
    DialogUtils::setWrappedText(m_goalLabel, Texts::goal(*m_study));
    m_goalLabel->setVisible(guided || m_study->review() || m_study->origin() != JosekiStudyCoordinator::Origin::Course);

    m_guidedPanel->setVisible(guided);
    m_drillPanel->setVisible(!guided);
    if (guided) {
        m_guidedPanel->setControls(states);
        if (!session.isInDetour()) m_guidedPanel->setCurrentPly(session.currentPly());
    } else {
        m_variationPanel->hide();
        m_drillPanel->showProgress(*m_study);
    }
    m_nextStepPanel->setControls(states, nextLessonTitle);
    if (startDrillHadFocus && !states.startDrill && !m_guidedPanel->focusNext()) m_drillPanel->focusHint();
    if (forwardHadFocus && !states.next && states.startDrill) m_nextStepPanel->focusStartDrill();

    m_revealBestBtn->setVisible(m_study->hasUnrevealedBestMove());
    m_refutationBar->showReplay(m_study->refutation());
}

void JosekiStudySidePanel::focusNext()
{
    m_guidedPanel->focusNext();
}

void JosekiStudySidePanel::focusNextQuestion()
{
    m_nextStepPanel->focusNextQuestion();
}

// ---- 進行の知らせ ----

void JosekiStudySidePanel::onFeedbackChanged(const JosekiStudySession::Feedback& feedback)
{
    updateBanner();
    m_noteLabel->setText(Texts::note(feedback, m_study->session()->mode()));
}

void JosekiStudySidePanel::onStateChanged()
{
    m_variationPanel->showVariations(*m_study->session());
}

void JosekiStudySidePanel::onAnalysisStarted()
{
    m_noteLabel->setText(Texts::analysisRunning());
}

void JosekiStudySidePanel::onAnalysisReady(const JosekiDeviationAnalyzer::Result& result)
{
    m_noteLabel->setText(Texts::analysis(result));
}

void JosekiStudySidePanel::onAnalysisFailed(const QString& reason)
{
    m_noteLabel->setText(Texts::analysisFailed(reason));
}

// ---- 操作 ----

void JosekiStudySidePanel::onAutoAnalyzeToggled(bool enabled)
{
    JosekiSettings::josekiStudyAutoAnalyzeDeviation.set(enabled);
    m_study->setAutoAnalyze(enabled);
}

void JosekiStudySidePanel::onRevealBestClicked()
{
    if (const JosekiDeviationAnalyzer::Result* result = m_study->analysis()) {
        m_noteLabel->setText(m_noteLabel->text() + QLatin1Char('\n') + Texts::bestMove(*result));
    }
    m_study->revealBestMove();
}
