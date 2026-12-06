#ifndef NOTIFICATIONPRESENTER_H
#define NOTIFICATIONPRESENTER_H

/// @file notificationpresenter.h
/// @brief エラー・情報の知らせをダイアログで出す NotificationPresenter の定義

#include "errorbus.h"
#include <QMessageBox>
#include <QObject>
#include <QPointer>
#include <QStringList>

/**
 * @brief エラー・情報の知らせをダイアログで出す（ui・app の知らせの表示の唯一の持ち主）
 *
 * ErrorBus・KifuLoader・CSA 通信対局・終局・検討の終了などの知らせを受け取り、
 * メッセージボックスで出す。ui・app の部品が自分の操作の結果を知らせるときも、QMessageBox を直接出さずに
 * static な information・warning・critical を使う。どれも文を HTML として読まず、
 * 自動化 API の呼び出し中は ScopedCapture で記録だけする。
 * （dialogs・widgets はこの層より下にあるので、ダイアログの中の確認や知らせは自分で出す）
 */
class NotificationPresenter : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;
    };

    /**
     * @brief 生存期間中の通知をダイアログで出さずに記録する（自動化 API 用）
     *
     * 自動化 API の呼び出し中にモーダルダイアログを開くと、応答が返らず、
     * 入れ子のイベントループで次の要求が処理されてしまう。
     * 呼び出し側は記録した内容をエラー応答として返す。入れ子にできる。
     */
    class ScopedCapture
    {
    public:
        ScopedCapture();
        ~ScopedCapture();
        ScopedCapture(const ScopedCapture&) = delete;
        ScopedCapture& operator=(const ScopedCapture&) = delete;

        /// エラー・重大エラーの内容
        const QStringList& errors() const { return m_errors; }
        /// 情報・警告の内容
        const QStringList& notices() const { return m_notices; }

    private:
        friend class NotificationPresenter;
        QStringList m_errors;
        QStringList m_notices;
        ScopedCapture* m_previous = nullptr;
    };

    /// 知らせを閉じるまで待つか
    enum class Wait {
        UntilClosed,  ///< 閉じるまで待つ（モーダル）
        No,           ///< 出したらすぐ戻る（続けて対局するときの結果の表示は、次の対局の開始を止めない）
    };

    explicit NotificationPresenter(const Deps& deps, QObject* parent = nullptr);

    /// 題名付きの情報を parent の上に出す（自動化 API の呼び出し中は記録だけ）。Wait::No なら、出した
    /// 非モーダルのメッセージボックス（閉じると消える）を返す（次の知らせで閉じるため。それ以外は nullptr）
    static QMessageBox* information(QWidget* parent, const QString& title, const QString& message,
                                    Wait wait = Wait::UntilClosed);
    /// 長い説明文（棋譜表記の案内など）を折り返しにくい幅に広げて情報ダイアログで出す（自動化 API 中は記録だけ）
    static void informationWide(QWidget* parent, const QString& title, const QString& message,
                                const QFont& measureFont = QFont());
    /// 前の知らせ（previous。閉じられていてもよい）を閉じて情報を出し、Wait::No なら previous に覚える。席を外して
    /// 対局を続けても、局の結果の知らせが積み重ならないようにする（連続対局・通信対局の続きの対局で共通）
    static void replaceInformation(QPointer<QMessageBox>& previous, QWidget* parent, const QString& title,
                                   const QString& message, Wait wait);
    /// 題名付きの警告を出す（記録するときは情報と同じく notices）。Wait::No なら information と同じく出した非モーダルの
    /// 箱を返す（外から届く知らせの処理の中で出すときは、入れ子のイベントループに入らないよう Wait::No にする）
    static QMessageBox* warning(QWidget* parent, const QString& title, const QString& message,
                                Wait wait = Wait::UntilClosed);
    /// 題名付きのエラーを出す（記録するときは errors）。Wait::No なら information と同じく出した非モーダルの箱を返す
    static QMessageBox* critical(QWidget* parent, const QString& title, const QString& message,
                                 Wait wait = Wait::UntilClosed);
    /// 前のエラー（previous）を閉じて新しいエラーを出し、Wait::No なら previous に覚える。外から続けて届くエラー
    /// （通信対局のサーバーの行）で、ダイアログが積み重ならず、入れ子のイベントループにも入らないようにする
    static void replaceCritical(QPointer<QMessageBox>& previous, QWidget* parent, const QString& title,
                                const QString& message, Wait wait);

public slots:
    void displayErrorMessage(const QString& message);
    void displayWarningMessage(const QString& message);
    void displayMessage(ErrorBus::ErrorLevel level, const QString& message);
    /// 題名付きの知らせ（終局・検討の終了・詰み探索の結果）
    void showInformation(const QString& title, const QString& message);

private:
    enum class Kind { Information, Warning, Critical };
    /// 知らせを出す（自動化 API の呼び出し中は記録だけ）。文は HTML として読まない
    static QMessageBox* show(QWidget* parent, Kind kind, const QString& title, const QString& message, Wait wait);

    Deps m_deps;
};

#endif // NOTIFICATIONPRESENTER_H
