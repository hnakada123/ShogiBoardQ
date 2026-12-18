#ifndef BOARDAPPEARANCEDIALOG_H
#define BOARDAPPEARANCEDIALOG_H

/// @file boardappearancedialog.h
/// @brief 対局画面の外観ダイアログ（駒・将棋盤・背景・駒台・対局者情報の見本と詳細設定）

#include "appearancestate.h"
#include "appdialog.h"
#include "boardappearancecatalog.h"

#include <QStringList>
#include <array>

class AppearanceDetailsTab;
class AppearancePieceTab;
class BoardPreviewPane;
class QColorDialog;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QListWidget;
class QTabWidget;
class QVBoxLayout;

/**
 * @brief 駒・盤・背景・駒台・対局者情報の見本と詳細設定を一つのウィンドウで選択する
 *
 * 選んだ外観は BoardAppearance（すべての盤面が共有する正本）に書き、すぐに反映・保存される。
 * 「駒」タブは AppearancePieceTab、「詳細」タブは AppearanceDetailsTab、右ペインは BoardPreviewPane が担当する。
 */
class BoardAppearanceDialog : public AppDialog
{
    Q_OBJECT
public:
    explicit BoardAppearanceDialog(QWidget* parent = nullptr);
    ~BoardAppearanceDialog() override;

private slots:
    void restoreDefaults();
    void selectComponent(int row);
    void syncCatalog();
    void refreshCatalogIcons();
    void applyCombination(int index);
    void restoreOpeningAppearance();

private:
    void createWorkspace(QVBoxLayout* layout);
    void createComponentGalleryPages();
    void createPreviewPane(QHBoxLayout* content);
    void addSection(const QString& id, QWidget* page, const QString& title);

    QColorDialog* m_picker = nullptr;
    QTabWidget* m_sections = nullptr;
    AppearancePieceTab* m_pieceTab = nullptr;
    AppearanceDetailsTab* m_detailsTab = nullptr;
    QComboBox* m_combinations = nullptr;
    /// 部品の見本の一覧（BoardAppearanceCatalog::Component の順）
    std::array<QListWidget*, BoardAppearanceCatalog::kComponentCount> m_componentLists{};
    QStringList m_sectionIds; ///< 外観のタブの id（タブの並び。開いていたタブの保存に使う）
    QLabel* m_selectionSummary = nullptr;
    BoardPreviewPane* m_previewPane = nullptr;
    AppearanceState m_opening; ///< 開いたときの外観（「開いたときの外観に戻す」）
};

#endif // BOARDAPPEARANCEDIALOG_H
