/// @file p2pinviteclipboard.cpp
/// @brief 招待文字列・合言葉をクリップボードに入れる部品の実装

#include "p2pinviteclipboard.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QMimeData>

#include <algorithm>

#include "securememory.h"

P2pInviteClipboard::P2pInviteClipboard(QObject* parent)
    : QObject(parent)
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &P2pInviteClipboard::clear);
}

P2pInviteClipboard::~P2pInviteClipboard()
{
    clear();
}

void P2pInviteClipboard::copy(const QString& text, quint64 expiresAt)
{
    if (text.isEmpty()) return;
    // 招待文字列と合言葉には、接続先（IP）と、招待を使うための秘密が入る。各 OS のクリップボード履歴（KDE Klipper・
    // Windows クリップボード履歴/クラウド同期・macOS Pasteboard）に残さない秘密の印を付け、期限切れ・破棄時に消去する（L10）
    auto* mime = new QMimeData;
    mime->setText(text);
    mime->setData(QStringLiteral("x-kde-passwordManagerHint"), QByteArrayLiteral("secret"));
#ifdef Q_OS_WIN
    const QByteArray zeroDword(4, '\0');
    mime->setData(QStringLiteral("ExcludeClipboardContentFromMonitorProcessing"), zeroDword);
    mime->setData(QStringLiteral("CanIncludeInClipboardHistory"), zeroDword);
    mime->setData(QStringLiteral("CanUploadToCloudClipboard"), zeroDword);
#elif defined(Q_OS_MACOS)
    mime->setData(QStringLiteral("org.nspasteboard.TransientType"), QByteArray());
    mime->setData(QStringLiteral("org.nspasteboard.ConcealedType"), QByteArray());
#endif
    QApplication::clipboard()->setMimeData(mime);
    SecureMemory::wipe(m_copied);
    m_copied = text;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    constexpr qint64 kLongestInviteSeconds = 15 * 60;
    const qint64 left = std::clamp<qint64>(static_cast<qint64>(expiresAt) - now, 0, kLongestInviteSeconds);
    m_timer.start(static_cast<int>(left * 1000));
}

void P2pInviteClipboard::clear()
{
    m_timer.stop();
    if (m_copied.isEmpty()) return;
    if (QClipboard* clipboard = QApplication::clipboard()) {
        if (clipboard->text(QClipboard::Clipboard) == m_copied) clipboard->clear(QClipboard::Clipboard);
        if (clipboard->supportsSelection() && clipboard->text(QClipboard::Selection) == m_copied) {
            clipboard->clear(QClipboard::Selection);
        }
    }
    SecureMemory::wipe(m_copied);
}
