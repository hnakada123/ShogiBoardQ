#ifndef DIALOGFONTSCALE_H
#define DIALOGFONTSCALE_H

#include <QPointer>
#include <QSize>
#include <QString>
#include <QWidget>

#include <functional>
#include <optional>

#include "dialoglayout.h"
#include "setting.h"
#include "settingscommon.h"

class FontSizeControl;
class FontSizeHelper;
class QAbstractButton;
class QColorDialog;
class QDialog;
class QLabel;
class QLayout;

/**
 * @brief ダイアログの文字の大きさ（A-/A+）と保存を受け持つ（全ダイアログ共通の仕組み）
 *
 * 各部品の元の大きさからの差で拡大・縮小するので、見出しなどの相対的な大きさは保たれる。
 * A-/A+ はダイアログが置いたボタンを渡せばそれを使い、渡さなければ決定ボタンの列に作る。
 * 独自描画の盤面などは dialogFontScaleExcluded プロパティで対象外にできる。
 */
class DialogFontScale : public QWidget
{
public:
    struct Options {
        std::optional<Setting<QSize>> size;     ///< ダイアログの大きさも保存する（値コピー保持）
        int minSize = SettingsCommon::kMinFontSize;
        int maxSize = SettingsCommon::kMaxFontSize;
        QAbstractButton* decrease = nullptr;    ///< ダイアログが置いた A-（無ければ作る）
        QAbstractButton* increase = nullptr;    ///< ダイアログが置いた A+
        QLabel* sizeLabel = nullptr;            ///< 今の大きさを出すラベル（ボタンを渡したとき）
    };

    /**
     * @brief dialog に文字の大きさの操作を付ける
     * @param fontSize 保存先。既定値が 0 なら、未保存のときはダイアログの元の大きさを使う
     * @return 付けた部品（fontSize()->fontSizeChanged で、大きさに合わせた追加の調整ができる）
     */
    static DialogFontScale* install(QDialog* dialog, const Setting<int>& fontSize, const Options& options);
    static DialogFontScale* install(QDialog* dialog, const Setting<int>& fontSize) { return install(dialog, fontSize, {}); }
    /// BoundedSetting<int> 用オーバーロード（スライシングを防止し、設定の上下限を自動適用する）
    static DialogFontScale* install(QDialog* dialog, const BoundedSetting<int>& fontSize, const Options& options);
    static DialogFontScale* install(QDialog* dialog, const BoundedSetting<int>& fontSize) { return install(dialog, fontSize, {}); }

    /// 文字の大きさ（範囲と保存）
    FontSizeHelper* fontSize() const { return m_fontSize; }

    /// 独自描画の盤面など、文字サイズの自動スケーリングから除外するウィジェットに印を付ける
    static void exclude(QWidget* widget);
    /// exclude() で対象外にされているか
    static bool isExcluded(const QWidget* widget);

    /// AppNotice / 確認ボックスがメッセージボックスへ適用する文字（保存済みの大きさ）を返す。
    /// 表示前に本文の幅を測るときに使う。
    static QFont messageBoxFont(const QFont& font);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    DialogFontScale(QDialog* dialog, int initialSize, const Options& options, std::function<void(int)> saveFn);
    void applySize(int size);
    void prepareFontInheritance();
    /// 折り返すラベルの高さと大きさの決め直しを、次のイベントループで1回だけ行う
    void scheduleLayoutUpdate();
    void updateLayout();
    bool attachToLayout();

    struct CustomSizeEntry {
        QPointer<QWidget> widget;
        int deltaFromBase = 0;
    };

    QDialog* m_dialog;
    QLabel* m_sizeLabel = nullptr;
    FontSizeHelper* m_fontSize;  ///< 文字の大きさ（範囲と保存。A-/A+ をつなぐ）
    FontSizeControl* m_buttons = nullptr;   ///< A-/A+（m_fontSize の子）
    QPointer<QLayout> m_footer; ///< 文字サイズ操作と決定ボタンを並べる操作列（二段に折り返す）
    QPointer<QLayout> m_hostLayout; ///< 操作列を入れたダイアログのレイアウト（QMessageBox は作り直すことがある）
    int m_baseSize;
    std::optional<Setting<QSize>> m_sizeSetting;
    bool m_ownButtons = true;   ///< A-/A+ をこの部品が作って操作列に置いた
    bool m_attached = false;
    bool m_fontInheritancePrepared = false;
    bool m_layoutUpdatePending = false;   ///< updateLayout を予約してある
    QList<CustomSizeEntry> m_customSizes; ///< 元の文字サイズを基準から変えていた子部品だけの差分記録
    DialogUtils::DialogSizeGuard m_sizeGuard;
};

namespace DialogUtils {

/// フォントサイズ操作（A-/A+）とサイズ永続化を備えた非ネイティブ・ウィンドウモーダルの色選択ダイアログを生成する。
QColorDialog* createFontScaledColorDialog(QWidget* parent, const QString& objectName,
                                          const Setting<int>& fontSetting, const Setting<QSize>& sizeSetting);

} // namespace DialogUtils

#endif // DIALOGFONTSCALE_H
