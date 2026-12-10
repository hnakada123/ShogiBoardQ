/// @file tst_builtin_engine.cpp
/// @brief 内蔵 USI エンジン（Hayanagi）の検出・オプション整合・対局ウィンドウ・エンジン設定・実対局の回帰テスト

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

    /// 配布配置（Hayanagi/hayanagi と macOS バンドル内配置）の検出と定跡ディレクトリの解決
    void resolvesBundledLayouts()
    {
        QTemporaryDir empty;
        QVERIFY(empty.isValid());
        QVERIFY(BuiltinEngines::hayanagiExecutablePathIn(empty.path()).isEmpty());
        QVERIFY(!BuiltinEngines::hayanagiIn(empty.path()).has_value());

        // 標準配置（Linux / Windows / AppImage / パッケージ）
        QTemporaryDir standard;
        QVERIFY(standard.isValid());
#ifdef Q_OS_WIN
        const QString exeName = QStringLiteral("Hayanagi/hayanagi.exe");
#else
        const QString exeName = QStringLiteral("Hayanagi/hayanagi");
#endif
        const QString standardExe = standard.filePath(exeName);
        QVERIFY(createRunnableFile(standardExe));
        QVERIFY(createDataFile(standard.filePath(QStringLiteral("Hayanagi/book/hayanagi_book.db"))));
        const std::optional<EngineEntry> standardEntry = BuiltinEngines::hayanagiIn(standard.path());
        QVERIFY(standardEntry.has_value());
        QCOMPARE(standardEntry->name, QString::fromLatin1(BuiltinEngines::kHayanagiName));
        QCOMPARE(standardEntry->author, QString::fromLatin1(BuiltinEngines::kHayanagiAuthor));
        QVERIFY(standardEntry->builtin);
        QVERIFY(!BuiltinEngines::hayanagiVersion().isEmpty());
        const QString expectedDisplay = QStringLiteral("Hayanagi %1").arg(BuiltinEngines::hayanagiVersion());
        QCOMPARE(BuiltinEngines::displayName(*standardEntry), expectedDisplay);
        QCOMPARE(BuiltinEngines::displayName(standardEntry->name), expectedDisplay);
        QCOMPARE(BuiltinEngines::displayName(EngineEntry{QStringLiteral("Hayanagi"), {}, {}, false}),
                 QStringLiteral("Hayanagi"));
        QCOMPARE(BuiltinEngines::displayName(QStringLiteral("ExternalEngine")), QStringLiteral("ExternalEngine"));
        QCOMPARE(standardEntry->path, RegisteredEngines::canonicalPath(standardExe));
        QCOMPARE(BuiltinEngines::hayanagiDefaultBookDir(standardEntry->path), QStringLiteral("book"));

#ifdef Q_OS_MACOS
        // macOS .app バンドル配置（Contents/MacOS/hayanagi + Contents/Resources/Hayanagi/book/hayanagi_book.db）
        QTemporaryDir macBundle;
        QVERIFY(macBundle.isValid());
        const QString macosDir = macBundle.filePath(QStringLiteral("Contents/MacOS"));
        const QString macExe = macosDir + QStringLiteral("/hayanagi");
        QVERIFY(createRunnableFile(macExe));
        QVERIFY(createDataFile(macBundle.filePath(QStringLiteral("Contents/Resources/Hayanagi/book/hayanagi_book.db"))));
        const std::optional<EngineEntry> macEntry = BuiltinEngines::hayanagiIn(macosDir);
        QVERIFY(macEntry.has_value());
        QCOMPARE(macEntry->path, RegisteredEngines::canonicalPath(macExe));
        QCOMPARE(BuiltinEngines::hayanagiDefaultBookDir(macEntry->path), QStringLiteral("../Resources/Hayanagi/book"));
#elif !defined(Q_OS_WIN)
        // Linux では実行ファイル直下の裸の hayanagi を誤検出しない（Hayanagi/hayanagi のみ許可）
        QTemporaryDir bareDir;
        QVERIFY(bareDir.isValid());
        QVERIFY(createRunnableFile(bareDir.filePath(QStringLiteral("hayanagi"))));
        QVERIFY(BuiltinEngines::hayanagiExecutablePathIn(bareDir.path()).isEmpty());
        QVERIFY(!BuiltinEngines::hayanagiIn(bareDir.path()).has_value());
#endif
    }

    /// 既定オプション定義が実際の Hayanagi バイナリの usi 応答と完全に一致すること
    void defaultOptionsMatchActualHayanagiBinary()
    {
        const std::optional<EngineEntry> builtin = BuiltinEngines::hayanagi();
        QVERIFY2(builtin.has_value(), "Hayanagi must be staged next to tst_builtin_engine");

        UsiEngineSession probe;
        probe.setInitializationTimeoutMs(10000);
        QSignalSpy readySpy(&probe, &UsiEngineSession::ready);
        QSignalSpy errorSpy(&probe, &UsiEngineSession::errorOccurred);
        probe.probeAsync(builtin->path);
        QTRY_VERIFY_WITH_TIMEOUT(readySpy.count() == 1 || errorSpy.count() > 0, 10000);
        QCOMPARE(errorSpy.count(), 0);
        QCOMPARE(probe.reportedEngineName(), BuiltinEngines::displayName(*builtin));
        QCOMPARE(probe.reportedEngineAuthor(), QString::fromLatin1(BuiltinEngines::kHayanagiAuthor));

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
    }

    /// エンジン未登録のまま対局ウィンドウに Hayanagi が表示され、選択・保存・復元・連続対局ができること
    void startGameDialogShowsBuiltinHayanagiWithoutRegistration()
    {
        // 設定ファイルの登録一覧は空のまま
        QVERIFY(EngineProfileStore::loadEngines().isEmpty());
        const RegisteredEngines loaded = RegisteredEngines::load();
        QCOMPARE(loaded.entries().size(), 1);
        QCOMPARE(loaded.entries().first().name, QStringLiteral("Hayanagi"));
        QVERIFY(loaded.entries().first().builtin);

        const QString expectedDisplay = BuiltinEngines::displayName(QStringLiteral("Hayanagi"));
        const QString expectedLabel = QStringLiteral("%1（内蔵）").arg(expectedDisplay);
        {
            StartGameDialog dialog;
            auto* combo1 = widget<QComboBox>(dialog, "comboBoxPlayer1");
            auto* combo2 = widget<QComboBox>(dialog, "comboBoxPlayer2");
            QCOMPARE(combo1->count(), 2);
            QCOMPARE(combo2->count(), 2);
            QCOMPARE(combo1->itemText(1), expectedLabel);
            QCOMPARE(combo2->itemText(1), expectedLabel);
            // 既定は先手が人間、後手が内蔵 Hayanagi
            QCOMPARE(combo1->currentIndex(), 0);
            QCOMPARE(combo2->currentIndex(), 1);
            QVERIFY(widget<QLabel>(dialog, "labelStartSummary")->text().contains(expectedDisplay));
            QVERIFY(dialog.data().players[0].isHuman());
            QVERIFY(dialog.data().players[1].isEngine());
            QCOMPARE(dialog.data().players[1].engine.name, QStringLiteral("Hayanagi"));
            QVERIFY(dialog.data().players[1].engine.builtin);
            QVERIFY(QFileInfo(dialog.data().players[1].engine.path).isExecutable());
            QVERIFY(widget<QPushButton>(dialog, "pushButtonEngineSettings2")->isEnabled());

            // 両方を Hayanagi にすると連続対局が有効になる
            combo1->setCurrentIndex(1);
            QVERIFY(widget<QSpinBox>(dialog, "spinBoxConsecutiveGames")->isEnabled());
            combo1->setCurrentIndex(0);

            // 秒読みを設定して開始（設定を保存）
            widget<QSpinBox>(dialog, "byoyomiSec1")->setValue(10);
            acceptStartGame(dialog);
            QCOMPARE(dialog.result(), int(QDialog::Accepted));
        }

        // 開き直しても後手 Hayanagi が復元される
        StartGameDialog reopened;
        QCOMPARE(widget<QComboBox>(reopened, "comboBoxPlayer1")->currentIndex(), 0);
        QCOMPARE(widget<QComboBox>(reopened, "comboBoxPlayer2")->currentIndex(), 1);
        QCOMPARE(reopened.data().players[1].engine.name, QStringLiteral("Hayanagi"));

        // 先後入れ替えでも正しく切り替わる
        widget<QPushButton>(reopened, "pushButtonSwapSides")->click();
        QVERIFY(reopened.data().players[0].isEngine());
        QCOMPARE(reopened.data().players[0].engine.name, QStringLiteral("Hayanagi"));
        QVERIFY(reopened.data().players[1].isHuman());
    }

    /// 内蔵 Hayanagi の思考設定は未登録でも開けて変更・保存でき、起動オプションに反映されること
    void builtinHayanagiOptionsCanBeEditedAndSaved()
    {
        const std::optional<EngineEntry> builtin = BuiltinEngines::hayanagi();
        QVERIFY(builtin.has_value());

        // オプション説明データベースが Hayanagi を分類していること
        QCOMPARE(EngineOptionDescriptions::category(builtin->name, QStringLiteral("USI_Strength")),
                 EngineOptionCategory::Basic);
        QVERIFY(!EngineOptionDescriptions::description(builtin->name, QStringLiteral("USI_Strength")).isEmpty());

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

    /// エンジン登録ダイアログでは内蔵 Hayanagi が末尾に表示され、設定は開けるが削除・移動・場所変更は保護されること
    void registrationDialogShowsAndProtectsBuiltinEngine()
    {
        // 外部エンジン 0 件でも内蔵 Hayanagi が表示される
        const QString expectedLabel = QStringLiteral("%1（内蔵）")
            .arg(BuiltinEngines::displayName(QStringLiteral("Hayanagi")));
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

        // 外部エンジンを追加したときは、外部エンジンが先頭・内蔵 Hayanagi が末尾に並び、設定ファイルには内蔵を書かない
        EngineProfileStore::saveEngines({
            {QStringLiteral("External A"), QStringLiteral("/engines/a"), QStringLiteral("Author A")},
            {QStringLiteral("External B"), QStringLiteral("/engines/b"), QStringLiteral("Author B")},
        });

        EngineRegistrationHandler handler;
        handler.loadEnginesFromSettings();
        QCOMPARE(handler.engines().names(),
                 QStringList({QStringLiteral("External A"), QStringLiteral("External B"), QStringLiteral("Hayanagi")}));

        // 内蔵行への削除・移動・場所指定し直しは無視される
        handler.removeEngineAt(2);
        handler.moveEngine(1, 2);
        handler.moveEngine(2, 1);
        QVERIFY(!handler.relocateEngine(2, BuiltinEngines::hayanagiExecutablePath()));
        QCOMPARE(handler.engines().names(),
                 QStringList({QStringLiteral("External A"), QStringLiteral("External B"), QStringLiteral("Hayanagi")}));

        // 外部エンジン同士の並べ替え・削除はそのまま動き、設定ファイルに内蔵は書かれない
        handler.moveEngine(1, 0);
        QCOMPARE(handler.engines().names(),
                 QStringList({QStringLiteral("External B"), QStringLiteral("External A"), QStringLiteral("Hayanagi")}));
        QCOMPARE(EngineProfileStore::loadEngines().size(), 2);

        handler.removeEngineAt(0);
        QCOMPARE(handler.engines().names(),
                 QStringList({QStringLiteral("External A"), QStringLiteral("Hayanagi")}));
        QCOMPARE(EngineProfileStore::loadEngines().size(), 1);
    }

    /// 詰将棋局面生成パネルには内蔵通常対局エンジンを出さず、既定の内蔵 df-pn を維持すること
    void generatorPanelExcludesBuiltinNormalEngine()
    {
        TsumeshogiGeneratorSettingsPanel panel;
        QVERIFY(panel.isBuiltinEngineSelected());
        QVERIFY(!panel.hasEngines());
        QVERIFY(!panel.selectedEngine().has_value());
    }

    /// エンジン登録なしで対局ウィンドウの条件から内蔵 Hayanagi と実際に対局して初手が指されること
    void playsActualMoveWithBuiltinHayanagiWithoutRegistration()
    {
        QVERIFY(EngineProfileStore::loadEngines().isEmpty());

        // 内蔵プロファイル（"Hayanagi"）へ保存したオプションが、バージョン付き表示名の対局でも反映されることを確認する
        const std::optional<EngineEntry> builtin = BuiltinEngines::hayanagi();
        QVERIFY(builtin.has_value());
        QList<EngineOption> options = BuiltinEngines::defaultOptions(builtin->name, builtin->path);
        for (EngineOption& option : options) {
            if (option.name == QStringLiteral("SlowMover")) option.currentValue = QStringLiteral("80");
        }
        EngineProfileStore::saveOptions(builtin->name, options);

        StartGameDialog dialog;
        // 先手を内蔵 Hayanagi、後手を人間にして、対局開始直後に Hayanagi が初手を指すようにする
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
        QCOMPARE(plan->options.engine(Turn::Black).profileName, QStringLiteral("Hayanagi"));

        MatchHarness harness;
        harness.start(plan->options);
        Usi* engine = harness.engines.engineInSlot(1);
        QVERIFY(engine);
        QCOMPARE(engine->engineName(), expectedDisplay);
        QSignalSpy sent(engine->process(), &EngineProcessManager::commandSent);
        QTRY_VERIFY_WITH_TIMEOUT(harness.sink.records.size() >= 1, 15000);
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
