/// @file boardappearancepreview.cpp
/// @brief 外観設定・駒制作ダイアログ向けの見本盤プレビューの実装

#include "boardappearancepreview.h"

#include "sfenutils.h"

namespace {
constexpr int kPreviewSquareSize = 70;
constexpr int kPreviewOuterMargin = 8;
} // namespace

BoardAppearancePreview::BoardAppearancePreview(QWidget* parent)
    : ScaledBoardPreviewWidget(parent)
{
    setObjectName(QStringLiteral("appearancePreview"));
    setAccessibleName(tr("選択した組み合わせのプレビュー"));
    setMinimumSize(300, 280);
    setRenderSquareSize(kPreviewSquareSize);
    setOuterMargin(kPreviewOuterMargin);
    setShowClocks(true, QStringLiteral("09:58"), QStringLiteral("10:00"));
    setPosition(0);
}

QSize BoardAppearancePreview::sizeHint() const
{
    return {720, 560};
}

void BoardAppearancePreview::setPosition(int index)
{
    const QString sfen = (index == 0)
        ? SfenUtils::hirateSfen()
        : QStringLiteral("4k4/9/3+r+b+s+n+l+p/9/9/9/+P+L+N+S+B+R3/9/4K4 b 2GSNL8P2gsnl8p 1");
    ScaledBoardPreviewWidget::setPosition(SfenUtils::positionFromSfenLike(sfen).value_or(Position{}));
}
