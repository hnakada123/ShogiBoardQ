/// @file appearancesettings.cpp
/// @brief 対局画面の外観と外観ダイアログの設定の永続化実装

#include "appearancesettings.h"
#include "custompiecepack.h"
#include "settingsstore.h"

#include <QSettings>

namespace AppearanceSettings {

namespace {
constexpr char kPieceStyle[] = "UI/pieceStyle";
constexpr char kBoardWoodGrain[] = "BoardVisuals/woodGrain";
constexpr char kStandWoodGrain[] = "BoardVisuals/standWoodGrain";
constexpr char kBoardPieceShadow[] = "BoardVisuals/pieceShadow";
constexpr char kBoardPieceScale[] = "BoardVisuals/pieceScale";
constexpr char kAppearanceSection[] = "UI/appearanceSection";

const StructSetting<BoardVisuals>& visualsSetting()
{
    static const StructSetting<BoardVisuals> setting{
        {SettingField<BoardVisuals>::of(kBoardWoodGrain, &BoardVisuals::woodGrain),
         SettingField<BoardVisuals>::of(kStandWoodGrain, &BoardVisuals::standWoodGrain),
         SettingField<BoardVisuals>::of(kBoardPieceShadow, &BoardVisuals::pieceShadow),
         SettingField<BoardVisuals>::of(kBoardPieceScale, &BoardVisuals::pieceScale)},
        &BoardVisuals::normalized};
    return setting;
}
QString resolveSectionId(const QString& saved)
{
    // 背景タブの追加前は、タブの番号（駒・将棋盤・駒台・対局者情報・詳細）で保存していた
    bool ok = false;
    const int legacy = saved.toInt(&ok);
    if (!ok) return saved;
    static const char* const kLegacySections[] = {"pieces", "board", "stand", "information", "details"};
    return legacy >= 0 && legacy < 5 ? QString::fromLatin1(kLegacySections[legacy]) : QStringLiteral("pieces");
}
} // namespace

// --- 外観 ---

void migrateLegacy()
{
    if (SettingsStore::contains(QLatin1StringView(kPieceStyle))) {
        const QString style = SettingsStore::readVariant(QLatin1StringView(kPieceStyle), QString()).toString();
        if (!PieceStyleCatalog::contains(style) && !CustomPiecePack::isCustomStyleId(style)) {
            // 糸柾（wood_straight）と廃止済みの旧セットは、糸柾を採用した標準セットへ移行する。
            // custom: プレフィックス付きのユーザー自作駒は一時欠損時も設定を上書きしない。
            SettingsStore::writeVariant(QLatin1StringView(kPieceStyle), PieceStyleCatalog::standardId());
        }
    }
    if (SettingsStore::contains(QLatin1StringView(kBoardWoodGrain))
        && !SettingsStore::contains(QLatin1StringView(kStandWoodGrain))) {
        SettingsStore::writeVariant(QLatin1StringView(kStandWoodGrain),
                                    SettingsStore::readVariant(QLatin1StringView(kBoardWoodGrain), QVariant()));
    }
    if (SettingsStore::contains(QLatin1StringView(kAppearanceSection))) {
        const QString saved = SettingsStore::readVariant(QLatin1StringView(kAppearanceSection), QString()).toString();
        const QString resolved = resolveSectionId(saved);
        if (resolved != saved) {
            SettingsStore::writeVariant(QLatin1StringView(kAppearanceSection), resolved);
        }
    }
}

QString rawPieceStyle()
{
    return SettingsStore::readVariant(QLatin1StringView(kPieceStyle), PieceStyleCatalog::standardId()).toString();
}

QString pieceStyle()
{
    const QString style = rawPieceStyle();
    return PieceStyleCatalog::contains(style) ? style : PieceStyleCatalog::standardId();
}

void setPieceStyle(const QString& style)
{
    SettingsStore::writeVariant(QLatin1StringView(kPieceStyle),
                                PieceStyleCatalog::contains(style) ? style : PieceStyleCatalog::standardId());
}

BoardColors boardColors()
{
    BoardColors colors;
    for (const BoardColors::Field& field : BoardColors::fields()) {
        QColor& color = colors.*field.member;
        color = QColor(
            SettingsStore::readVariant(QLatin1StringView(field.key), color.name(QColor::HexArgb)).toString());
    }
    return colors.normalized();
}

void setBoardColors(const BoardColors& colors)
{
    const BoardColors normalized = colors.normalized();
    SettingsStore::withWriteAccess(
        [&normalized](QSettings& s) {
            for (const BoardColors::Field& field : BoardColors::fields()) {
                const QColor color = normalized.*field.member;
                s.setValue(QLatin1StringView(field.key),
                           color.name(color.alpha() == 255 ? QColor::HexRgb : QColor::HexArgb));
            }
        },
        u"BoardColors");
}

BoardVisuals boardVisuals()
{
    BoardVisuals visuals = visualsSetting()();
    // 駒台の木目を分ける前の版は、将棋盤の木目の設定だけを保存していた
    if (!StructSetting<BoardVisuals>::isSaved(kStandWoodGrain)) visuals.standWoodGrain = visuals.woodGrain;
    return visuals;
}

void setBoardVisuals(const BoardVisuals& visuals)
{
    visualsSetting().set(visuals);
}

// --- 外観ダイアログ ---

QString appearanceSection()
{
    const auto saved =
        SettingsStore::readVariant(QLatin1StringView(kAppearanceSection), QStringLiteral("pieces")).toString();
    return resolveSectionId(saved);
}

void setAppearanceSection(const QString& id)
{
    SettingsStore::writeVariant(QLatin1StringView(kAppearanceSection), id);
}

} // namespace AppearanceSettings
