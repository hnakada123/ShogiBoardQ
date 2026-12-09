#ifndef APPNOTICE_H
#define APPNOTICE_H

/// @file appnotice.h
/// @brief アプリ全体で共有する通知ダイアログ表示・自動化キャプチャ基盤

#include <QFont>
#include <QMessageBox>
#include <QPointer>
#include <QString>
#include <QStringList>

class QWidget;

/**
 * @brief widgets / dialogs / ui / app の全層で共有する PlainText 通知と ScopedCapture 基盤
 *
 * すべての情報・警告・エラー通知はこの基盤を経由することで、
 * (1) 常に Qt::PlainText で安全に表示する（HTML 解釈・外部リンク起動の防止）
 * (2) 自動化 API やヘッドレステストの ScopedCapture 有効中はダイアログを出さずに記録する
 * の 2 点をアプリ全域で保証する。
 */
class AppNotice
{
public:
    enum class Kind { Information, Warning, Critical };

    enum class Wait {
        UntilClosed,
        No,
    };

    /// 生存期間中の全通知をダイアログで出さずに記録する（入れ子可能・メインスレッド専用）
    class ScopedCapture
    {
    public:
        ScopedCapture();
        ~ScopedCapture();
        ScopedCapture(const ScopedCapture&) = delete;
        ScopedCapture& operator=(const ScopedCapture&) = delete;

        const QStringList& errors() const { return m_errors; }
        const QStringList& notices() const { return m_notices; }

    private:
        friend class AppNotice;
        QStringList m_errors;
        QStringList m_notices;
        ScopedCapture* m_previous = nullptr;
    };

    /// 通知を出す。ScopedCapture 有効中は記録のみ行い nullptr を返す。
    /// Wait::No の場合は表示済み・WA_DeleteOnClose 付きのモードレス箱を返す。
    static QMessageBox* show(QWidget* parent, Kind kind, const QString& title, const QString& message,
                             Wait wait = Wait::UntilClosed);

    /// 長い説明文を折り返しにくい幅へ広げてモーダル情報通知を出す（ScopedCapture 中は記録のみ）
    static void showWide(QWidget* parent, const QString& title, const QString& message,
                         const QFont& measureFont = QFont());

    /// 前の通知箱（previous）を閉じて新しい通知を出し、Wait::No なら previous を更新する
    static void replace(QPointer<QMessageBox>& previous, QWidget* parent, Kind kind, const QString& title,
                        const QString& message, Wait wait);

    /// 呼び出し側が show() やモダリティ調整を行ってから出すためのモードレス通知箱を作る。
    /// ScopedCapture 有効中は記録のみ行い nullptr を返す。
    static QMessageBox* createModeless(QWidget* parent, QMessageBox::Icon icon, const QString& title,
                                       const QString& message);

private:
    static bool captureIfActive(Kind kind, const QString& message);
    static Kind kindFromIcon(QMessageBox::Icon icon);
    static QMessageBox::Icon iconFromKind(Kind kind);
};

#endif // APPNOTICE_H
