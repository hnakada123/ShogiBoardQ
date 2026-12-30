#ifndef THINKINGCONCEALPRESENTER_H
#define THINKINGCONCEALPRESENTER_H

/// @file thinkingconcealpresenter.h
/// @brief 「対局中は形勢と読みを隠す」の表示

#include <QList>
#include <QObject>
#include <functional>

class AppActivityState;
class CandidateArrowPresenter;
class ConcealCover;
class QWidget;

/**
 * @brief 形勢と読みを出すパネルを、隠すと決めた対局の間だけ覆う
 *
 * 決めるのは対局の条件（Hooks::hidesThinking）と動作状態だけ。終局・中断すると覆いを外し、
 * 対局中に届いていた読みとグラフがそのまま見える。盤の矢印は CandidateArrowPresenter に出さないよう頼む。
 */
class ThinkingConcealPresenter : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        const AppActivityState* activity = nullptr;     ///< 対局中か（必須）
        CandidateArrowPresenter* arrows = nullptr;      ///< 盤の矢印（必須）
        QList<QWidget*> panels;                         ///< 覆うパネル（思考・評価値グラフ）
    };

    struct Hooks {
        std::function<bool()> hidesThinking;            ///< 今の対局の条件が「形勢と読みを隠す」か（必須）
    };

    ThinkingConcealPresenter(const Deps& deps, const Hooks& hooks, QObject* parent = nullptr);

    bool isConcealing() const { return m_concealing; }

private slots:
    void update();

private:
    Deps m_deps;
    Hooks m_hooks;
    QList<ConcealCover*> m_covers;   ///< 各パネルが所有
    bool m_concealing = false;
};

#endif // THINKINGCONCEALPRESENTER_H
