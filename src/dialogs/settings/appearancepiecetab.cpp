/// @file appearancepiecetab.cpp
/// @brief 外観ダイアログの「駒」タブ（駒セット見本ギャラリー・カスタム駒管理）の実装

#include "appearancepiecetab.h"

#include "appnotice.h"
#include "automationmeta.h"
#include "boardappearance.h"
#include "boardappearancesamples.h"
#include "custompiecemetadatadialog.h"
#include "custompiecepack.h"
#include "dialogutils.h"
#include "piececreatordialog.h"
#include "piecesetgenerator.h"
#include "piecestylecatalog.h"
#include "plaintooltip.h"

#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QUrl>
#include <QVBoxLayout>

namespace Samples = BoardAppearanceSamples;

namespace {

/// 元画像の無い画像の駒（書き出した駒セットを取り込んだもの）があれば、編集の前に知らせる
void noticeFixedImagePieces(QWidget* parent, const QString& title, const QStringList& pieces)
{
    if (pieces.isEmpty()) return;
    AppNotice::show(parent, AppNotice::Kind::Information, title,
                    QCoreApplication::translate(
                        "BoardAppearanceDialog",
                        "次の駒は元の画像が保存されていないため、画像の位置・大きさ・文字を変えられません"
                        "（画像はそのまま残ります）。画像を選び直すことはできます。\n\n%1")
                        .arg(pieces.join(QStringLiteral(", "))));
}

} // namespace

AppearancePieceTab::AppearancePieceTab(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);

    m_pieceFilter = new QComboBox(this);
    m_pieceFilter->setObjectName(QStringLiteral("appearancePieceFilter"));
    // 項目のデータは PieceStyleCatalog::Family の値（0 は「すべて」）。並びは PieceStyleCatalog::filterFamilies()
    m_pieceFilter->addItem(
        QCoreApplication::translate("BoardAppearanceDialog", "すべての駒（%1種類）")
            .arg(PieceStyleCatalog::entries().size()),
        0);
    for (const PieceStyleCatalog::Family family : PieceStyleCatalog::filterFamilies()) {
        m_pieceFilter->addItem(PieceStyleCatalog::familyName(family), static_cast<int>(family));
    }
    layout->addWidget(m_pieceFilter);

    m_pieceList = Samples::createGallery(this, QStringLiteral("appearancePieces"));
    Samples::installResponsiveGrid(m_pieceList);
    m_sampleDelegate = new Samples::LazySampleDelegate([](const QModelIndex& index) {
        return Samples::pieceSample(index.data(Qt::UserRole).toString());
    }, m_pieceList);
    m_pieceList->setItemDelegate(m_sampleDelegate);
    layout->addWidget(m_pieceList, 1);

    buildCustomToolbar();
    rebuildGallery();

    connect(m_pieceList, &QListWidget::currentRowChanged, this, &AppearancePieceTab::selectPiece);
    connect(m_pieceFilter, &QComboBox::currentIndexChanged, this, &AppearancePieceTab::filterPieces);
    connect(&PiecePackRepository::instance(), &PiecePackRepository::packsChanged,
            this, &AppearancePieceTab::onPacksChanged);
    connect(&BoardAppearance::instance(), &BoardAppearance::pieceStyleChanged,
            this, &AppearancePieceTab::syncSelection);
}

void AppearancePieceTab::buildCustomToolbar()
{
    auto* customBar = new QHBoxLayout;
    m_createPieceButton = new QPushButton(QCoreApplication::translate("BoardAppearanceDialog", "制作…"), this);
    m_createPieceButton->setObjectName(QStringLiteral("createCustomPieceButton"));
    m_createPieceButton->setAutoDefault(false);
    connect(m_createPieceButton, &QPushButton::clicked, this, &AppearancePieceTab::createCustomPiece);
    customBar->addWidget(m_createPieceButton);

    m_importPieceButton = new QPushButton(QCoreApplication::translate("BoardAppearanceDialog", "取り込み…"), this);
    m_importPieceButton->setObjectName(QStringLiteral("importCustomPieceButton"));
    m_importPieceButton->setAutoDefault(false);
    AutomationMeta::setAccess(m_importPieceButton, AutomationMeta::Access::Forbidden);
    connect(m_importPieceButton, &QPushButton::clicked, this, &AppearancePieceTab::importCustomPiece);
    customBar->addWidget(m_importPieceButton);

    m_managePieceButton = new QPushButton(QCoreApplication::translate("BoardAppearanceDialog", "管理"), this);
    m_managePieceButton->setObjectName(QStringLiteral("manageCustomPieceButton"));
    m_managePieceButton->setAutoDefault(false);
    auto* manageMenu = new QMenu(m_managePieceButton);
    m_editPieceRecipeAction = manageMenu->addAction(QCoreApplication::translate("BoardAppearanceDialog", "駒を編集…"));
    connect(m_editPieceRecipeAction, &QAction::triggered, this, &AppearancePieceTab::editCustomPieceRecipe);
    m_duplicatePieceRecipeAction =
        manageMenu->addAction(QCoreApplication::translate("BoardAppearanceDialog", "複製して編集…"));
    connect(m_duplicatePieceRecipeAction, &QAction::triggered, this, &AppearancePieceTab::duplicateCustomPieceRecipe);
    manageMenu->addSeparator();
    m_editCustomPieceAction =
        manageMenu->addAction(QCoreApplication::translate("BoardAppearanceDialog", "情報を編集…"));
    connect(m_editCustomPieceAction, &QAction::triggered, this, &AppearancePieceTab::editCustomPieceMetadata);
    m_exportCustomPieceAction =
        manageMenu->addAction(QCoreApplication::translate("BoardAppearanceDialog", "書き出し…"));
    AutomationMeta::setAccess(m_exportCustomPieceAction, AutomationMeta::Access::Forbidden);
    connect(m_exportCustomPieceAction, &QAction::triggered, this, &AppearancePieceTab::exportCustomPiece);
    m_deleteCustomPieceAction = manageMenu->addAction(QCoreApplication::translate("BoardAppearanceDialog", "削除…"));
    connect(m_deleteCustomPieceAction, &QAction::triggered, this, &AppearancePieceTab::deleteCustomPiece);
    manageMenu->addSeparator();
    auto* openFolderAction =
        manageMenu->addAction(QCoreApplication::translate("BoardAppearanceDialog", "駒フォルダを開く"));
    AutomationMeta::setAccess(openFolderAction, AutomationMeta::Access::Forbidden);
    connect(openFolderAction, &QAction::triggered, this, &AppearancePieceTab::openCustomPiecesFolder);
    auto* reloadAction = manageMenu->addAction(QCoreApplication::translate("BoardAppearanceDialog", "再読み込み"));
    connect(reloadAction, &QAction::triggered, this, &AppearancePieceTab::reloadPieceStyles);
    manageMenu->addSeparator();
    auto* templateMenu =
        manageMenu->addMenu(QCoreApplication::translate("BoardAppearanceDialog", "制作テンプレートを書き出す"));
    auto* svgTemplateAction =
        templateMenu->addAction(QCoreApplication::translate("BoardAppearanceDialog", "SVG テンプレート…"));
    AutomationMeta::setAccess(svgTemplateAction, AutomationMeta::Access::Forbidden);
    connect(svgTemplateAction, &QAction::triggered, this, &AppearancePieceTab::exportSvgTemplate);
    auto* pngTemplateAction =
        templateMenu->addAction(QCoreApplication::translate("BoardAppearanceDialog", "PNG テンプレート（512px）…"));
    AutomationMeta::setAccess(pngTemplateAction, AutomationMeta::Access::Forbidden);
    connect(pngTemplateAction, &QAction::triggered, this, &AppearancePieceTab::exportPngTemplate);
    m_managePieceButton->setMenu(manageMenu);
    customBar->addWidget(m_managePieceButton);
    customBar->addStretch();
    static_cast<QVBoxLayout*>(layout())->addLayout(customBar);
}

void AppearancePieceTab::setFilterFamilyValue(int familyValue)
{
    m_pieceFilter->setCurrentIndex(qMax(0, m_pieceFilter->findData(familyValue)));
}

int AppearancePieceTab::currentFilterFamilyValue() const
{
    return m_pieceFilter->currentData().toInt();
}

void AppearancePieceTab::syncSelection()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    const QSignalBlocker blockPieces(m_pieceList);
    m_pieceList->setCurrentRow(static_cast<int>(PieceStyleCatalog::ids().indexOf(style)));
    updateCustomActions();
}

void AppearancePieceTab::selectPiece(int row)
{
    if (row < 0) return;
    BoardAppearance::instance().setPieceStyle(m_pieceList->item(row)->data(Qt::UserRole).toString());
}

void AppearancePieceTab::filterPieces(int index)
{
    // 項目のデータが PieceStyleCatalog::Family の値（0 は「すべて」）
    if (index < 0 || index >= m_pieceFilter->count()) return;
    const int shown = m_pieceFilter->itemData(index).toInt();
    for (int row = 0; row < m_pieceList->count(); ++row) {
        auto* item = m_pieceList->item(row);
        const auto family = PieceStyleCatalog::family(item->data(Qt::UserRole).toString());
        item->setHidden(shown != 0 && static_cast<int>(family) != shown);
    }
}

void AppearancePieceTab::onPacksChanged(PiecePackRepository::ChangeKind, const QString&)
{
    rebuildGallery();
    syncSelection();
}

void AppearancePieceTab::rebuildGallery()
{
    const QSignalBlocker blockList(m_pieceList);
    const QSignalBlocker blockFilter(m_pieceFilter);
    m_pieceList->clear();
    if (m_sampleDelegate) m_sampleDelegate->clear();

    const auto& entries = PieceStyleCatalog::entries();
    m_pieceFilter->setItemText(
        0, QCoreApplication::translate("BoardAppearanceDialog", "すべての駒（%1種類）").arg(entries.size()));

    // 見本は描くときに作る。項目の大きさを揃えるため、同じ大きさの空の画像を全項目で共有する。
    const QIcon placeholder = Samples::placeholder();
    for (const auto& entry : entries) {
        const QString display = PieceStyleCatalog::displayName(entry.id);
        auto* item = new QListWidgetItem(placeholder, display, m_pieceList);
        item->setData(Qt::UserRole, entry.id);
        QStringList tooltipLines{display};
        if (entry.isCustom) {
            if (!entry.author.isEmpty()) {
                tooltipLines.append(QCoreApplication::translate("BoardAppearanceDialog", "作者: %1").arg(entry.author));
            }
            if (!entry.license.isEmpty()) {
                tooltipLines.append(
                    QCoreApplication::translate("BoardAppearanceDialog", "ライセンス: %1").arg(entry.license));
            }
            if (!entry.description.isEmpty()) tooltipLines.append(entry.description);
        }
        item->setToolTip(plainToolTip(tooltipLines.join(QLatin1Char('\n'))));
    }
    filterPieces(m_pieceFilter->currentIndex());
}

void AppearancePieceTab::updateCustomActions()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    const auto entry = PieceStyleCatalog::findEntry(style);
    const bool isCustom = entry.has_value() && entry->isCustom;
    const bool hasRecipe = isCustom && entry->hasGeneratorRecipe;
    if (m_editPieceRecipeAction) m_editPieceRecipeAction->setEnabled(hasRecipe);
    if (m_duplicatePieceRecipeAction) m_duplicatePieceRecipeAction->setEnabled(hasRecipe);
    if (m_editCustomPieceAction) m_editCustomPieceAction->setEnabled(isCustom);
    if (m_exportCustomPieceAction) m_exportCustomPieceAction->setEnabled(isCustom);
    if (m_deleteCustomPieceAction) m_deleteCustomPieceAction->setEnabled(isCustom);
}

void AppearancePieceTab::createCustomPiece()
{
    PieceCreatorDialog dialog(PieceSetRecipe::defaultRecipe(), QString(), window());
    if (dialog.exec() != QDialog::Accepted || dialog.savedStyleId().isEmpty()) return;
    BoardAppearance::instance().setPieceStyle(dialog.savedStyleId());
}

void AppearancePieceTab::editCustomPieceRecipe()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    QString error;
    QStringList fixedPieces;
    const auto recipe = PieceSetGenerator::loadRecipeFromPack(style, &error, &fixedPieces);
    if (!recipe) {
        AppNotice::show(window(), AppNotice::Kind::Warning,
                        QCoreApplication::translate("BoardAppearanceDialog", "オリジナル駒を編集"), error);
        return;
    }
    noticeFixedImagePieces(window(), QCoreApplication::translate("BoardAppearanceDialog", "オリジナル駒を編集"),
                           fixedPieces);

    PieceCreatorDialog dialog(*recipe, style, window());
    dialog.exec();
}

void AppearancePieceTab::duplicateCustomPieceRecipe()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    QString error;
    QStringList fixedPieces;
    auto recipe = PieceSetGenerator::loadRecipeFromPack(style, &error, &fixedPieces);
    if (!recipe) {
        AppNotice::show(window(), AppNotice::Kind::Warning,
                        QCoreApplication::translate("BoardAppearanceDialog", "オリジナル駒を複製"), error);
        return;
    }
    noticeFixedImagePieces(window(), QCoreApplication::translate("BoardAppearanceDialog", "オリジナル駒を複製"),
                           fixedPieces);
    recipe->name = recipe->name.trimmed() + QCoreApplication::translate("BoardAppearanceDialog", "（コピー）");

    PieceCreatorDialog dialog(*recipe, QString(), window());
    if (dialog.exec() != QDialog::Accepted || dialog.savedStyleId().isEmpty()) return;
    BoardAppearance::instance().setPieceStyle(dialog.savedStyleId());
}

void AppearancePieceTab::importCustomPiece()
{
    const QString dir = QFileDialog::getExistingDirectory(
        window(), QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒フォルダを選択"));
    if (dir.isEmpty()) return;

    QStringList errors;
    QString importedName;
    const QString styleId = CustomPiecePack::importFromDirectory(dir, &errors, &importedName);
    if (styleId.isEmpty()) {
        const QString message = QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒を取り込めませんでした。\n\n%1")
                                    .arg(errors.join(QLatin1Char('\n')));
        AppNotice::show(window(), AppNotice::Kind::Warning,
                        QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒の取り込み"), message);
        return;
    }

    BoardAppearance::instance().setPieceStyle(styleId);
    AppNotice::show(window(), AppNotice::Kind::Information,
                    QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒の取り込み"),
                    QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒「%1」を取り込みました。")
                        .arg(importedName));
}

void AppearancePieceTab::editCustomPieceMetadata()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    const auto entry = PieceStyleCatalog::findEntry(style);
    if (!entry || !entry->isCustom) return;

    CustomPiecePack::Metadata initial;
    initial.name = entry->name;
    initial.author = entry->author;
    initial.license = entry->license;
    initial.description = entry->description;
    initial.hasGeneratorRecipe = entry->hasGeneratorRecipe;

    CustomPieceMetadataDialog dialog(initial, window());
    if (dialog.exec() != QDialog::Accepted) return;

    QString error;
    if (!CustomPiecePack::updateMetadata(style, dialog.metadata(), &error)) {
        AppNotice::show(window(), AppNotice::Kind::Warning,
                        QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒の情報編集"), error);
    }
}

void AppearancePieceTab::exportCustomPiece()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    if (!CustomPiecePack::isCustomStyleId(style) || !PieceStyleCatalog::contains(style)) return;

    const QString dir = QFileDialog::getExistingDirectory(
        window(), QCoreApplication::translate("BoardAppearanceDialog", "書き出し先のフォルダを選択"));
    if (dir.isEmpty()) return;

    QString error;
    if (!CustomPiecePack::exportToDirectory(style, dir, &error)) {
        AppNotice::show(window(), AppNotice::Kind::Warning,
                        QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒の書き出し"), error);
        return;
    }
    const auto entry = PieceStyleCatalog::findEntry(style);
    QString message = QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒を書き出しました。\n%1").arg(dir);
    if (entry && entry->hasGeneratorRecipe) {
        message += QStringLiteral("\n\n")
            + QCoreApplication::translate("BoardAppearanceDialog",
                                          "他者へ配布する場合は、使用したフォントと画像の利用条件を確認してください。");
    }
    AppNotice::show(window(), AppNotice::Kind::Information,
                    QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒の書き出し"), message);
}

void AppearancePieceTab::deleteCustomPiece()
{
    const QString style = BoardAppearance::instance().pieceStyle();
    const auto entry = PieceStyleCatalog::findEntry(style);
    if (!entry || !entry->isCustom) return;

    if (!DialogUtils::confirmAction(
            window(),
            QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒の削除"),
            QCoreApplication::translate("BoardAppearanceDialog",
                                        "カスタム駒「%1」を削除しますか？\nこの操作は元に戻せません。")
                .arg(entry->name),
            QCoreApplication::translate("BoardAppearanceDialog", "削除する"),
            QMessageBox::Warning)) {
        return;
    }

    QString error;
    if (!CustomPiecePack::removePack(style, &error)) {
        AppNotice::show(window(), AppNotice::Kind::Warning,
                        QCoreApplication::translate("BoardAppearanceDialog", "カスタム駒の削除"), error);
    }
}

void AppearancePieceTab::openCustomPiecesFolder()
{
    const QString root = PieceStyleCatalog::customPiecesDirectory();
    QString canonicalRoot;
    QString error;
    if (!SafePackStorage::prepareCustomRoot(root, canonicalRoot, &error)) {
        if (!error.isEmpty()) {
            AppNotice::show(window(), AppNotice::Kind::Warning,
                            QCoreApplication::translate("BoardAppearanceDialog", "駒フォルダを開く"), error);
        }
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(canonicalRoot));
}

void AppearancePieceTab::reloadPieceStyles()
{
    PiecePackRepository::instance().reload();
}

void AppearancePieceTab::exportSvgTemplate()
{
    exportTemplateWithFormat(false);
}

void AppearancePieceTab::exportPngTemplate()
{
    exportTemplateWithFormat(true);
}

void AppearancePieceTab::exportTemplateWithFormat(bool pngFormat)
{
    const QString dir = QFileDialog::getExistingDirectory(
        window(), QCoreApplication::translate("BoardAppearanceDialog", "テンプレートの書き出し先フォルダを選択"));
    if (dir.isEmpty()) return;

    QString error;
    const auto fmt = pngFormat ? CustomPiecePack::TemplateFormat::Png : CustomPiecePack::TemplateFormat::Svg;
    if (!CustomPiecePack::exportTemplate(dir, fmt, &error)) {
        AppNotice::show(window(), AppNotice::Kind::Warning,
                        QCoreApplication::translate("BoardAppearanceDialog", "制作テンプレートの書き出し"), error);
        return;
    }
    AppNotice::show(window(), AppNotice::Kind::Information,
                    QCoreApplication::translate("BoardAppearanceDialog", "制作テンプレートの書き出し"),
                    QCoreApplication::translate("BoardAppearanceDialog", "制作テンプレートを書き出しました。\n%1")
                        .arg(dir));
}
