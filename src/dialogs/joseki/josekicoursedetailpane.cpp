/// @file josekicoursedetailpane.cpp
/// @brief 定跡学習のコースの詳細の実装

#include "josekicoursedetailpane.h"

#include "apptheme.h"
#include "dialogfontscale.h"
#include "enginemovevalidator.h"
#include "josekicoursetexts.h"
#include "scaledboardpreviewwidget.h"
#include "shogiposition.h"
#include "usimove.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>

JosekiCourseDetailPane::JosekiCourseDetailPane(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 0, 0, 0);
    layout->setSpacing(8);

    m_title = new QLabel(this);
    m_title->setTextFormat(Qt::PlainText);
    QFont bold = m_title->font();
    bold.setBold(true);
    m_title->setFont(bold);
    layout->addWidget(m_title);

    m_meta = new QLabel(this);
    m_meta->setTextFormat(Qt::PlainText);
    layout->addWidget(m_meta);

    m_summary = new QLabel(this);
    m_summary->setTextFormat(Qt::PlainText);
    m_summary->setWordWrap(true);
    layout->addWidget(m_summary);

    m_progress = new QProgressBar(this);
    m_progress->setObjectName(QStringLiteral("josekiCourseProgressBar"));
    m_progress->setRange(0, 100);
    m_progress->setToolTip(tr("ヒントなしで一度で正解し、日をあけた復習でも一度で正解した局面を「習得」と数えます。"));
    layout->addWidget(m_progress);

    layout->addWidget(buildLessonsAndPreview(), 1);

    m_start = new QPushButton(tr("学習を開始…"), this);
    m_start->setObjectName(QStringLiteral("josekiCourseStartBtn"));
    AppTheme::setRole(m_start, AppTheme::Role::PrimaryAction);
    connect(m_start, &QPushButton::clicked, this, &JosekiCourseDetailPane::requestStart);

    m_reset = new QPushButton(tr("このコースの進捗をリセット…"), this);
    m_reset->setObjectName(QStringLiteral("josekiCourseResetCourseBtn"));
    AppTheme::setRole(m_reset, AppTheme::Role::SecondaryAction);
    connect(m_reset, &QPushButton::clicked, this, &JosekiCourseDetailPane::resetProgressRequested);

    auto* buttons = new QHBoxLayout();
    buttons->addWidget(m_reset);
    buttons->addStretch();
    buttons->addWidget(m_start);
    layout->addLayout(buttons);
}

QWidget* JosekiCourseDetailPane::buildLessonsAndPreview()
{
    auto* splitter = new QSplitter(Qt::Vertical, this);
    splitter->setObjectName(QStringLiteral("josekiCourseDetailSplitter"));
    splitter->setChildrenCollapsible(false);

    m_lessonList = new QListWidget(splitter);
    m_lessonList->setObjectName(QStringLiteral("josekiCourseLessonList"));
    m_lessonList->setMinimumHeight(96);
    m_lessonList->setWordWrap(true);
    m_lessonList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_lessonList->setSpacing(2);
    connect(m_lessonList, &QListWidget::currentRowChanged, this, &JosekiCourseDetailPane::onLessonRowChanged);
    connect(m_lessonList, &QListWidget::itemDoubleClicked, this, &JosekiCourseDetailPane::requestStart);

    m_preview = new ScaledBoardPreviewWidget(splitter);
    m_preview->setObjectName(QStringLiteral("josekiCoursePreview"));
    m_preview->setMinimumSize(280, 220);
    m_preview->setRenderSquareSize(56);
    DialogFontScale::exclude(m_preview);
    connect(m_preview, &ScaledBoardPreviewWidget::doubleClicked, this, &JosekiCourseDetailPane::requestStart);

    splitter->addWidget(m_lessonList);
    splitter->addWidget(m_preview);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    splitter->setSizes({120, 320});
    return splitter;
}

void JosekiCourseDetailPane::showCourse(const JosekiCourse& course, const JosekiCourseLibrary::CourseState& state)
{
    const QString locale = JosekiCourseText::currentLocaleCode();
    m_lessons = course.lessons;
    m_title->setText(course.translate(course.titleKey, locale));

    QStringList meta{JosekiCourseTexts::category(course.category), JosekiCourseTexts::difficulty(course.difficulty),
                     tr("全 %1 レッスン").arg(course.lessons.size())};
    if (course.sourceKind == JosekiCourseSourceKind::Custom) {
        meta.prepend(JosekiCourseTexts::custom());
        if (!course.author.isEmpty()) meta.append(tr("制作: %1").arg(course.author));
    }
    m_meta->setText(meta.join(QStringLiteral("  ／  ")));
    m_summary->setText(course.translate(course.summaryKey, locale));

    {
        const QSignalBlocker blocker(m_lessonList);
        m_lessonList->clear();
        for (qsizetype i = 0; i < course.lessons.size(); ++i) {
            const JosekiLesson& lesson = course.lessons.at(i);
            const JosekiCourseLibrary::LessonState lessonState = state.lessons.value(i);
            QString status = JosekiCourseTexts::lessonStatus(lessonState);
            if (lessonState.due > 0) status += QStringLiteral("  ") + JosekiCourseTexts::due(lessonState.due);
            m_lessonList->addItem(QStringLiteral("%1 — %2\n  %3")
                                      .arg(course.translate(lesson.titleKey, locale), status,
                                           course.translate(lesson.goalKey, locale)));
        }
        if (m_lessonList->count() > 0) m_lessonList->setCurrentRow(0);
    }

    m_progress->setRange(0, qMax(1, state.review.positions));
    m_progress->setValue(state.review.mastered);
    m_progress->setFormat(tr("習得した局面 %1 / %2").arg(state.review.mastered).arg(state.review.positions));
    m_start->setEnabled(!course.lessons.isEmpty());
    m_reset->setEnabled(true);
    onLessonRowChanged(m_lessonList->currentRow());
}

void JosekiCourseDetailPane::clearCourse()
{
    m_lessons.clear();
    m_start->setEnabled(false);
    m_reset->setEnabled(false);
}

void JosekiCourseDetailPane::onLessonRowChanged(int row)
{
    if (row >= 0 && row < m_lessons.size()) showGoalPosition(m_lessons.at(row));
}

void JosekiCourseDetailPane::requestStart()
{
    if (m_lessons.isEmpty()) return;
    emit startRequested(m_lessons.at(qBound(0, m_lessonList->currentRow(), static_cast<int>(m_lessons.size()) - 1)).id);
}

void JosekiCourseDetailPane::showGoalPosition(const JosekiLesson& lesson)
{
    const Position start = Position::fromSfen(lesson.startSfen).value_or(Position::hirate());
    const QList<Position> positions = EngineMoveValidator::legalPositions(start, lesson.mainLine);
    std::optional<UsiMove> lastMove;
    Turn lastMover = Turn::Black;
    if (const qsizetype played = positions.size() - 1; played > 0) {
        lastMove = UsiMove::parse(lesson.mainLine.at(played - 1));
        lastMover = positions.at(played - 1).sideToMove();
    }
    m_preview->setFlipped(lesson.learnerSide == Turn::White);
    m_preview->setPosition(positions.last(), lastMove, lastMover);
}
