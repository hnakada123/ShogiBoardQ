#ifndef JOSEKITREEPREVIEWPANE_H
#define JOSEKITREEPREVIEWPANE_H

/// @file josekitreepreviewpane.h
/// @brief 定跡ツリーの右のミニ盤面プレビューの枠（見出し・反転・局面への移動）

#include <QWidget>

class ElideLabel;
class QPushButton;
class QVBoxLayout;

/// ミニ盤面プレビューの枠。盤の部品は views にあるので、ui 層から setBoardWidget() で受け取る
class JosekiTreePreviewPane : public QWidget
{
    Q_OBJECT

public:
    explicit JosekiTreePreviewPane(QWidget *parent = nullptr);

    /// 盤の部品を入れる（所有はこの部品の子になる）
    void setBoardWidget(QWidget *widget);

    /// 見出しと、選んだ局面へ移るボタンを更新する（ボタンの文が空なら「この局面へ移動」）
    void setSelection(const QString &heading, bool canActivate, const QString &activateText);

signals:
    void flipRequested();
    void activateRequested();

private:
    ElideLabel *m_headingLabel = nullptr;
    QPushButton *m_activateButton = nullptr;
    QVBoxLayout *m_boardLayout = nullptr;
};

#endif // JOSEKITREEPREVIEWPANE_H
