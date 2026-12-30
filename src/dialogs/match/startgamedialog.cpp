/// @file startgamedialog.cpp
/// @brief 対局開始ダイアログクラスの実装

#include "startgamedialog.h"
#include "themeicons.h"
#include "apppaths.h"
#include "automationmeta.h"
#include "builtinengines.h"
#include "dialogutils.h"
#include "dialogfontscale.h"
#include "enginestrengthpreset.h"
#include "ui_startgamedialog.h"
#include "changeenginesettingsdialog.h"
#include "gamesettings.h"
#include "apptheme.h"
#include "josekiplayoptionsdialog.h"
#include "matchautosave.h"
#include "playersetupwidget.h"
#include "timecontrolpanel.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QTimer>
#include <QVBoxLayout>
#include <utility>
#include "timecontrolvalidator.h"

namespace {
namespace Saved = GameSettings::StartGame;

/// 「現在の局面」の項目の値（手合割の項目は Handicaps::kAll の添字）
constexpr int kCurrentPosition = -1;

/// 持将棋のコンボの位置（なし・24点法・27点法の順。保存する値 Saved::jishogiRule も同じ）の持将棋ルール
std::optional<JishogiCalculator::Rule> jishogiRuleAt(int index)
{
    switch (index) {
    case 1: return JishogiCalculator::Rule::Points24;
    case 2: return JishogiCalculator::Rule::Points27;
    default: return std::nullopt;
    }
}

/// 見出しのラベルを太字にする
void makeBold(QLabel* label)
{
    QFont font = label->font();
    font.setBold(true);
    label->setFont(font);
}
} // namespace

// ============================================================
// 初期化
// ============================================================

StartGameDialog::StartGameDialog(QWidget *parent)
    : AppDialog(parent)
    , ui(std::make_unique<Ui::StartGameDialog>())
{
    ui->setupUi(this);
    // OS ネイティブのフォルダ選択ダイアログを開く参照ボタンとローカルパス入力欄は自動化APIから操作不可とする（L-5 / M4）
    AutomationMeta::setAccess(ui->pushButtonSelectKifuDir, AutomationMeta::Access::Forbidden);
    AutomationMeta::setAccess(ui->lineEditKifuSaveDir, AutomationMeta::Access::Forbidden);

    buildPlayerSections();
    populateStartingPositions();
    bindSettings();
    applyAppearance();
    // 縮めたときに右の列（後手の対局者・定跡の欄）を横のスクロールの裏に隠さず、ダイアログの最小の幅に欄の最小の
    // 幅を数えさせる（縦は、小さな画面でも決定ボタンが見えるようスクロールさせる）
    DialogUtils::fitScrollAreaWidth(ui->scrollArea);

    // 補助操作でEnterの既定動作が変わらないよう、開始ボタンを明示する。
    const auto buttons = findChildren<QPushButton*>();
    for (QPushButton* button : buttons) {
        button->setAutoDefault(false);
    }
    auto* startButton = ui->buttonBox->button(QDialogButtonBox::Ok);
    startButton->setText(tr("対局開始"));
    startButton->setDefault(true);

    // 文字の大きさ（QScrollArea 配下を含めダイアログ内の全部品）
    DialogFontScale::Options fontOptions;
    fontOptions.minSize = MinFontSize;
    fontOptions.maxSize = MaxFontSize;
    fontOptions.decrease = ui->pushButtonFontSizeDown;
    fontOptions.increase = ui->pushButtonFontSizeUp;
    fontOptions.size = GameSettings::startGameDialogSize;
    setupFontScale(GameSettings::startGameDialogFontSize, fontOptions);

    loadGameSettings();
    connectSignalsAndSlots();
    updateKifuSaveEnabled();
    updatePlayerKinds();
    updateSummary();
}

StartGameDialog::~StartGameDialog() = default;

void StartGameDialog::buildPlayerSections()
{
    const std::array<QFrame*, 2> playerCards{ui->frameFirstPlayer, ui->frameSecondPlayer};
    const std::array<const Saved::Player*, 2> saved{&Saved::player1, &Saved::player2};
    for (std::size_t i = 0; i < 2; ++i) {
        const int side = static_cast<int>(i) + 1;
        m_players[i] = new PlayerSetupWidget(side, *saved[i], playerCards[i]);
        playerCards[i]->layout()->addWidget(m_players[i]);
        // 欄の少ない側（人間）も上から詰める（余った高さで見出しの札や欄を伸ばさず、左右の欄を同じ高さに揃える）
        static_cast<QVBoxLayout*>(playerCards[i]->layout())->addStretch(1);
    }
    m_timePanel = new TimeControlPanel(ui->frameTime);
    ui->frameTime->layout()->addWidget(m_timePanel);
    // 先手の欄・入れ替え・後手の欄・持ち時間の順に Tab で回り、その後は .ui の順
    QWidget::setTabOrder(m_players[0], ui->pushButtonSwapSides);
    QWidget::setTabOrder(ui->pushButtonSwapSides, m_players[1]);
    QWidget::setTabOrder(m_players[1], m_timePanel);
    QWidget::setTabOrder(m_timePanel, ui->comboBoxStartingPosition);
}

void StartGameDialog::applyAppearance()
{
    // 対局者・持ち時間・対局条件・棋譜の保存は白地のカードにする
    for (QFrame* card : {ui->frameFirstPlayer, ui->frameSecondPlayer, ui->frameTime, ui->frameConditions,
                         ui->frameKifuSave}) {
        AppTheme::setRole(card, AppTheme::Role::PlainBox);
    }
    for (QLabel* heading : {ui->labelPlayersHeading, ui->labelFirstPlayerTitle, ui->labelSecondPlayerTitle,
                            ui->labelConditionsHeading, ui->labelKifuSaveHeading, ui->labelConsecutiveGames}) {
        makeBold(heading);
    }
    AppTheme::setRole(ui->labelSwapSides, AppTheme::Role::MutedText);
    AppTheme::setRole(ui->labelConsecutiveHint, AppTheme::Role::MutedText);

    // 先後の入れ替えは、2人の対局者の欄の間に置く
    // アイコンはアプリのリソースにある（リソースを含めないテストでは読まない）
    const QString swapIcon = QStringLiteral(":/images/actions/swapSides.svg");
    if (QFile::exists(swapIcon)) ui->pushButtonSwapSides->setIcon(AppTheme::icon(swapIcon));
    ui->pushButtonSwapSides->setIconSize(QSize(20, 20));
    ui->labelSwapSides->setBuddy(ui->pushButtonSwapSides);

    // 「初期設定に戻す」は欄を戻すだけ（保存は「対局開始」・「設定のみ保存」）なので目立たせない
    AppTheme::setRole(ui->pushButtonSwapSides, AppTheme::Role::SecondaryAction);
    AppTheme::setRole(ui->pushButtonSaveSettingsOnly, AppTheme::Role::SecondaryAction);
    AppTheme::setRole(ui->pushButtonResetToDefault, AppTheme::Role::LinkAction);
    AppTheme::setRole(ui->pushButtonSelectKifuDir, AppTheme::Role::SecondaryAction);

    // 対局者名・エンジン名は外から来た文字列なので、帯の文は HTML を逃がしてから入れる（updateSummary）
    ui->labelStartSummary->setTextFormat(Qt::RichText);
    ui->pushButtonFixTime->setText(tr("%1にする").arg(TimeControlPanel::describe(Saved::player1.defaultTime())));
    AppTheme::setRole(ui->pushButtonFixTime, AppTheme::Role::SecondaryAction);
}

void StartGameDialog::populateStartingPositions()
{
    // 手合割の表（Handicaps::kAll）から作る。表示は棋譜の手合割と同じ訳
    ui->comboBoxStartingPosition->addItem(tr("現在の局面"), kCurrentPosition);
    for (int i = 0; i < static_cast<int>(std::size(Handicaps::kAll)); ++i) {
        ui->comboBoxStartingPosition->addItem(
            QCoreApplication::translate("KifuPresentation", Handicaps::kAll[i].label), i);
    }
}

void StartGameDialog::bindSettings()
{
    m_form.add(m_timePanel->separateBox(), Saved::separateSecondPlayerTime);
    m_form.add(ui->spinBoxMaxMoves, Saved::maxMoves);
    m_form.add(ui->spinBoxConsecutiveGames, Saved::consecutiveGames);
    m_form.add(ui->checkBoxShowHumanInFront, Saved::showHumanInFront);
    m_form.add(ui->checkBoxHideThinking, Saved::hideThinking);
    m_form.add(ui->checkBoxAutoSaveKifu, Saved::autoSaveKifu);
    m_form.add(ui->lineEditKifuSaveDir, Saved::kifuSaveDir, &Saved::defaultKifuSaveDir);
    m_form.add(m_timePanel->loseOnTimeoutBox(), Saved::loseOnTimeout);
    m_form.add(ui->checkBoxSwitchTurnEachGame, Saved::switchTurnEachGame);
    m_form.add(ui->comboBoxJishogi, Saved::jishogiRule);
}

// ============================================================
// シグナル接続
// ============================================================

void StartGameDialog::connectSignalsAndSlots()
{
    // エンジン設定ボタン・先後入れ替え・リセット・保存
    for (PlayerSetupWidget* player : m_players) {
        connect(player, &PlayerSetupWidget::engineSettingsRequested, this, &StartGameDialog::showEngineSettingsDialog);
        connect(player, &PlayerSetupWidget::kindChanged, this, &StartGameDialog::updateConsecutiveGamesEnabled);
        connect(player, &PlayerSetupWidget::kindChanged, this, &StartGameDialog::updatePlayerKinds);
        connect(player, &PlayerSetupWidget::choiceChanged, this, &StartGameDialog::updateSummary);
        connect(player, &PlayerSetupWidget::josekiConditionsRequested,
                this, &StartGameDialog::showJosekiConditionsDialog);
    }
    connect(ui->pushButtonSwapSides, &QPushButton::clicked, this, &StartGameDialog::swapSides);
    connect(ui->pushButtonResetToDefault, &QPushButton::clicked, this, &StartGameDialog::resetSettingsToDefault);
    connect(ui->pushButtonSaveSettingsOnly, &QPushButton::clicked, this, &StartGameDialog::saveSettingsOnly);
    connect(ui->pushButtonFixTime, &QPushButton::clicked, this, &StartGameDialog::applyDefaultTime);

    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &StartGameDialog::onStartRequested);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &StartGameDialog::reject);

    // 下の帯の文は、対局者・持ち時間・開始局面・最大手数が変わるたびに合わせる
    connect(m_timePanel, &TimeControlPanel::changed, this, &StartGameDialog::updateSummary);
    connect(ui->comboBoxStartingPosition, &QComboBox::currentIndexChanged, this, &StartGameDialog::updateSummary);
    connect(ui->spinBoxMaxMoves, &QSpinBox::valueChanged, this, &StartGameDialog::updateSummary);

    // 棋譜保存先ディレクトリ選択
    connect(ui->pushButtonSelectKifuDir, &QPushButton::clicked, this, &StartGameDialog::onSelectKifuDirClicked);
    connect(ui->checkBoxAutoSaveKifu, &QCheckBox::toggled, this, &StartGameDialog::updateKifuSaveEnabled);
    connect(ui->spinBoxConsecutiveGames, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &StartGameDialog::updateConsecutiveGamesEnabled);
}

// ============================================================
// 先後入れ替え
// ============================================================

void StartGameDialog::swapSides()
{
    const PlayerChoice first = m_players[0]->choice();
    m_players[0]->setChoice(m_players[1]->choice());
    m_players[1]->setChoice(first);
    // 定跡の条件もエンジンと一緒に入れ替える（定跡を開いていなくてもチェックのまま）
    const JosekiPlayOptions firstJoseki = m_players[0]->josekiOptions();
    m_players[0]->setJosekiOptions(m_players[1]->josekiOptions());
    m_players[1]->setJosekiOptions(firstJoseki);

    // 「後手に別の時間」がある場合のみ持ち時間も入れ替え
    m_timePanel->swapSides();
}

// ============================================================
// エンジン設定ダイアログ
// ============================================================

void StartGameDialog::showEngineSettingsDialog(const EngineEntry& engine)
{
    ChangeEngineSettingsDialog::showFor(engine, this);
    for (PlayerSetupWidget* player : m_players) {
        player->refreshStrengthOptions();
    }
    updateSummary();
}

void StartGameDialog::showJosekiConditionsDialog(int side)
{
    PlayerSetupWidget* player = m_players.at(side == 2 ? 1 : 0);
    // 題名は対局者の欄の見出し（先手・後手、駒落ちなら下手・上手）を使う
    const QLabel* title = side == 2 ? ui->labelSecondPlayerTitle : ui->labelFirstPlayerTitle;
    JosekiPlayOptionsDialog dialog(player->josekiOptions(), tr("%1の定跡の条件").arg(title->text()), this);
    if (dialog.exec() == QDialog::Accepted) player->setJosekiOptions(dialog.options());
}

void StartGameDialog::setJosekiBookName(const QString &name)
{
    for (PlayerSetupWidget* player : m_players) player->setJosekiBookName(name);
}

// ============================================================
// 選んだ値
// ============================================================

void StartGameDialog::forceCurrentPositionSelection()
{
    ui->comboBoxStartingPosition->setCurrentIndex(0);
}

void StartGameDialog::presetHumanVsBuiltinShidare(Turn humanSide)
{
    forceCurrentPositionSelection();
    const std::size_t humanIdx = (humanSide == Turn::White) ? 1 : 0;
    const std::size_t engineIdx = 1 - humanIdx;

    PlayerChoice humanChoice = m_players[humanIdx]->choice();
    humanChoice.kind = PlayerChoice::Kind::Human;
    m_players[humanIdx]->setChoice(humanChoice);

    if (const auto shidare = BuiltinEngines::shidare()) {
        PlayerChoice engineChoice = m_players[engineIdx]->choice();
        engineChoice.kind = PlayerChoice::Kind::Engine;
        engineChoice.engine = *shidare;
        m_players[engineIdx]->setChoice(engineChoice);
    }

    updateConsecutiveGamesEnabled();
    updatePlayerKinds();
    updateSummary();
}

StartGameDialogData StartGameDialog::data() const
{
    StartGameDialogData data;
    for (std::size_t i = 0; i < 2; ++i) {
        data.players[i] = m_players[i]->choice();
        // 「後手に別の時間」がなければ先手と同じ
        data.players[i].time = m_timePanel->value(static_cast<int>(i));
    }
    data.isLoseOnTimeout = m_timePanel->loseOnTimeoutBox()->isChecked();

    const int position = ui->comboBoxStartingPosition->currentData().toInt();
    data.startingHandicap = position == kCurrentPosition ? nullptr : &Handicaps::kAll[position];
    data.maxMoves = ui->spinBoxMaxMoves->value();
    data.jishogiRule = jishogiRuleAt(ui->comboBoxJishogi->currentIndex());
    data.autoSaveKifu = ui->checkBoxAutoSaveKifu->isChecked();
    data.kifuSaveDir = ui->lineEditKifuSaveDir->text().trimmed();
    data.isShowHumanInFront = ui->checkBoxShowHumanInFront->isChecked();
    data.hideThinking = ui->checkBoxHideThinking->isChecked();
    data.consecutiveGames = ui->spinBoxConsecutiveGames->value();
    data.isSwitchTurnEachGame = ui->checkBoxSwitchTurnEachGame->isEnabled()
                                && ui->checkBoxSwitchTurnEachGame->isChecked();
    return data;
}

// ============================================================
// パラメータ取得（OK押下時）
// ============================================================

void StartGameDialog::onStartRequested()
{
    // 始められない時間設定なら「対局開始」は押せない（理由は下の帯に出している）
    if (!timeProblem().isEmpty()) return;
    // 自動保存を指定したのに保存先が無ければ、黙って保存しないまま対局を始めない（通信対局と同じ規則）
    if (MatchAutoSave{ui->checkBoxAutoSaveKifu->isChecked(), ui->lineEditKifuSaveDir->text().trimmed()}.lacksDir()) {
        DialogUtils::warning(this, tr("棋譜の自動保存"), tr("棋譜の自動保存先フォルダを指定してください。"));
        return;
    }
    saveGameSettings();
    accept();
}

// ============================================================
// 表示の更新
// ============================================================

void StartGameDialog::updateConsecutiveGamesEnabled()
{
    // 両方がエンジンの場合のみ連続対局を有効にする
    const bool enableConsecutive = m_players[0]->isEngine() && m_players[1]->isEngine();

    ui->spinBoxConsecutiveGames->setEnabled(enableConsecutive);
    ui->labelConsecutiveGames->setEnabled(enableConsecutive);
    // 使えないときは、使える条件を見出しの横に出す
    ui->labelConsecutiveHint->setVisible(!enableConsecutive);

    // 人間が含まれる場合は連続対局数を1に固定
    if (!enableConsecutive) {
        ui->spinBoxConsecutiveGames->setValue(1);
    }
    ui->checkBoxSwitchTurnEachGame->setEnabled(
        enableConsecutive && ui->spinBoxConsecutiveGames->value() > 1);
}

void StartGameDialog::updateKifuSaveEnabled()
{
    const bool enabled = ui->checkBoxAutoSaveKifu->isChecked();
    ui->lineEditKifuSaveDir->setEnabled(enabled);
    ui->pushButtonSelectKifuDir->setEnabled(enabled);
}

void StartGameDialog::updatePlayerKinds()
{
    const std::array<QLabel*, 2> badges{ui->labelFirstPlayerKind, ui->labelSecondPlayerKind};
    for (std::size_t i = 0; i < 2; ++i) {
        const bool engine = m_players[i]->isEngine();
        badges[i]->setText(engine ? tr("エンジン") : tr("人間"));
        AppTheme::setRole(badges[i], engine ? AppTheme::Role::EnginePill : AppTheme::Role::HumanPill);
    }
}

void StartGameDialog::updateSummary()
{
    // 始められない時間設定なら、押す前に理由と直すボタンを出す
    const QString problem = timeProblem();
    const bool canStart = problem.isEmpty();
    AppTheme::setRole(ui->labelStartSummary, canStart ? AppTheme::Role::InfoBanner : AppTheme::Role::WarningBanner);
    ui->pushButtonFixTime->setVisible(!canStart);
    QPushButton* startButton = ui->buttonBox->button(QDialogButtonBox::Ok);
    startButton->setEnabled(canStart);
    startButton->setToolTip(canStart ? tr("設定を保存して対局を開始します。") : problem);
    if (!canStart) {
        DialogUtils::setWrappedText(ui->labelStartSummary, problem.toHtmlEscaped());
        return;
    }

    // 駒落ちの開始局面なら下手・上手と呼ぶ（「現在の局面」と平手は先手・後手）
    const int position = ui->comboBoxStartingPosition->currentData().toInt();
    const bool handicap = position > 0;
    const std::array<QString, 2> sides{handicap ? tr("下手") : tr("先手"), handicap ? tr("上手") : tr("後手")};

    std::array<QString, 2> players;
    for (std::size_t i = 0; i < 2; ++i) {
        const PlayerChoice choice = m_players[i]->choice();
        const QString name = choice.isEngine() ? BuiltinEngines::displayName(choice.engine) : choice.humanName.trimmed();
        QString kind = choice.isEngine() ? tr("エンジン") : tr("人間");
        if (choice.isEngine()) {
            const QString strength =
                EngineStrengthPreset::shortLabelForEngine(choice.strengthPreset, choice.engine.name);
            if (!strength.isEmpty()) {
                kind = tr("エンジン・%1").arg(strength);
            }
        }
        players[i] = name.isEmpty()
            ? tr("%1（%2）").arg(sides[i], kind)
            : tr("%1 <b>%2</b>（%3）").arg(sides[i], name.toHtmlEscaped(), kind);
    }

    QString time;
    const TimeControlSide first = m_timePanel->value(0);
    const TimeControlSide second = m_timePanel->value(1);
    if (!first.hasLimit() && !second.hasLimit()) {
        time = tr("時間無制限");
    } else if (m_timePanel->isSeparate()) {
        time = tr("持ち時間 %1 %2 ／ %3 %4")
                   .arg(sides[0], TimeControlPanel::describe(first), sides[1], TimeControlPanel::describe(second));
    } else {
        time = tr("持ち時間 %1").arg(TimeControlPanel::describe(first));
    }

    const int maxMoves = ui->spinBoxMaxMoves->value();
    const QStringList parts{
        tr("%1 対 %2").arg(players[0], players[1]),
        time.toHtmlEscaped(),
        ui->comboBoxStartingPosition->currentText().toHtmlEscaped(),
        maxMoves > 0 ? tr("最大%1手").arg(maxMoves) : tr("手数の上限なし"),
    };
    DialogUtils::setWrappedText(ui->labelStartSummary,
                                tr("<b>この条件で始めます</b>　%1").arg(parts.join(tr("　・　"))));
}

void StartGameDialog::saveSettingsOnly()
{
    saveGameSettings();
    ui->labelSaveStatus->setText(tr("設定を保存しました"));
    QTimer::singleShot(3000, ui->labelSaveStatus, &QLabel::clear);
}

void StartGameDialog::onSelectKifuDirClicked()
{
    // 空か、まだ作っていない保存先なら、ドキュメントフォルダから選ばせる
    QString currentDir = ui->lineEditKifuSaveDir->text();
    if (currentDir.isEmpty() || !QFileInfo::exists(currentDir)) {
        currentDir = AppPaths::documentsDirectory();
    }

    QString selectedDir = QFileDialog::getExistingDirectory(
        this,
        tr("棋譜保存先を選択"),
        currentDir,
        QFileDialog::ShowDirsOnly | QFileDialog::DontResolveSymlinks
    );

    if (!selectedDir.isEmpty()) {
        ui->lineEditKifuSaveDir->setText(selectedDir);
    }
}

// ============================================================
// 設定保存・読込・既定値
// ============================================================

void StartGameDialog::saveGameSettings()
{
    const std::array<const Saved::Player*, 2> saved{&Saved::player1, &Saved::player2};
    for (std::size_t i = 0; i < 2; ++i) {
        m_players[i]->save();
        // 隠れている後手の行も、その行の値を保存する（「後手に別の時間」を付け直したときに戻る）
        saved[i]->setTime(m_timePanel->rowValue(static_cast<int>(i)));
    }
    // 開始局面は手合割の名前で保存する（「現在の局面」は空）
    const int position = ui->comboBoxStartingPosition->currentData().toInt();
    Saved::setStartingPosition(position == kCurrentPosition ? nullptr : &Handicaps::kAll[position]);
    m_form.save();
}

void StartGameDialog::loadGameSettings()
{
    // 「後手に別の時間」を読んでから時間を入れる（方式は、隠れている後手の行の値では決めない）
    m_form.load();
    m_timePanel->setValues(Saved::player1.time(), Saved::player2.time());

    // 開始局面: 手合割（nullptr は現在の局面）
    const Handicaps::Handicap* handicap = Saved::startingPosition();
    ui->comboBoxStartingPosition->setCurrentIndex(
        handicap ? ui->comboBoxStartingPosition->findData(static_cast<int>(handicap - Handicaps::kAll)) : 0);

    updateConsecutiveGamesEnabled();
}

void StartGameDialog::resetSettingsToDefault()
{
    // 先手は人間、後手は先頭の登録エンジン（無ければ人間）
    m_players[0]->reset(false);
    m_players[1]->reset(true);
    m_form.reset();
    m_timePanel->setValues(Saved::player1.defaultTime(), Saved::player2.defaultTime());
    // 開始局面は平手
    ui->comboBoxStartingPosition->setCurrentIndex(1);
}

// ============================================================
// 対局開始ダイアログ - 時間設定の確認
// ============================================================

QString StartGameDialog::timeProblem() const
{
    using TimeControlValidator::Issue;
    const bool hasEngine = m_players[0]->isEngine() || m_players[1]->isEngine();
    switch (TimeControlValidator::validate(m_timePanel->value(0), m_timePanel->value(1), hasEngine)) {
    case Issue::None:
        break;
    case Issue::Player1HasNoTime:
        return tr("先手／下手の時間がありません。片方だけを時間無制限にはできません。");
    case Issue::Player2HasNoTime:
        return tr("後手／上手の時間がありません。片方だけを時間無制限にはできません。");
    case Issue::EngineWithoutLimit:
        return tr("エンジンとの対局では、時間無制限にできません。");
    }
    return {};
}

void StartGameDialog::applyDefaultTime()
{
    m_timePanel->separateBox()->setChecked(Saved::separateSecondPlayerTime.defaultValue());
    m_timePanel->setValues(Saved::player1.defaultTime(), Saved::player2.defaultTime());
}
