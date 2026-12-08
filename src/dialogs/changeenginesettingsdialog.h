#ifndef CHANGEENGINESETTINGSDIALOG_H
#define CHANGEENGINESETTINGSDIALOG_H

/// @file changeenginesettingsdialog.h
/// @brief エンジン設定変更ダイアログクラスの定義

#include "appdialog.h"
#include <memory>
#include <optional>

#include "engineresourceadvisor.h"
#include "registeredengines.h"
#include "systemspec.h"

class EngineRecommendationPanel;
class EngineSettingsChangesBar;
class EngineSettingsOptionHandler;
class QCheckBox;
class QVBoxLayout;

namespace Ui {
class ChangeEngineSettingsDialog;
}

/// 将棋エンジン設定を変更するダイアログ。
/// 画面を開いてから変わったオプションは行に印を付け、下の帯（EngineSettingsChangesBar）に一覧を出す
class ChangeEngineSettingsDialog : public AppDialog
{
    Q_OBJECT

public:
    /// engine のオプションと先読みの設定を読み、変更する画面を作る（作者名は見出しに出す）
    explicit ChangeEngineSettingsDialog(const EngineEntry& engine, QWidget* parent = nullptr);

    /// テストや特定環境検証用に PC スペックを明示指定して画面を作る
    ChangeEngineSettingsDialog(const EngineEntry& engine, const SystemSpec& systemSpec, QWidget* parent = nullptr);

    // デストラクタ
    ~ChangeEngineSettingsDialog() override;

    /// engine の設定ダイアログを parent の上にモーダルで開き、閉じるまで待つ（OK なら保存する）。
    /// エンジンを選ぶ部品（EngineSelector）の「設定」を受けるダイアログ・部品はこれで開く
    static void showFor(const EngineEntry& engine, QWidget* parent);

private:
    // UIコンポーネントのポインタを保持するためのポインタ変数
    std::unique_ptr<Ui::ChangeEngineSettingsDialog> ui;

    // オプション管理ハンドラ
    std::unique_ptr<EngineSettingsOptionHandler> m_optionHandler;

    SystemSpec m_systemSpec;

    EngineRecommendationPanel* m_recommendationPanel = nullptr;
    EngineSettingsChangesBar* m_changesBar = nullptr;

    QCheckBox* m_ponderEnabled = nullptr;
    QCheckBox* m_sendUnreportedPonder = nullptr;
    bool m_defaultPonderEnabled = false;
    bool m_scrollWidthPending = false;

    /// 最後に適用したおすすめ設定の用途（変わった項目がすべてそれによるとき、帯に名前を出す）
    std::optional<EngineResourceProfile> m_appliedProfile;

    void createPonderWidgets(QVBoxLayout* layout);
    void createChangesBar();
    ResourceAssessment currentAssessment() const;
    /// 注意・危険、おすすめ設定の表、変更の帯、「適用」の件数を今の値に合わせる
    void updateChangeState();
    /// 行がスクロールの領域に見えていなければ、区分の見出しも見える位置まで送る
    void scrollToRow(QWidget* row);

    bool eventFilter(QObject* watched, QEvent* event) override;

    // エンジンオプションに基づいてUIコンポーネントを作成して配置する。
    void createOptionWidgets();

private slots:
    void saveEngineSettings();
    void restoreDefaultSettings();
    void onOptionValuesChanged();
    void onApplyRecommended(EngineResourceProfile profile, const QHash<QString, QString>& values);
    void scrollToFirstChange();
    void onRevertAll();
    void onOnlyChangedToggled(bool checked);
    void onShowOption(const QString& optionName);
    void fitDialogButtons();
    void fitScrollAreaWidth();
};

#endif // CHANGEENGINESETTINGSDIALOG_H
