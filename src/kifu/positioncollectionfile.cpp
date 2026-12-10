/// @file positioncollectionfile.cpp
/// @brief 局面集ファイル（1行1局面）の読み取りの実装

#include "positioncollectionfile.h"

#include "boundedfile.h"
#include "enginemovevalidator.h"
#include "positionvalidator.h"
#include "sfenvalidator.h"
#include "usimove.h"
#include "usiposition.h"

#include <QCoreApplication>
#include <QFileInfo>

namespace PositionCollectionFile {
namespace {

constexpr qsizetype kMaxPlayedMovesPerLine = 10'000;
constexpr qsizetype kMaxPlayedMovesTotal = 2'000'000;

enum class LineKind { Skipped, Position, Invalid };

bool startsWithPlayedPrefix(QStringView trimmedView)
{
    const auto firstWordEnd = [&]() {
        qsizetype i = 0;
        while (i < trimmedView.size() && !trimmedView.at(i).isSpace()) ++i;
        return i;
    }();
    const QStringView first = trimmedView.first(firstWordEnd);
    return first.compare(QLatin1String("position"), Qt::CaseInsensitive) == 0
           || first.compare(QLatin1String("startpos"), Qt::CaseInsensitive) == 0;
}

LineKind parseLineCore(QStringView rawView, int lineNumber, Line* outLine, SfenValidation* outValidation)
{
    QStringView trimmedView = rawView.trimmed();
    if (trimmedView.startsWith(QChar(0xfeff))) trimmedView = trimmedView.sliced(1).trimmed();
    if (trimmedView.isEmpty() || trimmedView.startsWith(QLatin1Char('#'))) return LineKind::Skipped;

    // 語の分け方は position コマンドと同じ（UsiPosition::split。"sfen"・"moves"・手数の欄は省ける）
    // position / startpos 行は再生手数を 10,000 手上限、SFEN 参考手順行は kMaxReferenceMoves 上限で打ち切る（H6）
    const qsizetype moveLimit = startsWithPlayedPrefix(trimmedView) ? kMaxPlayedMovesPerLine : kMaxReferenceMoves;
    const std::optional<UsiPosition::Words> words = UsiPosition::split(trimmedView, moveLimit);
    if (!words || words->movesTruncated) return LineKind::Invalid;

    Line result;
    result.lineNumber = lineNumber;
    result.startSfen = words->completeStart();
    // position コマンドの行と startpos の行の手は指した後の局面、SFEN だけの行の手は参考手順
    result.movesPlayed = words->positionCommand || words->startpos;
    result.moves = words->moves;
    for (const QString& move : std::as_const(result.moves)) {
        if (!UsiMove::isExact(move)) return LineKind::Invalid;
    }

    SfenValidation validation = SfenValidator::validate(result.startSfen);
    if (!validation.valid || !validation.position) return LineKind::Invalid;

    if (outValidation) *outValidation = std::move(validation);
    if (outLine) *outLine = std::move(result);
    return LineKind::Position;
}

template <typename Visitor>
qsizetype forEachLineView(const QString& text, Visitor&& visitor)
{
    const QStringView view(text);
    qsizetype pos = 0;
    qsizetype lineIndex = 0;
    while (true) {
        if (lineIndex >= kMaxLines) {
            qsizetype remaining = 1;
            qsizetype scan = pos;
            while (true) {
                const qsizetype nl = view.indexOf(QLatin1Char('\n'), scan);
                if (nl < 0) break;
                ++remaining;
                scan = nl + 1;
            }
            return remaining;
        }
        const qsizetype nl = view.indexOf(QLatin1Char('\n'), pos);
        const QStringView slice = (nl < 0) ? view.sliced(pos) : view.sliced(pos, nl - pos);
        visitor(slice, static_cast<int>(lineIndex + 1));
        ++lineIndex;
        if (nl < 0) break;
        pos = nl + 1;
    }
    return 0;
}

} // namespace

Contents parse(const QString& text)
{
    Contents contents;
    contents.unreadLines = forEachLineView(text, [&contents](QStringView raw, int lineNumber) {
        Line line;
        switch (parseLineCore(raw, lineNumber, &line, nullptr)) {
        case LineKind::Skipped: break;
        case LineKind::Position: contents.lines.append(std::move(line)); break;
        case LineKind::Invalid: contents.invalidLines.append(lineNumber); break;
        }
    });
    return contents;
}

ParsedContents parseWithPositions(const QString& text, const std::atomic_bool* cancel)
{
    ParsedContents contents;
    qsizetype storedReferenceMoves = 0;
    qsizetype playedMovesTotal = 0;
    contents.unreadLines = forEachLineView(text, [&contents, &storedReferenceMoves, &playedMovesTotal, cancel](
                                                     QStringView raw, int lineNumber) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return;
        Line line;
        SfenValidation validation;
        switch (parseLineCore(raw, lineNumber, &line, &validation)) {
        case LineKind::Skipped:
            return;
        case LineKind::Invalid:
            contents.invalidLines.append(lineNumber);
            return;
        case LineKind::Position:
            break;
        }

        ParsedLine parsed;
        parsed.line = std::move(line);
        if (parsed.line.movesPlayed && !parsed.line.moves.isEmpty()) {
            bool ok = true;
            if (playedMovesTotal > kMaxPlayedMovesTotal - parsed.line.moves.size()) {
                ok = false;
            } else {
                playedMovesTotal += parsed.line.moves.size();
                EngineMoveValidator::Context ctx = EngineMoveValidator::load(*validation.position);
                qsizetype step = 0;
                for (const QString& moveStr : std::as_const(parsed.line.moves)) {
                    if ((++step & 0xFF) == 0 && cancel && cancel->load(std::memory_order_relaxed)) {
                        ok = false;
                        break;
                    }
                    const std::optional<UsiMove> mv = UsiMove::parse(moveStr);
                    if (!mv || !EngineMoveValidator::applyIfLegal(ctx, *mv)) {
                        ok = false;
                        break;
                    }
                }
                if (ok) {
                    Position pos = EngineMoveValidator::toPosition(ctx);
                    const PositionValidator::Report report = PositionValidator::check(pos);
                    parsed.positionValid = report.isValid();
                    parsed.blackKing = report.blackKing;
                    parsed.whiteKing = report.whiteKing;
                    parsed.resolvedSfen = pos.toSfen();
                    parsed.position = std::move(pos);
                }
            }
            // 指した後の局面は resolvedSfen にある（clear() は確保した容量を手放さないので、空の一覧を入れる）
            parsed.line.moves = QStringList();
        } else {
            parsed.positionValid = true;
            parsed.blackKing = validation.blackKing;
            parsed.whiteKing = validation.whiteKing;
            // 書かれた文字のままでなく正規化した SFEN を渡す（詰将棋の判定器は、書き方の揺れを読まないことがある）
            parsed.resolvedSfen = validation.normalizedSfen.isEmpty() ? parsed.line.startSfen
                                                                      : validation.normalizedSfen;
            parsed.position = std::move(*validation.position);
            parsed.referenceMoveCount = static_cast<int>(parsed.line.moves.size());
            if (storedReferenceMoves + parsed.line.moves.size() > kMaxReferenceMoves) {
                parsed.line.moves = QStringList();
            } else {
                storedReferenceMoves += parsed.line.moves.size();
            }
        }
        contents.lines.append(std::move(parsed));
    });
    return contents;
}

File readFile(const QString& path)
{
    File file;
    const qint64 limit = BoundedFile::kMaxCollectionBytes;
    const QString name = QFileInfo(path).fileName();
    switch (BoundedFile::read(path, limit, file.bytes)) {
    case BoundedFile::Result::Ok:
        file.ok = true;
        file.text = QString::fromUtf8(file.bytes);
        break;
    case BoundedFile::Result::OpenFailed:
        file.error = QCoreApplication::translate("PositionCollectionFile", "ファイルを開けませんでした: %1").arg(name);
        break;
    case BoundedFile::Result::NotRegularFile:
        file.error = QCoreApplication::translate("PositionCollectionFile", "通常のファイルではありません: %1").arg(name);
        break;
    case BoundedFile::Result::TooLarge:
        file.error = QCoreApplication::translate("PositionCollectionFile", "ファイルが大きすぎます（%1 MB まで）: %2")
                         .arg(limit / (1024 * 1024))
                         .arg(name);
        break;
    }
    return file;
}

QString fileFilter()
{
    return QCoreApplication::translate("PositionCollectionFile", "局面集 (*.txt *.sfen *.usi);;すべてのファイル (*)");
}

QString Line::position() const
{
    if (!movesPlayed || moves.isEmpty()) return SfenValidator::validate(startSfen).normalizedSfen;
    return SfenValidator::applyUsiMoves(startSfen, moves);
}

} // namespace PositionCollectionFile
