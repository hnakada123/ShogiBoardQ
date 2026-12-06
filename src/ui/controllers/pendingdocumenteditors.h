#ifndef PENDINGDOCUMENTEDITORS_H
#define PENDINGDOCUMENTEDITORS_H

/// @file pendingdocumenteditors.h
/// @brief UI 層で未確定の文書編集（対局情報欄・コメント欄）を一元的に確定・問い合わせするガード

#include <QList>
#include <QObject>
#include <QPointer>
#include <functional>

/**
 * @brief 文書（KifuDocument）へまだ書き戻されていない UI 入力をまとめて扱う
 *
 * ドメイン層の KifuDocument が UI 層へ逆依存（Hooks コールバック）しないよう、
 * 未確定編集の確認・確定を UI／アプリ境界へ分離する。各編集元を QPointer で監視するため、
 * ウィンドウ破棄途中で呼ばれてもダングリング参照を起こさない。
 */
class PendingDocumentEditors
{
public:
    void add(QObject* owner, std::function<void()> commit, std::function<bool()> hasPending)
    {
        m_entries.append(Entry{owner, std::move(commit), std::move(hasPending)});
    }

    void clear() { m_entries.clear(); }

    /// 未確定の編集が1つでもあるか
    bool hasPendingEdits() const
    {
        for (const Entry& entry : m_entries) {
            if (entry.owner && entry.hasPending && entry.hasPending()) return true;
        }
        return false;
    }

    /// すべての未確定入力を文書へ確定する
    void commitAll() const
    {
        for (const Entry& entry : m_entries) {
            if (entry.owner && entry.commit) entry.commit();
        }
    }

private:
    struct Entry {
        QPointer<QObject> owner;
        std::function<void()> commit;
        std::function<bool()> hasPending;
    };

    QList<Entry> m_entries;
};

#endif // PENDINGDOCUMENTEDITORS_H
