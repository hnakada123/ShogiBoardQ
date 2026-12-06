#ifndef SFENCOLLECTIONDIALOG_H
#define SFENCOLLECTIONDIALOG_H

/// @file sfencollectiondialog.h
/// @brief SFEN局面集ビューアダイアログクラスの定義

#include "appdialog.h"
#include <QList>
#include <QStringList>

#include "asynctaskrunner.h"
#include "positioncollectionfile.h"
#include "recentfilelist.h"

class BoardViewerWidget;
class QPushButton;
class QLabel;
class RecentFilesMenu;

/**
 * @brief SFEN局面集ビューアダイアログ
 *
 * SFEN形式の局面集（1行1局面）をファイルから読み込み、
 * 将棋盤で閲覧・ナビゲーションし、選択した局面をメインGUIに反映する。
 */
class SfenCollectionDialog : public AppDialog
{
    Q_OBJECT

#ifdef SHOGIBOARDQ_TESTING
    /// テスト専用: tst_sfen_collection.cpp がパース結果とナビゲーション状態を直接検証する
    friend class TestSfenCollection;
#endif

public:
    explicit SfenCollectionDialog(QWidget* parent = nullptr);
    ~SfenCollectionDialog() override;

signals:
    /// 「選択」ボタン押下時に現在表示中の局面SFENを発行
    void positionSelected(const QString& sfen);

private slots:
    /// ファイルを開くダイアログを表示
    void onOpenFileClicked();
    /// 非同期読み込みの完了を受け取る
    void onAsyncFileLoaded();
    /// 表示する局面が変わったときに位置ラベルを更新
    void onCurrentIndexChanged(int index);
    /// 選択ボタン押下時の処理
    void onSelectClicked();
    /// 最近使ったファイルの項目が選ばれたとき
    void onRecentFileTriggered(const QString& filePath);
    /// 「履歴をクリア」が選ばれたとき
    void onClearRecentFilesTriggered();

private:
    struct LoadedFile {
        QString filePath;
        PositionCollectionFile::File file;
        QStringList sfens;
        int skippedLines = 0;
    };

    /// UIを構築
    void buildUi();
    /// ファイルを非同期に読み込む（UI操作から使用）
    void loadFromFileAsync(const QString& filePath);
    /// ファイルを同期に読み込み、行ごとにパースして盤に渡す（テスト等から直接呼ばれる）
    bool loadFromFile(const QString& filePath);
    /// 読み込み結果を盤・ラベル・履歴に反映する
    bool applyLoadedFile(const LoadedFile& loaded);
    /// ファイルを読み込んでパースする（スレッドセーフ）
    static LoadedFile readAndParseFile(const QString& filePath, const CancelFlag& cancel = {});
    /// テキストを行ごとにパースして局面の一覧を返す。局面として読めなかった行の数を skippedLines に返す
    static QStringList parseSfenLines(const QString& text, int* skippedLines = nullptr);
    /// 最近使ったファイルの一覧が変わったとき、メニューを作り直して保存する
    void onRecentFilesChanged();

public slots:
    /// 閉じるときに履歴・盤の大きさを保存する（ウィンドウは開くたびに盤に合わせるので、大きさは保存しない）
    void done(int result) override;

private:
    BoardViewerWidget* m_viewer = nullptr;        ///< 盤・拡大縮小・回転・局面送り
    AsyncTaskRunner<LoadedFile> m_loadRunner;     ///< バックグラウンドファイル読込ランナー

    // 最近使ったファイル
    RecentFileList m_recentFiles;                 ///< 最近使ったファイル（最大5件）
    QPushButton* m_btnRecentFiles = nullptr;      ///< 「履歴」ボタン
    RecentFilesMenu* m_recentFilesMenu = nullptr; ///< 「履歴」ボタンのメニュー

    // UI要素
    QPushButton* m_btnOpenFile = nullptr;
    QPushButton* m_btnSelect = nullptr;
    QLabel* m_fileLabel = nullptr;                ///< 読み込んだファイル名表示
};

#endif // SFENCOLLECTIONDIALOG_H
