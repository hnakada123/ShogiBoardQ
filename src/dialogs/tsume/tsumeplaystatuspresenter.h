#ifndef TSUMEPLAYSTATUSPRESENTER_H
#define TSUMEPLAYSTATUSPRESENTER_H

/// @file tsumeplaystatuspresenter.h
/// @brief 詰将棋対局画面（TsumePlayDialog）向けの表示文言整形プレゼンタ

#include "tsumegamesession.h"

#include <QString>

class TsumePlayCoordinator;

/**
 * @brief TsumePlayCoordinator の構造化状態から対局画面の表示テキストを生成するプレゼンタ
 *
 * ドメイン層（src/tsume/play/）から UI テキスト整形・翻訳コンテキストを分離する。
 */
namespace TsumePlayStatusPresenter {

QString headerText(const TsumePlayCoordinator& coordinator);
QString historyText(const TsumePlayCoordinator& coordinator);
QString hintStatusText(const TsumePlayCoordinator& coordinator);
QString gameStatusText(const TsumePlayCoordinator& coordinator);
QString formatOutcomeMessage(const TsumePlayCoordinator& coordinator,
                             TsumeGameSession::Outcome outcome, int remaining);

/// 解いた時間の表記（「42秒」「3分5秒」）
QString durationText(int seconds);

} // namespace TsumePlayStatusPresenter

#endif // TSUMEPLAYSTATUSPRESENTER_H
