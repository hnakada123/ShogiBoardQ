#ifndef COACHINGJSON_H
#define COACHINGJSON_H

/// @file coachingjson.h
/// @brief 指導対局・盤面効果・局面検証の JSON 表現（CLI と自動化 API で共通）

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include "moveeffects.h"
#include "coachsnapshot.h"
#include "movelesson.h"
#include "shogiposition.h"
#include "usiscore.h"

namespace CoachingJson {

/// 手番の文字（"b" / "w"）
QString turnText(Turn turn);

/// 持ち駒の枚数マップ（"R","B","G","S","N","L","P" -> 枚数。0 の駒種は省く）
QJsonObject handCounts(const Position& position, Turn side);

/// MoveEffects の構造化 JSON（言語非依存のマス USI・駒 SFEN 表記）
QJsonObject effects(const MoveEffects& effect);

/// MoveLesson の構造化 JSON（盤面効果・検証済み手順・取った駒集計・解説テキスト）
QJsonObject lesson(const MoveLesson& lesson);

/// ヒント段階に応じた構造化 JSON（ネタバレ防止のため level ごとに返す項目を制限する）
/// level=1: 注目点・テーマのみ、level=2: 動かす駒まで、level=3: 行き先・候補手まで
QJsonObject hint(const MoveLesson& lesson, int level);

/// UsiScore の JSON（score_cp / score_mate / bound。未設定は空オブジェクト）
QJsonObject score(const UsiScore& value);

/// CoachSnapshot の JSON（自動化 API coach.context 用。ヒント段階では未開示の答えを含めない）
QJsonObject context(const CoachSnapshot& snapshot);

/// 局面と任意手順の合法性検証・盤面駒一覧・見取り図・合法手一覧の JSON。
/// 不正な手があれば error に理由を入れて空オブジェクトを返す。
QJsonObject inspectPosition(const Position& start, const QStringList& appliedMoves,
                            bool includeLegalMoves, QString* error = nullptr);

} // namespace CoachingJson

#endif // COACHINGJSON_H
