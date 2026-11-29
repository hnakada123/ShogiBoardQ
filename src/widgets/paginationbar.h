#ifndef PAGINATIONBAR_H
#define PAGINATIONBAR_H

/// @file paginationbar.h
/// @brief 最初／前ページ／ページ番号スピンボックス／次ページ／最後 を束ねる再利用ページネーション部品

#include <QString>
#include <QWidget>

class QPushButton;
class QSpinBox;

/**
 * @brief 一覧画面用のページ移動コントロールバー
 *
 * ページ番号の範囲・ボタン活性状態・シグナル抑止付きページ設定を一元管理する。
 */
class PaginationBar : public QWidget
{
    Q_OBJECT
public:
    struct Config {
        QString firstLabel;
        QString previousLabel;
        QString nextLabel;
        QString lastLabel;
        QString pageSpinObjectName;
        QString nextButtonObjectName;
    };

    explicit PaginationBar(const Config& config, QWidget* parent = nullptr);

    int currentPage() const;
    void setPage(int page);
    void setPageSilently(int page);
    /// 総ページ数と項目有無に合わせて範囲と各ボタンの活性状態を更新する
    void updatePageState(int totalPages, bool hasItems);

signals:
    void pageChanged(int page);

private slots:
    void onFirstClicked();
    void onPreviousClicked();
    void onNextClicked();
    void onLastClicked();

private:
    void syncButtons();

    QPushButton* m_first = nullptr;
    QPushButton* m_previous = nullptr;
    QSpinBox* m_page = nullptr;
    QPushButton* m_next = nullptr;
    QPushButton* m_last = nullptr;
};

#endif // PAGINATIONBAR_H
