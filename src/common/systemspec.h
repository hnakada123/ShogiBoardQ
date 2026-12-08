#ifndef SYSTEMSPEC_H
#define SYSTEMSPEC_H

/// @file systemspec.h
/// @brief PC の CPU・メモリ仕様の検出と表現

#include <QString>
#include <QStringView>
#include <QtGlobal>

/// 検出した PC のハードウェア仕様（不明な項目は 0 または空文字）
struct SystemSpec
{
    int physicalCores = 0;                ///< 物理 CPU コア数（不明時は 0）
    int logicalThreads = 0;               ///< 論理 CPU スレッド数（不明時は 0）
    qint64 totalMemoryMb = 0;             ///< 総物理メモリ (MiB、不明時は 0)
    qint64 availableMemoryMb = 0;         ///< 利用可能メモリ目安 (MiB、不明時は 0)
    QString cpuModel;                     ///< CPU モデル名（不明時は空文字）
    bool is64Bit = (sizeof(void*) >= 8);  ///< 64bit プロセスか

    bool hasCpuInfo() const { return logicalThreads > 0; }
    bool hasMemoryInfo() const { return totalMemoryMb > 0; }
    bool hasAnyInfo() const { return hasCpuInfo() || hasMemoryInfo(); }

    /// 物理コア数が不明なときは論理スレッド数にフォールバックする
    int effectivePhysicalCores() const { return physicalCores > 0 ? physicalCores : logicalThreads; }
};

namespace SystemSpecDetector {

/// 現在の実行環境の CPU・メモリ仕様を検出する（外部プロセスは起動しない）
SystemSpec detect();

/// Linux /proc/cpuinfo の解析結果（単体テストからも利用）
struct LinuxCpuInfoResult
{
    int physicalCores = 0;
    QString cpuModel;
};

/// Linux /proc/meminfo の解析結果（単体テストからも利用）
struct LinuxMemInfoResult
{
    qint64 totalMemoryMb = 0;
    qint64 availableMemoryMb = 0;
};

LinuxCpuInfoResult parseLinuxCpuInfo(QStringView content);
LinuxMemInfoResult parseLinuxMemInfo(QStringView content);

} // namespace SystemSpecDetector

#endif // SYSTEMSPEC_H
