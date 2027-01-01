/// @file tst_builtin_engine.cpp
/// @brief 内蔵 USI エンジン（Shidare）の検出・オプション整合・対局ウィンドウ・エンジン設定・実対局の回帰テスト

#include <QtTest>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTemporaryDir>

#include "builtinenginedefaults.h"
#include "builtinengines.h"
#include "changeenginesettingsdialog.h"
#include "engineoptiondescriptions.h"
#include "engineprocessmanager.h"
#include "engineprofilestore.h"
#include "engineregistrationdialog.h"
#include "engineregistrationhandler.h"
#include "gamestartoptionsbuilder.h"
#include "longlongspinbox.h"
#include "match_test_helper.h"
#include "registeredengines.h"
#include "settingscommon.h"
#include "startgamedialog.h"
#include "systemspec.h"
#include "tsumecollectionsession.h"
#include "tsumemateengineclient.h"
#include "tsumeshogigeneratorsettingspanel.h"
#include "usi.h"
#include "usienginesession.h"
#include "usilineparser.h"

namespace {

bool createRunnableFile(const QString& path)
{
    const QString parentDir = QFileInfo(path).absolutePath();
    QDir().mkpath(parentDir);
    QFile::setPermissions(parentDir, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write("#!/bin/sh\nexit 0\n");
    file.close();
    return QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
}

bool createDataFile(const QString& path)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write("book\n");
    return true;
}

/// 一時フォルダの、リンクをたどった先の場所。アプリは実行ファイルの実体のフォルダ（ExecutableDirectory::path()）から
/// 探すので、テストでも同じ形で渡す（macOS の一時フォルダは /var/… で、/var は /private/var へのリンク）
QString canonicalFolder(const QTemporaryDir& dir)
{
    return QFileInfo(dir.path()).canonicalFilePath();
}

} // namespace

class TestBuiltinEngine : public QObject
{
    Q_OBJECT

    QTemporaryDir m_config;

    template<typename T>
    static T* widget(QWidget& root, const char* name)
    {
        auto* result = root.findChild<T*>(QLatin1String(name));
        Q_ASSERT(result);
        return result;
    }

    static void acceptStartGame(StartGameDialog& dialog)
    {
        widget<QDialogButtonBox>(dialog, "buttonBox")->button(QDialogButtonBox::Ok)->click();
    }

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        QCoreApplication::setApplicationName(QStringLiteral("BuiltinEngineTest"));
    }

    void init()
    {
        auto& settings = SettingsCommon::openSettings();
        settings.clear();
        settings.sync();
    }

#ifndef Q_OS_WIN
    /// ほかのアカウントがインストールしたアプリでも内蔵エンジンを使える。アプリ本体と所有者の違うもの・
    /// ほかの人が書き換えられるものは使わない
    void trustsWhoInstalledTheApp()
    {
        using BuiltinEngines::InstallUsers;
        using BuiltinEngines::isTrustedInstall;
        constexpr uint root = 0, me = 502, installer = 501, stranger = 503, myGroup = 20, otherGroup = 80;

        const InstallUsers installedByOther{me, myGroup, installer};
        QVERIFY(isTrustedInstall(installer, otherGroup, 0755, installedByOther));
        QVERIFY(isTrustedInstall(root, root, 0755, installedByOther));
        QVERIFY(isTrustedInstall(me, myGroup, 0755, installedByOther));
        QVERIFY(!isTrustedInstall(stranger, myGroup, 0755, installedByOther));
        QVERIFY(!isTrustedInstall(installer, otherGroup, 0757, installedByOther));
        QVERIFY(!isTrustedInstall(installer, otherGroup, 0775, installedByOther));
        QVERIFY(!isTrustedInstall(installer, myGroup, 0775, installedByOther));

        // 自分で入れたアプリの中に、ほかの人の所有するエンジンが置かれていたら使わない
        const InstallUsers installedByMe{me, myGroup, me};
        QVERIFY(isTrustedInstall(me, myGroup, 0755, installedByMe));
        QVERIFY(isTrustedInstall(me, myGroup, 0775, installedByMe));
        QVERIFY(!isTrustedInstall(me, otherGroup, 0775, installedByMe));
        QVERIFY(!isTrustedInstall(installer, myGroup, 0755, installedByMe));

        // パッケージで入れたアプリ（root の所有）
        const InstallUsers installedByRoot{me, myGroup, root};
        QVERIFY(isTrustedInstall(root, root, 0755, installedByRoot));
        QVERIFY(!isTrustedInstall(root, root, 0775, installedByRoot));
        QVERIFY(!isTrustedInstall(installer, myGroup, 0755, installedByRoot));
    }
#endif

    /// 配布配置（Shidare/shidare と macOS バンドル内配置）の検出と定跡・任意 NNUE パスの解決
    void resolvesBundledLayouts()
    {
        QTemporaryDir empty;
        QVERIFY(empty.isValid());
        QVERIFY(BuiltinEngines::shidareExecutablePathIn(empty.path()).isEmpty());
        QVERIFY(!BuiltinEngines::shidareIn(empty.path()).has_value());

        // 標準配置（Linux / Windows / AppImage / パッケージ）
        QTemporaryDir standard;
        QVERIFY(standard.isValid());
#ifdef Q_OS_WIN
        const QString exeName = QStringLiteral("Shidare/shidare.exe");
#else
        const QString exeName = QStringLiteral("Shidare/shidare");
#endif
        const QString standardDir = canonicalFolder(standard);
        const QString standardExe = QDir(standardDir).filePath(exeName);
        QVERIFY(createRunnableFile(standardExe));
        QVERIFY(createDataFile(standard.filePath(QStringLiteral("Shidare/book/shidare_book.db"))));
        const std::optional<EngineEntry> standardEntry = BuiltinEngines::shidareIn(standardDir);
        QVERIFY(standardEntry.has_value());
        QCOMPARE(standardEntry->name, QString::fromLatin1(BuiltinEngines::kShidareName));
        QCOMPARE(standardEntry->author, QString::fromLatin1(BuiltinEngines::kShidareAuthor));
        QVERIFY(standardEntry->builtin);
        QVERIFY(!BuiltinEngines::shidareVersion().isEmpty());
        const QString expectedDisplay = QStringLiteral("Shidare %1").arg(BuiltinEngines::shidareVersion());
        QCOMPARE(BuiltinEngines::displayName(*standardEntry), expectedDisplay);
        QCOMPARE(BuiltinEngines::displayName(standardEntry->name), expectedDisplay);
        QCOMPARE(BuiltinEngines::displayName(EngineEntry{QStringLiteral("Shidare"), {}, {}, false}),
                 QStringLiteral("Shidare"));
        QCOMPARE(BuiltinEngines::displayName(QStringLiteral("ExternalEngine")), QStringLiteral("ExternalEngine"));
        QCOMPARE(standardEntry->path, RegisteredEngines::canonicalPath(standardExe));
        QCOMPARE(BuiltinEngines::shidareDefaultBookDir(standardEntry->path), QStringLiteral("book"));
        QCOMPARE(BuiltinEngines::shidareDefaultEvalFile(standardEntry->path), QStringLiteral("<empty>"));

        // 任意の NNUE モデルが配置されている場合は EvalFile 既定値に自動反映する
        QVERIFY(createDataFile(standard.filePath(QStringLiteral("Shidare/eval/shidare.nnue"))));
        QCOMPARE(BuiltinEngines::shidareDefaultEvalFile(standardEntry->path), QStringLiteral("eval/shidare.nnue"));

#ifdef Q_OS_MACOS
        // macOS .app バンドル配置（Contents/MacOS/shidare + Contents/Resources/Shidare/book/shidare_book.db）
        QTemporaryDir macBundle;
        QVERIFY(macBundle.isValid());
        const QString macosDir = QDir(canonicalFolder(macBundle)).filePath(QStringLiteral("Contents/MacOS"));
        const QString macExe = macosDir + QStringLiteral("/shidare");
        QVERIFY(createRunnableFile(macExe));
        QVERIFY(createDataFile(macBundle.filePath(QStringLiteral("Contents/Resources/Shidare/book/shidare_book.db"))));
        const std::optional<EngineEntry> macEntry = BuiltinEngines::shidareIn(macosDir);
        QVERIFY(macEntry.has_value());
        QCOMPARE(macEntry->path, RegisteredEngines::canonicalPath(macExe));
        QCOMPARE(BuiltinEngines::shidareDefaultBookDir(macEntry->path), QStringLiteral("../Resources/Shidare/book"));
        QCOMPARE(BuiltinEngines::shidareDefaultEvalFile(macEntry->path), QStringLiteral("<empty>"));
        QVERIFY(createDataFile(macBundle.filePath(QStringLiteral("Contents/Resources/Shidare/eval/shidare.nnue"))));
        QCOMPARE(BuiltinEngines::shidareDefaultEvalFile(macEntry->path),
                 QStringLiteral("../Resources/Shidare/eval/shidare.nnue"));
#elif !defined(Q_OS_WIN)
        // Linux では実行ファイル直下の裸の shidare を誤検出しない（Shidare/shidare のみ許可）
        QTemporaryDir bareDir;
        QVERIFY(bareDir.isValid());
        const QString bareFolder = canonicalFolder(bareDir);
        QVERIFY(createRunnableFile(QDir(bareFolder).filePath(QStringLiteral("shidare"))));
        QVERIFY(BuiltinEngines::shidareExecutablePathIn(bareFolder).isEmpty());
        QVERIFY(!BuiltinEngines::shidareIn(bareFolder).has_value());
#endif
    }

    /// 既定オプション定義が実際の Shidare バイナリの usi 応答と完全に一致すること
    void defaultOptionsMatchActualShidareBinary()
    {
        const std::optional<EngineEntry> builtin = BuiltinEngines::shidare();
        QVERIFY2(builtin.has_value(), "Shidare must be staged next to tst_builtin_engine");

        UsiEngineSession probe;
        probe.setInitializationTimeoutMs(10000);
        QSignalSpy readySpy(&probe, &UsiEngineSession::ready);
        QSignalSpy errorSpy(&probe, &UsiEngineSession::errorOccurred);
        probe.probeAsync(builtin->path);
        QTRY_VERIFY_WITH_TIMEOUT(readySpy.count() == 1 || errorSpy.count() > 0, 10000);
        QCOMPARE(errorSpy.count(), 0);
        QCOMPARE(probe.reportedEngineName(), BuiltinEngines::displayName(*builtin));
        QCOMPARE(probe.reportedEngineAuthor(), QString::fromLatin1(BuiltinEngines::kShidareAuthor));

        QList<EngineOption> actual;
        for (const QString& line : probe.reportedOptionLines()) {
            QString parseError;
            const std::optional<EngineOption> parsed = UsiLineParser::parseOption(line, &parseError);
            QVERIFY2(parsed.has_value(), qPrintable(parseError));
            actual.append(*parsed);
        }
        probe.quit();

        const QList<EngineOption> expected = BuiltinEngines::defaultOptions(builtin->name, builtin->path);
        QCOMPARE(expected.size(), actual.size());
        for (qsizetype i = 0; i < actual.size(); ++i) {
            QCOMPARE(expected.at(i).name, actual.at(i).name);
            QCOMPARE(expected.at(i).type, actual.at(i).type);
            QCOMPARE(expected.at(i).defaultValue, actual.at(i).defaultValue);
            QCOMPARE(expected.at(i).min, actual.at(i).min);
            QCOMPARE(expected.at(i).max, actual.at(i).max);
            QCOMPARE(expected.at(i).valueList, actual.at(i).valueList);
        }
        QVERIFY(TsumeMateEngineClient::canVerifyShortestMate(actual));
        QVERIFY(TsumeMateEngineClient::canVerifyShortestMate(expected));
    }

    /// エンジン未登録のまま対局ウィンドウに Shidare が表示され、選択・保存・復元・連続対局ができること
    void startGameDialogShowsBuiltinShidareWithoutRegistration()
    {
        // 設定ファイルの登録一覧は空のまま
        QVERIFY(EngineProfileStore::loadEngines().isEmpty());
        const RegisteredEngines loaded = RegisteredEngines::load();
        QCOMPARE(loaded.entries().size(), 1);
        QCOMPARE(loaded.entries().first().name, QStringLiteral("Shidare"));
        QVERIFY(loaded.entries().first().builtin);

        const QString expectedDisplay = BuiltinEngines::displayName(QStringLiteral("Shidare"));
        const QString expectedLabel = QStringLiteral("%1（内蔵）").arg(expectedDisplay);
        {
            StartGameDialog dialog;
            auto* combo1 = widget<QComboBox>(dialog, "comboBoxPlayer1");
            auto* combo2 = widget<QComboBox>(dialog, "comboBoxPlayer2");
            QCOMPARE(combo1->count(), 2);
            QCOMPARE(combo2->count(), 2);
            QCOMPARE(combo1->itemText(1), expectedLabel);
            QCOMPARE(combo2->itemText(1), expectedLabel);
            // 既定は先手が人間、後手が内蔵 Shidare
            QCOMPARE(combo1->currentIndex(), 0);
            QCOMPARE(combo2->currentIndex(), 1);
            QVERIFY(widget<QLabel>(dialog, "labelStartSummary")->text().contains(expectedDisplay));
            QVERIFY(dialog.data().players[0].isHuman());
            QVERIFY(dialog.data().players[1].isEngine());
            QCOMPARE(dialog.data().players[1].engine.name, QStringLiteral("Shidare"));
            QVERIFY(dialog.data().players[1].engine.builtin);
            QVERIFY(QFileInfo(dialog.data().players[1].engine.path).isExecutable());
            QVERIFY(widget<QPushButton>(dialog, "pushButtonEngineSettings2")->isEnabled());

            // 両方を Shidare にすると連続対局が有効になる
            combo1->setCurrentIndex(1);
            QVERIFY(widget<QSpinBox>(dialog, "spinBoxConsecutiveGames")->isEnabled());
            combo1->setCurrentIndex(0);

            // 秒読みを設定して開始（設定を保存）
            widget<QSpinBox>(dialog, "byoyomiSec1")->setValue(10);
            acceptStartGame(dialog);
            QCOMPARE(dialog.result(), int(QDialog::Accepted));
        }

        // 開き直しても後手 Shidare が復元される
        StartGameDialog reopened;
        QCOMPARE(widget<QComboBox>(reopened, "comboBoxPlayer1")->currentIndex(), 0);
        QCOMPARE(widget<QComboBox>(reopened, "comboBoxPlayer2")->currentIndex(), 1);
        QCOMPARE(reopened.data().players[1].engine.name, QStringLiteral("Shidare"));

        // 先後入れ替えでも正しく切り替わる
        widget<QPushButton>(reopened, "pushButtonSwapSides")->click();
        QVERIFY(reopened.data().players[0].isEngine());
        QCOMPARE(reopened.data().players[0].engine.name, QStringLiteral("Shidare"));
        QVERIFY(reopened.data().players[1].isHuman());
    }

    /// 内蔵 Shidare の思考設定は未登録でも開けて変更・保存でき、起動オプションに反映されること
    /// 最初の起動で、PC に合わせたスレッド数とハッシュだけを保存する。保存した設定は変えない
    void firstRunSavesValuesThatFitThePc()
    {
        SystemSpec spec;
        spec.physicalCores = 8;
        spec.logicalThreads = 16;
        spec.totalMemoryMb = 32768;
        spec.availableMemoryMb = 24576;
        const QString name = QString::fromLatin1(BuiltinEngines::kShidareName);
        const QList<EngineOption> defaults = BuiltinEngines::defaultOptions(name);
        const QList<EngineOption> changed = BuiltinEngineDefaults::recommended(defaults, spec);
        // Hash と USI_Hash は同じ置換表の別名なので、同じ値にそろえる
        const QString hash = QString::number(BuiltinEngineDefaults::kMaxHashMb);
        QCOMPARE(changed.size(), 3);
        for (const EngineOption& option : changed) {
            const bool threads = option.name == QLatin1String("Threads");
            QVERIFY2(threads || option.name == QLatin1String("Hash") || option.name == QLatin1String("USI_Hash"),
                     qPrintable(option.name));
            QCOMPARE(option.currentValue, threads ? QStringLiteral("4") : hash);
            QCOMPARE(option.defaultValue, threads ? QStringLiteral("1") : QStringLiteral("16"));
        }
        // PC の仕様が分からなければ、エンジンの既定値のまま
        QVERIFY(BuiltinEngineDefaults::recommended(defaults, SystemSpec{}).isEmpty());

        QVERIFY(!EngineProfileStore::hasSavedOptions(name));
        BuiltinEngineDefaults::applyOnFirstRun();
        const QList<EngineOption> loaded = EngineProfileStore::loadOptions(name);
        QCOMPARE(loaded.size(), defaults.size()); // ほかの項目は既定値のまま
        for (qsizetype i = 0; i < loaded.size(); ++i) {
            const QString& option = loaded.at(i).name;
            if (option != QLatin1String("Threads") && !option.endsWith(QLatin1String("Hash")))
                QCOMPARE(loaded.at(i).currentValue, defaults.at(i).currentValue);
        }

        // 利用者が保存した値は、次の起動でも変えない
        QList<EngineOption> saved = defaults;
        EngineProfileStore::saveOptions(name, saved);
        BuiltinEngineDefaults::applyOnFirstRun();
        const QList<EngineOption> kept = EngineProfileStore::loadOptions(name);
        for (qsizetype i = 0; i < kept.size(); ++i) QCOMPARE(kept.at(i).currentValue, defaults.at(i).currentValue);
    }

    /// 保存には全項目の値が入る。既定値のまま保存した項目は、既定値が変わった版では新しい既定値になり、
    /// 利用者が変えた値だけが残ること（評価関数を同梱した版で、前の版の保存のために手作り評価のままにならない）
    void savedDefaultsFollowTheNewDefaults()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
#ifdef Q_OS_WIN
        const QString exe = QDir(canonicalFolder(folder)).filePath(QStringLiteral("Shidare/shidare.exe"));
#else
        const QString exe = QDir(canonicalFolder(folder)).filePath(QStringLiteral("Shidare/shidare"));
#endif
        QVERIFY(createRunnableFile(exe));
        const QString name = QString::fromLatin1(BuiltinEngines::kShidareName);
        const QString evalFile = QStringLiteral("EvalFile");
        const auto find = [](QList<EngineOption>& options, const QString& option) -> EngineOption* {
            for (EngineOption& item : options) {
                if (item.name == option) return &item;
            }
            return nullptr;
        };

        // NNUE を同梱していない版で、スレッド数だけを変えて保存した
        QList<EngineOption> saved = BuiltinEngines::defaultOptions(name, exe);
        QVERIFY(find(saved, evalFile) && find(saved, QStringLiteral("Threads")));
        QCOMPARE(find(saved, evalFile)->currentValue, QStringLiteral("<empty>"));
        find(saved, QStringLiteral("Threads"))->currentValue = QStringLiteral("6");

        // NNUE を同梱した版
        const QString bundled = QStringLiteral("eval/shidare.nnue");
        QVERIFY(createDataFile(folder.filePath(QStringLiteral("Shidare/eval/shidare.nnue"))));
        QList<EngineOption> merged = BuiltinEngines::mergeSavedOptions(name, saved, exe);
        QCOMPARE(find(merged, evalFile)->defaultValue, bundled);
        QCOMPARE(find(merged, evalFile)->currentValue, bundled);
        QCOMPARE(find(merged, QStringLiteral("Threads"))->currentValue, QStringLiteral("6"));

        // 同梱の NNUE を使わないことを自分で選んだ保存と、別のモデルを選んだ保存は残す
        for (const QString& chosen : {QStringLiteral("<empty>"), QStringLiteral("/models/other.nnue")}) {
            find(merged, evalFile)->currentValue = chosen;
            QList<EngineOption> again = BuiltinEngines::mergeSavedOptions(name, merged, exe);
            QCOMPARE(find(again, evalFile)->currentValue, chosen);
        }

        // 設定ファイルを通しても同じ
        QList<EngineOption> stored = BuiltinEngines::defaultOptions(name);
        const QString currentDefault = find(stored, QStringLiteral("MaxMovesToDraw"))->defaultValue;
        for (const QString& option : {QStringLiteral("MaxMovesToDraw"), QStringLiteral("ResignValue")}) {
            QVERIFY2(find(stored, option), qPrintable(option));
            find(stored, option)->defaultValue = QStringLiteral("321");
            find(stored, option)->currentValue = QStringLiteral("321");
        }
        find(stored, QStringLiteral("ResignValue"))->currentValue = QStringLiteral("4321");
        EngineProfileStore::saveOptions(name, stored);
        QList<EngineOption> loaded = EngineProfileStore::loadOptions(name);
        QCOMPARE(find(loaded, QStringLiteral("MaxMovesToDraw"))->currentValue, currentDefault);
        QCOMPARE(find(loaded, QStringLiteral("ResignValue"))->currentValue, QStringLiteral("4321"));
    }

    void builtinShidareOptionsCanBeEditedAndSaved()
    {
        const std::optional<EngineEntry> builtin = BuiltinEngines::shidare();
        QVERIFY(builtin.has_value());

        // オプション説明データベースが Shidare を分類していること
        QCOMPARE(EngineOptionDescriptions::category(builtin->name, QStringLiteral("USI_Strength")),
                 EngineOptionCategory::Basic);
        QVERIFY(!EngineOptionDescriptions::description(builtin->name, QStringLiteral("USI_Strength")).isEmpty());
        QCOMPARE(EngineOptionDescriptions::category(builtin->name, QStringLiteral("EvalFile")),
                 EngineOptionCategory::Basic);
        QVERIFY(!EngineOptionDescriptions::description(builtin->name, QStringLiteral("EvalFile")).isEmpty());
        for (const QString& mateOption : {QStringLiteral("PostSearchLevel"),
                                          QStringLiteral("RootIsAndNodeIfChecked"),
                                          QStringLiteral("NodesLimit")}) {
            QCOMPARE(EngineOptionDescriptions::category(builtin->name, mateOption),
                     EngineOptionCategory::Thinking);
            QVERIFY(!EngineOptionDescriptions::description(builtin->name, mateOption).isEmpty());
        }

        const QString expectedLabel = QStringLiteral("%1（内蔵）").arg(BuiltinEngines::displayName(*builtin));
        const SystemSpec roomySpec{8, 16, 32768, 24576, QStringLiteral("TestCPU"), true};
        {
            ChangeEngineSettingsDialog dialog(*builtin, roomySpec);
            QVERIFY(widget<QLabel>(dialog, "label")->text().startsWith(expectedLabel));
            auto* threads = widget<LongLongSpinBox>(dialog, "Threads");
            auto* limitStrength = widget<QCheckBox>(dialog, "USI_LimitStrength");
            auto* strength = widget<LongLongSpinBox>(dialog, "USI_Strength");
            QCOMPARE(threads->value(), 1);
            QVERIFY(!limitStrength->isChecked());
            QCOMPARE(strength->value(), 1);

            threads->setSpinBoxValue(2);
            limitStrength->setChecked(true);
            strength->setSpinBoxValue(-5);
            widget<QDialogButtonBox>(dialog, "buttonBox")->button(QDialogButtonBox::Ok)->click();
            QCOMPARE(dialog.result(), int(QDialog::Accepted));
        }

        // 起動オプションに反映され、再度開いても保持されている
        const EngineProfileStore::LaunchOptions launch = EngineProfileStore::launchOptions(builtin->name);
        auto findLaunchOption = [&launch](const QString& name) -> std::optional<QString> {
            for (const auto& opt : launch.options) {
                if (opt.name == name) return opt.value;
            }
            return std::nullopt;
        };
        QCOMPARE(findLaunchOption(QStringLiteral("Threads")), std::optional<QString>(QStringLiteral("2")));
        QCOMPARE(findLaunchOption(QStringLiteral("USI_LimitStrength")), std::optional<QString>(QStringLiteral("true")));
        QCOMPARE(findLaunchOption(QStringLiteral("USI_Strength")), std::optional<QString>(QStringLiteral("-5")));

        ChangeEngineSettingsDialog reopened(*builtin, roomySpec);
        QCOMPARE(widget<LongLongSpinBox>(reopened, "Threads")->value(), 2);
        QVERIFY(widget<QCheckBox>(reopened, "USI_LimitStrength")->isChecked());
        QCOMPARE(widget<LongLongSpinBox>(reopened, "USI_Strength")->value(), -5);
    }

    /// エンジン登録ダイアログでは内蔵 Shidare が末尾に表示され、設定は開けるが削除・移動・場所変更は保護されること
    void registrationDialogShowsAndProtectsBuiltinEngine()
    {
        // 外部エンジン 0 件でも内蔵 Shidare が表示される
        const QString expectedLabel = QStringLiteral("%1（内蔵）")
            .arg(BuiltinEngines::displayName(QStringLiteral("Shidare")));
        {
            EngineRegistrationDialog dialog;
            auto* list = widget<QListWidget>(dialog, "engineListWidget");
            QCOMPARE(list->count(), 1);
            QCOMPARE(list->item(0)->text(), expectedLabel);
            QCOMPARE(widget<QLabel>(dialog, "engineNameLabel")->text(), expectedLabel);
            QVERIFY(widget<QPushButton>(dialog, "configureEngineButton")->isEnabled());
            QVERIFY(!widget<QPushButton>(dialog, "removeEngineButton")->isEnabled());
            QVERIFY(!widget<QPushButton>(dialog, "relocateButton")->isEnabled());
            QVERIFY(!widget<QPushButton>(dialog, "moveUpButton")->isEnabled());
            QVERIFY(!widget<QPushButton>(dialog, "moveDownButton")->isEnabled());
        }

        // 外部エンジンを追加したときは、外部エンジンが先頭・内蔵 Shidare が末尾に並び、設定ファイルには内蔵を書かない
        EngineProfileStore::saveEngines({
            {QStringLiteral("External A"), QStringLiteral("/engines/a"), QStringLiteral("Author A")},
            {QStringLiteral("External B"), QStringLiteral("/engines/b"), QStringLiteral("Author B")},
        });

        EngineRegistrationHandler handler;
        handler.loadEnginesFromSettings();
        QCOMPARE(handler.engines().names(),
                 QStringList({QStringLiteral("External A"), QStringLiteral("External B"), QStringLiteral("Shidare")}));

        // 内蔵行への削除・移動・場所指定し直しは無視される
        handler.removeEngineAt(2);
        handler.moveEngine(1, 2);
        handler.moveEngine(2, 1);
        QVERIFY(!handler.relocateEngine(2, BuiltinEngines::shidareExecutablePath()));
        QCOMPARE(handler.engines().names(),
                 QStringList({QStringLiteral("External A"), QStringLiteral("External B"), QStringLiteral("Shidare")}));

        // 外部エンジン同士の並べ替え・削除はそのまま動き、設定ファイルに内蔵は書かれない
        handler.moveEngine(1, 0);
        QCOMPARE(handler.engines().names(),
                 QStringList({QStringLiteral("External B"), QStringLiteral("External A"), QStringLiteral("Shidare")}));
        QCOMPARE(EngineProfileStore::loadEngines().size(), 2);

        handler.removeEngineAt(0);
        QCOMPARE(handler.engines().names(),
                 QStringList({QStringLiteral("External A"), QStringLiteral("Shidare")}));
        QCOMPARE(EngineProfileStore::loadEngines().size(), 1);
    }

    /// 詰将棋局面生成パネルには内蔵通常対局エンジンを出さず、既定の内蔵 df-pn を維持すること
    void generatorPanelExcludesBuiltinNormalEngine()
    {
        TsumeshogiGeneratorSettingsPanel panel;
        QVERIFY(panel.isBuiltinEngineSelected());
        QVERIFY(!panel.hasEngines());
        QVERIFY(!panel.selectedEngine().has_value());

        // 詰将棋対局のエンジン一覧でも内蔵 Shidare は「内蔵の判定」と重複させないが、
        // 外部エンジンとして登録した Shidare は厳密最短検証エンジンとして選択対象にする
        const std::optional<EngineEntry> builtin = BuiltinEngines::shidare();
        QVERIFY(builtin.has_value());
        QVERIFY(!TsumeCollectionSession::isMateEngine(*builtin));

        EngineEntry externalShidare = *builtin;
        externalShidare.name = QStringLiteral("External Shidare");
        externalShidare.builtin = false;
        EngineProfileStore::saveOptions(externalShidare.name,
                                        BuiltinEngines::defaultOptions(builtin->name, builtin->path));
        QVERIFY(TsumeCollectionSession::isMateEngine(externalShidare));
    }

    /// エンジン登録なしで対局ウィンドウの条件から内蔵 Shidare と実際に対局して初手が指されること
    void playsActualMoveWithBuiltinShidareWithoutRegistration()
    {
        QVERIFY(EngineProfileStore::loadEngines().isEmpty());

        // 内蔵プロファイル（"Shidare"）へ保存したオプションが、バージョン付き表示名の対局でも反映されることを確認する
        const std::optional<EngineEntry> builtin = BuiltinEngines::shidare();
        QVERIFY(builtin.has_value());
        QList<EngineOption> options = BuiltinEngines::defaultOptions(builtin->name, builtin->path);
        for (EngineOption& option : options) {
            if (option.name == QStringLiteral("SlowMover")) option.currentValue = QStringLiteral("80");
        }
        EngineProfileStore::saveOptions(builtin->name, options);

        StartGameDialog dialog;
        // 先手を内蔵 Shidare、後手を人間にして、対局開始直後に Shidare が初手を指すようにする
        widget<QComboBox>(dialog, "comboBoxPlayer1")->setCurrentIndex(1);
        widget<QComboBox>(dialog, "comboBoxPlayer2")->setCurrentIndex(0);
        widget<QSpinBox>(dialog, "byoyomiSec1")->setValue(5);
        acceptStartGame(dialog);
        QCOMPARE(dialog.result(), int(QDialog::Accepted));

        GameStartRequest request;
        request.dialogData = dialog.data();
        QString error;
        const std::optional<GameStartPlan> plan = GameStartOptionsBuilder::plan(request, &error);
        QVERIFY2(plan.has_value(), qPrintable(error));
        const QString expectedDisplay = BuiltinEngines::displayName(*builtin);
        QCOMPARE(plan->options.players.engineName(Turn::Black), expectedDisplay);
        QCOMPARE(plan->options.engine(Turn::Black).profileName, QStringLiteral("Shidare"));

        MatchHarness harness;
        harness.start(plan->options);
        Usi* engine = harness.engines.engineInSlot(1);
        QVERIFY(engine);
        QCOMPARE(engine->engineName(), expectedDisplay);
        QSignalSpy sent(engine->process(), &EngineProcessManager::commandSent);
        QTRY_VERIFY_WITH_TIMEOUT(!harness.sink.records.isEmpty(), 15000);
        bool sentSlowMover = false;
        for (const QList<QVariant>& args : std::as_const(sent)) {
            if (args.first().toString() == QStringLiteral("setoption name SlowMover value 80")) {
                sentSlowMover = true;
                break;
            }
        }
        QVERIFY(sentSlowMover);
        QVERIFY(!harness.sink.records.first().isTerminal());
        QVERIFY(!harness.sink.records.first().displayText.isEmpty());
        harness.mc->handleBreakOff();
    }
};

QTEST_MAIN(TestBuiltinEngine)
#include "tst_builtin_engine.moc"
