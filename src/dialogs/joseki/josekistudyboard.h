#ifndef JOSEKISTUDYBOARD_H
#define JOSEKISTUDYBOARD_H

/// @file josekistudyboard.h
/// @brief 定跡学習の画面の盤（学習の局面の表示・指した手の受け付け・矢印とマスの強調）

#include "boardinputroute.h"
#include "boardviewerwidget.h"

#include <QString>

class BoardInteractionController;
class JosekiStudyCoordinator;

/**
 * @brief 学習の局面を出し、自分の手を指す盤
 *
 * 進行役の知らせを自分で受けて、局面・直前の手・解説の矢印とヒントを出す。指した手は進行役に渡し、
 * 正解なら進み、間違いなら駒を元に戻す。
 */
class JosekiStudyBoard : public BoardViewerWidget, private BoardInputRoute
{
    Q_OBJECT

public:
    explicit JosekiStudyBoard(JosekiStudyCoordinator* study, QWidget* parent = nullptr);

    /// 学習者の側を手前にする
    void faceLearner();

signals:
    /// 盤上で指し手が進んだ（駒音を鳴らすため）
    void movePlayed();

private slots:
    void onBoardChanged(const QString& sfen, const QString& lastMoveUsi, bool playSound);
    /// 解説の矢印・マスの強調と、ヒントを出す（反撃の再生中は消す）
    void updateAnnotations();
    /// 拡大・縮小・回転したので、つまんでいた駒を放す
    void cancelSelection();

private:
    // --- BoardInputRoute（盤で指した手） ---
    bool acceptsInput() const override;
    void submit(const BoardLocation& from, const BoardLocation& to) override;

    JosekiStudyCoordinator* m_study = nullptr;
    BoardInteractionController* m_interaction = nullptr;
};

#endif // JOSEKISTUDYBOARD_H
