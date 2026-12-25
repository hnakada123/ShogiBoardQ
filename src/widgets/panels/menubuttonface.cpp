/// @file menubuttonface.cpp
/// @brief メニューウィンドウのボタンの見た目の実装

#include "menubuttonface.h"

#include <QAction>
#include <QFontMetrics>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

#include "apptheme.h"
#include "plaintooltip.h"

namespace {
QString displayText(QString text)
{
    static const QRegularExpression accessKey(QStringLiteral("\\s*\\(&[^)]\\)"));
    text.remove(accessKey);
    // && は表示用の &、単独の & はアクセラレータ。
    text.replace(QStringLiteral("&&"), QString(QChar(0x1f)));
    text.remove(QChar('&'));
    text.replace(QChar(0x1f), QChar('&'));
    return text;
}

QString toolTipText(const QAction& action, const QString& text)
{
    QString tooltip = text;
    if (!action.shortcut().isEmpty())
        tooltip += QStringLiteral(" (%1)").arg(action.shortcut().toString(QKeySequence::NativeText));
    if (!action.toolTip().isEmpty() && displayText(action.toolTip()) != text)
        tooltip += QLatin1Char('\n') + displayText(action.toolTip());
    return plainToolTip(tooltip);
}
}

MenuButtonFace::MenuButtonFace(QPushButton* button)
    : m_button(button)
{
    auto* layout = new QVBoxLayout(button);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(6);

    m_iconLabel = new QLabel(button);
    m_iconLabel->setAlignment(Qt::AlignCenter);
    m_iconLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    layout->addWidget(m_iconLabel, 0, Qt::AlignCenter);

    m_textLabel = new QLabel(button);
    m_textLabel->setObjectName(QStringLiteral("menuActionText"));
    m_textLabel->setTextFormat(Qt::PlainText);
    m_textLabel->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_textLabel->setWordWrap(true);
    m_textLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    AppTheme::setRole(m_textLabel, AppTheme::Role::MenuText);
    layout->addWidget(m_textLabel, 0, Qt::AlignCenter);
    // 高さを揃えて余った分は下に回し、同じ行のボタンでアイコンの位置を揃える
    layout->addStretch(1);

    m_checkedLabel = new QLabel(QStringLiteral("✓"), button);
    m_checkedLabel->setObjectName(QStringLiteral("menuActionChecked"));
    AppTheme::setRole(m_checkedLabel, AppTheme::Role::MenuChecked);
    m_checkedLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_checkedLabel->move(6, 3);
    m_checkedLabel->hide();
}

void MenuButtonFace::setSizes(int buttonSize, int fontSize, int iconSize, const QFont& base)
{
    const bool fontChanged = m_metrics.fontSize != fontSize;
    m_metrics.buttonSize = buttonSize;
    m_metrics.fontSize = fontSize;
    m_metrics.iconSize = iconSize;
    if (fontChanged) {
        QFont textFont = base;
        textFont.setPixelSize(fontSize);
        m_textLabel->setFont(textFont);
    }
}

void MenuButtonFace::showAction(const QAction& action)
{
    const QString text = displayText(action.text());
    m_metrics.text = text;
    m_textLabel->setText(text);
    m_button->setAccessibleName(text);
    m_button->setToolTip(toolTipText(action, text));
    m_button->setCheckable(action.isCheckable());
    m_button->setChecked(action.isChecked());
    m_checkedLabel->setVisible(action.isCheckable() && action.isChecked());
    showIcon(action.icon(), action.isEnabled() ? QIcon::Normal : QIcon::Disabled);
}

void MenuButtonFace::showIcon(const QIcon& icon, QIcon::Mode mode)
{
    const int size = m_metrics.iconSize;
    if (m_renderedIcon.size == size && m_renderedIcon.cacheKey == icon.cacheKey() && m_renderedIcon.mode == mode) return;
    m_iconLabel->setPixmap(icon.pixmap(size, size, mode));
    m_renderedIcon = {icon.cacheKey(), size, mode};
}

bool MenuButtonFace::setRowHeight(int height)
{
    if (m_metrics.rowHeight == height) return false;
    m_metrics.rowHeight = height;
    return true;
}

bool MenuButtonFace::updateGeometry()
{
    if (m_appliedMetrics == m_metrics) return false;
    m_appliedMetrics = m_metrics;

    // 文字を拡大したときも、最低8文字分の幅と全文を収める高さを確保する。
    const int width = qMax(m_metrics.buttonSize, m_metrics.fontSize * 8 + 24);
    const int textWidth = width - 24;
    const QFontMetrics metrics(m_textLabel->font());
    const int textHeight = qMax(metrics.lineSpacing() * 2,
        metrics.boundingRect(QRect(0, 0, textWidth, 10000),
                             Qt::TextWordWrap, m_metrics.text).height());
    m_naturalHeight = qMax(m_metrics.buttonSize * 4 / 5, m_metrics.iconSize + textHeight + 30);
    m_cardSize = QSize(width, qMax(m_naturalHeight, m_metrics.rowHeight));
    m_textLabel->setFixedSize(textWidth, textHeight);
    m_iconLabel->setFixedSize(m_metrics.iconSize, m_metrics.iconSize);
    m_button->setFixedSize(m_cardSize - QSize(4, 4));
    return true;
}
