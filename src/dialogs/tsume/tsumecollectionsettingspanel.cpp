/// @file tsumecollectionsettingspanel.cpp
/// @brief 詰将棋問題一覧の「判定と履歴の設定」の実装

#include "tsumecollectionsettingspanel.h"

#include "apptheme.h"
#include "engineselector.h"
#include "tsumecollectionsession.h"
#include "tsumeshogisettings.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

TsumeCollectionSettingsPanel::TsumeCollectionSettingsPanel(QWidget* parent)
    : QFrame(parent)
{
    setObjectName(QStringLiteral("tsumeSettingsPanel"));
    AppTheme::setRole(this, AppTheme::Role::SubtleBox);
    auto* layout = new QVBoxLayout(this);
    buildEngineRow(layout);
    m_notice = new QLabel(this);
    m_notice->setTextFormat(Qt::PlainText);
    m_notice->setWordWrap(true);
    AppTheme::setRole(m_notice, AppTheme::Role::MutedText);
    layout->addWidget(m_notice);
    buildHistoryRow(layout);

    EngineSelector::Options options;
    options.keys = EngineSelectionSettings::tsumeCollectionSelection();
    options.builtinLabel = tr("内蔵の判定");
    options.filter = &TsumeCollectionSession::isMateEngine;
    m_engineSelector = new EngineSelector({m_engine, nullptr, nullptr}, options, this);
    updateNotice();

    connect(m_engineSelector, &EngineSelector::selectionChanged, this, &TsumeCollectionSettingsPanel::updateNotice);
    connect(m_engineSelector, &EngineSelector::selectionChanged, this, &TsumeCollectionSettingsPanel::engineChanged);
    connect(m_timeout, &QSpinBox::valueChanged, this, &TsumeCollectionSettingsPanel::timeoutChanged);
    connect(m_pageSize, &QComboBox::currentIndexChanged, this, &TsumeCollectionSettingsPanel::pageSizeChanged);
}

void TsumeCollectionSettingsPanel::buildEngineRow(QVBoxLayout* layout)
{
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("判定エンジン:"), this));
    m_engine = new QComboBox(this);
    m_engine->setObjectName(QStringLiteral("tsumeMateEngine"));
    row->addWidget(m_engine, 1);
    row->addWidget(new QLabel(tr("判定時間:"), this));
    m_timeout = new QSpinBox(this);
    m_timeout->setObjectName(QStringLiteral("tsumeCollectionTimeout"));
    m_timeout->setRange(TsumeshogiSettings::CollectionPreferences::kMinTimeoutSec,
                        TsumeshogiSettings::CollectionPreferences::kMaxTimeoutSec);
    m_timeout->setSuffix(tr(" 秒"));
    row->addWidget(m_timeout);
    auto* reanalyze = new QPushButton(tr("このページを再判定"), this);
    reanalyze->setObjectName(QStringLiteral("tsumeReanalyzePage"));
    reanalyze->setAutoDefault(false);
    connect(reanalyze, &QPushButton::clicked, this, &TsumeCollectionSettingsPanel::reanalyzeRequested);
    row->addWidget(reanalyze);
    layout->addLayout(row);
}

void TsumeCollectionSettingsPanel::buildHistoryRow(QVBoxLayout* layout)
{
    auto* row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("表示件数:"), this));
    m_pageSize = new QComboBox(this);
    m_pageSize->setObjectName(QStringLiteral("tsumePageSize"));
    for (int count : {10, 20, 50, 100}) m_pageSize->addItem(QString::number(count), count);
    row->addWidget(m_pageSize);
    row->addStretch(1);
    m_resetCollection = new QPushButton(tr("この局面集の履歴を初期化…"), this);
    m_resetCollection->setObjectName(QStringLiteral("tsumeResetCollectionProgress"));
    m_resetCollection->setAutoDefault(false);
    m_resetCollection->setEnabled(false);
    connect(m_resetCollection, &QPushButton::clicked, this, &TsumeCollectionSettingsPanel::resetCollectionRequested);
    row->addWidget(m_resetCollection);
    auto* resetAll = new QPushButton(tr("全局面集の履歴を初期化…"), this);
    resetAll->setObjectName(QStringLiteral("tsumeResetAllProgress"));
    resetAll->setAutoDefault(false);
    connect(resetAll, &QPushButton::clicked, this, &TsumeCollectionSettingsPanel::resetAllRequested);
    row->addWidget(resetAll);
    layout->addLayout(row);
}

std::optional<EngineEntry> TsumeCollectionSettingsPanel::selectedEngine() const
{
    return m_engineSelector->selected();
}

void TsumeCollectionSettingsPanel::saveEngineSelection()
{
    m_engineSelector->saveSelection();
}

int TsumeCollectionSettingsPanel::timeoutSec() const
{
    return m_timeout->value();
}

void TsumeCollectionSettingsPanel::setTimeoutSec(int seconds)
{
    m_timeout->setValue(seconds);
}

int TsumeCollectionSettingsPanel::pageSize() const
{
    return m_pageSize->currentData().toInt();
}

void TsumeCollectionSettingsPanel::setPageSize(int count)
{
    m_pageSize->setCurrentIndex(std::max(0, m_pageSize->findData(count)));
}

void TsumeCollectionSettingsPanel::setCollectionOpen(bool open)
{
    m_resetCollection->setEnabled(open);
}

void TsumeCollectionSettingsPanel::updateNotice()
{
    m_notice->setText(selectedEngine()
        ? tr("詰み判定と玉方の応手に、選んだエンジンを使います（玉方は、各応手の後の詰み手数をこのエンジンで調べて、"
             "いちばん長く粘る手を選びます）。参考手順の手数と、確認済みの詰み手数を区別して表示します。")
        : tr("詰み判定と玉方の応手は内蔵の判定です（Shidareの反復深化探索と証明数探索を同時に動かします）。"
             "判定に時間のかかる長手数の問題は、判定時間を増やすか、エンジン登録でKomoringHeightsを登録し、"
             "ここで選択してください。"));
}
