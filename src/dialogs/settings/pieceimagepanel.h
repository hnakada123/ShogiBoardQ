#ifndef PIECEIMAGEPANEL_H
#define PIECEIMAGEPANEL_H

/// @file pieceimagepanel.h
/// @brief 駒制作ダイアログのタブ「画像の駒」（1つの画像から駒の1種類を作る）

#include "piecesetrecipe.h"

#include <QList>
#include <QPainterPath>
#include <QWidget>

#include <array>

class PieceImagePlacementView;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QRadioButton;
class QSlider;
class QSpinBox;

/**
 * @brief 駒を1種類選び、画像を割り当てて、位置・大きさ・入れ方・重ねる文字を決める
 *
 * 駒ごとの画像の設定（`PieceSetRecipe::ImageFace`）を持ち、変わるたびに `changed()` で知らせる。
 * 書体・文字・駒面は持たず、見本に描くために `setBaseRecipe()` で受け取る（`PieceCreatorDialog` が
 * プレビューを作り直すたびに渡す）。画像ファイルは `PieceImageSource` で安全に読む。
 */
class PieceImagePanel : public QWidget
{
    Q_OBJECT
public:
    using Faces = std::array<PieceSetRecipe::ImageFace, PieceSetRecipe::kPieceCount>;

    explicit PieceImagePanel(QWidget* parent = nullptr);

    /// 駒ごとの画像の設定
    const Faces& faces() const { return m_faces; }
    void setFaces(const Faces& faces);

    /// 見本に描くための、画像の設定以外のレシピ（書体・文字・駒面）
    void setBaseRecipe(const PieceSetRecipe& recipe);

    /// 設定する駒（`PieceSetRecipe::pieceId` の並びの番号）
    int currentPiece() const;
    void setCurrentPiece(int pieceIndex);

    /// 今の駒に画像ファイルを割り当てる。読めなければ false を返し、理由を errorOut に入れる
    bool loadImageFile(const QString& path, QString* errorOut = nullptr);

signals:
    /// 画像の設定が変わった
    void changed();

protected:
    /// 画像ファイルのドロップ（今の駒に割り当てる）
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private slots:
    void onPieceSelected(int index);
    void chooseImage();
    void removeImage();
    void onFitToggled();
    void onScaleChanged(int percent);
    void resetPlacement();
    void onLabelPlaceChanged(int index);
    void onLabelSizeChanged(int percent);
    void onUprightToggled(bool checked);
    void onDragStarted();
    void onDragMoved(const QPointF& percentDelta);
    void onNudged(int dxPercent, int dyPercent);
    void onZoomed(int steps);

private:
    void buildImageSection(QWidget* page);
    void buildPlacementSection(QWidget* page);
    void buildLabelSection(QWidget* page);
    PieceSetRecipe::ImageFace& currentFace();
    /// 画像ファイルを今の駒に割り当て、読めなければ理由を知らせる
    void assignImageFile(const QString& path);
    /// 今の駒の設定を入力欄に出し、使える欄を決める
    void syncControls();
    /// コンボの駒の名前（画像の駒には印）
    void updatePieceNames();
    /// 今の駒に重ねる文字の字形を作り直す（駒を替えたときと、プレビューの作り直しでレシピを受け取ったとき。
    /// 配置の欄を描き直すたびには書体を読まない）
    void updateLabelGlyphs();
    /// 配置の欄を今の設定で描き直す
    void refreshView();
    void setOffset(int xPercent, int yPercent);
    void notifyChanged();

    Faces m_faces;
    PieceSetRecipe m_baseRecipe;
    QList<QPainterPath> m_labelGlyphs;
    QPoint m_dragStartOffset;

    QComboBox* m_pieceCombo = nullptr;
    QPushButton* m_chooseButton = nullptr;
    QPushButton* m_removeButton = nullptr;
    PieceImagePlacementView* m_view = nullptr;
    QLabel* m_fixedNote = nullptr;
    QRadioButton* m_coverRadio = nullptr;
    QRadioButton* m_surfaceRadio = nullptr;
    QSlider* m_scaleSlider = nullptr;
    QSpinBox* m_scaleSpin = nullptr;
    QPushButton* m_resetButton = nullptr;
    QComboBox* m_labelCombo = nullptr;
    QSlider* m_labelSizeSlider = nullptr;
    QSpinBox* m_labelSizeSpin = nullptr;
    QCheckBox* m_uprightCheck = nullptr;
};

#endif // PIECEIMAGEPANEL_H
