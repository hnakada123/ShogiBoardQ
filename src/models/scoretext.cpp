/// @file scoretext.cpp
/// @brief 評価値の表記の実装

#include "scoretext.h"

QString ScoreText::mateIn(int plies)
{
    return tr("%1手詰").arg(plies);
}

QString ScoreText::mateUnknown()
{
    return tr("詰み");
}

QString ScoreText::mate(const UsiScore& score)
{
    if (!score.isMate()) return QString();
    // 0手（もう詰んでいる局面）は「0手詰」と書かずに「詰み」にする
    return score.mateCountKnown && score.value != 0 ? mateIn(score.value) : mateUnknown();
}

QString ScoreText::fromViewer(const UsiScore& score)
{
    if (score.isCp()) return score.value > 0 ? QStringLiteral("+%1").arg(score.value) : QString::number(score.value);
    if (!score.isMate()) return QString();
    // 勝ち負けは言葉で書くので、手数に負の符号を付けない
    const QString text = score.mateCountKnown && score.value != 0 ? mateIn(qAbs(score.value)) : mateUnknown();
    return score.mateWin ? tr("勝ち・%1").arg(text) : tr("負け・%1").arg(text);
}
