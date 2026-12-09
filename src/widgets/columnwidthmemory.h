#ifndef COLUMNWIDTHMEMORY_H
#define COLUMNWIDTHMEMORY_H

/// @file columnwidthmemory.h
/// @brief 利用者が決めた表の列幅の覚えと保存（標準 QHeaderView に付ける）

#include <QList>
#include <QObject>

#include "setting.h"

class QHeaderView;
class QWidget;

/**
 * @brief 利用者が決めた表の列幅を覚えて保存する
 *
 * 規則は1つ: 列ごとに幅を持ち、0 は自動（表が内容・文字の大きさに合わせて決める）、正の値は利用者が決めた幅。
 * 利用者が見出しの境目をマウスドラッグまたはダブルクリックで調整したときだけ、その列の幅を覚えて保存する。
 * 復元・自動の幅では保存しない。表示領域に合わせて伸び縮みする最後の列（stretchLastSection）も覚えない。
 */
class ColumnWidthMemory : public QObject
{
    Q_OBJECT

public:
    /// header の列 0〜columns-1 の幅を setting に覚える（作るときに保存した値を読む。header が親）
    ColumnWidthMemory(QHeaderView* header, const ListSetting<int>& setting, int columns);

    /// 利用者が決めた幅（0 は自動）
    int userWidth(int column) const { return m_widths.value(column); }
    /// 利用者が決めた幅があればそれを、なければ automatic を返す
    int widthOr(int column, int automatic) const;
    /// 保存した値を読み直す（同じ設定を使う別の表が列幅を変えたとき）
    void reload();

signals:
    /// 利用者が列 column の幅を変え、覚えて保存した
    void userWidthChanged(int column);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
    void onSectionResized(int column, int oldSize, int newSize);

private:
    /// 保存した値を読み、列の数に合わせて m_widths に入れる
    void load(int columns);

    QHeaderView* m_header = nullptr;
    QWidget* m_viewport = nullptr;
    ListSetting<int> m_setting;
    QList<int> m_widths;   ///< 列ごとの幅（0 は自動）
    bool m_mouseOperating = false;
};

#endif // COLUMNWIDTHMEMORY_H
