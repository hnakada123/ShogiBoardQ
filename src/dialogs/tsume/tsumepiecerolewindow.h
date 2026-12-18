#ifndef TSUMEPIECEROLEWINDOW_H
#define TSUMEPIECEROLEWINDOW_H

/// @file tsumepiecerolewindow.h
/// @brief 詰将棋を解く画面の「この駒の働きを調べる」: 開始局面の駒1枚を除いた局面と比べた結果を出す

#include "pvtext.h"
#include "tsumepiecerole.h"
#include "tsumepiecerolemodel.h"

#include "appdialog.h"
#include <QHash>
#include <QList>
#include <QPair>
#include <QPointer>

#include <limits>

class QLabel;
class QModelIndex;
class QTableView;

/**
 * @brief TsumePieceRole が調べた結果（駒を除いた局面の詰み・正解手順の局面・駒の有無で結果の変わる応手）を並べる
 *
 * 調べるのは TsumePieceRole（頼むのは詰将棋を解く画面）で、ここは読んで並べるだけ。
 * 盤に出せる行には「盤面」列に盤の印のボタンを出す。行（ボタンでも、ほかの列でも）を押すと findingChosen で知らせ、
 * 解く画面がその変化を盤に出す。
 */
class TsumePieceRoleWindow : public AppDialog
{
    Q_OBJECT
public:
    explicit TsumePieceRoleWindow(const TsumePieceRole* role, QWidget* parent = nullptr);

    /// 調べた結果に合わせる
    void refresh();

signals:
    /// 行を押した: 正解手順の ply 手目の局面で、玉方が move を指す変化を盤に出す
    void findingChosen(int ply, const QString& move);

private slots:
    void rowActivated(const QModelIndex& index);
    /// 行を足したら、列を中身の幅に合わせ直す
    void fitColumnsToRows();

private:
    using FindingKey = QPair<int, QString>;

    void syncReportCache();
    TsumePieceRoleModel::Row formatFindingRow(const TsumePieceRole::Finding& finding) const;
    QString summaryText() const;
    QString statusText() const;
    QList<TsumePieceRoleModel::Row> rows();
    /// 正解手順の ply 手目の手の表記（「同」も付ける）
    QString solutionMoveText(int ply) const;

    QPointer<const TsumePieceRole> m_role;
    TsumePieceRoleModel* m_model = nullptr;
    QLabel* m_heading = nullptr;
    QLabel* m_summary = nullptr;
    QTableView* m_table = nullptr;
    QLabel* m_status = nullptr;

    quint64 m_cachedReportRevision = std::numeric_limits<quint64>::max();
    quint64 m_cachedFindingsRevision = std::numeric_limits<quint64>::max();
    PvText m_solutionPv;
    QList<BoardSquare> m_solutionDestAtPly;
    QHash<FindingKey, TsumePieceRoleModel::Row> m_rowCache;
};

#endif
