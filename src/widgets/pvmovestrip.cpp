/// @file pvmovestrip.cpp
/// @brief 手順の手を並べ、表示中の局面の手を示す帯の実装

#include "pvmovestrip.h"
#include "themecolors.h"

#include "flowlayout.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QColor>
#include <QEvent>
#include <QLabel>
#include <QPainter>
#include <QScrollBar>
#include <QVBoxLayout>

#include <memory>

namespace {

constexpr int kStripMargin = 8;
constexpr int kStripMinimumHeight = 60;
/// 領域（PvMoveStripArea）に入れた帯の余白。枠は領域が描くので、その内側の分だけ空ける
constexpr int kEmbeddedMargin = 4;
constexpr int kLineSpacing = 2;
constexpr int kWordPaddingX = 4;
constexpr int kWordPaddingY = 3;

/// 今の局面の語の塗り。盤の移動先のハイライト（半透明の橙）が木の盤の上で見える色で、文字と盤の手を対応させる
constexpr QRgb kCurrentFill = 0xE8A058;
constexpr QRgb kCurrentText = 0x1A1A1A;
constexpr QRgb kPlayedText = 0x232629;
constexpr QRgb kUpcomingText = 0x666B73;
/// 手順の途中の見出しの文字。今の局面の語の塗りと同じ系統の濃い色で、手の語と見分けられるようにする
constexpr QRgb kHeadingText = 0x9A5B13;

/// 帯の背景と枠のスタイルシート（帯が描くときと、帯を入れた領域が描くときで同じ色）。
/// 部品の名前を変えても効くよう、クラス名で指定する
QString boxStyle(const QString& className, bool border)
{
    return AppTheme::themed(QStringLiteral("%1 { background-color: #f5f5f5; %2 }"))
        .arg(className, border ? AppTheme::themed(QStringLiteral("border: 1px solid #ccc;")) : QString());
}

/// 語1つの高さ（上下の余白を含む。1行の高さ）
int wordHeight(const QFontMetrics& metrics)
{
    return metrics.height() + 2 * kWordPaddingY;
}

/// 局面1つの語。今の局面かは checked で持つ。背景の塗りだけで示し、太さを変えないので語の幅は変わらない
class PvMoveWord final : public QAbstractButton
{
public:
    PvMoveWord(const QString& label, QWidget* parent)
        : QAbstractButton(parent)
    {
        setText(label);
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        // キーボードでは局面送りのボタンが同じ操作をする。長い読み筋で Tab が手の数だけ止まらないようにする
        setFocusPolicy(Qt::NoFocus);
    }

    void setPlayed(bool played)
    {
        if (m_played == played) return;
        m_played = played;
        update();
    }

    QSize sizeHint() const override
    {
        ensurePolished();
        const QFontMetrics metrics = fontMetrics();
        return {metrics.horizontalAdvance(text()) + 2 * kWordPaddingX, wordHeight(metrics)};
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        if (isChecked()) painter.fillRect(rect(), QColor(kCurrentFill));
        // 今の局面の語は、盤の移動先と同じ色の地に濃い文字なので、どちらの配色でも同じ色にする
        painter.setPen(isChecked() ? QColor(kCurrentText)
                                   : AppTheme::shade(QColor(m_played ? kPlayedText : kUpcomingText)));
        painter.drawText(rect(), Qt::AlignCenter | Qt::TextSingleLine, text());
    }

private:
    bool m_played = false;
};

} // namespace

PvMoveStrip::PvMoveStrip(const QStringList& labels, const QString& ending, QWidget* parent)
    : PvMoveStrip(Frame::Box, parent)
{
    setLine(labels, ending);
}

PvMoveStrip::PvMoveStrip(Frame frame, QWidget* parent)
    : QWidget(parent)
    , m_buttons(new QButtonGroup(this))
{
    const bool box = frame == Frame::Box;
    setObjectName(QStringLiteral("pvMoveStrip"));
    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(boxStyle(QStringLiteral("PvMoveStrip"), box));
    if (box) setMinimumHeight(kStripMinimumHeight);

    const int margin = box ? kStripMargin : kEmbeddedMargin;
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(margin, margin, margin, margin);
    layout->setSpacing(0);
    m_flow = new FlowLayout(0, 0, kLineSpacing);
    // 枠のある帯は、1行のときに帯の上下の中央に置く
    if (box) layout->addStretch();
    layout->addLayout(m_flow);
    layout->addStretch();

    connect(m_buttons, &QButtonGroup::idClicked, this, &PvMoveStrip::positionRequested);
}

void PvMoveStrip::setLine(const QStringList& labels, const QString& ending)
{
    setLine(labels, ending, Heading{});
}

void PvMoveStrip::setLine(const QStringList& labels, const QString& ending, const Heading& heading)
{
    clearWords();
    for (int index = 0; index < labels.size(); ++index) {
        if (index == heading.index && !heading.text.isEmpty())
            addNote(QStringLiteral("pvMoveHeading"), heading.text, kHeadingText);
        auto* word = new PvMoveWord(labels.at(index), this);
        word->setObjectName(QStringLiteral("pvMove%1").arg(index));
        m_buttons->addButton(word, index);
        m_flow->addWidget(word);
    }
    // 手のない語は1語ずつ置く（局面と合わない読み筋では語が続くので、まとめると折り返せない）
    const QStringList endingWords = ending.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (const QString& text : endingWords) addNote(QStringLiteral("pvMoveEnding"), text, kUpcomingText);
    setCurrent(0);
}

void PvMoveStrip::addNote(const QString& name, const QString& text, QRgb color)
{
    auto* note = new QLabel(this);
    note->setObjectName(name);
    note->setTextFormat(Qt::PlainText);   // エンジンの出力を HTML として読まない
    note->setText(text);
    note->setContentsMargins(kWordPaddingX, kWordPaddingY, kWordPaddingX, kWordPaddingY);
    note->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(AppTheme::shade(QColor(color)).name()));
    m_flow->addWidget(note);
}

void PvMoveStrip::clearWords()
{
    // 語が押された処理の中から入れ替えられてもよいよう、前の語は帯から外して後で消す
    // （名前も消すので、消えるまでの間も名前では見つからない）
    while (const auto item = std::unique_ptr<QLayoutItem>(m_flow->takeAt(0))) {
        QWidget* word = item->widget();
        if (auto* button = qobject_cast<QAbstractButton*>(word)) m_buttons->removeButton(button);
        word->hide();
        word->setObjectName(QString());
        word->deleteLater();
    }
    m_flow->invalidate();
}

int PvMoveStrip::positionCount() const
{
    return static_cast<int>(m_buttons->buttons().size());
}

QRect PvMoveStrip::currentWordRect() const
{
    const QAbstractButton* current = m_buttons->checkedButton();
    return current ? current->geometry() : QRect();
}

int PvMoveStrip::heightForRows(int rows) const
{
    ensurePolished();
    const QMargins margins = layout()->contentsMargins();
    return margins.top() + margins.bottom() + rows * wordHeight(fontMetrics()) + (rows - 1) * kLineSpacing;
}

QSize PvMoveStrip::sizeHint() const
{
    // FlowLayout の推奨の幅は一番長い語の幅で、そこから高さを求めると語が縦に1列に並ぶ高さになる。
    // 帯の幅は外（ウィンドウ）で決まり、高さはその幅の heightForWidth で決まるので、推奨は最小の大きさでよい
    return minimumSizeHint().expandedTo(minimumSize());
}

void PvMoveStrip::setCurrent(int index)
{
    QAbstractButton* current = m_buttons->button(index);
    if (!current) return;
    const bool changed = m_buttons->checkedButton() != current;
    current->setChecked(true);
    const auto words = m_buttons->buttons();
    for (QAbstractButton* word : words) static_cast<PvMoveWord*>(word)->setPlayed(m_buttons->id(word) < index);
    if (changed) emit currentChanged();
}

// ============================================================
// スクロールする領域に入れた帯
// ============================================================

PvMoveStripArea::PvMoveStripArea(QWidget* parent)
    : QScrollArea(parent)
    , m_strip(new PvMoveStrip(PvMoveStrip::Frame::None, this))
{
    setObjectName(QStringLiteral("pvMoveStripArea"));
    setStyleSheet(boxStyle(QStringLiteral("PvMoveStripArea"), true));
    // 帯は領域の幅で折り返し、行が収まらないときだけ縦にスクロールする
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setWidget(m_strip);
    connect(m_strip, &PvMoveStrip::currentChanged, this, &PvMoveStripArea::revealCurrentWord);
}

int PvMoveStripArea::heightForRows(int rows) const
{
    ensurePolished();
    return 2 * frameWidth() + m_strip->heightForRows(rows);
}

bool PvMoveStripArea::eventFilter(QObject* watched, QEvent* event)
{
    const bool handled = QScrollArea::eventFilter(watched, event);
    // 語を並べ直した後（幅・書体・手順の変更）も、今の語を見える所に保つ。帯の大きさの変更は、
    // 領域がスクロールの範囲を合わせる前に届くので、合わせ終えた後で行う
    if (watched == m_strip && (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest))
        QMetaObject::invokeMethod(this, &PvMoveStripArea::revealCurrentWord, Qt::QueuedConnection);
    return handled;
}

void PvMoveStripArea::revealCurrentWord()
{
    const QRect word = m_strip->currentWordRect();
    if (word.isEmpty()) return;
    // 語の行の全体が見える所まで動かす。先頭と末尾の行では帯の余白も出す（中心と半分の高さで渡すと、
    // 高さが偶数の語は QRect::center() が上へ寄るので下の余白が1ピクセル欠ける。上端と下端で決める）
    QScrollBar* bar = verticalScrollBar();
    const int top = word.top() - kEmbeddedMargin;
    const int bottom = word.top() + word.height() + kEmbeddedMargin;
    if (top < bar->value())
        bar->setValue(top);
    else if (bottom > bar->value() + viewport()->height())
        bar->setValue(bottom - viewport()->height());
}
