#ifndef SCALEDBOARDPREVIEWWIDGET_H
#define SCALEDBOARDPREVIEWWIDGET_H

/// @file scaledboardpreviewwidget.h
/// @brief 領域サイズに合わせて盤面全体を自動縮小表示するプレビュー部品

#include "boardstaticlayer.h"
#include "shogiposition.h"
#include "shogitypes.h"
#include "usimove.h"

#include <QColor>
#include <QImage>
#include <QWidget>

#include <optional>

/**
 * @brief 定跡ツリー等の狭い領域に盤面全体（9×9・駒台・最終手ハイライト）を収める自動フィット盤面
 *
 * ステートレスな BoardRenderer でオフスクリーン QImage を直接生成して縮小描画する（隠し ShogiView 不要）。
 */
class ScaledBoardPreviewWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ScaledBoardPreviewWidget(QWidget *parent = nullptr);
    ~ScaledBoardPreviewWidget() override;

    void setPosition(const QString &sfen, const std::optional<UsiMove> &lastMove = std::nullopt,
                     Turn mover = Turn::Black);
    void clearPosition();

    void setFlipped(bool flipped);
    bool isFlipped() const { return m_flipped; }

    QSize sizeHint() const override;

public slots:
    void toggleFlip();

signals:
    void flipToggled(bool flipped);
    void doubleClicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private slots:
    void onAppearanceChanged();

private:
    void renderImage();

    Position m_position;
    std::optional<UsiMove> m_lastMove;
    Turn m_lastMover = Turn::Black;
    bool m_flipped = false;
    bool m_hasPosition = false;
    bool m_dirty = false;
    BoardStaticLayer m_staticLayer;
    QImage m_image;
    QColor m_backgroundColor;
};

#endif // SCALEDBOARDPREVIEWWIDGET_H
