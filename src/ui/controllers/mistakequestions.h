#ifndef MISTAKEQUESTIONS_H
#define MISTAKEQUESTIONS_H

/// @file mistakequestions.h
/// @brief 棋譜解析の結果の行 → 実戦の悪手の問題 → ドリルの出題 の変換

#include <QList>
#include <QString>

#include "josekireview.h"
#include "mistakequestion.h"

class KifuAnalysisListModel;
struct KifuAnalysisRow;

/// 解析の結果のドリル（KifuMistakeDrillController）と、復習帳（MistakeReviewController）で共通の変換
namespace MistakeQuestions {

/// この行を問題にできるか（比べられる最善手があり、実戦の手と違う）
bool isUsable(const KifuAnalysisRow& row);
/// 指定した行（問題にできない行は飛ばす）の問題
QList<MistakeQuestion> fromRows(const KifuAnalysisListModel& model, const QList<int>& rows);
/// 判定の名前（緩手・疑問手・悪手。判定が無ければ空）
QString qualityName(const MistakeQuestion& question);
/// 問題を1局面1問の出題にする（文は今の言語と表記の設定で作る。courseId は解いた記録を置くコース。空なら記録しない）
QList<JosekiReview::Item> items(const QList<MistakeQuestion>& questions, const QString& courseId = {});

} // namespace MistakeQuestions

#endif // MISTAKEQUESTIONS_H
