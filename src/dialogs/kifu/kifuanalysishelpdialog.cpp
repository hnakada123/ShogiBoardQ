/// @file kifuanalysishelpdialog.cpp
/// @brief 棋譜解析の「判定の基準と用語」の実装

#include "kifuanalysishelpdialog.h"
#include "themecolors.h"

#include <QDialogButtonBox>
#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QLocale>
#include <QPainter>
#include <QScrollArea>
#include <QVBoxLayout>

#include "analysissettings.h"
#include "apptheme.h"
#include "dialogfontscale.h"
#include "dialogutils.h"
#include "kifuanalysislistmodel.h"
#include "kifuanalysisstyle.h"

namespace {
QString number(int value)
{
    static const QLocale grouping(QLocale::English, QLocale::UnitedStates);
    return grouping.toString(value);
}

/// 形勢のものさし（後手の勝勢から先手の勝勢までの9段と、境目の評価値）
class BalanceScale : public QWidget
{
public:
    explicit BalanceScale(QWidget* parent)
        : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName(KifuAnalysisHelpDialog::tr("形勢のものさし"));
    }

    QSize sizeHint() const override
    {
        const QFontMetrics fm(font());
        const int width = qMax(fm.horizontalAdvance(QStringLiteral("やや有利")) * kSegments, minimumSizeHint().width());
        return QSize(width, 14 + 6 + fm.height() * 3 + 6);
    }

    /// 段の名前を省略せず、境目の評価値どうしと左右の見出しどうしが重ならない幅（文字の大きさで決まる）
    QSize minimumSizeHint() const override
    {
        const QFontMetrics fm(font());
        const int gap = fm.horizontalAdvance(QLatin1Char(' '));
        int step = 0;
        for (int level = 0; level <= kSegments / 2; ++level)
            step = qMax(step, fm.horizontalAdvance(KifuAnalysisListModel::advantageName(level)) + gap);
        // 境目の評価値は境目を中心に書くので、隣どうしの幅の半分ずつが段の幅に収まればよい
        for (int i = 1; i + 1 < kSegments; ++i) {
            const int pair = fm.horizontalAdvance(tickText(i)) + fm.horizontalAdvance(tickText(i + 1));
            step = qMax(step, (pair + 1) / 2 + gap);
        }
        const QFontMetrics boldMetrics(boldFont());
        const int side = qMax(boldMetrics.horizontalAdvance(whiteSideText()),
                              boldMetrics.horizontalAdvance(blackSideText())) + gap;
        return QSize(qMax(step * kSegments, 2 * side), 14 + 6 + fm.height() * 3 + 6);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        static const QColor colors[] = {
            AppTheme::shade(QColor(0x8A, 0x45, 0x10)), AppTheme::shade(QColor(0xC2, 0x67, 0x19)), AppTheme::shade(QColor(0xE0, 0x9A, 0x5C)), AppTheme::shade(QColor(0xF2, 0xCB, 0xA6)),
            AppTheme::shade(QColor(0xDD, 0xE1, 0xE6)), AppTheme::shade(QColor(0xBF, 0xD3, 0xFB)), AppTheme::shade(QColor(0x7F, 0xA6, 0xF5)), AppTheme::shade(QColor(0x25, 0x63, 0xEB)),
            AppTheme::shade(QColor(0x1A, 0x43, 0xA8)),
        };
        QPainter painter(this);
        const QFontMetrics fm(font());
        const int lineHeight = fm.height();
        const qreal step = static_cast<qreal>(width()) / kSegments;

        // 左右の見出し
        painter.setFont(boldFont());
        painter.setPen(KifuAnalysisStyle::sideColor(Turn::White));
        painter.drawText(QRect(0, 0, width() / 2, lineHeight), Qt::AlignLeft | Qt::AlignVCenter, whiteSideText());
        painter.setPen(KifuAnalysisStyle::sideColor(Turn::Black));
        painter.drawText(QRect(width() / 2, 0, width() / 2, lineHeight), Qt::AlignRight | Qt::AlignVCenter,
                         blackSideText());

        // 段
        const int barTop = lineHeight + 4;
        painter.setPen(Qt::NoPen);
        for (int i = 0; i < kSegments; ++i) {
            painter.setBrush(colors[i]);
            painter.drawRect(QRectF(i * step + (i > 0 ? 1 : 0), barTop, step - (i > 0 ? 1 : 0), 14));
        }

        // 段の名前（中央が互角、外へ向かって有利な側の段階が上がる）
        painter.setFont(font());
        painter.setPen(AppTheme::shade(QColor(0x37, 0x41, 0x51)));
        const int labelTop = barTop + 14 + 3;
        for (int i = 0; i < kSegments; ++i) {
            const int level = std::abs(i - kSegments / 2);
            const QRectF cell(i * step, labelTop, step, lineHeight);
            painter.drawText(cell, Qt::AlignCenter, fm.elidedText(KifuAnalysisListModel::advantageName(level),
                                                                  Qt::ElideRight, qRound(step)));
        }

        // 境目の評価値（段の境目の下）
        painter.setPen(KifuAnalysisStyle::mutedText());
        const int tickTop = labelTop + lineHeight + 2;
        for (int i = 1; i < kSegments; ++i) {
            const QString text = tickText(i);
            const int textWidth = fm.horizontalAdvance(text);
            const qreal x = qBound<qreal>(0, i * step - textWidth / 2.0, width() - textWidth);
            painter.drawText(QPointF(x, tickTop + fm.ascent()), text);
        }
    }

private:
    static constexpr int kSegments = 9;

    /// 左から i 番目の境目の評価値（後手側は負、先手側は正）
    static QString tickText(int i)
    {
        const int level = i <= kSegments / 2 ? kSegments / 2 - i : i - kSegments / 2 - 1;
        const int limit = KifuAnalysisListModel::kAdvantageLimits[level];
        return (i <= kSegments / 2 ? QStringLiteral("-") : QStringLiteral("+")) + number(limit);
    }
    static QString whiteSideText() { return KifuAnalysisHelpDialog::tr("◀ 後手が有利"); }
    static QString blackSideText() { return KifuAnalysisHelpDialog::tr("先手が有利 ▶"); }
    QFont boldFont() const
    {
        QFont bold = font();
        bold.setBold(true);
        return bold;
    }
};

QLabel* paragraph(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    label->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return label;
}

QLabel* heading(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    QFont font = label->font();
    font.setBold(true);
    if (font.pointSizeF() > 0) font.setPointSizeF(font.pointSizeF() * 1.1);
    label->setFont(font);
    return label;
}

QLabel* note(const QString& text, QWidget* parent)
{
    QLabel* label = paragraph(text, parent);
    QPalette palette = label->palette();
    palette.setColor(QPalette::WindowText, KifuAnalysisStyle::mutedText());
    label->setPalette(palette);
    return label;
}

/// 見出しの列と説明の列の表（形勢の段階・判定・まとめの数値）
QGridLayout* table()
{
    auto* grid = new QGridLayout;
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(1, 1);
    return grid;
}

void addRow(QGridLayout* grid, QWidget* key, const QString& text, QWidget* parent)
{
    const int row = grid->rowCount();
    grid->addWidget(key, row, 0, Qt::AlignLeft | Qt::AlignTop);
    grid->addWidget(paragraph(text, parent), row, 1);
}

QLabel* boldKey(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    QFont font = label->font();
    font.setBold(true);
    label->setFont(font);
    return label;
}

KifuAnalysisBadge* badge(KifuAnalysisRow::Verdict verdict, QWidget* parent)
{
    auto* widget = new KifuAnalysisBadge(parent);
    widget->setVerdict(verdict);
    return widget;
}

void addAdvantageLevelsSection(QVBoxLayout* layout, QWidget* page)
{
    layout->addSpacing(6);
    layout->addWidget(heading(KifuAnalysisHelpDialog::tr("形勢"), page));
    layout->addWidget(paragraph(KifuAnalysisHelpDialog::tr("評価値の大きさで5段階に分けます。棒は中央から有利な側へ伸びます。"), page));
    layout->addWidget(new BalanceScale(page));
    QGridLayout* levels = table();
    const auto& limits = KifuAnalysisListModel::kAdvantageLimits;
    addRow(levels, boldKey(KifuAnalysisListModel::advantageName(0), page),
           KifuAnalysisHelpDialog::tr("-%1 〜 +%1 点").arg(number(limits[0])), page);
    for (int level = 1; level < KifuAnalysisListModel::kAdvantageLevels - 1; ++level) {
        addRow(levels, boldKey(KifuAnalysisListModel::advantageName(level), page),
               KifuAnalysisHelpDialog::tr("%1 〜 %2 点").arg(number(limits[level - 1] + 1), number(limits[level])), page);
    }
    addRow(levels, boldKey(KifuAnalysisListModel::advantageName(KifuAnalysisListModel::kAdvantageLevels - 1), page),
           KifuAnalysisHelpDialog::tr("%1 点以上").arg(number(limits[KifuAnalysisListModel::kAdvantageLevels - 2] + 1)), page);
    addRow(levels, boldKey(KifuAnalysisHelpDialog::tr("勝ち"), page),
           KifuAnalysisHelpDialog::tr("詰みまでの手順が見えている（先手勝ち・後手勝ち）"), page);
    layout->addLayout(levels);
}

void addLossAndVerdictsSection(QVBoxLayout* layout, QWidget* page)
{
    layout->addSpacing(6);
    layout->addWidget(heading(KifuAnalysisHelpDialog::tr("損失"), page));
    layout->addWidget(paragraph(KifuAnalysisHelpDialog::tr("その手を指した側の勝率が、指す前より何％下がったかです。大きいほど悪い手です。"
                                                           "勝率が上がった手と、エンジンの最善手と同じ手は 0 とします。"
                                                           "勝率は評価値から求めます（0 点が 50%、600 点が約 73%）。"), page));
    auto* example = new QFrame(page);
    example->setObjectName(QStringLiteral("kifuAnalysisHelpExample"));
    AppTheme::setRole(example, AppTheme::Role::SubtleBox);
    auto* exampleLayout = new QVBoxLayout(example);
    exampleLayout->setContentsMargins(12, 8, 12, 8);
    exampleLayout->setSpacing(2);
    exampleLayout->addWidget(boldKey(KifuAnalysisHelpDialog::tr("例：後手の手"), example));
    exampleLayout->addWidget(paragraph(KifuAnalysisHelpDialog::tr("指す前 +64（先手の勝率 52.7%）→ 指した後 +422（66.9%）"), example));
    exampleLayout->addWidget(paragraph(KifuAnalysisHelpDialog::tr("後手の勝率が 14.2% 下がったので、疑問手です。"), example));
    layout->addWidget(example);

    layout->addSpacing(6);
    layout->addWidget(heading(KifuAnalysisHelpDialog::tr("判定"), page));
    QGridLayout* verdicts = table();
    for (const KifuAnalysisRow::Verdict verdict : {KifuAnalysisRow::Verdict::Inaccuracy, KifuAnalysisRow::Verdict::Mistake,
                                                   KifuAnalysisRow::Verdict::Blunder, KifuAnalysisRow::Verdict::Best,
                                                   KifuAnalysisRow::Verdict::Book}) {
        QString text = KifuAnalysisListModel::verdictCriterion(verdict);
        switch (verdict) {
        case KifuAnalysisRow::Verdict::Inaccuracy: text = KifuAnalysisHelpDialog::tr("%1。少し損をした手").arg(text); break;
        case KifuAnalysisRow::Verdict::Mistake: text = KifuAnalysisHelpDialog::tr("%1。はっきり損をした手").arg(text); break;
        case KifuAnalysisRow::Verdict::Blunder: text = KifuAnalysisHelpDialog::tr("%1。形勢を大きく損ねた手").arg(text); break;
        case KifuAnalysisRow::Verdict::Best: text = KifuAnalysisHelpDialog::tr("%1。判定はしません").arg(text); break;
        default: break;
        }
        addRow(verdicts, badge(verdict, page), text, page);
    }
    layout->addLayout(verdicts);
    layout->addWidget(note(KifuAnalysisHelpDialog::tr("損失が %1% 未満の手には判定を付けません。勝敗の決まった局面では、評価値が大きく動いても勝率はほとんど変わりません。").arg(KifuAnalysisRow::kInaccuracyLoss), page));
}
} // namespace

KifuAnalysisHelpDialog::KifuAnalysisHelpDialog(QWidget* parent)
    : AppDialog(parent)
{
    setObjectName(QStringLiteral("KifuAnalysisHelpDialog"));
    setWindowTitle(tr("判定の基準と用語"));

    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(6, 8, 6, 12);
    layout->setSpacing(8);
    layout->addWidget(note(tr("数値は、使ったエンジンと1局面あたりの解析時間で変わります。"), page));

    // 評価値
    layout->addSpacing(6);
    layout->addWidget(heading(tr("評価値"), page));
    layout->addWidget(paragraph(tr("先手から見た点数です。＋なら先手、−なら後手が有利です。"
                                   "目安として、歩1枚の得がおよそ 100 点です（エンジンによって違います）。"), page));

    addAdvantageLevelsSection(layout, page);
    addLossAndVerdictsSection(layout, page);

    // まとめの数値
    layout->addSpacing(6);
    layout->addWidget(heading(tr("まとめの数値"), page));
    QGridLayout* summary = table();
    addRow(summary, boldKey(tr("一致率"), page),
           tr("エンジンの最善手と同じ手を指した割合。定跡の手と、比べられない手は数えません。"), page);
    addRow(summary, boldKey(tr("平均損失"), page),
           tr("1手あたりの損失の平均。小さいほどエンジンに近い指し回しです。"), page);
    layout->addLayout(summary);
    layout->addStretch(1);

    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("kifuAnalysisHelpScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(page);
    // 横にはスクロールしないので、縮めても表と凡例の右端が切れないよう、ダイアログの最小の幅に中身の最小の幅を数えさせる
    DialogUtils::fitScrollAreaWidth(scroll);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    // 決定ボタンは最後に置く（文字の大きさの A-/A+ を DialogFontScale が同じ列に足す）
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 6, 10, 10);
    root->addWidget(scroll, 1);
    root->addWidget(buttons);

    setupFontScale(AnalysisSettings::kifuAnalysisHelpDialogFontSize, {AnalysisSettings::kifuAnalysisHelpDialogSize});
}
