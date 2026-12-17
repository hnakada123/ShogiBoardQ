#ifndef ELIDELABEL_H
#define ELIDELABEL_H

/// @file elidelabel.h
/// @brief テキスト省略表示ラベルクラスの定義


#include <QLabel>
#include <QStringList>

/**
 * @brief 幅に収まらないテキストをエリプシス（…）で省略して描く QLabel 派生クラス
 *
 * 全文は setFullText で渡し、ツールチップとプロパティ "fullText" にも入れる。
 * wordWrap が有効なら2行に分け、収まらない最後の行だけを省略する。
 */
class ElideLabel : public QLabel
{
    Q_OBJECT
public:
    explicit ElideLabel(QWidget* parent = nullptr);

    /// 表示の元になる全文を設定する（同じ文字列なら何もしない）
    void setFullText(const QString& text);
    /// QLabel::setText を直接呼ばれても setFullText 経由（PlainText・長さ制限・plainToolTip）にする
    void setText(const QString& text) { setFullText(text); }
    QString fullText() const;

    /// 省略する位置（左・中・右）
    void setElideMode(Qt::TextElideMode mode);

protected:
    void paintEvent(QPaintEvent*) override;

private:
    /// wordWrap 有効時は2行に分け、最終行を省略してキャッシュする
    void ensureDisplayCache(int width, const QFontMetrics& fm) const;
    QStringList displayLines(int width) const;

    QString m_fullText;
    QString m_shownText;   ///< 表示に使う先頭（外から来た長い文字で描画を止めない）
    Qt::TextElideMode m_mode = Qt::ElideMiddle;
    mutable bool m_layoutCacheValid = false;
    mutable int m_cachedWidth = -1;
    mutable bool m_cachedWordWrap = false;
    mutable QFont m_cachedFont;
    mutable QString m_cachedFirstLine;
    mutable QString m_cachedLastLine;
    mutable bool m_cachedTwoLines = false;
};

#endif // ELIDELABEL_H
