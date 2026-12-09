/// @file automationselectorregistry.cpp
/// @brief 自動化 API のウィジェット識別子レジストリの実装

#include "automationselectorregistry.h"

namespace {
constexpr QLatin1StringView kSelectorPrefix("@widget-");
} // namespace

AutomationSelectorRegistry::AutomationSelectorRegistry(QObject* parent)
    : QObject(parent)
{
}

AutomationSelectorRegistry& AutomationSelectorRegistry::instance()
{
    static AutomationSelectorRegistry inst;
    return inst;
}

bool AutomationSelectorRegistry::isSelector(QStringView text)
{
    return text.startsWith(kSelectorPrefix);
}

QString AutomationSelectorRegistry::selectorFor(QObject* object)
{
    if (!object) return QString();
    const auto it = m_objectToId.constFind(object);
    if (it != m_objectToId.cend()) return it.value();

    const QString id = QString(kSelectorPrefix) + QString::number(++m_nextId);
    m_objectToId.insert(object, id);
    m_idToObject.insert(id, object);
    connect(object, &QObject::destroyed, this, &AutomationSelectorRegistry::onObjectDestroyed);
    return id;
}

QString AutomationSelectorRegistry::existingSelector(const QObject* object) const
{
    if (!object) return QString();
    return m_objectToId.value(object);
}

QObject* AutomationSelectorRegistry::lookup(const QString& selector) const
{
    return m_idToObject.value(selector, nullptr);
}

void AutomationSelectorRegistry::onObjectDestroyed(QObject* object)
{
    const auto it = m_objectToId.find(object);
    if (it == m_objectToId.end()) return;
    m_idToObject.remove(it.value());
    m_objectToId.erase(it);
}
