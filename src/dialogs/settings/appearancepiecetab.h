#ifndef APPEARANCEPIECETAB_H
#define APPEARANCEPIECETAB_H

/// @file appearancepiecetab.h
/// @brief 外観ダイアログの「駒」タブ（駒セット見本ギャラリー・絞り込み・カスタム駒管理）

#include "piecepackrepository.h"

#include <QWidget>

class QAction;
class QComboBox;
class QListWidget;
class QPushButton;
namespace BoardAppearanceSamples { class LazySampleDelegate; }

/**
 * @brief 外観ダイアログの「駒」タブページ
 *
 * 自身が QTabWidget（appearanceSections）の直接ページであり、appearancePieces の直接の親となる。
 * PiecePackRepository::packsChanged を購読し、カスタム駒の追加・更新・削除・再読み込みに自動追従する。
 */
class AppearancePieceTab : public QWidget
{
    Q_OBJECT
public:
    explicit AppearancePieceTab(QWidget* parent = nullptr);

    /// 保存済みの分類絞り込み（PieceStyleCatalog::Family の値）を復元する
    void setFilterFamilyValue(int familyValue);
    /// 現在選択中の分類絞り込み値（設定保存用）
    int currentFilterFamilyValue() const;

    /// 現在の BoardAppearance::pieceStyle() に合わせて選択行と管理メニューの有効状態を同期する
    void syncSelection();

private slots:
    void selectPiece(int row);
    void filterPieces(int index);
    void onPacksChanged(PiecePackRepository::ChangeKind kind, const QString& styleId);
    void createCustomPiece();
    void editCustomPieceRecipe();
    void duplicateCustomPieceRecipe();
    void importCustomPiece();
    void editCustomPieceMetadata();
    void exportCustomPiece();
    void deleteCustomPiece();
    void openCustomPiecesFolder();
    void reloadPieceStyles();
    void exportSvgTemplate();
    void exportPngTemplate();

private:
    void buildCustomToolbar();
    void rebuildGallery();
    void updateCustomActions();
    void exportTemplateWithFormat(bool pngFormat);

    QComboBox* m_pieceFilter = nullptr;
    QListWidget* m_pieceList = nullptr;
    BoardAppearanceSamples::LazySampleDelegate* m_sampleDelegate = nullptr;
    QPushButton* m_createPieceButton = nullptr;
    QPushButton* m_importPieceButton = nullptr;
    QPushButton* m_managePieceButton = nullptr;
    QAction* m_editPieceRecipeAction = nullptr;
    QAction* m_duplicatePieceRecipeAction = nullptr;
    QAction* m_editCustomPieceAction = nullptr;
    QAction* m_exportCustomPieceAction = nullptr;
    QAction* m_deleteCustomPieceAction = nullptr;
};

#endif // APPEARANCEPIECETAB_H
