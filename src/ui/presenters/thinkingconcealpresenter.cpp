/// @file thinkingconcealpresenter.cpp
/// @brief 「対局中は形勢と読みを隠す」の表示の実装

#include "thinkingconcealpresenter.h"

#include "appactivitystate.h"
#include "candidatearrowpresenter.h"
#include "concealcover.h"

ThinkingConcealPresenter::ThinkingConcealPresenter(const Deps& deps, const Hooks& hooks, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
    , m_hooks(hooks)
{
    Q_ASSERT(m_deps.activity && m_deps.arrows && m_hooks.hidesThinking);
    for (QWidget* panel : std::as_const(m_deps.panels))
        m_covers.append(new ConcealCover(tr("対局中は形勢と読みを隠しています。終局すると見られます。"), panel));
    connect(m_deps.activity, &AppActivityState::changed, this, &ThinkingConcealPresenter::update);
}

void ThinkingConcealPresenter::update()
{
    const bool concealing = m_deps.activity->is(AppActivityState::Activity::DuringGame)
        && m_hooks.hidesThinking();
    if (concealing == m_concealing) return;
    m_concealing = concealing;
    for (ConcealCover* cover : std::as_const(m_covers)) cover->setConcealed(concealing);
    m_deps.arrows->setMatchArrowsConcealed(concealing);
}
