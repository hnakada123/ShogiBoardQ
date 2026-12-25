/// @file josekibookdrillsetupdialog.cpp
/// @brief 開いている定跡ファイルから暗記ドリルを始めるための条件設定ダイアログ実装

#include "josekibookdrillsetupdialog.h"

#include "apptheme.h"
#include "dialogfontscale.h"
#include "dialoglayout.h"
#include "josekibooksession.h"
#include "josekisettings.h"
#include "sfenutils.h"
#include "shogiposition.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

std::optional<JosekiBookDrillSetupDialog::Drill> JosekiBookDrillSetupDialog::ask(
    const JosekiBookSession& book, const QString& currentSfen, QWidget* parent)
{
    if (book.isEmpty()) return std::nullopt;
    // 条件を選ぶ間に定跡が変わっても、尋ねたときの定跡から出題する
    const JosekiBookView snapshot = book.snapshot();
    JosekiBookDrillSetupDialog setup(snapshot, QFileInfo(book.filePath()).fileName(), currentSfen, parent);
    if (setup.exec() != QDialog::Accepted) return std::nullopt;
    return Drill{std::make_unique<JosekiBookStudySource>(snapshot, setup.selectedOptions()),
                 setup.selectedReplyMode()};
}

JosekiBookDrillSetupDialog::JosekiBookDrillSetupDialog(JosekiBookView book, const QString& bookTitle,
                                                       const QString& currentSfen, QWidget* parent)
    : AppDialog(parent)
    , m_book(std::move(book))
    , m_bookTitle(bookTitle)
    , m_currentSfen(currentSfen)
{
    setObjectName(QStringLiteral("josekiBookDrillSetupDialog"));
    setWindowTitle(tr("定跡ファイルから暗記練習"));

    buildUi();
    loadSettings();
    onConditionChanged();
}

void JosekiBookDrillSetupDialog::buildUi()
{
    QVBoxLayout* root = contentLayout();

    m_bookTitleLabel = DialogUtils::wrappedLabel(
        tr("対象定跡: %1").arg(m_bookTitle.isEmpty() ? tr("開いている定跡") : m_bookTitle), this);
    QFont bold = m_bookTitleLabel->font();
    bold.setBold(true);
    m_bookTitleLabel->setFont(bold);
    root->addWidget(m_bookTitleLabel);

    buildFilterForm(root);

    // 条件プレビュー枠
    auto* previewFrame = new QFrame(this);
    AppTheme::setRole(previewFrame, AppTheme::Role::InfoBanner);
    auto* previewLayout = new QVBoxLayout(previewFrame);
    previewLayout->setContentsMargins(10, 8, 10, 8);
    m_previewLabel = DialogUtils::wrappedLabel(QString(), previewFrame);
    m_previewLabel->setObjectName(QStringLiteral("bookDrillPreviewLabel"));
    previewLayout->addWidget(m_previewLabel);
    root->addWidget(previewFrame);

    root->addStretch();
    buildFooter(root);
    standardizeAppearance();
}

void JosekiBookDrillSetupDialog::buildFilterForm(QVBoxLayout* root)
{
    auto* form = new QFormLayout();
    form->setSpacing(8);

    // 起点局面
    auto* startBox = new QWidget(this);
    auto* startRow = new QHBoxLayout(startBox);
    startRow->setContentsMargins(0, 0, 0, 0);
    startRow->setSpacing(12);
    m_startHirateRadio = new QRadioButton(tr("平手初期局面"), startBox);
    m_startHirateRadio->setObjectName(QStringLiteral("bookDrillStartHirate"));
    m_startCurrentRadio = new QRadioButton(tr("現在の局面"), startBox);
    m_startCurrentRadio->setObjectName(QStringLiteral("bookDrillStartCurrent"));
    const bool hasCurrent = !m_currentSfen.isEmpty() && Position::fromSfen(m_currentSfen).has_value();
    m_startCurrentRadio->setEnabled(hasCurrent);
    if (hasCurrent && m_currentSfen != SfenUtils::hirateSfen()) {
        m_startCurrentRadio->setChecked(true);
    } else {
        m_startHirateRadio->setChecked(true);
    }
    connect(m_startHirateRadio, &QRadioButton::toggled, this, &JosekiBookDrillSetupDialog::onConditionChanged);
    connect(m_startCurrentRadio, &QRadioButton::toggled, this, &JosekiBookDrillSetupDialog::onConditionChanged);
    startRow->addWidget(m_startHirateRadio);
    startRow->addWidget(m_startCurrentRadio);
    startRow->addStretch();
    form->addRow(tr("開始局面:"), startBox);

    // 学習者手番
    m_sideCombo = new QComboBox(this);
    m_sideCombo->setObjectName(QStringLiteral("bookDrillSideCombo"));
    m_sideCombo->addItem(tr("先手番"), 0);
    m_sideCombo->addItem(tr("後手番"), 1);
    connect(m_sideCombo, &QComboBox::currentIndexChanged, this, &JosekiBookDrillSetupDialog::onConditionChanged);
    form->addRow(tr("自分の手番:"), m_sideCombo);

    // 最大手数
    m_maxPlySpin = new QSpinBox(this);
    m_maxPlySpin->setObjectName(QStringLiteral("bookDrillMaxPlySpin"));
    m_maxPlySpin->setRange(JosekiSettings::josekiStudyBookDrillMaxPly.minimum(),
                           JosekiSettings::josekiStudyBookDrillMaxPly.maximum());
    m_maxPlySpin->setSuffix(tr(" 手"));
    connect(m_maxPlySpin, &QSpinBox::valueChanged, this, &JosekiBookDrillSetupDialog::onConditionChanged);
    form->addRow(tr("最大手数:"), m_maxPlySpin);

    // 最小出現比率
    m_minRatioSpin = new QDoubleSpinBox(this);
    m_minRatioSpin->setObjectName(QStringLiteral("bookDrillMinRatioSpin"));
    m_minRatioSpin->setRange(0.0, 100.0);
    m_minRatioSpin->setDecimals(1);
    m_minRatioSpin->setSingleStep(5.0);
    m_minRatioSpin->setSuffix(QStringLiteral(" %"));
    connect(m_minRatioSpin, &QDoubleSpinBox::valueChanged, this, &JosekiBookDrillSetupDialog::onConditionChanged);
    form->addRow(tr("最小出現比率:"), m_minRatioSpin);

    // 最小出現頻度
    m_minFreqSpin = new QSpinBox(this);
    m_minFreqSpin->setObjectName(QStringLiteral("bookDrillMinFreqSpin"));
    m_minFreqSpin->setRange(0, 1000000);
    m_minFreqSpin->setSuffix(tr(" 回"));
    connect(m_minFreqSpin, &QSpinBox::valueChanged, this, &JosekiBookDrillSetupDialog::onConditionChanged);
    form->addRow(tr("最小出現頻度:"), m_minFreqSpin);

    // 評価値下限
    auto* valBox = new QWidget(this);
    auto* valRow = new QHBoxLayout(valBox);
    valRow->setContentsMargins(0, 0, 0, 0);
    valRow->setSpacing(8);
    m_useMinValueCheck = new QCheckBox(tr("評価値下限を指定"), valBox);
    m_useMinValueCheck->setObjectName(QStringLiteral("bookDrillUseMinValue"));
    m_minValueSpin = new QSpinBox(valBox);
    m_minValueSpin->setObjectName(QStringLiteral("bookDrillMinValueSpin"));
    m_minValueSpin->setRange(-32000, 32000);
    m_minValueSpin->setSingleStep(50);
    connect(m_useMinValueCheck, &QCheckBox::toggled, this, &JosekiBookDrillSetupDialog::onConditionChanged);
    connect(m_minValueSpin, &QSpinBox::valueChanged, this, &JosekiBookDrillSetupDialog::onConditionChanged);
    valRow->addWidget(m_useMinValueCheck);
    valRow->addWidget(m_minValueSpin);
    valRow->addStretch();
    form->addRow(tr("評価値:"), valBox);

    // 相手応手の選び方
    m_replyModeCombo = new QComboBox(this);
    m_replyModeCombo->setObjectName(QStringLiteral("bookDrillReplyModeCombo"));
    m_replyModeCombo->addItems({tr("本筋優先（最頻出）"), tr("出現比率ランダム"), tr("未習得・復習優先")});
    form->addRow(tr("相手の応手:"), m_replyModeCombo);

    root->addLayout(form);
}

void JosekiBookDrillSetupDialog::buildFooter(QVBoxLayout* root)
{
    auto* footer = new QHBoxLayout();
    auto* btnDec = new QPushButton(QStringLiteral("A-"), this);
    auto* btnInc = new QPushButton(QStringLiteral("A+"), this);
    m_buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    if (QPushButton* ok = m_buttonBox->button(QDialogButtonBox::Ok)) {
        ok->setText(tr("練習を開始"));
        ok->setObjectName(QStringLiteral("bookDrillStartButton"));
    }
    connect(m_buttonBox, &QDialogButtonBox::accepted, this, &JosekiBookDrillSetupDialog::accept);
    connect(m_buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
    footer->addWidget(btnDec);
    footer->addWidget(btnInc);
    footer->addStretch();
    footer->addWidget(m_buttonBox);
    root->addLayout(footer);

    DialogFontScale::Options fontOpts;
    fontOpts.decrease = btnDec;
    fontOpts.increase = btnInc;
    fontOpts.size = JosekiSettings::josekiStudyBookDrillDialogSize;
    setupFontScale(JosekiSettings::josekiStudyBookDrillDialogFontSize, fontOpts);
}

void JosekiBookDrillSetupDialog::loadSettings()
{
    m_sideCombo->setCurrentIndex(JosekiSettings::josekiStudyBookDrillLearnerSide());
    m_maxPlySpin->setValue(JosekiSettings::josekiStudyBookDrillMaxPly());
    m_minRatioSpin->setValue(JosekiSettings::josekiStudyBookDrillMinRatio());
    m_minFreqSpin->setValue(JosekiSettings::josekiStudyBookDrillMinFrequency());
    m_useMinValueCheck->setChecked(JosekiSettings::josekiStudyBookDrillUseMinValue());
    m_minValueSpin->setValue(JosekiSettings::josekiStudyBookDrillMinValue());
    m_replyModeCombo->setCurrentIndex(JosekiSettings::josekiStudyReplyMode());
}

void JosekiBookDrillSetupDialog::saveSettings() const
{
    JosekiSettings::josekiStudyBookDrillLearnerSide.set(m_sideCombo->currentIndex());
    JosekiSettings::josekiStudyBookDrillMaxPly.set(m_maxPlySpin->value());
    JosekiSettings::josekiStudyBookDrillMinRatio.set(m_minRatioSpin->value());
    JosekiSettings::josekiStudyBookDrillMinFrequency.set(m_minFreqSpin->value());
    JosekiSettings::josekiStudyBookDrillUseMinValue.set(m_useMinValueCheck->isChecked());
    JosekiSettings::josekiStudyBookDrillMinValue.set(m_minValueSpin->value());
    JosekiSettings::josekiStudyReplyMode.set(m_replyModeCombo->currentIndex());
}

JosekiBookStudySource::Options JosekiBookDrillSetupDialog::selectedOptions() const
{
    JosekiBookStudySource::Options opts;
    const bool useCurrent = m_startCurrentRadio->isChecked() && m_startCurrentRadio->isEnabled();
    opts.startSfen = useCurrent ? m_currentSfen : SfenUtils::hirateSfen();
    opts.startLabel = useCurrent ? tr("現在の局面") : tr("平手初期局面");
    opts.bookTitle = m_bookTitle;
    opts.learnerSide = (m_sideCombo->currentIndex() == 1) ? Turn::White : Turn::Black;
    opts.maxPlies = m_maxPlySpin->value();
    opts.minRatioPercent = m_minRatioSpin->value();
    opts.minFrequency = m_minFreqSpin->value();
    opts.useMinValue = m_useMinValueCheck->isChecked();
    opts.minValue = m_minValueSpin->value();
    return opts;
}

int JosekiBookDrillSetupDialog::selectedReplyMode() const
{
    return m_replyModeCombo->currentIndex();
}

void JosekiBookDrillSetupDialog::onConditionChanged()
{
    m_minValueSpin->setEnabled(m_useMinValueCheck->isChecked());

    const auto opts = selectedOptions();
    const auto stats = JosekiBookStudySource::preview(m_book, opts);
    const bool ok = (stats.startCandidates > 0 && stats.mainLinePlies > 0);
    if (QPushButton* okBtn = m_buttonBox->button(QDialogButtonBox::Ok)) {
        okBtn->setEnabled(ok);
    }
    if (ok) {
        m_previewLabel->setText(
            tr("開始局面の候補手: %1 手 ／ 最有力ライン: %2 手まで出題できます。")
                .arg(stats.startCandidates)
                .arg(stats.mainLinePlies));
    } else {
        m_previewLabel->setText(
            tr("この条件では開始局面に該当する定跡手がありません。比率や頻度・評価値下限を緩めるか、開始局面を変更してください。"));
    }
}

void JosekiBookDrillSetupDialog::accept()
{
    saveSettings();
    QDialog::accept();
}
