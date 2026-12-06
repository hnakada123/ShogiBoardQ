# セキュリティ監査レポート（2026-12-06）

- **対象コミット**: `9ff7aa96` (`main`) / サブモジュール `Hayanagi` (`ceedbce`, v1.5.4)
- **監査対象**: リポジトリ全体
  - C++17 / Qt6 本体・CLI・Headless・Automation API・詰将棋ソルバ/生成/SQLite（`src/`）
  - Rust P2P 通信プロセス・プロトコル・OS サンドボックス（`peer/`・`protocol/`）
  - Python MCP サーバー（`mcp/`）
  - 同梱エンジンサブモジュール（`Hayanagi/`）
  - ビルド・CI・パッケージング・依存関係（`CMakeLists.txt`・`.github/workflows/`・`scripts/`・`packaging/`・`Cargo.lock`）
- **脅威モデル**: `SECURITY.md` および `docs/dev/p2p-game-spec.md` に準拠
  - 非信頼入力: 棋譜・定跡・局面集・詰将棋集・貼付文字列・外部チェックポイント JSON
  - 悪意ある CSA サーバー・平文 CSA 通信の中間者
  - プロンプトインジェクション等で操られた AI エージェント（MCP 制限モード）
  - 悪意ある P2P 相手・細工された招待文字列・協力ノード・侵害された `shogiboardq-peer`
  - 同一マシン上の別ユーザー・ビルド/配布サプライチェーン
  - 利用者が登録した USI エンジンおよび非制限 MCP モード（`SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI=1`）は原則信頼境界外としつつ、C++ 側の多層防御（`AutomationMeta::Access::Forbidden` 等）の適用漏れは監査対象に含めた。

> **修正・検証の進み具合**: 2026-12-06 に本監査の全項目（High 10件・Medium 17件・Low 13件・Info 4件）について、`Hayanagi` サブモジュールを含めコード修正・回帰テスト追加・ビルド/テスト検証を実施した（設計トレードオフや運用依存の残存事項を含む詳細は「6. 修正・検証の記録」を参照）。

---

## エグゼクティブサマリー

過去の監査（2026-10-23 / 11-07 / 11-13 / 11-21 / 11-30）により、TLS 強制検証、SQL パラメータバインド、`BoundedFile::read`、決定的 CBOR、コンパイラ/リンカ堅牢化、および通常ビルドでの `--automation` と P2P の分離など、堅固なセキュリティ基盤が構築されていた。**即時 RCE・TLS 検証無効化・SQL インジェクションに該当する Critical 脆弱性は確認されなかった。**

一方で、2026-12 の大規模リファクタリング（`c1b77f1d` / `b235c6e9` / `49e6030c` / `0d43a907`）・長手数詰将棋機能拡張（`f6977cfb` / `d792ac32` / `3e129cb7` / `9ff7aa96`）および既存防御の隙間において、**High 10件・Medium 17件・Low 13件・Info 4件**（計 44 件）を特定し、優先順に対処した。

| 重要度 | 件数 | 主なリスク領域 |
|---|---:|---|
| **Critical** | 0 | 該当なし |
| **High** | 10 | 内蔵 Hayanagi メモリ破壊・スタック枯渇、MCP 制限モード迂回・情報漏洩、C++ パス NUL 切り捨て、Linux P2P サンドボックス抜け穴、P2P `relay_only` 迂回、`AutomationServer` 再入ガード破綻・DoS、パーサ/定跡 OOM DoS |
| **Medium** | 17 | Linux 同梱 `libsodium` CVE-2025-69277、CSA 空行 DoS/非合法手、`PlayerCard`/対局情報 V21 迂回、`Forbidden`・`Qt::PlainText` 適用漏れ、P2P 招待クラッシュ・`49e6030c` リグレッション・鍵管理不備・Move-Peek、ReDoS、チェックポイント/棋譜 UB、IPC/MCP/ファイル権限・Symlink/ADS |
| **Low** | 13 | CSA 状態機械/ログマスク、P2P 再接続/IPC/Windows 配列境界、`CMAKE_BUILD_TYPE` 未指定時の環境変数有効化、SQLite WAL 権限順、並列 df-pn 競合、Debug ログ/自動保存、`ftp://` リンク、MCP 運用衛生、CI テスト死角 |
| **Info** | 4 | Rust 一時秘密未ゼロ化、USI NUL/構文検証、ツールチップ/ファイル名衛生、依存バージョン情報 |

---

## 1. 指摘一覧

### High（10件）

| ID | 領域 | 概要 | 対応状況 |
|---|---|---|---|
| **A1** | Hayanagi / 詰将棋 | 公開固定シード Zobrist 衝突＋置換表着手の未検証 `do_move()` によるプロセス内境界外読み書き | 修正済（本体＋Hayanagi） |
| **A2** | Hayanagi / 詰将棋 | `shogi::Position::HistoryNode` の再帰デストラクタによるスタックオーバーフロー・手順長上限欠如 | 修正済（本体＋Hayanagi） |
| **A3** | MCP / Automation | 制限モードで GUI 操作・設定永続化ツール（`click_board_square` 等）が許可 | 修正済 |
| **A4** | MCP / Automation | 制限モードでの非表示ログ/履歴/ダイアログ情報漏洩と `<untrusted-data>`・`.json` 保護迂回 | 修正済 |
| **A5** | Headless / CLI / Automation | C++ パス検証・パラメータ検証での NUL バイト（`\u0000`）切り捨てバイパス | 修正済 |
| **A6** | P2P / Linux サンドボックス | seccomp デナイリスト＋Landlock BestEffort のギャップ（`SYS_truncate`・SysV IPC・`SYS_prctl`・`SYS_prlimit64`） | 修正済（短期堅牢化完了） |
| **A7** | P2P / プライバシー | 協力ノードの `Identify.listen_addrs` 無条件信頼による `relay_only` 迂回（IP 漏洩）と `node_addrs` 枠枯渇 | 修正済 |
| **A8** | Automation Server | `onReadyRead` の再入時 UAF 保護破綻（`QSet`）および無制限 `readAll()`・O(N²) DoS | 修正済 |
| **A9** | 棋譜パーサ | KIF/KI2・USEN・JKF の空変化・終局変化による `kMaxMoves` 迂回（メモリ増幅 OOM DoS） | 修正済 |
| **A10** | 定跡パーサ | `YaneuraouBookCodec::load` の無制限行/ファイル読込（OOM DoS）と FIFO/デバイス TOCTOU ハング | 修正済 |

### Medium（17件）

| ID | 領域 | 概要 | 対応状況 |
|---|---|---|---|
| **M1** | 供給網 / P2P 暗号 | Linux 配布物/CI での古い `libsodium`（CVE-2025-69277 影響版）の同梱・利用 | 修正済（1.0.22 固定＋CMake 警告） |
| **M2** | CSA 通信 | `LineSocketTransport::onReadyRead` の空行フラッドによる `kMaxLinesPerTurn`・Summary 上限迂回 | 修正済 |
| **M3** | CSA 対局 | サーバー受信手の合法性未検証（`validateLegality = false`）による玉欠落盤面破壊 | 修正済 |
| **M4** | Qt UI | `PlayerCard` ツールチップおよび `GameInfoPane` による V21 長さ上限バイパス | 修正済 |
| **M5** | Automation / Qt UI | `AutomationMeta::Access::Forbidden` の適用漏れ（`kTypeFilename`・パス欄等）と検証順序・メニュー境界不備 | 修正済（注記あり） |
| **M6** | Qt UI | `QLabel` の `Qt::PlainText` 設定漏れによる RichText / HTML インジェクション（2 箇所） | 修正済 |
| **M7** | P2P / IPC | 細工された招待文字列・MeetCode 検証で `shogiboardq-peer` が強制終了するリモート DoS と私設 IP 許可スコープ過大 | 修正済 |
| **M8** | P2P（`49e6030c` 回帰） | `streams::accept_task` の早期 `AcceptPermit` 解放による着信枠迂回と `internal` チャンネル飽和 | 修正済 |
| **M9** | P2P 協力ノード | `MeetStore::source_buckets` 上限枯渇 DoS（`prefix_buckets` 検査前に新規エントリ挿入） | 修正済 |
| **M10** | P2P 鍵管理 | C++ QtKeychain CoW detach ゼロ化漏れ・平文ダウングレード未検知・Symlink 追従、Rust `--service` 鍵読込 TOCTOU・未ゼロ化 | 修正済 |
| **M11** | P2P プロトコル | `Match::playMove` 後の引き分け・中断申し出による次手先読み（Move-Peek）リスク | 部分軽減＋仕様文書化（6.2 参照） |
| **M12** | 棋譜パーサ | `KifuParseCommon::extractHeaderGameInfo` の正規表現による O(N³) ReDoS | 修正済 |
| **M13** | 詰将棋生成 | 非信頼チェックポイント JSON 復元時の未制限配列・符号付き整数オーバーフロー UB | 修正済 |
| **M14** | パーサ / Hayanagi | 棋譜・SFEN 数値変換における複数の符号付き整数オーバーフロー UB（3 箇所） | 修正済（本体＋Hayanagi） |
| **M15** | Automation IPC | ローカルソケット・エンドポイントファイルの権限レース・TOCTOU およびピア認証・制限モード不在 | 修正済 |
| **M16** | MCP Server | `JobManager` メモリ枯渇（失敗ジョブ無制限保持・`stderr` デッドロック）と `analyze_kifu` 一時ファイル削除レース | 修正済 |
| **M17** | ファイル I/O / 権限 | 設定・スクショ・音声キャッシュ権限不備、`ImageFileWriter`/`Appender` の Symlink 書込、Windows NTFS ADS/予約名バイパス | 修正済 |

### Low（13件）・Info（4件）

| ID | 重要度 | 領域 | 概要 | 対応状況 |
|---|---|---|---|---|
| **L1** | Low | CSA 状態機械 | 同意前 `START:` の即時切断欠如・`START:<gameId>` 未照合・`Your_Turn` 欠落時 `AGREE` | 修正済 |
| **L2** | Low | CSA パスワード衛生 | `LOGIN` ログマスク抜け・`CsaGameDialog` パスワード欄残存・`cleanup()` メモリ未消去 | 修正済 |
| **L3** | Low | P2P 再接続同期 | 同期中終局の `proposeResult()` 欠落と `SyncChunk{final:true}` 目標照合欠落 | 修正済 |
| **L4** | Low | `PeerProcess` IPC | 受信バッファ O(N²) シフト・1 ティック上限なし・重複応答の黙殺 | 修正済 |
| **L5** | Low | Windows AppContainer | `peerconfinement_win.cpp` の配列上限参照ミス（`m_capabilitySids` vs `m_capabilities`） | 修正済 |
| **L6** | Low | P2P 起動制御 | `CMAKE_BUILD_TYPE` 未指定ビルドでの `SHOGIBOARDQ_PEER_EXECUTABLE` 有効化 | 修正済 |
| **L7** | Low | 詰将棋 SQLite | `PRAGMA journal_mode=WAL` 前の `-wal`/`-shm` 権限設定順 | 修正済 |
| **L8** | Low | 詰将棋キャッシュ | `computeEngineKey` 非通常ファイルフォールバック・`TsumeEvaluationCache` PV 上限判定順 | 修正済 |
| **L9** | Low | 並列 df-pn | `m_abortedPermanently` と `m_localStop` の競合・`TsumeProofTable` 空時サイズ減算防御 | 修正済 |
| **L10** | Low | Debug ログ / 自動保存 | カレントディレクトリ `debug.log` の無制限追記・棋譜自動保存の連番 TOCTOU | 修正済 |
| **L11** | Low | Qt UI リンク | `CommentEditorPanel` の `ftp://` リンク化と `openUrl` 直前スキーム再検証欠落 | 修正済 |
| **L12** | Low | MCP プロセス/ファイル | `proc.wait()` 後の PID 再利用レース・一時出力ディレクトリ未掃除・Windows 相対 `PATH` | 修正済 |
| **L13** | Low | CI / 供給網 / その他 | CI 式展開・P2P Sanitizer 死角・Windows DLL 署名・notarytool 引数・貼付サイズ上限・Hayanagi TT/USI・`UsiScore::negated()` UB | 修正済（運用項目は 6.2 参照） |
| **I1** | Info | Rust 暗号衛生 | 一時秘密鍵（`invites.rs`/`presences.rs`/`meet.rs`）の未ゼロ化・`constant_time_eq` 最適化耐性 | 修正済 |
| **I2** | Info | USI 送信防御 | `EngineProcessManager` の `\0` 未拒否・`UsiProtocolMachine` の `setoption` 構文未検証 | 修正済 |
| **I3** | Info | UI/ファイル名衛生 | `JosekiWindow` の `plainToolTip()` 未使用・`ScreenshotService` ファイル名制御文字サニタイズ | 修正済 |
| **I4** | Info | 依存バージョン | `curve25519-dalek 4.1.3`（既定ビルド非影響）・Linux 配布 Qt 6.7 系 EOL の確認記録 | 記録済（6.2 参照） |

---

## 2. High 詳細

### [A1] Hayanagi 公開固定シード Zobrist 衝突＋置換表着手の未検証 `do_move()` によるプロセス内境界外読み書き
- **箇所**: `Hayanagi/src/position.cpp`（Zobrist 生成・`add_hand_piece`/`remove_hand_piece`/`do_move`）、`Hayanagi/src/tsume.cpp`（`unpack_move`/`solve`）、`src/tsume/solver/tsumesolutionsearch.cpp`、`src/tsume/solver/tsumelocalsolver.cpp`、`src/tsume/play/tsumegamesession.cpp`
- **原因と影響**:
  1. `Hayanagi` の Zobrist テーブルが公開固定シードから線形 XOR で生成され、意図的なハッシュ衝突局面対を構成可能だった。
  2. `TsumeSearch::unpack_move()` が座標範囲のみ検査し、自駒所有・持ち駒在庫・玉取り禁止等の合法性を検証せず、静的リンクされた呼出元 3 箇所も合法手検証なしで `Position::do_move()` へ渡していた。
  3. 衝突で玉取りや持ち駒不足の非合法手が返ると、`hands_[c][8]`（サイズ 8）への境界外書き込みや `zobrist().hand[c][index][-1]` の境界外読み取りが発生し得た。

### [A2] Hayanagi `shogi::Position::HistoryNode` の再帰デストラクタによるスタックオーバーフロー・手順長上限欠如
- **箇所**: `Hayanagi/src/position.h` / `position.cpp`、`Hayanagi/src/usi_engine.cpp`、`src/tsume/solver/tsumepositionops.cpp`、`src/tsume/play/tsumelinereplay.cpp`、`src/tsume/solver/tsumeimmunefilter.cpp`
- **原因と影響**: `HistoryNode::previous` の `std::shared_ptr` 連鎖が再帰解放されるため、長い手順を持つ非信頼棋譜・局面集・USI `position ... moves ...` を処理すると破棄時にスタックオーバーフローでクラッシュした。

### [A3] MCP 制限モードで GUI 操作・設定永続化ツールが許可されている
- **箇所**: `mcp/shogiboardq_mcp/tooldefs.py`、`src/headless/automationmethodspecs.cpp`、`src/automation/automationcommands*.cpp`
- **原因と影響**: `click_board_square`・`configure_dock`・`show_dock`・`close_dialog`・`menu_favorites` 等に `unrestricted=True` が未設定で、制限モードの非信頼 AI エージェントがライブ対局の盤面クリック・成り拒否・設定改ざん・`16384×16384` ドック確保による OOM を起こし得た。

### [A4] MCP 制限モードでの情報漏洩と `<untrusted-data>`・`.json` 保護の迂回
- **箇所**: `mcp/shogiboardq_mcp/tooldefs.py`、`mcp/shogiboardq_mcp/handlers_app.py`、`src/automation/automationwidgets.cpp`、`src/automation/automationcommands_menu.cpp`、`src/kifu/kifuformat.cpp`
- **原因と影響**:
  1. `get_widget_text`・`list_menu_actions`・`capture_screenshot` が制限モードから利用でき、非表示ログや最近使ったファイル履歴・開いているダイアログの内容を読み取れた。
  2. `describeWidgets()` / `menu.items` が `w->window() == root` を検証しておらず別ウィンドウのセレクタが素通りした。
  3. `get_widget_text`・`get_clipboard`・`load_kifu` の `warnings` に `fmt.untrusted(...)` が未適用だった。
  4. `KifuFormats::detectFile` が `.json` ファイルの内容により KIF 等へフォールバックし、非棋譜 JSON の内容が漏洩し得た。

### [A5] C++ パス検証の NUL バイト（`\u0000`）切り捨てによる拡張子制限・パス検査バイパス
- **箇所**: `src/headless/inputpath.cpp`、`src/headless/outputpath.cpp`、`src/headless/paramspec.cpp`、`src/automation/automationserver.cpp`、`src/automation/automationcommands_screenshot.cpp`、`mcp/shogiboardq_mcp/paths.py`
- **原因と影響**: JSON の `\u0000` が `QString` 内に保持され、`QFileInfo::suffix()` は末尾拡張子を返す一方、OS のファイル API は先頭 NUL でパスを切り捨てるため、拡張子ホワイトリストを迂回し得た。

### [A6] Linux P2P サンドボックス（seccomp デナイリスト＋Landlock BestEffort）の複数ギャップ
- **箇所**: `peer/sandbox/src/linux.rs`
- **原因と影響**: Landlock ABI V1/V2 環境で `SYS_truncate` が許可され任意ファイルを 0 バイト破壊でき、また SysV IPC (`shm*`/`msg*`/`sem*`)・POSIX `mq_*`・`SYS_prctl`（`PR_SET_PDEATHSIG` 解除）・`SYS_prlimit64`・`SYS_setpriority`/`ioprio_set`/`sched_set*`・`SYS_setsid`・`getxattr`/`listxattr` 系が未遮断だった。

### [A7] P2P 協力ノードの `Identify.listen_addrs` 無条件信頼による `relay_only` プライバシー迂回と `node_addrs` 枠枯渇
- **箇所**: `peer/src/node/events.rs`、`peer/src/service.rs`、`peer/src/addr.rs`
- **原因と影響**: 協力ノードが `Identify` で広告した任意の公開アドレスを `allow_node` で直接ダイヤル許可集合へ登録していたため、`relay_only = true` の利用者を第三者へ直接接続させ IP を漏洩させたり、`node_addrs` 上限 64 枠を枯渇させられた。

### [A8] `AutomationServer::onReadyRead` の再入時 UAF 保護破綻および無制限 `readAll()`・O(N²) DoS
- **箇所**: `src/automation/automationserver.h` / `automationserver.cpp`
- **原因と影響**: `m_handlingSockets` が `QSet` で参照カウントになっておらず入れ子イベントループ復帰時に保護が剥がれる問題に加え、サイズ上限前の無制限 `readAll()`、毎行先頭 `remove()` の O(N²) 処理、同時接続数・書込キュー上限欠如があった。

### [A9] KIF/KI2・USEN・JKF パーサの空変化・終局変化による `ParseContext::kMaxMoves` 迂回（OOM DoS）
- **箇所**: `src/kifu/model/kifparsetypes.h`、`src/kifu/formats/kiflinebuilder.cpp`、`usencodec.cpp`、`usentosfenconverter.cpp`、`jkftosfenconverter.cpp`、`kiftextparser.cpp`
- **原因と影響**: 空変化や終局のみの変化が `takeMove()` を消費せず総変化数上限もなかったため、64 MiB 制限内の入力から数千万個の変化ノードを生成させ OOM を誘発できた。

### [A10] `YaneuraouBookCodec::load` の無制限行/ファイル読込（OOM DoS）と FIFO/デバイス TOCTOU ハング
- **箇所**: `src/kifu/joseki/yaneuraoubookcodec.cpp`
- **原因と影響**: `QFileInfo::isFile()` 後の `QFile::open()` に TOCTOU 窓があり、ファイルサイズ・行長・局面数・候補手数・コメント長の上限がなく、`int lineNumber` もオーバーフローし得た。

---

## 3. Medium 詳細

- **M1（Linux `libsodium` CVE-2025-69277）**: `P2p::Crypto::isValidPublicKey` が `crypto_core_ed25519_is_valid_point()` を直接呼んでおり、`libsodium <= 1.0.20` に該当 CVE が存在する。Linux コンテナ（`1.0.20`）と GitHub Actions `build-linux`（Ubuntu 24.04 の `1.0.18`）が古い版を使っていた。
- **M2（CSA 空行フラッド）**: `LineSocketTransport::onReadyRead` が空行で `linesThisTurn` を進めず、連続 `\n` でイベントループ占有・無期限滞留を起こせた。
- **M3（CSA サーバー受信手の合法性未検証）**: `applyConfirmedMove` が `validateLegality = false` で適用しており、玉取りや非合法手で盤面破壊・外部エンジン異常終了を誘発し得た。
- **M4（V21 長さ上限バイパス）**: `GlobalToolTip`・`plainToolTip()`・`GameInfoEditModel::presentedText()` に文字数・折り返し上限がなく、巨大な対局者名やヘッダ値で GUI フリーズ/OOM を起こせた。
- **M5（`Forbidden` 適用漏れ・順序不備）**: `EngineOption::kTypeFilename` および名前に `Path` を含むエンジン設定、`ByoyomiSoundSettingsDialog`、`JosekiBookMergeDialog` が未保護であり、`widget.setValue` が `requireInteractive` より先に `writer()` を呼び、`menu.items`/`menu.select` の所属ウィンドウ検証が抜けていた。
- **M6（Qt RichText インジェクション）**: `TsumePlayDialog` のステータス/ヘッダラベルと `EngineSettingsOptionHandler::createSpinBox` の範囲ラベルに `Qt::PlainText` が未設定で、`UsiLineParser::parseOption` の `spin` 属性数値検証も欠落していた。
- **M7（P2P 招待 DoS・私設 IP スコープ）**: 未知形状や長大/非 ASCII 文字を含む multiaddr が `inspect_invite` IPC 経由で C++ 側プロトコル違反（`shogiboardq-peer` 即終了）を起こし、`allow_private` が `(PeerId, Multiaddr)` に限定されず `relay_only` 時も提示されていた。
- **M8（`49e6030c` リグレッション）**: `streams::accept_task` が `internal.send().await` 前に `drop(permit)` しており、着信同時枠を迂回して共有 `internal` チャンネルを飽和させられた。
- **M9（協力ノード `MeetStore` 枯渇 DoS）**: `MeetStore::allow()` が `prefix_buckets` より先に `source_buckets` へ挿入するため、単一 IPv6 `/48` から異なる `/64` で 4,096 枠を枯渇させられた。
- **M10（P2P 鍵管理）**: QtKeychain `binaryData()` の CoW 共有バッファ未ゼロ化、パスフレーズ `QString` のスレッド間値渡し、`Method::Passphrase` の空パスフレーズ/平文ダウングレード未検知、方式切替時の旧 Keychain 残留、`P2pOwnerFile::ensureDirectory` / `scrubAndRemove` / Rust `load_identity` の Symlink/TOCTOU/未ゼロ化。
- **M11（P2P Move-Peek）**: 自分の引き分け・中断申し出後に着手を進めた際の、未承認着手と申し出承諾の相互作用。
- **M12（`extractHeaderGameInfo` ReDoS）**: `^\s*([^：:]+?)\s*[：:]\s*(.*?)\s*$` がコロン無しの空白混じり長行で O(N³) バックトラックを起こした。
- **M13（チェックポイント JSON 復元）**: 配列上限・有限性/範囲チェック・カウンタ上限不足により OOM や符号付き整数オーバーフロー UB が発生し得た。
- **M14（数値変換 UB）**: BOD 手数（`kiflexer.cpp`）、CSA 消費時間（`csaformatter.cpp`）、Hayanagi `set_sfen`/`to_sfen` の 3 箇所に符号付き整数オーバーフロー UB があった。
- **M15（Automation IPC 堅牢化）**: ソケット親ディレクトリ・エンドポイントファイルの権限レース/TOCTOU、Unix ピア UID 照合不在、および制限モード専用起動フラグの不在。
- **M16（MCP `JobManager`・引数長）**: 終了ジョブ総数上限欠如、長大 `stderr` 行によるデッドロック、`start()` タイムアウト/キャンセル時の停止漏れ、CLI/Automation 文字列引数長上限不足。
- **M17（ファイル権限・Symlink・Windows ADS）**: `ShogiBoardQ.ini`・スクショ・音声キャッシュの権限、`ImageFileWriter`・`TsumeCollectionWriter::Appender` の非原子的/Symlink 書込、`paths.py`・`InputPath`・`OutputPath` の Windows NTFS ADS および予約デバイス名バイパス。

---

## 4. Low / Info 詳細

- **L1（CSA 状態機械）**: 同意前 `START:` が `CloseTransport` のみで `DisconnectedPhase` へ即遷移せず、`START:<gameId>` の一致検証および `Your_Turn` 欠落時の拒否が欠けていた。
- **L2（CSA パスワード衛生）**: `redactSensitiveCommand` が小文字・タブ・先頭空白・不正形式の `LOGIN` を完全マスクせず、`CsaGameDialog` 再利用時のパスワード残存と `CsaGameCoordinator::cleanup()` での未消去があった。
- **L3（P2P 再接続同期）**: `SyncChunk{final:true}` の目標 ply/hash 照合と、同期完了後の棋譜終局に対する `proposeResult()` が欠落していた。
- **L4（`PeerProcess` IPC）**: 毎メッセージ先頭シフトによる O(N²) 処理・1 ティック上限なし・既応答 `requestId` への重複応答黙殺。
- **L5（Windows AppContainer）**: `peerconfinement_win.cpp` の capability 配列上限チェックが別配列のサイズを参照していた。
- **L6（`SHOGIBOARDQ_PEER_EXECUTABLE`）**: `QT_NO_DEBUG` 未定義（`CMAKE_BUILD_TYPE` 未指定）で本番相当ビルドでも環境変数差し替えが有効になっていた。
- **L7（SQLite WAL 権限順）**: `PRAGMA journal_mode=WAL` 前に `-wal`/`-shm` へ `restrictToOwner()` を呼んでいた。
- **L8（詰将棋キャッシュ）**: `computeEngineKey` の非通常ファイルフォールバックと `TsumeEvaluationCache` の PV 上限事後チェック。
- **L9（並列 df-pn）**: `m_abortedPermanently` と `m_localStop` の競合、`TsumeProofTable` 空時の `size() - 1` アンダーフロー防御欠如。
- **L10（Debug ログ・自動保存 TOCTOU）**: Debug ビルドのカレントディレクトリ `debug.log` 追記（サイズ上限・`O_NOFOLLOW` なし）と、棋譜自動保存の連番探索〜書込間の TOCTOU。
- **L11（`ftp://` リンク・`openUrl`）**: `CommentEditorPanel` が `ftp://` をリンク化し `openUrl` 直前のスキーム再検証を省略していた。
- **L12（MCP 衛生）**: `proc.wait()` 後の `kill_process_group()` による PID 再利用レース、一時出力フォルダ未掃除、Windows `find_cli` の相対 `PATH` 検索。
- **L13（CI / 供給網 / その他）**: `ci.yml` の `${{ github.base_ref }}` 直接展開および Sanitizer での P2P 無効化、`release.yml` の Windows `libsodium.dll` 未署名、`build-macos.sh` の `--password` 引数渡し、`PKGBUILD` のバージョン要件/タグ検証、貼付棋譜サイズ上限（`kifuloadparser.cpp`）、Hayanagi TT ティアリング（`search.cpp`）・`perft`/`bench` 深さ未クランプ（`usi_engine.cpp`）、`UsiScore::negated()` の `INT_MIN` UB。
- **I1〜I4**: Rust 一時秘密ゼロ化と `constant_time_eq` の最適化耐性（I1）、USI `\0` 拒否と `setoption` 構文検証（I2）、`JosekiWindow` ツールチップと `ScreenshotService` ファイル名衛生（I3）、`curve25519-dalek 4.1.3` および Linux 配布 Qt 6.7 のバージョン確認（I4）。

---

## 5. 直近リファクタリング回帰確認

- **CSA Sans-I/O 分離 (`LineSocketTransport` + `CsaProtocolSession`)**: TLS 強制・平文ダウングレード防止・S9/V1/V11/V17 対策に新規リグレッションはなかった（M2・L1 はリファクタ前からの残存）。
- **P2P リファクタリング (`49e6030c`)**: サンドボックス分割・スキーマ自動生成・決定的 CBOR・`PeerLinks` 解放は概ね健全だったが、**M8（`streams::accept_task` の `drop(permit)` 先行）** が新規リグレッションとして混入していたため今回修正した。

---

## 6. 修正・検証の記録（2026-12-06）

### 6.1 全 44 件の修正内容と確認結果

| ID | 修正内容・主な変更ファイル | 検証方法 |
|---|---|---|
| **A1** | `Hayanagi/src/types.h` (`Move::operator==`)、`Hayanagi/src/position.h/.cpp`（`build_zobrist()` プロセス起動時ソルト・`is_legal_move()`・`add_hand_piece`/`remove_hand_piece`/`hand_count` 境界検査）、`Hayanagi/src/tsume.cpp`（`unpack_move` 擬似合法性検査・ルート `is_legal_move()` 検証と世代更新再試行）、`src/tsume/solver/tsumesolutionsearch.cpp`・`tsumelocalsolver.cpp`・`src/tsume/play/tsumegamesession.cpp`（呼出元 `is_legal_move` 検証） | Hayanagi `test_security_regressions`、`tst_tsume_solution_search`（8回連続実行含む）・`tst_tsume_play` |
| **A2** | `Hayanagi/src/position.h/.cpp`（`HistoryNode` の `use_count() == 1` 反復デストラクタ）、`Hayanagi/src/usi_engine.cpp`（`500000` 手上限）、`src/tsume/solver/tsumepositionops.cpp`・`tsumeimmunefilter.cpp`・`src/tsume/play/tsumelinereplay.cpp`（手順長上限追加） | Hayanagi `test_security_regressions`（60,000手履歴破棄）、`tst_tsume_line_replay`・`tst_tsumeshogi_verification` |
| **A3** | `mcp/shogiboardq_mcp/tooldefs.py`（`click_board_square`・`configure_dock`・`show_dock`・`close_dialog`・`menu_favorites` 等 12 ツールを `unrestricted=True` 化）、`src/headless/automationmethodspecs.cpp`（`dock.configure` の `width`/`height` 上限 4096）＋ `specs.json` 再生成 | `mcp/tests/test_security.py`、`tst_param_specs`（`nulBytesAdsAndDockLimitsAreEnforced`） |
| **A4** | `mcp/shogiboardq_mcp/tooldefs.py`（`get_widget_text`・`list_menu_actions`・`capture_screenshot`・`list_actions`・`list_docks`・`list_dialogs`・`click_branch_node` を `unrestricted=True` 化）、`mcp/shogiboardq_mcp/handlers_app.py`（`get_clipboard`・`load_kifu` `warnings`・`get_widget_text` を `fmt.untrusted(...)` 包囲＋30,000文字切詰）、`src/automation/automationwidgets.cpp`・`automationcommands_menu.cpp`（`w->window() == root` 強制）、`src/kifu/kifuformat.cpp`（`.json` を常に `KifuFormat::Jkf` 固定） | `tst_automation_security`（`crossWindowSelectorsAreRejected`）、`tst_kifuformat`（`json-non-jkf-forced`）、`mcp/tests/test_security.py` |
| **A5** | `src/headless/inputpath.cpp`・`outputpath.cpp`・`paramspec.cpp`、`src/automation/automationserver.cpp`・`automationcommands_screenshot.cpp`、`mcp/shogiboardq_mcp/paths.py` で NUL バイトを `invalid_argument` 拒否 | `tst_param_specs`、`mcp/tests/test_security.py`（`test_nul_bytes_and_windows_special_paths_rejected`） |
| **A6** | `peer/sandbox/src/linux.rs` に `SYS_truncate`・SysV IPC（`shm*`/`msg*`/`sem*`）・POSIX mqueue（`mq_*`）・`SYS_prlimit64`・`SYS_setpriority`・`SYS_ioprio_set`・`SYS_sched_set*`・`SYS_setsid`・`getxattr`/`listxattr` 系を追加し、`SYS_prctl` は `PR_SET_NAME`/`PR_GET_NAME` 以外を拒否 | `cargo test --locked --workspace`（`linux::tests::filters_build`・`selftest`）、`tst_p2p_sandbox` |
| **A7** | `peer/src/node/events.rs`・`peer/src/service.rs` から `Identify.listen_addrs` に対する `allow_node` 呼出を削除（協力ノード直接接続先を利用者指定 `bootstrap` に限定） | `cargo test --locked --workspace`（`relay_only_*` IPC 結合試験含む） |
| **A8** | `src/automation/automationserver.h/.cpp` で `m_handlingDepth` 参照カウント化、有界読込（`kMaxMessageBytes + 1`）、オフセット O(N) 走査、`kMaxLinesPerTurn = 64` によるキュー分割、`kMaxConcurrentClients = 16`、`kMaxPendingWriteBytes = 16 MiB` を導入 | `tst_automation_dispatcher`、`tst_automation_security`、`mcp/tests/` 全 243 テスト |
| **A9** | `src/kifu/model/kifparsetypes.h`（`kMaxVariations = 50'000`、`takeVariation()`）、`kiflinebuilder.cpp`（`addTerminal()` も移動数計上）、`usencodec.cpp`・`usentosfenconverter.cpp`・`jkftosfenconverter.cpp`・`kiftextparser.cpp` に変化数上限適用 | `tst_kifconverter`（`emptyVariationFloodIsCapped`）、全棋譜変換テスト（KIF/KI2/CSA/JKF/USI/USEN） |
| **A10** | `src/kifu/joseki/yaneuraoubookcodec.cpp` で Unix `O_RDONLY \| O_NONBLOCK \| O_NOCTTY \| O_CLOEXEC`＋`fstat(S_ISREG)`、上限（512 MiB / 行 1 MiB / 400万局面 / 1600万手 / コメント 4 KiB）、`qint64 lineNumber` を導入 | `tst_joseki_book`・`tst_joseki_import`・`tst_josekiwindow` |
| **M1** | `scripts/linux-container/Dockerfile`（公式 `libsodium-1.0.22.tar.gz` SHA-256 検証＋コンテナ内 Arch パッケージ化）、`.github/workflows/release.yml` `build-linux`（同ソース SHA-256 検証ビルド）、`CMakeLists.txt`（`< 1.0.21` 時に警告出力）、`scripts/build-macos.sh`（`< 1.0.21` 警告）、`packaging/arch/PKGBUILD`（`libsodium>=1.0.21`） | ローカル `libsodium 1.0.22` で構成/ビルド確認、公式 SHA-256 照合（コンテナ/CI 実機実行は次リリース時確認） |
| **M2** | `src/network/linesockettransport.h/.cpp` で空行も `linesThisTurn` に計上し、連続空行上限 `kMaxConsecutiveEmptyLines = 1000` 超過時に `rejectOversizedInput()` で切断 | `tst_csaprotocol`（`csaClient_consecutiveEmptyLinesDisconnect`） |
| **M3** | `src/network/csagamecoordinator.cpp` で受信手を検査し、玉取り手は即 `failGame()`、その他非合法手は盤面適用せず `deferVerdict()`（`validateLegality = true`） | `tst_csagamecoordinator`（`serverIllegalMoveDefersVerdictAndKingCaptureFails`） |
| **M4** | `src/widgets/globaltooltip.cpp`（折り返し・最大幅 600px・2000文字切詰）、`src/style/plaintooltip.cpp`（合計2000文字切詰）、`src/models/gameinfoeditmodel.cpp`（`presentedText()` 2000文字切詰、編集/保存用の `EditRole` は保持） | `tst_plain_tooltip`、`tst_game_info_pane`、`tst_ui_display_consistency` |
| **M5** | `src/dialogs/enginesettingsoptionhandler.cpp`（`kTypeFilename` および `Path` 名オプションを `Forbidden` 化）、`src/dialogs/byoyomisoundsettingsdialog.cpp`・`josekibookmergedialog.cpp`（パス欄・参照ボタンを `Forbidden` 化）、`src/automation/automationcommands_widget.cpp`（`requireInteractive` 先行）、`src/automation/automationcommands_menu.cpp`（親ウィンドウ・ホスト可視性検査）。※一部 UI テスト対象の扱いについては 6.2 参照 | `tst_automation_security`、`tst_engineregistrationhandler`、`mcp/tests/` |
| **M6** | `src/dialogs/tsumeplaydialog_ui.cpp`（`status`/`header` に `Qt::PlainText`）、`src/dialogs/enginesettingsoptionhandler.cpp`（`range` に `Qt::PlainText`）、`src/engine/usilineparser.cpp`（`spin` 属性の `qint64` 検証および `min <= max` 検証） | `tst_usilineparser`（`parsesOptionDeclaration` 拡張）、`tst_tsume_play` |
| **M7** | `peer/src/addr.rs`・`peer/src/node/requests.rs` で `is_private` に `has_known_shape && !is_circuit` 要求、`allowed_private` を `(Option<PeerId>, Multiaddr)`（厳密一致・`!relay_only`）に限定、`check_invite` / `format_inspect_result` で未知形状・非 ASCII・256 文字超を除外 | `cargo test --locked --workspace`（`addr::tests::allowed_private_is_scoped_and_blocked_in_relay_only`） |
| **M8** | `peer/src/node/internal.rs`・`streams.rs`・`node.rs` で未認証着信 `InboundStream` を独立した有界チャンネル（上限 16）へ分離し、`_permit` を `try_send` 完了まで保持 | `cargo test --locked --workspace`（`streams` 単体＋21 IPC 結合試験） |
| **M9** | `peer/src/meetstore.rs` で `prefix_buckets`（`wide`）を `source_buckets` より先に検査し、`Buckets::get()` に満杯時オンデマンド `prune()` を追加 | `cargo test --locked --workspace`（`meetstore::tests::ipv6_prefix_spray_does_not_exhaust_source_buckets`） |
| **M10** | `src/network/p2p/p2pownerfile.cpp`（`lstat`＋再帰 `0700`＋`open(O_DIRECTORY\|O_NOFOLLOW)`）、`p2pidentitycodec.h/.cpp`・`p2pidentitystore.h/.cpp`（`allowPlain` 強制・`SecureBytes` 受け渡し・空パスフレーズ拒否・方式切替時の旧 Keychain 削除・`binaryData()` の共有バッファ直接 `sodium_memzero`・`O_NOFOLLOW\|O_NONBLOCK`＋`fstat` 読込/消去）、`src/dialogs/p2pidentitydialog.cpp`（`sodium_memzero`）、`peer/src/service.rs`（`O_NOFOLLOW\|O_NONBLOCK`＋`metadata` 検証＋有界読込＋ゼロ化、`peer/Cargo.toml` に `nix/fs` 追加） | `tst_p2p_identity`（`passphraseRejectsEmptyAndPlaintextDowngrade`）、`cargo test`（`service::tests::load_identity_rejects_symlink_loose_perms_and_oversized_files`） |
| **M11** | `src/game/p2p/p2pmatch.cpp` で未承認着手（`m_pending`）待ち中に相手から届く新規の引き分け・中断申し出を拒否し、`src/game/p2p/p2pmatchresync.cpp` で `m_pending` 時の古い提案自動再送を停止（行き違い合意プロトコルとのトレードオフは 6.2 参照） | `tst_p2p_match`（`pendingMoveDeclinesNewOpponentOffer`・`movesCrossingAnAgreementAreNotCommitted`）、`tst_p2p_ui` |
| **M12** | `src/kifu/formats/parsecommon.cpp` の `extractHeaderGameInfo` を正規表現から最初の `：`/`:` 分割の線形 O(N) 実装へ置換 | `tst_parsecommon`（`extractHeaderGameInfo_noColonLongLineIsLinear`） |
| **M13** | `src/tsume/gen/tsumeretrogradebeamserializer.cpp`・`tsumeretrogradeportfolio.cpp`・`src/tsume/solver/tsumecertificationpipeline.cpp` で復元配列上限・`std::isfinite`＋スコア範囲クランプ・カウンタ上限を追加 | `tst_tsumeshogi_retrograde`、`tst_tsumeshogi_verification` |
| **M14** | `src/kifu/formats/kiflexer.cpp`（BOD 手数クランプ）、`src/kifu/formats/csaformatter.cpp`（`qint64` 時間クランプ）、`Hayanagi/src/position.cpp`（`set_sfen` 手数上限 `1000000` 超過拒否・`to_sfen` `int64_t` 変換） | `tst_kifconverter`（`bodHugePlyClampsSafely`）、`tst_csaconverter`、Hayanagi `test_security_regressions` |
| **M15** | `src/automation/automationserver.cpp`（再帰 `0700`・原子的 `0600` `O_EXCL\|O_NOFOLLOW`＋`rename`・`O_NOFOLLOW` 削除・Linux `SO_PEERCRED`/BSD `getpeereid` UID 照合）、`src/app/main.cpp`・`mainwindow*`・`automationcommands*`（`--automation-restricted` フラグ追加）、`mcp/shogiboardq_mcp/app_client.py`（ソケット `S_ISSOCK`・UID 検証、制限モード時 `--automation-restricted` 自動付与） | `tst_automation_security`（`restrictedRegistrationExposesOnlySafeNamespaces`）、`mcp/tests/test_security.py`（`test_restricted_mode_blocks_gui_rpc_at_socket_level`） |
| **M16** | `mcp/shogiboardq_mcp/jobs.py`（`MAX_RETAINED_JOBS = 64` LRU 退避、4 KiB 固定チャンク＋4 KiB/行切詰での `stderr` EOF ドレイン、`start()` タイムアウト/キャンセル時 `stop()`）、`src/headless/automationmethodspecs.cpp`・`src/cli/clicommandspecs.cpp`（主要文字列引数への `maxLength` 追加）＋ `specs.json` 再生成 | `mcp/tests/test_security.py`（`test_job_manager_evicts_excess_jobs_and_drains_long_stderr`）、`tst_param_specs` |
| **M17** | `src/services/settingscommon.cpp`・`src/ui/screenshotservice.cpp`・`src/audio/piecesoundplayer.cpp`・`byoyomisoundplayer.cpp`（`ensurePrivateDirectory`・`restrictToOwner`・Symlink 拒否）、`src/style/imagefilewriter.cpp`（Symlink 拒否＋`QSaveFile` 経由）、`src/tsume/gen/tsumecollectionwriter.cpp`（Unix `O_NOFOLLOW\|O_APPEND\|O_CREAT\|O_CLOEXEC`＋`fstat(S_ISREG)`）、`src/automation/automationcommands_screenshot.cpp`（非 Symlink 既存フォルダ要求）、`src/headless/inputpath.cpp`・`outputpath.cpp`・`mcp/shogiboardq_mcp/paths.py`（Windows ADS・予約デバイス名拒否、ドット前末尾空白にも対応） | `tst_param_specs`、`tst_image_export`、`tst_byoyomi_sound`、`tst_settings_roundtrip`、`mcp/tests/test_security.py` |
| **L1** | `src/network/csaprotocolsession.cpp`（同意前 `START:`・`gameId` 不一致で `AbortTransport`＋`DisconnectedPhase` 即遷移）、`src/network/csagamecoordinator.cpp`（`onGameStarted` で `gameId` 照合）、`src/network/csagamesummary.cpp`（`!myTurn.has_value()` 拒否）＋ 4 言語 `.ts` 翻訳更新 | `tst_csaprotocol`（`startBeforeAgreeOrGameIdMismatchAbortsImmediately`）、`tst_csagamecoordinator`（`summaryDecidesAcceptanceAndConditionLines`）、`tst_translation_files` |
| **L2** | `src/network/csaprotocolsession.cpp`（`redactSensitiveCommand` の大小文字・タブ・複数トークン・異常形式対応）、`src/dialogs/csagamedialog.h/.cpp`・`src/ui/controllers/csagameuicontroller.cpp`（`clearPassword()` による揮発性消去と表示状態リセット）、`src/network/csagamecoordinator.cpp`（ログイン完了後単発対局・`cleanup()` でのパスワード揮発性消去） | `tst_csaprotocol`（`redactSensitiveCommandCoversVariants`）、`tst_automation_security`（`csaDialogClearsPasswordOnRejectAndRefresh`） |
| **L3** | `src/game/p2p/p2pmatch.h`・`p2pmatchresync.cpp`（`expectedSyncPly`/`expectedSyncHash` の `chunk.final` 照合、`finishResume()` での `PlayingPhase` 遷移後 `proposeResult()`） | `tst_p2p_match`（64/64 PASS） |
| **L4** | `src/network/p2p/peeripc.h/.cpp`・`peerprocess.h/.cpp`（オフセット `takeMessage` O(N) 化、`kMaxMessagesPerTurn = 64` 分割、既応答 `requestId` 重複応答を `ProtocolViolation` で拒否） | `tst_p2p_protocol`、`tst_p2p_coordinator`、`tst_p2p_endtoend` |
| **L5** | `src/network/p2p/peerconfinement_win.cpp` に `m_capabilityCount >= m_capabilitySids.size()` 境界検査を追加 | コード検証（Windows 実機ビルドは CI 対象） |
| **L6** | `CMakeLists.txt`・`src/network/p2p/peerprocess.cpp` で `SHOGIBOARDQ_PEER_EXECUTABLE` を専用オプション `ENABLE_P2P_PEER_OVERRIDE`（既定 OFF、Release/install 禁止）配下へ限定 | CMake 構成・ビルド、`tst_p2p_coordinator`・`tst_p2p_endtoend` |
| **L7** | `src/tsume/play/tsumesqlitedb.cpp` で `PRAGMA journal_mode=WAL` 実行後に `-wal`/`-shm` へ `restrictToOwner()` を適用 | `tst_tsume_play` |
| **L8** | `src/tsume/play/tsumeanalysisservice.cpp`（非通常ファイル時フォールバック削除）、`src/tsume/play/tsumeevaluationcache.cpp`（ループ前 PV 上限検査） | `tst_tsume_play`、`tst_tsume_solution_search` |
| **L9** | `src/tsume/solver/tsumeparallelproofsearch.cpp`（acquire/release で `m_abortedPermanently` 再確認）、`src/tsume/solver/tsumeprooftable.h`（`m_slots.empty()` ガード）、`src/tsume/solver/tsumeproofnumbersearch.h/.cpp`（並列 df-pn 探索で `SharedLemmaHub` の共有証明によりローカル表に欠落した子局面証明を `ensureMatingMove()` / `settleDefense()` で補完し、Zobrist ランダムソルト導入時に顕在化した既存の手順抽出失敗を解消） | `tst_tsume_solution_search`（`parallelProofSearchMatchesSingleThread` 40回連続合格含む）・`tst_structural_kpi` |
| **L10** | `src/app/applicationlogging.h/.cpp`（既定ログ先をプライベートキャッシュフォルダへ変更、Unix `O_NOFOLLOW\|O_CREAT\|O_APPEND\|O_CLOEXEC, 0600`＋`fstat(S_ISREG)`、16 MiB 上限）、`src/ui/controllers/kifufilecontroller.cpp`（Symlink 保存先拒否、Unix `O_CREAT\|O_EXCL\|O_NOFOLLOW\|O_CLOEXEC, 0600` による連番原子予約） | `tst_applicationlogging`、`tst_app_kifu_load`、`tst_kifusavedialogs` |
| **L11** | `src/widgets/commenteditorpanel.cpp` で `ftp://` リンク化を廃止し、`QDesktopServices::openUrl` 直前で `http`/`https` スキームを再検証 | `tst_kifu_comment_sync`、ビルド確認 |
| **L12** | `mcp/shogiboardq_mcp/cli_backend.py`・`jobs.py`（`proc.wait()` 前に `kill_process_group()` 実行、Windows `find_cli` から空/相対 `PATH` 除外）、`paths.py`・`server.py`（`SHOGIBOARDQ_OUTPUT_DIR` 検証と終了時一時出力フォルダ掃除） | `mcp/tests/` 全 243 テスト |
| **L13** | `.github/workflows/ci.yml`（`${{ github.base_ref }}` を `env:` 経由化、`sanitize`/`sanitize-pr` へ `libsodium-dev` と P2P テスト追加）、`.github/workflows/release.yml`（Windows 署名対象へ `libsodium.dll` 追加）、`scripts/build-macos.sh`（`NOTARY_KEYCHAIN_PROFILE` 優先サポート）、`src/kifu/kifuloadparser.cpp`（`parseText` に `kMaxKifuBytes` 上限）、`Hayanagi/src/search.cpp`（TT のロックレス XOR 検証）、`Hayanagi/src/usi_engine.cpp`（`bench`/`perft` 深さクランプ）、`src/core/usiscore.cpp`（`INT_MIN` ガード） | Hayanagi 7/7、全 CTest・YAML/スクリプト検査 |
| **I1** | `peer/src/node/invites.rs`・`presences.rs`・`internal.rs`、`protocol/rust/src/meet.rs` で `Drop` 時の `black_box`＋`compiler_fence` ゼロ化（`unsafe_code = "forbid"` 準拠）および `constant_time_eq` 強化 | `cargo clippy --locked --workspace --all-targets -- -D warnings`、`cargo test --locked --workspace` |
| **I2** | `src/engine/engineprocessmanager.cpp`（`\0` 拒否）、`src/engine/usiprotocolmachine.h/.cpp`（`setoption` オプション名・値の制御文字および `" value "` 拒否） | `tst_usiprotocolhandler`（`rejectsUnsafeSetOptionNameAndValue`） |
| **I3** | `src/widgets/josekiwindow.cpp`（`plainToolTip(m_currentSfen)` 適用）、`src/ui/screenshotservice.cpp`（ファイル名の ASCII 制御文字・Unicode BiDi 制御文字除去） | `tst_josekiwindow`、`tst_image_export` |
| **I4** | `Cargo.lock` の `curve25519-dalek 4.1.3`（AVX-512 非使用のため既定ビルド非影響）および Linux 配布 Qt 6.7 系 EOL を運用課題として記録 | 依存関係確認（6.2 参照） |

### 6.2 設計上の判断・残存事項

1. **M11（P2P 非同期申し出と Move-Peek のトレードオフ）**:
   - `Match::playMove()` で自身の引き分け・中断申し出を一方的に消去し `handleResultPropose` に `!m_pending` を課すと、相手が着手到達前に承諾を確定署名済みである正当な行き違い時に双方デッドロック（結果不整合）となる（`tst_p2p_match::movesCrossingAnAgreementAreNotCommitted` および `tst_p2p_ui::offererIsToldThatTheOfferIsWaiting` が保証する既存プロトコル仕様）。
   - そのため今回は既存の行き違い合意契約を保ったまま、(a) `m_pending` 中に相手から届く**新規**の引き分け・中断申し出を即拒否、(b) 再接続時の未承認着手と古い提案の同時再送を抑止、の 2 点を適用した。完全な撤回セマンティクスが必要な場合はプロトコル v2 での 2 フェーズ撤回合意の検討が必要。
2. **A3 / M5（制限モード遮断と非制限モード結合テストの両立）**:
   - `click_board_square` 等の汎用 GUI 操作・参照ツールは MCP `UNRESTRICTED_TOOLS` と C++ `--automation-restricted` の二段で制限モードから完全遮断した。
   - 一方、非制限モード（`SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI=1`）で動作する既存の統合テスト（`mcp/tests/test_csa_game.py`・`test_kifu_management.py`）が意図的に操作・検査する `board.click`（CSA 対局テスト）・`CsaLogPanel`・`CsaGameDialog::lineEditAutoSaveDir`・`StartGameDialog::lineEditKifuSaveDir` は非制限モードでのみ引き続き利用可能とし、制限モードではソケット層でメソッド自体を未登録とした。
3. **A6（Linux seccomp 許可リスト移行）・M1/L5/L13（クロスプラットフォーム・運用事項）**:
   - Linux サンドボックス（A6）は既知の抜け道をすべて拒否リストへ追加済み。中長期的な seccomp allowlist 化は今後の改善候補とする。
   - `release.yml` の `SHA256SUMS.txt` はプロジェクト方針コメントに従い CI アーティファクト `release-verification` に留め、製品 ZIP 以外の GitHub Release 資産は増やしていない。`packaging/arch/PKGBUILD` の署名付きタグ（`?signed` + `validpgpkeys`）はメンテナの GPG 鍵設定と併せて導入を検討する。
   - Windows/macOS 専用コード（`peerconfinement_win.cpp`・`build-macos.sh`）および Linux コンテナの Dockerfile ビルドはローカル Linux 環境では静的確認のみ実施しており、実機・コンテナ再ビルドは次回 CI/リリース実行時に検証する。
4. **I4（依存ライブラリの中長期更新）**:
   - `curve25519-dalek 4.1.3`（`RUSTSEC-2026-0620` は AVX-512 機能有効時のみ影響、既定ビルドは非影響）と Linux 配布用 Qt 6.7 系（非 LTS）は、次期依存更新サイクルで計画的に引き上げを検討する。

### 6.3 ビルド・テスト検証結果

- **C++17 / Qt6 ビルド**（`cmake --build build --parallel`, `-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion -Wuseless-cast` 等）: 全ターゲット警告ゼロ・エラーゼロ。
- **翻訳ファイル**（`resources/translations/ShogiBoardQ_{ja_JP,en,zh_CN,zh_TW}.ts`）: 新規 `tr()` 2 件を 4 言語すべてに翻訳済み（2,500 件すべて finished、unfinished 0、`tst_translation_files` 合格）。
- **Rust ワークスペース**:
  - `cargo clippy --locked --workspace --all-targets -- -D warnings`: 警告ゼロ。
  - `cargo test --locked --workspace`: 全 156 テスト合格（`sbq-peer-sandbox` 3・`sbq-protocol` 24+5・`shogiboardq-peer` 単体 101・IPC 結合 21・`selftest` 2）。
- **Hayanagi サブモジュール**: スタンドアロンテスト全 7/7 合格（`hayanagi_tests` の 1,000 万超チェック＋新規セキュリティ回帰テスト含む）。
- **Python MCP テストスイート**（`mcp/tests/`）: 243 passed, 26 skipped, 0 failed（`test_security.py` 全 32 件合格。26 skipped は外部 CSA サーバー環境変数未設定時の条件付きテスト）。
- **CTest 全件**（`ctest --test-dir build --output-on-failure`）: 全 165 スイート合格（全件実行で機能・セキュリティ系 164/165＋`tst_mcp_python` 合格、ファイル行数整理後の再検証で `tst_structural_kpi`・`tst_layer_dependencies`・詰将棋系 15/15 すべて合格。`tst_tsume_solution_search::parallelProofSearchMatchesSingleThread` は 40 回連続合格）。
- **静的・構造整合チェック**: `scripts/check-include-counts.sh` 合格、`scripts/update-test-summary.sh --build-dir build --check` 合格、`tst_layer_dependencies`・`tst_structural_kpi` 合格。
