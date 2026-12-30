/// @file josekipositionbar.cpp
/// @brief 定跡ウィンドウの局面の行の実装

#include "josekipositionbar.h"
#include "themecolors.h"

#include "apptheme.h"
#include "elidelabel.h"
#include "gameinfokeys.h"
#include "handicaps.h"
#include "kifupresentation.h"
#include "plaintooltip.h"
#include "shogiposition.h"

#include <QApplication>
#include <QClipboard>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

namespace {

struct PositionInfo {
    bool blackToMove = true;
    int ply = 1;
    const Handicaps::Handicap *handicap = nullptr;
};

PositionInfo describePosition(const QString &sfen)
{
    PositionInfo info;
    const std::optional<Position> position = Position::fromSfen(sfen);
    if (!position) return info;
    info.blackToMove = position->sideToMove() == Turn::Black;
    info.ply = position->moveNumber();
    if (info.ply == 1) info.handicap = Handicaps::of(*position);
    return info;
}

} // namespace

JosekiPositionBar::JosekiPositionBar(QWidget *parent)
    : QWidget(parent)
    , m_positionSummaryLabel(new QLabel(tr("(未設定)"), this))
    , m_sfenLabel(new ElideLabel(this))
    , m_copySfenButton(new QPushButton(tr("コピー"), this))
    , m_registeredPliesLabel(new QLabel(this))
    , m_deviationButton(new QPushButton(this))
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(2, 0, 2, 0);
    layout->setSpacing(6);
    layout->addWidget(new QLabel(tr("局面:"), this));
    AppTheme::setRole(m_positionSummaryLabel, AppTheme::Role::AccentBoldText);
    layout->addWidget(m_positionSummaryLabel);
    // SFEN は局面の行の中に置き、表の位置を動かさない。行が足りなければ SFEN から省略する
    m_sfenLabel->setObjectName(QStringLiteral("josekiSfen"));
    AppTheme::setRole(m_sfenLabel, AppTheme::Role::MutedText);
    layout->addWidget(m_sfenLabel, 1);
    m_copySfenButton->setToolTip(tr("局面のSFENをコピー"));
    AppTheme::setRole(m_copySfenButton, AppTheme::Role::PanelToolCompact);
    m_copySfenButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_copySfenButton->setObjectName(QStringLiteral("josekiCopySfen"));
    m_copySfenButton->setEnabled(false);
    layout->addWidget(m_copySfenButton);
    m_registeredPliesLabel->setObjectName(QStringLiteral("josekiRegisteredPlies"));
    m_registeredPliesLabel->setVisible(false);
    layout->addWidget(m_registeredPliesLabel);
    m_deviationButton->setObjectName(QStringLiteral("josekiDeviation"));
    m_deviationButton->setFlat(true);
    m_deviationButton->setCursor(Qt::PointingHandCursor);
    m_deviationButton->setStyleSheet(AppTheme::themed(QStringLiteral("QPushButton { color: #cc6600; text-align: left; border: none; }"
                                                    "QPushButton:disabled { color: #228b22; }")));
    m_deviationButton->setVisible(false);
    layout->addWidget(m_deviationButton);
    layout->addStretch();

    connect(m_copySfenButton, &QPushButton::clicked, this, &JosekiPositionBar::onCopySfenClicked);
    connect(m_deviationButton, &QPushButton::clicked, this, &JosekiPositionBar::onDeviationClicked);
}

void JosekiPositionBar::showPosition(const QString &sfen, const std::optional<JosekiPositionLookup> &lookup)
{
    m_sfen = sfen;
    updateSummary();

    QString bookLine;
    QString registeredPlies;
    if (lookup && !lookup->found) {
        bookLine = tr("定跡: (該当なし)");
    } else if (lookup) {
        bookLine = tr("定跡SFEN: %1").arg(lookup->registeredSfen);
        if (lookup->registeredPlies.size() > 1) {
            QStringList plyTexts;
            for (const int ply : lookup->registeredPlies) plyTexts.append(QString::number(ply));
            registeredPlies = tr("（手数違いの登録: %1）").arg(plyTexts.join(QStringLiteral(", ")));
        }
    }
    const QString positionLine = m_sfen.isEmpty() ? QString() : tr("局面SFEN: %1").arg(m_sfen);
    m_sfenLabel->setToolTip(plainToolTip(QStringList{positionLine, bookLine}));
    m_registeredPliesLabel->setText(registeredPlies);
    m_registeredPliesLabel->setVisible(!registeredPlies.isEmpty());
}

void JosekiPositionBar::updateSummary()
{
    m_sfenLabel->setFullText(m_sfen);
    m_sfenLabel->setMaximumWidth(m_sfenLabel->fontMetrics().horizontalAdvance(m_sfen) + 2);
    m_copySfenButton->setEnabled(!m_sfen.isEmpty());
    if (m_sfen.isEmpty()) {
        m_positionSummaryLabel->setText(tr("(未設定)"));
        return;
    }
    const PositionInfo info = describePosition(m_sfen);
    const QString turn = info.blackToMove ? tr("先手") : tr("後手");
    QString positionDesc;
    if (info.handicap == &Handicaps::kHirate) positionDesc = tr("初期配置");
    else if (info.handicap) positionDesc = KifuPresentation::infoValue(GameInfoKeys::kHandicap, Handicaps::labelOf(*info.handicap));
    else positionDesc = tr("%1手目").arg(info.ply);
    m_positionSummaryLabel->setText(tr("%1 (%2番)").arg(positionDesc, turn));
    m_positionSummaryLabel->setToolTip(plainToolTip(m_sfen));
}

void JosekiPositionBar::setDeviation(int ply, const QString &moveText)
{
    m_deviationPly = ply;
    m_deviationButton->setVisible(ply >= 0);
    m_deviationButton->setEnabled(m_deviationEnabled && ply > 0);
    if (ply > 0) {
        m_deviationButton->setText(tr("%1手目の%2で定跡を外れています").arg(ply).arg(moveText));
        m_deviationButton->setToolTip(tr("押すとその手へ移ります"));
    } else if (ply == 0) {
        m_deviationButton->setText(tr("表示中の手順はすべて定跡にあります"));
        m_deviationButton->setToolTip(QString());
    }
}

void JosekiPositionBar::setDeviationEnabled(bool enabled)
{
    m_deviationEnabled = enabled;
    m_deviationButton->setEnabled(enabled && m_deviationPly > 0);
}

void JosekiPositionBar::applyFonts(const QFont &font, const QFont &small)
{
    m_copySfenButton->setFixedHeight(qMax(24, QFontMetrics(font).height() + 6));
    m_sfenLabel->setFont(small);
}

void JosekiPositionBar::onCopySfenClicked() { QApplication::clipboard()->setText(m_sfen); }

void JosekiPositionBar::onDeviationClicked()
{
    if (m_deviationEnabled && m_deviationPly > 0) emit deviationPlyRequested(m_deviationPly);
}
