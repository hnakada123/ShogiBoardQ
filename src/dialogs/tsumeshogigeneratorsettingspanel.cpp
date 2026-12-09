/// @file tsumeshogigeneratorsettingspanel.cpp
/// @brief 詰将棋局面生成ダイアログの、エンジンと生成設定の欄

#include "tsumeshogigeneratorsettingspanel.h"

#include "changeenginesettingsdialog.h"
#include "countspinbox.h"
#include "engineselector.h"
#include "filepickerrow.h"
#include "tsumeshogisettings.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
/// 偶数の直接入力は確定させず、前の値に戻す。
class OddSpinBox : public QSpinBox
{
public:
    using QSpinBox::QSpinBox;

protected:
    QValidator::State validate(QString& input, int& pos) const override
    {
        const QValidator::State state = QSpinBox::validate(input, pos);
        if (state != QValidator::Acceptable) return state;
        return TsumeshogiSettings::GeneratorLimits::isTargetMoves(valueFromText(input)) ? QValidator::Acceptable
                                                                                        : QValidator::Intermediate;
    }
};

/// 表示中ページの高さに合わせて縮む QStackedWidget（他ページの高さに引きずられない）
class AdaptiveStackedWidget final : public QStackedWidget
{
public:
    using QStackedWidget::QStackedWidget;

    QSize sizeHint() const override
    {
        return currentWidget() ? currentWidget()->sizeHint() : QStackedWidget::sizeHint();
    }

    QSize minimumSizeHint() const override
    {
        return currentWidget() ? currentWidget()->minimumSizeHint() : QStackedWidget::minimumSizeHint();
    }
};

std::pair<QFormLayout*, QFormLayout*> makeTwoColumnForms(QWidget* container)
{
    auto* columns = new QHBoxLayout(container);
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(24);
    auto* left = new QFormLayout;
    auto* right = new QFormLayout;
    left->setVerticalSpacing(6);
    right->setVerticalSpacing(6);
    left->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    right->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    columns->addLayout(left, 1);
    columns->addLayout(right, 1);
    return {left, right};
}

} // namespace

TsumeshogiGeneratorSettingsPanel::TsumeshogiGeneratorSettingsPanel(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    buildEngineGroup(layout);
    buildConditionsGroup(layout);
    connectSignals();

    EngineSelector::Options engineOptions;
    engineOptions.keys = EngineSelectionSettings::tsumeshogiGeneratorSelection();
    engineOptions.builtinLabel = tr("内蔵詰み探索（外部エンジン不要）");
    // 詰将棋生成の外部エンジンには最短手数証明オプションが要るため、内蔵通常対局エンジンは出さない
    engineOptions.filter = [](const EngineEntry& engine) { return !engine.builtin; };
    m_engineSelector = new EngineSelector({m_ui.engine, m_ui.engineSettings, nullptr}, engineOptions, this);
    connect(m_engineSelector, &EngineSelector::settingsRequested,
            this, &TsumeshogiGeneratorSettingsPanel::showEngineSettingsDialog);
    connect(m_engineSelector, &EngineSelector::selectionChanged,
            this, &TsumeshogiGeneratorSettingsPanel::onEngineSelectionChanged);
    bindSettings();
}

// ============================================================
// 欄の組み立て
// ============================================================

void TsumeshogiGeneratorSettingsPanel::buildEngineGroup(QVBoxLayout* mainLayout)
{
    auto* engineGroup = new QGroupBox(tr("エンジン設定"), this);
    auto* engineLayout = new QVBoxLayout(engineGroup);
    auto* engineRow = new QHBoxLayout;
    auto* engineLabel = new QLabel(tr("エンジン:"), this);
    engineRow->addWidget(engineLabel);
    m_ui.engine = new QComboBox(this);
    m_ui.engine->setObjectName(QStringLiteral("generatorEngine"));
    m_ui.engine->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_ui.engine->setMinimumContentsLength(20);
    engineLabel->setBuddy(m_ui.engine);
    engineRow->addWidget(m_ui.engine, 1);
    m_ui.engineSettings = new QPushButton(tr("設定..."), this);
    engineRow->addWidget(m_ui.engineSettings);
    engineLayout->addLayout(engineRow);

    m_ui.engineNote = new QLabel(tr("最短手順を返す詰将棋エンジンを使用してください。"), this);
    m_ui.engineNote->setObjectName(QStringLiteral("generatorEngineNote"));
    m_ui.engineNote->setWordWrap(true);
    auto* hintRow = new QHBoxLayout;
    hintRow->addWidget(m_ui.engineNote, 1);
    m_ui.help = new QToolButton(this);
    m_ui.help->setObjectName(QStringLiteral("generatorHelp"));
    m_ui.help->setText(tr("エンジン設定・採択条件について"));
    m_ui.help->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_ui.help->setCheckable(true);
    m_ui.help->setArrowType(Qt::RightArrow);
    hintRow->addWidget(m_ui.help);
    engineLayout->addLayout(hintRow);

    m_ui.helpText = new QLabel(
        tr("※ 外部エンジンを使う場合は最短手順を返す設定にしてください（KomoringHeights の場合: PostSearchLevel = MinLength）。外部エンジン未登録でも内蔵詰み探索（df-pn）で生成できます。")
        + QStringLiteral("\n")
        + tr("主手順の攻手が一意な局面だけを出力します（成・不成も区別）。玉方が早く詰む変化での別の詰め方は許容し、判定不能の局面は出力しません。")
        + QStringLiteral("\n")
        + tr("「詰み局面から逆算・編集」は逆算・変異・余詰修復で長手数を育て、手順付きの種局面やドナー問題集を指定すると De Bruijn エクソン接合・CFG 中割りも自動で併用します。「手順接合（エクソン接合）」は既存の手順付き問題集を組み合わせて内蔵詰み探索で厳密証明済みの長手数を生成します。"), this);
    m_ui.helpText->setWordWrap(true);
    m_ui.helpText->hide();
    engineLayout->addWidget(m_ui.helpText);
    mainLayout->addWidget(engineGroup);
}

void TsumeshogiGeneratorSettingsPanel::buildConditionsGroup(QVBoxLayout* mainLayout)
{
    m_ui.conditionsGroup = new QGroupBox(tr("生成設定"), this);
    auto* settingsLayout = new QVBoxLayout(m_ui.conditionsGroup);
    settingsLayout->setSpacing(6);

    auto* modeRow = new QHBoxLayout;
    auto* modeLabel = new QLabel(tr("生成方式:"), this);
    m_ui.mode = new QComboBox(this);
    m_ui.mode->setObjectName(QStringLiteral("generatorMode"));
    m_ui.mode->addItem(tr("ランダム配置"));
    m_ui.mode->addItem(tr("詰み局面から逆算・編集（長手数向け）"));
    m_ui.mode->addItem(tr("手順接合（エクソン接合・長手数向け）"));
    m_ui.mode->setToolTip(
        tr("短手数向けは「ランダム配置」、0手または種局面から育てる場合は「詰み局面から逆算・編集」、既存の手順付き問題集を組み合わせて長手数を生成する場合は「手順接合（エクソン接合）」を選んでください。"));
    modeLabel->setBuddy(m_ui.mode);
    modeRow->addWidget(modeLabel);
    modeRow->addWidget(m_ui.mode, 1);
    settingsLayout->addLayout(modeRow);

    settingsLayout->addWidget(buildCommonRow());
    settingsLayout->addWidget(buildLongModePieceRow());

    m_ui.modeStack = new AdaptiveStackedWidget(this);
    m_ui.modeStack->setObjectName(QStringLiteral("generatorModeStack"));
    m_ui.modeStack->addWidget(buildRandomPage());
    m_ui.modeStack->addWidget(buildRetrogradePage());
    m_ui.modeStack->addWidget(buildSplicePage());
    settingsLayout->addWidget(m_ui.modeStack);

    auto* options = new QHBoxLayout;
    m_ui.allowFinalAlternatives = new QCheckBox(tr("最終手の複数解を許容する"), this);
    m_ui.allowFinalAlternatives->setObjectName(QStringLiteral("generatorAllowFinalAlternatives"));
    m_ui.allowFinalAlternatives->setToolTip(
        tr("オンにすると、主手順の最終手に複数の詰手があっても採択します（1手詰の初手は除く）。オフにすると最終手も一意な局面だけを出力します。"));
    options->addWidget(m_ui.allowFinalAlternatives);
    options->addStretch();
    m_ui.restoreDefaults = new QPushButton(tr("既定値に戻す"), this);
    m_ui.restoreDefaults->setObjectName(QStringLiteral("generatorRestoreDefaults"));
    m_ui.restoreDefaults->setToolTip(tr("生成設定を既定値に戻します。"));
    options->addWidget(m_ui.restoreDefaults);
    settingsLayout->addLayout(options);

    settingsLayout->addWidget(buildRetrogradeExtras());
    mainLayout->addWidget(m_ui.conditionsGroup);
}

QWidget* TsumeshogiGeneratorSettingsPanel::buildCommonRow()
{
    auto* row = new QWidget(this);
    auto [left, right] = makeTwoColumnForms(row);

    m_ui.targetMoves = new OddSpinBox(row);
    m_ui.targetMoves->setObjectName(QStringLiteral("generatorTargetMoves"));
    m_ui.targetMoves->setSingleStep(2);
    m_ui.targetMoves->setSuffix(tr(" 手詰"));
    left->addRow(tr("目標手数:"), m_ui.targetMoves);

    m_ui.maxPositions = new CountSpinBox(tr(" 局面", "1 のとき"), tr(" 局面"), row);
    m_ui.maxPositions->setObjectName(QStringLiteral("generatorMaxPositions"));
    m_ui.maxPositions->setSpecialValueText(tr("無制限"));
    m_ui.maxPositions->setToolTip(tr("採択した局面がこの件数に達すると終了します。0 は停止するまで生成を続けます。"));
    right->addRow(tr("生成上限:"), m_ui.maxPositions);
    return row;
}

QWidget* TsumeshogiGeneratorSettingsPanel::buildLongModePieceRow()
{
    m_ui.longModePieceRow = new QWidget(this);
    auto [left, right] = makeTwoColumnForms(m_ui.longModePieceRow);

    m_ui.retroMaxAttack = new CountSpinBox(tr(" 枚", "1 のとき"), tr(" 枚"), m_ui.longModePieceRow);
    m_ui.retroMaxAttack->setObjectName(QStringLiteral("generatorRetroMaxAttack"));
    m_ui.retroMaxAttack->setToolTip(tr("逆算・編集モードでの攻方駒（盤上＋持駒）の上限です。"));
    left->addRow(tr("攻め駒上限:"), m_ui.retroMaxAttack);

    m_ui.retroMaxDefend = new CountSpinBox(tr(" 枚", "1 のとき"), tr(" 枚"), m_ui.longModePieceRow);
    m_ui.retroMaxDefend->setObjectName(QStringLiteral("generatorRetroMaxDefend"));
    m_ui.retroMaxDefend->setToolTip(tr("逆算・編集モードでの玉方盤上駒（玉除く）の上限です。"));
    right->addRow(tr("守り駒上限:"), m_ui.retroMaxDefend);
    return m_ui.longModePieceRow;
}

QWidget* TsumeshogiGeneratorSettingsPanel::buildRandomPage()
{
    auto* page = new QWidget(this);
    auto [left, right] = makeTwoColumnForms(page);

    m_ui.maxAttack = new CountSpinBox(tr(" 枚", "1 のとき"), tr(" 枚"), page);
    m_ui.maxAttack->setToolTip(tr("攻方の盤上の駒と持駒の合計枚数の上限です。"));
    left->addRow(tr("攻め駒上限:"), m_ui.maxAttack);

    m_ui.maxDefend = new CountSpinBox(tr(" 枚", "1 のとき"), tr(" 枚"), page);
    m_ui.maxDefend->setToolTip(tr("玉を除く、玉方の盤上の駒の枚数の上限です。"));
    left->addRow(tr("守り駒上限:"), m_ui.maxDefend);

    m_ui.timeout = new QSpinBox(page);
    m_ui.timeout->setObjectName(QStringLiteral("generatorTimeout"));
    m_ui.timeout->setSuffix(tr(" 秒"));
    m_ui.timeout->setToolTip(
        tr("候補・駒除去後の詰み探索と、それぞれの余詰検査全体に使う時間です。検査時間を超えた局面は採択しません。"));
    right->addRow(tr("探索時間/局面:"), m_ui.timeout);

    m_ui.attackRange = new CountSpinBox(tr(" マス（玉中心）", "1 のとき"), tr(" マス（玉中心）"), page);
    right->addRow(tr("配置範囲:"), m_ui.attackRange);
    return page;
}

QWidget* TsumeshogiGeneratorSettingsPanel::buildRetrogradePage()
{
    auto* page = new QWidget(this);
    auto [left, right] = makeTwoColumnForms(page);

    m_ui.beamWidth = new QSpinBox(page);
    m_ui.beamWidth->setObjectName(QStringLiteral("generatorBeamWidth"));
    m_ui.beamWidth->setToolTip(tr("各手数層に保持する有望局面の最大数です。大きいほど多様性が増します。"));
    left->addRow(tr("ビーム幅:"), m_ui.beamWidth);

    m_ui.branchFactor = new QSpinBox(page);
    m_ui.branchFactor->setObjectName(QStringLiteral("generatorBranchFactor"));
    m_ui.branchFactor->setToolTip(tr("1回の展開で逆算・盤面変異から作る候補局面数です。"));
    left->addRow(tr("分岐数:"), m_ui.branchFactor);

    m_ui.retroTimeout = new QSpinBox(page);
    m_ui.retroTimeout->setObjectName(QStringLiteral("generatorRetroTimeout"));
    m_ui.retroTimeout->setSuffix(tr(" 秒"));
    m_ui.retroTimeout->setToolTip(
        tr("逆算・成長フェーズで1局面を調べる上限時間です（厳密検証では最大3倍まで自動延長）。"));
    right->addRow(tr("探索時間/手:"), m_ui.retroTimeout);

    m_ui.verifyBudget = new QSpinBox(page);
    m_ui.verifyBudget->setObjectName(QStringLiteral("generatorVerifyBudget"));
    m_ui.verifyBudget->setSuffix(tr(" 秒"));
    m_ui.verifyBudget->setToolTip(tr("1候補の厳密証明と全1枚除去トリミングに使える最大時間です。"));
    right->addRow(tr("検証予算:"), m_ui.verifyBudget);
    return page;
}

QWidget* TsumeshogiGeneratorSettingsPanel::buildSplicePage()
{
    auto* page = new QWidget(this);
    auto [left, right] = makeTwoColumnForms(page);

    m_ui.spliceIterations = new CountSpinBox(tr(" 段", "1 のとき"), tr(" 段"), page);
    m_ui.spliceIterations->setObjectName(QStringLiteral("generatorSpliceIterations"));
    m_ui.spliceIterations->setToolTip(
        tr("接合と厳密証明を何段繰り返すか（1段で直接届かない目標手数へ段階的に伸ばせます）。"));
    left->addRow(tr("反復段数:"), m_ui.spliceIterations);

    m_ui.spliceTimeout = new QSpinBox(page);
    m_ui.spliceTimeout->setObjectName(QStringLiteral("generatorSpliceTimeout"));
    m_ui.spliceTimeout->setSuffix(tr(" 秒"));
    m_ui.spliceTimeout->setToolTip(
        tr("手順接合後の厳密証明・不要駒検査で、内蔵 df-pn の1問い合わせに使う上限時間です。"));
    right->addRow(tr("検証時間/問:"), m_ui.spliceTimeout);
    return page;
}

QWidget* TsumeshogiGeneratorSettingsPanel::buildRetrogradeExtras()
{
    m_ui.retroFilesWidget = new QWidget(this);
    m_ui.retroFilesWidget->setObjectName(QStringLiteral("generatorRetroFiles"));
    auto* retroExtraLayout = new QVBoxLayout(m_ui.retroFilesWidget);
    retroExtraLayout->setContentsMargins(0, 2, 0, 0);
    retroExtraLayout->setSpacing(6);

    auto* retroOptions = new QHBoxLayout;
    m_ui.requireNoSurplus = new QCheckBox(tr("駒余りを禁止する"), this);
    m_ui.requireNoSurplus->setObjectName(QStringLiteral("generatorRequireNoSurplus"));
    m_ui.requireNoSurplus->setToolTip(
        tr("オンにすると、全最長応手および最終手で攻方持駒が0枚になる局面だけを採択します。"));
    retroOptions->addWidget(m_ui.requireNoSurplus);
    m_ui.excludeSimilar = new QCheckBox(tr("類似作を除外する"), this);
    m_ui.excludeSimilar->setObjectName(QStringLiteral("generatorExcludeSimilar"));
    m_ui.excludeSimilar->setToolTip(
        tr("オンにすると、平行移動・左右反転・中間手順1手違いの類似作を除外します。"));
    retroOptions->addWidget(m_ui.excludeSimilar);
    m_ui.splicePreferZeroLoss = new QCheckBox(tr("駒効率を優先する"), this);
    m_ui.splicePreferZeroLoss->setObjectName(QStringLiteral("generatorSplicePreferZeroLoss"));
    m_ui.splicePreferZeroLoss->setToolTip(
        tr("オンにすると、持ち駒の消費を抑えた高駒効率（ゼロロス）な手順の育成・接合を優先します。"));
    retroOptions->addWidget(m_ui.splicePreferZeroLoss);
    retroOptions->addStretch();
    retroExtraLayout->addLayout(retroOptions);

    m_ui.filesForm = new QFormLayout;
    m_ui.filesForm->setContentsMargins(0, 0, 0, 0);
    m_ui.filesForm->setVerticalSpacing(6);
    m_ui.filesForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    buildExtraFilePickers(m_ui.filesForm);
    retroExtraLayout->addLayout(m_ui.filesForm);
    return m_ui.retroFilesWidget;
}

void TsumeshogiGeneratorSettingsPanel::buildExtraFilePickers(QFormLayout* filesForm)
{
    const auto defaultDir = []() { return TsumeshogiSettings::tsumeshogiGeneratorLastSaveDirectory(); };
    const QString browseText = tr("参照...");
    const QString clearText = tr("クリア");
    const QString textFilter = tr("テキストファイル (*.txt *.sfen);;すべてのファイル (*)");
    const QString jsonFilter = tr("JSON ファイル (*.json);;すべてのファイル (*)");

    const auto makeConfig = [&](const QString& title, const QString& filter, const QString& placeholder,
                                const char* editName, const char* browseName, const char* clearName) {
        FilePickerRow::Config cfg;
        cfg.dialogTitle = title;
        cfg.filter = filter;
        cfg.defaultDir = defaultDir;
        cfg.placeholder = placeholder;
        cfg.editObjectName = QString::fromLatin1(editName);
        cfg.browseObjectName = QString::fromLatin1(browseName);
        cfg.clearObjectName = QString::fromLatin1(clearName);
        cfg.browseLabel = browseText;
        cfg.clearLabel = clearText;
        return cfg;
    };

    m_ui.seedFileLabel = new QLabel(tr("種局面ファイル（任意）:"), m_ui.retroFilesWidget);
    m_ui.seedFileRow = new FilePickerRow(
        makeConfig(tr("種局面ファイルを選択"), textFilter, tr("未指定（0手詰み局面から自動生成）"),
                   "generatorSeedFile", "generatorBrowseSeed", "generatorClearSeed"),
        m_ui.retroFilesWidget);
    filesForm->addRow(m_ui.seedFileLabel, m_ui.seedFileRow);

    auto donorCfg = makeConfig(tr("ドナー問題集ファイルを選択"), textFilter,
                               tr("未指定（種問題集を部品辞書として共用）"),
                               "generatorSpliceDonorFile", "generatorBrowseSpliceDonor", "generatorClearSpliceDonor");
    donorCfg.toolTip = tr("接合用の部品（エクソン）を抽出する手順付き問題集ファイルです。未指定なら種問題集から抽出します。");
    m_ui.spliceDonorFileRow = new FilePickerRow(donorCfg, m_ui.retroFilesWidget);
    filesForm->addRow(tr("ドナー問題集（任意）:"), m_ui.spliceDonorFileRow);

    auto excludeCfg = makeConfig(tr("除外ファイルを選択"), textFilter,
                                 tr("未指定（既出の除外ファイルを使わない）"),
                                 "generatorExcludeFile", "generatorBrowseExclude", "generatorClearExclude");
    excludeCfg.toolTip = tr("既存の詰将棋問題集などを指定すると、収録済みの局面や類似手順を除外して新作を生成します。");
    m_ui.excludeFileRow = new FilePickerRow(excludeCfg, m_ui.retroFilesWidget);
    filesForm->addRow(tr("除外ファイル（任意）:"), m_ui.excludeFileRow);

    auto cpCfg = makeConfig(tr("再開するチェックポイントファイルを選択"), jsonFilter,
                            tr("未指定（途中保存しない）"),
                            "generatorCheckpointFile", "generatorBrowseCheckpoint", "generatorClearCheckpoint");
    cpCfg.saveDialogTitle = tr("チェックポイントの保存先を選択");
    cpCfg.saveMode = true;
    m_ui.checkpointFileRow = new FilePickerRow(cpCfg, m_ui.retroFilesWidget);
    m_ui.resumeCheckpoint = new QCheckBox(tr("途中保存から再開"), m_ui.checkpointFileRow);
    m_ui.resumeCheckpoint->setObjectName(QStringLiteral("generatorResumeCheckpoint"));
    m_ui.checkpointFileRow->addTrailingWidget(m_ui.resumeCheckpoint);
    filesForm->addRow(tr("チェックポイント（任意）:"), m_ui.checkpointFileRow);
}

void TsumeshogiGeneratorSettingsPanel::connectSignals()
{
    connect(m_ui.restoreDefaults, &QPushButton::clicked, this, &TsumeshogiGeneratorSettingsPanel::onRestoreDefaults);
    connect(m_ui.maxPositions, &QSpinBox::valueChanged, this, &TsumeshogiGeneratorSettingsPanel::maxPositionsChanged);
    connect(m_ui.help, &QToolButton::toggled, this, &TsumeshogiGeneratorSettingsPanel::toggleHelp);
    connect(m_ui.mode, &QComboBox::currentIndexChanged, this, &TsumeshogiGeneratorSettingsPanel::onModeChanged);
    connect(m_ui.checkpointFileRow, &FilePickerRow::cleared,
            this, &TsumeshogiGeneratorSettingsPanel::onCheckpointCleared);
    connect(m_ui.resumeCheckpoint, &QCheckBox::toggled,
            this, &TsumeshogiGeneratorSettingsPanel::onResumeCheckpointToggled);
}

// ============================================================
// 設定の保存と復元
// ============================================================

void TsumeshogiGeneratorSettingsPanel::bindSettings()
{
    m_conditionsForm.add(m_ui.mode, TsumeshogiSettings::tsumeshogiGeneratorMode);
    m_conditionsForm.add(m_ui.targetMoves, TsumeshogiSettings::tsumeshogiGeneratorTargetMoves);
    m_conditionsForm.add(m_ui.maxAttack, TsumeshogiSettings::tsumeshogiGeneratorMaxAttackPieces);
    m_conditionsForm.add(m_ui.maxDefend, TsumeshogiSettings::tsumeshogiGeneratorMaxDefendPieces);
    m_conditionsForm.add(m_ui.attackRange, TsumeshogiSettings::tsumeshogiGeneratorAttackRange);
    m_conditionsForm.add(m_ui.retroMaxAttack, TsumeshogiSettings::tsumeshogiGeneratorRetroMaxAttackPieces);
    m_conditionsForm.add(m_ui.retroMaxDefend, TsumeshogiSettings::tsumeshogiGeneratorRetroMaxDefendPieces);
    m_conditionsForm.add(m_ui.beamWidth, TsumeshogiSettings::tsumeshogiGeneratorBeamWidth);
    m_conditionsForm.add(m_ui.spliceIterations, TsumeshogiSettings::tsumeshogiGeneratorSpliceIterations);
    m_conditionsForm.add(m_ui.branchFactor, TsumeshogiSettings::tsumeshogiGeneratorBranchFactor);
    m_conditionsForm.add(m_ui.verifyBudget, TsumeshogiSettings::tsumeshogiGeneratorVerifyBudgetSec);
    m_conditionsForm.add(m_ui.timeout, TsumeshogiSettings::tsumeshogiGeneratorTimeoutSec);
    m_conditionsForm.add(m_ui.retroTimeout, TsumeshogiSettings::tsumeshogiGeneratorRetroTimeoutSec);
    m_conditionsForm.add(m_ui.spliceTimeout, TsumeshogiSettings::tsumeshogiGeneratorSpliceTimeoutSec);
    m_conditionsForm.add(m_ui.maxPositions, TsumeshogiSettings::tsumeshogiGeneratorMaxPositions);
    m_conditionsForm.add(m_ui.allowFinalAlternatives,
                         TsumeshogiSettings::tsumeshogiGeneratorAllowFinalMoveAlternatives);
    m_conditionsForm.add(m_ui.requireNoSurplus, TsumeshogiSettings::tsumeshogiGeneratorRequireNoSurplus);
    m_conditionsForm.add(m_ui.excludeSimilar, TsumeshogiSettings::tsumeshogiGeneratorExcludeSimilar);
    m_conditionsForm.add(m_ui.splicePreferZeroLoss, TsumeshogiSettings::tsumeshogiGeneratorSplicePreferZeroLoss);
    m_conditionsForm.add(m_ui.seedFileRow->lineEdit(), TsumeshogiSettings::tsumeshogiGeneratorSeedFile);
    m_conditionsForm.add(m_ui.spliceDonorFileRow->lineEdit(), TsumeshogiSettings::tsumeshogiGeneratorSpliceDonorFile);
    m_conditionsForm.add(m_ui.excludeFileRow->lineEdit(), TsumeshogiSettings::tsumeshogiGeneratorExcludeFile);
    m_conditionsForm.add(m_ui.checkpointFileRow->lineEdit(), TsumeshogiSettings::tsumeshogiGeneratorCheckpointFile);
    m_conditionsForm.add(m_ui.resumeCheckpoint, TsumeshogiSettings::tsumeshogiGeneratorResumeCheckpoint);
    m_displayForm.add(m_ui.help, TsumeshogiSettings::tsumeshogiGeneratorHelpExpanded);
}

void TsumeshogiGeneratorSettingsPanel::loadSettings()
{
    m_conditionsForm.load();
    m_displayForm.load();
    applyModeUi();
}

void TsumeshogiGeneratorSettingsPanel::saveSettings()
{
    m_engineSelector->saveSelection();
    m_conditionsForm.save();
    m_displayForm.save();
}

// ============================================================
// 欄の値
// ============================================================

TsumeshogiGeneratorSettingsPanel::Mode TsumeshogiGeneratorSettingsPanel::mode() const
{
    const int idx = m_ui.mode->currentIndex();
    if (idx == static_cast<int>(Mode::Retrograde)) return Mode::Retrograde;
    if (idx == static_cast<int>(Mode::Splice)) return Mode::Splice;
    return Mode::Random;
}

bool TsumeshogiGeneratorSettingsPanel::hasEngines() const
{
    return m_engineSelector->hasEngines();
}

bool TsumeshogiGeneratorSettingsPanel::isBuiltinEngineSelected() const
{
    return m_engineSelector->isBuiltinSelected();
}

std::optional<EngineEntry> TsumeshogiGeneratorSettingsPanel::selectedEngine() const
{
    return m_engineSelector->selected();
}

int TsumeshogiGeneratorSettingsPanel::maxPositions() const
{
    return m_ui.maxPositions->value();
}

bool TsumeshogiGeneratorSettingsPanel::isExpanded() const
{
    return m_ui.help->isChecked() || mode() != Mode::Random;
}

TsumeshogiGenerator::Settings TsumeshogiGeneratorSettingsPanel::randomSettings(
    const std::optional<EngineEntry>& engine) const
{
    TsumeshogiGenerator::Settings settings;
    if (engine) {
        settings.enginePath = engine->path;
        settings.engineName = engine->name;
    } else {
        settings.enginePath.clear();
        settings.engineName = tr("内蔵詰み探索（df-pn）");
    }
    settings.targetMoves = m_ui.targetMoves->value();
    settings.timeoutMs = m_ui.timeout->value() * 1000;
    settings.maxPositionsToFind = m_ui.maxPositions->value();
    settings.allowFinalMoveAlternatives = m_ui.allowFinalAlternatives->isChecked();
    settings.posGenSettings.maxAttackPieces = m_ui.maxAttack->value();
    settings.posGenSettings.maxDefendPieces = m_ui.maxDefend->value();
    settings.posGenSettings.attackRange = m_ui.attackRange->value();
    return settings;
}

TsumeGeneratorRunner::RetrogradeInput TsumeshogiGeneratorSettingsPanel::retrogradeInput(
    const std::optional<EngineEntry>& engine) const
{
    TsumeGeneratorRunner::RetrogradeInput input;
    auto& settings = input.settings;
    if (engine) {
        settings.enginePath = engine->path;
        settings.engineName = engine->name;
    } else {
        settings.enginePath.clear();
        settings.engineName = tr("内蔵詰み探索（df-pn）");
    }
    settings.targetMoves = m_ui.targetMoves->value();
    settings.maxPositionsToFind = m_ui.maxPositions->value();
    settings.maxAttackPieces = m_ui.retroMaxAttack->value();
    settings.maxDefendPieces = m_ui.retroMaxDefend->value();
    settings.beamWidth = m_ui.beamWidth->value();
    settings.branchFactor = m_ui.branchFactor->value();
    settings.stepTimeoutMs = m_ui.retroTimeout->value() * 1000;
    settings.verifyBudgetMs = static_cast<qint64>(m_ui.verifyBudget->value()) * 1000LL;
    settings.allowFinalMoveAlternatives = m_ui.allowFinalAlternatives->isChecked();
    settings.requireNoSurplus = m_ui.requireNoSurplus->isChecked();
    settings.excludeSimilar = m_ui.excludeSimilar->isChecked();
    settings.preferZeroLoss = m_ui.splicePreferZeroLoss->isChecked();
    settings.checkpointPath = m_ui.checkpointFileRow->path();
    settings.resumeFromCheckpoint = m_ui.resumeCheckpoint->isChecked();
    input.seedFilePath = m_ui.seedFileRow->path();
    input.donorFilePath = m_ui.spliceDonorFileRow->path();
    input.excludeFilePath = m_ui.excludeFileRow->path();
    return input;
}

TsumeGeneratorRunner::SpliceInput TsumeshogiGeneratorSettingsPanel::spliceInput() const
{
    TsumeGeneratorRunner::SpliceInput input;
    auto& config = input.config;
    config.targetMoves = m_ui.targetMoves->value();
    config.maxPositions = m_ui.maxPositions->value();
    config.iterations = m_ui.spliceIterations->value();
    config.verifyTimeoutMs = m_ui.spliceTimeout->value() * 1000;
    config.limits.maxAttackPieces = m_ui.retroMaxAttack->value();
    config.limits.maxDefendPieces = m_ui.retroMaxDefend->value();
    config.allowFinalMoveAlternatives = m_ui.allowFinalAlternatives->isChecked();
    config.requireNoSurplus = m_ui.requireNoSurplus->isChecked();
    config.excludeSimilar = m_ui.excludeSimilar->isChecked();
    config.preferZeroLoss = m_ui.splicePreferZeroLoss->isChecked();
    input.seedFilePath = m_ui.seedFileRow->path();
    input.donorFilePath = m_ui.spliceDonorFileRow->path();
    input.excludeFilePath = m_ui.excludeFileRow->path();
    return input;
}

// ============================================================
// 欄の状態
// ============================================================

void TsumeshogiGeneratorSettingsPanel::setRunning(bool running)
{
    m_running = running;
    m_ui.conditionsGroup->setEnabled(!running);
    updateEngineUi();
    if (!running) {
        onResumeCheckpointToggled(m_ui.resumeCheckpoint->isChecked());
    }
}

void TsumeshogiGeneratorSettingsPanel::refreshLayout()
{
    auto invalidateUpToSelf = [this](QWidget* start) {
        for (QWidget* w = start; w; w = w->parentWidget()) {
            if (QLayout* l = w->layout()) l->invalidate();
            w->updateGeometry();
            if (w == this) break;
        }
    };
    if (m_ui.helpText) invalidateUpToSelf(m_ui.helpText->parentWidget());
    if (m_ui.modeStack) invalidateUpToSelf(m_ui.modeStack);
    if (m_ui.conditionsGroup) invalidateUpToSelf(m_ui.conditionsGroup);
}

void TsumeshogiGeneratorSettingsPanel::updateEngineUi()
{
    const bool isSplice = (mode() == Mode::Splice);
    m_engineSelector->setEnabled(!m_running && !isSplice);
    if (isSplice) {
        m_ui.engineNote->setText(tr("手順接合モードでは内蔵詰み探索（df-pn）を使用して厳密証明します。"));
    } else if (m_engineSelector->isBuiltinSelected()) {
        m_ui.engineNote->setText(tr("内蔵詰み探索（df-pn）を使用します。外部エンジンなしですぐに生成できます。"));
    } else {
        m_ui.engineNote->setText(tr("最短手順を返す詰将棋エンジンを使用してください。"));
    }
}

void TsumeshogiGeneratorSettingsPanel::applyModeUi()
{
    const Mode current = mode();
    const bool isRetro = (current == Mode::Retrograde);
    const bool isSplice = (current == Mode::Splice);
    const bool isLong = isRetro || isSplice;

    m_ui.modeStack->setCurrentIndex(static_cast<int>(current));
    m_ui.modeStack->updateGeometry();
    m_ui.longModePieceRow->setVisible(isLong);
    m_ui.requireNoSurplus->setVisible(isLong);
    m_ui.excludeSimilar->setVisible(isLong);
    m_ui.splicePreferZeroLoss->setVisible(isLong);
    m_ui.retroFilesWidget->setVisible(isLong);
    m_ui.filesForm->setRowVisible(m_ui.spliceDonorFileRow, isLong);
    m_ui.filesForm->setRowVisible(m_ui.checkpointFileRow, isRetro);
    m_ui.seedFileLabel->setText(isSplice ? tr("種問題集ファイル（必須）:") : tr("種局面ファイル（任意）:"));
    m_ui.seedFileRow->lineEdit()->setPlaceholderText(
        isSplice ? tr("手順付き問題集（SFEN moves ...）を指定") : tr("未指定（0手詰み局面から自動生成）"));
    m_ui.seedFileRow->lineEdit()->setToolTip(
        isSplice ? tr("手順接合の土台となる手順付き問題集ファイル（SFEN moves ... 形式）を指定します。")
                 : tr("成長の出発点となる種局面ファイルです（SFEN または SFEN moves ...）。手順付きの行は自動的にエクソン辞書にも登録されます。"));
    m_ui.spliceDonorFileRow->lineEdit()->setPlaceholderText(
        isSplice ? tr("未指定（種問題集を部品辞書として共用）")
                 : tr("未指定（種局面の手順付き行を部品辞書に利用）"));

    updateEngineUi();
    onResumeCheckpointToggled(m_ui.resumeCheckpoint->isChecked());
}

void TsumeshogiGeneratorSettingsPanel::onModeChanged(int /*index*/)
{
    applyModeUi();
    emit contentHeightChanged();
}

void TsumeshogiGeneratorSettingsPanel::onEngineSelectionChanged()
{
    updateEngineUi();
}

void TsumeshogiGeneratorSettingsPanel::onCheckpointCleared()
{
    m_ui.resumeCheckpoint->setChecked(false);
}

void TsumeshogiGeneratorSettingsPanel::onResumeCheckpointToggled(bool checked)
{
    m_ui.checkpointFileRow->setSaveMode(!checked);
    m_ui.seedFileRow->setEditable(!m_running && (mode() != Mode::Retrograde || !checked));
}

void TsumeshogiGeneratorSettingsPanel::onRestoreDefaults()
{
    if (m_running) return;
    m_conditionsForm.reset();
    applyModeUi();
    emit contentHeightChanged();
}

void TsumeshogiGeneratorSettingsPanel::toggleHelp(bool visible)
{
    m_ui.helpText->setVisible(visible);
    m_ui.help->setArrowType(visible ? Qt::DownArrow : Qt::RightArrow);
    emit contentHeightChanged();
}

void TsumeshogiGeneratorSettingsPanel::showEngineSettingsDialog(const EngineEntry& engine)
{
    ChangeEngineSettingsDialog::showFor(engine, window());
}
