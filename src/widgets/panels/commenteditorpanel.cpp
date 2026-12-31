/// @file commenteditorpanel.cpp
/// @brief 棋譜コメント編集パネルクラスの実装

#include "commenteditorpanel.h"
#include "toolbarwidth.h"
#include "fontsizecontrol.h"
#include "editactions.h"
#include "apptheme.h"
#include "gamesettings.h"
#include "logcategories.h"
#include "texttruncate.h"

#include <QScrollBar>
#include <QTextEdit>
#include <QToolButton>
#include <QPushButton>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFont>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QDesktopServices>
#include <QUrl>
#include <QSizePolicy>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include <QShortcut>
#include <QTextDocument>

CommentEditorPanel::CommentEditorPanel(QWidget* parent)
    : QWidget(parent)
    , m_fontSize(GameSettings::commentFontSize)
{
    connect(&m_fontSize, &FontSizeHelper::fontSizeChanged, this, &CommentEditorPanel::applyCommentFontSize);
    QVBoxLayout* commentLayout = new QVBoxLayout(this);
    commentLayout->setContentsMargins(6, 4, 6, 6);
    commentLayout->setSpacing(4);

    buildCommentToolbar(this);
    commentLayout->addWidget(m_commentToolbar);

    buildCommentEdit();
    commentLayout->addWidget(m_comment);

    if (m_comment->viewport()) {
        m_commentViewport = m_comment->viewport();
        m_commentViewport->installEventFilter(this);
    }

    connect(m_comment, &QTextEdit::textChanged,
            this, &CommentEditorPanel::onCommentTextChanged);
    QAction* undo = m_editActions->action(EditActions::Undo);
    QAction* redo = m_editActions->action(EditActions::Redo);
    QAction* cut = m_editActions->action(EditActions::Cut);
    QAction* copy = m_editActions->action(EditActions::Copy);
    connect(undo, &QAction::triggered, m_comment, &QTextEdit::undo);
    connect(redo, &QAction::triggered, m_comment, &QTextEdit::redo);
    connect(cut, &QAction::triggered, m_comment, &QTextEdit::cut);
    connect(copy, &QAction::triggered, m_comment, &QTextEdit::copy);
    connect(m_editActions->action(EditActions::Paste), &QAction::triggered, m_comment, &QTextEdit::paste);
    connect(m_comment, &QTextEdit::undoAvailable, undo, &QAction::setEnabled);
    connect(m_comment, &QTextEdit::redoAvailable, redo, &QAction::setEnabled);
    connect(m_comment, &QTextEdit::copyAvailable, cut, &QAction::setEnabled);
    connect(m_comment, &QTextEdit::copyAvailable, copy, &QAction::setEnabled);
    connect(QApplication::clipboard(), &QClipboard::dataChanged,
            this, &CommentEditorPanel::updatePasteAvailability);
    updatePasteAvailability();
    updateEditingIndicator();

    for (const auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto* shortcut = new QShortcut(QKeySequence(Qt::CTRL | key), m_comment);
        shortcut->setContext(Qt::WidgetShortcut);
        connect(shortcut, &QShortcut::activated, this, &CommentEditorPanel::onUpdateCommentClicked);
    }

    applyCommentFontSize(m_fontSize.fontSize());
}

void CommentEditorPanel::buildCommentEdit()
{
    m_comment = new QTextEdit(this);
    m_comment->setObjectName(QStringLiteral("kifuCommentEdit"));
    m_comment->setAcceptRichText(false);
    m_comment->document()->setDocumentMargin(10);
    updateReadOnly();
}

CommentEditorPanel::~CommentEditorPanel()
{
    m_commentViewport = nullptr;
}

namespace {
// 表示するコメントの上限。QTextEdit の配置は文字数に比例して重く、数 MB では止まってメモリも使い切る。
// 棋譜のコメントの実用の長さよりずっと大きい値にし、超えたら先頭だけを読み取り専用で出す（セキュリティ監査 V5）
constexpr qsizetype kMaxShownCommentChars = 100'000;
constexpr qsizetype kMaxShownCommentLines = 5'000;
// 空白のない語がこの長さを超えると、語の単位の折り返しが行ごとに語の先頭から測り直して遅くなる
constexpr qsizetype kMaxWordChars = 1'000;

bool hasLongWord(const QString& text)
{
    qsizetype run = 0;
    for (const QChar ch : text) {
        run = ch.isSpace() ? 0 : run + 1;
        if (run > kMaxWordChars) return true;
    }
    return false;
}

/// 上限の中に収まる先頭の長さ（超えなければ text の長さ）
qsizetype shownCommentLength(const QString& text)
{
    qsizetype end = qMin(text.size(), kMaxShownCommentChars);
    qsizetype lines = 0;
    for (qsizetype i = 0; i < end; ++i) {
        if (text.at(i) == QLatin1Char('\n') && ++lines >= kMaxShownCommentLines) {
            end = i;
            break;
        }
    }
    return TextTruncate::safePrefixLength(text, end);
}
} // namespace

void CommentEditorPanel::setCommentText(const QString& text)
{
    const qsizetype shownLength = shownCommentLength(text);
    // 省略した本文を編集して確定すると、残りが消えてしまうので、省略したときは編集させない
    m_truncated = shownLength < text.size();
    updateReadOnly();
    QString shown = text;
    if (m_truncated) {
        shown = text.left(shownLength) + QStringLiteral("\n\n")
            + tr("（長いコメントなので、先頭の %1 文字だけを表示しています。ここでは編集できません）").arg(shownLength);
    }
    m_comment->setWordWrapMode(hasLongWord(shown) ? QTextOption::WrapAnywhere
                                                  : QTextOption::WrapAtWordBoundaryOrAnywhere);
    setCommentHtml(convertUrlsToLinks(shown));
}

void CommentEditorPanel::setCommentHtml(const QString& html)
{
    qCDebug(lcUi).noquote()
        << "[CommentEditorPanel] setCommentHtml ENTER:"
        << " html.len=" << html.size()
        << " m_isCommentDirty(before)=" << m_isCommentDirty;

    // 対局中や棋譜をたどるときは、手ごとに同じ（多くは空の）コメントを設定し直す。
    // 前に表示したのと同じ文書を利用者が触っていなければ、作り直さない（HTML の解析を省く）
    if (!showsAppliedHtml(html)) {
        m_comment->setHtml(html);
        m_appliedHtml = html;
        m_appliedHtmlIntact = true;  // setHtml の中で届く textChanged の後に立てる
    }
    m_originalComment = m_comment->toPlainText();

    qCDebug(lcUi).noquote()
        << "[CommentEditorPanel] setCommentHtml:"
        << " m_originalComment.len=" << m_originalComment.size();

    m_isCommentDirty = false;
    updateEditingIndicator();

    qCDebug(lcUi).noquote()
        << "[CommentEditorPanel] setCommentHtml LEAVE:"
        << " m_isCommentDirty=" << m_isCommentDirty;
}

// setHtml は文書を作り直し、取り消しの履歴を消し、カーソルを先頭に戻して先頭を表示する。
// 前に表示した html の文書の中身が変わっておらず（取り消しの履歴も残らない）、カーソルが先頭で
// 選択が無く、スクロールもしていなければ、作り直しても何も変わらない
bool CommentEditorPanel::showsAppliedHtml(const QString& html) const
{
    if (!m_appliedHtmlIntact || html != m_appliedHtml) return false;
    const QTextDocument* document = m_comment->document();
    if (document->isModified() || document->isUndoAvailable() || document->isRedoAvailable()) return false;
    const QTextCursor cursor = m_comment->textCursor();
    if (cursor.position() != 0 || cursor.hasSelection()) return false;
    return m_comment->verticalScrollBar()->value() == 0 && m_comment->horizontalScrollBar()->value() == 0;
}

// 手数の表示は手が進むたびに変わる。QLabel は文字が変わるたびにレイアウトの再計算を親へ伝え、
// ドックを通じてメインウィンドウ全体の配置（全ドックのタイトルを含む）を計算し直させる。
// 大きさを最も長い表示に合わせて固定すると再計算を伝えなくなる。余った幅は後ろの伸縮が吸収する。
void CommentEditorPanel::fixPositionLabelSize()
{
    const QString current = m_positionLabel->text();
    QSize size;
    for (const QString& text : {tr("開始局面"), tr("%1手目").arg(9999)}) {
        m_positionLabel->setText(text);
        size = size.expandedTo(m_positionLabel->sizeHint());
    }
    m_positionLabel->setText(current);
    m_positionLabel->setFixedSize(size);
}

void CommentEditorPanel::setCurrentMoveIndex(int index)
{
    qCDebug(lcUi).noquote()
        << "[CommentEditorPanel] setCurrentMoveIndex:"
        << " old=" << m_currentMoveIndex
        << " new=" << index;
    m_currentMoveIndex = index;
    m_positionLabel->setText(index < 0 ? QString()
        : index == 0 ? tr("開始局面") : tr("%1手目").arg(index));
    updateEditingIndicator();
}

void CommentEditorPanel::setEditingEnabled(bool enabled)
{
    if (m_editingEnabled == enabled) return;
    if (!enabled) commitPendingComment();
    m_editingEnabled = enabled;
    // 「元に戻す」は読み取り専用でも本文を変えるので、履歴を消す
    if (!enabled) m_comment->document()->clearUndoRedoStacks();
    updateReadOnly();
}

void CommentEditorPanel::updateReadOnly()
{
    m_comment->setReadOnly(!m_editingEnabled || m_truncated);
    m_comment->setPlaceholderText(m_editingEnabled ? tr("この局面のコメントを入力できます") : QString());
    m_comment->setToolTip(m_editingEnabled ? tr("リンクは Ctrl+クリックで開きます")
                                           : tr("通信対局の次の対局を待つ間は、コメントを書けません（次の対局が始まると、新しい棋譜になります）"));
}

void CommentEditorPanel::discardPendingComment()
{
    if (!m_isCommentDirty) return;
    m_isCommentDirty = false;
    updateEditingIndicator();
}

// static
QString CommentEditorPanel::convertUrlsToLinks(const QString& text)
{
    QString plain = text;
    plain.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    plain.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    static const QRegularExpression urlPattern(
        QStringLiteral(R"(https?://[^\s<>"']+)"),
        QRegularExpression::CaseInsensitiveOption
    );

    QString result;
    qsizetype last = 0;
    QRegularExpressionMatchIterator i = urlPattern.globalMatch(plain);
    while (i.hasNext()) {
        const QRegularExpressionMatch match = i.next();
        result += plain.mid(last, match.capturedStart() - last).toHtmlEscaped();
        const QString url = match.captured().toHtmlEscaped();
        result += QStringLiteral("<a href=\"%1\">%1</a>").arg(url);
        last = match.capturedEnd();
    }
    result += plain.mid(last).toHtmlEscaped();
    result.replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
    return QStringLiteral("<p style=\"white-space: pre-wrap; line-height: 135%; margin: 0;\">%1</p>")
        .arg(result);
}

bool CommentEditorPanel::eventFilter(QObject* obj, QEvent* ev)
{
    if (!obj || ev->type() == QEvent::Destroy) {
        return QObject::eventFilter(obj, ev);
    }

    if (obj == m_positionLabel && ev->type() == QEvent::FontChange) {
        fixPositionLabelSize();
    }

    if (obj == m_commentViewport && ev->type() == QEvent::MouseButtonPress) {
        auto* me = static_cast<QMouseEvent*>(ev);
        m_pressedAnchor.clear();
        if (me->button() == Qt::LeftButton && me->modifiers().testFlag(Qt::ControlModifier)) {
            m_pressedAnchor = m_comment->anchorAt(me->pos());
            m_linkPressPosition = me->pos();
            if (!m_pressedAnchor.isEmpty()) return true;
        }
    } else if (obj == m_commentViewport && ev->type() == QEvent::MouseMove) {
        auto* me = static_cast<QMouseEvent*>(ev);
        if ((me->pos() - m_linkPressPosition).manhattanLength() >= QApplication::startDragDistance()) {
            m_pressedAnchor.clear();
        }
    } else if (obj == m_commentViewport && ev->type() == QEvent::MouseButtonRelease) {
        auto* me = static_cast<QMouseEvent*>(ev);
        const QString anchor = m_pressedAnchor;
        m_pressedAnchor.clear();
        if (me->button() == Qt::LeftButton && me->modifiers().testFlag(Qt::ControlModifier)
            && !anchor.isEmpty() && anchor == m_comment->anchorAt(me->pos())) {
            const QUrl url(anchor);
            const QString scheme = url.scheme().toLower();
            if (url.isValid() && (scheme == QLatin1String("http") || scheme == QLatin1String("https"))) {
                QDesktopServices::openUrl(url);
            }
            return true;
        }
    }
    return QObject::eventFilter(obj, ev);
}

// ===================== Private slots =====================

void CommentEditorPanel::applyCommentFontSize(int size)
{
    QFont font = m_comment->font();
    font.setPointSize(size);
    m_comment->setFont(font);
}

void CommentEditorPanel::onUpdateCommentClicked()
{
    commitPendingComment();
}

void CommentEditorPanel::commitPendingComment()
{
    if (!m_isCommentDirty || m_currentMoveIndex < 0) return;

    // 受け手がコメントを表示し直す（setCommentText）前に、未更新でない状態にしておく
    const QString newComment = m_comment->toPlainText();
    m_originalComment = newComment;
    m_isCommentDirty = false;
    updateEditingIndicator();
    emit commentUpdated(newComment);
}

void CommentEditorPanel::onCommentTextChanged()
{

    m_appliedHtmlIntact = false;  // 次に同じコメントを設定するときは作り直す
    QString currentText = m_comment->toPlainText();
    bool isDirty = (currentText != m_originalComment);

    qCDebug(lcUi).noquote()
        << "[CommentEditorPanel] onCommentTextChanged:"
        << " currentText.len=" << currentText.size()
        << " originalComment.len=" << m_originalComment.size()
        << " isDirty=" << isDirty
        << " m_isCommentDirty(before)=" << m_isCommentDirty;

    if (m_isCommentDirty != isDirty) {
        m_isCommentDirty = isDirty;
        updateEditingIndicator();
        qCDebug(lcUi).noquote() << "[CommentEditorPanel] m_isCommentDirty changed to:" << m_isCommentDirty;
    }
}

void CommentEditorPanel::updatePasteAvailability()
{
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    m_editActions->setEnabled(EditActions::Paste, mime && mime->hasText());
}

// ===================== Private helpers =====================

void CommentEditorPanel::buildCommentToolbar(QWidget* parentWidget)
{
    m_commentToolbar = new QWidget(parentWidget);
    QHBoxLayout* toolbarLayout = new QHBoxLayout(m_commentToolbar);
    toolbarLayout->setContentsMargins(2, 2, 2, 2);
    toolbarLayout->setSpacing(4);

    m_btnFontDecrease = new QToolButton(m_commentToolbar);
    m_btnFontIncrease = new QToolButton(m_commentToolbar);
    new FontSizeControl(m_btnFontDecrease, m_btnFontIncrease, &m_fontSize);

    m_editActions = new EditActions(this);
    QToolButton* editButtons[EditActions::KindCount] = {};
    for (int kind = 0; kind < EditActions::KindCount; ++kind) {
        editButtons[kind] = m_editActions->createButton(static_cast<EditActions::Kind>(kind), m_commentToolbar);
    }

    m_editingLabel = new QLabel(tr("修正中"), m_commentToolbar);
    AppTheme::setRole(m_editingLabel, AppTheme::Role::ErrorBoldText);
    m_editingLabel->setVisible(false);

    m_btnUpdateComment = new QPushButton(tr("コメント更新"), m_commentToolbar);
    m_btnUpdateComment->setObjectName(QStringLiteral("kifuCommentApply"));
    m_btnUpdateComment->setToolTip(tr("編集したコメントを棋譜に反映する (Ctrl+Enter)"));
    m_btnUpdateComment->setFixedHeight(24);
    AppTheme::setRole(m_btnUpdateComment, AppTheme::Role::PrimaryAction);
    connect(m_btnUpdateComment, &QPushButton::clicked, this, &CommentEditorPanel::onUpdateCommentClicked);

    toolbarLayout->addWidget(m_btnFontDecrease);
    toolbarLayout->addWidget(m_btnFontIncrease);
    for (QToolButton* const button : editButtons) toolbarLayout->addWidget(button);
    toolbarLayout->addSpacing(8);
    toolbarLayout->addWidget(m_btnUpdateComment);
    toolbarLayout->addSpacing(8);
    toolbarLayout->addWidget(m_editingLabel);
    m_positionLabel = new QLabel(m_commentToolbar);
    m_positionLabel->setObjectName(QStringLiteral("kifuCommentPosition"));
    m_positionLabel->installEventFilter(this);
    fixPositionLabelSize();
    toolbarLayout->addWidget(m_positionLabel);
    toolbarLayout->addStretch();
    auto* linkHint = new QLabel(tr("リンクは Ctrl+クリックで開きます"), m_commentToolbar);
    toolbarLayout->addWidget(linkHint);

    m_commentToolbar->setLayout(toolbarLayout);
    ToolbarWidth::relax(m_commentToolbar);
}

void CommentEditorPanel::updateEditingIndicator()
{
    m_btnUpdateComment->setEnabled(m_isCommentDirty && m_currentMoveIndex >= 0);
    m_editingLabel->setVisible(m_isCommentDirty);
    qCDebug(lcUi).noquote() << "[CommentEditorPanel] updateEditingIndicator: visible=" << m_isCommentDirty;
}
