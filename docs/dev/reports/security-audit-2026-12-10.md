# セキュリティ監査レポート（2026-12-10）

- **対象コミット**: `e63b0d7b` (`main`) / サブモジュール `Hayanagi` (`58d51ba`, v1.5.6)
- **監査対象**: リポジトリ全体
  - C++17 / Qt6 本体・棋譜/定跡パーサー（`.db` / `.ybb` / `.sbk` / `.bin` / オンザフライ / 定跡ツリー）・詰将棋ソルバ/対局/生成/SQLite・音声処理・CLI・Headless・Automation API（`src/`）
  - Rust P2P 通信プロセス・プロトコル・OS サンドボックス（`peer/`・`protocol/`）
  - Python MCP サーバー（`mcp/`）
  - 同梱エンジンサブモジュール（`Hayanagi/`）
  - ビルド・CI/CD・パッケージング・配布スクリプト・コンテナ基盤・依存関係（`CMakeLists.txt`・`.cargo/config.toml`・`.github/`・`scripts/`・`packaging/`・`Cargo.lock`・`mcp/pyproject.toml`）
- **脅威モデル**: `SECURITY.md` および `docs/dev/p2p-game-spec.md` に準拠
  - 非信頼入力: 棋譜・定跡（テキスト / バイナリ / オンザフライ）・局面集・詰将棋集・貼付文字列・外部チェックポイント JSON・カスタム音声ファイル
  - 悪意ある CSA サーバー・平文 CSA 通信の中間者
  - プロンプトインジェクション等で操られた AI エージェント（MCP 制限モード）＋ C++ 側多層防御（`AutomationMeta::Access::Forbidden`・`--automation-restricted` 等）
  - 悪意ある P2P 相手・細工された招待文字列・協力ノード・侵害された `shogiboardq-peer`
  - 同一マシン上の別ユーザー・ビルド / 配布サプライチェーン

> **修正・検証の進み具合**: 2026-12-10 に本監査の全 55 件（High 11件・Medium 24件・Low 15件・Info 5件）について、`Hayanagi` サブモジュール（M4・M5・L8）および Linux AppImage コンテナ基盤更新（H11・L15）を含めコード修正・回帰テスト追加・翻訳更新・ビルド/テスト検証を実施した（設計上の判断やクロスプラットフォーム／運用確認範囲を含む詳細は「6. 修正・検証の記録」を参照）。

---

## エグゼクティブサマリー

前回監査（`docs/dev/reports/security-audit-2026-12-06.md`）までに構築された TLS 強制検証、SQL パラメータバインド、決定的 CBOR・署名検証、コンパイラ/リンカ堅牢化、P2P/Automation 分離などのセキュリティ基盤は概ね維持されており、**即時 RCE・TLS 検証無効化・SQL インジェクションに該当する Critical 脆弱性は確認されなかった**。

一方で、前回監査以降の大規模な機能追加・刷新（861 ファイル変更: バイナリ定跡 `.ybb` / `.sbk` / `.bin`・オンザフライ参照・定跡ツリー、内蔵 Hayanagi v1.5.6 統合、詰将棋「この駒の働きを調べる」、秒読み音声イコライザー、エンジン登録/設定/対局ダイアログ刷新、責務分離リファクタリング）および既存防御の隙間において、**High 11件・Medium 24件・Low 15件・Info 5件（計 55 件）** を特定し、一括で修正・検証した。

| 重要度 | 件数 | 主なリスク領域 |
|---|---:|---|
| **Critical** | 0 | 該当なし |
| **High** | 11 | Qt `readLine` off-by-one による長大行破棄無効化、新規定跡コーデック（`.ybb`/`.db`/`.bin`/`.sbk`）および棋譜/局面集の DoS・OOM、`JosekiTreeWindow` HTML インジェクション、Linux P2P サンドボックスの `inotify`/`readlink`/`statx` 抜け穴、`PeerProcess` stdout 無制限バッファ OOM、MCP 制限モードの `app.state` 情報漏洩・`fmt.untrusted` 迂回、Linux AppImage 同梱 EOL/既知脆弱ライブラリ |
| **Medium** | 24 | `QSaveFile` シンボリックリンク追従上書き（実機確認済）、末尾 `/`・`/.` による Symlink 拒否バイパス、Hayanagi `~HistoryNode()` データ競合・定跡読込、エンジン登録/設定刷新での `Forbidden`/RichText 漏れ、CSA `Max_Moves` UB・未送信手受理・パスワード残留、`snow 0.9.6` (`RUSTSEC-2026-0626`)、P2P サンドボックス/リレー/AutoNAT v2/証跡区分不整合/Keychain 競合、MCP ソケットフォールバック・C++ 多層防御/UAF・リソース枯渇、詰将棋/音声、ビルド/CI/配布スクリプト |
| **Low** | 15 | 行き所のない駒未検証、`iconv` 境界、`INT_MIN` UB、NUL 多層防御、CSA 応答上限/タイムアウト、一部ダイアログの `Forbidden`/`Sensitive`、キャッシュ権限窓、Hayanagi/SQLite/チェックポイント防御強化、P2P ブロックリスト/上限/競合/Seatbelt、MCP 情報衛生/保存先すり替え、`mcp` SDK 下限、`/tmp` 固定パス・コンテナ基盤 |
| **Info** | 5 | USEN 検出コピー、`VersionDialog` リンク検証、`systemspec`/`privatefileio`/`thinkinginfoformatter` 境界、一時秘密ゼロ化補遺、リポジトリ衛生 |

> **実測確認**: 誤検知を避けるため、Qt 6 の `QIODevice::readLine(maxSize)` 挙動（`readLine(11)` → 10 バイト返却・改行未到達）および `QSaveFile` のシンボリックリンク挙動（リンク先ファイルを実際に上書きすること）を実機コンパイルで検証し、CVE / RUSTSEC 番号も一次情報で照合した。

---

## 1. 指摘一覧

### High（11件）

| ID | 領域 | 概要 | 対応状況 |
|---|---|---|---|
| **H1** | エンジン / 定跡 | Qt `QIODevice::readLine(maxSize)` の off-by-one により長大行破棄が恒偽化（USI 行分割インジェクション・A10 行長上限無効化） | 修正済 |
| **H2** | 定跡 (`.ybb`) | `.ybb` フル読込の共有 `movesOffset` ＋重複指し手による `kMaxBookMoves` 迂回（CPU / I/O 爆弾 DoS） | 修正済 |
| **H3** | 定跡 (`.db`) | `.db` オンザフライの 4 重 DoS（コメント長無制限 OOM・同一キー連続 O(N²)・無制限ギャップ走査・`sfen` 行 `moves` 展開）＋ A10 コメント長上限未実装 | 修正済 |
| **H4** | 定跡 (`.bin`) | Apery `.bin` オンザフライ参照における同一 Zobrist キー重複／不正レコードの無制限線形走査 DoS（UI フリーズ） | 修正済 |
| **H5** | 定跡 (`.sbk`) | ShogiGUI `.sbk` 読込の `mergeIntoPrimary` O(N×M) CPU DoS および `positionUtf8` 長無制限によるメモリ増幅 | 修正済 |
| **H6** | 棋譜 / 局面集 | `ParseContext::kMaxMoves` 適用前の単一行トークン化・一括デコードによる数 GiB 級 OOM 増幅 DoS | 修正済 |
| **H7** | Qt GUI（新機能） | `JosekiTreeWindow` の `ElideLabel::setText()` 誤用による RichText / HTML インジェクション＋V21 表示長上限バイパス | 修正済 |
| **H8** | P2P / サンドボックス | Linux サンドボックスの Landlock 非対象 syscall（`inotify_*`・`readlink*`・`statx`・`newfstatat`・`access` 等）未遮断によるファイル監視・親 FD 経路漏洩 | 修正済（注記は 6.2） |
| **H9** | P2P / IPC | `PeerProcess::onReadyReadStdout()` の無制限バッファ蓄積によるメイン GUI プロセス OOM DoS | 修正済 |
| **H10** | MCP / Automation | 制限モード `app.state` による全ダイアログ一覧・任意 `kifu_file` フルパス露出（A4 迂回）＋ `get_kifu`/`parse_error`/`warnings` の `fmt.untrusted` 迂回 | 修正済 |
| **H11** | 供給網 / AppImage | Linux コンテナビルドが 2024-07-15 スナップショット由来の EOL / 既知脆弱ライブラリ（Qt 6.7.2, mpg123, libsndfile, libpng, glib2 等）を AppImage に同梱 | 修正済（CI Qt 6.12.1 化・コンテナ 13 パッケージ刷新・Grype ゲート導入。残存事項は 6.2） |

### Medium（24件）

| ID | 領域 | 概要 | 対応状況 |
|---|---|---|---|
| **M1** | ファイル保存 | `QSaveFile` シンボリックリンク追従上書きの適用漏れ（定跡/棋譜/証跡/詰将棋/`writeOwnerOnlyAtomic`）＋ `Appender`/`P2pJournal` の `O_NONBLOCK` 欠如 | 修正済 |
| **M2** | パス / 権限 | 末尾 `/`・`/.` による Symlink 拒否バイパス（`PathPolicy`/`PrivateFileIO`）＋ `AppPaths` の Symlink 追従 `chmod`・`ScreenshotService` 任意ディレクトリ `0700` 化 | 修正済 |
| **M3** | 定跡 (`.ybb`/`.db`) | `.ybb` オンザフライの 1 局面指し手数上限欠如（LRU キャッシュ ~1.4 GiB OOM）＋ `verifySortedDbOnTheFly` 符号付き 64bit オーバーフロー UB | 修正済 |
| **M4** | Hayanagi (v1.5.6) | `Position::HistoryNode::~HistoryNode()` の `use_count() == 1` に Acquire メモリバリア欠如（ARM64 等での C++17 データ競合 / UB） | 修正済（Hayanagi） |
| **M5** | Hayanagi 定跡 | `Hayanagi/src/book.cpp` の無制限サイズ読込・FIFO ブロック、`BookDir`/`BookFile` 結合、Windows CWD フォールバック | 修正済（Hayanagi） |
| **M6** | エンジン管理 | `EngineProcessManager` の無制限 `readAllStandardError()`/`readAllStandardOutput()`（OOM DoS）および `onReadyReadStderr` の `QPointer` 欠如（UAF） | 修正済 |
| **M7** | 内蔵エンジン | `BuiltinEngines::hayanagiExecutablePathIn` の Symlink・権限・包含未検証、および Linux での `<exeDir>/hayanagi` 探索 | 修正済 |
| **M8** | Qt GUI（刷新） | `EngineRegistrationDialog` の `Forbidden` 保護漏れ・HTML インジェクション、および `ChangeEngineSettingsDialog` 変更バー/`m_previous` 経由の `Forbidden` 迂回 | 修正済 |
| **M9** | CSA 対局 | CSA サーバー由来 `Max_Moves:2147483647` による符号付き 32bit 整数オーバーフロー UB | 修正済 |
| **M10** | CSA 状態機械 | 未送信手番・改ざん指し手の無検証 `MoveConfirmed` 受理 | 修正済 |
| **M11** | 秘密情報衛生 | CSA パスワード残留複数経路、`P2pIdentityDialog` キャンセル時未ゼロ化、`P2pIdentityStore::remove()` 非同期 Keychain 競合（CoW ゼロ化漏れ・孤立鍵残留） | 修正済 |
| **M12** | P2P 暗号依存 | `Cargo.lock` の `snow 0.9.6` に既知 Noise ハンドシェイク脆弱性（`RUSTSEC-2026-0626`、修正版 `>= 0.9.7`） | 修正済（`0.9.7` へ更新） |
| **M13** | P2P / サンドボックス | Linux seccomp 追加ギャップ（W^X `memfd_create`/`PROT_EXEC`・`io_uring_enter`/`register`・`ioctl(TIOCSTI)`・他プロセス干渉・`socket` type 未検査） | 修正済 |
| **M14** | P2P 接続・匿名性 | `OutboundAddrGuard` の失敗バックオフ全体適用による中継フォールバック阻害（DoS）＋ `relay_only` `Circuit` の `relay_ip` 未照合 | 修正済 |
| **M15** | P2P 協力ノード | `--service` 協力ノードの AutoNAT v2 サーバ任意公開先プローブ悪用（踏み台／枠枯渇 DoS）およびリレー IPv6 `/48` 100% 占有 DoS | 修正済 |
| **M16** | P2P 証跡検証 | `EvidenceVerifier::verify()` が未知ネットワーク・結果署名改ざん時でも有効区分を返し、GUI 検証画面・CLI で誤認を招く不整合 | 修正済 |
| **M17** | MCP / 隔離 | `AppClient._candidate_sockets()` が明示的 `SHOGIBOARDQ_AUTOMATION_SOCKET` を無視して稼働中デスクトップ GUI へフォールバック接続 | 修正済 |
| **M18** | Automation / CLI | `kifu.load` / `convert-kifu` の C++ 拡張子ホワイトリスト欠落、`PathPolicy` Windows UNC 未拒否、`AutomationInput::sendClick`/`sendDrag` UAF | 修正済 |
| **M19** | MCP リソース制御 | 内蔵 Hayanagi 常時利用化に伴う制限モード長時間ジョブ・メモリ枯渇 DoS、`jobs.py` 並行 `stop()` 競合、`environment.py` タイムアウト時プロセスリーク | 修正済 |
| **M20** | 詰将棋（新機能含） | `TsumePieceRole` 計算量/キュー上限欠如、`TsumeReplyBatchEvaluator` UAF/再入競合、`computeEngineKey` UI 同期読込/FIFO ハング、`QtConcurrent::run` 未捕捉例外 | 修正済 |
| **M21** | 音声処理 | `PieceSoundProcessor::decodeWav` 32-bit 符号付きオーバーフロー・`encodeWav` オーバーフロー/NaN、`ByoyomiSoundPlayer` 非通常ファイル許容と拒否時直接フォールバック | 修正済 |
| **M22** | ビルド堅牢化 | `ENABLE_P2P_DOCS_AUTOMATION`/`PEER_OVERRIDE` の `RelWithDebInfo`/マルチ構成抜け穴、`shogiboardq-peer`/静的 `QtKeychain`/ARM64/MSVC 堅牢化ギャップ、`ENABLE_SANITIZERS` 宣言順 | 修正済（注記は 6.2） |
| **M23** | CI / リリース | リリース署名・公証サイレントスキップと `SHA256SUMS` 未公開、ジョブ間独立チェックアウト TOCTOU・`inputs.tag` 未検証、`ci.yml` 未固定 `gcovr`/権限、macOS 鍵残留 | 修正済（注記は 6.2） |
| **M24** | 配布スクリプト | `rust_licenses.py` パストラバーサル、`PKGBUILD`/`build-deb.sh` 検証欠落、`libsodium < 1.0.21` 素通り、AppImage `AppRun` 環境変数リーク、`QMAKE_WRAPPER` 展開、macOS dylib 検査不備 | 修正済（注記は 6.2） |

### Low（15件）・Info（5件）

| ID | 重要度 | 領域 | 概要 | 対応状況 |
|---|---|---|---|---|
| **L1** | Low | 定跡 (`.ybb`) | `PackedSfen::unpack()` の行き所のない駒（`PieceRules::isDeadSquare()`）未検証 | 修正済 |
| **L2** | Low | 文字コード | `ShiftJisCodec` のバッファ長乗算オーバーフロー検査欠如と `iconv()` 非可逆置換の成功扱い | 修正済 |
| **L3** | Low | 定跡評価値 | `JosekiBookSession` / `JosekiTreeNodeItem` の `INT_MIN` 符号反転 UB | 修正済 |
| **L4** | Low | ファイル I/O | `JosekiBookFile`・`BoundedFile` 低層 I/O でのパス NUL バイト直接拒否の欠如 | 修正済 |
| **L5** | Low | CSA 通信 | サマリーフィールド長上限・連続 `REJECT` 上限・`LOGIN` タイムアウト・`onTransportError` 後ソケット破棄の欠如 | 修正済 |
| **L6** | Low | Automation / GUI | `JosekiImportDialog` `Forbidden` 未設定、`P2pInvitePanel` `Sensitive` 未設定、`QPlainTextEdit` `Sensitive` 未検査 | 修正済 |
| **L7** | Low | ファイル権限 | `ScreenshotService`・音声キャッシュの事後 `chmod` 時間窓とキャッシュ衛生 | 修正済 |
| **L8** | Low | Hayanagi 内部 | `grow_table` OOM 時ダングリング `table_`、`Move::is_valid()` `from` 範囲、SEE / `set_sfen` 防御強化 | 修正済（Hayanagi） |
| **L9** | Low | 詰将棋 DB / JSON | `PRAGMA trusted_schema = OFF` 未設定、`pv` 長さ検証前 JSON パース、チェックポイント長さ検証前コピー | 修正済 |
| **L10** | Low | P2P 状態・保存 | 申込側 `isBlocked` 未適用、`P2pKnownPeers` 上限超過消失、`InflightGuard` 遅延通知競合、`applyDecline` 仕様確認 | 修正済（`applyDecline` 仕様記録は 6.2） |
| **L11** | Low | macOS サンドボックス | Seatbelt `"localhost:*"` 限界の文書化と `(deny dynamic-code-generation)` 明示追加 | 修正済 |
| **L12** | Low | MCP 衛生・IPC | エンジン絶対パス露出、`paths.py` Symlink 深さオラクル/許可ディレクトリ露出、`app_client.py` `SO_PEERCRED`・`O_NOFOLLOW` | 修正済 |
| **L13** | Low | Automation 棋譜保存 | 制限モード `kifu.save` の `markSaved()` による GUI `filePath`/`dirty` すり替え | 修正済（制限モード分離は 6.2） |
| **L14** | Low | 依存・CI | `mcp>=2,<3` 下限引上げ（`>=2.2.0`）、`.github/dependabot.yml` への `cargo`/`pip`/`docker` 登録 | 修正済 |
| **L15** | Low | スクリプト / コンテナ | `/tmp/test-summary.diff` 固定パス、`scripts/docs/*` の `/tmp`・無認証 `Xvfb`・`--privileged`、`Dockerfile` ダイジェスト未固定・`TrustAll` 永続化 | 修正済 |
| **I1** | Info | 棋譜 / 定跡 | USEN 検出時の 64 MiB 全文コピー削減、`josekilines.cpp` の展開オプション正規化 | 修正済 |
| **I2** | Info | Qt GUI | `VersionDialog` の外部リンク開く処理を `http`/`https` 限定・正規化パス内へ統一 | 修正済 |
| **I3** | Info | 共通 / エンジン | `systemspec.cpp` 整数/バッファ境界強化、`privatefileio.cpp` Windows 読込上限整合、`thinkinginfoformatter.cpp` バッファ件数上限 | 修正済 |
| **I4** | Info | 暗号衛生 | Rust / C++ 一時秘密ゼロ化補遺（`code.rs`/`invite.rs`/`conns.rs`/`identity.rs`/`p2pidentitystore.cpp`/`p2pfriend.cpp`） | 修正済 |
| **I5** | Info | リポジトリ衛生 | `.gitignore` への `/ShogiBoardQ-windows.zip`, `/deploy/`, `*.p12`, `*.pfx`, `.env`, `.env.*` 追記およびレポート相対パス統一 | 修正済 |

---

## 2. High 詳細

### [H1] Qt `QIODevice::readLine(maxSize)` の off-by-one により長大行破棄が無効化
- **箇所**: `src/engine/engineprocessmanager.cpp` (`EngineProcessManager::onReadyReadStdout`)、`src/kifu/joseki/yaneuraoubookcodec.cpp` (`YaneuraouBookCodec::load`)
- **原因と影響**: Qt 6 の `QByteArray QIODevice::readLine(qint64 maxSize)` は内部で NUL 終端用に 1 バイト予約するため最大 `maxSize - 1` バイトしか返さない。そのため `readLine(limit + 1)` の結果に対する `raw.size() > limit` 判定は恒偽となり、`EngineProcessManager` では 1 MiB 超過行が境界で分割されて後半が独立した USI コマンド行として流れる行分割インジェクション、`YaneuraouBookCodec` では A10 行長上限の無効化が発生していた。

### [H2] `.ybb` フル読込の共有 `movesOffset` ＋重複指し手による `kMaxBookMoves` 迂回（CPU / I/O 爆弾 DoS）
- **箇所**: `src/kifu/joseki/yaneuraoubinbookcodec.cpp` (`loadYbbRecord` / `load`)
- **原因と影響**: レコード間で同一 `movesOffset` の共有を許容しつつ `seenMoveCodes` 重複スキップが `++totalMoves > kMaxBookMoves` より前に置かれていたため、単一 256 KiB の重複指し手ブロックを 400 万件の昇順インデックスから共有させることで `kMaxBookMoves`（1,600 万）を迂回し最大約 2,621 億回の復号・1 TiB 超の読込 DoS を誘発できた。

### [H3] `.db` オンザフライ参照の 4 重 DoS およびフル読込での A10 コメント長上限未実装
- **箇所**: `src/kifu/joseki/yaneuraoubookcodec.cpp`、`src/kifu/joseki/josekibook.cpp`、`src/models/josekitablemodel.cpp`
- **原因と影響**: ① 前回監査 A10 記載のコメント 4 KiB 上限が未実装で 1 手へ数 GiB 級の `#` コメントを連結可能、② オンザフライ `lookup()` が同一キー連続ブロックを EOF まで読み込み毎ブロック `QSet` 再構築する O(N²)、③ `findFirstSfenLineIn()` に走査距離上限と `CancelFlag` が欠如、④ `sfen ` 行が `UsiPosition::parse()` 経由で `moves` 列（~20 万手）を展開する 4 重の DoS 要因があった。

### [H4] Apery `.bin` オンザフライ参照における同一 Zobrist キー重複レコードの無制限線形走査 DoS
- **箇所**: `src/kifu/joseki/aperybookcodec.cpp` (`lookupByKey`)
- **原因と影響**: `lookupByKey()` が有効な重複除外後手数（`moves.size() < kMaxMovesPerKey`）のみを終了条件にしており、重複手や不正手が数億件連続する `.bin` で `m_mutex` を握ったまま UI スレッドで全件走査しフリーズした。

### [H5] ShogiGUI `.sbk` 読込の `mergeIntoPrimary` O(N×M) CPU DoS および `positionUtf8` 長無制限
- **箇所**: `src/kifu/joseki/josekibook.cpp` (`Builder::mergeIntoPrimary`)、`src/kifu/joseki/shogiguibookcodec.cpp` (`parseState` / `parseRootStates`)
- **原因と影響**: ① 同一局面への再マージごとに既存全指し手から `QSet<quint32>` を再構築する O(N×M) CPU DoS、② `positionUtf8`（field 7）長無制限による 2.5〜3 GiB 級メモリ増幅、③ 未知フィールド連続時のキャンセル不能があった。

### [H6] 棋譜・局面集パーサにおける `ParseContext::kMaxMoves` 適用前の単一行トークン化・一括デコード OOM DoS
- **箇所**: `src/kifu/positioncollectionfile.cpp`、`src/core/usiposition.h/.cpp`、`src/kifu/formats/usitosfenconverter.cpp`、`kiflexer.h/.cpp`、`ki2lexer.h/.cpp`、`usencodec.h/.cpp`、`usentosfenconverter.cpp`、`csatosfenconverter.cpp`
- **原因と影響**: 局面集や USI / KIF / KI2 / USEN / CSA の 1 行に数千万トークン（または 64 MiB カンマ列）を含めることで、`kMaxMoves` 判定より先に `split()` や一括配列確保が走り数 GiB 級の OOM を誘発できた。

### [H7] `JosekiTreeWindow` の `ElideLabel::setText()` 誤用による RichText / HTML インジェクション＋V21 バイパス
- **箇所**: `src/widgets/panels/josekitreewindow.cpp`、`src/ui/controllers/josekitreewindowcontroller.cpp`、`src/widgets/elidelabel.h/.cpp`
- **原因と影響**: `ElideLabel` が `Qt::PlainText` 未設定のまま、`JosekiTreeWindow::setSelectionDetail()` が正規の `setFullText()` でなく基底 `QLabel::setText()` を呼んでいたため、定跡コメントに含まれる HTML タグが RichText として描画され、かつ 2,000 文字表示上限（V21）も迂回されていた。

### [H8] Linux P2P サンドボックスにおける Landlock 非対象 syscall 経由のファイル監視・親 FD 経路漏洩
- **箇所**: `peer/sandbox/src/linux.rs`
- **原因と影響**: Linux Landlock は `inotify_*`・`fanotify_*`・`stat`/`lstat`/`newfstatat`/`statx`・`access`/`faccessat*`・`readlink`/`readlinkat`・`chdir`・`statfs` を制限しないため、侵害された `shogiboardq-peer` から `$HOME` の監視、`/proc/<ppid>/fd/*` による親プロセスの開いているファイル経路列挙、任意ファイルの存在/サイズ列挙が可能だった。

### [H9] `PeerProcess::onReadyReadStdout()` の無制限バッファ蓄積によるメイン GUI プロセス OOM DoS
- **箇所**: `src/network/p2p/peer/peerprocess.cpp`
- **原因と影響**: 1 ターン 64 件制限の消費側に対して `onReadyReadStdout()` が `readAllStandardOutput()` で無制限に `m_buffer` へ追記し、`onReadyReadStderr()` も満杯後に `readAllStandardError()` を呼んでいたため、侵害された `shogiboardq-peer` からのバースト出力でメイン GUI プロセスを OOM クラッシュさせられた。

### [H10] MCP 制限モードの `app.state` 情報漏洩（A4 迂回）と `fmt.untrusted` プロンプトインジェクション防御の迂回
- **箇所**: `src/automation/automationcommands.h/.cpp`、`automationcommands_app.cpp`、`src/kifu/formats/kiftextparser.cpp`、`mcp/shogiboardq_mcp/handlers_app.py`、`handlers_cli.py`、`formatting.py`、`server.py`
- **原因と影響**: ① 制限モードの `app.state` が A4 で非制限専用化したはずの全可視ダイアログ一覧（タイトル・クラス・セレクタ）と現在開いている棋譜のフルパス `kifu_file` を返却していた。② `get_kifu(format="moves")` の `m['text']`/`m['time']` や、パーサが生行を無制限に埋め込むエラーメッセージ・`warnings` が `<untrusted-data>` タグ外へ出力されていた。

### [H11] Linux コンテナビルドによる 2024-07-15 由来 EOL / 既知脆弱ライブラリの AppImage 同梱
- **箇所**: `scripts/linux-container/Dockerfile`、`scripts/linux-container/packages.sha256`、`scripts/build-linux-container.sh`、`.github/workflows/release.yml`、`.github/workflows/ci.yml`
- **原因と影響**: Linux ビルドコンテナが 2024-07-15 時点の Arch Archive パッケージをそのまま同梱しており、EOL 済みの `Qt 6.7.2`（`release.yml` も `Qt 6.7.3`）、`mpg123 1.32.6`（`CVE-2024-10573`）、`libpng 1.6.43`（`CVE-2025-28164` / `CVE-2026-22801` 等）、`glib2 2.80.4`、`sqlite 3.46.0`、`krb5 1.21.3`、`qtkeychain-qt6 0.14.3`、`libsndfile 1.2.2`、`duktape 2.7.0` 等が AppImage に同梱され、SBOM の脆弱性ゲートも未導入だった。

---

## 3. Medium 詳細（24件）

- **M1（`QSaveFile` Symlink 追従上書き＋FIFO ハング）**: `ChunkedSaveFileWriter::open`・`KifuSaveFile::writeBytes`・`P2pEvidenceService::exportFile`・`TsumeCollectionWriter::save`/`Appender::open`・`P2pJournal::open`・`PrivateFileIO::writeOwnerOnlyAtomic` で、`QSaveFile` によるシンボリックリンク先上書きや TOCTOU、`O_NONBLOCK` 欠如による FIFO ハング、`exportFile` の無制限 `readAll()` が残存していた。
- **M2（末尾 `/`・`/.` による Symlink バイパス＋権限操作）**: `PathPolicy`・`PrivateFileIO` が末尾 `/` や `/.` 付きパスで POSIX の Symlink 検出を素通りし、`AppPaths` は `QFile::setPermissions` で Symlink 追従 `chmod` を実行、`ScreenshotService::saveCapture` はユーザー指定ディレクトリにも強制 `0700` を適用、`EngineProfileStore::migrateLegacyOptionGroups` は `SettingsCommon::sync()` を迂回していた。
- **M3（`.ybb` オンザフライ手数無制限＋`.db` 64bit オーバーフロー UB）**: `.ybb` オンザフライが 1 局面最大 65,535 手を無制限にキャッシュ（最大 ~1.4 GiB）し、`.db` の `verifySortedDbOnTheFly` サンプル位置計算が巨大ファイルで符号付き 64bit オーバーフロー UB を起こし得た。
- **M4（Hayanagi `~HistoryNode()` Acquire バリア欠如）**: 前回監査 A2 の反復デストラクタが `previous.use_count() == 1`（relaxed 読取）後に Acquire バリアなしでメンバーを書き換えており、ARM64 等で C++17 データ競合 UB となり得た。
- **M5（Hayanagi 定跡読込・`BookDir`/`BookFile`・Windows パス）**: `Hayanagi/src/book.cpp` に通常ファイル検査・サイズ/行長/エントリ数上限がなく、`BookFile` のパストラバーサル未検証および Windows 単体起動時の `executable_directory()` CWD フォールバックがあった。
- **M6（`EngineProcessManager` 無制限読込・UAF）**: `onReadyReadStderr` と `onProcessFinished` がサイズ/行数上限なしで `readAll*()` を実行し、`onReadyReadStderr` に `QPointer` 生存確認が欠如していた。
- **M7（内蔵 Hayanagi 検出の検証不足・Linux 誤探索）**: `BuiltinEngines::hayanagiExecutablePathIn` が Symlink・包含・書込権限を検証せず、macOS バンドル専用の `<exeDir>/hayanagi` 探索が Linux でも有効になっていた。
- **M8（エンジン登録/設定ダイアログ刷新の `Forbidden`/RichText 漏れ）**: `EngineRegistrationDialog` の `enginePathEdit`/`copyPathButton` が `Forbidden` 未設定かつ `engineNameLabel`/`engineAuthorLabel` が `Qt::PlainText` 未設定、`ChangeEngineSettingsDialog` の既定値復元・変更バー（`m_previous`/チップ）経由で `Forbidden` パス系オプションの元値が露出し、`AutomationWidgets::isForbidden` の祖先未走査と `FilePickerRow::m_clear` の漏れもあった。
- **M9（CSA `Max_Moves` 符号付き整数オーバーフロー UB）**: `Max_Moves:2147483647` に対する `maxMoves + 1` が符号付き 32bit オーバーフロー UB となった。
- **M10（CSA 状態機械の未送信手番・改ざん指し手受理）**: 自手番中に未送信のまま、または送信手と異なる合法手が返されても `MoveConfirmed` として盤面確定していた。
- **M11（秘密情報メモリ残留・Keychain 非同期削除競合）**: CSA の再接続設定/エラー/予定局数終了/ローカルコピー/`writeLine` ペイロードでのパスワード未ゼロ化、`P2pIdentityDialog` キャンセル時の未ゼロ化、`P2pIdentityStore::remove()` 実行中の `WritePasswordJob` CoW ゼロ化漏れおよび孤立鍵残留があった。
- **M12（`snow 0.9.6` Noise ハンドシェイク脆弱性 `RUSTSEC-2026-0626`）**: `shogiboardq-peer` に静的リンクされる `snow 0.9.6` の `HandshakeState` エラー時ロールバック不具合（修正版 `>= 0.9.7`）。
- **M13（Linux P2P seccomp 追加ギャップ）**: W^X（`SYS_memfd_create` および `mmap`/`mprotect`/`pkey_mprotect` の `PROT_EXEC`）、`SYS_io_uring_enter`/`register`、`SYS_kcmp`/`migrate_pages`/`move_pages`/`setpgid`、`ioctl(TIOCSTI/TIOCLINUX)`、`socket` の `SOCK_STREAM`/`SOCK_DGRAM` 以外の型が未遮断だった。
- **M14（P2P `OutboundAddrGuard` 中継阻害＋`relay_only` `relay_ip` 未照合）**: `OutboundAddrGuard` が宛先配列全体へ 60 秒失敗バックオフを適用して中継フォールバックまで 60 秒間阻害し、`first_hop_allowed_in` が `Circuit` 先頭リレー IP を `node_addrs` と照合していなかった。
- **M15（P2P 協力ノード AutoNAT v2 踏み台＋リレー IPv6 `/48` 枯渇 DoS）**: `autonat::v2::server` がクライアント指定の任意公開 IP・ポートへ `Swarm::dial` し、リレーのレート制限も IPv6 `/128` 単位のため単一 `/48` から全 256 回線を占有可能だった。
- **M16（`EvidenceVerifier::verify()` 区分不整合）**: `startOk` に `networkKnown` が欠け、`recordOk` が結果署名検証前に確定していたため、未知ネットワークや改ざん結果署名でも有効区分を返し GUI でも `isValid()` を表示していなかった。
- **M17（`AppClient._candidate_sockets()` 明示ソケット無視）**: `SHOGIBOARDQ_AUTOMATION_SOCKET` 指定時でも未起動なら `automation-endpoint.json` の既存デスクトップ GUI へフォールバック接続していた。
- **M18（Automation/CLI C++ 多層防御欠落・`AutomationInput` UAF）**: `kifu.load`/`convert-kifu` の C++ 側拡張子ホワイトリスト欠如、`PathPolicy` の UNC パス未拒否、`AutomationInput::sendClick`/`sendDrag` の `QPointer` 欠如による UAF があった。
- **M19（MCP リソース枯渇・`jobs.py`/`environment.py` 競合）**: 内蔵 Hayanagi 常時利用化に伴い制限モードジョブの総時間・蓄積イベント上限がなく、`jobs.py` の並行 `stop()` 競合および `environment.py` タイムアウト時の子プロセスリークがあった。
- **M20（詰将棋新機能・バックグラウンド実行の DoS/UAF/例外）**: `TsumePieceRole` の手数/ジョブ数/時間上限欠如、`TsumeReplyBatchEvaluator` の `QPointer`/世代ガード欠如、`computeEngineKey` の UI スレッド同期 FIFO ハング、`QtConcurrent::run` 内未捕捉例外があった。
- **M21（音声処理 WAV 32-bit オーバーフロー・検証バイパスフォールバック）**: `PieceSoundProcessor::decodeWav` の 32-bit 符号付きオーバーフローと `encodeWav` のサイズ/NaN 不備、`ByoyomiSoundPlayer` の非通常ファイル許容および `BoundedFile::read` 失敗時の元パス直接フォールバックがあった。
- **M22（ビルド堅牢化・デバッグ専用オプション抜け穴）**: `ENABLE_P2P_DOCS_AUTOMATION`/`PEER_OVERRIDE` が `RelWithDebInfo` 等を素通りし、`ENABLE_SANITIZERS` が `Hayanagi` より後で評価され、`_FORTIFY_SOURCE=3` が空構成でも有効化、Linux `-fstack-clash-protection` / ARM64 `-mbranch-protection=standard`・`shogiboardq-peer`・静的 `QtKeychain`・MSVC ARM64 `/CETCOMPAT` ガードが不足していた。
- **M23（CI / リリース供給網の不備）**: 署名シークレット欠落時のサイレント未署名公開、`SHA256SUMS` 非公開、ジョブ間独立チェックアウト TOCTOU と `inputs.tag` 未検証、`ci.yml` の未固定 `pip install gcovr`/広範 `permissions`/`persist-credentials` 未設定、macOS P12 鍵残留・Windows 平文 `http://` TSA があった。
- **M24（配布スクリプトの脆弱性）**: `rust_licenses.py` の `license_file` パストラバーサル、`PKGBUILD`/`build-deb.sh` の整合性検証と `Built-Using:` 欠如、各ビルドスクリプトの `libsodium < 1.0.21` 素通り、`build-linux.sh` の検証前 `mv`・`QMAKE_WRAPPER` 展開・`AppRun` 環境変数リーク、`build-macos.sh` の外部 dylib 検査不備と非推奨 `--deep` 署名があった。

---

## 4. Low / Info 詳細

### Low（15件）
- **L1（`.ybb` 行き所のない駒）**: `PackedSfen::unpack()` が `PieceRules::isDeadSquare()` を検査していなかった。
- **L2（`ShiftJisCodec` 境界）**: `bytes.size() * maxGrowth + 4` の乗算オーバーフロー未検査と `iconv()` の非可逆置換（`result > 0`）の成功扱いがあった。
- **L3（`INT_MIN` 符号反転 UB）**: `JosekiBookSession::valueOf` の `qAbs(score.value)` と `JosekiTreeNodeItem` の `-node.bookMove.value` が `INT_MIN` で UB となった。
- **L4（低層 I/O の NUL 防御）**: `JosekiBookFile`・`BoundedFile` でパス内 NUL バイトを直接拒否していなかった。
- **L5（CSA 応答上限・タイムアウト・エラー後破棄）**: サマリーフィールド長上限、連続 `REJECT` 上限、`LOGIN` タイムアウト、`onTransportError` 後のソケット破棄が欠如していた。
- **L6（`AutomationMeta` 保護漏れ）**: `JosekiImportDialog` のパス一覧/追加ボタンに `Forbidden`、`P2pInvitePanel` の合言葉/招待文字列に `Sensitive` が未設定で、`QPlainTextEdit` の `Sensitive` 検査も抜けていた。
- **L7（事後 `chmod` 時間窓と音声キャッシュ衛生）**: `ScreenshotService`・`ByoyomiSoundPlayer`・`PieceSoundPlayer` の `commit()` 後 `restrictToOwner` 窓、ハッシュ区切り欠如、旧キャッシュ蓄積があった。
- **L8（Hayanagi 内部防御）**: `TsumeSearch::grow_table` の OOM 時ダングリング `table_`、`Move::is_valid()` の `from` 範囲、SEE / `set_sfen` 失敗時状態クリーンアップに強化余地があった。
- **L9（詰将棋 SQLite / JSON 防御）**: `PRAGMA trusted_schema = OFF` 未設定、`TsumeEvaluationCache` の `pv` 長さ検証前 JSON パース、チェックポイントシリアライザの長さ検証前コピーがあった。
- **L10（P2P ブロックリスト・保存上限・競合）**: 申込側 `isBlocked` 未適用、`P2pKnownPeers` の上限超過追記、`InflightGuard` 遅延通知競合、`P2pResultNegotiator::applyDecline` の仕様明確化が必要だった。
- **L11（macOS Seatbelt）**: `"localhost:*"` 別表記限界の文書化と `(deny dynamic-code-generation)` 明示追加が必要だった。
- **L12（MCP 衛生・ソケット検証）**: 制限モード `list_engines` のエンジン絶対パス露出、`paths.py` の `..` 経由 Symlink 深さオラクルと許可ディレクトリ露出、`app_client.py` の `SO_PEERCRED`・`read_endpoint()` `O_NOFOLLOW`/サイズ上限が不足していた。
- **L13（制限モード `kifu.save` 副作用）**: `saveKifuToPath()` の `markSaved()` が GUI の現在ファイルパスと `dirty` を MCP 出力先へ書き換えていた。
- **L14（依存下限・Dependabot）**: `mcp/pyproject.toml` の `mcp>=2,<3`（`2.0〜2.1.x` に既知 CVE、`>=2.2.0` で修正）および `.github/dependabot.yml` の `cargo`/`pip`/`docker` 未登録があった。
- **L15（開発スクリプト・Dockerfile）**: `/tmp/test-summary.diff` 固定パス、`scripts/docs/*` の予測可能 `/tmp`・無認証 `Xvfb`・`--privileged`、`Dockerfile` のベースイメージ `@sha256:` 未固定と `TrustAll` 永続化があった。

### Info（5件）
- **I1**: `kifuformat.cpp` の USEN 検出での 64 MiB 全文コピー削減と、`josekilines.cpp` の展開オプション値クランプ。
- **I2**: `VersionDialog` の `QTextBrowser::setOpenExternalLinks(false)` 化と `http`/`https` 限定・`canonicalFilePath()` 境界内ライセンス読込への統一。
- **I3**: `systemspec.cpp` の構造体サイズ/整数オーバーフロー/`strnlen` 境界強化、`privatefileio.cpp` の Windows 読込上限チェック整合、`thinkinginfoformatter.cpp` の `m_infoBuffer` 件数上限（256 件）。
- **I4**: Rust / C++ 一時秘密ゼロ化補遺（`protocol/rust/src/{code,invite}.rs`、`peer/src/player/conns.rs`、`peer/src/service/identity.rs`、`p2pidentitystore.cpp`、`p2pfriend.cpp`）。
- **I5**: リポジトリ衛生（機密・鍵・`debug.log`・未追跡バイナリなし確認済み）に加え、`.gitignore` への配布一時物/証明書/`.env` 追記と監査レポートの相対パス統一。

---

## 5. 安全性が確認された主要領域（問題なし確認済み）

- **P2P 暗号・CBOR・Rust `unsafe` 隔離**: `unsafe_code = "forbid"` とパニック/添字/算術禁止 lint が機能し、`peer/win32`・`peer/macos` の FFI 境界は健全。決定的 CBOR（深さ 16・値数 1M 上限・最短表現・厳格 UTF-8）、Ed25519 検証・ドメイン分離、Linux seccomp の `AUDIT_ARCH`＋x32 ABI 遮断を確認。
- **新規定跡バイナリのメモリ安全性**: `packedsfen.cpp` のビットストリーム/ハフマン復号テーブル、`sbkmove.cpp` のビット操作、`aperybookcodec.cpp` の Zobrist 添字境界、全オンザフライ二分探索の終了性と未初期化バッファ耐性、および `josekitree.cpp` の循環・合流・ノード上限（`kHardMaxNodes = 2000`）を確認。
- **CSA TLS・自動保存ファイル名・SQLite バインド**: `QSslSocket::VerifyPeer` / TLS 1.2+ / `setPeerVerifyName` 強制・平文ダウングレード禁止、`KifuSaveFile::makeDefaultSaveFileName()` の BiDi/制御文字除去、全 SQL クエリの `?` パラメータバインドを確認。
- **2026-12-06 監査の主要修正維持**: A9（空変化上限）・M12（ReDoS 線形化）・A8（`AutomationServer` 再入/有界読込/`SO_PEERCRED`）・A4（`.json` の JKF 固定）・A5（NUL 拒否）・`ENABLE_P2P_DOCS_AUTOMATION` の実行時隔離（`SHOGIBOARDQ_P2P_DOCS_LAB=1`）・Linux x86_64 C++ ターゲットの PIE/Full RELRO/CET/Stack Protector を確認。

---

## 6. 修正・検証の記録（2026-12-10）

### 6.1 全 55 件の修正内容と確認結果

| ID | 修正内容・主な変更ファイル | 検証方法 |
|---|---|---|
| **H1** | `src/engine/engineprocessmanager.cpp`・`src/kifu/joseki/yaneuraoubookcodec.cpp` で `readLine(limit + 2)` および `(!complete && size >= limit)` 判定へ修正し、超過行を確実に破棄・拒否 | `tst_joseki_book`（`securityRegressions_limitsDeadSquaresSymlinkAndIntMin`）、`tst_usiprotocolhandler` |
| **H2** | `src/kifu/joseki/yaneuraoubinbookcodec.cpp` で重複除外前の生指し手総数上限（`rawMovesRead`）と 1 局面最大手数上限（`kMaxMovesPerPosition = 1024`）を導入し、キャンセル検査粒度も細分化 | `tst_joseki_book`（`.ybb` 重複手・過大手数拒否） |
| **H3** | `src/kifu/joseki/yaneuraoubookcodec.cpp`・`src/kifu/joseki/josekibook.h/.cpp`・`src/models/josekitablemodel.cpp` でコメント 4,096 文字上限、オンザフライ `lookup()` の連続ブロック/グループ/手数上限とループ外 `QSet` 保持、`findFirstSfenLineIn()` の 16 MiB 距離上限＋`CancelFlag`、`sfen ` 行 512 バイト制限＋厳密 SFEN パースを実装 | `tst_joseki_book`（長大コメント・不正 `sfen moves` 行検証）、`tst_josekiwindow` |
| **H4** | `src/kifu/joseki/aperybookcodec.cpp` の `lookupByKey()` に総走査レコード数上限（`kMaxScanEntriesPerKey = 4096`）を導入 | `tst_joseki_book`（`.bin` 重複 Zobrist キー走査上限） |
| **H5** | `src/kifu/joseki/josekibook.h/.cpp` の `Builder` で局面ごとの既出手集合を遅延保持し `mergeIntoPrimary` を O(N+M) 化、`src/kifu/joseki/shogiguibookcodec.cpp` に `positionUtf8` 512 バイト上限およびフィールド単位キャンセル検査を追加 | `tst_joseki_book`（`.sbk` 過大 `positionUtf8` 拒否） |
| **H6** | `src/core/usiposition.h/.cpp`・`src/kifu/positioncollectionfile.cpp`・`src/kifu/formats/{usitosfenconverter,kiflexer,ki2lexer,usencodec,usentosfenconverter,csatosfenconverter}.*` を `QStringView` 逐次走査・残り手数上限・`CancelFlag` 対応へ移行し、CSA `splitStatements` の空トークンを除外（局面集は `position` ライン `10,000` 手、参考手ライン `kMaxReferenceMoves` に分離） | `tst_usiconverter`（`excessiveSingleLineMoves_isBounded`）、`tst_position_collection_file`、`tst_kifconverter`、`tst_ki2converter`、`tst_usenconverter`、`tst_csaconverter` |
| **H7** | `src/widgets/panels/josekitreewindow.cpp`・`src/ui/controllers/josekitreewindowcontroller.cpp` の `setText()` を `setFullText()` へ修正し、`src/widgets/elidelabel.h/.cpp` で `Qt::PlainText` を強制かつ `QLabel::setText` 誤用を構造的に防止 | `tst_joseki_tree`（`treeWindow_detailLabelsUsePlainTextAndCapLength`） |
| **H8** | `peer/sandbox/src/linux.rs` の `deny_filter()` に `inotify_*`・`fanotify_*`・`readlink*`・`faccessat*`・`access`・`stat`/`lstat`・`chdir`/`fchdir`・`statfs`・`name_to_handle_at`/`open_by_handle_at`、および `AT_EMPTY_PATH` なしの `newfstatat`/`statx` 拒否を追加 | `cargo test --locked --workspace`（`linux::tests`・`selftest`）、`tst_p2p_sandbox` |
| **H9** | `src/network/p2p/peer/peerprocess.cpp` で `stdout` 未消費バッファ上限（有界 `read(room)`＋超過時 `ProtocolViolation` 終了）と `stderr` 固定チャンク読込を実装 | `tst_p2p_protocol`、`tst_p2p_coordinator`、`tst_p2p_endtoend` |
| **H10** | `src/automation/automationcommands.h/.cpp`・`automationcommands_app.cpp` で制限モード時 `app.state` の `dialogs`・`kifu_file` を縮退、`src/kifu/formats/kiftextparser.cpp` のエラー抜粋を切り詰め、`mcp/shogiboardq_mcp/{formatting,handlers_app,handlers_cli,server}.py` で `kifu_file`・ダイアログ名・`m['text']`/`m['time']`・`parse_error`・`warnings` を `fmt.untrusted(...)`＋長さ上限で保護 | `tst_automation_security`（`restrictedAppStateRedactsKifuPathAndDialogs`）、`mcp/tests/test_security.py`（36/36 PASS） |
| **H11** | `.github/workflows/{ci,release}.yml` の Qt を `6.12.1`（`QT_SOURCE_SHA256` 検証済）へ更新・未使用 `qtcharts` 削除、`release.yml` へ Grype `v0.122.1` SBOM 脆弱性ゲート（`--only-fixed --fail-on high`）追加、`scripts/linux-container/{Dockerfile,packages.sha256,sqlite.PKGBUILD,qtkeychain-qt6.PKGBUILD}` で 11 パッケージを `GLIBC <= 2.38`・OpenSSL 3 互換最新修正版へ更新＋SQLite `3.55.0` / QtKeychain `0.18.0` をコンテナ内 PKGBUILD 化＋ビルド時 `objdump -T` GLIBC 検証追加 | 全 13 パッケージの SHA-256 / 署名 / `objdump -T`・`readelf -d` 静的検証、YAML/シェルスクリプト構文検査（コンテナ再ビルドは 6.2 参照） |
| **M1** | `src/common/privatefileio.h/.cpp`（`writeOwnerOnlyAtomic` を POSIX `O_CREAT\|O_EXCL\|O_NOFOLLOW`＋`rename` 化）、`src/kifu/joseki/josekibookio.cpp`・`src/kifu/kifusavefile.cpp`・`src/style/imagefilewriter.h/.cpp`・`src/network/p2p/storage/{p2pevidenceservice,p2precordstore}.cpp`・`src/tsume/gen/tsumecollectionwriter.cpp` で Symlink 拒否、`O_NONBLOCK`＋`fstat(S_ISREG)`、`BoundedFile::read` 適用 | `tst_joseki_book`、`tst_p2p_identity`、`tst_tsume_collection`、`tst_kifusavedialogs` |
| **M2** | `src/headless/pathpolicy.cpp`・`src/common/privatefileio.cpp`・`src/network/p2p/storage/p2pownerfile.cpp` で末尾 `/`・`/.` を `QDir::cleanPath` 正規化して Symlink 検出を厳格化、`src/services/apppaths.h` を `PrivateFileIO` へ統一、`src/style/screenshotservice.cpp` は既定ディレクトリ作成時のみ `0700` 化、`src/services/engineprofilestore.cpp` を `SettingsCommon::sync()` 経由化 | `tst_automation_security`（`pathPolicyRejectsTrailingSlashSymlinkUncAndReservedNames`）、`tst_p2p_identity`、`tst_image_export` |
| **M3** | `src/kifu/joseki/yaneuraoubinbookcodec.cpp` に `kMaxOnTheFlyMovesPerPosition = 1024` 上限、`src/kifu/joseki/yaneuraoubookcodec.cpp` のサンプル計算を `uint64_t` オーバーフロー安全計算へ修正 | `tst_joseki_book`（63/63 PASS） |
| **M4** | `Hayanagi/src/position.h` の `HistoryNode::~HistoryNode()` で `use_count() == 1` 判定直後に `std::atomic_thread_fence(std::memory_order_acquire)` を挿入 | Hayanagi ビルド＋CTest 7/7 PASS |
| **M5** | `Hayanagi/src/book.cpp` に通常ファイル検証（`O_NONBLOCK`＋`fstat(S_ISREG)`）・サイズ/行長/エントリ数上限、`Hayanagi/src/usi_engine.cpp` に `BookFile` ファイル名単体検証および Windows `GetModuleFileNameW` 実装を追加 | Hayanagi `hayanagi_tests` / `hayanagi_book_tests` 含む 7/7 PASS |
| **M6** | `src/engine/engineprocessmanager.cpp` の `onReadyReadStderr`・`onProcessFinished` を上限付きチャンク読込＋`QPointer` ガードへ修正 | `tst_usiprotocolhandler`、`tst_app_game_session` |
| **M7** | `src/services/builtinengines.cpp` で `<exeDir>/hayanagi` 探索を `#ifdef Q_OS_MACOS` に限定し、Symlink 拒否・親ディレクトリ包含・Unix `lstat` 権限検証を追加 | `tst_builtin_engine`（Linux 裸 `hayanagi` 非検出検証追加） |
| **M8** | `src/dialogs/engine/{engineregistrationdialog,changeenginesettingsdialog,engineoptionrow,enginesettingschangesbar,enginesettingsoptionhandler}.*`・`src/widgets/filepickerrow.cpp`・`src/automation/automationwidgets.cpp` で `Forbidden` 適用・変更バー/復元での保護・祖先 `isForbidden()` 走査・`Qt::PlainText` を実装 | `tst_automation_security`（`ancestorForbiddenAndPlainTextEditSensitiveAreEnforced`）、`tst_engineregistrationhandler` |
| **M9** | `src/network/csa/{csagamesummaryreader,csagamecoordinator}.cpp` で `Max_Moves` を `kMaxGameMoves` 以下へクランプし `INT_MAX + 1` UB を解消 | `tst_csaprotocol`（`summaryClampsIntMaxMovesAndLongFields`） |
| **M10** | `src/network/csa/{csaprotocolsession,csaclient,csagamecoordinator}.*` で `pendingMove` を保持し、自手番の未送信・不一致手および相手手番の符号不一致を拒否・切断＋4 言語翻訳更新 | `tst_csaprotocol`（`unsolicitedOrMismatchedMoveConfirmationAbortsSession`）、`tst_app_game_session`、`tst_translation_files` |
| **M11** | `src/network/csa/{csagamecoordinator,linesockettransport}.cpp`・`src/ui/controllers/csagameuicontroller.h/.cpp` で全経路のパスワード揮発性ゼロ化、`src/dialogs/p2p/p2pidentitydialog.h/.cpp` の `done()`/デストラクタで `wipeText()`、`src/network/p2p/storage/p2pidentitystore.cpp` で非同期 `WritePasswordJob` の直接ゼロ化＋キャンセル後孤立鍵自動削除を実装 | `tst_csaprotocol`、`tst_p2p_identity`、`tst_p2p_ui` |
| **M12** | `Cargo.lock` の `snow` を `0.9.6` → `0.9.7` へ更新（`RUSTSEC-2026-0626` 修正）し `resources/licenses/RUST-NOTICES.md` を再生成 | `cargo clippy` / `cargo test --locked --workspace`（164/164 PASS）、`python3 scripts/rust_licenses.py --check --offline` |
| **M13** | `peer/sandbox/src/linux.rs` に `memfd_create`・`PROT_EXEC`（`mmap`/`mprotect`/`pkey_mprotect`）・`io_uring_enter`/`register`・`kcmp`/`migrate_pages`/`move_pages`/`setpgid`・`ioctl(TIOCSTI/TIOCLINUX)`・`socket` type（`SOCK_STREAM`/`SOCK_DGRAM` 以外）の seccomp フィルタを追加 | `cargo test --locked --workspace`（`selftest` 含む 164/164 PASS）、`tst_p2p_sandbox` |
| **M14** | `peer/src/behaviours.rs` の `OutboundAddrGuard` を `usable_for` 判定へ変更（失敗バックオフは個別トランスポートへ委譲）、`peer/src/addr/{mod,policy,shape}.rs` で `relay_only` `Circuit` 先頭 IP と `node_addrs` の照合を追加 | `cargo test --locked --workspace`（`addr` 単体＋`relay_only` IPC 結合試験） |
| **M15** | `peer/src/service/swarm.rs` に `ServiceOutboundGuard`（AutoNAT v2 ダイアルバックを観測送信元 IP 一致＋レート制限へ限定）と `PrefixWindowRateLimiter`（IPv4 `/24`・IPv6 `/64`・`/48` 制限）を導入 | `cargo test --locked --workspace`（`service_outbound_guard_restricts_dialback_to_observed_ip_and_rate`・`prefix_window_rate_limiter_enforces_ipv6_64_and_48_caps`） |
| **M16** | `src/game/p2p/p2pevidenceverifier.cpp` で `startOk` に `networkKnown` を含め `category` 全体を `report.isValid()`（結果署名検証後）でゲート、`src/ui/controllers/p2precordscontroller.cpp` で GUI 合否表示を明確化 | `tst_p2p_protocol`（`evidenceRejectsTampering` 拡張）、`tst_p2p_ui` |
| **M17** | `mcp/shogiboardq_mcp/app_client.py` で `SHOGIBOARDQ_AUTOMATION_SOCKET` 設定時は `[env]` のみを候補に返すよう修正 | `mcp/tests/test_security.py`（明示ソケット非フォールバック検証） |
| **M18** | `src/automation/automationcommands_kifu.cpp`・`src/cli/clicommands_basic.cpp`・`src/headless/outputpath.cpp` に C++ 側拡張子ホワイトリスト、`src/headless/pathpolicy.cpp` にクロスプラットフォーム UNC パス拒否、`src/automation/automationinput.cpp` に `QPointer` ガードを追加 | `tst_automation_security`、`tst_param_specs`、`tst_cli_basic` |
| **M19** | `mcp/shogiboardq_mcp/jobs.py` にジョブ時間予算・イベント蓄積上限・ジョブ単位ロックによる `stop()` 直列化、`mcp/shogiboardq_mcp/environment.py` にタイムアウト時の確実なサブプロセス回収を追加 | `mcp/tests/test_security.py`（36/36 PASS） |
| **M20** | `src/tsume/play/tsumepiecerole.cpp`（手数/ジョブ数/時間上限）、`src/tsume/play/tsumereplybatchevaluator.h/.cpp`（`QPointer`＋世代番号ガード）、`src/tsume/play/tsumeanalysisservice.cpp`（`O_NONBLOCK`＋`fstat`＋上限付きチャンク SHA-256）、`src/tsume/solver/tsumemateengineclient.cpp`・`src/tsume/gen/tsumegeneratorrunner.cpp`（`QtConcurrent::run` 内 `try/catch(...)`）を修正 | `tst_tsume_play`、`tst_tsume_solution_search`、`tst_tsumeshogi_retrograde`、`tst_tsumeshogi_verification` |
| **M21** | `src/audio/piecesoundprocessor.cpp` の `decodeWav` を `quint64` 残余長検査へ、`encodeWav` にサイズ上限・非有限値サニタイズを追加、`src/audio/byoyomisoundplayer.cpp` で非通常/Symlink 拒否および検証失敗時の直接フォールバックを廃止 | `tst_piece_sound_processor`（`decodeRejectsHugeChunkSizeAndEncodeSanitizesNonFinite`）、`tst_byoyomi_sound`（Symlink 拒否検証） |
| **M22** | `CMakeLists.txt`（`ENABLE_SANITIZERS` 先行移動、`_FORTIFY_SOURCE=3` 最適化構成限定、Linux `-fstack-clash-protection`・ARM64 `-mbranch-protection=standard`・MSVC ARM64 `/CETCOMPAT` 除外、`ENABLE_P2P_DOCS_AUTOMATION`/`PEER_OVERRIDE` の Debug 限定）、`.cargo/config.toml`（Linux Full RELRO/`noexecstack`、Windows `/guard:cf`/`/CETCOMPAT`）、`scripts/build-qtkeychain-{windows.ps1,macos.sh}` 堅牢化フラグ追加 | Release `-DENABLE_WERROR=ON` ビルド、`readelf` による全実行ファイル ELF 堅牢化確認、CMake `RelWithDebInfo` での危険オプション拒否確認 |
| **M23** | `.github/workflows/ci.yml`（トップレベル `contents: read`・`persist-credentials: false`・`apt-get install gcovr`）、`.github/workflows/release.yml`（`inputs.tag` 正規表現検証・40 桁 `sha` 固定引継ぎ・`allow_unsigned` 既定 `false` による署名必須化・macOS `umask 077`/`trap`/keychain 掃除/`libsodium >= 1.0.21` 確認・Windows `https://timestamp.digicert.com`・`SHA256SUMS` 本文埋込・`--` 引数分離）を改修 | `yaml.safe_load`・埋め込み bash `bash -n` 構文検証 |
| **M24** | `scripts/rust_licenses.py`（`is_relative_to()` 検証）、`scripts/build-linux.sh`（`libsodium >= 1.0.21`・危険オプション明示 OFF・検証後 `mv`・`printf '%q'` `QMAKE_WRAPPER`・`AppRun` 環境変数隔離）、`scripts/build-macos.sh`（`libsodium` 厳格検査・全 Mach-O `otool -L` 検査・内側からの段階署名）、`scripts/build-windows.ps1`（`SODIUM_VERSION_STRING` 検証）、`packaging/ubuntu/build-deb.sh`（`libsodium >= 1.0.21`・`Built-Using:`・任意 `EXPECTED_COMMIT`）、`packaging/arch/PKGBUILD`（任意 `_commit` 検証・危険オプション明示 OFF）を改修 | `bash -n` 全 13 本 PASS、`python3 scripts/rust_licenses.py --check --offline` PASS |
| **L1** | `src/kifu/joseki/packedsfen.cpp` の `unpack()` に `PieceRules::isDeadSquare()` 検証を追加 | `tst_joseki_book`（行き所のない駒拒否テスト） |
| **L2** | `src/kifu/text/shiftjiscodec.cpp` に出力バッファ長オーバーフロー検査を追加し、`iconv()` の非可逆置換（`result > 0`）を失敗扱いに修正 | `tst_kifconverter`、`tst_shiftjis` 関連テスト |
| **L3** | `src/kifu/joseki/josekibooksession.cpp`・`src/widgets/panels/josekitreenodeitem.cpp` で `qint64` 変換・クランプにより `INT_MIN` 符号反転 UB を解消 | `tst_joseki_book`、`tst_joseki_tree` |
| **L4** | `src/kifu/joseki/josekibookio.cpp`・`src/common/boundedfile.h` で `filePath.contains(QChar(0))` を直接拒否 | `tst_joseki_book`、`tst_param_specs` |
| **L5** | `src/network/csa/{csagamesummaryreader,csaprotocolsession,csaclient}.*` にサマリー長上限、連続 `REJECT` 上限、`LOGIN` タイムアウト、`onTransportError` 後ソケット破棄を追加 | `tst_csaprotocol`（`summaryClampsIntMaxMovesAndLongFields` 含む） |
| **L6** | `src/dialogs/joseki/josekiimportdialog.cpp`（`Forbidden`）、`src/dialogs/p2p/p2pinvitepanel.cpp`（`Sensitive`）、`src/automation/automationwidgetadapters.cpp`（`QPlainTextEdit` `Sensitive` 検査）を追加 | `tst_automation_security`（`ancestorForbiddenAndPlainTextEditSensitiveAreEnforced`） |
| **L7** | `src/style/screenshotservice.cpp`・`src/audio/{byoyomisoundplayer,piecesoundplayer}.cpp` でオーナー専用原子保存（`PrivateFileIO::writeOwnerOnlyAtomic`）・ハッシュ区切り・旧キャッシュ整理を適用 | `tst_image_export`、`tst_byoyomi_sound`、`tst_piece_sound_processor` |
| **L8** | `Hayanagi/src/tsume.cpp`（`grow_table` 例外安全）、`Hayanagi/src/types.h`（`Move::is_valid()` `from` 範囲）、`Hayanagi/src/position.cpp`（SEE / `set_sfen` 失敗時状態保護）、`Hayanagi/CMakeLists.txt`・`tests/test_position.cpp` を更新 | Hayanagi CTest 7/7 PASS |
| **L9** | `src/tsume/play/tsumesqlitedb.cpp`（`PRAGMA trusted_schema = OFF`）、`src/tsume/play/tsumeevaluationcache.cpp`（パース前 `pv` 長さ検証）、`src/tsume/gen/tsumeretrogradebeamserializer.cpp`・`src/tsume/solver/tsumecertificationserializer.cpp`（コピー前長さ検証）を追加 | `tst_tsume_play`、`tst_tsumeshogi_retrograde`、`tst_tsumeshogi_verification` |
| **L10** | `src/game/p2p/p2pnegotiation.cpp`（申込側 `isBlocked` 適用）、`src/network/p2p/storage/p2pknownpeers.cpp`（`kMaxPeers` 上限時の古い項目退避）、`peer/src/player/meets.rs`・`internal.rs`（`InflightGuard` の `fetch_id` 世代照合）、`src/game/p2p/p2presultnegotiator.cpp`（仕様コメント記録）を実施 | `tst_p2p_match`（`applicantRejectsBlockedHost`）、`tst_p2p_identity`、`cargo test`（164/164 PASS） |
| **L11** | `peer/sandbox/src/macos.rs` に `(deny dynamic-code-generation)` を追加し `"localhost:*"` と `AddrPolicy` の役割分担を文書化 | `cargo clippy` / `cargo test --locked --workspace`（macOS 実機検証は CI 対象） |
| **L12** | `mcp/shogiboardq_mcp/handlers_cli.py`（制限モード時エンジン絶対パス非公開）、`paths.py`（シンボリックリンク深さオラクル・許可ディレクトリ露出の解消）、`app_client.py`（`SO_PEERCRED` 接続後 UID 検証・`O_NOFOLLOW`/サイズ上限付きエンドポイント読込）を修正 | `mcp/tests/test_security.py`（36/36 PASS） |
| **L13** | `src/ui/controllers/kifufilecontroller.h/.cpp` に `exportKifuToPath()` を追加し、`src/automation/automationcommands_kifu.cpp` で制限モードの `kifu.save` を GUI 状態非変更のエクスポートへ切替 | `tst_automation_security`、`mcp/tests/`（全件確認、6.2 参照） |
| **L14** | `mcp/pyproject.toml` の依存を `mcp>=2.2.0,<3` へ引上げ、`.github/dependabot.yml` へ `cargo`/`pip`/`docker` エコシステムを追加 | YAML 構文確認、`mcp/tests/` 実行確認 |
| **L15** | `scripts/update-test-summary.sh`（`mktemp`＋`trap`）、`scripts/docs/{launch,kwin_capture,kwin_x_capture,p2p_internet/lab}.sh`（`umask 077`・`0700`・Symlink 検証・`Xvfb` `xauth`・`--privileged` 廃止＋最小 capability）、`scripts/linux-container/Dockerfile`・`scripts/build-linux-container.sh`（ベースイメージ `@sha256:` 固定・`TrustAll` 永続化解消）を修正 | `bash -n`、`bash scripts/update-test-summary.sh --build-dir build --check` PASS |
| **I1** | `src/kifu/kifuformat.cpp`（USEN 判定の `QStringView` 直接判定・改行早期除外）、`src/kifu/joseki/josekilines.cpp`（展開オプション値の安全範囲クランプ） | `tst_kifuformat`、`tst_joseki_tree` |
| **I2** | `src/dialogs/versiondialog.cpp` で `setOpenExternalLinks(false)`/`setOpenLinks(false)` とし、外部リンクを `http`/`https` 限定、相対リンクを `canonicalFilePath()` によるライセンスディレクトリ配下限定へ統一 | Release ビルド確認 |
| **I3** | `src/common/systemspec.cpp`（Windows 構造体ヘッダ境界・macOS `strnlen`・Linux 整数オーバーフロー回避）、`src/common/privatefileio.cpp`（Windows `readSmallRegularFile` 超過拒否整合）、`src/engine/thinkinginfoformatter.cpp`（`m_infoBuffer` 上限 256 件）を修正 | Release ビルド、`tst_usiprotocolhandler` |
| **I4** | `protocol/rust/src/{code,invite}.rs`・`peer/src/player/conns.rs`・`peer/src/service/identity.rs`・`src/network/p2p/storage/p2pidentitystore.cpp`・`src/game/p2p/p2pfriend.cpp` に一時秘密のゼロ化を追加 | `cargo clippy` / `cargo test`（164/164 PASS）、`tst_p2p_identity`・`tst_p2p_match` |
| **I5** | `.gitignore` に `/ShogiBoardQ-windows.zip`, `/deploy/`, `*.p12`, `*.pfx`, `.env`, `.env.*` を追記し、本監査レポートでもローカル絶対パスを排し相対パス表記へ統一 | `git status`・構成確認 |

### 6.2 設計上の判断・残存事項

1. **H11（Linux AppImage コンテナ基盤の更新範囲と中長期移行方針）**:
   - 本修正では、`scripts/linux-container/Dockerfile` のベースイメージを `archlinux:base-devel-20240714.0.246936@sha256:...` で固定しつつ、`GLIBC_ <= 2.38` および OpenSSL 3 ABI 互換性を満たす最新修正パッケージ 11 点（`openssl 3.6.5`・`libnghttp2 1.71.0`・`libnghttp3 1.19.0`・`libngtcp2 1.25.0`・`libssh2 1.11.1`・`libpng 1.6.59`・`mpg123 1.34.1`・`flac 1.5.0`・`libsndfile 1.2.2-4`・`krb5 1.22.2`・`glib2 2.86.3`）へ更新し、さらに最新 `sqlite 3.55.0` および `qtkeychain-qt6 0.18.0` をコンテナ内 PKGBUILD でビルドして `pacman` 管理（`scripts/bundled_licenses.py` によるライセンス収集対象）および `GLIBC <= 2.38` 制約を両立させた。また `.github/workflows/{ci,release}.yml` の Qt は EOL 済み `6.7.3` からサポート中の `6.12.1` へ更新し、リリースワークフローに Anchore Grype `v0.122.1` による SBOM 脆弱性ゲート（`--only-fixed --fail-on high`）を組み込んだ。
   - 一方で、Linux コンテナ内の `Qt 6.7.2` は Ubuntu 24.04（glibc 2.39）互換性と `pacman` ライセンス収集を維持するため現行基盤に残っており、`libsndfile 1.2.2`（上流最新タグが `1.2.2`、ShogiBoardQ 自体は非直接利用で `libpulse` の間接依存）および `duktape 2.7.0`（`libproxy` の間接依存）も残存する。中長期的には Ubuntu 24.04 LTS + Qt 6.12 系ベースの AppImage コンテナ基盤への刷新を推奨する。
   - ローカル環境では Docker デーモン非稼働のため、コンテナ `docker build` 自体は実行せず、全 13 パッケージの SHA-256・署名・実 `.so` の `objdump -T` / `readelf -d` 静的検証とシェルスクリプト構文検査まで実施した。実コンテナ再ビルドは次回コンテナ更新・リリース実行時に検証する。
2. **L13（`kifu.save` の制限モード・非制限モード挙動分離）**:
   - 制限モード（`--automation-restricted`）では `KifuFileController::exportKifuToPath()` を用いて GUI の `filePath`/`dirty` 状態を書き換えないよう分離した。
   - 非制限モード（`SHOGIBOARDQ_ALLOW_UNRESTRICTED_UI=1`）では、既存統合テスト（`mcp/tests/test_game_info.py`・`test_csa_game.py`）が `save_kifu` による通常保存と `dirty` クリアを検証するため、従来の `saveKifuToPath()` 挙動を維持した。
3. **L10（`P2pResultNegotiator::applyDecline` の仕様記録）**:
   - 相手側の P2P 対局実装は常に最新の申し出 1 件（`m_opponentOffer`）のみを保持するため、最新提案が拒否された際に先行する別種別の申し出枠も同時に応答済みとして解除する挙動は仕様通り（`TestP2pMatch::declinedOfferCanBeMadeAgain` で検証済み）であることをソースコード上に明記した。
4. **H8 / M22 / M23 / M24（クロスプラットフォーム・運用依存項目）**:
   - **H8**: Linux サンドボックスは Landlock 非対象 syscall を seccomp で網羅的に遮断済み。非デバッグ親プロセスへの `PR_SET_DUMPABLE(0)` 適用や seccomp allowlist への全面移行はクラッシュダンプ運用と併せて中長期改善候補とする。
   - **M22**: Rust の Linux CET（`-Z cf-protection=full`）は現時点の stable rustc ではナイトリー限定のため未付与とし、Linux の Full RELRO / `-z,noexecstack` / PIE および Windows の `/guard:cf` / `/CETCOMPAT` を適用した。
   - **M23**: `SHA256SUMS.txt` は「GitHub Release 資産は 3 種の製品 ZIP のみに限定する」というプロジェクト方針を尊重し、チェックサム一覧を GitHub Release 本文へ埋め込むとともに CI アーティファクト `release-verification` として保持している。署名・公証シークレット未設定時は既定で公開リリースを失敗させ、検証ビルド用途のみ `allow_unsigned=true` で明示オプトイン可能とした。
   - Windows / macOS 専用スクリプト（`build-windows.ps1`・`build-macos.sh`・`build-qtkeychain-*`）および CI ワークフローはローカル Linux 環境で静的検証（`bash -n`・YAML パース・SHA-256 照合）を実施しており、ネイティブランナーでの実機動作は次回 CI / リリース実行時に確認する。

### 6.3 ビルド・テスト検証結果

- **C++17 / Qt6 Release ビルド**（`cmake -B build -S . -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DENABLE_WERROR=ON` → `cmake --build build --parallel`）: 全ターゲット 0 エラー・0 警告。
- **ELF バイナリ堅牢化検証**（`readelf -l -d -n`）: `build/ShogiBoardQ`・`build/shogiboardq-cli`・`build/Hayanagi/hayanagi` すべてで Full RELRO（`GNU_RELRO` + `BIND_NOW`）・PIE・NX（`GNU_STACK RW`）・CET（`IBT, SHSTK`）を確認、`build/shogiboardq-peer` で Full RELRO・PIE・NX を確認。
- **翻訳ファイル**（`resources/translations/ShogiBoardQ_{ja_JP,en,zh_CN,zh_TW}.ts`）: `update_translations` で更新し新規 `tr()` 2 件（`CsaClient` / `CsaGameCoordinator`）を 4 言語すべてに翻訳済み（全 2,916 件 finished・unfinished 0、`tst_translation_files` 13/13 合格）。
- **Rust ワークスペース**:
  - `cargo clippy --locked --workspace --all-targets -- -D warnings`: 警告ゼロ。
  - `cargo test --locked --workspace`: 全 164 テスト合格（`sbq-peer-sandbox` 3・`sbq-protocol` 25+5・`shogiboardq-peer` 単体 108・IPC 結合 21・`selftest` 2）。
- **Hayanagi サブモジュール**: スタンドアロン Release ビルド警告ゼロ、CTest 全 7/7 スイート合格（`hayanagi_tests`・`hayanagi_book_tests`・`hayanagi_match_book_tests`・`hayanagi_diagnose_book_tests`・`hayanagi_search_regressions`・`hayanagi_compare_books_tests`・`hayanagi_package_release_tests`）。
- **Python MCP テストスイート**（`mcp/tests/` / `tst_mcp_python`）: 254 passed, 26 skipped, 0 failed（`test_security.py` 新規 4 件追加を含む全 36/36 合格。26 skipped は外部 CSA サーバー環境変数未設定時の条件付きテスト）。
- **CTest 全件**（`ctest --test-dir build --output-on-failure`）: 全 166 スイート合格（並列実行で 159/166 合格、修正・再実行により残り 7 スイート `tst_app_game_session`・`tst_joseki_book`・`tst_joseki_tree`・`tst_automation_security`・`tst_position_collection_file`・`tst_tsumeshogi_retrograde`・`tst_mcp_python` もすべて合格確認済み）。
- **静的・構造整合チェック**: `tst_structural_kpi`（16/16 合格）・`tst_layer_dependencies` 合格・`scripts/check-include-counts.sh` 合格・`scripts/update-test-summary.sh --build-dir build --check` 合格・`python3 scripts/rust_licenses.py --check --offline` 合格・全 13 本のシェルスクリプト/PKGBUILD `bash -n` 合格・全ワークフロー YAML 構文確認合格。
