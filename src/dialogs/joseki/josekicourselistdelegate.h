#ifndef JOSEKICOURSELISTDELEGATE_H
#define JOSEKICOURSELISTDELEGATE_H

/// @file josekicourselistdelegate.h
/// @brief 定跡学習のコース一覧の行（分類の見出しと、コース名・難易度・進捗）の描画

#include <QStyledItemDelegate>

/**
 * @brief コース一覧の行を描く
 *
 * 見出しの行（IsHeaderRole）は分類の名前だけ。コースの行は1段目に名前、2段目の左に難易度、右端に進捗と
 * 復習の数を出す。名前が幅に入らないときは末尾を省略する（全文はツールチップ）。
 */
class JosekiCourseListDelegate : public QStyledItemDelegate
{
    Q_OBJECT

public:
    /// 行の内容（名前は Qt::DisplayRole、コースの storageId は Qt::UserRole）
    enum Role {
        IsHeaderRole = Qt::UserRole + 1,
        DifficultyRole,
        ProgressRole,
        DueRole,       ///< 復習の数の文（なければ空）
    };

    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

#endif // JOSEKICOURSELISTDELEGATE_H
