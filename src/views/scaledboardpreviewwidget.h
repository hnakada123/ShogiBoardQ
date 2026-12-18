#ifndef SCALEDBOARDPREVIEWWIDGET_H
#define SCALEDBOARDPREVIEWWIDGET_H

/// @file scaledboardpreviewwidget.h
/// @brief 領域サイズに合わせて盤面全体を自動縮小表示するプレビュー部品

#include "boardstaticlayer.h"
#include "shogiposition.h"
#include "shogitypes.h"
#include "usimove.h"

#include <QColor>
#include <QIcon>
#include <QImage>
#include <QString>
#include <QWidget>

#include <functional>
#include <optional>

/**
 * @brief 定跡ツリー・外観見本等で領域サイズに盤面全体（9×9・駒台・最終手ハイライト等）を収める自動フィット盤面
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
    void setPosition(const Position &position, const std::optional<UsiMove> &lastMove = std::nullopt,
                     Turn mover = Turn::Black);
    void clearPosition();

    const Position &position() const { return m_position; }
    const QImage &image() const;

    void setRenderSquareSize(int squareSize);
    void setOuterMargin(int margin);
    void setShowClocks(bool show, const QString &blackClock = QString(), const QString &whiteClock = QString());
    /// 未保存のカスタム駒などをプレビューするための駒アイコン供給関数を設定する（空で通常表示に戻る）
    void setPieceIconProvider(std::function<QIcon(Piece, bool)> provider);

    bool isFlipped() const { return m_flipped; }

    QSize sizeHint() const override;

public slots:
    void setFlipped(bool flipped);
    void toggleFlip();
    void refresh();

signals:
    void flipToggled(bool flipped);
    void doubleClicked();

protected:
    void changeEvent(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;

private:
    void ensureRendered() const;
    void renderImage() const;

    Position m_position;
    std::optional<UsiMove> m_lastMove;
    Turn m_lastMover = Turn::Black;
    int m_renderSquareSize = 56;
    int m_outerMargin = 4;
    bool m_showClocks = false;
    QString m_blackClock;
    QString m_whiteClock;
    std::function<QIcon(Piece, bool)> m_pieceIconProvider;
    bool m_flipped = false;
    bool m_hasPosition = false;
    mutable bool m_dirty = false;
    mutable BoardStaticLayer m_staticLayer;
    mutable QImage m_image;
    mutable QColor m_backgroundColor;
};

#endif // SCALEDBOARDPREVIEWWIDGET_H
