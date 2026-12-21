#ifndef JOSEKIBOOKSTUDYSOURCE_H
#define JOSEKIBOOKSTUDYSOURCE_H

/// @file josekibookstudysource.h
/// @brief 開いている定跡ファイル（JosekiBookView）から定跡学習セッションへ出題する教材ソース

#include <QList>
#include <QString>
#include <QStringList>
#include <optional>

#include "josekibookview.h"
#include "josekistudysource.h"
#include "shogiposition.h"

/**
 * @brief 定跡ウィンドウ・定跡ツリーで開いている定跡（JosekiBookView）をそのまま学習ソース化するアダプタ
 *
 * - courseId は "book:current" を返し、コースパックと進捗 DB（joseki_study.sqlite）を衝突させない
 * - 各局面の定跡手を合法性・最小出現比率・最小出現頻度・評価値下限で絞り、学習者番は acceptedMoves、
 *   相手番は opponentReplies として動的に提供する
 * - 定跡のコメント（#）や出現比率・評価値を PlainText の解説文として返す
 */
class JosekiBookStudySource final : public JosekiStudySource
{
public:
    /// 定跡ファイルからの出題条件
    struct Options {
        QString startSfen;             ///< 起点局面（空なら平手初期局面）
        QString bookTitle;             ///< 表示用の定跡名（ファイル名等）
        QString startLabel;            ///< 起点局面の表示名（例: "初期局面" / "現在の局面"）
        Turn learnerSide = Turn::Black;
        int maxPlies = 20;             ///< 最大手数（4..100）
        double minRatioPercent = 10.0; ///< 最小出現比率（%。頻度合計 0 の局面では無視）
        int minFrequency = 1;          ///< 最小出現頻度（頻度合計 0 の局面では無視）
        bool useMinValue = false;      ///< 評価値下限で絞るか
        int minValue = -300;           ///< 評価値下限（手番側から見た値）
    };

    /// フィルタ済み定跡手（比率付き）
    struct FilteredMove {
        JosekiMove move;
        double ratioPercent = 0.0;
    };

    JosekiBookStudySource(JosekiBookView book, Options options);

    QString courseId() const override;
    QString lessonId() const override;
    QString courseTitle() const override;
    QString lessonTitle() const override;
    QString goalText() const override;
    Turn learnerSide() const override { return m_options.learnerSide; }
    QString startSfen() const override { return m_startSfen; }
    QStringList mainLine() const override { return m_mainLine; }
    int maxPlies() const override { return m_options.maxPlies; }

    std::optional<JosekiPositionNode> positionNode(const QString& normalizedSfenKey) const override;
    bool isGoal(const QString& normalizedSfenKey) const override;
    QString translate(const QString& key) const override { return key; }

    const Options& options() const { return m_options; }

    /// 指定条件で開始局面から出題可能な手数（mainLine の長さ）と初手候補数を調べる
    struct PreviewStats {
        int startCandidates = 0; ///< 開始局面の条件一致候補数
        int mainLinePlies = 0;   ///< 最有力ラインを辿れる手数
    };
    static PreviewStats preview(const JosekiBookView& book, const Options& options);

private:
    QList<FilteredMove> filteredMovesAt(const Position& position) const;
    static QList<FilteredMove> filterMoves(const JosekiBookView& book, const Position& position,
                                           const Options& options);
    static QStringList buildMainLine(const JosekiBookView& book, const Position& startPos,
                                     const Options& options);
    static QString formatMoveNote(const FilteredMove& entry);

    JosekiBookView m_book;
    Options m_options;
    QString m_startSfen;
    QString m_lessonId;
    QStringList m_mainLine;
};

#endif // JOSEKIBOOKSTUDYSOURCE_H
