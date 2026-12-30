/// @file kifulibrarystatswidget.cpp
/// @brief 棋譜ライブラリの「個人戦績・戦型別勝率」タブウィジェット実装

#include "kifulibrarystatswidget.h"

#include "apptheme.h"
#include "kifulibraryrepository.h"

#include <QAbstractItemView>
#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <utility>

namespace {

QFrame* createSummaryCard(const QString& title, QLabel** valueOut, QWidget* parent)
{
    auto* card = new QFrame(parent);
    AppTheme::setRole(card, AppTheme::Role::PlainBox);
    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(10, 8, 10, 8);
    layout->setSpacing(4);

    auto* heading = new QLabel(title, card);
    heading->setTextFormat(Qt::PlainText);
    AppTheme::setRole(heading, AppTheme::Role::MutedText);
    layout->addWidget(heading);

    auto* val = new QLabel(QStringLiteral("-"), card);
    val->setTextFormat(Qt::PlainText);
    QFont bold = val->font();
    bold.setBold(true);
    val->setFont(bold);
    val->setWordWrap(true);
    layout->addWidget(val);

    *valueOut = val;
    return card;
}

} // namespace

KifuLibraryStatsWidget::KifuLibraryStatsWidget(KifuLibraryRepository* repository, QWidget* parent)
    : QWidget(parent)
    , m_repo(repository)
{
    Q_ASSERT(m_repo);
    buildUi();
}

void KifuLibraryStatsWidget::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(8);

    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(6);

    auto* nameLabel = new QLabel(tr("自分の対局者名:"), this);
    m_playerNamesEdit = new QLineEdit(this);
    m_playerNamesEdit->setObjectName(QStringLiteral("kifuStatsPlayerNamesEdit"));
    m_playerNamesEdit->setPlaceholderText(tr("例: あなた, You（カンマ区切りで複数指定可）"));
    m_playerNamesEdit->setClearButtonEnabled(true);
    nameLabel->setBuddy(m_playerNamesEdit);
    connect(m_playerNamesEdit, &QLineEdit::returnPressed, this, &KifuLibraryStatsWidget::recomputeStats);

    m_suggestBtn = new QPushButton(tr("候補"), this);
    m_suggestBtn->setObjectName(QStringLiteral("kifuStatsSuggestBtn"));
    m_suggestBtn->setToolTip(tr("登録棋譜に登場する対局者名から選んで追加します"));
    AppTheme::setRole(m_suggestBtn, AppTheme::Role::SecondaryAction);
    m_suggestMenu = new QMenu(this);
    m_suggestBtn->setMenu(m_suggestMenu);

    auto* handicapLabel = new QLabel(tr("手合割:"), this);
    m_handicapCombo = new QComboBox(this);
    m_handicapCombo->setObjectName(QStringLiteral("kifuStatsHandicapCombo"));
    m_handicapCombo->addItem(tr("すべて"), QString());
    handicapLabel->setBuddy(m_handicapCombo);
    connect(m_handicapCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &KifuLibraryStatsWidget::recomputeStats);

    m_refreshBtn = new QPushButton(tr("集計"), this);
    m_refreshBtn->setObjectName(QStringLiteral("kifuStatsRefreshBtn"));
    AppTheme::setRole(m_refreshBtn, AppTheme::Role::PrimaryAction);
    connect(m_refreshBtn, &QPushButton::clicked, this, &KifuLibraryStatsWidget::recomputeStats);

    topRow->addWidget(nameLabel);
    topRow->addWidget(m_playerNamesEdit, 1);
    topRow->addWidget(m_suggestBtn);
    topRow->addSpacing(6);
    topRow->addWidget(handicapLabel);
    topRow->addWidget(m_handicapCombo);
    topRow->addWidget(m_refreshBtn);
    root->addLayout(topRow);

    auto* cardsRow = new QHBoxLayout();
    cardsRow->setSpacing(8);
    cardsRow->addWidget(createSummaryCard(tr("総合成績"), &m_totalValueLabel, this), 1);
    cardsRow->addWidget(createSummaryCard(tr("▲先手／下手番"), &m_blackValueLabel, this), 1);
    cardsRow->addWidget(createSummaryCard(tr("△後手／上手番"), &m_whiteValueLabel, this), 1);
    m_totalValueLabel->setObjectName(QStringLiteral("kifuStatsTotalLabel"));
    m_blackValueLabel->setObjectName(QStringLiteral("kifuStatsBlackLabel"));
    m_whiteValueLabel->setObjectName(QStringLiteral("kifuStatsWhiteLabel"));
    root->addLayout(cardsRow);

    m_breakdownTabs = new QTabWidget(this);
    m_breakdownTabs->setObjectName(QStringLiteral("kifuStatsBreakdownTabs"));
    m_myOpeningTable = createBreakdownTable();
    m_myOpeningTable->setObjectName(QStringLiteral("kifuStatsMyOpeningTable"));
    m_myCastleTable = createBreakdownTable();
    m_myCastleTable->setObjectName(QStringLiteral("kifuStatsMyCastleTable"));
    m_oppOpeningTable = createBreakdownTable();
    m_oppOpeningTable->setObjectName(QStringLiteral("kifuStatsOppOpeningTable"));

    m_breakdownTabs->addTab(m_myOpeningTable, tr("採用した戦型別"));
    m_breakdownTabs->addTab(m_myCastleTable, tr("採用した囲い別"));
    m_breakdownTabs->addTab(m_oppOpeningTable, tr("相手の戦型別"));
    root->addWidget(m_breakdownTabs, 1);
}

QTableWidget* KifuLibraryStatsWidget::createBreakdownTable()
{
    auto* table = new QTableWidget(0, 6, this);
    table->setHorizontalHeaderLabels({
        tr("戦型・囲い"),
        tr("対局数"),
        tr("勝"),
        tr("敗"),
        tr("分・他"),
        tr("勝率"),
    });
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(true);
    table->verticalHeader()->setVisible(false);
    table->horizontalHeader()->setStretchLastSection(false);
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int col = 1; col < 6; ++col) {
        table->horizontalHeader()->setSectionResizeMode(col, QHeaderView::ResizeToContents);
    }
    table->setToolTip(tr("ダブルクリックすると、その戦型・囲いの棋譜を一覧タブで表示します"));
    connect(table, &QTableWidget::cellDoubleClicked, this, &KifuLibraryStatsWidget::onTableCellDoubleClicked);
    return table;
}

void KifuLibraryStatsWidget::setOpeningTitles(QHash<QString, QString> titles)
{
    m_openingTitles = std::move(titles);
}

void KifuLibraryStatsWidget::setPlayerNamesText(const QString& text)
{
    m_playerNamesEdit->setText(text);
}

QString KifuLibraryStatsWidget::playerNamesText() const
{
    const QString text = m_playerNamesEdit->text().trimmed();
    return text == m_ownName ? QString() : text;
}

void KifuLibraryStatsWidget::setOwnName(const QString& name)
{
    m_ownName = name.trimmed();
    fillOwnName();
    recomputeStats();
}

void KifuLibraryStatsWidget::fillOwnName()
{
    if (m_playerNamesEdit->text().trimmed().isEmpty()) m_playerNamesEdit->setText(m_ownName);
}

QStringList KifuLibraryStatsWidget::parsedPlayerNames() const
{
    QStringList names;
    const QString raw = m_playerNamesEdit->text();
    const QStringList parts = raw.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString& part : parts) {
        const QString clean = part.trimmed();
        if (!clean.isEmpty() && !names.contains(clean)) names.append(clean);
    }
    return names;
}

void KifuLibraryStatsWidget::refresh(const QStringList& handicaps, const QStringList& suggestedPlayers)
{
    {
        const QSignalBlocker blocker(m_handicapCombo);
        const QString prev = m_handicapCombo->currentData().toString();
        m_handicapCombo->clear();
        m_handicapCombo->addItem(tr("すべて"), QString());
        for (const QString& h : handicaps) {
            m_handicapCombo->addItem(
                QCoreApplication::translate("KifuPresentation", h.toUtf8().constData()), h);
        }
        const int idx = m_handicapCombo->findData(prev);
        m_handicapCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    }

    m_suggestMenu->clear();
    for (const QString& name : suggestedPlayers) {
        QAction* act = m_suggestMenu->addAction(name);
        act->setData(name);
        connect(act, &QAction::triggered, this, &KifuLibraryStatsWidget::onSuggestedPlayerTriggered);
    }
    m_suggestBtn->setEnabled(!suggestedPlayers.isEmpty());

    fillOwnName();
    recomputeStats();
}

void KifuLibraryStatsWidget::onSuggestedPlayerTriggered()
{
    const auto* act = qobject_cast<const QAction*>(sender());
    if (!act) return;
    const QString chosen = act->data().toString().trimmed();
    if (chosen.isEmpty()) return;

    QStringList current = parsedPlayerNames();
    if (!current.contains(chosen)) current.append(chosen);
    m_playerNamesEdit->setText(current.join(QStringLiteral(", ")));
    recomputeStats();
}

QString KifuLibraryStatsWidget::formatTallyCard(const KifuPlayerStats::Tally& tally)
{
    if (tally.games <= 0) return tr("該当対局なし");
    if (tally.decidedGames() <= 0) {
        return tr("%1 局（0勝 0敗 %2分）").arg(tally.games).arg(tally.draws);
    }
    return tr("%1 局（%2勝 %3敗 %4分） ／ 勝率 %5%")
        .arg(tally.games)
        .arg(tally.wins)
        .arg(tally.losses)
        .arg(tally.draws)
        .arg(QString::number(tally.winRatePercent(), 'f', 1));
}

void KifuLibraryStatsWidget::recomputeStats()
{
    const QStringList names = parsedPlayerNames();
    const QString handicap = m_handicapCombo->currentData().toString();
    const KifuPlayerStats stats = m_repo->computePlayerStats(names, handicap);

    m_totalValueLabel->setText(formatTallyCard(stats.total));
    m_blackValueLabel->setText(formatTallyCard(stats.asBlack));
    m_whiteValueLabel->setText(formatTallyCard(stats.asWhite));

    populateBreakdownTable(m_myOpeningTable, stats.byMyOpening);
    populateBreakdownTable(m_myCastleTable, stats.byMyCastle);
    populateBreakdownTable(m_oppOpeningTable, stats.byOpponentOpening);
}

void KifuLibraryStatsWidget::populateBreakdownTable(
    QTableWidget* table, const QList<KifuPlayerStats::BreakdownRow>& rows) const
{
    table->setRowCount(static_cast<int>(rows.size()));
    for (int r = 0; r < rows.size(); ++r) {
        const KifuPlayerStats::BreakdownRow& row = rows.at(r);
        const QString name = row.id.isEmpty()
            ? tr("（定跡外・未分類）")
            : m_openingTitles.value(row.id, row.id);

        auto* nameItem = new QTableWidgetItem(name);
        nameItem->setData(Qt::UserRole, row.id);
        table->setItem(r, 0, nameItem);

        const QString rateText = row.tally.decidedGames() > 0
            ? QStringLiteral("%1%").arg(QString::number(row.tally.winRatePercent(), 'f', 1))
            : QStringLiteral("-");

        const QStringList nums{
            QString::number(row.tally.games),
            QString::number(row.tally.wins),
            QString::number(row.tally.losses),
            QString::number(row.tally.draws),
            rateText,
        };
        for (int c = 0; c < nums.size(); ++c) {
            auto* item = new QTableWidgetItem(nums.at(c));
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            table->setItem(r, c + 1, item);
        }
    }
}

void KifuLibraryStatsWidget::onTableCellDoubleClicked(int row, int /*column*/)
{
    const auto* table = qobject_cast<const QTableWidget*>(sender());
    if (!table) return;
    const QTableWidgetItem* item = table->item(row, 0);
    if (!item) return;
    const QString id = item->data(Qt::UserRole).toString();
    if (!id.isEmpty()) emit openingFilterRequested(id);
}
