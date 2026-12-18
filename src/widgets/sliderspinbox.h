#ifndef SLIDERSPINBOX_H
#define SLIDERSPINBOX_H

/// @file sliderspinbox.h
/// @brief 水平スライダーと数値入力（QSpinBox）を双方向同期する複合コントロール

#include <QString>
#include <QWidget>

class QSlider;
class QSpinBox;

/**
 * @brief QSlider と QSpinBox を 1 行にまとめて同期する共通部品
 *
 * 内部部品の objectName は `<namePrefix>Slider` / `<namePrefix>Spin` になる。
 * setValueSilently() で両部品のシグナルを抑止して値を同期できる。
 */
class SliderSpinBox : public QWidget
{
    Q_OBJECT
public:
    explicit SliderSpinBox(const QString& namePrefix, int minimum, int maximum,
                           const QString& suffix = QString(), QWidget* parent = nullptr);

    int value() const;
    void setValue(int value);
    /// シグナルを発行せずにスライダーとスピンボックスの値を同期設定する
    void setValueSilently(int value);

    void setControlToolTip(const QString& tip);
    void setControlAccessibleName(const QString& name);

    QSlider* slider() const { return m_slider; }
    QSpinBox* spinBox() const { return m_spin; }

signals:
    void valueChanged(int value);

private:
    QSlider* m_slider = nullptr;
    QSpinBox* m_spin = nullptr;
};

#endif // SLIDERSPINBOX_H
