/// @file kifurecordsnapshot.cpp
/// @brief 書き出す棋譜の写しの実装

#include "kifurecordsnapshot.h"

#include "kifubranchtree.h"
#include "kifudocument.h"

KifuRecordSnapshot::KifuRecordSnapshot(const KifuDocument& document)
    : m_tree(document.tree()->clone())
    , m_metadata(KifuExport::metadataOf(document))
{
}

KifuRecordSnapshot::~KifuRecordSnapshot() = default;

QStringList KifuRecordSnapshot::lines(KifuFormat format, KifuEncoding encoding) const
{
    KifuExportMetadata metadata = m_metadata;
    metadata.encoding = encoding;
    return KifuExport::lines(*m_tree, metadata, format);
}

KifuExport::Loss KifuRecordSnapshot::lossIn(KifuFormat format) const
{
    return KifuExport::lossIn(*m_tree, m_metadata.gameInfoItems, format);
}
