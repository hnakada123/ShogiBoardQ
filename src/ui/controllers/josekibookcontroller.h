#ifndef JOSEKIBOOKCONTROLLER_H
#define JOSEKIBOOKCONTROLLER_H

/// @file josekibookcontroller.h
/// @brief 定跡ウィンドウからの定跡の操作（ファイル・定跡手編集・マージ・ドロップ）と閉じるときの確認

#include <QObject>
#include <QString>
#include <QStringList>

#include "josekibook.h"
#include "josekiwindow.h"
#include "recordline.h"

class JosekiBookSession;
class KifuNavigationState;
class QDockWidget;

/**
 * @brief 定跡ウィンドウの意図を受けて、開いている定跡を操作する統合コントローラ
 *
 * 定跡ウィンドウ（JosekiWindow）は操作をシグナルで知らせるだけで、ダイアログ表示とセッション操作はここが一括担当する。
 * - ファイル操作（開く・新規・保存・別名保存・履歴・未保存確認・変更破棄時の復元）
 * - 定跡手編集（追加・編集・削除ダイアログ）
 * - マージ（現在の棋譜・棋譜ファイル・複数棋譜インポート・別定跡ファイルマージ）
 * - ドロップ（.db / .ybb / .sbk 1件なら開く、それ以外は複数棋譜インポートダイアログへ）
 * - ドック閉鎖確認と題名の未保存マーク
 */
class JosekiBookController : public QObject
{
    Q_OBJECT

#ifdef SHOGIBOARDQ_TESTING
    /// テスト専用: tst_josekiwindow.cpp がファイル・マージ操作を直接呼ぶ
    friend class TestJosekiWindow;
#endif

public:
    struct Deps {
        JosekiBookSession *session = nullptr;           ///< 開いている定跡（必須・非所有）
        JosekiWindow *window = nullptr;                 ///< 定跡ウィンドウ（必須・非所有。ダイアログの親にもする）
        const KifuNavigationState *navState = nullptr;  ///< 表示中の手順（「現在の棋譜から」。必須・非所有）
    };

    explicit JosekiBookController(const Deps &deps, QObject *parent = nullptr);
    ~JosekiBookController() override;

    /// 未保存の変更があれば保存・破棄・取りやめを聞く（アプリを閉じるとき）。続けてよければ true
    [[nodiscard]] bool confirmClose();
    /// 定跡ウィンドウを入れたドックを登録する（閉じるときの確認と、題名の未保存の印）
    void attachDock(QDockWidget *dock);
    /// アプリを終えるときに呼ぶ。終了の確認（confirmClose）を済ませた後に、切り離したドックが
    /// 閉じられても確かめ直さない（Qt は終了のときにすべてのウィンドウを閉じ、断られると終了をやめる）
    void releaseDock();

protected:
    /// ドックを閉じるときに未保存の変更を確かめる
    bool eventFilter(QObject *watched, QEvent *event) override;

private slots:
    // --- ファイル操作 ---
    void newBook();
    void open();
    void save();
    void saveAs();
    void openRecent(const QString &filePath);
    void clearRecentFiles();
    void startDeferredLoad();
    void setAutoLoadEnabled(bool enabled);
    void onLoadFailed(const QString &errorMessage);
    void onSaveFailed(const QString &errorMessage);
    void onBusyChanged(bool busy);

    // --- 定跡手編集 ---
    bool addMove(const QString &targetSfen);
    bool editMove(const QString &targetSfen, const JosekiMove &target);
    bool deleteMove(const QString &targetSfen, const QString &targetMove);
    void undoEdit();
    void reorderMove(const QString &targetSfen, const QString &usiMove, int targetIndex);
    void sortMoves(const QString &targetSfen, JosekiBook::SortKey key, const QString &selectedMove);

    // --- マージ・ドロップ・ドック ---
    void onMergeRequested(JosekiToolBar::MergeSource source);
    void onBookMerged(const QString &filePath, const JosekiBook::MergeStats &stats);
    void onBookMergeFailed(const QString &errorMessage);
    void openDroppedPaths(const QStringList &paths);
    void onModifiedChanged(bool modified);

private:
    bool isBusy() const;
    bool canEdit() const;
    void openFile(const QString &filePath);
    bool confirmFormatLossSave(const QString &filePath);
    void saveTo(const QString &filePath);
    bool saveNow(const QString &filePath);
    void revertChanges();
    QString selectSaveFilePath();

    void openForLine(const RecordLine &line);
    void mergeFromKifuFile();
    void importPaths(const QStringList &paths);
    void mergeFromBookFile();
    void openMergeDialog(const RecordLine &line, const QString &title);

    Deps m_deps;
    QDockWidget *m_dock = nullptr;
    /// ドックの題名（未保存の印を付ける前）
    QString m_dockTitle;
};

#endif // JOSEKIBOOKCONTROLLER_H
