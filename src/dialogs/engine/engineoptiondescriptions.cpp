/// @file engineoptiondescriptions.cpp
/// @brief USIエンジンオプション説明データベースの実装

#include "engineoptiondescriptions.h"

#include <QLatin1StringView>

#include <cstddef>

namespace {

using Category = EngineOptionCategory;

struct OptionEntry {
    const char* name;
    Category category;
    const char* description;
};

/// YaneuraOu 系・Shidare 系で説明とカテゴリが共通する標準 USI オプション
constexpr OptionEntry kCommonUsiOptions[] = {
    // 基本設定
    {"Threads", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "探索に使用するスレッド数")},
    {"USI_Hash", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "置換表サイズ(MB)")},
    {"MultiPV", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "出力する候補手の数")},
    // 思考設定
    {"USI_Ponder", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "相手の手番中の先読み")},
    {"NodesLimit", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "探索ノード数の上限(0で無制限)")},
    {"GenerateAllLegalMoves", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "すべての合法手の生成")},
    // 時間制御
    {"NetworkDelay", Category::TimeControl, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "通信遅延補正(ミリ秒)")},
    {"NetworkDelay2", Category::TimeControl, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "秒読み時の最大遅延補正(ミリ秒)")},
    {"MinimumThinkingTime", Category::TimeControl, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "最小思考時間(ミリ秒)")},
    {"SlowMover", Category::TimeControl, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "序盤の時間配分調整(100が標準)")},
    // 定跡設定
    {"USI_OwnBook", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "エンジン内蔵定跡の使用")},
    {"BookFile", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "使用する定跡ファイル")},
    {"BookDir", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡フォルダのパス")},
    // 対局ルール
    {"EnteringKingRule", Category::GameRule, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "入玉時の勝敗判定ルール")},
    {"MaxMovesToDraw", Category::GameRule, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "引き分けとなる手数(0で無効)")},
    {"ResignValue", Category::GameRule, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "投了する評価値")},
};

/// YaneuraOu 系固有オプション
constexpr OptionEntry kYaneuraouOptions[] = {
    // 基本設定
    {"EvalDir", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "評価関数フォルダのパス")},
    {"FV_SCALE", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "評価関数のスケーリング係数")},
    // 思考設定
    {"Stochastic_Ponder", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "Ponder時の確率的な応手予測")},
    {"DepthLimit", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "探索の最大深さ(0で無制限)")},
    {"ConsiderationMode", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "検討モードの有効化")},
    {"OutputFailLHPV", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "fail-low/fail-high時の読み筋出力")},
    {"PvInterval", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "読み筋の出力間隔(ミリ秒)")},
    // 時間制御
    {"RoundUpToFullSecond", Category::TimeControl, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "消費時間の秒単位切り上げ")},
    // 定跡設定
    {"BookMoves", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡を使用する手数の上限")},
    {"BookIgnoreRate", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡を無視する確率(%)")},
    {"BookOnTheFly", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡の部分読み込み")},
    {"NarrowBook", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "最善手に近い定跡手のみの選択")},
    {"BookEvalDiff", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡の評価値差の許容範囲")},
    {"BookEvalBlackLimit", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "先手番での定跡採用の評価値下限")},
    {"BookEvalWhiteLimit", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "後手番での定跡採用の評価値下限")},
    {"BookDepthLimit", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡として採用する最小探索深さ（0で深さを問わない）")},
    {"ConsiderBookMoveCount", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡選択時の出現頻度考慮")},
    {"BookPvMoves", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡の読み筋出力手数")},
    {"IgnoreBookPly", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡の局面の手数を無視（手数違いの同じ局面にも定跡を使う）")},
    {"FlippedBook", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "後手定跡の先手定跡からの反転生成")},
    // 対局ルール
    {"DrawValueBlack", Category::GameRule, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "先手番での引き分けの評価値")},
    {"DrawValueWhite", Category::GameRule, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "後手番での引き分けの評価値")},
    // その他
    {"NumaPolicy", Category::Other, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "NUMAメモリ割り当てポリシー")},
    {"DebugLogFile", Category::Other, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "デバッグログの出力先ファイル")},
};

/// Gikou（技巧）系オプション
constexpr OptionEntry kGikouOptions[] = {
    // 基本設定
    {"Threads", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "探索に使用するスレッド数")},
    {"MultiPV", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "候補手の数")},
    {"DepthLimit", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "読みの深さ（強さのレベル調節用）")},
    // 定跡設定
    {"OwnBook", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡の使用")},
    {"BookFile", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡ファイル(戦型選択用)")},
    {"BookMaxPly", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "定跡使用の手数上限")},
    {"NarrowBook", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "低勝率の定跡手の除外")},
    {"TinyBook", Category::Book, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "低出現頻度の定跡手の除外")},
    // 時間制御
    {"MinThinkingTime", Category::TimeControl, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "最小思考時間(ミリ秒)")},
    {"ByoyomiMargin", Category::TimeControl, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "秒読み時の余裕(ミリ秒)")},
    {"SuddenDeathMargin", Category::TimeControl, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "切れ負けルール時の余裕(秒)")},
    {"FischerMargin", Category::TimeControl, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "フィッシャールール時の余裕(ミリ秒)")},
    // 対局ルール
    {"ResignScore", Category::GameRule, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "技巧が投了する評価値")},
    {"DrawScore", Category::GameRule, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "千日手の評価値")},
};

/// Shidare（旧 Hayanagi 系を含む）固有オプション
constexpr OptionEntry kShidareOptions[] = {
    // 基本設定
    {"Hash", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "置換表サイズ(MB)")},
    {"USI_LimitStrength", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "強さ制限の有効化")},
    {"USI_Strength", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "強さレベル（-15〜6。大きいほど強い）")},
    {"EvalFile", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "NNUE評価関数ファイルのパス（<empty>で手作り評価を使用）")},
    {"EvalWeights", Category::Basic, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "手作り評価関数(HCE)の重み係数ファイル")},
    // 思考設定
    {"USI_AnalyseMode", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "検討・解析モードの有効化")},
    {"USI_ShowCurrLine", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "現在探索中の読み筋の出力")},
    {"USI_ShowRefutations", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "反証手の出力")},
    {"UseLearnedTsumeOrder", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "詰み探索(df-pn)で学習済みの王手順序を使用")},
    {"PostSearchLevel", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "詰み探索(go mate)で最短手数の検証を行うか（None/MinLength）")},
    {"RootIsAndNodeIfChecked", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "詰み探索の開始局面で王手がかかっている場合に玉方手番(ANDノード)として扱う")},
    {"TsumeMode", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "詰将棋モードの有効化")},
    {"UseReverseFutility", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "浅い非PVノードのReverse Futility枝刈り（標準は有効）")},
    {"UseNullMove", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "Null Move枝刈りの有効化（標準は有効）")},
    {"UseQsearchPruning", Category::Thinking, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "静止探索でのSEE/delta枝刈り（標準は有効）")},
    // 時間制御
    {"UseStateSpaceTime", Category::TimeControl, QT_TRANSLATE_NOOP("EngineOptionDescriptions", "状態空間フィルタによる適応的時間管理")},
};

template <std::size_t N>
const OptionEntry* findInTable(const OptionEntry (&table)[N], const QString& optionName)
{
    for (const OptionEntry& entry : table) {
        if (optionName == QLatin1StringView(entry.name)) return &entry;
    }
    return nullptr;
}

} // namespace

// ============================================================
// エンジン判定
// ============================================================

bool EngineOptionDescriptions::isYaneuraOuEngine(const QString& engineName)
{
    return engineName.contains(QStringLiteral("YaneuraOu"), Qt::CaseInsensitive)
        || engineName.contains(QStringLiteral("やねうら王"), Qt::CaseInsensitive);
}

bool EngineOptionDescriptions::isGikouEngine(const QString& engineName)
{
    return engineName.contains(QStringLiteral("Gikou"), Qt::CaseInsensitive)
        || engineName.contains(QStringLiteral("技巧"), Qt::CaseInsensitive);
}

bool EngineOptionDescriptions::isShidareEngine(const QString& engineName)
{
    return engineName.contains(QStringLiteral("Shidare"), Qt::CaseInsensitive)
        || engineName.contains(QStringLiteral("Hayanagi"), Qt::CaseInsensitive);
}

// ============================================================
// 説明・カテゴリ取得
// ============================================================

namespace {

const OptionEntry* lookupEntry(const QString& engineName, const QString& optionName,
                               bool isYaneuraOu, bool isGikou, bool isShidare)
{
    Q_UNUSED(engineName);
    if (isYaneuraOu) {
        if (const OptionEntry* e = findInTable(kYaneuraouOptions, optionName)) return e;
        return findInTable(kCommonUsiOptions, optionName);
    }
    if (isGikou) {
        return findInTable(kGikouOptions, optionName);
    }
    if (isShidare) {
        if (const OptionEntry* e = findInTable(kShidareOptions, optionName)) return e;
        return findInTable(kCommonUsiOptions, optionName);
    }
    return nullptr;
}

} // namespace

QString EngineOptionDescriptions::description(const QString& engineName, const QString& optionName)
{
    const OptionEntry* entry = lookupEntry(
        engineName, optionName, isYaneuraOuEngine(engineName), isGikouEngine(engineName), isShidareEngine(engineName));
    return entry ? tr(entry->description) : QString();
}

EngineOptionCategory EngineOptionDescriptions::category(const QString& engineName, const QString& optionName)
{
    const OptionEntry* entry = lookupEntry(
        engineName, optionName, isYaneuraOuEngine(engineName), isGikouEngine(engineName), isShidareEngine(engineName));
    return entry ? entry->category : EngineOptionCategory::Other;
}

QString EngineOptionDescriptions::categoryDisplayName(EngineOptionCategory category)
{
    switch (category) {
    case EngineOptionCategory::Basic:
        return tr("基本設定");
    case EngineOptionCategory::Thinking:
        return tr("思考設定");
    case EngineOptionCategory::TimeControl:
        return tr("時間制御");
    case EngineOptionCategory::Book:
        return tr("定跡設定");
    case EngineOptionCategory::GameRule:
        return tr("対局ルール");
    case EngineOptionCategory::Other:
    default:
        return tr("その他");
    }
}

QList<EngineOptionCategory> EngineOptionDescriptions::allCategories()
{
    return {
        EngineOptionCategory::Basic,
        EngineOptionCategory::Thinking,
        EngineOptionCategory::TimeControl,
        EngineOptionCategory::Book,
        EngineOptionCategory::GameRule,
        EngineOptionCategory::Other
    };
}
