#ifndef KIFUANALYSISSTYLE_H
#define KIFUANALYSISSTYLE_H

/// @file kifuanalysisstyle.h
/// @brief 棋譜解析の結果の配色と判定の札（表・まとめ・選んだ手の説明・判定の基準で共通）

#include <QColor>
#include <QFont>
#include <QSize>
#include <QString>
#include <QWidget>
#include <optional>

#include "kifuanalysisrow.h"

class QPainter;
class QRect;

/**
 * @brief 棋譜解析の結果の配色と、判定の札（緩手・疑問手・悪手・最善手・定跡）の描き方
 *
 * 先手は青、後手は橙（評価値グラフと同じ）。判定は1つの赤の濃さで重さを分ける（緩手は枠、疑問手は薄い塗り、
 * 悪手は濃い塗り）。最善手は緑の薄い塗り、定跡は灰色。
 */
namespace KifuAnalysisStyle {

/// 札の色
struct BadgeColors {
    QColor background;
    QColor border;
    QColor text;
};

/// 判定の札の色
BadgeColors badgeColors(KifuAnalysisRow::Verdict verdict);
/// 損失の棒の色（判定のない手は灰色）
QColor lossBarColor(KifuAnalysisRow::Verdict verdict);
/// 損失の文字の色（判定のある手は判定の色、損失のない手（lost が false）は薄く）
QColor lossTextColor(KifuAnalysisRow::Verdict verdict, bool lost);
/// 手番の色（先手は青、後手は橙）
QColor sideColor(Turn side);
/// 形勢の言葉の色（有利な側の色。互角は黒に近い灰色）
QColor judgementColor(const UsiScore& score);
/// 形勢の棒の長さ（KifuAnalysisListModel::balance。無ければ nullopt）から決めた形勢の言葉の色
QColor judgementColor(std::optional<double> balance);
/// 形勢の棒の地と中央の線
QColor balanceTrack();
QColor balanceCenter();
/// 補足の文字の色
QColor mutedText();

/// 札の文字（font を太字にして少し小さくしたもの）
QFont badgeFont(const QFont& font);
/// 札の大きさ（font はセル・ラベルの書体）
QSize badgeSize(const QFont& font, KifuAnalysisRow::Verdict verdict, const QString& text);
/// rect（札の大きさ）に判定の札を描く
void paintBadge(QPainter* painter, const QRect& rect, const QFont& font, KifuAnalysisRow::Verdict verdict,
                const QString& text);

} // namespace KifuAnalysisStyle

/**
 * @brief 判定の札を1つ描く部品（選んだ手の説明・判定の基準）
 *
 * 文字は KifuAnalysisListModel::verdictName。判定のない手は何も描かない。
 */
class KifuAnalysisBadge : public QWidget
{
    Q_OBJECT

public:
    explicit KifuAnalysisBadge(QWidget* parent = nullptr);

    void setVerdict(KifuAnalysisRow::Verdict verdict);
    KifuAnalysisRow::Verdict verdict() const { return m_verdict; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    KifuAnalysisRow::Verdict m_verdict = KifuAnalysisRow::Verdict::None;
};

#endif // KIFUANALYSISSTYLE_H
