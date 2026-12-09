/// @file automationcommands_board.cpp
/// @brief 自動化 API の board.* メソッド（盤のマスのクリック）の実装

#include "automationcommands.h"
#include "automationdispatcher.h"
#include "automationinput.h"
#include "automationinteractions.h"
#include "automationmethodspecs.h"
#include "automationwidgets.h"
#include "boardcoordinates.h"
#include "shogiview.h"

namespace {

using AutomationWidgets::requireInteractive;
using AutomationWidgets::requireWindow;

QPoint squareClickPosition(ShogiView* view, const QPoint& square)
{
    // 自動化 API の疑似座標 (10/11/12) はこの境界で BoardLocation へ変換し、ShogiView の幾何から O(1) で検証する。
    const BoardLocation loc = BoardCoordinates::locationFromSquare(square);
    const QRect cell = view->locationRect(loc);
    if (cell.isEmpty()) {
        throw AutomationError(ErrorKind::InvalidArgument, QStringLiteral("Square is not displayed on this board"));
    }
    const QPoint center = cell.center();
    if (!view->rect().contains(center) || view->locationAt(center) != loc) {
        throw AutomationError(ErrorKind::InvalidArgument, QStringLiteral("Square is not displayed on this board"));
    }
    return center;
}

} // namespace

void AutomationCommands::registerBoardCommands(AutomationDispatcher& dispatcher, const AutomationContext& context)
{
    dispatcher.registerMethod(AutomationMethodSpecs::require(QStringLiteral("board.click")),
                              [context](const QJsonObject& params) {
        // 引数は AutomationMethodSpecs の表で検査済み（既定値も補ってある）
        const QString target = params.value(QStringLiteral("target")).toString();
        const int file = params.value(QStringLiteral("file")).toInt();
        const int rank = params.value(QStringLiteral("rank")).toInt();
        // 駒台・駒箱は駒の並びにある段だけ（並びは BoardCoordinates の表）
        if (file > BoardConstants::kBoardSize && BoardCoordinates::standPieceAt(file, rank) == Piece::None) {
            throw AutomationError(ErrorKind::InvalidArgument,
                                  QStringLiteral("No piece of the hand or piece box is at this rank"));
        }
        const QString button = params.value(QStringLiteral("button")).toString();
        QWidget* window = requireWindow(context, target);
        ShogiView* view = nullptr;
        if (window) {
            const auto views = window->findChildren<ShogiView*>();
            for (auto* candidate : views) {
                if (candidate->window() == window && candidate->isVisible()) { view = candidate; break; }
            }
        }
        if (!view) throw AutomationError(ErrorKind::NotFound, QStringLiteral("No visible board in the target window"));
        const QPoint square(file, rank);
        squareClickPosition(view, square); // 不正な座標は応答前に拒否する。
        const auto mouseButton = button == QLatin1String("left") ? Qt::LeftButton : Qt::RightButton;
        // 応答後に対象が非表示になった場合は、背後の盤面へ入力しない（失敗として記録する）
        return AutomationInteractions::queue(
            context.interactions,
            {view, [view]() { requireInteractive(view); },
             [view, square, mouseButton]() {
                 AutomationInput::sendClick(view, squareClickPosition(view, square), mouseButton);
             }},
            QJsonObject{{QStringLiteral("target"), target}, {QStringLiteral("file"), file},
                        {QStringLiteral("rank"), rank}});
    });
}
