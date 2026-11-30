/// @file kifuanalysisdetailview.cpp
/// @brief 棋譜解析の結果の表で選んだ手の説明の実装

#include "kifuanalysisdetailview.h"

#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

#include "elidelabel.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisstyle.h"
#include "movefont.h"
#include "opaquebackground.h"
#include "panelbutton.h"

namespace {
QString colored(const QString& text, const QColor& color, bool bold = false)
{
    const QString span = QStringLiteral("<span style=\"color:%1\">%2</span>").arg(color.name(), text.toHtmlEscaped());
    return bold ? QStringLiteral("<b>%1</b>").arg(span) : span;
}

QString muted(const QString& text)
{
    return colored(text, KifuAnalysisStyle::mutedText());
}

/// 「互角 +64」（形勢の言葉は有利な側の色）
QString scoreHtml(const UsiScore& score)
{
    return colored(KifuAnalysisListModel::judgementText(score), KifuAnalysisStyle::judgementColor(score), true)
        + QStringLiteral("&nbsp;") + KifuAnalysisListModel::evaluationText(score).toHtmlEscaped();
}

QString sideName(Turn side)
{
    return side == Turn::Black ? KifuAnalysisDetailView::tr("先手") : KifuAnalysisDetailView::tr("後手");
}
} // namespace

KifuAnalysisDetailView::KifuAnalysisDetailView(QWidget* parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("analysisDetailView"));
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

    m_placeholder = new QLabel(tr("表の行を選ぶと、その手の判定の理由と、実戦と最善の進行をここに表示します。"), this);
    m_placeholder->setObjectName(QStringLiteral("analysisDetailPlaceholder"));
    m_placeholder->setWordWrap(true);
    m_placeholder->setAlignment(Qt::AlignCenter);
    QPalette palette = m_placeholder->palette();
    palette.setColor(QPalette::WindowText, KifuAnalysisStyle::mutedText());
    m_placeholder->setPalette(palette);

    m_content = new QWidget(this);
    auto* header = new QHBoxLayout;
    header->setSpacing(10);
    m_heading = new QLabel(m_content);
    m_heading->setObjectName(QStringLiteral("analysisDetailHeading"));
    m_heading->setPalette(palette);
    m_move = new QLabel(m_content);
    m_move->setObjectName(QStringLiteral("analysisDetailMove"));
    m_move->setTextFormat(Qt::PlainText);
    m_badge = new KifuAnalysisBadge(m_content);
    m_badge->setObjectName(QStringLiteral("analysisDetailBadge"));
    header->addWidget(m_heading);
    header->addWidget(m_move);
    header->addWidget(m_badge, 0, Qt::AlignVCenter);
    header->addStretch(1);

    m_transition = new QLabel(m_content);
    m_transition->setObjectName(QStringLiteral("analysisDetailTransition"));
    m_transition->setTextFormat(Qt::RichText);
    m_transition->setWordWrap(true);
    m_transition->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_actual = makeLineBox(QStringLiteral("analysisDetailActual"), QStringLiteral("#F8F9FB"));
    m_best = makeLineBox(QStringLiteral("analysisDetailBest"), QStringLiteral("#F3F8F7"));
    connect(m_actual.board, &QPushButton::clicked, this, &KifuAnalysisDetailView::onActualBoardClicked);
    connect(m_best.board, &QPushButton::clicked, this, &KifuAnalysisDetailView::onBestBoardClicked);
    m_bestNote = new QLabel(m_content);
    m_bestNote->setObjectName(QStringLiteral("analysisDetailBestNote"));
    m_bestNote->setWordWrap(true);
    m_bestNote->setStyleSheet(QStringLiteral(
        "QLabel { border: 1px dashed #C9D0D9; border-radius: 6px; padding: 6px 10px; color: #374151; }"));

    auto* lines = new QHBoxLayout;
    lines->setSpacing(10);
    lines->addWidget(m_actual.frame, 1);
    lines->addWidget(m_best.frame, 1);
    lines->addWidget(m_bestNote, 1);

    auto* contentLayout = new QVBoxLayout(m_content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(6);
    contentLayout->addLayout(header);
    contentLayout->addWidget(m_transition);
    contentLayout->addLayout(lines);
    contentLayout->addStretch(1);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 6, 0, 0);
    layout->addWidget(m_placeholder);
    layout->addWidget(m_content);

    // 選ぶ行が替わるたびに文が替わる。下のパネルまで同じ範囲を描き直さない
    for (QWidget* widget : {static_cast<QWidget*>(m_heading), static_cast<QWidget*>(m_move),
                            static_cast<QWidget*>(m_transition), static_cast<QWidget*>(m_bestNote)})
        OpaqueBackground::keep(widget);
    applyFonts();
    refresh();
}

KifuAnalysisDetailView::LineBox KifuAnalysisDetailView::makeLineBox(const QString& objectName,
                                                                    const QString& background)
{
    LineBox box;
    box.frame = new QFrame(m_content);
    box.frame->setObjectName(objectName);
    box.frame->setStyleSheet(QStringLiteral("QFrame#%1 { background: %2; border: 1px solid #E6E9ED; border-radius: 6px; }")
                                 .arg(objectName, background));
    box.title = new QLabel(box.frame);
    box.title->setTextFormat(Qt::RichText);
    box.evaluation = new QLabel(box.frame);
    box.evaluation->setTextFormat(Qt::RichText);
    box.line = new ElideLabel(box.frame);
    box.line->setObjectName(objectName + QStringLiteral("Line"));
    box.line->setTextFormat(Qt::PlainText);
    // 手順は先頭から読むので、入らない分は末尾を省く
    box.line->setElideMode(Qt::ElideRight);
    box.board = new QPushButton(tr("盤面で見る"), box.frame);
    box.board->setObjectName(objectName + QStringLiteral("Board"));
    box.board->setToolTip(tr("この進行を読み筋の盤面に表示します"));
    PanelButton::setup(box.board);

    auto* layout = new QGridLayout(box.frame);
    layout->setContentsMargins(10, 6, 8, 6);
    layout->setHorizontalSpacing(10);
    layout->setVerticalSpacing(4);
    layout->addWidget(box.title, 0, 0);
    layout->addWidget(box.evaluation, 0, 1, Qt::AlignRight);
    layout->addWidget(box.board, 0, 2);
    layout->addWidget(box.line, 1, 0, 1, 3);
    layout->setColumnStretch(0, 1);
    return box;
}

void KifuAnalysisDetailView::setModel(const KifuAnalysisListModel* model)
{
    m_model = model;
    m_row = -1;
    refresh();
}

void KifuAnalysisDetailView::showRow(int row)
{
    m_row = row;
    refresh();
}

void KifuAnalysisDetailView::refresh()
{
    const KifuAnalysisRow* r = m_model ? m_model->row(m_row) : nullptr;
    m_placeholder->setVisible(r == nullptr);
    m_content->setVisible(r != nullptr);
    m_bestRow = -1;
    if (!r) {
        m_row = -1;
        return;
    }

    const std::optional<Turn> mover = r->mover();
    const KifuAnalysisRow::Verdict verdict = r->verdict();
    m_heading->setText(mover ? tr("%1手目・%2の手").arg(r->ply).arg(sideName(*mover)) : tr("開始局面"));
    m_move->setText(m_model->moveText(m_row));
    m_move->setVisible(r->ply > 0);
    m_badge->setVerdict(verdict);

    // 評価値の変わり方と、判定の理由
    QStringList lines;
    if (r->ply > 0 && !r->previousEvaluation.isNone() && !r->evaluation.isNone()) {
        lines.append(muted(tr("指す前")) + QStringLiteral("&nbsp;") + scoreHtml(r->previousEvaluation)
                     + QStringLiteral("&nbsp;&nbsp;→&nbsp;&nbsp;") + muted(tr("指した後")) + QStringLiteral("&nbsp;")
                     + scoreHtml(r->evaluation));
    } else if (!r->evaluation.isNone()) {
        lines.append(muted(r->ply > 0 ? tr("指した後") : tr("評価値")) + QStringLiteral("&nbsp;") + scoreHtml(r->evaluation));
    }
    const QString criterion = KifuAnalysisListModel::verdictCriterion(verdict);
    const QColor accent = KifuAnalysisStyle::lossTextColor(verdict, 1);
    const std::optional<int> loss = r->effectiveLoss();
    if (r->ply <= 0) {
        lines.append(muted(tr("開始局面の評価値です。")));
    } else if (r->book) {
        lines.append(muted(tr("定跡の手は判定しません。")));
    } else if (verdict == KifuAnalysisRow::Verdict::Best) {
        lines.append(colored(tr("エンジンの最善手と同じ手です。"), KifuAnalysisStyle::badgeColors(verdict).text, true)
                     + QStringLiteral("&nbsp;") + muted(tr("損失は 0 とします。")));
    } else if (const KifuAnalysisRow::MateSwing swing = r->mateSwing(); swing != KifuAnalysisRow::MateSwing::None) {
        const QString reason = swing == KifuAnalysisRow::MateSwing::MissedMate ? tr("勝ちの詰みを逃しました")
                                                                               : tr("詰まされる局面にしました");
        lines.append(colored(reason, accent, true) + QStringLiteral("&nbsp;→&nbsp;")
                     + muted(tr("%1（%2）").arg(KifuAnalysisListModel::verdictName(verdict), criterion)));
    } else if (loss && mover) {
        const QString sentence = *loss > 0 ? tr("%1から見て %2 点の損失").arg(sideName(*mover)).arg(*loss)
                                           : tr("%1から見て評価値は下がっていません").arg(sideName(*mover));
        const QString result = verdict == KifuAnalysisRow::Verdict::None
            ? tr("判定なし（損失 %1 点未満）").arg(KifuAnalysisRow::kInaccuracyLoss)
            : tr("%1（%2）").arg(KifuAnalysisListModel::verdictName(verdict), criterion);
        lines.append(colored(sentence, verdict == KifuAnalysisRow::Verdict::None ? QColor(0x1F, 0x23, 0x28) : accent, true)
                     + QStringLiteral("&nbsp;→&nbsp;") + muted(result));
    } else {
        lines.append(muted(tr("直前の局面を解析していないため、損失を出せません。")));
    }
    m_transition->setText(lines.join(QStringLiteral("<br>")));

    // 実戦の進行（指した手と、指した後の読み筋）
    const QString move = m_model->moveText(m_row);
    m_actual.title->setText(QStringLiteral("<b>%1</b>").arg(tr("実戦の進行").toHtmlEscaped())
                            + (r->ply > 0 ? QStringLiteral("&nbsp;&nbsp;") + muted(tr("%1 を指した後").arg(move)) : QString()));
    m_actual.evaluation->setText(r->evaluation.isNone() ? QString() : scoreHtml(r->evaluation));
    const QString pv = m_model->pvText(m_row);
    m_actual.line->setFullText(r->ply > 0 && !r->book ? move + pv : pv);
    m_actual.board->setEnabled(!r->book && r->pv.isDisplayable());

    // 最善の進行（指す前の局面の読み筋。直前の行の読み筋で、先頭がエンジンの最善手）
    const KifuAnalysisRow* before = r->hasComparableCandidate() ? m_model->row(m_row - 1) : nullptr;
    if (before && before->sfen == r->beforeSfen && !r->matchesCandidate()) m_bestRow = m_row - 1;
    m_best.frame->setVisible(m_bestRow >= 0);
    if (m_bestRow >= 0) {
        m_best.title->setText(QStringLiteral("<b>%1</b>").arg(tr("最善の進行").toHtmlEscaped()) + QStringLiteral("&nbsp;&nbsp;")
                              + muted(tr("%1 を指した場合").arg(m_model->candidateText(m_row))));
        m_best.evaluation->setText(before->evaluation.isNone() ? QString() : scoreHtml(before->evaluation));
        m_best.line->setFullText(m_model->pvText(m_bestRow));
        m_best.board->setEnabled(before->pv.isDisplayable());
    }
    QString note;
    if (r->ply > 0 && !r->book && m_bestRow < 0) {
        note = r->matchesCandidate() ? tr("エンジンの最善手と同じ手なので、最善の進行は実戦の進行と同じです。")
                                     : tr("指す前の局面を解析していないため、最善の進行を出せません。");
    }
    m_bestNote->setText(note);
    m_bestNote->setVisible(!note.isEmpty());
}

void KifuAnalysisDetailView::applyFonts()
{
    const QFont base = font();
    QFont small = base;
    if (small.pointSizeF() > 0) small.setPointSizeF(small.pointSizeF() * 0.92);
    m_heading->setFont(small);
    QFont move = MoveFont::font(base);
    move.setBold(true);
    if (move.pointSizeF() > 0) move.setPointSizeF(move.pointSizeF() * 1.25);
    m_move->setFont(move);
    m_actual.line->setFont(MoveFont::font(base));
    m_best.line->setFont(MoveFont::font(base));
}

void KifuAnalysisDetailView::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) applyFonts();
    if (event->type() == QEvent::LanguageChange) refresh();
}

void KifuAnalysisDetailView::onActualBoardClicked()
{
    if (m_row >= 0) emit boardRequested(m_row);
}

void KifuAnalysisDetailView::onBestBoardClicked()
{
    if (m_bestRow >= 0) emit boardRequested(m_bestRow);
}
