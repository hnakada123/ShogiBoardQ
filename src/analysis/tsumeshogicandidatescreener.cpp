/// @file tsumeshogicandidatescreener.cpp
/// @brief 外部エンジンに送る前に候補局面を内蔵探索で選別するクラスの実装

#include "tsumeshogicandidatescreener.h"

#include "tsumelocalsolver.h"
#include "tsumethreadbudget.h"

TsumeshogiCandidateScreener::Verdict TsumeshogiCandidateScreener::screen(
    const QString& sfen, int targetMoves, const Limits& limits, const std::atomic_bool& stop)
{
    // 外部エンジンでの検証と並行するため、候補選別は最大 2 本に制限する
    const TsumeThreadBudget budget(2);
    TsumeLocalSolver solver;
    return solver.screenForTarget(sfen, targetMoves, limits, stop, budget.threads());
}

TsumeshogiCandidateScreener::Batch TsumeshogiCandidateScreener::generateBatch(
    const TsumeshogiPositionGenerator::Settings& settings, int targetMoves, int count, int maxGenerated,
    const Limits& limits, const CancelFlag& cancelFlag)
{
    Batch batch;
    TsumeshogiPositionGenerator generator;
    generator.setSettings(settings);
    const std::atomic_bool localStop{false};
    const std::atomic_bool& stop = cancelFlag ? *cancelFlag : localStop;

    // バッチ全体で単一の TsumeLocalSolver（shogi::TsumeSearch と置換表）を再利用する
    const TsumeThreadBudget budget(2);
    TsumeLocalSolver solver;

    while (batch.candidates.size() < count && batch.generated < maxGenerated
           && !stop.load(std::memory_order_relaxed)) {
        const QString sfen = generator.generate();
        if (sfen.isEmpty()) continue;
        ++batch.generated;
        switch (solver.screenForTarget(sfen, targetMoves, limits, stop, budget.threads())) {
        case Verdict::Unknown:
            ++batch.unknown;
            batch.candidates.append(sfen);
            break;
        case Verdict::Candidate:
            batch.candidates.append(sfen);
            break;
        case Verdict::MultipleFirstMoves:
            ++batch.multipleFirstMoves;
            break;
        case Verdict::NotMateInTarget:
            break;
        }
    }
    return batch;
}
