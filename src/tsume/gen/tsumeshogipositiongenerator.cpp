/// @file tsumeshogipositiongenerator.cpp
/// @brief ランダム詰将棋候補局面生成クラスの実装

#include "tsumeshogipositiongenerator.h"
#include "piecerules.h"
#include "shogitypes.h"
#include "tsumepositionops.h"

#include <QRandomGenerator>
#include <array>
#include <position.h>
#include <types.h>

namespace {

constexpr int kPlacedKindCount = static_cast<int>(PieceKind::King);

int squareOf(int file, int rank) noexcept
{
    return shogi::make_square(rank, 8 - file);
}

PieceKind randomPieceKind()
{
    return static_cast<PieceKind>(QRandomGenerator::global()->bounded(kPlacedKindCount));
}

bool needsPromotion(PieceKind kind, int rank, bool isAttacker)
{
    return shogi::must_promote(TsumePositionOps::toHayanagiPieceKind(kind),
                               isAttacker ? shogi::Color::Black : shogi::Color::White, rank);
}

struct PositionBuilder {
    shogi::Position pos;
    std::array<int, kPlacedKindCount> usedCounts{};

    PositionBuilder()
    {
        pos.clear_board();
        pos.set_side_to_move(shogi::Color::Black);
    }

    bool isOccupied(int file, int rank) const
    {
        return !shogi::is_empty(pos.piece_at(squareOf(file, rank)));
    }

    bool hasUnpromotedPawnInFile(int file, bool isAttacker) const
    {
        return pos.has_pawn_on_file(isAttacker ? shogi::Color::Black : shogi::Color::White, 8 - file);
    }

    void placeOnBoard(int file, int rank, shogi::Color side, shogi::PieceType type)
    {
        Q_ASSERT(file >= 0 && file <= 8 && rank >= 0 && rank <= 8);
        Q_ASSERT(!isOccupied(file, rank));
        pos.set_piece(squareOf(file, rank), side, type);
    }

    bool hasRemainingPiece(PieceKind kind) const
    {
        return usedCounts[static_cast<std::size_t>(kind)] < PieceRules::setCount(kind);
    }

    void usePiece(PieceKind kind)
    {
        usedCounts[static_cast<std::size_t>(kind)]++;
    }

    void addToAttackerHand(PieceKind kind)
    {
        const shogi::PieceType pt = TsumePositionOps::toHayanagiPieceKind(kind);
        pos.set_hand_count(shogi::Color::Black, pt, pos.hand_count(shogi::Color::Black, pt) + 1);
        usePiece(kind);
    }

    QString buildSfen(bool addRemainingToDefenderHand)
    {
        if (addRemainingToDefenderHand) {
            for (int index = 0; index < kPlacedKindCount; ++index) {
                const PieceKind kind = static_cast<PieceKind>(index);
                const int remaining = PieceRules::setCount(kind) - usedCounts[static_cast<std::size_t>(index)];
                if (remaining > 0) {
                    const shogi::PieceType pt = TsumePositionOps::toHayanagiPieceKind(kind);
                    pos.set_hand_count(shogi::Color::White, pt, remaining);
                }
            }
        }
        pos.set_side_to_move(shogi::Color::Black);
        return TsumePositionOps::toSfenMoveOne(pos);
    }
};

} // namespace

void TsumeshogiPositionGenerator::setSettings(const Settings& s)
{
    m_settings = s;
}

QString TsumeshogiPositionGenerator::generate()
{
    // 王手がかかっていない局面が生成されるまでリトライ
    constexpr int kMaxRetries = 100;
    for (int retry = 0; retry < kMaxRetries; ++retry) {
        const QString sfen = generateOnce();
        if (!sfen.isEmpty()) {
            return sfen;
        }
    }
    // リトライ上限到達 → 最後の生成結果を無条件で返す
    return generateOnce();
}

QString TsumeshogiPositionGenerator::generateOnce() const
{
    PositionBuilder b;
    auto* rng = QRandomGenerator::global();

    // 1. 後手の玉をランダム配置
    const int kingFile = rng->bounded(9);  // 0-8
    const int kingRank = rng->bounded(9);  // 0-8
    b.placeOnBoard(kingFile, kingRank, shogi::Color::White, shogi::PieceType::King);

    // 2. 攻め駒をランダム配置
    const int numAttack = rng->bounded(1, m_settings.maxAttackPieces + 1);
    for (int i = 0; i < numAttack; ++i) {
        // 使用可能な駒種を選択
        PieceKind kind = randomPieceKind();
        if (!b.hasRemainingPiece(kind)) {
            // 使用上限に達した場合、別の駒種を探す
            bool found = false;
            for (int j = 0; j < kPlacedKindCount; ++j) {
                kind = static_cast<PieceKind>(j);
                if (b.hasRemainingPiece(kind)) {
                    found = true;
                    break;
                }
            }
            if (!found) break;  // 全駒種使い切り
        }

        // 盤上(70%) vs 持駒(30%)
        const bool onBoard = rng->bounded(100) < 70;

        if (onBoard) {
            // 玉周辺 attackRange マス以内にランダム配置
            bool placed = false;
            for (int attempt = 0; attempt < 50; ++attempt) {
                const int df = rng->bounded(2 * m_settings.attackRange + 1) - m_settings.attackRange;
                const int dr = rng->bounded(2 * m_settings.attackRange + 1) - m_settings.attackRange;
                const int f = kingFile + df;
                const int r = kingRank + dr;
                if (f < 0 || f > 8 || r < 0 || r > 8) continue;
                if (b.isOccupied(f, r)) continue;

                // 段制約チェック → 成駒に変換 or 再配置
                const shogi::PieceType basePt = TsumePositionOps::toHayanagiPieceKind(kind);
                const bool canPromote = shogi::can_promote(basePt);
                bool promote = false;
                if (needsPromotion(kind, r, true)) {
                    if (canPromote) {
                        promote = true;
                    } else {
                        continue;  // 金は成れないので再試行
                    }
                } else {
                    // ランダムに成る(盤上駒の30%)
                    if (canPromote && rng->bounded(100) < 30) {
                        promote = true;
                    }
                }

                // 二歩回避: 同じ筋に不成の歩があれば別のマスを試す
                if (kind == PieceKind::Pawn && !promote && b.hasUnpromotedPawnInFile(f, true)) {
                    continue;
                }

                b.placeOnBoard(f, r, shogi::Color::Black, promote ? shogi::promote(basePt) : basePt);
                b.usePiece(kind);
                placed = true;
                break;
            }
            if (!placed) {
                // 盤上配置失敗 → 持駒に入れる
                b.addToAttackerHand(kind);
            }
        } else {
            // 持駒に追加（成駒は不可なので生駒として）
            b.addToAttackerHand(kind);
        }
    }

    // 3. 守り駒をランダム配置（玉以外の後手駒）
    const int numDefend = rng->bounded(m_settings.maxDefendPieces + 1);
    for (int i = 0; i < numDefend; ++i) {
        PieceKind kind = randomPieceKind();
        if (!b.hasRemainingPiece(kind)) {
            bool found = false;
            for (int j = 0; j < kPlacedKindCount; ++j) {
                kind = static_cast<PieceKind>(j);
                if (b.hasRemainingPiece(kind)) {
                    found = true;
                    break;
                }
            }
            if (!found) break;
        }

        // 玉周辺に後手駒として配置
        for (int attempt = 0; attempt < 50; ++attempt) {
            const int df = rng->bounded(5) - 2;
            const int dr = rng->bounded(5) - 2;
            const int f = kingFile + df;
            const int r = kingRank + dr;
            if (f < 0 || f > 8 || r < 0 || r > 8) continue;
            if (b.isOccupied(f, r)) continue;

            const shogi::PieceType basePt = TsumePositionOps::toHayanagiPieceKind(kind);
            bool promote = false;
            if (needsPromotion(kind, r, false)) {
                if (shogi::can_promote(basePt)) {
                    promote = true;
                } else {
                    continue;
                }
            }

            // 二歩回避: 同じ筋に不成の歩があれば別のマスを試す
            if (kind == PieceKind::Pawn && !promote && b.hasUnpromotedPawnInFile(f, false)) {
                continue;
            }

            b.placeOnBoard(f, r, shogi::Color::White, promote ? shogi::promote(basePt) : basePt);
            b.usePiece(kind);
            break;
        }
    }

    // 4. 後手玉に王手がかかっていないか検証
    if (b.pos.is_in_check(shogi::Color::White)) {
        return QString();  // 空文字列 → リトライ
    }

    return b.buildSfen(m_settings.addRemainingToDefenderHand);
}

bool TsumeshogiPositionGenerator::isDefenderKingInCheck(const QString& sfen)
{
    shogi::Position pos;
    if (!pos.set_sfen(sfen.toStdString(), true)) return false;
    return pos.find_king(shogi::Color::White) >= 0 && pos.is_in_check(shogi::Color::White);
}

QStringList TsumeshogiPositionGenerator::generateBatch(
    const Settings& settings, int count, const CancelFlag& cancelFlag)
{
    QStringList result;
    result.reserve(count);

    TsumeshogiPositionGenerator generator;
    generator.setSettings(settings);

    for (int i = 0; i < count; ++i) {
        if (cancelFlag && cancelFlag->load()) break;

        const QString sfen = generator.generate();
        if (!sfen.isEmpty()) {
            result.append(sfen);
        }
    }
    return result;
}
