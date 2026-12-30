#ifndef CONCEALCOVER_H
#define CONCEALCOVER_H

/// @file concealcover.h
/// @brief パネルの中身を一時的に隠す覆い

#include <QFrame>
#include <QString>

/**
 * @brief パネル（親）の全面を覆い、隠している理由の文だけを出す
 *
 * 中身はそのまま更新され続け、覆いを外すとその時点の内容が見える。親の大きさに合わせて広がり、
 * 覆っている間のマウスの操作は覆いが受ける。
 */
class ConcealCover : public QFrame
{
    Q_OBJECT

public:
    /// target（親）を覆う。作った時点では隠していない
    ConcealCover(const QString& text, QWidget* target);

    void setConcealed(bool concealed);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QWidget* m_target = nullptr;
};

#endif // CONCEALCOVER_H
