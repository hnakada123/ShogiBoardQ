#ifndef TSUMEMATEENGINE_H
#define TSUMEMATEENGINE_H

/// @file tsumemateengine.h
/// @brief 最短手数を確認できる詰み探索エンジン（KomoringHeights）で詰みを判定するクラスの定義

#include "engineoption.h"
#include "tsumeevaluation.h"

#include <QList>
#include <QObject>
#include <QPair>
#include <QString>

#include <functional>
#include <optional>

class TsumeMateEngineClient;
struct MateAnswer;

/**
 * @brief 攻方手番の go mate のみを実行する。中断時の不完全な最短探索結果は採用しない。
 *
 * 実際のエンジン状態機械・オプション適用・最短手数対応チェック・タイムアウト後のソフト復旧は
 * TsumeMateEngineClient へ委譲する薄いファサード。
 */
class TsumeMateEngine : public QObject
{
    Q_OBJECT
public:
    explicit TsumeMateEngine(QObject* parent = nullptr);
    ~TsumeMateEngine() override;
    void setExecutable(const QString& path);
    void search(const QString& sfen, int milliseconds);
    void cancel();

    /// 最短手数の確認に必要で、この接続に限って指定するオプション
    static QList<QPair<QString, QString>> requiredOptions();
    /// 最短手数を確認できるエンジンか
    static bool canVerifyShortestMate(const std::function<std::optional<EngineOption>(const QString&)>& lookup);
    /// 登録エンジンの保存済みのオプションで判定する（問題一覧の判定エンジンの候補を絞る）
    static bool canVerifyShortestMate(const QList<EngineOption>& options);

signals:
    void finished(const TsumeEvaluation& result);

private slots:
    void onClientReady();
    void onClientAnswered(const MateAnswer& answer, qint64 elapsedMs);
    void onClientUnsupported();
    void onClientShortestMateUnsupported();
    void onClientTimedOut();
    void onClientError(const QString& message, bool duringStartup);

private:
    void beginSearch();
    void deliverResult(const TsumeEvaluation& result);
    void fail(const QString& message);

    TsumeMateEngineClient* m_client = nullptr;  ///< QObject parent 所有
    QString m_executable;
    QString m_sfen;
    int m_milliseconds = 5000;
    bool m_searching = false;
};

#endif
