#ifndef CSATYPES_H
#define CSATYPES_H

/// @file csatypes.h
/// @brief CSAプロトコル共通の列挙型と行検証ヘルパ

#include <QObject>
#include <QStringView>

namespace Csa {
Q_NAMESPACE

enum class ConnectionState {
    Disconnected = 0,       ///< 未接続
    Connecting = 1,         ///< 接続中
    Connected = 2,          ///< 接続済み（ログイン前）
    LoggedIn = 3,           ///< ログイン済み（対局待ち）
    WaitingForGame = 4,     ///< 対局待ち（Game_Summary受信待ち）
    GameReady = 5,          ///< 対局条件受信済み（AGREE待ち）
    InGame = 6,             ///< 対局中
    GameOver = 7            ///< 対局終了（ログインしたまま次の対局条件を待つ）
};
Q_ENUM_NS(ConnectionState)

enum class GameResult {
    Win = 0,                ///< 勝利
    Lose = 1,               ///< 敗北
    Draw = 2,               ///< 引き分け
    Censored = 3,           ///< 打ち切り
    Chudan = 4,             ///< 中断
    Unknown = 5             ///< 不明
};
Q_ENUM_NS(GameResult)

enum class GameEndCause {
    Resign = 0,             ///< 投了
    TimeUp = 1,             ///< 時間切れ
    IllegalMove = 2,        ///< 反則
    Sennichite = 3,         ///< 千日手
    OuteSennichite = 4,     ///< 連続王手の千日手
    Jishogi = 5,            ///< 入玉宣言
    MaxMoves = 6,           ///< 手数制限
    Chudan = 7,             ///< 中断
    IllegalAction = 8,      ///< 不正行為
    Unknown = 9             ///< 不明
};
Q_ENUM_NS(GameEndCause)

/// 改行・NUL インジェクション文字を含むか
inline bool containsInvalidLineChars(QStringView line) noexcept
{
    for (QChar ch : line) {
        const char16_t u = ch.unicode();
        if (u == u'\r' || u == u'\n' || u == u'\0') {
            return true;
        }
    }
    return false;
}

} // namespace Csa

#endif // CSATYPES_H
