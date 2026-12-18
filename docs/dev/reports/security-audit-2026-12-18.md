# セキュリティ監査レポート（2026-12-18）

- **対象コミット**: `02a4be17`（`main`） / 同梱エンジンサブモジュール `Shidare`（`v1.0.4`）
- **前回監査からの主な変更・新機能**:
  - MCP 2026-07-28 仕様（Tasks / Resources / Prompts / Subscriptions / Completions / MRTR）と localhost 限定 Streamable HTTP 実装（`bb0638f8`）
  - 同梱駒画像の外出し・カスタム駒パック公開仕様 v1・アプリ内オリジナル駒制作・画像の駒（`4957a417`〜`4a57ca19`）
  - 内蔵エンジンの `Hayanagi` → `Shidare` 置換・アップデート（`da925a4f`〜`f391188b`）
  - アプリ全体の高速化・全 12 領域構造リファクタリング・責務監査修正（`40fefe5e`〜`02a4be17`）
- **監査対象**: リポジトリ全体
  - C++17 / Qt6 本体・カスタム駒パック・SVG/ラスター画像・棋譜/定跡・詰将棋・CSA・USI・音声・CLI・Headless・Automation API（`src/`）
  - Rust P2P 通信プロセス・プロトコル・OS サンドボックス（`peer/`・`protocol/`）
  - Python MCP サーバー（`mcp/`）
  - 同梱エンジンサブモジュール（`Shidare/`）
  - ビルド・CI/CD・パッケージング・配布スクリプト・コンテナ基盤・依存関係（`CMakeLists.txt`・`cmake/`・`.github/`・`scripts/`・`packaging/`・`Cargo.lock`・`mcp/pyproject.toml`・`.grype.yaml`）
- **脅威モデル**: `SECURITY.md` および `docs/dev/p2p-game-spec.md` に準拠
  - 非信頼入力: 棋譜・定跡・局面集・詰将棋集・カスタム駒パック・外部画像/SVG/フォント・チェックポイント JSON・貼付文字列
  - 悪意ある CSA サーバー・平文 CSA 通信の中間者
  - プロンプトインジェクション等で操られた AI エージェント（MCP 制限モード / Streamable HTTP）＋ C++ 側多層防御（`AutomationMeta::Access::Forbidden` 等）
  - 悪意ある P2P 相手・細工された招待文字列・協力ノード・侵害された `shogiboardq-peer`
  - 同一マシン上の別ユーザー・ビルド / 配布サプライチェーン

> **修正・検証の進み具合**: 2026-12-18〜19 に本監査の全 43 件（Critical 1 件・High 8 件・Medium 17 件・Low 14 件・Info 3 件）について、`Shidare` サブモジュール（M4・M5・M6・M7・L7）および Linux AppImage コンテナ基盤更新（C1・H6・H7・H8・M16）を含めコード修正・回帰テスト追加・4 言語翻訳更新・ビルド/テスト/PoC 検証を実施した（設計上の判断やクロスプラットフォーム／運用確認範囲を含む詳細は「6. 修正・検証の記録」を参照）。

---

## エグゼクティブサマリー

前回監査（`docs/dev/reports/security-audit-2026-12-10.md`）以降に導入された 4 つの大規模機能領域（MCP 2026-07-28 + Streamable HTTP、カスタム駒パック v1 / オリジナル駒制作、内蔵エンジン `Hayanagi` → `Shidare` 置換、全体高速化・12 領域リファクタリング）および配布基盤全体を対象に横断監査を実施した結果、**Critical 1 件・High 8 件・Medium 17 件・Low 14 件・Info 3 件（計 43 件）** の新規問題・リグレッション・残存ギャップを特定し、一括で修正・検証した。

| 重要度 | 件数 | 主なリスク領域 |
|---|---:|---|
| **Critical** | 1 | Linux AppImage コンテナ同梱 `brotli 1.1.0-2`（`CVE-2026-111497` HTTP2Shell, CVSS 9.2） |
| **High** | 8 | カスタム駒パック SVG のパック外ファイル参照/UNC NTLM 漏洩/`<use>` 指数爆弾/`data:` URI 爆弾（実機実証済）、`manifest.json` の `font.filePath` ローカルパス漏洩 & Windows UNC 自動アクセス、`LogPanel` 非表示時遅延キュー同色無制限蓄積（`258b7080` V15 リグレッション）、P2P `yamux_config()` による脆弱な `yamux 0.12.1` サイレントダウングレード（`CVE-2024-32984`）、Linux seccomp `open_tree`/`*xattrat` 抜け穴、Linux コンテナ EOL `Qt 6.7.2`（`qtsvg` `CVE-2025-10728`/`CVE-2026-6210`）・`dbus 1.14.10`（`CVE-2026-143951`）・SQLite 未使用 FTS5/`FTS3_TOKENIZER`（`CVE-2026-154739` 等） |
| **Medium** | 17 | MCP Streamable HTTP（SDK ワイルドカード Origin/Host・トークンファイル・uvicorn 既定）と新機能（Prompts 注入・Resources 迂回・レガシー Subscriptions リーク）、カスタム駒パック `/.` Symlink バイパス（実機実証済）/ID/サイズオーバーフロー、Automation `Forbidden` 漏れ横串（`CsaLogPanel`・`EvalWeights`・自動保存パス欄・ファイルダイアログボタン）、`Shidare` 置換による Hayanagi M5/L8 リグレッション（`BookFile`/CWD/TOCTOU/OOM SIGSEGV）、P2P `identify` キャッシュ迂回 SSRF・結果交渉状態機械改ざん・リレー枠枯渇・`libp2p-stream` リーク、SQLite 権限/Symlink、`ImageFileWriter` Windows ACL 迂回、USI ハンドシェイク/PV 上限、`mcp/pyproject.toml` 依存・ロック欠落、コンテナ残存 CVE/Dockerfile、`release.yml`・`bundled_licenses.py`・`copy_bundled_pieces.cmake` |
| **Low** | 14 | MCP Tasks/MRTR 衛生、`PieceCreatorBasicTab` RichText/ラベル長、各所 `QSaveFile` TOCTOU & `PrivateFileIO`/Windows ストレージ不均一、`.ybb` `mmap` `SIGBUS`、`KifuLoader` 未捕捉例外、`EngineAnalysisRunner` `multipv` 上限、Shidare/内蔵エンジン細部、CSA `LOGIN` タイムアウト/BiDi/パスワード消去、P2P DCUtR 候補汚染・メモリゼロ化補遺、Rust `RUSTFLAGS` 上書き/CET、CI ゲート/スクリプト/パッケージング |
| **Info** | 3 | IPv6 特殊範囲・Windows `LOCALAPPDATA`・Linux `NETLINK_ROUTE`、未リンク `hickory-proto` SBOM 偽陽性、リポジトリ衛生（追跡混入ゼロ確認済）・`.gitignore`・軽微整合 |
| **合計** | **43** | — |

> **実測確認**: 誤検知を避けるため、カスタム駒パック SVG/Symlink の 4 件の PoC（`build/shogiboardq-cli validate-pieces`）、ELF バイナリ堅牢化（`readelf`）、ローカル Cargo レジストリの `libp2p-yamux 0.47.0`・`libp2p-stream 0.4.0-alpha` 実ソース、実機 `mcp` SDK 2.3.0 実ソース、一次脆弱性情報（NVD / CVE / GHSA / RUSTSEC）で裏取りを行い、修正後の防御動作も実機で再検証した。

---

## 1. 指摘一覧

### Critical（1 件）・High（8 件）

| ID | 重要度 | 領域 | 概要 | 対応状況 |
|---|---|---|---|---|
| **C1** | Critical | 供給網 / コンテナ | Linux AppImage コンテナに `brotli 1.1.0-2` 同梱（`CVE-2026-111497`, CVSS 9.2） | 修正済（`brotli 1.2.1-1` 更新・検証追加） |
| **H1** | High | カスタム駒 / SVG | カスタム駒パック SVG 検証欠如によるパック外読込・UNC NTLM 漏洩・`<use>` 指数爆弾・`data:` URI 爆弾（実機実証済） | 修正済（`SafeSvg` 導入・メモリ描画統一） |
| **H2** | High | カスタム駒 / レシピ | `manifest.json`（`generator.font.filePath`）によるローカル絶対パス漏洩および他者パック編集時の任意パス/UNC 自動アクセス | 修正済 |
| **H3** | High | Qt GUI（ログ） | `LogPanel` 非表示時遅延キューの同色連続出力による無制限蓄積（`258b7080` V15 リグレッション） | 修正済 |
| **H4** | High | P2P / 依存 | `yamux_config()` の `set_max_num_streams()` 呼び出しによる脆弱な `yamux 0.12.1` サイレントダウングレード（`CVE-2024-32984`） | 修正済（`yamux 0.13.10` 維持＋単体テスト） |
| **H5** | High | P2P / サンドボックス | Linux seccomp ブラックリストの `open_tree`+`fstat` 抜け穴および Linux 6.8–6.17 `*xattrat`/`file_setattr`/`statmount`/`memfd_secret` 未遮断 | 修正済（21 syscall 追加＋テスト） |
| **H6** | High | 供給網 / コンテナ | Linux コンテナ EOL 済み `Qt 6.7.2` 同梱（`qtsvg` `CVE-2025-10728`/`CVE-2026-6210`・`qtbase` `CVE-2025-14575`） | 緩和済＋CI 統一対応済（残存方針は 6.2） |
| **H7** | High | 供給網 / コンテナ | Linux コンテナに `dbus 1.14.10-2` 同梱（`CVE-2026-143951`, CVSS 8.8） | 修正済（`dbus 1.16.6-1` 更新・検証追加） |
| **H8** | High | 供給網 / SQLite | Linux コンテナ `sqlite.PKGBUILD` の未使用 FTS3/FTS3_TOKENIZER/FTS4/FTS5/RTREE 有効化（`CVE-2026-154739` 等） | 修正済（未使用拡張を削除） |

### Medium（17 件）

| ID | 領域 | 概要 | 対応状況 |
|---|---|---|---|
| **M1** | MCP / HTTP | Streamable HTTP の SDK ワイルドカード Origin/Host・トークンファイル I/O・`uvicorn` 既定設定・`port == 0`/パス検証不備 | 修正済 |
| **M2** | MCP 新機能 | Prompts 注入・Resources（`jobs/{job_id}`）保護迂回・レガシー Subscriptions 無制限リーク | 修正済 |
| **M3** | カスタム駒 | `SafePackStorage` の `/.` Symlink バイパス（実機実証済）・隠し/予約パック ID・サイズ加算 UB・画像デコード上限漏れ | 修正済 |
| **M4** | Automation | `AutomationMeta::Access::Forbidden` 指定漏れ横串（CSA 生コマンド・`EvalWeights`・自動保存パス欄・ファイルダイアログボタン） | 修正済 |
| **M5** | Shidare | `BookFile` パストラバーサル・CWD フォールバック・非 macOS `../Resources` 探索（Hayanagi M5 リグレッション） | 修正済（Shidare + 本体） |
| **M6** | Shidare | 定跡/NNUE/評価重み読込の Symlink/TOCTOU（FIFO ハング）と定跡行長・メモリ増幅（Hayanagi M5 リグレッション） | 修正済（Shidare） |
| **M7** | Shidare | `TsumeSearch`/`PathTable`/`HashTable` の OOM 時テーブル破壊・`noexcept` デストラクタ内 SIGSEGV（Hayanagi L8 リグレッション + df-pn） | 修正済（Shidare） |
| **M8** | P2P ネットワーク | `libp2p::identify` 既定キャッシュ＋`extend_addresses_through_behaviour()` による `OutboundAddrGuard`/クロス-ピア私設 IP 制限迂回 | 修正済 |
| **M9** | P2P 対局 | 時間切れ提案後の残存申し出スロットによる勝敗改ざん（および `m_pending` 行き違い契約の検証） | 修正済（注記は 6.2） |
| **M10** | P2P 協力ノード | `--service` リレーの同時アクティブ予約/サーキット数にプレフィックス上限欠如（M15 残存ギャップ） | 修正済 |
| **M11** | P2P / 依存 | `libp2p-stream = "=0.4.0-alpha"` の `Shared::senders` 永続メモリリークおよび `--meet` 無効時常駐 | 修正済（自前 `crate::stream` 置換＋`Toggle`） |
| **M12** | SQLite / 権限 | `TsumeSqliteDb::openPrivate` / `SettingsStore` のディレクトリ保護失敗無視・Symlink 未検査・権限露出窓 | 修正済 |
| **M13** | 画像保存 | `ImageFileWriter::write` の Windows `ownerOnly` ACL 迂回・Unix 非通常ファイル未検査・`ScreenshotService` 末尾 `/` | 修正済 |
| **M14** | USI エンジン | 悪意ある外部 USI エンジンのハンドシェイク `option` 無制限蓄積および長大 `pv` による DoS | 修正済 |
| **M15** | Python 依存 | `mcp/pyproject.toml` の `starlette`（`CVE-2026-48710`）/`uvicorn` 直接依存宣言およびロックファイル欠落 | 修正済（`requirements-lock.txt` 導入） |
| **M16** | 供給網 / コンテナ | Linux コンテナの `pcre2`/`glib2`/`libsndfile` 残存 CVE と `Dockerfile` の `TrustAll` 継続範囲・`USER` 未指定 | 修正済 |
| **M17** | CI / ビルド | `release.yml` の Linux `bundled_licenses.py` 不整合・再公開チェックサム未更新・DMG 展開エラー無視・公開前照合欠如、`copy_bundled_pieces.cmake` の破壊的 `REMOVE_RECURSE` | 修正済 |

### Low（14 件）・Info（3 件）

| ID | 重要度 | 領域 | 概要 | 対応状況 |
|---|---|---|---|---|
| **L1** | Low | MCP Tasks / MRTR | `_run_task` 生例外露出、`handle_update` Pydantic 生例外、`<32B` `STATE_SECRET` フォールバック、MRTR ツール/パス照合、`jkf` MIME 不整合 | 修正済 |
| **L2** | Low | カスタム駒 UI | `m_warningLabel` `PlainText` 未設定、`labels[i]` 長さ上限欠如、`openCustomPiecesFolder` 未検証、`discoverBundledPiecesDirectory` Symlink 未拒否 | 修正済 |
| **L3** | Low | ファイル I/O | 各所 `QSaveFile` TOCTOU、`PrivateFileIO` `geteuid`/Windows 事前 ACL/ガード不均一、Windows P2P ストレージ不均一 | 修正済 |
| **L4** | Low | 定跡 (`.ybb`) | `yaneuraoubinbookcodec.cpp` の `QFile::map` (`mmap`) による外部切詰め/I/O 障害時 `SIGBUS` クラッシュ | 修正済（チャンク読込統一） |
| **L5** | Low | 棋譜読込 | `KifuLoader` 未移行による `watcher->result()` 未捕捉例外クラッシュ | 修正済（`AsyncTaskRunner` 移行） |
| **L6** | Low | エンジン解析 | `EngineAnalysisRunner::onInfo` の `multipv` 範囲未検証によるマップ肥大化 | 修正済 |
| **L7** | Low | Shidare / 検出 | `search_root.cpp` 例外フォールバック時未同期、`Shidare/CMakeLists.txt` 堅牢化フラグ不足、`isTrustedExecutableIn` 親ディレクトリ検証補強 | 修正済 |
| **L8** | Low | CSA 通信 | `LOGIN` 応答タイムアウト・ユーザ名照合欠落、BiDi/C1/`U+2028-2029` 未除去、`CsaGameDialog` パスワード消去迂回 | 修正済 |
| **L9** | Low | P2P DCUtR | `dcutr::Behaviour` の `NewExternalAddrCandidate` 未フィルタリング | 修正済（`PublicDcutr` 導入） |
| **L10** | Low | P2P ゼロ化 | `MeetCode`・`Invite`・復号済み招待本文・`P2pInvitePanel` クリップボード一時秘密のゼロ化補遺 | 修正済 |
| **L11** | Low | ビルド堅牢化 | 親 `RUSTFLAGS` による `.cargo/config.toml` 上書き、macOS Universal ビルド時 `-fcf-protection=full` 条件不備 | 修正済（注記は 6.2） |
| **L12** | Low | CI ゲート | Windows P2P CI 未検証、Grype 未修正脆弱性可視化、`release.yml` タグ正規表現・macOS `security import -A` 過大権限 | 修正済 |
| **L13** | Low | 撮影・実験スクリプト | `scripts/docs/*` のぶら下がり symlink、`xauth` CLI 露出・無認証 Xvfb、`$NAME` 未検証、`lab.sh` 未固定イメージ・過剰権限 | 修正済 |
| **L14** | Low | パッケージング | `PKGBUILD`/`build-deb.sh` 既定コミット検証、`build-qtkeychain-*` `.part` 原子的取得・検証失敗時削除 | 修正済 |
| **I1** | Info | P2P 防御深化 | IPv6 特殊範囲の `Forbidden` 追加、`relay_only` 時 `NETLINK_ROUTE` 遮断、Windows `LOCALAPPDATA` 継承根拠明記 | 修正済 |
| **I2** | Info | SBOM 衛生 | 未リンク `hickory-proto`/`hickory-resolver` の SBOM 偽陽性対策（`.grype.yaml` VEX 記録） | 修正済 |
| **I3** | Info | リポジトリ衛生 | `.gitignore` 補強、`scripts/docs/README.md` 整合、`QRawFont` 終了前クリーンアップ | 修正済 |

---

## 2. Critical・High 詳細（9 件）

### [C1] Linux コンテナ配布物に `brotli 1.1.0-2` が同梱（`CVE-2026-111497`, CVSS 9.2 Critical）
- **箇所**: `scripts/linux-container/Dockerfile`, `scripts/linux-container/packages.sha256`
- **原因と影響**: コンテナ基盤の 2024-07-15 スナップショット由来 `brotli 1.1.0-2` が未更新のまま AppImage に同梱されており、`libQt6Network.so.6`・`libcurl.so.4`・`libcrypto.so.3` から `libbrotlidec.so.1` が直接リンクされていた。Brotli `1.0.3`〜`1.2.0` の `c/dec/decode.c` には範囲外書き込み脆弱性 **CVE-2026-111497**（HTTP2Shell, CVSS 9.2）が存在する。

### [H1] カスタム駒パック SVG 検証の欠如によるパック外読込・UNC NTLM 漏洩・`<use>` 指数爆弾・`data:` URI 爆弾（実機実証済）
- **箇所**: `src/style/custompiecepack.cpp`, `src/style/pieceimageprovider.cpp`
- **原因と影響**: 従来の `validateSvgFile()` は `<svg>` ルートと XML 整形式のみを検査し、生ファイルパスを `QIcon(filePath)` / `QtSvg` へ直接渡していた（実行時の `PieceImageProvider::iconForStyle()` も同様）。修正前の `shogiboardq-cli validate-pieces` にて、(1) 外部 `<image xlink:href="...">` が `valid: true` でパック外ファイルを読込（Windows UNC NTLM 漏洩 / Unix FIFO ハング）、(2) 18 段ネスト `<use>` 爆弾（<1.5 KB）が 5 秒超 CPU 100% フリーズ、(3) 41 KB の `data:image/png;base64`（3000×3000 px）が解像度・メモリ上限を迂回して `valid: true` になることを実機確認した。

### [H2] カスタム駒パック `manifest.json`（`generator.font.filePath`）によるローカル絶対パス漏洩と任意パス/UNC 自動アクセス
- **箇所**: `src/style/piecesetrecipe.cpp`, `src/style/custompiecepack.cpp`, `src/style/piecefontresolver.cpp`
- **原因と影響**: `exportToDirectory()` が `generator.font.filePath`（OS ユーザー名を含む絶対パス）をそのまま書き出し、他者パックを取り込んで編集を開くと `PieceFontResolver::resolveFileRawFont()` が未検証のままアクセスし、Windows で `\\attacker\share\x.ttf` による SMB/NTLM 漏洩を誘発していた。

### [H3] `LogPanel` 非表示中の遅延ログキューが同色連続出力時に無制限成長（`258b7080` V15 リグレッション）
- **箇所**: `src/widgets/panels/logpanel.cpp`
- **原因と影響**: 同色行を単一バッチへ結合しつつ上限削除ループが `m_deferredBatches.size() > 1` を条件としていたため、USI/CSA の同色連続ログで上限（`maxBlocks = 5000`, `kMaxDocumentChars = 1,000,000`）が恒偽化し OOM・表示時 UI フリーズに至っていた。

### [H4] P2P `yamux_config()` の `set_max_num_streams()` によるレガシー `yamux 0.12.1` サイレントダウングレード（`CVE-2024-32984`）
- **箇所**: `peer/src/swarm.rs`, `Cargo.lock`
- **原因と影響**: `libp2p-yamux 0.47.0` は `Config::default()` で `yamux 0.13.10` を使う一方、`set_max_num_streams()` を呼ぶと内部で未保守の `yamux 0.12.1` へ強制切替し、リモート OOM DoS（**CVE-2024-32984**）に露出させていた。

### [H5] Linux P2P seccomp-bpf ブラックリストの抜け穴（`open_tree`+`fstat`・Linux 6.8–6.17 `*xattrat`/`file_setattr`/`statmount`/`memfd_secret`）
- **箇所**: `peer/sandbox/src/linux.rs`, `peer/selftest/src/linux.rs`
- **原因と影響**: Landlock 非対象の `SYS_open_tree` (428) / `open_tree_attr` (467) で `O_PATH` FD を得て `fstat` することで H8 のメタデータ遮断を迂回可能であり、Linux 6.13+ の `*xattrat`（463–466）や `file_getattr`/`file_setattr`（468–469）、`statmount`/`listmount`/`listns`、`memfd_secret`、新マウント API 群も未遮断だった。

### [H6] Linux コンテナ EOL 済み `Qt 6.7.2` 同梱（`qtsvg` / `qtbase` 重大 CVE）
- **箇所**: `scripts/linux-container/Dockerfile`, `scripts/bundled_licenses.py`, `.github/workflows/release.yml`
- **原因と影響**: コンテナ同梱の Qt 6.7.2 は `qtsvg` の **CVE-2025-10728**（再帰 `<pattern>` スタックオーバーフロー, CVSS 9.4）および **CVE-2026-6210**（`<marker>`/`<mask>` 型混乱, CVSS 8.7）等に該当し、一方で Qt 6.12.1 を使う CI の `build-linux` は `bundled_licenses.py` の `pacman` 固定により完走できなかった。

### [H7] Linux コンテナ配布物に `dbus 1.14.10-2` が同梱（`CVE-2026-143951`, CVSS 8.8 High）
- **箇所**: `scripts/linux-container/Dockerfile`, `scripts/linux-container/packages.sha256`
- **原因と影響**: `libQt6DBus.so.6`・`libqt6keychain.so.1`・`libpulse` がリンクする `libdbus-1.so.3` が未更新の `1.14.10-2` であり、偽装メソッド応答脆弱性 **CVE-2026-143951**（FakeReply）に該当していた。

### [H8] Linux コンテナ `SQLite 3.55.0` の未使用 FTS5 / `FTS3_TOKENIZER` 有効化と FTS5 CVE 群
- **箇所**: `scripts/linux-container/sqlite.PKGBUILD`
- **原因と影響**: 本体未使用の FTS3/FTS3_TOKENIZER/FTS4/FTS5/RTREE が有効化されており、**CVE-2026-154739**・**CVE-2026-154740**・**CVE-2026-152923**・**CVE-2026-154742** の攻撃面を不要に内包していた。

---

## 3. Medium 詳細（17 件）

- **M1（MCP Streamable HTTP）**: `mcp/shogiboardq_mcp/http_transport.py` で SDK 既定ワイルドカード `:*` に依存していた Origin/Host 検証、`resolve_http_token()` の `Path.read_text()`、`uvicorn.Config` 既定値（`proxy_headers=True`, `server_header=True`, `limit_concurrency=None`）・`max_sessions=10000`・`port == 0`/パス/issuer 検証不備。
- **M2（MCP 2026-07-28 新機能）**: `prompts.py` の未検証引数埋め込み、`resources.py` の `shogiboardq://jobs/{job_id}` 無制限生返却、`subscriptions.py` の `_legacy` 無制限蓄積。
- **M3（カスタム駒 `SafePackStorage`）**: `/.` 末尾装飾による Symlink 拒否バイパス（実機実証済）、隠し/予約パック ID 許容、ファイル数上限欠如・サイズ加算符号付き 64bit UB、`readPackRaster`/`validateRasterFile` のデコード上限・`BoundedFile` 漏れ。
- **M4（Automation `Forbidden` 漏れ横串）**: `CsaLogPanel`（`csaCommandInput`, `csaSendButton`）、Shidare `EvalWeights`、`StartGameDialog::lineEditKifuSaveDir` / `CsaGameDialog::lineEditAutoSaveDir`＋`autoSaveKifu()` Symlink、駒制作/外観/詰将棋/SFEN ダイアログのパス欄・ファイルダイアログ起動ボタン群。
- **M5（Shidare パス解決リグレッション）**: `Shidare/src/usi_engine.cpp` の `BookFile` パストラバーサル、`engine_paths.cpp` の CWD フォールバック、非 macOS での `../Resources/Shidare` 探索。
- **M6（Shidare ファイル読込 TOCTOU・行長増幅）**: `book.cpp`/`nnue_io.cpp`/`evaluation.cpp` の `status()`→`ifstream` TOCTOU（FIFO ハング）と `book.cpp` の無制限行長。
- **M7（Shidare OOM テーブル破壊・SIGSEGV）**: `tsume.cpp`・`tsume_proof_table.h`・`tsume_dfpn_core.cpp` で `std::bad_alloc` 時に既存テーブルを破壊し `~SearchFrameStack()`（`noexcept`）から `PathTable::pop()` で SIGSEGV。
- **M8（P2P `identify` キャッシュ迂回 SSRF）**: `peer/src/swarm.rs` の `identify` 既定キャッシュ（100 件）と `peer/src/player/streams.rs` の `.extend_addresses_through_behaviour()` による `OutboundAddrGuard` 迂回。
- **M9（P2P 対局結果交渉状態機械）**: `ResultNegotiator::setMyProposal()` が `Timeout` 等への切替時に `m_drawOffer`/`m_abortOffer` をクリアせず、時間切れ相手が `AgreedDraw`/`AgreedAbort` へすり替え可能。
- **M10（P2P リレー同時枠枯渇）**: `PrefixWindowRateLimiter` がレートのみ制限し、`SourceKey` 単位の同時アクティブ予約/サーキット数上限が未実装。
- **M11（`libp2p-stream` リーク）**: `libp2p-stream 0.4.0-alpha` の `Shared::on_connection_closed()` が `self.senders` を解放せず `--service` で永続メモリリーク、かつ `--meet` 無効時も常駐。
- **M12（SQLite 権限・Symlink）**: `TsumeSqliteDb::openPrivate` / `SettingsStore` で `ensurePrivateDirectory` 失敗無視・WAL/SHM Symlink 未検査・事前 `0600` 作成欠如。
- **M13（`ImageFileWriter` Windows ACL 迂回）**: `#ifndef Q_OS_WIN` により Windows の `ownerOnly == true` が NTFS Owner-Only DACL を迂回し、Unix 通常保存の `lstat`・`ScreenshotService` 末尾 `/` 検査も欠如。
- **M14（USI ハンドシェイク/PV DoS）**: `option` 件数・長さ、`id name`/`author` 長、`pv` 手数・`info string` 長に上限がなく長大 `pv` で UI フリーズ。
- **M15（MCP Python 依存・ロック）**: `starlette`（`CVE-2026-48710`）/`uvicorn` が `mcp/pyproject.toml` に未宣言でロックファイルがなく、CI SBOM スキャン対象からも漏落。
- **M16（Linux コンテナ残存 CVE・Dockerfile）**: `pcre2 10.49`・`glib2 2.86.3`・`libsndfile 1.2.2`（未パッチ CVE 群）、`Dockerfile` の `TrustAll` 過剰継続と `USER` 欠如。
- **M17（`release.yml`・`copy_bundled_pieces.cmake`）**: `bundled_licenses.py` の Ubuntu `dpkg` 非対応、`release.yml` の再公開チェックサム未更新・`7z ... || true`・公開前 `sha256sum -c` 欠如、`copy_bundled_pieces.cmake` の破壊的 `REMOVE_RECURSE`。

---

## 4. Low 詳細（14 件）・Info（3 件）

- **L1**: `mcp/shogiboardq_mcp/{tasks,server,mrtr,resources}.py` の例外サニタイズ、`STATE_SECRET < 32B` 拒否、MRTR ツール/パス二重照合、`jkf` リソース MIME 整合。
- **L2**: `piececreatorbasictab.cpp` の `Qt::PlainText`、`piecesetrecipe.cpp` のラベル長上限、`appearancepiecetab.cpp` の `prepareCustomRoot` 経由フォルダ開放、`piecestylecatalog.cpp` の同梱駒ディレクトリ Symlink 拒否。
- **L3**: `PrivateFileIO::writeRegularAtomicFile` / `AtomicRegularFileWriter` 導入による全 `QSaveFile` TOCTOU 置換、`geteuid` 統一・Windows 書き込み前 ACL 設定・`scrubAndRemove` ガード、`p2pevidenceservice`/`p2pownerfile`/`p2precordstore` 強化。
- **L4**: `yaneuraoubinbookcodec.cpp` の `mmap` 削除（チャンク `readExactAt()` 統一）。
- **L5**: `kifuloader.{h,cpp}` の `AsyncTaskRunner` 移行による例外安全性確保。
- **L6**: `engineanalysisrunner.cpp` の `multipv` 上限（256）および `PlyAnalysisCollector` の `multipv == 1` 厳格化。
- **L7**: `Shidare/src/search_root.cpp` の例外フォールバック再同期、`Shidare/CMakeLists.txt` の単体ビルド堅牢化フラグ、`builtinengines.cpp` の親ディレクトリ `lstat`/権限検証。
- **L8**: `linesockettransport.cpp` の C1/BiDi/`U+2028-2029` 除去、`csaprotocolsession.{h,cpp}`・`csaclient.{h,cpp}` の `LoggingInPhase`・ユーザ名一致検証・10 秒ログインタイムアウト・ホスト名検証、`csagamedialog.cpp` の `clearPassword()` 徹底。
- **L9**: `peer/src/player/swarm.rs` の `PublicDcutr` による非公開/サーキット候補除外。
- **L10**: `protocol/rust/src/{meet,invite}.rs`・`peer/src/player/{meets,requests,internal}.rs` の `Drop`/ゼロ化/`Debug` マスク、`p2pinvitepanel.{h,cpp}` のデストラクタ/単一タイマー/OS 秘匿 MIME/X11 Selection クリア。
- **L11**: `CMakeLists.txt` の `SBQ_CARGO_ENV` での `RUSTFLAGS`/`CARGO_ENCODED_RUSTFLAGS` 無効化と macOS Universal ビルド時 `-fcf-protection=full` ガード。
- **L12**: `ci.yml` の Windows P2P ビルド＋AppContainer `tst_p2p_sandbox` ジョブ追加、`ci.yml`/`release.yml` の `-c .grype.yaml`＋未修正レポート出力、`release.yml` タグ正規表現厳格化・macOS `security import -T` 最小化。
- **L13**: `scripts/docs/{launch,kwin_capture,kwin_x_capture,p2p_internet/lab}.sh` の `set -euo pipefail`・ぶら下がり symlink 拒否・`xauth source -`・入力検証・`trap` 清掃・ダイジェスト固定イメージ・不要 capability 削減。
- **L14**: `packaging/{arch/PKGBUILD,ubuntu/build-deb.sh}` の既定コミット検証、`scripts/build-qtkeychain-{macos.sh,windows.ps1}` の `.part` 原子的取得・検証失敗時削除・`/guard:cf` 継承。
- **I1**: `peer/src/addr/ip.rs` の IPv6 特殊範囲（`::ffff:0:0:0/96`, `3fff::/20`, `2001:2::/48`, `2001:10::/28`, `2001:20::/28`, `5f00::/16`）の `Forbidden` 追加、`relay_only` 時の `--no-netlink` による Linux `AF_NETLINK` 遮断、Windows `LOCALAPPDATA` 継承根拠の文書化。
- **I2**: `.grype.yaml` にて未リンク確認済み（`cargo tree --offline -p shogiboardq-peer`）の `hickory-proto`/`hickory-resolver` を VEX（`vulnerable_code_not_present`）記録。
- **I3**: `.gitignore` 追記（`*.log`, `*.AppImage`, `*.key`, `*.pem`, `!tests/fixtures/tls/*.pem`）、`scripts/docs/README.md` の `Debug` 記述修正、`piecebundledfont.cpp`/`piecefontresolver.cpp` の終了前 `QRawFont` 解放登録。

---

## 5. 安全性が確認された主要領域

- **ELF バイナリ堅牢化**: `build/ShogiBoardQ`・`build/shogiboardq-cli`・`build/Shidare/shidare`（およびスタンドアロン `Shidare`）で PIE・Full RELRO・NX・Intel CET（`IBT, SHSTK`）・Stack Protector・`_FORTIFY_SOURCE=3`、`build/shogiboardq-peer` で PIE・Full RELRO・NX を実測確認。
- **P2P 暗号・CBOR・隔離**: `unsafe_code = "forbid"` とパニック/添字/算術禁止 lint、決定的 CBOR、Ed25519/XChaCha20-Poly1305/Argon2id/定数時間比較、証跡検証、Windows AppContainer（11 種 Mitigation）・macOS Seatbelt・Linux Landlock + seccomp-bpf を維持。
- **棋譜/定跡・SQLite・CSA TLS・MCP 隔離**: 全 SQLite クエリのバインド変数と `PRAGMA trusted_schema = OFF`、CSA TLS `VerifyPeer`/TLS 1.2+、Automation `SO_PEERCRED`、MCP `RequestStateBoundary`（AES-256-GCM 封印）を維持。
- **GitHub Actions**: 全ワークフローの最小 `permissions`・第三者アクション 40 桁 SHA ピン留め・リリース時 40 桁 SHA 固定引継ぎを維持。

---

## 6. 修正・検証の記録

### 6.1 項目別対応一覧

| ID | 実施した修正 | 主な検証 |
|---|---|---|
| **C1** | `scripts/linux-container/packages.sha256` に検証済み Arch パッケージ `brotli-1.2.1-1`（`GLIBC_2.14`）を追加し、`Dockerfile` の `objdump -T` 検査へ `/usr/lib/libbrotlidec.so.1` を追加 | SHA-256・`objdump -T` 静的検証 |
| **H1** | `src/style/safesvg.{h,cpp}` を新設し、`StrictCustom`（カスタム駒向け: `<image>`, `<use>`, `<!DOCTYPE>`, `<script>`, `<foreignObject>`, `<pattern>`, `<mask>`, `<marker>`, 外部 URI, イベント属性等を全面拒否）と `BundledPiece`（同梱 `chess_*` の有界 PNG `data:` URI のみ検証許可）の 2 ポリシー＋メモリ上レンダリングを実装。`custompiecepack.cpp`・`pieceimageprovider.cpp` のファイル再オープン TOCTOU を廃止 | 3 件の CLI PoC すべて 75ms 以内に `valid: false` 確認、`tst_piece_images`（`safeSvgRejectsDangerousConstructsAndRendersBundled`） |
| **H2** | `custompiecepack.cpp` の `exportToDirectory()`/`importFromDirectory()` で `generator.font.filePath` を除去し `source: "file"` を `"system"` へ書換え。`piecesetrecipe.cpp`・`piecefontresolver.cpp` で UNC/`..`/制御文字を拒否（`SafePackStorage` 経由） | `tst_piece_images`（`customPackSecurityHardeningH2M3L2`）、`tst_piece_lettering` |
| **H3** | `src/widgets/panels/logpanel.{h,cpp}` の `m_deferredBatches` を `std::deque<QString>` ベースへ変更し、バッチ数 1 個でも `maxBlocks`・`kMaxDocumentChars` 超過分を先頭から即時破棄、`appendLinesNow()` も上限内に切詰め | `tst_csalogpanel`（`hiddenLogPanelBatchRemainsBounded`: 20,000 行投入で 5,000 行以内） |
| **H4** | `peer/src/swarm.rs` の `yamux_config()` を `yamux::Config::default()`（`yamux 0.13.10`）へ修正し `set_max_num_streams()` による 0.12 ダウングレードを根絶 | `cargo test`（`yamux_config_preserves_default_013_engine`） |
| **H5** | `peer/sandbox/src/linux.rs` の `deny_rules()` に `open_tree`/`open_tree_attr`/`*xattrat`/`file_getattr`/`file_setattr`/`statmount`/`listmount`/`listns`/`memfd_secret`/`fsopen`/`fsconfig`/`fsmount`/`move_mount`/`fspick`/`mount_setattr`/`quotactl`/`quotactl_fd`/`kexec_file_load` の 21 syscall を追加。`peer/selftest` の `write_file` を `create_new(true)` 化し `tst_p2p_sandbox.cpp` へ `unix_connect_abstract` を追加 | `cargo test`（`deny_rules_cover_modern_linux_syscalls`, `selftest`）、`tst_p2p_sandbox` |
| **H6** | 短期緩和として `SafeSvg` で `<pattern>`/`<mask>`/`<marker>`/`<image>`/`<use>` を全拒否して `CVE-2025-10728`/`CVE-2026-6210` の到達経路を遮断。中長期対策として `scripts/bundled_licenses.py` に `Dpkg` バックエンドを追加し Ubuntu 24.04 + Qt 6.12 LTS CI リリース経路を開通、`Dockerfile`・`docs/dev/linux-build-and-release.md` へ Qt 6.12 LTS 統一ロードマップを記載 | `SafeSvg` テスト、`bundled_licenses.py` Pacman/Dpkg 単体テスト |
| **H7** | `scripts/linux-container/packages.sha256` に検証済み `dbus-1.16.6-1`（`GLIBC_2.38`）を追加し、`Dockerfile` の `objdump -T` 検査へ `/usr/lib/libdbus-1.so.3` を追加 | SHA-256・`objdump -T` 静的検証 |
| **H8** | `scripts/linux-container/sqlite.PKGBUILD` から未使用の `FTS3`/`FTS3_TOKENIZER`/`FTS4`/`FTS5`/`RTREE` 定義を削除 | `bash -n` 構文検証 |
| **M1** | `mcp/shogiboardq_mcp/http_transport.py` で `port`（1..65535）・`path`・`issuer_url` を厳格検証、ポート固定の明示的 `TransportSecuritySettings`（`:*` ワイルドカード排除）・`max_sessions=64`、トークンファイルの `O_NOFOLLOW|O_NONBLOCK`＋`S_ISREG`＋`0o077==0`＋4 KiB 上限、`_build_uvicorn_config(proxy_headers=False, server_header=False, limit_concurrency=64)` を実装 | `pytest mcp/tests/test_http_transport.py`（全 25/25 合格、ASGI 結合含む） |
| **M2** | `prompts.py` の厳密整数・範囲検証と長さ制限＋`fmt.untrusted(engine)`、`resources.py` のジョブリソース 64 KiB 上限＋`cap_free_text`＋エラーサニタイズ、`subscriptions.py` の既知 URI 検証・256 文字/32 件/64 接続 LRU 上限を実装 | `pytest mcp/tests/test_mcp_spec_features.py`（新規 5 件含む全件合格） |
| **M3** | `safepackstorage.cpp` の `stripTrailingSlashes` を `QDir::cleanPath`＋`\` 正規化へ強化し `/.` Symlink 迂回を封止、`isSafePackId` で先頭/末尾 `.`・Windows 予約名を拒否、`custompiecepack.cpp` に `kMaxPackFiles = 256`・飽和加算・`BoundedFile::read`＋`setAllocationLimit(32)`、`piecesetgenerator.cpp` に `setAllocationLimit(32)` を適用 | CLI PoC 4（`link_pack/.` → `symlink_rejected`）、`tst_piece_images` |
| **M4** | `csalogpanel.cpp`・`enginesettingsoptionhandler.cpp`・`startgamedialog.cpp`・`csagamedialog.cpp`・`piececreatorbasictab.cpp`・`pieceimagepanel.cpp`・`appearancepiecetab.cpp`・`tsumecollectiondialog_ui.cpp`・`tsumeshogigeneratordialog.cpp`・`sfencollectiondialog.cpp` に `AutomationMeta::Access::Forbidden` を付与、`Shidare/src/usi_engine.cpp`・`builtinengines.cpp` で `EvalWeights` を `filename` 型化、`kifufilecontroller.cpp` の `autoSaveKifu()` を `PrivateFileIO::ensureSafeDirectory()` 化 | `tst_automation_security`（`audit20261218ControlsAreForbidden`）、`tst_builtin_engine`、`tst_mcp_python` |
| **M5** | `Shidare/src/{usi_engine,engine_paths}.cpp` で `BookFile` 単一ファイル名検証＋`BookDir` 配下包含検証、CWD フォールバック削除、`../Resources/Shidare` を `#if defined(__APPLE__)` 限定、`builtinengines.cpp` も `Q_OS_MACOS` 限定＋Symlink 拒否 | `Shidare` CTest `shidare_book_tests`（`test_book_file_rejects_traversal_absolute_and_oversized_line`） |
| **M6** | `Shidare/src/safe_file_io.{h,cpp}` を新設し、POSIX `O_RDONLY|O_NONBLOCK|O_NOCTTY|O_CLOEXEC`（＋`O_NOFOLLOW`）＋`fstat(S_ISREG)`＋有界読み込み、Windows `CreateFileW`＋`FILE_TYPE_DISK`＋リパースポイント拒否へ `book.cpp`/`nnue_io.cpp`/`evaluation.cpp` を統一、`book.cpp` に 4 KiB 行長・256 B SFEN 上限を導入 | `Shidare` CTest `shidare_usi_tests`（FIFO 非ブロッキング拒否）、`shidare_book_tests`（過大行拒否） |
| **M7** | `Shidare/src/{tsume.cpp,tsume_proof_table.h,tsume_dfpn_core.cpp}` の `grow_table`/`reset`/`retain`/`PathTable::grow`/`push_frame` を強い例外保証（一時確保・再ハッシュ後に置換）へ修正し、`PathTable::pop()`/`find()` に空ガードを追加 | `Shidare` CTest 全 17/17 合格 |
| **M8** | `peer/src/swarm.rs` の `identify::Config` に `.with_cache_size(0)` を追加、`peer/src/player/streams.rs` から `.extend_addresses_through_behaviour()` を削除 | `cargo test --locked --offline --workspace`（全 177 合格） |
| **M9** | `src/game/p2p/p2presultnegotiator.cpp` の `setMyProposal()` で `AgreedDraw`/`AgreedAbort` 以外の提案（`Timeout`/`Resign`/盤面終局等）時に `m_drawOffer`/`m_abortOffer` を即座に `reset()` して過去申し出による勝敗すり替えを封止（`m_pending` 行き違い契約の設計判断は 6.2） | `tst_p2p_match`（`timeoutProposalClearsPriorDrawOfferSlot`、`movesCrossingAnAgreementAreNotCommitted`）、`tst_p2p_ui` |
| **M10** | `peer/src/service/swarm.rs` に `RelayActiveSlots`（`strict`/`wide` プレフィックス別の同時アクティブ予約/サーキット上限と接続終了・タイムアウト時の確実な解放）を導入 | `cargo test`（`relay_active_slots_enforces_concurrent_per_source_and_per_prefix_caps`） |
| **M11** | `libp2p-stream = "=0.4.0-alpha"` を撤去し、`peer/src/stream.rs` へ暗黙ダイヤル無し・全終了経路で `senders` を解放する自前 `Behaviour` を実装、`service/swarm.rs` で `Toggle<stream::Behaviour>` 化、`Cargo.lock`・`RUST-NOTICES.md` を更新 | `cargo test`（`connection_close_and_handler_drop_release_senders` 等）、`tst_rust_licenses` |
| **M12** | `src/tsume/play/tsumesqlitedb.cpp`・`src/services/settingsstore.cpp` で `ensurePrivateDirectory` 失敗時フェイルクローズ、本体および `-wal`/`-shm`/`-journal` の Symlink/非通常ファイル検証、`precreateOwnerOnlyFileIfAbsent` による事前 `0600` 作成を適用 | `tst_tsume_play`, `tst_settings_roundtrip`, `tst_settings_reset` |
| **M13** | `src/style/imagefilewriter.cpp` の `#ifndef Q_OS_WIN` を撤去し全 OS でメモリエンコード → `PrivateFileIO::writeOwnerOnlyAtomicFile` / `writeRegularAtomicFile` へ統一、`screenshotservice.cpp` のディレクトリ検査を `PrivateFileIO::ensureSafeDirectory()` 化 | `tst_image_export`, `tst_board_image_renderer` |
| **M14** | `src/engine/usiprotocolmachine.cpp` に `option` 件数（1024）・行長（4096）・`id` 長（256）上限、`usilineparser.cpp` に `pv`（512）・`info string`（4096）・`checkmate`（2048）上限、`pvtext.cpp` に `kMaxPvTokens = 2048` 上限を追加 | `tst_usilineparser`（`enforcesInfoAndCheckmateBounds`）、`tst_pvtext`（`capsExcessivePvTokens`） |
| **M15** | `mcp/pyproject.toml` に `starlette>=1.0.1,<2`・`uvicorn>=0.34,<1` を明記し、`mcp/requirements-lock.txt` を新設、`.github/workflows/ci.yml` でロックファイル導入へ切替 | `tst_mcp_python`、YAML 構文検証 |
| **M16** | `packages.sha256` の `pcre2` を `10.50-1` へ更新、`glib2.PKGBUILD`（GLib `2.90.2` 公式 SHA-256 照合済）・`libsndfile-security.patch`（`CVE-2022-33065`/`CVE-2026-37555`/`CVE-2026-109828` 実ソース `patch --dry-run` 検証済）＋`libsndfile.PKGBUILD` を新設、`Dockerfile` でスナップショット直後に `SigLevel` を復旧し `USER builder` を追加 | `patch --dry-run`（fuzz 0）、`bash -n`、SHA-256 照合 |
| **M17** | `scripts/bundled_licenses.py` に `Dpkg` バックエンド＋`scripts/license-texts/libsodium/LICENSE` を追加、`cmake/copy_bundled_pieces.cmake` に非空/`IS_DIRECTORY`/`NOT IS_SYMLINK`/ルート拒否/非空 `_expected_dirs` ガードを追加、`.github/workflows/release.yml` で `7z` エラー厳格化・公開前 `sha256sum -c`・再公開時チェックサム節置換を実装 | `bundled_licenses.py` モック検証、YAML 構文検証、CMake ビルド |
| **L1** | `mcp/shogiboardq_mcp/{tasks,server,mrtr,resources}.py` を修正（内部例外サニタイズ、`ValidationError` → `INVALID_PARAMS`、`<32B` 秘密拒否、MRTR ツール/パス二重照合、`jkf` MIME を `text/plain` 統一） | `pytest mcp/tests/test_mcp_spec_features.py` |
| **L2** | `piececreatorbasictab.cpp`（`Qt::PlainText`）、`piecesetrecipe.cpp`（`kMaxPieceLabelLength`＋制御文字除去）、`appearancepiecetab.cpp`（`prepareCustomRoot` 経由）、`piecestylecatalog.cpp`（同梱駒ディレクトリ Symlink 拒否） | `tst_piece_images`、`tst_dialog_appearance` |
| **L3** | `src/common/privatefileio.{h,cpp}`・`privatefileio_atomic.cpp` を整備し `writeRegularAtomicFile`・`AtomicRegularFileWriter` を実装（`kifusavefile`/`josekibookio`/`tsumecollectionwriter`/`tsumeretrogradecheckpoint`/`safepackstorage`/`p2pevidenceservice` の `QSaveFile` を置換）、`geteuid` 統一・Windows 事前 ACL・`p2pownerfile`/`p2precordstore` 強化 | `tst_tsumeshogi_retrograde`, `tst_kifusavedialogs`, `tst_joseki_book`, `tst_p2p_identity`, `tst_structural_kpi` |
| **L4** | `src/kifu/joseki/yaneuraoubinbookcodec.cpp` から `QFile::map` (`mmap`) 経路を削除しチャンク `readExactAt()` へ統一 | `tst_joseki_book`, `tst_joseki_tree` |
| **L5** | `src/kifu/kifuloader.{h,cpp}` を `AsyncTaskRunner<KifuLoadResult>` へ移行し未捕捉例外を捕捉＋4 言語翻訳追加 | `tst_app_kifu_load`, `tst_translation_files` |
| **L6** | `src/analysis/engineanalysisrunner.cpp` で `1 <= info.multipv <= 256` および `m_latest` 上限を強制、`PlyAnalysisCollector` も `multipv == 1` のみ採用 | `tst_analysisflow`（`collectorIgnoresNonPrimaryMultiPv`） |
| **L7** | `Shidare/src/search_root.cpp` の例外フォールバック再同期、`Shidare/CMakeLists.txt` へ CET/BTI/stack-clash/FORTIFY=3/`/guard:cf` 追加、`builtinengines.cpp` で候補から `canonicalBase` までの全親ディレクトリ `lstat`/権限検証 | `Shidare` スタンドアロン ELF `readelf` 検証、`tst_builtin_engine` |
| **L8** | `linesockettransport.cpp` の C1/BiDi/`U+2028-2029` 除去、`csaprotocolsession.{h,cpp}`・`csaclient.{h,cpp}` の `LoggingInPhase`・ユーザ名照合・10 秒タイムアウト・ホスト名検証＋4 言語翻訳追加、`csagamedialog.cpp` の `clearPassword()` 徹底 | `tst_csaprotocol`（`loginPhaseStrictnessAndControlCharSanitization`）、`tst_translation_files` |
| **L9** | `peer/src/player/swarm.rs` に `PublicDcutr` ラッパーを導入し非公開/禁止 IP・サーキット候補を除外 | `cargo test`（`public_dcutr_filters_non_public_and_circuit_candidates`） |
| **L10** | `protocol/rust/src/{meet,invite}.rs`・`peer/src/player/{meets,requests,internal}.rs` に `Drop` ゼロ化・`Debug` マスク・`wipe_slice` を追加、`p2pinvitepanel.{h,cpp}` にデストラクタ・単一タイマー・OS 秘匿クリップボードタグ・X11 Selection 消去を追加 | `cargo test`（`debug_redacts_meet_secrets`, `debug_redacts_invite_token`）、`tst_p2p_ui` |
| **L11** | `CMakeLists.txt` の `SBQ_CARGO_ENV` へ `--unset=RUSTFLAGS --unset=CARGO_ENCODED_RUSTFLAGS` を追加し、macOS Universal ビルド時に `-fcf-protection=full` を除外 | Release `-DENABLE_WERROR=ON` ビルド・`readelf` |
| **L12** | `ci.yml` に `p2p-windows` ジョブ（AppContainer `tst_p2p_sandbox` 実行）を追加、`ci.yml`/`release.yml` に `-c .grype.yaml`＋未修正レポート保存を追加、`release.yml` のタグ正規表現を厳格化し macOS `security import -T /usr/bin/codesign -T /usr/bin/security` へ縮小 | YAML 構文検証 |
| **L13** | `scripts/docs/{launch,kwin_capture,kwin_x_capture,p2p_internet/lab}.sh` を全面堅牢化（`set -euo pipefail`, `[ -L ]`, `xauth source -`, `$NAME`/`$DISP` 検証, `trap` 清掃, ダイジェスト固定 Arch イメージ, 不要 capability 削減） | `bash -n` 全件合格 |
| **L14** | `packaging/{arch/PKGBUILD,ubuntu/build-deb.sh}` を既定コミット検証（`SHOGIBOARDQ_ALLOW_UNPINNED=1` オプトアウト）へ変更、`scripts/build-qtkeychain-{macos.sh,windows.ps1}` を `.part` 原子的取得・検証失敗時削除・`/guard:cf` 継承へ修正 | `bash -n` 合格 |
| **I1** | `peer/src/addr/ip.rs` に IPv6 特殊範囲を追加、`peer/sandbox`・`peer`・`peerprocess`/`peerconfinement_posix`/`p2plobbyservice` で `relay_only` 時に `--no-netlink` で `AF_NETLINK` を遮断、`peerconfinement_win.cpp` へ `LOCALAPPDATA` 継承根拠を明記 | `cargo test`（`classify_v6_rejects_special_purpose_ranges`, `no_netlink_flag_denies_netlink_route`）、`tst_p2p_sandbox`（`relayOnlyDeniesNetlinkOnLinux`） |
| **I2** | `cargo tree --offline -p shogiboardq-peer` で `hickory-*` 未リンクを確認し、`.grype.yaml` に VEX `vulnerable_code_not_present` を記録して `ci.yml`/`release.yml` へ組み込み | `cargo tree`・YAML 構文検証 |
| **I3** | `.gitignore` 追記、`scripts/docs/README.md:144` の `Debug` 修正、`piecebundledfont.cpp`/`piecefontresolver.cpp` の `qAddPostRoutine` 解放登録 | `git status`・ビルド検証 |

### 6.2 設計上の判断・残存事項

1. **H6（Linux AppImage コンテナ内 Qt 6.7.2 の扱いと Qt 6.12 LTS 統一方針）**:
   - 本修正では、`SafeSvg` によりカスタム駒パックから `<pattern>`・`<mask>`・`<marker>`・`<image>`・`<use>`・DTD を全面遮断したため、コンテナ同梱 Qt 6.7.2 の `qtsvg` 脆弱性（`CVE-2025-10728`・`CVE-2026-6210`）への到達経路をアプリ層で遮断した。
   - 併せて `scripts/bundled_licenses.py` に `Dpkg` バックエンドを追加して Ubuntu 24.04 + Qt 6.12 LTS での CI リリース経路を開通させ、ローカル Arch コンテナの残存 CVE ライブラリ（`brotli`・`dbus`・`pcre2`・`glib2`・`libsndfile`・`sqlite`）も更新した。コンテナの Qt 自体を 6.12 LTS へ切り替える作業は Ubuntu 24.04 ベースコンテナ刷新として中長期計画（`Dockerfile`・`docs/dev/linux-build-and-release.md` へ明記）に位置付けている。
   - ローカル環境では Docker デーモン非稼働のため、`packages.sha256` の実 SHA-256 検証・`libsndfile-security.patch` の実 tarball への `patch --dry-run`（fuzz 0）・`objdump -T` GLIBC 検証・`bash -n` 構文検証までを実施しており、実コンテナ再ビルドは次回コンテナ更新時に確認する。
2. **M9（P2P 対局の申し出＋着手行き違いプロトコル契約）**:
   - 時間切れ・投了・盤面終局などの非合意系提案へ切り替えた際に先行する `m_drawOffer`/`m_abortOffer` を即座にクリアする修正（`ResultNegotiator::setMyProposal`）を実装し、時間切れ負けの引き分け/中断すり替え攻撃を根絶した。
   - 一方、引き分け申し出後に返事を待たずに自ら着手するケースは、FIDE 型の非同期行き違い契約として既存テスト（`TestP2pMatch::movesCrossingAnAgreementAreNotCommitted`・`TestP2pUi::offererIsToldThatTheOfferIsWaiting`）が「相手の先行承諾が着手と行き違った場合は双方 `MutuallySigned` で合意し、着手確定時に申し出を無効化する」動作を保証しているため、誠実なピア間のスプリットブレインを防ぐ観点から既存契約を維持しコメントで明記した（着手秘匿が必要な利用者は申し出の返答を待ってから着手する設計）。
3. **L11 / L12 / H5（クロスプラットフォーム・中長期項目）**:
   - Rust の Linux CET（`-Z cf-protection=full`）は現時点の stable rustc ではナイトリー限定のため、Linux の Full RELRO / NX / PIE および Windows の `/guard:cf` / `/CETCOMPAT` を適用し、親環境 `RUSTFLAGS` による上書きを `CMakeLists.txt` で防止した。
   - Linux seccomp-bpf は今回の 21 syscall 追加で Linux 6.17 までの既知抜け穴を塞ぎつつ、新カーネル syscall 追従負担を根絶する seccomp allowlist 化は中長期課題として位置付けている。
   - Windows（`p2p-windows` AppContainer）・macOS（コード署名/Keychain）の CI 変更は静的検証済みであり、ネイティブランナーでの実機動作は次回 CI/リリース実行時に確認する。

### 6.3 ビルド・テスト・PoC 検証結果

- **C++17 / Qt6 Release ビルド**（`cmake -B build -S . -DBUILD_TESTING=ON -DENABLE_WERROR=ON` → `cmake --build build -j`）: 全ターゲット 0 エラー・0 警告。
- **ELF バイナリ堅牢化検証**（`LC_ALL=C readelf -h -W -l -d -n`）:
  - `build/ShogiBoardQ`・`build/shogiboardq-cli`・`build/Shidare/shidare`（およびスタンドアロン `Shidare`）: PIE (`DYN`)・Full RELRO (`GNU_RELRO` + `BIND_NOW`)・NX (`GNU_STACK RW`)・Intel CET (`IBT, SHSTK`) を確認。
  - `build/shogiboardq-peer`: PIE・Full RELRO・NX を確認。
- **H1 / M3 CLI PoC 再検証**（`build/shogiboardq-cli validate-pieces --directory ...`）:
  - 正常パック: `valid=True`（74.5 ms）
  - PoC 1（外部 `<image xlink:href="file:///etc/hostname">`）: `valid=False`（61.0 ms、`SVG <image> element is not allowed in custom piece packs`）
  - PoC 2（18 段 `<use>` 指数増幅爆弾）: `valid=False`（71.9 ms、`Disallowed SVG element: <use>`）
  - PoC 3（41 KB `data:image/png;base64` 3000×3000 爆弾）: `valid=False`（74.6 ms、`SVG <image> element is not allowed in custom piece packs`）
  - PoC 4（シンボリックリンク末尾 `/.` 迂回）: `valid=False`（72.2 ms、`symlink_rejected`）
- **翻訳ファイル**（`resources/translations/ShogiBoardQ_{ja_JP,en,zh_CN,zh_TW}.ts`）: `update_translations` で更新し新規 `tr()` 4 件を全 4 言語に翻訳済み（全 3,234 件 finished・unfinished 0、`tst_translation_files` 合格）。
- **Rust ワークスペース**:
  - `cargo clippy --locked --offline --workspace --all-targets -- -D warnings`: 警告ゼロ。
  - `cargo test --locked --offline --workspace`: 全 177 テスト合格（`sbq-peer-sandbox` 4・`sbq-protocol` 27+5・`shogiboardq-peer` 単体 117・IPC 結合 21・`selftest` 3）。
  - `python3 scripts/rust_licenses.py --check --offline`: 合格（265 クレート）。
- **Shidare サブモジュール**（`v1.0.5`、スタンドアロン Release ビルド）: 0 警告、CTest 全 17/17 スイート合格（新規の `BookFile` トラバーサル・過大行・FIFO 非ブロッキング拒否・`EvalWeights` 型検査テスト含む）。
- **CTest 全件**（`ctest --test-dir build --output-on-failure -j 4`）: **全 168/168 スイート合格（100%）**（`tst_mcp_python`（`test_http_transport.py` 25/25 含む）、`tst_structural_kpi`、`tst_layer_dependencies`、`tst_translation_files`、`tst_piece_images`、`tst_automation_security`、`tst_csalogpanel`、`tst_csaprotocol`、`tst_p2p_match`、`tst_p2p_ui`、`tst_p2p_sandbox`、`tst_p2p_endtoend`、`tst_usilineparser`、`tst_pvtext`、`tst_analysisflow`、`tst_tsumeshogi_retrograde`、`tst_builtin_engine`、`tst_rust_licenses` すべて合格）。
- **静的・スクリプト・構造チェック**: `scripts/check-include-counts.sh` 合格、`scripts/update-test-summary.sh --build-dir build --check` 合格、全 10 本のシェルスクリプト/PKGBUILD `bash -n` 合格、全ワークフロー・`.grype.yaml` YAML 構文確認合格。
