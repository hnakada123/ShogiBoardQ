#ifndef ENGINERECOMMENDATIONPANEL_H
#define ENGINERECOMMENDATIONPANEL_H

/// @file enginerecommendationpanel.h
/// @brief エンジン設定ダイアログの「PCスペックとおすすめ設定」の枠

#include <QGroupBox>
#include <QHash>
#include <QList>
#include <QString>

#include "engineoption.h"
#include "engineresourceadvisor.h"
#include "systemspec.h"

class QAbstractButton;
class QButtonGroup;
class QLabel;
class QPushButton;
class QVBoxLayout;

/**
 * @brief PC スペックと、用途ごとのおすすめ設定を出す枠
 *
 * 用途（デフォルト・軽め・標準・性能重視）を並べたボタンで選び、対象のオプションが「現在 → 適用後」で
 * どう変わるかを表で見せてから適用させる。変わる項目がなければ適用のボタンは押せない。
 * 選んだ用途は設定に保存する。値を入力欄に入れるのは受け手（applyRequested）
 */
class EngineRecommendationPanel : public QGroupBox
{
    Q_OBJECT

public:
    EngineRecommendationPanel(SystemSpec spec, QList<EngineOption> options, QWidget* parent);

    /// 選んでいる用途
    EngineResourceProfile selectedProfile() const { return m_profile; }

    /// 入力欄の今の値（spin 型のオプション）で「現在」の列と適用のボタンを更新する
    void setCurrentValues(const QHash<QString, qint64>& values);

signals:
    /// 「適用」が押された（values はオプション名 → 入れる値）
    void applyRequested(EngineResourceProfile profile, const QHash<QString, QString>& values);

private slots:
    void onProfileClicked(int id);
    void onApplyClicked();

private:
    /// 表の1行（対象のオプション1つ）
    struct PreviewRow {
        QString optionName;
        OptionResourceKind kind = OptionResourceKind::None;
        QLabel* current = nullptr;
        QLabel* next = nullptr;
    };

    void createSpecTiles(QVBoxLayout* layout);
    void createProfileButtons(QVBoxLayout* layout);
    void createPreview(QVBoxLayout* layout);
    void selectProfile(EngineResourceProfile profile);
    void updatePreview();

    SystemSpec m_spec;
    QList<EngineOption> m_options;
    EngineResourceProfile m_profile = EngineResourceProfile::Balanced;
    QList<OptionRecommendation> m_recommendations;
    QHash<QString, qint64> m_currentValues;

    QButtonGroup* m_profileButtons = nullptr;
    QLabel* m_profileDescription = nullptr;
    QList<PreviewRow> m_previewRows;
    QLabel* m_previewNotice = nullptr;
    QPushButton* m_applyButton = nullptr;
};

#endif // ENGINERECOMMENDATIONPANEL_H
