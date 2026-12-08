/// @file changeenginesettingsdialog.cpp
/// @brief エンジン設定変更ダイアログクラスの実装

#include "changeenginesettingsdialog.h"
#include "dialogfontscale.h"
#include "dialogutils.h"
#include "enginerecommendationpanel.h"
#include "enginesettingschangesbar.h"
#include "enginesettingsoptionhandler.h"
#include "enginedialogsettings.h"
#include "engineprofilestore.h"
#include "apptheme.h"
#include "ui_changeenginesettingsdialog.h"

#include <QCheckBox>
#include <QGroupBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

namespace {
constexpr QSize kMinimumSize{400, 300};

/// 行へ送るとき、行の上に残す高さ（区分の見出しも見えるように）
constexpr int kRevealMargin = 56;

/// 帯の札に入れる値の長さの上限（長いパスは中を省く）
constexpr qsizetype kChipValueMaxLength = 24;

QString shortValue(const QString& text)
{
    if (text.size() <= kChipValueMaxLength) return text;
    const qsizetype half = (kChipValueMaxLength - 1) / 2;
    return text.left(half) + QStringLiteral("…") + text.right(kChipValueMaxLength - 1 - half);
}

int countFindings(const ResourceAssessment& assessment, ResourceSeverity severity)
{
    int count = 0;
    for (const ResourceFinding& finding : assessment.summaryFindings) {
        if (finding.severity == severity) ++count;
    }
    return count;
}

/// 帯の案内の文（危険があれば確認のダイアログ、なければ変わった理由と保存のしかた）
QString changesMessage(const QList<EngineSettingsOptionHandler::OptionChange>& changes,
                       const std::optional<EngineResourceProfile>& appliedProfile, int dangerCount, int cautionCount)
{
    if (dangerCount > 0) {
        return ChangeEngineSettingsDialog::tr(
            "PCの上限を超える値があります。このまま「適用」を押すと確認のダイアログが出ます。");
    }
    if (changes.isEmpty()) {
        return cautionCount > 0
            ? ChangeEngineSettingsDialog::tr("PCの余力が少なくなる値があります。該当する項目の注意を確認してください。")
            : QString();
    }
    const auto allFrom = [&changes](EngineSettingsOptionHandler::ChangeOrigin origin) {
        for (const auto& change : changes) {
            if (change.origin != origin) return false;
        }
        return true;
    };
    if (appliedProfile && *appliedProfile != EngineResourceProfile::Default
        && allFrom(EngineSettingsOptionHandler::ChangeOrigin::Recommended)) {
        return ChangeEngineSettingsDialog::tr("「%1」のおすすめ設定で変わった項目です。「適用」を押すと保存されます。")
            .arg(EngineResourceAdvisor::profileDisplayName(*appliedProfile));
    }
    if (allFrom(EngineSettingsOptionHandler::ChangeOrigin::Defaults)) {
        return ChangeEngineSettingsDialog::tr("既定値に戻した項目です。「適用」を押すと保存されます。");
    }
    return ChangeEngineSettingsDialog::tr("「適用」を押すと保存されます。キャンセルすると変更は破棄されます。");
}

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

    m_recommendationPanel = new EngineRecommendationPanel(m_systemSpec, m_optionHandler->options(), this);
    optionWidgetsLayout->addWidget(m_recommendationPanel);
    createPonderWidgets(optionWidgetsLayout);

    // ハンドラにオプションウィジェットの生成を委譲する。
    m_optionHandler->buildOptionWidgets(optionWidgetsLayout);

    // レイアウトを上部に配置するためにスペーサーを追加（setAlignmentは水平方向の拡張を制限するため使用しない）
    optionWidgetsLayout->addStretch();

    // ダイアログのスクロールアリアのウィジェットにレイアウトをセットする。
    ui->scrollAreaWidgetContents->setLayout(optionWidgetsLayout);
    ui->scrollArea->setWidget(ui->scrollAreaWidgetContents);

    createChangesBar();

    connect(m_optionHandler.get(), &EngineSettingsOptionHandler::optionValuesChanged,
            this, &ChangeEngineSettingsDialog::onOptionValuesChanged);
    connect(m_ponderEnabled, &QCheckBox::toggled,
            this, &ChangeEngineSettingsDialog::onOptionValuesChanged);
    connect(m_recommendationPanel, &EngineRecommendationPanel::applyRequested,
            this, &ChangeEngineSettingsDialog::onApplyRecommended);

    // "既定値に戻す"ボタンが押された場合、全てのオプションを既定値に戻す。
    connect(ui->restoreButton, &QPushButton::clicked, this, &ChangeEngineSettingsDialog::restoreDefaultSettings);

    // "適用"ボタンが押された場合、全てのオプションの設定を保存してエンジン設定ダイアログを終了する。
    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &ChangeEngineSettingsDialog::saveEngineSettings);

    // "Cancel"ボタンが押された場合、エンジン設定ダイアログを保存せずに終了する。
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // ボタンスタイルを適用
    AppTheme::setRole(ui->restoreButton, AppTheme::Role::SecondaryAction);
    // 決定ボタンは、文字の大きさが変わったら幅を決め直す（「適用」は件数を足すと長くなる）
    const auto dialogButtons = ui->buttonBox->buttons();
    for (QAbstractButton* button : dialogButtons) button->installEventFilter(this);
    // スクロールの領域は中身の最小の幅を数えないので、中身の配置が変わるたびに最小の幅を合わせる。
    // 中身の大きさの変化はビューポートに知らされる（隠した行を出し直したときは、中身には知らせが来ない）
    ui->scrollAreaWidgetContents->installEventFilter(this);
    ui->scrollArea->viewport()->installEventFilter(this);

    updateChangeState();
    fitScrollAreaWidth();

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

void ChangeEngineSettingsDialog::createChangesBar()
{
    // 未保存の変更の帯は、スクロールの領域の外（決定ボタンの上）に置き、変わった行が画面の外でも見えるようにする
    QStringList names;
    for (const EngineOption& option : m_optionHandler->options()) {
        if (!EngineProfileStore::isPonderOption(option.name)) names.append(option.name);
    }
    m_changesBar = new EngineSettingsChangesBar(names, this);
    ui->mainDialogLayout->insertWidget(ui->mainDialogLayout->indexOf(ui->scrollArea) + 1, m_changesBar);

    connect(m_changesBar, &EngineSettingsChangesBar::revertAllRequested,
            this, &ChangeEngineSettingsDialog::onRevertAll);
    connect(m_changesBar, &EngineSettingsChangesBar::onlyChangedToggled,
            this, &ChangeEngineSettingsDialog::onOnlyChangedToggled);
    connect(m_changesBar, &EngineSettingsChangesBar::optionRequested,
            this, &ChangeEngineSettingsDialog::onShowOption);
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

ResourceAssessment ChangeEngineSettingsDialog::currentAssessment() const
{
    const bool ponder = m_ponderEnabled && m_ponderEnabled->isChecked();
    return EngineResourceAdvisor::evaluate(
        m_systemSpec, m_optionHandler->options(), m_optionHandler->currentSpinValues(), ponder);
}

void ChangeEngineSettingsDialog::updateChangeState()
{
    const ResourceAssessment assessment = currentAssessment();
    m_optionHandler->setOptionWarnings(assessment.optionFindings);
    m_recommendationPanel->setCurrentValues(m_optionHandler->currentSpinValues());

    const QList<EngineSettingsOptionHandler::OptionChange> changes = m_optionHandler->changes();
    if (changes.isEmpty()) {
        m_appliedProfile.reset();
        // 変わった項目がなくなったら、すべての項目を出す
        if (m_changesBar->onlyChangedShown()) m_changesBar->setOnlyChangedShown(false);
    }

    EngineSettingsChangesBar::State state;
    QStringList changedNames;
    for (const auto& change : changes) {
        state.changes.append({change.optionName, shortValue(change.previousText), shortValue(change.currentText)});
        changedNames.append(change.optionName);
    }
    for (const EngineOption& option : m_optionHandler->options()) {
        if (assessment.optionFindings.contains(option.name) && !changedNames.contains(option.name)) {
            state.warnedOptions.append(option.name);
        }
    }
    state.dangerCount = countFindings(assessment, ResourceSeverity::Danger);
    state.cautionCount = countFindings(assessment, ResourceSeverity::Caution);
    state.message = changesMessage(changes, m_appliedProfile, state.dangerCount, state.cautionCount);
    m_changesBar->setState(state);

    ui->buttonBox->button(QDialogButtonBox::Ok)->setText(
        changes.isEmpty() ? tr("適用") : tr("適用（%1件）").arg(changes.size()));
    fitDialogButtons();

    DialogUtils::fitWrappedLabels(this);
}

void ChangeEngineSettingsDialog::fitDialogButtons()
{
    // ボタンのスタイルシートの min-width は部品の最小の幅として入り、配置はそれより文の幅を優先しない。
    // 長い文（件数を足した「適用」・日本語の「キャンセル(C)」）がダイアログを縮めたときに切れないよう、
    // 文に要る幅を最小の幅にする
    const auto buttons = ui->buttonBox->buttons();
    for (QAbstractButton* button : buttons) button->setMinimumWidth(button->sizeHint().width());
}

void ChangeEngineSettingsDialog::fitScrollAreaWidth()
{
    // 横にスクロールさせず、入力欄の右端が切れないよう、ダイアログの最小の幅に中身の最小の幅を数えさせる
    m_scrollWidthPending = false;
    const int needed = ui->scrollAreaWidgetContents->minimumSizeHint().width()
        + ui->scrollArea->verticalScrollBar()->sizeHint().width() + 2 * ui->scrollArea->frameWidth();
    if (ui->scrollArea->minimumWidth() != needed) ui->scrollArea->setMinimumWidth(needed);
}

bool ChangeEngineSettingsDialog::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::FontChange && watched->parent() == ui->buttonBox) {
        // ボタンが新しい書体で大きさを測り直した後に決める
        QTimer::singleShot(0, this, &ChangeEngineSettingsDialog::fitDialogButtons);
    }
    // 表示するときはスタイルが部品の大きさを決め直すが、配置は知らせ（LayoutRequest）を通さずに決まるので、表示でも測る
    if ((watched == ui->scrollAreaWidgetContents || watched == ui->scrollArea->viewport())
        && (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Show) && !m_scrollWidthPending) {
        m_scrollWidthPending = true;
        QTimer::singleShot(0, this, &ChangeEngineSettingsDialog::fitScrollAreaWidth);
    }
    return AppDialog::eventFilter(watched, event);
}

void ChangeEngineSettingsDialog::onOptionValuesChanged()
{
    updateChangeState();
}

void ChangeEngineSettingsDialog::onApplyRecommended(EngineResourceProfile profile,
                                                    const QHash<QString, QString>& values)
{
    m_appliedProfile = profile;
    m_optionHandler->applyOptionValues(values, profile == EngineResourceProfile::Default
                                                   ? EngineSettingsOptionHandler::ChangeOrigin::Defaults
                                                   : EngineSettingsOptionHandler::ChangeOrigin::Recommended);
    // 変わった行が画面の外にあれば、配置が決まってから見える位置まで送る
    QTimer::singleShot(0, this, &ChangeEngineSettingsDialog::scrollToFirstChange);
}

void ChangeEngineSettingsDialog::scrollToFirstChange()
{
    const QList<EngineSettingsOptionHandler::OptionChange> changes = m_optionHandler->changes();
    if (changes.isEmpty()) return;
    scrollToRow(m_optionHandler->revealOption(changes.first().optionName));
}

void ChangeEngineSettingsDialog::scrollToRow(QWidget* row)
{
    if (!row) return;
    DialogUtils::refreshLayouts(ui->scrollAreaWidgetContents);
    QScrollBar* bar = ui->scrollArea->verticalScrollBar();
    const int rowTop = row->mapTo(ui->scrollAreaWidgetContents, QPoint(0, 0)).y();
    const int viewTop = bar->value();
    const int viewHeight = ui->scrollArea->viewport()->height();
    if (rowTop >= viewTop && rowTop + row->height() <= viewTop + viewHeight) return;
    bar->setValue(qMax(0, rowTop - kRevealMargin));
}

void ChangeEngineSettingsDialog::onRevertAll()
{
    m_optionHandler->revertAllOptions();
}

void ChangeEngineSettingsDialog::onOnlyChangedToggled(bool checked)
{
    m_optionHandler->setOnlyChangedVisible(checked);
    DialogUtils::fitWrappedLabels(this);
    if (checked) QTimer::singleShot(0, this, &ChangeEngineSettingsDialog::scrollToFirstChange);
}

void ChangeEngineSettingsDialog::onShowOption(const QString& optionName)
{
    EngineOptionRow* row = m_optionHandler->revealOption(optionName);
    if (!row) return;
    scrollToRow(row);
    row->focusEditor();
}

void ChangeEngineSettingsDialog::saveEngineSettings()
{
    m_optionHandler->commitPendingEdits();
    updateChangeState();

    const ResourceAssessment assessment = currentAssessment();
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
}
