/// @file kifufilecontroller.cpp
/// @brief 棋譜の文書とファイルをつなぐ部品の実装

#include "kifufilecontroller.h"
#include "dialogutils.h"
#include "notificationpresenter.h"

#include "kifufilefilter.h"
#include "appcapabilities.h"
#include "gamesettings.h"
#include "kifudocument.h"
#include "kifuexport.h"
#include "kifuloader.h"
#include "kifupastedialog.h"
#include "kifurecordsnapshot.h"
#include "kifusavedialogs.h"
#include "logcategories.h"
#include "operationpolicy.h"
#include "pendingdocumenteditors.h"
#include "privatefileio.h"
#include "sfencollectiondialog.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QProgressDialog>
#include <functional>

KifuFileController::KifuFileController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.document && m_deps.loader);
    connect(m_deps.loader, &KifuLoader::loadFinished, this, &KifuFileController::onAsyncLoadFinished);
}

bool KifuFileController::hasUnsavedChanges() const
{
    return m_deps.document->isModified()
        || (m_deps.pendingEditors && m_deps.pendingEditors->hasPendingEdits());
}

bool KifuFileController::canReplaceRecord() const
{
    // 「開く」を押せる状態と同じ OperationPolicy / AppCapabilities で判定する
    return OperationPolicy::resolveCapabilities(m_deps.operationPolicy, m_deps.activity).canReplaceRecord;
}

bool KifuFileController::refuseReplacingRecord()
{
    if (canReplaceRecord()) return false;
    // 開いたままの棋譜貼り付け・局面集ビューアから、対局などを始めた後に反映しようとしたとき
    emit statusMessage(tr("対局・検討・解析・局面編集の間は、棋譜を読み込めません"), 5000);
    return true;
}

bool KifuFileController::prepareToReplaceRecord()
{
    return !refuseReplacingRecord() && confirmDiscardUnsaved() && !refuseReplacingRecord();
}

bool KifuFileController::confirmDiscardUnsaved()
{
    if (!hasUnsavedChanges()) return true;
    // 「保存」で書くのは、確認を出したときの棋譜。入力中の編集は「保存」を選んでから確定する（やめたら入力中のまま残す）
    const SavingRecord asked = currentRecord();
    const bool confirmed = KifuSaveDialogs::confirmDiscardUnsaved(m_deps.parentWidget, true, [this, &asked]() {
        if (m_deps.document->generation() != asked.generation) return saveInPlace(asked);
        return saveInPlace(beginSaving());
    });
    if (m_deps.document->generation() == asked.generation) return confirmed;
    // 答えは前の棋譜についてのもの。続けると、確かめていない棋譜（始まったばかりの対局）を捨てる
    emit statusMessage(tr("確認している間に新しい棋譜に替わったため、操作を取りやめました"), 5000);
    return false;
}

QStringList KifuFileController::exportLines(KifuFormat format, KifuEncoding encoding) const
{
    if (m_deps.pendingEditors) m_deps.pendingEditors->commitAll();
    return KifuExport::lines(*m_deps.document, format, encoding);
}

// ============================================================
// 読み込み
// ============================================================

void KifuFileController::chooseAndLoadKifuFile()
{
    if (refuseReplacingRecord()) return;
    const QString filePath = QFileDialog::getOpenFileName(
        m_deps.parentWidget, tr("棋譜ファイルを開く"), GameSettings::lastKifuDirectory(), KifuFileFilter::forOpening());
    if (filePath.isEmpty() || !prepareToReplaceRecord()) return;

    // 選択したファイルのディレクトリを保存
    GameSettings::lastKifuDirectory.set(QFileInfo(filePath).absolutePath());
    startAsyncLoad(filePath, Source::File);
}

void KifuFileController::openKifuFromPath(const QString& filePath)
{
    if (filePath.isEmpty() || !prepareToReplaceRecord()) return;
    GameSettings::lastKifuDirectory.set(QFileInfo(filePath).absolutePath());
    startAsyncLoad(filePath, Source::File);
}

void KifuFileController::pasteKifuFromClipboard()
{
    // 既にダイアログが開いている場合はアクティブにする
    if (m_kifuPasteDialog) {
        m_kifuPasteDialog->raise();
        m_kifuPasteDialog->activateWindow();
        return;
    }
    m_kifuPasteDialog = new KifuPasteDialog(m_deps.parentWidget);
    m_kifuPasteDialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(m_kifuPasteDialog, &KifuPasteDialog::importRequested,
            this, &KifuFileController::onKifuPasteImportRequested);
    DialogUtils::showWindow(m_kifuPasteDialog);
}

void KifuFileController::onKifuPasteImportRequested(const QString& content)
{
    qCDebug(lcApp) << "onKifuPasteImportRequested: content length =" << content.size();
    if (!prepareToReplaceRecord()) return;
    startAsyncLoad(content, Source::Text);
}

void KifuFileController::openSfenCollection()
{
    // 既にダイアログが開いている場合はアクティブにする
    if (m_sfenCollectionDialog) {
        m_sfenCollectionDialog->raise();
        m_sfenCollectionDialog->activateWindow();
        return;
    }
    m_sfenCollectionDialog = new SfenCollectionDialog(m_deps.parentWidget);
    m_sfenCollectionDialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(m_sfenCollectionDialog, &SfenCollectionDialog::positionSelected,
            this, &KifuFileController::onSfenCollectionPositionSelected);
    DialogUtils::showWindow(m_sfenCollectionDialog);
}

void KifuFileController::onSfenCollectionPositionSelected(const QString& sfen)
{
    if (!prepareToReplaceRecord()) return;
    finishLoad(m_deps.loader->loadPositionFromSfen(sfen), Source::Collection, QString());
}

void KifuFileController::startAsyncLoad(const QString& input, Source source)
{
    KifuLoader* coordinator = m_deps.loader;
    if (m_loadProgress) m_loadProgress->deleteLater();
    m_pendingSource = source;
    m_pendingLoadPath = source == Source::File ? input : QString();
    // 入力を待つイベントループは通常どおり動かし、読み込み中の棋譜編集を防ぐ
    m_loadProgress = new QProgressDialog(tr("棋譜を読み込み中..."), tr("キャンセル"), 0, 0, m_deps.parentWidget);
    m_loadProgress->setWindowModality(Qt::WindowModal);
    m_loadProgress->setMinimumDuration(0);
    connect(m_loadProgress, &QProgressDialog::canceled, coordinator, &KifuLoader::cancelLoad);
    m_asyncLoadPending = true;
    m_loadProgress->show();
    if (source == Source::Text) coordinator->loadTextAsync(input);
    else coordinator->loadFileAsync(input);
}

void KifuFileController::onAsyncLoadFinished(bool success)
{
    // 自動化 API などほかから始めた読み込みの終わりは扱わない
    if (!m_asyncLoadPending) return;
    m_asyncLoadPending = false;
    if (m_loadProgress) {
        m_loadProgress->close();
        m_loadProgress->deleteLater();
        m_loadProgress = nullptr;
    }
    finishLoad(success, m_pendingSource, m_pendingLoadPath);
}

void KifuFileController::finishLoad(bool success, Source source, const QString& path)
{
    KifuDocument* document = m_deps.document;
    switch (source) {
    case Source::File:
        if (success) {
            document->markSaved(path);
            emit kifuFileUsed(path);
        }
        break;
    case Source::Text:
        if (!success) return;
        document->markUnsavedContent();
        if (m_kifuPasteDialog) m_kifuPasteDialog->accept();
        emit statusMessage(tr("棋譜を取り込みました"), 3000);
        break;
    case Source::Position:
        if (success) document->markUnsavedContent();
        break;
    case Source::Collection:
        // 局面そのものは局面集ファイルに残っているので変更なしとし、続けて別の局面を選んでも保存の確認を出さない
        // （反映後に指し手を進めた場合は通常どおり確認する）。上書き保存先は持たない
        emit statusMessage(success ? tr("局面を反映しました") : tr("局面の反映に失敗しました"), 3000);
        break;
    }
}

bool KifuFileController::loadKifuFile(const QString& filePath)
{
    // 拡張子が .json などでも、内容から形式を判定して読み込む
    const bool loaded = m_deps.loader->loadFile(filePath);
    finishLoad(loaded, Source::File, filePath);
    return loaded;
}

bool KifuFileController::loadKifuText(const QString& content)
{
    const bool loaded = m_deps.loader->loadText(content);
    finishLoad(loaded, Source::Text, QString());
    return loaded;
}

bool KifuFileController::applySfenPosition(const QString& sfen)
{
    const bool loaded = m_deps.loader->loadPositionFromSfen(sfen);
    finishLoad(loaded, Source::Position, QString());
    return loaded;
}

// ============================================================
// 保存
// ============================================================

void KifuFileController::markSaved(const QString& filePath, const QString& message)
{
    if (m_deps.pendingEditors) m_deps.pendingEditors->commitAll();
    m_deps.document->markSaved(filePath);
    emit statusMessage(message, 5000);
    if (!filePath.isEmpty()) emit kifuSaved(filePath);
}

void KifuFileController::finishSaving(const SavingRecord& saving, const QString& filePath, const QString& message)
{
    if (m_deps.document->generation() == saving.generation) {
        markSaved(filePath, message);
    } else {
        emit statusMessage(tr("新しい棋譜に替わる前の棋譜を保存しました: %1").arg(filePath), 5000);
        emit kifuSaved(filePath);
    }
    emit kifuFileUsed(filePath);
}

void KifuFileController::announceSavedElsewhere(const QString& filePath)
{
    emit kifuSaved(filePath);
    emit kifuFileUsed(filePath);
}

QString KifuFileController::defaultFileName(const QString& extension) const
{
    // 対局情報の対局者名から作る（読み込んだ・貼り付けた棋譜も同じ。対局した棋譜は対局情報に対局者が入っている）
    const KifuDocument* document = m_deps.document;
    return KifuSaveFile::makeDefaultSaveFileName(document->headerPlayerName(Turn::Black),
                                                 document->headerPlayerName(Turn::White),
                                                 QDateTime::currentDateTime(), extension);
}

KifuFileController::SavingRecord KifuFileController::beginSaving() const
{
    // 入力中のコメントも書き、選んだ形式で失うものに数える
    if (m_deps.pendingEditors) m_deps.pendingEditors->commitAll();
    return currentRecord();
}

KifuFileController::SavingRecord KifuFileController::currentRecord() const
{
    const KifuDocument& document = *m_deps.document;
    return {std::make_unique<KifuRecordSnapshot>(document), document.generation(), document.filePath(),
            defaultFileName(QStringLiteral("kifu")), hasUnsavedChanges()};
}

void KifuFileController::saveKifuToFile()
{
    (void)saveWithDialog(beginSaving());
}

void KifuFileController::overwriteKifuFile()
{
    (void)saveInPlace(beginSaving());
}

bool KifuFileController::saveWithDialog(const SavingRecord& saving)
{
    QString error;
    const QString path = KifuSaveDialogs::saveViaDialog(
        m_deps.parentWidget,
        std::bind(&KifuRecordSnapshot::lines, saving.record.get(), std::placeholders::_1, std::placeholders::_2),
        saving.defaultFileName, std::bind(&KifuRecordSnapshot::lossIn, saving.record.get(), std::placeholders::_1),
        &error);
    if (!error.isEmpty()) NotificationPresenter::warning(m_deps.parentWidget, tr("KIF Save Error"), error);
    if (path.isEmpty()) return false;
    finishSaving(saving, path, tr("棋譜を保存しました: %1").arg(path));
    return true;
}

bool KifuFileController::saveInPlace(const SavingRecord& saving)
{
    if (saving.filePath.isEmpty()) return saveWithDialog(saving);
    QString error;
    if (writeToPath(saving, saving.filePath, m_deps.parentWidget, &error)) return true;
    // 確認ダイアログでキャンセルした場合は error が空
    if (!error.isEmpty()) NotificationPresenter::warning(m_deps.parentWidget, tr("KIF Save Error"), error);
    return false;
}

bool KifuFileController::saveKifuToPath(const QString& filePath, QString* errorText)
{
    return writeToPath(beginSaving(), filePath, nullptr, errorText);
}

bool KifuFileController::exportKifuToPath(const QString& filePath, QString* errorText)
{
    if (errorText) errorText->clear();
    if (filePath.isEmpty()) return false;
    return KifuSaveDialogs::overwriteExisting(
        nullptr, filePath,
        std::bind(&KifuFileController::exportLines, this, std::placeholders::_1, std::placeholders::_2), errorText);
}

bool KifuFileController::writeToPath(const SavingRecord& saving, const QString& filePath, QWidget* dialogParent,
                                     QString* errorText)
{
    if (errorText) errorText->clear();
    if (filePath.isEmpty()) return false;
    // 利用者の保存は「名前を付けて保存」と同じく、形式に書けないものがあれば確かめる
    // （書けないものが消えたまま未保存の印まで消えないように。自動化 API は確認を出さない）。
    // 変更が無ければ失うものは増えないので、形式を選んで保存した後の上書き保存では聞かない
    if (dialogParent && saving.modified) {
        const KifuFormat format = KifuSaveFile::saveFormatForPath(filePath);
        const KifuExport::Loss loss = saving.record->lossIn(format);
        if (!loss.isEmpty() && !KifuSaveDialogs::confirmLossySave(dialogParent, format, loss)) return false;
    }
    // 名前を付けて保存と同じ基準（拡張子）で保存形式と文字コードを決める。
    // KIF 固定で書くと .csa などに保存したファイルが KIF 内容で上書きされてしまう
    const bool ok = KifuSaveDialogs::overwriteExisting(
        dialogParent, filePath,
        std::bind(&KifuRecordSnapshot::lines, saving.record.get(), std::placeholders::_1, std::placeholders::_2), errorText);
    if (!ok) return false;
    finishSaving(saving, filePath, tr("棋譜を上書き保存しました: %1").arg(filePath));
    return true;
}

void KifuFileController::autoSaveKifu(const QString& saveDir, const QString& extension)
{
    qCDebug(lcApp) << "autoSaveKifu: dir=" << saveDir << "extension=" << extension;
    if (!PrivateFileIO::ensureSafeDirectory(saveDir)) {
        emit statusMessage(tr("棋譜の自動保存先を作成できません: %1").arg(saveDir), 5000);
        return;
    }
    // 名前は対局者と日時から作る。同じ秒に終わった対局があっても上書きしない
    const QDir dir(saveDir);
    const QString fileName = defaultFileName(extension);
    const QString initialPath = dir.filePath(fileName);
    const KifuFormat format = KifuSaveFile::saveFormatForPath(initialPath);
    const KifuEncoding encoding = KifuSaveFile::encodingForPath(initialPath);
    const QStringList lines = exportLines(format, encoding);
    if (lines.isEmpty()) {
        emit statusMessage(tr("棋譜データが空のため自動保存をスキップしました"), 3000);
        return;
    }

    constexpr int kMaxAutoSaveSerial = 10000;
    const std::optional<PrivateFileIO::ReservedRegularFile> reserved =
        PrivateFileIO::reserveUniqueRegularFile(initialPath, kMaxAutoSaveSerial);
    if (!reserved) {
        emit statusMessage(tr("棋譜の自動保存先を作成できません: %1").arg(saveDir), 5000);
        return;
    }

    QString errorText;
    if (KifuSaveFile::writeLines(reserved->path, lines, format, encoding, &errorText, /*ownerOnly=*/true)) {
        markSaved(reserved->path, tr("棋譜を自動保存しました: %1").arg(reserved->path));
        return;
    }
    if (reserved->placeholderCreated) {
        QFile::remove(reserved->path);
    }
    qCWarning(lcKifu).noquote() << "autoSaveKifu failed:" << errorText;
    NotificationPresenter::critical(m_deps.parentWidget, tr("棋譜の自動保存"),
                                    tr("棋譜の自動保存に失敗しました: %1").arg(errorText));
}
