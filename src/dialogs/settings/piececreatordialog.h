#ifndef PIECECREATORDIALOG_H
#define PIECECREATORDIALOG_H

/// @file piececreatordialog.h
/// @brief アプリ内「オリジナル駒を制作」ダイアログ

#include "appdialog.h"
#include "piecesetgenerator.h"
#include "piecesetrecipe.h"

#include <QList>
#include <QString>

#include <array>

class BoardAppearancePreview;
class PieceImagePanel;
class QCheckBox;
class QColorDialog;
class QComboBox;
class QDialogButtonBox;
class QDoubleSpinBox;
class QFontComboBox;
class QFormLayout;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QSlider;
class QSpinBox;
class QTabWidget;
class QTimer;
class QVBoxLayout;

/**
 * @brief 書体・1文字/2文字表記・レイアウト・駒面・木目・配色を指定してカスタム駒を制作・再編集するダイアログ
 *
 * 駒を1種類ずつ画像の駒にする設定は、タブ「画像の駒」（PieceImagePanel）が持つ。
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
    void onFontSourceToggled();
    void browseFontFile();
    void applyLetteringPreset(int index);
    void applySurfacePreset(int index);
    void chooseColor();
    void applyColor(const QColor& color);
    void updateSurfaceControlsState();
    void updateSaveButtonState();
    void schedulePreviewUpdate();
    void rebuildPreview();
    void resetToDefaults();
    void saveAndAccept();

private:
    struct ColorField {
        QPushButton* button = nullptr;
        QColor PieceSetRecipe::* member = nullptr;
        QString label;
    };

    void buildBasicTab(QTabWidget* tabs);
    void buildFontSection(QVBoxLayout* pageLayout, QWidget* parent);
    void buildLetteringSection(QVBoxLayout* pageLayout, QWidget* parent);
    void buildSurfaceTab(QTabWidget* tabs);
    void buildImageTab(QTabWidget* tabs);
    void buildPreviewPane(QHBoxLayout* content);
    void addColorField(QFormLayout* form, const QString& label, const QString& objectName,
                       QColor PieceSetRecipe::* member);
    void addSliderField(QFormLayout* form, const QString& label, const QString& objectName,
                        int minVal, int maxVal, const QString& suffix,
                        QSlider*& sliderOut, QSpinBox*& spinOut);
    void populateFromRecipe(const PieceSetRecipe& recipe);
    void refreshColorButtons();
    void updateValidationUi(const PieceSetGenerator::FontCheckResult& check);

    PieceSetRecipe m_initialRecipe;
    PieceSetRecipe m_workingRecipe;
    QString m_overwriteStyleId;
    QString m_savedStyleId;
    PieceSetGenerator::PreviewSet m_previewSet;

    QTabWidget* m_controlTabs = nullptr;
    QLineEdit* m_nameEdit = nullptr;
    QLineEdit* m_authorEdit = nullptr;
    QLineEdit* m_licenseEdit = nullptr;
    QLineEdit* m_descriptionEdit = nullptr;

    QRadioButton* m_systemFontRadio = nullptr;
    QRadioButton* m_fileFontRadio = nullptr;
    QRadioButton* m_bundledFontRadio = nullptr;
    QFontComboBox* m_fontCombo = nullptr;
    QComboBox* m_fontWeightCombo = nullptr;
    QLineEdit* m_fontFileEdit = nullptr;
    QPushButton* m_fontFileBrowseButton = nullptr;
    QSlider* m_thickeningSlider = nullptr;
    QSpinBox* m_thickeningSpin = nullptr;
    QLabel* m_warningLabel = nullptr;

    QComboBox* m_letteringPresetCombo = nullptr;
    std::array<QLineEdit*, PieceSetRecipe::kPieceCount> m_labelEdits{};
    QSlider* m_fontSizeSlider = nullptr;
    QSpinBox* m_fontSizeSpin = nullptr;
    QSlider* m_aspectSlider = nullptr;
    QSpinBox* m_aspectSpin = nullptr;
    QSlider* m_spacingSlider = nullptr;
    QSpinBox* m_spacingSpin = nullptr;
    QSlider* m_offsetSlider = nullptr;
    QSpinBox* m_offsetSpin = nullptr;

    QComboBox* m_surfacePresetCombo = nullptr;
    QCheckBox* m_gradientCheck = nullptr;
    QDoubleSpinBox* m_edgeWidthSpin = nullptr;
    QComboBox* m_grainPatternCombo = nullptr;
    QSlider* m_grainDensitySlider = nullptr;
    QSpinBox* m_grainDensitySpin = nullptr;

    /// タブ「画像の駒」（駒ごとの画像の設定の持ち主）
    PieceImagePanel* m_imagePanel = nullptr;

    QList<ColorField> m_colorFields;
    QColorDialog* m_colorPicker = nullptr;
    QColor PieceSetRecipe::* m_selectedColorMember = nullptr;

    BoardAppearancePreview* m_preview = nullptr;
    QDialogButtonBox* m_buttons = nullptr;
    QPushButton* m_saveButton = nullptr;
    QTimer* m_previewTimer = nullptr;
    bool m_lastCheckValid = false;
};

#endif // PIECECREATORDIALOG_H
