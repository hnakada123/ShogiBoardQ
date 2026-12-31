/// @file commentcontroller.cpp
/// @brief 表示中の手のコメント・しおりの表示と編集

#include "commentcontroller.h"
#include "commenteditorpanel.h"
#include "appsettings.h"
#include "dialogfontscale.h"
#include "kifudocument.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifunavigationstate.h"
#include "operationpolicy.h"
#include "unsavedchangesprompt.h"

#include <QInputDialog>
#include <QStatusBar>

CommentController::CommentController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.editor && m_deps.navState && m_deps.document);
    connect(m_deps.navState, &KifuNavigationState::changed, this, &CommentController::onNavigationChanged);
    connect(m_deps.document, &KifuDocument::commentChanged, this, &CommentController::showCurrentComment);
}

void CommentController::onNavigationChanged()
{
    // 表示中の手が同じまま、ほかの手を足した・並べ替えただけなら（読み筋や定跡の手を棋譜に足したときなど）、
    // 書きかけの本文を棋譜のコメントで上書きしない
    const KifuBranchNode* node = m_deps.navState->currentNode();
    if (node && node->nodeId() == m_editingNodeId && m_deps.editor->hasUnsavedComment()) return;
    showCurrentComment();
}

void CommentController::showCurrentComment()
{
    const KifuBranchNode* node = m_deps.navState->currentNode();
    const int nodeId = node ? node->nodeId() : -1;
    // 利用者が別の手へ移るときは、移る前に未更新の確認を通している。それ以外（対局の進行など）で
    // 表示中の手が変わったら、書きかけの本文を書いていた手に確定する（その手が無くなっていれば捨てる）
    if (nodeId != m_editingNodeId) commitPendingComment();
    m_editingNodeId = nodeId;
    m_deps.editor->setCurrentMoveIndex(m_deps.navState->currentPly());
    // 棋譜のコメントはプレーンテキスト。表示用の整形で本文を書き換えない
    m_deps.editor->setCommentText(node ? node->comment() : QString());
}

bool CommentController::confirmLeaveEditingMove()
{
    if (!m_deps.editor->hasUnsavedComment()) return true;
    const KifuBranchNode* node = m_deps.document->tree()->nodeAt(m_editingNodeId);
    const QString detail = !node ? QString()
        : node->ply() == 0 ? tr("開始局面のコメント") : tr("%1手目のコメント").arg(node->ply());
    switch (UnsavedChangesPrompt::ask(m_deps.parentWidget, tr("未保存のコメント"),
                                      tr("コメントが編集されていますが、まだ棋譜に更新されていません。\n"
                                         "更新してから移動しますか？"), detail)) {
    case UnsavedChangesPrompt::Choice::Save:
        m_deps.editor->commitPendingComment();
        return true;
    case UnsavedChangesPrompt::Choice::Discard:
        m_deps.editor->discardPendingComment();
        return true;
    case UnsavedChangesPrompt::Choice::Cancel:
        break;
    }
    return false;
}

bool CommentController::hasPendingComment() const
{
    return m_deps.editor->hasUnsavedComment();
}

void CommentController::commitPendingComment()
{
    m_deps.editor->commitPendingComment();
}

void CommentController::onCommentUpdated(const QString& newComment)
{
    // コメント欄が編集しているのは、コメント欄に出した手（棋譜を作り直して無くなっていれば書かない）
    KifuBranchNode* node = m_deps.document->tree()->nodeAt(m_editingNodeId);
    if (!node) return;
    m_deps.document->setComment(node, newComment);
    if (m_deps.statusBar)
        m_deps.statusBar->showMessage(tr("コメントを更新しました（手数: %1）").arg(node->ply()), 3000);
}

void CommentController::onBookmarkEditRequested()
{
    KifuBranchNode* node = m_deps.navState->currentNode();
    if (!node) {
        if (m_deps.statusBar) m_deps.statusBar->showMessage(tr("手を選択してください"), 3000);
        return;
    }

    QInputDialog dialog(m_deps.parentWidget);
    dialog.setWindowTitle(tr("しおりを編集"));
    dialog.setLabelText(tr("しおり名（手数: %1）:").arg(node->ply()));
    dialog.setTextValue(node->bookmark());
    dialog.ensurePolished();
    DialogFontScale::install(&dialog, AppSettings::bookmarkDialogFontSize, {AppSettings::bookmarkDialogSize});
    // 開いている間にイベントループが回り、通信対局の次の局などで棋譜が作り直されることがある。ノードは番号で
    // 持っておき、閉じた後に引き直す（番号は作り直しても再利用されない。セキュリティ監査 V2）
    const int nodeId = node->nodeId();
    if (dialog.exec() != QDialog::Accepted) return;
    node = m_deps.document->tree()->nodeAt(nodeId);
    if (!node) return;
    if (m_deps.policy && !m_deps.policy->canAnnotateRecord()) {
        // 開いている間に対局が終わり、次の対局を待っている。書いても次の対局が始まると消える
        if (m_deps.statusBar)
            m_deps.statusBar->showMessage(tr("通信対局の次の対局を待つ間は、しおりを変えられません"), 5000);
        return;
    }

    const QString newBookmark = dialog.textValue();
    m_deps.document->setBookmark(node, newBookmark);
    if (m_deps.statusBar) {
        m_deps.statusBar->showMessage(newBookmark.isEmpty() ? tr("しおりを削除しました（手数: %1）").arg(node->ply())
                                                            : tr("しおりを設定しました（手数: %1）").arg(node->ply()),
                                      3000);
    }
}
