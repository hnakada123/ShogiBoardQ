#ifndef MATCHRECORDSESSION_H
#define MATCHRECORDSESSION_H

/// @file matchrecordsession.h
/// @brief ローカル・CSA・P2P の全対局で共用する棋譜の受け手（MatchRecordSink）

#include <QObject>
#include <QString>

#include "matchautosave.h"
#include "matchrecordsink.h"
#include "startoptions.h"

class KifuDocument;
class KifuFileController;
class LiveGameSession;
class PendingDocumentEditors;
class SessionResetCoordinator;

/**
 * @brief ローカル対局・CSA通信対局・P2P対局で共用する棋譜の受け手（MatchRecordSink 実装）
 *
 * 対局の種類（ローカル・CSA・P2P）に依存せず、対局開始時の棋譜生成（beginRecord）、
 * 指し手・終局行の追記（appendRecord）、待ったの巻き戻し（undoRecords）、
 * 終局時の棋譜確定・終了時刻記録・自動保存（finishRecord）を担当する。
 *
 * 対局の種類ごとに違うのは始め方だけで、通信対局は新しい棋譜（beginRecord）、ローカル対局は表示中の局面から
 * 続ける場合（beginRecordFrom）と中断した対局の再開（resumeRecord）もある。どれもここだけが棋譜に書く。
 *
 * 投了・中断・即指し・入玉宣言などのチャネル経由ユーザー操作は MatchCommandController が担当し、
 * ローカル対局固有の開始ダイアログ・連続対局・中断再開・待った UI は LocalGameUiController が担当する。
 */
class MatchRecordSession : public QObject, public MatchRecordSink
{
    Q_OBJECT

public:
    struct Deps {
        SessionResetCoordinator* reset = nullptr;           ///< 棋譜と表示の作り直し（対局の記録を始めるときに使う）
        LiveGameSession* liveSession = nullptr;             ///< 対局の手順の書き先（必須）
        KifuDocument* document = nullptr;                   ///< 棋譜の文書（必須）
        KifuFileController* kifuFileController = nullptr;   ///< 終局時の自動保存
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
    bool usesHandicapNames() const override;

    // --- ローカル対局だけの始め方（表示中の局面から続ける・中断した対局を再開する） ---
    /// 棋譜を preparation の局面に整えて、対局の記録を始める（start.startSfen は使わない）。
    /// 始める局面のノードがもう無ければ、何も変えずに false
    bool beginRecordFrom(const GameStartPreparation& preparation, const MatchRecordStart& start);
    /// 中断の行 terminalNodeId を消して、記録を続ける。その行がもう無ければ、何も変えずに false
    bool resumeRecord(int terminalNodeId);
    /// 始めた記録をやめる（書いた手は棋譜に残る）
    void abandonRecord();

signals:
    /// 対局（ローカル・通信・P2P）で指された手を棋譜に書いた（sfen は指す前の局面）
    void gameMoveRecorded(const QString& sfen, const QString& usiMove);

private:
    /// 読み込んだ棋譜の途中から続けた対局の対局者・開始日時・持ち時間を、分岐の最初の手のメモにする
    void noteContinuedMatch(const MatchPlayers& players, const TimeControl& timeControl);

    Deps m_deps;
    MatchAutoSave m_autoSave; ///< 進行中の対局の自動保存設定
};

#endif // MATCHRECORDSESSION_H
