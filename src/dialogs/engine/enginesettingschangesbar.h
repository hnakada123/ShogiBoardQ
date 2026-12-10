#ifndef ENGINESETTINGSCHANGESBAR_H
#define ENGINESETTINGSCHANGESBAR_H

/// @file enginesettingschangesbar.h
/// @brief エンジン設定ダイアログの下に固定する「未保存の変更」の帯

#include <QFrame>
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

class FlowLayout;
class QCheckBox;
class QLabel;
class QPushButton;

/**
 * @brief 画面を開いてから変わった項目と、PC の上限に関わる注意・危険の件数を出す帯
 *
 * スクロールの領域の外（決定ボタンの上）に置くので、変わった行が画面の外にあっても見える。
 * 項目の札を押すとその行へ移る（optionRequested）。変わった項目も注意もなければ隠れる
 */
class EngineSettingsChangesBar : public QFrame
{
    Q_OBJECT

public:
    /// 変わった項目1つ（表記は受け手が決める）
    struct Change {
        QString optionName;
        QString from;
        QString to;
    };

    /// 帯に出す内容
    struct State {
        QList<Change> changes;
        QStringList warnedOptions;  ///< 変わっていないが注意・危険のある項目
        int dangerCount = 0;
        int cautionCount = 0;
        QString message;
    };

    /// optionNames は札を作る項目（エンジンのオプションの並び）。
    /// forbiddenOptions に含まれる項目の札は自動化 API から隠す
    EngineSettingsChangesBar(const QStringList& optionNames, QWidget* parent,
                             const QSet<QString>& forbiddenOptions = {});

    /// 内容を入れ替える（変わった項目も注意もなければ隠れる）。表示が変わったら true
    bool setState(const State& state);

    /// 「変更した項目だけ表示」がオンか
    bool onlyChangedShown() const;
    /// 「変更した項目だけ表示」を切り替える（onlyChangedToggled を出す）
    void setOnlyChangedShown(bool shown);

signals:
    void revertAllRequested();
    void onlyChangedToggled(bool checked);
    void optionRequested(const QString& optionName);

private slots:
    void onChipClicked();

private:
    QLabel* m_title = nullptr;
    QLabel* m_danger = nullptr;
    QLabel* m_caution = nullptr;
    QCheckBox* m_onlyChanged = nullptr;
    QPushButton* m_revertAll = nullptr;
    QLabel* m_message = nullptr;
    QWidget* m_chipArea = nullptr;
    QLabel* m_more = nullptr;
    QHash<QString, QPushButton*> m_chips;
};

#endif // ENGINESETTINGSCHANGESBAR_H
