/// @file tst_engine_strength_preset.cpp
/// @brief 対局開始画面の段級位（強さ）プリセット判定・USIオプション上書き・UI保存復元の単体テスト

#include <QtTest>

#include "applicationfonts.h"
#include "applicationtranslations.h"
#include "appsettings.h"
#include "engineoption.h"
#include "engineprofilestore.h"
#include "enginestrengthpreset.h"
#include "gamesettings.h"
#include "gamestartoptionsbuilder.h"
#include "settingscommon.h"
#include "startgamedialog.h"
#include "usiprotocolmachine.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSpinBox>
#include <QTemporaryDir>
#include <variant>

namespace {

QList<EngineOption> makeDanKyuEngineOptions(int minStrength = -15, int maxStrength = 6)
{
    EngineOption limitOpt;
    limitOpt.name = QStringLiteral("USI_LimitStrength");
    limitOpt.type = QStringLiteral("check");
    limitOpt.defaultValue = QStringLiteral("false");
    limitOpt.currentValue = QStringLiteral("false");

    EngineOption strengthOpt;
    strengthOpt.name = QStringLiteral("USI_Strength");
    strengthOpt.type = QStringLiteral("spin");
    strengthOpt.min = QString::number(minStrength);
    strengthOpt.max = QString::number(maxStrength);
    strengthOpt.defaultValue = QString::number(maxStrength);
    strengthOpt.currentValue = QString::number(maxStrength);

    EngineOption threadsOpt;
    threadsOpt.name = QStringLiteral("Threads");
    threadsOpt.type = QStringLiteral("spin");
    threadsOpt.min = QStringLiteral("1");
    threadsOpt.max = QStringLiteral("64");
    threadsOpt.defaultValue = QStringLiteral("2");
    threadsOpt.currentValue = QStringLiteral("4");

    return {limitOpt, strengthOpt, threadsOpt};
}

template<typename T>
T* findWidget(QWidget& root, const char* name)
{
    auto* w = root.findChild<T*>(QLatin1String(name));
    Q_ASSERT(w);
    return w;
}

} // namespace

class TestEngineStrengthPreset : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_configDir;

private slots:
    void initTestCase()
    {
        QVERIFY(m_configDir.isValid());
        qputenv("XDG_CONFIG_HOME", m_configDir.path().toUtf8());
        qputenv("SHOGIBOARDQ_CONFIG_HOME", m_configDir.path().toUtf8());
        QCoreApplication::setApplicationName(QStringLiteral("EngineStrengthPresetTest"));
    }

    void init()
    {
        QVERIFY(SettingsCommon::resetAllSettings());
    }

    void inspectAndSessionOptionsMapping()
    {
        const QList<EngineOption> options = makeDanKyuEngineOptions(-15, 6);
        const EngineStrengthPreset::Capability cap = EngineStrengthPreset::inspect(options);
        QVERIFY(cap.supported);
        QCOMPARE(cap.minStrength, -15);
        QCOMPARE(cap.maxStrength, 6);

        const QList<EngineStrengthPreset::Item> list = EngineStrengthPreset::items(cap);
        // "" + "max" + 6段..1段 (6) + 1級..15級 (15) = 23 項目（0 は存在しない）
        QCOMPARE(list.size(), 23);
        QCOMPARE(list.at(0).id, QString());
        QVERIFY(list.at(0).shortLabel.isEmpty());
        QCOMPARE(list.at(1).id, QStringLiteral("max"));
        QCOMPARE(list.at(2).id, QStringLiteral("6d"));
        QCOMPARE(list.at(7).id, QStringLiteral("1d"));
        QCOMPARE(list.at(8).id, QStringLiteral("1k"));
        QCOMPARE(list.at(22).id, QStringLiteral("15k"));

        QCOMPARE(EngineStrengthPreset::parseDanKyuValue(QStringLiteral("6d"), cap), std::optional<int>(6));
        QCOMPARE(EngineStrengthPreset::parseDanKyuValue(QStringLiteral("1d"), cap), std::optional<int>(1));
        QCOMPARE(EngineStrengthPreset::parseDanKyuValue(QStringLiteral("1k"), cap), std::optional<int>(-1));
        QCOMPARE(EngineStrengthPreset::parseDanKyuValue(QStringLiteral("15k"), cap), std::optional<int>(-15));
        QVERIFY(!EngineStrengthPreset::parseDanKyuValue(QStringLiteral("0d"), cap).has_value());
        QVERIFY(!EngineStrengthPreset::parseDanKyuValue(QStringLiteral("0k"), cap).has_value());
        QVERIFY(!EngineStrengthPreset::parseDanKyuValue(QStringLiteral("7d"), cap).has_value());
        QVERIFY(!EngineStrengthPreset::parseDanKyuValue(QStringLiteral("16k"), cap).has_value());
        QVERIFY(!EngineStrengthPreset::parseDanKyuValue(QStringLiteral("max"), cap).has_value());

        QVERIFY(EngineStrengthPreset::sessionOptionsFor(QString(), options).isEmpty());

        const auto maxOpts = EngineStrengthPreset::sessionOptionsFor(QStringLiteral("max"), options);
        QCOMPARE(maxOpts.size(), 1);
        QCOMPARE(maxOpts.at(0), qMakePair(QStringLiteral("USI_LimitStrength"), QStringLiteral("false")));

        const auto kyu5Opts = EngineStrengthPreset::sessionOptionsFor(QStringLiteral("5k"), options);
        QCOMPARE(kyu5Opts.size(), 2);
        QCOMPARE(kyu5Opts.at(0), qMakePair(QStringLiteral("USI_LimitStrength"), QStringLiteral("true")));
        QCOMPARE(kyu5Opts.at(1), qMakePair(QStringLiteral("USI_Strength"), QStringLiteral("-5")));

        const auto dan3Opts = EngineStrengthPreset::sessionOptionsFor(QStringLiteral("3d"), options);
        QCOMPARE(dan3Opts.size(), 2);
        QCOMPARE(dan3Opts.at(0), qMakePair(QStringLiteral("USI_LimitStrength"), QStringLiteral("true")));
        QCOMPARE(dan3Opts.at(1), qMakePair(QStringLiteral("USI_Strength"), QStringLiteral("3")));
    }

    void rejectsUnsupportedOrEloScaleEngines()
    {
        // Elo スケール（例: 1320〜3190）のエンジンは段級位プリセット対象外とする
        const QList<EngineOption> eloOpts = makeDanKyuEngineOptions(1320, 3190);
        QVERIFY(!EngineStrengthPreset::inspect(eloOpts).supported);
        QVERIFY(EngineStrengthPreset::items(EngineStrengthPreset::inspect(eloOpts)).isEmpty());

        // USI_LimitStrength が無いエンジンも非対応
        QList<EngineOption> noLimitOpts = makeDanKyuEngineOptions(-15, 6);
        noLimitOpts.removeFirst();
        QVERIFY(!EngineStrengthPreset::inspect(noLimitOpts).supported);
    }

    void usiProtocolMachineDeduplicatesOverriddenLaunchOptions()
    {
        EngineProfileStore::LaunchOptions launch;
        launch.options = {
            {QStringLiteral("USI_LimitStrength"), QStringLiteral("false"), false},
            {QStringLiteral("USI_Strength"), QStringLiteral("6"), false},
            {QStringLiteral("Threads"), QStringLiteral("4"), false},
        };
        launch.ponderEnabled = false;
        launch.sendUnreportedPonder = false;

        UsiProtocolMachine machine;
        machine.setLaunchOptions(launch);
        machine.setSessionOptions({
            {QStringLiteral("USI_LimitStrength"), QStringLiteral("true")},
            {QStringLiteral("USI_Strength"), QStringLiteral("-8")},
        });

        (void)machine.beginStartup(5000, false);
        (void)machine.onProcessStarted();
        (void)machine.onLineReceived(
            QStringLiteral("option name USI_LimitStrength type check default false"), 0);
        (void)machine.onLineReceived(
            QStringLiteral("option name USI_Strength type spin default 6 min -15 max 6"), 0);
        (void)machine.onLineReceived(
            QStringLiteral("option name Threads type spin default 2 min 1 max 64"), 0);
        const UsiEffects effects = machine.onLineReceived(QStringLiteral("usiok"), 0);

        QStringList sentCommands;
        for (const UsiEffect& effect : effects) {
            if (const auto* cmd = std::get_if<UsiEffectSendCommand>(&effect)) {
                sentCommands.append(cmd->command);
            }
        }

        QCOMPARE(sentCommands.count(QStringLiteral("setoption name Threads value 4")), 1);
        QCOMPARE(sentCommands.count(QStringLiteral("setoption name USI_LimitStrength value true")), 1);
        QCOMPARE(sentCommands.count(QStringLiteral("setoption name USI_Strength value -8")), 1);
        QCOMPARE(sentCommands.count(QStringLiteral("setoption name USI_LimitStrength value false")), 0);
        QCOMPARE(sentCommands.count(QStringLiteral("setoption name USI_Strength value 6")), 0);
        QCOMPARE(sentCommands.last(), QStringLiteral("isready"));
    }

    void startGameDialogPersistenceSwapResetAndStartOptions()
    {
        const QString danKyuEngine = QStringLiteral("ShidareTestEngine");
        const QString plainEngine = QStringLiteral("PlainTestEngine");
        EngineProfileStore::saveEngines({
            {danKyuEngine, QStringLiteral("/engines/shidare_test"), {}},
            {plainEngine, QStringLiteral("/engines/plain_test"), {}},
        });
        EngineProfileStore::saveOptions(danKyuEngine, makeDanKyuEngineOptions(-15, 6));

        {
            StartGameDialog dialog;
            auto* player1Combo = findWidget<QComboBox>(dialog, "comboBoxPlayer1");
            auto* player2Combo = findWidget<QComboBox>(dialog, "comboBoxPlayer2");
            auto* strength1Combo = findWidget<QComboBox>(dialog, "comboBoxStrength1");
            auto* strength2Combo = findWidget<QComboBox>(dialog, "comboBoxStrength2");
            auto* summaryLabel = findWidget<QLabel>(dialog, "labelStartSummary");

            // 先手は人間 → 段級位コンボ非表示
            QCOMPARE(player1Combo->currentIndex(), 0);
            QVERIFY(strength1Combo->isHidden());

            // 後手を非対応エンジンに切り替えると段級位コンボは非表示
            const int plainIdx = player2Combo->findText(plainEngine);
            QVERIFY(plainIdx >= 0);
            player2Combo->setCurrentIndex(plainIdx);
            QVERIFY(strength2Combo->isHidden());

            // 対応エンジンに切り替えると段級位コンボが表示される
            const int danKyuIdx = player2Combo->findText(danKyuEngine);
            QVERIFY(danKyuIdx >= 0);
            player2Combo->setCurrentIndex(danKyuIdx);
            QVERIFY(!strength2Combo->isHidden());

            const int kyu5Idx = strength2Combo->findData(QStringLiteral("5k"));
            QVERIFY(kyu5Idx >= 0);
            strength2Combo->setCurrentIndex(kyu5Idx);

            const QString kyu5Short = EngineStrengthPreset::shortLabelForEngine(QStringLiteral("5k"), danKyuEngine);
            QVERIFY(!kyu5Short.isEmpty());
            QVERIFY(summaryLabel->text().contains(kyu5Short));

            // 対局開始オプションへ sessionOptions と対局者名表記が反映され、保存プロファイル自体は不変
            const MatchStartOptions built = GameStartOptionsBuilder::buildStartOptions(dialog.data());
            QCOMPARE(built.engine(Turn::White).sessionOptions.size(), 2);
            QCOMPARE(built.engine(Turn::White).sessionOptions.at(0),
                     qMakePair(QStringLiteral("USI_LimitStrength"), QStringLiteral("true")));
            QCOMPARE(built.engine(Turn::White).sessionOptions.at(1),
                     qMakePair(QStringLiteral("USI_Strength"), QStringLiteral("-5")));
            QVERIFY(built.players.name(Turn::White).contains(kyu5Short));
            QCOMPARE(EngineProfileStore::loadOptions(danKyuEngine).at(0).currentValue, QStringLiteral("false"));

            // 先後入れ替えで強さプリセットも先手側へ移る
            findWidget<QPushButton>(dialog, "pushButtonSwapSides")->click();
            QVERIFY(!strength1Combo->isHidden());
            QCOMPARE(strength1Combo->currentData().toString(), QStringLiteral("5k"));
            QVERIFY(strength2Combo->isHidden());

            findWidget<QSpinBox>(dialog, "byoyomiSec1")->setValue(30);
            findWidget<QDialogButtonBox>(dialog, "buttonBox")->button(QDialogButtonBox::Ok)->click();
        }

        // ダイアログ再オープンで保存値が復元され、既定値リセットで空に戻る
        {
            StartGameDialog reopened;
            auto* strength1Combo = findWidget<QComboBox>(reopened, "comboBoxStrength1");
            auto* strength2Combo = findWidget<QComboBox>(reopened, "comboBoxStrength2");
            QVERIFY(!strength1Combo->isHidden());
            QCOMPARE(strength1Combo->currentData().toString(), QStringLiteral("5k"));

            findWidget<QPushButton>(reopened, "pushButtonResetToDefault")->click();
            QVERIFY(strength1Combo->isHidden());
            QVERIFY(!strength2Combo->isHidden());
            QCOMPARE(strength2Combo->currentData().toString(), QString());
        }
    }

    /// 環境変数 SHOGIBOARDQ_GUIDE_SHOTS_OUT 指定時のみ、公開ガイド用 4 言語スクリーンショットを撮影する
    void captureGuideScreenshotsIfRequested()
    {
        const QString outDir = qEnvironmentVariable("SHOGIBOARDQ_GUIDE_SHOTS_OUT");
        if (outDir.isEmpty()) return;

        const QString lang = qEnvironmentVariable("SHOGIBOARDQ_GUIDE_SHOTS_LANG", QStringLiteral("ja_JP"));
        AppSettings::language.set(lang);
        QLocale::setDefault(QLocale(lang));
        ApplicationTranslations translations(QStringLiteral(TRANSLATION_DIR));
        ApplicationFonts::initialize(AppSettings::uiFontFamily(), translations.language());

        GameSettings::startGameDialogFontSize.set(10);
        GameSettings::StartGame::player1.basicTimeMinutes.set(10);
        GameSettings::StartGame::player1.byoyomiSec.set(30);

        const QString engineName = QStringLiteral("Shidare 1.0.10");
        EngineProfileStore::saveEngines({{engineName, QStringLiteral("/engines/shidare"), {}}});
        EngineProfileStore::saveOptions(engineName, makeDanKyuEngineOptions(-15, 6));

        QVERIFY(QDir().mkpath(outDir));
        StartGameDialog dialog;
        auto* player2Combo = findWidget<QComboBox>(dialog, "comboBoxPlayer2");
        auto* strength2Combo = findWidget<QComboBox>(dialog, "comboBoxStrength2");
        const int engIdx = player2Combo->findText(engineName);
        QVERIFY(engIdx >= 0);
        player2Combo->setCurrentIndex(engIdx);
        const int kyu5Idx = strength2Combo->findData(QStringLiteral("5k"));
        QVERIFY(kyu5Idx >= 0);
        strength2Combo->setCurrentIndex(kyu5Idx);
        findWidget<QLineEdit>(dialog, "lineEditKifuSaveDir")
            ->setText(QStringLiteral("~/Documents/Shogi"));

        dialog.resize(1040, 660);
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));
        QApplication::processEvents();
        QTest::qWait(80);
        QVERIFY(dialog.grab().save(QDir(outDir).filePath(QStringLiteral("start-dialog-strength.png"))));
        dialog.reject();
    }
};

QTEST_MAIN(TestEngineStrengthPreset)
#include "tst_engine_strength_preset.moc"
