#include "tsumecollectiondialog.h"

#include "boardappearance.h"
#include "dialogfontscale.h"
#include "dialogutils.h"
#include "engineprofilestore.h"
#include "engineselector.h"
#include "flowlayout.h"
#include "paginationbar.h"
#include "plaintooltip.h"
#include "positioncollectionfile.h"
#include "tsumeanalysisservice.h"
#include "tsumemateengineclient.h"
#include "tsumeplaydialog.h"
#include "tsumeproblemcard.h"
#include "tsumeshogisettings.h"

#include <QApplication>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <algorithm>
#include <memory>
#include <utility>

namespace {
/// 読み終えた局面集を、開いているダイアログが閉じるのを待って入れ替えるときの確かめ直しの間隔
constexpr int kDeferredLoadRetryMs = 200;

/// 長手数の判定に使える登録エンジン（登録時に報告したオプションで最短手数を確認できるもの。KomoringHeights）
bool isMateEngine(const EngineEntry& engine)
{
    return TsumeMateEngineClient::canVerifyShortestMate(EngineProfileStore::loadOptions(engine.name));
}
} // namespace

TsumeCollectionDialog::TsumeCollectionDialog(QWidget* parent)
    : QDialog(parent)
    , m_analysisService(new TsumeAnalysisService(this))
    , m_session(new TsumeCollectionSession(this))
{
    setObjectName(QStringLiteral("tsumeCollectionDialog"));
    setWindowTitle(tr("詰将棋問題一覧"));
    m_session->setSharedService(m_analysisService);
    connect(m_session, &TsumeCollectionSession::evaluationChanged, this, &TsumeCollectionDialog::updateCards);
    connect(&m_loadWatcher, &QFutureWatcher<TsumeCollectionSession::ReadFile>::finished,
            this, &TsumeCollectionDialog::onAsyncFileLoaded);

    // 外観変更はダイアログで 1 度だけ購読し、全カードへ一括反映する
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &TsumeCollectionDialog::onBoardAppearanceChanged);
    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged,
            this, &TsumeCollectionDialog::onBoardAppearanceChanged);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged,
            this, &TsumeCollectionDialog::onBoardAppearanceChanged);

    buildUi();

    const auto preferences = TsumeshogiSettings::collectionPreferences();
    EngineSelector::Options engineOptions;
    engineOptions.keys = EngineSelectionSettings::tsumeCollectionSelection();
    engineOptions.builtinLabel = tr("Hayanagi（内蔵）");
    engineOptions.filter = &isMateEngine;
    m_engineSelector = new EngineSelector({m_engine, nullptr, nullptr}, engineOptions, this);
    const int pageSizeIndex = m_pageSize->findData(preferences.pageSize);
    m_pageSize->setCurrentIndex(std::max(0, pageSizeIndex));
    m_filter->setCurrentIndex(std::clamp(preferences.filter, 0, m_filter->count() - 1));
    m_timeout->setValue(preferences.timeoutSec);
    m_session->setTimeoutMs(m_timeout->value() * 1000);

    connect(m_timeout, &QSpinBox::valueChanged, this, &TsumeCollectionDialog::timeoutChanged);
    connect(m_engineSelector, &EngineSelector::selectionChanged, this, &TsumeCollectionDialog::engineChanged);
    connect(m_pageSize, &QComboBox::currentIndexChanged, this, &TsumeCollectionDialog::filterChanged);
    connect(m_filter, &QComboBox::currentIndexChanged, this, &TsumeCollectionDialog::filterChanged);
    connect(m_pagination, &PaginationBar::pageChanged, this, &TsumeCollectionDialog::pageChanged);
    engineChanged();
    QTimer::singleShot(0, this, &TsumeCollectionDialog::restoreLastFile);
}

TsumeCollectionDialog::~TsumeCollectionDialog()
{
    // 読みかけの読み込みは待たずにやめさせる（ワーカーは path と停止の旗を値で持つだけで、この画面に触れない）
    cancelPendingLoad();
    m_session->cancelEvaluation();
}

void TsumeCollectionDialog::done(int result)
{
    cancelPendingLoad();
    m_session->cancelEvaluation();
    savePreferences();
    QDialog::done(result);
}

void TsumeCollectionDialog::buildUi()
{
    auto* layout = new QVBoxLayout(this);
    buildTopBar(layout);
    buildFilterBar(layout);
    buildContentArea(layout);
    buildBottomBar(layout);
}

void TsumeCollectionDialog::buildTopBar(QVBoxLayout* layout)
{
    auto* fileRow = new QHBoxLayout;
    auto* open = new QPushButton(tr("局面集を開く…"), this);
    open->setObjectName(QStringLiteral("tsumeOpenFile"));
    connect(open, &QPushButton::clicked, this, &TsumeCollectionDialog::openFile);
    m_fileLabel = new QLabel(tr("局面集を選択してください。"), this);
    m_fileLabel->setTextFormat(Qt::PlainText);
    fileRow->addWidget(open);
    fileRow->addWidget(m_fileLabel, 1);

    m_resetCollection = new QPushButton(tr("この局面集の履歴を初期化…"), this);
    m_resetCollection->setObjectName(QStringLiteral("tsumeResetCollectionProgress"));
    m_resetCollection->setAutoDefault(false);
    m_resetCollection->setEnabled(false);
    connect(m_resetCollection, &QPushButton::clicked, this, &TsumeCollectionDialog::resetCollectionProgress);
    fileRow->addWidget(m_resetCollection);

    auto* resetAll = new QPushButton(tr("全局面集の履歴を初期化…"), this);
    resetAll->setObjectName(QStringLiteral("tsumeResetAllProgress"));
    resetAll->setAutoDefault(false);
    connect(resetAll, &QPushButton::clicked, this, &TsumeCollectionDialog::resetAllProgress);
    fileRow->addWidget(resetAll);
    layout->addLayout(fileRow);

    auto* engineRow = new QHBoxLayout;
    engineRow->addWidget(new QLabel(tr("判定エンジン:"), this));
    m_engine = new QComboBox(this);
    m_engine->setObjectName(QStringLiteral("tsumeMateEngine"));
    engineRow->addWidget(m_engine, 1);
    engineRow->addWidget(new QLabel(tr("判定時間:"), this));
    m_timeout = new QSpinBox(this);
    m_timeout->setObjectName(QStringLiteral("tsumeCollectionTimeout"));
    m_timeout->setRange(TsumeshogiSettings::CollectionPreferences::kMinTimeoutSec,
                        TsumeshogiSettings::CollectionPreferences::kMaxTimeoutSec);
    m_timeout->setSuffix(tr(" 秒"));
    engineRow->addWidget(m_timeout);
    auto* reanalyze = new QPushButton(tr("このページを再判定"), this);
    reanalyze->setObjectName(QStringLiteral("tsumeReanalyzePage"));
    connect(reanalyze, &QPushButton::clicked, this, &TsumeCollectionDialog::reanalyzePage);
    engineRow->addWidget(reanalyze);
    layout->addLayout(engineRow);

    m_notice = new QLabel(this);
    m_notice->setTextFormat(Qt::PlainText);  // データベースのエラー文が入る
    m_notice->setWordWrap(true);
    layout->addWidget(m_notice);
}

void TsumeCollectionDialog::buildFilterBar(QVBoxLayout* layout)
{
    auto* filters = new QHBoxLayout;
    filters->addWidget(new QLabel(tr("表示件数:"), this));
    m_pageSize = new QComboBox(this);
    m_pageSize->setObjectName(QStringLiteral("tsumePageSize"));
    for (int count : {10, 20, 50, 100}) m_pageSize->addItem(QString::number(count), count);
    filters->addWidget(m_pageSize);

    auto* filterLabel = new QLabel(tr("挑戦状況:"), this);
    filters->addWidget(filterLabel);
    m_filter = new QComboBox(this);
    m_filter->setObjectName(QStringLiteral("tsumeProgressFilter"));
    m_filter->addItems({tr("すべて"), tr("未挑戦"), tr("挑戦済み・未正答"), tr("正答済み")});
    filterLabel->setBuddy(m_filter);
    m_filter->setAccessibleName(filterLabel->text());
    filters->addWidget(m_filter);

    m_summary = new QLabel(this);
    m_summary->setObjectName(QStringLiteral("tsumePageSummary"));
    filters->addWidget(m_summary, 1);
    layout->addLayout(filters);
}

void TsumeCollectionDialog::buildContentArea(QVBoxLayout* layout)
{
    m_contentStack = new QStackedWidget(this);

    m_emptyState = new QLabel(this);
    m_emptyState->setObjectName(QStringLiteral("tsumeEmptyState"));
    m_emptyState->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_emptyState->setWordWrap(true);
    m_emptyState->setMargin(16);
    m_contentStack->addWidget(m_emptyState);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    auto* cards = new QWidget(m_scroll);
    m_flow = new FlowLayout(cards, 8, 8, 8);
    m_scroll->setWidget(cards);
    m_contentStack->addWidget(m_scroll);

    layout->addWidget(m_contentStack, 1);
}

void TsumeCollectionDialog::buildBottomBar(QVBoxLayout* layout)
{
    auto* navigation = new QHBoxLayout;
    auto* fontDecrease = new QToolButton(this);
    fontDecrease->setObjectName(QStringLiteral("tsumeCollectionFontDecrease"));
    auto* fontIncrease = new QToolButton(this);
    fontIncrease->setObjectName(QStringLiteral("tsumeCollectionFontIncrease"));
    navigation->addWidget(fontDecrease);
    navigation->addWidget(fontIncrease);

    PaginationBar::Config pageCfg;
    pageCfg.firstLabel = tr("最初");
    pageCfg.previousLabel = tr("前ページ");
    pageCfg.nextLabel = tr("次ページ");
    pageCfg.lastLabel = tr("最後");
    pageCfg.pageSpinObjectName = QStringLiteral("tsumePageNumber");
    pageCfg.nextButtonObjectName = QStringLiteral("tsumeNextPage");
    m_pagination = new PaginationBar(pageCfg, this);
    navigation->addWidget(m_pagination);

    navigation->addStretch();
    auto* close = new QPushButton(tr("閉じる"), this);
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    navigation->addWidget(close);
    layout->addLayout(navigation);

    DialogFontScale::Options fontOptions;
    fontOptions.decrease = fontDecrease;
    fontOptions.increase = fontIncrease;
    fontOptions.size = &TsumeshogiSettings::collectionDialogSize;
    DialogFontScale::install(this, TsumeshogiSettings::tsumeCollectionFontSize, fontOptions);
}

void TsumeCollectionDialog::savePreferences()
{
    // 未読込のまま閉じた場合は既存の lastFile を空で上書きしない
    TsumeshogiSettings::CollectionPreferences preferences = TsumeshogiSettings::collectionPreferences();
    if (!m_session->filePath().isEmpty()) {
        preferences.lastFile = m_session->filePath();
    }
    preferences.pageSize = m_pageSize->currentData().toInt();
    preferences.page = m_pagination->currentPage();
    preferences.filter = m_filter->currentIndex();
    preferences.timeoutSec = m_timeout->value();
    TsumeshogiSettings::collectionPreferences.set(preferences);
    m_engineSelector->saveSelection();
}

// ============================================================
// 詰み手順の解析
// ============================================================

void TsumeCollectionDialog::engineChanged()
{
    const std::optional<EngineEntry> engine = m_engineSelector->selected();
    m_session->setEngine(engine ? engine->path : QString());
    m_notice->setText(m_session->usesEngine()
        ? tr("玉方はHayanagi、詰み判定はKomoringHeightsです。参考手順の手数と、確認済みの詰み手数を区別して表示します。")
        : tr("玉方も詰み判定も内蔵のHayanagiです。判定に時間のかかる長手数の問題は、判定時間を増やすか、"
             "エンジン登録でKomoringHeightsを登録し、ここで選択してください。"));
    showStoreError();
    rebuildPage();
}

void TsumeCollectionDialog::timeoutChanged(int seconds)
{
    m_session->setTimeoutMs(seconds * 1000);
}

void TsumeCollectionDialog::showStoreError()
{
    if (!m_session->repository()->error().isEmpty())
        m_notice->setText(tr("履歴を保存できません: %1").arg(m_session->repository()->error()));
}

QString TsumeCollectionDialog::lengthText(int index) const
{
    if (m_session->isPending(index)) return tr("判定中…");
    if (const auto found = m_session->result(index)) {
        if (found->status == TsumeEvaluation::Status::Mate) return tr("%1手詰").arg(found->plies);
        if (found->status == TsumeEvaluation::Status::NoMate) return tr("不詰（確認済み）");
        return tr("判定不能（再判定できます）");
    }
    const int reference = m_session->problem(index).referenceMoveCount;
    return reference == 0 ? tr("手数未判定") : tr("参考手順: %1手・未検証").arg(reference);
}

void TsumeCollectionDialog::updateCards()
{
    for (TsumeProblemCard* card : std::as_const(m_cards)) updateCard(card);
}

void TsumeCollectionDialog::updateCard(TsumeProblemCard* card)
{
    const int index = card->problemIndex();
    const auto progress = m_session->progress(index);
    const QString lengthStr = lengthText(index);
    const TsumeEvaluation result = m_session->result(index).value_or(TsumeEvaluation{});
    const QString progressStr = progress.text();
    card->setStatus(
        lengthStr,
        plainToolTip(result.detail),
        progressStr,
        plainToolTip(tr("最終挑戦: %1\n最終正答: %2").arg(progress.lastAttempt, progress.lastSolved)),
        tr("第%1問 / %2 / %3").arg(index + 1).arg(lengthStr, progressStr),
        result.status != TsumeEvaluation::Status::NoMate);
}

void TsumeCollectionDialog::reanalyzePage()
{
    QList<int> indexes;
    indexes.reserve(m_cards.size());
    for (const TsumeProblemCard* card : std::as_const(m_cards)) indexes.append(card->problemIndex());
    m_session->reevaluate(indexes);
}

void TsumeCollectionDialog::onBoardAppearanceChanged()
{
    m_previewLayerCache.clear();
    for (TsumeProblemCard* card : std::as_const(m_cards)) card->refreshPreview();
}

// ============================================================
// ファイルの読み込みと問題の移動
// ============================================================

void TsumeCollectionDialog::restoreLastFile()
{
    if (!m_session->filePath().isEmpty()) return;
    const QString file = TsumeshogiSettings::lastCollectionFile();
    if (QFileInfo::exists(file)) {
        loadFileAsync(file, TsumeshogiSettings::collectionPreferences().page);
    }
}

void TsumeCollectionDialog::openFile()
{
    const auto path = QFileDialog::getOpenFileName(this, tr("詰将棋の局面集を開く"), m_session->filePath(),
                                                   PositionCollectionFile::fileFilter());
    if (!path.isEmpty()) loadFileAsync(path, 0);
}

void TsumeCollectionDialog::cancelPendingLoad()
{
    ++m_loadGeneration;
    m_pendingLoadGen = 0;
    if (m_loadCancel) m_loadCancel->store(true, std::memory_order_relaxed);
    m_loadCancel.reset();
}

void TsumeCollectionDialog::loadFileAsync(const QString& path, int restorePage)
{
    // 読込開始時に旧解析を即停止し、前の読み込みをやめさせ、世代番号を進めて古い非同期結果を破棄する
    m_session->cancelEvaluation();
    cancelPendingLoad();
    m_pendingLoadGen = m_loadGeneration;
    m_pendingLoadPath = path;
    m_pendingRestorePage = restorePage;
    m_loadCancel = makeCancelFlag();
    m_loadWatcher.setFuture(QtConcurrent::run([path, cancel = m_loadCancel]() {
        // メモリが足りないなどの例外は読めなかったことにする（QFuture に入れると、受け取るこの画面で投げ直される）
        try {
            return TsumeCollectionSession::readFile(path, cancel);
        } catch (...) {
            TsumeCollectionSession::ReadFile failed;
            failed.path = path;
            failed.file.error = QCoreApplication::translate("TsumeCollectionDialog", "局面集を読めませんでした。");
            return failed;
        }
    }));
}

void TsumeCollectionDialog::onAsyncFileLoaded()
{
    if (m_pendingLoadGen == 0 || m_pendingLoadGen != m_loadGeneration || !m_loadWatcher.future().isValid()
        || m_loadWatcher.isRunning()) {
        return;
    }
    // 対局・確認・ファイルの選択などのダイアログを開いている間は局面集を入れ替えない。開いたときの局面集への
    // 操作（履歴の初期化・次の問題）が、入れ替えた後の局面集に効いてしまう。閉じてから入れ替える
    const QWidget* modal = QApplication::activeModalWidget();
    if (m_playing || (modal && modal != this)) {
        QTimer::singleShot(kDeferredLoadRetryMs, this, &TsumeCollectionDialog::onAsyncFileLoaded);
        return;
    }
    m_pendingLoadGen = 0;
    m_loadCancel.reset();
    const QString path = m_pendingLoadPath;
    const int restorePage = m_pendingRestorePage;
    const TsumeCollectionSession::ReadFile read = m_loadWatcher.result();
    if (applyLoadedFile(path, read) && restorePage > 1) {
        m_pagination->setPage(restorePage);
    }
}

bool TsumeCollectionDialog::loadFile(const QString& path)
{
    // 同期読込API（テスト等から直接呼ばれる）: 進行中の非同期読込・解析を無効化してから読み込む
    cancelPendingLoad();
    m_session->cancelEvaluation();
    const TsumeCollectionSession::ReadFile read = TsumeCollectionSession::readFile(path);
    return applyLoadedFile(path, read);
}

bool TsumeCollectionDialog::applyLoadedFile(const QString& path, const TsumeCollectionSession::ReadFile& read)
{
    QString error;
    QList<int> invalidLines;
    if (!m_session->apply(read, &error, &invalidLines)) {
        DialogUtils::warning(this, windowTitle(), error.isEmpty()
            ? tr("有効な詰将棋局面がありません。SFEN形式と玉方の玉を確認してください。")
            : error);
        return false;
    }
    m_fileLabel->setText(QFileInfo(path).fileName());
    m_fileLabel->setToolTip(plainToolTip(path));
    m_resetCollection->setEnabled(true);
    showStoreError();
    filterChanged();
    if (!invalidLines.isEmpty()) {
        constexpr qsizetype kMaxShownLines = 50;
        QStringList lines;
        for (int line : std::as_const(invalidLines)) {
            if (lines.size() == kMaxShownLines) break;
            lines.append(QString::number(line));
        }
        QString text = lines.join(QStringLiteral(", "));
        if (invalidLines.size() > kMaxShownLines) text += tr(" ほか %1 行").arg(invalidLines.size() - kMaxShownLines);
        DialogUtils::warning(this, windowTitle(), tr("次の行は形式が不正なため読み込めませんでした: %1").arg(text));
    }
    if (read.parsed.unreadLines > 0) {
        DialogUtils::warning(this, windowTitle(), tr("行数が多いので、先頭の %1 行だけを読みました。")
                                                      .arg(PositionCollectionFile::kMaxLines));
    }
    return true;
}

void TsumeCollectionDialog::resetCollectionProgress() { resetProgress(false); }
void TsumeCollectionDialog::resetAllProgress() { resetProgress(true); }

void TsumeCollectionDialog::resetProgress(bool allCollections)
{
    if (m_playing || (!allCollections && m_session->problemCount() == 0)) return;
    const QString message = allCollections
        ? tr("過去に開いたすべての局面集の挑戦・正答履歴を初期化し、すべての問題を未挑戦に戻します。\nこの操作は取り消せません。初期化しますか？")
        : tr("「%1」の全問題の挑戦・正答履歴を初期化し、未挑戦に戻します。\n表示中のページや絞り込みに関係なく、この局面集の全問題が対象です。\n同じ局面が他の局面集にもある場合、その共有履歴も初期化されます。\nこの操作は取り消せません。初期化しますか？").arg(QFileInfo(m_session->filePath()).fileName());
    if (!DialogUtils::confirmAction(this, tr("履歴の初期化"), message, tr("初期化する"), QMessageBox::Warning)) {
        return;
    }
    if (!m_session->resetProgress(allCollections)) {
        DialogUtils::warning(this, tr("履歴の初期化"), tr("履歴を初期化できませんでした。\n%1").arg(m_session->repository()->error()));
        return;
    }
    rebuildPage();
}

void TsumeCollectionDialog::filterChanged()
{
    m_pagination->setPageSilently(1);
    rebuildPage();
}

void TsumeCollectionDialog::pageChanged()
{
    rebuildPage();
}

void TsumeCollectionDialog::rebuildPage()
{
    m_session->cancelEvaluation();
    m_filtered = m_session->filtered(static_cast<TsumeCollectionSession::Filter>(m_filter->currentIndex()));
    const auto page = TsumeCollectionSession::page(static_cast<int>(m_filtered.size()),
                                                   m_pageSize->currentData().toInt(),
                                                   m_pagination->currentPage());
    const int count = page.count;
    const int pages = page.pages;
    m_pagination->updatePageState(pages, count > 0);
    const int begin = page.begin;
    const int end = page.end;
    m_summary->setText(tr("%1問中 %2〜%3問 ／ %4/%5ページ")
                           .arg(count)
                           .arg(count ? begin + 1 : 0)
                           .arg(end)
                           .arg(m_pagination->currentPage())
                           .arg(pages));

    while (m_flow->count() > 0) {
        const std::unique_ptr<QLayoutItem> item(m_flow->takeAt(0));
        const std::unique_ptr<QWidget> widget(item->widget());
    }
    m_cards.clear();

    if (count == 0) {
        m_emptyState->setText(m_session->problemCount() == 0
            ? tr("問題がありません。「局面集を開く…」からSFEN形式のファイルを選んでください。")
            : tr("この挑戦状況に一致する問題はありません。絞り込みを「すべて」にすると全問を表示できます。"));
        m_contentStack->setCurrentWidget(m_emptyState);
        return;
    }

    m_contentStack->setCurrentWidget(m_scroll);
    QList<int> shown;
    shown.reserve(end - begin);
    m_cards.reserve(end - begin);
    for (int row = begin; row < end; ++row) {
        const int index = m_filtered[row];
        const TsumeProblem& problem = m_session->problem(index);
        auto* card = new TsumeProblemCard(&m_previewLayerCache, m_scroll->widget());
        card->setProblem(index, tr("第%1問（%2行目）").arg(index + 1).arg(problem.lineNumber), problem.sfen);
        DialogUtils::applyFontToAllChildren(card, font());
        connect(card, &QPushButton::clicked, this, &TsumeCollectionDialog::startProblem);
        m_flow->addWidget(card);
        m_cards.append(card);
        shown.append(index);
    }
    m_session->evaluate(shown);
    updateCards();
    m_scroll->verticalScrollBar()->setValue(0);
}

void TsumeCollectionDialog::refreshPageAfterPlay()
{
    const QList<int> filtered = m_session->filtered(static_cast<TsumeCollectionSession::Filter>(m_filter->currentIndex()));
    if (filtered != m_filtered || m_cards.isEmpty()) {
        rebuildPage();
        return;
    }
    QList<int> shown;
    shown.reserve(m_cards.size());
    for (const TsumeProblemCard* card : std::as_const(m_cards)) shown.append(card->problemIndex());
    m_session->cancelEvaluation();
    m_session->evaluate(shown);
    updateCards();
}

void TsumeCollectionDialog::startProblem()
{
    const auto* card = qobject_cast<TsumeProblemCard*>(sender());
    if (!card || m_playing) return;
    const int position = static_cast<int>(m_filtered.indexOf(card->problemIndex()));
    if (position < 0) return;
    m_session->setPaused(true);
    m_playing = true;
    const int scroll = m_scroll->verticalScrollBar()->value();
    savePreferences();
    m_played.clear();
    {
        TsumePlayDialog play(m_analysisService, this);
        m_play = &play;
        connect(&play, &TsumePlayDialog::previousProblemRequested, this, &TsumeCollectionDialog::playPreviousProblem);
        connect(&play, &TsumePlayDialog::nextProblemRequested, this, &TsumeCollectionDialog::playNextProblem);
        connect(&play, &TsumePlayDialog::movePlayed, this, &TsumeCollectionDialog::movePlayed);
        playProblemAt(position, m_timeout->value());
        play.exec();
        m_timeout->setValue(play.timeoutSec());
        m_play = nullptr;
    }
    m_playing = false;
    m_session->forgetResults(m_played);
    m_session->refreshProgress();
    m_session->setPaused(false);
    refreshPageAfterPlay();
    m_scroll->verticalScrollBar()->setValue(scroll);
    raise();
    activateWindow();
}

void TsumeCollectionDialog::playProblemAt(int position, int timeoutSec)
{
    if (!m_play || position < 0 || position >= m_filtered.size()) return;
    const int index = m_filtered[position];
    m_playPosition = position;
    if (!m_played.contains(index)) m_played.append(index);
    const std::optional<EngineEntry> engine = m_engineSelector->selected();
    m_play->setProblem(m_session->problem(index), index + 1, engine ? engine->path : QString(),
                       m_session->evaluationCache(), m_session->repository(), timeoutSec);
    m_play->setProblemNavigation(position > 0, position + 1 < m_filtered.size());
}

void TsumeCollectionDialog::playPreviousProblem()
{
    if (m_play) playProblemAt(m_playPosition - 1, m_play->timeoutSec());
}

void TsumeCollectionDialog::playNextProblem()
{
    if (m_play) playProblemAt(m_playPosition + 1, m_play->timeoutSec());
}
