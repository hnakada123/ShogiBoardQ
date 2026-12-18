#ifndef APPEARANCEDETAILSTAB_H
#define APPEARANCEDETAILSTAB_H

/// @file appearancedetailstab.h
/// @brief 外観ダイアログの「詳細」タブ（配色プリセット・各色ボタン・木目/影/駒倍率）

#include "boardcolorpresets.h"
#include "boardcolors.h"

#include <QList>
#include <QString>
#include <QTabWidget>

class ColorSwatchButton;
class QCheckBox;
class QColorDialog;
class QComboBox;
class QFormLayout;
class QLabel;
class QSpinBox;

/**
 * @brief 外観ダイアログの「詳細」セクション内部の縦タブ群（objectName: "boardColorTabs"）
 */
class AppearanceDetailsTab : public QTabWidget
{
    Q_OBJECT
public:
    explicit AppearanceDetailsTab(QColorDialog* sharedPicker, QWidget* parent = nullptr);

private slots:
    void chooseColor();
    void applyColor(const QColor& color);
    void refreshButtons();
    void rebuildPresets();
    void applyPreset(int index);
    void applyVisuals();
    void refreshVisuals();

private:
    struct ColorField {
        ColorSwatchButton* button = nullptr;
        QColor BoardColors::* member = nullptr;
        QString label;
    };

    void createColorPages();
    void createAppearancePage();
    void addColorField(QFormLayout* form, const BoardColors::Field& field);
    void syncPresetSelection();

    QColorDialog* m_picker = nullptr;
    QColor BoardColors::* m_selectedMember = nullptr;
    QList<ColorField> m_fields;
    QLabel* m_presetLabel = nullptr;
    QComboBox* m_presetCombo = nullptr;
    QList<BoardColorPreset> m_presets;
    QCheckBox* m_woodGrain = nullptr;
    QCheckBox* m_pieceShadow = nullptr;
    QSpinBox* m_pieceScale = nullptr;
    QCheckBox* m_standWoodGrain = nullptr;
};

#endif // APPEARANCEDETAILSTAB_H
