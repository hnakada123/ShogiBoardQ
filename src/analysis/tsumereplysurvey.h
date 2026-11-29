#ifndef TSUMEREPLYSURVEY_H
#define TSUMEREPLYSURVEY_H

/// @file tsumereplysurvey.h
/// @brief 詰将棋対局の「応手の一覧」: 玉方の手番の局面で指せる応手をすべて並べ、それぞれの後の詰みを確かめる

#include "tsumeevaluation.h"
#include <QHash>
#include <QList>
#include <QObject>
#include <optional>

class TsumePositionAnalyzer;
class TsumeProgressStore;

/**
 * @brief 玉方の手番の局面の、すべての応手と、応手の後の局面（攻め方の手番）の詰みまでの手順
 *
 * 応手の後の局面は、対局と同じ判定器（TsumePositionAnalyzer）で1つずつ順に確かめる。結果は局面ごとに覚え、
 * 別の局面へ移ってから戻っても確かめ直さない（問題を替える configure で忘れる）。
 * 結果の分かっている応手（表示中の手順の応手）は、渡された結果を使って確かめない。
 */
class TsumeReplySurvey : public QObject
{
    Q_OBJECT
public:
    /// 応手1つ
    struct Entry {
        enum class State {
            Checking,  ///< まだ確かめていない・確かめている
            Mate,      ///< 応手の後に詰む
            NoMate,    ///< 応手の後に詰まない
            Unknown,   ///< 判定時間内に確かめられなかった
        };
        QString move;          ///< 応手（USI）
        QString sfen;          ///< 応手の後の局面（攻め方の手番）
        State state = State::Checking;
        int plies = 0;         ///< Mate: 応手の後の、詰みまでの手数
        QStringList line;      ///< Mate: sfen からの詰みまでの手順
        QString mateSfen;      ///< Mate: 詰んだ局面
        int surplus = 0;       ///< Mate: 詰んだときに攻め方に残る持ち駒の枚数（駒余り）
        QString detail;        ///< Unknown: 確かめられなかった理由
        int triedMs = 0;       ///< Unknown: 確かめたときの判定時間
        /// 確かめた結果（Mate・NoMate のときだけ。TsumeLineReplay::playReply に渡せる形）
        std::optional<TsumeEvaluation> evaluation() const;
    };

    explicit TsumeReplySurvey(QObject* parent = nullptr);
    /// 判定器を設定し、覚えた結果を忘れる（問題を替えたとき）
    void configure(const QString& enginePath, TsumeProgressStore* store);
    /**
     * @brief 玉方の手番の局面 sfen の応手をすべて並べ、まだ結果のない応手を順に確かめる
     * @param knownMove・known 結果の分かっている応手とその結果（表示中の手順の応手）。確かめずにこれを使う
     *
     * 判定時間内に確かめられなかった応手は、前より長い判定時間で頼まれたら確かめ直す。
     */
    void survey(const QString& sfen, int milliseconds, const QString& knownMove = {},
                const std::optional<TsumeEvaluation>& known = std::nullopt);
    /// 確かめるのをやめる（確かめた結果は覚えておき、同じ局面を頼まれたら続きから確かめる）
    void cancel();

    /// 並べている局面（survey で頼んだ局面。まだ頼んでいなければ空）
    QString position() const { return m_sfen; }
    /// 確かめている応手がある
    bool checking() const { return m_checking >= 0; }
    /// 並べている局面の応手のうち、確かめ終えた数
    int checkedCount() const;
    /// 並べている局面の応手。確かめ終えたら長く粘る順（詰まない応手・詰みまでの手数の長い応手・詰んだときに
    /// 残る持ち駒の少ない応手が先）、確かめている間は手を生成した順
    QList<Entry> entries() const;
    /// 局面 sfen で応手 move を指した後の結果（覚えていなければ nullopt）
    std::optional<TsumeEvaluation> result(const QString& sfen, const QString& move) const;

signals:
    /// 並べている局面・応手の結果が変わった
    void changed();

private slots:
    void evaluationFinished(const TsumeEvaluation& result);

private:
    void checkNext();
    static void record(Entry& entry, const TsumeEvaluation& result, int milliseconds);
    static QList<Entry> listReplies(const QString& sfen);

    TsumePositionAnalyzer* m_analyzer = nullptr;
    QString m_sfen;
    int m_milliseconds = 0;
    int m_checking = -1;                    ///< 確かめている応手（m_memory[m_sfen] の添字）
    QHash<QString, QList<Entry>> m_memory;  ///< 局面ごとの応手（生成した順）
};

#endif
