/// @file tsumecollectionhomebar.cpp
/// @brief 詰将棋問題一覧の上段の実装

#include "tsumecollectionhomebar.h"

#include "apptheme.h"
#include "automationmeta.h"
#include "flowlayout.h"
#include "plaintooltip.h"
#include "tsumeplaystatuspresenter.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {
constexpr char kPliesProperty[] = "tsumePlies";

/// 手数 plies のボタンの範囲の最後の手数。よく解く短い手数は1つずつ、長い手数はまとめる
int groupEnd(int plies)
{
    if (plies <= 11) return plies;
    for (const int end : {19, 29, 49, 69})
        if (plies <= end) return end;
    return 99999;
}
} // namespace

TsumeCollectionHomeBar::TsumeCollectionHomeBar(QWidget* parent)
    : QWidget(parent)
    , m_pliesBox(new QWidget(this))
{
    setObjectName(QStringLiteral("tsumeCollectionHome"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    layout->addWidget(createHeader());
    layout->addWidget(createResumeBand());
    new FlowLayout(m_pliesBox, 0, 6, 6);
    m_pliesBox->hide();
    layout->addWidget(m_pliesBox);
    showCollection({}, {}, 0, 0);
    showResume({});
    showDaily({});
    setFocusProxy(m_resume);
}

QWidget* TsumeCollectionHomeBar::createHeader()
{
    auto* header = new QWidget(this);
    auto* row = new QHBoxLayout(header);
    row->setContentsMargins(0, 0, 0, 0);
    m_name = new QLabel(header);
    m_name->setObjectName(QStringLiteral("tsumeCollectionName"));
    m_name->setTextFormat(Qt::PlainText);   // 利用者のファイル名が入る
    AppTheme::setRole(m_name, AppTheme::Role::BoldText);
    m_count = new QLabel(header);
    m_count->setObjectName(QStringLiteral("tsumeCollectionCount"));
    AppTheme::setRole(m_count, AppTheme::Role::MutedText);
    auto* open = new QPushButton(tr("自分の局面集を開く…"), header);
    open->setObjectName(QStringLiteral("tsumeOpenFile"));
    open->setAutoDefault(false);
    AutomationMeta::setAccess(open, AutomationMeta::Access::Forbidden);   // ファイルを選ぶダイアログを開く
    connect(open, &QPushButton::clicked, this, &TsumeCollectionHomeBar::openFileRequested);
    row->addWidget(m_name);
    row->addWidget(m_count);
    row->addStretch(1);
    row->addWidget(open);
    return header;
}

QFrame* TsumeCollectionHomeBar::createResumeBand()
{
    auto* band = new QFrame(this);
    AppTheme::setRole(band, AppTheme::Role::PlainBox);
    auto* rows = new QVBoxLayout(band);
    rows->setContentsMargins(14, 10, 14, 10);
    rows->setSpacing(8);
    auto* row = new QHBoxLayout;
    m_resumeCaption = new QLabel(band);
    AppTheme::setRole(m_resumeCaption, AppTheme::Role::MutedText);
    m_resumeTarget = new QLabel(band);
    m_resumeTarget->setObjectName(QStringLiteral("tsumeResumeTarget"));
    m_resumeTarget->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_resumeTarget, AppTheme::Role::BoldText);
    m_random = new QPushButton(tr("ランダムに1題"), band);
    m_random->setObjectName(QStringLiteral("tsumeRandomProblem"));
    m_random->setAutoDefault(false);
    m_random->setToolTip(tr("この問題集の、まだ正解していない問題から1題を選びます"));
    AppTheme::setRole(m_random, AppTheme::Role::SecondaryAction);
    m_resume = new QPushButton(band);
    m_resume->setObjectName(QStringLiteral("tsumeResumeProblem"));
    m_resume->setDefault(true);
    AppTheme::setRole(m_resume, AppTheme::Role::PrimaryAction);
    connect(m_random, &QPushButton::clicked, this, &TsumeCollectionHomeBar::randomRequested);
    connect(m_resume, &QPushButton::clicked, this, &TsumeCollectionHomeBar::resumeRequested);
    row->addWidget(m_resumeCaption);
    row->addWidget(m_resumeTarget, 1);
    row->addWidget(m_random);
    row->addWidget(m_resume);
    rows->addLayout(row);

    auto* dailyRow = new QHBoxLayout;
    auto* dailyCaption = new QLabel(tr("今日の詰将棋"), band);
    AppTheme::setRole(dailyCaption, AppTheme::Role::MutedText);
    m_dailyStatus = new QLabel(band);
    m_dailyStatus->setObjectName(QStringLiteral("tsumeDailyStatus"));
    m_daily = new QPushButton(band);
    m_daily->setObjectName(QStringLiteral("tsumeDailyProblems"));
    m_daily->setAutoDefault(false);
    m_daily->setToolTip(tr("この問題集から毎日5問を選びます。前の日までに正解した問題は選びません"));
    AppTheme::setRole(m_daily, AppTheme::Role::SecondaryAction);
    connect(m_daily, &QPushButton::clicked, this, &TsumeCollectionHomeBar::dailyRequested);
    dailyRow->addWidget(dailyCaption);
    dailyRow->addWidget(m_dailyStatus, 1);
    dailyRow->addWidget(m_daily);
    rows->addLayout(dailyRow);
    return band;
}

void TsumeCollectionHomeBar::setCollections(const QList<Collection>& collections)
{
    for (qsizetype i = 0; i < collections.size();) {
        const int end = groupEnd(collections.at(i).plies);
        QList<Collection> members;
        while (i < collections.size() && collections.at(i).plies <= end) members.append(collections.at(i++));
        addPliesButton(members);
    }
    m_pliesBox->setVisible(!m_pliesButtons.isEmpty());
    updatePliesButtons();
}

void TsumeCollectionHomeBar::addPliesButton(const QList<Collection>& members)
{
    PliesButton entry;
    entry.button = new QPushButton(m_pliesBox);
    entry.first = members.constFirst().plies;
    entry.last = members.constLast().plies;
    entry.button->setObjectName(QStringLiteral("tsumePlies%1").arg(entry.first));
    entry.button->setCheckable(true);
    entry.button->setAutoDefault(false);
    AppTheme::setRole(entry.button, AppTheme::Role::SegmentButton);
    for (const Collection& member : members) entry.count += member.count;

    if (members.size() == 1) {
        entry.button->setProperty(kPliesProperty, entry.first);
        connect(entry.button, &QPushButton::clicked, this, &TsumeCollectionHomeBar::onSingleClicked);
    } else {
        auto* menu = new QMenu(entry.button);
        for (const Collection& member : members) {
            QAction* action = menu->addAction(
                tr("%1手詰（%2題）").arg(QString::number(member.plies), QLocale().toString(member.count)));
            action->setData(member.plies);
            action->setCheckable(true);
        }
        connect(menu, &QMenu::triggered, this, &TsumeCollectionHomeBar::onGroupActionTriggered);
        entry.button->setMenu(menu);
    }
    m_pliesBox->layout()->addWidget(entry.button);
    m_pliesButtons.append(entry);
}

void TsumeCollectionHomeBar::updatePliesButtons()
{
    for (const PliesButton& entry : std::as_const(m_pliesButtons)) {
        const bool current = m_currentPlies >= entry.first && m_currentPlies <= entry.last;
        entry.button->setChecked(current);
        if (QMenu* menu = entry.button->menu()) {
            const QList<QAction*> actions = menu->actions();
            for (QAction* action : actions) action->setChecked(action->data().toInt() == m_currentPlies);
        }
        // まとめたボタンは、開いている問題集の手数を出す（どの手数を開いているかがボタンで分かる）
        const QString plies = entry.first == entry.last || current
            ? tr("%1手詰").arg(current ? m_currentPlies : entry.first)
            : tr("%1〜%2手詰").arg(entry.first).arg(entry.last);
        entry.button->setText(plies);
        entry.button->setToolTip(tr("付属の問題集（%1題）").arg(QLocale().toString(entry.count)));
    }
}

void TsumeCollectionHomeBar::showCollection(const QString& name, const QString& toolTip, int count, int plies)
{
    m_name->setText(name.isEmpty() ? tr("問題集を選んでください") : name);
    m_name->setToolTip(plainToolTip(toolTip));
    m_count->setText(name.isEmpty() ? QString()
                     : plies > 0    ? tr("付属の問題集　%1題").arg(QLocale().toString(count))
                                    : tr("%1題").arg(QLocale().toString(count)));
    m_currentPlies = plies;
    updatePliesButtons();
}

void TsumeCollectionHomeBar::showResume(const Resume& resume)
{
    const bool allSolved = resume.hasProblems && resume.problemNumber == 0;
    m_resumeCaption->setText(resume.started && !allSolved ? tr("前回の続き") : tr("次の問題"));
    m_resumeCaption->setVisible(resume.hasProblems && !allSolved);
    m_resumeTarget->setText(!resume.hasProblems ? tr("解く問題集を選ぶと、ここから始められます。")
                            : allSolved         ? tr("%1の問題をすべて正解しました。").arg(resume.collection)
                                                : tr("%1 第%2問").arg(resume.collection).arg(resume.problemNumber));
    m_resume->setText(resume.started ? tr("続きから解く") : tr("解き始める"));
    m_resume->setEnabled(resume.problemNumber > 0);
    m_random->setEnabled(resume.hasProblems);
}

void TsumeCollectionHomeBar::showDaily(const Daily& daily)
{
    const int remaining = daily.total - daily.solved;
    QStringList parts;
    if (daily.total > 0) parts.append(tr("%1/%2問 正解").arg(daily.solved).arg(daily.total));
    if (daily.averageSec > 0) parts.append(tr("平均 %1").arg(TsumePlayStatusPresenter::durationText(daily.averageSec)));
    if (daily.streakDays > 0) parts.append(tr("%1日連続").arg(daily.streakDays));
    m_dailyStatus->setText(parts.join(QStringLiteral("　・　")));
    m_daily->setText(remaining > 0 && daily.solved > 0 ? tr("残り%1問を解く").arg(remaining)
                     : remaining > 0 || daily.total == 0 ? tr("今日の%1問を解く").arg(daily.total > 0 ? daily.total : 5)
                                                         : tr("もう一度解く"));
    m_daily->setEnabled(daily.total > 0);
}

void TsumeCollectionHomeBar::onSingleClicked()
{
    updatePliesButtons();   // 押した見た目は、問題集が開いてから変える
    emit collectionRequested(sender()->property(kPliesProperty).toInt());
}

void TsumeCollectionHomeBar::onGroupActionTriggered(QAction* action)
{
    updatePliesButtons();
    emit collectionRequested(action->data().toInt());
}
