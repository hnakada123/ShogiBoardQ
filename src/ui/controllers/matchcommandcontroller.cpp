/// @file matchcommandcontroller.cpp
/// @brief ローカル・CSA・P2P 全対局共通の GameChannels 経由ユーザー操作コントローラの実装

#include "matchcommandcontroller.h"

#include <QCoreApplication>
#include <QWidget>

#include "dialogutils.h"
#include "gamechannels.h"
#include "kifudocument.h"
#include "notificationpresenter.h"
#include "nyugyokujudgement.h"

MatchCommandController::MatchCommandController(const Deps& deps, QObject* parent)
    : QObject(parent)
    , m_deps(deps)
{
}

MatchCommandController::~MatchCommandController() = default;

void MatchCommandController::resign()
{
    GameChannel* channel = m_deps.channels ? m_deps.channels->active() : nullptr;
    if (!channel) return;
    if (!channel->canResign()) {
        NotificationPresenter::information(
            m_deps.parentWidget,
            QCoreApplication::translate("MatchCommandController", "投了"),
            QCoreApplication::translate("MatchCommandController", "投了は自分の手番で行います。"));
        return;
    }
    channel->resign();
}

void MatchCommandController::breakOff()
{
    if (GameChannel* channel = m_deps.channels ? m_deps.channels->active() : nullptr) channel->breakOff();
}

void MatchCommandController::makeEngineMoveNow()
{
    if (GameChannel* channel = m_deps.channels ? m_deps.channels->active() : nullptr) channel->moveNow();
}

void MatchCommandController::declareNyugyoku()
{
    GameChannel* channel = m_deps.channels ? m_deps.channels->active() : nullptr;
    if (!channel) {
        NotificationPresenter::warning(
            m_deps.parentWidget,
            QCoreApplication::translate("MatchRecordSession", "入玉宣言"),
            QCoreApplication::translate("MatchRecordSession", "対局中ではありません。"));
        return;
    }

    // 宣言できるのは手番の人間だけ。エンジンの手番で押してもエンジンの代わりには宣言しない
    if (!channel->isHumanToMove()) {
        NotificationPresenter::information(
            m_deps.parentWidget,
            QCoreApplication::translate("MatchRecordSession", "入玉宣言"),
            QCoreApplication::translate("MatchRecordSession", "入玉宣言は自分の手番で行います。"));
        return;
    }

    // ローカル対局は、対局を始めたときに対局ダイアログで選んだ持将棋ルールが要る
    if (!channel->acceptsDeclaration()) {
        NotificationPresenter::warning(
            m_deps.parentWidget,
            QCoreApplication::translate("MatchRecordSession", "入玉宣言"),
            QCoreApplication::translate(
                "MatchRecordSession",
                "持将棋ルールが「なし」に設定されています。\n"
                "対局ダイアログで「24点法」または「27点法」を選択してください。"));
        return;
    }

    // 誤操作で負けないよう確認する。駒落ちは対局情報の見出しに合わせて下手・上手と呼ぶ
    const bool handicapNames = m_deps.document && m_deps.document->usesHandicapNames();
    const QString declarerName = NyugyokuJudgement::declarerName(channel->sideToMove() == Turn::Black, handicapNames);
    if (!DialogUtils::confirmAction(
            m_deps.parentWidget,
            QCoreApplication::translate("MatchRecordSession", "入玉宣言確認"),
            QCoreApplication::translate(
                "MatchRecordSession",
                "%1が入玉宣言を行います。\n\n"
                "宣言条件を満たさない場合は宣言側の負けとなります。\n"
                "本当に宣言しますか？").arg(declarerName),
            QCoreApplication::translate("MatchRecordSession", "宣言する"))) {
        return;
    }

    // ローカル対局は盤面から判定して終局した結果を知らせる（棋譜は終局の行まで更新済み）
    if (const std::optional<NyugyokuJudgement::Result> result = channel->declareNyugyoku())
        NotificationPresenter::information(m_deps.parentWidget, NyugyokuJudgement::resultTitle(), result->message);
}

void MatchCommandController::abandonChannels()
{
    if (m_deps.channels) m_deps.channels->abandonAll();
}
