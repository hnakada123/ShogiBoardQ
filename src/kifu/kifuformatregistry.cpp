/// @file kifuformatregistry.cpp
/// @brief 棋譜形式ごとのパーサ・エクスポータ・終局と対局情報の出力対応の一元レジストリ実装

#include "kifuformatregistry.h"

#include "csaexporter.h"
#include "csatosfenconverter.h"
#include "jkfexporter.h"
#include "jkftosfenconverter.h"
#include "ki2exporter.h"
#include "kifexporter.h"
#include "kifuexportcommon.h"
#include "kiftextparser.h"
#include "terminalcodes.h"
#include "usenexporter.h"
#include "usentosfenconverter.h"
#include "usiexporter.h"
#include "usitosfenconverter.h"

namespace KifuFormatRegistry {

namespace {

KifuParseOutcome parseBod(QStringView text, const ParseOptions& /*options*/)
{
    return KifTextParser::parseBod(text);
}

bool alwaysSupportsTerminal(TerminalType /*type*/) { return true; }
bool neverSupportsTerminal(TerminalType /*type*/) { return false; }

bool csaSupportsTerminal(TerminalType type)
{
    // 反則勝ちは相手の反則の符号で書く（記録した側によらず書ける）
    return !TerminalCodes::csaSpecial(type, Turn::Black, false).isEmpty();
}

bool usiSupportsTerminal(TerminalType type) { return !TerminalCodes::usi(type).isEmpty(); }
bool usenSupportsTerminal(TerminalType type) { return !TerminalCodes::usen(type).isEmpty(); }

QStringList kifLostGameInfo(const QList<KifGameInfoItem>& gameInfo)
{
    return KifExporter::lostGameInfo(gameInfo, KifExporter::HeaderOptions{});
}

/// 対局情報を書けない形式（USI・USEN と、局面だけの SFEN・BOD）
QStringList losesAllGameInfo(const QList<KifGameInfoItem>& gameInfo)
{
    return KifuExportCommon::lostGameInfoKeys(gameInfo, [](const KifGameInfoItem&) { return false; });
}

const Codec kCodecs[] = {
    {KifuFormat::Kif,  &KifTextParser::parseKif,    &KifExporter::exportLines,  &alwaysSupportsTerminal, &kifLostGameInfo},
    {KifuFormat::Ki2,  &KifTextParser::parseKi2,    &Ki2Exporter::exportLines,  &alwaysSupportsTerminal, &Ki2Exporter::lostGameInfo},
    {KifuFormat::Csa,  &CsaToSfenConverter::parse,  &CsaExporter::exportLines,  &csaSupportsTerminal,    &CsaExporter::lostGameInfo},
    {KifuFormat::Jkf,  &JkfToSfenConverter::parse,  &JkfExporter::exportLines,  &alwaysSupportsTerminal, &JkfExporter::lostGameInfo},
    {KifuFormat::Usi,  &UsiToSfenConverter::parse,  &UsiExporter::exportLines,  &usiSupportsTerminal,    &losesAllGameInfo},
    {KifuFormat::Usen, &UsenToSfenConverter::parse, &UsenExporter::exportLines, &usenSupportsTerminal,   &losesAllGameInfo},
    {KifuFormat::Sfen, &UsiToSfenConverter::parse,  nullptr,                    &neverSupportsTerminal,  &losesAllGameInfo},
    {KifuFormat::Bod,  &parseBod,                   nullptr,                    &neverSupportsTerminal,  &losesAllGameInfo},
};

} // namespace

const Codec& codecFor(KifuFormat format)
{
    for (const Codec& codec : kCodecs) {
        if (codec.format == format) return codec;
    }
    return kCodecs[0];
}

} // namespace KifuFormatRegistry
