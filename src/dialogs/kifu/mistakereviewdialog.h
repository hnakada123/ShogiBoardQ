#ifndef MISTAKEREVIEWDIALOG_H
#define MISTAKEREVIEWDIALOG_H

/// @file mistakereviewdialog.h
/// @brief 過去の悪手の復習帳の画面

#include <QList>

#include "appdialog.h"
#include "mistakedeck.h"

class QCheckBox;
class QLabel;
class QPushButton;
class QTableWidget;

/**
 * @brief 復習帳の問題の一覧と、今日の復習を始めるダイアログ
 *
 * 解く画面は開かず、出題する問題を drillRequested で知らせる（開くのは MistakeReviewController。
 * 解き終えたら reload() で一覧を読み直す）。
 */
class MistakeReviewDialog : public AppDialog
{
    Q_OBJECT

public:
    /// 1回に出す問題の数の上限（残りは、続けてもう一度始めれば出る）
    static constexpr int kSessionQuestions = 10;

    /// deck は所有しない。ownNames は、解析のたびに悪手を入れる対局者の名前（説明に出す）
    MistakeReviewDialog(MistakeDeck* deck, const QStringList& ownNames, QWidget* parent = nullptr);

public slots:
    /// 復習帳を読み直す
    void reload();

signals:
    void drillRequested(const QList<MistakeQuestion>& questions);

private slots:
    void onStartClicked();
    void onSolveSelectedClicked();
    void onRemoveSelectedClicked();
    void updateButtons();

private:
    void createTable();
    QList<int> selectedRows() const;
    void updateHeadline(int due);

    MistakeDeck* m_deck;
    QList<MistakeDeck::Entry> m_entries;
    QLabel* m_headline = nullptr;
    QTableWidget* m_table = nullptr;
    QCheckBox* m_autoAdd = nullptr;
    QPushButton* m_start = nullptr;
    QPushButton* m_solve = nullptr;
    QPushButton* m_remove = nullptr;
};

#endif // MISTAKEREVIEWDIALOG_H
