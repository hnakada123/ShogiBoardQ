#ifndef THEMECOLORS_H
#define THEMECOLORS_H

/// @file themecolors.h
/// @brief 画面の配色（明るい・暗い）と、明るい配色の色から暗い配色の色を決める規則

#include <QColor>
#include <QPalette>
#include <QString>

/**
 * 色は明るい配色の値で書き、描くときに shade()（スタイルシートは themed()）を通す。暗い配色では、色合いを
 * 保ったまま知覚的な明るさ（OKLab の L）を反転するので、背景と文字の明るさの差が保たれる。
 * 盤・駒・盤の矢印（利用者が選ぶ盤の配色）と、白い文字を載せる濃い色の地には使わない。
 *
 * 配色は起動時に1度だけ決める（作った部品や画像の色は後から変えない。変更は再起動で反映する）。
 */
namespace AppTheme {

enum class Scheme { Light, Dark };

/// 設定の値（"light"・"dark"・"system"）から配色を決める。"system" は OS の配色（分からなければ明るい配色）
Scheme resolveScheme(const QString& setting);

/// 画面の配色を決める。QApplication のスタイルを決めた後、共通のスタイルシート（apply）と部品より前に呼ぶ。
/// アプリのパレットと、対応する Qt・OS ではウィンドウの枠の配色も合わせる
void setScheme(Scheme scheme);
bool isDark();

/// 明るい配色の色 light を、今の配色で出す色
QColor shade(const QColor& light);
/// 明るい配色の色で書いたスタイルシートの #rgb・#rrggbb を、今の配色の色に置き換える
QString themed(const QString& lightStyleSheet);

/// 配色 scheme の QPalette
QPalette paletteFor(Scheme scheme);

} // namespace AppTheme

#endif // THEMECOLORS_H
