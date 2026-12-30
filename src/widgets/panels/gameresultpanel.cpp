/// @file gameresultpanel.cpp
/// @brief 終局の結果の帯の実装

#include "gameresultpanel.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include "apptheme.h"
#include "plaintooltip.h"

GameResultPanel::GameResultPanel(QWidget* parent)
    : QFrame(parent)
    , m_title(new QLabel(this))
    , m_detail(new QLabel(this))
    , m_analyze(makeButton(tr("この棋譜を解析する"), "gameResultAnalyze"))
    , m_rematch(makeButton(tr("同じ条件でもう一局"), "gameResultRematch"))
    , m_suggestion(makeButton(QString(), "gameResultSuggestion"))
    , m_saved(new QLabel(this))
    , m_recordLink(makeButton(QString(), "gameResultRecordLink"))
{
    setObjectName(QStringLiteral("gameResultPanel"));
    AppTheme::setRole(this, AppTheme::Role::PlainBox);

    m_title->setObjectName(QStringLiteral("gameResultTitle"));
    m_title->setTextFormat(Qt::PlainText);
    QFont titleFont = font();
    titleFont.setPointSize(titleFont.pointSize() + 6);
    titleFont.setBold(true);
    m_title->setFont(titleFont);

    auto* close = new QToolButton(this);
    close->setObjectName(QStringLiteral("gameResultClose"));
    close->setText(QStringLiteral("×"));
    close->setToolTip(tr("閉じる"));
    close->setAccessibleName(tr("閉じる"));
    close->setAutoRaise(true);
    connect(close, &QToolButton::clicked, this, &QWidget::hide);

    m_detail->setObjectName(QStringLiteral("gameResultDetail"));
    m_detail->setTextFormat(Qt::PlainText);
    m_detail->setWordWrap(true);
    AppTheme::setRole(m_detail, AppTheme::Role::MutedText);

    AppTheme::setRole(m_analyze, AppTheme::Role::PrimaryAction);
    AppTheme::setRole(m_rematch, AppTheme::Role::SecondaryAction);
    AppTheme::setRole(m_suggestion, AppTheme::Role::SecondaryAction);
    AppTheme::setRole(m_recordLink, AppTheme::Role::LinkAction);
    connect(m_analyze, &QPushButton::clicked, this, &GameResultPanel::analyzeRequested);
    connect(m_rematch, &QPushButton::clicked, this, &GameResultPanel::rematchRequested);
    connect(m_suggestion, &QPushButton::clicked, this, &GameResultPanel::suggestionRequested);
    connect(m_recordLink, &QPushButton::clicked, this, &GameResultPanel::onRecordLinkClicked);

    m_saved->setObjectName(QStringLiteral("gameResultSaved"));
    m_saved->setTextFormat(Qt::PlainText);
    AppTheme::setRole(m_saved, AppTheme::Role::MutedText);

    auto* heading = new QHBoxLayout;
    heading->addWidget(m_title, 1);
    heading->addWidget(close, 0, Qt::AlignTop);
    auto* again = new QHBoxLayout;
    again->setSpacing(6);
    again->addWidget(m_rematch, 1);
    again->addWidget(m_suggestion, 1);
    auto* record = new QHBoxLayout;
    record->addWidget(m_saved, 1);
    record->addWidget(m_recordLink);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 6, 8, 6);
    root->setSpacing(6);
    root->addLayout(heading);
    root->addWidget(m_detail);
    root->addWidget(m_analyze);
    root->addLayout(again);
    root->addLayout(record);
    hide();
}

QPushButton* GameResultPanel::makeButton(const QString& text, const char* objectName)
{
    auto* button = new QPushButton(text, this);
    button->setObjectName(QLatin1String(objectName));
    button->setAutoDefault(false);
    return button;
}

void GameResultPanel::showResult(const GameResultContent& content)
{
    switch (content.tone) {
    case GameResultContent::Tone::Win:
        AppTheme::setRole(m_title, AppTheme::Role::SuccessBoldText);
        break;
    case GameResultContent::Tone::Loss:
    case GameResultContent::Tone::Neutral:
        AppTheme::setRole(m_title, AppTheme::Role::BoldText);
        break;
    }
    m_title->setText(content.title);
    m_detail->setText(content.detail);
    m_rematch->setVisible(content.canRematch);
    m_suggestion->setText(content.suggestion);
    m_suggestion->setVisible(content.canRematch && !content.suggestion.isEmpty());
    show();
}

void GameResultPanel::setSavedPath(const QString& path)
{
    m_isSaved = !path.isEmpty();
    m_saved->setText(m_isSaved ? tr("棋譜を保存しました") : tr("棋譜はまだ保存していません"));
    m_saved->setToolTip(m_isSaved ? plainToolTip(path) : QString());
    m_recordLink->setText(m_isSaved ? tr("棋譜ライブラリを開く") : tr("保存…"));
}

void GameResultPanel::setAnalyzeEnabled(bool enabled)
{
    m_analyze->setEnabled(enabled);
}

void GameResultPanel::setStartEnabled(bool enabled)
{
    m_rematch->setEnabled(enabled);
    m_suggestion->setEnabled(enabled);
}

void GameResultPanel::onRecordLinkClicked()
{
    if (m_isSaved) emit libraryRequested();
    else emit saveRequested();
}
