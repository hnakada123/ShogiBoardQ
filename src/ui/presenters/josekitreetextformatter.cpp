/// @file josekitreetextformatter.cpp
/// @brief 定跡ツリーのステータス文・空状態文言・選択ノード詳細行の整形実装

#include "josekitreetextformatter.h"

#include "texttruncate.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QLocale>
#include <QStringList>

namespace {

QString formatSignedScore(int value)
{
    return value > 0 ? QStringLiteral("+%1").arg(value) : QString::number(value);
}

} // namespace

QString JosekiTreeTextFormatter::buildStatusText(const JosekiTree::Snapshot &snapshot, const QString &filePath)
{
    QStringList parts;
    if (!filePath.isEmpty()) parts.append(QFileInfo(filePath).fileName());
    if (snapshot.bookReadOnly) {
        parts.append(QCoreApplication::translate("JosekiTreeWindowController", "読取専用（オンザフライ）"));
    }
    parts.append(QCoreApplication::translate("JosekiTreeWindowController", "表示手数: %1ノード")
                     .arg(snapshot.moveNodeCount()));
    if (snapshot.transpositionCount > 0) {
        parts.append(QCoreApplication::translate("JosekiTreeWindowController", "合流: %1")
                         .arg(snapshot.transpositionCount));
    }
    if (snapshot.truncated) {
        parts.append(QCoreApplication::translate("JosekiTreeWindowController", "上限到達のため一部省略"));
    }
    parts.append(QCoreApplication::translate("JosekiTreeWindowController", "%1 ms").arg(snapshot.elapsedMs));
    return parts.join(QStringLiteral("  |  "));
}

JosekiTreeTextFormatter::EmptyStateText JosekiTreeTextFormatter::emptyStateText(EmptyReason reason)
{
    switch (reason) {
    case EmptyReason::P2pRestricted:
        return {
            QCoreApplication::translate("JosekiTreeWindowController", "P2P対局中は定跡ツリーを表示できません。"),
            QCoreApplication::translate("JosekiTreeWindowController", "表示制限中"),
        };
    case EmptyReason::DisplayPaused:
        return {
            QCoreApplication::translate("JosekiTreeWindowController", "定跡ウィンドウで表示が停止されています。"),
            QCoreApplication::translate("JosekiTreeWindowController", "定跡表示停止中"),
        };
    case EmptyReason::NoBookLoaded:
        return {
            QCoreApplication::translate(
                "JosekiTreeWindowController",
                "定跡ファイルが開かれていません。\n定跡ウィンドウから定跡ファイル(.db / .ybb / .sbk / .bin)を開いてください。"),
            QCoreApplication::translate("JosekiTreeWindowController", "定跡未読込"),
        };
    }
    return {};
}

QString JosekiTreeTextFormatter::noMatchingMovesMessage()
{
    return QCoreApplication::translate("JosekiTreeWindowController",
                                       "この局面（および現在の絞り込み条件）に該当する定跡手がありません。");
}

QString JosekiTreeTextFormatter::formatDetailLine(const JosekiTree::Node &node)
{
    if (node.id == 0) {
        return QCoreApplication::translate("JosekiTreeWindowController", "起点局面（%1手目） | %2")
            .arg(node.ply)
            .arg(node.afterSfen);
    }
    QStringList parts;
    parts.append(QCoreApplication::translate("JosekiTreeWindowController", "%1手目 %2")
                     .arg(node.ply)
                     .arg(node.tooltipMove));
    if (!node.nextMoveLabel.isEmpty()) {
        parts.append(QCoreApplication::translate("JosekiTreeWindowController", "応手:%1").arg(node.nextMoveLabel));
    }
    if (node.bookMove.value != 0 || node.bookMove.depth > 0) {
        parts.append(QCoreApplication::translate("JosekiTreeWindowController", "評価:%1(d%2)")
                         .arg(formatSignedScore(node.bookMove.value))
                         .arg(node.bookMove.depth));
    }
    if (node.bookMove.frequency > 0 || node.ratioPercent) {
        QString freq = QCoreApplication::translate("JosekiTreeWindowController", "頻度:%1")
                           .arg(QLocale().toString(node.bookMove.frequency));
        if (node.ratioPercent) freq += QStringLiteral("(%1%)").arg(QString::number(*node.ratioPercent, 'f', 1));
        parts.append(freq);
    }
    const QString comment = node.bookMove.comment.trimmed();
    if (!comment.isEmpty()) {
        constexpr qsizetype kMaxDetailCommentChars = 500;
        parts.append(TextTruncate::truncateWithEllipsis(comment, kMaxDetailCommentChars));
    }
    return parts.join(QStringLiteral("  |  "));
}
