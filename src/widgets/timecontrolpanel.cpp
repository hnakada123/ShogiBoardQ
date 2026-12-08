/// @file timecontrolpanel.cpp
/// @brief 対局開始ダイアログの「持ち時間」の欄の実装

#include "timecontrolpanel.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "apptheme.h"
#include "dialogutils.h"
#include "flowlayout.h"

namespace {
constexpr qint64 kSecondMs = 1000;
constexpr qint64 kMinuteMs = 60 * kSecondMs;
constexpr qint64 kHourMs = 60 * kMinuteMs;

/// よく使う設定1つ（時間切れ負けも入れる）
struct Preset {
    const char* label;
    int minutes;
    TimeControlEditor::Method method;
    int seconds;
};

constexpr Preset kPresets[] = {
    {QT_TRANSLATE_NOOP("TimeControlPanel", "10分切れ負け"), 10, TimeControlEditor::Method::None, 0},
    {QT_TRANSLATE_NOOP("TimeControlPanel", "10分＋秒読み30秒"), 10, TimeControlEditor::Method::Byoyomi, 30},
    {QT_TRANSLATE_NOOP("TimeControlPanel", "30分＋秒読み60秒"), 30, TimeControlEditor::Method::Byoyomi, 60},
    {QT_TRANSLATE_NOOP("TimeControlPanel", "1手30秒"), 0, TimeControlEditor::Method::Byoyomi, 30},
    {QT_TRANSLATE_NOOP("TimeControlPanel", "5分＋加算5秒"), 5, TimeControlEditor::Method::Increment, 5},
};

TimeControlSide presetTime(const Preset& preset)
{
    TimeControlSide time;
    time.mainMs = preset.minutes * kMinuteMs;
    if (preset.method == TimeControlEditor::Method::Byoyomi) time.byoyomiMs = preset.seconds * kSecondMs;
    if (preset.method == TimeControlEditor::Method::Increment) time.incrementMs = preset.seconds * kSecondMs;
    return time;
}
} // namespace

TimeControlPanel::TimeControlPanel(QWidget* parent)
    : QWidget(parent)
    , m_separate(new QCheckBox(tr("後手／上手に別の時間を設定"), this))
    , m_loseOnTimeout(new QCheckBox(tr("時間切れを負けにする"), this))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);

    // 見出しと「後手に別の時間」
    auto* header = new QHBoxLayout;
    header->setSpacing(12);
    auto* heading = DialogUtils::headingLabel(tr("持ち時間"), this);
    heading->setObjectName(QStringLiteral("labelTimeHeading"));
    m_separate->setObjectName(QStringLiteral("checkBoxSeparateSecondPlayerTime"));
    m_separate->setToolTip(tr("チェックを外すと、両者に同じ時間を使います。"));
    header->addWidget(heading);
    header->addStretch(1);
    header->addWidget(m_separate);
    layout->addLayout(header);

    createPresets();
    createMethodButtons();

    // 両者（または先手と後手）の行
    auto* rows = new QGridLayout;
    rows->setHorizontalSpacing(12);
    rows->setVerticalSpacing(8);
    rows->setColumnStretch(1, 1);
    for (std::size_t i = 0; i < m_editors.size(); ++i) {
        const int row = static_cast<int>(i);
        auto* editor = new TimeControlEditor(row + 1, this);
        auto* label = new QLabel(this);
        label->setObjectName(QStringLiteral("timeRowLabel%1").arg(row + 1));
        label->setTextFormat(Qt::PlainText);
        rows->addWidget(label, row, 0);
        rows->addWidget(editor, row, 1);
        connect(editor, &TimeControlEditor::valueChanged, this, &TimeControlPanel::changed);
        connect(editor, &TimeControlEditor::byoyomiEntered, this, &TimeControlPanel::selectByoyomi);
        connect(editor, &TimeControlEditor::incrementEntered, this, &TimeControlPanel::selectIncrement);
        m_editors[i] = editor;
        m_rowLabels[i] = label;
    }
    m_rowLabels[1]->setText(tr("後手／上手"));
    layout->addLayout(rows);

    m_loseOnTimeout->setObjectName(QStringLiteral("checkBoxLoseOnTimeOut"));
    layout->addWidget(m_loseOnTimeout);
    layout->addStretch(1);

    connect(m_separate, &QCheckBox::toggled, this, &TimeControlPanel::onSeparateToggled);
    onSeparateToggled(m_separate->isChecked());
    applyMethod(Method::None);
}

void TimeControlPanel::createPresets()
{
    // 押すと時間・方式・時間切れ負けをまとめて入れる（両者に同じ時間）
    auto* area = new QWidget(this);
    area->setObjectName(QStringLiteral("timePresets"));
    auto* flow = new FlowLayout(area, 0, 6, 6);
    flow->setCenterLines(true);
    auto* label = new QLabel(tr("よく使う設定"), area);
    label->setObjectName(QStringLiteral("labelTimePresets"));
    AppTheme::setRole(label, AppTheme::Role::MutedText);
    flow->addWidget(label);
    m_presets = new QButtonGroup(this);
    m_presets->setExclusive(false);
    int id = 0;
    for (const Preset& preset : kPresets) {
        auto* chip = new QPushButton(tr(preset.label), area);
        chip->setObjectName(QStringLiteral("timePreset%1").arg(id));
        chip->setAutoDefault(false);
        chip->setCursor(Qt::PointingHandCursor);
        chip->setToolTip(tr("両者の時間を「%1」にします").arg(chip->text()));
        AppTheme::setRole(chip, AppTheme::Role::ChoiceChip);
        m_presets->addButton(chip, id++);
        flow->addWidget(chip);
    }
    connect(m_presets, &QButtonGroup::idClicked, this, &TimeControlPanel::onPresetClicked);
    layout()->addWidget(area);
}

void TimeControlPanel::createMethodButtons()
{
    // 持ち時間の後の方式は両者で同じなので、並べたボタンから1つ選ぶ（秒読みと加算は同時に使えない）
    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    auto* label = new QLabel(tr("持ち時間の後"), this);
    label->setObjectName(QStringLiteral("labelTimeMethod"));
    row->addWidget(label);
    row->addSpacing(8);
    m_methods = new QButtonGroup(this);
    m_methods->setExclusive(true);
    const struct {
        Method method;
        const char* name;
        QString text;
        QString toolTip;
    } methods[] = {
        {Method::None, "timeMethodNone", tr("なし"), tr("持ち時間を使い切ったら時間切れです")},
        {Method::Byoyomi, "timeMethodByoyomi", tr("秒読み"),
         tr("持ち時間を使い切った後、1手ごとに決まった秒数で指します")},
        {Method::Increment, "timeMethodIncrement", tr("1手ごとの加算"),
         tr("手番が来るたびに、決まった秒数を持ち時間に足します")},
    };
    for (const auto& entry : methods) {
        auto* button = new QPushButton(entry.text, this);
        button->setObjectName(QLatin1String(entry.name));
        button->setCheckable(true);
        button->setAutoDefault(false);
        button->setToolTip(entry.toolTip);
        AppTheme::setRole(button, AppTheme::Role::SegmentButton);
        m_methods->addButton(button, static_cast<int>(entry.method));
        row->addWidget(button);
    }
    label->setBuddy(m_methods->button(static_cast<int>(Method::None)));
    row->addStretch(1);
    connect(m_methods, &QButtonGroup::idClicked, this, &TimeControlPanel::onMethodClicked);
    static_cast<QVBoxLayout*>(layout())->addLayout(row);
}

TimeControlSide TimeControlPanel::value(int index) const
{
    return m_editors.at(isSeparate() ? static_cast<std::size_t>(index) : 0)->value();
}

TimeControlSide TimeControlPanel::rowValue(int index) const
{
    return m_editors.at(static_cast<std::size_t>(index))->value();
}

void TimeControlPanel::setValues(const TimeControlSide& first, const TimeControlSide& second)
{
    m_editors[0]->setValue(first);
    m_editors[1]->setValue(second);
    // 隠れている後手の行の値では方式を決めない（両者に先手の行の時間を使う）
    Method method = TimeControlEditor::methodOf(first);
    if (method == Method::None && isSeparate()) method = TimeControlEditor::methodOf(second);
    applyMethod(method);
}

void TimeControlPanel::swapSides()
{
    if (!isSeparate()) return;
    const TimeControlSide first = m_editors[0]->value();
    m_editors[0]->setValue(m_editors[1]->value());
    m_editors[1]->setValue(first);
}

bool TimeControlPanel::isSeparate() const
{
    return m_separate->isChecked();
}

QString TimeControlPanel::describe(const TimeControlSide& time)
{
    const int hours = static_cast<int>(time.mainMs / kHourMs);
    const int minutes = static_cast<int>(time.mainMs % kHourMs / kMinuteMs);
    QString main;
    if (hours > 0 && minutes > 0) main = tr("%1時間%2分").arg(hours).arg(minutes);
    else if (hours > 0) main = tr("%1時間").arg(hours);
    else if (minutes > 0) main = tr("%1分").arg(minutes);

    QString extra;
    if (time.byoyomiMs > 0) extra = tr("秒読み%1秒").arg(time.byoyomiMs / kSecondMs);
    else if (time.incrementMs > 0) extra = tr("加算%1秒").arg(time.incrementMs / kSecondMs);

    if (main.isEmpty() && extra.isEmpty()) return tr("時間無制限");
    if (main.isEmpty()) return extra;
    if (extra.isEmpty()) return main;
    return tr("%1＋%2").arg(main, extra);
}

void TimeControlPanel::onMethodClicked(int id)
{
    applyMethod(static_cast<Method>(id));
}

void TimeControlPanel::onPresetClicked(int id)
{
    const Preset& preset = kPresets[id];
    m_separate->setChecked(false);
    m_loseOnTimeout->setChecked(true);
    applyMethod(preset.method);
    m_editors[0]->setValue(presetTime(preset));
}

void TimeControlPanel::onSeparateToggled(bool separate)
{
    // 別の時間がなければ「両者」の1行だけにする（隠した後手の行の値は残し、保存する）
    m_rowLabels[0]->setText(separate ? tr("先手／下手") : tr("両者"));
    m_rowLabels[1]->setVisible(separate);
    m_editors[1]->setVisible(separate);
    emit changed();
}

void TimeControlPanel::selectByoyomi()
{
    applyMethod(Method::Byoyomi);
}

void TimeControlPanel::selectIncrement()
{
    applyMethod(Method::Increment);
}

void TimeControlPanel::applyMethod(TimeControlPanel::Method method)
{
    m_method = method;
    if (QAbstractButton* button = m_methods->button(static_cast<int>(method))) button->setChecked(true);
    for (TimeControlEditor* editor : m_editors) editor->setMethod(method);
    emit changed();
}
