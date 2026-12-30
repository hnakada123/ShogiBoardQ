#ifndef JOSEKISTUDYSTATUSPRESENTER_H
#define JOSEKISTUDYSTATUSPRESENTER_H

/// @file josekistudystatuspresenter.h
/// @brief 定跡学習の画面に出す文（目標・状況の帯・解説・成績・解析の結果）を、進行の状態から作る

#include "apptheme.h"
#include "josekideviationanalyzer.h"
#include "josekistudysession.h"

#include <QCoreApplication>
#include <QString>

class JosekiRefutationReplay;
class JosekiStudyCoordinator;

/// 学習画面の文。状態は持たない
class JosekiStudyStatusPresenter
{
    Q_DECLARE_TR_FUNCTIONS(JosekiStudyStatusPresenter)

public:
    /// 状況の帯の色と文
    struct Banner {
        AppTheme::Role role = AppTheme::Role::InfoBanner;
        QString text;
    };

    static QString moveLabel(const QString& beforeSfen, const QString& usiMove);
    static QString goal(const JosekiStudyCoordinator& study);
    static Banner banner(const JosekiStudyCoordinator& study);
    /// 解説の文（教材に解説がなければ操作の案内）
    static QString note(const JosekiStudySession::Feedback& feedback, JosekiStudySession::Mode mode);
    static QString drillProgress(const JosekiStudyCoordinator& study);
    static QString refutation(const JosekiRefutationReplay& replay);

    static QString analysisRunning();
    /// 解析の結果。おすすめの手は含めない（bestMove）
    static QString analysis(const JosekiDeviationAnalyzer::Result& result);
    static QString analysisFailed(const QString& reason);
    static QString bestMove(const JosekiDeviationAnalyzer::Result& result);

private:
    static Banner guidedBanner(const JosekiStudySession& session);
    static Banner answerBanner(const JosekiStudySession& session, bool practicalDrill = false);
    static QString playedNote(const QString& message, const QString& fromSfen, const QString& usualMoveUsi);
};

#endif // JOSEKISTUDYSTATUSPRESENTER_H
