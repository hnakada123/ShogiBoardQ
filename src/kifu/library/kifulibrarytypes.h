#ifndef KIFULIBRARYTYPES_H
#define KIFULIBRARYTYPES_H

/// @file kifulibrarytypes.h
/// @brief 棋譜ライブラリ（SQLite 索引・戦型判定・同一局面検索・個人戦績集計）の値型定義

#include <QByteArray>
#include <QList>
#include <QString>
#include <QtGlobal>

/// 棋譜ライブラリの勝敗コード（SQLite 保存値と検索条件で共通）
namespace KifuLibraryWinner {
inline constexpr int kNoneOrDraw = 0; ///< 引分・中断・未決着
inline constexpr int kBlack = 1;      ///< 先手／下手の勝ち
inline constexpr int kWhite = 2;      ///< 後手／上手の勝ち
} // namespace KifuLibraryWinner

/// SQLite に索引化される 1 局分のメタデータ
struct KifuLibraryRecord {
    qint64 id = 0;
    QString filePath;          ///< 正規化ファイルパス（UNIQUE）
    qint64 fileSize = 0;
    qint64 fileMtimeMs = 0;
    QString gameDate;          ///< 対局日（"YYYY-MM-DD" 等）
    QString blackPlayer;       ///< 先手／下手
    QString whitePlayer;       ///< 後手／上手
    QString handicap;          ///< 手合割（"平手"、"香落ち" 等）
    QString event;             ///< 棋戦名・表題
    int moveCount = 0;         ///< 本譜の指し手数（終局行を除く）
    int winnerCode = 0;        ///< KifuLibraryWinner::*
    QString terminalCode;      ///< TerminalTypes::label() または独自の終局語
    QString blackOpeningId;    ///< 先手の戦型コース storageId
    QString whiteOpeningId;    ///< 後手の戦型コース storageId
    QString blackCastleId;     ///< 先手の囲いコース storageId
    QString whiteCastleId;     ///< 後手の囲いコース storageId
    QString headerOpening;     ///< 棋譜ヘッダ「戦型」の原文
};

/// スキャナが 1 ファイルから抽出した索引登録用データ
struct KifuLibraryScannedGame {
    KifuLibraryRecord record;
    QList<QByteArray> positionBlobs; ///< 本譜のユニーク局面群（各 32 バイト PackedSfen）
};

/// 棋譜一覧の検索・絞り込み条件
struct KifuLibraryQuery {
    enum class ResultFilter {
        All = 0,
        BlackWin = 1,
        WhiteWin = 2,
        DrawOrOther = 3,
    };

    QString playerText;                        ///< 対局者名（先手・後手の部分一致）
    QString keyword;                           ///< ファイル名・棋戦・対局者・備考の横断キーワード
    QString openingOrCastleId;                 ///< 戦型または囲いの storageId（空ならすべて）
    QString handicap;                          ///< 手合割（空ならすべて）
    ResultFilter result = ResultFilter::All;   ///< 勝敗絞り込み
    QByteArray positionBlob;                   ///< 同一局面検索用 32 バイト PackedSfen（空なら条件なし）
    int limit = 2000;                          ///< 最大取得件数
};

/// 指定プレイヤーの戦績集計
struct KifuPlayerStats {
    struct Tally {
        int games = 0;
        int wins = 0;
        int losses = 0;
        int draws = 0; ///< 千日手・持将棋・中断・未決着など勝敗がつかなかった局

        int decidedGames() const { return wins + losses; }
        double winRatePercent() const
        {
            const int decided = decidedGames();
            return decided > 0 ? (100.0 * static_cast<double>(wins) / static_cast<double>(decided)) : 0.0;
        }
    };

    struct BreakdownRow {
        QString id;   ///< 戦型または囲いの storageId（未検出時は空文字）
        Tally tally;
    };

    Tally total;                              ///< 総合成績
    Tally asBlack;                            ///< 先手／下手番での成績
    Tally asWhite;                            ///< 後手／上手番での成績
    QList<BreakdownRow> byMyOpening;          ///< 自分が組んだ戦型別の成績（対局数降順）
    QList<BreakdownRow> byMyCastle;           ///< 自分が組んだ囲い別の成績（対局数降順）
    QList<BreakdownRow> byOpponentOpening;    ///< 相手が組んだ戦型別の対戦成績（対局数降順）
};

#endif // KIFULIBRARYTYPES_H
