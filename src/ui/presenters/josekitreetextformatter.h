#ifndef JOSEKITREETEXTFORMATTER_H
#define JOSEKITREETEXTFORMATTER_H

/// @file josekitreetextformatter.h
/// @brief 定跡ツリーのステータス文・空状態文言・選択ノード詳細行の整形ヘルパ

#include <QString>

#include "josekitree.h"

/**
 * @brief 定跡ツリーの表示文言（ステータス・空状態・選択ノード詳細）を組み立てる純プレゼンタ
 */
class JosekiTreeTextFormatter
{
public:
    enum class EmptyReason {
        P2pRestricted,
        DisplayPaused,
        NoBookLoaded,
    };

    struct EmptyStateText {
        QString message;
        QString status;
    };

    /// スナップショットと定跡ファイルパスからステータス文を組み立てる
    static QString buildStatusText(const JosekiTree::Snapshot &snapshot, const QString &filePath);

    /// 空状態（P2P 制限・表示停止・定跡未読込）の案内文とステータス文言を返す
    static EmptyStateText emptyStateText(EmptyReason reason);

    /// 該当する定跡手がない場合の案内文を返す
    static QString noMatchingMovesMessage();

    /// 選択中ノードの詳細行（フッター表示用）を組み立てる
    static QString formatDetailLine(const JosekiTree::Node &node);
};

#endif // JOSEKITREETEXTFORMATTER_H
