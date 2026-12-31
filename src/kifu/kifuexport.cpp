/// @file kifuexport.cpp
/// @brief 棋譜の書き出し（形式ごとの書き出し関数の表）の実装

#include "kifuexport.h"

#include "kifubranchnode.h"
#include "kifubranchtree.h"
#include "kifudocument.h"
#include "kifuformatregistry.h"

namespace {

/// node と、その下のすべてのノード（変化を含む）。手数の深さまで再帰しないように明示のスタックでたどる
QList<KifuBranchNode*> subtreeOf(KifuBranchNode* node)
{
    QList<KifuBranchNode*> nodes;
    QList<KifuBranchNode*> pending{node};
    while (!pending.isEmpty()) {
        KifuBranchNode* current = pending.takeLast();
        if (!current) continue;
        nodes.append(current);
        pending.append(current->children());
    }
    return nodes;
}

} // namespace

namespace KifuExport {

KifuExportMetadata metadataOf(const KifuDocument& document)
{
    KifuExportMetadata metadata;
    metadata.gameInfoItems = document.header();
    metadata.startSfen = document.startSfen();
    return metadata;
}

QStringList lines(const KifuBranchTree& tree, const KifuExportMetadata& metadata, KifuFormat format)
{
    const KifuFormatRegistry::Exporter exporter = KifuFormatRegistry::codecFor(format).exporter;
    return exporter ? exporter(tree, metadata) : QStringList{};
}

QStringList lines(const KifuDocument& document, KifuFormat format, KifuEncoding encoding)
{
    KifuExportMetadata metadata = metadataOf(document);
    metadata.encoding = encoding;
    return lines(*document.tree(), metadata, format);
}

Capabilities capabilities(KifuFormat format)
{
    return KifuFormats::descriptor(format).exportCapabilities;
}

bool writesTerminal(KifuFormat format, TerminalType type)
{
    return KifuFormatRegistry::codecFor(format).writesTerminal(type);
}

Loss lossIn(const KifuBranchTree& tree, const QList<KifGameInfoItem>& gameInfo, KifuFormat format)
{
    const Capabilities can = capabilities(format);
    Loss loss;
    loss.variations = !can.variations && tree.lineCount() > 1;
    loss.gameInfo = KifuFormatRegistry::codecFor(format).lostGameInfo(gameInfo);

    const QList<KifuBranchNode*> nodes = can.variations ? subtreeOf(tree.root()) : tree.mainLine();
    for (const KifuBranchNode* node : std::as_const(nodes)) {
        if (!can.times && node->time().isRecorded()) loss.times = true;
        if (!can.comments && !node->comment().trimmed().isEmpty()) loss.comments = true;
        if (!can.bookmarks && !node->bookmark().trimmed().isEmpty()) loss.bookmarks = true;
        if (node->isTerminal() && !writesTerminal(format, node->terminalType())
            && !loss.terminals.contains(node->terminalType())) {
            loss.terminals.append(node->terminalType());
        }
    }
    return loss;
}

Loss lossIn(const KifuDocument& document, KifuFormat format)
{
    return lossIn(*document.tree(), document.header(), format);
}

} // namespace KifuExport
