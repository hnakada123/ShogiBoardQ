#ifndef BOARDPREVIEWPANE_H
#define BOARDPREVIEWPANE_H

/// @file boardpreviewpane.h
/// @brief 外観ダイアログ・駒制作ダイアログで共用する右側の盤面プレビューペイン

#include <QString>
#include <QWidget>

class BoardAppearancePreview;
class QComboBox;
class QLayout;
class QPushButton;
class QVBoxLayout;

/**
 * @brief 局面切替コンボ・盤面反転ボタン・BoardAppearancePreview を束ねた共通ペイン
 *
 * 翻訳文脈を各親ダイアログに維持するため、表示ラベルは呼び出し元の tr() 済み文字列を受け取る。
 */
class BoardPreviewPane : public QWidget
{
    Q_OBJECT
public:
    struct Config {
        QString previewLabel;
        QString initialPositionLabel;
        QString samplePositionLabel;
        QString flipLabel;
        QString positionObjectName;
        QString flipObjectName;
        QString previewObjectName;
    };

    explicit BoardPreviewPane(const Config& config, QWidget* parent = nullptr);

    /// ツールバーの上に任意のヘッダレイアウトを挿入する（例: おすすめの組み合わせ行）
    void insertTopLayout(QLayout* layout);
    /// プレビューの下に任意のフッタウィジェットを追加する（例: 選択サマリ・ライセンス注意文）
    void addFooterWidget(QWidget* widget);

    BoardAppearancePreview* preview() const { return m_preview; }

private:
    QVBoxLayout* m_layout = nullptr;
    BoardAppearancePreview* m_preview = nullptr;
    QComboBox* m_positionCombo = nullptr;
    QPushButton* m_flipButton = nullptr;
};

#endif // BOARDPREVIEWPANE_H
