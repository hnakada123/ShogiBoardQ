/// @file josekistudytopbar.cpp
/// @brief 定跡学習の画面の上段の帯の実装

#include "josekistudytopbar.h"

#include "apptheme.h"
#include "josekicoursetypes.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>

JosekiStudyTopBar::JosekiStudyTopBar(int replyMode, QWidget* parent)
    : QWidget(parent)
    , m_courseLabel(new QLabel(this))
    , m_lessonCombo(new QComboBox(this))
    , m_guidedBtn(new QPushButton(tr("解説モード"), this))
    , m_drillBtn(new QPushButton(tr("ドリルモード"), this))
    , m_replyModeCombo(new QComboBox(this))
{
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);

    m_courseLabel->setTextFormat(Qt::PlainText);
    QFont bold = m_courseLabel->font();
    bold.setBold(true);
    m_courseLabel->setFont(bold);

    m_lessonCombo->setObjectName(QStringLiteral("josekiStudyLessonCombo"));
    m_lessonCombo->setAccessibleName(tr("レッスン選択"));

    m_guidedBtn->setObjectName(QStringLiteral("josekiStudyGuidedBtn"));
    m_guidedBtn->setCheckable(true);
    m_guidedBtn->setChecked(true);
    AppTheme::setRole(m_guidedBtn, AppTheme::Role::PanelToolPadded);

    m_drillBtn->setObjectName(QStringLiteral("josekiStudyDrillBtn"));
    m_drillBtn->setCheckable(true);
    AppTheme::setRole(m_drillBtn, AppTheme::Role::PanelToolPadded);

    m_replyModeCombo->setObjectName(QStringLiteral("josekiStudyReplyModeCombo"));
    m_replyModeCombo->setAccessibleName(tr("相手の応手"));
    m_replyModeCombo->addItems({tr("応手: 本筋"), tr("応手: ランダム"), tr("応手: 未習得優先")});
    m_replyModeCombo->setCurrentIndex(replyMode);

    row->addWidget(m_courseLabel);
    row->addWidget(m_lessonCombo, 1);
    row->addWidget(m_guidedBtn);
    row->addWidget(m_drillBtn);
    row->addWidget(m_replyModeCombo);

    connect(m_lessonCombo, &QComboBox::currentIndexChanged, this, &JosekiStudyTopBar::lessonSelected);
    connect(m_guidedBtn, &QPushButton::clicked, this, &JosekiStudyTopBar::guidedModeRequested);
    connect(m_drillBtn, &QPushButton::clicked, this, &JosekiStudyTopBar::drillModeRequested);
    connect(m_replyModeCombo, &QComboBox::currentIndexChanged, this, &JosekiStudyTopBar::replyModeSelected);
}

void JosekiStudyTopBar::setCourseTitle(const QString& title)
{
    m_courseLabel->setText(title);
}

void JosekiStudyTopBar::setLessons(const JosekiCourse& course, const QString& localeCode)
{
    const QSignalBlocker blocker(m_lessonCombo);
    m_lessonCombo->clear();
    for (const JosekiLesson& lesson : course.lessons) {
        m_lessonCombo->addItem(course.translate(lesson.titleKey, localeCode), lesson.id);
    }
    m_lessonCombo->setEnabled(true);
}

void JosekiStudyTopBar::setOnlyLesson(const QString& title, const QString& lessonId)
{
    const QSignalBlocker blocker(m_lessonCombo);
    m_lessonCombo->clear();
    m_lessonCombo->addItem(title, lessonId);
    m_lessonCombo->setEnabled(false);
}

void JosekiStudyTopBar::setReviewLesson(const QString& courseTitle, const QString& lessonTitle)
{
    setOnlyLesson(tr("%1 ／ %2", "コースとレッスン").arg(courseTitle, lessonTitle), {});
}

void JosekiStudyTopBar::setCurrentLesson(int index)
{
    const QSignalBlocker blocker(m_lessonCombo);
    m_lessonCombo->setCurrentIndex(index);
}

QString JosekiStudyTopBar::lessonTitle(int index) const
{
    return m_lessonCombo->itemText(index);
}

void JosekiStudyTopBar::showMode(bool guided, bool reviewing)
{
    m_guidedBtn->setChecked(guided);
    m_drillBtn->setChecked(!guided);
    m_guidedBtn->setVisible(!reviewing);
    m_drillBtn->setVisible(!reviewing);
    m_replyModeCombo->setVisible(!guided && !reviewing);
}

int JosekiStudyTopBar::replyMode() const
{
    return m_replyModeCombo->currentIndex();
}

bool JosekiStudyTopBar::setReplyMode(int mode)
{
    if (mode < 0 || mode >= m_replyModeCombo->count()) return false;
    const QSignalBlocker blocker(m_replyModeCombo);
    m_replyModeCombo->setCurrentIndex(mode);
    return true;
}
