#ifndef OWNPLAYERNAMES_H
#define OWNPLAYERNAMES_H

/// @file ownplayernames.h
/// @brief 自分の対局者名と「棋譜のどちらが自分の側か」の規則

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

#include "gamesettings.h"
#include "shogitypes.h"

/**
 * @brief 自分の対局者名の集まり（棋譜ライブラリの戦績と、過去の悪手の復習帳で共通）
 *
 * 名前は、前後の空白と、大文字・小文字の違いを除いて比べる。
 */
class OwnPlayerNames
{
public:
    explicit OwnPlayerNames(const QStringList& names = {});

    /// 対局開始ダイアログの人間の名前の既定値（"You" の今の表示言語の訳）
    static QString defaultName();
    /// name が既定値か（どの表示言語で保存したものでも見分ける。日本語の画面の「あなた」を英語の画面で出さない）
    static bool isDefaultName(const QString& name);
    /// 対局開始ダイアログで保存した対局者 player の人間の名前（既定値は今の表示言語で返す）
    static QString savedName(const GameSettings::StartGame::Player& player);
    /// 対局開始ダイアログで使う自分の名前（後手だけが人間なら後手、両方とも人間なら手前に座る先手の名前）
    static QString startGameName();
    /// カンマ区切りの名前（戦績の「自分の対局者名」の欄と、その設定の形）を分ける
    static QStringList split(const QString& text);
    /// 今の設定での自分の名前（startGameName と、戦績で指定した名前）
    static OwnPlayerNames current();

    const QStringList& list() const { return m_names; }
    bool contains(const QString& name) const;

    /// 自分が指した側（両者とも自分の名前なら両方。1人で両側を指した棋譜の手は、どちらも自分の手）
    QList<Turn> sides(const QString& black, const QString& white) const;
    /// 勝敗を自分の勝ち負けに数える側（両者とも自分の名前の棋譜は、勝ち負けが付かないので nullopt）
    std::optional<Turn> soleSide(const QString& black, const QString& white) const;

private:
    QStringList m_names; ///< 前後の空白を除いた、重なりのない名前
};

#endif // OWNPLAYERNAMES_H
