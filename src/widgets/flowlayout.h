#ifndef FLOWLAYOUT_H
#define FLOWLAYOUT_H

/// @file flowlayout.h
/// @brief フローレイアウトクラスの定義


#include <QLayout>
#include <QRect>
#include <QStyle>

// 自動折り返しレイアウト（Qtサンプルコードを参考に実装）
// ウィジェットを水平に配置し、幅が足りなくなると自動的に次の行に折り返す
class FlowLayout : public QLayout
{
    Q_OBJECT

public:
    explicit FlowLayout(QWidget *parent, int margin = -1, int hSpacing = -1, int vSpacing = -1);
    explicit FlowLayout(int margin = -1, int hSpacing = -1, int vSpacing = -1);
    ~FlowLayout() override;

    void addItem(QLayoutItem *item) override;
    int horizontalSpacing() const;
    int verticalSpacing() const;
    Qt::Orientations expandingDirections() const override;
    bool hasHeightForWidth() const override;
    int heightForWidth(int) const override;
    int count() const override;
    QLayoutItem *itemAt(int index) const override;
    QSize minimumSize() const override;
    void setGeometry(const QRect &rect) override;
    QSize sizeHint() const override;
    QLayoutItem *takeAt(int index) override;

    /// 項目を同じ幅の列に並べ、列の幅を行の幅いっぱいまで広げる（列の数は、いちばん広い項目が入るだけ）。
    /// 既定（false）は項目を推奨の幅のまま左から詰める。同じ大きさの項目の一覧（詰将棋問題一覧のカード）に使う
    void setUniformColumns(bool uniform);
    bool uniformColumns() const { return m_uniformColumns; }

    /// 1行の中で、高さの違う項目を縦の中央にそろえる（既定の false は上端にそろえる）。
    /// 文字のラベルと余白の付いた札を同じ行に並べるときに使う
    void setCenterLines(bool center);

private:
    int doLayout(const QRect &rect, bool testOnly) const;
    int doUniformLayout(const QRect &rect, bool testOnly) const;
    int smartSpacing(QStyle::PixelMetric pm) const;

    QList<QLayoutItem *> m_itemList;
    int m_hSpace;
    int m_vSpace;
    bool m_uniformColumns = false;
    bool m_centerLines = false;
};

#endif // FLOWLAYOUT_H
