#ifndef PIECECREATORDIALOG_H
#define PIECECREATORDIALOG_H

/// @file piececreatordialog.h
/// @brief アプリ内「オリジナル駒を制作」ダイアログ

#include "appdialog.h"
#include "piecesetgenerator.h"
#include "piecesetrecipe.h"

#include <QString>

class BoardPreviewPane;
class PieceCreatorBasicTab;
class PieceCreatorSurfaceTab;
class PieceImagePanel;
class QColorDialog;
class QDialogButtonBox;
class QHBoxLayout;
class QPushButton;
class QTabWidget;
class QTimer;

/**
 * @brief 書体・1文字/2文字表記・レイアウト・駒面・木目・配色・画像を指定してカスタム駒を制作・再編集するダイアログ
 *
 * 各タブ（PieceCreatorBasicTab / PieceCreatorSurfaceTab / PieceImagePanel）が自分の領域の正本を持ち、
 * currentRecipe() で 1 本の経路から PieceSetRecipe を組み立てる。
 */
class PieceCreatorDialog : public AppDialog
{
    Q_OBJECT
public:
    /// overwriteStyleId が空なら新規作成、非空なら該当カスタム駒パックの上書き編集モード
    explicit PieceCreatorDialog(const PieceSetRecipe& initial = PieceSetRecipe::defaultRecipe(),
                                const QString& overwriteStyleId = QString(),
                                QWidget* parent = nullptr);

    /// 保存完了後に作成・更新されたカスタム駒 ID（"custom:<pack_id>"）を返す
    QString savedStyleId() const { return m_savedStyleId; }
    /// 現在の UI 状態から組み立てたレシピを返す
    PieceSetRecipe currentRecipe() const;

private slots:
    void applyLetteringPreset(int index);
    void updateSaveButtonState();
    void schedulePreviewUpdate();
    void rebuildPreview();
    void resetToDefaults();
    void saveAndAccept();

private:
    void buildPreviewPane(QHBoxLayout* content);
    void buildButtons(QVBoxLayout* root);
    void populateFromRecipe(const PieceSetRecipe& recipe);
    void updateValidationUi(const PieceSetGenerator::FontCheckResult& check);

    QString m_overwriteStyleId;
    QString m_savedStyleId;
    PieceSetGenerator::PreviewSet m_previewSet;

    QColorDialog* m_colorPicker = nullptr;
    QTabWidget* m_controlTabs = nullptr;
    PieceCreatorBasicTab* m_basicTab = nullptr;
    PieceCreatorSurfaceTab* m_surfaceTab = nullptr;
    PieceImagePanel* m_imagePanel = nullptr;

    BoardPreviewPane* m_previewPane = nullptr;
    QDialogButtonBox* m_buttons = nullptr;
    QPushButton* m_saveButton = nullptr;
    QTimer* m_previewTimer = nullptr;
    bool m_lastCheckValid = false;
};

#endif // PIECECREATORDIALOG_H
