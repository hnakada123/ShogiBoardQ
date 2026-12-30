/// @file kifuanalysiscommentcontroller.cpp
/// @brief 棋譜解析の結果を棋譜のコメントに書き込む・消す・結果の表に戻す処理の実装

#include "kifuanalysiscommentcontroller.h"

#include "analysisresultspanel.h"
#include "dialogutils.h"
#include "engineanalysisrunner.h"
#include "kifuanalysiscontroller.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisrow.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "operationpolicy.h"
#include "pendingdocumenteditors.h"
#include "recordline.h"
#include "usiposition.h"

#include <QAction>
#include <QMenu>
#include <QPushButton>
#include <QStatusBar>

KifuAnalysisCommentController::KifuAnalysisCommentController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.document && m_deps.analysisModel && m_deps.analysis && m_deps.resultsPanel);
}

bool KifuAnalysisCommentController::canEdit() const
{
    return !m_deps.analysis->isRunning() && (!m_deps.policy || m_deps.policy->canEditRecord());
}

void KifuAnalysisCommentController::showStatus(const QString& text) const
{
    if (m_deps.statusBar) m_deps.statusBar->showMessage(text, 5000);
}

// ============================================================
// 書き込む
// ============================================================

QString KifuAnalysisCommentController::judgementOf(const KifuAnalysisRow& row)
{
    // 棋譜ファイルの中身なので、画面の語（KifuAnalysisListModel::verdictName）と違って訳さない
    const KifuAnalysisRow::Evaluation eval = row.evaluate();
    QString name;
    switch (eval.verdict) {
    case KifuAnalysisRow::Verdict::Best: return QStringLiteral("最善手");
    case KifuAnalysisRow::Verdict::Inaccuracy: name = QStringLiteral("緩手"); break;
    case KifuAnalysisRow::Verdict::Mistake: name = QStringLiteral("疑問手"); break;
    case KifuAnalysisRow::Verdict::Blunder: name = QStringLiteral("悪手"); break;
    case KifuAnalysisRow::Verdict::Book:   // 定跡の局面は AnalysisComment::book で書く
    case KifuAnalysisRow::Verdict::None: return {};
    }
    switch (eval.mateSwing) {
    case KifuAnalysisRow::MateSwing::MissedMate: return name + QStringLiteral("（詰み逃し）");
    case KifuAnalysisRow::MateSwing::AllowedMate: return name + QStringLiteral("（詰まされる）");
    case KifuAnalysisRow::MateSwing::None: break;
    }
    return eval.winRateLoss ? QStringLiteral("%1（勝率 -%2%）").arg(name).arg(*eval.winRateLoss, 0, 'f', 1) : name;
}

AnalysisComment KifuAnalysisCommentController::commentOf(const KifuAnalysisRow& row) const
{
    AnalysisComment comment;
    comment.blackScore = row.evaluation;
    comment.book = row.book;
    comment.judgement = judgementOf(row);
    if (row.hasComparableCandidate() && !row.matchesCandidate()) comment.bestMove = row.candidateMove;
    comment.pv = row.pv;
    comment.depth = row.depth;
    comment.engineName = m_deps.analysis->engineName();
    return comment;
}

QList<KifuAnalysisCommentController::Target> KifuAnalysisCommentController::writableNodes() const
{
    QList<Target> targets;
    const KifuBranchTree* tree = m_deps.document->tree();
    const int lineEnd = m_deps.analysis->lineEndNodeId();
    for (int i = 0; i < m_deps.analysisModel->rowCount(); ++i) {
        const KifuAnalysisRow* row = m_deps.analysisModel->row(i);
        // 解析した手順が短くなっていれば nodeOnLine は末尾の手を返すので、手数が同じ手だけに書く
        KifuBranchNode* node = tree->nodeOnLine(lineEnd, row->ply);
        if (node && node->ply() == row->ply && !node->isTerminal() && !commentOf(*row).isEmpty())
            targets.append({node, i});
    }
    return targets;
}

int KifuAnalysisCommentController::writeToRecord()
{
    if (!canEdit()) return 0;
    // コメント欄に書きかけの文があれば先に棋譜に入れる（書き込みでコメント欄が棋譜のコメントに替わるため）
    if (m_deps.pendingEditors) m_deps.pendingEditors->commitAll();
    const QList<Target> targets = writableNodes();
    for (const Target& target : targets) {
        const AnalysisComment result = commentOf(*m_deps.analysisModel->row(target.row));
        m_deps.document->setComment(target.node, result.appendedTo(target.node->comment()));
    }
    if (!targets.isEmpty())
        showStatus(tr("解析結果を%1局面のコメントに書き込みました。棋譜を保存するとファイルに残ります").arg(targets.size()));
    return static_cast<int>(targets.size());
}

// ============================================================
// 消す
// ============================================================

QList<int> KifuAnalysisCommentController::recordedNodeIds() const
{
    QList<int> ids;
    QList<const KifuBranchNode*> pending;
    if (const KifuBranchNode* root = m_deps.document->tree()->root()) pending.append(root);
    while (!pending.isEmpty()) {
        const KifuBranchNode* node = pending.takeLast();
        if (AnalysisComment::isIn(node->comment())) ids.append(node->nodeId());
        for (int i = 0; i < node->childCount(); ++i) pending.append(node->childAt(i));
    }
    return ids;
}

int KifuAnalysisCommentController::removeFromRecord(bool confirm)
{
    if (!canEdit()) return 0;
    if (confirm) {
        const int count = recordedCount();
        if (count == 0) return 0;
        if (!DialogUtils::confirmAction(m_deps.parentWidget, tr("書き込んだ解析結果を消す"),
                                        tr("棋譜のコメントから、解析結果の行を消します（%1局面）。\n"
                                           "自分で書いたコメントは残ります。").arg(count),
                                        tr("消す"))) {
            return 0;
        }
        // 確認の間に、通信対局の次の局などで棋譜が変わることがある
        if (!canEdit()) return 0;
    }
    if (m_deps.pendingEditors) m_deps.pendingEditors->commitAll();
    const QList<int> ids = recordedNodeIds();
    for (const int id : ids) {
        KifuBranchNode* node = m_deps.document->tree()->nodeAt(id);
        if (node) m_deps.document->setComment(node, AnalysisComment::removedFrom(node->comment()));
    }
    if (!ids.isEmpty()) showStatus(tr("%1局面のコメントから解析結果を消しました").arg(ids.size()));
    return static_cast<int>(ids.size());
}

// ============================================================
// メニュー
// ============================================================

void KifuAnalysisCommentController::openMenu()
{
    if (!canEdit()) return;
    QPushButton* button = m_deps.resultsPanel->recordButton();
    QMenu menu(button);
    menu.setObjectName(QStringLiteral("analysisRecordMenu"));

    const int writable = writableCount();
    QAction* write = menu.addAction(tr("解析結果をコメントに書き込む（%1局面）").arg(writable));
    write->setObjectName(QStringLiteral("analysisWriteComments"));
    write->setEnabled(writable > 0);
    connect(write, &QAction::triggered, this, &KifuAnalysisCommentController::onWriteTriggered);

    const int recorded = recordedCount();
    QAction* remove = menu.addAction(tr("書き込んだ解析結果を消す…（%1局面）").arg(recorded));
    remove->setObjectName(QStringLiteral("analysisRemoveComments"));
    remove->setEnabled(recorded > 0);
    connect(remove, &QAction::triggered, this, &KifuAnalysisCommentController::onRemoveTriggered);

    menu.exec(button->mapToGlobal(QPoint(0, button->height())));
}

void KifuAnalysisCommentController::onWriteTriggered()
{
    writeToRecord();
}

void KifuAnalysisCommentController::onRemoveTriggered()
{
    removeFromRecord();
}

// ============================================================
// 開いた棋譜の結果を表に戻す
// ============================================================

void KifuAnalysisCommentController::showRecordedResults()
{
    const KifuBranchTree* tree = m_deps.document->tree();
    const QList<KifuBranchNode*> path = tree->mainLine();
    QList<PlyAnalysis> results;
    QString engineName;
    qsizetype used = 0;   // 結果のある最後の局面まで
    for (const KifuBranchNode* node : path) {
        if (node->isTerminal()) break;
        const BoardSquare lastTo = node->isActualMove() ? node->move().move.to : BoardSquare{};
        PlyAnalysis result;
        result.ply = node->ply();
        const QString comment = node->comment();
        const std::optional<AnalysisComment> recorded = AnalysisComment::isIn(comment)
            ? AnalysisComment::parse(comment, UsiPosition::sfenOf(node->sfen()), lastTo) : std::nullopt;
        if (recorded) {
            result.blackScore = recorded->blackScore;
            result.book = recorded->book;
            result.pv = recorded->pv;
            result.depth = recorded->depth;
            if (!recorded->engineName.isEmpty()) engineName = recorded->engineName;
        } else if (results.isEmpty()) {
            continue;   // 解析した範囲より前
        }
        // 途中の結果の無い局面は、評価値の無い行にする（行の番号と手数を対応させる）
        results.append(result);
        if (recorded) used = results.size();
    }
    results.resize(used);
    if (results.isEmpty()) return;
    m_deps.analysis->showStoredResults(tree->mainRecordLine(), KifuAnalysisController::LineInfo::of(path),
                                       results, engineName);
    showStatus(tr("棋譜に残した解析結果（%1局面）を「棋譜解析」に表示しました").arg(results.size()));
}
