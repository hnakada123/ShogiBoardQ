/// @file appnotice.cpp
/// @brief アプリ全体で共有する通知ダイアログ表示・自動化キャプチャ基盤の実装

#include "appnotice.h"

#include "appsettings.h"
#include "dialogfontscale.h"

#include <QAbstractButton>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QScreen>
#include <QWidget>

namespace {
AppNotice::ScopedCapture* s_activeCapture = nullptr;
} // namespace

AppNotice::ScopedCapture::ScopedCapture()
    : m_previous(s_activeCapture)
{
    s_activeCapture = this;
}

AppNotice::ScopedCapture::~ScopedCapture()
{
    s_activeCapture = m_previous;
}

bool AppNotice::captureIfActive(Kind kind, const QString& message)
{
    if (s_activeCapture == nullptr) return false;
    (kind == Kind::Critical ? s_activeCapture->m_errors : s_activeCapture->m_notices).append(message);
    return true;
}

AppNotice::Kind AppNotice::kindFromIcon(QMessageBox::Icon icon)
{
    if (icon == QMessageBox::Critical) return Kind::Critical;
    if (icon == QMessageBox::Warning) return Kind::Warning;
    return Kind::Information;
}

QMessageBox::Icon AppNotice::iconFromKind(Kind kind)
{
    if (kind == Kind::Critical) return QMessageBox::Critical;
    if (kind == Kind::Warning) return QMessageBox::Warning;
    return QMessageBox::Information;
}

QMessageBox* AppNotice::show(QWidget* parent, Kind kind, const QString& title, const QString& message, Wait wait)
{
    if (captureIfActive(kind, message)) return nullptr;
    auto* box = new QMessageBox(iconFromKind(kind), title, message, QMessageBox::Ok, parent);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setTextFormat(Qt::PlainText);
    box->setDefaultButton(QMessageBox::Ok);
    if (QAbstractButton* ok = box->button(QMessageBox::Ok)) ok->setFocus();
    DialogFontScale::install(box, AppSettings::messageBoxFontSize);
    if (wait == Wait::No) {
        box->setModal(false);
        box->show();
        return box;
    }
    box->exec();
    return nullptr;
}

void AppNotice::showWide(QWidget* parent, const QString& title, const QString& message, const QFont& measureFont)
{
    if (captureIfActive(Kind::Information, message)) return;
    QMessageBox box(QMessageBox::Information, title, message, QMessageBox::Ok, parent);
    box.setTextFormat(Qt::PlainText);
    int widest = 0;
    const QFontMetrics metrics(measureFont == QFont() ? box.font() : measureFont);
    const QStringList lines = message.split(QLatin1Char('\n'));
    for (const QString& line : lines) widest = qMax(widest, metrics.horizontalAdvance(line));
    if (const QScreen* screen = parent ? parent->screen() : QGuiApplication::primaryScreen()) {
        widest = qMin(widest, screen->availableGeometry().width() * 2 / 3);
    }
    box.setStyleSheet(QStringLiteral("QLabel#qt_msgbox_label { min-width: %1px; }").arg(widest + 8));
    DialogFontScale::install(&box, AppSettings::messageBoxFontSize);
    box.exec();
}

void AppNotice::replace(QPointer<QMessageBox>& previous, QWidget* parent, Kind kind, const QString& title,
                        const QString& message, Wait wait)
{
    if (previous) previous->close();
    previous = show(parent, kind, title, message, wait);
}

QMessageBox* AppNotice::createModeless(QWidget* parent, QMessageBox::Icon icon, const QString& title,
                                       const QString& message)
{
    if (captureIfActive(kindFromIcon(icon), message)) return nullptr;
    auto* box = new QMessageBox(icon, title, message, QMessageBox::Ok, parent);
    box->setTextFormat(Qt::PlainText);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setModal(false);
    DialogFontScale::install(box, AppSettings::messageBoxFontSize);
    return box;
}
