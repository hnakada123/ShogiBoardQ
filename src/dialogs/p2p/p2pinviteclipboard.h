#ifndef P2PINVITECLIPBOARD_H
#define P2PINVITECLIPBOARD_H

/// @file p2pinviteclipboard.h
/// @brief 招待文字列・合言葉をクリップボードに入れ、期限が過ぎたら消す部品

#include <QObject>
#include <QString>
#include <QTimer>

/**
 * @brief 招待の秘密のコピー
 *
 * クリップボードの履歴に残さない印を付けて入れ、招待の期限が過ぎたとき・破棄するときに、まだその文字列のままなら消す。
 */
class P2pInviteClipboard : public QObject
{
    Q_OBJECT
public:
    explicit P2pInviteClipboard(QObject* parent = nullptr);
    ~P2pInviteClipboard() override;

    /// text をクリップボードに入れる（空なら何もしない）。expiresAt は招待の期限（UNIX 秒）
    void copy(const QString& text, quint64 expiresAt);

public slots:
    /// 入れた文字列がクリップボードに残っていれば消す
    void clear();

private:
    QString m_copied;   ///< 入れた文字列（消すときに照らす）
    QTimer m_timer;     ///< 期限で消すための単一タイマー（L10）
};

#endif // P2PINVITECLIPBOARD_H
