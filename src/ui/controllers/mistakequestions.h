#ifndef MISTAKEQUESTIONS_H
#define MISTAKEQUESTIONS_H

/// @file mistakequestions.h
/// @brief 棋譜解析の結果の行 → 実戦の悪手の問題 → ドリルの出題 の変換

#include <QList>
#include <QString>

#include "josekireview.h"
#include "mistakequestion.h"

class KifuAnalysisListModel;
struct KifuAnalysisFilter;

/// 解析の結果のドリル（KifuMistakeDrillController）と、復習帳（MistakeReviewController）で共通の変換
namespace MistakeQuestions {

/// 条件 filter に合う、問題にできる行（KifuAnalysisRow::differsFromCandidate）。onlySevere なら悪手・疑問手だけ
QList<int> collectRows(const KifuAnalysisListModel& model, const KifuAnalysisFilter& filter, bool onlySevere = false);
/// 指定した行（問題にできない行は飛ばす）の問題
QList<MistakeQuestion> fromRows(const KifuAnalysisListModel& model, const QList<int>& rows);
/// 問題を1局面1問の出題にする（文は今の言語と表記の設定で作る。courseId は解いた記録を置くコース。空なら記録しない）
QList<JosekiReview::Item> items(const QList<MistakeQuestion>& questions, const QString& courseId = {});

} // namespace MistakeQuestions

#endif // MISTAKEQUESTIONS_H
