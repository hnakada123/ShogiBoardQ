/// @file tst_engine_resource_advisor.cpp
/// @brief PC スペック検出・エンジン設定おすすめ提案・上限超過警告の単体・ダイアログ統合テスト

#include <QtTest>

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimer>

#include "apptheme.h"
#include "changeenginesettingsdialog.h"
#include "collapsiblegroupbox.h"
#include "enginedialogsettings.h"
#include "engineprofilestore.h"
#include "engineresourceadvisor.h"
#include "longlongspinbox.h"
#include "settingscommon.h"
#include "systemspec.h"

namespace {

EngineOption makeSpin(const QString& name,
                      const QString& defVal,
                      const QString& minVal,
                      const QString& maxVal,
                      const QString& curVal = QString())
{
    EngineOption opt;
    opt.name = name;
    opt.type = QString::fromLatin1(EngineOption::kTypeSpin);
    opt.defaultValue = defVal;
    opt.min = minVal;
    opt.max = maxVal;
    opt.currentValue = curVal.isEmpty() ? defVal : curVal;
    return opt;
}

EngineOption makeCheck(const QString& name, bool value)
{
    EngineOption opt;
    opt.name = name;
    opt.type = QString::fromLatin1(EngineOption::kTypeCheck);
    opt.defaultValue = value ? QStringLiteral("true") : QStringLiteral("false");
    opt.currentValue = opt.defaultValue;
    return opt;
}

qint64 findRecommended(const QList<OptionRecommendation>& list, const QString& name)
{
    for (const auto& rec : list) {
        if (rec.optionName == name) return rec.recommendedValue;
    }
    return -1;
}

} // namespace

class TestEngineResourceAdvisor : public QObject
{
    Q_OBJECT

    QTemporaryDir m_config;
    const QString m_engineName = QStringLiteral("AdvisorTestEngine");

    EngineEntry engine() const { return {m_engineName, QString(), QStringLiteral("TestAuthor")}; }

private slots:
    void initTestCase()
    {
        QVERIFY(m_config.isValid());
        qputenv("XDG_CONFIG_HOME", m_config.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_config.path().toUtf8());
        QCoreApplication::setApplicationName(QStringLiteral("EngineResourceAdvisorTest"));
    }

    void init()
    {
        QSettings settings(SettingsCommon::settingsFilePath(), QSettings::IniFormat);
        settings.clear();
        settings.sync();
    }

    // ============================================================
    // 1. SystemSpecDetector: Linux パーサと実機スモークテスト
    // ============================================================

    void parseLinuxCpuInfo_x86Smt()
    {
        const QString sample = QStringLiteral(
            "processor\t: 0\n"
            "model name\t: AMD Ryzen 7 7840U\n"
            "physical id\t: 0\n"
            "core id\t\t: 0\n"
            "cpu cores\t: 2\n"
            "\n"
            "processor\t: 1\n"
            "model name\t: AMD Ryzen 7 7840U\n"
            "physical id\t: 0\n"
            "core id\t\t: 0\n"
            "cpu cores\t: 2\n"
            "\n"
            "processor\t: 2\n"
            "model name\t: AMD Ryzen 7 7840U\n"
            "physical id\t: 0\n"
            "core id\t\t: 1\n"
            "cpu cores\t: 2\n"
            "\n"
            "processor\t: 3\n"
            "model name\t: AMD Ryzen 7 7840U\n"
            "physical id\t: 0\n"
            "core id\t\t: 1\n"
            "cpu cores\t: 2\n");

        const auto res = SystemSpecDetector::parseLinuxCpuInfo(sample);
        QCOMPARE(res.physicalCores, 2);
        QCOMPARE(res.cpuModel, QStringLiteral("AMD Ryzen 7 7840U"));
    }

    void parseLinuxCpuInfo_armFallbackAndEmpty()
    {
        const QString armSample = QStringLiteral(
            "processor\t: 0\n"
            "Hardware\t: Raspberry Pi 5\n"
            "Model\t\t: Raspberry Pi 5 Model B\n");
        const auto arm = SystemSpecDetector::parseLinuxCpuInfo(armSample);
        QCOMPARE(arm.physicalCores, 0);
        QCOMPARE(arm.cpuModel, QStringLiteral("Raspberry Pi 5"));

        const auto empty = SystemSpecDetector::parseLinuxCpuInfo(QString());
        QCOMPARE(empty.physicalCores, 0);
        QVERIFY(empty.cpuModel.isEmpty());
    }

    void parseLinuxMemInfo_availableAndFallback()
    {
        const QString sample = QStringLiteral(
            "MemTotal:       32768000 kB\n"
            "MemFree:         4096000 kB\n"
            "MemAvailable:   16384000 kB\n");
        const auto res = SystemSpecDetector::parseLinuxMemInfo(sample);
        QCOMPARE(res.totalMemoryMb, 32000);
        QCOMPARE(res.availableMemoryMb, 16000);

        const QString legacy = QStringLiteral(
            "MemTotal:        8388608 kB\n"
            "MemFree:         1048576 kB\n"
            "Buffers:          524288 kB\n"
            "Cached:          1572864 kB\n");
        const auto legacyRes = SystemSpecDetector::parseLinuxMemInfo(legacy);
        QCOMPARE(legacyRes.totalMemoryMb, 8192);
        QCOMPARE(legacyRes.availableMemoryMb, 3072);
    }

    void detectSmokeTest()
    {
        const SystemSpec spec = SystemSpecDetector::detect();
        QVERIFY(spec.logicalThreads >= 0);
        QVERIFY(spec.physicalCores >= 0);
        if (spec.logicalThreads > 0) {
            QVERIFY(spec.physicalCores <= spec.logicalThreads);
        }
        QVERIFY(spec.totalMemoryMb >= 0);
        QVERIFY(spec.availableMemoryMb >= 0);
        if (spec.totalMemoryMb > 0) {
            QVERIFY(spec.availableMemoryMb <= spec.totalMemoryMb);
        }
    }

    // ============================================================
    // 2. EngineResourceAdvisor: オプション分類・推奨算出・不変条件
    // ============================================================

    void classifyOptions()
    {
        QCOMPARE(EngineResourceAdvisor::classifyOption(makeSpin(QStringLiteral("Threads"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("128"))),
                 OptionResourceKind::Threads);
        QCOMPARE(EngineResourceAdvisor::classifyOption(makeSpin(QStringLiteral("USI_Threads"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("64"))),
                 OptionResourceKind::Threads);
        QCOMPARE(EngineResourceAdvisor::classifyOption(makeSpin(QStringLiteral("USI_Hash"), QStringLiteral("16"), QStringLiteral("1"), QStringLiteral("65536"))),
                 OptionResourceKind::MainHash);
        QCOMPARE(EngineResourceAdvisor::classifyOption(makeSpin(QStringLiteral("Hash"), QStringLiteral("16"), QStringLiteral("1"), QStringLiteral("65536"))),
                 OptionResourceKind::MainHash);
        QCOMPARE(EngineResourceAdvisor::classifyOption(makeSpin(QStringLiteral("EvalHash"), QStringLiteral("128"), QStringLiteral("16"), QStringLiteral("4096"))),
                 OptionResourceKind::AuxHash);
        QCOMPARE(EngineResourceAdvisor::classifyOption(makeSpin(QStringLiteral("MultiPV"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("10"))),
                 OptionResourceKind::None);
        // spin 型以外は同名でも対象外
        QCOMPARE(EngineResourceAdvisor::classifyOption(makeCheck(QStringLiteral("Threads"), true)),
                 OptionResourceKind::None);
    }

    void recommendationsMatchProfilesAndAreAlwaysSafe_data()
    {
        QTest::addColumn<int>("physicalCores");
        QTest::addColumn<int>("logicalThreads");
        QTest::addColumn<qint64>("totalMb");
        QTest::addColumn<qint64>("availMb");
        QTest::addColumn<bool>("is64Bit");
        QTest::addColumn<int>("expLightT");
        QTest::addColumn<int>("expBalT");
        QTest::addColumn<int>("expPerfT");
        QTest::addColumn<qint64>("expLightH");
        QTest::addColumn<qint64>("expBalH");
        QTest::addColumn<qint64>("expPerfH");

        QTest::newRow("2C4T_4GB")    << 2  << 4  << 4096LL  << 3000LL  << true  << 1 << 2  << 3  << 256LL  << 512LL  << 1024LL;
        QTest::newRow("4C8T_16GB")   << 4  << 8  << 16384LL << 12000LL << true  << 2 << 4  << 6  << 1024LL << 2048LL << 8192LL;
        QTest::newRow("8C8T_16GB")   << 8  << 8  << 16384LL << 12000LL << true  << 3 << 6  << 7  << 1024LL << 2048LL << 8192LL;
        QTest::newRow("8C16T_32GB")  << 8  << 16 << 32768LL << 24000LL << true  << 4 << 8  << 14 << 2048LL << 4096LL << 16384LL;
        QTest::newRow("16C32T_64GB") << 16 << 32 << 65536LL << 50000LL << true  << 8 << 16 << 30 << 4096LL << 8192LL << 16384LL;
        QTest::newRow("1C1T_2GB")    << 1  << 1  << 2048LL  << 1200LL  << true  << 1 << 1  << 1  << 128LL  << 256LL  << 256LL;
        QTest::newRow("32bit_16GB")  << 4  << 8  << 16384LL << 12000LL << false << 2 << 4  << 6  << 1024LL << 1024LL << 1024LL;
    }

    void recommendationsMatchProfilesAndAreAlwaysSafe()
    {
        QFETCH(int, physicalCores);
        QFETCH(int, logicalThreads);
        QFETCH(qint64, totalMb);
        QFETCH(qint64, availMb);
        QFETCH(bool, is64Bit);
        QFETCH(int, expLightT);
        QFETCH(int, expBalT);
        QFETCH(int, expPerfT);
        QFETCH(qint64, expLightH);
        QFETCH(qint64, expBalH);
        QFETCH(qint64, expPerfH);

        const SystemSpec spec{physicalCores, logicalThreads, totalMb, availMb, QStringLiteral("CPU"), is64Bit};
        const QList<EngineOption> options = {
            makeSpin(QStringLiteral("Threads"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("512")),
            makeSpin(QStringLiteral("USI_Hash"), QStringLiteral("16"), QStringLiteral("1"), QStringLiteral("1048576")),
        };

        const auto light = EngineResourceAdvisor::recommend(spec, options, EngineResourceProfile::Light);
        const auto balanced = EngineResourceAdvisor::recommend(spec, options, EngineResourceProfile::Balanced);
        const auto perf = EngineResourceAdvisor::recommend(spec, options, EngineResourceProfile::Performance);

        QCOMPARE(findRecommended(light, QStringLiteral("Threads")), expLightT);
        QCOMPARE(findRecommended(balanced, QStringLiteral("Threads")), expBalT);
        QCOMPARE(findRecommended(perf, QStringLiteral("Threads")), expPerfT);

        QCOMPARE(findRecommended(light, QStringLiteral("USI_Hash")), expLightH);
        QCOMPARE(findRecommended(balanced, QStringLiteral("USI_Hash")), expBalH);
        QCOMPARE(findRecommended(perf, QStringLiteral("USI_Hash")), expPerfH);

        // どのプロファイルの推奨値を適用しても、直後に警告が出ない不変条件を確認
        for (const auto& recs : {light, balanced, perf}) {
            QHash<QString, qint64> values;
            for (const auto& rec : recs) values.insert(rec.optionName, rec.recommendedValue);
            const auto assessment = EngineResourceAdvisor::evaluate(spec, options, values, false);
            QCOMPARE(assessment.maxSeverity, ResourceSeverity::Ok);
            QVERIFY(assessment.summaryFindings.isEmpty());
        }
    }

    void recommendationsRespectClampsAndLowAvailableMemoryAndMissingSpec()
    {
        // エンジン上限 (Threads max 4, Hash max 512) にクランプされる
        const SystemSpec bigSpec{16, 32, 65536, 50000, QStringLiteral("BigCPU"), true};
        const QList<EngineOption> clampedOptions = {
            makeSpin(QStringLiteral("Threads"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("4")),
            makeSpin(QStringLiteral("USI_Hash"), QStringLiteral("16"), QStringLiteral("16"), QStringLiteral("512")),
        };
        const auto clamped = EngineResourceAdvisor::recommend(bigSpec, clampedOptions, EngineResourceProfile::Performance);
        QCOMPARE(findRecommended(clamped, QStringLiteral("Threads")), 4);
        QCOMPARE(findRecommended(clamped, QStringLiteral("USI_Hash")), 512);

        // 空きメモリが逼迫しているときは空きメモリ基準で抑えられる
        const SystemSpec tightAvailSpec{8, 16, 32768, 1500, QStringLiteral("TightCPU"), true};
        const QList<EngineOption> stdOptions = {
            makeSpin(QStringLiteral("Threads"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("128")),
            makeSpin(QStringLiteral("USI_Hash"), QStringLiteral("16"), QStringLiteral("1"), QStringLiteral("65536")),
            makeSpin(QStringLiteral("EvalHash"), QStringLiteral("128"), QStringLiteral("16"), QStringLiteral("4096")),
        };
        const auto tight = EngineResourceAdvisor::recommend(tightAvailSpec, stdOptions, EngineResourceProfile::Performance);
        QHash<QString, qint64> tightValues;
        for (const auto& rec : tight) tightValues.insert(rec.optionName, rec.recommendedValue);
        QVERIFY(tightValues.value(QStringLiteral("USI_Hash")) <= 1024);
        QCOMPARE(EngineResourceAdvisor::evaluate(tightAvailSpec, stdOptions, tightValues, false).maxSeverity,
                 ResourceSeverity::Ok);

        // スペック検出不能 (すべて 0) のときは空リスト・警告なし
        const SystemSpec unknownSpec{0, 0, 0, 0, QString(), true};
        QVERIFY(EngineResourceAdvisor::recommend(unknownSpec, stdOptions, EngineResourceProfile::Balanced).isEmpty());
        QCOMPARE(EngineResourceAdvisor::evaluate(unknownSpec, stdOptions, {{QStringLiteral("Threads"), 999}}).maxSeverity,
                 ResourceSeverity::Ok);
    }

    // ============================================================
    // 3. EngineResourceAdvisor: 上限超過・注意警告の診断
    // ============================================================

    void evaluateThresholdsAndAliases()
    {
        const SystemSpec spec{4, 8, 16384, 10000, QStringLiteral("TestCPU"), true};
        const QList<EngineOption> options = {
            makeSpin(QStringLiteral("Threads"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("128")),
            makeSpin(QStringLiteral("Hash"), QStringLiteral("16"), QStringLiteral("1"), QStringLiteral("65536")),
            makeSpin(QStringLiteral("USI_Hash"), QStringLiteral("16"), QStringLiteral("1"), QStringLiteral("65536")),
            makeSpin(QStringLiteral("EvalHash"), QStringLiteral("128"), QStringLiteral("16"), QStringLiteral("4096")),
        };

        // 正常範囲 + Hash/USI_Hash 一致（二重加算されない: 2048 + 128 = 2176 MB）
        {
            const QHash<QString, qint64> vals{
                {QStringLiteral("Threads"), 4},
                {QStringLiteral("Hash"), 2048},
                {QStringLiteral("USI_Hash"), 2048},
                {QStringLiteral("EvalHash"), 128},
            };
            const auto res = EngineResourceAdvisor::evaluate(spec, options, vals);
            QCOMPARE(res.maxSeverity, ResourceSeverity::Ok);
            QCOMPARE(res.estimatedHashMb, 2176);
        }

        // Hash と USI_Hash が食い違っている → Caution
        {
            const QHash<QString, qint64> vals{
                {QStringLiteral("Threads"), 4},
                {QStringLiteral("Hash"), 1024},
                {QStringLiteral("USI_Hash"), 2048},
                {QStringLiteral("EvalHash"), 128},
            };
            const auto res = EngineResourceAdvisor::evaluate(spec, options, vals);
            QCOMPARE(res.maxSeverity, ResourceSeverity::Caution);
            QVERIFY(res.optionFindings.contains(QStringLiteral("Hash")));
            QVERIFY(res.optionFindings.contains(QStringLiteral("USI_Hash")));
        }

        // Threads == 論理スレッド数 → Caution
        {
            const QHash<QString, qint64> vals{
                {QStringLiteral("Threads"), 8},
                {QStringLiteral("Hash"), 1024},
                {QStringLiteral("USI_Hash"), 1024},
                {QStringLiteral("EvalHash"), 128},
            };
            const auto res = EngineResourceAdvisor::evaluate(spec, options, vals, true);
            QCOMPARE(res.maxSeverity, ResourceSeverity::Caution);
            QCOMPARE(res.optionFindings.value(QStringLiteral("Threads")).severity, ResourceSeverity::Caution);
        }

        // Threads > 論理スレッド数 → Danger
        {
            const QHash<QString, qint64> vals{
                {QStringLiteral("Threads"), 12},
                {QStringLiteral("Hash"), 1024},
                {QStringLiteral("USI_Hash"), 1024},
                {QStringLiteral("EvalHash"), 128},
            };
            const auto res = EngineResourceAdvisor::evaluate(spec, options, vals);
            QCOMPARE(res.maxSeverity, ResourceSeverity::Danger);
            QCOMPARE(res.optionFindings.value(QStringLiteral("Threads")).severity, ResourceSeverity::Danger);
        }

        // Hash 50% 超 (9000 MB / 16384 MB) → Caution
        {
            const QHash<QString, qint64> vals{
                {QStringLiteral("Threads"), 4},
                {QStringLiteral("Hash"), 9000},
                {QStringLiteral("USI_Hash"), 9000},
                {QStringLiteral("EvalHash"), 128},
            };
            const auto res = EngineResourceAdvisor::evaluate(spec, options, vals);
            QCOMPARE(res.maxSeverity, ResourceSeverity::Caution);
        }

        // Hash 75% 超 (13000 MB / 16384 MB) → Danger
        {
            const QHash<QString, qint64> vals{
                {QStringLiteral("Threads"), 4},
                {QStringLiteral("Hash"), 13000},
                {QStringLiteral("USI_Hash"), 13000},
                {QStringLiteral("EvalHash"), 128},
            };
            const auto res = EngineResourceAdvisor::evaluate(spec, options, vals);
            QCOMPARE(res.maxSeverity, ResourceSeverity::Danger);
            QCOMPARE(res.optionFindings.value(QStringLiteral("USI_Hash")).severity, ResourceSeverity::Danger);
        }

        // Hash >= 総メモリ (20000 MB / 16384 MB) → Danger
        {
            const QHash<QString, qint64> vals{
                {QStringLiteral("Threads"), 4},
                {QStringLiteral("Hash"), 20000},
                {QStringLiteral("USI_Hash"), 20000},
                {QStringLiteral("EvalHash"), 128},
            };
            const auto res = EngineResourceAdvisor::evaluate(spec, options, vals);
            QCOMPARE(res.maxSeverity, ResourceSeverity::Danger);
        }
    }

    // ============================================================
    // 4. LongLongSpinBox シグナルとリアルタイム入力
    // ============================================================

    void longLongSpinBoxSignals()
    {
        LongLongSpinBox spin;
        spin.setSpinBoxRange(16, 65536);
        spin.setSpinBoxValue(32);

        QSignalSpy spy(&spin, &LongLongSpinBox::valueChanged);
        spin.setSpinBoxValue(64);
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.last().at(0).toLongLong(), 64LL);

        // 同じ値では二重通知しない
        spin.setSpinBoxValue(64);
        QCOMPARE(spy.count(), 1);

        // 範囲内の直接テキスト編集でリアルタイム通知される
        auto* edit = spin.findChild<QLineEdit*>();
        QVERIFY(edit);
        edit->setText(QStringLiteral("4096"));
        QCOMPARE(spin.value(), 4096LL);
        QCOMPARE(spy.count(), 2);

        // 範囲未満の途中入力 "4" ではクラッシュやクランプ書き換えを起こさず、commitEditing で下限へ確定
        edit->setText(QStringLiteral("4"));
        QCOMPARE(edit->text(), QStringLiteral("4"));
        spin.commitEditing();
        QCOMPARE(spin.value(), 16LL);
        QCOMPARE(edit->text(), QStringLiteral("16"));
    }

    // ============================================================
    // 5. ChangeEngineSettingsDialog 統合テスト
    // ============================================================

    void dialogRecommendationAndLiveWarningsAndConfirmation()
    {
        const QList<EngineOption> options = {
            makeSpin(QStringLiteral("Threads"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("128"), QStringLiteral("1")),
            makeSpin(QStringLiteral("USI_Hash"), QStringLiteral("16"), QStringLiteral("1"), QStringLiteral("65536"), QStringLiteral("16")),
            makeSpin(QStringLiteral("Hash"), QStringLiteral("16"), QStringLiteral("1"), QStringLiteral("65536"), QStringLiteral("16")),
        };
        EngineProfileStore::saveOptions(m_engineName, options);

        const SystemSpec spec{4, 8, 16384, 12000, QStringLiteral("Ryzen Test"), true};
        ChangeEngineSettingsDialog dialog(engine(), spec);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));

        auto* specLabel = dialog.findChild<QLabel*>(QStringLiteral("detectedSpecLabel"));
        auto* profileCombo = dialog.findChild<QComboBox*>(QStringLiteral("resourceProfileComboBox"));
        auto* applyRecBtn = dialog.findChild<QPushButton*>(QStringLiteral("applyRecommendedButton"));
        auto* previewLabel = dialog.findChild<QLabel*>(QStringLiteral("recommendationPreviewLabel"));
        auto* banner = dialog.findChild<QLabel*>(QStringLiteral("resourceWarningBanner"));
        auto* threadsSpin = dialog.findChild<LongLongSpinBox*>(QStringLiteral("Threads"));
        auto* usiHashSpin = dialog.findChild<LongLongSpinBox*>(QStringLiteral("USI_Hash"));
        auto* hashSpin = dialog.findChild<LongLongSpinBox*>(QStringLiteral("Hash"));
        auto* threadsWarn = dialog.findChild<QLabel*>(QStringLiteral("Threads_warningLabel"));
        auto* buttonBox = dialog.findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));

        QVERIFY(specLabel && profileCombo && applyRecBtn && previewLabel && banner);
        QVERIFY(threadsSpin && usiHashSpin && hashSpin && threadsWarn && buttonBox);

        // PC スペック表示
        QVERIFY(specLabel->text().contains(QStringLiteral("Ryzen Test")));
        QVERIFY(specLabel->text().contains(QStringLiteral("4")));
        QVERIFY(specLabel->text().contains(QStringLiteral("8")));
        QVERIFY(!banner->isVisible());

        // 用途プリセットを「性能重視」へ切替 → 設定に記憶されプレビューが更新される
        const int perfIndex = profileCombo->findData(QStringLiteral("performance"));
        QVERIFY(perfIndex >= 0);
        profileCombo->setCurrentIndex(perfIndex);
        QCOMPARE(EngineDialogSettings::engineResourceProfile(), QStringLiteral("performance"));
        QVERIFY(previewLabel->text().contains(QStringLiteral("Threads = 6")));
        QVERIFY(previewLabel->text().contains(QStringLiteral("8192")));

        // 「おすすめ設定を適用」クリック → 全対象欄に反映（まだ保存はされない）
        applyRecBtn->click();
        QCOMPARE(threadsSpin->value(), 6LL);
        QCOMPARE(usiHashSpin->value(), 8192LL);
        QCOMPARE(hashSpin->value(), 8192LL);
        QVERIFY(!banner->isVisible());
        QCOMPARE(EngineProfileStore::loadOptions(m_engineName).at(0).currentValue, QStringLiteral("1"));

        // 論理スレッド数を超過させるとリアルタイムで Danger バナー＋インライン警告が出る
        threadsSpin->setSpinBoxValue(16);
        QVERIFY(banner->isVisible());
        QCOMPARE(AppTheme::roleOf(banner), AppTheme::Role::ErrorBanner);
        QVERIFY(threadsWarn->isVisible());
        QCOMPARE(AppTheme::roleOf(threadsWarn), AppTheme::Role::ErrorBoldText);
        if (const QString shotDir = qEnvironmentVariable("SHOGIBOARDQ_DIALOG_SCREENSHOTS"); !shotDir.isEmpty()) {
            QDir().mkpath(shotDir);
            QTest::qWait(30);
            QVERIFY(dialog.grab().save(shotDir + QStringLiteral("/advisor-danger.png")));
        }

        // Caution 状態（論理スレッド数と同数）の表示確認
        threadsSpin->setSpinBoxValue(8);
        QVERIFY(banner->isVisible());
        QCOMPARE(AppTheme::roleOf(banner), AppTheme::Role::WarningBanner);
        QCOMPARE(AppTheme::roleOf(threadsWarn), AppTheme::Role::WarningBoldText);
        if (const QString shotDir = qEnvironmentVariable("SHOGIBOARDQ_DIALOG_SCREENSHOTS"); !shotDir.isEmpty()) {
            QTest::qWait(30);
            QVERIFY(dialog.grab().save(shotDir + QStringLiteral("/advisor-caution.png")));
        }
        threadsSpin->setSpinBoxValue(16);

        // Danger 超過のまま「適用」→ 確認ダイアログで「キャンセル」すると保存されない
        bool sawCancelConfirm = false;
        QTimer::singleShot(30, this, [&sawCancelConfirm]() {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                sawCancelConfirm = true;
                if (auto* cancelBtn = box->button(QMessageBox::Cancel)) cancelBtn->click();
            }
        });
        buttonBox->button(QDialogButtonBox::Ok)->click();
        QVERIFY(sawCancelConfirm);
        QVERIFY(dialog.isVisible());
        QCOMPARE(EngineProfileStore::loadOptions(m_engineName).at(0).currentValue, QStringLiteral("1"));

        // Danger 超過のまま「適用」→ 確認ダイアログで「このまま適用」すると保存されて閉じる
        bool sawProceedConfirm = false;
        QTimer::singleShot(30, this, [&sawProceedConfirm]() {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                sawProceedConfirm = true;
                if (auto* yesBtn = box->button(QMessageBox::Yes)) yesBtn->click();
            }
        });
        buttonBox->button(QDialogButtonBox::Ok)->click();
        QVERIFY(sawProceedConfirm);
        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
        QCOMPARE(EngineProfileStore::loadOptions(m_engineName).at(0).currentValue, QStringLiteral("16"));
    }

    void dialogWithoutManagedOptionsShowsGuidance()
    {
        const QList<EngineOption> options = {
            makeSpin(QStringLiteral("MultiPV"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("10")),
        };
        EngineProfileStore::saveOptions(m_engineName, options);

        const SystemSpec spec{4, 8, 16384, 12000, QStringLiteral("SimpleCPU"), true};
        ChangeEngineSettingsDialog dialog(engine(), spec);

        QVERIFY(dialog.findChild<QLabel*>(QStringLiteral("detectedSpecLabel")));
        QVERIFY(dialog.findChild<QLabel*>(QStringLiteral("noManagedOptionsLabel")));
        QVERIFY(!dialog.findChild<QComboBox*>(QStringLiteral("resourceProfileComboBox")));
        QVERIFY(!dialog.findChild<QPushButton*>(QStringLiteral("applyRecommendedButton")));
    }

    void collapsibleGroupBoxReleasesHeightAfterExpand()
    {
        CollapsibleGroupBox box(QStringLiteral("基本設定"));
        auto* label = new QLabel(QStringLiteral("line 1"), &box);
        box.contentLayout()->addWidget(label);
        box.resize(300, 120);
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));

        box.setExpanded(false);
        QTest::qWait(260);
        box.setExpanded(true);
        QTest::qWait(260);

        auto* frame = box.findChild<QFrame*>(QStringLiteral("engineOptionContent"));
        QVERIFY(frame);
        QCOMPARE(frame->maximumHeight(), QWIDGETSIZE_MAX);
    }
};

QTEST_MAIN(TestEngineResourceAdvisor)
#include "tst_engine_resource_advisor.moc"
