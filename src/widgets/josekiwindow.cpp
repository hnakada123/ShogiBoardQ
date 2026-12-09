/// @file josekiwindow.cpp
/// @brief 定跡ウィンドウ（ドックのパネル）の実装

#include "josekiwindow.h"
#include "apptheme.h"
#include "dialogutils.h"
#include "columnwidthmemory.h"
#include "elidelabel.h"
#include "recentfilesmenu.h"
#include "gameinfokeys.h"
#include "handicaps.h"
#include "josekibook.h"
#include "josekibooksession.h"
#include "josekisettings.h"
#include "josekitablemodel.h"
#include "josekitableview.h"
#include "kifupresentation.h"
#include "plaintooltip.h"
#include "tablestyles.h"
#include "tableheaderview.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QShowEvent>
#include <QTimer>
#include <QToolButton>

namespace {

/// 局面の要約に使う情報（手番・手数・開始局面の手合）
struct PositionInfo {
    bool blackToMove = true;
    int ply = 1;
    /// 1手目の平手・駒落ちの開始局面ならその手合割。それ以外は nullptr（任意の1手目の局面を「駒落ち」と呼ばない）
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

JosekiWindow::JosekiWindow(JosekiBookSession *session, const Actions &actions, QWidget *parent)
    : QWidget(parent)
    , m_session(session)
    , m_model(new JosekiTableModel(this))
    , m_actions(actions)
    , m_fontHelper(JosekiSettings::josekiWindowFontSize)
{
    Q_ASSERT(m_session);
    Q_ASSERT(m_actions.display && m_actions.recordBoardMoves && m_actions.boardArrows);
    setAcceptDrops(true);
    setupUi();
    // 余白とボタンの見た目はダイアログと同じ（作るときに1度だけ。文字の大きさの変更では触らない）
    DialogUtils::standardizeDialog(this);
    connect(m_session, &JosekiBookSession::modifiedChanged, this, &JosekiWindow::onModifiedChanged);
    connect(m_session, &JosekiBookSession::busyChanged, this, &JosekiWindow::onEditableChanged);
    connect(m_session, &JosekiBookSession::readOnlyChanged, this, &JosekiWindow::onEditableChanged);
    connect(m_session, &JosekiBookSession::deferredLoadChanged, this, &JosekiWindow::onEditableChanged);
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
    // 前回のファイルは初めて表示したときに読み込む（読み込み終わると contentChanged で表を作り直す）
    m_session->startDeferredLoad();
    updateJosekiDisplay();
}

void JosekiWindow::applyFontSize()
{
    const int fontSize = m_fontHelper.fontSize();
    QFont font = this->font();
    font.setPointSize(fontSize);
    // メニュー（履歴・マージ・表の右クリック）も同じ文字にする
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
        // 利用者が決めた幅はそのまま、ほかは見本の文字が収まる幅（作ったときの幅より狭くしない）。
        // 今の幅を下限にしないので、A- で A+ の前の幅に戻る
        const int automatic = qMax(JosekiTableView::minimumColumnWidth(col), fm.horizontalAdvance(sample) + 24);
        m_tableView->setColumnWidth(col, m_columnWidths->widthOr(col, automatic));
    }
    header->setStretchLastSection(true);
    // 文字・枠・余白を含む sizeHint に幅を任せ、文字を拡大しても欠けないようにする。
    // QPushButton と QToolButton は標準の高さが違うため、このウィンドウ内でそろえる。
    const QList<QAbstractButton *> buttons = {m_newButton, m_openButton, m_saveButton, m_saveAsButton,
        m_recentButton, m_addMoveButton, m_mergeButton, m_expandButton, m_treeButton, m_stopButton,
        m_fontDecreaseButton, m_fontIncreaseButton, m_copySfenButton};
    int buttonHeight = qMax(32, fm.height() + 12);
    for (QAbstractButton *button : buttons) buttonHeight = qMax(buttonHeight, button->sizeHint().height());
    for (QAbstractButton *button : buttons) button->setFixedHeight(buttonHeight);

    // 注意書きと SFEN は1段小さい文字で出す
    const int smallSize = qMax(fontSize - 1, 6);
    m_noticeLabel->setStyleSheet(QStringLiteral("color: #cc6600; font-size: %1pt;").arg(smallSize));
    QFont sfenFont = font;
    sfenFont.setPointSize(smallSize);
    m_sfenLabel->setFont(sfenFont);
    updateJosekiDisplay();
}

// ============================================================
// 設定
// ============================================================

void JosekiWindow::loadSettings()
{
    applyFontSize();   // 利用者が決めた列幅もここで付ける
    m_autoLoadCheckBox->setChecked(m_session->autoLoadEnabled());
    onEditableChanged();
    onDisplayToggled(isDisplayEnabled());
}

// ============================================================
// 開いている定跡の変化
// ============================================================

void JosekiWindow::onFilePathChanged()
{
    // 中身が変わったときの表の作り直しは onContentChanged（名前を付けて保存は中身を変えない）
    m_fileChosen = true;
    showFilePath();
    updateStatusDisplay();
}

void JosekiWindow::onRecentFilesChanged()
{
    updateRecentFilesMenu();
    // 「履歴をクリア」すると、待っていた前回のファイルは読み込まない（表示も合わせる）
    showFilePath();
}

void JosekiWindow::onEditableChanged()
{
    const bool busy = m_session->isBusy();
    const bool readOnly = m_session->isReadOnly();
    m_openButton->setEnabled(!busy);
    m_newButton->setEnabled(!busy);
    m_saveButton->setEnabled(!busy && !readOnly && m_session->isModified());
    m_saveAsButton->setEnabled(!busy && !readOnly);
    m_recentButton->setEnabled(!busy);
    m_mergeButton->setEnabled(canEdit());
    m_tableView->setEnabled(!busy);
    m_model->setEditable(!readOnly);
    showFilePath();
    updateStatusDisplay();
}

void JosekiWindow::onModifiedChanged(bool modified)
{
    m_saveButton->setEnabled(!m_session->isBusy() && !m_session->isReadOnly() && modified);
    updateStatusDisplay();
}

void JosekiWindow::updateRecentFilesMenu()
{
    m_recentFilesMenu->setFiles(m_session->recentFiles());
}

// ============================================================
// 局面と着手の可否
// ============================================================

void JosekiWindow::setCurrentSfen(const QString &sfen)
{
    const bool sameSfen = (sfen == m_currentSfen);
    m_currentSfen = sfen;

    // 1手ごとに複数の経路から同じ局面が届く。表に出している局面と同じで、人間が指せるかも
    // 変わらなければ作り直さない（定跡データの変更は onContentChanged で作り直す）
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
    // 指せるかの覚えは表（JosekiTableModel::humanCanPlay）だけが持つ
    if (humanCanPlayNow() != m_model->humanCanPlay()) updateJosekiDisplay();
}

// ============================================================
// 定跡手の操作
// ============================================================

bool JosekiWindow::canEdit() const
{
    return m_session->canEdit();
}

bool JosekiWindow::isDisplayEnabled() const
{
    return m_actions.display->isChecked();
}

void JosekiWindow::playMoveAt(int row)
{
    if (row < 0 || row >= m_model->moves().size()) return;
    const QString usiMove = m_model->moves().at(row).move;
    // 最後に表を作った後で終局・手番交代していれば、着手ボタンを消す（指せるかは受け手が確かめて知らせる）
    if (!humanCanPlayNow()) updateHumanCanPlay();
    emit josekiMoveSelected(usiMove);
}

void JosekiWindow::onAddMoveButtonClicked()
{
    emit addMoveRequested(m_currentSfen);
}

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
    // ダイアログを開いている間に局面が進んでも、選んだときの局面の手を書き換える（表は onContentChanged で作り直す）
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
    // 並べ替えた後も同じ手を選んだままにする
    const QString usiMove = m_model->moves().at(row).move;
    bool changed = false;
    switch (action) {
    case Action::MoveToTop: changed = m_session->moveMoveTo(m_currentSfen, usiMove, 0); break;
    case Action::MoveUp: changed = m_session->moveMoveTo(m_currentSfen, usiMove, row - 1); break;
    case Action::MoveDown: changed = m_session->moveMoveTo(m_currentSfen, usiMove, row + 1); break;
    case Action::SortByFrequency: changed = m_session->sortMoves(m_currentSfen, JosekiBook::SortKey::Frequency); break;
    case Action::SortByValue: changed = m_session->sortMoves(m_currentSfen, JosekiBook::SortKey::Value); break;
    default: break;
    }
    // 表は onContentChanged で作り直してある
    if (!changed) return;
    const QList<JosekiMove> &moves = m_model->moves();
    for (int i = 0; i < moves.size(); ++i) {
        if (moves.at(i).move == usiMove) m_tableView->selectRow(i);
    }
}

// ============================================================
// 表示の設定
// ============================================================

void JosekiWindow::onAutoLoadToggled(bool checked)
{
    m_session->setAutoLoadEnabled(checked);
}

void JosekiWindow::onStopButtonClicked(bool stopped)
{
    m_actions.display->setChecked(!stopped);
}

void JosekiWindow::onDisplayToggled(bool displayed)
{
    m_stopButton->setChecked(!displayed);
    m_stopButton->setText(displayed ? tr("■ 停止") : tr("▶ 再開"));
    if (displayed) updateJosekiDisplay();
    else clearTable();
    updateStatusDisplay();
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
    updateStatusDisplay();
}

void JosekiWindow::setBookDeviation(int ply, const QString &moveText)
{
    m_deviationPly = ply;
    m_deviationButton->setVisible(ply >= 0);
    // すべて定跡どおりなら押す先がないので押せなくする（色でも分ける）。対局中なども押せない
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

void JosekiWindow::onCopySfenClicked()
{
    QApplication::clipboard()->setText(m_currentSfen);
}

void JosekiWindow::onRestoreStatusDisplay() { updateStatusDisplay(); }

void JosekiWindow::showTransientStatus(const QString &text)
{
    m_statusLabel->setText(text);
    QTimer::singleShot(2000, this, &JosekiWindow::onRestoreStatusDisplay);
}

// ============================================================
// 定跡手の表と状態表示
// ============================================================

void JosekiWindow::updateJosekiDisplay()
{
    // 局面が変わるたび（1手ごと）に呼ばれる。表の行数を合わせて中身を入れ替え（列幅は保つ）、
    // 状態表示（ラベルのスタイルと案内の表示）は最後に1回だけ更新する
    updatePositionSummary();
    m_displayedSfen = m_currentSfen;

    QList<JosekiMove> moves;
    QString bookLine;
    QString registeredPlies;
    if (isDisplayEnabled() && !m_currentSfen.isEmpty()) {
        if (m_session->hasPosition(m_currentSfen)) {
            moves = m_session->movesAt(m_currentSfen);
            bookLine = tr("定跡SFEN: %1").arg(m_session->registeredSfen(m_currentSfen));
            // 同じ局面を手数違いで別々に登録していれば、その手数も示す（表示中の手数の登録、無ければ最初の登録を出す）
            const QList<int> plies = m_session->registeredPlies(m_currentSfen);
            if (plies.size() > 1) {
                QStringList plyTexts;
                for (const int ply : plies) plyTexts.append(QString::number(ply));
                registeredPlies = tr("（手数違いの登録: %1）").arg(plyTexts.join(QStringLiteral(", ")));
            }
        } else {
            bookLine = tr("定跡: (該当なし)");
        }
    }
    showBookPosition(bookLine, registeredPlies);
    // 選択と表示位置は初めに戻す
    m_tableView->setCurrentIndex(QModelIndex());
    m_tableView->clearSelection();
    // 予想応手が「なし」の手には、やねうら王が先読みに使う次の局面の定跡手を添える（表に灰色で出す）
    m_model->setMoves(m_currentSfen, moves, humanCanPlayNow(),
                      std::bind(&JosekiBookSession::leadingMove, m_session, std::placeholders::_1));
    if (!moves.isEmpty()) m_tableView->scrollToTop();
    updateStatusDisplay();
}

void JosekiWindow::clearTable()
{
    m_model->setMoves(QString(), {}, m_model->humanCanPlay());
    m_displayedSfen.clear();
    showBookPosition(QString(), QString());
}

void JosekiWindow::updateStatusDisplay()
{
    const QString &filePath = m_session->filePath();
    const bool modified = m_session->isModified();
    const bool readOnly = m_session->isReadOnly();
    const bool hasData = !m_session->isEmpty();
    m_addMoveButton->setEnabled(canEdit() && !m_currentSfen.isEmpty());
    m_expandButton->setEnabled(m_expandEnabled && !m_session->isBusy() && !m_model->moves().isEmpty());
    if (const QString tip = plainToolTip(filePath); m_filePathLabel->toolTip() != tip) m_filePathLabel->setToolTip(tip);
    m_noticeLabel->setVisible(modified);

    QString text;
    AppTheme::Role role = AppTheme::Role::None;
    if (modified) {
        text = tr("未保存");
        role = AppTheme::Role::WarningBoldText;
    } else if (readOnly) {
        text = tr("読取専用");
        role = AppTheme::Role::AccentBoldText;
    } else if (hasData) {
        text = tr("✓読込済");
        role = AppTheme::Role::SuccessBoldText;
    }
    m_fileStatusLabel->setText(text);
    // 同じ役割なら setRole は何もしない（1手ごとに不要な再ポリッシュを起こさない）
    AppTheme::setRole(m_fileStatusLabel, role);
    m_stopButton->setVisible(hasData || !isDisplayEnabled());

    const int moveCount = static_cast<int>(m_model->moves().size());
    const JosekiBookSession::Activity activity = m_session->activity();
    QStringList statusParts;
    // 読み書きの最中は終わるまで出し続ける（大きな定跡は読み込みに数秒かかる）
    if (activity == JosekiBookSession::Activity::Loading) statusParts << tr("読み込み中...");
    else if (activity == JosekiBookSession::Activity::Saving) statusParts << tr("保存中...");
    else if (activity == JosekiBookSession::Activity::Merging) statusParts << tr("定跡ファイルを足しています...");
    else if (activity == JosekiBookSession::Activity::Importing) statusParts << tr("棋譜から定跡手を集めています...");
    statusParts << (filePath.isEmpty() ? tr("ファイル: 未選択") : tr("ファイル: %1").arg(QFileInfo(filePath).fileName()));
    if (readOnly) statusParts << tr("読取専用（オンザフライ）");
    if (const std::optional<int> positions = m_session->knownPositionCount()) {
        statusParts << tr("局面数: %1").arg(QLocale().toString(*positions));
    }
    statusParts << (isDisplayEnabled() ? tr("定跡: %1件").arg(moveCount) : tr("【停止中】"));
    if (m_actions.recordBoardMoves->isChecked()) statusParts << tr("盤の手を登録中");
    m_statusLabel->setText(statusParts.join(QStringLiteral("  |  ")));

    QString guide;
    if (moveCount > 0)
        guide.clear();
    else if (activity == JosekiBookSession::Activity::Loading)
        guide = tr("定跡ファイルを読み込んでいます...");
    else if (!isDisplayEnabled())
        guide = tr("定跡表示を停止しています。「再開」で表示を再開します。");
    else if (m_currentSfen.isEmpty())
        guide = tr("将棋盤で局面を表示すると、その局面の定跡を確認できます。");
    else if (filePath.isEmpty() && !hasData)
        guide = tr("「開く」で定跡ファイルを読み込むと、表示中の局面の定跡手が表示されます。\n"
                   "「新規」で新しい定跡ファイルを作ることもできます。");
    else if (readOnly)
        guide = tr("この局面には定跡が登録されていません。\n"
                   "（読み取り専用モードのため編集できません）");
    else
        guide = tr("この局面には定跡が登録されていません。\n"
                   "「＋追加」で指し手を登録するか、「マージ」から棋譜を取り込めます。");
    m_tableView->setEmptyGuide(guide);
}

void JosekiWindow::updatePositionSummary()
{
    m_sfenLabel->setFullText(m_currentSfen);
    // 文字の幅までに抑え、コピーのボタンを SFEN のすぐ後ろに置く（余りは行の右の空きになる）
    m_sfenLabel->setMaximumWidth(m_sfenLabel->fontMetrics().horizontalAdvance(m_currentSfen) + 2);
    m_copySfenButton->setEnabled(!m_currentSfen.isEmpty());
    if (m_currentSfen.isEmpty()) {
        m_positionSummaryLabel->setText(tr("(未設定)"));
        return;
    }
    const PositionInfo info = describePosition(m_currentSfen);
    const QString turn = info.blackToMove ? tr("先手") : tr("後手");
    // 平手・駒落ちの開始局面は手合の名前、それ以外は手数で示す（任意の局面を「駒落ち」と呼ばない）
    QString positionDesc;
    if (info.handicap == &Handicaps::kHirate)
        positionDesc = tr("初期配置");
    else if (info.handicap)
        positionDesc = KifuPresentation::infoValue(GameInfoKeys::kHandicap, Handicaps::labelOf(*info.handicap));
    else
        positionDesc = tr("%1手目").arg(info.ply);
    m_positionSummaryLabel->setText(tr("%1 (%2番)").arg(positionDesc, turn));
    m_positionSummaryLabel->setToolTip(plainToolTip(m_currentSfen));
}

void JosekiWindow::showBookPosition(const QString &bookLine, const QString &registeredPlies)
{
    // 定跡の登録の SFEN は表示中の局面とほとんど同じなので、ツールチップで読めるようにする
    // （定跡ファイルの文字列なので、文字のまま出す）
    const QString positionLine = m_currentSfen.isEmpty() ? QString() : tr("局面SFEN: %1").arg(m_currentSfen);
    m_sfenLabel->setToolTip(plainToolTip(QStringList{positionLine, bookLine}));
    m_registeredPliesLabel->setText(registeredPlies);
    m_registeredPliesLabel->setVisible(!registeredPlies.isEmpty());
}

void JosekiWindow::showFilePath()
{
    const QString &filePath = m_session->filePath();
    if (!m_session->deferredLoadPath().isEmpty()) {
        m_filePathLabel->setText(m_session->deferredLoadPath() + tr(" (未読込)"));
        AppTheme::setRole(m_filePathLabel, AppTheme::Role::MutedText);
        return;
    }
    if (!m_fileChosen) {
        m_filePathLabel->setText(tr("未選択"));
        AppTheme::setRole(m_filePathLabel, AppTheme::Role::MutedText);
        return;
    }
    if (filePath.isEmpty()) {
        m_filePathLabel->setText(tr("新規ファイル（未保存）"));
        AppTheme::setRole(m_filePathLabel, AppTheme::Role::AccentText);
        return;
    }
    m_filePathLabel->setText(filePath);
    AppTheme::setRole(m_filePathLabel, AppTheme::Role::None);
}

// ============================================================
// 定跡の中身の変化
// ============================================================

void JosekiWindow::onContentChanged()
{
    // 表に出している局面を忘れ、裏に回っていたドックが前面に出たときにも作り直させる
    m_displayedSfen.clear();
    if (isVisible()) updateJosekiDisplay();
}
