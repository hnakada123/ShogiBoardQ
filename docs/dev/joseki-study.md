# 定跡学習（有名定跡コースパック・ドリル・定跡ファイル暗記）の設計

本ドキュメントは、ShogiBoardQ において「有名な定跡・囲いを盤上で体系的に学ぶ機能」および「手持ちの定跡ファイル（`.db` / `.ybb` / `.sbk`）から暗記練習する機能」を実装するための詳細設計仕様・データ形式（定跡コースパック仕様 v1）・検証パイプライン・段階的実装計画を定める。

---

## 1. 背景と設計方針

### 1.1 目的
- **入門〜中級者向け**: 基本の囲い（美濃・舟囲い・矢倉・穴熊等）と定番戦法（原始棒銀・四間飛車・中飛車・角換わり・矢倉・相掛かり等）を、**「解説を見る → 盤で指して覚える（ドリル） → 学んだ局面から内蔵エンジン Shidare と実戦練習する」** の流れで学べるようにする。
- **有段者・研究者向け**: 同梱コースと同じ学習 UI・進捗管理を使い、ユーザーが定跡ウィンドウや定跡ツリーで開いている独自の定跡ファイル（`.db` / `.ybb` / `.sbk`）からも暗記ドリルを行えるようにする。

### 1.2 基本方針
1. **権利面のクリーンさ**: 特定の将棋書籍・記事・商用サイトの解説文や章構成を転載・翻案しない。広く共有されている基本定跡の骨格手順を独自に構造化し、オリジナルの簡潔な解説を執筆する。全手順の合法性と妥当性は自動検証パイプラインで裏付ける。
2. **外部パック基盤の統一**: [custom-pieces-spec.md](custom-pieces-spec.md) のカスタム駒パックと同じ 3 層構成（同梱外部フォルダ・ユーザー追加フォルダ・フォールバック安全設計）を採用し、バイナリサイズを膨らませずコースの追加・共有を可能にする。ZIP 等の追加外部依存は増やさず、フォルダ単位で管理する。
3. **手順前後の合流**: 局面テーブルのキーに `JosekiBook` と同一の「手数を除いた正規化 SFEN（持駒順正規化済み）」を採用し、手順前後（例：`▲７六歩 △３四歩 ▲２六歩` と `▲２六歩 △３四歩 ▲７六歩`）は同じ局面に合流させる。途中の局面は、エンジンで確かめたものだけを教材に持つ（3.5節）。
4. **単一の学習エンジンでコースと定跡ファイルを統合**: 学習セッションは抽象ソース `JosekiStudySource` のみに依存し、コースパック（JSON）と手持ち定跡（`JosekiBookView`）を同じ画面・進捗管理で扱えるようにする。
5. **4 言語対応と保守性**: 解説は「1 手あたり 1〜2 文の要点 ＋ 盤上の矢印・マス強調」に絞り、手順データ（`course.json`）と翻訳テキスト（`i18n/<lang>.json`）を分離する。
6. **既存アーキテクチャ規約の厳守**: レイヤ依存 DAG（`tests/tst_layer_dependencies.cpp`）、構造 KPI（1 ファイル 1000 行未満・`MainWindow` への `friend` / `ensure*` 禁止・lambda `connect()` 禁止）、[settings-service.md](settings-service.md)、[ui-state-policy.md](ui-state-policy.md)、[ownership-guidelines.md](ownership-guidelines.md)、[threading-guidelines.md](threading-guidelines.md) に完全準拠する。

---

## 2. コース・教材ソースの 3 層構成

| 層 | 役割 | 配置場所 | ID 形式 | 権限 |
|---|---|---|---|---|
| **1. 同梱外部フォルダ** | 公式同梱の有名定跡・囲いコース | アプリ配布物内の `courses/<course_id>/` | `<course_id>`（例: `castle_mino`） | 読取専用 |
| **2. ユーザー追加フォルダ** | 外部制作・自作のカスタム定跡コースパック | `AppPaths::dataDirectory()/courses/<pack_id>/` | `custom:<pack_id>` | 読書き可 |
| **3. 手持ち定跡連携** | 定跡ウィンドウで開いている定跡ファイル | メモリ上の `JosekiBookSession::snapshot()` | `book:current` | 読取専用 |

- ユーザー追加パックに `custom:` プレフィックスを付けることで、将来公式コースが増えても ID が衝突しない。
- 同梱外部フォルダが見つからない、または一部コースが破損している場合でも起動・他機能に影響させず、有効なコースと「開いている定跡から練習」のみを表示する。

### 2.1 同梱外部フォルダ（層 1）の探索順
`ExecutableDirectory::path()` を `<exeDir>` とし、[custom-pieces-spec.md](custom-pieces-spec.md) の `PieceStyleCatalog` と同一の 5 段階で最初に存在するディレクトリを採用する。

1. `<exeDir>/../Resources/courses`（macOS `.app` バンドル。`codesign` と両立）
2. `<exeDir>/courses`（開発ビルド `build/courses`、Windows 配布 ZIP / インストーラ、`shogiboardq-cli`）
3. `<exeDir>/../share/shogiboardq/courses`（Linux AppImage、`cmake --install`）
4. `<exeDir>/../../share/shogiboardq/courses`（Arch Linux / Ubuntu `.deb` パッケージ）
5. （テストビルド `SHOGIBOARDQ_TESTING` のみ）`<exeDir>/../courses`

単体テスト向けに、探索結果を差し替える明示 API（`JosekiCourseCatalog::setBundledCoursesDirectoryOverride()`）を提供する。

---

## 3. 公開定跡コースパック仕様（v1）

### 3.1 ディレクトリ構成
1 コース = 1 フォルダとし、以下の構成とする。

```text
<pack_id>/
├── course.json          # 必須: メタ情報・レッスン定義・局面グラフ（言語非依存）
└── i18n/                # 必須: 翻訳テキスト（キー → プレーンテキスト）
    ├── ja.json          # 同梱公式コースでは4言語すべて必須
    ├── en.json          # カスタムパックは最低1言語で有効（不足キーはフォールバック）
    ├── zh-CN.json
    └── zh-TW.json
```

### 3.2 `course.json` スキーマ

```json
{
  "schemaVersion": 1,
  "id": "castle_mino",
  "category": "castle",
  "difficulty": 1,
  "side": "black",
  "titleKey": "course.title",
  "summaryKey": "course.summary",
  "author": "ShogiBoardQ Project",
  "license": "GPL-3.0-or-later",
  "tags": ["furibisha", "castle", "basic"],

  "lessons": [
    {
      "id": "kata_mino",
      "titleKey": "lesson.kata_mino.title",
      "goalKey": "lesson.kata_mino.goal",
      "learnerSide": "black",
      "startSfen": "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1",
      "mainLine": ["7g7f", "3c3d", "6g6f", "8c8d", "6i7h", "8d8e", "7i6h", "6a5b"],
      "goalPositionKeys": [
        "lnsg1gsnl/1r2k2b1/pppppp1pp/6p2/1p7/2PP5/PP2PPPPP/1B1SG2R1/LN1GK2NL w -"
      ],
      "maxPlies": 24
    }
  ],

  "positions": {
    "lnsgkgsnl/1r5b1/ppppppppp/9/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL w -": {
      "positionNoteKey": "pos.after_76fu",
      "opponentReplies": [
        {
          "move": "3c3d",
          "weight": 80,
          "tag": "main",
          "noteKey": "pos.after_76fu.opp.3c3d",
          "arrows": [],
          "highlights": []
        },
        {
          "move": "8c8d",
          "weight": 20,
          "tag": "ibisha",
          "noteKey": "pos.after_76fu.opp.8c8d"
        }
      ]
    },
    "lnsgkgsnl/1r5b1/pppppp1pp/6p2/9/2P6/PP1PPPPPP/1B5R1/LNSGKGSNL b -": {
      "acceptedMoves": [
        {
          "move": "6g6f",
          "primary": true,
          "noteKey": "pos.2.ok.6g6f",
          "arrows": [
            { "from": "8b", "to": "2h", "style": "threat" },
            { "from": "6g", "to": "6f", "style": "point" }
          ],
          "highlights": ["6f"]
        }
      ],
      "commonMistakes": [
        {
          "move": "6i7h",
          "reasonKey": "pos.2.ng.6i7h",
          "refutationPv": ["8b2h+", "3i2h", "B*4e"],
          "arrows": [
            { "from": "8b", "to": "2h", "style": "threat" }
          ]
        }
      ]
    }
  }
}
```

#### ルートフィールド仕様

| フィールド | 型 | 必須 | 制約・意味 |
|---|---|---|---|
| `schemaVersion` | integer | 必須 | `1` 固定（未知の版は拒否） |
| `id` | string | 必須 | `[a-z0-9_-]{1,64}`。同梱ではフォルダ名と一致 |
| `category` | string | 必須 | `castle`（囲い）/ `ibisha`（居飛車）/ `furibisha`（振り飛車）/ `other`（その他） |
| `difficulty` | integer | 必須 | `1`（入門） / `2`（初級） / `3`（中級） |
| `side` | string | 必須 | `black` / `white` / `both`（コース全体の主な視点） |
| `titleKey` | string | 必須 | コース名の翻訳キー |
| `summaryKey` | string | 必須 | コース概要の翻訳キー |
| `author` | string | 任意 | 制作者名（最大 120 文字） |
| `license` | string | 任意 | ライセンス表記（例: `GPL-3.0-or-later`, `CC-BY-4.0`。最大 120 文字） |
| `tags` | string[] | 任意 | 検索・分類用タグ（最大 16 個、各最大 32 文字） |
| `openingDetection` | bool | 任意 | 局面を棋譜の戦型・囲いの判定に使うか（既定 `true`）。同梱の後手番コースは `false`（4章） |
| `lessons` | object[] | 必須 | 1〜64 件のレッスン定義 |
| `positions` | object | 必須 | 正規化 SFEN キー → 局面ノード（1〜4,096 件） |

#### `lessons[]` 要素仕様

| フィールド | 型 | 必須 | 制約・意味 |
|---|---|---|---|
| `id` | string | 必須 | `[a-z0-9_-]{1,64}`。コース内一意 |
| `titleKey` | string | 必須 | レッスン名の翻訳キー |
| `goalKey` | string | 必須 | 到達目標の短い説明（例: 「本美濃囲いの完成形を組む」） |
| `learnerSide` | string | 必須 | `black` / `white`。盤の既定の向きとドリル時の学習者手番を決める |
| `startSfen` | string | 必須 | 開始局面（完全な SFEN 4 語。`SfenValidator` 合格必須） |
| `mainLine` | string[] | 必須 | 解説モードの主手順（USI 指し手列、1〜80 手）。開始局面から全手合法必須 |
| `goalPositionKeys` | string[] | 必須 | レッスン完了とみなす正規化 SFEN キー（1〜32 件）。`mainLine` 最終局面を必ず含む |
| `maxPlies` | integer | 任意 | ドリルの手数安全上限（既定 `mainLine.size() + 8`、最大 120） |

#### `positions["<normalized_sfen>"]` 仕様

キーは **手数フィールド（第 4 語）を除いた正規化 SFEN（盤面・手番・持駒の 3 語）** とする。`JosekiBook` の局面キー正規化（持駒順を `R B G S N L P r b g s n l p` へ揃える）と同一仕様を用いる。

- **`positionNoteKey`**（string, 任意）: その局面に到達した時点で表示する補足説明キー。
- **`transposed`**（bool、既定 `false`）: 手順前後の途中だけに現れる局面か（3.5節）。
- **`acceptedMoves[]`**（学習者手番の局面で必須, 1〜64 件）:
  - `move`（USI 指し手、必須、その局面での合法手必須）
  - `primary`（bool、既定 `false`。各局面で 1 手以上 `true` 推奨）
  - `transposition`（bool、既定 `false`。コースでは後で指す手を先に指す、手順前後の正解。3.5節）
  - `noteKey`（string、任意。正解時に表示する狙い解説）
  - `arrows[]`（任意、最大 8 本） / `highlights[]`（任意、最大 16 マス）
- **`opponentReplies[]`**（相手手番の局面で必須, 1〜64 件）:
  - `move`（USI 指し手、必須、合法手必須）
  - `weight`（integer、1〜1000、既定 100。ランダム選択時の重み）
  - `tag`（string、任意、最大 32 文字。例: `main`, `quick_attack`, `slow_game`）
  - `noteKey`（string、任意。相手がこの手を指した意図の説明）
  - `arrows[]` / `highlights[]`（任意）
- **`commonMistakes[]`**（任意、最大 32 件。学習者手番の局面のみ）:
  - `move`（USI 指し手、必須、合法手必須。`acceptedMoves` と重複不可）
  - `reasonKey`（string、必須。「なぜ悪いか」の説明）
  - `refutationPv`（string[]、任意、最大 32 手。その悪手に対する相手からの反撃手順。着手後の局面から全手合法必須）
  - `arrows[]`（任意、最大 8 本）

#### 盤上注釈（`arrows` / `highlights`）仕様
- マス座標は USI 座標（筋 `1`〜`9` + 段 `a`〜`i`、例: `"7f"`, `"2h"`）。
- `arrows[]` 要素:
  - 盤上移動: `{ "from": "8b", "to": "2h", "style": "threat" }`
  - 駒打ち: `{ "dropPiece": "B", "to": "4e", "style": "point" }`（`dropPiece` は USI 駒文字 `P/L/N/S/G/B/R` または小文字）
  - `style`:
    - `point`（狙い・推奨：青系）
    - `threat`（相手の脅威・弱点：赤系）
    - `plan`（将来の構想・移動経路：緑／破線系）
- 描画は既存の `BoardArrow`（[boardoverlays.h](../../src/views/render/boardoverlays.h)）およびハイライト層へ変換して行う。

### 3.3 翻訳ファイル `i18n/<lang>.json`
UTF-8 JSON オブジェクト（キー → プレーンテキスト文字列）。

```json
{
  "course.title": "美濃囲い",
  "course.summary": "振り飛車の基本となる堅くバランスのよい囲いです。",
  "lesson.kata_mino.title": "片美濃から本美濃へ",
  "lesson.kata_mino.goal": "▲６八玉・▲７八銀・▲５八金左の本美濃囲いを完成させます。",
  "pos.2.ok.6g6f": "角道を止めて飛車を振る準備をします。相手の角筋を遮る意味があります。",
  "pos.2.ng.6i7h": "角道が開いたまま玉を動かすと、角交換から▲８八同銀の形を崩されやすくなります。"
}
```

- **解決順**: 現在の UI 言語（`ja`, `en`, `zh-CN`, `zh-TW`） → `en`（日本語以外のとき）→ `ja` → 最初に見つかった言語 → 空文字。
- **表記追従**: 解説文中に指し手表記を含める場合は、可能なら局面と矢印で示し、動的表示（正解手名・反撃手順帯）は既存の `NotationStyle`（和英表記設定）に従って自動フォーマットする。

### 3.4 セキュリティ制約・検証ルール
外部制作パックを安全に扱うため、[custom-pieces-spec.md](custom-pieces-spec.md) 3.6 節および [boundedfile.h](../../src/common/boundedfile.h) / [privatefileio.h](../../src/common/privatefileio.h) と同一の防御基準を適用する。

- **パストラバーサル禁止**: パック ID・コース ID・レッスン ID に `/`, `\`, `..`, NUL・制御文字を許可しない。すべてのファイル解決後に `canonicalFilePath()` が許可ベースディレクトリ配下であることを検証する。
- **シンボリックリンク・特殊ファイルの拒否**: コースフォルダ、`course.json`、`i18n/`、各言語 `.json` は通常ファイル／通常ディレクトリのみ許可する。
- **サイズ・個数上限（メモリ枯渇 / DoS 防止）**:
  - `course.json`: 最大 **1 MiB**
  - `i18n/<lang>.json`: 1 ファイル最大 **512 KiB**
  - パック総容量: 最大 **4 MiB**
  - JSON ネスト深度: Qt 既定の上限内に収め、配列・オブジェクト個数を 3.2 節の上限で検証
  - 翻訳テキスト 1 件: 最大 **1,000 文字**（制御文字は改行 `\n` のみ許可）
- **インジェクション防止**: すべての翻訳文字列・作者名・ライセンス・コメントは `Qt::PlainText` で表示し、RichText / HTML 解釈を禁止する。
- **構造・将棋ルール整合性検証**:
  - `startSfen` が `SfenValidator` を通過すること
  - `mainLine` 全手が合法であり、各中間局面が `positions` に存在し、最終局面が `goalPositionKeys` に含まれること
  - `positions` 内の全 `acceptedMoves`・`opponentReplies`・`commonMistakes`・`refutationPv` が合法手であること
  - 非ゴール局面の遷移先が、必ず次の `positions` キーまたは `goalPositionKeys` に到達すること（デッドリンク禁止）
  - 学習者番の局面から開始し、無限ループ（循環のみ）でゴールへ到達不能なノードがないこと
- **CLI 検証支援**: 外部制作者および CI 向けに `shogiboardq-cli validate-courses <directory>` を提供する。

### 3.5 手順前後の正解（`transposition`・`transposed`）
駒組みの手は、順番を入れ替えても同じ形になることが多い。ただし、入れ替えると相手に攻められる手もあるので、アプリが機械的に正解とはせず、エンジンで確かめたものだけを [joseki_transpositions.py](../../scripts/joseki_transpositions.py) で `course.json` に書き込む。

```bash
python3 scripts/joseki_transpositions.py --engine /path/to/YaneuraOu --option BookFile=no_book --option Threads=8 --nodes 1000000
python3 scripts/joseki_transpositions.py castle_mino --dry-run --verbose   # 書かずに、落とした手と理由を見る
```

正解にするのは、次の条件をすべて満たす手だけ。

- 相手がコースと同じ順に応じて、残りの手を指せばコースの手順に戻る。先に指せるのは、2 手先の自分の手まで。
- どの手も、動かす駒と取る駒がコースと同じ。取る手・取られる手の前後は入れ替えない。
- 先に指す手が、コースの手より 80 を超えて悪くない。コースに戻るまでの局面でも、残りの手のどれかが最善手より 200 を超えて悪くない。
- `commonMistakes` に挙げた手ではない。

教材の手順を変えたら、スクリプトをもう一度実行する（以前に書き込んだ手順前後を消してから作り直す）。手順前後の手には解説を付けず、画面が「このコースでは ▲… を先に指しますが、残りの手を指せば同じ形になります」と知らせる。途中の局面（`transposed`）は、コースの局面と同じ知識を問うので、進捗に記録せず、習得・復習の対象にしない。解説モードの変化にも出さない。

---

## 4. 同梱基本テーマ構成（21 コース・42 レッスン）

各コースは 2 レッスン（1 レッスンあたり本筋 8〜18 手＋相手の別の応手＋よくあるワナ）で構成する。

| カテゴリ | ID | コース名 | 難易度 | 主なレッスン内容 |
|---|---|---|:---:|---|
| **基本の囲い** | `castle_mino` | 美濃囲い | ★ | 片美濃→本美濃／高美濃への発展／玉頭・コビン攻めの注意点 |
| **基本の囲い** | `castle_funa` | 舟囲い | ★ | 対振り飛車急戦の基本形／▲５八金右のタイミング／横の弱点 |
| **基本の囲い** | `castle_yagura` | 矢倉囲い | ★★ | 金矢倉の組み順／組む途中の角交換のワナ |
| **基本の囲い** | `castle_anaguma` | 居飛車穴熊 | ★★ | ▲１八香〜▲１九玉〜▲２八銀〜▲３九金／角筋のスキへの注意 |
| **基本の囲い** | `castle_elmo` | エルモ囲い | ★★ | ▲６八銀・▲７九金の基本形／右金合流と端歩の整備（Phase 4 追加） |
| **基本の囲い** | `castle_gangi` | 雁木囲い | ★★ | ▲６七銀・▲５八金右・▲７八金の基本形／右銀活用（Phase 4 追加） |
| **居飛車** | `ibisha_bogin` | 原始棒銀 | ★ | ▲２六歩〜▲２五銀の基本突破／受けられたときの切り替え |
| **居飛車** | `ibisha_yagura` | 相矢倉（基本形） | ★★ | 矢倉の基本組み出しと▲３七銀・▲４六銀の攻め筋 |
| **居飛車** | `ibisha_kakugawari` | 角換わり（腰掛け銀） | ★★★ | 角交換と同銀の形／腰掛け銀の基本構え |
| **居飛車** | `ibisha_aigakari` | 相掛かり（基本形） | ★★ | 飛車先交換と引き飛車／歩の受けと基本駒組み |
| **居飛車** | `ibisha_migishiken` | 右四間飛車 | ★★ | ▲４七銀〜▲４八飛の基本陣形／▲３七桂〜▲４五歩の仕掛け（Phase 4 追加） |
| **居飛車** | `ibisha_yokofudori` | 横歩取り（基本形） | ★★★ | 飛車先交換から▲３四飛／▲３六飛〜▲５八玉の中住まい（Phase 4 追加） |
| **居飛車** | `ibisha_ureshino` | 嬉野流 | ★ | 初手▲６八銀〜▲７九角〜▲５七銀／▲６八角転換と２筋攻め（Phase 4 追加） |
| **振り飛車** | `furibisha_shiken` | 四間飛車（基本と対棒銀） | ★ | ノーマル四間飛車＋美濃囲い／相手の棒銀に対する基本の受け |
| **振り飛車** | `furibisha_nakabisha` | ゴキゲン中飛車（基本形） | ★★ | 角道を開けた５筋の位取りと美濃囲い／急戦への基本対応 |
| **振り飛車** | `furibisha_hayaishida` | 三間飛車・早石田 | ★★ | ▲７五歩〜▲７八飛〜▲７六飛の狙い／角交換のワナ |
| **振り飛車** | `furibisha_mukaibisha` | 向かい飛車（基本形） | ★★ | 飛車先逆襲の狙いと美濃囲いの構え |
| **居飛車** | `gote_bogin_uke` | 棒銀の受け方（後手番） | ★ | 初手から△３三角・△２二銀・△３二金の受け／角交換後の▲１五銀と８筋の反撃 |
| **居飛車** | `gote_yokofudori` | 横歩取り△３三角（後手番） | ★★★ | 初手から△３三角まで／▲３六飛に△２二銀・△５二玉の構え |
| **振り飛車** | `gote_shiken` | 四間飛車（後手番） | ★ | 初手から△４二飛・片美濃囲い／急戦（▲４六銀・▲３五歩）への受け |
| **振り飛車** | `gote_nakabisha` | ゴキゲン中飛車（後手番） | ★★ | 初手から△５二飛・△５五歩の構え／▲４六銀の速攻への備え |

**後手番コース**（`gote_*`）は `side`・`learnerSide` が `white` で、平手の初手（先手の手）から始まる。画面は盤を後手側から見た向きで開き、ドリルでは先手の初手をアプリが指す。戦型の判定（`JosekiOpeningDetector`）には使わない（`openingDetection: false`）: 後手が組んだ戦法は先手のコースを先後反転して判定しており、同じ戦法のコースが2つあると、名前を1つに決められなくなる。

**相手の別の応手**: どのコースにも、相手が本筋と違う手を指す局面が 1 つ以上あり、それぞれ完成形まで続く。急戦・無理攻めのとがめ方・相手の駒組みの違いなど、実戦で出やすい手を選ぶ。応手は配列の先頭を本筋にする（解説モードで変化を再生するとき、相手の手は先頭の応手で進む）。

> **Phase 1 MVP（パイロット）**: まず `castle_mino`・`ibisha_bogin`・`furibisha_shiken` の 3 コースでエンドツーエンドを検証したのち、残り 9 コースを順次追加して 12 コースを完成させる。
> **Phase 4 以降の拡充候補**: エルモ囲い、雁木、横歩取り、右四間飛車、嬉野流、角交換振り飛車 等。

---

## 5. 学習モードとユーザー体験

### 5.1 コース一覧画面（`JosekiCourseDialog`）
[TsumeCollectionDialog](../../src/dialogs/tsume/tsumecollectiondialog.h) のカード一覧パターンを踏襲する。

- **上段フィルタ**: カテゴリ（すべて／囲い／居飛車／振り飛車／カスタム）、難易度（すべて／入門／初級／中級）、学習状況（すべて／未挑戦／学習中／完了／習得済み／復習あり）
- **カード表示**: コース名・カテゴリ・難易度・開始/完成のミニ盤面プレビュー（`BoardStaticLayer::SharedCache` 共有）・レッスン習得率バー・最終学習日
- **コースの一覧**: 分類（基本の囲い・居飛車・振り飛車・その他・カスタム）の見出しの下に、易しい順で並べる。行は `JosekiCourseListDelegate` が描き、1段目にコース名、2段目の左に難易度、右端に「復習 N」と「完了 済み/全レッスン」を出す。見出しの行は選べない（コースの行だけが `Qt::UserRole` に storageId を持つ）
- **「すべての進捗をリセット…」**: 取り消せない操作なので、いつも見えるボタンにせず「コース管理」メニューの最後に置く。消すのは定跡のコースの記録だけで、過去の悪手の復習帳の記録（7章）は残す
- **「今日の復習（N 局面）」ボタン**: 全コースの期限の来た局面を、順不同で 1 局面 1 問で出題する（`JosekiStudyDialog::setReview`）。期限の来た局面がなければ押せず、次の復習の予定日をツールチップに出す
- **「開いている定跡から練習…」ボタン**: 定跡ウィンドウで定跡が開いているときに有効化（Phase 2）。押すと条件設定ダイアログ（`JosekiBookDrillSetupDialog`）を経て同じ学習画面を起動する
- **カスタムパック管理メニュー**: 「コースフォルダを取り込む…」「コースフォルダを開く」「再読み込み」「削除」（Phase 3）
- **下部バー**: `A−` / `A+` フォントサイズ調整、進捗リセット（選択コース／すべて）、閉じる

### 5.2 学習画面（`JosekiStudyDialog`）
[TsumePlayDialog](../../src/dialogs/tsume/tsumeplaydialog.h) と同じ `AppDialog` で、中央に独立した盤 `JosekiStudyBoard`（`ShogiView` + `ShogiBoard` + `BoardInteractionController`。`BoardInputRoute` の行き先）を置く。

- **上段バー**: コース名・レッスン切替コンボ・モード切替（**解説モード** / **ドリルモード**）・相手応手モード選択（本筋のみ／ランダム／未習得優先）・盤面反転・盤の拡大縮小（`−` / `＋`・Ctrl+ホイール）
- **解説モード（Guided）**:
  - 「最初」「前へ」「次へ」「最後」のボタン、`PvMoveStrip`、←・→・Home・End キーで `mainLine` を自在に移動。キーは `QShortcut` で受けるので、どの部品にフォーカスがあっても効く（反撃手順の再生中は ←・→ が反撃手順を送る）。
  - コースを開くと、前回ドリルで閉じていても解説モードから始める。
  - 分岐がある局面では一覧を表示する。変化（別解・相手の別の応手）を選ぶと、手順の帯がその変化の手順に替わり、完成形まで「次へ」で進める（`JosekiStudySession::isInBranch`。帯の文は「変化の手順: N / M 手」）。分かれた局面まで戻るか「本筋へ戻る」で本筋に戻る。変化を最後まで見ても、レッスンを見終えた回数には数えない。よくあるワナ（`commonMistakes`）は、その手だけを盤に出し、反撃手順を見られる。一覧には、選ぶ前に比べられるように手と理由を並べ、盤で見られることを盤の印（`BoardIcon`）で示す。
  - 各手の解説文（PlainText）と盤上矢印・マス強調を連動表示。
- **ドリルモード（Drill）**:
  - 学習者の手番で盤上クリック／ドラッグにより着手（成り選択は既存の `PromoteDialog::ask()`）。
  - **正解（`acceptedMoves` 一致）**: 駒音を鳴らし、狙い解説を表示。別解（`primary == false`）の場合は「別解も正解」として主線との違いを補足。手順前後（`transposition`）も正解とし、コースで先に指す手を示す（3.5節）。ゴール局面に到達したら完了バナーを表示、そうでなければ短い間（350ms）を置いて相手の応手を自動着手。相手が応じた後も、自分の手の解説（`Feedback::learnerMessage`）と相手の手の解説を並べて出す。
  - **よくある悪手（`commonMistakes` 一致）**: 手を盤に残さず、赤帯で指した手の名前と「手は戻してあります」を、解説欄で理由を表示。`refutationPv` がある場合は「反撃手順を見る」ボタンで盤上（または既存の `PvBoardDialog`）にて確認できる。局面は指す前のままなので、そのまま指し直す。
  - **登録外の合法手**: 指した手の名前と「手は戻してあります」を帯で案内し、そのまま指し直せる。Phase 2 では「Shidare で調べる」ボタン（または自動解析オン）により、内蔵 Shidare で短時間探索した評価値差・相手の最善応手を表示。おすすめの手は答えになることが多いので、「おすすめの手を見る」を押したときだけ出す。
  - **ヒント（2 段階）**:
    1. 1 回目: 正解手の移動元（または持駒）を `BoardHighlightLayer::Hint` で強調表示。
    2. 2 回目: 正解手の矢印を盤上に表示。
  - **操作ボタン**: 「ヒント」「最初から」。間違えた手は自動で戻るので、一手ずつ戻すボタンは置かない（前の正解の手まで消えて紛らわしい）
  - **正誤の帯**（`JosekiDrillStrip`）: 自分の手を1手1枚の札で並べ、一度で正解した手は「✓」、間違えたかヒントを使った手は「×」、今指す手は枠で示す。残りの手は、推奨手と相手の筆頭の応手でゴールまで進めた数（`JosekiStudySession::drillSteps()`）なので、相手が別の応手を選ぶと変わる。手順の終わりが決まっていない手持ち定跡の練習と、1問1手の復習では出さない
  - **案内の帯**: 正解は緑（`Role::SuccessBanner`）。相手が応じたら「あなたの番です」に替える
  - **目標**: レッスンの目標には答えの手が書かれているので、ドリルでは出さない（解説モード・手持ち定跡の練習・復習の案内では出す）
- **解説を見終えたとき**: 主ボタンを「盤で練習する ▶」（同じレッスンのドリル）にし、「次のレッスンへ ▶」はその下に副ボタンで出す。「次へ」が押せなくなったら、フォーカスを「盤で練習する ▶」へ移す。
- **次のレッスン**: ドリルを終えたときと解説の最後の局面で「次のレッスンへ ▶」を出し、コースの次のレッスンを解説モードで開く（最後のレッスンと手持ち定跡の練習では出さない）。
- **完了時・任意のタイミングの連携アクション**:
  - **「この局面から Shidare と対局する」**: 現在の局面 SFEN をメイン画面へ反映し、内蔵 Shidare 対人間の対局開始ダイアログ（開始局面＝現在局面）を開く。
  - **「メイン画面で検討する」**: 現在の局面（およびレッスン手順）をメイン画面へ反映し、検討ドックを前面に出す。
  - いずれもメイン画面の棋譜を置き換える前に `OperationPolicy::canReplaceRecord()` と `KifuFileController::confirmDiscardUnsaved()` を通す。

### 5.3 手持ち定跡ファイルからの暗記ドリル（`JosekiBookStudySource`・Phase 2）
定跡ウィンドウ（または定跡ツリーの選択ノード）を起点に、`JosekiBookView` から直接出題する。

- **出題条件（`JosekiBookDrillSetupDialog`）**:
  - 起点局面: 初期局面／現在の局面（定跡ツリーで選択中の局面）
  - 学習者の手番: 先手／後手
  - 最大手数（例: 10〜60 手）
  - 最小出現比率（%）・最小出現回数・評価値下限（定跡ツリーの絞り込みと同じ基準。出現の比率・回数の下限は `josekitypes.h` の `meetsFrequencyLimits` を対局の定跡・定跡ツリーと共用し、出現頻度の無い局面では絞らない）
  - 相手応手の選び方: 出現比率に従う／均等ランダム／未習得優先
- 定跡手に `#` コメントが付いている場合は、解説欄へ PlainText として表示する。

---

## 6. アーキテクチャ・クラス構成とレイヤ依存

`tests/tst_layer_dependencies.cpp` の一方向 DAG 規約と、1 ファイル 1000 行未満の KPI（[kpi-thresholds.md](kpi-thresholds.md)）に完全準拠する配置とする。

```
common (PackPathGuard)
  ↑
services (PrivateSqliteDb, AppPaths, Setting<T>)
  ↑
kifu/joseki/study (JosekiCourseTypes, Parser, Catalog, StudySource, StudySession, ProgressRepository)
  ↑                                          ↑
  │                                          │ (Phase 2: エンジン解析のみ analysis 層へ分離)
  │                                   analysis (JosekiDeviationAnalyzer)
  ↑                                          ↑
dialogs/joseki (JosekiCourseDialog, JosekiStudyDialog, JosekiBookDrillSetupDialog)
  ↑
ui/presenters (JosekiOpeningPresenter)・ui/controllers (JosekiStudyUiController, JosekiCoursePackController)
  ↑
app/modules (JosekiModule)
```

### 6.1 既存共通部品の安全な昇格（重複排除）
`src/kifu/` は `src/style/` や `src/tsume/` へ依存できないため、既存ロジックを以下のように下位層へ共通化する。

| 新設先 | 元実装 | 共有する層 |
|---|---|---|
| `src/common/packpathguard.{h,cpp}` | `src/style/safepackstorage.{h,cpp}` の ID 検証・symlink 拒否・境界チェック・原子的ステージング配置 | `src/style`（カスタム駒パック）と `src/kifu/joseki/study`（定跡コースパック） |
| `src/services/sql/privatesqlitedb.{h,cpp}` | `src/tsume/play/tsumesqlitedb.{h,cpp}` の WAL・所有者限定権限・`user_version` 管理 | `src/tsume/play`（詰将棋進捗・キャッシュ）と `src/kifu/joseki/study`（定跡学習進捗） |

※ `sbq_core` の `Qt6::Sql` 非依存を維持するため、`src/services/sql/privatesqlitedb.{h,cpp}` は専用静的ライブラリ `sbq_sqlite` として切り出し、`sbq_tsume_play` と `sbq_joseki_study` の双方からリンクする。`tst_layer_dependencies.cpp` には `src/kifu/joseki/study` が `kifu/formats`・`engine`・`analysis`・`gui` に依存しないルールを追加する。

### 6.2 新規クラス一覧

#### ドメイン層（`src/kifu/joseki/study/` — GUI・エンジン非依存）
- **`josekicoursetext.h/.cpp`**: 教材の文の言語（`currentLocaleCode()`）と、翻訳キーの引き方・代わりの言語の順（`translate()`）。コース・戦型判定・画面で共通。
- **`josekicoursetypes.h`**: `JosekiCourse`, `JosekiLesson`, `JosekiPositionNode`, `JosekiAcceptedMove`, `JosekiOpponentReply`, `JosekiCommonMistake`, `JosekiBoardAnnotation`, `JosekiCourseIssue` などの純粋値型。
- **`josekicourseparser.{h,cpp}`**: `course.json` / `i18n/*.json` のサイズ・構文・スキーマ・合法手（`EngineMoveValidator`）・到達性・翻訳整合性検証とパース。
- **`josekicoursecatalog.{h,cpp}`**: 同梱・ユーザー 2 層の探索、キャッシュ、カスタムパックの取り込み・書き出し・削除（`PackPathGuard` 使用）。
- **`josekistudysource.h`**: 抽象ソースインタフェース（`startSfen`, `learnerSide`, `lookupPosition(sfenKey)`, `isGoal(sfenKey)`, `translate(key)` 等）。実装として `CoursePackStudySource` と `JosekiBookStudySource` を提供。
- **`josekistudysession.{h,cpp}`**: 1 レッスン・1 問の状態機械。手をどう扱うか（正解・別解・手順前後・ワナ・登録外）と相手の応手を教材から決め、進捗に記録する。解説モードで見ている手順（本筋・変化・ワナの手）は値 `JosekiGuidedLine`（`josekiguidedline.{h,cpp}`）、ドリル1回分の手・成績・ヒントは値 `JosekiDrillRun`（`josekidrillrun.{h,cpp}`）が持つ。 結果はシグナルで知らせる。
- **`josekireview.{h,cpp}`**: 復習の対象の局面の収集・習得と期限の集計・1 局面 1 問の教材・出題の順番。
- **`josekicourselibrary.{h,cpp}`**: カタログと進捗を合わせた、コースとレッスンごとの学習の状況（未挑戦・学習中・完了・習得・復習の数）、絞り込みの規則、今日の復習の問題。状況の判定はここだけ。
- **`josekirefutationreplay.{h,cpp}`**: 反撃手順と、盤で再生している位置（値クラス）。
- **`josekistudyprogressrepository.{h,cpp}`**: `joseki_study.sqlite` への永続化・簡易 SRS スケジューリング・統計集計。

#### 解析連携層（`src/analysis/` — Phase 2）
- **`josekideviationanalyzer.{h,cpp}`**: ドリルで定跡外の手を指した際、内蔵 Shidare（または選択エンジン）を `EngineSlots` 経由で短時間探索し、直前局面の最善手との評価値差・相手の厳しい反撃読み筋を非同期返却する。評価値差 `scoreDiffCp` は両方が cp のときだけで、詰みが絡むときは画面に手数（「最善手 +120 → 指した手 負け・3手詰」）を出す。「大きく悪化」などの判断には、詰みを大きな点数とみなした `comparableChange` を使う。内蔵エンジンには保存した設定を引き継がず、既定値を送る。指導対局（`coach`）と CLI の解説（`reply`）も同じ解析器を使う。`kifu/joseki/study` にエンジン依存を持ち込まないため `analysis` 層へ分離する。
- **`josekistudycoordinator.{h,cpp}`**: 学習の進行（教材の出どころ `Origin`・復習の出題・相手の応手の間・反撃の再生・定跡外の手の解析）と、操作できるもの `controlStates()`。教材・モード・問題を替える前の後始末は `resetTransientState()` の1か所。`JosekiStudySession`（1 レッスン・1 問の状態機械）を子に持つ。

#### ダイアログ層（`src/dialogs/joseki/`）
- **`josekicoursedialog.{h,cpp}`**: コース一覧・絞り込みの欄・学習画面を開く操作。「コース管理」の取り込み・書き出し・削除は頼むシグナルを出すだけ。
- **`josekicoursedetailpane.{h,cpp}`**: 選んだコースの説明・レッスンの一覧・完成形の盤。
- **`josekicoursetexts.{h,cpp}`**: 分類・難易度・学習の状況の語（一覧・絞り込み・詳細で共通）。
- **`josekistudydialog.{h,cpp}`**: 学習対局ウィンドウ（`AppDialog`）。次の3つの部品を並べ、教材とモードの切り替え・手順を送るキー・設定の保存・メイン画面との連携を受け持つ。進行は `JosekiStudyCoordinator` に渡す。
- **`josekistudytopbar.{h,cpp}`**: 上段の帯（コース名・レッスンの一覧・モード・相手の応手の選び方）。表示するだけで、利用者の操作だけをシグナルで知らせる。
- **`josekistudyboard.{h,cpp}`**: 学習の盤（`BoardViewerWidget` の派生で `BoardInputRoute`）。進行役の知らせを受けて局面・矢印・ヒントを出し、指した手を進行役に渡す。
- **`josekistudysidepanel.{h,cpp}`**: 画面の右側（目標・状況の帯・解説と、`josekistudypanels` の部品）。部品を進行役につなぎ、隠れるボタンのフォーカスを次の操作へ渡す。
- **`josekistudypanels.{h,cpp}`**: 学習画面の右側の部品（解説の手順・ドリル・次の操作・反撃手順・変化の一覧）。表示するだけで、押された操作はシグナルで知らせる。
- **`josekistudystatuspresenter.{h,cpp}`**: 学習画面の文（目標・状況の帯・解説・成績・解析の結果）を進行の状態から作る。状態は持たない。
- **`josekibookdrillsetupdialog.{h,cpp}`**（Phase 2）: 定跡ファイルからのドリル条件ダイアログ。

#### コントローラ・合成ルート層
- **`src/ui/controllers/josekistudyuicontroller.{h,cpp}`**:
  - `Deps` 構造体（[deps-hooks-refs-pattern.md](deps-hooks-refs-pattern.md) に準拠）：親ウィジェット、`JosekiBookSession*`、`OperationPolicy*`、駒音通知コールバック、「この局面から対局」「メイン画面で検討」フックを受け取る。
  - `JosekiCourseDialog` のモードレス／モーダル制御と `JosekiStudyDialog` の起動を管理。
- **`src/ui/presenters/josekiopeningpresenter.{h,cpp}`**: 表示中の手順の戦型・囲いを `JosekiOpeningDetector` で判定し、ステータスバーのボタンに出す。押されたコースは `courseRequested` で知らせるだけで、`JosekiStudyUiController::openCourseDialogForCourse` が開く。コースの取り込み・削除（`courseCatalogChanged`）で読み直す。
- **`src/ui/controllers/josekicoursepackcontroller.{h,cpp}`**: 「コース管理」（取り込み・書き出し・削除・フォルダを開く）。フォルダを尋ね、`JosekiCoursePackStorage` で教材のファイルを動かし、結果を知らせて一覧を読み直させる。
- **`src/app/modules/josekimodule.{h,cpp}`**:
  - `std::unique_ptr<JosekiStudyUiController> m_studyController;` と `m_openingPresenter` を所有し、起動時に 1 回だけ生成（遅延 `ensure*` 禁止）。
  - `wireInternal()`・`wireMenuActions(Ui::MainWindow&)` で `actionJosekiStudy`・定跡ウィンドウのボタン・メニューウィンドウと接続。

---

## 7. SQLite スキーマ設計（`joseki_study.sqlite`）

保存先は `AppPaths::dataDirectory()/joseki_study.sqlite` とし、`PrivateSqliteDb` で WAL モード・`busy_timeout=5000ms`・所有者専用権限（`0700` / `0600`）を適用する。SQL はすべて明示的カラム指定＋プレースホルダバインドのみ使用する。

```sql
-- PRAGMA user_version = 1

CREATE TABLE IF NOT EXISTS lesson_progress (
    course_id      TEXT NOT NULL,
    lesson_id      TEXT NOT NULL,
    guided_views   INTEGER NOT NULL DEFAULT 0,
    drill_attempts INTEGER NOT NULL DEFAULT 0,
    drill_clears   INTEGER NOT NULL DEFAULT 0,
    best_accuracy  INTEGER NOT NULL DEFAULT 0, -- 0..100 (%)
    last_studied   TEXT NOT NULL DEFAULT '',   -- ISO-8601 UTC
    PRIMARY KEY (course_id, lesson_id)
);

CREATE TABLE IF NOT EXISTS position_mastery (
    course_id         TEXT NOT NULL,
    position_key      TEXT NOT NULL,           -- 正規化 SFEN（手数なし）
    attempts          INTEGER NOT NULL DEFAULT 0,
    first_try_correct INTEGER NOT NULL DEFAULT 0,
    streak            INTEGER NOT NULL DEFAULT 0,
    next_review_at    TEXT NOT NULL DEFAULT '', -- ISO-8601 UTC（簡易 SRS）
    last_attempt      TEXT NOT NULL DEFAULT '',
    PRIMARY KEY (course_id, position_key)
);

CREATE INDEX IF NOT EXISTS idx_position_mastery_review
    ON position_mastery (course_id, next_review_at);
```

- **実戦の局面の出題**: 過去の悪手の復習帳（`MistakeDeck`）は、解いた記録と次に復習する日を、番号が `practical:`（`JosekiStudyProgressRepository::kPracticalCoursePrefix`）で始まるコースとしてこの表に置く。「すべての進捗をリセット」（`resetAllProgress`）はこのコースを消さない。復習帳から問題を消すと、その局面の記録も `forgetPositions` で消す（残すと、同じ局面をまた入れたときに前の記録の続きになる）
- **簡易 SRS 規則**:
  - ヒントなし初回正解で、初めて解いた局面か復習の期限が来ている局面：`streak += 1`、次回推奨復習間隔 = `1日 → 3日 → 7日 → 14日 → 30日`（`streak` に応じて伸長）。
  - ヒントなし初回正解でも、期限の前の局面：試行回数だけを数え、`streak` と `next_review_at` は変えない（同じ日に何周しても間隔を延ばさない）。
  - 誤答またはヒント使用：`streak = 0`、`next_review_at` を現在時刻（即復習対象）へ設定。
  - 期限は、この PC の日付で予定の日になったかで決める（`isDue`。時刻は見ない）。
- **完了と習得**: レッスンを最後まで指せば「完了」（正答率は問わない）。局面は `streak >= 2`（初めての正解と、日をあけた復習での正解）で「習得」とし、本筋で手を問われる局面をすべて習得したレッスンを「習得済み」とする。間違えると習得から外れる。
- **復習の出題（`josekireview.{h,cpp}`）**: `CoursePositions` が、教材の本筋と分岐から学習者が手を問われる局面を集め、`CourseStatus` が進捗と照らして期限・習得を数える（教材の改訂で無くなった局面の記録は数えない）。`QuestionSource` は 1 局面を 1 手だけ問う教材で、`lessonId` が空なのでレッスンの達成回数には数えない。`Queue` は、間違えた（ヒントを使った）問題を、一度で正解するまで最後にもう一度出す。ドリルの後の「間違えた手をもう一度」も同じ仕組みを使う。手持ち定跡（`book:current`）の局面は、どのファイルの局面かを記録していないので、今日の復習に出さない。
- **リセット操作**: コース単位（`WHERE course_id = ?`）および全履歴リセットを提供し、更新時に `progressChanged` / `progressReset` シグナルを発火する。

---

## 8. UI 状態ポリシー・設定・自動化 API・i18n

### 8.1 UI 状態ポリシー（`AppCapabilities` / `UiStatePolicyManager`）
- メニューアクション `actionJosekiStudy`（「定跡学習…」）を `mainwindow.ui`（対局メニューおよびメニューウィンドウの定跡グループ）と `JosekiWindow` ツールバーへ追加する。
- [appcapabilities.h](../../src/ui/policy/appcapabilities.h) に `bool canOpenJosekiStudy = false;` を追加し、ルールを **`c.canOpenJosekiStudy = idle;`** とする（`canOpenTsumePlay` と同一）。
  - ローカル対局中・CSA 対局中・P2P 対局中（`allowsMoveAdvice == false`）・棋譜解析中・局面編集中・詰み探索中・検討中は無効化される。
- `UiStatePolicyManager` の `kProjections` / `kActions` へ `actionJosekiStudy` → `canOpenJosekiStudy`（`Off::Disable`）を登録し、`tst_app_capabilities` へテストケースを追加する。

### 8.2 設定項目（`src/kifu/joseki/josekisettings.h`）
[settings-service.md](settings-service.md) に従い、`Setting<T>` / `BoundedSetting<T>` で宣言する。

| キー | 型 | 既定値 | 範囲・用途 |
|---|---|---|---|
| `JosekiStudy/courseDialogSize` | `QSize` | `QSize(940, 660)` | コース一覧ダイアログの大きさ |
| `JosekiStudy/courseFontSize` | `int` | `10` | `8..24`。コース一覧の文字サイズ |
| `JosekiStudy/categoryFilter` | `QString` | `""` | 最後に選んだカテゴリ絞り込み |
| `JosekiStudy/difficultyFilter` | `int` | `0` | `0..3`（0＝すべて） |
| `JosekiStudy/lastCourseId` | `QString` | `""` | 最後に開いたコース ID |
| `JosekiStudy/studyFontSize` | `int` | `10` | `8..24`。学習画面の文字サイズ（ウィンドウサイズは盤に合わせて自動調整するため保存しない） |
| `JosekiStudy/boardSquareSize` | `int` | `48` | 学習画面の盤のマスサイズ |
| `JosekiStudy/replyMode` | `int` | `2` | `0..2`（0＝本筋、1＝ランダム、2＝未習得優先） |
| `JosekiStudy/autoAnalyzeDeviation` | `bool` | `false` | 登録外の手を指したときに自動で Shidare 解析を行うか（Phase 2） |
| `JosekiStudy/bookDrillMaxPly` | `int` | `20` | `4..100`。定跡ファイルドリルの最大手数（Phase 2） |
| `JosekiStudy/bookDrillMinRatio` | `double` | `10.0` | `0.0..100.0`。最小出現比率（%）（Phase 2） |
| `JosekiStudy/bookDrillMinFrequency` | `int` | `1` | `0..1000000`。最小出現頻度（回）（Phase 2） |
| `JosekiStudy/bookDrillUseMinValue` | `bool` | `false` | 評価値下限フィルタを有効にするか（Phase 2） |
| `JosekiStudy/bookDrillMinValue` | `int` | `-300` | `-32000..32000`。評価値下限（cp）（Phase 2） |
| `JosekiStudy/bookDrillLearnerSide` | `int` | `0` | `0..1`（0＝先手番、1＝後手番）（Phase 2） |
| `JosekiStudy/bookDrillDialogFontSize` | `int` | `10` | `8..24`。定跡暗記条件ダイアログの文字サイズ（Phase 2） |
| `JosekiStudy/bookDrillDialogSize` | `QSize` | `QSize(520, 440)` | 定跡暗記条件ダイアログの大きさ（Phase 2） |

### 8.3 自動化 API・アクセシビリティ
- `MainWindowActionPolicy`（[mainwindowactionpolicy.cpp](../../src/ui/policy/mainwindowactionpolicy.cpp)）の `kAllowedActions` に `&Ui::MainWindow::actionJosekiStudy` を追加する。
- `JosekiCourseDialog`・`JosekiStudyDialog` の主要部品には固定の `objectName` と `accessibleName` を付与し、自動化 API・スクリーンリーダーの両方から操作可能にする。

### 8.4 多言語・表記対応
- ダイアログの UI 文言はすべて `tr()` で記述し、`lupdate` で 4 言語 `.ts` を更新する（[translation-quality-policy.md](translation-quality-policy.md) 準拠）。
- 盤の座標・指し手リスト・反撃手順の表記は既存の `NotationStyle`（日本語表記 `▲７六歩` / 英語表記 `▲P-7f`）へ追従させる。

---

## 9. テスト計画と品質検証パイプライン

### 9.1 CTest 自動テスト（CI 常時実行）
1. **`tst_joseki_course_parser`**:
   - 正常コースのパース・正規化 SFEN キー照合・4 言語フォールバック
   - 異常系: `schemaVersion` 不一致、非合法手、デッドリンク、到達不能ゴール、ファイルサイズ超過、パストラバーサル、シンボリックリンク拒否、翻訳キー欠落
2. **`tst_joseki_study_session`**:
   - 解説モードの進退・分岐・ワナ閲覧
   - ドリルモードの正解・別解・手順前後による合流・`commonMistakes` 誤答・登録外の手・2 段階ヒント・Undo・相手応手選択（本筋／重み付きランダム／未習得優先）・ゴール達成判定
   - `JosekiBookStudySource` での定跡データ出題（Phase 2）
3. **`tst_joseki_study_progress`**:
   - SQLite WAL 永続化・`PRAGMA user_version`・SRS 次回日時計算・コース単位／全件リセット・破損 DB エラーハンドリング
4. **`tst_joseki_study_coordinator`**: 反撃手順の再生、モードの選び直し、間違えた手の解き直しとレッスンへの復帰、復習の進行。
5. **`tst_joseki_study_variations`（同梱の教材での変化）**:
   - 手順前後の正解と完成形への合流、途中の局面が復習の対象にならないこと、全レッスンの相手の別の応手から完成形まで進めること、後手番コースの盤の向きと初手
6. **`tst_joseki_courses`（同梱コース検証）**:
   - 同梱する全公式コースに対し、スキーマ・全手順合法性・合流整合性・4 言語翻訳キー完全一致を自動検証する。
7. **既存回帰テストの通過確認**:
   - `tst_layer_dependencies`、`tst_structural_kpi`、`tst_app_capabilities`、`tst_settings_service`

### 9.2 評価値による検証（教材作成・改訂時に実行・ctest 対象外）
[check_joseki_courses.py](../../scripts/check_joseki_courses.py) が、全コースの指し手を USI エンジンで評価し、基準に合わない手を一覧にする（あれば終了コード 1）。既定は内蔵の Shidare（50万ノード）。

```bash
python3 scripts/check_joseki_courses.py                 # 全コース
python3 scripts/check_joseki_courses.py castle_mino --verbose
python3 scripts/check_joseki_courses.py --engine /path/to/YaneuraOu --option BookFile=no_book --option Threads=8 --nodes 8000000
```

- **正解**: `acceptedMoves` が最善手より 300 を超えて悪くない。振り飛車・早石田・右四間飛車のように、戦法を選ぶこと自体で評価値が 200〜300 下がる手があるので、これより狭くしない。
- **悪手**: `commonMistakes` が最善手より 70 以上悪い。駒損や突破だけでなく、囲いの形が悪くなる手・手損も教えるので、形の悪手は 100 前後になる。70 に届かない手は悪手と呼べないので、別の手に替えるか、正解（別解）にする。
- **完成形**: `goalPositionKeys` で、学習者の側が 350 を超えて悪くない。

評価値はエンジンと探索量で数十は変わる。内蔵の Shidare で出た境目の手は、`--engine` で強いエンジンを指定して確かめる。2026-12-25 の時点（21 コース）で、やねうら王（100万ノード）では形の悪手1件が 70 に届かない（正解と完成形は0件。測るたびに数件の境目の手が入れ替わる）。解説文は機械では検査できないので、手順を変えたら、その手だけでなく前後の解説・矢印・次のレッスンの開始局面も読み直す（後手の右は７一銀・６一金、左は３一銀・４一金）。

---

## 10. ビルド・配布・ドキュメント更新範囲

- **`CMakeLists.txt`**:
  - リポジトリの `data/courses/` をビルド出力先へコピー（macOS は `Contents/Resources/courses`、その他は `<exeDir>/courses`）。
  - `install(DIRECTORY data/courses DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/shogiboardq)` を追加。
- **各プラットフォーム配布スクリプト**:
  - `scripts/build-linux.sh`（AppDir の `usr/share/shogiboardq/courses`）
  - `scripts/build-macos.sh`（`.app/Contents/Resources/courses` の検証）
  - `scripts/build-windows.ps1`（`deploy/courses` へのコピー）
  - `packaging/arch/PKGBUILD` / `packaging/ubuntu/build-deb.sh`（`/usr/share/shogiboardq/courses` の同梱確認）
- **利用ガイド（4 言語）**:
  - `docs/guide/joseki-study.html`（および `en/`・`zh-cn/`・`zh-tw/`）に、有名定跡学習・定跡ファイル暗記・カスタムコースパック公開仕様を追加する。

---

## 11. 段階的実装計画

### Phase 1: 基盤構築 ＋ パイロット 3 コース（MVP）
- `PackPathGuard`（`src/common/`）と `PrivateSqliteDb`（`src/services/`）の共通化（既存テストの無影響確認を含む）。
- `src/kifu/joseki/study/` のドメイン実装（型・パーサー・カタログ・`CoursePackStudySource`・`JosekiStudySession`・`JosekiStudyProgressRepository`）。
- `JosekiCourseDialog`・`JosekiStudyDialog`・`JosekiStudyUiController`・`JosekiModule` 配線・`AppCapabilities` / `MainWindowActionPolicy` / `JosekiSettings` の追加。
- パイロット 3 コース（`castle_mino`・`ibisha_bogin`・`furibisha_shiken`）を 4 言語付きで作成し、Shidare 検証ハーネスと `tst_joseki_courses` で品質確認。
- ビルド・配布スクリプトへ `courses/` 配置を追加。

### Phase 2: 同梱 12 コース完成 ＋ 定跡ファイル暗記 ＋ Shidare 連携
- 残り 9 コース（舟囲い・矢倉囲い・居飛車穴熊・相矢倉・角換わり・相掛かり・ゴキゲン中飛車・早石田・向かい飛車）を作成・Shidare 検証・4 言語化。
- `JosekiBookStudySource` と `JosekiBookDrillSetupDialog` を実装し、定跡ウィンドウ・定跡ツリーから手持ち定跡の暗記ドリルを起動可能にする。
- `JosekiDeviationAnalyzer`（`src/analysis/`）による登録外手の Shidare 簡易解説を実装。
- 学習画面からの「この局面から Shidare と対局する」「メイン画面で検討する」連携を実装。

### Phase 3: カスタムコースパック管理 ＋ CLI 検証 ＋ 戦型自動判定
- `JosekiCourseDialog` にカスタムコースの取り込み・書き出し・削除・フォルダを開く・再読み込み UI を追加。
- `shogiboardq-cli validate-courses <directory>` を実装。
- 同梱コースの局面キー索引を活用し、通常の棋譜閲覧・対局中に現在の戦型・囲い名を自動判定表示し、該当コースへ飛べる連携を追加（任意機能）。

### Phase 4: 公開ガイド整備 ＋ コース拡充
- 4 言語の利用ガイド（`joseki-study.html`）と画面スクリーンショットを作成。
- 現代戦法・囲いコース（エルモ囲い・雁木・横歩取り・右四間飛車・嬉野流 等）を順次追加する。
- 手順前後の正解・相手の別の応手・後手番コース（4 コース）を追加（2026-12-25）。
