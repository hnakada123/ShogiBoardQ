/// @file josekibooksession.h
/// @brief 開いている定跡ファイル（データ・ファイルパス・変更状態・最近使ったファイル・読み書き）

#ifndef JOSEKIBOOKSESSION_H
#define JOSEKIBOOKSESSION_H

#include <QFutureWatcher>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>
#include <memory>
#include <optional>
#include <variant>

#include "josekibook.h"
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
 * 定跡データ（値型の JosekiBook）を持ち、ファイルパス・未保存の変更・最近使ったファイル（最大5件）を管理する。
 * 定跡データの読み取り・変更・保存はすべてここを通す（データは外に見せない）。局面は手数付きの SFEN の
 * ままで渡してよい（定跡の局面のキーにするのはここ）。
 *
 * 保存できたら「変更なし」にし、ファイルパスと履歴を更新する。保存の経路は save（同期）と startSave（非同期）だけ。
 * 読み込みと非同期の保存はワーカースレッドで行い（threading-guidelines: 値オブジェクトだけを渡す）、
 * 完了をシグナルで知らせる。画面（メッセージ・カーソル・ボタン）は扱わない。
 *
 * 前回のファイルは、初めて使うとき（定跡ウィンドウを初めて表示したとき）に読み込む（restoreSaved・startDeferredLoad）。
 * 最近使ったファイルと前回のファイルは、変わるたびに設定に保存する（JosekiSettings。自動読込の設定もここで読み書きする）。
 * 読み書き中と、前回のファイルの読み込みを待っている間は定跡を変えられない（canEdit。変更の関数は何もせずに false）。
 */
class JosekiBookSession : public QObject
{
    Q_OBJECT

public:
    static constexpr int kMaxRecentFiles = 5;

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
    bool isReadOnly() const { return m_readOnlySource != nullptr; }
    bool isBusy() const { return m_activity != Activity::Idle; }
    Activity activity() const { return m_activity; }
    /// 定跡を変えられるか（読み書き中・読み取り専用でなく、前回のファイルの読み込みを待っていない）
    bool canEdit() const { return !isBusy() && !isReadOnly() && m_deferredLoadPath.isEmpty(); }

    // --- 定跡データの読み取り ---

    bool isEmpty() const { return m_readOnlySource ? m_readOnlySource->isEmpty() : m_book.isEmpty(); }
    /// 総局面数（オンザフライ形式で事前に分からない場合は std::nullopt）
    std::optional<int> knownPositionCount() const
    {
        return m_readOnlySource ? m_readOnlySource->positionCount() : std::optional<int>(m_book.positionCount());
    }
    int positionCount() const { return knownPositionCount().value_or(0); }
    /// 局面の定跡手（無ければ空）
    QList<JosekiMove> movesAt(const QString &sfen) const
    {
        return m_readOnlySource ? m_readOnlySource->movesAt(sfen) : m_book.movesAt(sfen);
    }
    /// 局面の登録の手数付きの SFEN（手数違いの登録があれば sfen と同じ手数のもの、無ければ最初のもの。無ければ空）
    QString registeredSfen(const QString &sfen) const;
    /// 局面を登録した手数（ファイルの順。手数違いで別々に登録していれば複数。無ければ空）
    QList<int> registeredPlies(const QString &sfen) const
    {
        return m_readOnlySource ? m_readOnlySource->registeredPlies(sfen) : m_book.registeredPlies(sfen);
    }
    bool hasPosition(const QString &sfen) const
    {
        return m_readOnlySource ? m_readOnlySource->contains(sfen) : m_book.contains(sfen);
    }
    bool hasMove(const QString &sfen, const QString &usiMove) const
    {
        return m_readOnlySource ? m_readOnlySource->hasMove(sfen, usiMove) : m_book.hasMove(sfen, usiMove);
    }
    /// 局面の定跡手のうち、やねうら王が先頭に並べる手（JosekiBook::leadingMove。無ければ空）
    QString leadingMove(const QString &sfen) const
    {
        return m_readOnlySource ? m_readOnlySource->leadingMove(sfen) : m_book.leadingMove(sfen);
    }
    /// 今の定跡の読み取りスナップショット（対局・棋譜展開で使う。全件メモリ型・オンザフライ型とも共有）
    JosekiBookView snapshot() const
    {
        return m_readOnlySource ? JosekiBookView(m_readOnlySource) : JosekiBookView(m_book);
    }
    /// .ybb 形式で保存した場合に失われる情報の有無
    JosekiBook::YbbLossSummary ybbLossSummary() const { return m_book.ybbLossSummary(); }
    /// .sbk 形式で保存した場合に失われる情報の有無
    JosekiBook::SbkLossSummary sbkLossSummary() const { return m_book.sbkLossSummary(); }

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
    /**
     * @brief エンジンの読み筋の最初の手を、sfen の局面の定跡手として登録する
     * @param pv 読み筋（USI。2手目があれば予想応手にする）
     * @param score sfen の局面の手番側から見た評価値（定跡の評価値は valueOf で直す）
     * @param depth 探索深さ（無ければ負の値で、0 にする）
     *
     * 登録済みの手なら評価値・深さ・予想応手だけを書き換え（出現頻度とコメントは残す。読み筋が1手なら予想応手も残す）、
     * 無ければ出現頻度1で足す。
     * 読み筋が空・定跡を変えられなければ何もしない（Invalid）
     */
    EngineRegistration registerEnginePv(const QString &sfen, const QStringList &pv, const UsiScore &score, int depth);
    /// 定跡の評価値（手番側から見た値）。詰みはやねうら王と同じく ±(32000 − 手数)、評価値が無ければ 0
    static int valueOf(const UsiScore &score);
    /**
     * @brief 棋譜ファイル・フォルダから手を集めて登録する（読むのはワーカースレッド。保存はしない）
     *
     * 変えられないとき（canEdit が false）は何もせず false。進み具合と終わりはシグナルで知らせる
     */
    bool startImport(const QStringList &paths, const JosekiImport::Options &options);
    /// 手を集めるのをやめる（読んでいる棋譜1つを読み終えるまでは続く。定跡は変えない）
    void cancelImport();
    /// やめて、ワーカーが終わるまで待つ（ダイアログを閉じるとき）
    void cancelImportAndWait();

    /// 棋譜から集めた手を登録する（あれば出現頻度に数を足し、無ければ予想応手なし・評価値0・深さ0で足す。
    /// コメントは定跡にコメントの無い手だけに入れる。JosekiBook::addPlayedMove）。保存はしない
    ImportStats importMoves(const QList<JosekiImport::Move> &moves);

    // --- 最近使ったファイル ---

    const QStringList &recentFiles() const { return m_recentFiles.files(); }
    void addRecentFile(const QString &filePath);
    void removeRecentFile(const QString &filePath);
    void clearRecentFiles();
    /**
     * @brief 前回の履歴と前回のファイルを戻す（起動時に1回）
     * @param deferLoad 前回のファイルを、初めて使うとき（startDeferredLoad）に読み込む
     */
    void restore(const QStringList &recentFiles, const QString &lastFilePath, bool deferLoad);
    /// 設定に保存した履歴と前回のファイルを戻す（起動時に1回。自動読込なら前回のファイルの読み込みを待つ）
    void restoreSaved();
    /// 前回のファイルを次の起動で自動で読み込むか（設定に保存する）
    bool autoLoadEnabled() const;
    void setAutoLoadEnabled(bool enabled);
    /// 次回に読み込む前回のファイル。読み込みを待っていればそのファイル、開いているファイルが履歴にあればそれ、
    /// 何も開いていなければ履歴に残っている前回のファイル。「履歴をクリア」した後は、開き直すか保存するまで空
    QString lastFilePath() const;
    /// 前回のファイルの読み込みを待っているファイル（無ければ空）
    const QString &deferredLoadPath() const { return m_deferredLoadPath; }
    /// 前回のファイルの読み込みを始める（待っていなければ何もしない）
    void startDeferredLoad();

    // --- ファイル ---

    /// 空の定跡にする（ファイル未選択・変更なし）
    void newBook();
    /// filePath にすぐ保存する（読み込み中・保存中は失敗）
    bool save(const QString &filePath, QString *errorMessage = nullptr);
    /// 読み込みを始める（読み込み中・保存中は false）。完了は loaded() / loadFailed()
    bool startLoad(const QString &filePath);
    /// 今のデータの写しを保存し始める（読み込み中・保存中は false）。完了は saved() / saveFailed()
    bool startSave(const QString &filePath);
    /**
     * @brief 別の定跡ファイルを読み込み、今の定跡に足し始める（JosekiBook::mergeFrom）
     *
     * 読み込みと足し合わせはワーカースレッドで今の定跡の写しに行い、終わったら定跡を入れ替えて変更ありにする
     * （保存はしない）。完了は bookMerged() / bookMergeFailed()。読み書き中なら始めずに false
     */
    bool startMergeBook(const QString &filePath, const JosekiBook::MergeOptions &options);

    /// 変更の有無を設定する（読み込み・保存・変更の後に自分で呼ぶ。テストでは保存した状態に戻すのにも使う）
    void setModified(bool modified);

signals:
    void modifiedChanged(bool modified);
    /// 開いているファイルが替わった（新規・読み込み・別の名前で保存）
    void filePathChanged();
    void busyChanged(bool busy);
    /// 読み取り専用（オンザフライ）かが変わった（canEdit が変わる）
    void readOnlyChanged(bool readOnly);
    void recentFilesChanged();
    /// 読み込んだデータを適用した（ファイルパス・最近使ったファイルも更新済み）
    void loaded(const QString &filePath);
    void loadFailed(const QString &errorMessage);
    /// 非同期の保存ができた（変更なし・ファイルパス・履歴は更新済み）
    void saved(const QString &filePath);
    void saveFailed(const QString &errorMessage);
    /// 前回のファイルの読み込みを待つかが変わった（canEdit が変わる）
    void deferredLoadChanged();
    /// 定跡の中身が変わった（読み込み・新規・定跡手の追加・編集・削除・マージ。盤の矢印を描き直す）
    void contentChanged();
    /// startMergeBook() で定跡ファイルを足した
    void bookMerged(const QString &filePath, const JosekiBook::MergeStats &stats);
    /// startMergeBook() の定跡ファイルを読めなかった（定跡は変えていない）
    void bookMergeFailed(const QString &errorMessage);
    /// startImport() の棋譜の数が分かった（棋譜を読み始める前は最小と最大が同じ）
    void importRangeChanged(int minimum, int maximum);
    /// startImport() で value 件の棋譜を読んだ
    void importProgressChanged(int value);
    /// startImport() が終わった（登録も済んでいる。止めたら result.canceled で、定跡は変えていない）
    void importFinished(const JosekiImport::Result &result, const JosekiBookSession::ImportStats &stats);

private slots:
    void onJobFinished();

private:
    using JobPayload = std::variant<JosekiLoadResult, JosekiSaveResult, JosekiBookMergeResult, JosekiImport::Result>;
    using JobResult = std::shared_ptr<JobPayload>;

    /// 読み書きの最中の処理を変える（読み書き中かが変われば busyChanged を出す）
    void setActivity(Activity activity);
    /// filePath に保存できたことを記録する（変更なし・最近使ったファイルの先頭）
    void markSaved(const QString &filePath);
    /// 前回のファイルの読み込みを待たなくする（別のファイルを開いた・作った・保存した・履歴から消えた）
    void cancelDeferredLoad();
    /// 最近使ったファイルと前回のファイルを設定に保存する（どちらかが変わったとき）
    void saveHistory() const;
    void finishLoad(JosekiLoadResult result, const QString &filePath);
    void finishSave(const JosekiSaveResult &result, const QString &filePath);
    void finishMergeBook(JosekiBookMergeResult result, const QString &filePath);
    void finishImport(JosekiImport::Result result, bool watcherCanceled);

    JosekiBook m_book;
    std::shared_ptr<const JosekiBookSource> m_readOnlySource;
    QString m_filePath;
    bool m_modified = false;
    RecentFileList m_recentFiles{kMaxRecentFiles};
    Activity m_activity = Activity::Idle;
    QFutureWatcher<JobResult> m_watcher;
    CancelFlag m_cancel;
    quint64 m_generation = 0;
    quint64 m_activeGeneration = 0;
    QString m_pendingFilePath;
    QString m_deferredLoadPath;     ///< 初めて使うときに読み込む前回のファイル
    QString m_restoredLastFilePath; ///< 起動時に戻した前回のファイル（何も開いていない間は覚えておく）
};

#endif // JOSEKIBOOKSESSION_H
