#ifndef BOARDAPPEARANCEPREVIEW_H
#define BOARDAPPEARANCEPREVIEW_H

#include "boardstaticlayer.h"
#include "shogiposition.h"

#include <QColor>
#include <QIcon>
#include <QImage>
#include <QWidget>

#include <functional>

/// 実際の対局画面と同じステートレス描画器（BoardRenderer）を使う、操作できない独立した見本盤。
class BoardAppearancePreview : public QWidget
{
    Q_OBJECT
public:
    explicit BoardAppearancePreview(QWidget* parent = nullptr);
    QSize sizeHint() const override;
    const QImage& image() const { return m_image; }
    const Position& position() const { return m_position; }
    bool isFlipped() const { return m_flipped; }
    /// 未保存のカスタム駒などをプレビューするための駒アイコン供給関数を設定する（空で通常表示に戻る）
    void setPieceIconProvider(std::function<QIcon(Piece, bool)> provider);

public slots:
    void setPosition(int index);
    void setFlipped(bool flipped);
    void refresh();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    Position m_position;
    bool m_flipped = false;
    std::function<QIcon(Piece, bool)> m_pieceIconProvider;
    BoardStaticLayer m_staticLayer;
    QImage m_image;
    QColor m_backgroundColor;
};

#endif
