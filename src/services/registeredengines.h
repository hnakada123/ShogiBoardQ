#ifndef REGISTEREDENGINES_H
#define REGISTEREDENGINES_H

/// @file registeredengines.h
/// @brief 登録エンジンの一覧と、名前・実行ファイルでの検索

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

#include "engineentry.h"

/**
 * @brief 登録エンジンの一覧（登録の順）と、名前・実行ファイルでの検索
 *
 * 保存形式は EngineProfileStore だけが知る（読むのは load()、書くのは EngineProfileStore::saveEngines）。
 * 検索と登録名の規則はここだけで行う（GUI・CLI・エンジンの登録で同じ）。
 */
class RegisteredEngines
{
public:
    RegisteredEngines() = default;
    explicit RegisteredEngines(QList<EngineEntry> entries) : m_entries(std::move(entries)) {}

    /// 設定ファイルに登録された一覧
    static RegisteredEngines load();

    const QList<EngineEntry>& entries() const { return m_entries; }
    bool isEmpty() const { return m_entries.isEmpty(); }
    /// 登録の順の名前
    QStringList names() const;

    /// 名前で探した位置（見つからなければ -1）
    int indexOfName(const QString& name) const;
    /// 実行ファイルのパス（正規化して比べる）で探した位置（見つからなければ -1）
    int indexOfPath(const QString& path) const;
    std::optional<EngineEntry> findByName(const QString& name) const;
    std::optional<EngineEntry> findByPath(const QString& path) const;

    /// 登録で重ならない名前（同じ名前の登録があれば「名前 (2)」のように番号を付ける）
    QString uniqueName(const QString& name) const;
    /// 比べるときの実行ファイルのパス（シンボリックリンクと "." などを解いた絶対パス。無いファイルは絶対パス）
    static QString canonicalPath(const QString& path);

    /// 登録の順の最後に足す
    void append(const EngineEntry& entry) { m_entries.append(entry); }
    /// 位置 index に挿入する（範囲外は端に丸める）
    void insert(int index, const EngineEntry& entry);
    /// ユーザー登録エンジンのみ（内蔵エンジンを除いたもの）のパス検索
    int indexOfUserPath(const QString& path) const;
    std::optional<EngineEntry> findUserByPath(const QString& path) const;
    /// ユーザー登録エンジンの件数（先頭から続く非内蔵エンジンの数）
    int userEngineCount() const;
    /// 位置 index の登録を消す（範囲外なら何もしない）
    void removeAt(int index);
    /// 位置 from の登録を位置 to へ動かす（どちらかが範囲外なら何もしない）
    void move(int from, int to);
    /// 位置 index の登録の実行ファイルを替える（名前・作者・保存した設定はそのまま。範囲外なら何もしない）
    void setPath(int index, const QString& path);

private:
    QList<EngineEntry> m_entries;
};

#endif // REGISTEREDENGINES_H
