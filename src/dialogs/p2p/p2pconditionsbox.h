#ifndef P2PCONDITIONSBOX_H
#define P2PCONDITIONSBOX_H

/// @file p2pconditionsbox.h
/// @brief 「招待」タブの「あなたと対局の条件」の枠（表示名・対局者・持ち時間・先後）

#include <QByteArray>
#include <QGroupBox>

#include "p2pgamecoordinator.h"

class EngineSelector;
struct EngineEntry;
class QComboBox;
class QLineEdit;
class QPushButton;
class QSpinBox;

/**
 * @brief 名乗る名前と対局の条件の枠
 *
 * 招待を作るときも、招待を受けるときも使う。欄の値と、その読み込み・保存、表示名の検査、対局者（人間か登録エンジンか）の
 * 選択を受け持つ。
 */
class P2pConditionsBox : public QGroupBox
{
    Q_OBJECT
public:
    /// player はこの PC の何人目のプレイヤーか（表示名と対局者の選択を、プレイヤーごとに覚える）
    explicit P2pConditionsBox(int player, QWidget* parent = nullptr);

    /// 名乗る表示名・持ち時間・先後の希望・自分の対局者（人間か、登録エンジンか）
    P2pGameCoordinator::Conditions conditions() const;

    /// 表示名が使えるか
    bool hasValidDisplayName() const;
    /// 表示名が使えるか確かめる（使えなければ知らせて、表示名の欄に入力を移して false）
    bool checkDisplayName();

    void loadSettings();
    void saveSettings();
    /// 登録エンジンの一覧を読み直す（選んでいたエンジンが削除されていれば「人間」に戻す。別のエンジンに替えない）
    void reloadEngines();
    /// 対局者を選べるか（交渉・対局の間は、相手に伝えた対局者を変えられない）
    void setPlayerSelectable(bool selectable);

private slots:
    void onEngineSettingsRequested(const EngineEntry& engine);

private:
    int m_player = 1;
    QByteArray m_engineNameKey;   ///< 選んだエンジンの登録名を保存するキー（プレイヤーごと。EngineSelector に渡す）
    QLineEdit* m_displayName = nullptr;
    QComboBox* m_playerKind = nullptr;            ///< 「対局者」（先頭が「人間」、その後に登録エンジン）
    QPushButton* m_engineSettings = nullptr;
    EngineSelector* m_engineSelector = nullptr;
    QSpinBox* m_mainMinutes = nullptr;
    QSpinBox* m_byoyomi = nullptr;
    QComboBox* m_side = nullptr;
};

#endif // P2PCONDITIONSBOX_H
