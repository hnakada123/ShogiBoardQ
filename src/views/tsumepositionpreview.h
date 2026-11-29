#ifndef TSUMEPOSITIONPREVIEW_H
#define TSUMEPOSITIONPREVIEW_H

/// @file tsumepositionpreview.h
/// @brief 詰将棋問題一覧の初期局面の小さな表示

#include "boardgeometry.h"
#include "boardstaticlayer.h"
#include "shogiposition.h"

#include <QWidget>

/**
 * @brief 一覧専用の軽量な初期局面表示（操作用の盤や対局コントローラは作らない）
 *
 * 局面は core の Position、配置は盤と同じ BoardGeometry、盤・駒台の木肌は BoardStaticLayer で描く。
 * sharedCache を渡すと全カード間で静的レイヤー Pixmap を共有し、個別の BoardAppearance 接続も省略できる。
 * 文字サイズ変更（A+/A-）時は見出し高さとジオメトリを自動追従させ、見切れを防ぐ。
 */
class TsumePositionPreview : public QWidget
{
    Q_OBJECT
public:
    explicit TsumePositionPreview(const QString& sfen, QWidget* parent = nullptr,
                                  BoardStaticLayer::SharedCache* sharedCache = nullptr);

    void setSfen(const QString& sfen);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent*) override;
    void changeEvent(QEvent* event) override;

private:
    static constexpr int kMinHeaderHeight = 22;
    static constexpr int kSquareSize = 24;
    /// 駒台の幅（駒1つと枚数の分）と段の数（持ち駒は多くて7種）
    static constexpr double kStandColumns = 1.8;
    static constexpr int kStandRows = 7;

    int headerHeight() const;
    void rebuildGeometry();
    void appearanceChanged();
    /// side の持ち駒を駒台に1列に並べ、枚数を駒の横に書く
    void drawHand(QPainter& painter, Turn side, const BoardColors& colors, const BoardVisuals& visuals);

    Position m_position;
    BoardGeometry m_geometry;
    BoardStaticLayer m_staticLayer;
    BoardStaticLayer::SharedCache* m_sharedCache = nullptr;
};

#endif
