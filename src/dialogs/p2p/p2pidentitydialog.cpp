/// @file p2pidentitydialog.cpp
/// @brief P2P対局のプレイヤー鍵を作る・読み込むダイアログの実装

#include "p2pidentitydialog.h"

#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

#include <algorithm>
#include <sodium.h>

#include "dialogfontscale.h"
#include "dialogutils.h"
#include "networksettings.h"

QList<P2pIdentityDialog::KnownLimit> P2pIdentityDialog::knownLimits()
{
    return {
        {tr("表示名"), tr("表示名は自己申告です。相手を確かめる根拠はプレイヤーIDと確認コードです。")},
        {tr("結果の確定"),
         tr("負けた側のアプリが結果を確定しなければ（途中でアプリを終了するなど）、双方で確定した記録は残りません。")},
        {tr("消費時間"), tr("消費時間は自己申告で、少しの水増しと、切断を使った時間稼ぎは見分けられません。")},
        {tr("だれが指すか"),
         tr("だれが指すか（人間かエンジンか）は自己申告です。「人間」と申告してエンジンの手を指した対局や、"
            "示し合わせた対局は見分けられません。")},
        {tr("プレイヤーIDとIPアドレス"),
         tr("対局相手には、あなたのプレイヤーIDが伝わります。直接つなぐと、相手は通信を調べてあなたのIPアドレスを"
            "知ることができます（「接続」タブの「協力ノードの中継だけを使う」で避けられます）。")},
        {tr("プレイヤー鍵"), tr("同じ利用者の権限で動く悪意のあるプログラムからは、プレイヤー鍵を守れません。")},
    };
}

QString P2pIdentityDialog::knownLimitsText()
{
    QStringList lines{tr("P2P対局では、次のことは防げません。")};
    const QList<KnownLimit> limits = knownLimits();
    for (const KnownLimit& limit : limits) lines << tr("・%1").arg(limit.text);
    return lines.join(QLatin1Char('\n'));
}

P2pIdentityDialog::P2pIdentityDialog(Mode mode, P2pIdentityStore* store, QWidget* parent)
    : AppDialog(parent)
    , m_mode(mode)
    , m_store(store)
{
    setObjectName(QStringLiteral("p2pIdentityDialog"));
    setWindowTitle(mode == Mode::Create ? tr("P2P対局の準備") : tr("プレイヤー鍵の読み込み"));
    auto* layout = new QVBoxLayout(this);

    if (mode == Mode::Create) {
        layout->addWidget(DialogUtils::wrappedLabel(
            tr("P2P対局では、対局の開始と結果を、このアプリが作るプレイヤー鍵で自動的に確定します（操作は要りません）。"
               "公開鍵があなたのプレイヤーIDになります。"
               "実名や外部サービスのアカウントは使いません。鍵の保管の方法を選んでください。"),
            this));
        m_methods = new QButtonGroup(this);
        m_keychain = new QRadioButton(tr("OSの鍵の保管庫（推奨）"), this);
        m_keychain->setObjectName(QStringLiteral("p2pIdentityKeychain"));
        m_passphraseFile = new QRadioButton(tr("パスフレーズで暗号化したファイル"), this);
        m_passphraseFile->setObjectName(QStringLiteral("p2pIdentityPassphraseFile"));
        m_plainFile = new QRadioButton(tr("暗号化しないファイル（ファイルを読める人は鍵を使えます）"), this);
        m_plainFile->setObjectName(QStringLiteral("p2pIdentityPlainFile"));
        m_methods->addButton(m_keychain, static_cast<int>(P2pIdentityStore::Method::Keychain));
        m_methods->addButton(m_passphraseFile, static_cast<int>(P2pIdentityStore::Method::Passphrase));
        m_methods->addButton(m_plainFile, static_cast<int>(P2pIdentityStore::Method::Plain));
        m_keychain->setEnabled(P2pIdentityStore::keychainSupported());
        (P2pIdentityStore::keychainSupported() ? m_keychain : m_passphraseFile)->setChecked(true);
        layout->addWidget(m_keychain);
        layout->addWidget(m_passphraseFile);
        layout->addWidget(m_plainFile);
        connect(m_methods, &QButtonGroup::idToggled, this, &P2pIdentityDialog::updateState);
    } else {
        layout->addWidget(DialogUtils::wrappedLabel(tr("プレイヤー鍵はパスフレーズで暗号化されています。パスフレーズを入力してください。"), this));
    }

    auto* form = new QFormLayout;
    m_passphrase = new QLineEdit(this);
    m_passphrase->setObjectName(QStringLiteral("p2pPassphrase"));
    m_passphrase->setEchoMode(QLineEdit::Password);
    form->addRow(tr("パスフレーズ"), m_passphrase);
    if (mode == Mode::Create) {
        m_confirm = new QLineEdit(this);
        m_confirm->setObjectName(QStringLiteral("p2pPassphraseConfirm"));
        m_confirm->setEchoMode(QLineEdit::Password);
        form->addRow(tr("パスフレーズ（確認）"), m_confirm);
        connect(m_confirm, &QLineEdit::textChanged, this, &P2pIdentityDialog::updateState);
    }
    connect(m_passphrase, &QLineEdit::textChanged, this, &P2pIdentityDialog::updateState);
    layout->addLayout(form);

    if (mode == Mode::Create) layout->addWidget(DialogUtils::wrappedLabel(knownLimitsText(), this));

    m_status = DialogUtils::wrappedLabel(QString(), this);
    layout->addWidget(m_status);
    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(mode == Mode::Create ? tr("プレイヤー鍵を作る") : tr("読み込む"));
    m_buttons->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("p2pIdentityOk"));
    connect(m_buttons, &QDialogButtonBox::accepted, this, &P2pIdentityDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &P2pIdentityDialog::reject);
    layout->addWidget(m_buttons);

    connect(m_store, &P2pIdentityStore::finished, this, &P2pIdentityDialog::onStoreFinished);
    setupFontScale(NetworkSettings::p2pIdentityDialogFontSize, {NetworkSettings::p2pIdentityDialogSize});
    updateState();
}

P2pIdentityDialog::~P2pIdentityDialog()
{
    wipeText(m_passphrase);
    if (m_confirm) wipeText(m_confirm);
}

void P2pIdentityDialog::done(int r)
{
    wipeText(m_passphrase);
    if (m_confirm) wipeText(m_confirm);
    AppDialog::done(r);
}

void P2pIdentityDialog::updateState()
{
    const bool needsPassphrase = m_mode == Mode::Unlock || (m_passphraseFile && m_passphraseFile->isChecked());
    m_passphrase->setEnabled(needsPassphrase && !m_working);
    if (m_confirm) m_confirm->setEnabled(needsPassphrase && !m_working);
    bool ok = !m_working;
    if (needsPassphrase) ok = ok && !m_passphrase->text().isEmpty();
    if (m_mode == Mode::Create && needsPassphrase) ok = ok && m_passphrase->text() == m_confirm->text();
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(ok);
    if (m_plainFile && m_plainFile->isChecked() && !m_working) {
        setStatusText(tr("暗号化しないファイルは、自分だけが使うPC向けです。このファイルを読める人や写しを持ち出した人は、"
                         "あなたのプレイヤーIDを名乗って対局できます。"
                         "知られたかもしれないときは、「設定」タブで鍵を作り直せます。"));
    } else if (!m_working) {
        setStatusText(QString());
    }
}

void P2pIdentityDialog::setStatusText(const QString& text)
{
    // パスフレーズの入力のたびにも呼ばれるので、文が同じなら合わせ直さない
    if (m_status->text() == text) return;
    DialogUtils::setWrappedText(m_status, text);
    // 表示の前は何もしない（表示したときに DialogFontScale が合わせる）
    DialogUtils::fitWrappedLabels(this);
}

void P2pIdentityDialog::accept()
{
    if (m_working) return;
    m_working = true;
    setStatusText(m_mode == Mode::Create ? tr("鍵を作っています…") : tr("鍵を読み込んでいます…"));
    updateState();
    if (m_mode == Mode::Create) {
        const auto method = static_cast<P2pIdentityStore::Method>(m_methods->checkedId());
        m_store->create(method, method == P2pIdentityStore::Method::Passphrase ? m_passphrase->text() : QString());
    } else {
        m_store->unlock(m_passphrase->text());
    }
}

void P2pIdentityDialog::wipeText(QLineEdit* edit)
{
    if (!edit) return;
    const QString text = edit->text();
    if (!text.isEmpty()) {
        auto* chars = const_cast<QChar*>(text.constData());
        sodium_memzero(chars, static_cast<size_t>(text.size()) * sizeof(QChar));
    }
    edit->clear();
}

void P2pIdentityDialog::onStoreFinished(P2pIdentityStore::Failure failure)
{
    if (!m_working) return;
    m_working = false;
    // 鍵の導出が終わってから、入力欄のパスフレーズを、共有している領域ごとその場で消してから空にする
    // （text() の写しを切り離して消すと、入力欄と鍵の処理に渡した文字列が残る。監査 2026-11-13 I-g）
    wipeText(m_passphrase);
    if (m_confirm) wipeText(m_confirm);
    if (failure == P2pIdentityStore::Failure::None) {
        QDialog::accept();
        return;
    }
    updateState();
    setStatusText(failureText(failure));
}

QString P2pIdentityDialog::failureText(P2pIdentityStore::Failure failure) const
{
    switch (failure) {
    case P2pIdentityStore::Failure::KeychainUnavailable:
        return tr("OSの鍵の保管庫を使えませんでした。パスフレーズで暗号化したファイルを選んでください。");
    case P2pIdentityStore::Failure::WrongPassphrase:
        return tr("パスフレーズが違うか、鍵のファイルが書き換えられています。");
    case P2pIdentityStore::Failure::CorruptFile:
        return tr("鍵のファイルを読めません。プレイヤー鍵を作り直してください。");
    case P2pIdentityStore::Failure::Storage:
        return tr("鍵のファイルを保存できませんでした。");
    case P2pIdentityStore::Failure::Crypto:
        return tr("暗号の処理に失敗しました。");
    case P2pIdentityStore::Failure::Busy:
    case P2pIdentityStore::Failure::None:
        break;
    }
    return QString();
}
