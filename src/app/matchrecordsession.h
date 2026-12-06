#ifndef MATCHRECORDSESSION_H
#define MATCHRECORDSESSION_H

/// @file matchrecordsession.h
/// @brief ローカル・CSA・P2P の全対局で共用する棋譜の受け手（MatchRecordSink）と、チャネル経由の共通操作

#include <QObject>
#include <QString>

#include "matchautosave.h"
#include "matchrecordsink.h"

class GameChannels;
class KifuDocument;
class KifuFileController;
class LiveGameSession;
class NyugyokuDeclarationHandler;
class PendingDocumentEditors;
class QWidget;
class SessionResetCoordinator;

/**
 * @brief ローカル対局・CSA通信対局・P2P対局で共用する棋譜の受け手と共通操作の窓口
 *
 * 対局の種類（ローカル・CSA・P2P）に依存せず、以下を担当する:
 * - MatchRecordSink 実装: 対局開始時の棋譜生成（beginRecord）、指し手・終局行の追記（appendRecord）、
 *   待ったの巻き戻し（undoRecords）、終局時の棋譜確定・終了時刻記録・自動保存（finishRecord）
 * - GameChannels 経由の共通操作: 投了（resign）、中断（breakOff）、即指し（makeEngineMoveNow）、
 *   入玉宣言（declareNyugyoku）、「新規」時の各チャネル後始末（abandonChannels）
 *
 * ローカル対局固有の開始ダイアログ・連続対局・中断再開・待った UI は LocalGameUiController が担当する。
 */
class MatchRecordSession : public QObject, public MatchRecordSink
{
    Q_OBJECT

public:
    struct Deps {
        GameChannels* channels = nullptr;                   ///< 投了・中断・即指し・入玉宣言・新規後始末の送り先（記録専用テストでは省略可）
        SessionResetCoordinator* reset = nullptr;           ///< 棋譜と表示の作り直し（beginRecord で使用）
        LiveGameSession* liveSession = nullptr;             ///< 対局の手順の書き先（必須）
        KifuDocument* document = nullptr;                   ///< 棋譜の文書（必須）
        KifuFileController* kifuFileController = nullptr;   ///< 終局時の自動保存
        QWidget* parentWidget = nullptr;                    ///< 投了時の案内ダイアログの親
        NyugyokuDeclarationHandler* nyugyoku = nullptr;     ///< 利用者の入玉宣言
        const PendingDocumentEditors* pendingEditors = nullptr;  ///< 対局開始前に未確定の画面入力を確定する
    };

    explicit MatchRecordSession(const Deps& deps, QObject* parent = nullptr);
    ~MatchRecordSession() override;

    // --- MatchRecordSink（ローカル・CSA・P2P 共通の棋譜） ---
    void beginRecord(const MatchRecordStart& start) override;
    bool canAppendRecord() const override;
    void appendRecord(const RecordEntry& entry) override;
    bool canUndoRecords(int count) const override;
    void undoRecords(int count) override;
    void finishRecord(bool autoSave) override;

    /// ローカル対局の開始時に、文書へ対局者・持ち時間・開始日時を記録し自動保存先を覚える
    void beginMatchRecord(const MatchPlayers& players, const TimeControl& timeControl,
                          bool continuesRecord, const MatchAutoSave& autoSave);

signals:
    /// 対局（ローカル・通信・P2P）で指された手を棋譜に書いた（sfen は指す前の局面）
    void gameMoveRecorded(const QString& sfen, const QString& usiMove);

public slots:
    // --- 全対局共通のチャネル経由操作 ---
    void resign();
    void breakOff();
    void makeEngineMoveNow();
    void declareNyugyoku();
    /// 「新規」時の各チャネル後始末（CSA の切断・ローカルの終局状態解除など）
    void abandonChannels();

private:
    /// 読み込んだ棋譜の途中から続けた対局の対局者・開始日時・持ち時間を、分岐の最初の手のメモにする
    void noteContinuedMatch(const MatchPlayers& players, const TimeControl& timeControl);

    Deps m_deps;
    MatchAutoSave m_autoSave; ///< 進行中の対局の自動保存設定
};

#endif // MATCHRECORDSESSION_H
