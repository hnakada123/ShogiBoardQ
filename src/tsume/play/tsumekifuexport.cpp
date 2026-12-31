#include "tsumekifuexport.h"

#include "enginemovevalidator.h"
#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifuexport.h"
#include "moverecord.h"

#include <QHash>

namespace {
/// 局面の手番の側に王手がかかっており指せる手が無い（詰将棋の手順の終わりでは詰み）
bool noLegalMove(const Position& position)
{
    EngineMoveValidator::Context ctx = EngineMoveValidator::load(position);
    return EngineMoveValidator::checkCount(ctx) > 0 && !EngineMoveValidator::hasLegalMove(ctx);
}

KifuBranchNode* findMatchingMoveChild(const KifuBranchNode* parent, const UsiMove& move)
{
    for (int i = 0; i < parent->childCount(); ++i) {
        KifuBranchNode* child = parent->childAt(i);
        if (child && child->isActualMove() && child->move().move == move) return child;
    }
    return nullptr;
}

bool hasCheckmateChild(const KifuBranchNode* parent)
{
    for (int i = 0; i < parent->childCount(); ++i) {
        const KifuBranchNode* child = parent->childAt(i);
        if (child && child->terminalType() == TerminalType::Checkmate) return true;
    }
    return false;
}

QString prefixKey(const QStringList& moves, qsizetype count)
{
    QString key;
    for (qsizetype i = 0; i < count; ++i) {
        if (i > 0) key += QLatin1Char(' ');
        key += moves.at(i);
    }
    return key;
}

/// 複数手順にまたがる共有プレフィックス上の最初の非空コメントを事前収集する
QHash<QString, QString> collectFirstComments(const QList<TsumeKifuExport::Line>& lines)
{
    QHash<QString, QString> comments;
    for (const auto& line : lines) {
        if (line.comment.isEmpty() || line.commentPly < 0 || line.commentPly >= line.moves.size()) continue;
        const QString key = prefixKey(line.moves, line.commentPly + 1);
        if (!comments.contains(key)) comments.insert(key, line.comment);
    }
    return comments;
}

/// 既存ツリーをたどり、分岐点以降のみ Position::fromSfen + MoveRecord::play で追加する
void addLine(KifuBranchTree& tree, const QString& startSfen, const TsumeKifuExport::Line& line,
             const QHash<QString, QString>& comments)
{
    if (line.moves.isEmpty()) return;
    KifuBranchNode* node = tree.root();
    BoardSquare previousTo;
    qsizetype index = 0;
    QString currentPrefix;

    for (; index < line.moves.size(); ++index) {
        const std::optional<UsiMove> move = UsiMove::parse(line.moves.at(index));
        if (!move) return;
        KifuBranchNode* child = findMatchingMoveChild(node, *move);
        if (!child) break;
        if (!currentPrefix.isEmpty()) currentPrefix += QLatin1Char(' ');
        currentPrefix += line.moves.at(index);
        previousTo = move->to;
        node = child;
    }

    if (index == line.moves.size()) {
        if (hasCheckmateChild(node)) return;
        const std::optional<Position> terminalPos = Position::fromSfen(node->sfen());
        if (!terminalPos || !noLegalMove(*terminalPos)) return;
        RecordEntry ending = RecordEntry::ending(TerminalType::Checkmate, terminalPos->sideToMove());
        ending.sfen = terminalPos->toSfen();
        tree.addRecord(node, ending);
        return;
    }

    const QString branchSfen = (node == tree.root()) ? startSfen : node->sfen();
    std::optional<Position> position = Position::fromSfen(branchSfen);
    if (!position) return;

    for (; index < line.moves.size(); ++index) {
        const std::optional<UsiMove> move = UsiMove::parse(line.moves.at(index));
        if (!move) return;
        std::optional<RecordEntry> entry = MoveRecord::play(*position, *move, previousTo);
        if (!entry) return;
        if (!currentPrefix.isEmpty()) currentPrefix += QLatin1Char(' ');
        currentPrefix += line.moves.at(index);
        const auto commentIt = comments.constFind(currentPrefix);
        if (commentIt != comments.cend()) entry->comment = *commentIt;
        previousTo = move->to;
        node = tree.addRecord(node, *entry);
        if (!node) return;
    }

    if (!noLegalMove(*position) || hasCheckmateChild(node)) return;
    RecordEntry ending = RecordEntry::ending(TerminalType::Checkmate, position->sideToMove());
    ending.sfen = position->toSfen();
    tree.addRecord(node, ending);
}
} // namespace

TsumeKifuExport::Record::Record(const QString& startSfen, const QList<Line>& lines,
                                const QList<KifGameInfoItem>& gameInfo)
    : m_tree(std::make_unique<KifuBranchTree>())
{
    m_tree->setRootSfen(startSfen);
    m_tree->beginBatchUpdate();
    if (Position::fromSfen(startSfen)) {
        const QHash<QString, QString> comments = collectFirstComments(lines);
        for (const Line& line : lines) addLine(*m_tree, startSfen, line, comments);
    }
    m_tree->endBatchUpdate();
    m_metadata.gameInfoItems = gameInfo;
    m_metadata.startSfen = startSfen;
}

TsumeKifuExport::Record::~Record() = default;
TsumeKifuExport::Record::Record(Record&&) noexcept = default;
TsumeKifuExport::Record& TsumeKifuExport::Record::operator=(Record&&) noexcept = default;

QStringList TsumeKifuExport::Record::lines(KifuFormat format, KifuEncoding encoding) const
{
    KifuExportMetadata metadata = m_metadata;
    metadata.encoding = encoding;
    return KifuExport::lines(*m_tree, metadata, format);
}

KifuExport::Loss TsumeKifuExport::Record::lossIn(KifuFormat format) const
{
    return KifuExport::lossIn(*m_tree, m_metadata.gameInfoItems, format);
}
