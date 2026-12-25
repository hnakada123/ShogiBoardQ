/// @file josekiwindow.cpp
/// @brief 定跡ウィンドウ（ドックのパネル）の実装

#include "josekiwindow.h"

#include "apptheme.h"
#include "columnwidthmemory.h"
#include "dialogutils.h"
#include "josekibookfile.h"
#include "josekibooksession.h"
#include "josekipositionbar.h"
#include "josekisettings.h"
#include "josekistatusbar.h"
#include "josekitablemodel.h"
#include "tablestyles.h"

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QShowEvent>
#include <QVBoxLayout>

#include <functional>
#include <optional>

JosekiWindow::JosekiWindow(const JosekiBookSession *session, const Actions &actions, QWidget *parent)
    : QWidget(parent)
    , m_session(session)
    , m_model(new JosekiTableModel(this))
    , m_actions(actions)
    , m_fontHelper(JosekiSettings::josekiWindowFontSize)
{
    Q_ASSERT(m_session);
    setAcceptDrops(true);
    setupUi();
    wireToolBar();
    connect(m_positionBar, &JosekiPositionBar::deviationPlyRequested, this, &JosekiWindow::deviationPlyRequested);
    connect(m_tableView, &JosekiTableView::rowActionRequested, this, &JosekiWindow::onRowActionRequested);
    connect(&m_fontHelper, &FontSizeHelper::fontSizeChanged, this, &JosekiWindow::applyFontSize);
    connect(m_actions.recordBoardMoves, &QAction::toggled, this, &JosekiWindow::syncUiState);
    connect(m_actions.display, &QAction::toggled, this, &JosekiWindow::onDisplayToggled);
    connect(m_session, &JosekiBookSession::modifiedChanged, this, &JosekiWindow::syncUiState);
    connect(m_session, &JosekiBookSession::busyChanged, this, &JosekiWindow::syncUiState);
    connect(m_session, &JosekiBookSession::readOnlyChanged, this, &JosekiWindow::syncUiState);
    connect(m_session, &JosekiBookSession::deferredLoadChanged, this, &JosekiWindow::syncUiState);
    connect(m_session, &JosekiBookSession::undoAvailabilityChanged, this, &JosekiWindow::syncUiState);
    connect(m_session, &JosekiBookSession::filePathChanged, this, &JosekiWindow::syncUiState);
    connect(m_session, &JosekiBookSession::contentChanged, this, &JosekiWindow::onContentChanged);
    // 空の表の案内の文字は、先に合わせておくと A-/A+ によらない大きさになる（表のスタイルシートを付ける前の書体が残る）
    syncUiState();
    applyFontSize();
    onDisplayToggled(isDisplayEnabled());
}

JosekiWindow::~JosekiWindow() = default;

void JosekiWindow::setupUi()
{
    auto *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(6, 4, 6, 4);
    mainLayout->setSpacing(4);
    m_toolBar = new JosekiToolBar(m_session, m_actions, &m_fontHelper, this);
    mainLayout->addWidget(m_toolBar);
    m_positionBar = new JosekiPositionBar(this);
    mainLayout->addWidget(m_positionBar);

    // --- 定跡手の表（ボタンの列・右クリックの操作は rowActionRequested で受ける） ---
    m_tableView = new JosekiTableView(m_model, this);
    m_tableView->setActionAvailability(std::bind(&JosekiWindow::isRowActionAvailable, this,
                                                 std::placeholders::_1, std::placeholders::_2));
    mainLayout->addWidget(m_tableView, 1);
    // 列幅は利用者がドラッグした列だけ保存する（文字の大きさに合わせた幅は保存しない。最後の列は残りの幅に伸ばす）
    QHeaderView *header = m_tableView->horizontalHeader();
    m_columnWidths = new ColumnWidthMemory(header, JosekiSettings::josekiWindowColumnWidths(), JosekiTableModel::ColumnCount);

    m_statusBar = new JosekiStatusBar(m_session, this);
    mainLayout->addWidget(m_statusBar);

    m_noticeLabel = new QLabel(tr("※ 追加・編集・削除後は「保存」ボタンで定跡ファイルに保存してください"), this);
    AppTheme::setRole(m_noticeLabel, AppTheme::Role::WarningText);
    mainLayout->addWidget(m_noticeLabel);

    // 「元に戻す」のショートカットは、フォーカスが定跡ウィンドウのどこにあっても効くように、操作列ではなくここに付ける
    m_undoShortcutAction = new QAction(tr("元に戻す"), this);
    m_undoShortcutAction->setShortcuts(QKeySequence::Undo);
    m_undoShortcutAction->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    addAction(m_undoShortcutAction);
    connect(m_undoShortcutAction, &QAction::triggered, this, &JosekiWindow::undoRequested);
}

void JosekiWindow::wireToolBar()
{
    connect(m_toolBar, &JosekiToolBar::newBookRequested, this, &JosekiWindow::newBookRequested);
    connect(m_toolBar, &JosekiToolBar::openBookRequested, this, &JosekiWindow::openBookRequested);
    connect(m_toolBar, &JosekiToolBar::saveBookRequested, this, &JosekiWindow::saveBookRequested);
    connect(m_toolBar, &JosekiToolBar::saveBookAsRequested, this, &JosekiWindow::saveBookAsRequested);
    connect(m_toolBar, &JosekiToolBar::recentFileRequested, this, &JosekiWindow::recentFileRequested);
    connect(m_toolBar, &JosekiToolBar::clearRecentFilesRequested, this, &JosekiWindow::clearRecentFilesRequested);
    connect(m_toolBar, &JosekiToolBar::undoRequested, this, &JosekiWindow::undoRequested);
    connect(m_toolBar, &JosekiToolBar::mergeRequested, this, &JosekiWindow::mergeRequested);
    connect(m_toolBar, &JosekiToolBar::treeRequested, this, &JosekiWindow::treeRequested);
    connect(m_toolBar, &JosekiToolBar::studyRequested, this, &JosekiWindow::studyRequested);
    connect(m_toolBar, &JosekiToolBar::autoLoadToggled, this, &JosekiWindow::autoLoadToggled);
    connect(m_toolBar, &JosekiToolBar::addMoveRequested, this, &JosekiWindow::onAddMoveRequested);
    connect(m_toolBar, &JosekiToolBar::expandRequested, this, &JosekiWindow::onExpandRequested);
}

// ============================================================
// 表示とドロップ
// ============================================================

void JosekiWindow::dragEnterEvent(QDragEnterEvent *event)
{
    const QStringList paths = DialogUtils::localPaths(event->mimeData());
    if (paths.isEmpty()) return;
    const bool singleBook = paths.size() == 1 && JosekiBookFile::hasBookSuffix(paths.constFirst());
    if (canEdit() || (singleBook && !m_session->isBusy() && m_session->deferredLoadPath().isEmpty())) {
        event->acceptProposedAction();
    }
}

void JosekiWindow::dropEvent(QDropEvent *event)
{
    const QStringList paths = DialogUtils::localPaths(event->mimeData());
    if (paths.isEmpty()) return;
    const bool singleBook = paths.size() == 1 && JosekiBookFile::hasBookSuffix(paths.constFirst());
    if (!canEdit() && !(singleBook && !m_session->isBusy() && m_session->deferredLoadPath().isEmpty())) return;
    event->acceptProposedAction();
    emit pathsDropped(paths);
}

void JosekiWindow::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    emit deferredLoadRequested();
    updateJosekiDisplay();
}

void JosekiWindow::applyFontSize()
{
    const int fontSize = m_fontHelper.fontSize();
    QFont font = this->font();
    font.setPointSize(fontSize);
    DialogUtils::applyFontToAllChildren(this, font);
    const QFontMetrics fm(font);

    m_tableView->setStyleSheet(TableStyles::thinking(fontSize) + QStringLiteral(
        "QTableView { alternate-background-color: #f7f9fb; }"
        "QTableView::item { padding: 3px 6px; }"));
    QHeaderView *header = m_tableView->horizontalHeader();
    header->setFont(font);
    header->setFixedHeight(fm.height() + 12);
    m_tableView->verticalHeader()->setDefaultSectionSize(fm.height() + 12);
    for (int col = 0; col < JosekiTableModel::ColumnCount - 1; ++col) {
        QString sample = m_model->headerData(col, Qt::Horizontal).toString();
        if (col == JosekiTableModel::Move) sample = QStringLiteral("▲７六歩(77)");
        if (col == JosekiTableModel::NextMove) sample = JosekiTableModel::derivedReplyText(QStringLiteral("▲７六歩(77)"));
        if (col == JosekiTableModel::Frequency) sample = QStringLiteral("999,999,999");
        if (col == JosekiTableModel::Ratio) sample = QStringLiteral("100.0%");
        const int automatic = qMax(JosekiTableView::minimumColumnWidth(col), fm.horizontalAdvance(sample) + 24);
        m_tableView->setColumnWidth(col, m_columnWidths->widthOr(col, automatic));
    }
    header->setStretchLastSection(true);

    m_toolBar->fitButtonHeights();

    const int smallSize = qMax(fontSize - 1, 6);
    QFont smallFont = font;
    smallFont.setPointSize(smallSize);
    m_noticeLabel->setFont(smallFont);
    m_positionBar->applyFonts(font, smallFont);
    updateJosekiDisplay();
}

// ============================================================
// 局面と着手の可否
// ============================================================

void JosekiWindow::setCurrentSfen(const QString &sfen)
{
    const bool sameSfen = (sfen == m_currentSfen);
    m_currentSfen = sfen;
    if (sameSfen && m_displayedSfen == m_currentSfen && humanCanPlayNow() == m_model->humanCanPlay()) return;
    updateJosekiDisplay();
}

void JosekiWindow::setHumanCanPlayProvider(std::function<bool()> provider)
{
    m_humanCanPlayProvider = std::move(provider);
}

bool JosekiWindow::humanCanPlayNow() const
{
    return !m_humanCanPlayProvider || m_humanCanPlayProvider();
}

void JosekiWindow::updateHumanCanPlay()
{
    if (humanCanPlayNow() != m_model->humanCanPlay()) updateJosekiDisplay();
}

// ============================================================
// 定跡手の操作
// ============================================================

bool JosekiWindow::canEdit() const { return m_session->canEdit(); }
bool JosekiWindow::isDisplayEnabled() const { return m_actions.display->isChecked(); }

bool JosekiWindow::canExpand() const
{
    return m_expandEnabled && !m_session->isBusy() && !m_model->moves().isEmpty();
}

void JosekiWindow::playMoveAt(int row)
{
    if (row < 0 || row >= m_model->moves().size()) return;
    const QString usiMove = m_model->moves().at(row).move;
    if (!humanCanPlayNow()) updateHumanCanPlay();
    emit josekiMoveSelected(usiMove);
}

void JosekiWindow::onAddMoveRequested() { emit addMoveRequested(m_currentSfen); }

bool JosekiWindow::isRowActionAvailable(JosekiTableView::RowAction action, int row) const
{
    using Action = JosekiTableView::RowAction;
    const int count = static_cast<int>(m_model->moves().size());
    switch (action) {
    case Action::Play: return humanCanPlayNow();
    case Action::CopyMove: return true;
    case Action::MoveToTop:
    case Action::MoveUp: return canEdit() && row > 0;
    case Action::MoveDown: return canEdit() && row + 1 < count;
    case Action::SortByFrequency:
    case Action::SortByValue: return canEdit() && count > 1;
    default: return canEdit();
    }
}

void JosekiWindow::onRowActionRequested(JosekiTableView::RowAction action, int row)
{
    if (row < 0 || row >= m_model->moves().size()) return;
    using Action = JosekiTableView::RowAction;
    switch (action) {
    case Action::Play: playMoveAt(row); break;
    case Action::Edit: emit editMoveRequested(m_currentSfen, m_model->moves().at(row)); break;
    case Action::Delete: emit deleteMoveRequested(m_currentSfen, m_model->moves().at(row).move); break;
    case Action::CopyMove: {
        const QString usiMove = m_model->moves().at(row).move;
        QApplication::clipboard()->setText(usiMove);
        showTransientStatus(tr("「%1」をコピーしました").arg(usiMove));
        break;
    }
    default: reorderMoveAt(action, row); break;
    }
}

void JosekiWindow::reorderMoveAt(JosekiTableView::RowAction action, int row)
{
    if (!isRowActionAvailable(action, row)) return;
    using Action = JosekiTableView::RowAction;
    const QString usiMove = m_model->moves().at(row).move;
    switch (action) {
    case Action::MoveToTop: emit moveReorderRequested(m_currentSfen, usiMove, 0); break;
    case Action::MoveUp: emit moveReorderRequested(m_currentSfen, usiMove, row - 1); break;
    case Action::MoveDown: emit moveReorderRequested(m_currentSfen, usiMove, row + 1); break;
    case Action::SortByFrequency: emit sortMovesRequested(m_currentSfen, JosekiBook::SortKey::Frequency, usiMove); break;
    case Action::SortByValue: emit sortMovesRequested(m_currentSfen, JosekiBook::SortKey::Value, usiMove); break;
    default: break;
    }
}

void JosekiWindow::selectMove(const QString &usiMove)
{
    const QList<JosekiMove> &moves = m_model->moves();
    for (int i = 0; i < moves.size(); ++i) {
        if (moves.at(i).move == usiMove) m_tableView->selectRow(i);
    }
}

// ============================================================
// 表示の設定
// ============================================================

void JosekiWindow::onDisplayToggled(bool displayed)
{
    if (displayed) updateJosekiDisplay();
    else clearTable();
    syncUiState();
}

void JosekiWindow::onExpandRequested()
{
    if (canExpand()) emit expandRequested();
}

void JosekiWindow::setBookDeviation(int ply, const QString &moveText) { m_positionBar->setDeviation(ply, moveText); }
void JosekiWindow::setDeviationEnabled(bool enabled) { m_positionBar->setDeviationEnabled(enabled); }

void JosekiWindow::setExpandEnabled(bool enabled)
{
    if (m_expandEnabled == enabled) return;
    m_expandEnabled = enabled;
    syncUiState();
}

void JosekiWindow::showTransientStatus(const QString &text)
{
    m_statusBar->showTransient(text);
}

// ============================================================
// 定跡手の表と状態表示（単一同期 syncUiState）
// ============================================================

void JosekiWindow::updateJosekiDisplay()
{
    m_displayedSfen = m_currentSfen;
    std::optional<JosekiPositionLookup> lookup;
    if (isDisplayEnabled() && !m_currentSfen.isEmpty()) lookup = m_session->lookupPosition(m_currentSfen);
    m_positionBar->showPosition(m_currentSfen, lookup);

    const QList<JosekiMove> moves = lookup && lookup->found ? lookup->moves : QList<JosekiMove>();
    m_tableView->setCurrentIndex(QModelIndex());
    m_tableView->clearSelection();
    m_model->setMoves(m_currentSfen, moves, humanCanPlayNow(),
                      std::bind(&JosekiBookSession::leadingMove, m_session, std::placeholders::_1));
    if (!moves.isEmpty()) m_tableView->scrollToTop();
    syncUiState();
}

void JosekiWindow::clearTable()
{
    m_model->setMoves(QString(), {}, m_model->humanCanPlay());
    m_displayedSfen.clear();
    m_positionBar->showPosition(m_currentSfen, std::nullopt);
}

void JosekiWindow::syncUiState()
{
    m_toolBar->sync({!m_currentSfen.isEmpty(), canExpand()});
    m_statusBar->sync({isDisplayEnabled(), m_actions.recordBoardMoves->isChecked(),
                       static_cast<int>(m_model->moves().size())});
    m_undoShortcutAction->setEnabled(m_session->canUndo());
    m_tableView->setEnabled(!m_session->isBusy());
    m_tableView->setEmptyGuide(emptyGuideText());
    m_model->setEditable(!m_session->isReadOnly());
    m_noticeLabel->setVisible(m_session->isModified());
}

QString JosekiWindow::emptyGuideText() const
{
    if (!m_model->moves().isEmpty()) return QString();
    if (m_session->activity() == JosekiBookSession::Activity::Loading) return tr("定跡ファイルを読み込んでいます...");
    if (!isDisplayEnabled()) return tr("定跡表示を停止しています。「再開」で表示を再開します。");
    if (m_currentSfen.isEmpty()) return tr("将棋盤で局面を表示すると、その局面の定跡を確認できます。");
    if (m_session->filePath().isEmpty() && m_session->isEmpty()) {
        return tr("「開く」で定跡ファイルを読み込むと、表示中の局面の定跡手が表示されます。\n"
                  "「新規」で新しい定跡ファイルを作ることもできます。");
    }
    if (m_session->isReadOnly()) {
        return tr("この局面には定跡が登録されていません。\n（読み取り専用モードのため編集できません）");
    }
    return tr("この局面には定跡が登録されていません。\n"
              "「＋追加」で指し手を登録するか、「マージ」から棋譜を取り込めます。");
}

void JosekiWindow::onContentChanged()
{
    m_displayedSfen.clear();
    if (isVisible()) updateJosekiDisplay();
}
