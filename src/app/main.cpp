/// @file main.cpp
/// @brief アプリケーションエントリーポイントの実装

#include "mainwindow.h"
#include "appidentity.h"
#include "appsettings.h"
#include "appsettingsmigration.h"
#include "applicationfonts.h"
#include "applicationlogging.h"
#include "applicationrendering.h"
#include "applicationstyle.h"
#include "applicationtranslations.h"
#include "apptheme.h"
#include "themecolors.h"
#include "builtinenginedefaults.h"
#include "settingsresetcontroller.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>

static QIcon applicationIcon()
{
#ifdef Q_OS_WIN
    // 実行ファイルと同じ複数サイズのICOを使い、高DPI用に512pxも用意する。
    QIcon icon(":/icons/shogiboardq.ico");
    icon.addFile(":/icons/windows/shogiboardq.png", QSize(512, 512));
    return icon;
#elif defined(Q_OS_LINUX)
    return QIcon(":/icons/linux/shogiboardq.png");
#else
    return QIcon(":/icons/shogiboardq.png");
#endif
}

// 翻訳の初期化後、ウィジェットの生成前に共通の外観を設定する。
static void configureApplicationAppearance(QApplication& app, const QString& language)
{
    // Creatorのような「Fusion」スタイルに統一する（ドックのボタンのアイコンを使い回す版）。
    app.setStyle(ApplicationStyle::create());
    // 後ろに回ったウィンドウも前面のときと同じ色で描く（前面・後ろの切り替えのたびに全体を描き直さない）
    ApplicationRendering::useActiveColorsWhenInactive();
    // 画面の配色（明るい・暗い）。スタイルシートと部品の色はこの後に作る
    AppTheme::setScheme(AppTheme::resolveScheme(AppSettings::colorScheme()));
    ApplicationFonts::initialize(AppSettings::uiFontFamily(), language);

    // 全ダイアログ・パネル共通テーマ（意味論的 sbqRole セレクタ + QDialogButtonBox 既定）
    AppTheme::apply(&app);
}

int main(int argc, char *argv[])
{
    // 塗りを別のスレッドに分けさせない。Qt が初めて描くより前に設定する。
    ApplicationRendering::paintOnGuiThreadOnly();
    // 画面を出さずに動かす（QT_QPA_PLATFORM=offscreen。自動化 API の試験など）ときも OS の書体で描く
    ApplicationFonts::prepareOffscreenFonts();

    // QApplication の破棄時にもログを出せるよう先に生成する。
    const ApplicationLogging logging;

    QApplication a(argc, argv);
    ApplicationFonts::useOffscreenSystemFont();
    a.setApplicationName(QString::fromLatin1(AppIdentity::kApplicationName));
    a.setApplicationVersion(QStringLiteral(APP_VERSION));
    // 以前の版の設定形式（コア・ネットワーク・詰将棋・外観・UI列幅）を起動時にスキーマ版で管理しつつ移行する
    AppSettingsMigration::migrateIfNeeded();
    BuiltinEngineDefaults::applyOnFirstRun();
    // 2倍表示の大きな盤でも駒画像がキャッシュに収まるようにする。
    ApplicationRendering::reservePixmapCacheForPieces();

    // コマンドライン引数。自動化 API（MCP サーバーやテストからの操作用）は既定で無効
    QCommandLineParser parser;
    parser.setApplicationDescription(QString::fromLatin1(AppIdentity::kApplicationName));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption automationOption(
        QStringLiteral("automation"),
        QStringLiteral("Enable the local automation API (JSON-RPC over a user-only local socket; restricted by default)."));
    const QCommandLineOption automationSocketOption(
        QStringLiteral("automation-socket"),
        QStringLiteral("Socket path (or pipe name on Windows) for the automation API."),
        QStringLiteral("path"));
    const QCommandLineOption automationRestrictedOption(
        QStringLiteral("automation-restricted"),
        QStringLiteral("Expose only dedicated state, position, and kifu automation methods (default; no generic GUI control)."));
    const QCommandLineOption automationUnrestrictedOption(
        QStringLiteral("automation-unrestricted"),
        QStringLiteral("Also expose generic GUI control and inspection methods on the automation API."));
    parser.addOption(automationOption);
    parser.addOption(automationSocketOption);
    parser.addOption(automationRestrictedOption);
    parser.addOption(automationUnrestrictedOption);
    parser.process(a);
#ifdef Q_OS_LINUX
    // Waylandでもデスクトップエントリのアイコンと関連付ける。
    a.setDesktopFileName(QString::fromLatin1(AppIdentity::kDesktopFileName));
#endif

    // アプリケーションアイコンを設定
    a.setWindowIcon(applicationIcon());

    // 終了時の設定初期化メッセージも翻訳できるよう、このスコープで保持する。
    const ApplicationTranslations translations;

    configureApplicationAppearance(a, translations.language());

    int result;
    {
        MainWindow w;
        w.show();

        if (parser.isSet(automationOption)) {
            // 既定は制限モード（--automation-unrestricted が明示され、かつ --automation-restricted が無いときだけ非制限）
            const bool restricted = !parser.isSet(automationUnrestrictedOption)
                                    || parser.isSet(automationRestrictedOption);
            w.startAutomationServer(parser.value(automationSocketOption), restricted);
        }

        result = a.exec();
    }

    // デストラクタによる設定の再保存も終わってから初期化する。
    result = SettingsResetController::finalizeExit(result);

    return result;
}
