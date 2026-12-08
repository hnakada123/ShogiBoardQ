/// @file jishogiscoredialog.cpp
/// @brief 持将棋点数・入玉宣言条件の比較表示

#include "jishogiscoredialog.h"
#include "dialogutils.h"
#include "enginemovevalidator.h"
#include "shogiposition.h"
#include "dialogfontscale.h"
#include "fontsizehelper.h"

#include "apptheme.h"
#include "gamesettings.h"

#include <QApplication>
#include <QClipboard>
#include <QFontMetrics>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace {
constexpr int kMinFontSize = 8;
constexpr int kMaxFontSize = 24;
}

JishogiScoreDialog::JishogiScoreDialog(const JishogiCalculator::JishogiResult& result,
                                     bool senteInCheck, bool goteInCheck, QWidget* parent)
    : AppDialog(parent)
{
    setObjectName(QStringLiteral("jishogiScoreDialog"));
    setWindowTitle(tr("持将棋の点数"));
    // 幅の下限は配置に決めさせる（中身の幅が広い言語・大きな文字では、表と説明の右端が切れないように広げる）。
    // 下限の幅は、中身の幅が狭くても保つ
    setMinimumHeight(GameSettings::kJishogiScoreDialogMinimumSize.height());
    resize(GameSettings::jishogiScoreDialogSize.defaultValue());

    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(16, 16, 16, 16);
    mainLayout->setSpacing(12);
    mainLayout->addStrut(GameSettings::kJishogiScoreDialogMinimumSize.width() - 32);

    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("scoreScrollArea"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    m_content = new QWidget(scroll);
    auto* contentLayout = new QVBoxLayout(m_content);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(12);

    const QString introduction = tr("表示中の局面で、各側が入玉宣言した場合の判定です。");
    auto* description = new QLabel(introduction, m_content);
    description->setWordWrap(true);
    contentLayout->addWidget(description);
    m_report << windowTitle() << introduction;

    auto* grid = new QGridLayout;
    grid->setSpacing(0);
    grid->setColumnStretch(0, 4);
    grid->setColumnStretch(1, 3);
    grid->setColumnStretch(2, 3);
    addRow(grid, tr("点数・宣言条件"), tr("先手"), tr("後手"), QStringLiteral("header"), true);
    addRow(grid, tr("宣言点数\n敵陣の駒 ＋ 持ち駒"),
           tr("%1点").arg(result.sente.declarationPoints),
           tr("%1点").arg(result.gote.declarationPoints), QStringLiteral("declarationPoints"), true);
    addRow(grid, tr("総点数\n盤上の全駒 ＋ 持ち駒"),
           tr("%1点").arg(result.sente.totalPoints),
           tr("%1点").arg(result.gote.totalPoints), QStringLiteral("totalPoints"));
    addRow(grid, tr("玉が敵陣にいる"), conditionText(result.sente.kingInEnemyTerritory),
           conditionText(result.gote.kingInEnemyTerritory), QStringLiteral("kingInCamp"));
    using Calculator = JishogiCalculator;
    const int requiredPieces = Calculator::kRequiredPiecesInCamp;
    addRow(grid, tr("敵陣に玉以外の駒が%1枚以上").arg(requiredPieces),
           tr("%1\n%2 / %3枚").arg(conditionText(Calculator::hasEnoughPiecesInCamp(result.sente)))
               .arg(result.sente.piecesInEnemyTerritory).arg(requiredPieces),
           tr("%1\n%2 / %3枚").arg(conditionText(Calculator::hasEnoughPiecesInCamp(result.gote)))
               .arg(result.gote.piecesInEnemyTerritory).arg(requiredPieces), QStringLiteral("piecesInCamp"));
    addRow(grid, tr("王手がかかっていない"), conditionText(!senteInCheck),
           conditionText(!goteInCheck), QStringLiteral("notInCheck"));
    using Rule = Calculator::Rule;
    addRow(grid, tr("24点法"), ruleText(result.sente, senteInCheck, true, Rule::Points24),
           ruleText(result.gote, goteInCheck, false, Rule::Points24), QStringLiteral("rule24"), true);
    addRow(grid, tr("27点法"), ruleText(result.sente, senteInCheck, true, Rule::Points27),
           ruleText(result.gote, goteInCheck, false, Rule::Points27), QStringLiteral("rule27"), true);
    contentLayout->addLayout(grid);

    // 点数と駒の数は core の規則（JishogiCalculator）から入れる
    const int win24 = Calculator::winningPoints(Rule::Points24, true);
    const QString notes = tr("点数：飛・角（龍・馬）は%1点、その他は%2点。玉は数えません。\n"
                             "敵陣：先手は一〜三段、後手は七〜九段。\n"
                             "24点法：%3〜%4点で引き分け、%5点以上で勝ち。\n"
                             "27点法：先手%6点以上、後手%7点以上で勝ち。\n"
                             "どちらも上の3つの宣言条件を満たす必要があります。実際の宣言は自分の手番で行います。")
                              .arg(Calculator::kMajorPiecePoints)
                              .arg(Calculator::kMinorPiecePoints)
                              .arg(Calculator::requiredPoints(Rule::Points24, true))
                              .arg(win24 - 1)
                              .arg(win24)
                              .arg(Calculator::winningPoints(Rule::Points27, true))
                              .arg(Calculator::winningPoints(Rule::Points27, false));
    auto* explanation = new QLabel(notes, m_content);
    explanation->setWordWrap(true);
    explanation->setTextInteractionFlags(Qt::TextSelectableByMouse);
    contentLayout->addWidget(explanation);
    contentLayout->addStretch();
    m_report << QString() << notes;
    scroll->setWidget(m_content);
    DialogUtils::fitScrollAreaWidth(scroll);
    mainLayout->addWidget(scroll, 1);
    mainLayout->addLayout(createButtons());

    // 文字の大きさ（点数の見出しは太字、宣言点数は 4pt 大きいまま拡大・縮小する）
    DialogFontScale::Options fontOptions;
    fontOptions.minSize = kMinFontSize;
    fontOptions.maxSize = kMaxFontSize;
    fontOptions.decrease = m_fontDecrease;
    fontOptions.increase = m_fontIncrease;
    fontOptions.sizeLabel = m_fontSizeLabel;
    // 大きさ（以前の版の小さい保存は設定の側が捨てる）
    fontOptions.size = GameSettings::jishogiScoreDialogSize;
    const DialogFontScale* scale = setupFontScale(GameSettings::jishogiScoreFontSize, fontOptions);
    connect(scale->fontSize(), &FontSizeHelper::fontSizeChanged, this, &JishogiScoreDialog::fitValueCells);
    fitValueCells();
}

JishogiScoreDialog::~JishogiScoreDialog() = default;

QHBoxLayout* JishogiScoreDialog::createButtons()
{
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(8);
    m_fontDecrease = new QPushButton(this);
    m_fontDecrease->setObjectName(QStringLiteral("fontDecrease"));
    m_fontIncrease = new QPushButton(this);
    m_fontIncrease->setObjectName(QStringLiteral("fontIncrease"));
    buttons->addWidget(m_fontDecrease);
    buttons->addWidget(m_fontIncrease);
    m_fontSizeLabel = new QLabel(this);
    buttons->addWidget(m_fontSizeLabel);
    buttons->addStretch();
    auto* copy = new QPushButton(tr("結果をコピー"), this);
    copy->setObjectName(QStringLiteral("copyReport"));
    AppTheme::setRole(copy, AppTheme::Role::SecondaryAction);
    copy->setAutoDefault(false);
    buttons->addWidget(copy);
    auto* close = new QPushButton(tr("閉じる"), this);
    close->setObjectName(QStringLiteral("closeButton"));
    AppTheme::setRole(close, AppTheme::Role::PrimaryAction);
    close->setDefault(true);
    buttons->addWidget(close);
    connect(copy, &QPushButton::clicked, this, &JishogiScoreDialog::copyReport);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    return buttons;
}

void JishogiScoreDialog::addRow(QGridLayout* grid, const QString& title, const QString& sente,
                               const QString& gote, const QString& name, bool emphasis)
{
    const int row = grid->rowCount();
    const QStringList texts{title, sente, gote};
    const QStringList prefixes{QStringLiteral("label_"), QStringLiteral("sente_"), QStringLiteral("gote_")};
    for (int column = 0; column < 3; ++column) {
        auto* label = new QLabel(texts.at(column), m_content);
        label->setObjectName(prefixes.at(column) + name);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setMargin(10);
        label->setAlignment(column == 0 ? Qt::AlignVCenter | Qt::AlignLeft : Qt::AlignCenter);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setAccessibleName(title + QStringLiteral(": ") + texts.at(column));
        label->setProperty("emphasis", emphasis);
        label->setProperty("valueCell", column > 0);
        label->setProperty("score", name == QLatin1String("declarationPoints") && column > 0);
        QFont labelFont = label->font();
        labelFont.setBold(emphasis);
        if (label->property("score").toBool()) labelFont.setPointSize(labelFont.pointSize() + 4);
        label->setFont(labelFont);
        label->setStyleSheet(QStringLiteral("QLabel { background: palette(%1); border-bottom: 1px solid palette(mid); }")
                            .arg(emphasis ? QStringLiteral("alternate-base") : QStringLiteral("base")));
        grid->addWidget(label, row, column);
    }
    m_report << QStringLiteral("%1\t%2\t%3")
                    .arg(QString(title).replace(QLatin1Char('\n'), QLatin1Char(' ')),
                         QString(sente).replace(QLatin1Char('\n'), QLatin1Char(' ')),
                         QString(gote).replace(QLatin1Char('\n'), QLatin1Char(' ')));
}

QString JishogiScoreDialog::conditionText(bool met)
{
    return met ? tr("○ 達成") : tr("× 未達");
}

QString JishogiScoreDialog::ruleText(const JishogiCalculator::PlayerScore& score,
                                    bool inCheck, bool isSente, JishogiCalculator::Rule rule)
{
    using Verdict = JishogiCalculator::Verdict;
    const int requiredPoints = JishogiCalculator::requiredPoints(rule, isSente);
    QString text;
    switch (JishogiCalculator::judge(score, rule, isSente, inCheck)) {
    case Verdict::NotDeclarable: text = tr("条件未達"); break;
    case Verdict::ShortOfPoints: text = tr("点数不足"); break;
    case Verdict::Draw: text = tr("宣言時：%1").arg(tr("引き分け")); break;
    case Verdict::Win: text = tr("宣言時：%1").arg(tr("勝ち")); break;
    }
    if (score.declarationPoints < requiredPoints) {
        text += QLatin1Char('\n') + tr("あと%1点").arg(requiredPoints - score.declarationPoints);
    }
    return text;
}

void JishogiScoreDialog::fitValueCells()
{
    // 拡大時も判定語・点数を途中で折り返さない（ダイアログは中身の幅まで広がり、画面に収まらなければ横にスクロールする）
    const auto labels = m_content->findChildren<QLabel*>();
    for (auto* label : labels) {
        if (!label->property("valueCell").toBool() && label->objectName() != QLatin1String("label_header")) continue;
        const QFontMetrics metrics(label->font());
        int textWidth = 0;
        const auto lines = label->text().split(QLatin1Char('\n'));
        for (const auto& line : lines) textWidth = qMax(textWidth, metrics.horizontalAdvance(line));
        label->setMinimumWidth(textWidth + 2 * label->margin() + 2);
    }
}

void JishogiScoreDialog::copyReport()
{
    QApplication::clipboard()->setText(m_report.join(QLatin1Char('\n')));
}

void JishogiScoreDialog::showFor(const Position& position, QWidget* parent)
{
    const auto result = JishogiCalculator::calculate(position);
    const EngineMoveValidator::Context ctx = EngineMoveValidator::load(position);
    const bool senteInCheck = EngineMoveValidator::checkCount(ctx, Turn::Black) > 0;
    const bool goteInCheck = EngineMoveValidator::checkCount(ctx, Turn::White) > 0;
    JishogiScoreDialog dialog(result, senteInCheck, goteInCheck, parent);
    dialog.exec();
}
