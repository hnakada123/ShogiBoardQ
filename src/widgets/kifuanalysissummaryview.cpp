/// @file kifuanalysissummaryview.cpp
/// @brief 棋譜解析の結果のまとめの実装

#include "kifuanalysissummaryview.h"

#include <QAbstractButton>
#include <QEnterEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include "kifuanalysislistmodel.h"
#include "kifuanalysisstyle.h"
#include "movefont.h"
#include "opaquebackground.h"
#include "tablestyles.h"

namespace {
/// 損失の大きかった手の数（先手・後手の行と高さをそろえ、ドックの高さを食わない）
constexpr int kLossItems = 2;
constexpr KifuAnalysisRow::MoveQuality kQualities[] = {
    KifuAnalysisRow::MoveQuality::Blunder,
    KifuAnalysisRow::MoveQuality::Mistake,
    KifuAnalysisRow::MoveQuality::Inaccuracy,
};
constexpr char kSideProperty[] = "kifuAnalysisSide";
constexpr char kQualityProperty[] = "kifuAnalysisQuality";
constexpr char kRowProperty[] = "kifuAnalysisRow";

KifuAnalysisRow::Verdict verdictOf(KifuAnalysisRow::MoveQuality quality)
{
    switch (quality) {
    case KifuAnalysisRow::MoveQuality::Blunder: return KifuAnalysisRow::Verdict::Blunder;
    case KifuAnalysisRow::MoveQuality::Mistake: return KifuAnalysisRow::Verdict::Mistake;
    case KifuAnalysisRow::MoveQuality::Inaccuracy: return KifuAnalysisRow::Verdict::Inaccuracy;
    case KifuAnalysisRow::MoveQuality::None: break;
    }
    return KifuAnalysisRow::Verdict::None;
}

QFont scaledFont(const QFont& base, qreal factor, bool bold)
{
    QFont font = base;
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() * factor);
    font.setBold(bold);
    return font;
}

QString sideName(Turn side)
{
    return side == Turn::Black ? KifuAnalysisSummaryView::tr("▲先手") : KifuAnalysisSummaryView::tr("△後手");
}

/// 一致率の細い棒
class RateMeter : public QWidget
{
public:
    RateMeter(const QColor& color, QWidget* parent)
        : QWidget(parent)
        , m_color(color)
    {
        setFixedSize(56, 6);
    }
    void setFraction(double fraction)
    {
        fraction = qBound(0.0, fraction, 1.0);
        if (qFuzzyCompare(fraction + 1.0, m_fraction + 1.0)) return;
        m_fraction = fraction;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(KifuAnalysisStyle::balanceTrack());
        const QRectF track(rect());
        painter.drawRoundedRect(track, 3, 3);
        if (m_fraction > 0) {
            painter.setBrush(m_color);
            painter.drawRoundedRect(QRectF(0, 0, track.width() * m_fraction, track.height()), 3, 3);
        }
    }

private:
    QColor m_color;
    double m_fraction = 0;
};

/// 損失の大きかった手1つ（手数・指し手・判定の札・損失）。押すとその手へ移る
class LossItemButton : public QAbstractButton
{
public:
    explicit LossItemButton(QWidget* parent)
        : QAbstractButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setItem(const QString& ply, const QString& move, KifuAnalysisRow::Verdict verdict, const QString& loss)
    {
        m_ply = ply;
        m_move = move;
        m_verdict = verdict;
        m_loss = loss;
        setAccessibleName(KifuAnalysisSummaryView::tr("%1 %2（%3 %4）へ移る")
                              .arg(ply, move, KifuAnalysisListModel::verdictName(verdict), loss));
        setToolTip(accessibleName());
        updateGeometry();
        update();
    }

    QSize sizeHint() const override
    {
        const QFontMetrics fm(font());
        const QSize badge = KifuAnalysisStyle::badgeSize(font(), m_verdict, KifuAnalysisListModel::verdictName(m_verdict));
        const int width = plyWidth() + 8 + fm.horizontalAdvance(QStringLiteral("△１二三四(55)")) + 8 + badge.width() + 8
            + lossWidth() + 16;
        return QSize(width, qMax(fm.height(), badge.height()) + 6);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const bool hot = underMouse() || hasFocus() || isDown();
        painter.setPen(QPen(hot ? TableStyles::selectionAccent() : QColor(0xE6, 0xE9, 0xED), 1));
        painter.setBrush(hot ? TableStyles::selectionBackground() : QColor(0xF8, 0xF9, 0xFB));
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);

        const QRect area = rect().adjusted(8, 0, -8, 0);
        const QFontMetrics fm(font());
        painter.setPen(KifuAnalysisStyle::mutedText());
        painter.drawText(QRect(area.left(), area.top(), plyWidth(), area.height()), Qt::AlignRight | Qt::AlignVCenter,
                         m_ply);

        const QString badgeText = KifuAnalysisListModel::verdictName(m_verdict);
        const QSize badge = KifuAnalysisStyle::badgeSize(font(), m_verdict, badgeText);
        const int lossLeft = area.right() - lossWidth() + 1;
        const int badgeLeft = lossLeft - 8 - badge.width();
        const int moveLeft = area.left() + plyWidth() + 8;
        painter.setFont(MoveFont::font(font()));
        painter.setPen(QColor(0x1F, 0x23, 0x28));
        painter.drawText(QRect(moveLeft, area.top(), qMax(0, badgeLeft - 8 - moveLeft), area.height()),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QFontMetrics(painter.font()).elidedText(m_move, Qt::ElideRight, qMax(0, badgeLeft - 8 - moveLeft)));
        KifuAnalysisStyle::paintBadge(&painter, QRect(QPoint(badgeLeft, area.center().y() - badge.height() / 2 + 1), badge),
                                      font(), m_verdict, badgeText);
        QFont bold = font();
        bold.setBold(true);
        painter.setFont(bold);
        painter.setPen(KifuAnalysisStyle::lossTextColor(m_verdict, 1));
        painter.drawText(QRect(lossLeft, area.top(), lossWidth(), area.height()), Qt::AlignRight | Qt::AlignVCenter, m_loss);
    }

    void enterEvent(QEnterEvent* event) override
    {
        update();
        QAbstractButton::enterEvent(event);
    }
    void leaveEvent(QEvent* event) override
    {
        update();
        QAbstractButton::leaveEvent(event);
    }

private:
    int plyWidth() const { return QFontMetrics(font()).horizontalAdvance(KifuAnalysisSummaryView::tr("%1手目").arg(888)); }
    int lossWidth() const
    {
        QFont bold = font();
        bold.setBold(true);
        return qMax(QFontMetrics(bold).horizontalAdvance(QStringLiteral("0000")),
                    QFontMetrics(bold).horizontalAdvance(m_loss));
    }

    QString m_ply;
    QString m_move;
    KifuAnalysisRow::Verdict m_verdict = KifuAnalysisRow::Verdict::None;
    QString m_loss;
};

QString chipStyle(KifuAnalysisRow::MoveQuality quality)
{
    const KifuAnalysisStyle::BadgeColors colors = KifuAnalysisStyle::badgeColors(verdictOf(quality));
    return QStringLiteral(
               "QToolButton { background: %1; color: %2; border: 1px solid %3; border-radius: 11px;"
               "  padding: 2px 10px; font-weight: bold; }"
               "QToolButton:hover { border-color: %4; }"
               "QToolButton:disabled { background: #F6F7F9; color: #8C959F; border-color: #E1E5EA; }")
        .arg(colors.background.name(), colors.text.name(), colors.border.name(),
             TableStyles::selectionAccent().name());
}
} // namespace

KifuAnalysisSummaryView::KifuAnalysisSummaryView(QWidget* parent)
    : QWidget(parent)
{
    // 狭いドックでは一覧を隠し、表は切れるに任せる（主画面の幅を広げさせない）
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

    m_grid = new QWidget(this);
    auto* grid = new QGridLayout(m_grid);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(2);

    // 見出し（何の数字か。「?」で判定の基準と用語を開く）
    const QFont small = scaledFont(font(), 0.9, false);
    const auto heading = [this, &small](const QString& text, QToolButton* help) {
        auto* box = new QWidget(m_grid);
        auto* layout = new QHBoxLayout(box);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(4);
        auto* label = new QLabel(text, box);
        label->setFont(small);
        QPalette palette = label->palette();
        palette.setColor(QPalette::WindowText, KifuAnalysisStyle::mutedText());
        label->setPalette(palette);
        layout->addWidget(label);
        if (help) layout->addWidget(help);
        layout->addStretch(1);
        return box;
    };
    QToolButton* rateHelp = makeHelpButton(tr("一致率の説明"));
    rateHelp->setObjectName(QStringLiteral("analysisMatchRateHelp"));
    QToolButton* lossHelp = makeHelpButton(tr("平均損失の説明"));
    lossHelp->setObjectName(QStringLiteral("analysisAverageLossHelp"));
    QWidget* rateHeading = heading(tr("最善手との一致率"), rateHelp);
    rateHeading->setToolTip(tr("エンジンの最善手と同じ手を指した割合。定跡の手と、比べられない手は数えません。"));
    QWidget* lossHeading = heading(tr("平均損失（1手あたり）"), lossHelp);
    lossHeading->setToolTip(tr("1手あたりの損失の平均。小さいほどエンジンに近い指し回しです。"
                               "損失は、指した側から見て評価値が何点下がったかです。"));
    QWidget* qualityHeading = heading(tr("判定（押すとその手だけを表示）"), nullptr);
    grid->addWidget(rateHeading, 0, 1);
    grid->addWidget(lossHeading, 0, 2);
    grid->addWidget(qualityHeading, 0, 3);

    buildSide(m_black, Turn::Black, 1);
    buildSide(m_white, Turn::White, 2);
    grid->setColumnStretch(4, 1);

    // 損失の大きかった手
    // 見出しは左の表の見出しと同じ行、手は先手・後手の行と同じ高さに並べる
    m_lossBox = new QFrame(this);
    m_lossBox->setObjectName(QStringLiteral("analysisLargestLosses"));
    auto* lossLayout = new QVBoxLayout(m_lossBox);
    lossLayout->setContentsMargins(0, 0, 0, 0);
    lossLayout->setSpacing(2);
    QWidget* lossTitle = heading(tr("損失の大きかった手（押すとその手へ移る）"), nullptr);
    lossTitle->setParent(m_lossBox);
    lossTitle->setMinimumHeight(fontMetrics().height());   // 「?」のある見出しと同じ高さ
    lossLayout->addWidget(lossTitle);
    m_lossItems = new QVBoxLayout;
    m_lossItems->setSpacing(2);
    lossLayout->addLayout(m_lossItems);
    m_noLosses = new QLabel(tr("判定のついた手はありません"), m_lossBox);
    m_noLosses->setFont(small);
    lossLayout->addWidget(m_noLosses);
    for (int i = 0; i < kLossItems; ++i) {
        auto* item = new LossItemButton(m_lossBox);
        item->setObjectName(QStringLiteral("analysisLargestLoss%1").arg(i));
        connect(item, &QAbstractButton::clicked, this, &KifuAnalysisSummaryView::onLossItemClicked);
        m_lossItems->addWidget(item);
        m_lossButtons.append(item);
    }
    lossLayout->addStretch(1);

    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(16);
    layout->addWidget(m_grid, 0, Qt::AlignTop);
    layout->addWidget(m_lossBox, 1);
    refresh(nullptr);
}

QToolButton* KifuAnalysisSummaryView::makeHelpButton(const QString& accessibleName)
{
    auto* button = new QToolButton(this);
    button->setText(QStringLiteral("?"));
    button->setAccessibleName(accessibleName);
    button->setToolTip(tr("判定の基準と用語を開きます"));
    button->setCursor(Qt::PointingHandCursor);
    const int side = fontMetrics().height();
    button->setFixedSize(side, side);
    button->setStyleSheet(QStringLiteral(
        "QToolButton { border: 1px solid #B6BEC8; border-radius: %1px; background: #FFFFFF; color: #57606A;"
        "  font-weight: bold; padding: 0px; }"
        "QToolButton:hover { border-color: %2; color: %2; }").arg(side / 2).arg(TableStyles::selectionAccent().name()));
    connect(button, &QToolButton::clicked, this, &KifuAnalysisSummaryView::helpRequested);
    return button;
}

void KifuAnalysisSummaryView::buildSide(SideRow& row, Turn side, int gridRow)
{
    auto* grid = static_cast<QGridLayout*>(m_grid->layout());
    const QString prefix = side == Turn::Black ? QStringLiteral("analysisBlack") : QStringLiteral("analysisWhite");
    const QFont big = scaledFont(font(), 1.3, true);
    const QFont small = scaledFont(font(), 0.9, false);

    row.name = new QLabel(m_grid);
    row.name->setTextFormat(Qt::RichText);
    row.name->setText(QStringLiteral("<span style=\"color:%1\">●</span> <b>%2</b>")
                          .arg(KifuAnalysisStyle::sideColor(side).name(), sideName(side).toHtmlEscaped()));
    grid->addWidget(row.name, gridRow, 0);

    auto* rateBox = new QWidget(m_grid);
    auto* rateLayout = new QHBoxLayout(rateBox);
    rateLayout->setContentsMargins(0, 0, 0, 0);
    rateLayout->setSpacing(6);
    row.rate = new QLabel(rateBox);
    row.rate->setObjectName(prefix + QStringLiteral("MatchRate"));
    row.rate->setFont(big);
    row.rateDetail = new QLabel(rateBox);
    row.rateDetail->setFont(small);
    QPalette muted = row.rateDetail->palette();
    muted.setColor(QPalette::WindowText, KifuAnalysisStyle::mutedText());
    row.rateDetail->setPalette(muted);
    row.rateMeter = new RateMeter(KifuAnalysisStyle::sideColor(side), rateBox);
    rateLayout->addWidget(row.rate, 0, Qt::AlignBaseline);
    rateLayout->addWidget(row.rateDetail, 0, Qt::AlignBaseline);
    rateLayout->addWidget(row.rateMeter, 0, Qt::AlignVCenter);
    rateLayout->addStretch(1);
    grid->addWidget(rateBox, gridRow, 1);

    row.loss = new QLabel(m_grid);
    row.loss->setObjectName(prefix + QStringLiteral("AverageLoss"));
    row.loss->setTextFormat(Qt::RichText);
    row.loss->setFont(big);
    grid->addWidget(row.loss, gridRow, 2);

    auto* chips = new QWidget(m_grid);
    auto* chipLayout = new QHBoxLayout(chips);
    chipLayout->setContentsMargins(0, 0, 0, 0);
    chipLayout->setSpacing(6);
    for (const KifuAnalysisRow::MoveQuality quality : kQualities) {
        auto* chip = new QToolButton(chips);
        chip->setObjectName(prefix + QStringLiteral("Quality%1").arg(static_cast<int>(quality)));
        chip->setProperty(kSideProperty, static_cast<int>(side));
        chip->setProperty(kQualityProperty, static_cast<int>(quality));
        chip->setCursor(Qt::PointingHandCursor);
        chip->setStyleSheet(chipStyle(quality));
        connect(chip, &QToolButton::clicked, this, &KifuAnalysisSummaryView::onChipClicked);
        chipLayout->addWidget(chip);
        row.chips.append(chip);
    }
    chipLayout->addStretch(1);
    grid->addWidget(chips, gridRow, 3);
    for (QWidget* widget : {static_cast<QWidget*>(row.rate), static_cast<QWidget*>(row.loss),
                            static_cast<QWidget*>(row.rateDetail)})
        OpaqueBackground::keep(widget);
}

void KifuAnalysisSummaryView::refresh(const KifuAnalysisListModel* model)
{
    const KifuAnalysisListModel::Summary summary = model ? model->summary() : KifuAnalysisListModel::Summary{};
    m_empty = summary.isEmpty();
    const auto counts = [](const KifuAnalysisListModel::SideSummary& side) {
        QList<int> result;
        for (const KifuAnalysisRow::MoveQuality quality : kQualities) result.append(side.count(quality));
        return result;
    };
    const auto fill = [this, &counts](const SideRow& row, Turn turn, const KifuAnalysisListModel::SideSummary& side) {
        updateSide(row, turn, side.matchTotal, side.matchRatePercent(), side.matchCount, side.matchTotal, side.hasAcpl(),
                   side.averageCentipawnLoss(), counts(side));
    };
    fill(m_black, Turn::Black, summary.black);
    fill(m_white, Turn::White, summary.white);
    updateLosses(model);
    updateLossesVisibility();
}

void KifuAnalysisSummaryView::updateSide(const SideRow& row, Turn side, int count, double rate, int matchCount,
                                         int matchTotal, bool hasLoss, double loss, const QList<int>& qualityCounts)
{
    if (count > 0) {
        row.rate->setText(QStringLiteral("%1%").arg(rate, 0, 'f', 1));
        row.rateDetail->setText(tr("%1 / %2 手").arg(matchCount).arg(matchTotal));
    } else {
        row.rate->setText(QStringLiteral("-"));
        row.rateDetail->setText(QString());
    }
    static_cast<RateMeter*>(row.rateMeter)->setFraction(count > 0 ? rate / 100.0 : 0.0);
    row.rate->setToolTip(tr("%1：エンジンの最善手と同じ手 %2 / 比べた手 %3").arg(sideName(side)).arg(matchCount).arg(matchTotal));
    if (hasLoss) {
        row.loss->setText(QStringLiteral("%1 <span style=\"font-size:small; font-weight:normal; color:%2\">%3</span>")
                              .arg(qRound(loss))
                              .arg(KifuAnalysisStyle::mutedText().name(), tr("点").toHtmlEscaped()));
    } else {
        row.loss->setText(QStringLiteral("-"));
    }
    for (int i = 0; i < row.chips.size(); ++i) {
        QToolButton* chip = row.chips.at(i);
        const KifuAnalysisRow::MoveQuality quality = kQualities[i];
        const int n = qualityCounts.value(i);
        const QString name = KifuAnalysisListModel::qualityName(quality);
        chip->setText(QStringLiteral("%1 %2").arg(name).arg(n));
        chip->setEnabled(n > 0);
        chip->setToolTip(n > 0 ? tr("%1の%2 %3手を表に表示します").arg(sideName(side), name).arg(n)
                               : tr("%1の%2はありません").arg(sideName(side), name));
        chip->setAccessibleName(chip->toolTip());
    }
}

void KifuAnalysisSummaryView::updateLosses(const KifuAnalysisListModel* model)
{
    const QList<int> rows = model ? model->largestLosses(kLossItems) : QList<int>{};
    for (int i = 0; i < m_lossButtons.size(); ++i) {
        auto* item = static_cast<LossItemButton*>(m_lossButtons.at(i));
        const bool shown = i < rows.size();
        item->setVisible(shown);
        if (!shown) continue;
        const int row = rows.at(i);
        const KifuAnalysisRow* r = model->row(row);
        item->setProperty(kRowProperty, row);
        item->setItem(tr("%1手目").arg(r->ply), model->moveText(row), r->verdict(), KifuAnalysisListModel::lossText(*r));
    }
    m_noLosses->setVisible(rows.isEmpty());
}

void KifuAnalysisSummaryView::updateLossesVisibility()
{
    const int needed = m_grid->sizeHint().width() + layout()->spacing() + m_lossBox->sizeHint().width();
    m_lossBox->setVisible(!m_empty && width() >= needed);
}

void KifuAnalysisSummaryView::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateLossesVisibility();
}

void KifuAnalysisSummaryView::onChipClicked()
{
    const QObject* chip = sender();
    if (!chip) return;
    emit qualityRequested(static_cast<Turn>(chip->property(kSideProperty).toInt()),
                          static_cast<KifuAnalysisRow::MoveQuality>(chip->property(kQualityProperty).toInt()));
}

void KifuAnalysisSummaryView::onLossItemClicked()
{
    const QObject* item = sender();
    if (!item) return;
    emit rowRequested(item->property(kRowProperty).toInt());
}
