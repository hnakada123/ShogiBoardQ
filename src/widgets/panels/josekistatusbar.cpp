/// @file josekistatusbar.cpp
/// @brief 定跡ウィンドウの状態表示の実装

#include "josekistatusbar.h"

#include "apptheme.h"
#include "josekibooksession.h"
#include "plaintooltip.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>

namespace {
constexpr int kTransientStatusMs = 2000;
} // namespace

JosekiStatusBar::JosekiStatusBar(const JosekiBookSession *session, QWidget *parent)
    : QFrame(parent)
    , m_session(session)
{
    Q_ASSERT(m_session);
    setFrameStyle(QFrame::StyledPanel | QFrame::Sunken);
    auto *statusLayout = new QHBoxLayout(this);
    statusLayout->setContentsMargins(8, 2, 8, 2);
    statusLayout->setSpacing(8);
    statusLayout->addWidget(new QLabel(tr("ファイル:"), this));
    m_filePathLabel = new QLabel(tr("未選択"), this);
    AppTheme::setRole(m_filePathLabel, AppTheme::Role::MutedText);
    m_filePathLabel->setTextFormat(Qt::PlainText);
    m_filePathLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_filePathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    statusLayout->addWidget(m_filePathLabel, 1);
    auto *sep = new QLabel(QStringLiteral("|"), this);
    AppTheme::setRole(sep, AppTheme::Role::MutedText);
    statusLayout->addWidget(sep);
    m_statusLabel = new QLabel(this);
    m_statusLabel->setTextFormat(Qt::PlainText);  // 局面数・定跡件数・処理状態
    statusLayout->addWidget(m_statusLabel);
    m_fileStatusLabel = new QLabel(this);
    m_fileStatusLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    statusLayout->addWidget(m_fileStatusLabel);

    m_transientTimer.setSingleShot(true);
    m_transientTimer.setInterval(kTransientStatusMs);
    connect(&m_transientTimer, &QTimer::timeout, this, &JosekiStatusBar::updateStatusText);
    connect(m_session, &JosekiBookSession::filePathChanged, this, &JosekiStatusBar::onFilePathChanged);
}

void JosekiStatusBar::sync(const View &view)
{
    m_view = view;
    updateFilePath();
    updateBadge();
    updateStatusText();
}

void JosekiStatusBar::showTransient(const QString &text)
{
    m_statusLabel->setText(text);
    m_transientTimer.start();
}

void JosekiStatusBar::onFilePathChanged()
{
    m_startedNewBook = m_session->filePath().isEmpty();
    updateFilePath();
}

void JosekiStatusBar::updateFilePath()
{
    const QString &filePath = m_session->filePath();
    QString text = filePath;
    AppTheme::Role role = AppTheme::Role::None;
    if (const QString &waiting = m_session->deferredLoadPath(); !waiting.isEmpty()) {
        text = waiting + tr(" (未読込)");
        role = AppTheme::Role::MutedText;
    } else if (filePath.isEmpty()) {
        text = m_startedNewBook ? tr("新規ファイル（未保存）") : tr("未選択");
        role = m_startedNewBook ? AppTheme::Role::AccentText : AppTheme::Role::MutedText;
    }
    m_filePathLabel->setText(text);
    AppTheme::setRole(m_filePathLabel, role);
    if (const QString tip = plainToolTip(filePath); m_filePathLabel->toolTip() != tip) m_filePathLabel->setToolTip(tip);
}

void JosekiStatusBar::updateBadge()
{
    QString text;
    AppTheme::Role role = AppTheme::Role::None;
    if (m_session->isModified()) {
        text = tr("未保存");
        role = AppTheme::Role::WarningBoldText;
    } else if (m_session->isReadOnly()) {
        text = tr("読取専用");
        role = AppTheme::Role::AccentBoldText;
    } else if (!m_session->isEmpty()) {
        text = tr("✓読込済");
        role = AppTheme::Role::SuccessBoldText;
    }
    m_fileStatusLabel->setText(text);
    AppTheme::setRole(m_fileStatusLabel, role);
}

void JosekiStatusBar::updateStatusText()
{
    if (m_transientTimer.isActive()) return;
    const JosekiBookSession::Activity activity = m_session->activity();
    QStringList statusParts;
    if (activity == JosekiBookSession::Activity::Loading) statusParts << tr("読み込み中...");
    else if (activity == JosekiBookSession::Activity::Saving) statusParts << tr("保存中...");
    else if (activity == JosekiBookSession::Activity::Merging) statusParts << tr("定跡ファイルを足しています...");
    else if (activity == JosekiBookSession::Activity::Importing) statusParts << tr("棋譜から定跡手を集めています...");
    if (m_session->isReadOnly()) statusParts << tr("読取専用（オンザフライ）");
    if (const std::optional<int> positions = m_session->knownPositionCount()) {
        statusParts << tr("局面数: %1").arg(QLocale().toString(*positions));
    }
    statusParts << (m_view.displayed ? tr("定跡: %1件").arg(m_view.moveCount) : tr("【停止中】"));
    if (m_view.recording) statusParts << tr("盤の手を登録中");
    m_statusLabel->setText(statusParts.join(QStringLiteral("  |  ")));
}
