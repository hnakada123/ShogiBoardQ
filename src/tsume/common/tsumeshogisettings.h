#ifndef TSUMESHOGISETTINGS_H
#define TSUMESHOGISETTINGS_H

/// @file tsumeshogisettings.h
/// @brief 詰将棋の設定の宣言
///
/// 詰将棋を解く画面・詰将棋問題一覧・詰将棋局面生成ダイアログの設定。

#include <QString>
#include <QSize>
#include <QtGlobal>
#include "boardsquaresize.h"
#include "setting.h"
#include "settingscommon.h"
#include "tsumegeneratorlimits.h"

namespace TsumeshogiSettings {

/// 詰将棋を解くダイアログの大きさ（閉じたときに DialogFontScale が保存する）
inline constexpr SettingKey<QSize> playDialogSize{"TsumePlay/size", QSize(760, 760)};
/// 詰将棋を解く画面の「応手の一覧」のウィンドウの大きさ（閉じたときに DialogFontScale が保存する）
inline constexpr SettingKey<QSize> replyListWindowSize{"TsumePlay/replyListSize", QSize(560, 480)};
/// 詰将棋を解く画面の「この駒の働きを調べる」のウィンドウの大きさ（閉じたときに DialogFontScale が保存する）
inline constexpr SettingKey<QSize> pieceRoleWindowSize{"TsumePlay/pieceRoleSize", QSize(620, 520)};
/// 解く画面の判定時間は問題一覧の値（CollectionPreferences::timeoutSec）だけで、ここには持たない
struct PlayPreferences {
    int squareSize = 42;       // 盤のマスの幅（範囲は BoardSquareSize）
    bool boardRotated = false; // 攻方を下にした標準の向きから回転しているか

    /// 範囲に収めた値
    static PlayPreferences normalizedOf(PlayPreferences preferences)
    {
        preferences.squareSize = qBound(BoardSquareSize::kMin, preferences.squareSize, BoardSquareSize::kMax);
        return preferences;
    }
};
/// 詰将棋を解くダイアログの設定（既定値は PlayPreferences の既定値。マスの幅は範囲に収める）
inline const StructSetting<PlayPreferences> playPreferences{
    {SettingField<PlayPreferences>::of("TsumePlay/squareSize", &PlayPreferences::squareSize),
     SettingField<PlayPreferences>::of("TsumePlay/boardRotated", &PlayPreferences::boardRotated)},
    &PlayPreferences::normalizedOf};

/// 詰将棋問題一覧の大きさ（閉じたときに DialogFontScale が保存する）
inline constexpr SettingKey<QSize> collectionDialogSize{"TsumeCollection/size", QSize(1100, 800)};
struct CollectionPreferences {
    /// 判定時間（秒）の範囲。問題一覧と、そこから開く解く画面の欄で共通
    static constexpr int kMinTimeoutSec = 1;
    static constexpr int kMaxTimeoutSec = 600;

    QString lastFile;
    int pageSize = 10;
    int page = 1;
    int filter = 0;
    int timeoutSec = 5;  ///< 判定時間（秒）。解く画面で変えた値も一覧に戻って保存する

    /// 範囲に収めた値
    static CollectionPreferences normalizedOf(CollectionPreferences preferences)
    {
        preferences.pageSize = qBound(1, preferences.pageSize, 100);
        preferences.page = qMax(1, preferences.page);
        preferences.filter = qBound(0, preferences.filter, 3);
        preferences.timeoutSec = qBound(kMinTimeoutSec, preferences.timeoutSec, kMaxTimeoutSec);
        return preferences;
    }
};
/// 詰将棋問題一覧の設定（既定値は CollectionPreferences の既定値。判定時間は範囲に収める）
inline const StructSetting<CollectionPreferences> collectionPreferences{
    {SettingField<CollectionPreferences>::of("TsumeCollection/file", &CollectionPreferences::lastFile),
     SettingField<CollectionPreferences>::of("TsumeCollection/pageSize", &CollectionPreferences::pageSize),
     SettingField<CollectionPreferences>::of("TsumeCollection/page", &CollectionPreferences::page),
     SettingField<CollectionPreferences>::of("TsumeCollection/filter", &CollectionPreferences::filter),
     SettingField<CollectionPreferences>::of("TsumeCollection/timeout", &CollectionPreferences::timeoutSec)},
    &CollectionPreferences::normalizedOf};

/// 詰将棋対局・問題一覧の文字サイズ（それぞれ独立、デフォルト: 10。範囲は SettingsCommon::kMinFontSize〜kMaxFontSize）
inline constexpr BoundedSettingKey<int> tsumePlayFontSize{
    "FontSize/tsumePlay", 10, SettingsCommon::kMinFontSize, SettingsCommon::kMaxFontSize};
inline constexpr BoundedSettingKey<int> tsumeCollectionFontSize{
    "FontSize/tsumeCollection", 10, SettingsCommon::kMinFontSize, SettingsCommon::kMaxFontSize};
/// 詰将棋を解く画面の「応手の一覧」の文字サイズ（デフォルト: 10）
inline constexpr BoundedSettingKey<int> tsumeReplyListFontSize{
    "FontSize/tsumeReplyList", 10, SettingsCommon::kMinFontSize, SettingsCommon::kMaxFontSize};
/// 詰将棋を解く画面の「この駒の働きを調べる」の文字サイズ（デフォルト: 10）
inline constexpr BoundedSettingKey<int> tsumePieceRoleFontSize{
    "FontSize/tsumePieceRole", 10, SettingsCommon::kMinFontSize, SettingsCommon::kMaxFontSize};

/// ファイル保存で最後に使用したディレクトリ
inline constexpr SettingKey<QString> tsumeshogiGeneratorLastSaveDirectory{"TsumeshogiGenerator/lastSaveDirectory"};

/// ダイアログのウィンドウサイズ（デフォルト: 840x840）
inline constexpr SettingKey<QSize> tsumeshogiGeneratorDialogSize{"SizeRelated/tsumeshogiGeneratorDialogSize", QSize(840, 840)};

/// ダイアログのフォントサイズ（デフォルト: 10）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorFontSize{"FontSize/tsumeshogiGenerator", 10, 8, 24};


/// 詰将棋生成の条件の範囲（正本は src/tsume/common/tsumegeneratorlimits.h）
using GeneratorLimits = TsumeGeneratorLimits;

/// 目標手数（デフォルト: 3。奇数）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorTargetMoves{
    "TsumeshogiGenerator/targetMoves", GeneratorLimits::kDefaultTargetMoves,
    GeneratorLimits::kMinTargetMoves, GeneratorLimits::kMaxTargetMoves};

/// 以前の版が保存した偶数の目標手数を、奇数に直して保存し直す（生成ダイアログが欄に読み込む前に呼ぶ。
/// CLI は引数の表の既定値を読むだけなので呼ばない）
void upgradeLegacyGeneratorTargetMoves();

/// 攻め駒上限（デフォルト: 4）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorMaxAttackPieces{
    "TsumeshogiGenerator/maxAttackPieces", GeneratorLimits::kDefaultAttackPieces,
    GeneratorLimits::kMinAttackPieces, GeneratorLimits::kMaxAttackPieces};

/// 守り駒上限（デフォルト: 1）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorMaxDefendPieces{
    "TsumeshogiGenerator/maxDefendPieces", GeneratorLimits::kDefaultDefendPieces,
    0, GeneratorLimits::kMaxDefendPieces};

/// 配置範囲（デフォルト: 3）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorAttackRange{
    "TsumeshogiGenerator/attackRange", GeneratorLimits::kDefaultAttackRange,
    GeneratorLimits::kMinAttackRange, GeneratorLimits::kMaxAttackRange};

/// 探索時間・秒（ランダム配置モード。デフォルト: 5）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorTimeoutSec{
    "TsumeshogiGenerator/timeoutSec", GeneratorLimits::kDefaultTimeoutSec,
    GeneratorLimits::kMinTimeoutSec, GeneratorLimits::kMaxTimeoutSec};

/// 逆算・編集モード：1局面の探索時間・秒（デフォルト: 5）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorRetroTimeoutSec{
    "TsumeshogiGenerator/retroTimeoutSec", GeneratorLimits::kDefaultTimeoutSec,
    GeneratorLimits::kMinTimeoutSec, GeneratorLimits::kMaxTimeoutSec};

/// 手順接合モード：検証時間/問・秒（デフォルト: 5）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorSpliceTimeoutSec{
    "TsumeshogiGenerator/spliceTimeoutSec", GeneratorLimits::kDefaultTimeoutSec,
    GeneratorLimits::kMinTimeoutSec, GeneratorLimits::kMaxTimeoutSec};

/// 生成上限（デフォルト: 10, 0=無制限）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorMaxPositions{
    "TsumeshogiGenerator/maxPositions", GeneratorLimits::kDefaultMaxPositions,
    0, GeneratorLimits::kMaxPositions};

/// ファイル保存・コピー時に詰み手順も出力するか（デフォルト: false）
inline constexpr SettingKey<bool> tsumeshogiGeneratorIncludePv{"TsumeshogiGenerator/includePv", false};

/// 生成条件の説明を展開して表示するか（デフォルト: false）
inline constexpr SettingKey<bool> tsumeshogiGeneratorHelpExpanded{"TsumeshogiGenerator/helpExpanded", false};

/// 主手順の最終手に複数の詰手があっても採択するか（デフォルト: true）
inline constexpr SettingKey<bool> tsumeshogiGeneratorAllowFinalMoveAlternatives{"TsumeshogiGenerator/allowFinalMoveAlternatives", true};

/// 生成方式（0: ランダム配置、1: 詰み局面から逆算・編集、2: 手順接合）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorMode{"TsumeshogiGenerator/mode", 0, 0, 2};

/// 逆算・編集モード：攻め駒上限（GUI/CLI 共通の既定値）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorRetroMaxAttackPieces{
    "TsumeshogiGenerator/retroMaxAttackPieces", GeneratorLimits::kDefaultRetroAttackPieces,
    GeneratorLimits::kMinAttackPieces, GeneratorLimits::kMaxRetroAttackPieces};

/// 逆算・編集モード：守り駒上限（GUI/CLI 共通の既定値）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorRetroMaxDefendPieces{
    "TsumeshogiGenerator/retroMaxDefendPieces", GeneratorLimits::kDefaultRetroDefendPieces,
    0, GeneratorLimits::kMaxRetroDefendPieces};

/// 逆算・編集モード：ビーム幅（GUI/CLI 共通の既定値）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorBeamWidth{
    "TsumeshogiGenerator/beamWidth", GeneratorLimits::kDefaultBeamWidth,
    GeneratorLimits::kMinBeamWidth, GeneratorLimits::kMaxBeamWidth};

/// 逆算・編集モード：1展開あたりの分岐数（GUI/CLI 共通の既定値）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorBranchFactor{
    "TsumeshogiGenerator/branchFactor", GeneratorLimits::kDefaultBranchFactor,
    GeneratorLimits::kMinBranchFactor, GeneratorLimits::kMaxBranchFactor};

/// 逆算・編集モード：厳密検証の総予算・秒（GUI/CLI 共通の既定値）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorVerifyBudgetSec{
    "TsumeshogiGenerator/verifyBudgetSec", GeneratorLimits::kDefaultVerifyBudgetSec,
    GeneratorLimits::kMinVerifyBudgetSec, GeneratorLimits::kMaxVerifyBudgetSec};

/// 逆算・編集モード：駒余りを禁止するか（デフォルト: true）
inline constexpr SettingKey<bool> tsumeshogiGeneratorRequireNoSurplus{"TsumeshogiGenerator/requireNoSurplus", true};

/// 逆算・編集モード：類似作を除外するか（デフォルト: true）
inline constexpr SettingKey<bool> tsumeshogiGeneratorExcludeSimilar{"TsumeshogiGenerator/excludeSimilar", true};

/// 逆算・編集モード：種局面ファイルパス（任意）
inline constexpr SettingKey<QString> tsumeshogiGeneratorSeedFile{"TsumeshogiGenerator/seedFile"};

/// 逆算・編集モード：既出・類似作を除外するファイルパス（任意）
inline constexpr SettingKey<QString> tsumeshogiGeneratorExcludeFile{"TsumeshogiGenerator/excludeFile"};

/// 逆算・編集モード：チェックポイント保存ファイルパス（任意）
inline constexpr SettingKey<QString> tsumeshogiGeneratorCheckpointFile{"TsumeshogiGenerator/checkpointFile"};

/// 逆算・編集モード：チェックポイントから再開するか（デフォルト: false）
inline constexpr SettingKey<bool> tsumeshogiGeneratorResumeCheckpoint{"TsumeshogiGenerator/resumeCheckpoint", false};

/// 手順接合モード：反復段数（デフォルト: 2）
inline constexpr BoundedSettingKey<int> tsumeshogiGeneratorSpliceIterations{
    "TsumeshogiGenerator/spliceIterations", 2, GeneratorLimits::kMinSpliceIterations, GeneratorLimits::kMaxSpliceIterations};

/// 手順接合モード：ドナー問題集ファイルパス（任意）
inline constexpr SettingKey<QString> tsumeshogiGeneratorSpliceDonorFile{"TsumeshogiGenerator/spliceDonorFile"};

/// 手順接合モード：駒効率（ゼロロス）を優先するか（デフォルト: false）
inline constexpr SettingKey<bool> tsumeshogiGeneratorSplicePreferZeroLoss{"TsumeshogiGenerator/splicePreferZeroLoss", false};

/// 旧版の詰将棋設定（偶数目標手数・モード別タイムアウト・旧問題集パス）を起動時に移行する（冪等）
void migrateLegacy();

} // namespace TsumeshogiSettings

#endif // TSUMESHOGISETTINGS_H
