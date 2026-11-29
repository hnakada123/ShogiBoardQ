#include "tsumekifuexport.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifuexport.h"
#include "moverecord.h"
#include "position.h"

namespace {
/// 局面の手番の側に指せる手が無い（詰将棋の手順の終わりでは詰み）
bool noLegalMove(const Position& position)
{
    shogi::Position board;
    return board.set_sfen(position.toSfen().toStdString(), true) && !board.has_legal_move();
}

/// 手順 line を tree の根からたどり、無い手を足す
void addLine(KifuBranchTree& tree, const QString& startSfen, const TsumeKifuExport::Line& line)
{
    std::optional<Position> position = Position::fromSfen(startSfen);
    if (!position || line.moves.isEmpty()) return;
    KifuBranchNode* node = tree.root();
    BoardSquare previousTo;
    for (qsizetype index = 0; index < line.moves.size(); ++index) {
        const std::optional<UsiMove> move = UsiMove::parse(line.moves.at(index));
        if (!move) return;
        std::optional<RecordEntry> entry = MoveRecord::play(*position, *move, previousTo);
        if (!entry) return;
        previousTo = move->to;
        KifuBranchNode* child = tree.findMatchingChild(node, *entry);
        if (!child) {
            if (index == line.commentPly) entry->comment = line.comment;
            child = tree.addRecord(node, *entry);
        }
        node = child;
    }
    if (!noLegalMove(*position)) return;
    RecordEntry ending = RecordEntry::ending(TerminalType::Checkmate, position->sideToMove());
    ending.sfen = position->toSfen();
    if (!tree.findMatchingChild(node, ending)) tree.addRecord(node, ending);
}
} // namespace

QStringList TsumeKifuExport::kifLines(const QString& startSfen, const QList<Line>& lines,
                                      const QList<KifGameInfoItem>& gameInfo)
{
    KifuBranchTree tree;
    tree.setRootSfen(startSfen);
    tree.beginBatchUpdate();
    for (const Line& line : lines) addLine(tree, startSfen, line);
    tree.endBatchUpdate();
    KifuExportMetadata metadata;
    metadata.gameInfoItems = gameInfo;
    metadata.startSfen = startSfen;
    return KifuExport::lines(tree, metadata, KifuFormat::Kif);
}
