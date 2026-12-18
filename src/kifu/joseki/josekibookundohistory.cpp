/// @file josekibookundohistory.cpp
/// @brief 定跡編集の差分／全件ハイブリッド Undo 履歴とネストグループ管理の実装

#include "josekibookundohistory.h"

#include <type_traits>
#include <utility>

bool JosekiBookUndoHistory::clear()
{
    const bool hadUndo = !m_stack.isEmpty();
    m_stack.clear();
    m_savedDepth = 0;
    m_groupDepth = 0;
    m_groupDescription.clear();
    m_groupSnapshots.clear();
    m_groupSeenKeys.clear();
    m_groupFullSnapshot.reset();
    m_groupHadChanges = false;
    return hadUndo;
}

bool JosekiBookUndoHistory::recordPositionChange(JosekiBook::PositionSnapshot before, const QString &description,
                                                 const JosekiBook &currentBook)
{
    if (m_groupDepth > 0) {
        m_groupHadChanges = true;
        if (m_groupFullSnapshot) return false;
        if (!m_groupSeenKeys.contains(before.key)) {
            if (m_groupSnapshots.size() >= kMaxDiffSnapshotPositions) {
                // グループ途中で差分上限を超えたため、グループ開始前の全件スナップショットへ切り替える
                JosekiBook beforeGroup = currentBook;
                beforeGroup.restorePositionSnapshot(before);
                for (const JosekiBook::PositionSnapshot &snap : std::as_const(m_groupSnapshots)) {
                    beforeGroup.restorePositionSnapshot(snap);
                }
                m_groupFullSnapshot = std::move(beforeGroup);
                m_groupSnapshots.clear();
                m_groupSeenKeys.clear();
                return false;
            }
            m_groupSeenKeys.insert(before.key);
            m_groupSnapshots.append(std::move(before));
        }
        return false;
    }

    QList<JosekiBook::PositionSnapshot> list;
    list.append(std::move(before));
    pushEntry(description, std::move(list));
    return true;
}

void JosekiBookUndoHistory::pushDiffSnapshots(QString description, QList<JosekiBook::PositionSnapshot> snapshots)
{
    pushEntry(std::move(description), std::move(snapshots));
}

void JosekiBookUndoHistory::pushFullSnapshot(QString description, JosekiBook previousBook)
{
    pushEntry(std::move(description), std::move(previousBook));
}

void JosekiBookUndoHistory::beginGroup(const QString &description)
{
    if (m_groupDepth == 0) {
        m_groupDescription = description;
        m_groupSnapshots.clear();
        m_groupSeenKeys.clear();
        m_groupFullSnapshot.reset();
        m_groupHadChanges = false;
    }
    ++m_groupDepth;
}

JosekiBookUndoHistory::GroupEndResult JosekiBookUndoHistory::endGroup()
{
    GroupEndResult result;
    if (m_groupDepth <= 0) return result;
    --m_groupDepth;
    if (m_groupDepth > 0) return result;

    QString desc = std::exchange(m_groupDescription, QString());
    QList<JosekiBook::PositionSnapshot> snapshots = std::exchange(m_groupSnapshots, {});
    std::optional<JosekiBook> fullSnapshot = std::exchange(m_groupFullSnapshot, std::nullopt);
    result.hadChanges = std::exchange(m_groupHadChanges, false);
    m_groupSeenKeys.clear();

    if (fullSnapshot) {
        pushEntry(std::move(desc), std::move(*fullSnapshot));
        result.pushedUndo = true;
    } else if (!snapshots.isEmpty()) {
        pushEntry(std::move(desc), std::move(snapshots));
        result.pushedUndo = true;
    }
    return result;
}

bool JosekiBookUndoHistory::undo(JosekiBook &target)
{
    if (m_stack.isEmpty()) return false;
    Entry entry = m_stack.takeLast();
    std::visit(
        [&target](auto &&payload) {
            using T = std::decay_t<decltype(payload)>;
            if constexpr (std::is_same_v<T, QList<JosekiBook::PositionSnapshot>>) {
                for (const JosekiBook::PositionSnapshot &snap : payload) {
                    target.restorePositionSnapshot(snap);
                }
            } else if constexpr (std::is_same_v<T, JosekiBook>) {
                target = std::move(payload);
            }
        },
        std::move(entry.state));
    return true;
}

void JosekiBookUndoHistory::pushEntry(QString description,
                                      std::variant<QList<JosekiBook::PositionSnapshot>, JosekiBook> state)
{
    if (m_savedDepth > depth()) {
        // 保存時点より戻った状態から新しい編集分岐を積んだため、以後の Undo 位置は保存済み内容と一致しない
        m_savedDepth = -1;
    }
    m_stack.append(Entry{std::move(description), std::move(state)});
    trim();
}

void JosekiBookUndoHistory::trim()
{
    int dropCount = 0;
    if (m_stack.size() > kMaxUndoSteps) {
        dropCount = static_cast<int>(m_stack.size()) - kMaxUndoSteps;
    }

    int fullCount = 0;
    for (qsizetype i = m_stack.size() - 1; i >= dropCount; --i) {
        if (!std::holds_alternative<JosekiBook>(m_stack.at(i).state)) continue;
        ++fullCount;
        if (fullCount > kMaxFullBookUndoSteps) {
            dropCount = static_cast<int>(i) + 1;
            break;
        }
    }

    if (dropCount <= 0) return;
    m_stack.remove(0, dropCount);
    if (m_savedDepth >= 0) {
        m_savedDepth = (m_savedDepth >= dropCount) ? (m_savedDepth - dropCount) : -1;
    }
}
