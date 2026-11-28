#ifndef PVMOVESTRIP_H
#define PVMOVESTRIP_H

/// @file pvmovestrip.h
/// @brief 手順の手を並べ、表示中の局面の手を示す帯（読み筋盤の上部・詰将棋対局の正解手順）

#include <QRect>
#include <QRgb>
#include <QScrollArea>
#include <QString>
#include <QStringList>
#include <QWidget>

class FlowLayout;
class QButtonGroup;

/**
 * @brief 手順の局面ごとの語を、押せる部品にして折り返して並べる帯
 *
 * 1語が1局面に対応する（labels の先頭が開始局面）。表示中の局面の語を塗り、そこまでの語は濃く、
 * この先の語は薄く出す。語は途中で折り返さず、塗っても幅が変わらないので、局面を送っても語の位置は動かない。
 * 押された語は positionRequested() で知らせるだけで、表示する局面は呼び出し側が決めて setCurrent() で返す。
 * 語の部品の名前は "pvMove<番号>"。今の局面の語は checked になる。
 */
class PvMoveStrip : public QWidget
{
    Q_OBJECT

public:
    /**
     * @param labels 局面ごとの語（[0] が開始局面、[i] が i 手目）
     * @param ending 手の後に続く語（末尾の注記・投了など。局面を伴わないので押せず、塗らない。文字のまま出す）
     */
    explicit PvMoveStrip(const QStringList& labels, const QString& ending, QWidget* parent = nullptr);

    /// 手順の途中に置く見出し（詰将棋対局の「変化」。局面を伴わないので押せず、塗らない。文字のまま出す）。
    /// 部品の名前は "pvMoveHeading"
    struct Heading {
        int index = -1;   ///< この番号の語の前に置く（語の番号でなければ置かない）
        QString text;
    };

    /// 手順を入れ替える（今の局面は先頭の語に戻る。labels が空なら語のない帯になる）
    void setLine(const QStringList& labels, const QString& ending);
    /// 手順を入れ替え、途中に見出しを置く
    void setLine(const QStringList& labels, const QString& ending, const Heading& heading);
    /// 局面の語の数（手順が無ければ 0）
    int positionCount() const;
    /// 今の局面の語の範囲（帯の座標。語が無ければ空）
    QRect currentWordRect() const;
    /// 語を rows 行並べたときの帯の高さ（今の書体で測る）
    int heightForRows(int rows) const;

    QSize sizeHint() const override;

public slots:
    /// 表示中の局面（範囲外なら何もしない）
    void setCurrent(int index);

signals:
    /// 語が押された
    void positionRequested(int index);
    /// 今の局面の語が替わった（手順の入れ替えを含む）
    void currentChanged();

private:
    friend class PvMoveStripArea;

    /// 帯の枠をだれが描くか
    enum class Frame {
        Box,   ///< 帯が描く。1行のときは上下の中央に置く
        None,  ///< 描かない（帯を入れた PvMoveStripArea が描く）。語は上から並べる
    };
    PvMoveStrip(Frame frame, QWidget* parent);

    void clearWords();
    void addNote(const QString& name, const QString& text, QRgb color);

    QButtonGroup* m_buttons = nullptr;
    FlowLayout* m_flow = nullptr;
};

/**
 * @brief 高さの決まった場所に置く帯（詰将棋対局の正解手順）
 *
 * 帯と同じ枠と背景の領域に帯を入れ、収まらない行は縦にスクロールする。今の局面の語は、替わるたび・
 * 語を並べ直すたびに見える所へ出す。手順と今の局面は strip() に渡す。
 */
class PvMoveStripArea : public QScrollArea
{
    Q_OBJECT

public:
    explicit PvMoveStripArea(QWidget* parent = nullptr);

    PvMoveStrip* strip() const { return m_strip; }
    /// 語を rows 行ちょうど見せる領域の高さ（今の書体で測る）
    int heightForRows(int rows) const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void revealCurrentWord();

private:
    PvMoveStrip* m_strip = nullptr;
};

#endif // PVMOVESTRIP_H
