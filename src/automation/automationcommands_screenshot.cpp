/// @file automationcommands_screenshot.cpp
/// @brief 自動化 API の screenshot.* メソッド（画面の画像の保存）の実装

#include "automationcommands.h"
#include "automationdispatcher.h"
#include "automationmethodspecs.h"
#include "automationwidgets.h"
#include "pathpolicy.h"
#include "screenshotservice.h"

#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QTextEdit>

namespace {

bool hasRevealedSensitiveText(QWidget* window)
{
    const QList<QLineEdit*> lineEdits = window->findChildren<QLineEdit*>();
    for (auto* edit : lineEdits) {
        if (edit->isVisible() && AutomationWidgets::isSensitive(edit)
            && edit->echoMode() != QLineEdit::Password && edit->echoMode() != QLineEdit::NoEcho
            && !edit->text().isEmpty()) {
            return true;
        }
    }
    const QList<QLabel*> labels = window->findChildren<QLabel*>();
    for (auto* label : labels) {
        if (label->isVisible() && AutomationWidgets::isSensitive(label) && !label->text().isEmpty()) {
            return true;
        }
    }
    const QList<QPlainTextEdit*> plainTextEdits = window->findChildren<QPlainTextEdit*>();
    for (auto* edit : plainTextEdits) {
        if (edit->isVisible() && AutomationWidgets::isSensitive(edit) && !edit->toPlainText().isEmpty()) {
            return true;
        }
    }
    const QList<QTextEdit*> textEdits = window->findChildren<QTextEdit*>();
    for (auto* edit : textEdits) {
        if (edit->isVisible() && AutomationWidgets::isSensitive(edit) && !edit->toPlainText().isEmpty()) {
            return true;
        }
    }
    return false;
}

} // namespace

void AutomationCommands::registerScreenshotCommands(AutomationDispatcher& dispatcher, const AutomationContext& context)
{
    dispatcher.registerMethod(AutomationMethodSpecs::require(QStringLiteral("screenshot.capture")),
                              [context](const QJsonObject& params) {
        const QString target = params.value(QStringLiteral("target")).toString();
        const QString outputDir = params.value(QStringLiteral("output_dir")).toString();
        QWidget* window = AutomationWidgets::requireWindow(context, target);
        // A revealed secret must not leak through a screenshot of this window or a child dialog.
        const QList<QWidget*> visibleWindows = AutomationWidgets::visibleWindows();
        for (QWidget* visible : visibleWindows) {
            if (hasRevealedSensitiveText(visible)) {
                throw AutomationError(ErrorKind::NotAllowed,
                                      QStringLiteral("Hide sensitive text before taking a screenshot"));
            }
        }
        ScreenshotService service(context.mainWindow);
        if (!outputDir.isEmpty()) {
            if (const std::optional<Failure> problem =
                    PathPolicy::checkExistingDirectory(outputDir, QStringLiteral("output_dir"))) {
                throw AutomationError(*problem);
            }
            service.setOutputDirectory(outputDir);
        }
        const QString label = window == context.mainWindow ? QStringLiteral("main")
                                                            : (window->objectName().isEmpty() ? window->windowTitle() : window->objectName());
        const QString path = window == context.mainWindow ? service.captureMainWindow(label)
                                                           : service.captureWidget(window, label);
        if (path.isEmpty()) {
            throw AutomationError(ErrorKind::InternalError, QStringLiteral("Capturing the screenshot failed"));
        }
        const QImage image(path);
        QJsonObject result;
        result[QStringLiteral("path")] = path;
        result[QStringLiteral("width")] = image.width();
        result[QStringLiteral("height")] = image.height();
        result[QStringLiteral("target")] = label;
        return result;
    });
}
