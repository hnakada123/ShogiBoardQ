#ifndef JOSEKITREEBREADCRUMBBAR_H
#define JOSEKITREEBREADCRUMBBAR_H

/// @file josekitreebreadcrumbbar.h
/// @brief 定跡ツリーの起点までの手順（棋譜の手順・定跡ツリーの中でたどった手順）のパンくず

#include <QList>
#include <QString>
#include <QWidget>

class QHBoxLayout;

/// 起点までの手順を、押せる手として並べる。長い手順は、最初の手と最後の数手だけを出す
class JosekiTreeBreadcrumbBar : public QWidget
{
    Q_OBJECT

public:
    /// 1項目（手数と表示文字）
    struct Item {
        int ply = 0;
        QString label;
    };

    explicit JosekiTreeBreadcrumbBar(QWidget *parent = nullptr);

    /// 手順を入れ替える（1項目以下なら隠す）。followsKifu なら、棋譜を移れない間は押せなくする
    void setItems(const QList<JosekiTreeBreadcrumbBar::Item> &items, bool followsKifu);

    /// 棋譜を移れるか
    void setKifuNavigationEnabled(bool enabled);

signals:
    void plyRequested(int ply);

private slots:
    void onButtonClicked();

private:
    void addButton(const Item &item);
    void addSeparator(const QString &text);
    bool isClickable() const { return !m_followsKifu || m_kifuNavigationEnabled; }

    QHBoxLayout *m_layout = nullptr;
    int m_buttonTextInset = 0; ///< 最後に足したボタンの、文字の左の余白
    bool m_kifuNavigationEnabled = true;
    bool m_followsKifu = true;
};

#endif // JOSEKITREEBREADCRUMBBAR_H
