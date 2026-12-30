#ifndef TSUMECOLLECTIONSESSION_H
#define TSUMECOLLECTIONSESSION_H

/// @file tsumecollectionsession.h
/// @brief 開いている詰将棋の局面集（問題・挑戦状況・絞り込み・手数の判定）

#include <QDate>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QTimer>
#include <array>
#include <memory>
#include <optional>

#include "engineentry.h"
#include "positioncollectionfile.h"
#include "threadtypes.h"
#include "tsumeanalysisservice.h"
#include "tsumecollection.h"
#include "tsumeevaluation.h"
#include "tsumeevaluationcache.h"
#include "tsumeprogressrepository.h"

/**
 * @brief 詰将棋問題一覧で開いている局面集
 *
 * 局面集の問題と局面の識別子、挑戦・正答の履歴（TsumeProgressRepository）、解析キャッシュ（TsumeEvaluationCache）、
 * 手数の判定結果を持つ。手数の判定は頼まれた問題を待ち行列に積み、1問ずつ TsumeAnalysisService で判定する。
 * 画面（カード・ページの部品）は扱わない。
 */
class TsumeCollectionSession : public QObject
{
    Q_OBJECT

public:
    /// 挑戦状況での絞り込み（問題一覧のコンボの並び）
    enum class Filter { All, Unattempted, Unsolved, Solved };

    /// 表示するページの範囲（絞り込んだ問題の並びの [begin, end)）
    struct Page {
        int count = 0;   ///< 絞り込んだ問題の数
        int pages = 1;   ///< ページ数（問題がなくても1）
        int begin = 0;
        int end = 0;
    };

    explicit TsumeCollectionSession(QObject* parent = nullptr);
    TsumeCollectionSession(TsumeAnalysisService* sharedService, QObject* parent = nullptr);
    ~TsumeCollectionSession() override;

    // --- 局面集 ---

    /// 局面集のファイルを読む。読めなければ errorMessage に理由（形式が不正な行は invalidLines）
    bool load(const QString& path, QString* errorMessage, QList<int>* invalidLines);

    /// 局面集ファイルを読んだ結果（readFile は UI に触らないので別スレッドで呼べる。apply で画面に載せる）
    struct ReadFile {
        QString path;
        PositionCollectionFile::File file;
        TsumeCollection::Result parsed;
    };
    /// cancel が true になったら、読みかけの局面を捨てて戻る（結果は使わない）
    static ReadFile readFile(const QString& path, const CancelFlag& cancel = {});
    bool apply(const ReadFile& read, QString* errorMessage, QList<int>* invalidLines);
    const QString& filePath() const { return m_file; }
    int problemCount() const { return static_cast<int>(m_problems.size()); }
    const TsumeProblem& problem(int index) const { return m_problems.at(index); }
    /// 挑戦・正答の履歴と解析キャッシュ（詰将棋対局でも使う）
    TsumeProgressRepository* repository() const { return m_repository.get(); }
    TsumeEvaluationCache* evaluationCache() const { return m_cache.get(); }

    // --- 挑戦状況 ---

    TsumeProgressRepository::Progress progress(int index) const;
    /// 履歴を読み直す（対局から戻ったとき）
    void refreshProgress();
    /// 指定した問題の履歴だけを読み直す（対局から戻ったときの局所更新）
    void refreshProgress(const QList<int>& indexes);
    /// 履歴を消す（この局面集の問題だけか、すべての局面集）
    bool resetProgress(bool allCollections);
    /// 絞り込んだ問題の添字（局面集の並び）
    QList<int> filtered(Filter filter) const;
    /// 絞り込みごとの問題の数（Filter の並び）
    std::array<int, 4> filterCounts() const;
    /// 最後に挑戦した問題（無ければ -1）
    int lastAttempted() const;
    /// 続きから解く問題: 最後に挑戦した問題が解けていなければその問題、解けていれば、その後（末尾まで来たら先頭から）の
    /// まだ解けていない問題。全部解けていれば -1
    int resumeIndex() const;
    /// 今日の詰将棋（この問題集から日付で決まる kDailyProblems 問。前の日までに正答した問題は選ばない）
    static constexpr int kDailyProblems = 5;
    struct Daily {
        QList<int> problems;     ///< 今日の問題（問題集の並び）
        QList<int> remaining;    ///< そのうち、今日まだ正答していない問題
        int averageSec = 0;      ///< 今日の問題を解くのにかかった時間の平均（まだ解いていなければ 0）
        int streakDays = 0;      ///< 1題でも正答した日が続いている日数（ほかの問題集で解いた日も数える）
    };
    Daily daily(QDate today) const;
    /// count 問を pageSize 問ずつに分けたときの pageNumber ページ目（1 始まり）
    static Page page(int count, int pageSize, int pageNumber);

    // --- 手数の判定 ---

    /// 長手数の判定に使える登録エンジン（最短手数を確認できるオプションを持つもの）か
    static bool isMateEngine(const EngineEntry& engine);

    /// 判定に使うエンジン（空なら内蔵の判定）。判定結果は消す
    void setEngine(const QString& enginePath);
    bool usesEngine() const { return !m_enginePath.isEmpty(); }
    void setTimeoutMs(int milliseconds) { m_timeoutMs = milliseconds; }
    /// 結果のない問題を判定する（判定済みのキャッシュがあれば使う）
    void evaluate(const QList<int>& indexes);
    /// キャッシュを消して判定し直す
    void reevaluate(const QList<int>& indexes);
    /// 待ち行列と判定中の判定をやめる
    void cancelEvaluation();
    /// 止めている間は判定しない（詰将棋対局の間）
    void setPaused(bool paused);
    bool isPending(int index) const { return m_pending == index; }
    std::optional<TsumeEvaluation> result(int index) const;
    /// 結果を忘れる（対局で判定し直したかもしれない問題）
    void forgetResults(const QList<int>& indexes);

signals:
    /// 判定中の問題か判定の結果が一括で変わった（エンジン切替・再判定など）
    void evaluationChanged();
    /// 単一の問題（index）の判定中状態または判定結果が変わった
    void evaluationItemChanged(int index);

private slots:
    void evaluateNext();
    void onRepositoryProgressChanged(const QString& id);
    void onRepositoryProgressReset();

private:
    static bool matches(Filter filter, const TsumeProgressRepository::Progress& progress);
    void onEvaluated(const TsumeEvaluation& result);

    std::unique_ptr<TsumeProgressRepository> m_repository;
    std::unique_ptr<TsumeEvaluationCache> m_cache;
    TsumeAnalysisService* m_ownedService = nullptr; ///< 単体生成時のみ生成（QObject parent 所有）
    QPointer<TsumeAnalysisService> m_service;
    TsumeAnalysisService::AnalysisHandle m_handle;
    QString m_file;
    QList<TsumeProblem> m_problems;
    QStringList m_ids;  ///< m_problems と同じ並びの局面の識別子
    QSet<QString> m_idSet; ///< m_ids の O(1) 存在判定用集合
    QHash<QString, TsumeProgressRepository::Progress> m_progress;
    QHash<QString, TsumeEvaluation> m_results;  ///< 局面の識別子ごとの判定結果
    QList<int> m_queue;
    QSet<int> m_queuedSet; ///< m_queue の O(1) 重複判定用集合
    QTimer m_evaluationTimer;
    QString m_enginePath;
    int m_timeoutMs = 10000;
    int m_pending = -1;
    bool m_paused = false;
};

#endif // TSUMECOLLECTIONSESSION_H
