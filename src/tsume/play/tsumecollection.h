#ifndef TSUMECOLLECTION_H
#define TSUMECOLLECTION_H

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <atomic>
#include <utility>

struct TsumeProblem {
    QString sfen;
    QStringList referenceMoves; // 開始局面には適用しない。同梱監査との一致時だけ検証済み手順として扱う。
    int lineNumber = 0;
    QString positionId;         // 手数・ファイル名に依存しない局面識別子（parse() で 1 パス算出）
    /// 参考手順の手の数（ファイル全体の上限を超えた行は referenceMoves を持たず、手の数だけを持つ）
    int referenceMoveCount = 0;

    TsumeProblem(QString s = {}, QStringList ref = {}, int line = 0, QString id = {})
        : sfen(std::move(s))
        , referenceMoves(std::move(ref))
        , lineNumber(line)
        , positionId(std::move(id))
        , referenceMoveCount(static_cast<int>(referenceMoves.size()))
    {
    }
};

namespace TsumeCollection {
struct Result {
    QList<TsumeProblem> problems;
    QList<int> invalidLines;
    qsizetype unreadLines = 0;   ///< 行数の上限を超えて読まなかった行の数
    QStringList positionIds; // problems と同順。読込時の局面解析から作り、履歴照会で再解析しない。
};
/// cancel が true になったら、残りの行を読まずに戻る（結果は途中まで）
Result parse(const QString& text, const std::atomic_bool* cancel = nullptr);
/// contents を parse() した結果を渡す。同梱監査とファイル全体が一致すれば最短手数、その他は0。
int verifiedMateLength(const QByteArray& contents, const Result& parsed);
/// 手数カウンタ、ファイル名、参考手順に依存しない局面識別子。
QString positionId(const QString& sfen);
bool validMateLine(const QString& sfen, const QStringList& pv);
}

#endif
