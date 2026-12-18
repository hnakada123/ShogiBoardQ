/// @file josekibookfile.cpp
/// @brief 定跡ファイル（.db / .ybb / .sbk / .bin）の統一ディスパッチ・拡張子判定・フィルタ定義の実装

#include "josekibookfile.h"

#include "josekibookio.h"
#include "josekibookregistry.h"

#include <QCoreApplication>
#include <QStringList>

#include <atomic>
#include <optional>

namespace {

std::atomic<qint64> g_onTheFlyThresholdBytes{JosekiBookFile::kDefaultOnTheFlyThresholdBytes};

bool hasCodecId(const QString &filePath, QLatin1StringView id)
{
    const JosekiBookCodec *codec = JosekiBookFormatRegistry::instance().findBySuffix(filePath);
    return codec != nullptr && codec->id() == id;
}

template <typename Predicate>
QString buildFileFilter(bool includeCombined, Predicate &&acceptCodec)
{
    const auto &codecs = JosekiBookFormatRegistry::instance().codecs();
    QStringList globs;
    QStringList parts;
    for (const JosekiBookCodec *codec : codecs) {
        if (!acceptCodec(*codec)) continue;
        globs.append(codec->globPattern());
        parts.append(codec->fileDialogFilter());
    }
    if (includeCombined && !globs.isEmpty()) {
        parts.prepend(QCoreApplication::translate("JosekiBookFile", "定跡ファイル (%1)").arg(globs.join(QLatin1Char(' '))));
    }
    parts.append(QCoreApplication::translate("JosekiBookFile", "すべてのファイル (*)"));
    return parts.join(QStringLiteral(";;"));
}

} // namespace

namespace JosekiBookFile {

JosekiLoadResult load(const QString &filePath, const CancelFlag &cancel)
{
    const JosekiBookCodec &codec = JosekiBookFormatRegistry::instance().codecForLoad(filePath);
    if (codec.alwaysOnTheFly()) {
        return codec.openOnTheFly(filePath, cancel);
    }

    const std::optional<qint64> fileSize = JosekiRegularFile::regularFileSize(filePath);
    const bool overThreshold = fileSize.has_value() && *fileSize > onTheFlyThresholdBytes();
    if (overThreshold && codec.canOpenOnTheFly()) {
        bool notSorted = false;
        JosekiLoadResult onTheFly = codec.openOnTheFly(filePath, cancel, &notSorted);
        if (onTheFly.success || onTheFly.canceled) return onTheFly;
        // 512MB 以下かつ非ソートの .db は全件メモリ読み込み（編集可能）へフォールバックする
        if (notSorted && codec.canLoadInMemory() && *fileSize <= JosekiBookLimits::kMaxBookBytes) {
            return codec.loadInMemory(filePath, cancel);
        }
        return onTheFly;
    }
    return codec.loadInMemory(filePath, cancel);
}

JosekiLoadResult loadInMemory(const QString &filePath, const CancelFlag &cancel)
{
    return JosekiBookFormatRegistry::instance().codecForLoad(filePath).loadInMemory(filePath, cancel);
}

JosekiSaveResult save(const QString &filePath, const JosekiBook &book, const CancelFlag &cancel)
{
    return JosekiBookFormatRegistry::instance().codecForSave(filePath).save(filePath, book, cancel);
}

bool isYbbSuffix(const QString &filePath)
{
    return hasCodecId(filePath, QLatin1StringView("ybb"));
}

bool isSbkSuffix(const QString &filePath)
{
    return hasCodecId(filePath, QLatin1StringView("sbk"));
}

bool isBinSuffix(const QString &filePath)
{
    return hasCodecId(filePath, QLatin1StringView("bin"));
}

bool hasBookSuffix(const QString &filePath)
{
    return JosekiBookFormatRegistry::instance().findBySuffix(filePath) != nullptr;
}

QString pathForSaving(const QString &filePath, const QString &selectedFilter)
{
    if (filePath.isEmpty() || hasBookSuffix(filePath)) return filePath;
    const JosekiBookFormatRegistry &registry = JosekiBookFormatRegistry::instance();
    for (const JosekiBookCodec *codec : registry.codecs()) {
        if (!codec->canSave()) continue;
        if (selectedFilter.endsWith(QStringLiteral("(%1)").arg(codec->globPattern()))) {
            return filePath + codec->suffix();
        }
    }
    return filePath + registry.defaultCodec().suffix();
}

QString fileFilter()
{
    return buildFileFilter(true, [](const JosekiBookCodec &) { return true; });
}

QString mergeFileFilter()
{
    return buildFileFilter(true, [](const JosekiBookCodec &codec) { return codec.canLoadInMemory(); });
}

QString saveFileFilter()
{
    return buildFileFilter(false, [](const JosekiBookCodec &codec) { return codec.canSave(); });
}

QString saveFilterFor(const QString &currentPath)
{
    const JosekiBookFormatRegistry &registry = JosekiBookFormatRegistry::instance();
    const JosekiBookCodec *codec = registry.findBySuffix(currentPath);
    if (codec && codec->canSave()) return codec->fileDialogFilter();
    return registry.defaultCodec().fileDialogFilter();
}

qint64 onTheFlyThresholdBytes()
{
    return g_onTheFlyThresholdBytes.load(std::memory_order_relaxed);
}

void setOnTheFlyThresholdBytesForTesting(qint64 bytes)
{
    g_onTheFlyThresholdBytes.store(bytes > 0 ? bytes : kDefaultOnTheFlyThresholdBytes, std::memory_order_relaxed);
}

} // namespace JosekiBookFile
