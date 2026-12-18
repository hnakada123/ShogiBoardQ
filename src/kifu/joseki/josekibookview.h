#ifndef JOSEKIBOOKVIEW_H
#define JOSEKIBOOKVIEW_H

/// @file josekibookview.h
/// @brief 読み取り専用の定跡スナップショット値型（インメモリ定跡・オンザフライ参照の統一ファサード）

#include <QList>
#include <QString>
#include <memory>
#include <optional>
#include <utility>
#include <variant>

#include "josekibook.h"
#include "josekibooksource.h"
#include "josekitypes.h"
#include "shogiposition.h"

/**
 * @brief 読み取り専用の定跡スナップショット値型（全件メモリ保持型・オンザフライ参照型を透過的に扱う）
 *
 * 対局（MatchStartOptions / JosekiMovePicker）や棋譜展開・定跡外れ検出（JosekiLines）へ渡す。
 * JosekiBook からの暗黙変換を備えており、既存の呼び出し側を壊さずにオンザフライ定跡へ対応する。
 */
class JosekiBookView
{
public:
    JosekiBookView() = default;
    /// 編集可能なインメモリ定跡からのスナップショット（暗黙変換可）
    JosekiBookView(JosekiBook book) : m_storage(std::move(book)) {}
    /// オンザフライ／読み取り専用参照元からのスナップショット
    explicit JosekiBookView(std::shared_ptr<const JosekiBookSource> source);

    bool isReadOnly() const;
    bool isEmpty() const;
    /// 総局面数（オンザフライで不明な場合は std::nullopt）
    std::optional<int> knownPositionCount() const;
    int positionCount() const { return knownPositionCount().value_or(0); }

    bool contains(const QString &sfen) const;
    QString registeredSfen(const QString &sfen) const;
    QList<int> registeredPlies(const QString &sfen) const;
    QList<JosekiMove> movesAt(const QString &sfen) const;
    QList<JosekiMove> movesAt(const Position &position) const;
    JosekiPositionLookup lookupPosition(const QString &sfen) const;
    bool hasMove(const QString &sfen, const QString &usiMove) const;
    QString leadingMove(const QString &sfen) const;

private:
    friend class JosekiBookSession;

    JosekiBook *editableBook() { return std::get_if<JosekiBook>(&m_storage); }
    const JosekiBook *editableBook() const { return std::get_if<JosekiBook>(&m_storage); }
    void setEditableBook(JosekiBook book) { m_storage.emplace<JosekiBook>(std::move(book)); }
    void setReadOnlySource(std::shared_ptr<const JosekiBookSource> source)
    {
        if (source) {
            m_storage.emplace<std::shared_ptr<const JosekiBookSource>>(std::move(source));
        } else {
            m_storage.emplace<JosekiBook>();
        }
    }

    std::variant<JosekiBook, std::shared_ptr<const JosekiBookSource>> m_storage;
};

#endif // JOSEKIBOOKVIEW_H
