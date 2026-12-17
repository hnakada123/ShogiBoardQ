/// @file custompiecemetadatadialog.cpp
/// @brief カスタム駒パックのメタデータ編集ダイアログの実装

#include "custompiecemetadatadialog.h"

#include "appearancesettings.h"
#include "dialogfontscale.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

CustomPieceMetadataDialog::CustomPieceMetadataDialog(const CustomPiecePack::Metadata& initial, QWidget* parent)
    : AppDialog(parent)
    , m_initial(initial)
{
    setWindowTitle(tr("カスタム駒の情報編集"));
    setMinimumWidth(420);

    auto* layout = new QVBoxLayout(this);
    auto* form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_nameEdit = new QLineEdit(initial.name, this);
    m_nameEdit->setObjectName(QStringLiteral("customPieceNameEdit"));
    m_nameEdit->setMaxLength(CustomPiecePack::kMaxMetadataFieldLength);
    form->addRow(tr("表示名"), m_nameEdit);

    m_authorEdit = new QLineEdit(initial.author, this);
    m_authorEdit->setObjectName(QStringLiteral("customPieceAuthorEdit"));
    m_authorEdit->setMaxLength(CustomPiecePack::kMaxMetadataFieldLength);
    form->addRow(tr("作者"), m_authorEdit);

    m_licenseEdit = new QLineEdit(initial.license, this);
    m_licenseEdit->setObjectName(QStringLiteral("customPieceLicenseEdit"));
    m_licenseEdit->setMaxLength(CustomPiecePack::kMaxMetadataFieldLength);
    m_licenseEdit->setPlaceholderText(tr("例: CC-BY-4.0"));
    form->addRow(tr("ライセンス"), m_licenseEdit);

    m_descriptionEdit = new QPlainTextEdit(initial.description, this);
    m_descriptionEdit->setObjectName(QStringLiteral("customPieceDescriptionEdit"));
    m_descriptionEdit->setMinimumHeight(88);
    form->addRow(tr("説明"), m_descriptionEdit);

    layout->addLayout(form, 1);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_okButton = m_buttons->button(QDialogButtonBox::Ok);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(m_buttons);

    connect(m_nameEdit, &QLineEdit::textChanged, this, &CustomPieceMetadataDialog::updateAcceptEnabled);
    connect(m_descriptionEdit, &QPlainTextEdit::textChanged,
            this, &CustomPieceMetadataDialog::enforceDescriptionLimit);
    updateAcceptEnabled();

    DialogFontScale::Options opts;
    opts.size = AppearanceSettings::customPieceMetadataDialogSize;
    setupFontScale(AppearanceSettings::customPieceMetadataDialogFontSize, opts);
}

CustomPiecePack::Metadata CustomPieceMetadataDialog::metadata() const
{
    CustomPiecePack::Metadata result = m_initial;
    result.name = m_nameEdit->text().trimmed();
    result.author = m_authorEdit->text().trimmed();
    result.license = m_licenseEdit->text().trimmed();
    result.description = m_descriptionEdit->toPlainText().trimmed();
    return result;
}

void CustomPieceMetadataDialog::updateAcceptEnabled()
{
    if (m_okButton) {
        m_okButton->setEnabled(!m_nameEdit->text().trimmed().isEmpty());
    }
}

void CustomPieceMetadataDialog::enforceDescriptionLimit()
{
    const QString text = m_descriptionEdit->toPlainText();
    if (text.size() <= CustomPiecePack::kMaxDescriptionLength) return;
    const QSignalBlocker blocker(m_descriptionEdit);
    QTextCursor cursor = m_descriptionEdit->textCursor();
    const int pos = qMin(cursor.position(), CustomPiecePack::kMaxDescriptionLength);
    m_descriptionEdit->setPlainText(text.left(CustomPiecePack::kMaxDescriptionLength));
    cursor.setPosition(pos);
    m_descriptionEdit->setTextCursor(cursor);
}
