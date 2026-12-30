/// @file tsumecollectiondialog_ui.cpp
/// @brief 詰将棋問題一覧ダイアログの UI 構築

#include "tsumecollectiondialog.h"

#include "apptheme.h"
#include "dialogfontscale.h"
#include "flowlayout.h"
#include "paginationbar.h"
#include "tsumecollectionhomebar.h"
#include "tsumecollectionsettingspanel.h"
#include "tsumeprogressfilterbar.h"
#include "tsumeshogisettings.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedWidget>
#include <QToolButton>
#include <QVBoxLayout>

void TsumeCollectionDialog::buildUi()
{
    auto* layout = new QVBoxLayout(this);
    m_home = new TsumeCollectionHomeBar(this);
    connect(m_home, &TsumeCollectionHomeBar::openFileRequested, this, &TsumeCollectionDialog::openFile);
    connect(m_home, &TsumeCollectionHomeBar::collectionRequested, this, &TsumeCollectionDialog::openBundled);
    connect(m_home, &TsumeCollectionHomeBar::resumeRequested, this, &TsumeCollectionDialog::resumeProblems);
    connect(m_home, &TsumeCollectionHomeBar::randomRequested, this, &TsumeCollectionDialog::playRandomProblem);
    connect(m_home, &TsumeCollectionHomeBar::dailyRequested, this, &TsumeCollectionDialog::playDailyProblems);
    layout->addWidget(m_home);
    buildFilterBar(layout);
    buildSettingsPanel(layout);

    m_storeError = new QLabel(this);
    m_storeError->setObjectName(QStringLiteral("tsumeStoreError"));
    m_storeError->setTextFormat(Qt::PlainText);  // データベースのエラー文が入る
    m_storeError->setWordWrap(true);
    AppTheme::setRole(m_storeError, AppTheme::Role::ErrorBanner);
    m_storeError->hide();
    layout->addWidget(m_storeError);

    buildContentArea(layout);
    buildBottomBar(layout);
}

void TsumeCollectionDialog::buildFilterBar(QVBoxLayout* layout)
{
    auto* row = new QHBoxLayout;
    m_filter = new TsumeProgressFilterBar(this);
    row->addWidget(m_filter, 1);
    auto* settings = new QPushButton(tr("判定と履歴の設定"), this);
    settings->setObjectName(QStringLiteral("tsumeSettingsToggle"));
    settings->setCheckable(true);
    settings->setAutoDefault(false);
    settings->setToolTip(tr("詰みの判定に使うエンジンと時間、表示する件数、挑戦履歴の初期化"));
    AppTheme::setRole(settings, AppTheme::Role::SegmentButton);
    connect(settings, &QPushButton::toggled, this, &TsumeCollectionDialog::showSettings);
    row->addWidget(settings, 0, Qt::AlignTop);
    layout->addLayout(row);
}

void TsumeCollectionDialog::buildSettingsPanel(QVBoxLayout* layout)
{
    // ふだんは要らない欄なので、「判定と履歴の設定」を押したときだけ出す
    m_settings = new TsumeCollectionSettingsPanel(this);
    m_settings->hide();
    layout->addWidget(m_settings);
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
    m_summary = new QLabel(this);
    m_summary->setObjectName(QStringLiteral("tsumePageSummary"));
    navigation->addWidget(m_summary);

    navigation->addStretch();
    auto* close = new QPushButton(tr("閉じる"), this);
    close->setAutoDefault(false);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    navigation->addWidget(close);
    layout->addLayout(navigation);

    DialogFontScale::Options fontOptions;
    fontOptions.decrease = fontDecrease;
    fontOptions.increase = fontIncrease;
    fontOptions.size = TsumeshogiSettings::collectionDialogSize;
    setupFontScale(TsumeshogiSettings::tsumeCollectionFontSize, fontOptions);
}
