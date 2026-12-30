/// @file tst_engine_resource_advisor.cpp
/// @brief PC スペック検出・エンジン設定おすすめ提案・上限超過警告の単体・ダイアログ統合テスト

#include <QtTest>

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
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
#include "elidelabel.h"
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

EngineOption makeString(const QString& name, const QString& value)
{
    EngineOption opt;
    opt.name = name;
    opt.type = QString::fromLatin1(EngineOption::kTypeString);
    opt.defaultValue = value;
    opt.currentValue = value;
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

    void defaultProfileReturnsEngineDefaults()
    {
        EngineOption textDefault = makeSpin(QStringLiteral("EvalHash"), QStringLiteral("auto"), QStringLiteral("16"),
                                            QStringLiteral("4096"), QStringLiteral("256"));
        const QList<EngineOption> options = {
            makeSpin(QStringLiteral("Threads"), QStringLiteral("4"), QStringLiteral("1"), QStringLiteral("128"), QStringLiteral("16")),
            makeSpin(QStringLiteral("USI_Hash"), QStringLiteral("1024"), QStringLiteral("1"), QStringLiteral("65536"), QStringLiteral("8192")),
            makeSpin(QStringLiteral("MultiPV"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("10"), QStringLiteral("3")),
            textDefault,
        };
        // PC スペックが分からなくても、エンジンが報告した既定値を返す（数でない既定値と対象外の項目は除く）
        const QList<SystemSpec> specs = {SystemSpec{8, 16, 32768, 24000, QStringLiteral("CPU"), true},
                                         SystemSpec{0, 0, 0, 0, QString(), true}};
        for (const SystemSpec& spec : specs) {
            const auto recs = EngineResourceAdvisor::recommend(spec, options, EngineResourceProfile::Default);
            QCOMPARE(recs.size(), 2);
            QCOMPARE(findRecommended(recs, QStringLiteral("Threads")), 4);
            QCOMPARE(findRecommended(recs, QStringLiteral("USI_Hash")), 1024);
            QCOMPARE(findRecommended(recs, QStringLiteral("MultiPV")), -1);
        }

        // 画面に並べる順と保存の語
        const auto profiles = EngineResourceAdvisor::profiles();
        QCOMPARE(profiles.size(), 4);
        QCOMPARE(profiles.first(), EngineResourceProfile::Default);
        QCOMPARE(profiles.last(), EngineResourceProfile::Performance);
        for (const auto profile : profiles) {
            QCOMPARE(EngineResourceAdvisor::profileFromKey(EngineResourceAdvisor::profileKey(profile)), profile);
            QVERIFY(!EngineResourceAdvisor::profileDescription(profile).isEmpty());
        }
        QCOMPARE(EngineResourceAdvisor::formatOptionValue(OptionResourceKind::MainHash, 4096), QStringLiteral("4096 MB"));
        QCOMPARE(EngineResourceAdvisor::formatOptionValue(OptionResourceKind::Threads, 8), QStringLiteral("8"));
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

        auto* cpuValue = dialog.findChild<QLabel*>(QStringLiteral("cpuSpecValue"));
        auto* cpuDetail = dialog.findChild<QLabel*>(QStringLiteral("cpuSpecDetail"));
        auto* perfButton = dialog.findChild<QPushButton*>(QStringLiteral("resourceProfileButton_performance"));
        auto* applyRecBtn = dialog.findChild<QPushButton*>(QStringLiteral("applyRecommendedButton"));
        auto* threadsNext = dialog.findChild<QLabel*>(QStringLiteral("Threads_recommendationNext"));
        auto* hashNext = dialog.findChild<QLabel*>(QStringLiteral("USI_Hash_recommendationNext"));
        auto* bar = dialog.findChild<QFrame*>(QStringLiteral("engineSettingsChangesBar"));
        auto* dangerPill = dialog.findChild<QLabel*>(QStringLiteral("dangerCountPill"));
        auto* cautionPill = dialog.findChild<QLabel*>(QStringLiteral("cautionCountPill"));
        auto* threadsSpin = dialog.findChild<LongLongSpinBox*>(QStringLiteral("Threads"));
        auto* usiHashSpin = dialog.findChild<LongLongSpinBox*>(QStringLiteral("USI_Hash"));
        auto* hashSpin = dialog.findChild<LongLongSpinBox*>(QStringLiteral("Hash"));
        auto* threadsRow = dialog.findChild<QFrame*>(QStringLiteral("Threads_row"));
        auto* threadsBadge = dialog.findChild<QLabel*>(QStringLiteral("Threads_changeBadge"));
        auto* threadsWarn = dialog.findChild<QLabel*>(QStringLiteral("Threads_warningLabel"));
        auto* buttonBox = dialog.findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"));

        QVERIFY(cpuValue && cpuDetail && perfButton && applyRecBtn && threadsNext && hashNext && bar);
        QVERIFY(dangerPill && cautionPill && threadsSpin && usiHashSpin && hashSpin);
        QVERIFY(threadsRow && threadsBadge && threadsWarn && buttonBox);
        QPushButton* okButton = buttonBox->button(QDialogButtonBox::Ok);

        // PC スペック表示と、変わった項目のない初めの状態
        QVERIFY(cpuValue->text().contains(QStringLiteral("4")));
        QVERIFY(cpuValue->text().contains(QStringLiteral("8")));
        QCOMPARE(cpuDetail->text(), QStringLiteral("Ryzen Test"));
        QVERIFY(!bar->isVisible());
        QCOMPARE(AppTheme::roleOf(threadsRow), AppTheme::Role::OptionRow);
        QCOMPARE(okButton->text(), QStringLiteral("適用"));

        // 用途を「性能重視」へ切り替える → 設定に記憶され、表が「現在 → 適用後」を出す
        perfButton->click();
        QVERIFY(perfButton->isChecked());
        QCOMPARE(EngineDialogSettings::engineResourceProfile(), QStringLiteral("performance"));
        QCOMPARE(threadsNext->text(), QStringLiteral("6"));
        QCOMPARE(hashNext->text(), QStringLiteral("8192 MB"));
        QVERIFY(applyRecBtn->isEnabled());
        QVERIFY(applyRecBtn->text().contains(QStringLiteral("3")));
        if (const QString shotDir = qEnvironmentVariable("SHOGIBOARDQ_DIALOG_SCREENSHOTS"); !shotDir.isEmpty()) {
            QDir().mkpath(shotDir);
            QTest::qWait(30);
            QVERIFY(dialog.grab().save(shotDir + QStringLiteral("/advisor-preview.png")));
        }

        // 「適用」→ 対象欄に入り、変わった行に印が付き、帯に一覧が出る（まだ保存はされない）
        applyRecBtn->click();
        QCOMPARE(threadsSpin->value(), 6LL);
        QCOMPARE(usiHashSpin->value(), 8192LL);
        QCOMPARE(hashSpin->value(), 8192LL);
        QCOMPARE(AppTheme::roleOf(threadsRow), AppTheme::Role::OptionRowChanged);
        QVERIFY(threadsBadge->isVisible());
        QCOMPARE(threadsBadge->text(), QStringLiteral("おすすめで変更"));
        QCOMPARE(AppTheme::roleOf(threadsBadge), AppTheme::Role::ChangeBadge);
        auto* threadsPrevious = dialog.findChild<ElideLabel*>(QStringLiteral("Threads_previousValue"));
        QVERIFY(threadsPrevious && threadsPrevious->isVisible());
        QCOMPARE(threadsPrevious->fullText(), QStringLiteral("変更前: 1"));
        QVERIFY(bar->isVisible());
        QVERIFY(dialog.findChild<QPushButton*>(QStringLiteral("Threads_changeChip"))->isVisible());
        QCOMPARE(okButton->text(), QStringLiteral("適用（3件）"));
        QVERIFY(!applyRecBtn->isEnabled());   // 現在の設定と同じ
        QCOMPARE(threadsNext->text(), QStringLiteral("変更なし"));
        QVERIFY(!dangerPill->isVisible());
        QCOMPARE(EngineProfileStore::loadOptions(m_engineName).at(0).currentValue, QStringLiteral("1"));
        if (const QString shotDir = qEnvironmentVariable("SHOGIBOARDQ_DIALOG_SCREENSHOTS"); !shotDir.isEmpty()) {
            QDir().mkpath(shotDir);
            QTest::qWait(30);
            QVERIFY(dialog.grab().save(shotDir + QStringLiteral("/advisor-applied.png")));
        }

        // 行の「元に戻す」→ その行だけ開いたときの値に戻る
        dialog.findChild<QPushButton*>(QStringLiteral("Threads_revertButton"))->click();
        QCOMPARE(threadsSpin->value(), 1LL);
        QCOMPARE(AppTheme::roleOf(threadsRow), AppTheme::Role::OptionRow);
        QVERIFY(!threadsBadge->isVisible());
        QCOMPARE(okButton->text(), QStringLiteral("適用（2件）"));

        // 「変更した項目だけ表示」→ 変わっていない行を隠す
        auto* onlyChanged = dialog.findChild<QCheckBox*>(QStringLiteral("onlyChangedCheckBox"));
        auto* hashRow = dialog.findChild<QFrame*>(QStringLiteral("USI_Hash_row"));
        QVERIFY(onlyChanged && hashRow);
        onlyChanged->setChecked(true);
        QVERIFY(!threadsRow->isVisible());
        QVERIFY(hashRow->isVisible());
        onlyChanged->setChecked(false);
        QVERIFY(threadsRow->isVisible());

        // 手で入力した行は「手入力で変更」
        threadsSpin->setSpinBoxValue(2);
        QCOMPARE(threadsBadge->text(), QStringLiteral("手入力で変更"));
        QCOMPARE(AppTheme::roleOf(threadsBadge), AppTheme::Role::ChangeBadgeOutline);

        // 「すべて元に戻す」→ 変わった項目がなくなり、帯が隠れる
        dialog.findChild<QPushButton*>(QStringLiteral("revertAllChangesButton"))->click();
        QCOMPARE(threadsSpin->value(), 1LL);
        QCOMPARE(usiHashSpin->value(), 16LL);
        QVERIFY(!bar->isVisible());
        QCOMPARE(okButton->text(), QStringLiteral("適用"));

        // 論理スレッド数を超過させるとリアルタイムで行の下に危険の文、帯に件数が出る
        threadsSpin->setSpinBoxValue(16);
        QVERIFY(threadsWarn->isVisible());
        QCOMPARE(AppTheme::roleOf(threadsWarn), AppTheme::Role::ErrorBanner);
        QVERIFY(bar->isVisible());
        QVERIFY(dangerPill->isVisible());
        if (const QString shotDir = qEnvironmentVariable("SHOGIBOARDQ_DIALOG_SCREENSHOTS"); !shotDir.isEmpty()) {
            QTest::qWait(30);
            QVERIFY(dialog.grab().save(shotDir + QStringLiteral("/advisor-danger.png")));
        }

        // Caution 状態（論理スレッド数と同数）の表示確認
        threadsSpin->setSpinBoxValue(8);
        QCOMPARE(AppTheme::roleOf(threadsWarn), AppTheme::Role::WarningBanner);
        QVERIFY(!dangerPill->isVisible());
        QVERIFY(cautionPill->isVisible());
        threadsSpin->setSpinBoxValue(16);

        // Danger 超過のまま「適用」→ 確認ダイアログで「キャンセル」すると保存されない
        bool sawCancelConfirm = false;
        QTimer::singleShot(30, this, [&sawCancelConfirm]() {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                sawCancelConfirm = true;
                if (auto* cancelBtn = box->button(QMessageBox::Cancel)) cancelBtn->click();
            }
        });
        okButton->click();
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
        okButton->click();
        QVERIFY(sawProceedConfirm);
        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
        QCOMPARE(EngineProfileStore::loadOptions(m_engineName).at(0).currentValue, QStringLiteral("16"));
    }

    void dialogDefaultProfileRestoresEngineDefaults()
    {
        const QList<EngineOption> options = {
            makeSpin(QStringLiteral("Threads"), QStringLiteral("4"), QStringLiteral("1"), QStringLiteral("128"), QStringLiteral("6")),
            makeSpin(QStringLiteral("USI_Hash"), QStringLiteral("1024"), QStringLiteral("1"), QStringLiteral("65536"), QStringLiteral("4096")),
        };
        EngineProfileStore::saveOptions(m_engineName, options);
        EngineDialogSettings::engineResourceProfile.set(QStringLiteral("default"));

        // PC スペックが分からなくても「デフォルト」は使える
        const SystemSpec unknown{0, 0, 0, 0, QString(), true};
        ChangeEngineSettingsDialog dialog(engine(), unknown);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));

        auto* defaultButton = dialog.findChild<QPushButton*>(QStringLiteral("resourceProfileButton_default"));
        auto* applyRecBtn = dialog.findChild<QPushButton*>(QStringLiteral("applyRecommendedButton"));
        auto* threadsBadge = dialog.findChild<QLabel*>(QStringLiteral("Threads_changeBadge"));
        auto* message = dialog.findChild<QLabel*>(QStringLiteral("changesMessage"));
        QVERIFY(defaultButton && applyRecBtn && threadsBadge && message);
        QVERIFY(dialog.findChild<QLabel*>(QStringLiteral("detectedSpecLabel")));
        QVERIFY(defaultButton->isChecked());
        QVERIFY(applyRecBtn->isEnabled());

        applyRecBtn->click();
        QCOMPARE(dialog.findChild<LongLongSpinBox*>(QStringLiteral("Threads"))->value(), 4LL);
        QCOMPARE(dialog.findChild<LongLongSpinBox*>(QStringLiteral("USI_Hash"))->value(), 1024LL);
        QCOMPARE(threadsBadge->text(), QStringLiteral("既定値に戻した"));
        QVERIFY(message->text().contains(QStringLiteral("既定値")));
        QVERIFY(!applyRecBtn->isEnabled());

        // ほかの用途は PC スペックが分からないので算出できない
        dialog.findChild<QPushButton*>(QStringLiteral("resourceProfileButton_balanced"))->click();
        QVERIFY(!applyRecBtn->isEnabled());
        QVERIFY(dialog.findChild<QLabel*>(QStringLiteral("recommendationPreviewLabel"))->isVisible());
    }

    void dialogFitsTextAfterNarrowingAndWidening()
    {
        const QString longName = QStringLiteral("BookEvalBlackLimitForNarrowDialogTest");
        const QList<EngineOption> options = {
            makeSpin(QStringLiteral("Threads"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("128"), QStringLiteral("1")),
            makeSpin(QStringLiteral("USI_Hash"), QStringLiteral("16"), QStringLiteral("1"), QStringLiteral("65536"), QStringLiteral("16")),
            // 名前の長いオプション（名前と札を1行に並べると、入力欄と並べた行がダイアログより広くなる）
            makeSpin(longName, QStringLiteral("0"), QStringLiteral("-99999"), QStringLiteral("99999"), QStringLiteral("-88888")),
            // フォルダを選ぶボタンの文は長い（入力欄の列の下限の幅より広い）
            makeString(QStringLiteral("EvalDir"), QStringLiteral("eval")),
        };
        EngineProfileStore::saveOptions(m_engineName, options);
        const SystemSpec spec{4, 8, 16384, 12000, QStringLiteral("Ryzen Test"), true};
        ChangeEngineSettingsDialog dialog(engine(), spec);
        // 危険の文が1行に収まる広さから始める（2行になる広さだと、書体によっては狭くしても2行のままになる）
        const QSize wide(1600, 800);
        dialog.resize(wide);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));

        // 危険の文と帯の案内が出て、「適用」に件数が付く
        dialog.findChild<LongLongSpinBox*>(QStringLiteral("Threads"))->setSpinBoxValue(16);
        dialog.findChild<LongLongSpinBox*>(longName)->setSpinBoxValue(5);
        auto* warning = dialog.findChild<QLabel*>(QStringLiteral("Threads_warningLabel"));
        auto* message = dialog.findChild<QLabel*>(QStringLiteral("changesMessage"));
        QPushButton* okButton = dialog.findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->button(QDialogButtonBox::Ok);
        QVERIFY(warning && message && okButton);
        QTest::qWait(50);
        const int wideWarning = warning->height();
        const int wideMessage = message->height();

        // 狭くすると文が折り返して高くなり、件数を足した「適用」は切れない
        // （ボタンのスタイルシートの min-width が部品の最小の幅になり、文の幅より優先される）
        dialog.resize(400, 800);
        QTRY_VERIFY(message->height() > wideMessage);
        QVERIFY(warning->height() > wideWarning);
        const auto dialogButtons = dialog.findChild<QDialogButtonBox*>(QStringLiteral("buttonBox"))->buttons();
        for (QAbstractButton* button : dialogButtons) QVERIFY2(button->width() >= button->sizeHint().width(), qPrintable(button->text()));
        const auto evalDirButtons = dialog.findChild<QWidget*>(QStringLiteral("EvalDir_row"))->findChildren<QPushButton*>();
        int pathButtons = 0;
        for (QPushButton* button : evalDirButtons) {
            if (!button->isVisible()) continue;
            ++pathButtons;
            QVERIFY2(button->width() >= button->sizeHint().width(), qPrintable(button->text()));
        }
        QCOMPARE(pathButtons, 1);

        // 狭くしても入力欄の右端は切れず、横にスクロールしない。名前の長い行は札を名前の下へ折り返す
        auto* area = dialog.findChild<QScrollArea*>(QStringLiteral("scrollArea"));
        QVERIFY(area);
        QTRY_VERIFY(area->widget()->width() >= area->widget()->minimumSizeHint().width());
        QVERIFY(!area->horizontalScrollBar()->isVisible());
        auto* longRow = dialog.findChild<QWidget*>(longName + QStringLiteral("_row"));
        auto* longBadge = dialog.findChild<QLabel*>(longName + QStringLiteral("_changeBadge"));
        QVERIFY(longRow && longBadge && longBadge->isVisible());
        QLabel* longTitle = nullptr;
        const auto rowLabels = longRow->findChildren<QLabel*>();
        for (QLabel* label : rowLabels) {
            if (label->text() == longName) longTitle = label;
        }
        QVERIFY(longTitle);
        QVERIFY(longBadge->mapTo(longRow, QPoint()).y() > longTitle->mapTo(longRow, QPoint()).y());
        QVERIFY(longBadge->width() >= longBadge->sizeHint().width());
        // 「元に戻す」と並べても、短い変更前の値は省略しない
        auto* previous = dialog.findChild<ElideLabel*>(longName + QStringLiteral("_previousValue"));
        QVERIFY(previous && previous->isVisible());
        QVERIFY(previous->width() >= previous->fontMetrics().horizontalAdvance(previous->fullText()));

        // 広げ直すと、折り返しで増えた高さが残らない（QLabel::heightForWidth は最小の高さより低い値を返さない）
        dialog.resize(wide);
        QTRY_COMPARE(message->height(), wideMessage);
        QTRY_COMPARE(warning->height(), wideWarning);
    }

    void dialogWidensWhenHiddenRowsReturn()
    {
        // 変えないオプションの名前（切れない1語）がいちばん広い行を作る。「変更した項目だけ表示」で隠れる
        // テストの画面（offscreen は幅800）に収まる幅にする（画面より広い中身は、画面に収まる幅で横にスクロールする）
        const QString wideName = QStringLiteral("UnchangedOptionWithALongNameForTheWidth");
        const QList<EngineOption> options = {
            makeSpin(QStringLiteral("Threads"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("128"), QStringLiteral("1")),
            makeSpin(wideName, QStringLiteral("0"), QStringLiteral("0"), QStringLiteral("10")),
        };
        EngineProfileStore::saveOptions(m_engineName, options);
        const SystemSpec spec{4, 8, 16384, 12000, QStringLiteral("Ryzen Test"), true};
        ChangeEngineSettingsDialog dialog(engine(), spec);
        dialog.resize(1000, 800);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* area = dialog.findChild<QScrollArea*>(QStringLiteral("scrollArea"));
        auto* onlyChanged = dialog.findChild<QCheckBox*>(QStringLiteral("onlyChangedCheckBox"));
        QVERIFY(area && onlyChanged);
        dialog.findChild<LongLongSpinBox*>(QStringLiteral("Threads"))->setSpinBoxValue(2);
        QTest::qWait(50);
        const int allRowsMinimum = area->widget()->minimumSizeHint().width();

        // 変えた項目だけを出すと、名前の長い行が隠れた分だけ狭くできる
        onlyChanged->click();
        QTRY_VERIFY(area->minimumWidth() < allRowsMinimum);
        dialog.resize(300, 800);
        QTRY_VERIFY(area->viewport()->width() < allRowsMinimum);
        QTest::qWait(50);

        // 隠れていた行を出し直すと、行が切れずに横にスクロールしない幅まで広がる
        onlyChanged->click();
        QTRY_VERIFY(area->viewport()->width() >= area->widget()->minimumSizeHint().width());
        QVERIFY(area->widget()->minimumSizeHint().width() >= allRowsMinimum);
        QTRY_VERIFY(!area->horizontalScrollBar()->isVisible());
    }

    void dialogStaysOnScreenWhenOptionsAreWiderThanScreen()
    {
        // 画面より広い行（切れない1語の長い名前）は、ダイアログを画面からはみ出させず、横にスクロールして見せる
        const QString hugeName = QStringLiteral("OptionNameWiderThanTheScreen").repeated(16);
        const QList<EngineOption> options = {
            makeSpin(hugeName, QStringLiteral("0"), QStringLiteral("0"), QStringLiteral("10")),
        };
        EngineProfileStore::saveOptions(m_engineName, options);
        const SystemSpec spec{4, 8, 16384, 12000, QStringLiteral("Ryzen Test"), true};
        ChangeEngineSettingsDialog dialog(engine(), spec);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        auto* area = dialog.findChild<QScrollArea*>(QStringLiteral("scrollArea"));
        QVERIFY(area);
        const int screenWidth = dialog.screen()->availableGeometry().width();
        QVERIFY(area->widget()->minimumSizeHint().width() > screenWidth);
        QTRY_VERIFY(dialog.minimumWidth() <= screenWidth);
        dialog.resize(1, dialog.height());
        QTRY_VERIFY(area->horizontalScrollBar()->isVisible());
        QVERIFY(dialog.width() <= screenWidth);
    }

    void dialogWithoutManagedOptionsShowsGuidance()
    {
        const QList<EngineOption> options = {
            makeSpin(QStringLiteral("MultiPV"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("10")),
        };
        EngineProfileStore::saveOptions(m_engineName, options);

        const SystemSpec spec{4, 8, 16384, 12000, QStringLiteral("SimpleCPU"), true};
        ChangeEngineSettingsDialog dialog(engine(), spec);

        QVERIFY(dialog.findChild<QLabel*>(QStringLiteral("cpuSpecValue")));
        QVERIFY(dialog.findChild<QLabel*>(QStringLiteral("memorySpecValue")));
        QVERIFY(dialog.findChild<QLabel*>(QStringLiteral("noManagedOptionsLabel")));
        QVERIFY(!dialog.findChild<QPushButton*>(QStringLiteral("resourceProfileButton_balanced")));
        QVERIFY(!dialog.findChild<QPushButton*>(QStringLiteral("applyRecommendedButton")));
    }

    void dialogWithFewOptionsKeepsBoxesAtNaturalHeight_data()
    {
        QTest::addColumn<bool>("withOption");
        QTest::newRow("no options") << false;
        QTest::newRow("one option") << true;
    }

    void dialogWithFewOptionsKeepsBoxesAtNaturalHeight()
    {
        // オプションの少ないエンジンでは中身がダイアログより低い。余った高さを、縦に伸びる部品（おすすめ設定の枠・
        // オプションの囲み）が末尾の余白と分け合うと、CPU・メモリの囲みやオプションの囲みが空のまま縦に伸びる
        QFETCH(bool, withOption);
        QList<EngineOption> options;
        if (withOption) {
            options.append(makeSpin(QStringLiteral("MultiPV"), QStringLiteral("1"), QStringLiteral("1"), QStringLiteral("10")));
        }
        EngineProfileStore::saveOptions(m_engineName, options);

        const SystemSpec spec{8, 16, 32768, 22000, QStringLiteral("AMD Ryzen 7 2700X Eight-Core Processor"), true};
        ChangeEngineSettingsDialog dialog(engine(), spec);
        dialog.resize(800, 800);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QTest::qWait(50);

        auto* panel = dialog.findChild<QWidget*>(QStringLiteral("pcSpecAdvisorGroupBox"));
        auto* area = dialog.findChild<QScrollArea*>(QStringLiteral("scrollArea"));
        QVERIFY(panel && area);
        QWidget* content = area->widget();

        // 中身の下に余りがある（余った高さの受け手を確かめる状況になっている）
        QList<QWidget*> boxes{panel};
        const auto groups = content->findChildren<CollapsibleGroupBox*>();
        for (CollapsibleGroupBox* group : groups) boxes.append(group);
        QCOMPARE(boxes.size(), withOption ? 2 : 1);
        int bottom = 0;
        const auto children = content->findChildren<QWidget*>(Qt::FindDirectChildrenOnly);
        for (QWidget* child : children) {
            if (child->isVisible()) bottom = qMax(bottom, child->geometry().bottom());
        }
        QVERIFY2(bottom < area->viewport()->height() - 100, qPrintable(QString::number(bottom)));

        for (QWidget* box : std::as_const(boxes)) {
            const int natural = box->hasHeightForWidth() ? box->heightForWidth(box->width()) : box->sizeHint().height();
            QVERIFY2(box->height() == natural, qPrintable(QStringLiteral("%1: %2 (natural %3)")
                                                              .arg(box->objectName()).arg(box->height()).arg(natural)));
        }
    }

    void collapsibleGroupBoxReleasesHeightAfterExpand()
    {
        CollapsibleGroupBox box(QStringLiteral("基本設定"));
        auto* label = new QLabel(QStringLiteral("line 1"), &box);
        box.contentLayout()->addWidget(label);
        box.resize(300, 120);
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));

        auto* frame = box.findChild<QFrame*>(QStringLiteral("engineOptionContent"));
        QVERIFY(frame);

        // アニメーションの間だけ高さを制限し、終わったら制限を外す（決まった時間を待つと、遅い環境では途中の高さを見る）
        box.setExpanded(false);
        QTRY_VERIFY(!frame->isVisible());
        QCOMPARE(frame->maximumHeight(), QWIDGETSIZE_MAX);
        box.setExpanded(true);
        QVERIFY(frame->maximumHeight() < QWIDGETSIZE_MAX);
        QTRY_COMPARE(frame->maximumHeight(), QWIDGETSIZE_MAX);
        QVERIFY(frame->isVisible());
    }
};

QTEST_MAIN(TestEngineResourceAdvisor)
#include "tst_engine_resource_advisor.moc"
