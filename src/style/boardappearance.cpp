/// @file boardappearance.cpp
/// @brief 対局画面の外観の持ち主の実装

#include "boardappearance.h"
#include "appearancesettings.h"
#include "piecestylecatalog.h"
#include "settingsstore.h"

BoardAppearance::BoardAppearance()
{
    connect(&PiecePackRepository::instance(), &PiecePackRepository::packsChanged,
            this, &BoardAppearance::onPacksChanged);
}

BoardAppearance& BoardAppearance::instance()
{
    static BoardAppearance appearance;
    return appearance;
}

QString BoardAppearance::pieceStyle() const
{
    const quint64 settingsGen = SettingsStore::generation();
    const quint64 catalogGen = PieceStyleCatalog::generation();
    if (!m_pieceStyleCached || m_pieceStyleSettingsGen != settingsGen || m_pieceStyleCatalogGen != catalogGen) {
        m_pieceStyle = AppearanceSettings::pieceStyle();
        m_pieceStyleSettingsGen = SettingsStore::generation();
        m_pieceStyleCatalogGen = PieceStyleCatalog::generation();
        m_pieceStyleCached = true;
    }
    return m_pieceStyle;
}

void BoardAppearance::setPieceStyle(const QString& style)
{
    if (!PieceStyleCatalog::contains(style) || style == pieceStyle()) return;
    AppearanceSettings::setPieceStyle(style);
    m_pieceStyle = style;
    m_pieceStyleSettingsGen = SettingsStore::generation();
    m_pieceStyleCatalogGen = PieceStyleCatalog::generation();
    m_pieceStyleCached = true;
    emit pieceStyleChanged();
}

BoardColors BoardAppearance::colors() const
{
    const quint64 settingsGen = SettingsStore::generation();
    if (!m_colorsCached || m_colorsSettingsGen != settingsGen) {
        m_colors = AppearanceSettings::boardColors();
        m_colorsSettingsGen = SettingsStore::generation();
        m_colorsCached = true;
    }
    return m_colors;
}

void BoardAppearance::setColors(const BoardColors& colors)
{
    const BoardColors normalized = colors.normalized();
    if (normalized == this->colors()) return;
    AppearanceSettings::setBoardColors(normalized);
    m_colors = normalized;
    m_colorsSettingsGen = SettingsStore::generation();
    m_colorsCached = true;
    emit colorsChanged();
}

BoardVisuals BoardAppearance::visuals() const
{
    const quint64 settingsGen = SettingsStore::generation();
    if (!m_visualsCached || m_visualsSettingsGen != settingsGen) {
        m_visuals = AppearanceSettings::boardVisuals();
        m_visualsSettingsGen = SettingsStore::generation();
        m_visualsCached = true;
    }
    return m_visuals;
}

void BoardAppearance::setVisuals(const BoardVisuals& visuals)
{
    const auto normalized = visuals.normalized();
    if (normalized == this->visuals()) return;
    AppearanceSettings::setBoardVisuals(normalized);
    m_visuals = normalized;
    m_visualsSettingsGen = SettingsStore::generation();
    m_visualsCached = true;
    emit visualsChanged();
}

AppearanceState BoardAppearance::state() const
{
    return {pieceStyle(), colors(), visuals()};
}

void BoardAppearance::apply(const AppearanceState& state)
{
    setPieceStyle(state.pieceStyle);
    setColors(state.colors);
    setVisuals(state.visuals);
}

void BoardAppearance::notifyPieceStyleReloaded()
{
    m_pieceStyleCached = false;
    emit pieceStyleChanged();
}

void BoardAppearance::onPacksChanged(PiecePackRepository::ChangeKind kind, const QString& styleId)
{
    switch (kind) {
    case PiecePackRepository::ChangeKind::Added:
        m_pieceStyleCached = false;
        break;
    case PiecePackRepository::ChangeKind::Updated: {
        const QString current = m_pieceStyleCached ? m_pieceStyle : AppearanceSettings::rawPieceStyle();
        m_pieceStyleCached = false;
        if (!styleId.isEmpty() && current == styleId) {
            emit pieceStyleChanged();
        }
        break;
    }
    case PiecePackRepository::ChangeKind::Removed: {
        const bool wasSelected = (m_pieceStyleCached && m_pieceStyle == styleId)
            || (!styleId.isEmpty() && AppearanceSettings::rawPieceStyle() == styleId);
        if (wasSelected) {
            const QString stdId = PieceStyleCatalog::standardId();
            AppearanceSettings::setPieceStyle(stdId);
            m_pieceStyle = stdId;
            m_pieceStyleSettingsGen = SettingsStore::generation();
            m_pieceStyleCatalogGen = PieceStyleCatalog::generation();
            m_pieceStyleCached = true;
            emit pieceStyleChanged();
        } else {
            m_pieceStyleCached = false;
        }
        break;
    }
    case PiecePackRepository::ChangeKind::Reloaded:
        m_pieceStyleCached = false;
        emit pieceStyleChanged();
        break;
    }
}
