#ifndef JOSEKIBOOKUNDOHISTORY_H
#define JOSEKIBOOKUNDOHISTORY_H

/// @file josekibookundohistory.h
/// @brief 定跡編集の差分／全件ハイブリッド Undo 履歴とネストグループ管理

#include <QByteArray>
#include <QList>
#include <QSet>
#include <QString>
#include <optional>
#include <variant>

#include "josekibook.h"

/**
 * @brief 定跡編集の Undo 履歴（局面差分スナップショットと全件スナップショットの併用）
 *
 * 1 局面単位の変更は PositionSnapshot として軽量に記録し、グループ内変更が上限局面数を
 * 超えた場合や定跡マージ等の大規模操作のみ全件 JosekiBook スナップショットへ切り替える。
 */
class JosekiBookUndoHistory
{
public:
    static constexpr int kMaxUndoSteps = 50;
    static constexpr int kMaxFullBookUndoSteps = 5;
    static constexpr qsizetype kMaxDiffSnapshotPositions = 500;

    /// endGroup() の結果（Undo エントリが積まれたか／内容変更があったか）
    struct GroupEndResult {
        bool pushedUndo = false;
        bool hadChanges = false;
    };

    bool isEmpty() const { return m_stack.isEmpty(); }
    int depth() const { return static_cast<int>(m_stack.size()); }
    bool inGroup() const { return m_groupDepth > 0; }
    bool isAtSavedDepth() const { return depth() == m_savedDepth; }
    QString topDescription() const { return m_stack.isEmpty() ? QString() : m_stack.constLast().description; }

    /// 現在のスタック位置を「保存済み状態」として記録する
    void markSaved() { m_savedDepth = depth(); }

    /// 履歴と進行中グループをすべて破棄する。元々 Undo 履歴があったら true
    bool clear();

    /// 単一局面の変更前スナップショットを記録する（グループ外なら即 Undo 積載して true）
    bool recordPositionChange(JosekiBook::PositionSnapshot before, const QString &description,
                              const JosekiBook &currentBook);

    /// 複数局面の差分スナップショットを 1 件の Undo として積む
    void pushDiffSnapshots(QString description, QList<JosekiBook::PositionSnapshot> snapshots);
    /// 全件スナップショットを 1 件の Undo として積む
    void pushFullSnapshot(QString description, JosekiBook previousBook);

    /// ネスト可能な Undo グループを開始／終了する
    void beginGroup(const QString &description);
    GroupEndResult endGroup();

    /// 直前の変更を target へ復元する。復元できたら true
    bool undo(JosekiBook &target);

private:
    struct Entry {
        QString description;
        std::variant<QList<JosekiBook::PositionSnapshot>, JosekiBook> state;
    };

    void pushEntry(QString description, std::variant<QList<JosekiBook::PositionSnapshot>, JosekiBook> state);
    void trim();

    QList<Entry> m_stack;
    int m_savedDepth = 0;
    int m_groupDepth = 0;
    QString m_groupDescription;
    QList<JosekiBook::PositionSnapshot> m_groupSnapshots;
    QSet<QByteArray> m_groupSeenKeys;
    std::optional<JosekiBook> m_groupFullSnapshot;
    bool m_groupHadChanges = false;
};

#endif // JOSEKIBOOKUNDOHISTORY_H
