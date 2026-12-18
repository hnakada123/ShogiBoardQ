# Deps/Hooks/Refs パターン設計ガイド

本プロジェクトでは、依存注入に **3 種の構造体パターン** を使い分けている。
いずれもクラスの外部依存を明示的に宣言し、テストで部品を差し替えやすくする。

部品は合成ルート `MainWindowComposer` が起動時に依存順で1回だけ作り、依存はコンストラクタで渡す
（`docs/dev/composition-root.md`）。以前の、部品を初めて使うときに作る構成（`ensure*()`）と、依存を後から
足し直す `updateDeps()`・`setHooks()`・`setRefs()` は 2026-10-15 の合成ルートへの置き換えでやめた。

## 1. 概要

| パターン | 方向 | 用途 | 主な使用箇所 |
|---|---|---|---|
| **Deps** | 外→内 | 部品が使う別の部品（非所有ポインタ）の注入 | 全層（`app/`・`ui/`・`game/`・`network/`・`analysis/` など。`struct Deps` は約40クラス） |
| **Hooks** | 内→外 | 下位の部品から上位への同期的な問い合わせ（`std::function`） | `P2pOfferController::Hooks`。同じ役割の `KifuNavigationController::Guards`・`PendingDocumentEditors` |
| **Refs** | 外→内 | 1回の処理の間だけ使う参照と値の組 | `KifuAnalysisRowPresenter::Refs` |

依存の流れ:

```
合成ルート (MainWindowComposer)
  │
  ├── Deps ──→ 司令塔 / セッション / コントローラ / プレゼンタ（コンストラクタで1回）
  ├── Hooks・Guards ──→ 上位の部品の関数を std::bind で結んで渡す
  └── 棋譜の受け手 ──→ GameChannels::setRecordSinkAll()（後から渡す例外。composition-root.md の「例外」）

司令塔 (MatchCoordinator / CsaGameCoordinator / P2pGameCoordinator)
  └── シグナルと MatchRecordSink で上位へ知らせる（Hooks は持たない）
```

## 2. Deps パターン

### 2.1 いつ使うか

- クラスが別の部品への非所有参照を必要とする場合
- 上位の部品へ値を問い合わせる関数が要る場合（`std::function`。部品そのものの取得には使わない）

### 2.2 基本構造

```cpp
class MyController : public QObject {
    Q_OBJECT
public:
    struct Deps {
        KifuDocument* document = nullptr;            ///< 棋譜の文書（必須）
        const AppActivityState* activity = nullptr;  ///< 動作状態（必須）
        KifuFileController* files = nullptr;         ///< 自動保存（省略可）
        std::function<QString()> currentSfen;        ///< 上位への問い合わせ（省略可）
    };

    explicit MyController(const Deps& deps, QObject* parent = nullptr);

private:
    Deps m_deps;
};
```

### 2.3 ルール

- **コンストラクタで1回だけ受け取る**: 作った後に `set*` で差し替えない。部品は依存する部品より後に作る
  （例外は `composition-root.md` の「例外」に挙げたものだけ）
- **非所有**: Deps 内のポインタは所有権を持たない。寿命は合成ルートの所有の親（`m_owned*`）が管理する
- **必須か省略可かをコメントに書く**: 必須の依存はコンストラクタで `Q_ASSERT` する（`LocalGameUiController`）。
  省略可の依存（テストで省く・ビルドの構成で無い）は使うときに null を確かめる（`MatchRecordSession::Deps::reset`）
- **部品の取得に `std::function` を使わない**: `std::function<X*()>` のゲッターや `ensure*` のコールバックは入れない
  （`tests/tst_structural_kpi.cpp` の `appLayerHasNoLazyEnsure`）。関数を入れるのは、上位に値を問い合わせるときだけ
  （`PositionEditSession::Deps::currentSfen`）
- **状態のコピー・状態へのポインタを入れない**: 動作状態は `AppActivityState*` を渡して `activity()` で読む。
  棋譜に付く状態は `KifuDocument*` を渡して読む（`PlayMode*`・`int*` のような状態変数へのポインタは使わない）

### 2.4 実例: UiStatePolicyManager（シンプル）

```cpp
// src/ui/policy/uistatepolicymanager.h
struct Deps {
    Ui::MainWindow* ui = nullptr;
    RecordPane* recordPane = nullptr;                ///< 棋譜欄・分岐候補欄のクリック
    EvaluationChartWidget* evalChart = nullptr;      ///< 評価値グラフの局面移動
    BranchTreeView* branchTree = nullptr;            ///< 分岐ツリーのクリック
    ConsiderationPanel* consideration = nullptr;     ///< 検討ドックの「検討開始」
    JosekiWindow* joseki = nullptr;                  ///< 定跡ウィンドウの「定跡を外れた手」・「棋譜に展開...」
    const OperationPolicy* policy = nullptr;         ///< 能力の算出元（未指定時は OperationPolicy::resolveCapabilities 経由で既定計算）
    const AppActivityState* activity = nullptr;      ///< 動作状態（必須）
};

explicit UiStatePolicyManager(const Deps& deps, QObject* parent = nullptr);
```

全メンバが非所有ポインタで、コールバックなし。最もシンプルな形。能力算出フォールバックは `OperationPolicy::resolveCapabilities(policy, activity, fallback)` へ統一し、各ドックパネルへの初期投影は `syncWidgetPolicies()` で一括同期する。

### 2.5 実例: MatchRecordSession（省略可の依存つき）

```cpp
// src/ui/controllers/matchrecordsession.h
struct Deps {
    SessionResetCoordinator* reset = nullptr;           ///< 棋譜と表示の作り直し（beginRecord で使用）
    LiveGameSession* liveSession = nullptr;             ///< 対局の手順の書き先（必須）
    KifuDocument* document = nullptr;                   ///< 棋譜の文書（必須）
    KifuFileController* kifuFileController = nullptr;   ///< 終局時の自動保存
    const PendingDocumentEditors* pendingEditors = nullptr;  ///< 対局開始前に未確定の画面入力を確定する
};
```

合成モジュールは `MatchModule` のコンストラクタで各メンバに部品を入れてから作る（`MatchRecordSession::Deps rsd; rsd.reset = ...;`）。投了・中断・即指し・入玉宣言などのチャネル経由操作は `MatchCommandController` へ分離している。

## 3. Hooks パターン

### 3.1 いつ使うか

- 下位の部品が上位に **同期的な問い合わせ** をする場合（戻り値が要るので、シグナルでは表せない）
- 問い合わせ先の型を下位の部品に知らせたくない場合（層の境界をまたぐ・どの部品が答えるかを合成ルートが決める）

### 3.2 基本構造

```cpp
// src/ui/controllers/p2poffercontroller.h
class P2pOfferController : public QObject {
    Q_OBJECT
public:
    struct Hooks {
        /// 箱の親（利用者が使っている側のウィンドウ）
        std::function<QWidget*()> noticeParent;
    };

    P2pOfferController(P2pGameCoordinator* game, Hooks hooks, QObject* parent = nullptr);

private:
    Hooks m_hooks;
};
```

同じ役割の構造体には、役割の分かる名前を付ける。

- `KifuNavigationController::Guards`: 利用者の操作で棋譜を移る前の確認（`canBrowse` と、順に聞く `leaveGuards`）。
  合成ルートは `std::bind(&OperationPolicy::canBrowseRecord, ...)`・`std::bind(&CommentController::confirmLeaveEditingMove, ...)` を入れる
- `PendingDocumentEditors`（`src/ui/controllers/pendingdocumenteditors.h`）: 文書にまだ書き戻していない入力（対局情報欄のセル・
  コメント欄の本文）の確定 `commit` と有無 `hasPending` の組を、複数の部品が `add(owner, commit, hasPending)` で足す。
  持ち主は `QPointer` で見張り、破棄された持ち主の関数は呼ばない。棋譜の保存・コピー・対局の開始の前に `commitAll()` で確定する

### 3.3 ルール

- **コンストラクタで渡す**: 作った後に設定し直さない
- **合成ルートは部品の関数をそのまま結ぶ**（`std::bind`）: 判断をラムダで合成ルートに書かない。判断が要るなら、
  それを持つ部品の関数にする（`OperationPolicy::canBrowseRecord()`）
- **1対1の問い合わせだけ**: 複数の受け手に知らせるときはシグナルを使う（6.2）
- **ドメインの部品は上位へのフックを持たない**: kifu の `KifuDocument` が持っていた `Hooks`（未確定の入力の確定）は、
  2026-12-06 に ui の `PendingDocumentEditors` に移した（下の層が UI の都合を知らない）。対局の司令塔（`MatchCoordinator`・
  `CsaGameCoordinator`・`P2pGameCoordinator`）もフックを持たず、シグナルと棋譜の受け手 `MatchRecordSink` で知らせる
- **抽象クラスで表せるものは抽象クラスにする**: 対局の進め方（Strategy）が司令塔に頼む操作は、関数の組ではなく
  インターフェース `MatchStrategyHost`（`src/game/gamemodestrategy.h`）で受け取る

### 3.4 呼び出しごとのフックを避ける 3 ステップ API

対局の共通の土台 `LiveMatchDriver` は、終局時のコールバック逆転（旧 `finishMatch(EndingParams)` の `beforeAppendEnding` / `beforeFinishRecord`）を廃止し、`beginFinish()` → `appendEndingRecord()` → `completeFinish()` の 3 ステップ直線 API としている。呼び出し側（`MatchCoordinator`・`CsaGameCoordinator`・`P2pGameCoordinator`）は各ステップの間に自身の後始末を素直に記述でき、制御の流れを追いやすく保てる。

## 4. Refs パターン

### 4.1 いつ使うか

- 1回の処理（棋譜解析1回など）の間だけ使う参照と値を、まとめて渡す場合
- 処理を始めた時点の値を写して持ち、元の部品の状態が後で変わっても影響を受けないようにしたい場合

### 4.2 基本構造

```cpp
// src/ui/presenters/kifuanalysisrowpresenter.h
class KifuAnalysisRowPresenter {
public:
    /// 外部参照オブジェクト
    struct Refs {
        KifuAnalysisListModel* analysisModel = nullptr;  ///< 解析結果モデル（非所有）
        RecordLine line;                                 ///< 解析対象の手順（暗黙共有 CoW 値保持）
        QSet<int> branchPlies;                           ///< 分岐がある手の手数（表で分岐の印を付ける）
    };

    explicit KifuAnalysisRowPresenter(Refs refs);

private:
    Refs m_refs;
};
```

`KifuAnalysisController` が棋譜解析を始めるたびに `Refs` を作り、`std::make_unique` で行の部品を作り直す。

### 4.3 ルール

- **処理ごとに作り直す**: 部品の寿命は1回の処理の間だけ。設定し直す関数を持たない
- **値で持てるものは値で持つ**: 手順（`RecordLine`）や集合は写して持つ（暗黙共有なので写しは安い）。
  ポインタは、書き先のモデルのような非所有の参照だけにする
- **親の内部状態を指さない**: 親のメンバ変数へのポインタ（`int*`・`bool*` など）を渡して読み書きさせない

### 4.4 Deps との違い

| | Deps | Refs |
|---|---|---|
| **寿命** | 部品と同じ（起動から終了まで） | 1回の処理の間 |
| **作る側** | 合成ルート | 処理を始める部品 |
| **中身** | 非所有ポインタ（と上位への問い合わせの関数） | 非所有ポインタと、処理を始めた時点の値 |

## 5. 判断フローチャート

新しいクラスに依存注入パターンを適用する際の判断基準:

```
クラスが別の部品を参照する必要がある？
  │
  ├── Yes → 1回の処理の間だけ使う参照と値か？
  │           │
  │           ├── Yes → Refs を使う
  │           └── No  → 上位に同期的に問い合わせ、戻り値が要る？
  │                       │
  │                       ├── Yes → Hooks（役割の名前の構造体）を使う
  │                       └── No  → Deps を使う（知らせるだけならシグナル）
  │
  └── No → パターン不要
```

### 組み合わせの典型例

| クラスの種類 | Deps | Hooks | Refs | 例 |
|---|---|---|---|---|
| 司令塔・セッション | ○ | - | - | `MatchCoordinator`・`MatchRecordSession`・`AnalysisSession` |
| コントローラ・プレゼンタ | ○ | - | - | `LocalGameUiController`・`UiStatePolicyManager`・`EngineDisplayPresenter` |
| 上位に問い合わせる部品 | ○ | ○ | - | `PositionEditSession`（`Deps::currentSfen`）・`KifuNavigationController`（`Guards`）・`P2pOfferController` |
| 1回の処理の部品 | - | - | ○ | `KifuAnalysisRowPresenter` |

## 6. アンチパターン

### 6.1 Deps に状態へのポインタを入れない

```cpp
// Bad: 親や上位の状態変数を直接指す
struct Deps {
    PlayMode* playMode = nullptr;
    int* currentMoveIndex = nullptr;
};

// Good: 状態を持つ部品を渡し、その関数で読む
struct Deps {
    const AppActivityState* activity = nullptr;   ///< activity() で読む
    KifuNavigationState* navState = nullptr;      ///< 表示中の手は currentNode() で読む
};
```

動作状態を変えるのは `AppActivityState::begin()` が返す `ActivityLease` を持つ部品だけにする（`composition-root.md` の規則 3）。

### 6.2 Hooks でシグナルを代替しすぎない

```cpp
// Bad: 多数のリスナーに通知する場合は Hooks ではなくシグナルを使う
struct Hooks {
    std::function<void()> notifyAllListeners;  // 1対多の通知
};

// Good: QObject のシグナルを使う
signals:
    void gameEnded(const MatchCoordinator::GameEndInfo& info);
```

Hooks は **1対1の問い合わせ** に適している。複数の受信者がある場合はシグナルを使う。

### 6.3 作った後に依存を差し替えない

```cpp
// Bad: 作った後に依存を足し直す（依存が揃う前に呼ばれると null を踏む）
auto* c = new MyController(parent);
c->updateDeps(deps);

// Good: 依存する部品を先に作り、コンストラクタで渡す
auto* c = new MyController(deps, parent);
```

省略可の依存は、コメントに「省略可」と書いたうえで使うときに null を確かめる。必須の依存は `Q_ASSERT` で確かめ、
使うたびの null の確認は書かない。
