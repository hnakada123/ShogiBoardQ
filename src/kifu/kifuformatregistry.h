#ifndef KIFUFORMATREGISTRY_H
#define KIFUFORMATREGISTRY_H

/// @file kifuformatregistry.h
/// @brief 棋譜形式ごとのパーサ・エクスポータ・終局出力対応の一元レジストリ

#include <QStringList>
#include <QStringView>

#include "kifuexportmetadata.h"
#include "kifuformat.h"
#include "kifparsetypes.h"
#include "terminaltype.h"

class KifuBranchTree;

namespace KifuFormatRegistry {

using Parser = KifuParseOutcome (*)(QStringView, const ParseOptions&);
using Exporter = QStringList (*)(const KifuBranchTree&, const KifuExportMetadata&);
using TerminalSupport = bool (*)(TerminalType);

struct Codec {
    KifuFormat format;
    Parser parser;
    Exporter exporter;
    TerminalSupport writesTerminal;
};

/// format に対応するコーデック定義（パーサ・エクスポータ・終局出力可否）を返す
const Codec& codecFor(KifuFormat format);

} // namespace KifuFormatRegistry

#endif // KIFUFORMATREGISTRY_H
