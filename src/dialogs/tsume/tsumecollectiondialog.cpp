#include "tsumecollectiondialog.h"

#include "apppaths.h"
#include "boardappearance.h"
#include "dialogutils.h"
#include "flowlayout.h"
#include "paginationbar.h"
#include "plaintooltip.h"
#include "positioncollectionfile.h"
#include "tsumeanalysisservice.h"
#include "tsumebundledcollections.h"
#include "tsumecollectionhomebar.h"
#include "tsumecollectionloader.h"
#include "tsumecollectionsettingspanel.h"
#include "tsumeplaydialog.h"
#include "tsumeproblemcard.h"
#include "tsumeprogressfilterbar.h"
#include "tsumeshogisettings.h"

#include <QFileDialog>
#include <QDateTime>
#include <QFileInfo>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTimer>

#include <algorithm>
#include <memory>
#include <utility>

namespace {
/// 履歴の時刻（UTC の ISO 8601）を、この PC の時刻と表示の形にする（無ければ「—」）
QString localTime(const QString& iso)
{
    const QDateTime time = QDateTime::fromString(iso, Qt::ISODateWithMs);
    return time.isValid() ? QLocale().toString(time.toLocalTime(), QLocale::ShortFormat) : QStringLiteral("—");
}
} // namespace

TsumeCollectionDialog::TsumeCollectionDialog(QWidget* parent)
    : AppDialog(parent)
    , m_analysisService(new TsumeAnalysisService(this))
    , m_session(new TsumeCollectionSession(m_analysisService, this))
    , m_loader(new TsumeCollectionLoader(this))
{
    setObjectName(QStringLiteral("tsumeCollectionDialog"));
    setWindowTitle(tr("詰将棋問題一覧"));
    connect(m_session, &TsumeCollectionSession::evaluationChanged, this, &TsumeCollectionDialog::updateCards);
    connect(m_session, &TsumeCollectionSession::evaluationItemChanged,
            this, &TsumeCollectionDialog::updateCardForProblem);
    connect(m_loader, &TsumeCollectionLoader::loaded, this, &TsumeCollectionDialog::onFileLoaded);

    // 外観変更はダイアログで 1 度だけ購読し、全カードへ一括反映する
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &TsumeCollectionDialog::onBoardAppearanceChanged);
    connect(&BoardAppearance::instance(), &BoardAppearance::colorsChanged,
            this, &TsumeCollectionDialog::onBoardAppearanceChanged);
    connect(&BoardAppearance::instance(), &BoardAppearance::visualsChanged,
            this, &TsumeCollectionDialog::onBoardAppearanceChanged);

    buildUi();

    const auto preferences = TsumeshogiSettings::collectionPreferences();
    m_settings->setPageSize(preferences.pageSize);
    m_filter->setCurrentIndex(std::clamp(preferences.filter, 0, m_filter->count() - 1));
    m_settings->setTimeoutSec(preferences.timeoutSec);
    m_session->setTimeoutMs(m_settings->timeoutSec() * 1000);

    using Settings = TsumeCollectionSettingsPanel;
    connect(m_settings, &Settings::timeoutChanged, this, &TsumeCollectionDialog::timeoutChanged);
    connect(m_settings, &Settings::engineChanged, this, &TsumeCollectionDialog::engineChanged);
    connect(m_settings, &Settings::pageSizeChanged, this, &TsumeCollectionDialog::filterChanged);
    connect(m_settings, &Settings::reanalyzeRequested, this, &TsumeCollectionDialog::reanalyzePage);
    connect(m_settings, &Settings::resetCollectionRequested, this, &TsumeCollectionDialog::resetCollectionProgress);
    connect(m_settings, &Settings::resetAllRequested, this, &TsumeCollectionDialog::resetAllProgress);
    connect(m_filter, &TsumeProgressFilterBar::currentIndexChanged, this, &TsumeCollectionDialog::filterChanged);
    connect(m_pagination, &PaginationBar::pageChanged, this, &TsumeCollectionDialog::pageChanged);
    QList<TsumeCollectionHomeBar::Collection> collections;
    const QList<TsumeBundledCollections::Entry> bundled = TsumeBundledCollections::list();
    collections.reserve(bundled.size());
    for (const TsumeBundledCollections::Entry& entry : bundled) collections.append({entry.plies, entry.count});
    m_home->setCollections(collections);
    m_home->setFocus();
    engineChanged();
    QTimer::singleShot(0, this, &TsumeCollectionDialog::restoreLastFile);
}

TsumeCollectionDialog::~TsumeCollectionDialog()
{
    // 読みかけの読み込みは待たずにやめさせる（ワーカーは path と停止の旗を値で持つだけで、この画面に触れない）
    m_loader->cancel();
    m_session->cancelEvaluation();
}

void TsumeCollectionDialog::done(int result)
{
    m_loader->cancel();
    m_session->cancelEvaluation();
    savePreferences();
    QDialog::done(result);
}

void TsumeCollectionDialog::savePreferences()
{
    // 未読込のまま閉じた場合は既存の lastFile を空で上書きしない
    TsumeshogiSettings::CollectionPreferences preferences = TsumeshogiSettings::collectionPreferences();
    if (!m_session->filePath().isEmpty()) {
        preferences.lastFile = TsumeBundledCollections::storedName(m_session->filePath());
    }
    preferences.pageSize = m_settings->pageSize();
    preferences.page = m_pagination->currentPage();
    preferences.filter = m_filter->currentIndex();
    preferences.timeoutSec = m_settings->timeoutSec();
    TsumeshogiSettings::collectionPreferences.set(preferences);
    m_settings->saveEngineSelection();
}

// ============================================================
// 詰み手順の解析
// ============================================================

void TsumeCollectionDialog::engineChanged()
{
    const std::optional<EngineEntry> engine = m_settings->selectedEngine();
    m_session->setEngine(engine ? engine->path : QString());
    showStoreError();
    rebuildPage();
}

void TsumeCollectionDialog::timeoutChanged(int seconds)
{
    m_session->setTimeoutMs(seconds * 1000);
}

void TsumeCollectionDialog::showStoreError()
{
    const QString error = m_session->repository()->error();
    m_storeError->setText(error.isEmpty() ? QString() : tr("履歴を保存できません: %1").arg(error));
    m_storeError->setVisible(!error.isEmpty());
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

void TsumeCollectionDialog::updateCardForProblem(int index)
{
    if (TsumeProblemCard* card = m_cardByProblem.value(index, nullptr)) {
        updateCard(card);
    }
}

void TsumeCollectionDialog::updateCard(TsumeProblemCard* card)
{
    const int index = card->problemIndex();
    const auto progress = m_session->progress(index);
    const auto state = progress.solves > 0 ? TsumeProblemCard::State::Solved
        : progress.attempts > 0            ? TsumeProblemCard::State::Unsolved
                                           : TsumeProblemCard::State::Untried;
    const QString lengthStr = lengthText(index);
    const TsumeEvaluation result = m_session->result(index).value_or(TsumeEvaluation{});
    const QString progressStr = progress.text();
    card->setStatus(
        lengthStr,
        plainToolTip(result.detail),
        state,
        plainToolTip(progress.attempts + progress.solves == 0
                         ? progressStr
                         : progressStr + QLatin1Char('\n')
                             + tr("最終挑戦: %1\n最終正解: %2")
                                   .arg(localTime(progress.lastAttempt), localTime(progress.lastSolved))),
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
    const auto preferences = TsumeshogiSettings::collectionPreferences();
    const QString file = TsumeBundledCollections::resolve(preferences.lastFile);
    if (QFileInfo::exists(file)) {
        loadFileAsync(file, preferences.page);
        return;
    }
    // 初めて開いたとき（前回の局面集が無くなったときも）は、付属の問題集のいちばん短い手数から始められるようにする
    const QList<TsumeBundledCollections::Entry> bundled = TsumeBundledCollections::list();
    if (!bundled.isEmpty()) loadFileAsync(bundled.constFirst().path, 0);
}

void TsumeCollectionDialog::openBundled(int plies)
{
    const QString path = TsumeBundledCollections::pathFor(plies);
    if (path.isEmpty()) {
        DialogUtils::warning(this, windowTitle(), tr("付属の問題集を開けませんでした。"));
        return;
    }
    if (path == m_session->filePath()) return;
    loadFileAsync(path, 0);
}

void TsumeCollectionDialog::showSettings(bool shown)
{
    m_settings->setVisible(shown);
}

void TsumeCollectionDialog::openFile()
{
    // 自分の局面集を開いていればその場所、付属の問題集なら書類フォルダから選ぶ
    const QString current = m_session->filePath();
    const QString start = current.isEmpty() || TsumeBundledCollections::pliesOf(current) > 0
        ? AppPaths::documentsDirectory() : current;
    const auto path = QFileDialog::getOpenFileName(this, tr("詰将棋の局面集を開く"), start,
                                                   PositionCollectionFile::fileFilter());
    if (!path.isEmpty()) {
        loadFileAsync(path, 0);
        return;
    }
    m_loader->flushDeferred();
}

void TsumeCollectionDialog::loadFileAsync(const QString& path, int restorePage)
{
    // 読込開始時に旧解析を即停止し、前の読み込みをやめさせ、世代番号を進めて古い非同期結果を破棄する
    m_session->cancelEvaluation();
    m_loader->startLoad(path, restorePage);
}

void TsumeCollectionDialog::onFileLoaded(const QString& path, int restorePage,
                                         const TsumeCollectionSession::ReadFile& read)
{
    if (applyLoadedFile(path, read) && restorePage > 1) {
        m_pagination->setPage(restorePage);
    }
}

bool TsumeCollectionDialog::loadFile(const QString& path)
{
    // 同期読込API（テスト等から直接呼ばれる）: 進行中の非同期読込・解析を無効化してから読み込む
    m_loader->cancel();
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
    m_home->showCollection(collectionName(), path, m_session->problemCount(), TsumeBundledCollections::pliesOf(path));
    m_settings->setCollectionOpen(true);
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
        ? tr("過去に開いたすべての局面集の挑戦・正解の履歴を初期化し、すべての問題を「まだ」に戻します。\nこの操作は取り消せません。初期化しますか？")
        : tr("「%1」の全問題の挑戦・正解の履歴を初期化し、「まだ」に戻します。\n表示中のページや絞り込みに関係なく、この局面集の全問題が対象です。\n同じ局面が他の局面集にもある場合、その共有履歴も初期化されます。\nこの操作は取り消せません。初期化しますか？").arg(collectionName());
    if (!DialogUtils::confirmAction(this, tr("履歴の初期化"), message, tr("初期化する"), QMessageBox::Warning)) {
        m_loader->flushDeferred();
        return;
    }
    if (!m_session->resetProgress(allCollections)) {
        DialogUtils::warning(this, tr("履歴の初期化"), tr("履歴を初期化できませんでした。\n%1").arg(m_session->repository()->error()));
        m_loader->flushDeferred();
        return;
    }
    if (!m_loader->flushDeferred()) rebuildPage();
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
    updateHome();
    const auto page = TsumeCollectionSession::page(static_cast<int>(m_filtered.size()),
                                                   m_settings->pageSize(),
                                                   m_pagination->currentPage());
    const int count = page.count;
    const int pages = page.pages;
    m_pagination->updatePageState(pages, count > 0);
    const int begin = page.begin;
    const int end = page.end;
    const QLocale locale;
    m_summary->setText(tr("%1〜%2問目（%3問中）")
                           .arg(locale.toString(count ? begin + 1 : 0), locale.toString(end), locale.toString(count)));

    if (count == 0) {
        while (m_flow->count() > 0) {
            const std::unique_ptr<QLayoutItem> item(m_flow->takeAt(0));
            const std::unique_ptr<QWidget> widget(item->widget());
        }
        m_cards.clear();
        m_cardByProblem.clear();
        m_emptyState->setText(m_session->problemCount() == 0
            ? tr("問題がありません。上の手数のボタンか「自分の局面集を開く…」から選んでください。")
            : tr("この挑戦状況に一致する問題はありません。絞り込みを「すべて」にすると全問を表示できます。"));
        m_contentStack->setCurrentWidget(m_emptyState);
        return;
    }

    m_contentStack->setCurrentWidget(m_scroll);
    QWidget* container = m_scroll->widget();
    container->setUpdatesEnabled(false);

    const qsizetype needed = static_cast<qsizetype>(end - begin);
    // 既存カードを再利用し、ページ切替ごとの最大100個のウィジェット破棄・再生成とフォント再適用を省く
    while (m_cards.size() > needed) {
        m_cards.removeLast();
        const std::unique_ptr<QLayoutItem> item(m_flow->takeAt(m_flow->count() - 1));
        const std::unique_ptr<QWidget> widget(item ? item->widget() : nullptr);
    }
    m_cards.reserve(needed);
    while (m_cards.size() < needed) {
        auto* card = new TsumeProblemCard(&m_previewLayerCache, container);
        DialogUtils::applyFontToAllChildren(card, font());
        connect(card, &QPushButton::clicked, this, &TsumeCollectionDialog::startProblem);
        m_flow->addWidget(card);
        m_cards.append(card);
    }

    m_cardByProblem.clear();
    m_cardByProblem.reserve(needed);
    QList<int> shown;
    shown.reserve(needed);
    for (int row = begin; row < end; ++row) {
        const int index = m_filtered[row];
        const TsumeProblem& problem = m_session->problem(index);
        TsumeProblemCard* card = m_cards[static_cast<qsizetype>(row - begin)];
        card->setProblem(index, tr("第%1問").arg(index + 1), problem.sfen);
        m_cardByProblem.insert(index, card);
        shown.append(index);
    }
    m_session->evaluate(shown);
    updateCards();
    container->setUpdatesEnabled(true);
    m_scroll->verticalScrollBar()->setValue(0);
}

void TsumeCollectionDialog::refreshPageAfterPlay()
{
    updateHome();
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
    if (position >= 0) playFrom(m_filtered, position);
}

void TsumeCollectionDialog::resumeProblems()
{
    playFromProblem(m_session->resumeIndex());
}

void TsumeCollectionDialog::playRandomProblem()
{
    // まだ正解していない問題から選ぶ（すべて正解していれば、全部の問題から）
    QList<int> candidates;
    for (int i = 0; i < m_session->problemCount(); ++i)
        if (m_session->progress(i).solves == 0) candidates.append(i);
    if (candidates.isEmpty()) candidates = m_session->filtered(TsumeCollectionSession::Filter::All);
    if (candidates.isEmpty()) return;
    playFromProblem(candidates.at(QRandomGenerator::global()->bounded(candidates.size())));
}

void TsumeCollectionDialog::playFromProblem(int index)
{
    if (m_playing || index < 0 || index >= m_session->problemCount()) return;
    if (!m_filtered.contains(index)) {
        m_filter->setCurrentIndexSilently(static_cast<int>(TsumeCollectionSession::Filter::All));
        filterChanged();
    }
    // 戻ってきたときに、解いた問題の並ぶページが出ているようにする
    const int position = static_cast<int>(m_filtered.indexOf(index));
    if (position < 0) return;
    m_pagination->setPage(position / m_settings->pageSize() + 1);
    playFrom(m_filtered, position);
}

void TsumeCollectionDialog::playDailyProblems()
{
    const TsumeCollectionSession::Daily daily = m_session->daily(QDate::currentDate());
    if (daily.problems.isEmpty()) return;
    playFrom(daily.problems, daily.remaining.isEmpty()
                                 ? 0 : static_cast<int>(daily.problems.indexOf(daily.remaining.constFirst())));
}

void TsumeCollectionDialog::updateHome()
{
    const int resume = m_session->resumeIndex();
    m_home->showResume({collectionName(), resume + 1, m_session->lastAttempted() >= 0, m_session->problemCount() > 0});
    const TsumeCollectionSession::Daily daily = m_session->daily(QDate::currentDate());
    m_home->showDaily({static_cast<int>(daily.problems.size()),
                       static_cast<int>(daily.problems.size() - daily.remaining.size()), daily.averageSec,
                       daily.streakDays});
    m_filter->setCounts(m_session->filterCounts());
}

QString TsumeCollectionDialog::collectionName() const
{
    const QString path = m_session->filePath();
    const int plies = TsumeBundledCollections::pliesOf(path);
    return plies > 0 ? tr("%1手詰").arg(plies) : QFileInfo(path).fileName();
}

void TsumeCollectionDialog::playFrom(const QList<int>& problems, int position)
{
    if (m_playing) return;
    m_playList = problems;
    m_session->setPaused(true);
    m_playing = true;
    m_loader->setBlocked(true);
    const int scroll = m_scroll->verticalScrollBar()->value();
    savePreferences();
    m_played.clear();
    {
        TsumePlayDialog play(m_analysisService, this);
        m_play = &play;
        connect(&play, &TsumePlayDialog::previousProblemRequested, this, &TsumeCollectionDialog::playPreviousProblem);
        connect(&play, &TsumePlayDialog::nextProblemRequested, this, &TsumeCollectionDialog::playNextProblem);
        connect(&play, &TsumePlayDialog::movePlayed, this, &TsumeCollectionDialog::movePlayed);
        connect(&play, &TsumePlayDialog::kifuSaved, this, &TsumeCollectionDialog::kifuSaved);
        playProblemAt(position, m_settings->timeoutSec());
        play.exec();
        m_settings->setTimeoutSec(play.timeoutSec());
        m_play = nullptr;
    }
    m_playing = false;
    m_loader->setBlocked(false);
    m_session->setPaused(false);
    if (!m_loader->flushDeferred()) {
        m_session->forgetResults(m_played);
        m_session->refreshProgress(m_played);
        refreshPageAfterPlay();
        m_scroll->verticalScrollBar()->setValue(scroll);
    }
    raise();
    activateWindow();
}

void TsumeCollectionDialog::playProblemAt(int position, int timeoutSec)
{
    if (!m_play || position < 0 || position >= m_playList.size()) return;
    const int index = m_playList.at(position);
    m_playPosition = position;
    if (!m_played.contains(index)) m_played.append(index);
    const std::optional<EngineEntry> engine = m_settings->selectedEngine();
    m_play->setProblem(m_session->problem(index), index + 1, engine ? engine->path : QString(),
                       m_session->evaluationCache(), m_session->repository(), timeoutSec);
    m_play->setProblemNavigation(position > 0, position + 1 < m_playList.size());
}

void TsumeCollectionDialog::playPreviousProblem()
{
    if (m_play) playProblemAt(m_playPosition - 1, m_play->timeoutSec());
}

void TsumeCollectionDialog::playNextProblem()
{
    if (m_play) playProblemAt(m_playPosition + 1, m_play->timeoutSec());
}
