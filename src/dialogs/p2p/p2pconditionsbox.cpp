/// @file p2pconditionsbox.cpp
/// @brief 「招待」タブの「あなたと対局の条件」の枠の実装

#include "p2pconditionsbox.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "apptheme.h"
#include "changeenginesettingsdialog.h"
#include "dialogutils.h"
#include "engineselector.h"
#include "networksettings.h"
#include "p2pdisplayname.h"

P2pConditionsBox::P2pConditionsBox(int player, QWidget* parent)
    : QGroupBox(tr("あなたと対局の条件"), parent)
    , m_player(player)
    , m_engineNameKey(NetworkSettings::p2pEngineNameKey(player))
{
    // 名乗る名前と条件は、招待を作るときも、招待を受けるときも使う
    auto* layout = new QVBoxLayout(this);
    const auto captioned = [this](QHBoxLayout* row, const QString& caption, QWidget* field, int stretch = 0) {
        auto* label = new QLabel(caption, this);
        label->setBuddy(field);
        row->addWidget(label);
        row->addWidget(field, stretch);
    };

    auto* nameRow = new QHBoxLayout;
    m_displayName = new QLineEdit(this);
    m_displayName->setObjectName(QStringLiteral("p2pDisplayName"));
    m_displayName->setPlaceholderText(tr("32文字まで（英数字・かな・漢字など）"));
    captioned(nameRow, tr("表示名"), m_displayName, 2);
    // 自分の手を人間が指すか、登録エンジンが指すか（コンボの先頭が「人間」。対局開始ダイアログの対局者の欄と同じ）
    nameRow->addSpacing(8);
    m_playerKind = new QComboBox(this);
    m_playerKind->setObjectName(QStringLiteral("p2pPlayerKind"));
    captioned(nameRow, tr("対局者"), m_playerKind, 3);
    m_engineSettings = new QPushButton(tr("エンジン設定"), this);
    m_engineSettings->setObjectName(QStringLiteral("p2pEngineSettings"));
    AppTheme::setRole(m_engineSettings, AppTheme::Role::SecondaryAction);
    m_engineSettings->setAutoDefault(false);
    nameRow->addWidget(m_engineSettings);
    layout->addLayout(nameRow);

    auto* timeRow = new QHBoxLayout;
    m_mainMinutes = new QSpinBox(this);
    m_mainMinutes->setObjectName(QStringLiteral("p2pMainMinutes"));
    m_mainMinutes->setRange(0, 1440);
    m_mainMinutes->setSuffix(tr(" 分"));
    captioned(timeRow, tr("持ち時間"), m_mainMinutes);
    timeRow->addSpacing(8);
    m_byoyomi = new QSpinBox(this);
    m_byoyomi->setObjectName(QStringLiteral("p2pByoyomi"));
    m_byoyomi->setRange(0, 600);
    m_byoyomi->setSuffix(tr(" 秒"));
    captioned(timeRow, tr("秒読み"), m_byoyomi);
    timeRow->addSpacing(8);
    m_side = new QComboBox(this);
    m_side->setObjectName(QStringLiteral("p2pSide"));
    m_side->addItem(tr("指定なし（双方の乱数で決める）"), 0);
    m_side->addItem(tr("先手希望"), 1);
    m_side->addItem(tr("後手希望"), 2);
    captioned(timeRow, tr("先後"), m_side, 1);
    layout->addLayout(timeRow);

    layout->addWidget(DialogUtils::wrappedLabel(
        tr("エンジンを選ぶと、あなたの手はエンジンが指し、そのことが相手に伝わり、対局記録（証跡）にも残ります。"), this));
    EngineSelector::Options engineOptions;
    engineOptions.keys = {m_engineNameKey.constData(), nullptr, nullptr};
    engineOptions.builtinLabel = tr("人間");
    m_engineSelector = new EngineSelector({m_playerKind, m_engineSettings, nullptr}, engineOptions, this);
    connect(m_engineSelector, &EngineSelector::settingsRequested, this, &P2pConditionsBox::onEngineSettingsRequested);
}

P2pGameCoordinator::Conditions P2pConditionsBox::conditions() const
{
    P2pGameCoordinator::Conditions c;
    c.displayName = m_displayName->text();
    c.terms = P2p::TimeControlTerms{static_cast<quint64>(m_mainMinutes->value()) * 60'000,
                                    static_cast<quint64>(m_byoyomi->value()) * 1000};
    c.side = static_cast<P2p::SidePreference>(m_side->currentData().toInt());
    if (const std::optional<EngineEntry> engine = m_engineSelector->selected()) {
        c.player.kind = P2p::PlayerKind::Engine;
        c.player.enginePath = engine->path;
        c.player.engineName = engine->name;
    }
    return c;
}

bool P2pConditionsBox::hasValidDisplayName() const
{
    return P2p::DisplayName::isValid(m_displayName->text());
}

bool P2pConditionsBox::checkDisplayName()
{
    if (hasValidDisplayName()) return true;
    QString text;
    if (!m_displayName->text().isEmpty()) {
        text = tr("表示名は1〜32文字で、前後に空白を置かず、英数字・記号・かな・漢字・全角英数だけを使ってください。");
    } else if (m_player > 1) {
        // 表示名はプレイヤーごとに覚えるので、2人目からは1人目の名前が入っていない
        text = tr("「招待」タブの「表示名」に、相手に見える名前を入れてください。"
                  "表示名は%1人目用に別に保存するので、1人目の表示名は入っていません。")
                   .arg(m_player);
    } else {
        text = tr("「招待」タブの「表示名」に、相手に見える名前を入れてください。");
    }
    DialogUtils::warning(this, tr("表示名"), text);
    m_displayName->setFocus();
    return false;
}

void P2pConditionsBox::loadSettings()
{
    m_displayName->setText(NetworkSettings::p2pDisplayName(m_player)());
    m_mainMinutes->setValue(NetworkSettings::p2pMainTimeSeconds() / 60);
    m_byoyomi->setValue(NetworkSettings::p2pByoyomiSeconds());
    m_side->setCurrentIndex(m_side->findData(NetworkSettings::p2pSidePreference()));
    // 既定は人間。保存したエンジンが削除されていれば人間に戻す（別のエンジンに替えない）
    const std::optional<QString> savedEngine =
        EngineSelectionSettings::savedSelectionName({m_engineNameKey.constData(), nullptr, nullptr});
    if (NetworkSettings::p2pPlayAsEngine(m_player)() && savedEngine
        && m_engineSelector->engines().indexOfName(*savedEngine) >= 0) {
        m_engineSelector->select(*savedEngine);
    } else {
        m_engineSelector->selectBuiltin();
    }
}

void P2pConditionsBox::saveSettings()
{
    if (hasValidDisplayName()) NetworkSettings::p2pDisplayName(m_player).set(m_displayName->text());
    NetworkSettings::p2pMainTimeSeconds.set(m_mainMinutes->value() * 60);
    NetworkSettings::p2pByoyomiSeconds.set(m_byoyomi->value());
    NetworkSettings::p2pSidePreference.set(m_side->currentData().toInt());
    // 人間を選んでいる間は、前に選んだエンジンを残す
    const bool engine = m_engineSelector->selected().has_value();
    NetworkSettings::p2pPlayAsEngine(m_player).set(engine);
    if (engine) m_engineSelector->saveSelection();
}

void P2pConditionsBox::reloadEngines()
{
    const std::optional<EngineEntry> before = m_engineSelector->selected();
    m_engineSelector->reload();
    const std::optional<EngineEntry> after = m_engineSelector->selected();
    // 読み直しは、選んでいたエンジンが無くなると先頭の登録エンジンを選ぶ。相手に伝える対局者を黙って替えない
    if (!before || !after || before->name != after->name) m_engineSelector->selectBuiltin();
}

void P2pConditionsBox::setPlayerSelectable(bool selectable)
{
    m_engineSelector->setEnabled(selectable);
}

void P2pConditionsBox::onEngineSettingsRequested(const EngineEntry& engine)
{
    ChangeEngineSettingsDialog::showFor(engine, this);
}
