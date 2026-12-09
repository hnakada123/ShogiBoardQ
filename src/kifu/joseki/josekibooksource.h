#ifndef JOSEKIBOOKSOURCE_H
#define JOSEKIBOOKSOURCE_H

/// @file josekibooksource.h
/// @brief 定跡の読み取り専用／オンザフライ参照インターフェースと安全な通常ファイル読み込みヘルパ

#include "josekitypes.h"
#include "shogiposition.h"

#include <QFile>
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
    /// 局面に usiMove が登録されているか
    virtual bool hasMove(const QString &sfen, const QString &usiMove) const;
    /// 局面の定跡手のうち、出現頻度・評価値が最も高い手（無ければ空）
    virtual QString leadingMove(const QString &sfen) const;

    /// moves の中から leadingMove（出現頻度最大、同率なら評価値最大、同率なら先頭）を選ぶ
    static QString leadingMoveFrom(const QList<JosekiMove> &moves);
    /// moves の中に usiMove が含まれるか
    static bool hasMoveIn(const QList<JosekiMove> &moves, const QString &usiMove);
};

/// 通常のファイルだけを安全に読み取り専用で開くヘルパ（FIFO・デバイス・TOCTOU 対策）
namespace JosekiRegularFile {

/// 通常ファイルを読み取り専用で開く。maxBytes > 0 のときはサイズ上限を強制し、maxBytes <= 0 は上限なし
bool openReadOnly(const QString &filePath, qint64 maxBytes, QFile &file, qint64 &outSize,
                  QString *errorMessage = nullptr);

/// ファイル先頭から offset バイト目の位置から正確に length バイト読み込む
bool readExactAt(QFile &file, qint64 offset, char *dest, qint64 length);

/// ファイルサイズを調べる（通常ファイルでない・開けない場合は std::nullopt）
std::optional<qint64> regularFileSize(const QString &filePath);

} // namespace JosekiRegularFile

#endif // JOSEKIBOOKSOURCE_H
