/// @file gamestartoptionsbuilder.cpp
/// @brief 対局開始ダイアログの値の解釈（時間・対局者）と開始局面プリセットの実装

#include "gamestartoptionsbuilder.h"

#include <QCoreApplication>

#include "builtinengines.h"
#include "enginestrengthpreset.h"
#include "logcategories.h"
#include "positionvalidator.h"
#include "sfenutils.h"

// ============================================================
// 開始の計画
// ============================================================

std::optional<GameStartPlan> GameStartOptionsBuilder::plan(const GameStartRequest& request, QString* error)
{
    const StartGameDialogData& dlg = request.dialogData;
    const bool fromCurrent = dlg.startsFromCurrentPosition();
    RecordLine line = fromCurrent ? request.recordLine : RecordLine{};
    if (line.startSfen.isEmpty()) {
        line.startSfen = canonicalizeSfen(fromCurrent ? QString() : QString::fromLatin1(dlg.startingHandicap->sfen));
    } else {
        line.startSfen = canonicalizeSfen(line.startSfen);
    }
    line = line.upTo(qBound(0, line.currentPly, line.moveCount()));
    if (!validatePosition(line.lastSfen(), error)) return std::nullopt;

    GameStartPlan result;
    result.options = buildStartOptions(dlg);
    result.options.recordLine = line;
    result.preparation.mode = fromCurrent ? GameStartPreparation::Mode::CurrentPosition
                                          : GameStartPreparation::Mode::NewGame;
    result.preparation.rootSfen = line.startSfen;
    result.preparation.startNodeId = fromCurrent ? request.startNodeId : -1;
    result.flipBoard = needsHumanAtBottomFlip(dlg, request.bottomSide);
    result.consecutiveGames = dlg.consecutiveGames;
    result.switchTurnEachGame = dlg.isSwitchTurnEachGame;
    return result;
}

bool GameStartOptionsBuilder::validatePosition(const QString& sfen, QString* whyNot)
{
    // 駒箱に入っている王・玉は通常対局の盤上の玉として数えない。
    // 局面編集や詰将棋用の片玉局面は許可し、通常対局の開始時だけ検証する。
    const std::optional<Position> position = Position::fromSfen(canonicalizeSfen(sfen));
    const int blackKings = position ? position->countOnBoard(makePiece(Turn::Black, PieceKind::King)) : 0;
    const int whiteKings = position ? position->countOnBoard(makePiece(Turn::White, PieceKind::King)) : 0;
    const auto localized = [](const char* text) { return QCoreApplication::translate("GameStartOptionsBuilder", text); };
    QString reason;
    if (blackKings != 1 || whiteKings != 1) {
        reason = localized(QT_TRANSLATE_NOOP("GameStartOptionsBuilder",
                                             "通常の対局には、先手と後手の王・玉を盤上に1枚ずつ配置してください。\n"
                                             "現在の枚数：先手 %1枚、後手 %2枚"))
                     .arg(blackKings).arg(whiteKings);
    } else {
        using Problem = PositionValidator::Problem;
        switch (PositionValidator::check(*position).problem) {
        case Problem::None: return true;
        case Problem::PieceCountOver:
            reason = localized(QT_TRANSLATE_NOOP("GameStartOptionsBuilder", "駒の数が上限を超えています（盤と駒台の合計）。"));
            break;
        case Problem::OpponentInCheck:
            reason = localized(QT_TRANSLATE_NOOP("GameStartOptionsBuilder", "手番でない側の玉に王手がかかっています。"));
            break;
        case Problem::DuplicatedKing:
        case Problem::NoKing: break;  // 玉の枚数は上で確かめた
        }
    }
    if (whyNot) {
        *whyNot = localized(QT_TRANSLATE_NOOP("GameStartOptionsBuilder",
                                              "対局を開始できません。\n%1\n「編集」→「局面編集開始」で配置を修正してください。"))
                      .arg(reason);
    }
    return false;
}

// ============================================================
// TimeControl 構築
// ============================================================

MatchTimeSettings GameStartOptionsBuilder::buildTimeSettings(const StartGameDialogData& data)
{
    TimeControl rules;
    rules.black = data.players[0].time;
    rules.white = data.players[1].time;

    MatchTimeSettings tc;
    tc.loseOnTimeout = data.isLoseOnTimeout;
    tc.rules = rules.normalized();

    qCDebug(lcGame).noquote()
        << "buildTimeSettings:"
        << " limited=" << !tc.rules.isUnlimited()

        << " P1{base=" << tc.rules.black.mainMs << " byo=" << tc.rules.black.byoyomiMs << " inc=" << tc.rules.black.incrementMs << "}"
        << " P2{base=" << tc.rules.white.mainMs << " byo=" << tc.rules.white.byoyomiMs << " inc=" << tc.rules.white.incrementMs << "}";

    return tc;
}

// ============================================================
// 対局者
// ============================================================

MatchPlayers GameStartOptionsBuilder::playersFromDialog(const StartGameDialogData& data)
{
    MatchPlayers players;
    for (std::size_t i = 0; i < data.players.size(); ++i) {
        const PlayerChoice& choice = data.players[i];
        MatchPlayers::Seat& seat = players.seats[i];
        seat.engine = choice.isEngine();
        seat.humanName = choice.humanName;
        if (choice.isEngine()) {
            QString display = BuiltinEngines::displayName(choice.engine);
            const QString strength = EngineStrengthPreset::shortLabelForEngine(choice.strengthPreset, choice.engine.name);
            if (!strength.isEmpty()) {
                display = QCoreApplication::translate("GameStartOptionsBuilder", "%1（%2）").arg(display, strength);
            }
            seat.engineName = display;
        }
    }
    return players;
}

// ============================================================
// SFEN 正規化
// ============================================================

QString GameStartOptionsBuilder::canonicalizeSfen(const QString& sfen)
{
    // 局面の文字列（"startpos"・"sfen ..."・SFEN）の読み方は UsiPosition::sfenOf の1つ。空なら平手
    const QString canonical = UsiPosition::sfenOf(sfen);
    return canonical.isEmpty() ? SfenUtils::hirateSfen() : canonical;
}

// ============================================================
// 開始の設定
// ============================================================

namespace {

/// 段級位を選んだエンジンは答えが早いので、人間が相手なら1〜3秒の間を置いて指す
EngineMoveDelay moveDelayFor(const PlayerChoice& engine, const PlayerChoice& opponent)
{
    constexpr EngineMoveDelay kLimitedStrength{1000, 3000};
    const EngineStrengthPreset::Capability cap = EngineStrengthPreset::inspectEngine(engine.engine.name);
    return opponent.isHuman() && EngineStrengthPreset::parseDanKyuValue(engine.strengthPreset, cap)
        ? kLimitedStrength : EngineMoveDelay{};
}

} // namespace

MatchStartOptions GameStartOptionsBuilder::buildStartOptions(const StartGameDialogData& dlg)
{
    MatchStartOptions opt;
    opt.players = playersFromDialog(dlg);
    opt.time = buildTimeSettings(dlg);
    // 定跡を使えるのはエンジンの対局者だけ（定跡そのものは対局を始める側が写して渡す）
    for (std::size_t i = 0; i < dlg.players.size(); ++i) {
        const PlayerChoice& choice = dlg.players[i];
        if (choice.isEngine()) {
            opt.engines[i] = {choice.engine.path,
                              choice.joseki.normalized(),
                              choice.engine.name,
                              EngineStrengthPreset::sessionOptionsForEngine(choice.strengthPreset, choice.engine.name),
                              moveDelayFor(choice, dlg.players[1 - i])};
        }
    }
    opt.maxMoves = dlg.maxMoves;
    opt.jishogiRule = dlg.jishogiRule;
    opt.hideThinking = dlg.hideThinking && opt.players.hasHuman() && opt.players.hasEngine();
    opt.autoSave.enabled = dlg.autoSaveKifu;
    opt.autoSave.dir = dlg.kifuSaveDir;
    // 形式は既定（MatchAutoSave::extension。ローカル対局では選ばない）
    return opt;
}

bool GameStartOptionsBuilder::needsHumanAtBottomFlip(const StartGameDialogData& dlg, Turn bottomSide)
{
    // 人間とエンジンの対局だけが対象（人間同士・エンジン同士はそのまま）
    if (!dlg.isShowHumanInFront || dlg.players[0].isHuman() == dlg.players[1].isHuman()) return false;
    const Turn humanSide = dlg.players[0].isHuman() ? Turn::Black : Turn::White;
    return humanSide != bottomSide;
}
