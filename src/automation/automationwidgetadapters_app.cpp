/// @file automationwidgetadapters_app.cpp
/// @brief 自動化 API のアプリ固有ウィジェット（ShogiView / BranchTreeView）読取アダプタ実装

#include "automationwidgetadapters_internal.h"

#include "automationmeta.h"
#include "branchtreeitemroles.h"
#include "shogiboard.h"
#include "shogiview.h"
#include "shogiviewhighlighting.h"

#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QJsonArray>

namespace AutomationWidgetAdapters::Detail {

bool isBranchTreeView(QGraphicsView* view)
{
    return AutomationMeta::isBranchTreeView(view);
}

bool readGraphicsView(QGraphicsView* graphics, int maxRows, QJsonObject& obj)
{
    QJsonArray nodes;
    if (graphics->scene()) {
        const auto items = graphics->scene()->items(Qt::AscendingOrder);
        for (auto* item : items) {
            const QVariant id = item->data(BranchTreeItemRoles::NodeId);
            if (!id.isValid() || nodes.size() >= maxRows) continue;
            nodes.append(QJsonObject{{QStringLiteral("id"), id.toInt()},
                                     {QStringLiteral("row"), item->data(BranchTreeItemRoles::Row).toInt()},
                                     {QStringLiteral("ply"), item->data(BranchTreeItemRoles::Ply).toInt()}});
        }
    }
    obj[QStringLiteral("nodes")] = nodes;
    return true;
}

bool readBoard(ShogiView* board, int, QJsonObject& obj)
{
    obj[QStringLiteral("flipped")] = board->flipMode();
    obj[QStringLiteral("square_size")] = board->squareSize();
    if (board->board()) obj[QStringLiteral("board_sfen")] = board->board()->position().boardSfen();
    QJsonArray arrows;
    for (const auto& arrow : board->highlighting()->arrows()) {
        arrows.append(QJsonObject{{QStringLiteral("from_file"), arrow.fromFile},
                                  {QStringLiteral("from_rank"), arrow.fromRank},
                                  {QStringLiteral("to_file"), arrow.toFile},
                                  {QStringLiteral("to_rank"), arrow.toRank},
                                  {QStringLiteral("priority"), arrow.priority},
                                  {QStringLiteral("drop_piece"), QString(pieceLetter(arrow.dropPiece))}});
    }
    obj[QStringLiteral("arrows")] = arrows;
    return true;
}

} // namespace AutomationWidgetAdapters::Detail
