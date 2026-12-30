/// @file gameresultpresenter.cpp
/// @brief 終局の結果の表示の実装

#include "gameresultpresenter.h"

#include <QDockWidget>

#include "gameresultpanel.h"
#include "kifudocument.h"

GameResultPresenter::GameResultPresenter(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.panel && m_deps.document);
    connect(m_deps.document, &KifuDocument::replaced, this, &GameResultPresenter::clear);
}

bool GameResultPresenter::present(const GameResultContent& content)
{
    // 棋譜欄のドックを閉じていれば出す所が無い。ほかのドックの裏に回っていれば前に出す
    QWidget* pane = m_deps.panel->parentWidget();
    if (!pane || !pane->isVisible()) return false;
    for (QWidget* widget = pane; widget; widget = widget->parentWidget()) {
        if (auto* dock = qobject_cast<QDockWidget*>(widget)) {
            dock->raise();
            break;
        }
    }
    updateSavedState();
    m_deps.panel->showResult(content);
    return true;
}

void GameResultPresenter::clear()
{
    m_deps.panel->hide();
}

void GameResultPresenter::updateSavedState()
{
    const bool saved = !m_deps.document->filePath().isEmpty() && !m_deps.document->isModified();
    m_deps.panel->setSavedPath(saved ? m_deps.document->filePath() : QString());
}
