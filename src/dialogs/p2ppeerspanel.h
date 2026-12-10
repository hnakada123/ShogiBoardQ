#ifndef P2PPEERSPANEL_H
#define P2PPEERSPANEL_H

/// @file p2ppeerspanel.h
/// @brief 既知の相手の管理（純粋ビュー：表示と意図シグナルのみ。実装仕様 3.4節・3.3.3節・11章）

#include <QByteArray>
#include <QList>
#include <QString>
#include <QWidget>

class P2pPeersModel;
class QCheckBox;
class QLabel;
class QPushButton;
class QTableView;

class P2pPeersPanel : public QWidget
{
    Q_OBJECT
public:
    struct DisplayRow {
        QByteArray playerKey;
        QString localName;
        QString displayName;
        QString displayNameToolTip;
        QString shortPlayerId;
        QString playerIdToolTip;
        QString friendText;
        QString verifiedText;
        QString blockedText;
        QString gamesText;
        QString unconfirmedText;
        bool isFriend = false;
        bool verified = false;
        bool blocked = false;
        bool online = false;
    };

    explicit P2pPeersPanel(QWidget* parent = nullptr);
    ~P2pPeersPanel() override;

    /// 表示行を差し替える（選択中の相手があれば選択を維持する）
    void setRows(QList<DisplayRow> rows);
    /// 協力ノード経由の友だち在席機能が使えるかを表示へ反映する
    void setPresenceAvailable(bool available);
    /// 「友だちに在席を知らせる」のチェックを、保存した設定に合わせる（知らせは出さない）
    void setSharing(bool sharing);

signals:
    /// 一覧の再読み込みを要求する
    void reloadRequested();
    /// 選んだ相手に手元の名前を付ける操作を要求する
    void renameRequested(const QByteArray& playerKey, const QString& currentLocalName);
    /// 選んだ相手の確認コード表示を要求する
    void verificationCodeRequested(const QByteArray& playerKey);
    /// 選んだ相手の「確認済み」切り替えを要求する
    void verifiedToggleRequested(const QByteArray& playerKey, bool verified);
    /// 選んだ相手のブロック切り替えを要求する
    void blockedToggleRequested(const QByteArray& playerKey, bool blocked);
    /// 選んだ相手の友だち登録・解除を要求する
    void friendToggleRequested(const QByteArray& playerKey, bool add);
    /// 選んだ友だちに対局を申し込む
    void applyRequested(const QByteArray& playerKey);
    /// 選んだ相手の記録削除を要求する
    void removeRequested(const QByteArray& playerKey);
    /// 「友だちに在席を知らせる」を切り替えた（保存と反映は受け手が行う）
    void sharingToggled(bool sharing);
    /// このタブの表示状態が変わった（表示している間だけ在席を調べるため）
    void visibilityChanged(bool visible);

public slots:
    /// 一覧の再読み込みをコントローラへ要求する
    void reload();

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private slots:
    void onRename();
    void onShowCode();
    void onToggleVerified();
    void onToggleBlocked();
    void onToggleFriend();
    void onApply();
    void onRemove();
    void onSelectionChanged();

private:
    QByteArray selectedKey() const;
    const DisplayRow* selectedRow() const;

    P2pPeersModel* m_model = nullptr;
    QTableView* m_table = nullptr;
    QPushButton* m_rename = nullptr;
    QPushButton* m_code = nullptr;
    QPushButton* m_verified = nullptr;
    QPushButton* m_blocked = nullptr;
    QPushButton* m_friend = nullptr;
    QPushButton* m_apply = nullptr;
    QPushButton* m_remove = nullptr;
    QCheckBox* m_share = nullptr;
    QLabel* m_friendNote = nullptr;
    bool m_presenceAvailable = false;
};

#endif // P2PPEERSPANEL_H
