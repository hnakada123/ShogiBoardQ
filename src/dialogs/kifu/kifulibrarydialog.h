#ifndef KIFULIBRARYDIALOG_H
#define KIFULIBRARYDIALOG_H

/// @file kifulibrarydialog.h
/// @brief SQLite＋戦型自動判定による棋譜ライブラリ・同一局面検索・個人戦績ダイアログ

#include <QString>

#include "appdialog.h"

class ColumnWidthMemory;
class KifuLibrarySession;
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
 * @brief 棋譜ライブラリの索引を、戦型・対局者・同一局面で検索し、個人戦績を表示する
 *
 * 索引・対象フォルダ・スキャンの持ち主は KifuLibrarySession で、ここは表示と操作だけを受け持つ
 * （閉じてもスキャンは続き、次に開くと進みか結果が出る）。
 */
class KifuLibraryDialog : public AppDialog
{
    Q_OBJECT

public:
    /// library は所有しない（ダイアログより長く生きる）
    explicit KifuLibraryDialog(KifuLibrarySession* library, QWidget* parent = nullptr);

    /// メイン画面の現在局面 SFEN を更新する（「現在の盤面と同一局面」検索で使用）
    void setCurrentBoardSfen(const QString& sfen);
    /// メイン画面で棋譜を開ける状態か（対局中などは false）
    void setOpenRecordAllowed(bool allowed);
    /// 個人戦績の「自分の対局者名」の初期値（対局開始ダイアログで使った自分の名前）
    void setOwnPlayerName(const QString& name);

signals:
    /// 選択された棋譜ファイルをメイン画面で開くよう要求された
    void kifuOpenRequested(const QString& filePath);

protected:
    void done(int result) override;

private slots:
    void onAddFolderClicked();
    void onRemoveFolderClicked();
    void refreshAll();
    void refreshFolderControls();
    void refreshScanProgress();
    void refreshOpeningTitles();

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
    void refreshFilterCombos();
    void refreshStats();
    void updateOpenButtonState();

    KifuLibrarySession* m_library = nullptr;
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
