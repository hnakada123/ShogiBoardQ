#ifndef TSUMEGENERATORPROGRESSFORMATTER_H
#define TSUMEGENERATORPROGRESSFORMATTER_H

/// @file tsumegeneratorprogressformatter.h
/// @brief 詰将棋局面生成ダイアログの 3 モード進捗表示テキスト整形

#include "tsumegeneratorrunner.h"

#include <QString>
#include <QtGlobal>

/**
 * @brief ランダム生成・逆算成長・手順接合の 3 モード進捗を UI ラベル文字列へ整形する純粋フォーマッタ
 *
 * 翻訳コンテキストは既存の "TsumeshogiGeneratorDialog" をそのまま維持する。
 */
namespace TsumeGeneratorProgressFormatter {

struct FormattedProgress {
    QString counts;
    QString elapsed;
    QString verification;
    QString verificationTooltip; ///< 非空のときのみ検証ラベルのツールチップを更新する
    QString status;
};

QString formatElapsedTime(qint64 ms);
QString formatRetroPhase(const TsumeRetrogradeProgress& progress);
FormattedProgress formatRandom(const TsumeRandomProgress& progress);
FormattedProgress formatRetro(const TsumeRetrogradeProgress& progress);
FormattedProgress formatSplice(const TsumeSpliceRunner::Stats& stats);

} // namespace TsumeGeneratorProgressFormatter

#endif // TSUMEGENERATORPROGRESSFORMATTER_H
