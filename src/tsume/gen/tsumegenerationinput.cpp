/// @file tsumegenerationinput.cpp
/// @brief 詰将棋生成の入力ファイルの読み込みと検査の実装

#include "tsumegenerationinput.h"

#include "tsumelineio.h"

#include <algorithm>
#include <utility>

namespace {

using namespace TsumeGenerationInput;

/// 素材にできる手順付きの行か（詰将棋は攻方の手で終わるので、手の数は奇数）
bool hasSolution(const QString& line)
{
    const auto parsed = TsumeLineIo::parseSfenMovesLine(line);
    return parsed && parsed->hasMoves && parsed->pv.size() % 2 == 1;
}

std::optional<Problem> readFile(File file, const QString& path, bool needsSolutions, QStringList& out)
{
    if (path.isEmpty()) return std::nullopt;
    QString error;
    std::optional<QStringList> lines = TsumeLineIo::readInputLines(path, &error);
    if (!lines) return Problem{file, Problem::Kind::Unreadable, error};
    if (needsSolutions && std::none_of(lines->cbegin(), lines->cend(), hasSolution)) {
        return Problem{file, Problem::Kind::NoSolutions, {}};
    }
    out = std::move(*lines);
    return std::nullopt;
}

} // namespace

std::optional<Problem> TsumeGenerationInput::read(const Paths& paths, SeedRule seedRule, Lines& lines)
{
    Lines read;
    if (auto problem = readFile(File::Seed, paths.seed, seedRule == SeedRule::WithSolutions, read.seeds)) return problem;
    if (auto problem = readFile(File::Donor, paths.donor, true, read.donors)) return problem;
    if (auto problem = readFile(File::Exclude, paths.exclude, false, read.excludes)) return problem;
    lines = std::move(read);
    return std::nullopt;
}
