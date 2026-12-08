#ifndef TIMECONTROLEDITOR_H
#define TIMECONTROLEDITOR_H

/// @file timecontroleditor.h
/// @brief 片方の対局者の持ち時間・秒読み・加算の入力欄（1行）

#include <QWidget>

#include "timecontrol.h"

class QLabel;
class QSpinBox;

/**
 * @brief 片方の対局者の持ち時間（時間・分）と、持ち時間の後の秒数を1行で入力する欄
 *
 * 持ち時間の後の方式（なし・秒読み・1手ごとの加算）は両者で同じなので、選ぶのは持ち主（TimeControlPanel）で、
 * setMethod() で渡す。選んだ方式の秒数の欄だけを出し、ほかの方式の秒数は0にする。秒読み・加算の欄に値を
 * 入れたこと（プログラムからの setValue でも）は byoyomiEntered・incrementEntered で知らせ、持ち主が方式を合わせる。
 */
class TimeControlEditor : public QWidget
{
    Q_OBJECT

public:
    /// 持ち時間を使い切った後の方式
    enum class Method { None, Byoyomi, Increment };

    /// side は部品の objectName に付ける番号（1=先手／下手、2=後手／上手。例: byoyomiSec1）
    explicit TimeControlEditor(int side, QWidget* parent = nullptr);

    /// 入力した時間（ミリ秒。秒より細かい値は持たない）
    TimeControlSide value() const;
    /// 時間を入れる（持ち時間は時間・分、秒読みと加算は秒に切り捨てる）
    void setValue(const TimeControlSide& time);

    /// 方式を選ぶ（その方式の秒数の欄だけを出し、ほかの方式の秒数を0にする）
    void setMethod(TimeControlEditor::Method method);
    Method method() const { return m_method; }
    /// 時間の値の方式（秒読みに値があれば秒読み、加算に値があれば加算、どちらもなければなし）
    static Method methodOf(const TimeControlSide& time);

signals:
    /// 秒読みに0より大きい値を入れた
    void byoyomiEntered();
    /// 加算に0より大きい値を入れた
    void incrementEntered();
    /// 入力した時間が変わった
    void valueChanged();

private slots:
    void onByoyomiChanged(int value);
    void onIncrementChanged(int value);

private:
    Method m_method = Method::None;
    QSpinBox* m_hours = nullptr;
    QSpinBox* m_minutes = nullptr;
    QLabel* m_byoyomiLabel = nullptr;
    QSpinBox* m_byoyomi = nullptr;
    QLabel* m_incrementLabel = nullptr;
    QSpinBox* m_increment = nullptr;
};

#endif // TIMECONTROLEDITOR_H
