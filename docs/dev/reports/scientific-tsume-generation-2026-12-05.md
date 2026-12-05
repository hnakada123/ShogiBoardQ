# 科学理論の長手数詰将棋生成への応用：定量検証と ShogiBoardQ 本体実装・70〜100手超への布石（2026-12-05）

本報告は、[tsume-generation-limit-2026-12-04.md](tsume-generation-limit-2026-12-04.md) で特定された 60 手台後半の生成限界に対し、コンピュータ将棋の既存理論にとらわれない **第1世代 6 手法および第2世代 8 手法（計 14 の異分野科学理論アプローチ）** を提案・定量検証し、実証された有効原理を ShogiBoardQ 本体（生成器・内蔵ソルバー・CLI・並列パイプライン）へ段階的に組み込んだ一連の作業記録である。

- 実装コミット 1（優先度 1・2）: `58083f5e` — `長手数詰将棋生成にゼロモード除外・非玉因果評価とDe Bruijnエクソン接合を追加する`（19ファイル、+1625 / -30 行）
- 実装コミット 2（優先度 3・70〜100手超への布石）: `3657b71b` — `70手超の詰将棋生成に向けてゼロロス成長・CV多様化・反復スプライス・長手数余詰検査を追加する`（22ファイル、+1741 / -712 行）
- 実装コミット 3（内蔵ソルバー応用・探索高速化）: `c910d40b` — `内蔵詰将棋ソルバーに反証駒優越・因果優先・探索最適化を実装`（5ファイル、+428 / -55 行）
- 実装コミット 4（フェーズ 5・第2世代異分野理論 優先度 1〜4 統合）: `f6977cfb` — `長手数詰将棋生成にポートフォリオ経済学・余詰免疫・CFG中割り・FBA2ホップ・LDI評価を追加する`（23ファイル、+2243 / -76 行）
- 実装コミット 5（フェーズ 6・第2世代理論の内蔵 df-pn ソルバー転用 優先度 1〜3 統合）: `d792ac32` — `内蔵詰将棋ソルバーに無防備合駒罰則・Settle単調プライア・主手順注入継承・空間ピグー並列df-pnを実装`（12ファイル、+1139 / -82 行）

---

## 1. 背景とベースライン実態

既存コレクション（`data/tsumeshogi/` の 3〜51手詰 25,000題 ＋ `data/tsumeshogi/extra/` の 43〜67手詰 1,104題、計 **26,104題**）を全数走査した結果、60手台後半の天井を生んでいる構造的偏りが明確になった。

1. **盤面空間の極端な片側収束**: 3手詰では 1〜5筋 `48.7%` vs 6〜9筋 `51.3%` と均等だが、51手詰では **1〜5筋が `95.8%`**、初期玉位置は **1,000題中 970題（`97.0%`）が 1筋** に集中している。
2. **周期構造の絶滅と捨て駒過密飽和**: 33〜51手詰（10,562題）で並進ポンプ `0.00%`・振動子ポンプ `0.02%`、53〜67手詰（542題）では両方 `0.00%`。一方、捨て駒率は 3〜13手詰の `21.4%` から 53〜67手詰の **`53.4%`** へ単調上昇し、駒効率は `3.23 手/攻方駒`・攻方18枚上限で頭打ちしていた。
3. **63手超での事前余詰検査の空白**: `TsumeLocalSolver` の `quickCookCheck` / `quickMainLineCookCheck` が反復深化探索の上限（63手）に合わせて 62手以上で即時リターンしており、長手数候補の明白な余詰が重い外部エンジン厳密証明へ直行していた。

---

## 2. フェーズ 1：6つの科学理論アプローチの定量検証

ShogiBoardQ のインプロセス C++ ライブラリ（`libshogiboardq_static.a`・内蔵証明数探索 `TsumeProofNumberSearch`・`TsumeRetrogradeOps`・`TsumePositionEdits`・`TsumeLineMetrics`）上に実験基盤を構築し、15〜51手詰問題集と同一の**完全厳密基準**（最短手数厳密一致・最終手を含む全主手順完全一意・全最長抵抗および最終手で攻方持駒空・全1枚除去で不要駒ゼロ）で全6理論および統合ベンチマークを検証した。

### 2.1 全6理論の総合判定サマリー

| # | 科学理論アプローチ | 判定 | 実測された主効果 | 本質的な知見・限界 |
|---|---|---|---|---|
| **⑥** | **De Bruijn グラフ・アセンブリ ＆ DMRG左掃引**（ゲノム科学・量子多体物理） | **◎ 極めて有効** | 2分17秒・960検証で **新規完全厳密 53〜61手詰 447題**（詰み比 **82.3%** 合格、異系統キメラ 236題、+18手一発ジャンプ）。高段標的では **18秒で完全厳密 69手詰 4題** を生成（既存67手記録を超過）。 | 既存26,104題の 5×5 $k$-mer の 53.3%（3×3 は 62.5%）が共有されており、2手逆算の壁を桁違いに加速。ただし71手超は既存辞書の「18枚捨て駒過密」による盤面衝突に律速。 |
| **②** | **非玉因果鎖 ＆ ゼロモード事前排除**（因果集合論・場の理論） | **◎ 極めて有効** | 同一3,600クエリ RCT（39→45手）で Baseline **62題（通過率 50.8%）** → ZeroMode単体 **86題（58.5%）** → **ZeroMode＋非玉因果鎖 89題（通過率 74.8%, +24.0pt, +43.5%増）**。 | 玉マス込みの素朴な因果鎖は連続王手で99.5%に飽和し無効（AUC 0.491）。世界線過密回避も逆効果（35.7%）。**「玉マス除外の純粋盤面/持駒因果鎖」＋「0ms成/不成ゼロモード事前排除」** のみが真の有効成分。 |
| **④** | **自己組織化臨界（SOC）と臨界多様体**（統計力学・パーコレーション） | **○ 条件付き有効** | 臨界相転移を実測（厳密51手詰の1枚除去感受率 `chi_AnyShift = 100.0%`, $E[\|\Delta L\|] = 44.13$手 vs +2金超臨界 `chi_NoMate = 0.081`, $E[\|\Delta L\|] = 2.27$手）。高駒数帯（maxAtk=24, 49→55手）で **厳密通過率 `47.4% → 60.5%`（+13.1pt）**。 | **亜臨界（不詰）からの境界跨ぎ戻しは完全反証**（324保持→跨ぎ戻し1→厳密合格0）。不詰側には残り手数勾配がないため、臨界直上（詰み側）での駒効率維持＋1枚弱化プローブのみを採用すべき。 |
| **⑤** | **CVメタダイナミクス ＆ 厳格さ＝温度レプリカ交換**（計算物理・化学） | **△ 二分**（CV有効／PT反証） | **CV谷埋め**（31→37手）：CV占有ビン **2→4（2倍）**、到達 **68→116（+71%）**、捨て駒率 **54.3%→50.1%**。<br>**レプリカ交換**（59→61+手）：All-Cold（136題, >=65:14）に対し PT（124題, >=65:4）で敗北。 | 高温（余詰・駒余り許容）で作った骨格はガラス転移的に不可逆で後から冷やせない。CV谷埋めも無制限堆積すると枯渇親に滞留するため **Well-Tempered 化（指数減衰＋上限キャップ）** が必須。 |
| **①** | **Thouless量子ポンプ／分子ラチェット**（物性物理・生物物理） | **△ 部分的有効** | 周期性定義のみから **317種の独立ラチェット素子（馬鋸的振動子等）を自律発見**。既存15手詰キャップへの **ゼロロス成長** で **110題の厳密解**（最良：**攻方4枚で21手詰、捨て駒率18.2%、効率5.25手/枚**）。 | ランダム終端キャップ接合は 7,492候補→詰み38→厳密合格0（並進対称性による遠回り余詰）。既存41〜51手詰への後付けも +2手が限界。疎な15〜25手帯からの育成に組み込むべき。 |
| **③** | **保護基・収束的合成 ＆ ネガティブ・デザイン**（有機化学・構造生物学） | **× 優位性なし（反証）** | 空間直交並置＋保護基：無持駒B＋保護基で11→19手ジャンプが 1/50 発生したが **厳密合格 0/281**。<br>多段階ネガティブ・デザイン vs B1（複数余詰27題）：平均余詰数は `4.59 → 1.37`（-70%）へ減ったが、**厳密修復数は 11/27 vs 11/27（2段目以降勝利0件）**。 | 9×9盤面では空間並置より実験⑥の局所境界一致接合が上位互換。事後修復も合流型余詰の基底状態を抜けられず、実験②の事前排除が明確に優れる。 |

### 2.2 統合ベンチマーク（実験⑦）で得られた決定的な設計指針

有効原理4種を統合した 49→55手ベンチマークでは、Baseline（厳密通過率 `56.1%`・2系統・捨て駒率 `59.7%`・効率 `3.05`）に対し、Unified Science は **厳密通過率 `100.0%`（+43.9pt）・4系統（2.0倍）・捨て駒率 `46.6%`（-13.1pt）・効率 `3.50`（+14.8%）** を達成した。一方、59→61+手帯では無制限堆積した CV バイアスが枯渇親への固執を招くことが判明し、本体実装では **Well-Tempered Metadynamics（指数減衰＋ハード上限）** として設計に反映した。

---

## 3. フェーズ 2：優先度 1・2 の ShogiBoardQ 本体組み込み（コミット `58083f5e`）

実証された即効性の高い2系統（①ゼロモード事前排除＋非玉因果鎖＋臨界駒効率、②De Bruijn エクソン・スプライサ）を本体へ統合した。

### 3.1 ゼロモード事前除外・非玉因果鎖・臨界駒効率・臨界弱体化プローブ

- `src/analysis/tsumelinemetrics.h` / `.cpp`:
  - `TsumeLineMetrics::Metrics` に `promotionZeroModes`（成・不成両王手かつ直後に玉方捕獲される攻手数）と `nonKingCausalRatio`（玉マスを除外した盤面・持駒の隣接因果結合率）を追加し、`analyzeLine()` で O(PV長) 計算。
  - `scoreNode()` にゼロモード罰則（`-28.0`）・非玉因果鎖ボーナス（`+24.0`）・臨界駒効率ボーナス（`+6.0 * min(plies / attackPieces, 6.0)`）を統合。
- `src/analysis/tsumeretrogradeops.h` / `.cpp`:
  - `hasImmediatePromotionZeroMode()` を追加し、`generatePredecessors()` で即捕獲型の成/不成ゼロモード候補を O(1) 事前除外（非ゼロモード候補が 0 件の特殊局面のみフォールバック）。
- `src/analysis/tsumeretrogradebeam.cpp`:
  - 攻方駒数が上限に近い長手数親（`plies >= 21`, `attackPieces >= maxAttackPieces - 2`）に対し、臨界上側の1枚除去弱化プローブ（`critical_weaken`、最大2件）を展開に混入。

### 3.2 De Bruijn エクソン・スプライサ本体と CLI / スクリプト統合

- `src/analysis/tsumeexonsplicer.h` / `.cpp`（新規作成、`CMakeLists.txt` 登録）:
  - 既存手順の前半偶数手（2〜20手）を `3x3+玉座標` k-mer（`kmer3x3WithKing`）および広域接点（玉位置＋着地マス＋着地駒）で索引化する `TsumeExonSplicer::ExonIndex` を実装。
  - 後半局面の手前へ前半手順を末尾から逆適用し、順方向ラウンドトリップ完全一致を保証する DMRG 左掃引 `unwindLeftSweep()`、異系統キメラ優先（`lineageKeyTail8`）、初手ゼロモード除外を実装。
- `src/analysis/tsumeretrogradebeam.h` / `.cpp`, `src/analysis/tsumeretrogradegenerator.h` / `.cpp`:
  - `donorLines`, `IngestStage::Donors`, `addDonorLine()` を組み込み、`expandNode()` から異系統スプライス候補（`exon_splice_cross` / `exon_splice`）を自動供給（チェックポイント v2 完全後方互換）。
- `src/cli/clicommandspecs.cpp`, `src/cli/clicommands.h`, `src/cli/clicommands_tsume.cpp`, `src/cli/main.cpp`:
  - `grow-tsume` に `--donor-file` および stdin 制御コマンド `donor <SFEN> moves <PV>` を追加。
  - 新 CLI コマンド **`splice-tsume`** を追加（候補高速出力および内蔵 `TsumeProofNumberSearch` による `--verify` 完全厳密証明・全1枚除去・多様性フィルタに対応）。
- `scripts/tsume_generation_plan.py`, `scripts/generate_long_tsume_collections.py`:
  - `GenerationPlan.donor_sample()`、ワーカーへの自動 `--donor-file` 供給、採択作のリアルタイム `donor ` ブロードキャスト、`--no-exon-splice` / `--donor-limit` を追加。

### 3.3 フェーズ 2 検証結果

- ビルド警告ゼロ。`ctest -R "tsume|retrograde|cli"` **13 / 13 PASS**、Python `test_tsume_*.py` **52 / 52 PASS**。
- ライブ検証: `shogiboardq-cli splice-tsume --suffix-file tsume_51ply_1000_20261204.txt --donor-file tsume_49ply_1000_20261204.txt --min-target-moves 53 --max-positions 5 --verify` で外部エンジンなし・**3.7秒**で完全厳密 53〜55手詰 5題（異系統キメラ3題）を生成。

---

## 4. フェーズ 3：70〜100手超への布石の実装（コミット `3657b71b`）

60手台後半の「18枚捨て駒過密」「片側盤面偏り」「63手超の事前検査空白」という3つの根本天井を打破するため、以下の4柱を実装し、併せて構造 KPI（全ソース 1,000行以下・長関数上限）も完全に適合させた。

### 4.1 柱 1：ゼロロス・エピタキシャル成長 ＆ 高駒効率評価

- `src/analysis/tsumeretrogradeops.h` / `.cpp`:
  - `PredecessorOptions`（`preferZeroLoss`, `zeroLossOnly`）を追加。攻方総駒数が増えない応手逆算（`retro_escape`, `retro_dropint`, `retro_moveint`）に約75%の枠を優先配分、または `zeroLossOnly` で捨て駒逆算（`retro_kingsac`, `retro_recap`）を完全除外して $\Delta A \le 0$ を保証。
- `src/analysis/tsumelinemetrics.h` / `.cpp`:
  - `Metrics` に `initialKingFile`, `zeroLossMoves`, `sacrificeRatio`, `pieceEfficiency` を追加。
  - `ScoreOptions::preferZeroLoss` を追加し、疎・高効率育成モードでは無条件の捨て駒ボーナスを廃止してゼロロス攻手ボーナス（`+3.0/手`）・高駒効率強化ボーナス（最大 `7.0 * 11.0 + 10.0`）・高捨て駒率ペナルティを適用。
  - 集団変数ビン関数 `collectiveVariableBin()`（右1-3筋/中央4-5筋/左6-9筋 × 捨て駒率3帯 × 駒効率3帯 ＝ 27ビン）を追加。

### 4.2 柱 2：Well-Tempered CV メタダイナミクス ＆ ビーム末尾系統保護

- `src/analysis/tsumeretrogradebeam.h` / `.cpp`, `src/analysis/tsumeretrogradegenerator.h` / `.cpp`:
  - Well-Tempered Metadynamics をビーム親選択（`chooseParent`）と展開（`expandNode`）へ統合：
    $$\Delta V(b) = 6.0 \cdot \exp\!\left(-\frac{V(b)}{24.0}\right), \quad V(b) \le 45.0$$
    上限を1回展開ペナルティ（`45.0`）以下に抑えることで枯渇親への固執を数学的に防止。チェックポイント JSON の `cv_bias` 保存・後方互換復元に対応。
  - `addToFrontier()` に同一末尾系統（`lineage`）の上限 `max(3, beamWidth / 3)` を追加し、ビーム内部での1系統独占を遮断。
  - 45手以上の高駒数親（`attackPieces >= maxAttackPieces - 2`）では自動的にゼロロス逆算・ゼロロススプライス優先を発動。
  - `readJson()` を `restoreFrontierFromJson()` / `restoreQueuesFromJson()` へ整理し可読性・KPI 適合を改善。

### 4.3 柱 3：鏡像対称・ゼロロス優先・反復スプライス連鎖 ＆ CLI 責務分離

- `src/analysis/tsumeexonsplicer.h` / `.cpp`:
  - `addDonorLine(..., bool includeMirrored = true)` で盤面・手順の左右鏡像反転（`file -> 10 - file`）エクソンを自動索引化。
  - 各 `PrefixExon` に `netAttackDelta`（左掃引時の攻方駒増減）・`sacrifices`・`mirrored` を記録し、`Options::preferZeroLoss` で「異系統×ゼロロス」を最優先バケットに配置。
  - 候補抽出を `collectOrderedCandidates()` へ分離。
- `src/cli/clicommands_splice.cpp`（`src/cli/clicommands_tsume.cpp` から独立分離、`CMakeLists.txt` 登録）, `src/cli/clicommandspecs.cpp`:
  - `grow-tsume` に `--prefer-zero-loss`, `--no-cv-metadynamics` を追加。
  - `splice-tsume` に `--iterations <1..20>`（`--verify` 通過作を自動的に次ラウンドの後半エクソンおよびドナー辞書へ還元し、単一目標手数指定時は中間ラウンドを踏み台として多段ジャンプ）、`--prefer-zero-loss`, `--mirror-donors` / `--no-mirror-donors`, `--min-efficiency-x10`, `--max-per-suffix` を追加。`position` イベントに `round`, `attack_pieces`, `efficiency`, `net_attack_delta`, `mirrored_donor`、各ラウンド終了時に `round_finished` イベントを出力。

### 4.4 柱 4：63手超ハイブリッド内蔵余詰検査 ＆ 長手数パイプライン統合

- `src/analysis/tsumelocalsolver.h` / `.cpp`, `src/analysis/tsumefirstmovecheck.cpp`, `tests/CMakeLists.txt`:
  - `TsumeLocalSolver` に遅延初期化の軽量 df-pn（`TsumeProofNumberSearch`, `verdictSlots = 1 << 15`）を内蔵。61手以下は従来の反復深化探索でオーバーヘッドゼロを維持しつつ、63手超（最大301手）では成/不成ペア最優先の `prioritizeAlternativeChecks()` と合計時間予算上限付きの df-pn で初手・主手順上の明白な余詰を事前検出するハイブリッド方式へ拡張。
- `scripts/tsume_generation_plan.py`, `scripts/generate_long_tsume_collections.py`:
  - `attack_piece_count()`, `piece_efficiency()`, `efficiency_metrics()`（`scripts/tsume_diversity.py` はハッシュ保全のため無変更）および `GenerationPlan.splice_seeds()` を追加。
  - `tier_params()` を 53〜69手帯（攻方20・玉方16・盤上総数34）・71手超帯（攻方22・玉方18・盤上総数36）へ段階拡張。
  - `--sparse-nursery`（ゼロロス成長優先・高効率種/ドナー優先・攻方駒上限抑制）、`--no-cv-metadynamics`、`--splice-workers` / `--splice-iterations`（内蔵 df-pn による反復 `splice-tsume --verify` 専用ワーカー混載）を追加し、`progress.json` へ駒効率統計を出力。

### 4.5 フェーズ 3 検証結果

- **ビルド・テスト・構造 KPI**:
  - `ShogiBoardQ`, `shogiboardq-cli`, 各テストターゲットすべて **警告0・エラー0**。
  - `tst_structural_kpi`: **PASS**（`clicommands_splice.cpp` 分離等により全ファイル 1,000行以下・100行超関数上限クリア）。
  - `tst_tsumeshogi_retrograde`（新設3テスト含む）, `tst_tsumeshogi_screener`, `tst_tsumeshogi_verification`: **すべて PASS**。
  - Python `test_tsume_*.py`: **53 / 53 PASS**（新設 `test_sparse_nursery_and_splice_worker_plan` 含む）。
- **実データライブ実証（外部エンジン不使用・内蔵 df-pn 完全厳密証明）**:
  - **鏡像索引拡張（疎ドナー118題）**: `exons: 882 → 1,762`（**1.998倍**）、`zero_loss_exons: 338 → 674`（**1.994倍**）、`junction_keys: 209 → 400`（**1.91倍**）。
  - **疎シード（15〜25手・効率 ≥ 3.2）の4段反復スプライス連鎖**: 67.9秒で完全厳密異系統キメラ **40題** を生成。最良作は **攻方わずか 5 枚で完全厳密 29手詰（効率 5.80手/枚、9筋玉）**。ラウンド2での自動フィードバック連鎖（`exons: 6,530 → 7,000`）および鏡像ドナー接合（`mirrored_donor: true`）を実証。
    - 攻方5枚 29手詰の実例: `2l6/3gl4/k1+S+B5/l8/9/p1+BL5/1G7/9/9 b 2r2g3s4n17p 1`（15手→+14手一発ジャンプ、不要駒0・駒余り0）
  - **全26,104題辞書（303,740エクソン・ゼロロス 27,664個）の広域接点＋ゼロロス優先スプライス**: 6秒で全辞書を索引化し、**4.3秒でゼロロス接合（`net_attack_delta = 0`）の完全厳密 69手詰**（攻方18枚・効率3.83・異系統キメラ）を含む 67〜69手詰 6題を 12.4秒で生成。
    - ゼロロス接合 69手詰の実例: `6GBB/3S1pL2/5+L1nS/5S1N1/3N2+RPk/6G+s+p/4L1+P+Pg/7+R+n/7L1 b g13p 1`（65手→+4手ゼロロス接合、不要駒0・駒余り0）

---

## 5. フェーズ 4：内蔵 df-pn ソルバーへの応用検証と本体実装（コミット `c910d40b`）

生成側で有効だった科学原理（保存量・単調性対称性、非玉因果鎖、合流促進、ゼロコスト即時判定）が、詰将棋を**解く**側（内蔵証明数探索 `TsumeProofNumberSearch` / `TsumeProof::ProofTable`）の性能向上にも寄与するかを、固定ベンチマーク上の厳密な A/B 実験で検証し、100% 健全かつ実時間ベースで優位な手法のみを本体へ実装した。

### 5.1 検証コーパスと評価基準

- **603問 7スイート固定コーパス**（タイムアウト 4,000ms/問、`-O3 -DNDEBUG`）:
  - `S1_WideShort`（50問: 5手広域フィクスチャ＋9/13/15手詰）
  - `S2_Mid21_35`（120問: 21/27/35手詰）
  - `S3_Long41_51`（120問: 41/47/51手詰）
  - `S4_Ultra55_67`（120問: extra 55〜67手詰）
  - `S5_HardNoMate`（80問: 攻方1枚除去でベースライン 1,500ノード以上の難不詰）
  - `S6_MultiRoute`（60問: +金/+銀による複数経路・余詰局面）
  - `S7_OpenSparse`（53問: 3〜7筋の中央玉・攻方10枚以下の疎局面）
- **難問回帰チェック 4問**（実利用条件の独立インスタンス、タイムアウト 15,000ms）:
  - `RealGame11`（実戦11手詰）、`Interpose31_#804`（合駒31手詰）、`Hard31_#276`（長い偽手順を持つ難問31手詰）、`Over31_59ply`（59手詰）
- **採用基準**: 全問で正解手数・詰み/不詰が 100% 一致（不一致 0・不明 0）し、ノード数だけでなく**実時間（ms）**で全体および難問に悪化がないこと。

### 5.2 A/B 検証結果（採用原理 vs 棄却原理と診断知見）

| 仮説・最適化項目 | A/B 実測知見 | 判定 |
|---|---|---|
| **反証駒優越と精密伝播**（保存量・単調性対称性） | 同一盤面（＋手番）では総駒数不変により攻め方持駒減少＝玉方持駒増加となるため不詰が単調保存される。打ち歩詰めも近接王手のみで盤面依存のため持駒変化に対し不変であり **100% 健全**。難不詰・余詰・長手数で大幅にノード削減。 | **採用** |
| **非玉因果鎖＋近接・成り/捕獲の初期 `pn`（1〜3） & 玉方移動合 `dn=2`** | 配列ソート無しで探索優先度を誘導。余詰・広域・長手数を一貫改善（`is_square_attacked` による重い不成判定は不要と判断し省略）。 | **採用** |
| **無制限探索中の深さ非依存 `EstimateTable` キー** | 手数無制限探索（第1段階）での合流を促進し、第1段階ノード数・不詰ノード数を削減。 | **採用** |
| **最終王手・残り1手玉方の `!has_legal_move()` 即判定** | 合法手ベクタ生成（`m_replies`）を排除し、分岐の多い実戦局面（`RealGame11`）を大幅高速化（-35%）。 | **採用** |
| **`prepareChildren` 厳密短絡 & 閾値余裕度 `second / 2`** | 攻め方（OR）の短絡は **即詰み（`pn == 0 && length == 0`）のみ** に限定。`length > 0` や仮定詰み（`kAssumedLength`）で短絡すると、より短い既知証明を見逃し `Hard31_#276` が 3.10M→2.09M 相当の悪化を起こすことを特定し修正。余裕度は `second / 2` が `second / 4`・`second / 8`・`0`（崩壊）に優位。 | **採用** |
| **16バイト SoA 反証表＋空表ガード＋遅延 `check_targets`** | `Refutation`（32B）から検索時に不要な `board`/`work` を `RefutationMeta` へ分離して `Proof` と同じ 16B に縮小。`m_verdicts.size() == 0` 等の空表ガードと、子ノード走査後の遅延 `check_targets` により、ノード単価をベースライン以下に抑制（`967 → 949 ns/node`）。 | **採用** |
| 3×3 局所 $k$-mer による事前指し手ソート | ノードは -5.6% 減るがハッシュ・ソート負荷が勝り実時間 **0.83x**（悪化）。 | **棄却** |
| df-pn 内部への Well-Tempered 反スラッシング訪問バイアス | df-pn の閾値制御と干渉してノード・時間とも悪化（**0.85x**）。 | **棄却** |
| 未キャッシュ近接王手への投機的 `!has_legal_move()`（Eager Mate-in-1） | 603問平均の実時間差は僅か -2%（182ms）にとどまる一方、ノード単価が +12% 悪化。さらに `Hard31_#276` では第1段階の早期終了（21K→9.6K）により偽手順上の無条件不詰登録が減り、最短確定フェーズ（`Settle 29`）が +95万ノード膨張して実時間 **+59% 悪化**（2,498ms→3,980ms）。 | **棄却** |

### 5.3 本番実装内容

- `src/analysis/tsumeprooftable.h` / `.cpp`:
  - 16バイトのホット構造体 `TsumeProof::Refutation`（`hand`, `validUpTo`, `next`）とコールド構造体 `RefutationMeta`（`board`, `work`）による反証駒優越表（`findRefutation` / `storeRefutation` / `pruneRefutations`）を実装。満杯時の仕事量ベース退避と `discardedVerdicts` 契約を維持。
  - `findVerdict` / `findProof` / `findRefutation` に空表ガードを追加し、未使用となった `Verdict::refuted` を削除。
- `src/analysis/tsumeproofnumbersearch.h` / `.cpp`:
  - `computeAttackLeafDisproofHand`, `computeAttackNodeDisproofHand`（遅延 `check_targets` 判定）, `computeDefenseDisproofHand` による精密反証駒伝播を実装。
  - `attackInitialPn`（非玉因果鎖・近接・成り・捕獲の初期 `pn`）、玉方非捕獲移動合 `dn = 2`、`judgeAfterLastCheck` の `!has_legal_move()` 化、`!attack && remaining <= 1` 即判定、`estimateDepth`、`prepareChildren` 厳密短絡、`second / 2` 余裕度を実装。
- `tests/tst_tsume_solution_search.cpp`:
  - `disproofDominanceRespectsHandAndUchifuzume` を新設（反証駒優越表の包含・手数上限・無条件上書き、打ち歩詰め＋持駒変動、7手詰から攻方持駒1枚削減した30局面での反復深化探索 `shogi::TsumeSearch` との完全一致を検証）。

### 5.4 最終前後ベンチマーク比較（HEAD ベースライン vs コミット `c910d40b`）

#### 603問 7スイート（全問 `603/603 Exact`、不一致 0、不明 0）

| スイート（問数） | ベースライン ノード | 最適化後 ノード（増減） | ベースライン 時間 | 最適化後 時間（倍率） |
|---|---:|---:|---:|---:|
| `S1_WideShort` (50) | 37,280 | 33,362 (-10.5%) | 44.1 ms | **41.9 ms** (1.05x) |
| `S2_Mid21_35` (120) | 1,826,345 | 1,754,605 (-3.9%) | 1,645.3 ms | **1,574.2 ms** (1.05x) |
| `S3_Long41_51` (120) | 2,078,097 | 1,802,284 (-13.3%) | 1,763.5 ms | **1,577.9 ms** (1.12x) |
| `S4_Ultra55_67` (120) | 2,446,681 | 2,137,600 (-12.6%) | 2,012.5 ms | **1,818.8 ms** (1.11x) |
| `S5_HardNoMate` (80) | 1,426,278 | 990,283 (**-30.6%**) | 1,466.9 ms | **960.1 ms** (**1.53x**) |
| `S6_MultiRoute` (60) | 1,503,853 | 1,188,723 (**-21.0%**) | 2,067.7 ms | **1,456.8 ms** (**1.42x**) |
| `S7_OpenSparse` (53) | 1,583,863 | 1,415,141 (-10.7%) | 1,548.5 ms | **1,416.7 ms** (1.09x) |
| **合計 (603問)** | **10,902,397** | **9,321,998 (-14.5%)** | **10,548.5 ms** | **8,846.3 ms (1.19x)** |

#### 難問4問（独立インスタンス実測）

| 問題 | ベースライン ノード | 最適化後 ノード（増減） | ベースライン 時間 | 最適化後 時間（倍率） |
|---|---:|---:|---:|---:|
| `RealGame11`（実戦11手詰） | 441,742 | 376,606 (-14.7%) | 905.5 ms | **590.0 ms** (**1.53x**) |
| `Interpose31_#804`（合駒31手詰） | 210,131 | 214,213 (+1.9%) | 196.5 ms | 204.9 ms (0.96x) |
| `Hard31_#276`（難問31手詰） | 3,110,149 | 2,182,077 (**-29.8%**) | 3,642.3 ms | **2,506.2 ms** (**1.45x**) |
| `Over31_59ply`（59手詰） | 372,589 | 342,608 (-8.0%) | 302.9 ms | **293.5 ms** (1.03x) |
| **難問4問合計** | **4,134,611** | **3,115,504 (-24.6%)** | **5,047.2 ms** | **3,594.6 ms (1.40x)** |

- **ビルド・テスト**: 警告0・エラー0。`ctest -R "structural_kpi|tsume"` **14 / 14 PASS**（`tst_tsume_solution_search`, `tst_tsume_defense_search`, `tst_tsume_play`, `tst_tsume_line_replay`, `tst_tsumeshogi_retrograde`, `tst_tsumeshogi_screener`, `tst_tsumeshogi_verification`, `tst_structural_kpi` すべて合格）。

---

## 6. フェーズ 5：第2世代 異分野理論（8アプローチ）の定量検証と優先度 1〜4 の本体統合（コミット `f6977cfb`）

第1世代アプローチの実装に続き、コンピュータ将棋の枠を超えた **8 つの異分野理論（計算機工学・経済学・免疫学・非線形力学・化学工学・形式言語理論・金融／空間経済学・アルゴリズム情報理論）** を提案し、全 26,104 題コーパスと実ライブラリ上の完全厳密基準で定量検証した。そのうち実証された優先度 1〜4 を ShogiBoardQ 本体へ統合した。

### 6.1 第2世代 全8アプローチの定量検証サマリー

| # | 異分野理論アプローチ | 判定 | 実測された主効果 | 本質的な知見・採用方針 |
|---|---|---|---|---|
| **⑦** | **金融工学・空間経済学**<br>（共分散ポートフォリオ＋リアルオプション時間価値＋空間ピグー混雑課金） | **◎ 極めて有効** | 現行 Well-Tempered CV Baseline 比で 2 帯域一貫圧勝。<br>• 31→35手 (8,000Q): Strict **8→10題 (+25.0%)**、系統 **6→8（HHI 0.19→0.14）**、未開発 4〜9筋 **1→3題（3.0倍）**。<br>• 45→49手 (8,000Q): Baseline **6題 (10.9%, Eff=3.01)** → Options+Pigou **10題 (+66.7%, 18.2%, Eff=3.20)**、CovPortfolio **9題 (+50%, Lin 5→7, HHI 0.22→0.16)**。 | 27 ビン CV のみでは捉えきれない系統間の空間特徴相関と「空きマス×攻方駒余力×残手数」の伸びしろを低コストで補完。**優先度 1 として本体統合**。 |
| **③** | **獲得免疫（免疫学）**<br>（共有「余詰エピトープ」抗体ライブラリ：双方向照合・集団免疫） | **◎ 極めて有効** | • 55〜65手真値ストリーム (N=134): `G1_3x3` 捕捉 **66.7% (6/9)**・`G2_5x5` 捕捉 **44.4% (4/9)**、いずれも偽陽性 **0.00% (0/117)**。<br>• 8スレッド×40秒実時間 RCT: Baseline **194題 (Cooks=16)** → Immune **220題 (+13.4%, 26件遮断, Cooks -43.8%)** → 併用 **227題 (+17.0%, 27件遮断, Cooks -50.0%, Lin 19→22)**。 | `pvMove` 依存を排し、両攻手（`mainMove`＆`cookMove`）合法王手＋攻方持駒単調包含で照合。さらに本体統合時の多段検証で枠外駒による偽陽性 1 件を捕捉し、**厳密盤面一致＋持駒単調支配（数学的に偽陽性 0.00% 保証）**へ昇華して **優先度 2 として統合**。 |
| **⑥** | **形式言語理論（CFG）**<br>（文法圧縮 ＆ 中間埋め込み `Infix-Splice` 演算子） | **◎ 有効（直交新演算子）**<br>※盤隅蘇生は反証 | • 26,104題解析: 持駒 Push-Pop 33,618 件の **46.8%** が距離 $\ge 4$ 手のネスト構造（平均 6.8 手）。4手文法モチーフは全 321,298 窓の **95.2%** を 3,900 ルールで被覆。コンパクト・イントロン **32,247 個** を発掘。<br>• 51〜61手 RCT: **1.5 秒で完全厳密 Infix キメラ 11 題（8 系統, 7.3 題/秒＝Prefix 7.4 題/秒と互角）** を創出（例: 57手詰の 16 手目に 4 手挿入→厳密 61手詰）。 | Prefix-Splice と直交する「手順途中が変容した新系統」を生む中割り演算子。盤隅（1g〜1i）行き止まり親の蘇生は 0/150 で反証。Prefix との並列併用として **優先度 3 で統合**。 |
| **①** | **計算機工学 × 並行理論**<br>（静的 ILP vs 0.5ms 数学的 100% 健全・局所合流検出器） | **○ 動的健全合流は有効**<br>※静的 ILP は反証 | • 静的ハッセ鎖 ILP は **AUC = 0.4362**（既存 `nonKingCausalRatio` 0.5837 以下）で反証。<br>• 動的 2-Swap は手順前後余詰に **AUC = 0.7667**、大駒遠回りリスクは同駒遠回り余詰に **AUC = 0.7745**。<br>• 全応手証明駒優越合流へ厳密化した **0.5〜0.8ms 自然免疫** は 47→53手 RCT で偽陽性 **0.00%** のまま真の余詰 **5/28 件 (17.9%)** を事前除去。 | 静的データハザード指標は棄却。**自然免疫（1-ply 非限定/成不成＋2-ply 手順前後/遠回りの全応手合流検出）**を長手数向け無料事前フィルタとして **優先度 2・3 枠へ統合**。 |
| **⑤** | **化学工学・合成生物学**<br>（触媒 TON 解析 ＆ FBA 2ホップ大域スプライス） | **○ 条件付き有効** | • 26,104題解析: 53〜67手帯で平均最大個体 TON = 5.52（Peak 10）、補酵素リサイクル率 11.5%。<br>• 63〜95手 45秒 RCT: 量産（63〜65手）は 1 ホップ反復が勝る（66 vs 39 題）が、**FBA 2ホップ一発合成が ArmA (65) を超える完全厳密 67手詰（`hops=2`, 19atk）** を直接生成。 | 1 ホップで届かない +10〜+18 手ジャンプ枠（低攻方増分 $\Delta A \le 1$・3×3 高精度接点・候補予算 15〜20%）として **優先度 4 で統合**。 |
| **⑧** | **複雑系・アルゴリズム情報理論**<br>（ベネットの論理的深度 LDI ＆ MDL） | **△ 選抜器は◎／生成誘導は×** | • 26,104題解析: 上位に「27手/6枚 (eff=4.50, LDI=78.52)」「25手/5枚 (eff=5.00, LDI=76.27)」「31手/7枚 (eff=4.43, LDI=74.57)」を自動抽出。`Spearman(K_Pos0, log2Nodes)=+0.505`。<br>• ビーム組込み（19→31手 / 19→25手）: 到達候補は増えるが余詰抑止駒まで削られ通過率が 2.0%→1.5% へ低下。 | `scoreNode()` へは意図的に非混入とし、生成後の問題集選抜・品質評価メタデータ（`mdl_bits`, `logical_depth`）専用として **優先度 4 で統合**。 |
| **④** | **非線形力学系 × 半導体物理**<br>（Fast-Slow 玉往復報酬 ＆ ラウンド定数ドーピング） | **× 探索誘導・事後ドーピングは反証** | 17〜21→29手 RCT (2,800Q): Baseline `Strict=2` に対し、Fast-Slow は到達候補 4.6 倍（8→37）ながら **Strict=0 全滅**。事後ドーピングも通過率 **60.0% → 44.4%** 悪化、2倍周期解 0。 | 玉の同一マス再訪を報酬化すると遠回り合流余詰トラップに直行するため導入見送り。 |
| **②** | **経済学・メカニズムデザイン**<br>（親局面への事前 IC 多面体マージン計測） | **× 優位性なし（反証）** | 45→47手 120 親前向きコホートで `icHandSlack` ($\rho=+0.026$), `defIcGap` ($\rho=+0.047$) いずれも無相関。45→49手 RCT (3,500Q) でも Baseline **24.8 題/min** に対し **10.5 題/min** へ半減。 | 2手逆算で盤面自体が変化するため親の +1 駒耐性は引き継がれず、プローブ負荷も逆効果。導入見送り。 |

### 6.2 70手超チャレンジで特定した幾何学的ボトルネック

59〜67手詰フロンティア（247 題）上で第1世代と第2世代統合版を 10 スレッド並列対決させたところ、既存 59〜67手詰のほぼ全題が「攻方 18 枚・1 筋極密配置」であるために、全 246,033 エクソンと照合しても 3×3 接点で左掃引が通るユニーク候補が全体でわずか **29〜31 件しか残っていない（幾何学的枯渇）** ことが判明した。したがって 71〜100手超の突破には、第2世代手法を **25〜51手帯の「疎・高効率・多筋シード育成」** へ投入して攻方 12〜15 枚の 55〜65手フロンティアを再構築したうえで反復スプライス・FBA 2ホップへ流す運用が王道となる。

### 6.3 本番統合内容（優先度 1〜4・コミット `f6977cfb`）

- **優先度 1（金融工学・空間経済学）**:
  - `src/analysis/tsumeretrogradeportfolio.h` / `.cpp`（新規、`CMakeLists.txt` 登録）: 6次元正規化空間特徴の RBF 相関（$\gamma=4.0$）による Markowitz 共分散罰則（`-42.0 * covRisk`）、リアルオプション時間価値（`+30.0 * atkSlack * freeBoard * sqrt(remainRatio) * min(5, eff)`）、空間ピグー混雑課金（`share > 0.14` へ `-55.0 * excess`）と 4〜9 筋補助（`+12.0`）、およびチェックポイント `portfolio_state`（展開履歴＋空間セントロイド）の JSON 永続化・後方互換復元を実装。
  - `src/analysis/tsumeretrogradebeam.h` / `.cpp`, `src/analysis/tsumeretrogradegenerator.h` / `.cpp`: `enablePortfolioEconomics`（既定 `true`）として統合。
  - `scripts/tsume_generation_plan.py`: `lineage_metrics()["hhi"]`, `efficiency_metrics()["non_edge_king_count"]`, `real_option_score()`, `PlanOptions.portfolio_economics` を追加（`scripts/tsume_diversity.py` はハッシュ保全のため無変更）。
- **優先度 2（自然免疫＋数学的健全な獲得免疫・集団免疫）**:
  - `src/analysis/tsumeimmunefilter.h` / `.cpp`（新規、`CMakeLists.txt`・`tests/CMakeLists.txt` 登録）:
    - 自然免疫 `detectSoundConfluence(sfen, pv, checkTwoPly, allowFinalMoveAlternatives)` を実装し、`src/analysis/tsumelocalsolver.cpp` の `quickMainLineCookCheck()` 先頭へ長手数（`n >= 15`）対象で統合（13手以下の短手数は従来の超高速反復深化探索を維持）。
    - 獲得免疫 `EpitopeLibrary`: 統合後の 25→31手多段ベンチマークで 5×5 窓では枠外駒（`6c 銀`）の有無により偽陽性 1 件が発生することを実測で特定したため、**厳密盤面（O(1) `board_key()` 整数ハッシュ＋盤面 SFEN 完全一致）＋攻方持駒単調包含＋両合法王手**（`allowFinalMoveAlternatives` 対応）へ刷新。単玉 40 枚保存則により盤面一致かつ攻方持駒 $\ge$ 学習時持駒ならば玉方持駒 $\le$ 学習時持駒が必ず成り立つため、5×5 窓と同一の余詰再現率を保ちつつ **偽陽性 0.00% を数学的に厳密保証**する（上限 8,192 件、チェックポイント `immune_epitopes` 永続化、トークン厳格検証）。
  - `src/analysis/tsumeretrogradegenerator.cpp`, `src/cli/clicommands_tsume.cpp`, `src/cli/clicommands_splice.cpp`, `scripts/generate_long_tsume_collections.py`: ワーカー間のリアルタイム `epitope <token>` ブロードキャストと新規ワーカー起動時のキャッシュ抗体注入（最大 128 件）を実装。
- **優先度 3（CFG 中間埋め込み `Infix-Splice`）＆ 優先度 4（FBA 2ホップ＋MDL/LDI 評価）**:
  - `src/analysis/tsumeexonsplicer.h` / `.cpp`: `IntronExon`・`indexCompactIntrons()`・`spliceInfixOntoLine()` および `spliceFbaTwoHopOntoLine()` / `spliceFbaTwoHopOntoPosition()` を実装。`TsumeRetrogradeBeam::enqueueSpliceCandidates()` からも `exon_infix` 候補を供給。
  - `src/cli/clicommands_splice.cpp`: `prefix` : `infix` : `fba_2hop` = 2:1:1 のラウンドロビン混成（`interleaveCandidates`）を導入し、`max_per_suffix` 上限による `infix` / `fba_2hop` の枯渇を解消。`started` / `position` / `finished` イベントに `introns`, `splice_mode`, `hops`, `infix_cut_ply`, `mdl_bits`, `logical_depth`, `skipped_immune`, `immune_epitopes` を出力。
  - `src/analysis/tsumelinemetrics.h` / `.cpp`: `initialKingRank`, `positionMdlBits`, `logicalDepthIndex` を `analyzeLine()` で算出し `grow-tsume` / `splice-tsume` の JSONL へ出力（`scoreNode()` には非混入）。
  - `src/cli/clicommandspecs.cpp`, `mcp/shogiboardq_mcp/specs.json`: `--portfolio-economics`/`--no-portfolio-economics`, `--immune-filter`/`--no-immune-filter`, `--enable-infix`/`--no-infix`, `--enable-fba-multihop`/`--no-fba-multihop` を追加し MCP 仕様 JSON を同期。

### 6.4 フェーズ 5 テスト結果・本体バイナリ実測ベンチマーク

- **ビルド・テスト・構造 KPI**:
  - `cmake --build build -j12`: 全ターゲット **警告 0・エラー 0**。
  - `tst_structural_kpi`: **PASS**（`files_over_1000 = 0`, `lambda_connect_count = 0`, `long_functions_over_100 = 24 <= 25`）。
  - `ctest --test-dir build --output-on-failure -E tst_mcp_python -j8`: **161 / 161 PASS（100%、61.79 秒）**（新設の C++ 4 テスト・Python テスト群を含む）。
  - `pytest mcp/tests/test_param_specs.py`: **32 / 32 PASS（0.69 秒）**。

#### 本体 `shogiboardq-cli splice-tsume --verify` 実測比較（同一シード・同一時間枠・完全厳密証明）

| ベンチマーク | 条件 | 採択厳密解 | 内訳（`prefix` / `infix` / `fba_2hop`） | 厳密合格率 | 速度（題/秒） | 系統数 / HHI | 平均 LDI | 獲得免疫 |
|---|---|---:|---|---:|---:|---|---:|---|
| **51手帯 → 53〜75手**（30秒枠） | Gen-1（無効） | 15 題（最大 59手） | `15 / 0 / 0` | 33.3% | 0.46 | 4 / `0.440` | 49.43 | 0 |
| **51手帯 → 53〜75手**（30秒枠） | **Gen-2（統合）** | **16 題**（最大 59手） | **`14 / 0 / 2`** | **47.1%（+13.7pt）** | **0.48** | 4 / **`0.398`** | **49.77** | 0 |
| **31手帯 → 33〜55手**（25秒枠） | Gen-1（無効） | 10 題（最大 35手） | `10 / 0 / 0` | 19.2% | 0.37 | 3 / `0.420` | 49.77 | 0 |
| **31手帯 → 33〜55手**（25秒枠） | **Gen-2（統合）** | **13 題（+30.0%）** | **`10 / 3 / 0`** | 16.7% | **0.46（+24.3%）** | **4 / `0.396`** | **51.02** | 0 |
| **61〜67手帯 → 65〜91手**（2反復） | Gen-1 / **Gen-2** | 4 題（**最大 69手**） | `4 / 0 / 0` | 2.6% / 2.4% | 0.70 / 0.55 | 4 / `0.250` | 51.09 | **抗体 13 件学習・配信** |

#### 本体 `TsumeRetrogradeBeam` + `TsumeRetrogradePortfolio` + `TsumeImmuneFilter` 統合 A/B 比較

| ベンチマーク | 条件 | 中間層成長 | 厳密解 | 余詰到達 | 免疫事前遮断（自然 / 獲得） | **免疫偽陽性** | 処理時間 |
|---|---|---:|---:|---:|---|---:|---:|
| **多段成長 25→31手**（3シード計） | Gen-1（無効） | 93 | 2 | 3 | 0 / 0 | — | 36.4 秒 |
| **多段成長 25→31手**（3シード計） | Gen-2 ポートフォリオのみ | **132（+41.9%）** | **3（+50.0%）** | 5 | 0 / 0 | — | 35.0 秒（-4.0%） |
| **多段成長 25→31手**（3シード計） | **Gen-2 フル（＋集団免疫）** | **132（+41.9%）** | **3（+50.0%）** | **2（-60%）** | **4 / 6 = 66.7%**（`2 / 2`） | **0 / 4（0.00%）** | **32.5 秒（-10.8%）** |
| **集団免疫 31→33手**（1〜9筋均衡・2W計） | 免疫なし vs **厳密盤面集団免疫** | — | 40 vs 40 | 29 → **15** | **14 / 29（W2 単体 76.9%）**（`7 / 7`） | **0 / 14（0.00%）** | 79.3s → **78.5s** |

---

## 7. フェーズ 6：第2世代異分野理論の内蔵 df-pn ソルバー転用検証および本体統合（コミット `d792ac32`）

生成側で実証された第2世代の異分野理論（①並行理論・③獲得免疫・⑥形式言語理論 CFG・⑦ポートフォリオ＆空間経済学・⑧情報理論 MDL）が、詰将棋を**解く側**である ShogiBoardQ 内蔵 df-pn ソルバー（`TsumeProofNumberSearch` / `TsumeProof::ProofTable`）の探索性能向上にも寄与するかを、固定 4 スイート（標準 603 問・難問/高反復 26 問・余詰一意性検証 113 問・短時間予算 200 問、AMD Ryzen 7 2700X 8C/16T）で **ノード数・実時間（wall-clock ms）・100% 正確性監査（誤答 0）** により定量検証し、有効と実証された優先度 1〜3 を本体へ統合した。

### 7.1 内蔵ソルバー転用・全仮説の定量検証サマリー（全実験で誤答・真の矛盾 0 件）

| 実験 | 異分野理論・適用手法 | 対象領域 | 判定 | 隔離 A/B 実測効果（vs 同一バイナリ基準） |
|---|---|---|---|---|
| **S2-v2** | **⑦ 空間ピグー混雑課金 ＋ ③ 獲得免疫（低閾値結論共有 `W=16`）＋ ポートフォリオ** | 並列 df-pn（難問 20 問） | **◎ 極めて有効（優先度 3）** | 常駐 4T で **1.75x**（対本番 **1.78x**、幾何平均 1.61x）、8T で **1.77x**（幾何平均 **1.71x**）。`Hard31_#276` は 3,472→1,586 ms（**2.19x**）、最大 **3.22x**。 |
| **S1-B** | **① 並行理論（主手順 `ProofTable` 事前注入＋検査間結論継承）＋ 自然免疫** | 余詰・一意性検証（113 問） | **◎ 極めて有効（優先度 2）** | **FP=0 / FN=0（31/31 完全一致）** のまま **ノード -40.3%・実時間 1.69x**（対本番 **1.79x**）。厳密 60 問（最悪ケース）で **1.86x**（対本番 **1.93x**）。 |
| **S1-A + S1-C** | **① 並行理論（無防備合駒 `dn += 2` ＋ `Settle` ラン限定・前世代単調半減 `pn` プライア）** | 単スレッド df-pn 汎用 | **◎ 有効（優先度 1）** | 追加メモリ 0 バイト。単調序列「玉逃げ/紐あり歩合 (1) < 移動合 (2) < 紐なし歩合 (3) < 香合 (5)」を確立し、603 問 **-1.81% ノード**、難問 20 問 **-13.9% ノード / 1.17x**、`Hard31_#276` **-20.5% / 1.24x**。 |
| **S1-C (歩)** | 単純な歩合ペナルティ（`pawnDropBaseDn = 2`） | 単スレッド df-pn | **× 反証** | 難不詰 `S5` で +7.3%、`B1_FixedHard` で **+42.8% 大悪化**。紐付き歩合は玉方の最安反証手段だった。 |
| **S3-A / S3-B** | **⑥ CFG 2-Ply 遷移 LUT (8KB, 14,000問学習) ＆ オンライン証明モチーフキラー** | 単スレッド df-pn | **× 反証** | 静的 LUT は 603 問 0.959x（不詰 +9.7% 悪化）・難問 0.903x。オンラインキラーも `pn ∈ {1,2,3}` で過剰発火し 603 問ほぼ無効果・難問不安定（`T2` で `B1` +25.8% 悪化）。 |
| **S4** | **⑧ MDL 難易度予測による動的 Phase-1 時間配分** | 短時間上限付き探索（200 問） | **× 反証** | `Spearman(MDL, log2Nodes) = +0.6249` だが単純な盤上駒数も `+0.6206`。50ms / 200ms 動的配分は固定対照群と差なし。 |

### 7.2 並列 df-pn アブレーション（空間ピグー混雑課金 × 獲得免疫共有の相乗効果）

難問 20 問（固定回帰 4 問＋発掘 16 問、常駐ワーカープール・確保済みバッファ再利用、全 260 ラン `Mis = 0`）において、各要素を単独・併用で切り分けた結果、**ピグー税による浅層ブランチの動的散開**と**獲得免疫による中堅サブツリー（`work >= 16`）の低頻度バッチ共有**が明確な相乗効果を示した。

| 構成（4 スレッド比較＋8T 参考） | T | 実時間 (ms) | vs 同一bin 1T | 幾何平均倍率 | 最重問題 (ms) | 共有 Proof / Ref | 総インポート |
|---|---:|---:|---:|---:|---:|---:|---:|
| `P0_Exp_1T`（基準 1T） | 1 | 9,825.2 | 1.00x | 1.00x | 3,472.0 | 0 / 0 | 0 |
| `R2_PortOnly_4T`（ポートフォリオ単独） | 4 | 8,543.9 | 1.15x | 1.12x | 3,034.3 | 0 / 0 | 0 |
| `R2_PigouOnly_4T`（⑦空間ピグー混雑課金単独） | 4 | 8,258.4 | 1.19x | 1.21x | 2,992.0 | 0 / 0 | 0 |
| `R2_HerdW32_4T`（③獲得免疫 `W=32` 単独） | 4 | 7,007.8 | 1.40x | 1.37x | 2,310.4 | 9,550 / 17,655 | 68,442 |
| `R2_Pigou+HerdW32_4T`（⑦＋③ `W=32` 併用） | 4 | 6,349.6 | **1.55x** | 1.55x | 2,139.9 | 9,543 / 17,710 | 72,011 |
| `R2_Pigou+HerdW16_4T`（⑦＋③ `W=16` 併用） | 4 | 5,970.2 | **1.65x** | 1.58x | 1,989.8 | 20,062 / 41,324 | 165,872 |
| **`R2_Full_W16_D12_4T`**（フル統合・4T） | **4** | **5,600.8** | **1.75x** | **1.61x** | **1,586.1** | 20,560 / 42,378 | 171,560 |
| `R2_Full_W16_D12_8T`（フル統合・8T） | 8 | 5,555.6 | **1.77x** | **1.71x** | 1,673.1 | 27,068 / 50,967 | 496,166 |

### 7.3 本番統合内容（優先度 1〜3・コミット `d792ac32`）と実測ベンチマーク

- **優先度 1（単スレッド改善・追加メモリ 0 バイト）**:
  - `src/analysis/tsumeprooftable.{h,cpp}`: `EstimateTable` に直前ラン世代参照 `findOrPrev()` を追加し、通常ランでは既存の `find()` のみ呼ぶゼロオーバーヘッド設計とした。
  - `src/analysis/tsumeproofnumbersearch.{h,cpp}`: `SearchOptions` を導入し、既定で玉方無防備合駒ペナルティ（`unguardedDropPenalty = 2`）および `settleAttack()` 有界→有界反復限定の半減 `pn` 単調プライア（`useSettlePrevPnPrior = true`）を有効化。
- **優先度 2（余詰・一意性検証の高速化）**:
  - `src/analysis/tsumeproofnumbersearch.{h,cpp}`: `keepConclusionsAcrossSolves`、`resetConclusions()`、および主手順 `pv` の全局面を `(盤面, 現攻方持駒, 残手数)`（単玉 40 枚保存則による単調支配で数学的偽陽性 0.00%）として証明表へ事前注入する `seedMainLineProofs()` を実装。
  - `src/analysis/tsumelocalsolver.cpp`: `quickCookCheck()` / `quickMainLineCookCheck()` の 63 手超 df-pn 経路で、既存の自然免疫 `detectSoundConfluence()` と併用して主手順事前注入＋検査間結論継承を有効化。
- **優先度 3（常駐並列 df-pn 探索）**:
  - `src/analysis/tsumeproofshared.h`（新規）: 経路非依存の確定 `Proof` / `Refutation` 低頻度バッチ同期ハブ `SharedLemmaHub`・`WorkerSyncState`（獲得免疫）、および 16KB 浅層混雑課金テーブル `CongestionTable`（空間ピグー税）を実装。
  - `src/analysis/tsumeparallelproofsearch.{h,cpp}`（新規、`CMakeLists.txt` 登録）: 既定 `clamp(ideal/2, 1, 4)` スレッドの常駐ワーカープール（確保済み `ProofTable` 再利用、空間ピグー課金 `depth <= 12`＋獲得免疫 `work >= 16` 共有＋ポートフォリオ多様化＋暫定最短手数共有）を実装。多重競合時は `timed_mutex(15ms)` で単スレッドへ自動フォールバックし、`shared_ptr`＋`qAddPostRoutine`＋`requestAbort()` で終了時安全性を保証。
  - `src/analysis/tsumesolutionsearch.cpp`, `src/analysis/tsumedefensesearch.cpp`: 証明数探索タスクを `TsumeParallelProofSearch::acquireSharedPool()` へ統合。
- **ビルド・テスト・構造 KPI**:
  - `cmake --build build -j12`: 全ターゲット **警告 0・エラー 0**。
  - `tst_structural_kpi`: **PASS**（`files_over_1000 = 0`, `delete_count = 1`, `lambda_connect_count = 0`, `long_functions_over_100 = 24 <= 25`）。
  - `ctest --test-dir build --output-on-failure -E tst_mcp_python -j8`: **161 / 161 PASS（100%、71.02 秒）**（`tests/tst_tsume_solution_search.cpp` に新規 4 テストを追加、計 38/38 PASS）。

#### 本番ビルド済みオブジェクト実測ベンチマーク（統合前後比較・全問誤答 0）

| ベンチマーク | 統合前（旧既定 1T） | 統合後（本番オブジェクト） | 改善効果 | 一致監査 |
|---|---|---|---|---|
| **優先度 1：標準 603 問 (1T)** | 7,680,125 nodes / 7,305.9 ms | **7,541,193 nodes (-1.81%) / 7,301.1 ms** | 1.001x（退行なし） | **0 ミス** |
| **優先度 1：難問 20 問 (1T)** | 7,537,120 nodes / 9,877.4 ms | **6,476,378 nodes (-14.1%) / 8,505.4 ms** | **1.16x**（`Hard31_#276`: 3,386→2,694 ms, **1.26x**） | **0 ミス** |
| **優先度 2：余詰・一意性検証 113 問** | 7,831,766 nodes / 7,732.5 ms<br>（厳密 60 問: 1,911.7 ms） | **4,792,503 nodes (-38.8%) / 4,643.5 ms**<br>（厳密 60 問: **1,044.0 ms**） | **1.67x**（厳密 60 問 **1.83x**） | **31/31 一致**<br>(FP=0 / FN=0) |
| **優先度 3：難問 20 問 (4T 並列)** | 9,877.4 ms（1T 旧既定） | **5,541.3 ms**（`TsumeParallelProofSearch(4)`） | **対旧 1T 1.78x**（対新 1T 1.53x）<br>`Hard31_#276`: 3,386→**1,474 ms (2.30x)** | **0 ミス** |

---

## 8. 全体アーキテクチャと 70〜100手超への推奨運用手順

```mermaid
flowchart LR
    A["既存厳密解プール<br>(3〜67手詰 26,104題+)"] --> B["De Bruijn 鏡像・ゼロロス＆イントロン索引<br>(TsumeExonSplicer)"]
    A --> C["疎・多筋・短〜中手数シード<br>(15〜45手・高駒効率)"]
    C --> D["改良逆算ビーム (grow-tsume --prefer-zero-loss)<br>1) 0msゼロモード除外 & 非玉因果鎖<br>2) ゼロロス成長 & Well-Tempered CV多様化<br>3) 共分散ポートフォリオ＋リアルオプション＋ピグー税<br>4) 自然免疫 (0.5ms健全合流) & 63手超ハイブリッド検査"]
    D -->|"4〜5手/枚の疎・多系統エクソン群"| B
    B -->|"混成スプライス (splice-tsume --iterations --verify)<br>Prefix : CFG Infix : FBA 2-Hop = 2:1:1"| IM["獲得免疫 (EpitopeLibrary)<br>厳密盤面＋持駒単調支配・偽陽性0.00%<br>ワーカー間リアルタイム集団免疫共有"]
    IM --> E["完全厳密証明<br>(最短手数・完全一意・駒余り0・不要駒0)"]
    E -->|"余詰エピトープ学習・配信"| IM
    E -->|"新規厳密解を次ラウンド後半＆辞書へ還元"| B
    E -->|"MDL / 論理的深度 (LDI) 付与・選抜"| A
```

### 8.1 Step 1：疎・高効率の中間エクソン母集団を育成する

```bash
python3 scripts/generate_long_tsume_collections.py \
  --engine /path/to/KomoringHeights \
  --work-dir /tmp/tsume_sparse_nursery \
  --publish-dir /tmp/tsume_sparse_out \
  --initial-seeds data/tsumeshogi/tsume_15ply_1000_*.txt data/tsumeshogi/tsume_17ply_1000_*.txt \
  --plies 19 21 23 25 27 29 31 33 35 \
  --count 300 --workers 12 --sparse-nursery --splice-workers 2 --splice-iterations 2
```

### 8.2 Step 2：育成した疎エクソン群＋既存集合を反復スプライス連鎖へ投入する

```bash
./build/shogiboardq-cli splice-tsume \
  --suffix-file /tmp/tsume_sparse_merged.txt \
  --donor-file /tmp/tsume_sparse_and_existing.txt \
  --min-target-moves 53 --max-target-moves 101 \
  --iterations 6 --prefer-zero-loss --wide-junction \
  --max-attack 22 --max-defend 18 --max-total-board-pieces 36 \
  --verify --verify-timeout-ms 3000 --max-positions 200 \
  --output-path /tmp/tsume_70plus_spliced.txt
```

---

## 9. 導入を見送ったアプローチ（反証記録）

今後の再検討時の重複作業を避けるため、実験で優位性が否定された手法を明記する。

### 生成側（第1世代）
- **「厳格さ＝温度」のレプリカ交換（Parallel Tempering）**: 余詰・駒余り許容の高温側で伸ばした骨格は合流型余詰のガラス状態となり、低温側へ戻しても修復できず全低温ベースラインに明確に敗北。
- **亜臨界（不詰）プールからのランダム強化（SOC 下側歩行）**: 不詰領域には残り手数勾配が存在せず、跨ぎ戻しからの厳密合格は 0/324。
- **多段階ネガティブ・デザイン事後修復**: 2段目以降の厳密修復成功は 0/27。合流型余詰は事後修復ではなく事前排除（ゼロモード除外＋非玉因果鎖）で防ぐべき。
- **無関係な2作品の単純空間並置＋保護基**: 9×9盤面の狭さゆえ厳密合格 0/281。De Bruijn 局所境界一致スプライスが完全な上位互換。

### 生成側（第2世代）
- **経済学・メカニズムデザイン（親局面への事前 IC 多面体マージン計測）**: 2手逆算で盤面配置自体が変化するため親の +1 駒耐性（`icHandSlack`, $\rho=+0.026$）は延長収量へ引き継がれず、プローブ負荷により実時間収量が 24.8→10.5 題/min へ半減。
- **非線形力学 Fast-Slow 玉往復報酬 ＆ 事後ランダムドーピング**: 逆算ビームで玉の同一マス再訪を報酬化すると遠回り合流余詰トラップへ直行（到達候補 4.6 倍ながら Strict=0 全滅）。事後障害駒ドーピングも通過率を 60.0%→44.4% へ悪化。
- **静的データハザード（RAW/WAR/WAW）ハッセ鎖 ILP**: 既存 `nonKingCausalRatio`（AUC 0.5837）に劣る AUC 0.4362。動的健全合流検出（自然免疫）が上位互換。
- **ビーム探索誘導用の低 MDL 強バイアス**: 生成途中に少駒・簡潔配置を強く課すと余詰抑止駒まで削られて厳密通過率が低下（2.0%→1.5%）。MDL / LDI はポストキュレーション専用とすべき。

### ソルバー側（第1世代）
- **3×3 局所 $k$-mer 事前指し手ソート**: ノードは -5.6% 減少するもののハッシュ・ソートコストが超過し実時間 0.83x へ悪化。
- **df-pn 内部への Well-Tempered 反スラッシング訪問バイアス**: df-pn の閾値制御と干渉し実時間 0.85x へ悪化。
- **未キャッシュ近接王手への投機的即詰み検出（Eager Mate-in-1）**: ノード単価 +12% 悪化に加え、長い偽手順を持つ難問（`Hard31_#276`）で第1段階の早期終結が `Settle` 時の無条件不詰再利用を減らし +59% 悪化。

### ソルバー側（第2世代）
- **単純な歩合ペナルティ（`pawnDropBaseDn = 2`）**: 紐付きの有効な歩合は玉方の最安反証手段であり、一律に後ろへ回すと難不詰 `S5` で +7.3%、`B1_FixedHard` で +42.8% ノードへ大悪化。紐なし無駄合限定ペナルティ（`unguardedDropPenalty = 2`）のみが有効。
- **静的 2-Ply CFG 玉相対遷移 LUT（8KB・14,000問学習）**: 既存 `attackInitialPn()` へコーパス統計バイアスを重ねると不詰局面で偽の詰み筋を深掘りし（`S5` +9.7% 悪化）、参照コスト +35 ns/node も超過して 603 問 0.959x・難問 0.903x へ悪化。
- **オンライン証明成功モチーフ・キラー表（1KB）**: `pn ∈ {1, 2, 3}` の狭い値域ではキラー昇格が過剰発火（540万〜625万回）して弁別力を失わせ、603 問でほぼ無効果（-0.02% / +0.20%）、難問で閾値依存の不安定な悪化（`B1` +25.8%）を招いた。
- **MDL 難易度予測による動的 Phase-1 時間配分**: `Spearman(MDL, log2Nodes) = +0.6249` は単純な盤上駒数（`+0.6206`）とほぼ同等であり、50ms / 200ms 厳格予算での動的配分は固定対照群と差がなく優位性なし。

---

## 10. 関連ファイル・文書

- 前提計測報告: [tsume-generation-limit-2026-12-04.md](tsume-generation-limit-2026-12-04.md)
- 生成器設計: [tsumeshogi-generator.md](../tsumeshogi-generator.md)
- 問題集生成手順: [tsumeshogi-collection-generation.md](../tsumeshogi-collection-generation.md)
- 生成コア実装: `src/analysis/tsumeexonsplicer.{h,cpp}`, `src/analysis/tsumeimmunefilter.{h,cpp}`, `src/analysis/tsumeretrogradeportfolio.{h,cpp}`, `src/analysis/tsumelinemetrics.{h,cpp}`, `src/analysis/tsumeretrogradeops.{h,cpp}`, `src/analysis/tsumeretrogradebeam.{h,cpp}`, `src/analysis/tsumeretrogradegenerator.{h,cpp}`, `src/analysis/tsumelocalsolver.{h,cpp}`, `src/cli/clicommands_tsume.cpp`, `src/cli/clicommands_splice.cpp`, `src/cli/clicommandspecs.cpp`, `mcp/shogiboardq_mcp/specs.json`
- 内蔵ソルバー実装: `src/analysis/tsumeprooftable.{h,cpp}`, `src/analysis/tsumeproofshared.h`, `src/analysis/tsumeproofnumbersearch.{h,cpp}`, `src/analysis/tsumeparallelproofsearch.{h,cpp}`, `src/analysis/tsumesolutionsearch.cpp`, `src/analysis/tsumedefensesearch.cpp`
- スクリプト・テスト: `scripts/tsume_generation_plan.py`, `scripts/generate_long_tsume_collections.py`, `tests/tst_tsumeshogi_retrograde.cpp`, `tests/tst_tsume_solution_search.cpp`, `tests/test_tsume_generation_plan.py`
