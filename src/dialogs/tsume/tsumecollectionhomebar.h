#ifndef TSUMECOLLECTIONHOMEBAR_H
#define TSUMECOLLECTIONHOMEBAR_H

/// @file tsumecollectionhomebar.h
/// @brief 詰将棋問題一覧の上段（開いている問題集・続きから解く・今日の詰将棋・手数の選択）

#include <QList>
#include <QWidget>

class QAction;
class QFrame;
class QLabel;
class QPushButton;

/**
 * 開いている問題集の名前と題数、「続きから解く」「ランダムに1題」「今日の詰将棋」、付属の問題集の手数のボタンを出す。
 * 押された操作はシグナルで知らせるだけで、問題集を開くのも解く画面を出すのも持ち主（TsumeCollectionDialog）が行う。
 */
class TsumeCollectionHomeBar : public QWidget
{
    Q_OBJECT

public:
    /// 手数ごとの付属の問題集
    struct Collection {
        int plies = 0;
        int count = 0;
    };
    /// 「続きから解く」の帯に出すもの
    struct Resume {
        QString collection;     ///< 問題集の名前（「5手詰」、または利用者のファイル名）
        int problemNumber = 0;  ///< 次に解く問題の番号（1始まり。全部解けていれば 0）
        bool started = false;   ///< この問題集で1題でも挑戦した
        bool hasProblems = false;
    };

    /// 「今日の詰将棋」の行に出すもの
    struct Daily {
        int total = 0;          ///< 今日の問題の数（問題集を開いていなければ 0）
        int solved = 0;
        int averageSec = 0;     ///< 解いた時間の平均（0 は出さない）
        int streakDays = 0;
    };

    explicit TsumeCollectionHomeBar(QWidget* parent = nullptr);

    /// 付属の問題集の手数のボタンを作る（多い手数は、いくつかの手数を1つのボタンにまとめる）
    void setCollections(const QList<Collection>& collections);
    /// 開いている問題集（plies は付属の問題集の手数。利用者のファイルなら 0）
    void showCollection(const QString& name, const QString& toolTip, int count, int plies);
    void showResume(const Resume& resume);
    void showDaily(const Daily& daily);

signals:
    void openFileRequested();
    void collectionRequested(int plies);
    void resumeRequested();
    void randomRequested();
    void dailyRequested();

private slots:
    void onSingleClicked();
    void onGroupActionTriggered(QAction* action);

private:
    /// 1つのボタンが受け持つ手数の範囲
    struct PliesButton {
        QPushButton* button = nullptr;
        int first = 0;
        int last = 0;
        int count = 0;
    };

    QWidget* createHeader();
    QFrame* createResumeBand();
    void addPliesButton(const QList<Collection>& members);
    void updatePliesButtons();

    QLabel* m_name = nullptr;
    QLabel* m_count = nullptr;
    QLabel* m_resumeCaption = nullptr;
    QLabel* m_resumeTarget = nullptr;
    QPushButton* m_random = nullptr;
    QPushButton* m_resume = nullptr;
    QLabel* m_dailyStatus = nullptr;
    QPushButton* m_daily = nullptr;
    QWidget* m_pliesBox = nullptr;
    QList<PliesButton> m_pliesButtons;
    int m_currentPlies = 0;
};

#endif // TSUMECOLLECTIONHOMEBAR_H
