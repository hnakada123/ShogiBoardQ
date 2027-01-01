/// @file imageexportcontroller.cpp
/// @brief 盤と評価値グラフの画像のコピー・保存の実装

#include "imageexportcontroller.h"

#include "boardresizegrip.h"
#include "evaluationchartwidget.h"
#include "imagefilewriter.h"
#include "notificationpresenter.h"
#include "shogiview.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QImage>
#include <QPixmap>
#include <QStandardPaths>

namespace {
/// 部品の画像。盤の右下の角のつまみは画面で操作するためのものなので、画像には入れない
QPixmap imageOf(QWidget* widget)
{
    auto* grip = widget->findChild<BoardResizeGrip*>();
    if (!grip || grip->isHidden()) return widget->grab();
    grip->hide();
    const QPixmap image = widget->grab();
    grip->show();
    return image;
}
} // namespace

ImageExportController::ImageExportController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
    Q_ASSERT(m_deps.shogiView && m_deps.evalChart);
}

void ImageExportController::copyBoardToClipboard()
{
    copyToClipboard(m_deps.shogiView);
}

void ImageExportController::copyEvalGraphToClipboard()
{
    copyToClipboard(m_deps.evalChart->chartViewWidget());
}

void ImageExportController::saveBoardImage()
{
    saveImage(m_deps.parentWidget, m_deps.shogiView);
}

void ImageExportController::saveEvalGraphImage()
{
    saveImage(m_deps.parentWidget, m_deps.evalChart->chartViewWidget(),
                                  QStringLiteral("EvalGraph"));
}

// ======================================================================
// 部品の画像
// ======================================================================

void ImageExportController::copyToClipboard(QWidget* boardWidget) {
    if (!boardWidget) return;
    QApplication::clipboard()->setPixmap(imageOf(boardWidget));
}

void ImageExportController::saveImage(QWidget* parent, QWidget* boardWidget, const QString& baseName) {
    // 処理フロー:
    // 1. サポートされている画像フォーマットを収集
    // 2. ファイル保存ダイアログを表示
    // 3. 選択されたフォーマットで画像を書き出す

    if (!boardWidget) return;

    const QSet<QString> fmts = ImageFileWriter::supportedFormats();
    if (fmts.isEmpty()) {
        NotificationPresenter::critical(parent, tr("Error"),
                                        tr("No writable image formats are available."));
        return;
    }

    struct F { QString key; QString filter; QString ext; };
    const QList<F> cands = {
                              {"png","PNG (*.png)","png"},{"tiff","TIFF (*.tiff *.tif)","tiff"},
                              {"jpeg","JPEG (*.jpg *.jpeg)","jpg"},{"webp","WebP (*.webp)","webp"},
                              {"bmp","BMP (*.bmp)","bmp"},{"ppm","PPM (*.ppm)","ppm"},
                              {"pgm","PGM (*.pgm)","pgm"},{"pbm","PBM (*.pbm)","pbm"},
                              {"xbm","XBM (*.xbm)","xbm"},{"xpm","XPM (*.xpm)","xpm"},
                              };
    QStringList filters; QMap<QString,F> map;
    for (const auto& c : cands) {
        if (ImageFileWriter::isFormatAvailable(fmts, c.key)) {
            filters << c.filter;
            map[c.filter] = c;
        }
    }
    if (filters.isEmpty()) {
        NotificationPresenter::critical(parent, tr("Error"),
                                        tr("No writable image formats are available."));
        return;
    }

    const QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    const QString base = QStringLiteral("%1_%2").arg(baseName, stamp);
    const QString dir  = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
    const QString defExt = ImageFileWriter::isFormatAvailable(fmts, QStringLiteral("png"))
        ? QStringLiteral("png") : map[filters.first()].ext;
    QString selFilter = filters.first();

    QString path = QFileDialog::getSaveFileName(parent, tr("Output the image"),
                                                QDir(dir).filePath(base + "." + defExt), filters.join(";;"), &selFilter);
    if (path.isEmpty()) return;

    const QString suffix = QFileInfo(path).suffix().toLower();
    QString fmt;
    if (suffix.isEmpty()) {
        const auto f = map.value(selFilter);
        path += "." + f.ext; fmt = f.key;
    } else {
        fmt = ImageFileWriter::normalizeFormat(suffix, QString());
        if (!ImageFileWriter::isFormatAvailable(fmts, fmt)) {
            NotificationPresenter::critical(parent, tr("Error"),
                                            tr("This image format is not available: %1").arg(suffix));
            return;
        }
    }

    const QImage img = imageOf(boardWidget).toImage();
    QString writeError;
    if (!ImageFileWriter::write(img, path, fmt, &writeError)) {
        NotificationPresenter::critical(parent, tr("Error"),
                                        tr("Failed to save the image: %1").arg(writeError));
    }
}
