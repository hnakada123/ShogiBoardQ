#ifndef KIFULIBRARYDIALOG_H
#define KIFULIBRARYDIALOG_H

/// @file kifulibrarydialog.h
/// @brief SQLite＋戦型自動判定による棋譜ライブラリ・同一局面検索・個人戦績ダイアログ

#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

#include "appdialog.h"
#include "asynctaskrunner.h"
#include "josekiopeningdetector.h"
#include "kifulibraryrepository.h"
#include "kifulibraryscanner.h"

class ColumnWidthMemory;
class KifuLibraryStatsWidget;
class KifuLibraryTableModel;
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QTableView;
class QVBoxLayout;

/**
 * @brief 登録フォルダ内の棋譜を SQLite に索引化し、戦型・対局者・同一局面での高速検索と個人戦績を表示する
 */
class KifuLibraryDialog : public AppDialog
{
    Q_OBJECT

public:
    explicit KifuLibraryDialog(const QString& dataDirectory = {}, QWidget* parent = nullptr);
    ~KifuLibraryDialog() override;

    /// メイン画面の現在局面 SFEN を更新する（「現在の盤面と同一局面」検索で使用）
    void setCurrentBoardSfen(const QString& sfen);
    /// メイン画面で棋譜を開ける状態か（対局中などは false）
    void setOpenRecordAllowed(bool allowed);
    /// 個人戦績の「自分の対局者名」の初期値（対局開始ダイアログで使った自分の名前）
    void setOwnPlayerName(const QString& name);
    /// 定跡コースカタログを再読込して戦型名辞書と判定器を更新する
    void reloadOpeningCatalog();
    /// 保存された単一ファイルが登録フォルダ配下なら即時反映して再表示する（スキャン中でもよい）
    void notifyFileSaved(const QString& filePath);
    /// フォルダを登録して非同期スキャンを開始する
    void addFolderAndScan(const QString& directoryPath);
    /// バックグラウンドスキャンが実行中または結果反映待ちか
    bool isScanning() const { return m_scanRunner.isPending(); }

signals:
    /// 選択された棋譜ファイルをメイン画面で開くよう要求された
    void kifuOpenRequested(const QString& filePath);

protected:
    void done(int result) override;

private slots:
    void onAddFolderClicked();
    void onRemoveFolderClicked();
    void onRescanClicked();
    void onScanProgressRange(int min, int max);
    void onScanProgressValue(int value);
    void onScanFinished();

    void runSearch();
    void clearFilters();
    void onTableSelectionChanged();
    void onTableDoubleClicked(const QModelIndex& index);
    void onOpenSelectedClicked();
    void onOpeningFilterRequestedFromStats(const QString& openingId);
    void applyTableMetrics();

private:
    struct FolderBar {
        QComboBox* combo = nullptr;
        QPushButton* addBtn = nullptr;
        QPushButton* removeBtn = nullptr;
        QPushButton* rescanBtn = nullptr;
        QLabel* statusLabel = nullptr;
        QProgressBar* progressBar = nullptr;
    };

    struct FilterControls {
        QLineEdit* playerEdit = nullptr;
        QLineEdit* keywordEdit = nullptr;
        QComboBox* openingCombo = nullptr;
        QComboBox* handicapCombo = nullptr;
        QComboBox* resultCombo = nullptr;
        QCheckBox* samePositionCheck = nullptr;
        QPushButton* clearBtn = nullptr;
    };

    void buildUi();
    QWidget* buildFolderSection();
    QWidget* buildSearchTab();
    void buildSearchFilters(QVBoxLayout* layout, QWidget* page);
    void buildFooter(QVBoxLayout* root);
    void refreshFolderControls();
    void refreshFilterCombos();
    void refreshStats();
    void startFolderScan();
    void updateOpenButtonState();

    KifuLibraryRepository m_repo;
    JosekiOpeningDetector m_detector;
    QHash<QString, QString> m_openingTitles;
    AsyncTaskRunner<KifuLibraryScanner::BatchResult> m_scanRunner;
    QSet<QString> m_savedDuringScan; ///< スキャン中に保存されて索引に入れた棋譜（正規化済みのパス）

    QStringList m_folders;
    QString m_currentBoardSfen;
    bool m_openRecordAllowed = true;

    FolderBar m_folderBar;
    FilterControls m_filters;
    QTabWidget* m_tabs = nullptr;
    QLabel* m_emptyHint = nullptr; ///< 棋譜が1局も無いときの案内
    QTableView* m_tableView = nullptr;
    KifuLibraryTableModel* m_tableModel = nullptr;
    ColumnWidthMemory* m_columnWidths = nullptr;
    KifuLibraryStatsWidget* m_statsWidget = nullptr;
    QPushButton* m_openRecordBtn = nullptr;
};

#endif // KIFULIBRARYDIALOG_H
