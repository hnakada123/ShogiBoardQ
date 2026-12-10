/// @file enginesettingschangesbar.cpp
/// @brief エンジン設定ダイアログの「未保存の変更」の帯の実装

#include "enginesettingschangesbar.h"

#include "apptheme.h"
#include "automationmeta.h"
#include "dialogutils.h"
#include "flowlayout.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace {

/// 帯に並べる札の数の上限（残りは「ほか N件」。全部は「変更した項目だけ表示」で見る）
constexpr int kMaxChips = 8;

constexpr char kOptionNameProperty[] = "optionName";

/// 表示が変わるときだけ文と表示を替える。変わったら true
bool showText(QLabel* label, const QString& text)
{
    bool changed = false;
    if (label->text() != text) {
        label->setText(text);
        changed = true;
    }
    if (label->isVisibleTo(label->parentWidget()) == text.isEmpty()) {
        label->setVisible(!text.isEmpty());
        changed = true;
    }
    return changed;
}

} // namespace

EngineSettingsChangesBar::EngineSettingsChangesBar(const QStringList& optionNames, QWidget* parent,
                                                   const QSet<QString>& forbiddenOptions)
    : QFrame(parent)
    , m_title(new QLabel(this))
    , m_danger(new QLabel(this))
    , m_caution(new QLabel(this))
    , m_onlyChanged(new QCheckBox(tr("変更した項目だけ表示"), this))
    , m_revertAll(new QPushButton(tr("すべて元に戻す"), this))
    , m_message(DialogUtils::wrappedLabel(QString(), this))
    , m_chipArea(new QWidget(this))
    , m_more(new QLabel(m_chipArea))
{
    setObjectName(QStringLiteral("engineSettingsChangesBar"));
    AppTheme::setRole(this, AppTheme::Role::ChangesBar);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 8, 12, 8);
    layout->setSpacing(6);

    // 1行目: 件数・注意と危険の件数（狭いときは件数の札を折り返す）と、右端の操作
    auto* header = new QHBoxLayout;
    header->setSpacing(8);
    auto* summary = new QWidget(this);
    auto* summaryFlow = new FlowLayout(summary, 0, 8, 4);
    summaryFlow->setCenterLines(true);
    m_title->setObjectName(QStringLiteral("changesTitle"));
    m_title->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_title, AppTheme::Role::AccentBoldText);
    m_danger->setObjectName(QStringLiteral("dangerCountPill"));
    m_danger->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_danger, AppTheme::Role::DangerPill);
    m_caution->setObjectName(QStringLiteral("cautionCountPill"));
    m_caution->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_caution, AppTheme::Role::CautionPill);
    m_onlyChanged->setObjectName(QStringLiteral("onlyChangedCheckBox"));
    m_revertAll->setObjectName(QStringLiteral("revertAllChangesButton"));
    m_revertAll->setAutoDefault(false);
    AppTheme::setRole(m_revertAll, AppTheme::Role::PanelToolPadded);
    summaryFlow->addWidget(m_title);
    summaryFlow->addWidget(m_danger);
    summaryFlow->addWidget(m_caution);
    header->addWidget(summary, 1, Qt::AlignVCenter);
    header->addWidget(m_onlyChanged, 0, Qt::AlignVCenter);
    header->addWidget(m_revertAll, 0, Qt::AlignVCenter);
    layout->addLayout(header);

    // 2行目: 案内の文
    m_message->setObjectName(QStringLiteral("changesMessage"));
    AppTheme::setRole(m_message, AppTheme::Role::AccentText);
    layout->addWidget(m_message);

    // 3行目: 変わった項目・注意のある項目の札（押すとその行へ移る）
    auto* chips = new FlowLayout(m_chipArea, 0, 6, 6);
    for (const QString& name : optionNames) {
        auto* chip = new QPushButton(m_chipArea);
        chip->setObjectName(name + QStringLiteral("_changeChip"));
        chip->setProperty(kOptionNameProperty, name);
        chip->setAccessibleName(tr("%1 の行へ移る").arg(name));
        chip->setAutoDefault(false);
        chip->setCursor(Qt::PointingHandCursor);
        AppTheme::setRole(chip, AppTheme::Role::ChangeChip);
        if (forbiddenOptions.contains(name)) {
            AutomationMeta::setAccess(chip, AutomationMeta::Access::Forbidden);
        }
        chip->setVisible(false);
        chips->addWidget(chip);
        m_chips.insert(name, chip);
        connect(chip, &QPushButton::clicked, this, &EngineSettingsChangesBar::onChipClicked);
    }
    m_more->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_more, AppTheme::Role::AccentText);
    m_more->setVisible(false);
    chips->addWidget(m_more);
    layout->addWidget(m_chipArea);

    connect(m_onlyChanged, &QCheckBox::toggled, this, &EngineSettingsChangesBar::onlyChangedToggled);
    connect(m_revertAll, &QPushButton::clicked, this, &EngineSettingsChangesBar::revertAllRequested);

    setVisible(false);
}

bool EngineSettingsChangesBar::setState(const State& state)
{
    bool changed = false;
    const bool hasChanges = !state.changes.isEmpty();

    changed |= showText(m_title, hasChanges ? tr("未保存の変更 %1件").arg(state.changes.size()) : QString());
    changed |= showText(m_danger, state.dangerCount > 0 ? tr("危険 %1").arg(state.dangerCount) : QString());
    changed |= showText(m_caution, state.cautionCount > 0 ? tr("注意 %1").arg(state.cautionCount) : QString());
    if (m_onlyChanged->isVisibleTo(this) != hasChanges) {
        m_onlyChanged->setVisible(hasChanges);
        m_revertAll->setVisible(hasChanges);
        changed = true;
    }
    if (m_message->text() != state.message) {
        DialogUtils::setWrappedText(m_message, state.message);
        changed = true;
    }

    // 札: 変わった項目（変更前 → 今）、続いて変わっていないが注意のある項目
    QHash<QString, QString> chipTexts;
    QStringList order;
    for (const Change& change : state.changes) {
        chipTexts.insert(change.optionName, tr("%1: %2 → %3").arg(change.optionName, change.from, change.to));
        order.append(change.optionName);
    }
    for (const QString& name : state.warnedOptions) {
        if (chipTexts.contains(name)) continue;
        chipTexts.insert(name, name);
        order.append(name);
    }
    const QStringList shown = order.mid(0, kMaxChips);
    for (auto it = m_chips.cbegin(); it != m_chips.cend(); ++it) {
        QPushButton* chip = it.value();
        const bool visible = shown.contains(it.key());
        if (visible && chip->text() != chipTexts.value(it.key())) {
            chip->setText(chipTexts.value(it.key()));
            changed = true;
        }
        if (chip->isVisibleTo(m_chipArea) != visible) {
            chip->setVisible(visible);
            changed = true;
        }
    }
    const qsizetype rest = order.size() - shown.size();
    changed |= showText(m_more, rest > 0 ? tr("ほか %1件").arg(rest) : QString());
    if (m_chipArea->isVisibleTo(this) == order.isEmpty()) {
        m_chipArea->setVisible(!order.isEmpty());
        changed = true;
    }

    const bool visible = hasChanges || !order.isEmpty() || state.dangerCount > 0 || state.cautionCount > 0;
    if (isVisibleTo(parentWidget()) != visible) {
        setVisible(visible);
        changed = true;
    }
    return changed;
}

bool EngineSettingsChangesBar::onlyChangedShown() const
{
    return m_onlyChanged->isChecked();
}

void EngineSettingsChangesBar::setOnlyChangedShown(bool shown)
{
    m_onlyChanged->setChecked(shown);
}

void EngineSettingsChangesBar::onChipClicked()
{
    if (const auto* chip = qobject_cast<QPushButton*>(sender())) {
        emit optionRequested(chip->property(kOptionNameProperty).toString());
    }
}
