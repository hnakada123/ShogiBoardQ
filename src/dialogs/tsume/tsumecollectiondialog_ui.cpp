/// @file tsumecollectiondialog_ui.cpp
/// @brief 詰将棋問題一覧ダイアログの UI 構築

#include "tsumecollectiondialog.h"

#include "automationmeta.h"
#include "dialogfontscale.h"
#include "flowlayout.h"
#include "paginationbar.h"
#include "tsumeshogisettings.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

void TsumeCollectionDialog::buildUi()
{
    auto* layout = new QVBoxLayout(this);
    buildTopBar(layout);
    buildFilterBar(layout);
    buildContentArea(layout);
    buildBottomBar(layout);
}

void TsumeCollectionDialog::buildTopBar(QVBoxLayout* layout)
{
    auto* fileRow = new QHBoxLayout;
    auto* open = new QPushButton(tr("局面集を開く…"), this);
    open->setObjectName(QStringLiteral("tsumeOpenFile"));
    AutomationMeta::setAccess(open, AutomationMeta::Access::Forbidden);
    connect(open, &QPushButton::clicked, this, &TsumeCollectionDialog::openFile);
    m_fileLabel = new QLabel(tr("局面集を選択してください。"), this);
    m_fileLabel->setTextFormat(Qt::PlainText);
    fileRow->addWidget(open);
    fileRow->addWidget(m_fileLabel, 1);

    m_resetCollection = new QPushButton(tr("この局面集の履歴を初期化…"), this);
    m_resetCollection->setObjectName(QStringLiteral("tsumeResetCollectionProgress"));
    m_resetCollection->setAutoDefault(false);
    m_resetCollection->setEnabled(false);
    connect(m_resetCollection, &QPushButton::clicked, this, &TsumeCollectionDialog::resetCollectionProgress);
    fileRow->addWidget(m_resetCollection);

    auto* resetAll = new QPushButton(tr("全局面集の履歴を初期化…"), this);
    resetAll->setObjectName(QStringLiteral("tsumeResetAllProgress"));
    resetAll->setAutoDefault(false);
    connect(resetAll, &QPushButton::clicked, this, &TsumeCollectionDialog::resetAllProgress);
    fileRow->addWidget(resetAll);
    layout->addLayout(fileRow);

    auto* engineRow = new QHBoxLayout;
    engineRow->addWidget(new QLabel(tr("判定エンジン:"), this));
    m_engine = new QComboBox(this);
    m_engine->setObjectName(QStringLiteral("tsumeMateEngine"));
    engineRow->addWidget(m_engine, 1);
    engineRow->addWidget(new QLabel(tr("判定時間:"), this));
    m_timeout = new QSpinBox(this);
    m_timeout->setObjectName(QStringLiteral("tsumeCollectionTimeout"));
    m_timeout->setRange(TsumeshogiSettings::CollectionPreferences::kMinTimeoutSec,
                        TsumeshogiSettings::CollectionPreferences::kMaxTimeoutSec);
    m_timeout->setSuffix(tr(" 秒"));
    engineRow->addWidget(m_timeout);
    auto* reanalyze = new QPushButton(tr("このページを再判定"), this);
    reanalyze->setObjectName(QStringLiteral("tsumeReanalyzePage"));
    connect(reanalyze, &QPushButton::clicked, this, &TsumeCollectionDialog::reanalyzePage);
    engineRow->addWidget(reanalyze);
    layout->addLayout(engineRow);

    m_notice = new QLabel(this);
    m_notice->setTextFormat(Qt::PlainText);  // データベースのエラー文が入る
    m_notice->setWordWrap(true);
    layout->addWidget(m_notice);
}

void TsumeCollectionDialog::buildFilterBar(QVBoxLayout* layout)
{
    auto* filters = new QHBoxLayout;
    filters->addWidget(new QLabel(tr("表示件数:"), this));
    m_pageSize = new QComboBox(this);
    m_pageSize->setObjectName(QStringLiteral("tsumePageSize"));
    for (int count : {10, 20, 50, 100}) m_pageSize->addItem(QString::number(count), count);
    filters->addWidget(m_pageSize);

    auto* filterLabel = new QLabel(tr("挑戦状況:"), this);
    filters->addWidget(filterLabel);
    m_filter = new QComboBox(this);
    m_filter->setObjectName(QStringLiteral("tsumeProgressFilter"));
    m_filter->addItems({tr("すべて"), tr("未挑戦"), tr("挑戦済み・未正答"), tr("正答済み")});
    filterLabel->setBuddy(m_filter);
    m_filter->setAccessibleName(filterLabel->text());
    filters->addWidget(m_filter);

    m_summary = new QLabel(this);
    m_summary->setObjectName(QStringLiteral("tsumePageSummary"));
    filters->addWidget(m_summary, 1);
    layout->addLayout(filters);
}

void TsumeCollectionDialog::buildContentArea(QVBoxLayout* layout)
{
    m_contentStack = new QStackedWidget(this);

    m_emptyState = new QLabel(this);
    m_emptyState->setObjectName(QStringLiteral("tsumeEmptyState"));
    m_emptyState->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_emptyState->setWordWrap(true);
    m_emptyState->setMargin(16);
    m_contentStack->addWidget(m_emptyState);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    auto* cards = new QWidget(m_scroll);
    m_flow = new FlowLayout(cards, 8, 8, 8);
    // カードは同じ幅の列に並べ、列を一覧の幅いっぱいまで広げる（右に空きを残さない）
    m_flow->setUniformColumns(true);
    m_scroll->setWidget(cards);
    m_contentStack->addWidget(m_scroll);

    layout->addWidget(m_contentStack, 1);
}

void TsumeCollectionDialog::buildBottomBar(QVBoxLayout* layout)
{
    auto* navigation = new QHBoxLayout;
    auto* fontDecrease = new QToolButton(this);
    fontDecrease->setObjectName(QStringLiteral("tsumeCollectionFontDecrease"));
    auto* fontIncrease = new QToolButton(this);
    fontIncrease->setObjectName(QStringLiteral("tsumeCollectionFontIncrease"));
    navigation->addWidget(fontDecrease);
    navigation->addWidget(fontIncrease);

    PaginationBar::Config pageCfg;
    pageCfg.firstLabel = tr("最初");
    pageCfg.previousLabel = tr("前ページ");
    pageCfg.nextLabel = tr("次ページ");
    pageCfg.lastLabel = tr("最後");
    pageCfg.pageSpinObjectName = QStringLiteral("tsumePageNumber");
    pageCfg.nextButtonObjectName = QStringLiteral("tsumeNextPage");
    m_pagination = new PaginationBar(pageCfg, this);
    navigation->addWidget(m_pagination);

    navigation->addStretch();
    auto* close = new QPushButton(tr("閉じる"), this);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    navigation->addWidget(close);
    layout->addLayout(navigation);

    DialogFontScale::Options fontOptions;
    fontOptions.decrease = fontDecrease;
    fontOptions.increase = fontIncrease;
    fontOptions.size = TsumeshogiSettings::collectionDialogSize;
    setupFontScale(TsumeshogiSettings::tsumeCollectionFontSize, fontOptions);
}
