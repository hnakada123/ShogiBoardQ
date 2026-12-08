/// @file enginerecommendationpanel.cpp
/// @brief エンジン設定ダイアログの「PCスペックとおすすめ設定」の枠の実装

#include "enginerecommendationpanel.h"

#include "apptheme.h"
#include "dialogutils.h"
#include "enginedialogsettings.h"

#include <QButtonGroup>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include <utility>

namespace {

/// 見出し・値・補足の3段の小さな囲み（CPU・メモリ）
QFrame* makeSpecTile(const QString& name, const QString& caption, const QString& value, const QString& detail,
                     QWidget* parent)
{
    auto* tile = new QFrame(parent);
    tile->setObjectName(name + QStringLiteral("Tile"));
    AppTheme::setRole(tile, AppTheme::Role::SubtleBox);
    auto* layout = new QVBoxLayout(tile);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(2);

    auto* captionLabel = DialogUtils::wrappedLabel(caption, tile);
    AppTheme::setRole(captionLabel, AppTheme::Role::MutedText);
    layout->addWidget(captionLabel);
    auto* valueLabel = DialogUtils::wrappedLabel(value, tile);
    valueLabel->setObjectName(name + QStringLiteral("Value"));
    AppTheme::setRole(valueLabel, AppTheme::Role::BoldText);
    layout->addWidget(valueLabel);
    if (!detail.isEmpty()) {
        auto* detailLabel = DialogUtils::wrappedLabel(detail, tile);   // CPU の名前は OS から来るので PlainText
        detailLabel->setObjectName(name + QStringLiteral("Detail"));
        AppTheme::setRole(detailLabel, AppTheme::Role::MutedText);
        layout->addWidget(detailLabel);
    }
    layout->addStretch(1);
    return tile;
}

QLabel* plainLabel(const QString& text, QWidget* parent, AppTheme::Role role)
{
    auto* label = new QLabel(text, parent);
    label->setTextFormat(Qt::PlainText);   // オプションの名前はエンジンから来る
    AppTheme::setRole(label, role);
    return label;
}

} // namespace

EngineRecommendationPanel::EngineRecommendationPanel(SystemSpec spec, QList<EngineOption> options, QWidget* parent)
    : QGroupBox(tr("PCスペックとおすすめ設定"), parent)
    , m_spec(std::move(spec))
    , m_options(std::move(options))
    , m_profile(EngineResourceAdvisor::profileFromKey(EngineDialogSettings::engineResourceProfile()))
{
    setObjectName(QStringLiteral("pcSpecAdvisorGroupBox"));
    auto* layout = new QVBoxLayout(this);
    layout->setSpacing(10);

    createSpecTiles(layout);

    if (!EngineResourceAdvisor::hasManagedOptions(m_options)) {
        QLabel* notice = DialogUtils::wrappedLabel(
            tr("このエンジンには自動提案の対象となるCPU・メモリ設定オプションがありません。"), this);
        notice->setObjectName(QStringLiteral("noManagedOptionsLabel"));
        AppTheme::setRole(notice, AppTheme::Role::MutedText);
        layout->addWidget(notice);
        return;
    }

    createProfileButtons(layout);
    createPreview(layout);

    m_applyButton = new QPushButton(this);
    m_applyButton->setObjectName(QStringLiteral("applyRecommendedButton"));
    m_applyButton->setAutoDefault(false);
    AppTheme::setRole(m_applyButton, AppTheme::Role::SecondaryAction);
    layout->addWidget(m_applyButton);
    connect(m_applyButton, &QPushButton::clicked, this, &EngineRecommendationPanel::onApplyClicked);

    selectProfile(m_profile);
}

void EngineRecommendationPanel::createSpecTiles(QVBoxLayout* layout)
{
    if (!m_spec.hasAnyInfo()) {
        QLabel* label = DialogUtils::wrappedLabel(tr("PCスペックを検出できませんでした。"), this);
        label->setObjectName(QStringLiteral("detectedSpecLabel"));
        AppTheme::setRole(label, AppTheme::Role::MutedText);
        layout->addWidget(label);
        return;
    }

    auto* tiles = new QHBoxLayout;
    tiles->setSpacing(8);
    if (m_spec.hasCpuInfo()) {
        const QString value = m_spec.physicalCores > 0
            ? tr("%1コア / %2スレッド").arg(m_spec.physicalCores).arg(m_spec.logicalThreads)
            : tr("%1スレッド").arg(m_spec.logicalThreads);
        tiles->addWidget(makeSpecTile(QStringLiteral("cpuSpec"), tr("CPU"), value, m_spec.cpuModel, this), 1);
    }
    if (m_spec.hasMemoryInfo()) {
        const QString detail = m_spec.availableMemoryMb > 0
            ? tr("空き目安 %1").arg(EngineResourceAdvisor::formatSystemMemoryMb(m_spec.availableMemoryMb))
            : QString();
        tiles->addWidget(makeSpecTile(QStringLiteral("memorySpec"), tr("メモリ"),
                                      EngineResourceAdvisor::formatSystemMemoryMb(m_spec.totalMemoryMb), detail, this),
                         1);
    }
    layout->addLayout(tiles);
}

void EngineRecommendationPanel::createProfileButtons(QVBoxLayout* layout)
{
    layout->addWidget(DialogUtils::headingLabel(tr("用途"), this));

    // 用途は並べたボタンから1つ選ぶ（選べるものが一目で分かり、1回で選べる）
    auto* row = new QHBoxLayout;
    row->setSpacing(4);
    m_profileButtons = new QButtonGroup(this);
    m_profileButtons->setExclusive(true);
    const QList<EngineResourceProfile> profiles = EngineResourceAdvisor::profiles();
    for (const EngineResourceProfile profile : profiles) {
        auto* button = new QPushButton(EngineResourceAdvisor::profileDisplayName(profile), this);
        button->setObjectName(QStringLiteral("resourceProfileButton_") + EngineResourceAdvisor::profileKey(profile));
        button->setCheckable(true);
        button->setAutoDefault(false);
        button->setToolTip(EngineResourceAdvisor::profileDescription(profile));
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        AppTheme::setRole(button, AppTheme::Role::SegmentButton);
        m_profileButtons->addButton(button, static_cast<int>(profile));
        row->addWidget(button, 1);
    }
    layout->addLayout(row);

    m_profileDescription = DialogUtils::wrappedLabel(QString(), this);
    m_profileDescription->setObjectName(QStringLiteral("resourceProfileDescription"));
    AppTheme::setRole(m_profileDescription, AppTheme::Role::MutedText);
    layout->addWidget(m_profileDescription);

    connect(m_profileButtons, &QButtonGroup::idClicked, this, &EngineRecommendationPanel::onProfileClicked);
}

void EngineRecommendationPanel::createPreview(QVBoxLayout* layout)
{
    // 適用すると変わる値を、押す前に「現在 → 適用後」で見せる
    auto* box = new QFrame(this);
    box->setObjectName(QStringLiteral("recommendationPreview"));
    AppTheme::setRole(box, AppTheme::Role::PlainBox);
    auto* grid = new QGridLayout(box);
    grid->setContentsMargins(12, 8, 12, 8);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(6);
    grid->addWidget(plainLabel(tr("オプション"), box, AppTheme::Role::MutedText), 0, 0);
    grid->addWidget(plainLabel(tr("現在"), box, AppTheme::Role::MutedText), 0, 1);
    grid->addWidget(plainLabel(tr("適用後"), box, AppTheme::Role::MutedText), 0, 3);

    int gridRow = 1;
    for (const EngineOption& option : std::as_const(m_options)) {
        const OptionResourceKind kind = EngineResourceAdvisor::classifyOption(option);
        if (kind == OptionResourceKind::None) continue;
        PreviewRow row;
        row.optionName = option.name;
        row.kind = kind;
        row.current = plainLabel(QString(), box, AppTheme::Role::None);
        row.current->setObjectName(option.name + QStringLiteral("_recommendationCurrent"));
        row.next = plainLabel(QString(), box, AppTheme::Role::MutedText);
        row.next->setObjectName(option.name + QStringLiteral("_recommendationNext"));
        grid->addWidget(plainLabel(option.name, box, AppTheme::Role::BoldText), gridRow, 0);
        grid->addWidget(row.current, gridRow, 1);
        grid->addWidget(plainLabel(QStringLiteral("→"), box, AppTheme::Role::MutedText), gridRow, 2);
        grid->addWidget(row.next, gridRow, 3);
        m_previewRows.append(row);
        ++gridRow;
    }
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);
    layout->addWidget(box);

    m_previewNotice = DialogUtils::wrappedLabel(QString(), this);
    m_previewNotice->setObjectName(QStringLiteral("recommendationPreviewLabel"));
    AppTheme::setRole(m_previewNotice, AppTheme::Role::MutedText);
    m_previewNotice->setVisible(false);
    layout->addWidget(m_previewNotice);
}

void EngineRecommendationPanel::setCurrentValues(const QHash<QString, qint64>& values)
{
    if (values == m_currentValues) return;
    m_currentValues = values;
    updatePreview();
}

void EngineRecommendationPanel::selectProfile(EngineResourceProfile profile)
{
    m_profile = profile;
    if (QAbstractButton* button = m_profileButtons->button(static_cast<int>(profile))) button->setChecked(true);
    DialogUtils::setWrappedText(m_profileDescription, EngineResourceAdvisor::profileDescription(profile));
    updatePreview();
}

void EngineRecommendationPanel::updatePreview()
{
    if (!m_applyButton) return;
    m_recommendations = EngineResourceAdvisor::recommend(m_spec, m_options, m_profile);

    int changeCount = 0;
    for (const PreviewRow& row : std::as_const(m_previewRows)) {
        qint64 current = m_currentValues.value(row.optionName, -1);
        if (current < 0) {
            for (const EngineOption& option : std::as_const(m_options)) {
                if (option.name == row.optionName) current = option.currentValue.toLongLong();
            }
        }
        row.current->setText(EngineResourceAdvisor::formatOptionValue(row.kind, current));

        const OptionRecommendation* found = nullptr;
        for (const OptionRecommendation& rec : std::as_const(m_recommendations)) {
            if (rec.optionName == row.optionName) found = &rec;
        }
        if (!found) {
            row.next->setText(QStringLiteral("—"));
            AppTheme::setRole(row.next, AppTheme::Role::MutedText);
        } else if (found->recommendedValue == current) {
            row.next->setText(tr("変更なし"));
            AppTheme::setRole(row.next, AppTheme::Role::MutedText);
        } else {
            row.next->setText(EngineResourceAdvisor::formatOptionValue(row.kind, found->recommendedValue));
            AppTheme::setRole(row.next, AppTheme::Role::AccentBoldText);
            ++changeCount;
        }
    }

    const bool noRecommendations = m_recommendations.isEmpty();
    DialogUtils::setWrappedText(m_previewNotice,
                                noRecommendations
                                    ? tr("PCスペックを取得できなかったため、おすすめ設定を算出できません。")
                                    : QString());
    m_previewNotice->setVisible(noRecommendations);

    if (noRecommendations) {
        m_applyButton->setText(tr("おすすめ設定を適用"));
    } else if (changeCount == 0) {
        m_applyButton->setText(tr("現在の設定と同じです"));
    } else {
        m_applyButton->setText(tr("「%1」を適用（%2項目を変更）")
                                   .arg(EngineResourceAdvisor::profileDisplayName(m_profile))
                                   .arg(changeCount));
    }
    m_applyButton->setEnabled(changeCount > 0);
}

void EngineRecommendationPanel::onProfileClicked(int id)
{
    const auto profile = static_cast<EngineResourceProfile>(id);
    if (profile == m_profile) return;
    EngineDialogSettings::engineResourceProfile.set(EngineResourceAdvisor::profileKey(profile));
    selectProfile(profile);
}

void EngineRecommendationPanel::onApplyClicked()
{
    QHash<QString, QString> values;
    values.reserve(m_recommendations.size());
    for (const OptionRecommendation& rec : std::as_const(m_recommendations)) {
        values.insert(rec.optionName, QString::number(rec.recommendedValue));
    }
    if (!values.isEmpty()) emit applyRequested(m_profile, values);
}
