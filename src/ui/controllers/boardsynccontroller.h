#ifndef BOARDSYNCCONTROLLER_H
#define BOARDSYNCCONTROLLER_H

/// @file boardsynccontroller.h
/// @brief 棋譜の現在ノードへ盤面と最終手ハイライトを同期するコントローラ

#include <QObject>

class BoardInteractionController;
class KifuNavigationState;
class ShogiBoard;

/**
 * @brief KifuNavigationState::changed に応じて ShogiBoard と BoardInteractionController を同期する
 */
class BoardSyncController : public QObject
{
    Q_OBJECT

public:
    struct Deps {
        const KifuNavigationState* navState = nullptr;
        ShogiBoard* board = nullptr;
        BoardInteractionController* boardController = nullptr;
    };

    explicit BoardSyncController(const Deps& deps, QObject* parent = nullptr);
    ~BoardSyncController() override;

public slots:
    /// 表示中のノードへ盤面と最終手ハイライトを合わせる
    void syncToCurrentNode();

private:
    const Deps m_deps;
};

#endif // BOARDSYNCCONTROLLER_H
