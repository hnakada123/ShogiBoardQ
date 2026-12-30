#ifndef KIFUANALYSISROW_H
#define KIFUANALYSISROW_H

/// @file kifuanalysisrow.h
/// @brief 棋譜解析の結果の表の1行（1局面の解析結果）

#include <QString>
#include <algorithm>
#include <optional>

#include "pvtext.h"
#include "sfenutils.h"
#include "usiscore.h"

/**
 * @brief 棋譜解析の結果の表の1行（作った後は変えない値）
 *
 * 評価値は先手から見た値で持つ。表示する文字列（表記の設定に合わせた手・読み筋、「mate 3」・形勢）は
 * 表のモデル（KifuAnalysisListModel）が作る。
 */
struct KifuAnalysisRow {
    /**
     * @brief 指し手の判定（指した側の勝率の下がり幅による分類）
     *
     * 評価値の点数で決めると、勝敗の決まった後の大きな評価値の揺れがすべて悪手になる。勝率なら、
     * 形勢の動いた手だけに判定が付く。詰みを逃した・詰まされる局面にした手は、勝率が動かなくても緩手にする。
     */
    enum class MoveQuality {
        None,        ///< 通常の手・開始局面・定跡・比較不可
        Inaccuracy,  ///< 緩手：勝率の下がり幅 5% 以上（詰みが絡む手は下がり幅によらない）
        Mistake,     ///< 疑問手：10% 以上
        Blunder,     ///< 悪手：20% 以上
    };

    /// 結果の表の「判定」の列に出す評価（指し手の質に、定跡と最善手の一致を加えたもの）
    enum class Verdict {
        None,        ///< 開始局面・判定のない手（損失 5% 未満・比べられない）
        Book,        ///< 定跡（判定しない）
        Best,        ///< エンジンの最善手（候補手）と同じ手（判定しない）
        Inaccuracy,  ///< 緩手
        Mistake,     ///< 疑問手
        Blunder,     ///< 悪手
    };

    /// 詰みが絡む手（損失の数字の代わりに出す）
    enum class MateSwing {
        None,
        MissedMate,   ///< 勝ちの詰みを逃した
        AllowedMate,  ///< 詰みでない局面から、詰まされる局面にした
    };

    /// 判定の境目（指した側の勝率の下がり幅。%）
    static constexpr int kInaccuracyLoss = 5;
    static constexpr int kMistakeLoss = 10;
    static constexpr int kBlunderLoss = 20;

    int ply = -1;                             ///< 解析した局面の手数（sfen の局面）
    QString move;                             ///< 指した手（棋譜の表記 RecordEntry::displayText。開始局面の行は空）
    bool branch = false;                      ///< 指した手に分岐がある（表で棋譜欄と同じ印を付ける）
    QString lastUsiMove;                      ///< 指した手（USI。読み筋の盤で強調する）
    QString beforeSfen;                       ///< 指す前の局面
    QString sfen;                             ///< 指した後の局面（読み筋の始まり）
    UsiScore evaluation;                      ///< 先手から見た評価値（定跡・未取得は None）
    UsiScore previousEvaluation;              ///< 直前の解析局面の評価値（先手から見た値。損失と詰み逃しの判定に使う）
    bool book = false;                        ///< 定跡（読み筋の代わりに定跡の印を出す）
    PvText pv;                                ///< 読み筋（sfen の局面の上で指した手。定跡は空）
    int depth = -1;                           ///< 読み筋の探索深さ（無ければ -1）
    QString candidateMove;                    ///< 候補手（直前の行の読み筋の最初の手。漢字表記）
    QString candidateUsi;                     ///< 候補手（USI）
    QString candidateSfen;                    ///< 候補手を指す局面

    /// 指した手が直前の局面の候補手と同じか
    bool matchesCandidate() const
    {
        return hasComparableCandidate() && lastUsiMove == candidateUsi;
    }

    /// 候補手と比較できる手か（一致率の分母に含めるか）
    bool hasComparableCandidate() const
    {
        return ply > 0 && !book && !lastUsiMove.isEmpty() && !candidateUsi.isEmpty()
            && !beforeSfen.isEmpty() && beforeSfen == candidateSfen;
    }

    /// この手を指した手番（開始局面は nullopt）
    std::optional<Turn> mover() const
    {
        if (ply <= 0) return std::nullopt;
        if (!beforeSfen.isEmpty()) return SfenUtils::sideToMove(beforeSfen);
        return (ply % 2 == 1) ? Turn::Black : Turn::White;
    }

    /// 指し手 1 行分の評価判定結果（KifuAnalysisRow と KifuAnalysisListModel で共有する単一の正本）
    struct Evaluation {
        std::optional<Turn> mover;
        bool matchesCandidate = false;
        bool hasComparableCandidate = false;
        std::optional<double> winRateLoss;
        MateSwing mateSwing = MateSwing::None;
        MoveQuality moveQuality = MoveQuality::None;
        Verdict verdict = Verdict::None;
    };

    /// この行のすべての評価指標（手番・損失・詰み逃し・指し手の質・判定）を一括計算する
    Evaluation evaluate() const
    {
        Evaluation e;
        e.mover = mover();
        e.matchesCandidate = matchesCandidate();
        e.hasComparableCandidate = hasComparableCandidate();

        if (ply > 0 && !book) {
            if (!previousEvaluation.isNone() && !evaluation.isNone() && e.mover) {
                const double before = previousEvaluation.viewedBy(*e.mover).winRatePercent();
                const double after = evaluation.viewedBy(*e.mover).winRatePercent();
                e.winRateLoss = e.matchesCandidate ? 0.0 : std::max(0.0, before - after);
            }
            if (!e.matchesCandidate && !previousEvaluation.isNone() && !evaluation.isNone() && e.mover) {
                const int sideSign = (*e.mover == Turn::Black) ? 1 : -1;
                const bool hadOwnMate = previousEvaluation.isMate() && previousEvaluation.mateSign() == sideSign;
                const bool hasOwnMate = evaluation.isMate() && evaluation.mateSign() == sideSign;
                if (hadOwnMate && !hasOwnMate) {
                    e.mateSwing = MateSwing::MissedMate;
                } else {
                    const bool hadOppMate =
                        previousEvaluation.isMate() && previousEvaluation.mateSign() == -sideSign;
                    const bool hasOppMate = evaluation.isMate() && evaluation.mateSign() == -sideSign;
                    if (!hadOppMate && hasOppMate) e.mateSwing = MateSwing::AllowedMate;
                }
            }
            if (e.winRateLoss) {
                if (*e.winRateLoss >= kBlunderLoss)
                    e.moveQuality = MoveQuality::Blunder;
                else if (*e.winRateLoss >= kMistakeLoss)
                    e.moveQuality = MoveQuality::Mistake;
                else if (*e.winRateLoss >= kInaccuracyLoss || e.mateSwing != MateSwing::None)
                    e.moveQuality = MoveQuality::Inaccuracy;
            }
        }

        if (ply <= 0) {
            e.verdict = Verdict::None;
        } else if (book) {
            e.verdict = Verdict::Book;
        } else if (e.matchesCandidate) {
            e.verdict = Verdict::Best;
        } else {
            switch (e.moveQuality) {
            case MoveQuality::Blunder: e.verdict = Verdict::Blunder; break;
            case MoveQuality::Mistake: e.verdict = Verdict::Mistake; break;
            case MoveQuality::Inaccuracy: e.verdict = Verdict::Inaccuracy; break;
            case MoveQuality::None: e.verdict = Verdict::None; break;
            }
        }
        return e;
    }

    /**
     * @brief 損失（指した側の勝率が下がった幅。%。判定・表・平均に使う。比べられないときは nullopt）
     *
     * 勝率が上がった手は 0、最善手（候補手）と同じ手も 0 とする（探索のぶれを損失に数えない）。
     */
    std::optional<double> winRateLoss() const { return evaluate().winRateLoss; }

    /// 詰みが絡む手か（勝ちの詰みを逃した・詰まされる局面にした）
    MateSwing mateSwing() const { return evaluate().mateSwing; }

    /// 勝率の下がり幅と詰み逃しから判定した指し手の質
    MoveQuality moveQuality() const { return evaluate().moveQuality; }

    /// 「判定」の列の評価
    Verdict verdict() const { return evaluate().verdict; }
};

#endif // KIFUANALYSISROW_H
