#ifndef AUTOMATIONSELECTORREGISTRY_H
#define AUTOMATIONSELECTORREGISTRY_H

/// @file automationselectorregistry.h
/// @brief 自動化 API のウィジェット識別子（@widget-N）を O(1) 管理する非破壊レジストリ

#include <QHash>
#include <QObject>
#include <QString>

/**
 * @brief QObject と自動化セレクタ（@widget-N）の双方向対応を管理するレジストリ
 *
 * QObject の動的プロパティを書き換えずに識別子を割り当て、オブジェクト破棄時に
 * QObject::destroyed シグナルで自動的にエントリを除去する。
 * 検索（lookup / existingSelector）は対象オブジェクトを一切変更しない。
 */
class AutomationSelectorRegistry : public QObject
{
    Q_OBJECT

public:
    explicit AutomationSelectorRegistry(QObject* parent = nullptr);
    ~AutomationSelectorRegistry() override = default;
    AutomationSelectorRegistry(const AutomationSelectorRegistry&) = delete;
    AutomationSelectorRegistry& operator=(const AutomationSelectorRegistry&) = delete;

    /// コンテキスト未指定時・単体テスト向けのフォールバック用既定インスタンス
    static AutomationSelectorRegistry& instance();

    /// 文字列が本レジストリのセレクタ形式（@widget-...）かどうかを返す
    static bool isSelector(QStringView text);

    /// object に対する安定識別子（@widget-N）を返す（未登録なら新規採番する）
    QString selectorFor(QObject* object);

    /// 既に割り当て済みの識別子を返す（未登録なら空文字列。状態を変更しない）
    QString existingSelector(const QObject* object) const;

    /// 識別子（@widget-N）から対応する QObject を O(1) で返す（存在しなければ nullptr）
    QObject* lookup(const QString& selector) const;

private slots:
    void onObjectDestroyed(QObject* object);

private:
    QHash<const QObject*, QString> m_objectToId;
    QHash<QString, QObject*> m_idToObject;
    quint64 m_nextId = 0;
};

#endif // AUTOMATIONSELECTORREGISTRY_H
