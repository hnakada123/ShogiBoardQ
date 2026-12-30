#ifndef ANALYSISCOMMENT_H
#define ANALYSISCOMMENT_H

/// @file analysiscomment.h
/// @brief 棋譜のコメントに書く、1局面の解析結果

#include <QString>
#include <QStringList>

#include <optional>

#include "pvtext.h"
#include "usimove.h"
#include "usiscore.h"

/**
 * @brief 棋譜のコメントに書く、1局面の解析結果（その手を指した後の局面の評価値と読み筋）
 *
 * 1項目を1行の「#項目=値」で書く。
 *
 *     #判定=悪手（勝率 -21.3%）
 *     #最善手=▲２四歩(25)
 *     #評価値=-320            （先手から見た値。詰みは「#詰み=先手勝ち:5手」）
 *     #読み筋=△３四歩(33)▲…   （この局面から。移動元つきの KIF の表記）
 *     #深さ=24
 *     #エンジン=YaneuraOu
 *
 * 評価値・詰み・読み筋・深さ・エンジンの行は ShogiHome が検討・解析の結果を書く形と同じなので、互いに読める。
 * 棋譜ファイルの中身なので、項目名と値は表示言語によらず日本語で書く（指し手・終局語と同じ）。
 * 行の形はここだけで決める。解析の行は「#項目=」で見分け、利用者が書いた文とは混ぜない: 書き込む
 * （appendedTo）・消す（removedFrom）は解析の行だけを替え、ほかの行はそのまま残す。
 */
struct AnalysisComment {
    UsiScore blackScore;  ///< 先手から見た評価値（定跡・評価値の無い局面は None）
    bool book = false;    ///< エンジンが定跡で答えた局面（「#判定=定跡」と書く）
    QString judgement;    ///< 指した手の判定（棋譜に書く文。無ければ空。読んだときは使わない）
    QString bestMove;     ///< 指す前の局面でのエンジンの最善手（KIF の表記。無ければ空。読んだときは使わない）
    PvText pv;            ///< この局面からの読み筋
    int depth = -1;       ///< 読み筋の探索深さ（無ければ -1）
    QString engineName;   ///< 解析したエンジン

    /// 書く結果が無いか（評価値も読み筋も無く、定跡でもない）
    bool isEmpty() const { return blackScore.isNone() && !book && !pv.isDisplayable(); }

    /// コメントに書く行（isEmpty なら空）
    QStringList lines() const;
    /// comment の解析の行をこの結果に替えたコメント（利用者が書いた文の後に置く）
    QString appendedTo(const QString& comment) const;

    /**
     * @brief コメントから解析結果を読む（無ければ nullopt）
     * @param sfen コメントの付いた手を指した後の局面（読み筋を指す局面）
     * @param previousTo その局面に至った手の移動先（読み筋の最初の手の「同」）
     *
     * 同じ項目が何度も書いてあれば、後のものを使う。読み筋は指せる手までを読む。
     */
    static std::optional<AnalysisComment> parse(const QString& comment, const QString& sfen,
                                                BoardSquare previousTo = {});
    /// コメントに解析の行があるか
    static bool isIn(const QString& comment);
    /// comment から解析の行を除いたコメント
    static QString removedFrom(const QString& comment);
};

#endif // ANALYSISCOMMENT_H
