/// @file timecontroleditor.cpp
/// @brief 片方の対局者の持ち時間・秒読み・加算の入力欄の実装

#include "timecontroleditor.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>

namespace {
constexpr qint64 kSecondMs = 1000;
constexpr qint64 kMinuteMs = 60 * kSecondMs;
constexpr qint64 kHourMs = 60 * kMinuteMs;

QSpinBox* makeSpinBox(QWidget* parent, const QString& name, int maximum, const QString& suffix,
                      const QString& accessibleName)
{
    auto* box = new QSpinBox(parent);
    box->setObjectName(name);
    box->setMinimumWidth(60);
    box->setMaximum(maximum);
    box->setSuffix(suffix);
    box->setAccessibleName(accessibleName);
    return box;
}
} // namespace

TimeControlEditor::TimeControlEditor(int side, QWidget* parent)
    : QWidget(parent)
{
    const QString n = QString::number(side);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(6);

    m_hours = makeSpinBox(this, QStringLiteral("basicTimeHour") + n, 99, tr(" 時間"), tr("持ち時間（時間）"));
    m_minutes = makeSpinBox(this, QStringLiteral("basicTimeMinutes") + n, 59, tr(" 分"), tr("持ち時間（分）"));
    m_byoyomi = makeSpinBox(this, QStringLiteral("byoyomiSec") + n, 3600, tr(" 秒"), tr("秒読み"));
    m_increment = makeSpinBox(this, QStringLiteral("addEachMoveSec") + n, 3600, tr(" 秒"), tr("1手ごとの加算"));
    // 秒数の前に方式の名前を出す（方式は両者で同じだが、行ごとに読めるようにする）
    m_byoyomiLabel = new QLabel(tr("秒読み"), this);
    m_byoyomiLabel->setObjectName(QStringLiteral("byoyomiLabel") + n);
    m_byoyomiLabel->setBuddy(m_byoyomi);
    m_incrementLabel = new QLabel(tr("加算"), this);
    m_incrementLabel->setObjectName(QStringLiteral("incrementLabel") + n);
    m_incrementLabel->setBuddy(m_increment);

    row->addWidget(m_hours);
    row->addWidget(m_minutes);
    row->addSpacing(12);
    row->addWidget(m_byoyomiLabel);
    row->addWidget(m_byoyomi);
    row->addWidget(m_incrementLabel);
    row->addWidget(m_increment);
    row->addStretch(1);
    setMethod(Method::None);

    connect(m_hours, &QSpinBox::valueChanged, this, &TimeControlEditor::valueChanged);
    connect(m_minutes, &QSpinBox::valueChanged, this, &TimeControlEditor::valueChanged);
    connect(m_byoyomi, &QSpinBox::valueChanged, this, &TimeControlEditor::onByoyomiChanged);
    connect(m_increment, &QSpinBox::valueChanged, this, &TimeControlEditor::onIncrementChanged);
}

TimeControlSide TimeControlEditor::value() const
{
    TimeControlSide time;
    time.mainMs = m_hours->value() * kHourMs + m_minutes->value() * kMinuteMs;
    time.byoyomiMs = m_byoyomi->value() * kSecondMs;
    time.incrementMs = m_increment->value() * kSecondMs;
    return time;
}

void TimeControlEditor::setValue(const TimeControlSide& time)
{
    m_hours->setValue(static_cast<int>(time.mainMs / kHourMs));
    m_minutes->setValue(static_cast<int>(time.mainMs % kHourMs / kMinuteMs));
    m_byoyomi->setValue(static_cast<int>(time.byoyomiMs / kSecondMs));
    m_increment->setValue(static_cast<int>(time.incrementMs / kSecondMs));
}

TimeControlEditor::Method TimeControlEditor::methodOf(const TimeControlSide& time)
{
    if (time.byoyomiMs > 0) return Method::Byoyomi;
    if (time.incrementMs > 0) return Method::Increment;
    return Method::None;
}

void TimeControlEditor::setMethod(TimeControlEditor::Method method)
{
    m_method = method;
    const bool byoyomi = method == Method::Byoyomi;
    const bool increment = method == Method::Increment;
    // 方式を先に替えてから0にする（0は値を入れた知らせにならない）
    if (!byoyomi) m_byoyomi->setValue(0);
    if (!increment) m_increment->setValue(0);
    m_byoyomiLabel->setVisible(byoyomi);
    m_byoyomi->setVisible(byoyomi);
    m_incrementLabel->setVisible(increment);
    m_increment->setVisible(increment);
}

void TimeControlEditor::onByoyomiChanged(int value)
{
    emit valueChanged();
    if (value > 0 && m_method != Method::Byoyomi) emit byoyomiEntered();
}

void TimeControlEditor::onIncrementChanged(int value)
{
    emit valueChanged();
    if (value > 0 && m_method != Method::Increment) emit incrementEntered();
}
