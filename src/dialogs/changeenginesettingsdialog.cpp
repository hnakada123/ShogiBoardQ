/// @file changeenginesettingsdialog.cpp
/// @brief エンジン設定変更ダイアログクラスの実装

#include "changeenginesettingsdialog.h"
#include "dialogfontscale.h"
#include "dialogutils.h"
#include "enginesettingsoptionhandler.h"
#include "enginedialogsettings.h"
#include "engineprofilestore.h"
#include "apptheme.h"
#include "ui_changeenginesettingsdialog.h"

#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>

namespace {
constexpr QSize kMinimumSize{400, 300};
} // namespace

// 将棋エンジンの設定を変更するダイアログ
ChangeEngineSettingsDialog::ChangeEngineSettingsDialog(const EngineEntry& engine,
                                                       QWidget* parent)
    : ChangeEngineSettingsDialog(engine, SystemSpecDetector::detect(), parent)
{
}

ChangeEngineSettingsDialog::ChangeEngineSettingsDialog(const EngineEntry& engine,
                                                       const SystemSpec& systemSpec,
                                                       QWidget* parent)
    : AppDialog(parent)
    , ui(std::make_unique<Ui::ChangeEngineSettingsDialog>())
    , m_optionHandler(std::make_unique<EngineSettingsOptionHandler>(this))   // 所有は unique_ptr だけ（QObject の親にしない）
    , m_systemSpec(systemSpec)
{
    ui->setupUi(this);
    m_optionHandler->setEngineName(engine.name);
    m_optionHandler->setEngineAuthor(engine.author);
    // 保存されているオプションを読み、設定する画面を作る
    m_optionHandler->readEngineOptions();
    createOptionWidgets();
}

ChangeEngineSettingsDialog::~ChangeEngineSettingsDialog() = default;

void ChangeEngineSettingsDialog::showFor(const EngineEntry& engine, QWidget* parent)
{
    ChangeEngineSettingsDialog dialog(engine, parent);
    dialog.exec();
}

// エンジンオプションに基づいてUIコンポーネントを作成して配置する。
void ChangeEngineSettingsDialog::createOptionWidgets()
{
    // 設定画面の上部にエンジン名と作者名を表示する。
    QString headerText = m_optionHandler->engineName();
    if (!m_optionHandler->engineAuthor().isEmpty()) {
        headerText += tr("\n作者: %1").arg(m_optionHandler->engineAuthor());
    }
    ui->label->setTextFormat(Qt::PlainText);   // エンジンが名乗った名前・作者を HTML として読まない
    ui->label->setText(headerText);
    ui->label->setStyleSheet(
        "QLabel { background-color: transparent; padding: 8px; "
        "font-weight: bold; color: #333333; }");

    // 画面レイアウトを作成する。
    QVBoxLayout* optionWidgetsLayout = new QVBoxLayout;

    createResourceAdvisorWidgets(optionWidgetsLayout);
    createPonderWidgets(optionWidgetsLayout);

    // ハンドラにオプションウィジェットの生成を委譲する。
    m_optionHandler->buildOptionWidgets(optionWidgetsLayout);

    connect(m_optionHandler.get(), &EngineSettingsOptionHandler::optionValuesChanged,
            this, &ChangeEngineSettingsDialog::onOptionValuesChanged);
    connect(m_ponderEnabled, &QCheckBox::toggled,
            this, &ChangeEngineSettingsDialog::onOptionValuesChanged);

    updateRecommendationPreview();
    updateResourceWarnings();

    // レイアウトを上部に配置するためにスペーサーを追加（setAlignmentは水平方向の拡張を制限するため使用しない）
    optionWidgetsLayout->addStretch();

    // ダイアログのスクロールアリアのウィジェットにレイアウトをセットする。
    ui->scrollAreaWidgetContents->setLayout(optionWidgetsLayout);
    ui->scrollArea->setWidget(ui->scrollAreaWidgetContents);

    // ダイアログの最後に適用ボタンを表示する。
    ui->buttonBox->button(QDialogButtonBox::Ok)->setText(tr("適用"));

    // "既定値に戻す"ボタンが押された場合、全てのオプションを既定値に戻す。
    connect(ui->restoreButton, &QPushButton::clicked, this, &ChangeEngineSettingsDialog::restoreDefaultSettings);

    // "適用"ボタンが押された場合、全てのオプションの設定を保存してエンジン設定ダイアログを終了する。
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &ChangeEngineSettingsDialog::saveEngineSettings);

    // "Cancel"ボタンが押された場合、エンジン設定ダイアログを保存せずに終了する。
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // ボタンスタイルを適用
    AppTheme::setRole(ui->restoreButton, AppTheme::Role::SecondaryAction);

    // ダイアログの最小サイズを設定（リサイズ可能にする）
    this->setMinimumSize(kMinimumSize);

    // 文字の大きさ（作ったオプションの部品を含む）と、閉じたときに保存する大きさ
    DialogFontScale::Options fontOptions;
    fontOptions.maxSize = 20;
    fontOptions.decrease = ui->fontDecreaseButton;
    fontOptions.increase = ui->fontIncreaseButton;
    fontOptions.size = EngineDialogSettings::engineSettingsDialogSize;
    setupFontScale(EngineDialogSettings::engineSettingsFontSize, fontOptions);
}

void ChangeEngineSettingsDialog::createResourceAdvisorWidgets(QVBoxLayout* layout)
{
    auto* group = new QGroupBox(tr("PCスペックとおすすめ設定"), this);
    group->setObjectName(QStringLiteral("pcSpecAdvisorGroupBox"));
    auto* groupLayout = new QVBoxLayout(group);

    m_detectedSpecLabel = DialogUtils::wrappedLabel(EngineResourceAdvisor::formatSpecSummary(m_systemSpec), group);
    m_detectedSpecLabel->setObjectName(QStringLiteral("detectedSpecLabel"));
    AppTheme::setRole(m_detectedSpecLabel, AppTheme::Role::InfoBanner);
    groupLayout->addWidget(m_detectedSpecLabel);

    const bool hasManaged = EngineResourceAdvisor::hasManagedOptions(m_optionHandler->options());
    if (!hasManaged) {
        QLabel* notice = DialogUtils::wrappedLabel(
            tr("このエンジンには自動提案の対象となるCPU・メモリ設定オプションがありません。"), group);
        notice->setObjectName(QStringLiteral("noManagedOptionsLabel"));
        AppTheme::setRole(notice, AppTheme::Role::MutedText);
        groupLayout->addWidget(notice);
        layout->addWidget(group);
        return;
    }

    auto* controlRow = new QHBoxLayout;
    auto* profileLabel = new QLabel(tr("用途:"), group);
    profileLabel->setTextFormat(Qt::PlainText);

    m_resourceProfileCombo = new QComboBox(group);
    m_resourceProfileCombo->setObjectName(QStringLiteral("resourceProfileComboBox"));
    m_resourceProfileCombo->setAccessibleName(tr("おすすめ設定の用途"));
    m_resourceProfileCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_resourceProfileCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_resourceProfileCombo->setMinimumContentsLength(14);
    m_optionHandler->installWheelGuard(m_resourceProfileCombo);
    for (const EngineResourceProfile profile :
         {EngineResourceProfile::Balanced, EngineResourceProfile::Performance, EngineResourceProfile::Light}) {
        m_resourceProfileCombo->addItem(EngineResourceAdvisor::profileDisplayName(profile),
                                        EngineResourceAdvisor::profileKey(profile));
    }
    const QString savedKey = EngineResourceAdvisor::profileKey(
        EngineResourceAdvisor::profileFromKey(EngineDialogSettings::engineResourceProfile()));
    const int savedIndex = m_resourceProfileCombo->findData(savedKey);
    if (savedIndex >= 0) {
        const QSignalBlocker blocker(m_resourceProfileCombo);
        m_resourceProfileCombo->setCurrentIndex(savedIndex);
    }
    profileLabel->setBuddy(m_resourceProfileCombo);

    m_applyRecommendedButton = new QPushButton(tr("おすすめ設定を適用"), group);
    m_applyRecommendedButton->setObjectName(QStringLiteral("applyRecommendedButton"));
    m_applyRecommendedButton->setAutoDefault(false);
    AppTheme::setRole(m_applyRecommendedButton, AppTheme::Role::SecondaryAction);

    controlRow->addWidget(profileLabel);
    controlRow->addWidget(m_resourceProfileCombo, 1);
    controlRow->addWidget(m_applyRecommendedButton);
    groupLayout->addLayout(controlRow);

    m_recommendationPreviewLabel = DialogUtils::wrappedLabel(QString(), group);
    m_recommendationPreviewLabel->setObjectName(QStringLiteral("recommendationPreviewLabel"));
    AppTheme::setRole(m_recommendationPreviewLabel, AppTheme::Role::MutedText);
    groupLayout->addWidget(m_recommendationPreviewLabel);

    m_resourceWarningBanner = DialogUtils::wrappedLabel(QString(), group);
    m_resourceWarningBanner->setObjectName(QStringLiteral("resourceWarningBanner"));
    // 初回ポリッシュ時にバナーの padding を確定させるため、非表示のうちにバナー役割を付与しておく
    AppTheme::setRole(m_resourceWarningBanner, AppTheme::Role::WarningBanner);
    m_resourceWarningBanner->setVisible(false);
    groupLayout->addWidget(m_resourceWarningBanner);

    connect(m_resourceProfileCombo, &QComboBox::currentIndexChanged,
            this, &ChangeEngineSettingsDialog::onResourceProfileChanged);
    connect(m_applyRecommendedButton, &QPushButton::clicked,
            this, &ChangeEngineSettingsDialog::applyRecommendedSettings);

    layout->addWidget(group);
}

void ChangeEngineSettingsDialog::createPonderWidgets(QVBoxLayout* layout)
{
    const auto prefs = EngineProfileStore::loadPonder(m_optionHandler->engineName());
    m_defaultPonderEnabled = prefs.defaultEnabled;
    auto* group = new QGroupBox(tr("先読み"), this);
    auto* groupLayout = new QVBoxLayout(group);
    m_ponderEnabled = new QCheckBox(tr("相手の手番中に先読みする"), group);
    m_ponderEnabled->setObjectName(QStringLiteral("ponderEnabledCheckBox"));
    m_ponderEnabled->setChecked(prefs.enabled);
    m_ponderEnabled->setToolTip(tr("先読みに対応したエンジンで、予測した相手の指し手をもとに思考します。"));
    groupLayout->addWidget(m_ponderEnabled);

    m_sendUnreportedPonder = new QCheckBox(tr("未報告のUSI_Ponderにも設定を送信する"), group);
    m_sendUnreportedPonder->setObjectName(QStringLiteral("sendUnreportedPonderCheckBox"));
    m_sendUnreportedPonder->setChecked(prefs.sendUnreportedOption);
    m_sendUnreportedPonder->setToolTip(tr("通常は有効にしてください。未対応オプションのエラーが出るエンジンでは無効にします。無効にしてもGUIによる先読みは利用できます。"));
    groupLayout->addWidget(m_sendUnreportedPonder);
    layout->addWidget(group);
}

EngineResourceProfile ChangeEngineSettingsDialog::selectedResourceProfile() const
{
    if (!m_resourceProfileCombo) return EngineResourceProfile::Balanced;
    return EngineResourceAdvisor::profileFromKey(m_resourceProfileCombo->currentData().toString());
}

void ChangeEngineSettingsDialog::updateRecommendationPreview()
{
    if (!m_recommendationPreviewLabel || !m_applyRecommendedButton) return;

    const QList<OptionRecommendation> recommendations =
        EngineResourceAdvisor::recommend(m_systemSpec, m_optionHandler->options(), selectedResourceProfile());
    const bool hasRecommendations = !recommendations.isEmpty();
    m_applyRecommendedButton->setEnabled(hasRecommendations);
    if (m_resourceProfileCombo) m_resourceProfileCombo->setEnabled(hasRecommendations);

    const QString text = hasRecommendations
        ? EngineResourceAdvisor::formatRecommendationSummary(recommendations)
        : tr("PCスペックを取得できなかったため、おすすめ設定を算出できません。");
    DialogUtils::setWrappedText(m_recommendationPreviewLabel, text);
    DialogUtils::fitWrappedLabels(this);
}

void ChangeEngineSettingsDialog::updateResourceWarnings()
{
    if (!m_resourceWarningBanner) return;

    const bool ponder = m_ponderEnabled && m_ponderEnabled->isChecked();
    const ResourceAssessment assessment = EngineResourceAdvisor::evaluate(
        m_systemSpec, m_optionHandler->options(), m_optionHandler->currentSpinValues(), ponder);

    bool changed = m_optionHandler->setOptionWarnings(assessment.optionFindings);

    if (assessment.maxSeverity == ResourceSeverity::Ok || assessment.summaryFindings.isEmpty()) {
        if (!m_resourceWarningBanner->text().isEmpty()) {
            DialogUtils::setWrappedText(m_resourceWarningBanner, QString());
            changed = true;
        }
        if (m_resourceWarningBanner->isVisible()) {
            m_resourceWarningBanner->setVisible(false);
            changed = true;
        }
    } else {
        const AppTheme::Role role = (assessment.maxSeverity == ResourceSeverity::Danger)
            ? AppTheme::Role::ErrorBanner
            : AppTheme::Role::WarningBanner;
        if (AppTheme::roleOf(m_resourceWarningBanner) != role) {
            AppTheme::setRole(m_resourceWarningBanner, role);
            changed = true;
        }

        QStringList lines;
        lines.reserve(assessment.summaryFindings.size());
        const bool bullet = assessment.summaryFindings.size() > 1;
        for (const ResourceFinding& finding : assessment.summaryFindings) {
            lines.append(bullet ? tr("・%1").arg(finding.message) : finding.message);
        }
        const QString bannerText = lines.join(QLatin1Char('\n'));
        if (m_resourceWarningBanner->text() != bannerText) {
            DialogUtils::setWrappedText(m_resourceWarningBanner, bannerText);
            changed = true;
        }
        if (!m_resourceWarningBanner->isVisible()) {
            m_resourceWarningBanner->setVisible(true);
            changed = true;
        }
    }

    if (changed) DialogUtils::fitWrappedLabels(this);
}

void ChangeEngineSettingsDialog::onResourceProfileChanged()
{
    EngineDialogSettings::engineResourceProfile.set(
        EngineResourceAdvisor::profileKey(selectedResourceProfile()));
    updateRecommendationPreview();
}

void ChangeEngineSettingsDialog::applyRecommendedSettings()
{
    const QList<OptionRecommendation> recommendations =
        EngineResourceAdvisor::recommend(m_systemSpec, m_optionHandler->options(), selectedResourceProfile());
    if (recommendations.isEmpty()) return;

    QHash<QString, QString> values;
    values.reserve(recommendations.size());
    for (const OptionRecommendation& rec : recommendations) {
        values.insert(rec.optionName, QString::number(rec.recommendedValue));
    }
    m_optionHandler->applyOptionValues(values);
}

void ChangeEngineSettingsDialog::onOptionValuesChanged()
{
    updateResourceWarnings();
}

void ChangeEngineSettingsDialog::saveEngineSettings()
{
    m_optionHandler->commitPendingEdits();
    updateResourceWarnings();

    const bool ponder = m_ponderEnabled && m_ponderEnabled->isChecked();
    const ResourceAssessment assessment = EngineResourceAdvisor::evaluate(
        m_systemSpec, m_optionHandler->options(), m_optionHandler->currentSpinValues(), ponder);
    if (assessment.maxSeverity == ResourceSeverity::Danger) {
        const QString message = EngineResourceAdvisor::formatConfirmMessage(assessment);
        if (!DialogUtils::confirmAction(this, tr("PCスペック上限の超過警告"), message,
                                        tr("このまま適用"), QMessageBox::Warning)) {
            return;
        }
    }

    m_optionHandler->writeEngineOptions();
    EngineProfileStore::savePonder(m_optionHandler->engineName(), m_ponderEnabled->isChecked(),
                                   m_sendUnreportedPonder->isChecked());
    accept();
}

void ChangeEngineSettingsDialog::restoreDefaultSettings()
{
    m_optionHandler->restoreDefaultOptions();
    m_ponderEnabled->setChecked(m_defaultPonderEnabled);
    m_sendUnreportedPonder->setChecked(EngineProfileStore::PonderPreferences{}.sendUnreportedOption);
    updateResourceWarnings();
}
