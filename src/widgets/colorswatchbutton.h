#ifndef COLORSWATCHBUTTON_H
#define COLORSWATCHBUTTON_H

/// @file colorswatchbutton.h
/// @brief 市松背景付きの色見本アイコンと 16 進カラーコードを表示するボタン

#include <QColor>
#include <QPushButton>
#include <QSize>

/**
 * @brief 色選択用のスウォッチ付き QPushButton
 *
 * 選択中の QColor を正本として保持し、透過色対応の市松スウォッチアイコンと
 * HEX 表示（#RRGGBB / #AARRGGBB 大文字）を自動更新する。
 * パレット変更（ダーク/ライトテーマ切替）にも自動追従する。
 */
class ColorSwatchButton : public QPushButton
{
    Q_OBJECT
public:
    explicit ColorSwatchButton(QWidget* parent = nullptr);

    QColor color() const { return m_color; }
    /// 色を設定してアイコンとテキストを更新する（シグナルは発行しない）
    void setColor(const QColor& color);

    bool alphaEnabled() const { return m_alphaEnabled; }
    void setAlphaEnabled(bool enabled) { m_alphaEnabled = enabled; }

    QSize swatchSize() const { return m_swatchSize; }
    void setSwatchSize(const QSize& size);

    /// 市松背景付きの色見本アイコンを生成する
    static QIcon renderSwatch(const QColor& color, const QColor& frame, const QSize& size = QSize(36, 22));

protected:
    void changeEvent(QEvent* event) override;

private:
    void updateVisuals();

    QColor m_color;
    QSize m_swatchSize{36, 22};
    bool m_alphaEnabled = false;
};

#endif // COLORSWATCHBUTTON_H
