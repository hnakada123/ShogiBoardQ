/// @file josekiwindow.cpp
/// @brief 定跡ウィンドウ（ドックのパネル）の実装

#include "josekiwindow.h"

#include "apptheme.h"
#include "columnwidthmemory.h"
#include "dialogutils.h"
#include "elidelabel.h"
#include "gameinfokeys.h"
#include "handicaps.h"
#include "josekibookfile.h"
#include "josekibooksession.h"
#include "josekisettings.h"
#include "josekitablemodel.h"
#include "josekitableview.h"
#include "kifupresentation.h"
#include "plaintooltip.h"
#include "recentfilesmenu.h"
#include "tablestyles.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QShowEvent>
#include <QToolButton>

namespace {

constexpr int kTransientStatusMs = 2000;

struct PositionInfo {
    bool blackToMove = true;
    int ply = 1;
    const Handicaps::Handicap *handicap = nullptr;
};

PositionInfo describePosition(const QString &sfen)
{
    PositionInfo info;
    const std::optional<Position> position = Position::fromSfen(sfen);
    if (!position) return info;
    info.blackToMove = position->sideToMove() == Turn::Black;
    info.ply = position->moveNumber();
    if (info.ply == 1) info.handicap = Handicaps::of(*position);
    return info;
}

} // namespace

JosekiWindow::JosekiWindow(const JosekiBookSession *session, const Actions &actions, QWidget *parent)
    : QWidget(parent)
    , m_session(session)
    , m_model(new JosekiTableModel(this))
    , m_actions(actions)
    , m_fontHelper(JosekiSettings::josekiWindowFontSize)
{
    Q_ASSERT(m_session);
    Q_ASSERT(m_actions.display && m_actions.recordBoardMoves && m_actions.boardArrows);
    setAcceptDrops(true);
    m_transientStatusTimer.setSingleShot(true);
    m_transientStatusTimer.setInterval(kTransientStatusMs);
    connect(&m_transientStatusTimer, &QTimer::timeout, this, &JosekiWindow::onRestoreStatusDisplay);

    setupUi();
    DialogUtils::standardizeDialog(this);
    connect(m_session, &JosekiBookSession::modifiedChanged, this, &JosekiWindow::onSessionStateChanged);
    connect(m_session, &JosekiBookSession::busyChanged, this, &JosekiWindow::onSessionStateChanged);
    connect(m_session, &JosekiBookSession::readOnlyChanged, this, &JosekiWindow::onSessionStateChanged);
    connect(m_session, &JosekiBookSession::deferredLoadChanged, this, &JosekiWindow::onSessionStateChanged);
    connect(m_session, &JosekiBookSession::undoAvailabilityChanged, this, &JosekiWindow::onSessionStateChanged);
    connect(m_session, &JosekiBookSession::recentFilesChanged, this, &JosekiWindow::onRecentFilesChanged);
    connect(m_session, &JosekiBookSession::filePathChanged, this, &JosekiWindow::onFilePathChanged);
    connect(m_session, &JosekiBookSession::contentChanged, this, &JosekiWindow::onContentChanged);
    connect(m_recentFilesMenu, &RecentFilesMenu::fileTriggered, this, &JosekiWindow::recentFileRequested);
    connect(m_recentFilesMenu, &RecentFilesMenu::clearTriggered, this, &JosekiWindow::clearRecentFilesRequested);
    loadSettings();
}

JosekiWindow::~JosekiWindow() = default;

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

    const QList<QAbstractButton *> toolbarButtons = {m_newButton, m_openButton, m_saveButton, m_saveAsButton,
        m_recentButton, m_addMoveButton, m_undoButton, m_mergeButton, m_expandButton, m_treeButton, m_stopButton,
        m_fontDecreaseButton, m_fontIncreaseButton};
    int buttonHeight = qMax(28, fm.height() + 8);
    for (QAbstractButton *button : toolbarButtons) buttonHeight = qMax(buttonHeight, button->sizeHint().height());
    for (QAbstractButton *button : toolbarButtons) button->setFixedHeight(buttonHeight);
    m_copySfenButton->setFixedHeight(qMax(24, fm.height() + 6));

    const int smallSize = qMax(fontSize - 1, 6);
    m_noticeLabel->setStyleSheet(QStringLiteral("color: #cc6600; font-size: %1pt;").arg(smallSize));
    QFont sfenFont = font;
    sfenFont.setPointSize(smallSize);
    m_sfenLabel->setFont(sfenFont);
    updateJosekiDisplay();
}

void JosekiWindow::loadSettings()
{
    applyFontSize();
    m_autoLoadCheckBox->setChecked(m_session->autoLoadEnabled());
    onDisplayToggled(isDisplayEnabled());
    syncUiState();
}

// ============================================================
// 開いている定跡の変化
// ============================================================

void JosekiWindow::onFilePathChanged()
{
    m_documentState = m_session->filePath().isEmpty() ? DocumentState::NewUnsaved : DocumentState::FileOpened;
    syncUiState();
}

void JosekiWindow::onRecentFilesChanged()
{
    updateRecentFilesMenu();
    syncUiState();
}

void JosekiWindow::onSessionStateChanged()
{
    syncUiState();
}

void JosekiWindow::updateRecentFilesMenu()
{
    m_recentFilesMenu->setFiles(m_session->recentFiles());
}

JosekiWindow::DocumentState JosekiWindow::resolveDocumentState() const
{
    if (!m_session->deferredLoadPath().isEmpty()) return DocumentState::Deferred;
    if (!m_session->filePath().isEmpty()) return DocumentState::FileOpened;
    if (m_documentState == DocumentState::NewUnsaved) return DocumentState::NewUnsaved;
    return DocumentState::Unselected;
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

void JosekiWindow::playMoveAt(int row)
{
    if (row < 0 || row >= m_model->moves().size()) return;
    const QString usiMove = m_model->moves().at(row).move;
    if (!humanCanPlayNow()) updateHumanCanPlay();
    emit josekiMoveSelected(usiMove);
}

void JosekiWindow::onAddMoveButtonClicked() { emit addMoveRequested(m_currentSfen); }

void JosekiWindow::onMergeMenuTriggered(QAction *action)
{
    emit mergeRequested(action->data().value<MergeSource>());
}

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

void JosekiWindow::onAutoLoadToggled(bool checked) { emit autoLoadToggled(checked); }
void JosekiWindow::onStopButtonClicked(bool stopped) { m_actions.display->setChecked(!stopped); }

void JosekiWindow::onDisplayToggled(bool displayed)
{
    m_stopButton->setChecked(!displayed);
    m_stopButton->setText(displayed ? tr("■ 停止") : tr("▶ 再開"));
    if (displayed) updateJosekiDisplay();
    else clearTable();
    syncUiState();
}

void JosekiWindow::onExpandButtonClicked()
{
    if (!m_expandEnabled || m_session->isBusy() || m_model->moves().isEmpty()) return;
    emit expandRequested();
}

void JosekiWindow::setDeviationEnabled(bool enabled)
{
    m_deviationEnabled = enabled;
    m_deviationButton->setEnabled(enabled && m_deviationPly > 0);
}

void JosekiWindow::setExpandEnabled(bool enabled)
{
    if (m_expandEnabled == enabled) return;
    m_expandEnabled = enabled;
    syncUiState();
}

void JosekiWindow::setBookDeviation(int ply, const QString &moveText)
{
    m_deviationPly = ply;
    m_deviationButton->setVisible(ply >= 0);
    m_deviationButton->setEnabled(m_deviationEnabled && ply > 0);
    if (ply > 0) {
        m_deviationButton->setText(tr("%1手目の%2で定跡を外れています").arg(ply).arg(moveText));
        m_deviationButton->setToolTip(tr("押すとその手へ移ります"));
    } else if (ply == 0) {
        m_deviationButton->setText(tr("表示中の手順はすべて定跡にあります"));
        m_deviationButton->setToolTip(QString());
    }
}

void JosekiWindow::onDeviationClicked()
{
    if (m_deviationEnabled && m_deviationPly > 0) emit deviationPlyRequested(m_deviationPly);
}

void JosekiWindow::onCopySfenClicked() { QApplication::clipboard()->setText(m_currentSfen); }
void JosekiWindow::onRestoreStatusDisplay() { syncUiState(); }

void JosekiWindow::showTransientStatus(const QString &text)
{
    m_statusLabel->setText(text);
    m_transientStatusTimer.start();
}

// ============================================================
// 定跡手の表と状態表示（単一同期 syncUiState）
// ============================================================

void JosekiWindow::updateJosekiDisplay()
{
    updatePositionSummary();
    m_displayedSfen = m_currentSfen;

    QList<JosekiMove> moves;
    QString bookLine;
    QString registeredPlies;
    if (isDisplayEnabled() && !m_currentSfen.isEmpty()) {
        const JosekiPositionLookup lookup = m_session->lookupPosition(m_currentSfen);
        if (lookup.found) {
            moves = lookup.moves;
            bookLine = tr("定跡SFEN: %1").arg(lookup.registeredSfen);
            if (lookup.registeredPlies.size() > 1) {
                QStringList plyTexts;
                for (const int ply : lookup.registeredPlies) plyTexts.append(QString::number(ply));
                registeredPlies = tr("（手数違いの登録: %1）").arg(plyTexts.join(QStringLiteral(", ")));
            }
        } else {
            bookLine = tr("定跡: (該当なし)");
        }
    }
    showBookPosition(bookLine, registeredPlies);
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
    showBookPosition(QString(), QString());
}

void JosekiWindow::syncUiState()
{
    const bool busy = m_session->isBusy();
    const bool modified = m_session->isModified();
    const bool readOnly = m_session->isReadOnly();
    const bool hasData = !m_session->isEmpty();
    const QString &filePath = m_session->filePath();

    // 1. ボタン・表の有効状態
    m_openButton->setEnabled(!busy);
    m_newButton->setEnabled(!busy);
    m_saveButton->setEnabled(!busy && !readOnly && modified);
    m_saveAsButton->setEnabled(!busy && !readOnly);
    m_recentButton->setEnabled(!busy);
    m_mergeButton->setEnabled(canEdit());
    m_addMoveButton->setEnabled(canEdit() && !m_currentSfen.isEmpty());
    syncUndoState();
    m_expandButton->setEnabled(m_expandEnabled && !busy && !m_model->moves().isEmpty());
    m_tableView->setEnabled(!busy);
    m_model->setEditable(!readOnly);
    m_noticeLabel->setVisible(modified);
    m_stopButton->setVisible(hasData || !isDisplayEnabled());

    // 2. ファイルパス表示（DocumentState 駆動）
    switch (resolveDocumentState()) {
    case DocumentState::Deferred:
        m_filePathLabel->setText(m_session->deferredLoadPath() + tr(" (未読込)"));
        AppTheme::setRole(m_filePathLabel, AppTheme::Role::MutedText);
        break;
    case DocumentState::Unselected:
        m_filePathLabel->setText(tr("未選択"));
        AppTheme::setRole(m_filePathLabel, AppTheme::Role::MutedText);
        break;
    case DocumentState::NewUnsaved:
        m_filePathLabel->setText(tr("新規ファイル（未保存）"));
        AppTheme::setRole(m_filePathLabel, AppTheme::Role::AccentText);
        break;
    case DocumentState::FileOpened:
        m_filePathLabel->setText(filePath);
        AppTheme::setRole(m_filePathLabel, AppTheme::Role::None);
        break;
    }
    if (const QString tip = plainToolTip(filePath); m_filePathLabel->toolTip() != tip) {
        m_filePathLabel->setToolTip(tip);
    }

    // 3. 読込／未保存バッジ
    QString badgeText;
    AppTheme::Role badgeRole = AppTheme::Role::None;
    if (modified) {
        badgeText = tr("未保存");
        badgeRole = AppTheme::Role::WarningBoldText;
    } else if (readOnly) {
        badgeText = tr("読取専用");
        badgeRole = AppTheme::Role::AccentBoldText;
    } else if (hasData) {
        badgeText = tr("✓読込済");
        badgeRole = AppTheme::Role::SuccessBoldText;
    }
    m_fileStatusLabel->setText(badgeText);
    AppTheme::setRole(m_fileStatusLabel, badgeRole);

    // 4. ステータス文と空テーブル案内
    const int moveCount = static_cast<int>(m_model->moves().size());
    const JosekiBookSession::Activity activity = m_session->activity();
    if (!m_transientStatusTimer.isActive()) {
        QStringList statusParts;
        if (activity == JosekiBookSession::Activity::Loading) statusParts << tr("読み込み中...");
        else if (activity == JosekiBookSession::Activity::Saving) statusParts << tr("保存中...");
        else if (activity == JosekiBookSession::Activity::Merging) statusParts << tr("定跡ファイルを足しています...");
        else if (activity == JosekiBookSession::Activity::Importing) statusParts << tr("棋譜から定跡手を集めています...");
        if (readOnly) statusParts << tr("読取専用（オンザフライ）");
        if (const std::optional<int> positions = m_session->knownPositionCount()) {
            statusParts << tr("局面数: %1").arg(QLocale().toString(*positions));
        }
        statusParts << (isDisplayEnabled() ? tr("定跡: %1件").arg(moveCount) : tr("【停止中】"));
        if (m_actions.recordBoardMoves->isChecked()) statusParts << tr("盤の手を登録中");
        m_statusLabel->setText(statusParts.join(QStringLiteral("  |  ")));
    }

    QString guide;
    if (moveCount > 0) guide.clear();
    else if (activity == JosekiBookSession::Activity::Loading) guide = tr("定跡ファイルを読み込んでいます...");
    else if (!isDisplayEnabled()) guide = tr("定跡表示を停止しています。「再開」で表示を再開します。");
    else if (m_currentSfen.isEmpty()) guide = tr("将棋盤で局面を表示すると、その局面の定跡を確認できます。");
    else if (filePath.isEmpty() && !hasData) {
        guide = tr("「開く」で定跡ファイルを読み込むと、表示中の局面の定跡手が表示されます。\n"
                   "「新規」で新しい定跡ファイルを作ることもできます。");
    } else if (readOnly) {
        guide = tr("この局面には定跡が登録されていません。\n（読み取り専用モードのため編集できません）");
    } else {
        guide = tr("この局面には定跡が登録されていません。\n"
                   "「＋追加」で指し手を登録するか、「マージ」から棋譜を取り込めます。");
    }
    m_tableView->setEmptyGuide(guide);
}

void JosekiWindow::syncUndoState()
{
    const bool canUndo = m_session->canUndo();
    m_undoButton->setEnabled(canUndo);
    if (m_undoShortcutAction) m_undoShortcutAction->setEnabled(canUndo);
    const QString desc = m_session->undoText();
    const QString shortcut = QKeySequence(QKeySequence::Undo).toString(QKeySequence::NativeText);
    const QString tip = desc.isEmpty()
        ? (shortcut.isEmpty() ? tr("直前の定跡の変更を元に戻す") : tr("直前の定跡の変更を元に戻す (%1)").arg(shortcut))
        : (shortcut.isEmpty() ? tr("元に戻す: %1").arg(desc) : tr("元に戻す: %1 (%2)").arg(desc, shortcut));
    m_undoButton->setToolTip(plainToolTip(tip));
}

void JosekiWindow::updatePositionSummary()
{
    m_sfenLabel->setFullText(m_currentSfen);
    m_sfenLabel->setMaximumWidth(m_sfenLabel->fontMetrics().horizontalAdvance(m_currentSfen) + 2);
    m_copySfenButton->setEnabled(!m_currentSfen.isEmpty());
    if (m_currentSfen.isEmpty()) {
        m_positionSummaryLabel->setText(tr("(未設定)"));
        return;
    }
    const PositionInfo info = describePosition(m_currentSfen);
    const QString turn = info.blackToMove ? tr("先手") : tr("後手");
    QString positionDesc;
    if (info.handicap == &Handicaps::kHirate) positionDesc = tr("初期配置");
    else if (info.handicap) positionDesc = KifuPresentation::infoValue(GameInfoKeys::kHandicap, Handicaps::labelOf(*info.handicap));
    else positionDesc = tr("%1手目").arg(info.ply);
    m_positionSummaryLabel->setText(tr("%1 (%2番)").arg(positionDesc, turn));
    m_positionSummaryLabel->setToolTip(plainToolTip(m_currentSfen));
}

void JosekiWindow::showBookPosition(const QString &bookLine, const QString &registeredPlies)
{
    const QString positionLine = m_currentSfen.isEmpty() ? QString() : tr("局面SFEN: %1").arg(m_currentSfen);
    m_sfenLabel->setToolTip(plainToolTip(QStringList{positionLine, bookLine}));
    m_registeredPliesLabel->setText(registeredPlies);
    m_registeredPliesLabel->setVisible(!registeredPlies.isEmpty());
}

void JosekiWindow::onContentChanged()
{
    m_displayedSfen.clear();
    if (isVisible()) updateJosekiDisplay();
}
