#ifndef JOSEKIBOOKSOURCE_H
#define JOSEKIBOOKSOURCE_H

/// @file josekibooksource.h
/// @brief 定跡の読み取り専用／オンザフライ参照インターフェース

#include "josekibookio.h"
#include "josekitypes.h"
#include "shogiposition.h"

#include <QList>
#include <QString>
#include <optional>

/**
 * @brief 読み取り専用／オンザフライ定跡の参照インターフェース
 *
 * 巨大な .ybb / .db ファイルや Apery .bin ファイルを全件メモリへ展開せず、
 * ファイル上の二分探索などで局面ごとに参照するための抽象層。
 * 実装クラスは複数スレッド（メインスレッド・対局スレッド等）からの同時呼び出しに対してスレッドセーフであること。
 */
class JosekiBookSource
{
public:
    virtual ~JosekiBookSource() = default;

    /// 定跡が空か（登録が1件も無いか）
    virtual bool isEmpty() const = 0;
    /// 総局面数（.db / .bin オンザフライのように O(1) で数えられない場合は std::nullopt）
    virtual std::optional<int> positionCount() const = 0;

    /// 局面が登録されているか
    virtual bool contains(const QString &sfen) const = 0;
    /// 登録されている手数付き SFEN（無ければ空）
    virtual QString registeredSfen(const QString &sfen) const = 0;
    /// 登録されている手数の一覧（無ければ空）
    virtual QList<int> registeredPlies(const QString &sfen) const = 0;
    /// 局面の定跡手（無ければ空）
    virtual QList<JosekiMove> movesAt(const QString &sfen) const = 0;
    /// Position 値からの定跡手取得（無ければ空）
    virtual QList<JosekiMove> movesAt(const Position &position) const = 0;
    /// 1 回の探索で局面の登録情報と定跡手をまとめて取得する
    virtual JosekiPositionLookup lookupPosition(const QString &sfen) const;
    /// 局面に usiMove が登録されているか
    virtual bool hasMove(const QString &sfen, const QString &usiMove) const;
    /// 局面の定跡手のうち、出現頻度・評価値が最も高い手（無ければ空）
    virtual QString leadingMove(const QString &sfen) const;

    /// moves の中から leadingMove（出現頻度最大、同率なら評価値最大、同率なら先頭）を選ぶ
    static QString leadingMoveFrom(const QList<JosekiMove> &moves);
    /// moves の中に usiMove が含まれるか
    static bool hasMoveIn(const QList<JosekiMove> &moves, const QString &usiMove);
};

#endif // JOSEKIBOOKSOURCE_H
