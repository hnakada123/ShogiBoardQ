/// @file kifuformat.cpp
/// @brief 棋譜の形式の判定の実装

#include "kifuformat.h"
#include "kiflexer.h"
#include "logcategories.h"
#include "parsecommon.h"
#include "usencodec.h"

#include <QFileInfo>
#include <QRegularExpression>

#include <algorithm>

namespace KifuFormats {

namespace {

struct Extension {
    KifuFormat format;
    const char* suffix;
    bool isName;            ///< 形式の名前（CLI・自動化 API の引数）。ほかは読むだけの別名・拡張子
    KifuEncoding encoding;  ///< 保存するときの文字コード
    const char* saveLabel;  ///< 保存ダイアログの絞り込みの見出し（保存しない拡張子は nullptr）
};

// 拡張子と形式・文字コード・保存の見出しの表。並びは保存ダイアログの絞り込みの順（UTF-8 の KIF が先頭）
const Extension kExtensions[] = {
    {KifuFormat::Kif, "kifu", false, KifuEncoding::Utf8, QT_TRANSLATE_NOOP("KifuFileFilter", "KIF形式 UTF-8")},
    {KifuFormat::Kif, "kif", true, KifuEncoding::ShiftJis, QT_TRANSLATE_NOOP("KifuFileFilter", "KIF形式 Shift_JIS")},
    {KifuFormat::Ki2, "ki2u", false, KifuEncoding::Utf8, QT_TRANSLATE_NOOP("KifuFileFilter", "KI2形式 UTF-8")},
    {KifuFormat::Ki2, "ki2", true, KifuEncoding::ShiftJis, QT_TRANSLATE_NOOP("KifuFileFilter", "KI2形式 Shift_JIS")},
    {KifuFormat::Csa, "csa", true, KifuEncoding::Utf8, QT_TRANSLATE_NOOP("KifuFileFilter", "CSA形式")},
    {KifuFormat::Jkf, "jkf", true, KifuEncoding::Utf8, QT_TRANSLATE_NOOP("KifuFileFilter", "JKF形式")},
    {KifuFormat::Usen, "usen", true, KifuEncoding::Utf8, QT_TRANSLATE_NOOP("KifuFileFilter", "USEN形式")},
    {KifuFormat::Usi, "usi", true, KifuEncoding::Utf8, QT_TRANSLATE_NOOP("KifuFileFilter", "USI形式")},
    {KifuFormat::Sfen, "sfen", true, KifuEncoding::Utf8, nullptr},
    {KifuFormat::Bod, "bod", true, KifuEncoding::Utf8, nullptr},
};

// 形式ごとのメタデータ（開くダイアログの並び順。保存能力・BOM・追加読込拡張子を1か所に集約する）
const FormatDescriptor kDescriptors[] = {
    //                       format            label   extra    file   bom    {var,   time,  comm,  mark}
    {KifuFormat::Kif,  "KIF",  nullptr, true,  true,  {true,  true,  true,  true}},
    {KifuFormat::Ki2,  "KI2",  nullptr, true,  true,  {true,  false, true,  true}},
    {KifuFormat::Csa,  "CSA",  nullptr, true,  false, {false, true,  true,  false}},
    {KifuFormat::Jkf,  "JKF",  "json",  true,  false, {true,  true,  true,  false}},
    {KifuFormat::Usi,  "USI",  nullptr, true,  false, {false, false, false, false}},
    {KifuFormat::Sfen, "SFEN", nullptr, true,  false, {false, false, false, false}},
    {KifuFormat::Usen, "USEN", nullptr, true,  false, {true,  false, false, false}},
    {KifuFormat::Bod,  nullptr, nullptr, false, false, {false, false, false, false}},
};

/// 形式自動判別で先頭から走査する上限（64MiB の棋譜でも全文コピー・全文走査しない）
constexpr qsizetype kMaxDetectBytes = 256 * 1024;
constexpr int kMaxDetectNonCommentLines = 512;

struct DetectFeatures {
    bool hasKifTableHeader = false;
    bool hasKifMetaHeader = false;
    bool hasKifMove = false;
    bool hasKi2Move = false;
    bool hasKi2Result = false;
    bool hasBod = false;
    bool hasCsaHeader = false;
    bool hasCsaMove = false;
    bool hasUsiLine = false;
    bool firstLineIsCsaComment = false;
};

bool isKifMetaHeader(QStringView line)
{
    static constexpr QStringView kPrefixes[] = {
        u"手合割：", u"開始日時：", u"終了日時：", u"棋戦：", u"戦型：", u"場所：",
        u"持ち時間：", u"消費時間：", u"先手：", u"後手：", u"上手：", u"下手：",
    };
    return std::any_of(std::begin(kPrefixes), std::end(kPrefixes),
                       [line](QStringView prefix) { return line.startsWith(prefix); });
}

DetectFeatures scanDetectFeatures(QStringView content)
{
    static const QRegularExpression usiStrictRe(
        QStringLiteral("^\\s*(?:position\\s+(?:startpos(?:\\s+moves\\b|\\s*$)|sfen\\s+[lnsgkrpb1-9+]+(?:/[lnsgkrpb1-9+]+){8}\\s+[bw]\\s)"
                       "|startpos(?:\\s+moves\\b|\\s*$)"
                       "|(?:sfen\\s+)?[lnsgkrpb1-9+]+(?:/[lnsgkrpb1-9+]+){8}\\s+[bw]\\s)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression csaHeaderRe(
        QStringLiteral("^(?:V[23](?:\\.\\d+)?(?:,|$)|PI(?:[0-9]{2}[A-Z]{2})*(?:,|$)|P[1-9+-]|N[+-]|\\$(?:EVENT|SITE|TIME|START_TIME|END_TIME|NOTE):)"));
    static const QRegularExpression csaMoveRe(
        QStringLiteral("^[+-][0-9]{4}(?:FU|KY|KE|GI|KI|KA|HI|OU|TO|NY|NK|NG|UM|RY)(?:$|[\\s,])"));
    static const QRegularExpression kifMoveRe(QStringLiteral("^\\d+\\s+[０-９一二三四五六七八九同]"));
    // BODの「手数＝4 △８四歩 まで」やコメント中の指し手をKI2と誤認しない。
    static const QRegularExpression ki2MoveRe(QStringLiteral("^[▲△▽☗☖][0-9０-９一二三四五六七八九同]"));
    static const QRegularExpression ki2ResultRe(QStringLiteral("^まで[0-9０-９]+手で"));
    static const QRegularExpression bodBorderRe(QStringLiteral("^\\+[-─]+\\+"));

    DetectFeatures f;
    const QStringView window = content.left(qMin(content.size(), kMaxDetectBytes));
    qsizetype pos = 0;
    bool seenNonEmpty = false;
    int nonCommentLines = 0;
    while (pos <= window.size() && nonCommentLines < kMaxDetectNonCommentLines) {
        const qsizetype nl = window.indexOf(QLatin1Char('\n'), pos);
        const QStringView raw = (nl < 0) ? window.sliced(pos) : window.sliced(pos, nl - pos);
        pos = (nl < 0) ? window.size() + 1 : nl + 1;
        const QStringView line = raw.trimmed();
        if (line.isEmpty()) continue;

        if (!seenNonEmpty) {
            seenNonEmpty = true;
            f.firstLineIsCsaComment = line.startsWith(QLatin1Char('\''));
        }
        // コメント行（KIF/KI2 の '*', KIF/USI の '#', CSA の '\''）は他形式の誤検出対象から外す
        if (line.startsWith(QLatin1Char('*')) || line.startsWith(QLatin1Char('#'))
            || line.startsWith(QLatin1Char('\''))) {
            continue;
        }
        ++nonCommentLines;

        const QString lineStr = line.toString();
        if (KifLexer::isMoveTableHeading(line)) f.hasKifTableHeader = true;
        if (isKifMetaHeader(line)) f.hasKifMetaHeader = true;
        if (!f.hasKifMove && kifMoveRe.match(lineStr).hasMatch()) f.hasKifMove = true;
        if (!f.hasKi2Move && ki2MoveRe.match(lineStr).hasMatch()) f.hasKi2Move = true;
        if (!f.hasKi2Result && ki2ResultRe.match(lineStr).hasMatch()) f.hasKi2Result = true;
        if (!f.hasBod && (KifuParseCommon::isBodHandsLine(lineStr) || bodBorderRe.match(lineStr).hasMatch()
                          || line.contains(u"|v") || line.contains(u"| ・"))) {
            f.hasBod = true;
        }
        if (!f.hasCsaMove && csaMoveRe.match(lineStr).hasMatch()) f.hasCsaMove = true;
        if (!f.hasCsaHeader && csaHeaderRe.match(lineStr).hasMatch()) f.hasCsaHeader = true;
        if (!f.hasUsiLine && usiStrictRe.match(lineStr).hasMatch()) f.hasUsiLine = true;
    }
    return f;
}

} // namespace

const FormatDescriptor& descriptor(KifuFormat format)
{
    for (const auto& entry : kDescriptors) {
        if (entry.format == format) return entry;
    }
    return kDescriptors[0];
}

const QList<FormatDescriptor>& openFilterDescriptors()
{
    static const QList<FormatDescriptor> list = [] {
        QList<FormatDescriptor> out;
        for (const auto& entry : kDescriptors) {
            if (entry.openFilterLabel) out.append(entry);
        }
        return out;
    }();
    return list;
}

std::optional<KifuFormat> fromName(const QString& name)
{
    const QString key = name.trimmed().toLower();
    for (const auto& entry : kExtensions) {
        if (key == QLatin1String(entry.suffix)) return entry.format;
    }
    return std::nullopt;
}

QString name(KifuFormat format)
{
    for (const auto& entry : kExtensions) {
        if (entry.format == format && entry.isName) return QString::fromLatin1(entry.suffix);
    }
    return {};
}

std::optional<KifuFormat> fromPath(const QString& path)
{
    const QString suffix = QFileInfo(path).suffix();
    const auto format = suffix.isEmpty() ? std::nullopt : fromName(suffix);
    if (format && !descriptor(*format).isFileFormat) return std::nullopt;
    return format;
}

QStringList savableNames()
{
    // 保存の見出しのある拡張子のうち、形式の名前の行（表の並び）
    QStringList names;
    for (const auto& entry : kExtensions) {
        if (entry.saveLabel && entry.isName) names.append(QString::fromLatin1(entry.suffix));
    }
    return names;
}

const QList<SaveTarget>& saveTargets()
{
    static const QList<SaveTarget> targets = [] {
        QList<SaveTarget> list;
        for (const auto& entry : kExtensions) {
            if (entry.saveLabel)
                list.append({QString::fromLatin1(entry.suffix), entry.format, entry.encoding, entry.saveLabel});
        }
        return list;
    }();
    return targets;
}

std::optional<SaveTarget> saveTargetForPath(const QString& path)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix.isEmpty()) return std::nullopt;
    for (const SaveTarget& target : saveTargets()) {
        if (target.suffix == suffix) return target;
    }
    return std::nullopt;
}

QStringList readableSuffixes(std::optional<KifuFormat> format)
{
    QStringList suffixes;
    for (const auto& entry : kExtensions) {
        const FormatDescriptor& desc = descriptor(entry.format);
        if (!desc.isFileFormat) continue;   // 局面図はファイルで開かない
        if (!format || entry.format == *format) suffixes.append(QString::fromLatin1(entry.suffix));
        // 追加の読み込み拡張子（JKF の .json など）は正規名エントリの直後に1度だけ足す
        if (desc.extraReadSuffix && entry.isName && (!format || *format == entry.format))
            suffixes.append(QString::fromLatin1(desc.extraReadSuffix));
    }
    return suffixes;
}

bool isReadableFile(const QString& path)
{
    return readableSuffixes().contains(QFileInfo(path).suffix().toLower());
}

QStringList writableSuffixes()
{
    QStringList suffixes;
    for (const auto& entry : kExtensions) {
        if (descriptor(entry.format).isFileFormat) suffixes.append(QString::fromLatin1(entry.suffix));
    }
    return suffixes;
}

KifuFormat detectFile(const QString& filePath, const QString& content)
{
    if (const auto format = fromPath(filePath)) return *format == KifuFormat::Sfen ? KifuFormat::Usi : *format;

    // JKF は .json で配布されることも多い。棋譜以外の .json（設定・認証情報等）を他形式として
    // 誤読しないよう、.json 拡張子は常に JKF として扱う。
    if (QFileInfo(filePath).suffix().compare(QLatin1String("json"), Qt::CaseInsensitive) == 0) {
        return KifuFormat::Jkf;
    }

    // 拡張子で決まらないときは内容で判定する。
    switch (const KifuFormat detected = detect(content)) {
    case KifuFormat::Ki2:
    case KifuFormat::Csa:
    case KifuFormat::Jkf:
    case KifuFormat::Usen:
    case KifuFormat::Usi:
        return detected;
    case KifuFormat::Sfen:
        return KifuFormat::Usi;
    case KifuFormat::Kif:
    case KifuFormat::Bod:
        break;
    }
    return KifuFormat::Kif;
}

KifuFormat detect(const QString& content)
{
    const QStringView trimmedView = QStringView(content).trimmed();

    static const QRegularExpression sfenPattern(
        QStringLiteral("^[lnsgkrpbLNSGKRPB1-9+]+(/[lnsgkrpbLNSGKRPB1-9+]+){8}\\s+[bw]\\s+[-\\w]+\\s+\\d+$")
    );

    // 1行 SFEN 判定
    if (!trimmedView.contains(QLatin1Char('\n')) && sfenPattern.matchView(trimmedView).hasMatch()) {
        qCDebug(lcKifu).noquote() << "detected format: SFEN";
        return KifuFormat::Sfen;
    }
    // JSON判定（JKF）
    if (trimmedView.startsWith(QLatin1Char('{')) || trimmedView.startsWith(QLatin1Char('['))) {
        qCDebug(lcKifu).noquote() << "detected format: JKF (JSON)";
        return KifuFormat::Jkf;
    }
    // USEN全体の構造を確認し、コメントやURL内のチルダを除外する。
    if (!trimmedView.isEmpty() && !trimmedView.contains(QLatin1Char('\n'))
        && trimmedView.contains(QLatin1Char('~')) && UsenCodec::hasUsenShape(trimmedView)) {
        qCDebug(lcKifu).noquote() << "detected format: USEN";
        return KifuFormat::Usen;
    }

    const DetectFeatures f = scanDetectFeatures(content);
    // KIF判定（"手数----" 見出しまたは番号付き指し手。コメント内の他形式語句に奪われない）
    if (f.hasKifTableHeader || f.hasKifMove) {
        qCDebug(lcKifu).noquote() << "detected format: KIF";
        return KifuFormat::Kif;
    }
    // KI2判定（▲△で始まる指し手か、0手で終わった KI2 の「まで0手で後手の勝ち」の行）
    if (f.hasKi2Move || (f.hasKi2Result && !f.hasCsaHeader && !f.hasCsaMove)) {
        qCDebug(lcKifu).noquote() << "detected format: KI2";
        return KifuFormat::Ki2;
    }
    // CSA判定（厳密な CSA 指し手、または指し手がない V3・旧版の局面ファイル）
    if (f.hasCsaMove || (f.hasCsaHeader && !f.hasKifMetaHeader)) {
        qCDebug(lcKifu).noquote() << "detected format: CSA";
        return KifuFormat::Csa;
    }
    // USI判定（コメント行を除いた厳密な USI 構文の行）
    if (f.hasUsiLine && !f.hasKifMetaHeader && !f.hasBod) {
        qCDebug(lcKifu).noquote() << "detected format: USI";
        return KifuFormat::Usi;
    }
    // BOD判定（局面図のみ: 指し手を含まない局面図）
    if (f.hasBod) {
        qCDebug(lcKifu).noquote() << "detected format: BOD";
        return KifuFormat::Bod;
    }
    if (f.firstLineIsCsaComment) {
        qCDebug(lcKifu).noquote() << "detected format: CSA (comment only)";
        return KifuFormat::Csa;
    }

    // 不明な場合はKIFとして試す
    qCDebug(lcKifu).noquote() << "format unknown, trying KIF";
    return KifuFormat::Kif;
}

} // namespace KifuFormats
