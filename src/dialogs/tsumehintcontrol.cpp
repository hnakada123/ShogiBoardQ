#include "tsumehintcontrol.h"
#include "boardcoordinates.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"
#include "tsumegamesession.h"
#include "tsumehint.h"
#include "usimove.h"

#include <QPushButton>

TsumeHintControl::TsumeHintControl(TsumeGameSession* session, ShogiView* view, QWidget* parent)
    : QStackedWidget(parent)
    , m_session(session)
    , m_view(view)
    , m_hint(new TsumeHint(this))
    , m_show(new QPushButton(tr("ヒント"), this))
    , m_clear(new QPushButton(tr("ヒント解除"), this))
{
    m_show->setObjectName(QStringLiteral("tsumeHint"));
    m_show->setToolTip(tr("今の局面から詰ませるために指す駒を光らせます。指すと光るのをやめます。"));
    m_clear->setObjectName(QStringLiteral("tsumeHintClear"));
    for (auto* button : {m_show, m_clear}) {
        button->setAutoDefault(false);
        addWidget(button);
    }
    connect(m_show, &QPushButton::clicked, this, &TsumeHintControl::request);
    connect(m_clear, &QPushButton::clicked, m_hint, &TsumeHint::clear);
    connect(m_hint, &TsumeHint::changed, this, &TsumeHintControl::onHintChanged);
}

void TsumeHintControl::configure(const QString& enginePath, TsumeProgressStore* store)
{
    m_hint->configure(enginePath, store);
}

void TsumeHintControl::setAvailable(bool available)
{
    m_show->setEnabled(available);
}

void TsumeHintControl::clear()
{
    m_hint->clear();
}

void TsumeHintControl::request()
{
    if (m_session->state() != TsumeGameSession::State::Ready) return;
    // 正解手順の上なら手順の次の手、外れていれば（別解の途中）今の局面の詰み手順の1手目
    m_hint->request(m_session->sfen(), m_session->knownNextMove(), m_timeLimit);
}

void TsumeHintControl::onHintChanged()
{
    const TsumeHint::State state = m_hint->state();
    QList<QPoint> squares;
    const std::optional<UsiMove> move = state == TsumeHint::State::Shown ? UsiMove::parse(m_hint->move()) : std::nullopt;
    if (move) squares.append(BoardCoordinates::fromSquare(*move, m_session->attackerIsBlack() ? Turn::Black : Turn::White));
    m_view->highlighting()->setHighlights(BoardHighlightLayer::Hint, squares);
    // 求めている間と光らせている間は「ヒント解除」（求めるのもやめられる）
    setCurrentWidget(state == TsumeHint::State::Searching || state == TsumeHint::State::Shown ? m_clear : m_show);
    emit changed();
}

QString TsumeHintControl::statusText() const
{
    switch (m_hint->state()) {
    case TsumeHint::State::Idle: return {};
    case TsumeHint::State::Searching: return QLatin1Char('\n') + tr("ヒントを探しています…");
    case TsumeHint::State::Shown: {
        const std::optional<UsiMove> move = UsiMove::parse(m_hint->move());
        return QLatin1Char('\n') + (move && move->isDrop() ? tr("ヒント: 光っている持ち駒を打ちます。")
                                                          : tr("ヒント: 光っている駒を動かします。"));
    }
    case TsumeHint::State::Failed: {
        QString text = QLatin1Char('\n') + tr("ヒントを見つけられませんでした。判定時間を増やして、もう一度「ヒント」を押してください。");
        if (!m_hint->detail().isEmpty()) text += QLatin1Char('\n') + m_hint->detail();
        return text;
    }
    }
    return {};
}
