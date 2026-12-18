#include "tsumepiecerolewindow.h"

#include "applicationfonts.h"
#include "dialogfontscale.h"
#include "kifupresentation.h"
#include "movefont.h"
#include "tablebuttondelegate.h"
#include "tsumeshogisettings.h"
#include "usimove.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableView>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>

namespace {
using Outcome = TsumePieceRole::Outcome;

/// 手 usi の移動先（読めなければ無効なマス）
BoardSquare destinationOf(const QString& usi)
{
    const std::optional<UsiMove> move = UsiMove::parse(usi);
    return move ? move->to : BoardSquare{};
}

QString outcomeText(const Outcome& outcome)
{
    switch (outcome.kind) {
    case Outcome::Kind::Pending: return TsumePieceRoleWindow::tr("確認中…");
    case Outcome::Kind::Mate: return TsumePieceRoleWindow::tr("あと%1手で詰み").arg(outcome.plies);
    case Outcome::Kind::NoMate: return TsumePieceRoleWindow::tr("詰まない");
    case Outcome::Kind::Unknown: return TsumePieceRoleWindow::tr("未確認");
    case Outcome::Kind::Illegal: return TsumePieceRoleWindow::tr("指せない");
    }
    return {};
}

/// 駒を除いた局面1つの結果の文
QString removalText(const TsumePieceRole::Removal& removal)
{
    if (removal.exposesKing)
        return TsumePieceRoleWindow::tr("玉方の玉に王手がかかります（攻め方の駒の利きを止めています）。この局面は調べません。");
    switch (removal.outcome.kind) {
    case Outcome::Kind::Pending: return TsumePieceRoleWindow::tr("確認中…");
    case Outcome::Kind::Mate: return TsumePieceRoleWindow::tr("%1手で詰みます。").arg(removal.outcome.plies);
    case Outcome::Kind::NoMate: return TsumePieceRoleWindow::tr("詰みません。");
    case Outcome::Kind::Unknown:
    case Outcome::Kind::Illegal: break;
    }
    return TsumePieceRoleWindow::tr("判定時間内に確かめられませんでした。");
}

QString noteOf(const TsumePieceRole::Finding& finding)
{
    using Kind = Outcome::Kind;
    if (finding.original.kind == Kind::Illegal) return TsumePieceRoleWindow::tr("この駒が無いときだけ指せる応手");
    if (finding.removed.kind == Kind::Illegal) return TsumePieceRoleWindow::tr("この駒が無いと指せない応手");
    QString note;
    if (finding.original.kind == Kind::Mate && finding.removed.kind == Kind::NoMate)
        note = TsumePieceRoleWindow::tr("この駒で詰む");
    else if (finding.original.kind == Kind::Mate && finding.removed.kind == Kind::Mate)
        note = TsumePieceRoleWindow::tr("この駒で手数が変わる");
    else if (finding.original.kind == Kind::NoMate && finding.removed.kind == Kind::Mate)
        note = TsumePieceRoleWindow::tr("この駒があると詰まない");
    if (finding.pieceMoves) note += TsumePieceRoleWindow::tr("（詰み手順でこの駒が動く）");
    return note;
}
} // namespace

TsumePieceRoleWindow::TsumePieceRoleWindow(const TsumePieceRole* role, QWidget* parent)
    : AppDialog(parent)
    , m_role(role)
    , m_model(new TsumePieceRoleModel(this))
    , m_heading(new QLabel(this))
    , m_summary(new QLabel(this))
    , m_table(new QTableView(this))
    , m_status(new QLabel(this))
{
    setObjectName(QStringLiteral("tsumePieceRoleWindow"));
    setWindowTitle(tr("この駒の働き"));
    auto* layout = new QVBoxLayout(this);
    m_heading->setObjectName(QStringLiteral("tsumePieceRoleHeading"));
    m_heading->setWordWrap(true);
    QFont headingFont = m_heading->font();
    headingFont.setBold(true);
    m_heading->setFont(headingFont);
    layout->addWidget(m_heading);

    m_summary->setObjectName(QStringLiteral("tsumePieceRoleSummary"));
    m_summary->setWordWrap(true);
    m_summary->setTextFormat(Qt::PlainText);
    m_summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_summary);

    m_table->setObjectName(QStringLiteral("tsumePieceRoleTable"));
    m_table->setModel(m_model);
    // 盤に出せる行には、ほかの表の「盤面」列と同じ盤の印のボタンを出す（押せることを文で知らせない）。
    // 行のどこを押しても同じ
    m_table->setItemDelegateForColumn(TsumePieceRoleModel::Board,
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
    connect(m_table, &QTableView::clicked, this, &TsumePieceRoleWindow::rowActivated);
    connect(m_table, &QTableView::activated, this, &TsumePieceRoleWindow::rowActivated);
    // 見出しの ResizeToContents は、列の追加・リセットでは測り直すが、行の追加では測り直さない。開いた後に
    // 見つかった行の応手・結果が見出しの幅で切れないよう、行を足したら測り直す
    connect(m_model, &QAbstractItemModel::rowsInserted, this, &TsumePieceRoleWindow::fitColumnsToRows);
    layout->addWidget(m_table, 1);

    m_status->setObjectName(QStringLiteral("tsumePieceRoleStatus"));
    m_status->setWordWrap(true);
    layout->addWidget(m_status);

    auto* buttons = new QHBoxLayout;
    auto* fontDecrease = new QToolButton(this);
    fontDecrease->setObjectName(QStringLiteral("tsumePieceRoleFontDecrease"));
    auto* fontIncrease = new QToolButton(this);
    fontIncrease->setObjectName(QStringLiteral("tsumePieceRoleFontIncrease"));
    buttons->addWidget(fontDecrease);
    buttons->addWidget(fontIncrease);
    buttons->addStretch();
    auto* close = new QPushButton(tr("閉じる"), this);
    close->setObjectName(QStringLiteral("tsumePieceRoleClose"));
    close->setAutoDefault(false);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    buttons->addWidget(close);
    layout->addLayout(buttons);

    DialogFontScale::Options fontOptions;
    fontOptions.decrease = fontDecrease;
    fontOptions.increase = fontIncrease;
    fontOptions.size = TsumeshogiSettings::pieceRoleWindowSize;
    setupFontScale(TsumeshogiSettings::tsumePieceRoleFontSize, fontOptions);

    if (m_role) connect(m_role, &TsumePieceRole::changed, this, &TsumePieceRoleWindow::refresh);
    refresh();
}

void TsumePieceRoleWindow::syncReportCache()
{
    const quint64 reportRev = m_role->reportRevision();
    if (m_cachedReportRevision == reportRev) return;

    m_cachedReportRevision = reportRev;
    m_cachedFindingsRevision = std::numeric_limits<quint64>::max();
    m_rowCache.clear();
    m_solutionDestAtPly.clear();

    const TsumePieceRole::Report& report = m_role->report();
    if (!report.startSfen.isEmpty() && !report.solution.isEmpty()) {
        m_solutionPv = PvText::play(report.startSfen, report.solution);
        m_solutionDestAtPly.reserve(report.solution.size());
        for (const QString& usi : report.solution) {
            m_solutionDestAtPly.append(destinationOf(usi));
        }
    } else {
        m_solutionPv = PvText{};
    }

    const QString piece = KifuPresentation::piece(report.piece, report.square);
    m_heading->setText(piece.isEmpty() ? QString() : tr("%1 の働き").arg(piece));
}

void TsumePieceRoleWindow::refresh()
{
    if (!m_role) return;
    syncReportCache();
    m_summary->setText(summaryText());
    const quint64 findingsRev = m_role->findingsRevision();
    if (m_cachedFindingsRevision != findingsRev) {
        m_cachedFindingsRevision = findingsRev;
        m_model->setRows(rows());
    }
    m_status->setText(statusText());
}

QString TsumePieceRoleWindow::solutionMoveText(int ply) const
{
    if (ply <= 0) return {};
    return KifuPresentation::pvMove(m_solutionPv, ply);
}

QString TsumePieceRoleWindow::summaryText() const
{
    const TsumePieceRole::Report& report = m_role->report();
    if (report.piece == Piece::None) return {};
    QStringList lines;

    // 正解手順での駒の動き
    if (report.movedAt.isEmpty() && report.capturedAt == 0) {
        lines.append(tr("正解手順では動きません。"));
    } else {
        QStringList moves;
        for (const int ply : report.movedAt) moves.append(tr("%1手目 %2").arg(ply).arg(solutionMoveText(ply)));
        if (!moves.isEmpty()) lines.append(tr("正解手順で動かす手: %1").arg(moves.join(tr("、"))));
        if (report.capturedAt > 0)
            lines.append(tr("正解手順の%1手目 %2 で取られます。").arg(report.capturedAt).arg(solutionMoveText(report.capturedAt)));
    }

    // 駒を除いた局面
    if (report.toDefenderHand.applicable)
        lines.append(tr("除いて玉方の持駒にすると: %1").arg(removalText(report.toDefenderHand)));
    if (report.removed.applicable)
        lines.append(tr("除いて駒箱に入れると: %1").arg(removalText(report.removed)));

    if (report.sameLength) {
        lines.append(tr("この駒を除いて玉方の持駒にしても、正解手順と同じ%1手で詰みます。正解手順の手数には効いていない駒です"
                        "（その先の変化は調べていません）。")
                         .arg(report.solution.size()));
    }

    // 正解手順の局面
    if (report.lineChecked) {
        if (report.lastFailingPly == 0) {
            lines.append(tr("正解手順の局面のうち、この駒が無いと同じ手数で詰まないのは開始局面だけです。"));
        } else if (report.lastFailingPly > 0) {
            lines.append(tr("正解手順で、この駒が無いと同じ手数で詰まない最後の局面: %1手目 %2 の後")
                             .arg(report.lastFailingPly)
                             .arg(solutionMoveText(report.lastFailingPly)));
        } else {
            lines.append(tr("正解手順の局面では、この駒が無くても同じ手数で詰みます。"));
        }
        if (report.comparablePlies < report.solution.size()) {
            lines.append(tr("除いた局面では正解手順の%1手目を指せないので、その後の局面は比べていません。")
                             .arg(report.comparablePlies + 1));
        }
    }

    // 応手
    if (report.repliesChecked) {
        if (report.findings.isEmpty()) {
            lines.append(tr("正解手順の玉方の手番の局面に、この駒の有無で結果の変わる応手（変化）はありませんでした。"));
        } else {
            const auto choosable = std::count_if(report.findings.cbegin(), report.findings.cend(),
                                                 [](const TsumePieceRole::Finding& f) {
                                                     return f.original.kind != Outcome::Kind::Illegal;
                                                 });
            QString line = tr("この駒の有無で結果の変わる応手（変化）: %1通り。").arg(report.findings.size());
            if (choosable < report.findings.size())
                line += tr("薄い行は、この駒があると指せない応手なので、盤には出せません。");
            lines.append(line);
        }
    }
    if (report.unknownCount > 0) {
        lines.append(tr("判定時間内に確かめられなかった局面: %1（判定時間を増やすと確かめられることがあります）")
                         .arg(report.unknownCount));
    }
    return lines.join(QLatin1Char('\n'));
}

QString TsumePieceRoleWindow::statusText() const
{
    using Stage = TsumePieceRole::Stage;
    const QString progress = QStringLiteral("%1 / %2").arg(m_role->checkedCount()).arg(m_role->totalCount());
    switch (m_role->stage()) {
    case Stage::Idle: return {};
    case Stage::Removal: return tr("駒を除いた局面の詰みを確かめています… %1").arg(progress);
    case Stage::Line: return tr("正解手順の局面を、駒を除いて確かめています… %1").arg(progress);
    case Stage::Replies: return tr("玉方の応手の後の詰みを、駒の有無で比べています… %1").arg(progress);
    case Stage::Done: return tr("調べ終えました。");
    case Stage::Cancelled: return tr("中止しました。");
    }
    return {};
}

TsumePieceRoleModel::Row TsumePieceRoleWindow::formatFindingRow(const TsumePieceRole::Finding& finding) const
{
    TsumePieceRoleModel::Row row;
    row.ply = finding.ply;
    row.move = finding.move;
    row.plyText = tr("%1手目").arg(finding.ply + 1);
    // 駒がある局面で指せない応手は、除いた局面の上で 1 手だけ表記する（開始局面からの再再生を避ける）
    const bool legalWithPiece = finding.original.kind != Outcome::Kind::Illegal;
    const QString posBefore = m_role->positionSfenAt(finding.ply, !legalWithPiece);
    const BoardSquare prevDest = (finding.ply > 0 && finding.ply <= m_solutionDestAtPly.size())
        ? m_solutionDestAtPly.at(finding.ply - 1)
        : BoardSquare{};
    row.reply = KifuPresentation::pvMove(PvText::play(posBefore, QStringList{finding.move}, prevDest), 1);
    row.withPiece = outcomeText(finding.original);
    row.withoutPiece = outcomeText(finding.removed);
    row.note = noteOf(finding);
    row.choosable = legalWithPiece
        && (finding.original.kind == Outcome::Kind::Mate || finding.original.kind == Outcome::Kind::NoMate);

    QStringList tips;
    const BoardSquare replyTo = destinationOf(finding.move);
    if (finding.original.kind == Outcome::Kind::Mate && !finding.originalAfterSfen.isEmpty()) {
        tips.append(tr("この駒ありの詰み手順: %1")
                        .arg(KifuPresentation::pv(PvText::play(finding.originalAfterSfen, finding.original.line, replyTo))));
    }
    if (finding.removed.kind == Outcome::Kind::Mate && !finding.removedAfterSfen.isEmpty()) {
        tips.append(tr("除いたときの詰み手順: %1")
                        .arg(KifuPresentation::pv(PvText::play(finding.removedAfterSfen, finding.removed.line, replyTo))));
    }
    row.toolTip = tips.join(QLatin1Char('\n'));
    return row;
}

QList<TsumePieceRoleModel::Row> TsumePieceRoleWindow::rows()
{
    const TsumePieceRole::Report& report = m_role->report();
    QList<TsumePieceRoleModel::Row> result;
    result.reserve(report.findings.size());
    for (const TsumePieceRole::Finding& finding : report.findings) {
        const FindingKey key{finding.ply, finding.move};
        auto it = m_rowCache.constFind(key);
        if (it == m_rowCache.cend()) {
            it = m_rowCache.insert(key, formatFindingRow(finding));
        }
        result.append(*it);
    }
    return result;
}

void TsumePieceRoleWindow::fitColumnsToRows()
{
    // 最後の列（備考）は残りの幅まで伸ばすので測らない（resizeColumnToContents は伸びを外す）。ほかの列の
    // 幅を変えると、見出しが伸ばす列も含めて測り直す
    for (int column = 0; column < TsumePieceRoleModel::ColumnCount - 1; ++column)
        m_table->resizeColumnToContents(column);
}

void TsumePieceRoleWindow::rowActivated(const QModelIndex& index)
{
    if (!index.isValid() || index.row() >= m_model->rowCount()) return;
    const TsumePieceRoleModel::Row& row = m_model->rows().at(index.row());
    if (!row.choosable) return;
    emit findingChosen(row.ply, row.move);
}
