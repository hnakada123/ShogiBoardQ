/// @file pieceimagepanel.cpp
/// @brief 駒制作ダイアログのタブ「画像の駒」

#include "pieceimagepanel.h"

#include "appearancesettings.h"
#include "appnotice.h"
#include "pieceimageplacementview.h"
#include "pieceimagesource.h"
#include "piecesetgenerator.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QRadioButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>

namespace {

using ImageFace = PieceSetRecipe::ImageFace;

/// 「駒の文字」のコンボの並び
constexpr ImageFace::LabelPlace kLabelPlaces[] = {
    ImageFace::LabelPlace::None,
    ImageFace::LabelPlace::Bottom,
    ImageFace::LabelPlace::Top,
};

QLabel* wrappedLabel(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    return label;
}

/// スライダーと数値の欄の組（互いに合わせる）を1行にして form に足す
void addPercentRow(QFormLayout* form, const QString& label, const QString& objectName, int minimum, int maximum,
                   QWidget* parent, QSlider*& sliderOut, QSpinBox*& spinOut)
{
    auto* row = new QHBoxLayout;
    sliderOut = new QSlider(Qt::Horizontal, parent);
    sliderOut->setObjectName(objectName + QStringLiteral("Slider"));
    sliderOut->setRange(minimum, maximum);
    sliderOut->setAccessibleName(label);
    spinOut = new QSpinBox(parent);
    spinOut->setObjectName(objectName + QStringLiteral("Spin"));
    spinOut->setRange(minimum, maximum);
    spinOut->setSuffix(QStringLiteral(" %"));
    spinOut->setAccessibleName(label);
    row->addWidget(sliderOut, 1);
    row->addWidget(spinOut);
    form->addRow(label, row);
    QObject::connect(sliderOut, &QSlider::valueChanged, spinOut, &QSpinBox::setValue);
    QObject::connect(spinOut, &QSpinBox::valueChanged, sliderOut, &QSlider::setValue);
}

} // namespace

PieceImagePanel::PieceImagePanel(QWidget* parent)
    : QWidget(parent)
    , m_baseRecipe(PieceSetRecipe::defaultRecipe())
{
    setAcceptDrops(true);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(wrappedLabel(tr("画像を割り当てた駒だけが画像の駒になります（ほかの駒は文字の駒のまま）。"), this));
    buildImageSection(this);
    buildPlacementSection(this);
    buildLabelSection(this);
    layout->addStretch();

    syncControls();
    updatePieceNames();
    updateLabelGlyphs();
    refreshView();
}

void PieceImagePanel::buildImageSection(QWidget* page)
{
    auto* group = new QGroupBox(tr("駒と画像"), page);
    auto* form = new QFormLayout(group);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_pieceCombo = new QComboBox(group);
    m_pieceCombo->setObjectName(QStringLiteral("pieceImagePieceCombo"));
    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) m_pieceCombo->addItem(PieceSetRecipe::pieceDisplayName(i));
    form->addRow(tr("作る駒"), m_pieceCombo);

    auto* buttons = new QHBoxLayout;
    m_chooseButton = new QPushButton(tr("画像を選ぶ…"), group);
    m_chooseButton->setObjectName(QStringLiteral("pieceImageChooseButton"));
    m_chooseButton->setAutoDefault(false);
    m_chooseButton->setToolTip(
        tr("PNG・JPEG・WebP・BMP の画像を選びます（このタブへのドロップでも選べます）。"
           "透過のある画像は、透けた所に木地が見えます。"));
    m_removeButton = new QPushButton(tr("画像を外す"), group);
    m_removeButton->setObjectName(QStringLiteral("pieceImageRemoveButton"));
    m_removeButton->setAutoDefault(false);
    m_removeButton->setToolTip(tr("この駒を文字の駒に戻します。"));
    buttons->addWidget(m_chooseButton);
    buttons->addWidget(m_removeButton);
    buttons->addStretch();
    form->addRow(tr("画像"), buttons);
    page->layout()->addWidget(group);

    connect(m_pieceCombo, &QComboBox::currentIndexChanged, this, &PieceImagePanel::onPieceSelected);
    connect(m_chooseButton, &QPushButton::clicked, this, &PieceImagePanel::chooseImage);
    connect(m_removeButton, &QPushButton::clicked, this, &PieceImagePanel::removeImage);
}

void PieceImagePanel::buildPlacementSection(QWidget* page)
{
    auto* group = new QGroupBox(tr("画像の位置と大きさ"), page);
    auto* layout = new QVBoxLayout(group);

    m_view = new PieceImagePlacementView(group);
    m_view->setObjectName(QStringLiteral("pieceImagePlacementView"));
    m_view->setAccessibleName(tr("画像の位置と大きさ"));
    m_view->setToolTip(tr("ドラッグ・矢印キーで位置、マウスホイール・＋−キーで大きさを変えます。"));
    layout->addWidget(m_view);

    m_fixedNote = wrappedLabel(
        tr("この駒は元の画像が保存されていないため、位置・大きさ・文字を変えられません。"
           "画像を選び直すか、画像を外して文字の駒に戻せます。"),
        group);
    m_fixedNote->setObjectName(QStringLiteral("pieceImageFixedNote"));
    layout->addWidget(m_fixedNote);

    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    auto* fitColumn = new QVBoxLayout;
    m_coverRadio = new QRadioButton(tr("駒の形いっぱいに敷く"), group);
    m_coverRadio->setObjectName(QStringLiteral("pieceImageFitCoverRadio"));
    m_coverRadio->setToolTip(tr("画像を駒の形（五角形）で切り抜きます。写真に向いています。"));
    m_surfaceRadio = new QRadioButton(tr("木地の駒の上に載せる"), group);
    m_surfaceRadio->setObjectName(QStringLiteral("pieceImageFitSurfaceRadio"));
    m_surfaceRadio->setToolTip(tr("木地の駒の中に画像を収めます。背景が透明のイラストやロゴに向いています。"));
    fitColumn->addWidget(m_coverRadio);
    fitColumn->addWidget(m_surfaceRadio);
    // 「位置を戻す」は入れ方の右下に置く（行を増やすと、タブの中身が既定の高さに収まらない）
    m_resetButton = new QPushButton(tr("位置を戻す"), group);
    m_resetButton->setObjectName(QStringLiteral("pieceImageResetPlacementButton"));
    m_resetButton->setAutoDefault(false);
    m_resetButton->setToolTip(tr("画像の位置と大きさを、画像を選んだときの状態に戻します。"));
    auto* fitRow = new QHBoxLayout;
    fitRow->addLayout(fitColumn);
    fitRow->addStretch();
    fitRow->addWidget(m_resetButton, 0, Qt::AlignBottom);
    form->addRow(tr("入れ方"), fitRow);
    addPercentRow(form, tr("大きさ"), QStringLiteral("pieceImageScale"), ImageFace::kMinScalePercent,
                  ImageFace::kMaxScalePercent, group, m_scaleSlider, m_scaleSpin);
    layout->addLayout(form);
    page->layout()->addWidget(group);

    connect(m_coverRadio, &QRadioButton::toggled, this, &PieceImagePanel::onFitToggled);
    connect(m_scaleSpin, &QSpinBox::valueChanged, this, &PieceImagePanel::onScaleChanged);
    connect(m_resetButton, &QPushButton::clicked, this, &PieceImagePanel::resetPlacement);
    connect(m_view, &PieceImagePlacementView::dragStarted, this, &PieceImagePanel::onDragStarted);
    connect(m_view, &PieceImagePlacementView::dragMoved, this, &PieceImagePanel::onDragMoved);
    connect(m_view, &PieceImagePlacementView::nudged, this, &PieceImagePanel::onNudged);
    connect(m_view, &PieceImagePlacementView::zoomed, this, &PieceImagePanel::onZoomed);
}

void PieceImagePanel::buildLabelSection(QWidget* page)
{
    auto* group = new QGroupBox(tr("駒の文字と後手の向き"), page);
    auto* layout = new QVBoxLayout(group);
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_labelCombo = new QComboBox(group);
    m_labelCombo->setObjectName(QStringLiteral("pieceImageLabelCombo"));
    m_labelCombo->addItems({tr("重ねない"), tr("下に重ねる"), tr("上に重ねる")});
    m_labelCombo->setToolTip(
        tr("駒の種類が分かるよう、駒の文字を小さく重ねます。文字と書体は「書体・文字」タブ、"
           "色は「駒面・木目・配色」タブの文字色を使います。"));
    form->addRow(tr("駒の文字"), m_labelCombo);
    addPercentRow(form, tr("文字の大きさ"), QStringLiteral("pieceImageLabelSize"), ImageFace::kMinLabelSizePercent,
                  ImageFace::kMaxLabelSizePercent, group, m_labelSizeSlider, m_labelSizeSpin);
    layout->addLayout(form);

    m_uprightCheck = new QCheckBox(tr("後手の駒でも画像を正立させる"), group);
    m_uprightCheck->setObjectName(QStringLiteral("pieceImageUprightCheck"));
    m_uprightCheck->setToolTip(
        tr("外すと、実物の駒と同じく、後手の駒は画像ごと逆さになります。付けると、駒の形と文字だけが逆さになります。"));
    layout->addWidget(m_uprightCheck);
    page->layout()->addWidget(group);

    connect(m_labelCombo, &QComboBox::currentIndexChanged, this, &PieceImagePanel::onLabelPlaceChanged);
    connect(m_labelSizeSpin, &QSpinBox::valueChanged, this, &PieceImagePanel::onLabelSizeChanged);
    connect(m_uprightCheck, &QCheckBox::toggled, this, &PieceImagePanel::onUprightToggled);
}

void PieceImagePanel::setFaces(const Faces& faces)
{
    m_faces = faces;
    syncControls();
    updatePieceNames();
    refreshView();
}

void PieceImagePanel::setBaseRecipe(const PieceSetRecipe& recipe)
{
    m_baseRecipe = recipe;
    updateLabelGlyphs();
    refreshView();
}

int PieceImagePanel::currentPiece() const
{
    return qBound(0, m_pieceCombo->currentIndex(), PieceSetRecipe::kPieceCount - 1);
}

void PieceImagePanel::setCurrentPiece(int pieceIndex)
{
    m_pieceCombo->setCurrentIndex(qBound(0, pieceIndex, PieceSetRecipe::kPieceCount - 1));
}

bool PieceImagePanel::loadImageFile(const QString& path, QString* errorOut)
{
    const QImage image = PieceImageSource::load(path, errorOut);
    if (image.isNull()) return false;

    // 画像を替えたら位置と大きさは既定に戻し、入れ方・文字の設定は残す。
    // 元画像の無い画像の駒に選び直したときは、できあがった駒画像を捨てる
    ImageFace& face = currentFace();
    face.source = image;
    face.fixedSente = QImage();
    face.fixedGote = QImage();
    face.resetPlacement();
    syncControls();
    updatePieceNames();
    notifyChanged();
    return true;
}

void PieceImagePanel::onPieceSelected(int)
{
    syncControls();
    updateLabelGlyphs();
    refreshView();
}

void PieceImagePanel::chooseImage()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("駒にする画像を選択"),
                                                      AppearanceSettings::pieceImageLastDirectory(),
                                                      PieceImageSource::fileFilter());
    if (path.isEmpty()) return;
    AppearanceSettings::pieceImageLastDirectory.set(QFileInfo(path).absolutePath());
    assignImageFile(path);
}

void PieceImagePanel::assignImageFile(const QString& path)
{
    QString error;
    if (!loadImageFile(path, &error)) AppNotice::show(this, AppNotice::Kind::Warning, tr("画像の駒"), error);
}

void PieceImagePanel::dragEnterEvent(QDragEnterEvent* event)
{
    // 手元のファイル1つだけを受ける
    const QMimeData* mime = event->mimeData();
    if (mime->hasUrls() && mime->urls().size() == 1 && mime->urls().constFirst().isLocalFile())
        event->acceptProposedAction();
}

void PieceImagePanel::dropEvent(QDropEvent* event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    if (urls.size() != 1 || !urls.constFirst().isLocalFile()) return;
    event->acceptProposedAction();
    assignImageFile(urls.constFirst().toLocalFile());
}

void PieceImagePanel::removeImage()
{
    currentFace().clear();
    syncControls();
    updatePieceNames();
    notifyChanged();
}

void PieceImagePanel::onFitToggled()
{
    ImageFace& face = currentFace();
    const ImageFace::Fit fit = m_surfaceRadio->isChecked() ? ImageFace::Fit::OnSurface : ImageFace::Fit::Cover;
    if (face.fit == fit) return;
    // 入れ方を替えると基準の大きさと枠が変わるので、位置と大きさは既定に戻す
    face.fit = fit;
    face.resetPlacement();
    syncControls();
    notifyChanged();
}

void PieceImagePanel::onScaleChanged(int percent)
{
    if (currentFace().scalePercent == percent) return;
    currentFace().scalePercent = percent;
    notifyChanged();
}

void PieceImagePanel::resetPlacement()
{
    currentFace().resetPlacement();
    syncControls();
    notifyChanged();
}

void PieceImagePanel::onLabelPlaceChanged(int index)
{
    if (index < 0 || index >= static_cast<int>(std::size(kLabelPlaces))) return;
    currentFace().label = kLabelPlaces[index];
    syncControls();
    notifyChanged();
}

void PieceImagePanel::onLabelSizeChanged(int percent)
{
    if (currentFace().labelSizePercent == percent) return;
    currentFace().labelSizePercent = percent;
    notifyChanged();
}

void PieceImagePanel::onUprightToggled(bool checked)
{
    currentFace().uprightForGote = checked;
    notifyChanged();
}

void PieceImagePanel::onDragStarted()
{
    const ImageFace& face = currentFace();
    m_dragStartOffset = QPoint(face.offsetXPercent, face.offsetYPercent);
}

void PieceImagePanel::onDragMoved(const QPointF& percentDelta)
{
    setOffset(m_dragStartOffset.x() + static_cast<int>(std::lround(percentDelta.x())),
              m_dragStartOffset.y() + static_cast<int>(std::lround(percentDelta.y())));
}

void PieceImagePanel::onNudged(int dxPercent, int dyPercent)
{
    const ImageFace& face = currentFace();
    setOffset(face.offsetXPercent + dxPercent, face.offsetYPercent + dyPercent);
}

void PieceImagePanel::onZoomed(int steps)
{
    // 今の大きさの約 6 % ずつ変える（数値の欄が変わり、onScaleChanged に届く）
    const int current = currentFace().scalePercent;
    const int step = qMax(1, static_cast<int>(std::lround(current * 0.06)));
    m_scaleSpin->setValue(current + step * steps);
}

PieceSetRecipe::ImageFace& PieceImagePanel::currentFace()
{
    return m_faces[static_cast<std::size_t>(currentPiece())];
}

void PieceImagePanel::setOffset(int xPercent, int yPercent)
{
    ImageFace& face = currentFace();
    const int x = qBound(ImageFace::kMinOffsetPercent, xPercent, ImageFace::kMaxOffsetPercent);
    const int y = qBound(ImageFace::kMinOffsetPercent, yPercent, ImageFace::kMaxOffsetPercent);
    if (face.offsetXPercent == x && face.offsetYPercent == y) return;
    face.offsetXPercent = x;
    face.offsetYPercent = y;
    notifyChanged();
}

void PieceImagePanel::syncControls()
{
    const ImageFace& face = currentFace();
    const bool adjustable = !face.source.isNull();

    const QSignalBlocker bCover(m_coverRadio), bSurface(m_surfaceRadio), bScale(m_scaleSpin), bLabel(m_labelCombo);
    const QSignalBlocker bLabelSize(m_labelSizeSpin), bUpright(m_uprightCheck);
    m_coverRadio->setChecked(face.fit == ImageFace::Fit::Cover);
    m_surfaceRadio->setChecked(face.fit == ImageFace::Fit::OnSurface);
    m_scaleSpin->setValue(face.scalePercent);
    m_scaleSlider->setValue(face.scalePercent);
    for (int i = 0; i < static_cast<int>(std::size(kLabelPlaces)); ++i) {
        if (kLabelPlaces[i] == face.label) m_labelCombo->setCurrentIndex(i);
    }
    m_labelSizeSpin->setValue(face.labelSizePercent);
    m_labelSizeSlider->setValue(face.labelSizePercent);
    m_uprightCheck->setChecked(face.uprightForGote);

    m_removeButton->setEnabled(face.hasImage());
    m_fixedNote->setVisible(face.isFixed());
    for (QWidget* widget : {static_cast<QWidget*>(m_coverRadio), static_cast<QWidget*>(m_surfaceRadio),
                            static_cast<QWidget*>(m_scaleSlider), static_cast<QWidget*>(m_scaleSpin),
                            static_cast<QWidget*>(m_resetButton), static_cast<QWidget*>(m_labelCombo),
                            static_cast<QWidget*>(m_uprightCheck)}) {
        widget->setEnabled(adjustable);
    }
    const bool labelShown = adjustable && face.label != ImageFace::LabelPlace::None;
    m_labelSizeSlider->setEnabled(labelShown);
    m_labelSizeSpin->setEnabled(labelShown);
}

void PieceImagePanel::updatePieceNames()
{
    for (int i = 0; i < PieceSetRecipe::kPieceCount; ++i) {
        const QString name = PieceSetRecipe::pieceDisplayName(i);
        m_pieceCombo->setItemText(i, m_faces[static_cast<std::size_t>(i)].hasImage() ? tr("%1（画像）").arg(name) : name);
    }
}

void PieceImagePanel::updateLabelGlyphs()
{
    m_labelGlyphs = PieceSetGenerator::labelGlyphs(m_baseRecipe, currentPiece());
}

void PieceImagePanel::refreshView()
{
    PieceSetRecipe recipe = m_baseRecipe;
    recipe.imageFaces = m_faces;
    m_view->setPiece(recipe, currentPiece(), m_labelGlyphs);
}

void PieceImagePanel::notifyChanged()
{
    refreshView();
    emit changed();
}
