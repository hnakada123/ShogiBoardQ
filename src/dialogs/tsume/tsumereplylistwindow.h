#ifndef TSUMEREPLYLISTWINDOW_H
#define TSUMEREPLYLISTWINDOW_H

/// @file tsumereplylistwindow.h
/// @brief 詰将棋を解く画面の「応手の一覧」: 玉方が指せる応手をすべて並べ、それぞれの後の詰みまでの手数を出す

#include "tsumereplylistmodel.h"
#include "usimove.h"

#include "appdialog.h"
#include <QHash>
#include <QList>
#include <QPointer>

class QLabel;
class QModelIndex;
class QTableView;
class TsumeLineReplay;
class TsumeReplySurvey;

/**
 * @brief 表示中の手順の、玉方が最後に応手を選ぶ局面（TsumeLineReplay::choicePly）の応手の一覧
 *
 * 応手と結果は TsumeReplySurvey が確かめ（頼むのは詰将棋を解く画面）、ここは読んで並べるだけ。
 * どの行にも「盤面」列に盤の印のボタンを出す。行（ボタンでも、ほかの列でも）を押すと replyChosen で知らせ、
 * 解く画面がその応手を盤に指す（表示中の手順の応手なら、その後の局面へ移る）。
 */
class TsumeReplyListWindow : public AppDialog
{
    Q_OBJECT
public:
    TsumeReplyListWindow(const TsumeLineReplay* replay, const TsumeReplySurvey* survey, QWidget* parent = nullptr);

    /// 表示中の局面と、確かめた応手の結果に合わせる
    void refresh();

signals:
    /// 行を押した: 表示中の手順の ply 手目の局面で、玉方が move を指す
    void replyChosen(int ply, const QString& move);

private slots:
    void rowActivated(const QModelIndex& index);

private:
    /// 局面 ply（玉方の手番）の応手の行
    QList<TsumeReplyListModel::Row> rowsAt(int ply) const;
    /// 局面 ply が手順の上でどう呼ばれるか（見出し）
    QString headingAt(int ply) const;
    QString statusAt(int ply, bool listed) const;

    QPointer<const TsumeLineReplay> m_replay;
    QPointer<const TsumeReplySurvey> m_survey;
    TsumeReplyListModel* m_model = nullptr;
    QLabel* m_heading = nullptr;
    QTableView* m_table = nullptr;
    QLabel* m_status = nullptr;
    int m_ply = -1;   ///< 並べている局面の手数（並べていなければ -1）

    // 同一局面・同一手順での整形キャッシュ（応手1件ごとの O(N^2) PvText::play を防ぐ）
    mutable QString m_cachedPosition;
    mutable BoardSquare m_cachedPreviousTo;
    mutable QHash<QString, QString> m_cachedReplyTexts;
    mutable QHash<QString, QString> m_cachedSurplusTexts;
    mutable int m_cachedHeadingRev = -1;
    mutable int m_cachedHeadingPly = -1;
    mutable QString m_cachedHeadingMove;
};

#endif
