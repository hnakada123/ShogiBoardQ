/// @file main.cpp
/// @brief アプリケーションエントリーポイントの実装

#include "mainwindow.h"
#include "appearancesettings.h"
#include "appidentity.h"
#include "appsettings.h"
#include "applicationfonts.h"
#include "applicationlogging.h"
#include "applicationrendering.h"
#include "applicationstyle.h"
#include "applicationtranslations.h"
#include "apptheme.h"
#include "dialogfontscale.h"
#include "settingsmigrator.h"
#include "settingsresetcontroller.h"
#include "uisettingsmigrator.h"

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
    ApplicationFonts::initialize(AppSettings::uiFontFamily(), language);

    // 全ダイアログ・パネル共通テーマ（意味論的 sbqRole セレクタ + QDialogButtonBox 既定）
    AppTheme::apply(&app);

    // 確認・警告などのメッセージボックスにも、ほかのダイアログと同じ文字サイズ操作（A-/A+）を付ける
    DialogFontScale::installForMessageBoxes(&app);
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
    // 以前の版の設定形式（エンジン設定・列幅・旧キー・外観）を起動時に1回だけ冪等に移行する
    SettingsMigrator::migrateAll();
    AppearanceSettings::migrateLegacy();
    UiSettingsMigrator::migrateAll();
    // 2倍表示の大きな盤でも駒画像がキャッシュに収まるようにする。
    ApplicationRendering::reservePixmapCacheForPieces();

    // コマンドライン引数。自動化 API（MCP サーバーやテストからの操作用）は既定で無効
    QCommandLineParser parser;
    parser.setApplicationDescription(QString::fromLatin1(AppIdentity::kApplicationName));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption automationOption(
        QStringLiteral("automation"),
        QStringLiteral("Enable the local automation API (JSON-RPC over a user-only local socket)."));
    const QCommandLineOption automationSocketOption(
        QStringLiteral("automation-socket"),
        QStringLiteral("Socket path (or pipe name on Windows) for the automation API."),
        QStringLiteral("path"));
    const QCommandLineOption automationRestrictedOption(
        QStringLiteral("automation-restricted"),
        QStringLiteral("Expose only dedicated state, position, and kifu automation methods (no generic GUI control)."));
    parser.addOption(automationOption);
    parser.addOption(automationSocketOption);
    parser.addOption(automationRestrictedOption);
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
            w.startAutomationServer(parser.value(automationSocketOption),
                                    parser.isSet(automationRestrictedOption));
        }

        result = a.exec();
    }

    // デストラクタによる設定の再保存も終わってから初期化する。
    result = SettingsResetController::finalizeExit(result);

    return result;
}
