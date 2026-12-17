#ifndef THINKINGINFOFORMATTER_H
#define THINKINGINFOFORMATTER_H

/// @file thinkinginfoformatter.h
/// @brief エンジンの info 行を、思考の表・情報欄に出す値に整える

#include <QHash>
#include <QList>
#include <QObject>
#include <QTimer>
#include <optional>

#include "enginesearchstatus.h"
#include "thinkinginforow.h"
#include "usiinfo.h"
#include "usimessages.h"
#include "usimove.h"
#include "usiposition.h"

/**
 * @brief エンジンの info 行を表示用の値に整えて知らせる
 *
 * 解析済みの info（UsiInfo）を思考の表の行（ThinkingInfoRow）と、情報欄の探索状況（EngineSearchStatus。
 * 探索中の手・深さ・ノード数・NPS・ハッシュ使用率）に整えて、info 1行ごとに1回ずつ知らせる。
 * 読み筋と探索手は探索の局面の上で指した値（PvText）にし、表記（日本語/英語・定跡文言）には触れず、
 * 翻訳する文字列も作らない。
 */
class ThinkingInfoFormatter : public QObject
{
    Q_OBJECT

public:
    explicit ThinkingInfoFormatter(QObject* parent = nullptr);
    ~ThinkingInfoFormatter() override;

    /// info を処理してシグナルを発行（バッファを通さない）
    void processInfo(const UsiInfo& info);

public slots:
    /// まとめて処理するために溜めている info を処理する
    void flushInfoBuffer();
    /// 読み筋を表示する局面（探索の局面）。そこに至った直前の手を、読み筋の最初の手の「同」の基準と
    /// 盤の強調に使う（先読み中は予想した相手の手が直前の手）
    void setSearchPosition(const UsiPosition& position);
    /// info を受信（50ms ごとにまとめて処理する）
    void onInfoReceived(const UsiInfo& info);
    /// 探索を始めた。溜めている info を捨て、思考情報を消すよう知らせる
    void requestClearThinkingInfo();
    /// 探索の結果を取り消した。溜めている info を捨てる（取り消す前に届いた分を、後で表に出さない）
    void discardPendingInfo();
    /// 詰み探索の結果。info を省くエンジンでも詰み手順を思考の表に残す
    void presentCheckmate(const UsiCheckmate& result);
    /// 対局で定跡手を指す。前の思考情報を消し、情報欄の探索手に構造化した定跡手と割合を出す
    void presentBookMove(const UsiPosition& position, const UsiMove& move, std::optional<double> bookRatio);

signals:
    void thinkingInfoUpdated(const ThinkingInfoRow& row);
    void clearThinkingInfoRequested();
    /// info 1行の探索状況（含まれなかった項目は「無し」）
    void searchStatusUpdated(const EngineSearchStatus& status);

private:
    /// 探索中の手 usi（currmove、無ければ読み筋の最初の手）の 1 手分 PvText（無ければ空）
    PvText searchedMovePv(const QString& usi);
    PvText playPv(const QStringList& tokens) const;
    void emitThinkingRow(const UsiInfo& info, const PvText& pv);

    BoardSquare m_previousTo;           ///< 探索の局面に至った手の移動先（「同」の基準）
    std::optional<Position> m_basePosition; ///< 探索の局面（毎 info 行での SFEN 再パースを避ける）
    QString m_baseSfen;                 ///< 探索の局面の SFEN
    QString m_lastUsiMove;              ///< 探索の局面に至った手（USI 形式）

    // 探索手のキャッシュ。同じ手が何度も届く（MultiPV では候補の数だけの手が繰り返し届く）ので、
    // 局面が同じ間は、探索手（USI 形式）ごとに作った 1 手分の PvText を覚えておく
    QString m_searchedSfenSource;       ///< 覚えた PvText を作ったときの局面 SFEN
    QHash<QString, PvText> m_searchedMoves; ///< 探索手（USI 形式）→ 1 手分の PvText

    QList<UsiInfo> m_infoBuffer;        ///< info バッファ
    QTimer m_flushTimer;                ///< バッファフラッシュ用タイマー（50ms）
};

#endif // THINKINGINFOFORMATTER_H
