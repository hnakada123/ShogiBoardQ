#ifndef IMAGEEXPORTCONTROLLER_H
#define IMAGEEXPORTCONTROLLER_H

/// @file imageexportcontroller.h
/// @brief 盤と評価値グラフの画像のコピー・保存

#include <QObject>
#include <QString>

class EvaluationChartWidget;
class ShogiView;
class QWidget;

/**
 * @brief メニューの「盤面の画像」「評価値グラフの画像」のコピー・保存を行う
 *
 * 部品を grab() した画像をクリップボードへコピーし、形式を選んでファイルに保存する。
 * 盤の大きさを変えるつまみ（BoardResizeGrip）は画像に入れない。
 * 決まった場所へ PNG で保存するのは ScreenshotService。
 */
class ImageExportController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        QWidget* parentWidget = nullptr;              ///< 保存ダイアログの親
        ShogiView* shogiView = nullptr;               ///< 盤（必須）
        EvaluationChartWidget* evalChart = nullptr;   ///< 評価値グラフ（必須）
    };

    explicit ImageExportController(const Deps& deps, QObject* parent = nullptr);

    /// 部品の画像をクリップボードにコピーする
    static void copyToClipboard(QWidget* widget);
    /// 部品の画像をファイルに保存する（形式を選ぶダイアログ付き）
    static void saveImage(QWidget* parent, QWidget* widget, const QString& baseName = QStringLiteral("ShogiBoard"));

public slots:
    void copyBoardToClipboard();
    void copyEvalGraphToClipboard();
    void saveBoardImage();
    void saveEvalGraphImage();

private:
    const Deps m_deps;
};

#endif // IMAGEEXPORTCONTROLLER_H
