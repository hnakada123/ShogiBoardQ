#ifndef JOSEKIPOSITIONBAR_H
#define JOSEKIPOSITIONBAR_H

/// @file josekipositionbar.h
/// @brief 定跡ウィンドウの局面の行（局面の説明・SFEN とコピー・手数違いの登録・定跡を外れた手）

#include <QString>
#include <QWidget>
#include <optional>

#include "josekitypes.h"

class ElideLabel;
class QLabel;
class QPushButton;

/**
 * @brief 表示中の局面を1行で示す
 *
 * SFEN は行の中に置き、行が足りなければ SFEN から省略する（下の表の位置を動かさない）。
 */
class JosekiPositionBar : public QWidget
{
    Q_OBJECT

#ifdef SHOGIBOARDQ_TESTING
    friend class TestJosekiWindow;
#endif

public:
    explicit JosekiPositionBar(QWidget *parent = nullptr);

    /// 局面 sfen（空なら未設定）と、定跡の登録 lookup（定跡を引いていなければ nullopt）を出す
    void showPosition(const QString &sfen, const std::optional<JosekiPositionLookup> &lookup);
    /// 表示中の手順が定跡を外れた手（0 は外れていない、負は出さない）
    void setDeviation(int ply, const QString &moveText);
    /// 外れた手へ移ってよいか
    void setDeviationEnabled(bool enabled);
    /// 書体に大きさを合わせる（SFEN は small で出す）
    void applyFonts(const QFont &font, const QFont &small);

signals:
    void deviationPlyRequested(int ply);

private slots:
    void onCopySfenClicked();
    void onDeviationClicked();

private:
    void updateSummary();

    QString m_sfen;
    int m_deviationPly = -1;
    bool m_deviationEnabled = true;

    QLabel *m_positionSummaryLabel = nullptr;
    ElideLabel *m_sfenLabel = nullptr;
    QPushButton *m_copySfenButton = nullptr;
    QLabel *m_registeredPliesLabel = nullptr;
    QPushButton *m_deviationButton = nullptr;
};

#endif // JOSEKIPOSITIONBAR_H
