#ifndef JOSEKIDEVIATIONANALYZER_H
#define JOSEKIDEVIATIONANALYZER_H

/// @file josekideviationanalyzer.h
/// @brief 定跡学習ドリルで登録外の手を指したときに内蔵 Shidare で簡易評価・反撃筋を調べる非同期解析器

#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <optional>

#include "engineanalysisrunner.h"
#include "shogitypes.h"
#include "usiscore.h"

class UsiEngineSession;

/**
 * @brief 定跡外の手（OffBook）に対し、着手前・着手後の 2 局面を内蔵 Shidare で短時間探索して
 *        評価値差・元の最善手・相手からの厳しい反撃読み筋（refutationPv）を非同期で返す解析器
 *
 * 1 回のエンジン起動で 2 局面を連続探索して終了する。再実行・キャンセル・破棄時は安全に停止する。
 */
class JosekiDeviationAnalyzer : public QObject
{
    Q_OBJECT

public:
    struct Result {
        QString beforeSfen;
        QString playedMoveUsi;
        QString afterSfen;
        Turn learnerSide = Turn::Black;
        QString bestMoveUsi;              ///< 着手前の最善手（USI。エンジンが投了と答えたら、最後の読み筋の最初の手）
        QStringList bestPv;               ///< 着手前の候補手で始まる合法な読み筋
        UsiScore beforeScore;             ///< 着手前の評価値（学習者視点）
        UsiScore afterScore;              ///< 着手後の評価値（学習者視点）
        std::optional<int> scoreDiffCp;   ///< 学習者視点での評価値変化（after - before。負なら悪化）。詰みは点数で表せないので、両方が cp のときだけ
        /// 良し悪しの判断にだけ使う変化（詰みを、手数の短いほど大きな点数とみなす）。人に見せる数値にはしない
        std::optional<int> comparableChange;
        QStringList refutationPv;         ///< 着手後局面からの相手最善反撃読み筋（USI 列）
        int depth = -1;                   ///< 着手後局面の探索深さ
        QString engineDisplayName;        ///< 表示用エンジン名
    };

    static constexpr int kDefaultThinkMs = 450;
    static constexpr int kMaxRefutationPlies = 8;

    explicit JosekiDeviationAnalyzer(QObject* parent = nullptr);
    ~JosekiDeviationAnalyzer() override;

    /// 内蔵 Shidare（またはテスト用エンジン）が利用可能か
    bool isAvailable() const;
    /// 解析を実行中か
    bool isRunning() const;

    /// 1 局面あたりの探索時間(ms)を設定する（既定 450ms）
    void setThinkMs(int thinkMs);
    /// テスト・カスタム用: 使用するエンジン実行パスを差し替える（空で内蔵 Shidare へ戻す）
    void setEnginePathOverride(const QString& enginePath, const QString& displayName = {});

    /// 着手前局面 beforeSfen と定跡外の手 playedMoveUsi の簡易解析を開始する
    bool start(const QString& beforeSfen, const QString& playedMoveUsi);
    /// 指導対局。試す手が空なら、今の局面だけを調べる
    bool coach(const QString& sfen, const QString& trial = {});
    /// 指導解説用。指定した1手を指した後の相手応手（refutationPv）と評価値だけを調べる
    bool reply(const QString& sfen, const QString& move);
    /// 進行中の解析を取りやめる
    void cancel();

signals:
    void analysisStarted();
    void analysisReady(const JosekiDeviationAnalyzer::Result& result);
    void analysisFailed(const QString& reason);

private slots:
    void onPositionStarted(int ply);
    void onLineUpdated(const UsiInfo& info);
    void onPositionFinished(const PlyAnalysis& analysis, const UsiBestMove& bestMove);
    void onRunnerFinished(bool stopped);
    void onRunnerError(EngineAnalysisRunner::ErrorKind kind, const QString& message);

private:
    enum class Mode { Deviation, Coach, ReplyOnly };
    bool begin(const QString& beforeSfen, const QString& playedMoveUsi, Mode mode);
    static int scoreToComparableCp(const UsiScore& score);
    void resetPendingState();

    UsiEngineSession* m_session = nullptr;
    EngineAnalysisRunner* m_runner = nullptr;
    QString m_enginePathOverride;
    QString m_engineNameOverride;
    int m_thinkMs = kDefaultThinkMs;

    quint64 m_requestId = 0;
    quint64 m_activeRequestId = 0;
    Mode m_mode = Mode::Deviation;
    Result m_pending;
    int m_currentPly = -1;
    QStringList m_latestPv;
    bool m_hasBefore = false;
    bool m_hasAfter = false;
};

Q_DECLARE_METATYPE(JosekiDeviationAnalyzer::Result)

#endif // JOSEKIDEVIATIONANALYZER_H
