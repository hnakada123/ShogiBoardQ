/// @file playersetupwidget.cpp
/// @brief 対局開始ダイアログの対局者1人の欄の実装

#include "playersetupwidget.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedWidget>

#include "apptheme.h"
#include "engineselector.h"
#include "enginestrengthpreset.h"
#include "josekisettings.h"
#include "strengthadvisor.h"

namespace {
/// ページ（名前の欄・エンジン設定ボタン）の番号
constexpr int kHumanPage = 0;
constexpr int kEnginePage = 1;

/// 余白のない1行のページ
QWidget* makePage(QWidget* parent, const QString& name, QWidget* content)
{
    auto* page = new QWidget(parent);
    page->setObjectName(name);
    auto* layout = new QHBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    if (content) {
        layout->addWidget(content);
        if (!qobject_cast<QLineEdit*>(content)) layout->addStretch();
    }
    return page;
}

/**
 * @brief 人間の名前の既定値（"You" の訳）を、どの表示言語で保存したものでも見分ける
 *
 * 既定の名前は今の表示言語の訳で出す。日本語の画面で保存した「あなた」を、ほかの言語の画面で出さない。
 * 一覧は翻訳ファイルの PlayerSetupWidget の "You" の訳（英語 You・日本語 あなた・中国語 您）と同じにする
 * （tst_i18n_workflows が翻訳ファイルと照らす）。
 */
bool isDefaultHumanName(const QString& name, const QString& translated)
{
    return name == translated || name == QLatin1String("You") || name == QStringLiteral("あなた")
        || name == QStringLiteral("您");
}
} // namespace

PlayerSetupWidget::PlayerSetupWidget(int side, const GameSettings::StartGame::Player& saved, QWidget* parent)
    : QWidget(parent)
    , m_saved(saved)
    , m_side(side)
    , m_kindCombo(new QComboBox(this))
    , m_humanName(new QLineEdit(this))
    , m_labelPages(new QStackedWidget(this))
    , m_inputPages(new QStackedWidget(this))
    , m_strengthCombo(new QComboBox(this))
{
    const QString n = QString::number(side);
    auto* grid = new QGridLayout(this);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(4);
    grid->setColumnStretch(1, 1);

    auto* typeLabel = new QLabel(tr("対局者"), this);
    typeLabel->setObjectName(QStringLiteral("labelPlayerType") + n);
    typeLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    m_kindCombo->setObjectName(QStringLiteral("comboBoxPlayer") + n);
    m_kindCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_kindCombo->setMinimumWidth(200);
    typeLabel->setBuddy(m_kindCombo);

    auto* nameLabel = new QLabel(tr("名前"), this);
    nameLabel->setObjectName(QStringLiteral("labelPlayer") + n);
    m_humanName->setObjectName(QStringLiteral("lineEditHumanName") + n);
    nameLabel->setBuddy(m_humanName);
    m_engineSettings = new QPushButton(tr("エンジン設定"), this);
    m_engineSettings->setObjectName(QStringLiteral("pushButtonEngineSettings") + n);
    AppTheme::setRole(m_engineSettings, AppTheme::Role::SecondaryAction);
    m_engineSettings->setAutoDefault(false);

    // エンジンなら、定跡ウィンドウで開いている定跡を使うか（エンジンに探索させずに定跡手を指す）と、その条件。
    // 「エンジン設定」と同じ行に置く（行を足すと対局開始ダイアログが縦に伸びる）
    m_useJoseki = new QCheckBox(tr("定跡を使う"), this);
    m_useJoseki->setObjectName(QStringLiteral("checkBoxUseJoseki") + n);
    m_josekiConditions = new QPushButton(tr("条件…"), this);
    m_josekiConditions->setObjectName(QStringLiteral("pushButtonJosekiConditions") + n);
    AppTheme::setRole(m_josekiConditions, AppTheme::Role::SecondaryAction);
    m_josekiConditions->setAutoDefault(false);
    connect(m_josekiConditions, &QPushButton::clicked, this, &PlayerSetupWidget::onJosekiConditionsClicked);
    auto* engineRow = new QWidget(this);
    auto* engineLayout = new QHBoxLayout(engineRow);
    engineLayout->setContentsMargins(0, 0, 0, 0);
    engineLayout->addWidget(m_engineSettings);
    engineLayout->addSpacing(12);
    engineLayout->addWidget(m_useJoseki);
    engineLayout->addWidget(m_josekiConditions);

    // 人間なら「名前」と入力欄、エンジンなら「エンジン設定」と定跡を出す（見出しの列は空ける）
    m_labelPages->setObjectName(QStringLiteral("stackedWidgetLabel") + n);
    m_labelPages->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_labelPages->addWidget(makePage(m_labelPages, QStringLiteral("pageLabelHuman") + n, nameLabel));
    m_labelPages->addWidget(makePage(m_labelPages, QStringLiteral("pageLabelEngine") + n, nullptr));
    m_inputPages->setObjectName(QStringLiteral("stackedWidgetPlayer") + n);
    m_inputPages->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_inputPages->addWidget(makePage(m_inputPages, QStringLiteral("pageHuman") + n, m_humanName));
    m_inputPages->addWidget(makePage(m_inputPages, QStringLiteral("pageEngine") + n, engineRow));

    grid->addWidget(typeLabel, 0, 0);
    grid->addWidget(m_kindCombo, 0, 1);
    grid->addWidget(m_labelPages, 1, 0);
    grid->addWidget(m_inputPages, 1, 1);

    addStrengthRow(grid);
    setJosekiBookName(QString());

    // コンボの先頭（内蔵の項目）を「人間」にする。エンジンは名前で保存し、以前の版の番号・パスも読む
    EngineSelector::Options options;
    options.keys = {saved.engineName.key(), saved.engineNumber.key(), saved.enginePath.key()};
    options.builtinLabel = tr("人間");
    m_selector = new EngineSelector({m_kindCombo, m_engineSettings, nullptr}, options, this);
    connect(m_selector, &EngineSelector::selectionChanged, this, &PlayerSetupWidget::updatePages);
    connect(m_selector, &EngineSelector::selectionChanged, this, &PlayerSetupWidget::kindChanged);
    connect(m_selector, &EngineSelector::selectionChanged, this, &PlayerSetupWidget::choiceChanged);
    connect(m_humanName, &QLineEdit::textChanged, this, &PlayerSetupWidget::choiceChanged);
    connect(m_selector, &EngineSelector::settingsRequested, this, &PlayerSetupWidget::engineSettingsRequested);
    load();
}

void PlayerSetupWidget::addStrengthRow(QGridLayout* grid)
{
    const QString n = QString::number(m_side);
    // 段級位プリセット（USI_LimitStrength + 段級位 USI_Strength に対応したエンジン選択時のみ表示）
    m_strengthLabel = new QLabel(tr("強さ"), this);
    m_strengthLabel->setObjectName(QStringLiteral("labelStrength") + n);
    m_strengthLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
    m_strengthCombo->setObjectName(QStringLiteral("comboBoxStrength") + n);
    m_strengthCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_strengthCombo->setToolTip(tr("この対局でのエンジンの強さ（段級位）を選びます。エンジンの保存設定は書き換えません。"));
    m_strengthLabel->setBuddy(m_strengthCombo);
    m_strengthAdvice = new QPushButton(this);
    m_strengthAdvice->setObjectName(QStringLiteral("pushButtonStrengthAdvice") + n);
    m_strengthAdvice->setAutoDefault(false);
    AppTheme::setRole(m_strengthAdvice, AppTheme::Role::LinkAction);
    connect(m_strengthAdvice, &QPushButton::clicked, this, &PlayerSetupWidget::applyStrengthAdvice);
    auto* strengthRow = new QHBoxLayout;
    strengthRow->setSpacing(6);
    strengthRow->addWidget(m_strengthCombo, 1);
    strengthRow->addWidget(m_strengthAdvice);
    grid->addWidget(m_strengthLabel, 2, 0);
    grid->addLayout(strengthRow, 2, 1);
    m_strengthLabel->hide();
    m_strengthCombo->hide();
    m_strengthAdvice->hide();
    // 先に作ったコンボを、Tab キーでは見た目の順（定跡の条件の後）に移るようにする
    setTabOrder(m_josekiConditions, m_strengthCombo);
    setTabOrder(m_strengthCombo, m_strengthAdvice);
    connect(m_strengthCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &PlayerSetupWidget::onStrengthComboChanged);
}

bool PlayerSetupWidget::isEngine() const
{
    return !m_selector->isBuiltinSelected() && m_selector->selected().has_value();
}

PlayerChoice PlayerSetupWidget::choice() const
{
    PlayerChoice choice;
    choice.humanName = m_humanName->text();
    if (const std::optional<EngineEntry> engine = m_selector->selected()) {
        choice.kind = PlayerChoice::Kind::Engine;
        choice.engine = *engine;
        choice.joseki = josekiOptions();
        // 定跡ウィンドウで定跡を開いていなければ使わない（チェックの保存は残す）
        choice.joseki.enabled = choice.joseki.enabled && m_useJoseki->isEnabled();
        if (!m_strengthCombo->isHidden()) {
            choice.strengthPreset = m_strengthCombo->currentData().toString();
        }
    }
    return choice;
}

JosekiPlayOptions PlayerSetupWidget::josekiOptions() const
{
    JosekiPlayOptions options = m_joseki;
    options.enabled = m_useJoseki->isChecked();
    return options;
}

void PlayerSetupWidget::setJosekiOptions(const JosekiPlayOptions& options)
{
    m_joseki = options.normalized();
    m_useJoseki->setChecked(m_joseki.enabled);
}

void PlayerSetupWidget::setJosekiBookName(const QString& name)
{
    const bool available = !name.isEmpty();
    m_useJoseki->setEnabled(available);
    m_useJoseki->setText(available ? tr("定跡を使う（%1）").arg(name) : tr("定跡を使う"));
    m_useJoseki->setToolTip(available
        ? tr("定跡ウィンドウで開いている定跡の手を、エンジンに探索させずに指します")
        : tr("定跡ウィンドウで定跡ファイルを開くと使えます"));
}

void PlayerSetupWidget::onJosekiConditionsClicked()
{
    emit josekiConditionsRequested(m_side);
}

void PlayerSetupWidget::setChoice(const PlayerChoice& choice)
{
    m_humanName->setText(choice.humanName);
    m_strengthPreset = choice.strengthPreset;
    if (choice.isEngine()) m_selector->select(choice.engine.name);
    else m_selector->selectBuiltin();
    refreshStrengthOptions();
    emit choiceChanged();
}

QString PlayerSetupWidget::savedHumanName(const GameSettings::StartGame::Player& saved)
{
    const QString defaultName = tr("You");
    const QString name = saved.humanName.valueOr(defaultName);
    return isDefaultHumanName(name, defaultName) ? defaultName : name;
}

QString PlayerSetupWidget::ownName()
{
    // 後手だけが人間なら後手の名前。両方とも人間なら手前に座る先手の名前にする
    namespace Saved = GameSettings::StartGame;
    return savedHumanName(!Saved::player1.isHuman() && Saved::player2.isHuman() ? Saved::player2 : Saved::player1);
}

void PlayerSetupWidget::load()
{
    m_humanName->setText(savedHumanName(m_saved));
    m_strengthPreset = m_saved.strengthPreset();
    const RegisteredEngines& engines = m_selector->engines();
    // 保存したエンジンが削除されていれば人間に戻す
    const int index = m_saved.isHuman() ? -1
        : EngineSelectionSettings::restorePlayerEngine(m_saved.engineName(), m_saved.engineNumber.key(),
                                                  m_saved.enginePath.key(), engines);
    if (index >= 0) m_selector->select(engines.entries().at(index).name);
    else m_selector->selectBuiltin();
    setJosekiOptions(JosekiSettings::playOptions(m_side)());
    updatePages();
}

void PlayerSetupWidget::save() const
{
    const bool human = !isEngine();
    m_saved.isHuman.set(human);
    m_saved.isEngine.set(!human);
    // 既定の名前は保存しない（表示言語を替えたら、その言語の既定の名前にする）
    if (isDefaultHumanName(m_humanName->text(), tr("You"))) m_saved.humanName.remove();
    else m_saved.humanName.set(m_humanName->text());
    if (!human) m_selector->saveSelection();
    if (m_strengthPreset.isEmpty()) m_saved.strengthPreset.remove();
    else m_saved.strengthPreset.set(m_strengthPreset);
    JosekiSettings::playOptions(m_side).set(josekiOptions());
}

void PlayerSetupWidget::reset(bool engine)
{
    m_humanName->setText(tr("You"));
    m_strengthPreset.clear();
    if (engine && m_selector->hasEngines()) m_selector->select(m_selector->engines().entries().first().name);
    else m_selector->selectBuiltin();
    setJosekiOptions(JosekiPlayOptions{});
    refreshStrengthOptions();
}

void PlayerSetupWidget::refreshStrengthOptions()
{
    const QSignalBlocker blocker(m_strengthCombo);
    m_strengthCombo->clear();
    m_strengthAdvice->hide();
    if (!isEngine()) {
        m_strengthLabel->hide();
        m_strengthCombo->hide();
        return;
    }

    const std::optional<EngineEntry> engine = m_selector->selected();
    const EngineStrengthPreset::Capability cap =
        engine ? EngineStrengthPreset::inspectEngine(engine->name) : EngineStrengthPreset::Capability{};
    if (!cap.supported) {
        m_strengthLabel->hide();
        m_strengthCombo->hide();
        return;
    }

    const QList<EngineStrengthPreset::Item> items = EngineStrengthPreset::items(cap);
    for (const EngineStrengthPreset::Item& item : items) {
        m_strengthCombo->addItem(item.label, item.id);
    }
    const int idx = m_strengthCombo->findData(m_strengthPreset);
    m_strengthCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    m_strengthPreset = m_strengthCombo->currentData().toString();
    m_strengthLabel->show();
    m_strengthCombo->show();
    updateStrengthAdvice();
}

void PlayerSetupWidget::updateStrengthAdvice()
{
    const std::optional<EngineEntry> engine = m_selector->selected();
    const std::optional<StrengthAdvisor::Advice> advice =
        engine ? StrengthAdvisor::advice(EngineStrengthPreset::inspectEngine(engine->name)) : std::nullopt;
    // 初めての強さは、まだ強さを選んでいないときだけ勧める
    const bool wanted = advice && advice->preset != m_strengthPreset
        && (advice->reason != StrengthAdvisor::Advice::Reason::FirstGame || m_strengthPreset.isEmpty());
    m_strengthAdvice->setVisible(wanted);
    if (!wanted) return;

    const auto label = [&engine](const QString& preset) {
        return EngineStrengthPreset::shortLabelForEngine(preset, engine->name);
    };
    m_strengthAdvice->setText(tr("おすすめ: %1").arg(label(advice->preset)));
    m_strengthAdvice->setProperty("preset", advice->preset);
    switch (advice->reason) {
    case StrengthAdvisor::Advice::Reason::FirstGame:
        m_strengthAdvice->setToolTip(tr("はじめての対局に勧める強さです。押すと選びます。"));
        break;
    case StrengthAdvisor::Advice::Reason::Winning:
        m_strengthAdvice->setToolTip(
            tr("%1に%2局続けて勝っています。押すと選びます。").arg(label(advice->playedPreset)).arg(advice->streak));
        break;
    case StrengthAdvisor::Advice::Reason::Losing:
        m_strengthAdvice->setToolTip(
            tr("%1に%2局続けて負けています。押すと選びます。").arg(label(advice->playedPreset)).arg(advice->streak));
        break;
    }
}

void PlayerSetupWidget::applyStrengthAdvice()
{
    m_strengthCombo->setCurrentIndex(m_strengthCombo->findData(m_strengthAdvice->property("preset")));
}

void PlayerSetupWidget::onStrengthComboChanged()
{
    if (!m_strengthCombo->isHidden()) {
        m_strengthPreset = m_strengthCombo->currentData().toString();
        updateStrengthAdvice();
    }
    emit choiceChanged();
}

void PlayerSetupWidget::updatePages()
{
    const int page = isEngine() ? kEnginePage : kHumanPage;
    m_labelPages->setCurrentIndex(page);
    m_inputPages->setCurrentIndex(page);
    refreshStrengthOptions();
}
