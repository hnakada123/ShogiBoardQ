/// @file uisettingsmigrator.cpp
/// @brief UI モデル列構造に依存する設定の起動時冪等マイグレータ実装

#include "uisettingsmigrator.h"

#include "analysissettings.h"
#include "josekisettings.h"
#include "josekitablemodel.h"
#include "kifuanalysislistmodel.h"
#include "settingscommon.h"
#include "settingsstore.h"
#include "shogienginethinkingmodel.h"

#include <QSettings>

namespace UiSettingsMigrator {

namespace {

inline constexpr SettingKey<int> kUiSchemaVersionKey{"Meta/uiSchemaVersion", 0};

/// 以前の版が2つ目のエンジンの表の列幅を別に保存していた配列のキー
constexpr char kLegacySecondEngineColumnWidths[] = "ThinkingView/columnWidths1";

/// 列を組み替える前の棋譜解析の結果の表の、読み筋より前の列数（判定列追加後の 8 列と追加前の 7 列）
constexpr int kLegacyKifuAnalysisColumns = 8;
constexpr int kLegacyMoveColumn = 0;
constexpr int kLegacyCandidateColumn = 1;

void migrateThinkingViewColumnWidths()
{
    const QString legacyKey = QString::fromLatin1(kLegacySecondEngineColumnWidths);
    const ListSetting<int> matchWidths = AnalysisSettings::thinkingViewColumnWidths(AnalysisSettings::ThinkingTable::Match);
    if (SettingsStore::readView().contains(legacyKey + QStringLiteral("/size"))) {
        if (matchWidths().isEmpty()) {
            matchWidths.set(ListSetting<int>{legacyKey, matchWidths.itemKey()}());
        }
        SettingsStore::withWriteAccess([&](QSettings& settings) {
            settings.remove(legacyKey);
        });
    }

    // 上下限の列を足す前の保存（列が1つ少ない）は、上下限の列に 0 を入れて盤面・読み筋の位置をずらす
    for (const auto table : {AnalysisSettings::ThinkingTable::Match, AnalysisSettings::ThinkingTable::Consideration}) {
        const ListSetting<int> widths = AnalysisSettings::thinkingViewColumnWidths(table);
        QList<int> saved = widths();
        if (saved.size() == ShogiEngineThinkingModel::ColumnCount - 1) {
            saved.insert(ShogiEngineThinkingModel::BoundColumn, 0);
            widths.set(saved);
        }
    }
}

void migrateKifuAnalysisColumnWidths()
{
    const ListSetting<int> widths = AnalysisSettings::kifuAnalysisColumnWidths();
    const QString& key = widths.arrayKey();

    // 以前の版は同じキーに1つの値（QVariantList）で保存していた。配列に置き換える
    const QVariant legacy = SettingsStore::readView().value(key);
    if (legacy.isValid()) {
        QList<int> values;
        const QVariantList list = legacy.toList();
        values.reserve(list.size());
        for (const QVariant& value : list) values.append(qMax(0, value.toInt()));
        SettingsStore::withWriteAccess([&](QSettings& s) {
            s.remove(key);
        });
        widths.set(values);
    }

    // 列を組み替える前の保存（8列・7列）は、指し手と候補手の幅だけを今の列の位置へ移す
    const QList<int> saved = widths();
    if (saved.size() == kLegacyKifuAnalysisColumns || saved.size() == kLegacyKifuAnalysisColumns - 1) {
        QList<int> moved(KifuAnalysisListModel::PvColumn, 0);
        moved[KifuAnalysisListModel::MoveColumn] = saved.at(kLegacyMoveColumn);
        moved[KifuAnalysisListModel::CandidateColumn] = saved.at(kLegacyCandidateColumn);
        widths.set(moved);
    }
}

void migrateJosekiWindowColumnWidths()
{
    const ListSetting<int> widths = JosekiSettings::josekiWindowColumnWidths();
    // 比率の列を足す前の保存（列が1つ少ない）は、比率より前の列の幅だけを残す
    QList<int> saved = widths();
    if (saved.size() == JosekiTableModel::ColumnCount - 1) {
        saved.resize(JosekiTableModel::Ratio);
        widths.set(saved);
    }
}

} // namespace

void migrateIfNeeded()
{
    if (kUiSchemaVersionKey() >= kCurrentSchemaVersion) return;
    migrateAll();
}

void migrateAll()
{
    migrateThinkingViewColumnWidths();
    migrateKifuAnalysisColumnWidths();
    migrateJosekiWindowColumnWidths();
    if (kUiSchemaVersionKey() < kCurrentSchemaVersion) {
        kUiSchemaVersionKey.set(kCurrentSchemaVersion);
    }
    SettingsCommon::sync();
}

} // namespace UiSettingsMigrator
