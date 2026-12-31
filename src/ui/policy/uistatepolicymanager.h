#ifndef UISTATEPOLICYMANAGER_H
#define UISTATEPOLICYMANAGER_H

/// @file uistatepolicymanager.h
/// @brief AppCapabilities を各 UI 要素の有効・無効・非表示へ投影するマネージャ

#include <QObject>
#include "appactivitystate.h"

class QAction;
struct AppCapabilities;
class OperationPolicy;

namespace Ui { class MainWindow; }

/**
 * @brief AppCapabilities の機能可否をメニュー・ウィジェットへ 1 対 1 で投影するマネージャ
 *
 * 動作状態や対局文脈の判定ロジックはすべて AppCapabilities / OperationPolicy に委譲し、
 * 本クラスは「どの UiElement をどの AppCapabilities フラグに対応づけ、無効時に Disable/Hide の
 * どちらを適用するか」だけを保持する純コンシューマとして機能する。
 */
class UiStatePolicyManager : public QObject
{
    Q_OBJECT
public:
    /// 動作状態
    using Activity = AppActivityState::Activity;

    /// UI要素に適用するポリシー
    enum class Policy {
        Enabled,  ///< 表示+有効
        Disabled, ///< 表示+無効
        Hidden    ///< 非表示
    };

    /// UI要素の識別子
    enum class UiElement {
        // --- ファイルメニュー ---
        FileNew,
        FileOpen,
        FileKifuLibrary,
        FileSave,
        FileSaveAs,
        FileSaveBoardImage,
        FileSaveEvalGraph,
        FileQuit,

        // --- 編集メニュー ---
        EditCopyKifu,          ///< 棋譜コピー（サブメニュー内全項目）
        EditCopyPosition,      ///< 局面コピー（サブメニュー内全項目）
        EditPasteKifu,
        EditSfenViewer,
        EditCopyBoardImage,
        EditCopyEvalGraphImage,
        EditStartPosition,     ///< 局面編集開始
        EditEndPosition,       ///< 局面編集終了
        EditSetHirate,         ///< 平手初期配置
        EditSetTsume,          ///< 詰将棋初期配置
        EditReturnAllToStand,  ///< 全駒を駒台へ
        EditChangeTurn,        ///< 手番変更

        // --- 対局メニュー ---
        GameStart,
        GameCoach,
        GameCsa,
        GameP2p,               ///< P2P対局（ウィンドウを開く）
        GameResign,
        GameUndo,
        GameMakeImmediate,
        GameBreakOff,
        GameResume,
        GameAnalyzeKifu,
        GameCancelAnalysis,
        GameTsumeSearch,
        GameStopTsumeSearch,
        GameTsumePlay,            ///< 詰将棋対局
        GameTsumeshogiGenerator,  ///< 詰将棋局面生成
        GameJosekiStudy,          ///< 定跡学習
        GameMistakeReview,        ///< 過去の悪手の復習
        GameJishogiScore,
        GameNyugyokuDeclaration,

        // --- 設定メニュー ---
        SettingsEngine,
        SettingsReset,

        // --- ウィジェット ---
        WidgetNavigation,         ///< 棋譜を移る操作（局面送り・棋譜欄・分岐ツリー・評価値グラフ・定跡ウィンドウ）
        WidgetConsiderationStart, ///< 検討ドック「検討開始」ボタン
        WidgetJosekiExpand,       ///< 定跡ウィンドウ「棋譜に展開...」ボタン
        WidgetRecordAnnotation,   ///< コメント欄・しおりの編集

        Count  ///< 要素数（番兵）
    };

    /// 依存オブジェクト
    struct Deps {
        Ui::MainWindow* ui = nullptr;
        const OperationPolicy* policy = nullptr;         ///< 能力の算出元（未指定時は空の Context で計算）
        const AppActivityState* activity = nullptr;      ///< 動作状態（必須）
    };

    explicit UiStatePolicyManager(const Deps& deps, QObject* parent = nullptr);

    /// 現在の状態を返す
    Activity currentState() const { return m_deps.activity->activity(); }

    /// 指定要素の現在のポリシー（Enabled / Disabled / Hidden）を返す
    Policy policyFor(UiElement element) const;

    /// 指定要素が現在の状態で有効かを返す
    bool isEnabled(UiElement element) const;

    /// ウィジェット向けポリシー変更シグナルを現在値で一括再送する（シグナル接続直後の初期同期用）
    void syncWidgetPolicies();

signals:
    /// 棋譜ナビゲーション操作（局面送り・棋譜欄・評価値グラフ・分岐ツリー・定跡/定跡ツリー）の有効・無効が変わった
    void navigationEnabledChanged(bool enabled);
    /// 検討ドック「検討開始」の有効・無効が変わった
    void considerationStartEnabledChanged(bool enabled);
    /// 棋譜編集を伴う操作（定跡ウィンドウ「棋譜に展開...」等）の有効・無効が変わった
    void recordEditEnabledChanged(bool enabled);
    /// コメント・しおりの編集の有効・無効が変わった
    void recordAnnotationEnabledChanged(bool enabled);

public slots:
    /// 再開できるかが変わった（「再開」の有効・無効を問い合わせ直す）
    void refreshResumeAvailability();
    /// 対局棋譜セッションの有無が変わった（棋譜編集系ウィジェットの有効・無効を問い合わせ直す）
    void refreshRecordEditAvailability();

private:
    /// 個別のUI要素にポリシーを適用する
    Policy policyFor(UiElement element, const AppCapabilities& caps) const;
    AppCapabilities computeCapabilities() const;
    void applyPolicy(UiElement element, Policy policy);
    void refreshActivity();

    Deps m_deps;
};

#endif // UISTATEPOLICYMANAGER_H
