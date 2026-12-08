/// @file collapsiblegroupbox.cpp
/// @brief 折りたたみ可能グループボックスクラスの実装

#include "collapsiblegroupbox.h"
#include "apptheme.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QStyle>

CollapsibleGroupBox::CollapsibleGroupBox(const QString& title, QWidget* parent)
    : QWidget(parent)
    , m_toggleButton(new QPushButton(this))
    , m_contentFrame(new QFrame(this))
    , m_contentLayout(new QVBoxLayout(m_contentFrame))
    , m_animationGroup(new QParallelAnimationGroup(this))
    , m_title(title)
{
    // サイズポリシーを設定して水平方向に広がるようにする
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // トグルボタンの設定
    m_toggleButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_toggleButton->setCheckable(true);
    m_toggleButton->setChecked(true);
    m_toggleButton->setAutoDefault(false);
    AppTheme::setRole(m_toggleButton, AppTheme::Role::CollapsibleToggle);
    updateToggleButtonText(title);

    // 見出しの右端の札（押しても見出しのボタンが受ける）
    auto* badgeLayout = new QHBoxLayout(m_toggleButton);
    badgeLayout->setContentsMargins(0, 0, 12, 0);
    badgeLayout->addStretch();
    m_badge = new QLabel(m_toggleButton);
    m_badge->setTextFormat(Qt::PlainText);
    m_badge->setAttribute(Qt::WA_TransparentForMouseEvents);
    AppTheme::setRole(m_badge, AppTheme::Role::ChangeBadge);
    m_badge->setVisible(false);
    badgeLayout->addWidget(m_badge, 0, Qt::AlignVCenter);

    // コンテンツフレームの設定
    m_contentFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_contentFrame->setObjectName(QStringLiteral("engineOptionContent"));
    m_contentFrame->setStyleSheet(QStringLiteral(
        "QFrame#engineOptionContent { border: 1px solid palette(midlight); border-top: none; "
        "border-bottom-left-radius: 4px; border-bottom-right-radius: 4px; background: palette(base); }"));

    // コンテンツレイアウトの設定
    m_contentLayout->setContentsMargins(12, 8, 12, 12);
    m_contentLayout->setSpacing(8);

    // メインレイアウトに追加（ストレッチファクター0で幅を親に合わせる）
    mainLayout->addWidget(m_toggleButton, 0);
    mainLayout->addWidget(m_contentFrame, 0);

    // アニメーションの設定
    m_contentAnimation = new QPropertyAnimation(m_contentFrame, "maximumHeight", this);
    m_contentAnimation->setDuration(200);
    m_contentAnimation->setEasingCurve(QEasingCurve::InOutQuad);
    m_animationGroup->addAnimation(m_contentAnimation);

    // ボタンクリック時の接続
    connect(m_toggleButton, &QPushButton::clicked, this, &CollapsibleGroupBox::onToggleClicked);
}

void CollapsibleGroupBox::updateToggleButtonText(const QString& title)
{
    QString arrow = m_expanded ? QString::fromUtf8("\u25BC ") : QString::fromUtf8("\u25B6 ");
    m_toggleButton->setText(arrow + title);
}

void CollapsibleGroupBox::setBadgeText(const QString& text)
{
    if (m_badge->text() != text) m_badge->setText(text);
    m_badge->setVisible(!text.isEmpty());
}

void CollapsibleGroupBox::setExpanded(bool expanded, bool animated)
{
    if (m_expanded == expanded) {
        return;
    }

    m_expanded = expanded;
    m_toggleButton->setChecked(expanded);
    updateToggleButtonText(m_title);

    // アニメーションを停止し、前回の終了ハンドラを解除
    disconnect(m_animationGroup, &QParallelAnimationGroup::finished, this, nullptr);
    m_animationGroup->stop();

    if (!animated) {
        m_contentFrame->setMaximumHeight(QWIDGETSIZE_MAX);
        m_contentFrame->setVisible(expanded);
        return;
    }

    if (expanded) {
        // 展開アニメーション
        m_contentFrame->setMaximumHeight(0);
        m_contentFrame->setVisible(true);

        // コンテンツの実際の高さを計算
        m_contentFrame->setMaximumHeight(QWIDGETSIZE_MAX);
        int contentHeight = m_contentFrame->sizeHint().height();
        m_contentFrame->setMaximumHeight(0);

        m_contentAnimation->setStartValue(0);
        m_contentAnimation->setEndValue(contentHeight);
        connect(m_animationGroup, &QParallelAnimationGroup::finished,
                this, &CollapsibleGroupBox::onExpandAnimationFinished,
                Qt::SingleShotConnection);
        m_animationGroup->start();
    } else {
        // 折りたたみアニメーション
        int contentHeight = m_contentFrame->height();
        m_contentAnimation->setStartValue(contentHeight);
        m_contentAnimation->setEndValue(0);

        // アニメーション終了後にコンテンツを非表示
        connect(m_animationGroup, &QParallelAnimationGroup::finished,
                this, &CollapsibleGroupBox::onCollapseAnimationFinished,
                Qt::SingleShotConnection);

        m_animationGroup->start();
    }
}

void CollapsibleGroupBox::onToggleClicked()
{
    setExpanded(!m_expanded);
}

void CollapsibleGroupBox::onExpandAnimationFinished()
{
    if (m_expanded) {
        m_contentFrame->setMaximumHeight(QWIDGETSIZE_MAX);
    }
}

void CollapsibleGroupBox::onCollapseAnimationFinished()
{
    if (!m_expanded) {
        m_contentFrame->setVisible(false);
        m_contentFrame->setMaximumHeight(QWIDGETSIZE_MAX);
    }
}
