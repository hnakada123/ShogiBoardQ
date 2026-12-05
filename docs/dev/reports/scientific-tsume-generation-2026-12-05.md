# 科学理論の長手数詰将棋生成への応用：定量検証と ShogiBoardQ 本体実装・70〜100手超への布石（2026-12-05）

本報告は、[tsume-generation-limit-2026-12-04.md](tsume-generation-limit-2026-12-04.md) で特定された 60 手台後半の生成限界に対し、コンピュータ将棋の既存理論にとらわれない **6 つの科学理論アプローチ** を提案・定量検証し、実証された有効原理を ShogiBoardQ 本体へ段階的に組み込んだ一連の作業記録である。

- 実装コミット 1（優先度 1・2）: `58083f5e` — `長手数詰将棋生成にゼロモード除外・非玉因果評価とDe Bruijnエクソン接合を追加する`（19ファイル、+1625 / -30 行）
- 実装コミット 2（優先度 3・70〜100手超への布石）: `3657b71b` — `70手超の詰将棋生成に向けてゼロロス成長・CV多様化・反復スプライス・長手数余詰検査を追加する`（22ファイル、+1741 / -712 行）
- 実装コミット 3（内蔵ソルバー応用・探索高速化）: `c910d40b` — `内蔵詰将棋ソルバーに反証駒優越・因果優先・探索最適化を実装`（5ファイル、+428 / -55 行）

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

## 6. 全体アーキテクチャと 70〜100手超への推奨運用手順

```mermaid
flowchart LR
    A["既存厳密解プール<br>(3〜67手詰 26,104題+)"] --> B["De Bruijn 鏡像・ゼロロス索引<br>(TsumeExonSplicer)"]
    A --> C["疎・短〜中手数シード<br>(15〜25手・高駒効率)"]
    C --> D["改良逆算ビーム (grow-tsume --prefer-zero-loss)<br>1) 0msゼロモード事前除外 & 非玉因果鎖<br>2) ゼロロス逆算優先 & 高駒効率評価<br>3) Well-Tempered CV多様化 & 末尾系統保護<br>4) 63手超ハイブリッド内蔵余詰検査"]
    D -->|"4〜5手/枚の疎な中間エクソン群"| B
    B -->|"反復 DMRG 左掃引スプライス<br>(splice-tsume --iterations --prefer-zero-loss --verify)"| E["完全厳密証明<br>(最短手数・完全一意・駒余り0・不要駒0)"]
    E -->|"新規厳密解を次ラウンド後半＆辞書へ還元"| B
    E -->|"採択作をコレクションへ蓄積"| A
```

### 6.1 Step 1：疎・高効率の中間エクソン母集団を育成する

```bash
python3 scripts/generate_long_tsume_collections.py \
  --engine /path/to/KomoringHeights \
  --work-dir /tmp/tsume_sparse_nursery \
  --publish-dir /tmp/tsume_sparse_out \
  --initial-seeds data/tsumeshogi/tsume_15ply_1000_*.txt data/tsumeshogi/tsume_17ply_1000_*.txt \
  --plies 19 21 23 25 27 29 31 33 35 \
  --count 300 --workers 12 --sparse-nursery --splice-workers 2 --splice-iterations 2
```

### 6.2 Step 2：育成した疎エクソン群＋既存集合を反復スプライス連鎖へ投入する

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

## 7. 導入を見送ったアプローチ（反証記録）

今後の再検討時の重複作業を避けるため、実験で優位性が否定された手法を明記する。

### 生成側
- **「厳格さ＝温度」のレプリカ交換（Parallel Tempering）**: 余詰・駒余り許容の高温側で伸ばした骨格は合流型余詰のガラス状態となり、低温側へ戻しても修復できず全低温ベースラインに明確に敗北。
- **亜臨界（不詰）プールからのランダム強化（SOC 下側歩行）**: 不詰領域には残り手数勾配が存在せず、跨ぎ戻しからの厳密合格は 0/324。
- **多段階ネガティブ・デザイン事後修復**: 2段目以降の厳密修復成功は 0/27。合流型余詰は事後修復ではなく事前排除（ゼロモード除外＋非玉因果鎖）で防ぐべき。
- **無関係な2作品の単純空間並置＋保護基**: 9×9盤面の狭さゆえ厳密合格 0/281。De Bruijn 局所境界一致スプライスが完全な上位互換。

### ソルバー側
- **3×3 局所 $k$-mer 事前指し手ソート**: ノードは -5.6% 減少するもののハッシュ・ソートコストが超過し実時間 0.83x へ悪化。
- **df-pn 内部への Well-Tempered 反スラッシング訪問バイアス**: df-pn の閾値制御と干渉し実時間 0.85x へ悪化。
- **未キャッシュ近接王手への投機的即詰み検出（Eager Mate-in-1）**: ノード単価 +12% 悪化に加え、長い偽手順を持つ難問（`Hard31_#276`）で第1段階の早期終結が `Settle` 時の無条件不詰再利用を減らし +59% 悪化。

---

## 8. 関連ファイル・文書

- 前提計測報告: [tsume-generation-limit-2026-12-04.md](tsume-generation-limit-2026-12-04.md)
- 生成器設計: [tsumeshogi-generator.md](../tsumeshogi-generator.md)
- 問題集生成手順: [tsumeshogi-collection-generation.md](../tsumeshogi-collection-generation.md)
- 生成コア実装: `src/analysis/tsumeexonsplicer.{h,cpp}`, `src/analysis/tsumelinemetrics.{h,cpp}`, `src/analysis/tsumeretrogradeops.{h,cpp}`, `src/analysis/tsumeretrogradebeam.{h,cpp}`, `src/analysis/tsumeretrogradegenerator.{h,cpp}`, `src/analysis/tsumelocalsolver.{h,cpp}`, `src/cli/clicommands_splice.cpp`, `src/cli/clicommandspecs.cpp`
- 内蔵ソルバー実装: `src/analysis/tsumeprooftable.{h,cpp}`, `src/analysis/tsumeproofnumbersearch.{h,cpp}`
- スクリプト・テスト: `scripts/tsume_generation_plan.py`, `scripts/generate_long_tsume_collections.py`, `tests/tst_tsumeshogi_retrograde.cpp`, `tests/tst_tsume_solution_search.cpp`, `tests/test_tsume_generation_plan.py`
