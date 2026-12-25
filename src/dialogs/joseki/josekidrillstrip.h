#ifndef JOSEKIDRILLSTRIP_H
#define JOSEKIDRILLSTRIP_H

/// @file josekidrillstrip.h
/// @brief 定跡学習のドリルで、自分の手ごとの正誤と残りを並べて示す帯

#include "josekistudysession.h"

#include <QList>
#include <QWidget>

/**
 * @brief 自分の手を1手1枚の札で並べる帯（幅が足りなければ折り返す）
 *
 * 一度で正解した手は「✓」、間違えたかヒントを使った手は「×」、これから指す手は番号で示し、今指す手を枠で囲む。
 */
class JosekiDrillStrip : public QWidget
{
    Q_OBJECT

public:
    explicit JosekiDrillStrip(QWidget* parent = nullptr);

    void setSteps(const QList<JosekiStudySession::DrillStep>& steps);

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    int chipSide() const;
    int chipsPerRow(int width) const;

    QList<JosekiStudySession::DrillStep> m_steps;
};

#endif // JOSEKIDRILLSTRIP_H
