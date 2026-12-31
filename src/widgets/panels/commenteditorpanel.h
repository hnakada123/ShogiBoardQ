#ifndef COMMENTEDITORPANEL_H
#define COMMENTEDITORPANEL_H

/// @file commenteditorpanel.h
/// @brief 棋譜コメント編集パネルクラスの定義

#include <QWidget>
#include <QString>
#include <QPoint>

#include "fontsizehelper.h"

class EditActions;
class QTextEdit;
class QToolButton;
class QPushButton;
class QLabel;
class QEvent;

/**
 * @brief 棋譜コメントドックの中身（表示中の手のコメントの表示と編集）
 *
 * 部品はコンストラクタで作る。ツールバー（文字の大きさ・元に戻す・切り取り・コピー・貼り付け・更新）と編集欄を持つ。
 */
class CommentEditorPanel : public QWidget
{
    Q_OBJECT

public:
    explicit CommentEditorPanel(QWidget* parent = nullptr);
    ~CommentEditorPanel() override;

    /// プレーンテキストでコメントを設定（URLをリンクに変換）
    void setCommentText(const QString& text);

    /// 現在の手数インデックスを設定
    void setCurrentMoveIndex(int index);

    /// 現在の手数インデックスを取得
    int currentMoveIndex() const { return m_currentMoveIndex; }

    /// 「コメント更新」を押していない編集があるか
    bool hasUnsavedComment() const { return m_isCommentDirty; }

    /// 未更新の本文を捨てる（本文は次に出す手のコメントで置き換わる。確認は CommentController が出す）
    void discardPendingComment();

    /// 「コメント更新」と同じく、未更新の本文を commentUpdated で知らせる（未更新の本文がなければ何もしない）
    void commitPendingComment();

public slots:
    /// コメントを書けるか。書けなくする前に、未更新の本文は更新する
    void setEditingEnabled(bool enabled);

signals:
    /// コメント更新シグナル
    void commentUpdated(const QString& newComment);

protected:
    bool eventFilter(QObject* obj, QEvent* ev) override;

private slots:
    /// コメント欄の文字の大きさを変える（A-/A+）
    void applyCommentFontSize(int size);
    void onUpdateCommentClicked();
    void onCommentTextChanged();
    void updatePasteAvailability();

private:
    /// 整形済みHTMLでコメントを設定
    void setCommentHtml(const QString& html);
    /// プレーンテキストをエスケープし、URLをHTMLリンクに変換
    static QString convertUrlsToLinks(const QString& text);

    void buildCommentToolbar(QWidget* parentWidget);
    void buildCommentEdit();
    void updateEditingIndicator();
    /// 本文を書けるか（書けない状態か、長くて省略した本文なら読み取り専用）と、その説明を合わせる
    void updateReadOnly();
    void fixPositionLabelSize();
    bool showsAppliedHtml(const QString& html) const;

    // UI
    QTextEdit* m_comment = nullptr;
    QWidget* m_commentViewport = nullptr;
    QWidget* m_commentToolbar = nullptr;
    QToolButton* m_btnFontIncrease = nullptr;
    QToolButton* m_btnFontDecrease = nullptr;
    EditActions* m_editActions = nullptr;  ///< 元に戻す〜貼り付け（ボタンと標準ショートカット）
    QPushButton* m_btnUpdateComment = nullptr;
    QLabel* m_editingLabel = nullptr;
    QLabel* m_positionLabel = nullptr;

    // State
    FontSizeHelper m_fontSize;   ///< コメント欄の文字の大きさ（変更のたびに保存する）
    int m_currentMoveIndex = -1;
    QString m_originalComment;
    bool m_isCommentDirty = false;
    bool m_editingEnabled = true;
    bool m_truncated = false;           ///< 長いコメントの先頭だけを表示している
    QString m_appliedHtml;              ///< 最後に setHtml で表示した文書
    bool m_appliedHtmlIntact = false;   ///< その後、文書の中身が変わっていないか（textChanged が来ていない）
    QString m_pressedAnchor;
    QPoint m_linkPressPosition;
};

#endif // COMMENTEDITORPANEL_H
