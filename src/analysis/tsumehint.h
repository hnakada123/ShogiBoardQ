#ifndef TSUMEHINT_H
#define TSUMEHINT_H

/// @file tsumehint.h
/// @brief 詰将棋対局のヒント（攻め方の手番の局面で、詰ませるために指す手）

#include "tsumeevaluation.h"

#include <QObject>
#include <QString>

#include <optional>

class TsumeAnalysisService;
class TsumePositionAnalyzer;
class TsumeProgressStore;

/**
 * @brief 詰将棋対局の「ヒント」: 攻め方の手番の局面から、詰ませるために指す手（最短の詰みの1手目）を求める
 *
 * 分かっている手順（正解手順）の上なら、探さずにその手順の次の手を使う（request の known）。
 * 手順を外れた局面（別解の途中）では、DetailLevel::FirstMove で初手のみを高速に求める。
 */
class TsumeHint : public QObject
{
    Q_OBJECT
public:
    enum class State {
        Idle,       ///< ヒントを出していない
        Searching,  ///< 詰み手順を求めている
        Shown,      ///< 手が分かった（move()）
        Failed,     ///< 求められなかった（detail()）
    };

    explicit TsumeHint(QObject* parent = nullptr);
    explicit TsumeHint(TsumeAnalysisService* sharedService, QObject* parent = nullptr);

    /// 共有解析サービスを設定する（nullptr なら独立サービス）
    void setSharedService(TsumeAnalysisService* sharedService);

    /// 判定器（登録した詰将棋エンジンか内蔵の判定）と、結果のキャッシュ（省略可）
    void configure(const QString& enginePath, TsumeProgressStore* store);
    /// 攻め方の手番の局面 sfen のヒントを求める。known（分かっている手順の次の手）があれば探さずに使う
    void request(const QString& sfen, const std::optional<QString>& known, int milliseconds);
    /// ヒントをやめる（求めている途中ならやめる）
    void clear();

    State state() const { return m_state; }
    /// ヒントの手（USI。Shown のときだけ）
    const QString& move() const { return m_move; }
    /// 求められなかった理由（Failed のとき。空のこともある）
    const QString& detail() const { return m_detail; }

signals:
    /// 状態・手が変わった
    void changed();

private slots:
    void evaluated(const TsumeEvaluation& result);

private:
    void setState(State state);

    TsumePositionAnalyzer* m_analyzer = nullptr;
    State m_state = State::Idle;
    QString m_move;
    QString m_detail;
};

#endif
