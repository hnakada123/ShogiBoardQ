#ifndef PIECECREATORSURFACETAB_H
#define PIECECREATORSURFACETAB_H

/// @file piececreatorsurfacetab.h
/// @brief 駒制作ダイアログの「駒面・木目・配色」タブ（各色ボタンが自身の QColor を正本保持）

#include "piecesetrecipe.h"

#include <QList>
#include <QString>
#include <QWidget>

class ColorSwatchButton;
class QCheckBox;
class QColorDialog;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class SliderSpinBox;

/**
 * @brief 駒制作ダイアログの「駒面・木目・配色」タブページ
 *
 * 6 個の ColorSwatchButton が自身の QColor を正本として保持するため、
 * 親ダイアログ側に作業用コピー（m_workingRecipe）を持つ必要がない。
 */
class PieceCreatorSurfaceTab : public QWidget
{
    Q_OBJECT
public:
    explicit PieceCreatorSurfaceTab(QColorDialog* sharedPicker, QWidget* parent = nullptr);

    void applyRecipe(const PieceSetRecipe& recipe);
    void writeToRecipe(PieceSetRecipe& recipe) const;

signals:
    void changed();

private slots:
    void applySurfacePreset(int index);
    void chooseColor();
    void applyColor(const QColor& color);
    void onControlsToggled();

private:
    struct ColorField {
        ColorSwatchButton* button = nullptr;
        QColor PieceSetRecipe::* member = nullptr;
        QString label;
    };

    void addColorField(QFormLayout* form, const QString& label, const QString& objectName,
                       QColor PieceSetRecipe::* member);
    void updateControlsEnabled();

    QColorDialog* m_colorPicker = nullptr;
    ColorSwatchButton* m_activeColorButton = nullptr;
    QList<ColorField> m_colorFields;

    QComboBox* m_surfacePresetCombo = nullptr;
    QCheckBox* m_gradientCheck = nullptr;
    QDoubleSpinBox* m_edgeWidthSpin = nullptr;
    QComboBox* m_grainPatternCombo = nullptr;
    SliderSpinBox* m_grainDensity = nullptr;
};

#endif // PIECECREATORSURFACETAB_H
