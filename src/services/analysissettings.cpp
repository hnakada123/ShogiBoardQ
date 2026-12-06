/// @file analysissettings.cpp
/// @brief 解析・検討設定の永続化実装

#include "analysissettings.h"

namespace AnalysisSettings {

namespace {
constexpr char kThinkingViewColumnWidthsFmt[] = "ThinkingView/columnWidths%1";
constexpr char kKifuAnalysisColumnWidths[] = "KifuAnalysis/columnWidths";
constexpr char kArrayWidth[] = "width";
} // namespace

ListSetting<int> thinkingViewColumnWidths(ThinkingTable table)
{
    return ListSetting<int>{
        QString::fromLatin1(kThinkingViewColumnWidthsFmt).arg(static_cast<int>(table)),
        kArrayWidth};
}

ListSetting<int> kifuAnalysisColumnWidths()
{
    return ListSetting<int>{QString::fromLatin1(kKifuAnalysisColumnWidths), kArrayWidth};
}

} // namespace AnalysisSettings
