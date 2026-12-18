#ifndef PIECECREATORBASICTAB_H
#define PIECECREATORBASICTAB_H

/// @file piececreatorbasictab.h
/// @brief 駒制作ダイアログの「書体・文字」タブ（メタデータ・書体選択・15駒ラベル・配置調整）

#include "piecesetrecipe.h"

#include <QStringList>
#include <QWidget>

#include <array>

class QComboBox;
class QFontComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QRadioButton;
class QVBoxLayout;
class SliderSpinBox;

/**
 * @brief 駒制作ダイアログの「書体・文字」タブページ
 */
class PieceCreatorBasicTab : public QWidget
{
    Q_OBJECT
public:
    explicit PieceCreatorBasicTab(QWidget* parent = nullptr);

    void applyRecipe(const PieceSetRecipe& recipe);
    void writeToRecipe(PieceSetRecipe& recipe) const;

    QString nameText() const;
    void setValidationWarnings(const QStringList& warnings);

signals:
    void changed();
    void nameChanged();
    void letteringPresetActivated(int index);

private slots:
    void onFontSourceToggled();
    void browseFontFile();

private:
    void buildInfoSection(QVBoxLayout* pageLayout);
    void buildFontSection(QVBoxLayout* pageLayout);
    void buildLetteringSection(QVBoxLayout* pageLayout);
    void updateFontSourceEnabled();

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
    SliderSpinBox* m_thickening = nullptr;
    QLabel* m_warningLabel = nullptr;

    QComboBox* m_letteringPresetCombo = nullptr;
    std::array<QLineEdit*, PieceSetRecipe::kPieceCount> m_labelEdits{};
    SliderSpinBox* m_fontSize = nullptr;
    SliderSpinBox* m_aspect = nullptr;
    SliderSpinBox* m_spacing = nullptr;
    SliderSpinBox* m_offset = nullptr;
};

#endif // PIECECREATORBASICTAB_H
