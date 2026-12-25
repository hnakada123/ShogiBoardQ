#ifndef MENUFAVORITEDRAG_H
#define MENUFAVORITEDRAG_H

/// @file menufavoritedrag.h
/// @brief メニューウィンドウのお気に入りをドラッグで並べ替えるときの、ドラッグの開始と中身

#include <QObject>
#include <QPoint>
#include <QString>

class QMimeData;
class QPushButton;
class QWidget;

/**
 * @brief お気に入りのドラッグ
 *
 * ボタンが受け取るマウス操作からドラッグの開始を見分け、dragRequested で知らせる。ドラッグで運ぶ中身（アクションの名前）の
 * 書き込みと読み取りもここだけで行う。
 */
class MenuFavoriteDrag : public QObject
{
    Q_OBJECT
public:
    /// button のマウス操作を見る（card は持ち主）
    MenuFavoriteDrag(QPushButton* button, QWidget* card);

    /// ドラッグで並べ替えられる間（お気に入りの編集中のお気に入りタブ）か
    void setEnabled(bool enabled) { m_enabled = enabled; }
    bool isEnabled() const { return m_enabled; }

    /// ボタンのまわりの余白を押した・押したまま動かした
    void press(const QPoint& pos);
    void move(const QPoint& pos);

    /// card の画像でドラッグを始め、終わるまで待つ
    static void exec(QWidget* card, const QString& actionName);
    /// お気に入りのドラッグか
    static bool canDecode(const QMimeData* mimeData);
    /// ドラッグしているアクションの名前
    static QString actionName(const QMimeData* mimeData);

signals:
    void dragRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    bool isFarFromStart(const QPoint& pos) const;

    QPushButton* m_button = nullptr;
    QPoint m_startPosition;
    bool m_enabled = false;
    bool m_pending = false;   ///< ボタンを押していて、まだドラッグを始めていない
};

#endif // MENUFAVORITEDRAG_H
