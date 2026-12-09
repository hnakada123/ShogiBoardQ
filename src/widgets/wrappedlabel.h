#ifndef WRAPPEDLABEL_H
#define WRAPPEDLABEL_H

/// @file wrappedlabel.h
/// @brief 幅に応じた折り返し高さを正しく通知する標準 QLabel サブクラス

#include <QFont>
#include <QLabel>
#include <QString>

/**
 * @brief 折り返しテキスト（PlainText）の幅依存高さをレイアウトへ正確に伝えるラベル
 *
 * 標準 QLabel は wordWrap=true でも minimumSizeHint() が現在幅の折り返し高さを返さないため、
 * ダイアログ・スクロール領域・タブ内でテキストが欠けやすい。本クラスは resizeEvent / changeEvent で
 * 幅やフォント変更を検知して geometry を更新し、Qt 標準の heightForWidth 経路だけで正しくレイアウトさせる。
 */
class WrappedLabel : public QLabel
{
    Q_OBJECT

public:
    explicit WrappedLabel(QWidget* parent = nullptr);
    explicit WrappedLabel(const QString& text, QWidget* parent = nullptr);

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void resizeEvent(QResizeEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void init();

    int m_lastWidth = -1;
    int m_lastHeight = -1;
    mutable QString m_cachedText;
    mutable QFont m_cachedFont;
    mutable int m_cachedWidth = -1;
    mutable int m_cachedHeight = -1;
};

#endif // WRAPPEDLABEL_H
