/// @file josekibooksession.h
/// @brief 開いている定跡ファイル（データ・ファイルパス・変更状態・最近使ったファイル・読み書き）

#ifndef JOSEKIBOOKSESSION_H
#define JOSEKIBOOKSESSION_H

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <memory>
#include <optional>
#include <variant>

#include "asynctaskrunner.h"
#include "josekibookfile.h"
#include "josekibookview.h"
#include "josekiimport.h"
#include "josekitypes.h"
#include "recentfilelist.h"
#include "threadtypes.h"
#include "usiscore.h"

/// 定跡ファイルを今の定跡に足した結果（ワーカースレッドで作り、メインスレッドで使う値）
struct JosekiBookMergeResult {
    bool success = false;
    bool canceled = false;
    QString errorMessage;
    JosekiBook book;               ///< 足した後の定跡
    JosekiBook::MergeStats stats;
};

/**
 * @brief 定跡ウィンドウで開いている定跡ファイルの状態
 *
 * 定跡データ（インメモリ JosekiBook またはオンザフライ JosekiBookSource の排他的保持）を持ち、
 * ファイルパス・未保存の変更・最近使ったファイル（最大5件）を管理する。
 * 読み込み・保存・マージ・棋譜インポートの非同期実行は AsyncTaskRunner へ一本化し、
 * 画面（メッセージ・カーソル・ボタン）は扱わない。
 */
class JosekiBookSession : public QObject
{
    Q_OBJECT

public:
    static constexpr int kMaxRecentFiles = 5;
    static constexpr int kMaxUndoSteps = 50;
    static constexpr int kMaxFullBookUndoSteps = 5;

    /// 読み書きの最中の処理（読み込み中・保存中・定跡ファイルを足している間は定跡を変えられない）
    enum class Activity { Idle, Loading, Saving, Merging, Importing };
    /// 棋譜から集めた手を登録した結果
    struct ImportStats {
        int added = 0;    ///< 足した定跡手
        int updated = 0;  ///< 出現頻度を増やした定跡手
    };
    /// エンジンの読み筋を登録した結果
    enum class EngineRegistration { Invalid, Added, Updated };

    explicit JosekiBookSession(QObject *parent = nullptr);
    ~JosekiBookSession() override;

    const QString &filePath() const { return m_filePath; }
    bool isModified() const { return m_modified; }
    bool isReadOnly() const { return m_view.isReadOnly(); }
    bool isBusy() const { return m_activity != Activity::Idle; }
    Activity activity() const { return m_activity; }
    /// 定跡を変えられるか（読み書き中・読み取り専用でなく、前回のファイルの読み込みを待っていない）
    bool canEdit() const { return !isBusy() && !isReadOnly() && m_history.deferredLoadPath().isEmpty(); }

    // --- 定跡データの読み取り（すべて JosekiBookView 経由で透過的に参照） ---

    bool isEmpty() const { return m_view.isEmpty(); }
    /// 総局面数（オンザフライ形式で事前に分からない場合は std::nullopt）
    std::optional<int> knownPositionCount() const { return m_view.knownPositionCount(); }
    int positionCount() const { return m_view.positionCount(); }
    /// 局面の定跡手（無ければ空）
    QList<JosekiMove> movesAt(const QString &sfen) const { return m_view.movesAt(sfen); }
    /// 局面の登録の手数付きの SFEN（手数違いの登録があれば sfen と同じ手数のもの、無ければ最初のもの。無ければ空）
    QString registeredSfen(const QString &sfen) const { return m_view.registeredSfen(sfen); }
    /// 局面を登録した手数（ファイルの順。手数違いで別々に登録していれば複数。無ければ空）
    QList<int> registeredPlies(const QString &sfen) const { return m_view.registeredPlies(sfen); }
    /// 1 回の探索で存在・登録 SFEN・登録手数・定跡手一覧をまとめて返す
    JosekiPositionLookup lookupPosition(const QString &sfen) const { return m_view.lookupPosition(sfen); }
    bool hasPosition(const QString &sfen) const { return m_view.contains(sfen); }
    bool hasMove(const QString &sfen, const QString &usiMove) const { return m_view.hasMove(sfen, usiMove); }
    /// 局面の定跡手のうち、やねうら王が先頭に並べる手（JosekiBook::leadingMove。無ければ空）
    QString leadingMove(const QString &sfen) const { return m_view.leadingMove(sfen); }
    /// 今の定跡の読み取りスナップショット（対局・棋譜展開で使う。全件メモリ型・オンザフライ型とも共有）
    JosekiBookView snapshot() const { return m_view; }
    /// 現在の編集可能定跡が使用している情報項目（読取専用時は None）
    JosekiCapabilities usedCapabilities() const;

    // --- 定跡データの変更（変更ありにする。canEdit でなければ何もせずに false・空の結果） ---

    /// 定跡手を足す。同じ指し手があれば置き換える
    bool addMove(const QString &sfen, const JosekiMove &move);
    /// move.move の定跡手の値・コメント（と、Replace なら予想応手）を書き換える。無ければ false
    bool updateMove(const QString &sfen, const JosekiMove &move,
                    JosekiBook::NextMoveUpdate next = JosekiBook::NextMoveUpdate::Replace);
    /// 定跡手を消す。無ければ false
    bool removeMove(const QString &sfen, const QString &usiMove);
    /// 定跡手を index 番目へ移す（JosekiBook::moveTo）。並びが変わったら true
    bool moveMoveTo(const QString &sfen, const QString &usiMove, int index);
    /// 局面の定跡手を key の高い順に並べる（JosekiBook::sortMoves）。並びが変わったら true
    bool sortMoves(const QString &sfen, JosekiBook::SortKey key);
    /// エンジンの読み筋の最初の手を、sfen の局面の定跡手として登録する
    EngineRegistration registerEnginePv(const QString &sfen, const QStringList &pv, const UsiScore &score, int depth);
    /// 定跡の評価値（手番側から見た値）。詰みはやねうら王と同じく ±(32000 − 手数)、評価値が無ければ 0
    static int valueOf(const UsiScore &score);
    /// 棋譜ファイル・フォルダから手を集めて登録する（読むのはワーカースレッド。保存はしない）
    bool startImport(const QStringList &paths, const JosekiImport::Options &options);
    /// 手を集めるのをやめる（読んでいる棋譜1つを読み終えるまでは続く。定跡は変えない）
    void cancelImport();
    /// やめて、ワーカーが終わるまで待つ（ダイアログを閉じるとき）
    void cancelImportAndWait();
    /// 棋譜から集めた手を登録する。保存はしない
    ImportStats importMoves(const QList<JosekiImport::Move> &moves);

    // --- 元に戻す（Undo） ---

    /// 直前の変更を元に戻せるか（読み書き中・読み取り専用では false）
    bool canUndo() const { return !isBusy() && !isReadOnly() && !m_undoStack.isEmpty(); }
    /// 元に戻す対象の変更内容（履歴が空なら空文字列）
    QString undoText() const { return m_undoStack.isEmpty() ? QString() : m_undoStack.constLast().description; }
    /// 直前の変更を元に戻す。戻せたら true
    bool undo();
    /// 連続する変更を 1 回の Undo にまとめる（ネスト可）
    void beginUndoGroup(const QString &description);
    void endUndoGroup();

    // --- 最近使ったファイル ---

    const QStringList &recentFiles() const { return m_history.recentFiles(); }
    void addRecentFile(const QString &filePath);
    void removeRecentFile(const QString &filePath);
    void clearRecentFiles();
    void restore(const QStringList &recentFiles, const QString &lastFilePath, bool deferLoad);
    void restoreSaved();
    bool autoLoadEnabled() const;
    void setAutoLoadEnabled(bool enabled);
    QString lastFilePath() const { return m_history.lastFilePath(m_filePath); }
    const QString &deferredLoadPath() const { return m_history.deferredLoadPath(); }
    void startDeferredLoad();

    // --- ファイル ---

    void newBook();
    bool save(const QString &filePath, QString *errorMessage = nullptr);
    bool startLoad(const QString &filePath);
    bool startSave(const QString &filePath);
    bool startMergeBook(const QString &filePath, const JosekiBook::MergeOptions &options);

    void setModified(bool modified);

signals:
    void modifiedChanged(bool modified);
    void filePathChanged();
    void busyChanged(bool busy);
    void readOnlyChanged(bool readOnly);
    void recentFilesChanged();
    void loadFailed(const QString &errorMessage);
    void saveFailed(const QString &errorMessage);
    void deferredLoadChanged();
    void contentChanged();
    void undoAvailabilityChanged();
    void bookMerged(const QString &filePath, const JosekiBook::MergeStats &stats);
    void bookMergeFailed(const QString &errorMessage);
    void importRangeChanged(int minimum, int maximum);
    void importProgressChanged(int value);
    void importFinished(const JosekiImport::Result &result, const JosekiBookSession::ImportStats &stats);

private slots:
    void onProgressRangeChanged(int minimum, int maximum);
    void onProgressValueChanged(int value);
    void onJobFinished();

private:
    using JobPayload = std::variant<JosekiLoadResult, JosekiSaveResult, JosekiBookMergeResult, JosekiImport::Result>;
    using JobResult = std::shared_ptr<JobPayload>;

    struct UndoEntry {
        QString description;
        std::variant<QList<JosekiBook::PositionSnapshot>, JosekiBook> state;
    };

    /// 最近使ったファイル・前回ファイル・遅延読み込みパスの永続化管理ヘルパ
    class HistoryStore
    {
    public:
        const QStringList &recentFiles() const { return m_recentFiles.files(); }
        const QString &deferredLoadPath() const { return m_deferredLoadPath; }
        QString lastFilePath(const QString &currentFilePath) const;

        void addRecent(const QString &filePath, const QString &currentFilePath);
        bool removeRecent(const QString &filePath, const QString &currentFilePath, bool &deferredCleared);
        void clearRecent(const QString &currentFilePath, bool &deferredCleared);
        void restore(const QStringList &recentFiles, const QString &lastFilePath, bool deferLoad,
                     const QString &currentFilePath, bool &deferredSet);
        QString takeDeferredPath();
        bool clearDeferred(const QString &currentFilePath);
        void save(const QString &currentFilePath) const;

    private:
        RecentFileList m_recentFiles{kMaxRecentFiles};
        QString m_deferredLoadPath;
        QString m_restoredLastFilePath;
    };

    void syncEditableView();
    void setReadOnlySource(std::shared_ptr<const JosekiBookSource> source);
    void setActivity(Activity activity);
    void markSaved(const QString &filePath);
    void commitPositionChange(JosekiBook::PositionSnapshot before, const QString &description);
    void recordPositionUndo(JosekiBook::PositionSnapshot before, const QString &description);
    void pushUndoEntry(QString description, std::variant<QList<JosekiBook::PositionSnapshot>, JosekiBook> state);
    void trimUndoStack();
    void clearUndoHistory();
    void cancelDeferredLoad();
    void finishLoad(JosekiLoadResult result, const QString &filePath);
    void finishSave(const JosekiSaveResult &result, const QString &filePath);
    void finishMergeBook(JosekiBookMergeResult result, const QString &filePath);
    void finishImport(JosekiImport::Result result, bool watcherCanceled);

    JosekiBook m_book;
    JosekiBookView m_view;
    QString m_filePath;
    bool m_modified = false;
    QList<UndoEntry> m_undoStack;
    int m_savedUndoDepth = 0;
    int m_undoGroupDepth = 0;
    QString m_groupUndoDescription;
    QList<JosekiBook::PositionSnapshot> m_groupSnapshots;
    QSet<QByteArray> m_groupSeenKeys;
    std::optional<JosekiBook> m_groupFullSnapshot;
    bool m_groupHadChanges = false;
    HistoryStore m_history;
    Activity m_activity = Activity::Idle;
    AsyncTaskRunner<JobResult> m_runner;
    QString m_pendingFilePath;
};

#endif // JOSEKIBOOKSESSION_H
