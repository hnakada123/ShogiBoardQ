/// @file josekibookfile.cpp
/// @brief 定跡ファイル（.db / .ybb / .sbk / .bin）の統一ディスパッチ・拡張子判定・フィルタ定義の実装

#include "josekibookfile.h"

#include "josekibookio.h"
#include "josekibookregistry.h"

#include <QCoreApplication>

#include <atomic>
#include <optional>

namespace {

constexpr char kDbSuffix[] = ".db";
constexpr char kYbbSuffix[] = ".ybb";
constexpr char kSbkSuffix[] = ".sbk";
constexpr char kBinSuffix[] = ".bin";

std::atomic<qint64> g_onTheFlyThresholdBytes{JosekiBookFile::kDefaultOnTheFlyThresholdBytes};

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
    return filePath.endsWith(QLatin1String(kYbbSuffix), Qt::CaseInsensitive);
}

bool isSbkSuffix(const QString &filePath)
{
    return filePath.endsWith(QLatin1String(kSbkSuffix), Qt::CaseInsensitive);
}

bool isBinSuffix(const QString &filePath)
{
    return filePath.endsWith(QLatin1String(kBinSuffix), Qt::CaseInsensitive);
}

bool hasBookSuffix(const QString &filePath)
{
    return filePath.endsWith(QLatin1String(kDbSuffix), Qt::CaseInsensitive)
           || isYbbSuffix(filePath)
           || isSbkSuffix(filePath)
           || isBinSuffix(filePath);
}

QString pathForSaving(const QString &filePath, const QString &selectedFilter)
{
    if (filePath.isEmpty() || hasBookSuffix(filePath)) return filePath;
    if (selectedFilter.endsWith(QLatin1String("(*.ybb)"))) return filePath + QLatin1String(kYbbSuffix);
    if (selectedFilter.endsWith(QLatin1String("(*.sbk)"))) return filePath + QLatin1String(kSbkSuffix);
    return filePath + QLatin1String(kDbSuffix);
}

QString fileFilter()
{
    return QCoreApplication::translate(
        "JosekiBookFile",
        "定跡ファイル (*.db *.ybb *.sbk *.bin);;やねうら王定跡ファイル (*.db);;やねうら王バイナリ定跡ファイル (*.ybb);;ShogiGUI定跡ファイル (*.sbk);;Apery定跡ファイル (*.bin);;すべてのファイル (*)");
}

QString mergeFileFilter()
{
    return QCoreApplication::translate(
        "JosekiBookFile",
        "定跡ファイル (*.db *.ybb *.sbk);;やねうら王定跡ファイル (*.db);;やねうら王バイナリ定跡ファイル (*.ybb);;ShogiGUI定跡ファイル (*.sbk);;すべてのファイル (*)");
}

QString saveFileFilter()
{
    return QCoreApplication::translate(
        "JosekiBookFile",
        "やねうら王定跡ファイル (*.db);;やねうら王バイナリ定跡ファイル (*.ybb);;ShogiGUI定跡ファイル (*.sbk);;すべてのファイル (*)");
}

QString saveFilterFor(const QString &currentPath)
{
    if (isYbbSuffix(currentPath)) {
        return QCoreApplication::translate("JosekiBookFile", "やねうら王バイナリ定跡ファイル (*.ybb)");
    }
    if (isSbkSuffix(currentPath)) {
        return QCoreApplication::translate("JosekiBookFile", "ShogiGUI定跡ファイル (*.sbk)");
    }
    return QCoreApplication::translate("JosekiBookFile", "やねうら王定跡ファイル (*.db)");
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
