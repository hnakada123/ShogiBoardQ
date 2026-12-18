#include "tsumereplylistwindow.h"

#include "applicationfonts.h"
#include "dialogfontscale.h"
#include "kifupresentation.h"
#include "movefont.h"
#include "pvtext.h"
#include "shogiposition.h"
#include "tablebuttondelegate.h"
#include "tsumelinereplay.h"
#include "tsumereplysurvey.h"
#include "tsumeshogisettings.h"
#include "usimove.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
/// 手 usi の移動先（読めなければ無効なマス）
BoardSquare destinationOf(const QString& usi)
{
    const std::optional<UsiMove> move = UsiMove::parse(usi);
    return move ? move->to : BoardSquare{};
}

/// 盤に出している応手の行だけを、表の書体と文字サイズを保ったまま太字にする
class ShownRowBoldDelegate final : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (index.data(TsumeReplyListModel::ShownRole).toBool()) {
            option->font.setBold(true);
        }
    }
};
} // namespace

TsumeReplyListWindow::TsumeReplyListWindow(const TsumeLineReplay* replay, const TsumeReplySurvey* survey, QWidget* parent)
    : AppDialog(parent)
    , m_replay(replay)
    , m_survey(survey)
    , m_model(new TsumeReplyListModel(this))
    , m_heading(new QLabel(this))
    , m_table(new QTableView(this))
    , m_status(new QLabel(this))
{
    setObjectName(QStringLiteral("tsumeReplyListWindow"));
    setWindowTitle(tr("玉方の応手の一覧"));
    auto* layout = new QVBoxLayout(this);
    m_heading->setObjectName(QStringLiteral("tsumeReplyListHeading"));
    m_heading->setWordWrap(true);
    layout->addWidget(m_heading);

    m_table->setObjectName(QStringLiteral("tsumeReplyListTable"));
    m_table->setModel(m_model);
    m_table->setItemDelegate(new ShownRowBoldDelegate(m_table));
    // どの行にも、ほかの表の「盤面」列と同じ盤の印のボタンを出す（押せることを文で知らせない）。行のどこを押しても同じ
    m_table->setItemDelegateForColumn(TsumeReplyListModel::Board,
                                      new TableButtonDelegate(m_table, TableButtonDelegate::Face::BoardIcon));
    m_table->setMouseTracking(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setWordWrap(false);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    QHeaderView* header = m_table->horizontalHeader();
    header->setSectionResizeMode(QHeaderView::ResizeToContents);
    header->setStretchLastSection(true);
    header->setHighlightSections(false);
    // 応手の表記は手順の帯と同じ書体
    ApplicationFonts::useJapaneseFont(m_table, MoveFont::usesJapaneseFont());
    connect(m_table, &QTableView::clicked, this, &TsumeReplyListWindow::rowActivated);
    connect(m_table, &QTableView::activated, this, &TsumeReplyListWindow::rowActivated);
    layout->addWidget(m_table, 1);

    m_status->setObjectName(QStringLiteral("tsumeReplyListStatus"));
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    auto* buttons = new QHBoxLayout;
    auto* fontDecrease = new QToolButton(this);
    fontDecrease->setObjectName(QStringLiteral("tsumeReplyListFontDecrease"));
    auto* fontIncrease = new QToolButton(this);
    fontIncrease->setObjectName(QStringLiteral("tsumeReplyListFontIncrease"));
    buttons->addWidget(fontDecrease);
    buttons->addWidget(fontIncrease);
    buttons->addStretch();
    auto* close = new QPushButton(tr("閉じる"), this);
    close->setObjectName(QStringLiteral("tsumeReplyListClose"));
    close->setAutoDefault(false);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    buttons->addWidget(close);
    layout->addLayout(buttons);

    DialogFontScale::Options fontOptions;
    fontOptions.decrease = fontDecrease;
    fontOptions.increase = fontIncrease;
    fontOptions.size = TsumeshogiSettings::replyListWindowSize;
    setupFontScale(TsumeshogiSettings::tsumeReplyListFontSize, fontOptions);

    if (m_survey) {
        connect(m_survey, &TsumeReplySurvey::changed, this, &TsumeReplyListWindow::refresh);
    }
    refresh();
}

void TsumeReplyListWindow::refresh()
{
    if (!m_replay || !m_survey) return;
    const int ply = m_replay->choicePly();
    // 解く画面が survey に頼んだ局面と、表示中の手順の局面が合うときだけ並べる
    const bool listed = ply >= 0 && !m_survey->position().isEmpty() && m_survey->position() == m_replay->positionAt(ply);
    m_ply = listed ? ply : -1;
    m_model->setRows(listed ? rowsAt(ply) : QList<TsumeReplyListModel::Row>{});
    m_heading->setText(headingAt(listed ? ply : -1));
    m_status->setText(statusAt(ply, listed));
    // 盤に出している応手の行を選ぶ（押したことにはしない）
    const int shown = listed ? m_model->rowOf(m_replay->moves().value(ply)) : -1;
    if (shown < 0) {
        m_table->clearSelection();
        return;
    }
    const QModelIndex index = m_model->index(shown, 0);
    m_table->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    m_table->scrollTo(index);
}

QString TsumeReplyListWindow::headingAt(int ply) const
{
    if (!m_replay || ply <= 0) return {};
    const int rev = m_replay->lineRevision();
    if (m_cachedHeadingRev != rev || m_cachedHeadingPly != ply) {
        const PvText line = PvText::play(m_replay->positionAt(0), m_replay->moves().mid(0, ply));
        m_cachedHeadingMove = KifuPresentation::pvMove(line, ply);
        m_cachedHeadingRev = rev;
        m_cachedHeadingPly = ply;
    }
    return tr("%1手目 %2 の後に玉方が指せる応手（%3通り）")
        .arg(ply).arg(m_cachedHeadingMove).arg(m_model->rowCount());
}

QString TsumeReplyListWindow::statusAt(int ply, bool listed) const
{
    if (!m_replay || !m_survey) return {};
    if (!m_replay->available())
        return m_replay->loading() ? tr("手順を確認しています…") : tr("手順を再生している間、玉方の手番の局面の応手を並べます。");
    if (ply < 0) return tr("攻め方が指した後の局面（玉方の手番）へ進むと、玉方が指せる応手を並べます。");
    if (!listed) return tr("応手を並べています…");
    if (m_survey->checking())
        return tr("応手の後の詰みを確かめています… %1 / %2").arg(m_survey->checkedCount()).arg(m_model->rowCount());
    return tr("長く粘る応手から順に並べています。");
}

QList<TsumeReplyListModel::Row> TsumeReplyListWindow::rowsAt(int ply) const
{
    using State = TsumeReplySurvey::Entry::State;
    const QString position = m_replay->positionAt(ply);
    // 応手の表記は手順の帯と同じ（攻め方の手の移動先へ指す応手は「同」）
    const BoardSquare previousTo = ply > 0 ? destinationOf(m_replay->moves().value(ply - 1)) : BoardSquare{};
    if (m_cachedPosition != position || m_cachedPreviousTo != previousTo) {
        m_cachedPosition = position;
        m_cachedPreviousTo = previousTo;
        m_cachedReplyTexts.clear();
        m_cachedSurplusTexts.clear();
    }

    const QString shownMove = m_replay->moves().value(ply);
    // 元の手順の上の局面なら、元の手順の応手に印を付ける
    const auto& variation = m_replay->variation();
    const bool onBase = !variation || ply <= variation->firstPly;
    const QString baseMove = onBase ? m_replay->baseMoves().value(ply) : QString();
    const QString baseNote = m_replay->base() == TsumeLineReplay::Base::Solution ? tr("正解手順") : tr("対局の手順");
    const std::optional<Position> board = Position::fromSfen(position);
    const Turn attacker = board ? opponent(board->sideToMove()) : Turn::Black;

    QList<TsumeReplyListModel::Row> rows;
    const QList<TsumeReplySurvey::Entry> entries = m_survey->entries();
    rows.reserve(entries.size());
    for (const TsumeReplySurvey::Entry& entry : entries) {
        TsumeReplyListModel::Row row;
        row.move = entry.move;
        auto replyIt = m_cachedReplyTexts.constFind(entry.move);
        if (replyIt == m_cachedReplyTexts.cend()) {
            const QString formatted = KifuPresentation::pvMove(PvText::play(position, {entry.move}, previousTo), 1);
            replyIt = m_cachedReplyTexts.insert(entry.move, formatted);
        }
        row.reply = *replyIt;
        row.shown = entry.move == shownMove;
        if (entry.move == baseMove) row.note = baseNote;
        else if (row.shown) row.note = tr("表示中");
        switch (entry.state) {
        case State::Mate: {
            row.result = tr("あと%1手で詰み").arg(entry.plies);
            auto surplusIt = m_cachedSurplusTexts.constFind(entry.mateSfen);
            if (surplusIt == m_cachedSurplusTexts.cend()) {
                const std::optional<Position> mate = Position::fromSfen(entry.mateSfen);
                const QString handText = mate ? KifuPresentation::hand(*mate, attacker) : QString();
                surplusIt = m_cachedSurplusTexts.insert(entry.mateSfen, handText);
            }
            row.surplus = *surplusIt;
            row.toolTipKey = entry.mateSfen;
            const QString afterSfen = entry.sfen;
            const QStringList mateLine = entry.line;
            const BoardSquare replyTo = destinationOf(entry.move);
            row.toolTipProvider = [afterSfen, mateLine, replyTo]() {
                const PvText line = PvText::play(afterSfen, mateLine, replyTo);
                return tr("詰み手順: %1").arg(KifuPresentation::pv(line));
            };
            break;
        }
        case State::NoMate:
            row.result = tr("詰まない");
            break;
        case State::Unknown:
            row.result = tr("未確認");
            row.toolTip = tr("判定時間内に確かめられませんでした。判定時間を増やすと確かめ直します。");
            if (!entry.detail.isEmpty()) row.toolTip += QLatin1Char('\n') + entry.detail;
            row.toolTipKey = row.toolTip;
            break;
        case State::Checking:
            row.result = tr("確認中…");
            break;
        }
        rows.append(std::move(row));
    }
    return rows;
}

void TsumeReplyListWindow::rowActivated(const QModelIndex& index)
{
    if (m_ply < 0 || !index.isValid() || index.row() >= m_model->rowCount()) return;
    emit replyChosen(m_ply, m_model->rows().at(index.row()).move);
}
