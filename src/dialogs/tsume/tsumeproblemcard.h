#ifndef TSUMEPROBLEMCARD_H
#define TSUMEPROBLEMCARD_H

/// @file tsumeproblemcard.h
/// @brief 詰将棋問題一覧の 1 問カード（盤面プレビュー・手数・挑戦履歴を表示するボタン）

#include "boardstaticlayer.h"

#include <QPushButton>
#include <QString>

class QLabel;
class TsumePositionPreview;

/**
 * @brief 詰将棋問題一覧に並べる 1 問カード
 *
 * QPushButton を継承し、objectName="tsumeProblemCard"・property("problemIndex")・
 * 子ラベル "cardLength" / "cardProgress" と TsumePositionPreview を型安全に管理する。
 * FlowLayout 内で正しい寸法になるよう sizeHint() / minimumSizeHint() に内部レイアウトを反映する。
 */
class TsumeProblemCard : public QPushButton
{
    Q_OBJECT
public:
    /// 挑戦状況（絞り込みの「まだ」「未正解」「正解」と同じ）
    enum class State { Untried, Unsolved, Solved };

    explicit TsumeProblemCard(BoardStaticLayer::SharedCache* sharedCache, QWidget* parent = nullptr);

    void setProblem(int index, const QString& title, const QString& sfen);
    void setStatus(const QString& lengthText, const QString& lengthToolTip,
                   State state, const QString& progressToolTip,
                   const QString& accessibleName, bool playable);
    void refreshPreview();

    int problemIndex() const { return m_problemIndex; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void changeEvent(QEvent* event) override;

private:
    static constexpr int kMinCardWidth = 290;
    void syncMinimumHeight();

    int m_problemIndex = -1;
    QLabel* m_title = nullptr;
    TsumePositionPreview* m_preview = nullptr;
    QLabel* m_length = nullptr;
    QLabel* m_progress = nullptr;
};

#endif // TSUMEPROBLEMCARD_H
