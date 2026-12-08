/// @file tsumeshogigeneratordialog.cpp
/// @brief 詰将棋局面生成ダイアログ（生成の開始と停止・進み具合・結果）

#include "tsumeshogigeneratordialog.h"

#include "appsettings.h"
#include "apptheme.h"
#include "dialogfontscale.h"
#include "dialogutils.h"
#include "fontsizehelper.h"
#include "plaintooltip.h"
#include "pvboarddialog.h"
#include "pvtext.h"
#include "tablebuttondelegate.h"
#include "tablestyles.h"
#include "tsumecollectionwriter.h"
#include "tsumeshogiexportheaderbuilder.h"
#include "tsumeshogigeneratorsettingspanel.h"
#include "tsumeshogisettings.h"

#include <QAbstractTableModel>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCoreApplication>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLayout>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QTableView>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace {
QString genTr(const char* text)
{
    return QCoreApplication::translate("TsumeshogiGeneratorDialog", text);
}
} // namespace

/// 詰将棋局面生成の結果一覧モデル（QTableView 用）
class TsumeGeneratorResultsModel final : public QAbstractTableModel
{
public:
    enum Column { ColIndex = 0, ColSfen, ColBoard, ColMoves, ColCount };

    explicit TsumeGeneratorResultsModel(QObject* parent = nullptr)
        : QAbstractTableModel(parent)
    {
    }

    void clear()
    {
        beginResetModel();
        m_rows.clear();
        endResetModel();
    }

    void appendRow(const TsumeshogiGeneratorDialog::Result& row)
    {
        const int pos = static_cast<int>(m_rows.size());
        beginInsertRows(QModelIndex(), pos, pos);
        m_rows.append(row);
        endInsertRows();
    }

    void appendRows(const QList<TsumeshogiGeneratorDialog::Result>& rows)
    {
        if (rows.isEmpty()) return;
        const int first = static_cast<int>(m_rows.size());
        const int last = first + static_cast<int>(rows.size()) - 1;
        beginInsertRows(QModelIndex(), first, last);
        m_rows.append(rows);
        endInsertRows();
    }

    const QList<TsumeshogiGeneratorDialog::Result>& results() const { return m_rows; }
    const TsumeshogiGeneratorDialog::Result& resultAt(qsizetype row) const { return m_rows.at(row); }
    qsizetype resultCount() const { return m_rows.size(); }
    bool isEmpty() const { return m_rows.isEmpty(); }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
    }

    int columnCount(const QModelIndex& parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : ColCount;
    }

    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
    {
        if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size()) return {};
        const TsumeshogiGeneratorDialog::Result& row = m_rows.at(index.row());
        switch (role) {
        case Qt::DisplayRole:
            switch (index.column()) {
            case ColIndex: return QString::number(index.row() + 1);
            case ColSfen: return row.sfen;
            case ColBoard: return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "表示"));
            case ColMoves: return QString::number(row.pv.size());
            default: return {};
            }
        case Qt::ToolTipRole:
            if (index.column() == ColSfen) return plainToolTip(row.sfen);
            if (index.column() == ColBoard) {
                return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "盤面と詰み手順を表示します。行のダブルクリック、または Enter キーでも開けます。"));
            }
            return {};
        case Qt::TextAlignmentRole:
            if (index.column() == ColIndex || index.column() == ColMoves) return static_cast<int>(Qt::AlignCenter);
            return {};
        default:
            return {};
        }
    }

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override
    {
        if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
        switch (section) {
        case ColIndex: return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "#"));
        case ColSfen: return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "SFEN"));
        case ColBoard: return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "盤面"));
        case ColMoves: return genTr(QT_TRANSLATE_NOOP("TsumeshogiGeneratorDialog", "手数"));
        default: return {};
        }
    }

private:
    QList<TsumeshogiGeneratorDialog::Result> m_rows;
};

TsumeshogiGeneratorDialog::TsumeshogiGeneratorDialog(QWidget* parent)
    : AppDialog(parent)
    , m_runner(new TsumeGeneratorRunner(this))
{
    setWindowTitle(tr("詰将棋局面生成"));
    setupUi();
    DialogFontScale::Options fontOptions;
    fontOptions.decrease = m_footerUi.fontDecrease;
    fontOptions.increase = m_footerUi.fontIncrease;
    fontOptions.size = TsumeshogiSettings::tsumeshogiGeneratorDialogSize;
    auto* fontScale = setupFontScale(TsumeshogiSettings::tsumeshogiGeneratorFontSize, fontOptions);
    connect(fontScale->fontSize(), &FontSizeHelper::fontSizeChanged, this, &TsumeshogiGeneratorDialog::fitToFont);
    fitToFont();
    m_displayForm.add(m_resultsUi.includePv, TsumeshogiSettings::tsumeshogiGeneratorIncludePv);
    loadSettings();

    setRunState(RunState::NotStarted);
    setStatusText(tr("待機中"));
}

TsumeshogiGeneratorDialog::~TsumeshogiGeneratorDialog()
{
    m_runner->stop();
}

void TsumeshogiGeneratorDialog::done(int result)
{
    onStopClicked();
    saveSettings();
    QDialog::done(result);
}

void TsumeshogiGeneratorDialog::showEvent(QShowEvent* event)
{
    QDialog::showEvent(event);
    if (m_settingsPanel->isExpanded()) {
        QTimer::singleShot(0, this, &TsumeshogiGeneratorDialog::fitSettingsArea);
    }
}

void TsumeshogiGeneratorDialog::connectDialogSignals()
{
    connect(m_progressUi.start, &QPushButton::clicked, this, &TsumeshogiGeneratorDialog::onStartClicked);
    connect(m_progressUi.stop, &QPushButton::clicked, this, &TsumeshogiGeneratorDialog::onStopClicked);
    connect(m_resultsUi.save, &QPushButton::clicked, this, &TsumeshogiGeneratorDialog::onSaveToFile);
    connect(m_resultsUi.copySelected, &QPushButton::clicked, this, &TsumeshogiGeneratorDialog::onCopySelected);
    connect(m_resultsUi.copyAll, &QPushButton::clicked, this, &TsumeshogiGeneratorDialog::onCopyAll);
    connect(m_footerUi.close, &QPushButton::clicked, this, &TsumeshogiGeneratorDialog::close);
    connect(m_resultsUi.table, &QTableView::clicked, this, &TsumeshogiGeneratorDialog::onResultTableClicked);
    connect(m_resultsUi.table, &QTableView::activated, this, &TsumeshogiGeneratorDialog::onResultTableActivated);
    connect(m_resultsUi.table->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &TsumeshogiGeneratorDialog::updateResultActions);
    connect(m_settingsPanel, &TsumeshogiGeneratorSettingsPanel::maxPositionsChanged,
            this, &TsumeshogiGeneratorDialog::updateProgressBar);
    connect(m_settingsPanel, &TsumeshogiGeneratorSettingsPanel::contentHeightChanged,
            this, &TsumeshogiGeneratorDialog::onSettingsHeightChanged);

    connect(m_runner, &TsumeGeneratorRunner::positionFound, this, &TsumeshogiGeneratorDialog::onPositionFound);
    connect(m_runner, &TsumeGeneratorRunner::randomProgressUpdated, this, &TsumeshogiGeneratorDialog::onProgressUpdated);
    connect(m_runner, &TsumeGeneratorRunner::randomFinished, this, &TsumeshogiGeneratorDialog::onGeneratorFinished);
    connect(m_runner, &TsumeGeneratorRunner::searchPhaseStarted, this, &TsumeshogiGeneratorDialog::onSearchPhaseStarted);
    connect(m_runner, &TsumeGeneratorRunner::trimmingProgress, this, &TsumeshogiGeneratorDialog::onTrimmingProgress);
    connect(m_runner, &TsumeGeneratorRunner::verificationProgress,
            this, &TsumeshogiGeneratorDialog::onVerificationProgress);
    connect(m_runner, &TsumeGeneratorRunner::verificationStatsUpdated,
            this, &TsumeshogiGeneratorDialog::onVerificationStatsUpdated);
    connect(m_runner, &TsumeGeneratorRunner::retroPositionFound,
            this, &TsumeshogiGeneratorDialog::onRetroPositionFound);
    connect(m_runner, &TsumeGeneratorRunner::retroProgressUpdated,
            this, &TsumeshogiGeneratorDialog::onRetroProgressUpdated);
    connect(m_runner, &TsumeGeneratorRunner::retroCheckpointSaved,
            this, &TsumeshogiGeneratorDialog::onRetroCheckpointSaved);
    connect(m_runner, &TsumeGeneratorRunner::retroFinished, this, &TsumeshogiGeneratorDialog::onRetroFinished);
    connect(m_runner, &TsumeGeneratorRunner::splicePositionFound,
            this, &TsumeshogiGeneratorDialog::onSplicePositionFound);
    connect(m_runner, &TsumeGeneratorRunner::spliceProgressUpdated,
            this, &TsumeshogiGeneratorDialog::onSpliceProgressUpdated);
    connect(m_runner, &TsumeGeneratorRunner::spliceFinished, this, &TsumeshogiGeneratorDialog::onSpliceFinished);
    connect(m_runner, &TsumeGeneratorRunner::errorOccurred, this, &TsumeshogiGeneratorDialog::onGeneratorError);
}

void TsumeshogiGeneratorDialog::loadSettings()
{
    m_settingsPanel->loadSettings();
    m_displayForm.load();
}

void TsumeshogiGeneratorDialog::saveSettings()
{
    m_settingsPanel->saveSettings();
    m_displayForm.save();
}

void TsumeshogiGeneratorDialog::onStartClicked()
{
    if (isRunning()) return;
    const auto mode = m_settingsPanel->mode();
    if (mode == TsumeshogiGeneratorSettingsPanel::Mode::Splice) {
        startSplice();
        return;
    }
    const std::optional<EngineEntry> engine = m_settingsPanel->selectedEngine();
    if (!engine && !m_settingsPanel->isBuiltinEngineSelected()) {
        DialogUtils::critical(this, tr("エラー"), tr("将棋エンジンが選択されていません。"));
        return;
    }
    if (mode == TsumeshogiGeneratorSettingsPanel::Mode::Retrograde) {
        startRetrograde(engine);
    } else {
        startRandom(engine);
    }
}

void TsumeshogiGeneratorDialog::beginRun(const QString& initialStatus)
{
    m_resultsUi.model->clear();
    m_progressUi.status->setToolTip({});
    m_progressUi.verification->setToolTip({});
    setRunState(RunState::Running);
    onProgressUpdated(0, 0, 0);
    onVerificationStatsUpdated(0, 0);
    setStatusText(initialStatus);
}

void TsumeshogiGeneratorDialog::startRandom(const std::optional<EngineEntry>& engine)
{
    const TsumeshogiGenerator::Settings settings = m_settingsPanel->randomSettings(engine);
    beginRun(engine ? tr("エンジンを起動中") : tr("内蔵詰み探索を準備中"));
    m_runner->startRandom(settings);
    updateProgressBar();
}

void TsumeshogiGeneratorDialog::startRetrograde(const std::optional<EngineEntry>& engine)
{
    QString settingsError;
    const auto settings = TsumeGeneratorRunner::prepareRetrograde(
        m_settingsPanel->retrogradeInput(engine), &settingsError);
    if (!settings) {
        DialogUtils::warning(this, tr("エラー"), settingsError);
        return;
    }
    const QString initialStatus = engine ? tr("エンジンを起動中") : tr("内蔵詰み探索を準備中");
    beginRun(initialStatus);
    if (!m_runner->startRetrograde(*settings)) {
        if (isRunning()) setRunState(RunState::Failed);
        return;
    }
    updateProgressBar();
    const auto& restored = m_runner->retroFoundPositions();
    if (!restored.isEmpty()) {
        appendRestoredResults(restored);
        onRetroProgressUpdated(m_runner->retroProgress());
        setStatusText(initialStatus);
    }
}

void TsumeshogiGeneratorDialog::startSplice()
{
    QString settingsError;
    const auto config = TsumeGeneratorRunner::prepareSplice(m_settingsPanel->spliceInput(), &settingsError);
    if (!config) {
        DialogUtils::warning(this, tr("エラー"), settingsError);
        return;
    }
    beginRun(tr("手順接合の部品辞書を構築中"));
    if (!m_runner->startSplice(*config)) {
        if (isRunning()) setRunState(RunState::Failed);
        return;
    }
    updateProgressBar();
}

void TsumeshogiGeneratorDialog::onStopClicked()
{
    if (m_state != RunState::Running) return;
    setRunState(RunState::Stopping);
    m_runner->stop();
}

// ============================================================
// 結果操作・表示更新処理
// ============================================================

void TsumeshogiGeneratorDialog::appendResultRow(const QString& sfen, const QStringList& pv)
{
    m_resultsUi.model->appendRow(Result{sfen, pv});
}

void TsumeshogiGeneratorDialog::appendRestoredResults(const QList<TsumeRetrogradeGenerator::FoundPosition>& restored)
{
    QList<Result> batch;
    batch.reserve(restored.size());
    for (const auto& fp : restored) {
        batch.append(Result{fp.sfen, fp.pv});
    }
    m_resultsUi.model->appendRows(batch);
    m_resultsUi.table->scrollToBottom();
    updateResultActions();
    updateProgressBar();
}

void TsumeshogiGeneratorDialog::onPositionFound(const QString& sfen, const QStringList& pv)
{
    const auto* scroll = m_resultsUi.table->verticalScrollBar();
    const bool followResults = scroll->value() == scroll->maximum();
    appendResultRow(sfen, pv);
    if (followResults) m_resultsUi.table->scrollToBottom();
    updateResultActions();
    updateProgressBar();
}

void TsumeshogiGeneratorDialog::onProgressUpdated(int tried, int found, qint64 elapsedMs)
{
    m_progressUi.counts->setText(tr("探索済み: %1 局面 / 採択: %2 局面").arg(tried).arg(found));
    m_progressUi.elapsed->setText(tr("経過時間: %1").arg(formatElapsedTime(elapsedMs)));
}

void TsumeshogiGeneratorDialog::onGeneratorFinished()
{
    if (m_state == RunState::Failed) return;
    setRunState(m_state == RunState::Stopping ? RunState::Stopped : RunState::Finished);
    const qsizetype count = m_resultsUi.model->resultCount();
    setStatusText(m_state == RunState::Stopped ? tr("停止しました（%1 局面を採択）").arg(count)
                                              : tr("生成完了（%1 局面を採択）").arg(count));
}

void TsumeshogiGeneratorDialog::onGeneratorError(const QString& message)
{
    setRunState(RunState::Failed);
    setStatusText(tr("エラー: %1").arg(message));
    DialogUtils::warning(this, tr("エラー"), message);
}

void TsumeshogiGeneratorDialog::onRetroPositionFound(const QString& sfen, const QStringList& pv,
                                                     int /*removedPieces*/, int /*verifyQueries*/)
{
    onPositionFound(sfen, pv);
}

void TsumeshogiGeneratorDialog::onRetroProgressUpdated(const TsumeRetrogradeGenerator::Progress& progress)
{
    m_progressUi.counts->setText(
        tr("候補生成: %1 局面 / 最大到達: %2 手 / 採択: %3 局面")
            .arg(progress.generatedCandidates)
            .arg(progress.maxPliesReached)
            .arg(progress.found));
    m_progressUi.elapsed->setText(tr("経過時間: %1").arg(formatElapsedTime(progress.elapsedMs)));
    m_progressUi.verification->setText(
        tr("検査で除外: %1 局面（判定不能: %2 / 免疫遮断: %3 / フロンティア: %4 / 修復成功: %5）")
            .arg(progress.certifiedRejected)
            .arg(progress.certifiedInconclusive)
            .arg(progress.immuneSkipped)
            .arg(progress.frontierNodes)
            .arg(progress.repairSucceeded));
    if (progress.immuneEpitopes > 0) {
        m_progressUi.verification->setToolTip(
            plainToolTip(tr("学習済みの余詰エピトープ抗体: %1 件").arg(progress.immuneEpitopes)));
    }
    if (isRunning()) {
        setStatusText(formatRetroPhase(progress));
    }
}

void TsumeshogiGeneratorDialog::onRetroCheckpointSaved(const QString& path)
{
    m_progressUi.status->setToolTip(plainToolTip(tr("最新の途中保存: %1").arg(path)));
}

void TsumeshogiGeneratorDialog::onRetroFinished(bool stopped)
{
    if (m_state == RunState::Failed) return;
    if (stopped) m_state = RunState::Stopping;
    onGeneratorFinished();
}

void TsumeshogiGeneratorDialog::onSplicePositionFound(const QString& sfen, const QStringList& pv,
                                                     int /*removedPieces*/, int /*verifyQueries*/)
{
    onPositionFound(sfen, pv);
}

void TsumeshogiGeneratorDialog::onSpliceProgressUpdated(const TsumeSpliceRunner::Stats& stats)
{
    m_progressUi.counts->setText(
        tr("候補生成: %1 局面 / 採択: %2 局面 / 部品数: %3")
            .arg(stats.generated)
            .arg(stats.found)
            .arg(stats.exons));
    m_progressUi.elapsed->setText(tr("経過時間: %1").arg(formatElapsedTime(stats.elapsedMs)));
    m_progressUi.verification->setText(
        tr("検査で除外: %1 局面（免疫遮断: %2 / 類似除外: %3）")
            .arg(stats.rejected)
            .arg(stats.skippedImmune)
            .arg(stats.skippedSimilar));
    if (isRunning()) {
        setStatusText(tr("手順接合・厳密証明中（第 %1 / %2 段）")
                          .arg(qMax(1, stats.currentRound))
                          .arg(qMax(1, stats.totalRounds)));
    }
}

void TsumeshogiGeneratorDialog::onSpliceFinished(bool stopped)
{
    onRetroFinished(stopped);
}

QString TsumeshogiGeneratorDialog::formatRetroPhase(const TsumeRetrogradeGenerator::Progress& progress) const
{
    if (progress.phase == QLatin1String("loading")) {
        return tr("種局面・除外の局面を読み込み中");
    }
    if (progress.phase == QLatin1String("certifying")) {
        if (progress.trimTotal > 0) {
            return tr("厳密証明・不要駒検査中（候補 %1/%2、問い合わせ %3 回）")
                .arg(progress.trimIndex)
                .arg(progress.trimTotal)
                .arg(progress.certifierQueries);
        }
        return tr("厳密証明中（問い合わせ %1 回）").arg(progress.certifierQueries);
    }
    if (progress.phase == QLatin1String("repairing")) {
        return tr("余詰修復中（キュー %1 件）").arg(progress.repairQueueSize);
    }
    if (progress.phase == QLatin1String("checking_first")) {
        return tr("初手余詰検査中（最大到達 %1 手）").arg(progress.maxPliesReached);
    }
    return tr("逆算・成長探索中（最大到達 %1 手 / フロンティア %2）")
        .arg(progress.maxPliesReached)
        .arg(progress.frontierNodes);
}

void TsumeshogiGeneratorDialog::onSaveToFile()
{
    const QList<Result>& results = m_resultsUi.model->results();
    if (results.isEmpty()) return;

    const QString filePath = QFileDialog::getSaveFileName(
        this,
        tr("SFENをファイルに保存"),
        TsumeshogiSettings::tsumeshogiGeneratorLastSaveDirectory(),
        tr("テキストファイル (*.txt);;すべてのファイル (*)"));
    if (filePath.isEmpty()) return;

    TsumeshogiSettings::tsumeshogiGeneratorLastSaveDirectory.set(QFileInfo(filePath).absolutePath());

    QStringList header;
    switch (m_runner->activeMode()) {
    case TsumeGeneratorRunner::Mode::Retrograde:
        header = TsumeshogiExportHeaderBuilder::build(QStringLiteral(APP_VERSION), m_runner->lastStartedAt(),
                                                      m_runner->lastRetroSettings());
        break;
    case TsumeGeneratorRunner::Mode::Splice:
        header = TsumeshogiExportHeaderBuilder::build(QStringLiteral(APP_VERSION), m_runner->lastStartedAt(),
                                                      m_runner->lastSpliceConfig());
        break;
    case TsumeGeneratorRunner::Mode::Random:
        header = TsumeshogiExportHeaderBuilder::build(QStringLiteral(APP_VERSION), m_runner->lastStartedAt(),
                                                      m_runner->lastRandomSettings());
        break;
    }
    QStringList lines;
    lines.reserve(results.size());
    for (const Result& result : results) lines.append(exportLine(result));
    QString errorMessage;
    if (!TsumeCollectionWriter::save(filePath, header, lines, &errorMessage)) {
        DialogUtils::warning(this, tr("エラー"), tr("ファイルを保存できませんでした: %1").arg(errorMessage));
    }
}

void TsumeshogiGeneratorDialog::onCopySelected()
{
    const QList<Result>& results = m_resultsUi.model->results();
    QList<int> rows;
    const QModelIndexList selected = m_resultsUi.table->selectionModel()->selectedRows();
    for (const QModelIndex& index : selected) {
        if (index.row() < results.size()) rows.append(index.row());
    }
    if (rows.isEmpty()) return;
    std::sort(rows.begin(), rows.end());

    QStringList lines;
    lines.reserve(rows.size());
    for (const int row : std::as_const(rows)) lines.append(exportLine(results.at(row)));
    QApplication::clipboard()->setText(lines.join('\n'));
}

void TsumeshogiGeneratorDialog::onCopyAll()
{
    const QList<Result>& results = m_resultsUi.model->results();
    if (results.isEmpty()) return;

    QStringList lines;
    lines.reserve(results.size());
    for (const Result& result : results) lines.append(exportLine(result));
    QApplication::clipboard()->setText(lines.join('\n'));
}

void TsumeshogiGeneratorDialog::onResultTableClicked(const QModelIndex& index)
{
    if (!index.isValid() || index.column() != ColBoard) return;
    onResultTableActivated(index);
}

void TsumeshogiGeneratorDialog::onResultTableActivated(const QModelIndex& index)
{
    if (!index.isValid() || index.row() >= m_resultsUi.model->resultCount()) return;
    const Result& result = m_resultsUi.model->resultAt(index.row());
    if (result.pv.isEmpty()) return;

    auto* dlg = new PvBoardDialog(PvText::play(result.sfen, result.pv), this);
    dlg->setPlayerNames(tr("攻方"), tr("玉方"));
    dlg->setSquareSize(AppSettings::squareSize());
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    DialogUtils::showWindow(dlg);
}

void TsumeshogiGeneratorDialog::updateResultActions()
{
    const bool hasResults = !m_resultsUi.model->isEmpty();
    m_resultsUi.save->setEnabled(hasResults);
    m_resultsUi.copyAll->setEnabled(hasResults);
    m_resultsUi.copySelected->setEnabled(m_resultsUi.table->selectionModel()->hasSelection());
    m_resultsUi.emptyText->setVisible(!hasResults);
    m_resultsUi.emptyText->setText(isRunning()
        ? tr("条件に合う局面を探索しています。\n採択した局面から順に表示します。")
        : tr("生成した局面がここに表示されます。\n設定を確認して「開始」を押してください。"));
}

void TsumeshogiGeneratorDialog::updateProgressBar()
{
    const int limit = m_state != RunState::NotStarted ? m_runner->lastMaxPositions()
                                                      : m_settingsPanel->maxPositions();
    const int found = static_cast<int>(m_resultsUi.model->resultCount());
    m_progressUi.bar->setRange(0, limit > 0 ? limit : (isRunning() ? 0 : qMax(1, found)));
    m_progressUi.bar->setValue(found);
    m_progressUi.bar->setFormat(limit > 0 ? tr("%v / %m 局面") : tr("%1 局面（無制限）").arg(found));
}

void TsumeshogiGeneratorDialog::onSettingsHeightChanged()
{
    if (isVisible()) fitSettingsArea();
}

void TsumeshogiGeneratorDialog::fitSettingsArea()
{
    m_settingsPanel->refreshLayout();
    m_settingsScroll->viewport()->updateGeometry();
    m_settingsScroll->updateGeometry();
    layout()->activate();
    const int missing = m_settingsPanel->sizeHint().height() - m_settingsScroll->viewport()->height();
    if (missing <= 0) return;
    int newHeight = height() + missing;
    if (const QScreen* s = screen()) {
        const int frame = frameGeometry().height() - height();
        newHeight = qMin(newHeight, qMax(height(), s->availableGeometry().height() - frame));
    }
    resize(width(), newHeight);
}

void TsumeshogiGeneratorDialog::fitToFont()
{
    applyTableHeaderStyle();
    m_resultsUi.table->verticalHeader()->setDefaultSectionSize(QFontMetrics(font()).height() + 10);
    DialogUtils::fitWrappedLabels(this);
}

void TsumeshogiGeneratorDialog::applyTableHeaderStyle()
{
    if (!m_resultsUi.table) return;
    m_resultsUi.table->setStyleSheet(TableStyles::thinking(font().pointSize()));
}

void TsumeshogiGeneratorDialog::setRunState(RunState state)
{
    m_state = state;
    const bool running = isRunning();
    m_progressUi.start->setEnabled(!running);
    m_progressUi.stop->setEnabled(state == RunState::Running);
    m_settingsPanel->setRunning(running);
    updateResultActions();
    updateProgressBar();
}

void TsumeshogiGeneratorDialog::onSearchPhaseStarted()
{
    setStatusText(tr("探索中"));
}

void TsumeshogiGeneratorDialog::onTrimmingProgress(int candidate, int total)
{
    setStatusText(tr("トリミング中（候補 %1/%2）").arg(candidate).arg(total));
}

void TsumeshogiGeneratorDialog::onVerificationProgress(int queries)
{
    setStatusText(tr("余詰検査中（問い合わせ %1 回）").arg(queries));
}

void TsumeshogiGeneratorDialog::onVerificationStatsUpdated(int rejected, int inconclusive)
{
    m_progressUi.verification->setText(tr("検査で除外: %1 局面（うち判定不能: %2 局面）")
                                    .arg(rejected).arg(inconclusive));
}

void TsumeshogiGeneratorDialog::setStatusText(const QString& status)
{
    m_progressUi.status->setText(tr("状態: %1").arg(status));
}

QString TsumeshogiGeneratorDialog::exportLine(const Result& result) const
{
    return TsumeCollectionWriter::line(result.sfen, result.pv, m_resultsUi.includePv->isChecked());
}

QString TsumeshogiGeneratorDialog::formatElapsedTime(qint64 ms) const
{
    const int totalSec = static_cast<int>(ms / 1000);
    const int hours = totalSec / 3600;
    const int minutes = (totalSec % 3600) / 60;
    const int seconds = totalSec % 60;
    return QStringLiteral("%1:%2:%3")
        .arg(hours, 2, 10, QLatin1Char('0'))
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(seconds, 2, 10, QLatin1Char('0'));
}

// ============================================================
// レイアウト
// ============================================================

namespace {
class FittingScrollArea : public QScrollArea
{
public:
    using QScrollArea::QScrollArea;

    QSize sizeHint() const override
    {
        if (!widget()) return QScrollArea::sizeHint();
        const int frame = 2 * frameWidth();
        return widget()->sizeHint() + QSize(frame, frame);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (watched == widget() && event->type() == QEvent::LayoutRequest) updateGeometry();
        return QScrollArea::eventFilter(watched, event);
    }
};
} // namespace

void TsumeshogiGeneratorDialog::setupUi()
{
    setObjectName(QStringLiteral("tsumeshogiGeneratorDialog"));
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setSpacing(8);

    m_settingsScroll = new FittingScrollArea(this);
    m_settingsScroll->setObjectName(QStringLiteral("generatorSettingsScroll"));
    m_settingsScroll->setWidgetResizable(true);
    m_settingsScroll->setFrameShape(QFrame::NoFrame);
    m_settingsScroll->setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
    m_settingsPanel = new TsumeshogiGeneratorSettingsPanel(m_settingsScroll);
    m_settingsScroll->setWidget(m_settingsPanel);
    // 縮めたときに欄の右端を横のスクロールの裏に隠さず、ダイアログの最小の幅に欄の最小の幅を数えさせる
    DialogUtils::fitScrollAreaWidth(m_settingsScroll);
    m_settingsScroll->setMinimumHeight(180);
    mainLayout->addWidget(m_settingsScroll);
    buildProgressSection(mainLayout);
    buildResultsSection(mainLayout);
    connectDialogSignals();

    const auto buttons = findChildren<QPushButton*>();
    for (auto* button : buttons) button->setAutoDefault(false);
}

void TsumeshogiGeneratorDialog::buildProgressSection(QVBoxLayout* mainLayout)
{
    auto* controlLayout = new QHBoxLayout;
    m_progressUi.start = new QPushButton(tr("開始"), this);
    m_progressUi.start->setObjectName(QStringLiteral("generatorStart"));
    m_progressUi.start->setToolTip(tr("現在の結果をクリアして、新しく生成を開始します。"));
    AppTheme::setRole(m_progressUi.start, AppTheme::Role::PrimaryAction);
    m_progressUi.stop = new QPushButton(tr("停止"), this);
    m_progressUi.stop->setObjectName(QStringLiteral("generatorStop"));
    m_progressUi.stop->setToolTip(tr("生成を停止します。採択済みの局面は保存・コピーできます。"));
    AppTheme::setRole(m_progressUi.stop, AppTheme::Role::DangerAction);
    controlLayout->addWidget(m_progressUi.start);
    controlLayout->addWidget(m_progressUi.stop);
    m_progressUi.status = new QLabel(this);
    m_progressUi.status->setObjectName(QStringLiteral("generatorStatus"));
    m_progressUi.status->setTextFormat(Qt::PlainText);
    m_progressUi.status->setWordWrap(true);
    controlLayout->addWidget(m_progressUi.status, 1);
    mainLayout->addLayout(controlLayout);

    m_progressUi.bar = new QProgressBar(this);
    m_progressUi.bar->setObjectName(QStringLiteral("generatorProgress"));
    m_progressUi.bar->setAccessibleName(tr("生成上限に対する採択局面数"));
    mainLayout->addWidget(m_progressUi.bar);
    auto* progressLayout = new QHBoxLayout;
    m_progressUi.counts = new QLabel(this);
    m_progressUi.elapsed = new QLabel(this);
    onProgressUpdated(0, 0, 0);
    progressLayout->addWidget(m_progressUi.counts, 1);
    progressLayout->addWidget(m_progressUi.elapsed);
    mainLayout->addLayout(progressLayout);
    m_progressUi.verification = new QLabel(this);
    m_progressUi.verification->setWordWrap(true);
    onVerificationStatsUpdated(0, 0);
    mainLayout->addWidget(m_progressUi.verification);
}

void TsumeshogiGeneratorDialog::buildResultsSection(QVBoxLayout* mainLayout)
{
    auto* resultLabel = new QLabel(tr("結果一覧"), this);
    AppTheme::setRole(resultLabel, AppTheme::Role::BoldText);
    mainLayout->addWidget(resultLabel);

    m_resultsUi.model = new TsumeGeneratorResultsModel(this);
    m_resultsUi.table = new QTableView(this);
    m_resultsUi.table->setModel(m_resultsUi.model);
    m_resultsUi.table->setObjectName(QStringLiteral("generatorResults"));
    m_resultsUi.table->setAccessibleName(tr("生成した詰将棋局面"));
    m_resultsUi.table->horizontalHeader()->setStretchLastSection(false);
    m_resultsUi.table->horizontalHeader()->setSectionResizeMode(ColIndex, QHeaderView::ResizeToContents);
    m_resultsUi.table->horizontalHeader()->setSectionResizeMode(ColSfen, QHeaderView::Stretch);
    m_resultsUi.table->horizontalHeader()->setSectionResizeMode(ColBoard, QHeaderView::ResizeToContents);
    m_resultsUi.table->horizontalHeader()->setSectionResizeMode(ColMoves, QHeaderView::ResizeToContents);
    m_resultsUi.table->setItemDelegateForColumn(ColBoard, new TableButtonDelegate(m_resultsUi.table));
    m_resultsUi.table->viewport()->setMouseTracking(true);
    m_resultsUi.table->verticalHeader()->setVisible(false);
    m_resultsUi.table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_resultsUi.table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_resultsUi.table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_resultsUi.table->setWordWrap(false);
    m_resultsUi.table->setShowGrid(false);
    m_resultsUi.table->setMinimumHeight(180);

    auto* emptyLayout = new QVBoxLayout(m_resultsUi.table->viewport());
    m_resultsUi.emptyText = new QLabel(tr("生成した局面がここに表示されます。\n設定を確認して「開始」を押してください。"), m_resultsUi.table->viewport());
    m_resultsUi.emptyText->setAlignment(Qt::AlignCenter);
    m_resultsUi.emptyText->setWordWrap(true);
    m_resultsUi.emptyText->setAttribute(Qt::WA_TransparentForMouseEvents);
    emptyLayout->addWidget(m_resultsUi.emptyText);
    mainLayout->addWidget(m_resultsUi.table, 1);

    auto* exportLayout = new QHBoxLayout;
    m_resultsUi.includePv = new QCheckBox(tr("手順も出力"), this);
    m_resultsUi.includePv->setObjectName(QStringLiteral("generatorIncludePv"));
    m_resultsUi.includePv->setToolTip(tr("ファイル保存・コピー時に、SFEN の後ろに USI 形式の詰み手順（moves ...）を付加します"));
    exportLayout->addWidget(m_resultsUi.includePv);
    exportLayout->addStretch();
    m_resultsUi.copySelected = new QPushButton(tr("選択コピー"), this);
    m_resultsUi.copySelected->setObjectName(QStringLiteral("generatorCopySelected"));
    m_resultsUi.copySelected->setToolTip(tr("選択した局面をコピー（Ctrl+C）。Ctrl・Shift キーで複数選択できます。"));
    exportLayout->addWidget(m_resultsUi.copySelected);
    m_resultsUi.copyAll = new QPushButton(tr("全コピー"), this);
    m_resultsUi.copyAll->setObjectName(QStringLiteral("generatorCopyAll"));
    exportLayout->addWidget(m_resultsUi.copyAll);
    m_resultsUi.save = new QPushButton(tr("ファイル保存"), this);
    m_resultsUi.save->setObjectName(QStringLiteral("generatorSave"));
    AppTheme::setRole(m_resultsUi.save, AppTheme::Role::SecondaryAction);
    exportLayout->addWidget(m_resultsUi.save);
    mainLayout->addLayout(exportLayout);
    auto* copy = new QShortcut(QKeySequence::Copy, m_resultsUi.table);
    copy->setContext(Qt::WidgetWithChildrenShortcut);
    connect(copy, &QShortcut::activated, this, &TsumeshogiGeneratorDialog::onCopySelected);

    auto* bottomLayout = new QHBoxLayout;
    m_footerUi.fontDecrease = new QToolButton(this);
    m_footerUi.fontDecrease->setObjectName(QStringLiteral("tsumeshogiGeneratorFontDecrease"));
    bottomLayout->addWidget(m_footerUi.fontDecrease);
    m_footerUi.fontIncrease = new QToolButton(this);
    m_footerUi.fontIncrease->setObjectName(QStringLiteral("tsumeshogiGeneratorFontIncrease"));
    bottomLayout->addWidget(m_footerUi.fontIncrease);
    bottomLayout->addStretch();
    m_footerUi.close = new QPushButton(tr("閉じる"), this);
    bottomLayout->addWidget(m_footerUi.close);
    mainLayout->addLayout(bottomLayout);
}
