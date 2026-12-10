/// @file josekibookview.cpp
/// @brief 読み取り専用の定跡スナップショット値型（JosekiBookView）の実装

#include "josekibookview.h"

JosekiBookView::JosekiBookView(std::shared_ptr<const JosekiBookSource> source)
    : m_storage(source ? std::variant<JosekiBook, std::shared_ptr<const JosekiBookSource>>(std::move(source))
                       : std::variant<JosekiBook, std::shared_ptr<const JosekiBookSource>>(JosekiBook{}))
{
}

bool JosekiBookView::isReadOnly() const
{
    return std::holds_alternative<std::shared_ptr<const JosekiBookSource>>(m_storage);
}

bool JosekiBookView::isEmpty() const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return !(*src) || (*src)->isEmpty();
    }
    return std::get<JosekiBook>(m_storage).isEmpty();
}

std::optional<int> JosekiBookView::knownPositionCount() const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return (*src) ? (*src)->positionCount() : std::optional<int>(0);
    }
    return std::get<JosekiBook>(m_storage).positionCount();
}

bool JosekiBookView::contains(const QString &sfen) const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return (*src) && (*src)->contains(sfen);
    }
    return std::get<JosekiBook>(m_storage).contains(sfen);
}

QString JosekiBookView::registeredSfen(const QString &sfen) const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return (*src) ? (*src)->registeredSfen(sfen) : QString();
    }
    return std::get<JosekiBook>(m_storage).registeredSfen(sfen);
}

QList<int> JosekiBookView::registeredPlies(const QString &sfen) const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return (*src) ? (*src)->registeredPlies(sfen) : QList<int>{};
    }
    return std::get<JosekiBook>(m_storage).registeredPlies(sfen);
}

QList<JosekiMove> JosekiBookView::movesAt(const QString &sfen) const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return (*src) ? (*src)->movesAt(sfen) : QList<JosekiMove>{};
    }
    return std::get<JosekiBook>(m_storage).movesAt(sfen);
}

QList<JosekiMove> JosekiBookView::movesAt(const Position &position) const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return (*src) ? (*src)->movesAt(position) : QList<JosekiMove>{};
    }
    return std::get<JosekiBook>(m_storage).movesAt(position);
}

JosekiPositionLookup JosekiBookView::lookupPosition(const QString &sfen) const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return (*src) ? (*src)->lookupPosition(sfen) : JosekiPositionLookup{};
    }
    return std::get<JosekiBook>(m_storage).lookupPosition(sfen);
}

bool JosekiBookView::hasMove(const QString &sfen, const QString &usiMove) const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return (*src) && (*src)->hasMove(sfen, usiMove);
    }
    return std::get<JosekiBook>(m_storage).hasMove(sfen, usiMove);
}

QString JosekiBookView::leadingMove(const QString &sfen) const
{
    if (const auto *src = std::get_if<std::shared_ptr<const JosekiBookSource>>(&m_storage)) {
        return (*src) ? (*src)->leadingMove(sfen) : QString();
    }
    return std::get<JosekiBook>(m_storage).leadingMove(sfen);
}
