#ifndef JOSEKIBOOKDRILLSETUPDIALOG_H
#define JOSEKIBOOKDRILLSETUPDIALOG_H

/// @file josekibookdrillsetupdialog.h
/// @brief 開いている定跡ファイルから暗記ドリルを始めるための条件設定ダイアログ

#include "appdialog.h"
#include "josekibookstudysource.h"
#include "josekibookview.h"

#include <QString>
#include <memory>
#include <optional>

class JosekiBookSession;
class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QDoubleSpinBox;
class QLabel;
class QRadioButton;
class QSpinBox;
class QVBoxLayout;

/**
 * @brief 手持ち定跡ファイル（JosekiBookView）を学習ソースとして開始するための条件ダイアログ
 *
 * 起点局面（初期局面／現在局面）・学習者手番・最大手数・最小出現比率・最小出現頻度・評価値下限・
 * 相手応手の選び方を設定し、現在の条件で何手まで出題できるかをリアルタイム表示する。
 */
class JosekiBookDrillSetupDialog : public AppDialog
{
    Q_OBJECT

public:
    /// 確定した条件で作った教材と、相手応手の選び方
    struct Drill {
        std::unique_ptr<JosekiStudySource> source;
        int replyMode = 0;   ///< JosekiStudySession::ReplySelectionMode
    };
    /// 開いている定跡 book の出題条件を尋ねて教材を作る（定跡が空・取りやめなら nullopt）
    static std::optional<Drill> ask(const JosekiBookSession& book, const QString& currentSfen, QWidget* parent);

    JosekiBookDrillSetupDialog(JosekiBookView book, const QString& bookTitle,
                               const QString& currentSfen, QWidget* parent = nullptr);

    /// ダイアログで確定した出題条件
    JosekiBookStudySource::Options selectedOptions() const;
    /// 選択された相手応手モード（JosekiStudySession::ReplySelectionMode 相当の 0..2）
    int selectedReplyMode() const;

protected:
    void accept() override;

private slots:
    void onConditionChanged();

private:
    void buildUi();
    void buildFilterForm(QVBoxLayout* root);
    void buildFooter(QVBoxLayout* root);
    void loadSettings();
    void saveSettings() const;

    JosekiBookView m_book;
    QString m_bookTitle;
    QString m_currentSfen;

    QLabel* m_bookTitleLabel = nullptr;
    QRadioButton* m_startHirateRadio = nullptr;
    QRadioButton* m_startCurrentRadio = nullptr;
    QComboBox* m_sideCombo = nullptr;
    QSpinBox* m_maxPlySpin = nullptr;
    QDoubleSpinBox* m_minRatioSpin = nullptr;
    QSpinBox* m_minFreqSpin = nullptr;
    QCheckBox* m_useMinValueCheck = nullptr;
    QSpinBox* m_minValueSpin = nullptr;
    QComboBox* m_replyModeCombo = nullptr;
    QLabel* m_previewLabel = nullptr;
    QDialogButtonBox* m_buttonBox = nullptr;
};

#endif // JOSEKIBOOKDRILLSETUPDIALOG_H
