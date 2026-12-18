#ifndef BOARDAPPEARANCEPREVIEW_H
#define BOARDAPPEARANCEPREVIEW_H

/// @file boardappearancepreview.h
/// @brief 外観設定・駒制作ダイアログ向けの見本盤プレビュー（ScaledBoardPreviewWidget の特化）

#include "scaledboardpreviewwidget.h"

/// 実際の対局画面と同じステートレス描画器（BoardRenderer）を使う、操作できない独立した見本盤。
class BoardAppearancePreview : public ScaledBoardPreviewWidget
{
    Q_OBJECT
public:
    explicit BoardAppearancePreview(QWidget* parent = nullptr);
    QSize sizeHint() const override;

public slots:
    void setPosition(int index);
};

#endif // BOARDAPPEARANCEPREVIEW_H
