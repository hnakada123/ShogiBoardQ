/// @file tst_settings_roundtrip.cpp
/// @brief 設定値の保存→復元ラウンドトリップテスト
///
/// テスト対象:
/// - 各ドメイン設定の setter → getter ラウンドトリップ
/// - int, bool, QString, QSize, QStringList, QList<int> の各型
/// - 全ドメインカテゴリ（App, Analysis, Game, Network, Engine, Joseki, Tsumeshogi）

#include <QtTest>
#include <QStandardPaths>
#include <QDir>
#include <QFile>

#include "analysissettings.h"
#include "appsettings.h"
#include "soundsettings.h"
#include "docksettings.h"
#include "enginedialogsettings.h"
#include "gamesettings.h"
#include "josekisettings.h"
#include "networksettings.h"
#include "tsumeshogisettings.h"
#include "appearancesettings.h"
#include "boardappearance.h"
#include "engineprofilestore.h"
#include "engineselectionsettings.h"
#include "josekitablemodel.h"
#include "kifuanalysislistmodel.h"
#include "settingscommon.h"
#include "settingsmigrator.h"
#include "settingsnotifier.h"
#include "settingsstore.h"
#include "shogienginethinkingmodel.h"
#include "uisettingsmigrator.h"
#include <QSettings>
#include <QTemporaryDir>

class Tst_SettingsRoundtrip : public QObject
{
    Q_OBJECT

private slots:
    /// 利用者が付けた名前（エンジン名・ドックのレイアウト名）をキーの1つの区切りにするエスケープは1つ
    void escapeKeyRoundTrips()
    {
        const QString name = QStringLiteral("a/b\\c%d 2F");
        QCOMPARE(SettingsCommon::escapeKey(name), QStringLiteral("a%2Fb%5Cc%25d 2F"));
        QCOMPARE(SettingsCommon::unescapeKey(SettingsCommon::escapeKey(name)), name);
        QCOMPARE(SettingsCommon::unescapeKey(QStringLiteral("100%")), QStringLiteral("100%"));
    }

    void initTestCase()
    {
        // テストモードを有効にして、テスト用の設定パスを使用
        QStandardPaths::setTestModeEnabled(true);

        // 既存のテスト設定ファイルがあれば削除してクリーンな状態にする
        QString path = SettingsCommon::settingsFilePath();
        QFile::remove(path);
    }

    void cleanupTestCase()
    {
        // テスト設定ファイルを削除
        QString path = SettingsCommon::settingsFilePath();
        QFile::remove(path);
    }

    /// 以前の版の値の引き継ぎは起動時のマイグレータが行い、各 getter は書き込み副作用を持たない
    void legacyValuesAreUpgradedBySettings()
    {
        QSettings& s = SettingsCommon::openSettings();
        // 思考の表: 上下限の列を足す前の保存（列が1つ少ない）は、getter では書き換えず UiSettingsMigrator が移行する
        const auto table = AnalysisSettings::ThinkingTable::Consideration;
        AnalysisSettings::thinkingViewColumnWidths(table).set({60, 50, 80, 70, 40, 300});
        QCOMPARE(AnalysisSettings::thinkingViewColumnWidths(table)(), (QList<int>{60, 50, 80, 70, 40, 300}));
        UiSettingsMigrator::migrateAll();
        QCOMPARE(AnalysisSettings::thinkingViewColumnWidths(table)(), (QList<int>{60, 50, 80, 70, 0, 40, 300}));
        QCOMPARE(AnalysisSettings::thinkingViewColumnWidths(table)().size(), ShogiEngineThinkingModel::ColumnCount);
        // 冪等性: 2回目の実行でも崩れない
        UiSettingsMigrator::migrateAll();
        QCOMPARE(AnalysisSettings::thinkingViewColumnWidths(table)(), (QList<int>{60, 50, 80, 70, 0, 40, 300}));
        AnalysisSettings::thinkingViewColumnWidths(table).set({});

        // 思考の表: 2つ目のエンジンの表を別に保存していた版の列幅は、対局の表が未保存のときだけ引き継ぎ、古い保存は消す
        const auto match = AnalysisSettings::ThinkingTable::Match;
        const QString secondEngine = QStringLiteral("ThinkingView/columnWidths1");
        const ListSetting<int> legacyWidths{secondEngine, "width"};
        legacyWidths.set({61, 51, 81, 71, 0, 41, 301});
        UiSettingsMigrator::migrateAll();
        QCOMPARE(AnalysisSettings::thinkingViewColumnWidths(match)(), (QList<int>{61, 51, 81, 71, 0, 41, 301}));
        QVERIFY(!s.contains(secondEngine + QStringLiteral("/size")));

        legacyWidths.set({1, 2, 3, 4, 5, 6, 7});
        UiSettingsMigrator::migrateAll();
        QCOMPARE(AnalysisSettings::thinkingViewColumnWidths(match)(), (QList<int>{61, 51, 81, 71, 0, 41, 301}));
        QVERIFY(!s.contains(secondEngine + QStringLiteral("/size")));
        AnalysisSettings::thinkingViewColumnWidths(match).set({});

        // 定跡ウィンドウ: 比率の列を足す前の保存（列が1つ少ない）は、比率より前の列の幅だけを残す
        QList<int> josekiWidths;
        for (int i = 0; i < JosekiTableModel::ColumnCount - 1; ++i) josekiWidths.append(10 + i);
        JosekiSettings::josekiWindowColumnWidths().set(josekiWidths);
        QCOMPARE(JosekiSettings::josekiWindowColumnWidths()(), josekiWidths);
        UiSettingsMigrator::migrateAll();
        QCOMPARE(JosekiSettings::josekiWindowColumnWidths()(), josekiWidths.mid(0, JosekiTableModel::Ratio));
        JosekiSettings::josekiWindowColumnWidths().set({});

        // 持将棋の点数ダイアログ: 最小の大きさより小さい保存は SettingsMigrator が捨てる（getter は消さない）
        s.setValue(QStringLiteral("JishogiScore/dialogSize"), QSize(250, 280));
        QCOMPARE(GameSettings::jishogiScoreDialogSize(), QSize(250, 280));
        QVERIFY(s.contains(QStringLiteral("JishogiScore/dialogSize")));
        SettingsMigrator::migrateAll();
        QCOMPARE(GameSettings::jishogiScoreDialogSize(), QSize(660, 640));
        QVERIFY(!s.contains(QStringLiteral("JishogiScore/dialogSize")));
        s.setValue(QStringLiteral("JishogiScore/dialogSize"), GameSettings::kJishogiScoreDialogMinimumSize);
        SettingsMigrator::migrateAll();
        QCOMPARE(GameSettings::jishogiScoreDialogSize(), GameSettings::kJishogiScoreDialogMinimumSize);
        GameSettings::jishogiScoreDialogSize.remove();

        // 詰将棋生成: 偶数の目標手数は奇数に直して保存し直す（保存していなければ書かない）
        TsumeshogiSettings::tsumeshogiGeneratorTargetMoves.remove();
        TsumeshogiSettings::migrateLegacy();
        QVERIFY(!TsumeshogiSettings::tsumeshogiGeneratorTargetMoves.isSaved());
        TsumeshogiSettings::tsumeshogiGeneratorTargetMoves.set(8);
        TsumeshogiSettings::migrateLegacy();
        QCOMPARE(TsumeshogiSettings::tsumeshogiGeneratorTargetMoves(), 7);
        TsumeshogiSettings::tsumeshogiGeneratorTargetMoves.remove();

        // 詰将棋問題一覧: 以前の版が解く画面の設定に書いたファイルは起動時マイグレータで移す
        s.remove(QStringLiteral("TsumeCollection/file"));
        s.setValue(QStringLiteral("TsumePlay/file"), QStringLiteral("/tmp/legacy.sfen"));
        TsumeshogiSettings::migrateLegacy();
        QCOMPARE(TsumeshogiSettings::collectionPreferences().lastFile, QStringLiteral("/tmp/legacy.sfen"));
        QVERIFY(!s.contains(QStringLiteral("TsumePlay/file")));
        auto collection = TsumeshogiSettings::collectionPreferences();
        collection.lastFile = QStringLiteral("/tmp/current.sfen");
        TsumeshogiSettings::collectionPreferences.set(collection);
        QCOMPARE(TsumeshogiSettings::collectionPreferences().lastFile, QStringLiteral("/tmp/current.sfen"));
        s.remove(QStringLiteral("TsumePlay"));
        s.remove(QStringLiteral("TsumeCollection"));

        // ネットワーク設定: 旧版の平文 CSA パスワードは起動時マイグレータが除去する
        NetworkSettings::csaLegacyPassword.set(QStringLiteral("secret"));
        NetworkSettings::migrateLegacy();
        QVERIFY(!NetworkSettings::csaLegacyPassword.isSaved());
    }

    // ========================================
    // Setting<T>: 宣言の表の既定値と消去
    // ========================================

    /// 未保存の項目は宣言した既定値を返すこと（保存前に実行する）
    void declaredDefaultsBeforeSaving()
    {
        QCOMPARE(AppSettings::language(), QStringLiteral("system"));
        QCOMPARE(AppSettings::toolbarVisible(), true);
        QCOMPARE(AppSettings::menuWindowFavorites(), QStringList());
        QCOMPARE(GameSettings::kifuPaneFontSize(), 10);
        QCOMPARE(GameSettings::startGameDialogSize(), QSize(1000, 670));
        QCOMPARE(GameSettings::lastKifuDirectory(), QString());
    }

    /// 宣言したキーへ保存され、remove() で既定値へ戻ること
    void settingWritesDeclaredKeyAndRemoveRestoresDefault()
    {
        const Setting<int>& fontSize = GameSettings::jishogiScoreFontSize;
        QCOMPARE(fontSize.defaultValue(), 10);

        fontSize.set(15);
        QCOMPARE(fontSize(), 15);
        QCOMPARE(SettingsCommon::openSettings().value(QLatin1String(fontSize.key())).toInt(), 15);

        fontSize.remove();
        QVERIFY(!SettingsCommon::openSettings().contains(QLatin1String(fontSize.key())));
        QCOMPARE(fontSize(), fontSize.defaultValue());
    }

    /// BoundedSetting: 保存した範囲外の値も、読むときに範囲へ収めること
    void boundedSettingClampsStoredValue()
    {
        const BoundedSetting<int>& target = AnalysisSettings::usiLogCommandTarget;
        SettingsCommon::openSettings().setValue(QLatin1String(target.key()), 9);
        QCOMPARE(target(), 2);
        target.set(-3);
        QCOMPARE(SettingsCommon::openSettings().value(QLatin1String(target.key())).toInt(), 0);
        target.remove();
        QCOMPARE(target(), 0);
    }

    /// StructSetting: 項目ごとのキーに保存し、保存していない項目は構造体の既定値のままにすること
    void structSettingUsesFieldKeys()
    {
        QSettings& s = SettingsCommon::openSettings();
        s.remove(QStringLiteral("TsumePlay"));
        s.setValue(QStringLiteral("TsumePlay/squareSize"), 50);
        const TsumeshogiSettings::PlayPreferences partial = TsumeshogiSettings::playPreferences();
        QCOMPARE(partial.squareSize, 50);
        QCOMPARE(partial.boardRotated, TsumeshogiSettings::PlayPreferences{}.boardRotated);

        TsumeshogiSettings::PlayPreferences preferences;
        preferences.boardRotated = true;
        TsumeshogiSettings::playPreferences.set(preferences);
        QCOMPARE(s.value(QStringLiteral("TsumePlay/boardRotated")).toBool(), true);
        // 判定時間は問題一覧だけが持つ（解く画面は保存しない）
        QVERIFY(!s.contains(QStringLiteral("TsumePlay/timeout")));
        QCOMPARE(TsumeshogiSettings::playPreferences().squareSize, preferences.squareSize);
        s.remove(QStringLiteral("TsumePlay"));
    }

    /// グループ名・番号だけ違う組は、組み立てたキーに保存し、組ごとに別のキーになること
    void groupedSettingsUseBuiltKeys()
    {
        using GameSettings::StartGame::player1;
        using GameSettings::StartGame::player2;
        QCOMPARE(QByteArray(player1.engineName.key()), QByteArray("GameSettings/engineName1"));
        QCOMPARE(QByteArray(player2.addEachMoveSec.key()), QByteArray("GameSettings/addEachMoveSec2"));
        QVERIFY(player1.isHuman.defaultValue());
        QVERIFY(!player2.isHuman.defaultValue());
        QVERIFY(player2.isEngine.defaultValue());

        QSettings& s = SettingsCommon::openSettings();
        s.remove(QStringLiteral("JosekiPlay1"));
        s.remove(QStringLiteral("JosekiPlay2"));
        JosekiPlayOptions options;
        options.enabled = true;
        options.maxPly = 12;
        JosekiSettings::playOptions2.set(options);
        QCOMPARE(s.value(QStringLiteral("JosekiPlay2/maxPly")).toInt(), 12);
        QVERIFY(!s.contains(QStringLiteral("JosekiPlay1/maxPly")));
        QCOMPARE(JosekiSettings::playOptions(2)().maxPly, 12);
        QCOMPARE(JosekiSettings::playOptions1().maxPly, JosekiPlayOptions{}.maxPly);
        s.remove(QStringLiteral("JosekiPlay2"));
    }

    /// ListSetting: 配列（size と 番号/項目）で保存し、実行時に決めたキーでも読み書きできること
    void listSettingUsesArrayFormat()
    {
        const ListSetting<int> widths(QStringLiteral("RoundtripTest/widths"), "width");
        QVERIFY(widths().isEmpty());
        widths.set({40, 0, 120});
        QSettings& s = SettingsCommon::openSettings();
        QCOMPARE(s.value(QStringLiteral("RoundtripTest/widths/size")).toInt(), 3);
        QCOMPARE(s.value(QStringLiteral("RoundtripTest/widths/3/width")).toInt(), 120);
        QCOMPARE(widths(), QList<int>({40, 0, 120}));
        s.remove(QStringLiteral("RoundtripTest"));
    }

    /// StructListSetting: CSA の接続先の履歴が従来の配列の形式で読み書きできること
    void structListSettingKeepsCsaHistoryFormat()
    {
        QSettings& s = SettingsCommon::openSettings();
        s.remove(QStringLiteral("CsaServerHistory"));
        // 以前の版が書いた形式（port・useTls のない要素は既定値で読む）
        s.beginWriteArray(QStringLiteral("CsaServerHistory"), 2);
        s.setArrayIndex(0);
        s.setValue(QStringLiteral("host"), QStringLiteral("wdoor.c.u-tokyo.ac.jp"));
        s.setValue(QStringLiteral("port"), 4081);
        s.setValue(QStringLiteral("useTls"), true);
        s.setValue(QStringLiteral("id"), QStringLiteral("alice"));
        s.setArrayIndex(1);
        s.setValue(QStringLiteral("host"), QStringLiteral("localhost"));
        s.endArray();

        const QList<NetworkSettings::CsaServerHistoryEntry> history = NetworkSettings::csaServerHistory();
        QCOMPARE(history.size(), 2);
        QCOMPARE(history.at(0).host, QStringLiteral("wdoor.c.u-tokyo.ac.jp"));
        QCOMPARE(history.at(0).useTls, true);
        QCOMPARE(history.at(0).id, QStringLiteral("alice"));
        QCOMPARE(history.at(1).host, QStringLiteral("localhost"));
        QCOMPARE(history.at(1).port, 4081);
        QCOMPARE(history.at(1).useTls, false);

        NetworkSettings::csaServerHistory.set({history.at(1)});
        QCOMPARE(NetworkSettings::csaServerHistory(), QList<NetworkSettings::CsaServerHistoryEntry>({history.at(1)}));
        s.remove(QStringLiteral("CsaServerHistory"));
    }

    // ========================================
    // AppSettings: UI状態
    // ========================================

    void appSettings_toolbarVisible()
    {
        AppSettings::toolbarVisible.set(false);
        QCOMPARE(AppSettings::toolbarVisible(), false);

        AppSettings::toolbarVisible.set(true);
        QCOMPARE(AppSettings::toolbarVisible(), true);
    }

    void appSettings_pieceSoundEnabled()
    {
        SoundSettings::pieceSoundEnabled.set(false);
        QCOMPARE(SoundSettings::pieceSoundEnabled(), false);

        SoundSettings::pieceSoundEnabled.set(true);
        QCOMPARE(SoundSettings::pieceSoundEnabled(), true);
    }

    void appSettings_pieceSoundVolume()
    {
        // 既定値は 30 %（標準の駒音はこの音量を前提に調整されている）
        QCOMPARE(SoundSettings::pieceSoundVolume(), 30);

        SoundSettings::pieceSoundVolume.set(35);
        QCOMPARE(SoundSettings::pieceSoundVolume(), 35);

        // 範囲外は 0〜100 に丸める
        SoundSettings::pieceSoundVolume.set(150);
        QCOMPARE(SoundSettings::pieceSoundVolume(), 100);
        SoundSettings::pieceSoundVolume.set(-5);
        QCOMPARE(SoundSettings::pieceSoundVolume(), 0);

        SoundSettings::pieceSoundVolume.set(100);
        QCOMPARE(SoundSettings::pieceSoundVolume(), 100);
    }

    void appSettings_pieceSoundTone()
    {
        PieceSoundTone tone;
        tone.pitchSemitones = -4;
        tone.lowDb = 3;
        tone.midDb = -6;
        tone.highDb = 9;
        SoundSettings::pieceSoundTone.set(tone);
        QVERIFY(SoundSettings::pieceSoundTone() == tone);

        // 範囲外は ±12 に丸める
        tone.pitchSemitones = 30;
        tone.highDb = -40;
        SoundSettings::pieceSoundTone.set(tone);
        QCOMPARE(SoundSettings::pieceSoundTone().pitchSemitones, PieceSoundTone::kMaxSemitones);
        QCOMPARE(SoundSettings::pieceSoundTone().highDb, -PieceSoundTone::kMaxGainDb);

        SoundSettings::pieceSoundTone.set(PieceSoundTone{});
        QVERIFY(SoundSettings::pieceSoundTone().isDefault());
    }

    void appSettings_language()
    {
        AppSettings::language.set(QStringLiteral("en"));
        QCOMPARE(AppSettings::language(), QStringLiteral("en"));

        AppSettings::language.set(QStringLiteral("ja_JP"));
        QCOMPARE(AppSettings::language(), QStringLiteral("ja_JP"));
    }

    void appearanceSettings_appearanceSection()
    {
        auto& settings = SettingsCommon::openSettings();
        settings.remove("UI/appearanceSection");
        QCOMPARE(AppearanceSettings::appearanceSection(), QStringLiteral("pieces"));
        // 背景タブの追加前に保存したタブの番号も、同じ項目を開くよう読み替える
        const QStringList legacyIds{QStringLiteral("pieces"), QStringLiteral("board"), QStringLiteral("stand"),
                                    QStringLiteral("information"), QStringLiteral("details")};
        for (int legacy = 0; legacy <= 4; ++legacy) {
            settings.setValue("UI/appearanceSection", legacy);
            QCOMPARE(AppearanceSettings::appearanceSection(), legacyIds.at(legacy));
        }
        settings.setValue("UI/appearanceSection", 9);
        QCOMPARE(AppearanceSettings::appearanceSection(), QStringLiteral("pieces"));
        AppearanceSettings::setAppearanceSection(QStringLiteral("background"));
        settings.sync();
        const QSettings restored(SettingsCommon::settingsFilePath(), QSettings::IniFormat);
        QCOMPARE(restored.value("UI/appearanceSection").toString(), QStringLiteral("background"));
        QCOMPARE(AppearanceSettings::appearanceSection(), QStringLiteral("background"));
    }

    void appearanceSettings_boardVisuals()
    {
        auto& settings = SettingsCommon::openSettings();
        settings.remove(QStringLiteral("BoardVisuals"));
        QVERIFY(AppearanceSettings::boardVisuals() == BoardVisuals{});
        settings.setValue("BoardVisuals/woodGrain", false);
        QVERIFY(!AppearanceSettings::boardVisuals().standWoodGrain);
        AppearanceSettings::setBoardVisuals({false, false, 94});
        settings.sync();
        const QSettings restored(SettingsCommon::settingsFilePath(), QSettings::IniFormat);
        QCOMPARE(restored.value("BoardVisuals/woodGrain").toBool(), false);
        QCOMPARE(restored.value("BoardVisuals/standWoodGrain").toBool(), true);
        QCOMPARE(restored.value("BoardVisuals/pieceShadow").toBool(), false);
        QCOMPARE(restored.value("BoardVisuals/pieceScale").toInt(), 94);
        QVERIFY(AppearanceSettings::boardVisuals() == (BoardVisuals{false, false, 94}));
        settings.setValue("BoardVisuals/pieceScale", 10000);
        QCOMPARE(AppearanceSettings::boardVisuals().pieceScale, 112);
        settings.setValue("BoardVisuals/pieceScale", -3);
        QCOMPARE(AppearanceSettings::boardVisuals().pieceScale, 90);
        AppearanceSettings::setBoardVisuals(BoardVisuals{});
    }

    void appearanceSettings_boardColors()
    {
        auto& settings = SettingsCommon::openSettings();
        settings.remove(QStringLiteral("BoardColors"));
        const BoardColors defaults;
        QVERIFY(AppearanceSettings::boardColors() == defaults);
        const BoardColors custom{QColor("#182838"), QColor("#c0d8d0"),
                                 QColor("#6a8494"), QColor("#193b45")};
        AppearanceSettings::setBoardColors(custom);
        QVERIFY(AppearanceSettings::boardColors() == custom);
        settings.sync();
        QSettings restored(SettingsCommon::settingsFilePath(), QSettings::IniFormat);
        QCOMPARE(restored.value(QStringLiteral("BoardColors/background")).toString(), custom.background.name());
        QCOMPARE(restored.value(QStringLiteral("BoardColors/board")).toString(), custom.board.name());
        QCOMPARE(restored.value(QStringLiteral("BoardColors/stand")).toString(), custom.stand.name());
        QCOMPARE(restored.value(QStringLiteral("BoardColors/grid")).toString(), custom.grid.name());

        settings.setValue(QStringLiteral("BoardColors/grid"), QStringLiteral("invalid-color"));
        auto expected = custom;
        expected.grid = defaults.grid;
        QVERIFY(AppearanceSettings::boardColors() == expected);
        expected.board = QColor();
        expected.stand.setAlpha(32);
        AppearanceSettings::setBoardColors(expected);
        expected.board = defaults.board;
        expected.stand.setAlpha(255);
        QVERIFY(AppearanceSettings::boardColors() == expected);
        AppearanceSettings::setBoardColors(defaults);

        AppearanceSettings::boardColorDialogSize.set(QSize(600, 380));
        QCOMPARE(AppearanceSettings::boardColorDialogSize(), QSize(600, 380));
        AppearanceSettings::boardColorPickerSize.set(QSize(700, 450));
        QCOMPARE(AppearanceSettings::boardColorPickerSize(), QSize(700, 450));
    }

    void appearanceSettings_boardInformationColors()
    {
        const BoardColors defaults;
        BoardColors custom;
        custom.cardBackground = QColor("#d9e3f0");
        custom.cardBorder = QColor("#758291");
        custom.activeCardBorder = QColor("#284a75");
        custom.turnBackground = QColor("#49658a");
        custom.turnBorder = QColor("#183459");
        custom.turnText = QColor("#fff4ca");
        custom.nameBackground = QColor(241, 221, 184, 128);
        custom.nameBorder = QColor("#967049");
        custom.nameText = QColor("#41325d");
        custom.clockBackground = QColor("#e8ebdd");
        custom.clockBorder = QColor("#687950");
        custom.clockText = QColor("#254a3c");
        custom.clockWarningText = QColor("#926129");
        custom.clockCriticalText = QColor("#a42d64");
        AppearanceSettings::setBoardColors(custom);
        QVERIFY(AppearanceSettings::boardColors() == custom);
        auto& settings = SettingsCommon::openSettings();
        settings.sync();
        QSettings restored(SettingsCommon::settingsFilePath(), QSettings::IniFormat);
        QCOMPARE(QColor(restored.value(QStringLiteral("BoardColors/nameBackground")).toString()), custom.nameBackground);
        QCOMPARE(QColor(restored.value(QStringLiteral("BoardColors/clockCriticalText")).toString()), custom.clockCriticalText);

        settings.setValue(QStringLiteral("BoardColors/turnText"), QStringLiteral("invalid-color"));
        custom.turnText = defaults.turnText;
        QVERIFY(AppearanceSettings::boardColors() == custom);
        custom.nameBackground = QColor(Qt::transparent);
        custom.cardBackground.setAlpha(32);
        AppearanceSettings::setBoardColors(custom);
        custom.cardBackground.setAlpha(255);
        QVERIFY(AppearanceSettings::boardColors() == custom);
        AppearanceSettings::setBoardColors(defaults);
        AppearanceSettings::boardColorDialogTab.set(4);
        QCOMPARE(AppearanceSettings::boardColorDialogTab(), 4);
        AppearanceSettings::boardColorDialogTab.set(0);
    }

    void appSettings_menuWindow()
    {
        AppSettings::menuWindowButtonSize.set(64);
        QCOMPARE(AppSettings::menuWindowButtonSize(), 64);

        AppSettings::menuWindowFontSize.set(14);
        QCOMPARE(AppSettings::menuWindowFontSize(), 14);

        QStringList favorites = {QStringLiteral("item1"), QStringLiteral("item2")};
        AppSettings::menuWindowFavorites.set(favorites);
        QCOMPARE(AppSettings::menuWindowFavorites(), favorites);
    }

    // ========================================
    // AnalysisSettings: 解析設定
    // ========================================

    void analysisSettings_evalChart()
    {
        EvaluationChartSettings chart;
        chart.automatic = false;
        chart.yLimit = 3000;
        chart.xLimit = 300;
        chart.xInterval = 20;
        chart.labelFontSize = 12;
        AnalysisSettings::evalChart.set(chart);
        QVERIFY(AnalysisSettings::evalChart() == chart);
        // 以前の版と同じキーに1項目ずつ保存する
        QSettings& settings = SettingsCommon::openSettings();
        QCOMPARE(settings.value(QStringLiteral("EvalChart/yLimit")).toInt(), 3000);
        QCOMPARE(settings.value(QStringLiteral("EvalChart/automaticRange")).toBool(), false);
        // 範囲外の値は読むときに範囲に収める
        settings.setValue(QStringLiteral("EvalChart/yLimit"), 5);
        settings.setValue(QStringLiteral("EvalChart/labelFontSize"), 99);
        QCOMPARE(AnalysisSettings::evalChart().yLimit, EvaluationChartSettings::kMinYLimit);
        QCOMPARE(AnalysisSettings::evalChart().labelFontSize, EvaluationChartSettings::kMaxFontSize);
    }

    void analysisSettings_fontSizes()
    {
        AnalysisSettings::usiLogFontSize.set(11);
        QCOMPARE(AnalysisSettings::usiLogFontSize(), 11);

        AnalysisSettings::thinkingFontSize.set(13);
        QCOMPARE(AnalysisSettings::thinkingFontSize(), 13);

        AnalysisSettings::kifuAnalysisResultsFontSize.set(14);
        QCOMPARE(AnalysisSettings::kifuAnalysisResultsFontSize(), 14);
        AnalysisSettings::kifuAnalysisDialogFontSize.set(12);
        QCOMPARE(AnalysisSettings::kifuAnalysisDialogFontSize(), 12);
        QCOMPARE(AnalysisSettings::kifuAnalysisResultsFontSize(), 14);

        AnalysisSettings::considerationFontSize.set(15);
        QCOMPARE(AnalysisSettings::considerationFontSize(), 15);
    }

    void analysisSettings_kifuAnalysis()
    {
        AnalysisSettings::kifuAnalysisByoyomiSec.set(30);
        QCOMPARE(AnalysisSettings::kifuAnalysisByoyomiSec(), 30);

        AnalysisSettings::kifuAnalysisFullRange.set(true);
        QCOMPARE(AnalysisSettings::kifuAnalysisFullRange(), true);

        AnalysisSettings::kifuAnalysisFullRange.set(false);
        QCOMPARE(AnalysisSettings::kifuAnalysisFullRange(), false);

        AnalysisSettings::kifuAnalysisStartPly.set(10);
        QCOMPARE(AnalysisSettings::kifuAnalysisStartPly(), 10);

        AnalysisSettings::kifuAnalysisEndPly.set(50);
        QCOMPARE(AnalysisSettings::kifuAnalysisEndPly(), 50);

        QSize dialogSize(850, 650);
        AnalysisSettings::kifuAnalysisDialogSize.set(dialogSize);
        QCOMPARE(AnalysisSettings::kifuAnalysisDialogSize(), dialogSize);
    }

    /// エンジンの選択は名前で保存し、登録の順番が変わっても同じエンジンを選ぶ。
    /// 以前の版が保存した番号・パスも読み、保存し直すと名前に置き換える
    void engineSelection_storedByName()
    {
        const QList<EngineEntry> entries{{QStringLiteral("A"), QStringLiteral("/engines/a"), {}},
                                         {QStringLiteral("B"), QStringLiteral("/engines/b"), {}},
                                         {QStringLiteral("C"), QStringLiteral("/engines/c"), {}}};
        const RegisteredEngines engines(entries);
        const RegisteredEngines reordered({entries.at(2), entries.at(0), entries.at(1)});
        QSettings& s = SettingsCommon::openSettings();
        for (const auto& keys : {EngineSelectionSettings::considerationSelection(), EngineSelectionSettings::kifuAnalysisSelection(),
                                 EngineSelectionSettings::tsumeSearchSelection(),
                                 EngineSelectionSettings::tsumeshogiGeneratorSelection()}) {
            s.remove(QString::fromLatin1(keys.name));
            if (keys.legacyIndex) s.setValue(keys.legacyIndex, 1);
            if (keys.legacyPath) s.setValue(keys.legacyPath, QStringLiteral("/engines/b"));
            QCOMPARE(EngineSelectionSettings::restoreSelection(keys, engines), 1);  // 以前の版の保存（B）

            EngineSelectionSettings::saveSelection(keys, QStringLiteral("B"));
            if (keys.legacyIndex) QVERIFY(!s.contains(keys.legacyIndex));
            if (keys.legacyPath) QVERIFY(!s.contains(keys.legacyPath));
            QCOMPARE(EngineSelectionSettings::restoreSelection(keys, reordered), 2);  // 並びが変わっても B

            EngineSelectionSettings::saveSelection(keys, QStringLiteral("removed"));
            QCOMPARE(EngineSelectionSettings::restoreSelection(keys, engines), -1);
        }
    }

    void analysisSettings_consideration()
    {
        // エンジンの名前は検討タブのエンジンの選択に保存するので、条件には入れない
        ConsiderationSettings settings;
        settings.engineName = QStringLiteral("not saved here");
        settings.unlimitedTime = false;
        settings.byoyomiSec = 60;
        settings.multiPV = 4;
        AnalysisSettings::consideration.set(settings);
        ConsiderationSettings expected = settings;
        expected.engineName.clear();
        QCOMPARE(AnalysisSettings::consideration(), expected);
        // キーは以前の版と同じ
        QCOMPARE(SettingsCommon::openSettings().value(QStringLiteral("Consideration/byoyomiSec")).toInt(), 60);
        QCOMPARE(SettingsCommon::openSettings().value(QStringLiteral("Consideration/multiPV")).toInt(), 4);
        QCOMPARE(SettingsCommon::openSettings().value(QStringLiteral("Consideration/unlimitedTime")).toBool(), false);

        // 範囲の外は端に寄せる
        SettingsCommon::openSettings().setValue(QStringLiteral("Consideration/byoyomiSec"), 0);
        SettingsCommon::openSettings().setValue(QStringLiteral("Consideration/multiPV"), 11);
        QCOMPARE(AnalysisSettings::consideration().byoyomiSec, ConsiderationSettings::kMinByoyomiSec);
        QCOMPARE(AnalysisSettings::consideration().multiPV, ConsiderationSettings::kMaxMultiPV);
    }

    void analysisSettings_columnWidths()
    {
        using AnalysisSettings::ThinkingTable;
        const QList<int> thinkWidths = {80, 120, 200, 50};
        AnalysisSettings::thinkingViewColumnWidths(ThinkingTable::Match).set(thinkWidths);
        QCOMPARE(AnalysisSettings::thinkingViewColumnWidths(ThinkingTable::Match)(), thinkWidths);
        QVERIFY(AnalysisSettings::thinkingViewColumnWidths(ThinkingTable::Consideration)().isEmpty());   // 表の組ごと
    }

    /// 以前の版が1つの値で保存した列幅は、起動時マイグレータが配列に移す
    void columnWidths_legacyValuesMoveToArrays()
    {
        QSettings& settings = SettingsCommon::openSettings();
        settings.setValue(QStringLiteral("KifuAnalysis/columnWidths"), QVariantList{140, 0, -5, 90});
        UiSettingsMigrator::migrateAll();
        QCOMPARE(AnalysisSettings::kifuAnalysisColumnWidths()(), QList<int>({140, 0, 0, 90}));
        QVERIFY(!settings.value(QStringLiteral("KifuAnalysis/columnWidths")).isValid());   // 配列だけになる
        QCOMPARE(AnalysisSettings::kifuAnalysisColumnWidths()(), QList<int>({140, 0, 0, 90}));
        AnalysisSettings::kifuAnalysisColumnWidths().set({60});
        QCOMPARE(AnalysisSettings::kifuAnalysisColumnWidths()(), QList<int>({60}));

        settings.setValue(QStringLiteral("GameInfo/keyColumnWidth"), 180);
        SettingsMigrator::migrateAll();
        QCOMPARE(GameSettings::gameInfoColumnWidths()(), QList<int>({180}));
        QVERIFY(!settings.contains(QStringLiteral("GameInfo/keyColumnWidth")));
        QCOMPARE(GameSettings::gameInfoColumnWidths()(), QList<int>({180}));
    }

    // ========================================
    // GameSettings: 対局設定
    // ========================================

    /// 対局開始の時間は時間・分・秒の項目に保存し、ミリ秒で読み書きする
    void gameSettings_startGameTime()
    {
        namespace Saved = GameSettings::StartGame;
        TimeControlSide time;
        time.mainMs = (2 * 3600 + 5 * 60) * 1000 + 999;   // 秒未満は切り捨てる
        time.byoyomiMs = 30000;
        Saved::player2.setTime(time);
        QCOMPARE(Saved::player2.basicTimeHour(), 2);
        QCOMPARE(Saved::player2.basicTimeMinutes(), 5);
        QCOMPARE(Saved::player2.byoyomiSec(), 30);
        QCOMPARE(Saved::player2.addEachMoveSec(), 0);
        TimeControlSide expected = time;
        expected.mainMs = (2 * 3600 + 5 * 60) * 1000;
        QCOMPARE(Saved::player2.time(), expected);
        // 既定は10分＋秒読み30秒（初回のままエンジンと対局を始められる）
        TimeControlSide initial;
        initial.mainMs = 10 * 60 * 1000;
        initial.byoyomiMs = 30 * 1000;
        QCOMPARE(Saved::player2.defaultTime(), initial);
    }

    /// 開始局面は手合割の名前で保存し、以前の版の番号は以前の一覧の並びで読む（保存すると消す）
    void gameSettings_startingPosition()
    {
        namespace Saved = GameSettings::StartGame;
        const Handicaps::Handicap* kaku = Handicaps::byLabel(u"角落ち");
        QVERIFY(kaku);
        Saved::setStartingPosition(kaku);
        QCOMPARE(Saved::startingPosition(), kaku);
        Saved::setStartingPosition(nullptr);   // 現在の局面
        QCOMPARE(Saved::startingPosition(), nullptr);
        Saved::startingPositionName.set(QStringLiteral("unknown"));
        QCOMPARE(Saved::startingPosition(), &Handicaps::kHirate);

        QSettings& settings = SettingsCommon::openSettings();
        settings.setValue(QStringLiteral("GameSettings/startingPositionNumber"), 4);   // 以前の並びの4番目
        QCOMPARE(Saved::startingPosition(), kaku);
        settings.setValue(QStringLiteral("GameSettings/startingPositionNumber"), 0);
        QCOMPARE(Saved::startingPosition(), nullptr);
        settings.setValue(QStringLiteral("GameSettings/startingPositionNumber"), 99);   // 範囲外は平手
        QCOMPARE(Saved::startingPosition(), &Handicaps::kHirate);
        Saved::setStartingPosition(kaku);
        QVERIFY(!Saved::startingPositionNumber.isSaved());
        QCOMPARE(Saved::startingPosition(), kaku);
    }

    void gameSettings_kifuDirectory()
    {
        QString dir = QStringLiteral("/home/test/kifu");
        GameSettings::lastKifuDirectory.set(dir);
        QCOMPARE(GameSettings::lastKifuDirectory(), dir);

        QString saveDir = QStringLiteral("/home/test/kifu/save");
        GameSettings::lastKifuSaveDirectory.set(saveDir);
        QCOMPARE(GameSettings::lastKifuSaveDirectory(), saveDir);
    }

    void gameSettings_recordPane()
    {
        GameSettings::kifuPaneFontSize.set(12);
        QCOMPARE(GameSettings::kifuPaneFontSize(), 12);

        GameSettings::kifuTimeColumnVisible.set(false);
        QCOMPARE(GameSettings::kifuTimeColumnVisible(), false);

        GameSettings::kifuTimeColumnVisible.set(true);
        QCOMPARE(GameSettings::kifuTimeColumnVisible(), true);

        GameSettings::kifuBookmarkColumnVisible.set(false);
        QCOMPARE(GameSettings::kifuBookmarkColumnVisible(), false);

        GameSettings::kifuCommentColumnVisible.set(false);
        QCOMPARE(GameSettings::kifuCommentColumnVisible(), false);
    }

    void gameSettings_commentAndGameInfo()
    {
        GameSettings::commentFontSize.set(11);
        QCOMPARE(GameSettings::commentFontSize(), 11);

        GameSettings::gameInfoFontSize.set(13);
        QCOMPARE(GameSettings::gameInfoFontSize(), 13);
    }

    void gameSettings_dialogSizes()
    {
        QSize startSize(1200, 700);
        GameSettings::startGameDialogSize.set(startSize);
        QCOMPARE(GameSettings::startGameDialogSize(), startSize);

        GameSettings::startGameDialogFontSize.set(11);
        QCOMPARE(GameSettings::startGameDialogFontSize(), 11);

        QSize pasteSize(700, 600);
        GameSettings::kifuPasteDialogSize.set(pasteSize);
        QCOMPARE(GameSettings::kifuPasteDialogSize(), pasteSize);

        GameSettings::kifuPasteDialogFontSize.set(12);
        QCOMPARE(GameSettings::kifuPasteDialogFontSize(), 12);

        QSize jishogiSize(700, 650);   // 最小の大きさ（480×360）より小さい保存は捨てる
        GameSettings::jishogiScoreDialogSize.set(jishogiSize);
        QCOMPARE(GameSettings::jishogiScoreDialogSize(), jishogiSize);

        GameSettings::jishogiScoreFontSize.set(14);
        QCOMPARE(GameSettings::jishogiScoreFontSize(), 14);

        QSize libSize(1080, 740);
        GameSettings::kifuLibraryDialogSize.set(libSize);
        QCOMPARE(GameSettings::kifuLibraryDialogSize(), libSize);

        GameSettings::kifuLibraryDialogFontSize.set(12);
        QCOMPARE(GameSettings::kifuLibraryDialogFontSize(), 12);

        const QStringList libFolders{QStringLiteral("/tmp/kifuA"), QStringLiteral("/tmp/kifuB")};
        GameSettings::kifuLibraryFolders.set(libFolders);
        QCOMPARE(GameSettings::kifuLibraryFolders(), libFolders);

        GameSettings::kifuLibraryPlayerNames.set(QStringLiteral("あなた, You"));
        QCOMPARE(GameSettings::kifuLibraryPlayerNames(), QStringLiteral("あなた, You"));

        GameSettings::kifuLibraryColumnWidths().set({90, 120, 120, 150});
        QCOMPARE(GameSettings::kifuLibraryColumnWidths()(), (QList<int>{90, 120, 120, 150}));

        GameSettings::StartGame::player1.strengthPreset.set(QStringLiteral("3d"));
        GameSettings::StartGame::player2.strengthPreset.set(QStringLiteral("5k"));
        QCOMPARE(GameSettings::StartGame::player1.strengthPreset(), QStringLiteral("3d"));
        QCOMPARE(GameSettings::StartGame::player2.strengthPreset(), QStringLiteral("5k"));
        GameSettings::StartGame::player1.strengthPreset.remove();
        GameSettings::StartGame::player2.strengthPreset.remove();
    }

    void gameSettings_sfenCollection()
    {
        QStringList recentFiles = {
            QStringLiteral("/path/to/file1.sfen"),
            QStringLiteral("/path/to/file2.sfen"),
        };
        GameSettings::sfenCollectionRecentFiles.set(recentFiles);
        QCOMPARE(GameSettings::sfenCollectionRecentFiles(), recentFiles);

        GameSettings::sfenCollectionSquareSize.set(60);
        QCOMPARE(GameSettings::sfenCollectionSquareSize(), 60);
    }

    /// 盤のマスの大きさの範囲は BoardSquareSize の1か所で決め、どの宣言も範囲に収めて読む
    void squareSizesShareOneRange()
    {
        QSettings& s = SettingsCommon::openSettings();
        QCOMPARE(AppSettings::squareSize.minimum(), BoardSquareSize::kMin);
        QCOMPARE(AppSettings::squareSize.maximum(), BoardSquareSize::kMax);
        s.setValue(QStringLiteral("SizeRelated/squareSize"), 500);
        QCOMPARE(AppSettings::squareSize(), BoardSquareSize::kMax);
        s.setValue(QStringLiteral("SfenCollection/squareSize"), 5);
        QCOMPARE(GameSettings::sfenCollectionSquareSize(), BoardSquareSize::kMin);
        s.setValue(QStringLiteral("TsumePlay/squareSize"), 999);
        QCOMPARE(TsumeshogiSettings::playPreferences().squareSize, BoardSquareSize::kMax);
        s.remove(QStringLiteral("SizeRelated/squareSize"));
        s.remove(QStringLiteral("SfenCollection/squareSize"));
        s.remove(QStringLiteral("TsumePlay/squareSize"));

        GameSettings::sfenCollectionLastDirectory.set(QStringLiteral("/tmp/sfen"));
        QCOMPARE(GameSettings::sfenCollectionLastDirectory(), QStringLiteral("/tmp/sfen"));
    }

    // ========================================
    // NetworkSettings: CSAネットワーク設定
    // ========================================

    void networkSettings_fontSizes()
    {
        NetworkSettings::csaLogFontSize.set(12);
        QCOMPARE(NetworkSettings::csaLogFontSize(), 12);

        NetworkSettings::csaWaitingDialogFontSize.set(14);
        QCOMPARE(NetworkSettings::csaWaitingDialogFontSize(), 14);

        NetworkSettings::csaGameDialogFontSize.set(11);
        QCOMPARE(NetworkSettings::csaGameDialogFontSize(), 11);
    }

    void networkSettings_dialogSizes()
    {
        QSize logSize(600, 500);
        NetworkSettings::csaLogWindowSize.set(logSize);
        QCOMPARE(NetworkSettings::csaLogWindowSize(), logSize);

        QSize gameSize(500, 400);
        NetworkSettings::csaGameDialogSize.set(gameSize);
        QCOMPARE(NetworkSettings::csaGameDialogSize(), gameSize);

        QSize waitingSize(460, 300);
        NetworkSettings::csaWaitingDialogSize.set(waitingSize);
        QCOMPARE(NetworkSettings::csaWaitingDialogSize(), waitingSize);
    }

    /// 通信対局ダイアログの詳細設定（接続の維持・対局数・自動保存・盤反転・shogi-server）
    void networkSettings_csaAdvancedOptions()
    {
        // 既定値
        QVERIFY(NetworkSettings::csaKeepAliveEnabled());
        QCOMPARE(NetworkSettings::csaKeepAliveIntervalSec(), 40);
        QVERIFY(NetworkSettings::csaTcpKeepAliveEnabled());
        QCOMPARE(NetworkSettings::csaThinkingMarginSec(), 1);
        QCOMPARE(NetworkSettings::csaGameCountMode(), 0);
        QCOMPARE(NetworkSettings::csaGameCount(), 2);
        QVERIFY(!NetworkSettings::csaReconnectAfterGame());
        QVERIFY(!NetworkSettings::csaAutoSaveEnabled());
        QVERIFY(NetworkSettings::csaAutoSaveDir().isEmpty());
        // 選んだことがなければ空（ダイアログは MatchAutoSave の既定の形式を使う）
        QVERIFY(NetworkSettings::csaAutoSaveFormat().isEmpty());
        QVERIFY(NetworkSettings::csaAutoFlipBoard());
        QVERIFY(NetworkSettings::csaGameName().isEmpty());
        QCOMPARE(NetworkSettings::csaTurnPreference(), 0);

        NetworkSettings::csaKeepAliveEnabled.set(false);
        NetworkSettings::csaKeepAliveIntervalSec.set(45);
        NetworkSettings::csaTcpKeepAliveEnabled.set(false);
        NetworkSettings::csaThinkingMarginSec.set(3);
        NetworkSettings::csaGameCountMode.set(1);
        NetworkSettings::csaGameCount.set(5);
        NetworkSettings::csaReconnectAfterGame.set(true);
        NetworkSettings::csaAutoSaveEnabled.set(true);
        NetworkSettings::csaAutoSaveDir.set(QStringLiteral("/tmp/csa-records"));
        NetworkSettings::csaAutoSaveFormat.set(QStringLiteral("csa"));
        NetworkSettings::csaAutoFlipBoard.set(false);
        NetworkSettings::csaGameName.set(QStringLiteral("floodgate-300-10F"));
        NetworkSettings::csaTurnPreference.set(2);

        QVERIFY(!NetworkSettings::csaKeepAliveEnabled());
        QCOMPARE(NetworkSettings::csaKeepAliveIntervalSec(), 45);
        QVERIFY(!NetworkSettings::csaTcpKeepAliveEnabled());
        QCOMPARE(NetworkSettings::csaThinkingMarginSec(), 3);
        QCOMPARE(NetworkSettings::csaGameCountMode(), 1);
        QCOMPARE(NetworkSettings::csaGameCount(), 5);
        QVERIFY(NetworkSettings::csaReconnectAfterGame());
        QVERIFY(NetworkSettings::csaAutoSaveEnabled());
        QCOMPARE(NetworkSettings::csaAutoSaveDir(), QStringLiteral("/tmp/csa-records"));
        QCOMPARE(NetworkSettings::csaAutoSaveFormat(), QStringLiteral("csa"));
        QVERIFY(!NetworkSettings::csaAutoFlipBoard());
        QCOMPARE(NetworkSettings::csaGameName(), QStringLiteral("floodgate-300-10F"));
        QCOMPARE(NetworkSettings::csaTurnPreference(), 2);
    }

    // ========================================
    // EngineDialogSettings: エンジン設定
    // ========================================

    void engineDialogSettings()
    {
        EngineDialogSettings::engineSettingsFontSize.set(13);
        QCOMPARE(EngineDialogSettings::engineSettingsFontSize(), 13);

        QSize settingsSize(900, 600);
        EngineDialogSettings::engineSettingsDialogSize.set(settingsSize);
        QCOMPARE(EngineDialogSettings::engineSettingsDialogSize(), settingsSize);

        EngineDialogSettings::engineResourceProfile.set(QStringLiteral("performance"));
        QCOMPARE(EngineDialogSettings::engineResourceProfile(), QStringLiteral("performance"));

        EngineDialogSettings::engineRegistrationFontSize.set(11);
        QCOMPARE(EngineDialogSettings::engineRegistrationFontSize(), 11);

        QSize regSize(800, 550);
        EngineDialogSettings::engineRegistrationDialogSize.set(regSize);
        QCOMPARE(EngineDialogSettings::engineRegistrationDialogSize(), regSize);
    }

    // ========================================
    // JosekiSettings: 定跡設定
    // ========================================

    void josekiSettings_window()
    {
        JosekiSettings::josekiWindowFontSize.set(12);
        QCOMPARE(JosekiSettings::josekiWindowFontSize(), 12);

        JosekiSettings::josekiWindowAutoLoadEnabled.set(true);
        QCOMPARE(JosekiSettings::josekiWindowAutoLoadEnabled(), true);

        JosekiSettings::josekiWindowAutoLoadEnabled.set(false);
        QCOMPARE(JosekiSettings::josekiWindowAutoLoadEnabled(), false);

        JosekiSettings::josekiWindowDisplayEnabled.set(true);
        QCOMPARE(JosekiSettings::josekiWindowDisplayEnabled(), true);

        JosekiSettings::josekiMoveBoardFlipped.set(true);
        QCOMPARE(JosekiSettings::josekiMoveBoardFlipped(), true);

        JosekiSettings::josekiMoveBoardFlipped.set(false);
        QCOMPARE(JosekiSettings::josekiMoveBoardFlipped(), false);

        JosekiSettings::josekiMoveBoardSquareSize.set(60);
        QCOMPARE(JosekiSettings::josekiMoveBoardSquareSize(), 60);

        QString lastPath = QStringLiteral("/home/test/joseki/book.db");
        JosekiSettings::josekiWindowLastFilePath.set(lastPath);
        QCOMPARE(JosekiSettings::josekiWindowLastFilePath(), lastPath);

        QStringList recentFiles = {
            QStringLiteral("/path/to/joseki1.db"),
            QStringLiteral("/path/to/joseki2.db"),
        };
        JosekiSettings::josekiWindowRecentFiles.set(recentFiles);
        QCOMPARE(JosekiSettings::josekiWindowRecentFiles(), recentFiles);

        QList<int> colWidths = {50, 120, 80, 200};
        JosekiSettings::josekiWindowColumnWidths().set(colWidths);
        QCOMPARE(JosekiSettings::josekiWindowColumnWidths()(), colWidths);
    }

    void josekiSettings_dialogs()
    {
        JosekiSettings::josekiMoveDialogFontSize.set(11);
        QCOMPARE(JosekiSettings::josekiMoveDialogFontSize(), 11);

        QSize moveSize(500, 400);
        JosekiSettings::josekiMoveDialogSize.set(moveSize);
        QCOMPARE(JosekiSettings::josekiMoveDialogSize(), moveSize);

        JosekiSettings::josekiMergeDialogFontSize.set(12);
        QCOMPARE(JosekiSettings::josekiMergeDialogFontSize(), 12);

        QSize mergeSize(600, 500);
        JosekiSettings::josekiMergeDialogSize.set(mergeSize);
        QCOMPARE(JosekiSettings::josekiMergeDialogSize(), mergeSize);
    }

    void josekiSettings_tree()
    {
        JosekiSettings::josekiTreeRootMode.set(1);
        QCOMPARE(JosekiSettings::josekiTreeRootMode(), 1);
        JosekiSettings::josekiTreeAutoDepth.set(false);
        QCOMPARE(JosekiSettings::josekiTreeAutoDepth(), false);
        JosekiSettings::josekiTreeAutoDepth.set(true);
        QCOMPARE(JosekiSettings::josekiTreeAutoDepth(), true);
        JosekiSettings::josekiTreeMaxDepth.set(9);
        QCOMPARE(JosekiSettings::josekiTreeMaxDepth(), 9);
        JosekiSettings::josekiTreeMovesPerPosition.set(6);
        QCOMPARE(JosekiSettings::josekiTreeMovesPerPosition(), 6);
        JosekiSettings::josekiTreeMinRatioPercent.set(5.5);
        QCOMPARE(JosekiSettings::josekiTreeMinRatioPercent(), 5.5);
        JosekiSettings::josekiTreeMinFrequency.set(12);
        QCOMPARE(JosekiSettings::josekiTreeMinFrequency(), 12);
        JosekiSettings::josekiTreeMaxNodes.set(800);
        QCOMPARE(JosekiSettings::josekiTreeMaxNodes(), 800);
        JosekiSettings::josekiTreeSortOrder.set(2);
        QCOMPARE(JosekiSettings::josekiTreeSortOrder(), 2);
        JosekiSettings::josekiTreeSubLabelMode.set(3);
        QCOMPARE(JosekiSettings::josekiTreeSubLabelMode(), 3);
        JosekiSettings::josekiTreeCompactLayout.set(false);
        QCOMPARE(JosekiSettings::josekiTreeCompactLayout(), false);
        JosekiSettings::josekiTreeZoomPercent.set(130);
        QCOMPARE(JosekiSettings::josekiTreeZoomPercent(), 130);
        JosekiSettings::josekiTreeEdgeWeightEnabled.set(false);
        QCOMPARE(JosekiSettings::josekiTreeEdgeWeightEnabled(), false);
        JosekiSettings::josekiTreeEvalAccentEnabled.set(false);
        QCOMPARE(JosekiSettings::josekiTreeEvalAccentEnabled(), false);
        JosekiSettings::josekiTreePreviewVisible.set(false);
        QCOMPARE(JosekiSettings::josekiTreePreviewVisible(), false);
        JosekiSettings::josekiTreePreviewFlipped.set(true);
        QCOMPARE(JosekiSettings::josekiTreePreviewFlipped(), true);
        const QByteArray splitter("splitter-bytes");
        JosekiSettings::josekiTreeSplitterState.set(splitter);
        QCOMPARE(JosekiSettings::josekiTreeSplitterState(), splitter);
    }

    // ========================================
    // TsumeshogiSettings: 詰将棋設定
    // ========================================

    void tsumeshogiSettings()
    {
        QSize tsumSize(700, 600);
        TsumeshogiSettings::tsumeshogiGeneratorDialogSize.set(tsumSize);
        QCOMPARE(TsumeshogiSettings::tsumeshogiGeneratorDialogSize(), tsumSize);

        TsumeshogiSettings::tsumeshogiGeneratorFontSize.set(13);
        QCOMPARE(TsumeshogiSettings::tsumeshogiGeneratorFontSize(), 13);

        TsumeshogiSettings::tsumeshogiGeneratorTargetMoves.set(7);
        QCOMPARE(TsumeshogiSettings::tsumeshogiGeneratorTargetMoves(), 7);

        TsumeshogiSettings::tsumeshogiGeneratorMaxAttackPieces.set(5);
        QCOMPARE(TsumeshogiSettings::tsumeshogiGeneratorMaxAttackPieces(), 5);

        TsumeshogiSettings::tsumeshogiGeneratorMaxDefendPieces.set(3);
        QCOMPARE(TsumeshogiSettings::tsumeshogiGeneratorMaxDefendPieces(), 3);

        TsumeshogiSettings::tsumeshogiGeneratorAttackRange.set(4);
        QCOMPARE(TsumeshogiSettings::tsumeshogiGeneratorAttackRange(), 4);

        TsumeshogiSettings::tsumeshogiGeneratorTimeoutSec.set(120);
        QCOMPARE(TsumeshogiSettings::tsumeshogiGeneratorTimeoutSec(), 120);

        TsumeshogiSettings::tsumeshogiGeneratorMaxPositions.set(1000);
        QCOMPARE(TsumeshogiSettings::tsumeshogiGeneratorMaxPositions(), 1000);

        TsumeshogiSettings::tsumeshogiGeneratorLastSaveDirectory.set(QStringLiteral("/tmp/tsume"));
        QCOMPARE(TsumeshogiSettings::tsumeshogiGeneratorLastSaveDirectory(), QStringLiteral("/tmp/tsume"));

        TsumeshogiSettings::collectionDialogSize.set(QSize(1200, 850));
        QCOMPARE(TsumeshogiSettings::collectionDialogSize(), QSize(1200, 850));
        TsumeshogiSettings::CollectionPreferences collection;
        collection.lastFile = QStringLiteral("/tmp/problems.sfen");
        collection.pageSize = 50;
        collection.page = 7;
        collection.filter = 3;
        collection.timeoutSec = 30;
        TsumeshogiSettings::collectionPreferences.set(collection);
        const auto restored = TsumeshogiSettings::collectionPreferences();
        QCOMPARE(restored.lastFile, collection.lastFile);
        QCOMPARE(restored.pageSize, collection.pageSize);
        QCOMPARE(restored.page, collection.page);
        QCOMPARE(restored.filter, collection.filter);
        QCOMPARE(restored.timeoutSec, collection.timeoutSec);
        // 判定時間は範囲（1〜600秒）に収める
        using Collection = TsumeshogiSettings::CollectionPreferences;
        collection.timeoutSec = 0;
        TsumeshogiSettings::collectionPreferences.set(collection);
        QCOMPARE(TsumeshogiSettings::collectionPreferences().timeoutSec, Collection::kMinTimeoutSec);
        SettingsCommon::openSettings().setValue(QStringLiteral("TsumeCollection/timeout"), 9999);
        QCOMPARE(TsumeshogiSettings::collectionPreferences().timeoutSec, Collection::kMaxTimeoutSec);
    }

    // ========================================
    // DockSettings: ドック設定
    // ========================================

    void dockSettings_lockState()
    {
        DockSettings::docksLocked.set(true);
        QCOMPARE(DockSettings::docksLocked(), true);

        DockSettings::docksLocked.set(false);
        QCOMPARE(DockSettings::docksLocked(), false);
    }

    void dockSettings_layoutManagement()
    {
        QByteArray layoutData("test-layout-data-12345");
        DockSettings::saveDockLayout(QStringLiteral("TestLayout"), layoutData);

        QByteArray loaded = DockSettings::loadDockLayout(QStringLiteral("TestLayout"));
        QCOMPARE(loaded, layoutData);

        QStringList names = DockSettings::savedDockLayoutNames();
        QVERIFY(names.contains(QStringLiteral("TestLayout")));

        DockSettings::startupDockLayoutName.set(QStringLiteral("TestLayout"));
        QCOMPARE(DockSettings::startupDockLayoutName(), QStringLiteral("TestLayout"));

        DockSettings::deleteDockLayout(QStringLiteral("TestLayout"));
        QByteArray deleted = DockSettings::loadDockLayout(QStringLiteral("TestLayout"));
        QVERIFY(deleted.isEmpty());
    }

    /// SettingsCommon は SHOGIBOARDQ_CONFIG_HOME の切り替えに追従し、SettingsNotifier は変更を通知する
    void settingsCommonFollowsConfigHomeAndNotifies()
    {
        QSignalSpy changedSpy(&SettingsNotifier::instance(), &SettingsNotifier::settingChanged);

        const QByteArray previousHome = qgetenv("SHOGIBOARDQ_CONFIG_HOME");
        QTemporaryDir dirA;
        QTemporaryDir dirB;
        QVERIFY(dirA.isValid() && dirB.isValid());

        qputenv("SHOGIBOARDQ_CONFIG_HOME", dirA.path().toUtf8());
        const QString pathA = SettingsCommon::settingsFilePath();
        QVERIFY(pathA.startsWith(dirA.path()));
        GameSettings::jishogiScoreFontSize.set(17);
        QCOMPARE(GameSettings::jishogiScoreFontSize(), 17);
        QVERIFY(!changedSpy.isEmpty());
        QCOMPARE(changedSpy.last().at(0).toString(), QStringLiteral("FontSize/jishogiScore"));

        qputenv("SHOGIBOARDQ_CONFIG_HOME", dirB.path().toUtf8());
        const QString pathB = SettingsCommon::settingsFilePath();
        QVERIFY(pathB.startsWith(dirB.path()));
        QVERIFY(pathA != pathB);
        QCOMPARE(GameSettings::jishogiScoreFontSize(), GameSettings::jishogiScoreFontSize.defaultValue());
        GameSettings::jishogiScoreFontSize.set(19);
        QCOMPARE(GameSettings::jishogiScoreFontSize(), 19);

        qputenv("SHOGIBOARDQ_CONFIG_HOME", dirA.path().toUtf8());
        QCOMPARE(GameSettings::jishogiScoreFontSize(), 17);

        QVERIFY(SettingsCommon::resetAllSettings());
        QCOMPARE(GameSettings::jishogiScoreFontSize(), GameSettings::jishogiScoreFontSize.defaultValue());
        QVERIFY(!changedSpy.isEmpty());
        QCOMPARE(changedSpy.last().at(0).toString(), QString());

        if (previousHome.isEmpty()) qunsetenv("SHOGIBOARDQ_CONFIG_HOME");
        else qputenv("SHOGIBOARDQ_CONFIG_HOME", previousHome);
    }

    /// 読み取り専用操作（StructSetting・ListSetting・BoardAppearance・EngineProfileStore・DockSettings）が
    /// SettingsStore::generation() を進めないことを検証する
    void readOnlyAccessPreservesCacheGeneration()
    {
        // 初回初期化を完了させて世代を安定させる
        (void)AppearanceSettings::boardVisuals();
        (void)BoardAppearance::instance().state();
        (void)EngineProfileStore::loadEngines();
        (void)DockSettings::dockState(QStringLiteral("TestDock"), true);

        const quint64 genBefore = SettingsStore::generation();

        // StructSetting / ListSetting / StructListSetting の読み取り
        (void)AppearanceSettings::boardVisuals();
        (void)SoundSettings::pieceSoundTone();
        (void)AnalysisSettings::kifuAnalysisColumnWidths()();
        (void)NetworkSettings::csaServerHistory();

        // BoardAppearance::state()（pieceStyle / colors / visuals）の連続読み取り
        (void)BoardAppearance::instance().state();
        (void)BoardAppearance::instance().state();

        // EngineProfileStore / EngineSelectionSettings / DockSettings の読み取り
        (void)EngineProfileStore::loadEngines();
        (void)EngineProfileStore::loadOptions(QStringLiteral("NonExistentEngine"));
        (void)EngineSelectionSettings::savedSelectionName(EngineSelectionSettings::tsumeSearchSelection());
        (void)DockSettings::dockState(QStringLiteral("TestDock"), true);
        (void)DockSettings::dockLocked(QStringLiteral("TestDock"), false);
        (void)DockSettings::savedDockLayoutNames();
        (void)DockSettings::loadDockLayout(QStringLiteral("NoSuchLayout"));

        QCOMPARE(SettingsStore::generation(), genBefore);

        // 書き込み時は世代が確実に進む
        BoardVisuals visuals = AppearanceSettings::boardVisuals();
        visuals.woodGrain = !visuals.woodGrain;
        AppearanceSettings::setBoardVisuals(visuals);
        QVERIFY(SettingsStore::generation() > genBefore);
    }
};

QTEST_MAIN(Tst_SettingsRoundtrip)
#include "tst_settings_roundtrip.moc"
