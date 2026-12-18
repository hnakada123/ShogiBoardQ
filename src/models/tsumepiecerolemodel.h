#ifndef TSUMEPIECEROLEMODEL_H
#define TSUMEPIECEROLEMODEL_H

/// @file tsumepiecerolemodel.h
/// @brief 詰将棋対局の「この駒の働きを調べる」の表（応手の手数・応手・駒があるとき・除いたとき・盤面のボタン・備考）

#include <QAbstractTableModel>
#include <QList>
#include <QString>

/// 行の文字は呼び出し側（TsumePieceRoleWindow）が表記の設定に合わせて作る
class TsumePieceRoleModel : public QAbstractTableModel
{
    Q_OBJECT
public:
    /// Board は、その変化を盤に出すボタンの列（盤に出せる行にだけ文字を返す。文字はボタンに描かず、自動化 API と
    /// 読み上げの名前に使う）
    enum Column { Ply, Reply, WithPiece, WithoutPiece, Board, Note, ColumnCount };

    /// 1行（駒の有無で結果の変わる応手1つ）
    struct Row {
        int ply = 0;          ///< 応手の前の手数（行を押したときに知らせる）
        QString move;         ///< 応手（USI）
        QString plyText;      ///< 「3手目」
        QString reply;        ///< 応手の表記
        QString withPiece;    ///< 駒があるときの結果（「あと5手で詰み」「指せない」など）
        QString withoutPiece; ///< 駒を除いたときの結果
        QString note;         ///< 「この駒で詰む」など
        QString toolTip;      ///< 詰みまでの手順
        bool choosable = false; ///< 押すと盤に出せる（駒がある局面で指せる応手）
        friend bool operator==(const Row& a, const Row& b)
        {
            return a.ply == b.ply && a.move == b.move && a.plyText == b.plyText && a.reply == b.reply
                && a.withPiece == b.withPiece && a.withoutPiece == b.withoutPiece && a.note == b.note
                && a.toolTip == b.toolTip && a.choosable == b.choosable;
        }
    };

    explicit TsumePieceRoleModel(QObject* parent = nullptr);

    /// 行を入れ替える。先頭の行が同じなら、足した行と変わった行だけを知らせる（表を作り直さない）
    void setRows(const QList<Row>& rows);
    const QList<Row>& rows() const { return m_rows; }

    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

private:
    QList<Row> m_rows;
};

#endif
