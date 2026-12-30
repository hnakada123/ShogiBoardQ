/// @file mistakereviewdialog.cpp
/// @brief 過去の悪手の復習帳の画面の実装

#include "mistakereviewdialog.h"

#include "analysissettings.h"
#include "apptheme.h"
#include "dialogutils.h"
#include "kifuanalysislistmodel.h"
#include "kifupresentation.h"
#include "plaintooltip.h"
#include "pvtext.h"
#include "usimove.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <algorithm>
#include <optional>

namespace {

enum Column { AddedColumn, PlayersColumn, PlyColumn, MoveColumn, VerdictColumn, LossColumn, NextColumn, ColumnCount };

QString verdictText(const MistakeQuestion& question)
{
    using Quality = KifuAnalysisRow::MoveQuality;
    switch (question.quality) {
    case MistakeQuestion::Quality::Inaccuracy: return KifuAnalysisListModel::qualityName(Quality::Inaccuracy);
    case MistakeQuestion::Quality::Mistake: return KifuAnalysisListModel::qualityName(Quality::Mistake);
    case MistakeQuestion::Quality::Blunder: return KifuAnalysisListModel::qualityName(Quality::Blunder);
    case MistakeQuestion::Quality::None: break;
    }
    return {};
}

QString lossText(const MistakeQuestion& question)
{
    switch (question.swing) {
    case MistakeQuestion::Swing::MissedMate:
        return KifuAnalysisListModel::mateSwingName(KifuAnalysisRow::MateSwing::MissedMate);
    case MistakeQuestion::Swing::AllowedMate:
        return KifuAnalysisListModel::mateSwingName(KifuAnalysisRow::MateSwing::AllowedMate);
    case MistakeQuestion::Swing::None: break;
    }
    return KifuAnalysisListModel::percentText(question.loss);
}

QString dateText(const QDateTime& utc)
{
    return QLocale().toString(utc.toLocalTime().date(), QStringLiteral("yyyy/MM/dd"));
}

} // namespace

MistakeReviewDialog::MistakeReviewDialog(MistakeDeck* deck, const QStringList& ownNames, QWidget* parent)
    : AppDialog(parent)
    , m_deck(deck)
    , m_headline(new QLabel(this))
{
    setObjectName(QStringLiteral("mistakeReviewDialog"));
    setWindowTitle(tr("過去の悪手の復習"));

    m_headline->setObjectName(QStringLiteral("mistakeReviewHeadline"));
    m_headline->setTextFormat(Qt::PlainText);
    m_headline->setWordWrap(true);
    AppTheme::setRole(m_headline, AppTheme::Role::BoldText);

    createTable();

    m_autoAdd = new QCheckBox(tr("棋譜解析のたびに、自分の悪手・疑問手を入れる"), this);
    m_autoAdd->setObjectName(QStringLiteral("mistakeReviewAutoAdd"));
    m_autoAdd->setChecked(AnalysisSettings::mistakeReviewAutoAdd());
    m_autoAdd->setToolTip(plainToolTip(QStringList{
        tr("棋譜の対局者名が次の名前と同じ側の手を入れます。名前は、対局開始の画面の対局者名と、"
           "棋譜ライブラリの戦績で指定した名前です。"),
        ownNames.join(tr("、"))}));
    connect(m_autoAdd, &QCheckBox::toggled, this, &MistakeReviewDialog::updateButtons);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_start = buttons->addButton(tr("今日の復習を始める"), QDialogButtonBox::ActionRole);
    m_start->setObjectName(QStringLiteral("mistakeReviewStart"));
    AppTheme::setRole(m_start, AppTheme::Role::PrimaryAction);
    m_solve = buttons->addButton(tr("選んだ問題を解く"), QDialogButtonBox::ActionRole);
    m_solve->setObjectName(QStringLiteral("mistakeReviewSolve"));
    m_remove = buttons->addButton(tr("選んだ問題を消す…"), QDialogButtonBox::ActionRole);
    m_remove->setObjectName(QStringLiteral("mistakeReviewRemove"));
    connect(m_start, &QPushButton::clicked, this, &MistakeReviewDialog::onStartClicked);
    connect(m_solve, &QPushButton::clicked, this, &MistakeReviewDialog::onSolveSelectedClicked);
    connect(m_remove, &QPushButton::clicked, this, &MistakeReviewDialog::onRemoveSelectedClicked);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* layout = contentLayout();
    layout->addWidget(m_headline);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_autoAdd);
    layout->addWidget(buttons);
    setupFontScale(AnalysisSettings::mistakeReviewDialogFontSize, {AnalysisSettings::mistakeReviewDialogSize});
    reload();
}

void MistakeReviewDialog::createTable()
{
    m_table = new QTableWidget(0, ColumnCount, this);
    m_table->setObjectName(QStringLiteral("mistakeReviewTable"));
    m_table->setHorizontalHeaderLabels(
        {tr("入れた日"), tr("対局"), tr("手数"), tr("実戦の手"), tr("判定"), tr("損失"), tr("次の復習")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setWordWrap(false);
    m_table->verticalHeader()->hide();
    QHeaderView* header = m_table->horizontalHeader();
    header->setSectionResizeMode(QHeaderView::ResizeToContents);
    header->setSectionResizeMode(PlayersColumn, QHeaderView::Stretch);
    connect(m_table, &QTableWidget::itemSelectionChanged, this, &MistakeReviewDialog::updateButtons);
    connect(m_table, &QTableWidget::cellDoubleClicked, this, &MistakeReviewDialog::onSolveSelectedClicked);
}

void MistakeReviewDialog::reload()
{
    m_entries = m_deck->entries();
    m_table->setRowCount(static_cast<int>(m_entries.size()));
    int due = 0;
    for (int row = 0; row < m_table->rowCount(); ++row) {
        const MistakeDeck::Entry& entry = m_entries.at(row);
        const MistakeQuestion& question = entry.question;
        if (entry.due) ++due;
        const QString players = question.blackName.isEmpty() && question.whiteName.isEmpty()
            ? tr("（対局者名なし）")
            : tr("%1 対 %2").arg(question.blackName.isEmpty() ? QStringLiteral("-") : question.blackName,
                                 question.whiteName.isEmpty() ? QStringLiteral("-") : question.whiteName);
        const std::optional<UsiMove> preceding = UsiMove::parse(question.precedingMove);
        const PvText played = PvText::play(question.sfen, QStringList{question.playedMove},
                                           preceding ? preceding->to : BoardSquare{});
        const QString texts[ColumnCount] = {
            dateText(entry.addedAt),
            players,
            QString::number(question.ply),
            KifuPresentation::pvMove(played, 1),
            verdictText(question),
            lossText(question),
            entry.due ? tr("今日") : dateText(entry.nextReview),
        };
        for (int column = 0; column < ColumnCount; ++column) {
            auto* item = new QTableWidgetItem(texts[column]);
            if (column == PlyColumn || column == LossColumn)
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (column == PlayersColumn) item->setToolTip(plainToolTip(players));
            m_table->setItem(row, column, item);
        }
    }
    updateHeadline(due);
    updateButtons();
}

void MistakeReviewDialog::updateHeadline(int due)
{
    const int total = static_cast<int>(m_entries.size());
    QString text;
    if (total == 0) {
        text = tr("まだ問題がありません。棋譜解析をすると自分の悪手・疑問手が入り、解析の結果の"
                  "「復習ドリル…」からも入れられます。解いた問題は、日をあけてもう一度出します。");
    } else if (due > 0) {
        text = tr("今日の復習は %1問です（全部で %2問）").arg(due).arg(total);
    } else {
        // 期限の来ていない問題は、復習の日の近い順に並んでいる
        text = tr("今日の復習は終わりました。次は %1 です（全部で %2問）")
                   .arg(dateText(m_entries.constFirst().nextReview)).arg(total);
    }
    DialogUtils::setWrappedText(m_headline, text);
}

QList<int> MistakeReviewDialog::selectedRows() const
{
    QList<int> rows;
    const QModelIndexList indexes = m_table->selectionModel()->selectedRows();
    for (const QModelIndex& index : indexes) rows.append(index.row());
    std::sort(rows.begin(), rows.end());
    return rows;
}

void MistakeReviewDialog::updateButtons()
{
    AnalysisSettings::mistakeReviewAutoAdd.set(m_autoAdd->isChecked());
    const bool anyDue = !m_entries.isEmpty() && m_entries.constFirst().due;
    const bool anySelected = !selectedRows().isEmpty();
    m_start->setEnabled(anyDue);
    m_solve->setEnabled(anySelected);
    m_remove->setEnabled(anySelected);
}

void MistakeReviewDialog::onStartClicked()
{
    QList<MistakeQuestion> questions;
    for (const MistakeDeck::Entry& entry : std::as_const(m_entries)) {
        if (!entry.due || questions.size() >= kSessionQuestions) break;
        questions.append(entry.question);
    }
    if (!questions.isEmpty()) emit drillRequested(questions);
}

void MistakeReviewDialog::onSolveSelectedClicked()
{
    QList<MistakeQuestion> questions;
    const QList<int> rows = selectedRows();
    for (const int row : rows) questions.append(m_entries.at(row).question);
    if (!questions.isEmpty()) emit drillRequested(questions);
}

void MistakeReviewDialog::onRemoveSelectedClicked()
{
    const QList<int> rows = selectedRows();
    if (rows.isEmpty()
        || !DialogUtils::confirmAction(this, tr("選んだ問題を消す"),
                                       tr("選んだ %1問を復習帳から消します。元に戻せません。").arg(rows.size()),
                                       tr("消す"), QMessageBox::Warning))
        return;
    QStringList keys;
    for (const int row : rows) keys.append(m_entries.at(row).key);
    if (!m_deck->remove(keys)) DialogUtils::warning(this, tr("過去の悪手の復習"), m_deck->error());
    reload();
}
