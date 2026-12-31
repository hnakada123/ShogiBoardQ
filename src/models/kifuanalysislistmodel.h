#ifndef KIFUANALYSISLISTMODEL_H
#define KIFUANALYSISLISTMODEL_H

/// @file kifuanalysislistmodel.h
/// @brief 棋譜解析の結果の表のモデル

#include <QAbstractTableModel>
#include <QList>
#include <QVariant>

#include "kifuanalysisrow.h"
#include "notationtextcache.h"

/**
 * @brief 棋譜解析の結果の表（1行が1局面）
 *
 * 行は KifuAnalysisRow の値で持つ（1行が、その手を指した後の局面の解析結果）。手・候補手・読み筋の表示は
 * 表記の設定に合わせて作り、作った文字列は表記の設定が変わるまで（KifuPresentation::revision）覚えておく
 * （英語表記では局面をたどって作るので重い）。
 * 読み筋の列には、その手を指す前の局面の読み筋（直前の行の読み筋。先頭が「最善手」の列の手）を出す
 * （bestLineRow）。「盤面」のボタンもその読み筋を開く。指した後の局面の読み筋は、選んだ手の説明に出す。
 * 判定・損失・形勢の列は、文字（DisplayRole）のほかに、描き分けに使う値を独自の役割で返す。
 * 見出しの括弧の中は、何から見た値か（どの局面の値か）。
 */
class KifuAnalysisListModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    /// 列（「盤面」は、その行の読み筋の列に出している読み筋を開くボタン）
    enum Column {
        MoveColumn,        ///< 手数と指した手
        QualityColumn,     ///< 判定（緩手・疑問手・悪手・最善手・定跡）
        LossColumn,        ///< 損失（指した側から見て）
        EvaluationColumn,  ///< 形勢（先手から見た評価値と、形勢の言葉）
        CandidateColumn,   ///< エンジンの最善手（指す前の局面で）
        BoardColumn,
        PvColumn,          ///< 読み筋（指す前の局面から。先頭がエンジンの最善手）
        ColumnCount
    };

    /// 描き分けに使う値（Qt::UserRole から）
    enum Role {
        VerdictRole = Qt::UserRole + 1,  ///< 判定・損失の列: KifuAnalysisRow::Verdict（int）
        LossRole,                        ///< 損失の列: 勝率の下がり幅（double。%。比べられなければ無効）
        BalanceRole,                     ///< 形勢の列: 先手から見た形勢の棒の長さ（-1〜1。評価値がなければ無効）
        JudgementRole,                   ///< 形勢の列: 形勢の言葉（互角・先手：有利 など）
    };

    /// 形勢の棒が端に届く評価値（勝勢の境目。これより大きい評価値と詰みは端まで）
    static constexpr int kBalanceFullScale = 1000;
    /// 形勢の段階の上限（評価値の大きさがこれ以下なら互角・やや有利・有利・優勢。超えれば勝勢）
    static constexpr int kAdvantageLimits[] = {100, 300, 600, 1000};
    /// 形勢の段階の数（互角・やや有利・有利・優勢・勝勢）
    static constexpr int kAdvantageLevels = 5;

    /// 手番ごとの集計（一致率・平均の損失・悪手数）
    struct SideSummary {
        int matchCount = 0;       ///< 候補手と一致した手数
        int matchTotal = 0;       ///< 候補手と比較できた手数
        double lossSum = 0;       ///< 損失（勝率の下がり幅。KifuAnalysisRow::winRateLoss）の合計
        int lossCount = 0;        ///< 損失を計算できた手数
        int blunderCount = 0;     ///< 悪手の数
        int mistakeCount = 0;     ///< 疑問手の数
        int inaccuracyCount = 0;  ///< 緩手の数

        bool hasMatchRate() const { return matchTotal > 0; }
        double matchRatePercent() const { return matchTotal > 0 ? 100.0 * matchCount / matchTotal : 0.0; }
        bool hasLoss() const { return lossCount > 0; }
        double averageLoss() const { return lossCount > 0 ? lossSum / lossCount : 0.0; }
        /// quality の判定の数
        int count(MoveJudgement::Quality quality) const
        {
            switch (quality) {
            case MoveJudgement::Quality::Blunder: return blunderCount;
            case MoveJudgement::Quality::Mistake: return mistakeCount;
            case MoveJudgement::Quality::Inaccuracy: return inaccuracyCount;
            case MoveJudgement::Quality::None: break;
            }
            return 0;
        }
        bool hasAny() const
        {
            return hasMatchRate() || hasLoss() || blunderCount > 0 || mistakeCount > 0 || inaccuracyCount > 0;
        }
    };

    /// 先手・後手別の解析サマリー
    struct Summary {
        SideSummary black;
        SideSummary white;
        bool isEmpty() const { return !black.hasAny() && !white.hasAny(); }
    };

    explicit KifuAnalysisListModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

    /// 先手から見た評価値の表示（符号付きの3桁区切り「+1,113」、詰みは思考の表と同じ「3手詰」、無ければ「-」）
    static QString evaluationText(const UsiScore& score);
    /// 先手から見た評価値から判定した形勢（互角・先手：有利 など。評価値がなければ空）
    static QString judgementText(const UsiScore& score);
    /// 形勢の段階 level（0: 互角 〜 4: 勝勢）の言葉
    static QString advantageName(int level);
    /// 先手から見た形勢の棒の長さ（-1〜1。評価値がなければ nullopt）
    static std::optional<double> balance(const UsiScore& score);
    /// 判定の名前（緩手・疑問手・悪手・最善手・定跡。判定のない手は空）
    static QString verdictName(KifuAnalysisRow::Verdict verdict);
    /// 指し手の質の名前（緩手・疑問手・悪手。通常の手は空）
    static QString qualityName(MoveJudgement::Quality quality);
    /// 判定の基準（「勝率が 10〜20% 下がった」など。基準のない判定は空）
    static QString verdictCriterion(KifuAnalysisRow::Verdict verdict);
    /// 詰みが絡む手の理由（「詰み逃し」など。無ければ空）
    static QString mateSwingName(MoveJudgement::MateSwing swing);
    /// 勝率・損失の表示（「35.3%」。小数1桁）
    static QString percentText(double percent);
    /// 損失の列の文字（勝率の下がり幅・詰みの理由・比べられなければ「-」。開始局面と定跡は空）
    static QString lossText(const KifuAnalysisRow& row);
    /// 比べられた手の損失の文字（詰みが絡む手はその理由、ほかは勝率の下がり幅）
    static QString lossText(double winRateLoss, MoveJudgement::MateSwing swing);

    /// 現在の行から先手・後手別の統計（一致率・平均の損失・悪手数）を集計する
    Summary summary() const;
    /// 損失（勝率の下がり幅）の大きい順の、判定の付いた手の行
    QList<int> largestLosses(int count) const;

    /// 指定行の解析結果（範囲外なら nullptr。行を足す・消すまで有効）
    const KifuAnalysisRow* row(int row) const;
    /// 指した手の表記（手数を付けない。開始局面は空）
    QString moveText(int row) const;
    /// エンジンの最善手（候補手）の表記
    QString candidateText(int row) const;
    /// row の局面（その手を指した後）からの読み筋の表記（定跡は定跡の印）
    QString pvText(int row) const;
    /**
     * @brief row の手を指す前の局面の読み筋（最善の進行。先頭がエンジンの最善手）を持つ行
     *
     * 直前の行がその局面の解析結果で、読み筋があるときだけ直前の行（無ければ -1。開始局面・解析範囲の先頭・
     * 直前の局面が定跡の行）。表の読み筋の列・「盤面」のボタン・選んだ手の説明の「最善の進行」で共通。
     */
    int bestLineRow(int row) const;
    /// 読み筋の列の表記（指す前の局面の読み筋。無ければ、定跡の手は定跡の印、ほかは空）
    QString bestLineText(int row) const;
    /// 末尾に行を足す
    void appendRow(const KifuAnalysisRow& row);
    /// すべての行を消す
    void clear();

private:
    /// 表示用の表記の種類
    enum DisplayKind { MoveDisplay, PlainMoveDisplay, CandidateDisplay, PvDisplay, DisplayKindCount };

    /// 1行と、表示用に作った表記・事前計算した判定値
    struct Entry {
        KifuAnalysisRow row;
        NotationTextCache<DisplayKindCount> texts;
        KifuAnalysisRow::Evaluation eval;
    };

    static Entry makeEntry(const KifuAnalysisRow& row);
    static QString formatLossText(const KifuAnalysisRow& row, const KifuAnalysisRow::Evaluation& eval);
    void accumulateSummary(const Entry& entry);
    /// 表記の設定に合わせた手・候補手・読み筋
    QString display(const Entry& entry, DisplayKind kind, bool full = false) const;
    /// 読み筋の列の表記（full なら移動元を省かない）
    QString bestLine(int row, bool full) const;
    /// 役割 role の列 column の値（DisplayRole 以外）
    QVariant cellRole(const Entry& entry, int column, int role) const;

    QList<Entry> m_rows;
    Summary m_summary;
    QList<int> m_qualityRowIndices;
};

#endif // KIFUANALYSISLISTMODEL_H
