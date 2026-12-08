#ifndef COLLAPSIBLEGROUPBOX_H
#define COLLAPSIBLEGROUPBOX_H

/// @file collapsiblegroupbox.h
/// @brief 折りたたみ可能グループボックスクラスの定義


#include <QWidget>
#include <QVBoxLayout>
#include <QFrame>
#include <QPushButton>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>

class QLabel;

// 折りたたみ可能なグループボックスウィジェット
// クリックで展開/折りたたみを切り替えられる
class CollapsibleGroupBox : public QWidget
{
    Q_OBJECT

public:
    explicit CollapsibleGroupBox(const QString& title, QWidget* parent = nullptr);

    // コンテンツエリアのレイアウトを取得
    QVBoxLayout* contentLayout() const { return m_contentLayout; }

    // 展開/折りたたみ状態を設定（animated が false ならすぐに切り替える）
    void setExpanded(bool expanded, bool animated = true);

    /// 展開しているか
    bool isExpanded() const { return m_expanded; }

    /// 見出しの右端に出す札（折りたたんでいても見える。空の文で消す）
    void setBadgeText(const QString& text);

private slots:
    // トグルボタンがクリックされた時の処理
    void onToggleClicked();
    // 展開アニメーション完了後に最大高さ制限を解除する
    void onExpandAnimationFinished();
    // 折りたたみアニメーション完了後にコンテンツを非表示にする
    void onCollapseAnimationFinished();

private:
    // ヘッダーボタン（タイトルと矢印を表示）
    QPushButton* m_toggleButton;

    // 見出しの右端の札
    QLabel* m_badge = nullptr;

    // コンテンツを格納するフレーム
    QFrame* m_contentFrame;

    // コンテンツエリアのレイアウト
    QVBoxLayout* m_contentLayout;

    // 展開状態
    bool m_expanded = true;

    // アニメーショングループ
    QParallelAnimationGroup* m_animationGroup = nullptr;

    // コンテンツの高さアニメーション
    QPropertyAnimation* m_contentAnimation = nullptr;

    // ボタンテキストを更新
    void updateToggleButtonText(const QString& title);

    // タイトル（矢印なし）
    QString m_title;
};

#endif // COLLAPSIBLEGROUPBOX_H
