/// @file josekitypes.h
/// @brief 定跡データの値型（定跡手・機能フラグ・局面照会結果）

#ifndef JOSEKITYPES_H
#define JOSEKITYPES_H

#include <QFlags>
#include <QList>
#include <QString>
#include <QtGlobal>

#include <optional>

/**
 * @brief 定跡エントリの指し手情報
 */
struct JosekiMove {
    QString move;                      ///< 指し手（USI形式）
    std::optional<QString> nextMove;   ///< 予想応手（USI形式。無ければ nullopt。定跡ファイルには "none" と書く）
    int value = 0;                     ///< 評価値
    int depth = 0;                     ///< 深さ
    int frequency = 0;                 ///< 出現頻度
    QString comment;                   ///< コメント
};

/// 定跡形式が保持できる（または定跡データが使用している）情報項目のフラグ
enum class JosekiCapability : quint32 {
    None          = 0u,
    NextMove      = 1u << 0, ///< 予想応手
    Value         = 1u << 1, ///< 評価値
    Depth         = 1u << 2, ///< 探索深さ
    Frequency     = 1u << 3, ///< 出現頻度
    Comment       = 1u << 4, ///< コメント
    MultiplePlies = 1u << 5, ///< 手数違いの同一局面登録
    All           = NextMove | Value | Depth | Frequency | Comment | MultiplePlies,
};
Q_DECLARE_FLAGS(JosekiCapabilities, JosekiCapability)
Q_DECLARE_OPERATORS_FOR_FLAGS(JosekiCapabilities)

/// 1 回の局面照会で得られる定跡情報（存在・登録 SFEN・登録手数一覧・定跡手一覧）
struct JosekiPositionLookup {
    bool found = false;
    QString registeredSfen;
    QList<int> registeredPlies;
    QList<JosekiMove> moves;
};

/// 局面の定跡手の出現頻度の合計（負の値は0とみなす）
inline qint64 frequencyTotal(const QList<JosekiMove>& moves)
{
    qint64 total = 0;
    for (const JosekiMove& move : moves) total += qMax(move.frequency, 0);
    return total;
}

/// 手の比率（局面の出現頻度の合計 total に対する割合、%）。合計が0の局面に比率は無い
inline std::optional<double> frequencyRatioPercent(const JosekiMove& move, qint64 total)
{
    if (total <= 0) return std::nullopt;
    return 100.0 * qMax(move.frequency, 0) / static_cast<double>(total);
}

/// 比率の下限を満たすか。比率の無い局面（出現頻度を持たない定跡）は比率で絞らない。
/// 表の比率（小数1桁）と同じ値が下限ちょうどでも使えるように、わずかな誤差は許す
inline bool meetsMinRatio(const JosekiMove& move, qint64 total, double minRatioPercent)
{
    const std::optional<double> ratio = frequencyRatioPercent(move, total);
    return !ratio || *ratio + 1e-9 >= minRatioPercent;
}

/// 出現頻度の下限と比率の下限を満たすか（対局の定跡・定跡ツリー・定跡ファイルの暗記ドリルで共通）。
/// 合計が0の局面（出現頻度を持たない定跡）は、比率と同じく出現頻度でも絞らない
inline bool meetsFrequencyLimits(const JosekiMove& move, qint64 total, int minFrequency, double minRatioPercent)
{
    if (total > 0 && move.frequency < minFrequency) return false;
    return meetsMinRatio(move, total, minRatioPercent);
}

#endif // JOSEKITYPES_H
