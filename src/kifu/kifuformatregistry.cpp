/// @file kifuformatregistry.cpp
/// @brief 棋譜形式ごとのパーサ・エクスポータ・終局出力対応の一元レジストリ実装

#include "kifuformatregistry.h"

#include "csaexporter.h"
#include "csatosfenconverter.h"
#include "jkfexporter.h"
#include "jkftosfenconverter.h"
#include "ki2exporter.h"
#include "kifexporter.h"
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

const Codec kCodecs[] = {
    {KifuFormat::Kif,  &KifTextParser::parseKif,    &KifExporter::exportLines,  &alwaysSupportsTerminal},
    {KifuFormat::Ki2,  &KifTextParser::parseKi2,    &Ki2Exporter::exportLines,  &alwaysSupportsTerminal},
    {KifuFormat::Csa,  &CsaToSfenConverter::parse,  &CsaExporter::exportLines,  &csaSupportsTerminal},
    {KifuFormat::Jkf,  &JkfToSfenConverter::parse,  &JkfExporter::exportLines,  &alwaysSupportsTerminal},
    {KifuFormat::Usi,  &UsiToSfenConverter::parse,  &UsiExporter::exportLines,  &usiSupportsTerminal},
    {KifuFormat::Usen, &UsenToSfenConverter::parse, &UsenExporter::exportLines, &usenSupportsTerminal},
    {KifuFormat::Sfen, &UsiToSfenConverter::parse,  &KifExporter::exportLines,  &neverSupportsTerminal},
    {KifuFormat::Bod,  &parseBod,                   &KifExporter::exportLines,  &neverSupportsTerminal},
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
