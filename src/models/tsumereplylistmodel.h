#ifndef TSUMEREPLYLISTMODEL_H
#define TSUMEREPLYLISTMODEL_H

/// @file tsumereplylistmodel.h
/// @brief 詰将棋対局の「応手の一覧」の表（応手・結果・詰んだときに残る持ち駒・盤面のボタン・備考）

#include <QAbstractTableModel>
#include <QList>
#include <QStringList>

#include <functional>

/// 行の文字は呼び出し側（TsumeReplyListWindow）が表記の設定に合わせて作る。
/// ツールチップ用の長い手順表記は toolTipProvider によりホバー時にオンデマンド生成してキャッシュする。
class TsumeReplyListModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    /// Board は、その応手の後の手順を盤に出すボタンの列（文字はボタンに描かず、自動化 API と読み上げの名前に使う）
    enum Column { Reply, Result, Surplus, Board, Note, ColumnCount };
    enum Role { ShownRole = Qt::UserRole + 1 };

    /// 1行（応手1つ）
    struct Row {
        QString move;      ///< 応手（USI。行を押したときに指す手）
        QString reply;     ///< 応手の表記
        QString result;    ///< 「あと3手で詰み」「詰まない」「確認中…」など
        QString surplus;   ///< 詰んだときに攻め方に残る持ち駒（詰まなければ空）
        QString note;      ///< 「正解手順」「表示中」など
        QString toolTipKey; ///< ツールチップ生成元の同一性キー（差分検知用）
        mutable QString toolTip; ///< 詰みまでの手順・確かめられなかった理由（遅延生成キャッシュ）
        std::function<QString()> toolTipProvider; ///< ホバー時オンデマンド生成（未設定なら toolTip をそのまま使う）
        bool shown = false;  ///< 盤に出している応手（太字）
        friend bool operator==(const Row& a, const Row& b)
        {
            return a.move == b.move && a.reply == b.reply && a.result == b.result && a.surplus == b.surplus
                && a.note == b.note && a.toolTipKey == b.toolTipKey && a.shown == b.shown;
        }
    };

    explicit TsumeReplyListModel(QObject* parent = nullptr);

    /// 行を入れ替える。応手の並びが同じなら、変わった行だけを知らせる（表を作り直さない）
    void setRows(const QList<Row>& rows);
    const QList<Row>& rows() const { return m_rows; }
    /// 応手 move の行（無ければ -1）
    int rowOf(const QString& move) const;

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

private:
    QList<Row> m_rows;
};

#endif
