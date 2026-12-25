/// @file p2pcreateinvitebox.cpp
/// @brief 「招待」タブの「招待する」の枠の実装

#include "p2pcreateinvitebox.h"

#include <QFontDatabase>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "apptheme.h"
#include "automationmeta.h"
#include "dialogutils.h"
#include "p2plobbyservice.h"
#include "p2pwindowtext.h"

P2pCreateInviteBox::P2pCreateInviteBox(P2pLobbyService* lobby, QWidget* parent)
    : QGroupBox(tr("招待する"), parent)
    , m_lobby(lobby)
{
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(DialogUtils::wrappedLabel(tr("上の条件で招待を作り、相手に伝えます。"), this));
    m_createInvite = new QPushButton(tr("招待を作る"), this);
    m_createInvite->setObjectName(QStringLiteral("p2pCreateInvite"));
    AppTheme::setRole(m_createInvite, AppTheme::Role::PrimaryAction);
    connect(m_createInvite, &QPushButton::clicked, this, &P2pCreateInviteBox::createRequested);
    layout->addWidget(m_createInvite);

    // 合言葉（口頭でも伝えられる短い形）。合言葉の付いた招待のときだけ見せる
    m_codeRow = new QWidget(this);
    m_codeRow->setObjectName(QStringLiteral("p2pInviteCodeRow"));
    auto* codeLayout = new QGridLayout(m_codeRow);
    codeLayout->setContentsMargins(0, 0, 0, 0);
    codeLayout->setVerticalSpacing(0);
    codeLayout->setColumnStretch(0, 1);
    codeLayout->addWidget(new QLabel(tr("合言葉（口頭でも伝えられます）"), m_codeRow), 0, 0, 1, 2);
    m_codeOut = new QLabel(m_codeRow);
    m_codeOut->setObjectName(QStringLiteral("p2pInviteCode"));
    m_codeOut->setTextFormat(Qt::PlainText);
    m_codeOut->setTextInteractionFlags(Qt::TextSelectableByMouse);
    // 読み上げたり見ながら打ったりするので、大きく、字の幅のそろった書体で出す
    QFont codeFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    codeFont.setPointSizeF(font().pointSizeF() * 1.8);
    codeFont.setBold(true);
    m_codeOut->setFont(codeFont);
    m_copyCode = new QPushButton(tr("合言葉をコピー"), m_codeRow);
    m_copyCode->setObjectName(QStringLiteral("p2pCopyCode"));
    AutomationMeta::setAccess(m_codeOut, AutomationMeta::Access::Sensitive);
    AutomationMeta::setAccess(m_copyCode, AutomationMeta::Access::Sensitive);
    connect(m_copyCode, &QPushButton::clicked, this, &P2pCreateInviteBox::onCopyCode);
    codeLayout->addWidget(m_codeOut, 1, 0);
    codeLayout->addWidget(m_copyCode, 1, 1);
    m_codeRow->setVisible(false);
    layout->addWidget(m_codeRow);
    // 合言葉の付かない招待（協力ノードが合言葉に対応していない、など）は、理由と、招待文字列を渡すことを知らせる
    m_noCode = DialogUtils::wrappedLabel(QString(), this);
    m_noCode->setObjectName(QStringLiteral("p2pInviteNoCode"));
    m_noCode->setVisible(false);
    layout->addWidget(m_noCode);

    layout->addWidget(DialogUtils::wrappedLabel(tr("招待文字列（メッセージなどで送る長い形）"), this));
    m_inviteOut = new QPlainTextEdit(this);
    m_inviteOut->setObjectName(QStringLiteral("p2pInviteOut"));
    m_inviteOut->setReadOnly(true);
    m_inviteOut->setMaximumHeight(56);
    AutomationMeta::setAccess(m_inviteOut, AutomationMeta::Access::Sensitive);
    layout->addWidget(m_inviteOut);
    auto* outRow = new QHBoxLayout;
    m_inviteOutInfo = DialogUtils::wrappedLabel(QString(), this);
    m_copyInvite = new QPushButton(tr("招待文字列をコピー"), this);
    m_copyInvite->setObjectName(QStringLiteral("p2pCopyInvite"));
    AutomationMeta::setAccess(m_copyInvite, AutomationMeta::Access::Sensitive);
    connect(m_copyInvite, &QPushButton::clicked, this, &P2pCreateInviteBox::onCopyInvite);
    outRow->addWidget(m_inviteOutInfo, 1);
    outRow->addWidget(m_copyInvite, 0, Qt::AlignTop);
    layout->addLayout(outRow);
    m_inviteNotes = DialogUtils::wrappedLabel(QString(), this);
    m_inviteNotes->setObjectName(QStringLiteral("p2pInviteNotes"));
    layout->addWidget(m_inviteNotes);
    layout->addStretch();

    // ロビーは表示のために読むだけ（操作は意図のシグナルで知らせる）
    if (m_lobby) connect(m_lobby, &P2pLobbyService::inviteCreated, this, &P2pCreateInviteBox::onInviteCreated);
}

void P2pCreateInviteBox::setCreateEnabled(bool enabled)
{
    m_createInvite->setEnabled(enabled);
}

void P2pCreateInviteBox::setInviteContentsText(const QString& text)
{
    const QStringList notes{tr("・相手だけに伝え、公開の場所には貼らないでください。"),
                            tr("・10分で使えなくなります。合言葉と招待文字列のどちらかで、1回だけ使えます。"),
                            tr("・%1").arg(text)};
    DialogUtils::setWrappedText(m_inviteNotes, notes.join(QLatin1Char('\n')));
}

void P2pCreateInviteBox::clearInvite()
{
    m_inviteOut->clear();
    m_codeOut->clear();
    m_noCode->setVisible(false);
    DialogUtils::setWrappedText(m_inviteOutInfo, QString());
}

void P2pCreateInviteBox::onInviteCreated(const QString& invite, const QString& code, quint64 expiresAt, int addressCount)
{
    m_inviteOut->setPlainText(invite);
    m_codeOut->setText(code);
    m_codeRow->setVisible(!code.isEmpty());
    // 合言葉の付かない招待: 行を隠すだけだと、なぜ合言葉が出ないのかが分からない
    const bool noCode = code.isEmpty() && !invite.isEmpty();
    if (noCode) {
        // 協力ノードを使う招待（「インターネット」・中継だけ）は、合言葉に対応した協力ノードがあるときだけ合言葉が付く
        const bool viaNode = m_lobby && (!m_lobby->isLocalProfile() || m_lobby->relayOnly());
        const QString reason = viaNode && m_lobby->meetNodes() == 0
            ? tr("この招待には合言葉が付きません（登録した協力ノードが、合言葉に対応していません）。"
                 "下の招待文字列を、メッセージなどで相手に渡してください。")
            : tr("この招待には合言葉が付きません。下の招待文字列を、メッセージなどで相手に渡してください。");
        DialogUtils::setWrappedText(m_noCode, reason);
    }
    m_noCode->setVisible(noCode);
    m_inviteExpiresAt = expiresAt;
    // 接続先の入っていない招待文字列では、相手はつなげない
    const QString info = addressCount > 0
        ? tr("期限: %1（到達候補 %2 件）").arg(P2pWindowText::dateTimeText(expiresAt)).arg(addressCount)
        : tr("この招待文字列には接続先が入っていないので、相手は接続できません。"
             "ウィンドウの上の「招待の経路」を確かめてください。");
    DialogUtils::setWrappedText(m_inviteOutInfo, info);
    emit contentResized();
}

void P2pCreateInviteBox::onCopyInvite()
{
    m_clipboard.copy(m_inviteOut->toPlainText(), m_inviteExpiresAt);
}

void P2pCreateInviteBox::onCopyCode()
{
    m_clipboard.copy(m_codeOut->text(), m_inviteExpiresAt);
}
