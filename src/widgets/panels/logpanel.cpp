/// @file logpanel.cpp
/// @brief 通信ログのパネルの共通部分の実装

#include "logpanel.h"

#include "applicationfonts.h"
#include "apptheme.h"
#include "fontsizecontrol.h"
#include "settingsnotifier.h"
#include "toolbarwidth.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

LogPanel::LogPanel(const BoundedSetting<int>& fontSize, const Setting<bool>& wrapLines, const Names& names, QWidget* parent)
    : QWidget(parent)
    , m_fontSizeSetting(fontSize)
    , m_wrapLines(wrapLines)
    , m_fontSize(fontSize)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);
    layout->setSpacing(4);

    buildToolbar(names);
    layout->addWidget(m_toolbar);

    buildLogView(names);
    layout->addWidget(m_logView, 1);
    connect(m_logView, &QPlainTextEdit::textChanged, this, &LogPanel::updateLogActions);

    buildCommandBar(names);
    layout->addWidget(m_commandBar);

    applyFontSize();
    updateLogActions();
    connect(&SettingsNotifier::instance(), &SettingsNotifier::settingChanged,
            this, &LogPanel::onSettingChanged);
}

void LogPanel::buildLogView(const Names& names)
{
    m_logView = new QPlainTextEdit(this);
    m_logView->setObjectName(names.view);
    m_logView->setReadOnly(true);
    // 対局・検討を繰り返しても通信履歴でメモリーが増え続けないようにする。
    m_logView->setMaximumBlockCount(5000);
    m_logView->setFont(ApplicationFonts::monospaceFont());
    m_logView->setLineWrapMode(m_wrapAction->isChecked() ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    m_logView->document()->setDocumentMargin(6);
}

LogPanel::~LogPanel() = default;

void LogPanel::buildToolbar(const Names& names)
{
    // 幅が狭いドックでは標準の拡張メニューへ操作を退避する。
    m_toolbar = new QToolBar(this);
    m_toolbar->setObjectName(names.toolbar);
    AppTheme::setRole(m_toolbar, AppTheme::Role::PanelToolBar);

    auto* decrease = new QToolButton(m_toolbar);
    auto* increase = new QToolButton(m_toolbar);
    new FontSizeControl(decrease, increase, &m_fontSize);
    connect(&m_fontSize, &FontSizeHelper::fontSizeChanged, this, &LogPanel::onFontSizeChanged);
    m_toolbar->addWidget(decrease);
    m_toolbar->addWidget(increase);
    m_toolbar->addSeparator();
    auto* spacer = new QWidget(m_toolbar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_spacerAction = m_toolbar->addWidget(spacer);

    m_wrapAction = m_toolbar->addAction(tr("折り返し"));
    m_wrapAction->setObjectName(names.wrap);
    m_wrapAction->setToolTip(tr("長い行をウィンドウ幅で折り返す"));
    m_wrapAction->setCheckable(true);
    m_wrapAction->setChecked(m_wrapLines());
    connect(m_wrapAction, &QAction::toggled, this, &LogPanel::onWrapToggled);

    m_latestAction = m_toolbar->addAction(tr("最新へ"));
    m_latestAction->setObjectName(names.latest);
    m_latestAction->setToolTip(tr("最新のログへ移動（末尾では新着ログに自動追従）"));
    connect(m_latestAction, &QAction::triggered, this, &LogPanel::scrollToLatest);
    m_toolbar->addSeparator();
    m_copyAction = m_toolbar->addAction(tr("全てコピー"));
    m_copyAction->setObjectName(names.copy);
    m_copyAction->setToolTip(tr("ログ全体をクリップボードへコピー"));
    connect(m_copyAction, &QAction::triggered, this, &LogPanel::copyAll);
    m_clearAction = m_toolbar->addAction(tr("消去"));
    m_clearAction->setObjectName(names.clear);
    m_clearAction->setToolTip(tr("表示中のログを消去"));
    connect(m_clearAction, &QAction::triggered, this, &LogPanel::clear);
    ToolbarWidth::relax(m_toolbar);
}

void LogPanel::buildCommandBar(const Names& names)
{
    m_commandBar = new QWidget(this);
    m_commandLayout = new QHBoxLayout(m_commandBar);
    m_commandLayout->setContentsMargins(0, 0, 0, 0);
    m_commandLayout->setSpacing(4);

    m_commandInput = new QLineEdit(m_commandBar);
    m_commandInput->setObjectName(names.commandInput);
    m_commandInput->setClearButtonEnabled(true);
    m_commandInput->setFont(ApplicationFonts::monospaceFont());

    m_sendButton = new QPushButton(tr("送信"), m_commandBar);
    m_sendButton->setObjectName(names.sendButton);
    m_sendButton->setEnabled(false);

    m_commandLayout->addWidget(m_commandInput, 1);
    m_commandLayout->addWidget(m_sendButton);
    ToolbarWidth::relax(m_commandBar);

    connect(m_commandInput, &QLineEdit::returnPressed, this, &LogPanel::onCommandEntered);
    connect(m_sendButton, &QPushButton::clicked, this, &LogPanel::onCommandEntered);
    connect(m_commandInput, &QLineEdit::textChanged, this, &LogPanel::updateSendButton);
}

void LogPanel::addToolbarWidget(QWidget* widget)
{
    m_toolbar->insertWidget(m_spacerAction, widget);
}

void LogPanel::appendLine(const QString& rawLine, const QColor& color)
{
    if (rawLine.isEmpty()) return;
    appendLines(QStringList{rawLine}, color);
}

bool LogPanel::shouldDeferUpdates() const
{
    // 親ウィンドウが表示されている状態で当パネルだけ閉じている・裏タブにある間は QPlainTextEdit 更新を遅らせる
    return !isVisible() && window() && window()->isVisible();
}

void LogPanel::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    flushDeferredBatches();
}

void LogPanel::flushDeferredBatches()
{
    if (m_deferredBatches.empty()) return;
    std::deque<DeferredBatch> batches;
    batches.swap(m_deferredBatches);
    m_deferredLineCount = 0;
    m_deferredCharCount = 0;
    for (DeferredBatch& batch : batches) {
        QStringList lines;
        lines.reserve(static_cast<qsizetype>(batch.lines.size()));
        for (QString& line : batch.lines) {
            lines.append(std::move(line));
        }
        appendLinesNow(lines, batch.color);
    }
}

void LogPanel::appendLines(const QStringList& rawLines, const QColor& color)
{
    constexpr qsizetype kMaxLineChars = 4096;
    constexpr qsizetype kMaxDocumentChars = 1'000'000;
    const int maxBlocks = qMax(1, m_logView->maximumBlockCount());

    const qsizetype startIdx = rawLines.size() > maxBlocks ? rawLines.size() - maxBlocks : 0;
    QStringList filtered;
    filtered.reserve(rawLines.size() - startIdx);
    qsizetype batchChars = 0;
    for (qsizetype i = startIdx; i < rawLines.size(); ++i) {
        const QString& rawLine = rawLines.at(i);
        if (rawLine.isEmpty()) continue;
        // 行数の上限だけでは、長い行でメモリを使い切る（通信の1行は 64KB まで届く）。表示は先頭だけにする（セキュリティ監査 V15）
        QString clipped = rawLine.size() <= kMaxLineChars
            ? rawLine
            : rawLine.left(kMaxLineChars) + tr(" …（%1 文字を省略）").arg(rawLine.size() - kMaxLineChars);
        batchChars += clipped.size() + 1;
        filtered.append(std::move(clipped));
    }
    if (filtered.isEmpty()) return;

    if (shouldDeferUpdates()) {
        const qsizetype addedLines = filtered.size();
        if (!m_deferredBatches.empty() && m_deferredBatches.back().color == color) {
            DeferredBatch& tail = m_deferredBatches.back();
            for (QString& line : filtered) {
                tail.lines.push_back(std::move(line));
            }
            tail.chars += batchChars;
        } else {
            std::deque<QString> dequeLines;
            for (QString& line : filtered) {
                dequeLines.push_back(std::move(line));
            }
            m_deferredBatches.push_back({std::move(dequeLines), color, batchChars});
        }
        m_deferredLineCount += addedLines;
        m_deferredCharCount += batchChars;
        // 非表示中の遅延キューもバッチ数に関わらず行単位で最大行数・文字数を有界に保つ（セキュリティ監査 H3）
        while (m_deferredLineCount > 1
               && (m_deferredLineCount > maxBlocks || m_deferredCharCount > kMaxDocumentChars)) {
            DeferredBatch& head = m_deferredBatches.front();
            const qsizetype headLines = static_cast<qsizetype>(head.lines.size());
            if (m_deferredBatches.size() > 1
                && (m_deferredLineCount - headLines >= maxBlocks
                    || m_deferredCharCount - head.chars >= kMaxDocumentChars)) {
                m_deferredLineCount -= headLines;
                m_deferredCharCount -= head.chars;
                m_deferredBatches.pop_front();
                continue;
            }
            const qsizetype lineChars = head.lines.front().size() + 1;
            head.lines.pop_front();
            head.chars -= lineChars;
            --m_deferredLineCount;
            m_deferredCharCount -= lineChars;
            if (head.lines.empty()) {
                m_deferredBatches.pop_front();
            }
        }
        return;
    }

    flushDeferredBatches();
    appendLinesNow(filtered, color);
}

void LogPanel::appendLinesNow(const QStringList& filtered, const QColor& color)
{
    if (filtered.isEmpty()) return;

    constexpr qsizetype kMaxDocumentChars = 1'000'000;
    const qsizetype maxBlocks = qMax(1, m_logView->maximumBlockCount());
    qsizetype beginIdx = filtered.size() > maxBlocks ? filtered.size() - maxBlocks : 0;
    qsizetype keptChars = 0;
    qsizetype charStart = filtered.size();
    for (qsizetype i = filtered.size() - 1; i >= beginIdx; --i) {
        const qsizetype lineChars = filtered.at(i).size() + 1;
        if (charStart < filtered.size() && keptChars + lineChars > kMaxDocumentChars) break;
        keptChars += lineChars;
        charStart = i;
    }
    const QStringList bounded = (charStart > 0) ? filtered.mid(charStart) : filtered;

    // 表示用カーソルを動かさず追記する。過去ログの閲覧位置と選択範囲を保つ。
    auto* vertical = m_logView->verticalScrollBar();
    auto* horizontal = m_logView->horizontalScrollBar();
    const int oldHorizontal = horizontal->value();
    QTextDocument* document = m_logView->document();
    const QTextCursor original = m_logView->textCursor();
    const bool follow = followsLatest();
    const int end = document->characterCount() - 1;
    const bool restoreCursor = (original.hasSelection() || !follow)
        && (original.position() == end || original.anchor() == end);
    QTextCursor position;
    QTextCursor anchor;
    if (restoreCursor) {
        position = QTextCursor(document);
        position.setPosition(original.position());
        position.setKeepPositionOnInsert(true);
        anchor = QTextCursor(document);
        anchor.setPosition(original.anchor());
        anchor.setKeepPositionOnInsert(true);
    }

    QTextCharFormat format;
    if (color.isValid()) format.setForeground(color);
    QTextCursor cursor(document);
    cursor.beginEditBlock();
    cursor.movePosition(QTextCursor::End);
    const QString joined = bounded.size() == 1 ? bounded.constFirst() : bounded.join(QLatin1Char('\n'));
    if (!document->isEmpty()) cursor.insertBlock();
    cursor.insertText(joined, format);

    // 行数の上限だけでは、長い行が続くと行の配置のデータで GB のメモリを使う。文字数でも古い行から捨てる（セキュリティ監査 V15）
    if (document->characterCount() > kMaxDocumentChars) {
        const int target = kMaxDocumentChars * 9 / 10;
        int remaining = document->characterCount();
        QTextBlock oldest = document->begin();
        while (remaining > target && oldest.next().isValid()) {
            remaining -= oldest.length();
            oldest = oldest.next();
        }
        QTextCursor trim(document);
        trim.setPosition(oldest.position(), QTextCursor::KeepAnchor);
        trim.removeSelectedText();
    }
    cursor.endEditBlock();

    const int adjustedVertical = vertical->value();
    if (restoreCursor) {
        QTextCursor restored(document);
        restored.setPosition(anchor.position());
        restored.setPosition(position.position(), QTextCursor::KeepAnchor);
        m_logView->setTextCursor(restored);
    }
    if (follow) {
        vertical->setValue(vertical->maximum());
        if (horizontal->maximum() > 0 && !horizontal->isVisible()) {
            QTimer::singleShot(0, this, &LogPanel::scrollToLatest);
        }
    } else {
        vertical->setValue(adjustedVertical);
    }
    horizontal->setValue(oldHorizontal);
}

void LogPanel::clear()
{
    m_deferredBatches.clear();
    m_deferredLineCount = 0;
    m_deferredCharCount = 0;
    m_logView->clear();
}

void LogPanel::applyFontSize()
{
    const int size = m_fontSize.fontSize();
    for (QWidget* widget : {static_cast<QWidget*>(m_logView), static_cast<QWidget*>(m_commandInput),
                            static_cast<QWidget*>(m_sendButton)}) {
        QFont font = widget->font();
        font.setPointSize(size);
        widget->setFont(font);
    }
}

void LogPanel::onFontSizeChanged(int /*size*/)
{
    applyFontSize();
}

void LogPanel::onSettingChanged(const QString& key)
{
    const bool resetAll = key.isEmpty();
    if (resetAll || key == QLatin1String(m_fontSizeSetting.key())) {
        m_fontSize.syncFontSize(m_fontSizeSetting());
    }
    if (resetAll || key == QLatin1String(m_wrapLines.key())) {
        const bool wrap = m_wrapLines();
        if (m_wrapAction->isChecked() != wrap) {
            const QSignalBlocker blocker(m_wrapAction);
            m_wrapAction->setChecked(wrap);
            applyWrapMode(wrap);
        }
    }
}

void LogPanel::onCommandEntered()
{
    const QString command = m_commandInput->text().trimmed();
    if (command.isEmpty() || !canSend()) return;
    emit commandEntered(command);
    m_commandInput->clear();
    m_commandInput->setFocus();
}

void LogPanel::updateSendButton()
{
    m_sendButton->setEnabled(canSend() && !m_commandInput->text().trimmed().isEmpty());
}

void LogPanel::applyWrapMode(bool checked)
{
    auto* scroll = m_logView->verticalScrollBar();
    const bool follow = followsLatest();
    m_logView->setLineWrapMode(checked ? QPlainTextEdit::WidgetWidth : QPlainTextEdit::NoWrap);
    if (follow) scroll->setValue(scroll->maximum());
}

void LogPanel::onWrapToggled(bool checked)
{
    applyWrapMode(checked);
    m_wrapLines.set(checked);
}

bool LogPanel::followsLatest() const
{
    if (m_logView->textCursor().hasSelection()) return false;
    const QScrollBar* vertical = m_logView->verticalScrollBar();
    const int linesBelow = vertical->maximum() - vertical->value();
    if (linesBelow <= 0) return true;
    // QPlainTextEdit は、Ctrl+End などで末尾へ移ると、末尾の行が見えた所でスクロールを止める。スクロールバーの最大は
    // 表示領域に収まりきる行の数から決まるので、表示領域の高さが行の高さで割り切れないと、止まった所が最大より1行
    // 手前になる。そこでも末尾の行は見えているので、付いていく。末尾の行の位置を求めるのは1行手前のときだけにする
    // （離れた行の位置は、間の行をたどって求めるので重い）
    if (linesBelow > 1) return false;
    QTextCursor end(m_logView->document());
    end.movePosition(QTextCursor::End);
    return m_logView->cursorRect(end).bottom() < m_logView->viewport()->height();
}

void LogPanel::scrollToLatest()
{
    // 表示のカーソルは追記に付いて文書の末尾（最後の行の右端）にあるので、setTextCursor が横にもスクロールする。
    // 末尾へ移るのは縦だけにして、横の位置（普段は行の先頭）は変えない
    auto* horizontal = m_logView->horizontalScrollBar();
    const int oldHorizontal = horizontal->value();
    QTextCursor cursor = m_logView->textCursor();
    cursor.clearSelection();
    m_logView->setTextCursor(cursor);
    m_logView->verticalScrollBar()->setValue(m_logView->verticalScrollBar()->maximum());
    horizontal->setValue(oldHorizontal);
}

void LogPanel::copyAll()
{
    flushDeferredBatches();
    QApplication::clipboard()->setText(m_logView->toPlainText());
}

void LogPanel::updateLogActions()
{
    const bool hasLog = !m_logView->document()->isEmpty() || m_deferredLineCount > 0;
    m_copyAction->setEnabled(hasLog);
    m_clearAction->setEnabled(hasLog);
    m_latestAction->setEnabled(hasLog);
}
