/// @file josekibookcontroller.cpp
/// @brief 定跡ウィンドウからの定跡の操作（ファイル・編集・マージ・ドロップ）の統合実装

#include "josekibookcontroller.h"

#include "dialogutils.h"
#include "gamesettings.h"
#include "josekibookmergedialog.h"
#include "josekibooksession.h"
#include "josekiimportdialog.h"
#include "josekimergedialog.h"
#include "josekimovedialog.h"
#include "josekitablemodel.h"
#include "kifufilefilter.h"
#include "kifuloadparser.h"
#include "kifunavigationstate.h"
#include "notificationpresenter.h"
#include "unsavedchangesprompt.h"

#include <QCoreApplication>
#include <QDir>
#include <QDockWidget>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>

namespace {

/// 既存 4 言語翻訳カタログ（.ts）のコンテキスト名を維持する翻訳ヘルパ
QString trFile(const char *source)
{
    return QCoreApplication::translate("JosekiFileController", source);
}

QString trEdit(const char *source)
{
    return QCoreApplication::translate("JosekiEditController", source);
}

QString trMerge(const char *source)
{
    return QCoreApplication::translate("JosekiMergeController", source);
}

} // namespace

JosekiBookController::JosekiBookController(const Deps &deps, QObject *parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.session && m_deps.window && m_deps.navState);
    JosekiWindow *window = m_deps.window;
    JosekiBookSession *session = m_deps.session;

    connect(window, &JosekiWindow::newBookRequested, this, &JosekiBookController::newBook);
    connect(window, &JosekiWindow::openBookRequested, this, &JosekiBookController::open);
    connect(window, &JosekiWindow::saveBookRequested, this, &JosekiBookController::save);
    connect(window, &JosekiWindow::saveBookAsRequested, this, &JosekiBookController::saveAs);
    connect(window, &JosekiWindow::recentFileRequested, this, &JosekiBookController::openRecent);
    connect(window, &JosekiWindow::clearRecentFilesRequested, this, &JosekiBookController::clearRecentFiles);

    connect(window, &JosekiWindow::addMoveRequested, this, &JosekiBookController::addMove);
    connect(window, &JosekiWindow::editMoveRequested, this, &JosekiBookController::editMove);
    connect(window, &JosekiWindow::deleteMoveRequested, this, &JosekiBookController::deleteMove);

    connect(window, &JosekiWindow::mergeRequested, this, &JosekiBookController::onMergeRequested);
    // ドロップの処理の中ではダイアログを開かない（ドラッグ元のアプリを待たせない）
    connect(window, &JosekiWindow::pathsDropped, this, &JosekiBookController::openDroppedPaths, Qt::QueuedConnection);

    connect(session, &JosekiBookSession::loadFailed, this, &JosekiBookController::onLoadFailed);
    connect(session, &JosekiBookSession::saveFailed, this, &JosekiBookController::onSaveFailed);
    connect(session, &JosekiBookSession::busyChanged, this, &JosekiBookController::onBusyChanged);
    connect(session, &JosekiBookSession::bookMerged, this, &JosekiBookController::onBookMerged);
    connect(session, &JosekiBookSession::bookMergeFailed, this, &JosekiBookController::onBookMergeFailed);
    connect(session, &JosekiBookSession::modifiedChanged, this, &JosekiBookController::onModifiedChanged);
}

JosekiBookController::~JosekiBookController() = default;

bool JosekiBookController::isBusy() const
{
    return m_deps.session->isBusy();
}

bool JosekiBookController::canEdit() const
{
    return m_deps.session->canEdit();
}

// ============================================================
// ファイル操作
// ============================================================

void JosekiBookController::open()
{
    if (isBusy() || !confirmClose()) return;
    const QString current = m_deps.session->filePath();
    const QString startDir = current.isEmpty() ? QString() : QFileInfo(current).absolutePath();
    const QString filePath =
        QFileDialog::getOpenFileName(m_deps.window, trFile(QT_TRANSLATE_NOOP("JosekiFileController", "定跡ファイルを開く")), startDir, JosekiBookFile::fileFilter());
    if (!filePath.isEmpty()) openFile(filePath);
}

void JosekiBookController::newBook()
{
    if (!confirmClose()) return;
    m_deps.session->newBook();
}

void JosekiBookController::save()
{
    if (isBusy() || m_deps.session->isReadOnly()) return;
    const QString filePath = m_deps.session->filePath();
    if (filePath.isEmpty()) {
        saveAs();
        return;
    }
    if (confirmFormatLossSave(filePath)) saveTo(filePath);
}

void JosekiBookController::saveAs()
{
    if (isBusy() || m_deps.session->isReadOnly()) return;
    const QString filePath = selectSaveFilePath();
    if (!filePath.isEmpty() && confirmFormatLossSave(filePath)) saveTo(filePath);
}

void JosekiBookController::openRecent(const QString &filePath)
{
    if (isBusy()) return;
    if (filePath.isEmpty() || !confirmClose()) return;
    if (!QFileInfo::exists(filePath)) {
        NotificationPresenter::warning(m_deps.window, trFile(QT_TRANSLATE_NOOP("JosekiFileController", "エラー")), trFile(QT_TRANSLATE_NOOP("JosekiFileController", "ファイルが見つかりません: %1")).arg(filePath));
        m_deps.session->removeRecentFile(filePath);
        return;
    }
    openFile(filePath);
}

void JosekiBookController::clearRecentFiles()
{
    if (isBusy()) return;
    // 最近使ったファイルだけを消す。編集中のデータ（未保存の変更を含む）は残す
    m_deps.session->clearRecentFiles();
    m_deps.window->showTransientStatus(trFile(QT_TRANSLATE_NOOP("JosekiFileController", "最近使ったファイル履歴をクリアしました")));
}

void JosekiBookController::revertChanges()
{
    if (isBusy() || !m_deps.session->isModified()) return;
    const QString filePath = m_deps.session->filePath();
    if (filePath.isEmpty()) {
        m_deps.session->newBook();
    } else {
        openFile(filePath);
    }
}

void JosekiBookController::openFile(const QString &filePath)
{
    if (isBusy()) return;
    m_deps.session->startLoad(filePath);
}

bool JosekiBookController::confirmFormatLossSave(const QString &filePath)
{
    if (JosekiBookFile::isYbbSuffix(filePath)) {
        const JosekiBook::YbbLossSummary loss = m_deps.session->ybbLossSummary();
        if (!loss.any()) return true;

        QStringList lostItems;
        if (loss.hasNextMove) lostItems << trFile(QT_TRANSLATE_NOOP("JosekiFileController", "予想応手"));
        if (loss.hasFrequency) lostItems << trFile(QT_TRANSLATE_NOOP("JosekiFileController", "出現頻度"));
        if (loss.hasComment) lostItems << trFile(QT_TRANSLATE_NOOP("JosekiFileController", "コメント"));
        if (loss.hasMultiplePlies) {
            lostItems << trFile(QT_TRANSLATE_NOOP("JosekiFileController", "手数違いの登録（1つにまとめられます）"));
        }

        const QString message = trFile(QT_TRANSLATE_NOOP(
            "JosekiFileController",
            ".ybb 形式では次の情報は保存されません:\n・%1\n\n"
            "このまま保存しますか？（これらの情報を残すには .db 形式で別名保存してください）"))
                                    .arg(lostItems.join(QStringLiteral("\n・")));
        return DialogUtils::confirmAction(m_deps.window,
                                          trFile(QT_TRANSLATE_NOOP("JosekiFileController", "バイナリ定跡形式で保存")),
                                          message, trFile(QT_TRANSLATE_NOOP("JosekiFileController", "保存する")),
                                          QMessageBox::Warning);
    }

    if (JosekiBookFile::isSbkSuffix(filePath)) {
        const JosekiBook::SbkLossSummary loss = m_deps.session->sbkLossSummary();
        if (!loss.any()) return true;

        QStringList lostItems;
        if (loss.hasNextMove) lostItems << trFile(QT_TRANSLATE_NOOP("JosekiFileController", "予想応手"));
        if (loss.hasValue) lostItems << trFile(QT_TRANSLATE_NOOP("JosekiFileController", "評価値"));
        if (loss.hasDepth) lostItems << trFile(QT_TRANSLATE_NOOP("JosekiFileController", "探索深さ"));
        if (loss.hasComment) lostItems << trFile(QT_TRANSLATE_NOOP("JosekiFileController", "コメント"));
        if (loss.hasMultiplePlies) {
            lostItems << trFile(QT_TRANSLATE_NOOP("JosekiFileController", "手数違いの登録（1つにまとめられます）"));
        }

        const QString message = trFile(QT_TRANSLATE_NOOP(
            "JosekiFileController",
            ".sbk 形式では次の情報は保存されません:\n・%1\n\n"
            "このまま保存しますか？（これらの情報を残すには .db 形式で別名保存してください）"))
                                    .arg(lostItems.join(QStringLiteral("\n・")));
        return DialogUtils::confirmAction(m_deps.window,
                                          trFile(QT_TRANSLATE_NOOP("JosekiFileController", "ShogiGUI定跡形式で保存")),
                                          message, trFile(QT_TRANSLATE_NOOP("JosekiFileController", "保存する")),
                                          QMessageBox::Warning);
    }

    return true;
}

void JosekiBookController::saveTo(const QString &filePath)
{
    if (isBusy() || m_deps.session->isReadOnly()) return;
    m_deps.session->startSave(filePath);
}

bool JosekiBookController::saveNow(const QString &filePath)
{
    QString errorMessage;
    if (m_deps.session->save(filePath, &errorMessage)) return true;
    NotificationPresenter::warning(m_deps.window, trFile(QT_TRANSLATE_NOOP("JosekiFileController", "エラー")), errorMessage);
    return false;
}

void JosekiBookController::onLoadFailed(const QString &errorMessage)
{
    if (!errorMessage.isEmpty()) NotificationPresenter::warning(m_deps.window, trFile(QT_TRANSLATE_NOOP("JosekiFileController", "エラー")), errorMessage);
}

void JosekiBookController::onSaveFailed(const QString &errorMessage)
{
    NotificationPresenter::warning(m_deps.window, trFile(QT_TRANSLATE_NOOP("JosekiFileController", "エラー")), errorMessage);
}

void JosekiBookController::onBusyChanged(bool busy)
{
    // 読み書きはワーカースレッドで行い、ほかの操作はできるので、待ちのカーソルは定跡ウィンドウの中だけに出す
    if (busy) m_deps.window->setCursor(Qt::BusyCursor);
    else m_deps.window->unsetCursor();
}

bool JosekiBookController::confirmClose()
{
    if (isBusy()) {
        NotificationPresenter::information(m_deps.window, trFile(QT_TRANSLATE_NOOP("JosekiFileController", "処理中")),
                                           trFile(QT_TRANSLATE_NOOP("JosekiFileController", "ファイルの読み込み/保存が完了するまでお待ちください。")));
        return false;
    }
    if (!m_deps.session->isModified()) return true;
    // 棋譜の未保存の確認と同じ見た目にし、どの定跡かを添える
    const QString current = m_deps.session->filePath();
    const QString detail = current.isEmpty() ? trFile(QT_TRANSLATE_NOOP("JosekiFileController", "新しい定跡（まだファイルに保存していません）"))
                                             : trFile(QT_TRANSLATE_NOOP("JosekiFileController", "定跡ファイル: %1")).arg(QFileInfo(current).fileName());
    switch (UnsavedChangesPrompt::ask(m_deps.window, trFile(QT_TRANSLATE_NOOP("JosekiFileController", "未保存の定跡")),
                                      trFile(QT_TRANSLATE_NOOP("JosekiFileController", "定跡に未保存の変更があります。保存しますか？")), detail)) {
    case UnsavedChangesPrompt::Choice::Save: {
        const QString filePath = current.isEmpty() ? selectSaveFilePath() : current;
        // 確認の応答の流れの中なので、保存が終わるまで待つ
        return !filePath.isEmpty() && confirmFormatLossSave(filePath) && saveNow(filePath);
    }
    case UnsavedChangesPrompt::Choice::Discard:
        return true;
    case UnsavedChangesPrompt::Choice::Cancel:
        break;
    }
    return false;
}

QString JosekiBookController::selectSaveFilePath()
{
    const QString current = m_deps.session->filePath();
    const QString startDir = current.isEmpty() ? QString() : QFileInfo(current).absolutePath();
    QString selectedFilter = JosekiBookFile::saveFilterFor(current);
    const QString selected = QFileDialog::getSaveFileName(
        m_deps.window, trFile(QT_TRANSLATE_NOOP("JosekiFileController", "定跡ファイルを保存")), startDir,
        JosekiBookFile::saveFileFilter(), &selectedFilter);
    return JosekiBookFile::pathForSaving(selected, selectedFilter);
}

// ============================================================
// 定跡手編集
// ============================================================

bool JosekiBookController::addMove(const QString &targetSfen)
{
    const QString sfen = targetSfen;
    if (!canEdit()) return false;
    if (sfen.isEmpty()) {
        NotificationPresenter::warning(m_deps.window, trEdit(QT_TRANSLATE_NOOP("JosekiEditController", "定跡手追加")),
            trEdit(QT_TRANSLATE_NOOP("JosekiEditController", "局面が設定されていません。\n将棋盤で局面を表示してから定跡手を追加してください。")));
        return false;
    }

    JosekiMoveDialog dialog(m_deps.window, false);
    dialog.setCurrentSfen(sfen);
    if (dialog.exec() != QDialog::Accepted || !canEdit()) return false;

    const JosekiMove newMove = dialog.entry();
    if (m_deps.session->hasMove(sfen, newMove.move)
        && !DialogUtils::confirmAction(m_deps.window, trEdit(QT_TRANSLATE_NOOP("JosekiEditController", "確認")),
                trEdit(QT_TRANSLATE_NOOP("JosekiEditController", "指し手「%1」は既に登録されています。\n上書きしますか？"))
                    .arg(JosekiTableModel::moveText(newMove.move, sfen)),
                trEdit(QT_TRANSLATE_NOOP("JosekiEditController", "上書きする")))) {
        return false;
    }
    m_deps.session->addMove(sfen, newMove);
    return true;
}

bool JosekiBookController::editMove(const QString &targetSfen, const JosekiMove &target)
{
    const QString sfen = targetSfen;
    const JosekiMove current = target;
    if (!canEdit()) return false;
    JosekiMoveDialog dialog(m_deps.window, true);
    dialog.setCurrentSfen(sfen);
    dialog.setEntry(current);
    dialog.setEditMoveDisplay(JosekiTableModel::moveText(current.move, sfen));
    if (dialog.exec() != QDialog::Accepted || !canEdit()) return false;
    return m_deps.session->updateMove(sfen, dialog.entry());
}

bool JosekiBookController::deleteMove(const QString &targetSfen, const QString &targetMove)
{
    const QString sfen = targetSfen;
    const QString usiMove = targetMove;
    if (!canEdit()) return false;
    if (!DialogUtils::confirmAction(m_deps.window, trEdit(QT_TRANSLATE_NOOP("JosekiEditController", "削除確認")),
                                    trEdit(QT_TRANSLATE_NOOP("JosekiEditController", "定跡手「%1」を削除しますか？"))
                                        .arg(JosekiTableModel::moveText(usiMove, sfen)),
                                    trEdit(QT_TRANSLATE_NOOP("JosekiEditController", "削除する")))
        || !canEdit()) {
        return false;
    }
    return m_deps.session->removeMove(sfen, usiMove);
}

// ============================================================
// マージ・ドロップ・ドック
// ============================================================

void JosekiBookController::onMergeRequested(JosekiWindow::MergeSource source)
{
    using Source = JosekiWindow::MergeSource;
    switch (source) {
    case Source::CurrentKifu:
        openForLine(m_deps.navState->currentRecordLine());
        break;
    case Source::KifuFile: mergeFromKifuFile(); break;
    case Source::KifuFiles: importPaths({}); break;
    case Source::BookFile: mergeFromBookFile(); break;
    }
}

void JosekiBookController::openForLine(const RecordLine &line)
{
    if (!canEdit()) return;
    openMergeDialog(line, QString());
}

void JosekiBookController::mergeFromKifuFile()
{
    if (!canEdit()) return;
    const QString kifuFilePath = QFileDialog::getOpenFileName(
        m_deps.window, trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "棋譜ファイルを選択")), GameSettings::lastKifuDirectory(), KifuFileFilter::forOpening());
    if (kifuFilePath.isEmpty()) return;
    GameSettings::lastKifuDirectory.set(QFileInfo(kifuFilePath).absolutePath());

    const KifuLoadResult loaded = KifuLoadParser::parseFile(kifuFilePath);
    if (!loaded.success) {
        NotificationPresenter::warning(m_deps.window, trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "エラー")),
                                       trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "棋譜ファイルの読み込みに失敗しました。\n%1")).arg(loaded.error));
        return;
    }
    if (!canEdit()) return;
    openMergeDialog(loaded.record.mainline,
                    trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "棋譜から定跡にマージ - %1")).arg(QFileInfo(kifuFilePath).fileName()));
}

void JosekiBookController::importPaths(const QStringList &paths)
{
    if (!canEdit()) return;
    JosekiImportDialog dialog(m_deps.session, paths, m_deps.window);
    dialog.exec();
}

void JosekiBookController::mergeFromBookFile()
{
    if (!canEdit()) return;
    const QString current = m_deps.session->filePath();
    JosekiBookMergeDialog dialog(current.isEmpty() ? QDir::homePath() : QFileInfo(current).absolutePath(),
                                 m_deps.window);
    if (dialog.exec() != QDialog::Accepted || !canEdit()) return;
    const QString filePath = dialog.filePath();
    if (!current.isEmpty() && QFileInfo(filePath) == QFileInfo(current)) {
        NotificationPresenter::information(m_deps.window, trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "情報")),
                                           trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "開いている定跡ファイルと同じファイルは足せません。")));
        return;
    }
    m_deps.session->startMergeBook(filePath, dialog.options());
}

void JosekiBookController::onBookMerged(const QString &filePath, const JosekiBook::MergeStats &stats)
{
    NotificationPresenter::information(
        m_deps.window, trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "定跡ファイルを足す")),
        trMerge(QT_TRANSLATE_NOOP("JosekiMergeController",
                                  "「%1」から、局面を %2 つと定跡手を %3 手足し、同じ指し手 %4 手を合わせました。\n"
                                  "定跡ウィンドウで保存してください。"))
            .arg(QFileInfo(filePath).fileName())
            .arg(stats.addedPositions)
            .arg(stats.addedMoves)
            .arg(stats.updatedMoves));
}

void JosekiBookController::onBookMergeFailed(const QString &errorMessage)
{
    NotificationPresenter::warning(m_deps.window, trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "エラー")),
                                   trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "定跡ファイルを足せませんでした。\n%1")).arg(errorMessage));
}

void JosekiBookController::openMergeDialog(const RecordLine &line, const QString &title)
{
    if (line.moveCount() == 0) {
        NotificationPresenter::information(m_deps.window, trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "情報")), trMerge(QT_TRANSLATE_NOOP("JosekiMergeController", "棋譜に指し手がありません。")));
        return;
    }
    auto *dialog = new JosekiMergeDialog(m_deps.session, line, m_deps.window);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    if (!title.isEmpty()) dialog->setWindowTitle(title);
    DialogUtils::showWindow(dialog);
}

void JosekiBookController::openDroppedPaths(const QStringList &paths)
{
    if (paths.isEmpty()) return;
    if (paths.size() == 1 && JosekiBookFile::hasBookSuffix(paths.constFirst())) {
        openRecent(paths.constFirst());
        return;
    }
    importPaths(paths);
}

void JosekiBookController::attachDock(QDockWidget *dock)
{
    m_dock = dock;
    if (!dock) return;
    m_dockTitle = dock->windowTitle();
    dock->installEventFilter(this);
    onModifiedChanged(m_deps.session->isModified());
}

bool JosekiBookController::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_dock && event->type() == QEvent::Close) {
        if (!confirmClose()) {
            event->ignore();
            return true;
        }
        // 閉じても定跡は盤の矢印と対局で使い続けるので、「破棄」を選んだ変更は保存した内容に戻す
        revertChanges();
    }
    return QObject::eventFilter(watched, event);
}

void JosekiBookController::onModifiedChanged(bool modified)
{
    if (m_dock) m_dock->setWindowTitle(modified ? m_dockTitle + QStringLiteral(" *") : m_dockTitle);
}
