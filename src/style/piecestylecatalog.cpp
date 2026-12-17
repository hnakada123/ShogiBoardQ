/// @file piecestylecatalog.cpp
/// @brief 駒のセットの表と外部・カスタム駒フォルダ解決の実装

#include "piecestylecatalog.h"
#include "custompiecepack.h"
#include "executabledirectory.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <algorithm>
#include <optional>

#ifndef Q_OS_WIN
#include <sys/stat.h>
#endif

using Family = PieceStyleCatalog::Family;

namespace {

struct BundledDef {
    const char* id;
    Family family;
    const char* name;
};

constexpr const char* kPieceFileNames[] = {
    "fu", "kyou", "kei", "gin", "kin", "kaku", "hi", "ou",
    "gyoku", "to", "narikyou", "narikei", "narigin", "uma", "ryuu",
};

const QList<BundledDef>& allBundledDefinitions()
{
    static const QList<BundledDef> table = {
        {"standard", Family::Standard, QT_TRANSLATE_NOOP("PieceStyleCatalog", "標準の駒")},
        {"torafu_light", Family::Torafu, QT_TRANSLATE_NOOP("PieceStyleCatalog", "淡虎斑")},
        {"torafu_silk", Family::Torafu, QT_TRANSLATE_NOOP("PieceStyleCatalog", "絹虎斑")},
        {"torafu_amber", Family::Torafu, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴虎斑")},
        {"torafu_red", Family::Torafu, QT_TRANSLATE_NOOP("PieceStyleCatalog", "紅虎斑")},
        {"torafu_gold", Family::Torafu, QT_TRANSLATE_NOOP("PieceStyleCatalog", "山吹虎斑")},
        {"wood_pale", Family::Wood, QT_TRANSLATE_NOOP("PieceStyleCatalog", "白木")},
        {"wood_classic", Family::Wood, QT_TRANSLATE_NOOP("PieceStyleCatalog", "木目")},
        {"wood_amber", Family::Wood, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴柾")},
        {"wood_bamboo", Family::Wood, QT_TRANSLATE_NOOP("PieceStyleCatalog", "笹杢")},
        {"wood_walnut", Family::Wood, QT_TRANSLATE_NOOP("PieceStyleCatalog", "胡桃")},
        {"tint_linen", Family::Tint, QT_TRANSLATE_NOOP("PieceStyleCatalog", "生成り")},
        {"tint_sakura", Family::Tint, QT_TRANSLATE_NOOP("PieceStyleCatalog", "薄桜")},
        {"tint_celadon", Family::Tint, QT_TRANSLATE_NOOP("PieceStyleCatalog", "青磁")},
        {"tint_moon", Family::Tint, QT_TRANSLATE_NOOP("PieceStyleCatalog", "月白")},
        {"tint_wisteria", Family::Tint, QT_TRANSLATE_NOOP("PieceStyleCatalog", "藤鼠")},
        {"deep_ebony", Family::Deep, QT_TRANSLATE_NOOP("PieceStyleCatalog", "黒檀")},
        {"deep_navy", Family::Deep, QT_TRANSLATE_NOOP("PieceStyleCatalog", "鉄紺")},
        {"deep_green", Family::Deep, QT_TRANSLATE_NOOP("PieceStyleCatalog", "深緑")},
        {"deep_grape", Family::Deep, QT_TRANSLATE_NOOP("PieceStyleCatalog", "葡萄")},
        {"deep_gold", Family::Deep, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨金")},
        // 2文字駒（表は2文字・成駒は1文字の楷書。木肌は上の20種類と同じ。tests/generate_two_char_pieces で書き出す）
        {"twochar_torafu_light", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "淡虎斑（2文字）")},
        {"twochar_torafu_silk", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "絹虎斑（2文字）")},
        {"twochar_torafu_amber", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴虎斑（2文字）")},
        {"twochar_torafu_red", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "紅虎斑（2文字）")},
        {"twochar_torafu_gold", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "山吹虎斑（2文字）")},
        {"twochar_wood_straight", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "糸柾（2文字）")},
        {"twochar_wood_pale", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "白木（2文字）")},
        {"twochar_wood_amber", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "飴柾（2文字）")},
        {"twochar_wood_bamboo", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "笹杢（2文字）")},
        {"twochar_wood_walnut", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "胡桃（2文字）")},
        {"twochar_tint_linen", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "生成り（2文字）")},
        {"twochar_tint_sakura", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "薄桜（2文字）")},
        {"twochar_tint_celadon", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "青磁（2文字）")},
        {"twochar_tint_moon", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "月白（2文字）")},
        {"twochar_tint_wisteria", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "藤鼠（2文字）")},
        {"twochar_deep_ebony", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "黒檀（2文字）")},
        {"twochar_deep_navy", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "鉄紺（2文字）")},
        {"twochar_deep_green", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "深緑（2文字）")},
        {"twochar_deep_grape", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "葡萄（2文字）")},
        {"twochar_deep_gold", Family::TwoChar, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨金（2文字）")},
        {"sengoku", Family::Design, QT_TRANSLATE_NOOP("PieceStyleCatalog", "戦国文字")},
        {"chess_facet_wood", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Facet（木肌）")},
        {"chess_facet_paper", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Facet（白）")},
        {"chess_facet_slate", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Facet（墨）")},
        {"chess_atelier_wood", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Atelier（木肌）")},
        {"chess_atelier_paper", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Atelier（白）")},
        {"chess_atelier_slate", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Atelier（墨）")},
        {"chess_ribbon_wood", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Ribbon（木肌）")},
        {"chess_ribbon_paper", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Ribbon（白）")},
        {"chess_ribbon_slate", Family::Chess, QT_TRANSLATE_NOOP("PieceStyleCatalog", "Ribbon（墨）")},
        {"alphabet_sei_wood", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "端正（木肌）")},
        {"alphabet_sei_paper", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "端正（白）")},
        {"alphabet_sei_slate", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "端正（墨）")},
        {"alphabet_rin_wood", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "凛（木肌）")},
        {"alphabet_rin_paper", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "凛（白）")},
        {"alphabet_rin_slate", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "凛（墨）")},
        {"alphabet_sumi_wood", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨（木肌）")},
        {"alphabet_sumi_paper", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨（白）")},
        {"alphabet_sumi_slate", Family::Alphabet, QT_TRANSLATE_NOOP("PieceStyleCatalog", "墨（墨）")},
    };
    return table;
}

const BundledDef* findBundledDef(const QString& id)
{
    for (const auto& def : allBundledDefinitions()) {
        if (id == QLatin1String(def.id)) return &def;
    }
    return nullptr;
}

bool isSafeRelativeName(const QString& name)
{
    if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..")) return false;
    for (const QChar ch : name) {
        if (ch == QChar(u'\0') || ch == QLatin1Char('/') || ch == QLatin1Char('\\') || ch.unicode() < 0x20) {
            return false;
        }
    }
    return !name.contains(QLatin1String(".."));
}

QString withTrailingSlash(const QString& dirPath)
{
    if (dirPath.isEmpty()) return {};
    return dirPath.endsWith(QLatin1Char('/')) ? dirPath : dirPath + QLatin1Char('/');
}

bool isSafeRegularDirectoryWithin(const QString& candidatePath, const QString& canonicalBase, QString& canonicalOut)
{
    canonicalOut.clear();
    if (candidatePath.isEmpty() || canonicalBase.isEmpty() || candidatePath.contains(QChar(u'\0'))) return false;
    const QFileInfo info(candidatePath);
    if (info.isSymLink() || !info.exists() || !info.isDir()) return false;
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(candidatePath).constData(), &st) != 0 || !S_ISDIR(st.st_mode)) return false;
#endif
    const QString canonical = info.canonicalFilePath();
    const QString basePrefix = withTrailingSlash(canonicalBase);
    if (canonical.isEmpty() || !canonical.startsWith(basePrefix)) return false;
    canonicalOut = canonical;
    return true;
}

bool isSafeRegularFileWithin(const QString& candidatePath, const QString& canonicalBase, qint64 maxBytes,
                             QString& canonicalOut)
{
    canonicalOut.clear();
    if (candidatePath.isEmpty() || canonicalBase.isEmpty() || candidatePath.contains(QChar(u'\0'))) return false;
    const QFileInfo info(candidatePath);
    if (info.isSymLink() || !info.exists() || !info.isFile()) return false;
    const qint64 fileSize = info.size();
    if (fileSize <= 0 || fileSize > maxBytes) return false;
#ifndef Q_OS_WIN
    struct stat st {};
    if (::lstat(QFile::encodeName(candidatePath).constData(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
#endif
    const QString canonical = info.canonicalFilePath();
    const QString basePrefix = withTrailingSlash(canonicalBase);
    if (canonical.isEmpty() || !canonical.startsWith(basePrefix)) return false;
    canonicalOut = canonical;
    return true;
}

bool hasAllBundledPieceFiles(const QString& canonicalStyleDir)
{
    const QDir dir(canonicalStyleDir);
    for (const char* side : {"Sente_", "Gote_"}) {
        for (const char* piece : kPieceFileNames) {
            const QString fileName = QLatin1String(side) + QLatin1String(piece) + QStringLiteral("45.svg");
            QString canonicalFile;
            if (!isSafeRegularFileWithin(dir.filePath(fileName), canonicalStyleDir,
                                         PieceStyleCatalog::kMaxPieceImageBytes, canonicalFile)) {
                return false;
            }
        }
    }
    return true;
}

QString resolveExistingDirectory(const QString& candidate)
{
    if (candidate.isEmpty() || candidate.contains(QChar(u'\0'))) return {};
    const QFileInfo info(candidate);
    if (!info.exists() || !info.isDir()) return {};
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

QString discoverBundledPiecesDirectory()
{
    const QString exeDir = ExecutableDirectory::path();
    if (exeDir.isEmpty()) return {};
    const QDir base(exeDir);
    const QStringList candidates = {
        base.filePath(QStringLiteral("../Resources/pieces")),
        base.filePath(QStringLiteral("pieces")),
        base.filePath(QStringLiteral("../share/shogiboardq/pieces")),
        base.filePath(QStringLiteral("../../share/shogiboardq/pieces")),
    };
    for (const QString& candidate : candidates) {
        const QString resolved = resolveExistingDirectory(candidate);
        if (!resolved.isEmpty()) return resolved;
    }
    return {};
}

struct CatalogState {
    bool dirty = true;
    quint64 generation = 1;
    std::optional<QString> bundledOverride;
    std::optional<QString> customOverride;
    QString bundledDir;
    QString loadedCustomRoot;
    bool loadedCustomFromOverride = false;
    QByteArray loadedDataHomeEnv;
    QByteArray loadedXdgDataHomeEnv;
    QString loadedAppName;
    QList<PieceStyleCatalog::Entry> availableEntries;
    QHash<QString, qsizetype> entryIndexById;
    QHash<QString, QString> styleDirs;
    QHash<QString, QHash<QString, CustomPiecePack::ResolvedAsset>> customAssets;
};

CatalogState& state()
{
    static CatalogState s;
    return s;
}

QString configuredCustomRoot()
{
    const CatalogState& s = state();
    if (s.customOverride.has_value()) return *s.customOverride;
    return CustomPiecePack::defaultRootDirectory();
}

void ensureLoaded()
{
    CatalogState& s = state();
    if (!s.dirty) {
        if (s.customOverride.has_value()) {
            if (s.loadedCustomFromOverride && *s.customOverride == s.loadedCustomRoot) return;
        } else if (!s.loadedCustomFromOverride) {
            const QByteArray dataHome = qgetenv("SHOGIBOARDQ_DATA_HOME");
            const QByteArray xdgDataHome = qgetenv("XDG_DATA_HOME");
            const QString appName = QCoreApplication::applicationName();
            if (dataHome == s.loadedDataHomeEnv && xdgDataHome == s.loadedXdgDataHomeEnv
                && appName == s.loadedAppName) {
                return;
            }
        }
    }
    const QString currentCustomRoot = configuredCustomRoot();
    if (!s.dirty && currentCustomRoot == s.loadedCustomRoot) {
        s.loadedCustomFromOverride = s.customOverride.has_value();
        s.loadedDataHomeEnv = qgetenv("SHOGIBOARDQ_DATA_HOME");
        s.loadedXdgDataHomeEnv = qgetenv("XDG_DATA_HOME");
        s.loadedAppName = QCoreApplication::applicationName();
        return;
    }
    if (currentCustomRoot != s.loadedCustomRoot && !s.dirty) {
        ++s.generation;
    }
    s.dirty = false;
    s.loadedCustomRoot = currentCustomRoot;
    s.loadedCustomFromOverride = s.customOverride.has_value();
    s.loadedDataHomeEnv = qgetenv("SHOGIBOARDQ_DATA_HOME");
    s.loadedXdgDataHomeEnv = qgetenv("XDG_DATA_HOME");
    s.loadedAppName = QCoreApplication::applicationName();
    s.availableEntries.clear();
    s.entryIndexById.clear();
    s.styleDirs.clear();
    s.customAssets.clear();

    if (s.bundledOverride.has_value()) {
        s.bundledDir = resolveExistingDirectory(*s.bundledOverride);
    } else {
        s.bundledDir = discoverBundledPiecesDirectory();
    }

    const QDir bundledBase(s.bundledDir);
    for (const auto& def : allBundledDefinitions()) {
        PieceStyleCatalog::Entry entry;
        entry.id = QString::fromLatin1(def.id);
        entry.family = def.family;
        entry.name = QString::fromUtf8(def.name);
        if (def.family == Family::Standard) {
            s.entryIndexById.insert(entry.id, s.availableEntries.size());
            s.availableEntries.append(entry);
            continue;
        }
        if (s.bundledDir.isEmpty()) continue;
        QString canonicalStyleDir;
        if (!isSafeRegularDirectoryWithin(bundledBase.filePath(entry.id), s.bundledDir, canonicalStyleDir)) continue;
        if (!hasAllBundledPieceFiles(canonicalStyleDir)) continue;
        s.entryIndexById.insert(entry.id, s.availableEntries.size());
        s.availableEntries.append(entry);
        s.styleDirs.insert(entry.id, canonicalStyleDir);
    }

    // ユーザー自作駒フォルダのスキャン（シンボリックリンク不可・有効パックのみ登録）
    const QString canonicalCustomRoot = resolveExistingDirectory(currentCustomRoot);
    if (canonicalCustomRoot.isEmpty() || QFileInfo(currentCustomRoot).isSymLink()) return;
    const QDir customBase(canonicalCustomRoot);
    QStringList subdirs = customBase.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    std::sort(subdirs.begin(), subdirs.end(), [](const QString& a, const QString& b) {
        return QString::compare(a, b, Qt::CaseInsensitive) < 0;
    });
    for (const QString& packId : std::as_const(subdirs)) {
        if (!CustomPiecePack::isSafePackId(packId)) continue;
        QString canonicalPackDir;
        if (!isSafeRegularDirectoryWithin(customBase.filePath(packId), canonicalCustomRoot, canonicalPackDir)) continue;
        const CustomPiecePack::ValidationResult validation =
            CustomPiecePack::validateDirectory(canonicalPackDir, /*verifyRendering=*/false);
        if (!validation.valid) continue;

        PieceStyleCatalog::Entry entry;
        entry.id = CustomPiecePack::makeCustomStyleId(packId);
        entry.family = Family::Custom;
        entry.name = validation.metadata.name;
        entry.author = validation.metadata.author;
        entry.license = validation.metadata.license;
        entry.description = validation.metadata.description;
        entry.isCustom = true;
        entry.hasGeneratorRecipe = validation.metadata.hasGeneratorRecipe;
        s.entryIndexById.insert(entry.id, s.availableEntries.size());
        s.availableEntries.append(entry);
        s.styleDirs.insert(entry.id, canonicalPackDir);
        s.customAssets.insert(entry.id, validation.assets);
    }
}

const PieceStyleCatalog::Entry* findAvailable(const QString& id)
{
    ensureLoaded();
    const CatalogState& s = state();
    const auto it = s.entryIndexById.constFind(id);
    if (it == s.entryIndexById.cend()) return nullptr;
    return &s.availableEntries.at(it.value());
}

} // namespace

const QList<PieceStyleCatalog::Entry>& PieceStyleCatalog::entries()
{
    ensureLoaded();
    return state().availableEntries;
}

QStringList PieceStyleCatalog::ids()
{
    QStringList result;
    const auto& list = entries();
    result.reserve(list.size());
    for (const auto& entry : list) result.append(entry.id);
    return result;
}

bool PieceStyleCatalog::contains(const QString& id)
{
    return findAvailable(id) != nullptr;
}

std::optional<PieceStyleCatalog::Entry> PieceStyleCatalog::findEntry(const QString& id)
{
    const Entry* found = findAvailable(id);
    if (!found) return std::nullopt;
    Entry copy = *found;
    if (!copy.isCustom) {
        if (const BundledDef* def = findBundledDef(copy.id)) {
            copy.name = tr(def->name);
        }
    }
    return copy;
}

QString PieceStyleCatalog::displayName(const QString& id)
{
    const Entry* entry = findAvailable(id);
    if (!entry) return tr(allBundledDefinitions().constFirst().name);
    if (entry->isCustom) return entry->name;
    if (const BundledDef* def = findBundledDef(entry->id)) {
        return tr(def->name);
    }
    return entry->name;
}

Family PieceStyleCatalog::family(const QString& id)
{
    const Entry* entry = findAvailable(id);
    return entry ? entry->family : Family::Standard;
}

QString PieceStyleCatalog::familyName(Family family)
{
    switch (family) {
    case Family::Torafu: return tr("虎斑");
    case Family::Wood: return tr("木肌");
    case Family::Tint: return tr("淡色");
    case Family::Deep: return tr("深色");
    case Family::Design: return tr("意匠");
    case Family::Chess: return tr("チェス");
    case Family::Alphabet: return tr("アルファベット");
    case Family::Custom: return tr("カスタム");
    case Family::TwoChar: return tr("2文字駒");
    case Family::Standard:
    case Family::Count:
        break;
    }
    return {};
}

const QList<Family>& PieceStyleCatalog::filterFamilies()
{
    static const QList<Family> order = {
        Family::Torafu, Family::Wood, Family::Tint, Family::Deep, Family::TwoChar,
        Family::Design, Family::Chess, Family::Alphabet, Family::Custom,
    };
    return order;
}

QString PieceStyleCatalog::resourcePrefix(const QString& id)
{
    ensureLoaded();
    const auto it = state().styleDirs.constFind(id);
    if (it == state().styleDirs.cend()) return QStringLiteral(":/pieces/");
    return withTrailingSlash(it.value());
}

QString PieceStyleCatalog::resolvePieceFile(const QString& id, const QString& fileName)
{
    if (!isSafeRelativeName(fileName)) return {};
    const QString fallback = QStringLiteral(":/pieces/") + fileName;
    ensureLoaded();
    const auto it = state().styleDirs.constFind(id);
    if (it == state().styleDirs.cend()) return fallback;

    const QString& canonicalStyleDir = it.value();
    QString canonicalFile;
    if (isSafeRegularFileWithin(QDir(canonicalStyleDir).filePath(fileName), canonicalStyleDir,
                                kMaxPieceImageBytes, canonicalFile)) {
        return canonicalFile;
    }
    return fallback;
}

PieceStyleCatalog::ResolvedPiece PieceStyleCatalog::resolvePiece(const QString& id, const QString& pieceName, bool gote)
{
    if (!isSafeRelativeName(pieceName)) return {};
    const QString side = gote ? QStringLiteral("Gote_") : QStringLiteral("Sente_");
    const QString fallbackPath = QStringLiteral(":/pieces/") + side + pieceName + QStringLiteral("45.svg");
    ensureLoaded();

    const auto customIt = state().customAssets.constFind(id);
    if (customIt != state().customAssets.cend()) {
        const auto assetIt = customIt.value().constFind(side + pieceName);
        const auto dirIt = state().styleDirs.constFind(id);
        if (assetIt != customIt.value().cend() && dirIt != state().styleDirs.cend()) {
            QString canonicalFile;
            if (isSafeRegularFileWithin(assetIt.value().filePath, dirIt.value(),
                                        kMaxPieceImageBytes, canonicalFile)) {
                return {canonicalFile, assetIt.value().rotate180};
            }
        }
        return {fallbackPath, false};
    }

    const QString fileName = side + pieceName + QStringLiteral("45.svg");
    return {resolvePieceFile(id, fileName), false};
}

QString PieceStyleCatalog::bundledPiecesDirectory()
{
    ensureLoaded();
    return state().bundledDir;
}

QString PieceStyleCatalog::customPiecesDirectory()
{
    return configuredCustomRoot();
}

void PieceStyleCatalog::setBundledPiecesDirectoryOverride(const QString& directory)
{
    state().bundledOverride = directory;
    reload();
}

void PieceStyleCatalog::clearBundledPiecesDirectoryOverride()
{
    state().bundledOverride.reset();
    reload();
}

void PieceStyleCatalog::setCustomPiecesDirectoryOverride(const QString& directory)
{
    state().customOverride = directory;
    reload();
}

void PieceStyleCatalog::clearCustomPiecesDirectoryOverride()
{
    state().customOverride.reset();
    reload();
}

void PieceStyleCatalog::reload()
{
    CatalogState& s = state();
    s.dirty = true;
    ++s.generation;
}

quint64 PieceStyleCatalog::generation()
{
    ensureLoaded();
    return state().generation;
}
