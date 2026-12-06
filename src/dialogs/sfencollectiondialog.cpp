/// @file sfencollectiondialog.cpp
/// @brief SFEN局面集ビューアダイアログクラスの実装

#include "sfencollectiondialog.h"
#include "automationmeta.h"
#include "dialogutils.h"
#include "apptheme.h"
#include "plaintooltip.h"
#include "boardviewerwidget.h"
#include "shogiboard.h"
#include "shogiview.h"
#include "gamesettings.h"
#include "appsettings.h"
#include "dialogfontscale.h"
#include "sfenutils.h"
#include "recentfilesmenu.h"

#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
constexpr QSize kMinimumSize{400, 500};
} // namespace

SfenCollectionDialog::SfenCollectionDialog(QWidget* parent)
    : AppDialog(parent)
{
    setWindowTitle(tr("局面集ビューア"));
    setMinimumSize(kMinimumSize);

    m_loadRunner.connectFinished(this, &SfenCollectionDialog::onAsyncFileLoaded);

    buildUi();
    // ウィンドウは開くたびに盤（保存したマスの大きさ）に合わせるので、ウィンドウの大きさは保存しない
    setupFontScale(AppSettings::sfenCollectionDialogFontSize);

    // 最近使ったファイルリストを読み込み
    m_recentFiles.setFiles(GameSettings::sfenCollectionRecentFiles());
    m_recentFilesMenu->setFiles(m_recentFiles.files());

    // 前回保存された将棋盤マスサイズを復元（範囲は宣言が収める）
    m_viewer->view()->setSquareSize(GameSettings::sfenCollectionSquareSize());

    // 初期盤面（平手初期局面）を表示する。局面集はまだ無い
    m_viewer->board()->setSfen(SfenUtils::hirateSfen());
    // 盤の大きさを確定する。ウィンドウは、表示するときにビューアが盤に合わせる
    m_viewer->fitToBoard();
}

SfenCollectionDialog::~SfenCollectionDialog()
{
    m_loadRunner.cancel();
}

void SfenCollectionDialog::buildUi()
{
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(8, 8, 8, 8);
    mainLayout->setSpacing(8);

    // ファイルを開くボタン + ファイル名ラベル
    auto* fileLayout = new QHBoxLayout();
    fileLayout->setSpacing(8);

    m_btnOpenFile = new QPushButton(tr("ファイルを開く"), this);
    m_btnOpenFile->setToolTip(tr("SFEN局面集ファイルを開く"));
    AppTheme::setRole(m_btnOpenFile, AppTheme::Role::SecondaryAction);
    connect(m_btnOpenFile, &QPushButton::clicked,
            this, &SfenCollectionDialog::onOpenFileClicked);
    fileLayout->addWidget(m_btnOpenFile);

    m_btnRecentFiles = new QPushButton(tr("履歴"), this);
    m_btnRecentFiles->setToolTip(tr("最近使ったファイルを開く"));
    AppTheme::setRole(m_btnRecentFiles, AppTheme::Role::SecondaryAction);
    auto* recentMenu = new QMenu(this);
    recentMenu->setObjectName(QStringLiteral("sfenCollectionRecentMenu"));
    AutomationMeta::exposeMenu(recentMenu);
    m_btnRecentFiles->setMenu(recentMenu);
    m_recentFilesMenu = new RecentFilesMenu(recentMenu);
    connect(m_recentFilesMenu, &RecentFilesMenu::fileTriggered, this, &SfenCollectionDialog::onRecentFileTriggered);
    connect(m_recentFilesMenu, &RecentFilesMenu::clearTriggered,
            this, &SfenCollectionDialog::onClearRecentFilesTriggered);
    fileLayout->addWidget(m_btnRecentFiles);

    m_fileLabel = new QLabel(tr("「ファイルを開く」から局面集を選んでください。"), this);
    m_fileLabel->setObjectName(QStringLiteral("collectionFileLabel"));
    m_fileLabel->setWordWrap(true);
    m_fileLabel->setTextFormat(Qt::PlainText);
    m_fileLabel->setStyleSheet(QStringLiteral(
        "QLabel { color: #555; padding: 4px; }"));
    fileLayout->addWidget(m_fileLabel, 1);

    mainLayout->addLayout(fileLayout);

    // 盤・拡大縮小・回転・局面送り
    m_viewer = new BoardViewerWidget(BoardViewerWidget::ZoomToolbar | BoardViewerWidget::Navigation
                                         | BoardViewerWidget::ScrollArea | BoardViewerWidget::FitWindowOnZoom,
                                     BoardViewerWidget::ButtonLabels::Words, nullptr, this);
    m_viewer->setPositionText(tr("局面集が読み込まれていません"));
    connect(m_viewer, &BoardViewerWidget::currentIndexChanged,
            this, &SfenCollectionDialog::onCurrentIndexChanged);
    mainLayout->addWidget(m_viewer, 1);

    // 選択・閉じるボタン
    auto* actionLayout = new QHBoxLayout();
    actionLayout->setSpacing(8);
    actionLayout->addStretch();

    m_btnSelect = new QPushButton(tr("選択"), this);
    m_btnSelect->setMinimumWidth(100);
    m_btnSelect->setToolTip(tr("現在の局面をメインGUIに反映する"));
    AppTheme::setRole(m_btnSelect, AppTheme::Role::PrimaryAction);
    m_btnSelect->setEnabled(false);
    connect(m_btnSelect, &QPushButton::clicked,
            this, &SfenCollectionDialog::onSelectClicked);
    actionLayout->addWidget(m_btnSelect);

    auto* closeBtn = new QPushButton(tr("閉じる"), this);
    closeBtn->setMinimumWidth(100);
    AppTheme::setRole(closeBtn, AppTheme::Role::SecondaryAction);
    connect(closeBtn, &QPushButton::clicked,
            this, &QDialog::close);
    actionLayout->addWidget(closeBtn);

    mainLayout->addLayout(actionLayout);
}

void SfenCollectionDialog::onCurrentIndexChanged(int index)
{
    m_viewer->setPositionText(tr("局面: %1 / %2").arg(index + 1).arg(m_viewer->count()));
}

void SfenCollectionDialog::onSelectClicked()
{
    const QString sfen = m_viewer->currentSfen();
    if (!sfen.isEmpty()) emit positionSelected(sfen);
}

void SfenCollectionDialog::done(int result)
{
    m_loadRunner.cancel();
    // 閉じるボタン・Esc・ウィンドウの×のどれでも通る
    GameSettings::sfenCollectionRecentFiles.set(m_recentFiles.files());
    GameSettings::sfenCollectionSquareSize.set(m_viewer->view()->squareSize());
    QDialog::done(result);
}

// ============================================================
// SFEN局面集ビューアのファイル読み込み・行の解析・最近使ったファイル
// ============================================================

void SfenCollectionDialog::onOpenFileClicked()
{
    QString lastDir = GameSettings::sfenCollectionLastDirectory();
    QString filePath = QFileDialog::getOpenFileName(
        this,
        tr("SFEN局面集ファイルを開く"),
        lastDir,
        PositionCollectionFile::fileFilter());

    if (!filePath.isEmpty()) {
        loadFromFileAsync(filePath);
    }
}

SfenCollectionDialog::LoadedFile SfenCollectionDialog::readAndParseFile(const QString& filePath,
                                                                        const CancelFlag& cancel)
{
    LoadedFile result;
    result.filePath = filePath;
    if (isCanceled(cancel)) return result;
    result.file = PositionCollectionFile::readFile(filePath);
    if (result.file.ok && !isCanceled(cancel)) {
        result.sfens = parseSfenLines(result.file.text, &result.skippedLines);
    }
    return result;
}

void SfenCollectionDialog::loadFromFileAsync(const QString& filePath)
{
    m_loadRunner.start(
        [filePath](const CancelFlag& cancel) {
            return readAndParseFile(filePath, cancel);
        },
        [filePath]() {
            LoadedFile failed;
            failed.filePath = filePath;
            failed.file.error = QCoreApplication::translate("TsumeCollectionDialog", "局面集を読めませんでした。");
            return failed;
        });
}

void SfenCollectionDialog::onAsyncFileLoaded()
{
    const std::optional<LoadedFile> loaded = m_loadRunner.takeResult();
    if (!loaded) return;
    applyLoadedFile(*loaded);
}

bool SfenCollectionDialog::loadFromFile(const QString& filePath)
{
    m_loadRunner.cancel();
    return applyLoadedFile(readAndParseFile(filePath));
}

bool SfenCollectionDialog::applyLoadedFile(const LoadedFile& loaded)
{
    const QFileInfo fi(loaded.filePath);
    const PositionCollectionFile::File& file = loaded.file;
    if (!file.ok) {
        DialogUtils::warning(this, tr("エラー"), file.error);
        return false;
    }

    // 局面が1つもないファイルでは、表示中の局面集をそのまま残す（行末の CR は行の規則が除く）
    const int skippedLines = loaded.skippedLines;
    const QStringList& sfens = loaded.sfens;
    if (sfens.isEmpty()) {
        DialogUtils::warning(this, tr("エラー"),
                             tr("%1 には局面がありません。\n"
                                "1行に1局面のSFENを書いたファイルを選んでください。").arg(fi.fileName()));
        return false;
    }

    // ファイル名ラベルを更新（局面として読めなかった行があれば数を添える）
    m_fileLabel->setText(skippedLines > 0
                             ? tr("ファイル: %1（読めない %2 行を飛ばしました）").arg(fi.fileName(), QString::number(skippedLines))
                             : tr("ファイル: %1").arg(fi.fileName()));
    m_fileLabel->setToolTip(plainToolTip(fi.absoluteFilePath()));

    // 最後に開いたディレクトリを保存
    GameSettings::sfenCollectionLastDirectory.set(fi.absolutePath());

    // 最近使ったファイルリストに追加
    m_recentFiles.add(loaded.filePath);
    onRecentFilesChanged();

    m_viewer->setSfenList(sfens);
    m_btnSelect->setEnabled(true);
    return true;
}

QStringList SfenCollectionDialog::parseSfenLines(const QString& text, int* skippedLines)
{
    // 規則は詰将棋問題一覧と同じ（PositionCollectionFile）。position コマンドの行は指した後の局面にする
    const PositionCollectionFile::Contents contents = PositionCollectionFile::parse(text);
    QStringList sfens;
    int skipped = static_cast<int>(contents.invalidLines.size() + contents.unreadLines);
    for (const auto& line : contents.lines) {
        const QString sfen = line.position();
        if (sfen.isEmpty()) {
            ++skipped;
        } else {
            sfens.append(sfen);
        }
    }
    if (skippedLines) *skippedLines = skipped;
    return sfens;
}

void SfenCollectionDialog::onRecentFileTriggered(const QString& filePath)
{
    if (filePath.isEmpty()) return;
    if (!QFileInfo::exists(filePath)) {
        DialogUtils::warning(this, tr("エラー"),
                             tr("ファイルが見つかりません: %1").arg(filePath));
        if (m_recentFiles.remove(filePath)) onRecentFilesChanged();
        return;
    }
    loadFromFileAsync(filePath);
}

void SfenCollectionDialog::onClearRecentFilesTriggered()
{
    m_recentFiles.clear();
    onRecentFilesChanged();
}

void SfenCollectionDialog::onRecentFilesChanged()
{
    m_recentFilesMenu->setFiles(m_recentFiles.files());
    GameSettings::sfenCollectionRecentFiles.set(m_recentFiles.files());
}
