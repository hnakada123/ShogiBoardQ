/// @file appdialog.h
/// @brief アプリ内カスタムダイアログの共通基底クラス（標準レイアウト・文字サイズ・サイズ永続化）

#ifndef APPDIALOG_H
#define APPDIALOG_H

#include <QDialog>
#include <QDialogButtonBox>
#include <QSize>

#include "dialogfontscale.h"
#include "setting.h"

class QVBoxLayout;
class QWidget;

/**
 * @brief アプリ内カスタムダイアログの共通基底クラス
 *
 * 余白・ボタンの役割統一・A-/A+ 文字サイズ調整・ウィンドウサイズ永続化を
 * 基底側で一元管理し、各ダイアログの定型初期化コードを集約する。
 * `.ui` ベース・コード構築ベース双方のダイアログから利用できる。
 */
class AppDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AppDialog(QWidget* parent = nullptr, Qt::WindowFlags flags = Qt::WindowFlags());
    ~AppDialog() override = default;

    /// 標準の縦方向レイアウト（余白 16px・間隔 10px）を遅延生成して返す
    QVBoxLayout* contentLayout();

    /// 標準レイアウトへ本体ウィジェットを追加する
    void setContentWidget(QWidget* widget, int stretch = 1);

    /// 標準ボタン群（QDialogButtonBox）を作成して標準レイアウト末尾に追加し、accept/reject を配線する
    QDialogButtonBox* addStandardButtons(QDialogButtonBox::StandardButtons buttons);

    /// A-/A+ 文字サイズ操作とオプションのサイズ永続化を設定する
    DialogFontScale* setupFontScale(const Setting<int>& fontSize,
                                    const DialogFontScale::Options& options = {});
    DialogFontScale* setupFontScale(const BoundedSetting<int>& fontSize,
                                    const DialogFontScale::Options& options = {});

    /// 設定済みの DialogFontScale を返す（未設定なら nullptr）
    DialogFontScale* fontScale() const { return m_fontScale; }

    /// 文字サイズ操作を持たないダイアログ向けにサイズ復元と閉鎖時保存を有効化する
    void rememberSize(const Setting<QSize>& sizeSetting);

    /// 余白・ボタン高さ・未設定ボタンの既定役割をアプリ標準に揃える
    void standardizeAppearance();

private:
    DialogFontScale* m_fontScale = nullptr;
};

#endif // APPDIALOG_H
