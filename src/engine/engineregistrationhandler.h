#ifndef ENGINEREGISTRATIONHANDLER_H
#define ENGINEREGISTRATIONHANDLER_H

/// @file engineregistrationhandler.h
/// @brief エンジン登録ハンドラクラスの定義（エンジンの起動・USI オプションの読み取り・設定の保存）

#include <QObject>
#include <QSet>
#include "engineoption.h"
#include "registeredengines.h"
#include "usiprotocolmachine.h"

class UsiEngineSession;

/// エンジン登録の実行処理を担当するハンドラ
///
/// エンジンを UsiEngineSession で起動し（メインスレッドで非同期に usi〜usiok を待つ）、
/// 報告された USI オプションを読んで、登録一覧と設定ファイルに保存する。
class EngineRegistrationHandler : public QObject
{
    Q_OBJECT

#ifdef SHOGIBOARDQ_TESTING
    /// テスト専用: tst_engineregistrationhandler.cpp がオプション解析結果を直接検証する
    friend class TestEngineRegistrationHandler;
#endif

public:
    explicit EngineRegistrationHandler(QObject *parent = nullptr);
    ~EngineRegistrationHandler() override;

    /// 設定ファイルからエンジンリストを読み込む
    void loadEnginesFromSettings();

    /// 登録エンジンの一覧（正本。画面の一覧は enginesChanged で作り直す。同じ実行ファイルの検索は findByPath）
    const RegisteredEngines& engines() const { return m_engines; }

    /// エンジン登録を始める（起動して usi〜usiok で名前とオプションを聞く。結果はシグナルで知らせる）。
    /// ファイルが無い・実行できない・同じ実行ファイルを登録済みなら、起動せずに errorOccurred で断る
    void startRegistration(const QString& filePath);

    /// 進行中の登録処理をキャンセルする
    void cancelRegistration();

    /// 指定インデックスのエンジンを削除し設定を更新する
    void removeEngineAt(int index);

    /// 位置 from のエンジンを位置 to へ動かして保存する（各画面のエンジンの一覧はこの順に並ぶ）
    void moveEngine(int from, int to);

    /// 位置 index のエンジンの実行ファイルを指定し直して保存する（移動・削除した実行ファイルの場所を直す。
    /// 名前・作者・思考設定はそのまま）。ファイルが実行できない・別の登録と同じ実行ファイルなら errorOccurred で断る
    bool relocateEngine(int index, const QString& filePath);

    /// 実行ファイルがあり、実行できるか（登録・指定し直しの検査と、画面の「見つかりません」の印で共通）
    static bool isRunnableFile(const QString& filePath);

    /// 登録処理が進行中かどうかを返す
    bool isRegistrationInProgress() const;

signals:
    /// 登録エンジンの一覧が変わった（読み込み・登録・削除）
    void enginesChanged();
    /// エンジン登録が完了したとき（一覧は先に enginesChanged で知らせる）
    void engineRegistered(const QString& engineName);

    /// エラーが発生したとき
    void errorOccurred(const QString& message);

    /// 登録処理の進行状態が変化したとき
    void registrationInProgressChanged(bool inProgress);

private slots:
    void onProbeReady();
    void onProbeError(const QString& message);

private:
    /// エンジンが報告した名前・作者・解析済みオプションで登録する
    void registerEngine(const QString& engineName, const QString& engineAuthor,
                        const QList<UsiProtocolMachine::ReportedOptionEntry>& optionEntries);
    /// テスト互換口: オプション行文字列から解析して登録する
    void registerEngine(const QString& engineName, const QString& engineAuthor, const QStringList& optionLines);
    void setRegistrationInProgress(bool inProgress);

    // USIプロトコル解析・検証
    void collectValidatedOptions(const QList<UsiProtocolMachine::ReportedOptionEntry>& entries);
    void appendValidatedOption(const UsiProtocolMachine::ReportedOptionEntry& entry, QSet<QString>& seenNames);
    void parseOptionLine(const QString& line);
    void addOption(const QString& name, const QString& type, const QString& defaultValue,
                   const QString& min, const QString& max, const QString& currentValue);

    // エラー設定＋シグナル送出
    void setError(const QString& message);

    UsiEngineSession* m_probe = nullptr;   ///< 登録するエンジンへの接続（QObject parent 所有）
    bool m_registrationInProgress = false;

    // 状態
    bool m_errorOccurred = false;
    QString m_fileName;
    QString m_engineIdName;
    QString m_engineIdAuthor;
    RegisteredEngines m_engines;
    QList<EngineOption> m_engineOptions;
};

#endif // ENGINEREGISTRATIONHANDLER_H
