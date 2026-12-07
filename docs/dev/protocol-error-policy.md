# プロトコルエラー方針（USI / CSA 統一ガイドライン）

USI（エンジン連携）とCSA（通信対局）のエラー処理・ログ出力を統一するための方針。
`debug-logging-guidelines.md` を上位規約として、プロトコル固有の方針をここに定義する。

---

## 1. ログカテゴリ

| カテゴリ | 対象 | 定義場所 |
|---------|------|---------|
| `lcEngine` (`shogi.engine`) | USI エンジン通信 | `logcategories.cpp` |
| `lcNetwork` (`shogi.network`) | CSA 通信対局 | `logcategories.cpp` |

両カテゴリは `logcategories.h` で `Q_DECLARE_LOGGING_CATEGORY` され、
全ソースから `#include "logcategories.h"` でインクルードできる。

---

## 2. ログレベル使い分け

| レベル | マクロ | 用途 | リリースビルド | 具体例 |
|--------|--------|------|---------------|--------|
| **Debug** | `qCDebug(lcEngine)` / `qCDebug(lcNetwork)` | プロトコルメッセージの送受信トレース、内部状態ダンプ | 無効 | `" 受信: "`（USI）, `"Sent:"`, `"Recv:"`, `"[ignore-bestmove]"`, `"opponent move:"` |
| **Info** | `qCInfo(lcEngine)` / `qCInfo(lcNetwork)` | 接続・切断・ログイン成功などの運用イベント | 有効 | `"Connected to server"`, `"Login successful"`, `"Game ended:"` |
| **Warning** | `qCWarning(lcEngine)` / `qCWarning(lcNetwork)` | 回復可能なエラー、予期しないメッセージ | 有効 | `"Invalid numeric value for"`, `"LineSocketTransport write failed:"`, `"search rejected: no position"`, `"UsiEngineSession error:"` |
| **Critical** | `qCCritical(lcEngine)` / `qCCritical(lcNetwork)` | 回復不能なエラー（プロセスクラッシュ、起動失敗） | 有効 | エンジンのプロセスの起動失敗（`QProcess::FailedToStart`）・クラッシュ（`QProcess::Crashed`）。`EngineProcessManager::onProcessError()` |

### 判断基準

- **qCDebug**: 毎手・毎行発生する通信ログ、内部状態の確認用
- **qCInfo**: セッション中に1回程度の重要イベント（接続、ログイン、エンジン起動）
- **qCWarning**: 処理は続行できるが想定外の状況（不正な入力値、フォールバック発生）
- **qCCritical**: 当該機能が使用不能になるエラー（プロセスクラッシュ、起動失敗）

---

## 3. エラー通知方式

### シグナルによる伝播（推奨パターン）

エラーはシグナルチェーンで上位に伝播する。各レイヤで `errorOccurred(const QString& message)` シグナルを統一的に使用する。

```
USI:  UsiProtocolMachine（効果 UsiEffectEmitError）→ UsiEngineSession::errorOccurred
        → Usi::onSessionError（quit()）→ Usi::errorOccurred → 呼び出し元（MatchEngineSeat・AnalysisSession など）
      EngineProcessManager::processError → UsiEngineSession::onProcessError
        → UsiProtocolMachine::onProcessError（ProcessCrashed）→ （上と同じ）
      UsiMatchHandler::errorOccurred → Usi::onSessionError → Usi::errorOccurred
      （棋譜解析・CLI の実行器 EngineAnalysisRunner は UsiEngineSession::errorOccurred を直接受ける）

CSA:  CsaProtocolSession（効果 ProtocolError）→ CsaClient::errorOccurred（文は CsaClient::formatError）
        → CsaGameCoordinator::onClientError → CsaGameCoordinator::errorOccurred → CsaGameUiController::showError
      CsaClient::loginFailed → CsaGameCoordinator::onLoginFailed → CsaGameCoordinator::errorOccurred
      対局中のエラーは CsaGameCoordinator が中断（Chudan）として終局させる（onClientError・failGame）
```

USI の失敗の種類は `UsiErrorKind`（`src/engine/usiprotocolmachine.h`。`LaunchFailed`・`StartTimeout`・`HandshakeTimeout`・`ProcessCrashed`・`ProcessExited`・`StopTimeout`・`ProtocolError`）で、状態機械が失敗の状態へ移すときに1つだけ選ぶ。利用者に見せる文は `errorOccurred` の文字列で、種類は渡さない。

### ErrorBus

`ErrorBus::instance().postMessage(level, message)` は core など下の層からの知らせをアプリ全体へ流す（受けて出すのは ui の `NotificationPresenter`）。
プロトコル層では個別シグナルが上位に接続されているため、ErrorBus は使用しない。

---

## 4. エラー種別と対応

### USI プロトコル

| エラー種別 | ログレベル | シグナル | 例 |
|-----------|-----------|---------|-----|
| エンジン起動失敗 | `qCCritical`（`EngineProcessManager`） | `errorOccurred`（`LaunchFailed`・`StartTimeout`） | ファイル未存在、実行不可、起動タイムアウト。起動の失敗は呼び出しから戻った後に知らせる |
| エンジンクラッシュ・予期しない終了 | `qCCritical`（`EngineProcessManager`） | `errorOccurred`（`ProcessCrashed`・`ProcessExited`） | プロセス異常終了 |
| usiok/readyok タイムアウト | `qCWarning`（`"UsiEngineSession error:"`） | `errorOccurred`（`HandshakeTimeout`） | 初期化シーケンスのタイムアウト |
| bestmove フォーマット不正 | `qCWarning`（同上） | `errorOccurred`（`ProtocolError`） | パース失敗 |
| stop 後に bestmove が返らない | `qCWarning`（同上） | `errorOccurred`（`StopTimeout`） | 探索のやり直し・取りやめの後の無応答 |
| 局面のない探索の依頼 | `qCWarning`（`"search rejected: no position"`） | ー（依頼を断り false） | 空の position |
| コマンド送信失敗 | `qCWarning`（`"コマンド送信失敗:"`・`"プロセス未準備、コマンド無視:"`） | ー | プロセス未準備、改行・NUL を含むコマンド |
| 長すぎる受信行 | `qCWarning`（`" 受信: 1行が長すぎるので読み捨てます"`） | ー（読み捨て） | 上限を超える1行 |

### CSA プロトコル

| エラー種別 | ログレベル | シグナル | 例 |
|-----------|-----------|---------|-----|
| 接続タイムアウト | `qCWarning`（`"LineSocketTransport connection timeout"`） | `errorOccurred`（`ConnectTimeout`） | サーバー応答なし |
| ソケットエラー | ー | `errorOccurred`（`TransportError`） | 接続断、リモート切断（ログアウト中・終局後のサーバーからの切断は予定どおりとして `qCInfo` の `"Connection closed by server (expected)"`） |
| メッセージ送信失敗 | `qCWarning`（`"LineSocketTransport write failed:"`） | `errorOccurred` | ソケット書き込みエラー、CR/LF/NUL を含む行 |
| 受信データの上限超え | ー | `errorOccurred`（`OversizedInput`） | 切断する |
| ログイン失敗 | `qCWarning`（`"Login failed"`） | `loginFailed` | 認証エラー |
| サーバーの指し手を盤に指せない | ー | `errorOccurred`（`CsaGameCoordinator::failGame`） | 対局を中断として終える |
| 対局条件の局面を読めない・受けられない条件 | ー（通信ログに理由を出す） | ー（`CsaGameCoordinator` が `REJECT` する） | CSA 局面行の解析失敗、未対応の Format、時間無制限をエンジンで |
| 不正な数値 | `qCWarning`（`"Invalid numeric value for"`） | ー（その項目を読まない） | Game_Summary の `toInt()` 失敗・負の値 |

---

## 5. プロトコルメッセージのログ書式

### USI 送受信

```cpp
// EngineProcessManager が統一的にログ出力
qCDebug(lcEngine).nospace() << logPrefix() << " 送信: " << command;
qCDebug(lcEngine).nospace() << logPrefix() << " 受信: " << line;
```

### CSA 送受信

```cpp
// CsaClient が統一的にログ出力
qCDebug(lcNetwork).noquote() << "Sent:" << e.display;  // LOGIN のパスワードは伏せた表示用の行
qCDebug(lcNetwork).noquote() << "Recv:" << line;
```

### 書式の違い

- **USI**: `.nospace()` + `logPrefix()` で `[E1/P1] エンジン名 送信: command` 形式
- **CSA**: `.noquote()` でプロトコルメッセージをそのまま出力

この違いはプロトコルの性質に由来する（USIは複数エンジン管理のためプレフィックス付加が必要）。

---

## 6. Warning メッセージの書式ガイドライン

```cpp
// 良い例: コンテキスト + 問題 + 値
qCWarning(lcEngine) << logPrefix() << "コマンド送信失敗:" << command;
qCWarning(lcNetwork) << "Invalid numeric value for" << key << ":" << value;

// 避ける例: コンテキスト不足
qCWarning(lcEngine) << "empty";
qCWarning(lcNetwork) << "error";
```

### 必須要素

1. **発生箇所**: メソッド名またはコンテキスト（例: `"removeEngineAt:"`, `"sendRawCommand:"`、エンジンなら `logPrefix()`）
2. **問題の内容**: 何が想定外だったか（例: `"invalid index"`, `"Invalid numeric value"`）
3. **関連する値**: デバッグに必要なデータ（例: 受信した指し手文字列、項目名と値）
