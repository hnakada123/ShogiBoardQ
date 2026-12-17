#ifndef CUSTOMPIECEMETADATADIALOG_H
#define CUSTOMPIECEMETADATADIALOG_H

/// @file custompiecemetadatadialog.h
/// @brief カスタム駒パックのメタデータ（表示名・作者・ライセンス・説明）編集ダイアログ

#include "appdialog.h"
#include "custompiecepack.h"

class QDialogButtonBox;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

/**
 * @brief カスタム駒パックの manifest.json メタデータを編集するダイアログ
 */
class CustomPieceMetadataDialog : public AppDialog
{
    Q_OBJECT
public:
    explicit CustomPieceMetadataDialog(const CustomPiecePack::Metadata& initial, QWidget* parent = nullptr);

    CustomPiecePack::Metadata metadata() const;

private slots:
    void updateAcceptEnabled();
    void enforceDescriptionLimit();

private:
    CustomPiecePack::Metadata m_initial;
    QLineEdit* m_nameEdit = nullptr;
    QLineEdit* m_authorEdit = nullptr;
    QLineEdit* m_licenseEdit = nullptr;
    QPlainTextEdit* m_descriptionEdit = nullptr;
    QDialogButtonBox* m_buttons = nullptr;
    QPushButton* m_okButton = nullptr;
};

#endif // CUSTOMPIECEMETADATADIALOG_H
