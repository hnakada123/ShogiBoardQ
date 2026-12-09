/// @file notificationpresenter.cpp
/// @brief エラー・情報の知らせをダイアログで出す NotificationPresenter の実装

#include "notificationpresenter.h"

#include <QWidget>

NotificationPresenter::NotificationPresenter(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
}

void NotificationPresenter::displayErrorMessage(const QString& message)
{
    displayMessage(ErrorBus::ErrorLevel::Error, message);
}

void NotificationPresenter::displayWarningMessage(const QString& message)
{
    displayMessage(ErrorBus::ErrorLevel::Warning, message);
}

void NotificationPresenter::displayMessage(ErrorBus::ErrorLevel level, const QString& message)
{
    // エラーを表示しても盤面の描画と操作は止めない（棋譜の読み込み失敗などは表示中の局面に影響しない）
    switch (level) {
    case ErrorBus::ErrorLevel::Info:
        information(m_deps.parentWidget, tr("Information"), message);
        break;
    case ErrorBus::ErrorLevel::Warning:
        warning(m_deps.parentWidget, tr("Warning"), message);
        break;
    case ErrorBus::ErrorLevel::Error:
    case ErrorBus::ErrorLevel::Critical:
        critical(m_deps.parentWidget, tr("Error"), message);
        break;
    }
}

void NotificationPresenter::showInformation(const QString& title, const QString& message)
{
    information(m_deps.parentWidget, title, message);
}

QMessageBox* NotificationPresenter::information(QWidget* parent, const QString& title, const QString& message, Wait wait)
{
    return AppNotice::show(parent, AppNotice::Kind::Information, title, message, wait);
}

void NotificationPresenter::informationWide(QWidget* parent, const QString& title, const QString& message,
                                            const QFont& measureFont)
{
    AppNotice::showWide(parent, title, message, measureFont);
}

void NotificationPresenter::replaceInformation(QPointer<QMessageBox>& previous, QWidget* parent, const QString& title,
                                               const QString& message, Wait wait)
{
    AppNotice::replace(previous, parent, AppNotice::Kind::Information, title, message, wait);
}

QMessageBox* NotificationPresenter::warning(QWidget* parent, const QString& title, const QString& message, Wait wait)
{
    return AppNotice::show(parent, AppNotice::Kind::Warning, title, message, wait);
}

QMessageBox* NotificationPresenter::critical(QWidget* parent, const QString& title, const QString& message, Wait wait)
{
    return AppNotice::show(parent, AppNotice::Kind::Critical, title, message, wait);
}

void NotificationPresenter::replaceCritical(QPointer<QMessageBox>& previous, QWidget* parent, const QString& title,
                                            const QString& message, Wait wait)
{
    AppNotice::replace(previous, parent, AppNotice::Kind::Critical, title, message, wait);
}
