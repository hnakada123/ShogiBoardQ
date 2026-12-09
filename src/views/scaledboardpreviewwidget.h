#ifndef SCALEDBOARDPREVIEWWIDGET_H
#define SCALEDBOARDPREVIEWWIDGET_H

/// @file scaledboardpreviewwidget.h
/// @brief 領域サイズに合わせて盤面全体を自動縮小表示するプレビュー部品

#include "shogitypes.h"
#include "usimove.h"

#include <QImage>
#include <QWidget>

#include <optional>

class ShogiBoard;
class ShogiView;

/**
 * @brief 定跡ツリー等の狭い領域に盤面全体（9×9・駒台・最終手ハイライト）を収める自動フィット盤面
 *
 * 非表示の ShogiView に高解像度で描画した結果を縦横比を保って滑らかに縮小描画するため、
 * スクロールバーや見切れを出さずに任意のドック高さ・スプリッタ幅へ追従できる。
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
    bool isFlipped() const;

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
    void prefixInternalObjectNames();

    ShogiBoard *m_board = nullptr;
    ShogiView *m_view = nullptr;
    QImage m_image;
    bool m_hasPosition = false;
    bool m_dirty = false;
};

#endif // SCALEDBOARDPREVIEWWIDGET_H
