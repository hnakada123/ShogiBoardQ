#ifndef MENUBUTTONFACE_H
#define MENUBUTTONFACE_H

/// @file menubuttonface.h
/// @brief メニューウィンドウのボタンの見た目（アイコン・文字・チェックの印と、その大きさ）

#include <QFont>
#include <QIcon>
#include <QSize>
#include <QString>

class QAction;
class QLabel;
class QPushButton;

/**
 * @brief ボタンの見た目
 *
 * 渡されたボタンの中にアイコン・文字・チェックの印を置き、QAction の状態を映す。文字を全文収める大きさもここで決める。
 * 同じ内容なら、アイコンの描き直しと文字の計測を省く。クリックやドラッグは扱わない。
 */
class MenuButtonFace
{
public:
    /// button の中に部品を作る（部品の持ち主は button）
    explicit MenuButtonFace(QPushButton* button);

    /// 大きさの基準を替える（反映は showAction()・updateGeometry()）。文字は base の書体で描く
    void setSizes(int buttonSize, int fontSize, int iconSize, const QFont& base);
    /// 文字・ツールチップ・チェック・アイコンを action に合わせる
    void showAction(const QAction& action);

    /// 同じタブで揃える高さ（0 なら揃えない）を替える。替わったら true
    bool setRowHeight(int height);
    /// 文字と大きさの基準から部品の大きさを決め直す。前と同じ条件なら何もせず false
    bool updateGeometry();

    /// ボタンのまわりの余白を含めた、カード全体の大きさ
    QSize cardSize() const { return m_cardSize; }
    /// 文字を全文収めるのに必要な高さ（行の高さを揃える前の値）
    int naturalHeight() const { return m_naturalHeight; }

private:
    /// 部品の大きさを決める条件
    struct Metrics {
        int buttonSize = 104;   ///< ボタンの幅の基準
        int fontSize = -1;      ///< 文字の大きさ（ピクセル。-1 はまだ決めていない）
        int iconSize = 24;
        int rowHeight = 0;
        QString text;

        bool operator==(const Metrics& other) const
        {
            return buttonSize == other.buttonSize && fontSize == other.fontSize && iconSize == other.iconSize
                && rowHeight == other.rowHeight && text == other.text;
        }
    };
    /// 描いたアイコン
    struct RenderedIcon {
        qint64 cacheKey = 0;
        int size = -1;   ///< -1 はまだ描いていない
        QIcon::Mode mode = QIcon::Normal;
    };

    void showIcon(const QIcon& icon, QIcon::Mode mode);

    QPushButton* m_button = nullptr;   ///< 非所有
    QLabel* m_iconLabel = nullptr;
    QLabel* m_textLabel = nullptr;
    QLabel* m_checkedLabel = nullptr;
    Metrics m_metrics;
    Metrics m_appliedMetrics;          ///< 今の大きさを決めたときの条件
    RenderedIcon m_renderedIcon;
    QSize m_cardSize{104, 96};
    int m_naturalHeight = 96;
};

#endif // MENUBUTTONFACE_H
