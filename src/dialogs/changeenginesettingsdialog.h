#ifndef CHANGEENGINESETTINGSDIALOG_H
#define CHANGEENGINESETTINGSDIALOG_H

/// @file changeenginesettingsdialog.h
/// @brief エンジン設定変更ダイアログクラスの定義

#include "appdialog.h"
#include <memory>

#include "engineresourceadvisor.h"
#include "registeredengines.h"
#include "systemspec.h"

class EngineSettingsOptionHandler;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace Ui {
class ChangeEngineSettingsDialog;
}

/// 将棋エンジン設定を変更するダイアログ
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

    QLabel* m_detectedSpecLabel = nullptr;
    QComboBox* m_resourceProfileCombo = nullptr;
    QPushButton* m_applyRecommendedButton = nullptr;
    QLabel* m_recommendationPreviewLabel = nullptr;
    QLabel* m_resourceWarningBanner = nullptr;

    QCheckBox* m_ponderEnabled = nullptr;
    QCheckBox* m_sendUnreportedPonder = nullptr;
    bool m_defaultPonderEnabled = false;

    void createResourceAdvisorWidgets(QVBoxLayout* layout);
    void createPonderWidgets(QVBoxLayout* layout);
    EngineResourceProfile selectedResourceProfile() const;
    void updateRecommendationPreview();
    void updateResourceWarnings();

    // エンジンオプションに基づいてUIコンポーネントを作成して配置する。
    void createOptionWidgets();

private slots:
    void saveEngineSettings();
    void restoreDefaultSettings();
    void onResourceProfileChanged();
    void applyRecommendedSettings();
    void onOptionValuesChanged();
};

#endif // CHANGEENGINESETTINGSDIALOG_H
