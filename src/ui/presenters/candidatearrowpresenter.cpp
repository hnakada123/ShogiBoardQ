#include "candidatearrowpresenter.h"

#include "appcapabilities.h"

#include "analysissession.h"
#include "appactivitystate.h"
#include "boardarrowactions.h"
#include "engineslots.h"
#include "operationpolicy.h"
#include "josekibooksession.h"
#include "kifupresentation.h"
#include "sfenutils.h"
#include "shogiboard.h"
#include "shogiposition.h"
#include "shogienginethinkingmodel.h"
#include "usi.h"
#include "usienginesession.h"

#include <QAction>

namespace {

/// 番号を付ける定跡手の矢印の数（表の上から。多いと番号で盤が隠れる）
constexpr int kNumberedJosekiArrows = 5;

/// 正規化済み SFEN 文字列から手数欄を除いた前3フィールドと一致するかをゼロ確保で高速判定する
bool samePositionKey(const QString& baseSfen, const QString& currentKey)
{
    if (baseSfen.size() > currentKey.size()
        && QStringView(baseSfen).startsWith(currentKey)
        && baseSfen.at(currentKey.size()) == QLatin1Char(' ')) {
        // 末尾が手数のみ（空白を含まない）であれば完全一致
        if (baseSfen.indexOf(QLatin1Char(' '), currentKey.size() + 1) < 0) return true;
    }
    if (baseSfen == currentKey) return true;
    return SfenUtils::normalizeSfenKey(baseSfen) == currentKey;
}

/// 思考の表の最新の最善の読み筋（multipv 1 で、最初の手を指せた行。表は新しい行が先頭）
const ShogiInfoRecord* latestBestRecord(const ShogiEngineThinkingModel& thinking)
{
    for (int row = 0; row < thinking.rowCount(); ++row) {
        const ShogiInfoRecord* record = thinking.recordAt(row);
        if (record && record->multipv() == 1 && record->pv().firstMove()) return record;
    }
    return nullptr;
}

/// 表の行が変わったら描き直す
void connectRows(const QAbstractItemModel* model, CandidateArrowPresenter* presenter)
{
    QObject::connect(model, &QAbstractItemModel::rowsInserted, presenter, &CandidateArrowPresenter::scheduleRefresh);
    QObject::connect(model, &QAbstractItemModel::rowsRemoved, presenter, &CandidateArrowPresenter::scheduleRefresh);
    QObject::connect(model, &QAbstractItemModel::dataChanged, presenter, &CandidateArrowPresenter::scheduleRefresh);
    QObject::connect(model, &QAbstractItemModel::modelReset, presenter, &CandidateArrowPresenter::scheduleRefresh);
}

}

CandidateArrowPresenter::CandidateArrowPresenter(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_view(deps.view)
    , m_sources(deps)
{
    Q_ASSERT(deps.view);
    m_refreshTimer.setSingleShot(true);
    connect(&m_refreshTimer, &QTimer::timeout, this, &CandidateArrowPresenter::refresh);
    connect(deps.view, &ShogiView::positionChanged, this, &CandidateArrowPresenter::scheduleRefresh);
    // 終局すると動作状態が待機に戻るので、終局もこの通知で分かる
    if (deps.activity) connect(deps.activity, &AppActivityState::changed, this, &CandidateArrowPresenter::scheduleRefresh);
    if (deps.analysis) {
        // 検討の開始・終了で、検討の読み筋と対局のエンジンの読みのどちらを描くかが変わる
        connect(deps.analysis, &AnalysisSession::considerationSearchStarted,
                this, &CandidateArrowPresenter::scheduleRefresh);
        connect(deps.analysis, &AnalysisSession::considerationModeEnded,
                this, &CandidateArrowPresenter::scheduleRefresh);
    }
    // 検討の表と、対局のエンジンの思考の表
    const std::array<const ShogiEngineThinkingModel*, 3> models{deps.consideration, deps.thinking[0], deps.thinking[1]};
    for (const ShogiEngineThinkingModel* model : models)
        if (model) connectRows(model, this);
    if (deps.engines) {
        connect(deps.engines, &EngineSlots::enginesChanged, this, &CandidateArrowPresenter::bindEngines);
        bindEngines();
    }
    if (deps.josekiBook)
        connect(deps.josekiBook, &JosekiBookSession::contentChanged,
                this, &CandidateArrowPresenter::onJosekiBookChanged);
    if (const BoardArrowActions* toggles = deps.arrows) {
        for (const QAction* action : {toggles->match(), toggles->ponder(), toggles->consideration(), toggles->joseki()})
            connect(action, &QAction::toggled, this, &CandidateArrowPresenter::scheduleRefresh);
    }
    if (deps.josekiDisplay)
        connect(deps.josekiDisplay, &QAction::toggled, this, &CandidateArrowPresenter::scheduleRefresh);
}

void CandidateArrowPresenter::setMatchArrowsConcealed(bool concealed)
{
    if (m_matchArrowsConcealed == concealed) return;
    m_matchArrowsConcealed = concealed;
    scheduleRefresh();
}

bool CandidateArrowPresenter::arrowsOn(QAction* (BoardArrowActions::*toggle)() const, bool fallback) const
{
    return m_sources.arrows ? (m_sources.arrows->*toggle)()->isChecked() : fallback;
}

void CandidateArrowPresenter::onJosekiBookChanged()
{
    ++m_josekiRevision;
    scheduleRefresh();
}

bool CandidateArrowPresenter::wantsJosekiArrows() const
{
    if (!m_sources.josekiBook || !arrowsOn(&BoardArrowActions::joseki, false)) return false;
    const bool allowsAdvice = OperationPolicy::resolveCapabilities(
        m_sources.operationPolicy, m_sources.activity,
        AppCapabilities::compute(AppActivityState::Activity::Idle)).allowsMoveAdvice;
    if (!allowsAdvice) return false;
    if (m_sources.josekiDisplay && !m_sources.josekiDisplay->isChecked()) return false;
    const OperationPolicy* turn = m_sources.operationPolicy;
    if (turn && turn->isGameActivelyInProgress() && !turn->isHumanTurnNow()) return false;
    return true;
}

bool CandidateArrowPresenter::wantsConsiderationArrows() const
{
    return m_sources.consideration && arrowsOn(&BoardArrowActions::consideration, true);
}

bool CandidateArrowPresenter::wantsMatchArrows() const
{
    return !m_matchArrowsConcealed && m_sources.activity
        && AppCapabilities::compute(m_sources.activity->activity()).showsMatchArrows
        && arrowsOn(&BoardArrowActions::match, false);
}

void CandidateArrowPresenter::appendJosekiArrows(QList<ShogiViewHighlighting::Arrow>& arrows, const QString& sfen,
                                                 Turn sideToMove)
{
    if (m_cachedJosekiRevision == m_josekiRevision && m_cachedJosekiSfen == sfen) {
        arrows.append(m_cachedJosekiArrows);
        return;
    }

    QList<ShogiViewHighlighting::Arrow> built;
    const QList<JosekiMove> moves = m_sources.josekiBook->movesAt(sfen);
    int maxFrequency = 0;
    for (const JosekiMove& move : moves) maxFrequency = qMax(maxFrequency, move.frequency);
    built.reserve(moves.size());
    for (qsizetype i = 0; i < moves.size(); ++i) {
        // 番号は定跡ウィンドウの表の順（上の手だけに付ける）
        const int priority = i < kNumberedJosekiArrows ? static_cast<int>(i) + 1 : 0;
        const auto parsed = UsiMove::parse(moves.at(i).move);
        if (!parsed || !UsiMove::isExact(moves.at(i).move.trimmed())) continue;
        ShogiViewHighlighting::Arrow arrow = arrowForUsiMove(*parsed, sideToMove, priority);
        // 出現頻度の高い手ほど濃くする（出現頻度が無ければ同じ濃さ）
        const double share = maxFrequency > 0 ? qMax(moves.at(i).frequency, 0) / static_cast<double>(maxFrequency) : 1.0;
        arrow.color = QColor(0, 150, 70, 70 + qRound(160 * share));
        built.append(arrow);
    }
    m_cachedJosekiRevision = m_josekiRevision;
    m_cachedJosekiSfen = sfen;
    m_cachedJosekiArrows = built;
    arrows.append(built);
}

void CandidateArrowPresenter::bindEngines()
{
    for (const auto& engine : m_engines) {
        if (!engine) continue;
        disconnect(engine, nullptr, this, nullptr);
        disconnect(engine->session(), nullptr, this, nullptr);
    }
    m_engines = {m_sources.engines ? m_sources.engines->engineInSlot(1) : nullptr,
                 m_sources.engines ? m_sources.engines->engineInSlot(2) : nullptr};
    for (const auto& engine : m_engines) {
        if (!engine) continue;
        // 探索を終えたら、思考の表に残った行からは描かない
        connect(engine->session(), &UsiEngineSession::searchEnded, this, &CandidateArrowPresenter::scheduleRefresh);
        connect(engine, &QObject::destroyed, this, &CandidateArrowPresenter::scheduleRefresh);
    }
    scheduleRefresh();
}

bool CandidateArrowPresenter::considerationActive() const
{
    // 中止した後は、残っている読み筋から矢印を作り直さない
    return m_sources.analysis && m_sources.analysis->isConsidering();
}

void CandidateArrowPresenter::scheduleRefresh()
{
    // 1回の受信や盤面更新に伴う複数の通知をまとめ、更新完了後の状態を描画する。
    if (!m_refreshTimer.isActive()) m_refreshTimer.start(0);
}

ShogiViewHighlighting::Arrow CandidateArrowPresenter::arrowForUsiMove(const UsiMove& move, Turn sideToMove,
                                                                      int priority)
{
    ShogiViewHighlighting::Arrow arrow;
    arrow.toFile = move.to.file;
    arrow.toRank = move.to.rank;
    arrow.priority = priority;
    if (move.isDrop()) {
        arrow.dropPiece = move.dropPieceFor(sideToMove);
    } else {
        arrow.fromFile = move.from.file;
        arrow.fromRank = move.from.rank;
    }
    arrow.color = priority <= 1 ? QColor(255, 0, 0, 200) : QColor(255, 100, 100, 150);
    return arrow;
}

std::optional<ShogiViewHighlighting::Arrow> CandidateArrowPresenter::arrowForMove(
    const QString& move, const QString& baseSfen, int priority)
{
    const auto parsed = UsiMove::parse(move);
    if (!parsed || !UsiMove::isExact(move.trimmed())) return std::nullopt;
    Turn side = Turn::Black;
    if (parsed->isDrop()) {
        // 打つ駒の色は局面の手番（局面として読めなければ描かない）
        const std::optional<Position> position = SfenUtils::positionFromSfenLike(baseSfen);
        if (!position) return std::nullopt;
        side = position->sideToMove();
    }
    return arrowForUsiMove(*parsed, side, priority);
}

void CandidateArrowPresenter::appendConsiderationArrows(QList<ShogiViewHighlighting::Arrow>& arrows,
                                                        const QString& positionKey, Turn sideToMove) const
{
    const ShogiEngineThinkingModel* model = m_sources.consideration;
    if (!model) return;
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto* record = model->recordAt(row);
        if (!record || !samePositionKey(record->pv().baseSfen(), positionKey)) continue;
        const std::optional<UsiMove> move = record->pv().firstMove();
        if (!move) continue;
        arrows.append(arrowForUsiMove(*move, sideToMove, record->multipv()));
    }
}

void CandidateArrowPresenter::appendMatchArrows(QList<ShogiViewHighlighting::Arrow>& arrows,
                                                const Position& currentPosition,
                                                const QString& positionKey, Turn sideToMove)
{
    const bool ponderVisible = arrowsOn(&BoardArrowActions::ponder, false);
    QString currentSfen;

    for (size_t i = 0; i < m_engines.size(); ++i) {
        const Usi* engine = m_engines[i];
        const ShogiEngineThinkingModel* thinking = m_sources.thinking[i];
        // 探索を終えた後に残った行（待ったで戻した局面の前の探索など）からは描かない
        if (!engine || !thinking || !engine->isSearching()) continue;
        const ShogiInfoRecord* record = latestBestRecord(*thinking);
        if (!record) continue;
        const QString& baseSfen = record->pv().baseSfen();
        const bool pondering = !samePositionKey(baseSfen, positionKey);
        QString predicted;
        Turn arrowSide = sideToMove;
        if (pondering) {
            // 先読み: 表示中の局面に予想した手（探索の局面に至った手）を指した局面を探索している
            if (!ponderVisible || !engine->isPondering()) continue;
            predicted = record->lastUsiMove();
            const std::optional<UsiMove> predictedMove = UsiMove::parse(predicted);
            if (!predictedMove) continue;
            Position afterPredicted = currentPosition;
            afterPredicted.setSideToMove(sideToMove);
            if (!afterPredicted.apply(*predictedMove, Position::DropRule::Lenient)) continue;
            if (!samePositionKey(baseSfen, afterPredicted.positionKey())) continue;
            arrowSide = afterPredicted.sideToMove();
        }
        const std::optional<UsiMove> move = record->pv().firstMove();
        if (!move) continue;
        ShogiViewHighlighting::Arrow arrow = arrowForUsiMove(*move, arrowSide, 0);
        if (pondering) {
            arrow.color = QColor(30, 110, 220, 200);
            arrow.penStyle = Qt::DashLine;
            if (currentSfen.isEmpty()) currentSfen = positionKey + QStringLiteral(" 1");
            m_ponderDescription = tr("先読み：%1を想定").arg(
                KifuPresentation::move(currentSfen, predicted, KifuPresentation::options()));
        }
        arrows.append(arrow);
    }
}

void CandidateArrowPresenter::refresh()
{
    m_refreshTimer.stop();
    if (!m_view) return;
    QList<ShogiViewHighlighting::Arrow> arrows;
    m_ponderDescription.clear();
    const bool considering = considerationActive();
    auto* board = m_view->board();
    if (board) {
        const bool needJoseki = wantsJosekiArrows();
        const bool needEngine = considering ? wantsConsiderationArrows() : wantsMatchArrows();
        if (needJoseki || needEngine) {
            const Position& pos = board->position();
            const Turn side = board->currentPlayer();
            const QString positionKey = pos.sideToMove() == side
                ? pos.positionKey()
                : [&]() {
                      Position adjusted = pos;
                      adjusted.setSideToMove(side);
                      return adjusted.positionKey();
                  }();
            // 定跡手の矢印はエンジンの矢印の下に描く（先に足す）。定跡は手数違いの登録を区別するので手数付きで引く
            if (needJoseki) {
                appendJosekiArrows(arrows, positionKey + QLatin1Char(' ') + QString::number(pos.moveNumber()), side);
            }
            if (needEngine) {
                if (considering) appendConsiderationArrows(arrows, positionKey, side);
                else appendMatchArrows(arrows, pos, positionKey, side);
            }
        }
    }
    if (!arrows.isEmpty() || m_lastArrowsNonEmpty) {
        m_view->highlighting()->setArrows(arrows);
        m_lastArrowsNonEmpty = !arrows.isEmpty();
    }
    if (!m_lastEmittedDisplayValid || m_lastEmittedConsiderationActive != considering
        || m_lastEmittedPonderDescription != m_ponderDescription) {
        m_lastEmittedDisplayValid = true;
        m_lastEmittedConsiderationActive = considering;
        m_lastEmittedPonderDescription = m_ponderDescription;
        emit displayStateChanged(considering, m_ponderDescription);
    }
}
