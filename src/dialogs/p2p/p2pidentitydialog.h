#ifndef P2PIDENTITYDIALOG_H
#define P2PIDENTITYDIALOG_H

/// @file p2pidentitydialog.h
/// @brief P2P対局のプレイヤー鍵を作る・読み込むダイアログ（初回の準備と、パスフレーズの入力。実装仕様 5.2節・11章）

#include "appdialog.h"

#include "p2pidentitystore.h"

class QButtonGroup;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QRadioButton;

/**
 * @brief プレイヤー鍵の準備
 *
 * 作るとき（Create）は保管の方法を選んでもらい、既知の限界を説明する。暗号化しないファイルを選ぶと、
 * ファイルを読める者が鍵を使えることを示す。読み込むとき（Unlock）はパスフレーズを入れてもらう。
 * パスフレーズは鍵の読み込みにだけ使い、保存しない。鍵の導出は GUI スレッドの外で行う（P2pIdentityStore）。
 */
class P2pIdentityDialog : public AppDialog
{
    Q_OBJECT
public:
    enum class Mode { Create, Unlock };

    P2pIdentityDialog(Mode mode, P2pIdentityStore* store, QWidget* parent = nullptr);
    ~P2pIdentityDialog() override;

    /// 既知の限界の1項目（見出しと説明）
    struct KnownLimit {
        QString title;
        QString text;
    };
    /// 既知の限界の説明（実装仕様 1.2節。P2P対局のウィンドウの「設定」は、見出しを付けて並べる）
    static QList<KnownLimit> knownLimits();
    /// 既知の限界の説明を、1つの文章にしたもの（プレイヤー鍵を作るときに出す）
    static QString knownLimitsText();

public slots:
    void accept() override;
    void done(int r) override;

private slots:
    void onStoreFinished(P2pIdentityStore::Failure failure);
    void updateState();

private:
    /// 入力欄の文字を、共有している領域ごとその場で消してから空にする
    static void wipeText(QLineEdit* edit);
    QString failureText(P2pIdentityStore::Failure failure) const;
    /// 下の知らせの文を替え、文に合わせてダイアログを広げる（最小の高さの計算は折り返すラベルを1行として数えるので、
    /// 広げないと、複数行の文が上の説明に重なる）
    void setStatusText(const QString& text);

    Mode m_mode;
    P2pIdentityStore* m_store = nullptr;   ///< 非所有
    QButtonGroup* m_methods = nullptr;
    QRadioButton* m_keychain = nullptr;
    QRadioButton* m_passphraseFile = nullptr;
    QRadioButton* m_plainFile = nullptr;
    QLineEdit* m_passphrase = nullptr;
    QLineEdit* m_confirm = nullptr;
    QLabel* m_status = nullptr;
    QDialogButtonBox* m_buttons = nullptr;
    bool m_working = false;
};

#endif // P2PIDENTITYDIALOG_H
