#ifndef JOSEKITABLEMODEL_H
#define JOSEKITABLEMODEL_H

/// @file josekitablemodel.h
/// @brief 定跡ウィンドウの表（表示中の局面の定跡手）

#include <QAbstractTableModel>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

#include "josekitypes.h"
#include "notationtextcache.h"

class Position;
struct UsiMove;

/**
 * @brief 表示中の局面の定跡手の表
 *
 * 「着手」「編集」「削除」の列はボタンの文字を返す（ボタンの形はデリゲートが描き、押したときの処理は
 * 表を持つ側が列で決める）。人間が指せないときは「着手」の列を空にする。
 * 予想応手が「なし」の手には、定跡手を指した後の局面の定跡から導いた応手（やねうら王が先読みに使う手）を、
 * 予想応手の列に灰色の括弧付きで出す（定跡のデータは変えない）。
 * 行数が変わるときも行の挿入・削除で知らせ、利用者が変えた列幅を保つ。
 */
class JosekiTableModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    /// Ratio はこの局面の出現頻度の合計に対する割合（合計が0なら空）
    enum Column { No, Play, Move, NextMove, Edit, Delete, Value, Depth, Frequency, Ratio, Comment, ColumnCount };

    /// 局面の定跡手のうち、やねうら王が先頭に並べる手（JosekiBookSession::leadingMove。無ければ空）
    using LeadingMove = std::function<QString(const QString &sfen)>;

    explicit JosekiTableModel(QObject *parent = nullptr);

    /// 局面と定跡手を入れ替える。予想応手が「なし」の行には、定跡手を指した後の局面の leadingMoveAt を
    /// 導いた応手として出す（省けばどの行にも出さない）
    void setMoves(const QString &sfen, const QList<JosekiMove> &moves, bool humanCanPlay,
                  const LeadingMove &leadingMoveAt = {});
    const QList<JosekiMove> &moves() const { return m_moves; }
    bool humanCanPlay() const { return m_humanCanPlay; }
    bool isEditable() const { return m_editable; }
    /// 編集可否を切り替える（false のときは「編集」「削除」列のボタン表示を隠す）
    void setEditable(bool editable);

    /**
     * @brief 定跡手の表記（KifuPresentation::move。表示言語と表記の設定に合わせる）
     *
     * 定跡手を画面に出すときはどこでもこれを使う（定跡ウィンドウの表・定跡手のダイアログの一覧とラベル・
     * 定跡に登録した知らせ・定跡を外れた手）。定跡の表は手ごとに独立しているので「同」は使わない。
     */
    static QString moveText(const QString &usiMove, const QString &sfen);
    /// 同じ局面の手を並べる一覧（定跡手のダイアログの合法手）の表記。局面を読み直さない
    static QString moveText(const Position &before, const UsiMove &move);
    /// 導いた応手の表記（moveText を括弧で囲む）
    static QString derivedReplyText(const QString &moveText);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

private:
    enum DisplayKind { MoveDisplay, NextMoveDisplay, DisplayKindCount };

    struct RowMeta {
        QString afterSfen;     ///< 定跡手を指した後の局面（予想応手の表記に使う）
        QString derivedReply;  ///< 導いた応手（無い行は空）
        NotationTextCache<DisplayKindCount> texts;  ///< 表記設定が変わるまでキャッシュ
    };

    /// 予想応手が無い
    static bool hasNoReply(const JosekiMove &move);

    QString m_sfen;
    QList<JosekiMove> m_moves;
    QList<RowMeta> m_rowMeta;     ///< m_moves と常に同数で原子的に入れ替える行ごとの派生情報
    qint64 m_frequencyTotal = 0;  ///< 定跡手の出現頻度の合計（比率の分母）
    bool m_humanCanPlay = true;
    bool m_editable = true;
};

#endif // JOSEKITABLEMODEL_H
