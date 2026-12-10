/// @file systemspec.cpp
/// @brief PC の CPU・メモリ仕様の検出実装（Linux / Windows / macOS）

#include "systemspec.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QPair>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>
#include <vector>

#if defined(Q_OS_LINUX)
#include <unistd.h>
#elif defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <QSettings>
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <mach/mach.h>
#include <mach/mach_host.h>
#include <sys/sysctl.h>
#endif

namespace SystemSpecDetector {

namespace {

constexpr qint64 kBytesPerMiB = 1024LL * 1024LL;
constexpr qint64 kKiBPerMiB = 1024LL;

/// "Key : Value" 形式の行から値を取り出す（コロンが無ければ空文字）
QStringView extractColonValue(QStringView line)
{
    const qsizetype colon = line.indexOf(u':');
    if (colon < 0) return {};
    return line.mid(colon + 1).trimmed();
}

/// 先頭の 10 進非負整数を抽出する（"/proc/meminfo" 等の "16384000 kB" 対応）
bool parseLeadingNonNegativeInt64(QStringView text, qint64& out)
{
    const QStringView trimmed = text.trimmed();
    qsizetype end = 0;
    while (end < trimmed.size() && trimmed.at(end).isDigit()) ++end;
    if (end == 0) return false;
    bool ok = false;
    const qint64 value = trimmed.left(end).toLongLong(&ok);
    if (!ok || value < 0) return false;
    out = value;
    return true;
}

/// 検出値の整合性を整える
void normalizeSpec(SystemSpec& spec)
{
    if (spec.logicalThreads < 0) spec.logicalThreads = 0;
    if (spec.physicalCores < 0) spec.physicalCores = 0;
    if (spec.logicalThreads > 0 && spec.physicalCores > spec.logicalThreads) {
        spec.physicalCores = spec.logicalThreads;
    }
    if (spec.totalMemoryMb < 0) spec.totalMemoryMb = 0;
    if (spec.availableMemoryMb < 0) spec.availableMemoryMb = 0;
    if (spec.totalMemoryMb > 0 && spec.availableMemoryMb > spec.totalMemoryMb) {
        spec.availableMemoryMb = spec.totalMemoryMb;
    }
    spec.cpuModel = spec.cpuModel.simplified();
}

#if defined(Q_OS_LINUX)

QString readSmallTextFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
    return QString::fromUtf8(file.readAll());
}

/// /sys/devices/system/cpu/cpu*/topology/{core_cpus_list,thread_siblings_list} から物理コア数を数える
int detectLinuxPhysicalCoresFromSysfs()
{
    QDir cpuRoot(QStringLiteral("/sys/devices/system/cpu"));
    if (!cpuRoot.exists()) return 0;

    const QStringList entries = cpuRoot.entryList({QStringLiteral("cpu[0-9]*")}, QDir::Dirs);
    QSet<QString> uniqueGroups;
    for (const QString& entry : entries) {
        const QString base = cpuRoot.filePath(entry) + QStringLiteral("/topology/");
        QString group = readSmallTextFile(base + QStringLiteral("core_cpus_list")).trimmed();
        if (group.isEmpty()) {
            group = readSmallTextFile(base + QStringLiteral("thread_siblings_list")).trimmed();
        }
        if (!group.isEmpty()) {
            const QString pkg = readSmallTextFile(base + QStringLiteral("physical_package_id")).trimmed();
            uniqueGroups.insert(pkg + QLatin1Char(':') + group);
        }
    }
    return static_cast<int>(uniqueGroups.size());
}

void detectLinux(SystemSpec& spec)
{
    int logical = QThread::idealThreadCount();
    if (logical <= 0) {
        const long nproc = ::sysconf(_SC_NPROCESSORS_ONLN);
        if (nproc > 0) logical = static_cast<int>(nproc);
    }
    spec.logicalThreads = std::max(0, logical);

    const QString cpuInfoText = readSmallTextFile(QStringLiteral("/proc/cpuinfo"));
    if (!cpuInfoText.isEmpty()) {
        const LinuxCpuInfoResult cpu = parseLinuxCpuInfo(cpuInfoText);
        spec.physicalCores = cpu.physicalCores;
        spec.cpuModel = cpu.cpuModel;
    }
    if (spec.physicalCores <= 0) {
        spec.physicalCores = detectLinuxPhysicalCoresFromSysfs();
    }

    const QString memInfoText = readSmallTextFile(QStringLiteral("/proc/meminfo"));
    if (!memInfoText.isEmpty()) {
        const LinuxMemInfoResult mem = parseLinuxMemInfo(memInfoText);
        spec.totalMemoryMb = mem.totalMemoryMb;
        spec.availableMemoryMb = mem.availableMemoryMb;
    }
    if (spec.totalMemoryMb <= 0) {
        const long pages = ::sysconf(_SC_PHYS_PAGES);
        const long pageSize = ::sysconf(_SC_PAGESIZE);
        if (pages > 0 && pageSize > 0) {
            spec.totalMemoryMb = (static_cast<qint64>(pages) * static_cast<qint64>(pageSize)) / kBytesPerMiB;
        }
    }
}

#elif defined(Q_OS_WIN)

int detectWindowsPhysicalCores()
{
    DWORD length = 0;
    ::GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length);
    if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER || length == 0) return 0;

    std::vector<std::byte> buffer(length);
    auto* info = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data());
    if (!::GetLogicalProcessorInformationEx(RelationProcessorCore, info, &length)) return 0;

    int cores = 0;
    DWORD offset = 0;
    constexpr DWORD kHeaderSize = static_cast<DWORD>(offsetof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Processor));
    while (offset < length && (length - offset) >= kHeaderSize) {
        auto* current = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data() + offset);
        if (current->Size < kHeaderSize || current->Size > (length - offset)) break;
        if (current->Relationship == RelationProcessorCore) ++cores;
        offset += current->Size;
    }
    return cores;
}

void detectWindows(SystemSpec& spec)
{
    int logical = QThread::idealThreadCount();
    if (logical <= 0) {
        SYSTEM_INFO sysInfo{};
        ::GetSystemInfo(&sysInfo);
        logical = static_cast<int>(sysInfo.dwNumberOfProcessors);
    }
    spec.logicalThreads = std::max(0, logical);
    spec.physicalCores = detectWindowsPhysicalCores();

    MEMORYSTATUSEX memStatus{};
    memStatus.dwLength = sizeof(memStatus);
    if (::GlobalMemoryStatusEx(&memStatus)) {
        spec.totalMemoryMb = static_cast<qint64>(memStatus.ullTotalPhys / static_cast<DWORDLONG>(kBytesPerMiB));
        spec.availableMemoryMb = static_cast<qint64>(memStatus.ullAvailPhys / static_cast<DWORDLONG>(kBytesPerMiB));
    }

    QSettings reg(QStringLiteral("HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"),
                  QSettings::NativeFormat);
    spec.cpuModel = reg.value(QStringLiteral("ProcessorNameString")).toString().trimmed();
}

#elif defined(Q_OS_MACOS)

template <typename T>
bool readSysctlValue(const char* name, T& out)
{
    size_t size = sizeof(T);
    return ::sysctlbyname(name, &out, &size, nullptr, 0) == 0 && size == sizeof(T);
}

QString readSysctlString(const char* name)
{
    size_t size = 0;
    if (::sysctlbyname(name, nullptr, &size, nullptr, 0) != 0 || size == 0) return {};
    std::vector<char> buffer(size);
    if (::sysctlbyname(name, buffer.data(), &size, nullptr, 0) != 0) return {};
    const size_t len = ::strnlen(buffer.data(), size);
    return QString::fromUtf8(buffer.data(), static_cast<qsizetype>(len)).trimmed();
}

void detectMacOs(SystemSpec& spec)
{
    int logical = 0;
    if (readSysctlValue("hw.logicalcpu", logical) && logical > 0) {
        spec.logicalThreads = logical;
    } else {
        spec.logicalThreads = std::max(0, QThread::idealThreadCount());
    }

    int physical = 0;
    if (readSysctlValue("hw.physicalcpu", physical) && physical > 0) {
        spec.physicalCores = physical;
    }

    uint64_t memSize = 0;
    if (readSysctlValue("hw.memsize", memSize) && memSize > 0) {
        spec.totalMemoryMb = static_cast<qint64>(memSize / static_cast<uint64_t>(kBytesPerMiB));
    }

    mach_port_t host = ::mach_host_self();
    vm_size_t pageSize = 0;
    vm_statistics64_data_t vmStat{};
    mach_msg_type_number_t count = HOST_VM_INFO64_COUNT;
    if (::host_page_size(host, &pageSize) == KERN_SUCCESS
        && ::host_statistics64(host, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vmStat), &count)
               == KERN_SUCCESS) {
        const uint64_t availPages = static_cast<uint64_t>(vmStat.free_count)
                                  + static_cast<uint64_t>(vmStat.inactive_count)
                                  + static_cast<uint64_t>(vmStat.speculative_count);
        const uint64_t availBytes = availPages * static_cast<uint64_t>(pageSize);
        spec.availableMemoryMb = static_cast<qint64>(availBytes / static_cast<uint64_t>(kBytesPerMiB));
    }

    spec.cpuModel = readSysctlString("machdep.cpu.brand_string");
}

#endif

} // namespace

LinuxCpuInfoResult parseLinuxCpuInfo(QStringView content)
{
    LinuxCpuInfoResult result;
    QSet<QPair<int, int>> physicalCorePairs;
    QSet<int> physicalIds;
    int fallbackCpuCores = 0;
    QString fallbackModel;

    bool hasPhysicalId = false;
    bool hasCoreId = false;
    int currentPhysicalId = 0;
    int currentCoreId = 0;

    const auto flushBlock = [&]() {
        if (hasPhysicalId && hasCoreId) {
            physicalCorePairs.insert(qMakePair(currentPhysicalId, currentCoreId));
        }
        hasPhysicalId = false;
        hasCoreId = false;
        currentPhysicalId = 0;
        currentCoreId = 0;
    };

    const auto lines = content.split(u'\n');
    for (QStringView rawLine : lines) {
        const QStringView line = rawLine.trimmed();
        if (line.isEmpty()) {
            flushBlock();
            continue;
        }
        const qsizetype colon = line.indexOf(u':');
        if (colon <= 0) continue;

        const QStringView key = line.left(colon).trimmed();
        const QStringView val = line.mid(colon + 1).trimmed();

        if (key == u"processor") {
            flushBlock();
        } else if (key == u"physical id") {
            bool ok = false;
            const int id = val.toInt(&ok);
            if (ok) {
                currentPhysicalId = id;
                hasPhysicalId = true;
                physicalIds.insert(id);
            }
        } else if (key == u"core id") {
            bool ok = false;
            const int id = val.toInt(&ok);
            if (ok) {
                currentCoreId = id;
                hasCoreId = true;
            }
        } else if (key == u"cpu cores" && fallbackCpuCores <= 0) {
            bool ok = false;
            const int cores = val.toInt(&ok);
            if (ok && cores > 0) fallbackCpuCores = cores;
        } else if (key == u"model name" && result.cpuModel.isEmpty() && !val.isEmpty()) {
            result.cpuModel = val.toString().simplified();
        } else if ((key == u"Model" || key == u"Hardware") && fallbackModel.isEmpty() && !val.isEmpty()) {
            fallbackModel = val.toString().simplified();
        }
    }
    flushBlock();

    if (result.cpuModel.isEmpty()) result.cpuModel = fallbackModel;

    if (!physicalCorePairs.isEmpty()) {
        result.physicalCores = static_cast<int>(physicalCorePairs.size());
    } else if (fallbackCpuCores > 0) {
        const qint64 socketCount = physicalIds.size();
        const qint64 sockets = std::max<qint64>(1, socketCount);
        const qint64 maxInt = std::numeric_limits<int>::max();
        const qint64 product = (fallbackCpuCores > maxInt / sockets)
            ? maxInt
            : static_cast<qint64>(fallbackCpuCores) * sockets;
        result.physicalCores = static_cast<int>(product);
    }
    return result;
}

LinuxMemInfoResult parseLinuxMemInfo(QStringView content)
{
    LinuxMemInfoResult result;
    qint64 totalKb = 0;
    qint64 availableKb = -1;
    qint64 freeKb = 0;
    qint64 buffersKb = 0;
    qint64 cachedKb = 0;
    bool hasFreeFallback = false;

    const auto lines = content.split(u'\n');
    for (QStringView rawLine : lines) {
        const QStringView line = rawLine.trimmed();
        if (line.isEmpty()) continue;
        const QStringView val = extractColonValue(line);
        if (val.isEmpty()) continue;

        qint64 parsed = 0;
        if (line.startsWith(u"MemTotal:") && parseLeadingNonNegativeInt64(val, parsed)) {
            totalKb = parsed;
        } else if (line.startsWith(u"MemAvailable:") && parseLeadingNonNegativeInt64(val, parsed)) {
            availableKb = parsed;
        } else if (line.startsWith(u"MemFree:") && parseLeadingNonNegativeInt64(val, parsed)) {
            freeKb = parsed;
            hasFreeFallback = true;
        } else if (line.startsWith(u"Buffers:") && parseLeadingNonNegativeInt64(val, parsed)) {
            buffersKb = parsed;
            hasFreeFallback = true;
        } else if (line.startsWith(u"Cached:") && parseLeadingNonNegativeInt64(val, parsed)) {
            cachedKb = parsed;
            hasFreeFallback = true;
        }
    }

    if (totalKb > 0) result.totalMemoryMb = totalKb / kKiBPerMiB;
    if (availableKb >= 0) {
        result.availableMemoryMb = availableKb / kKiBPerMiB;
    } else if (hasFreeFallback) {
        const qint64 sumMb = (freeKb / kKiBPerMiB) + (buffersKb / kKiBPerMiB) + (cachedKb / kKiBPerMiB);
        const qint64 remKb = (freeKb % kKiBPerMiB) + (buffersKb % kKiBPerMiB) + (cachedKb % kKiBPerMiB);
        result.availableMemoryMb = sumMb + (remKb / kKiBPerMiB);
    }
    return result;
}

SystemSpec detect()
{
    SystemSpec spec;
#if defined(Q_OS_LINUX)
    detectLinux(spec);
#elif defined(Q_OS_WIN)
    detectWindows(spec);
#elif defined(Q_OS_MACOS)
    detectMacOs(spec);
#else
    spec.logicalThreads = std::max(0, QThread::idealThreadCount());
#endif
    normalizeSpec(spec);
    return spec;
}

} // namespace SystemSpecDetector
