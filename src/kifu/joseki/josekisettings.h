#ifndef JOSEKISETTINGS_H
#define JOSEKISETTINGS_H

/// @file josekisettings.h
/// @brief 定跡設定の永続化
///
/// 定跡ウィンドウ・定跡手編集・定跡マージに関する設定を提供します。

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QSize>
#include <QList>
#include "boardsquaresize.h"
#include "josekiplayoptions.h"
#include "setting.h"

namespace JosekiSettings {

/// 定跡ウィンドウのフォントサイズ（デフォルト: 10）
inline constexpr BoundedSettingKey<int> josekiWindowFontSize{"JosekiWindow/fontSize", 10, 6, 24};

/// 定跡ウィンドウの最後に開いた定跡ファイルパス（JosekiBookSession が保存する）
inline constexpr SettingKey<QString> josekiWindowLastFilePath{"JosekiWindow/lastFilePath"};

/// 定跡ファイル自動読込（デフォルト: true。JosekiBookSession が読み書きする）
inline constexpr SettingKey<bool> josekiWindowAutoLoadEnabled{"JosekiWindow/autoLoadEnabled", true};

/// 定跡ウィンドウの最近使ったファイルリスト（最大5件。JosekiBookSession が保存する）
inline constexpr SettingKey<QStringList> josekiWindowRecentFiles{"JosekiWindow/recentFiles"};

/// 定跡ウィンドウの表示停止状態（デフォルト: true＝表示有効）
inline constexpr SettingKey<bool> josekiWindowDisplayEnabled{"JosekiWindow/displayEnabled", true};

/// 定跡ウィンドウのテーブル列幅（利用者が列幅を変えたときに保存する。旧版の列幅移行は起動時の UiSettingsMigrator が行う）
ListSetting<int> josekiWindowColumnWidths();

/// 定跡手編集ダイアログのフォントサイズ（デフォルト: 10）
inline constexpr SettingKey<int> josekiMoveDialogFontSize{"JosekiWindow/moveDialogFontSize", 10};

/// 定跡手編集ダイアログのウィンドウサイズ（未保存なら盤と入力欄が収まる大きさで開く。
/// 盤のなかった版の幅の狭い大きさは使わないので、キーを分けた）
inline constexpr SettingKey<QSize> josekiMoveDialogSize{"SizeRelated/josekiMoveBoardDialogSize", QSize()};

/// 定跡手編集ダイアログの盤のマスの幅
inline constexpr BoundedSettingKey<int> josekiMoveBoardSquareSize{"JosekiWindow/moveBoardSquareSize", 42,
                                                                  BoardSquareSize::kMin, BoardSquareSize::kMax};

/// 定跡手編集ダイアログの盤の向き（true なら後手を手前にする）
inline constexpr SettingKey<bool> josekiMoveBoardFlipped{"JosekiWindow/moveBoardFlipped", false};

/// 定跡マージダイアログのフォントサイズ（デフォルト: 10）
inline constexpr SettingKey<int> josekiMergeDialogFontSize{"JosekiWindow/mergeDialogFontSize", 10};

/// 定跡マージダイアログのウィンドウサイズ（デフォルト: 600x500）
inline constexpr SettingKey<QSize> josekiMergeDialogSize{"JosekiWindow/mergeDialogSize", QSize(600, 500)};

/// 定跡を使う条件のダイアログのフォントサイズ（0 ならダイアログの元の大きさから始める）
inline constexpr SettingKey<int> josekiPlayOptionsDialogFontSize{"JosekiWindow/playOptionsDialogFontSize", 0};

/// 定跡を使う条件のダイアログのウィンドウサイズ（デフォルト: 460x440）
inline constexpr SettingKey<QSize> josekiPlayOptionsDialogSize{"SizeRelated/josekiPlayOptionsDialogSize", QSize(460, 440)};

/// 棋譜解析の結果をまとめて定跡に登録するダイアログのフォントサイズ（0 ならダイアログの元の大きさから始める）
inline constexpr SettingKey<int> josekiAnalysisRegisterDialogFontSize{"JosekiWindow/analysisRegisterDialogFontSize", 0};

/// 棋譜解析の結果をまとめて定跡に登録するダイアログのウィンドウサイズ（デフォルト: 460x280）
inline constexpr SettingKey<QSize> josekiAnalysisRegisterDialogSize{"SizeRelated/josekiAnalysisRegisterDialogSize", QSize(460, 280)};

/// 棋譜解析の結果をまとめて定跡に登録するとき、先手の手番の局面を登録する（デフォルト: true）
inline constexpr SettingKey<bool> josekiAnalysisRegisterBlack{"JosekiWindow/analysisRegisterBlack", true};

/// 棋譜解析の結果をまとめて定跡に登録するとき、後手の手番の局面を登録する（デフォルト: true）
inline constexpr SettingKey<bool> josekiAnalysisRegisterWhite{"JosekiWindow/analysisRegisterWhite", true};

/// 複数の棋譜から定跡に登録するダイアログのフォントサイズ（0 ならダイアログの元の大きさから始める）
inline constexpr SettingKey<int> josekiImportDialogFontSize{"JosekiWindow/importDialogFontSize", 0};

/// 複数の棋譜から定跡に登録するダイアログのウィンドウサイズ（デフォルト: 600x560）
inline constexpr SettingKey<QSize> josekiImportDialogSize{"SizeRelated/josekiImportDialogSize", QSize(600, 560)};

/// 複数の棋譜から登録する: この手数までの手を登録する（デフォルト: 60）
inline constexpr SettingKey<int> josekiImportMaxPly{"JosekiImport/maxPly", 60};

/// 複数の棋譜から登録する: 登録する手（0=両方, 1=先手だけ, 2=後手だけ, 3=勝った側だけ。デフォルト: 0）
inline constexpr SettingKey<int> josekiImportSides{"JosekiImport/sides", 0};

/// 複数の棋譜から登録する: 変化の手も登録する（デフォルト: false）
inline constexpr SettingKey<bool> josekiImportVariations{"JosekiImport/includeVariations", false};

/// 複数の棋譜から登録する: この局数以上で指された手だけ登録する（デフォルト: 1）
inline constexpr SettingKey<int> josekiImportMinCount{"JosekiImport/minCount", 1};

/// 複数の棋譜から登録する: 棋譜のコメントを定跡のコメントにする（デフォルト: false）
inline constexpr SettingKey<bool> josekiImportComments{"JosekiImport/useComments", false};

/// 複数の棋譜から登録する: 最後にファイル・フォルダを選んだフォルダ
inline constexpr SettingKey<QString> josekiImportLastDirectory{"JosekiImport/lastDirectory"};

/// 定跡ファイルを足すダイアログのフォントサイズ（0 ならダイアログの元の大きさから始める）
inline constexpr SettingKey<int> josekiBookMergeDialogFontSize{"JosekiWindow/bookMergeDialogFontSize", 0};

/// 定跡ファイルを足すダイアログのウィンドウサイズ（デフォルト: 600x300）
inline constexpr SettingKey<QSize> josekiBookMergeDialogSize{"SizeRelated/josekiBookMergeDialogSize", QSize(600, 300)};

/// 定跡ファイルを足す: 同じ指し手は足す定跡の予想応手・評価値・深さ・コメントにする（デフォルト: false）
inline constexpr SettingKey<bool> josekiBookMergePreferIncoming{"JosekiBookMerge/preferIncoming", false};

/// 定跡ファイルを足す: 同じ指し手の出現頻度を足し合わせる（デフォルト: true）
inline constexpr SettingKey<bool> josekiBookMergeSumFrequency{"JosekiBookMerge/sumFrequency", true};

/// 定跡を棋譜に展開するダイアログのフォントサイズ（0 ならダイアログの元の大きさから始める）
inline constexpr SettingKey<int> josekiExpandDialogFontSize{"JosekiWindow/expandDialogFontSize", 0};

/// 定跡を棋譜に展開するダイアログのウィンドウサイズ（デフォルト: 460x300）
inline constexpr SettingKey<QSize> josekiExpandDialogSize{"SizeRelated/josekiExpandDialogSize", QSize(460, 300)};

/// 定跡を棋譜に展開する: 表示中の局面から何手先まで（デフォルト: 8）
inline constexpr SettingKey<int> josekiExpandMaxPlies{"JosekiExpand/maxPlies", 8};

/// 定跡を棋譜に展開する: 1局面から展開する定跡手の数（デフォルト: 3）
inline constexpr SettingKey<int> josekiExpandMovesPerPosition{"JosekiExpand/movesPerPosition", 3};

/// 定跡を棋譜に展開する: 比率の下限（%。デフォルト: 0）
inline constexpr SettingKey<double> josekiExpandMinRatio{"JosekiExpand/minRatioPercent", 0.0};

/// 盤に定跡手の矢印を出す（「表示」メニュー・定跡ウィンドウ。デフォルト: false）
inline constexpr SettingKey<bool> boardArrowsVisible{"JosekiWindow/boardArrowsVisible", false};

// --- 定跡ツリー ---

/// 定跡ツリーのルートモード（0=現在局面に追従、1=開始局面から。デフォルト: 0）
inline constexpr BoundedSettingKey<int> josekiTreeRootMode{"JosekiTree/rootMode", 0, 0, 1};

/// 定跡ツリーの前方展開深さを表示領域の横幅に合わせて自動調整するか（デフォルト: true）
inline constexpr SettingKey<bool> josekiTreeAutoDepth{"JosekiTree/autoDepth", true};

/// 定跡ツリーの前方展開深さ（手数。デフォルト: 8、範囲 1〜30。手動指定時に使用）
inline constexpr BoundedSettingKey<int> josekiTreeMaxDepth{"JosekiTree/maxDepth", 8, 1, 30};

/// 定跡ツリーの1局面あたり最大分岐数（デフォルト: 4、範囲 1〜20）
inline constexpr BoundedSettingKey<int> josekiTreeMovesPerPosition{"JosekiTree/movesPerPosition", 4, 1, 20};

/// 定跡ツリーの最小出現比率（%。デフォルト: 0.0、範囲 0.0〜100.0）
inline constexpr BoundedSettingKey<double> josekiTreeMinRatioPercent{"JosekiTree/minRatioPercent", 0.0, 0.0, 100.0};

/// 定跡ツリーの最小出現頻度（デフォルト: 0）
inline constexpr BoundedSettingKey<int> josekiTreeMinFrequency{"JosekiTree/minFrequency", 0, 0, 100000000};

/// 定跡ツリーの同時表示ノード上限（デフォルト: 500、範囲 50〜2000）
inline constexpr BoundedSettingKey<int> josekiTreeMaxNodes{"JosekiTree/maxNodes", 500, 50, 2000};

/// 定跡ツリーの分岐の並び順（0=定跡ファイル順、1=出現頻度順、2=評価値順。デフォルト: 0）
inline constexpr BoundedSettingKey<int> josekiTreeSortOrder{"JosekiTree/sortOrder", 0, 0, 2};

/// 定跡ツリーのノード内サブ情報表示（0=なし、1=比率+評価値、2=評価値+深さ、3=出現頻度。デフォルト: 1）
inline constexpr BoundedSettingKey<int> josekiTreeSubLabelMode{"JosekiTree/subLabelMode", 1, 0, 3};

/// 定跡ツリーの変化を空いた段に詰めて表示するか（デフォルト: true）
inline constexpr SettingKey<bool> josekiTreeCompactLayout{"JosekiTree/compactLayout", true};

/// 定跡ツリーの表示倍率（%。デフォルト: 100、範囲 50〜200）
inline constexpr BoundedSettingKey<int> josekiTreeZoomPercent{"JosekiTree/zoomPercent", 100, 50, 200};

/// 定跡ツリーの枝の太さに出現比率を反映するか（デフォルト: true）
inline constexpr SettingKey<bool> josekiTreeEdgeWeightEnabled{"JosekiTree/edgeWeightEnabled", true};

/// 定跡ツリーのノードに評価値カラーアクセントを付けるか（デフォルト: true）
inline constexpr SettingKey<bool> josekiTreeEvalAccentEnabled{"JosekiTree/evalAccentEnabled", true};

/// 定跡ツリーのミニ盤面プレビューを表示するか（デフォルト: true）
inline constexpr SettingKey<bool> josekiTreePreviewVisible{"JosekiTree/previewVisible", true};

/// 定跡ツリーのミニ盤面を反転するか（デフォルト: false）
inline constexpr SettingKey<bool> josekiTreePreviewFlipped{"JosekiTree/previewFlipped", false};

/// 定跡ツリーとミニ盤面プレビューのスプリッタ比率（QSplitter::saveState）
inline constexpr SettingKey<QByteArray> josekiTreeSplitterState{"JosekiTree/splitterState"};

/// 対局者が定跡を使う条件を、グループ group の項目に保存する設定
inline StructSetting<JosekiPlayOptions> playOptionsSetting(const char* group)
{
    using Field = SettingField<JosekiPlayOptions>;
    const auto key = [group](const char* name) { return QByteArray(group) + '/' + name; };
    return {{Field::of(key("enabled"), &JosekiPlayOptions::enabled),
             Field::of(key("maxPly"), &JosekiPlayOptions::maxPly),
             Field::of(key("method"), &JosekiPlayOptions::method),
             Field::of(key("valueDiff"), &JosekiPlayOptions::valueDiff),
             Field::of(key("useMinValue"), &JosekiPlayOptions::useMinValue),
             Field::of(key("minValue"), &JosekiPlayOptions::minValue),
             Field::of(key("minDepth"), &JosekiPlayOptions::minDepth),
             Field::of(key("minRatioPercent"), &JosekiPlayOptions::minRatioPercent),
             Field::of(key("minFrequency"), &JosekiPlayOptions::minFrequency)},
            &JosekiPlayOptions::normalized};
}

/// 先手／下手の対局者が定跡を使う条件（対局開始ダイアログの対局者の欄）
inline const StructSetting<JosekiPlayOptions> playOptions1 = playOptionsSetting("JosekiPlay1");

/// 後手／上手の対局者が定跡を使う条件
inline const StructSetting<JosekiPlayOptions> playOptions2 = playOptionsSetting("JosekiPlay2");

/// 対局者（1=先手／下手、2=後手／上手）が定跡を使う条件の保存先
inline const StructSetting<JosekiPlayOptions> &playOptions(int side)
{
    return side == 2 ? playOptions2 : playOptions1;
}

// --- 定跡学習 ---

/// 定跡学習コース一覧ダイアログの大きさ
inline constexpr SettingKey<QSize> josekiStudyCourseDialogSize{"JosekiStudy/courseDialogSize", QSize(940, 660)};

/// 定跡学習コース一覧の文字サイズ（デフォルト: 10、範囲 8〜24）
inline constexpr BoundedSettingKey<int> josekiStudyCourseFontSize{"JosekiStudy/courseFontSize", 10, 8, 24};

/// 定跡学習コース一覧の最後のカテゴリ絞り込み（""=すべて, "castle", "ibisha", "furibisha", "other", "custom"）
inline constexpr SettingKey<QString> josekiStudyCategoryFilter{"JosekiStudy/categoryFilter"};

/// 定跡学習コース一覧の最後の難易度絞り込み（0=すべて, 1=入門, 2=初級, 3=中級）
inline constexpr BoundedSettingKey<int> josekiStudyDifficultyFilter{"JosekiStudy/difficultyFilter", 0, 0, 3};

/// 定跡学習コース一覧の最後に選んだコース ID
inline constexpr SettingKey<QString> josekiStudyLastCourseId{"JosekiStudy/lastCourseId"};

/// 定跡学習ダイアログの文字サイズ（デフォルト: 10、範囲 8〜24。
/// ウィンドウの大きさは開くたびに盤のサイズに合わせて自動調整するため保存しない）
inline constexpr BoundedSettingKey<int> josekiStudyFontSize{"JosekiStudy/studyFontSize", 10, 8, 24};

/// 定跡学習ダイアログの盤のマスサイズ
inline constexpr BoundedSettingKey<int> josekiStudyBoardSquareSize{"JosekiStudy/boardSquareSize", 48,
                                                                   BoardSquareSize::kMin, BoardSquareSize::kMax};

/// 定跡学習ドリルの相手応手選択モード（0=本筋、1=ランダム、2=未習得優先）
inline constexpr BoundedSettingKey<int> josekiStudyReplyMode{"JosekiStudy/replyMode", 2, 0, 2};

/// 定跡学習ドリルで登録外の手を指したときに自動で Shidare 簡易解析を行うか（デフォルト: false）
inline constexpr SettingKey<bool> josekiStudyAutoAnalyzeDeviation{"JosekiStudy/autoAnalyzeDeviation", false};

/// 定跡ファイル暗記ドリルの最大手数（デフォルト: 20、範囲 4〜100）
inline constexpr BoundedSettingKey<int> josekiStudyBookDrillMaxPly{"JosekiStudy/bookDrillMaxPly", 20, 4, 100};

/// 定跡ファイル暗記ドリルの最小出現比率（%。デフォルト: 10.0、範囲 0.0〜100.0）
inline constexpr BoundedSettingKey<double> josekiStudyBookDrillMinRatio{"JosekiStudy/bookDrillMinRatio", 10.0, 0.0, 100.0};

/// 定跡ファイル暗記ドリルの最小出現頻度（デフォルト: 1）
inline constexpr BoundedSettingKey<int> josekiStudyBookDrillMinFrequency{"JosekiStudy/bookDrillMinFrequency", 1, 0, 100000000};

/// 定跡ファイル暗記ドリルで評価値下限を使うか（デフォルト: false）
inline constexpr SettingKey<bool> josekiStudyBookDrillUseMinValue{"JosekiStudy/bookDrillUseMinValue", false};

/// 定跡ファイル暗記ドリルの評価値下限（デフォルト: -300）
inline constexpr BoundedSettingKey<int> josekiStudyBookDrillMinValue{"JosekiStudy/bookDrillMinValue", -300, -32000, 32000};

/// 定跡ファイル暗記ドリルの学習者手番（0=先手、1=後手。デフォルト: 0）
inline constexpr BoundedSettingKey<int> josekiStudyBookDrillLearnerSide{"JosekiStudy/bookDrillLearnerSide", 0, 0, 1};

/// 定跡ファイル暗記ドリル条件ダイアログの文字サイズ（0 なら既定サイズ）
inline constexpr SettingKey<int> josekiStudyBookDrillDialogFontSize{"JosekiStudy/bookDrillDialogFontSize", 0};

/// 定跡ファイル暗記ドリル条件ダイアログの大きさ
inline constexpr SettingKey<QSize> josekiStudyBookDrillDialogSize{"JosekiStudy/bookDrillDialogSize", QSize(480, 420)};

} // namespace JosekiSettings

#endif // JOSEKISETTINGS_H
