/// @file appdialog.cpp
/// @brief アプリ内カスタムダイアログ共通基底クラスの実装

#include "appdialog.h"

#include "dialogutils.h"

#include <QVBoxLayout>

AppDialog::AppDialog(QWidget* parent, Qt::WindowFlags flags)
    : QDialog(parent, flags)
{
}

QVBoxLayout* AppDialog::contentLayout()
{
    if (auto* existing = qobject_cast<QVBoxLayout*>(layout())) {
        return existing;
    }
    auto* box = new QVBoxLayout(this);
    box->setContentsMargins(16, 16, 16, 16);
    box->setSpacing(10);
    return box;
}

DialogFontScale* AppDialog::setupFontScale(const Setting<int>& fontSize,
                                           const DialogFontScale::Options& options)
{
    m_fontScale = DialogFontScale::install(this, fontSize, options);
    return m_fontScale;
}

DialogFontScale* AppDialog::setupFontScale(const BoundedSetting<int>& fontSize,
                                           const DialogFontScale::Options& options)
{
    m_fontScale = DialogFontScale::install(this, fontSize, options);
    return m_fontScale;
}

void AppDialog::rememberSize(const Setting<QSize>& sizeSetting)
{
    DialogUtils::rememberDialogSize(this, sizeSetting);
}

void AppDialog::standardizeAppearance()
{
    DialogUtils::standardizeDialog(this);
}
