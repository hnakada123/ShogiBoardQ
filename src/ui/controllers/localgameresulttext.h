#ifndef LOCALGAMERESULTTEXT_H
#define LOCALGAMERESULTTEXT_H

/// @file localgameresulttext.h
/// @brief ローカル対局の終局の結果を帯に出す文

#include <QCoreApplication>
#include <QString>

#include "gameresultpanel.h"
#include "matchending.h"
#include "matchplayers.h"
#include "recordline.h"

/// 終局の原因と対局者から、結果の帯（GameResultPanel）の見出しと説明を作る（状態を持たない）
class LocalGameResultText
{
    Q_DECLARE_TR_FUNCTIONS(LocalGameResultText)

public:
    /// 見出し・説明・見出しの色（次の対局の案内は呼び出し側が入れる）。line は終局の行まで入った対局の手順
    static GameResultContent content(const MatchGameEndInfo& info, const MatchPlayers& players,
                                     const RecordLine& line, bool handicapNames);
    /// 結果の見出し（人間が1人なら「あなたの勝ち」、ほかは「先手の勝ち」）
    static QString title(const MatchGameEndInfo& info, const MatchPlayers& players, bool handicapNames);
    /// 終局の理由（「後手の投了」）
    static QString reason(const MatchGameEndInfo& info, bool handicapNames);
};

#endif // LOCALGAMERESULTTEXT_H
