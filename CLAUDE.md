# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

ShogiBoardQ is a Japanese chess (Shogi) board application built with Qt6 and C++17. It supports game play, kifu (game record) management, USI engine integration for analysis, and CSA network play.

## Build Commands

```bash
# Configure and build
cmake -B build -S .
cmake --build build

# Or with ninja (faster)
cmake -B build -S . -G Ninja
ninja -C build

# Run the application
./build/ShogiBoardQ

# Command line tool used by the MCP server (no GUI)
./build/shogiboardq-cli version
# Parameters of every CLI command and automation method as JSON Schema
./build/shogiboardq-cli describe
# Version, automation socket, endpoint file, settings file, message limit, error kinds and file suffixes as JSON
./build/shogiboardq-cli environment

# Python MCP server tests (also registered in ctest as tst_mcp_python)
python3 -m pytest -q mcp/tests

# P2P対局（既定で有効。Linux・Windows・macOS。libsodium と Rust が要る。QtKeychain は任意）。通信プロセス shogiboardq-peer も cargo でビルドして同梱する
# Windows（MSVC）は libsodium の公式のビルド済みの配布物の場所を -DSODIUM_ROOT=... で渡す（docs/dev/windows-build-and-release.md 3.4節）。プレイヤー鍵を資格情報マネージャーに置く QtKeychain（任意）は
# .\scripts\build-qtkeychain-windows.ps1 -QtPrefix <Qt の場所>（Debug のアプリには -BuildType Debug）でビルドし、最後の行に出る -DQt6Keychain_DIR=... を付けて構成する（配布スクリプトは自分で行う）
# macOS は brew install rust libsodium pkg-config（docs/dev/macos-build-and-release.md 3.4節）。プレイヤー鍵をキーチェーンに置く QtKeychain（任意）は
# scripts/build-qtkeychain-macos.sh --qt-prefix <Qt の場所> でビルドし、最後の行に出る -DQt6Keychain_DIR=... を付けて構成する（配布スクリプトは自分で行う）
# P2P対局なしでビルドするとき（libsodium と Rust が要らない）は -DENABLE_P2P_PLAY=OFF
cmake -B build -S . -G Ninja -DBUILD_TESTING=ON
# 通信プロセスの依存（Cargo.lock）を変えたら、アプリに内蔵する Rust のライブラリのライセンス一覧を作り直す（tst_rust_licenses が古さを検査する）
python3 scripts/rust_licenses.py
cargo test --locked --workspace && cargo clippy --locked --workspace --all-targets -- -D warnings
./build/shogiboardq-cli verify-match --input-path /path/to/game.sbqmatch

# 定跡学習の教材（data/courses）の指し手を USI エンジンで評価し、正解・悪手・完成形が基準に合うか調べる（ctest 対象外。手順を変えたら実行する。docs/dev/joseki-study.md 9.2節）
python3 scripts/check_joseki_courses.py
# 手順前後の正解をエンジンで確かめて教材に書き込む（手順・相手の応手を変えたら実行する。docs/dev/joseki-study.md 3.5節）
python3 scripts/joseki_transpositions.py

# With static analysis
cmake -B build -S . -DENABLE_CLANG_TIDY=ON
cmake -B build -S . -DENABLE_CPPCHECK=ON

# Update translations (.ts files from source, then rebuild .qm)
cmake --build build --target update_translations
cmake --build build --target translations
```

## Architecture

### Source Organization (`src/`)

ヘッダーファイル（.h）は対応するソースファイル（.cpp）と同じディレクトリに配置されています。

- **app/**: アプリケーションエントリーポイントと合成ルート（6 モジュール構成）
  - `main.cpp` - Entry point
  - `mainwindow.cpp/.h/.ui` - Main window（`.ui` と終了確認・後始末のみ保持）
  - `mainwindowcomposer.cpp/.h`・`mainwindowcomposer_automation.cpp` - 合成ルート。起動時に 2 層 DAG（Layer 1 `AppCoreServices` + Layer 2 6 つのドメインモジュール）を依存順に生成し、モジュール間シグナルを配線する。設計: `docs/dev/composition-root.md`
  - **modules/**: 共有ドメイン基盤 `appcoreservices` と 6 つのドメインモジュール（`recordmodule`・`boardmodule`・`matchmodule`・`analysismodule`・`josekimodule`・`shellmodule`）。各モジュールが単一コンストラクタで自身の非ウィジェット部品を `std::unique_ptr` で所有し、内部配線とメニュー項目接続（`wireInternal()`・`wireMenuActions()`）を自己完結させる（実行時 UI 制御は `src/ui/controllers/` へ分離）。動作状態は `src/common/appactivitystate.h` の `AppActivityState` に 1 つだけ置き、move-only の `ActivityLease` を持つ部品だけが変更できる
  - （`MainWindowActions`・`DebugScreenshotShortcut`・`BoardSyncController`・`UsiCommandController`・`TsumeSearchUiController`・`MatchRecordSession`・`LocalGameUiController`・`SessionResetCoordinator`・`MatchCommandController` は `src/ui/controllers/` に配置、`MainWindowActionPolicy` は `src/ui/policy/` に配置）

- **core/**: 純粋なゲームロジック（Qt GUI非依存）
  - `shogiposition.cpp/.h` - 局面の値 `Position`（盤81マス・持ち駒・手番・手数）。SFEN の読み書きと指し手の適用（`apply`）はここだけ。手番側の手として局面に合うか（動かす駒の色・自分の駒を取らないか・打つ駒と打つ先）は `mismatchOf` だけで決める（棋譜の1行の `MoveRecord::play` と読み筋の `PvText` が使う）。計算のための局面はこの値で持つ
  - `shogiboard.cpp/.h` - 表示・局面編集に使う盤。`Position` を1つ持ち（`position()`）、変更をシグナルで知らせる QObject（局面の包みと知らせだけ。局面を変える規則は持たず、着手と局面編集は次の局面を `Position` で作って `replacePosition(next)` で渡す。変わったマス・駒台・手番だけを知らせる）
  - `shogitypes.h`・`piecerules.h` - 手番と駒（`Piece` は種類＋後手なら16。並びは fmv と同じ）。1組の駒の枚数 `PieceRules::setCount`（駒箱 `Position::pieceBox`・局面の駒の数の上限 `PositionValidator`・詰将棋の候補局面 `TsumeshogiPositionGenerator` で共通）・行き所のない駒 `isDeadSquare`・成れる段（敵陣） `inPromotionZone`（持将棋の敵陣も）・持ち駒の並びの規則
  - `positionvalidator.cpp/.h` - 局面の検査 `PositionValidator`（`check()`：駒の数・駒台の玉・玉の重複と有無・手番でない側への王手と、手番側の王手・合法手の数。`boardProblem()` は盤と持ち駒だけ）。validate-sfen（`SfenValidator`）・局面集・詰将棋問題一覧・対局の開始で同じ規則を使う。合法手だけを指すのは `EngineMoveValidator::applyIfLegal`。Shidare は詰み探索だけに使う
  - `sfenvalidator.cpp/.h` - SFEN の検査 `SfenValidator::validate`（手番・手数の欄と `Position::fromSfen`・`PositionValidator` の結果を値 `SfenValidation` にし、読めた局面 `position` も返す）と、合法手だけを指した後の SFEN `applyUsiMoves`。JSON にするのは cli の `SfenValidationJson`
  - `pvtext.cpp/.h` - 読み筋の値 `PvText`（`PvText::play(開始局面, USI の語, 至った手の移動先)` が局面の上で1回だけ指し、指せた手（指した側・動かした駒）と指せなかった語を持つ）。思考の表・棋譜解析・読み筋盤・詰将棋の正解手順で共通。表記は kifu の `KifuPresentation::pv`・`pvMove` が表示のたびに作る
  - `usiposition.cpp/.h` - エンジンに探索させる局面 `UsiPosition`（開始局面・指し手の列・直前の手）。kifu の `RecordLine` が作るので core に置く。position 文字列は `UsiPosition::commandFor(startSfen, moves)` だけで作る（`command()` と USI 形式の書き出し `UsiExporter` で共有）。読む側の語の分け方は `UsiPosition::split`（`Words`。"position"・"sfen"・"moves" は省け、手数の欄も省ける）だけで、`parse`・局面の文字列の SFEN `sfenOf`（接頭辞を除き startpos を平手にする）・棋譜の USI 形式の読み込み（`UsiToSfenConverter`。ファイルの中の対象の行の選択も split と `Position::fromSfen`）・局面の読み込み（`KifuLoader::loadPositionFromSfen`）・局面集ファイルの行（`PositionCollectionFile::parseLine`。前に position を書いたか `Words::positionCommand`・startpos で書いたか `Words::startpos`）が使う
  - `usiscore.cpp/.h` - USI の評価値 `UsiScore`（cp・詰み・上限下限）。エンジンが出す手番側から見た値を先手から見た値に直すのは `blackView(Turn)` だけ（評価値グラフ・棋譜解析の結果の表・CLI の analyze-kifu で共通。逆の直しは `viewedBy(Turn)`）。勝率への変換は `winRatePercent()` だけ（600 点で約 73%、詰みは 100 か 0。評価値グラフの「勝率」と棋譜解析の判定が使う）
  - `shogimove.h`・`usimove.h` - Move representation
  - `enginemovevalidator.cpp/.h` - Move legality validation（`fmv::Converter` を境界に `fmvlegalcore` のビットボード合法手生成を使う）
  - `boardcoordinates.h` - 盤面表示の座標（駒台は筋10・11、駒箱は筋12）と駒・USI の指し手の対応（表示の座標の駒・駒台と駒箱の枚数の読み `pieceAt`・`isAvailable` もここだけ）。盤のマスの幅の範囲 `BoardSquareSize`（20〜150、既定50）は `src/services/boardsquaresize.h` に置く
  - `handicaps.h` - 手合割の表（名前・JKF の preset・開始局面）と局面の手合割（`Handicaps::of(Position)`・`ofStart(開始局面の文字列)`。盤・持ち駒・手番で決め、手数は見ない）。平手かどうかは `Handicaps::isHirate` だけで判定する
  - `jishogicalculator.cpp/.h` - 持将棋の点数計算・判定 `JishogiCalculator`（駒の点数 `kMajorPiecePoints`・`kMinorPiecePoints`、敵陣に要る駒の数 `kRequiredPiecesInCamp`（`hasEnoughPiecesInCamp`）、点数の閾値 `winningPoints`・`requiredPoints` はここだけ。持将棋の点数のダイアログと入玉宣言の判定の説明 `NyugyokuJudgement` の数もここから入れる。敵陣は `PieceRules::inPromotionZone`）
  - `matchplayers.h` - 対局者（先手・後手を人間とエンジンのどちらが指すかと名前。1人分は `seat(Turn)`）
  - `shogiclock.cpp/.h` - Game clock
  - `recordtime.h` - 棋譜の1手の消費時間と累計 `RecordTime`（ミリ秒で持ち、端数があれば表記もミリ秒まで）。対局の手を棋譜に書くときは `RecordTime::wholeSeconds` で秒の単位にする（累計を秒に切り捨て、1手の秒数は前後の累計の秒の差。ローカル対局の時計・P2P対局・CSA通信対局・棋譜の途中から続けた対局で共通。端数で棋譜欄の幅が変わらない）
  - `shoginotation.h` - 筋・段・駒の表記（漢字・全角・CSA）

- **game/**: ゲーム進行・対局管理（GUI に依存しない）
  - `matchcoordinator.cpp/.h` - 対局の司令塔（開始・着手・終局・待った・中断と再開）。手順は `record()`、対局者は `players()`。開始の条件 `MatchStartOptions`（`startoptions.h`。手順 `recordLine` の `currentPly` の局面から始め、時間の決まり `time` は `start()` が盤の手番で時計に入れる。入玉宣言（人間とエンジンの bestmove win）は対局ダイアログで選んだ持将棋ルール `jishogiRule`（「なし」は nullopt で、人間は宣言できず `LocalGameChannel::acceptsDeclaration`、エンジンの宣言は27点法）で `NyugyokuJudgement::judgeDeclaration` が判定する。game は持将棋ルールの設定を読まない）。終局の行の後で棋譜の受け手の `finishRecord` を呼んでから待機に戻す。エンジンの手番で、定跡を使う対局者（`MatchStartOptions::engine(Turn).joseki`）なら `JosekiMovePicker` で定跡手を選び、`Usi::requestBookMove` で探索させずに最低1秒置いて指す（定跡は対局を始めたときに定跡ウィンドウで開いていた定跡の写し `MatchStartOptions::josekiBook`）。人間と指すエンジンが指すまでに置く間は `MatchStartOptions::engine(Turn).moveDelay`（既定は1〜3秒）。終局の結果はダイアログで知らせず、`gameEndProcessed` を受けた ui の `LocalGameUiController` が棋譜欄の上の帯に出す（文は `resultMessage(info)`。`gameOverMessage` のダイアログは、エンジンの異常による中断と、エンジンの入玉宣言の判定の説明だけ）
  - `humanvshumanstrategy` / `humanvsenginestrategy` / `enginevsenginestrategy` - 対局者の組ごとの進め方（`MatchStrategyHost` 経由）
  - `matchending.cpp/.h` - 終局の原因 `MatchCause`（ローカル対局・通信対局・P2P対局で共通。通信対局はサーバーの結果を `CsaGameProgress::endInfo` で、P2P対局は合意した結果を `P2p::GameRules::endInfo` で直す）と、原因から棋譜の終局の行・エンジンへの gameover への対応 `MatchEnding`（ここだけ。最大手数は持将棋と書き、中断を含めて勝ち負けのない終局はエンジンに draw）
  - `livematchdriver.cpp/.h` - ローカル・CSA・P2P の3つの司令塔（`MatchCoordinator`・`CsaGameCoordinator`・`P2pGameCoordinator`）が値メンバとして持つ対局の共通の手順 `LiveMatchDriver`（開始の盤面・時計・棋譜の開始・動作状態のリース、送った手の時計の停止と駒音、確定した手の盤・手順・棋譜・時計への反映、待った、3 ステップ直線終局 API `beginFinish()` → `appendEndingRecord()` → `completeFinish()` による何度呼んでも1回だけの終局）。通信のやり取りと対局者の組ごとの進め方（Strategy）は持たない
  - `matchengineseat.cpp/.h` - 対局で指すエンジン1台 `MatchEngineSeat`（枠のリース・持ち時間の出どころ・知らせの接続・終局の手順。手番は持たず、送る局面で決まる）。人間対エンジン・エンジン同士の Strategy（`GameModeStrategy::engineSeat(side)`）と通信対局（`CsaGameCoordinator`）が持つ。初期化・指し手・投了・入玉宣言勝ち・エラー（枠を取り上げられたときも）を自分のシグナルで知らせ、終局は `finish(GameOverResult)`（探索・先読みを止めて gameover と quit）で、ローカル対局・通信対局で同じ手順
  - `gamechannel.cpp/.h`・`gamechannels.cpp/.h` - 対局相手の窓口 `GameChannel` と組 `GameChannels`（ローカル・CSA 通信・P2P の 3 窓口を `std::unique_ptr<GameChannel>` で統一管理し、`active()`・`activeHasHumanPlayer()`・`activeUsesEnginePlayer()`・`isHumanToMove()`・`isInProgress()` を提供する）
  - `matchautosave.h` - 終局した棋譜の自動保存の指定 `MatchAutoSave`（ローカル対局・通信対局で同じ。形式の既定 `kifu` はここだけ。通信対局のダイアログの形式の一覧は「名前を付けて保存」と同じ表 `KifuFormats::saveTargets()` と見出し `KifuFileFilter::saveLabel()`）
  - `consecutivegameseries.cpp/.h` - エンジン同士の連続対局（局数・手番の入れ替え・次局の計画）
  - `gameboard.cpp/.h` - 対局の盤 `GameBoard`（盤を持ち、合法手を確かめて指し、指した手を棋譜の1行にする。駒を置いた知らせ `piecePlaced`（駒音。司令塔が1手につき1回 `notifyPiecePlaced` で出す: 盤に指した手は盤・棋譜・時計を更新し終えた後、通信対局・P2P対局で人間が盤で指して送った手は送ったとき））。手番は盤（`ShogiBoard::currentPlayer()`）が持つ。盤と手番だけを使う部品は `ShogiBoard` を受け取る（局面編集の `PositionEditSession` は、編集する表示の盤 `ShogiView::board()` を使う）
  - `matchrecordsink.h` - 対局の棋譜の受け手 `MatchRecordSink`（新しい棋譜 `beginRecord(MatchRecordStart)`・行の追記と取り消し・終局での確定 `finishRecord`）。ローカル・CSA・P2P の各司令塔が同じ受け手（`MatchRecordSession`）に書く（合成ルートが `GameChannels::setRecordSinkAll()` で渡す）
  - `gamestartoptionsbuilder` - 対局開始ダイアログの値の解釈

- **kifu/**: 棋譜関連（GUI に依存しない）。内部は `model/`（文書・分岐ツリー・手順値型）・`text/`（表記文法・文字コード判別）・`formats/`（形式別パーサ・エクスポータ）・`joseki/`（定跡データ・セッション・ツリー・展開・選択。結果型は `josekibookresults.h` に分離）・トップ（読み込み/保存ファサード・表記）の DAG で分割されている
  - `kifudocument.cpp/.h` - 開いている棋譜の文書 `KifuDocument`（分岐ツリー・対局情報・最後に始めた対局の対局者・上書き保存先。対局の持ち時間と開始・終了の日時は対局情報にだけ書き、別には持たない）。未保存かどうかは保存した時点との比較で求める（対局情報欄の編集は表に入れた時点で文書に入る。入力中のセル・コメント欄の未更新の本文は `Hooks`（`commitPendingEdits`・`hasPendingEdits`）で、保存・書き出し・対局の開始の前に確定し、未保存に数える）
  - `analysiscomment.cpp/.h` - 棋譜のコメントに書く1局面の解析結果 `AnalysisComment`（1項目1行の「#項目=値」。行と値の対応・解析の行の見分け・除去はここだけ。評価値・詰み・読み筋・深さ・エンジンの行は ShogiHome と同じ形で、読み筋の最初の手は「同」と書かない。表示言語によらず日本語で書く。読むときは合法手だけを上限まで指す）。書き込む・消す・開いた棋譜（`KifuDocument::recordOpened`。`replaced`・`playersChanged` より後に出る）から結果の表と評価値グラフに戻すのは ui の `KifuAnalysisCommentController`（判定・損失は `KifuAnalysisController::showStoredResults` で並んだ局面から決め直す）
  - `kifubranchtree.cpp/.h`・`kifubranchnode.cpp/.h` - 分岐ツリー `KifuBranchTree`（ルートを所有し、ノードは子を `std::unique_ptr` で所有する。木の形を変えられるのはツリーだけ。ノードの行 `record()` は読むだけで、書き換えるのはツリーの組み立てと、コメント・しおりを版を上げて知らせる `KifuDocument::setComment`・`setBookmark` だけ）。手を足すのは `addRecord(parent, RecordEntry)` だけ。構造の変更は型付きのシグナル `nodeAppended(parentId, nodeId)`・`childrenReordered(parentId)`・`subtreeRemoved(parentId, nodeId)`・`reset()` で知らせ、`beginBatchUpdate()`〜`endBatchUpdate()` の間は遅らせて順に出す（作り直しを含めば `reset()` 1回）。テストで手を足す・探す補助は `tests/branchtree_test_util.h`（`TestTree`）
  - `kifuexport.cpp/.h` - 形式ごとの書き出しの表（`KifuExport::lines`。GUI の保存・コピーと CLI の変換で共通）と、形式が書けるもの `capabilities`（変化・消費時間・コメント・しおり。変化を書けるか `writesVariations` は KIF・KI2・JKF・USEN で、CLI の convert-kifu の `variations_dropped`）・終局の行を書けるか `writesTerminal`。棋譜を形式で書くと失うもの `lossIn` を、保存の確認（`KifuSaveDialogs`）とコピーの知らせ（`KifuFileController`）が使う
  - `gameinfo.cpp/.h` - 対局情報の規則 `GameInfo`（対局者の見出し `playerKey`・`playerSide`・`playerName`・下手上手と呼ぶか `usesHandicapNames`・手合割の値 `handicapLabel`・`isHandicap`）。見出しの語は `gameinfokeys.h`（画面で訳す見出しは `GameInfoKeys::kTranslated`。`KifuPresentation::infoKey` が引く）、持ち時間の値（「無制限」を含む）は `TimeControlText`。書き出しの文脈 `KifuExportMetadata` は対局情報と開始局面だけで、CSA も対局情報だけから書く
  - `recordline.h`・`recordentry.h` - 1本の手順と1手の記録。手順の型は `RecordLine` だけ（読み込みの本譜・変化・書き出し・表示中の手順・対局の手順。末尾に終局の行を持てる）。終局の行は、勝敗を変えずに手番側の行にそろえる（`RecordEntry::forSideToMove`。手番でない側の反則負けは手番側の反則勝ち。対局・通信対局・CSA と JKF の +/-ILLEGAL_ACTION・KI2 の結果行で共通。投了などそろえられない行は記録した側のまま）。エンジンに送る局面は `usiPosition(ply)`（作れなければ nullopt）と、範囲の各局面を手順を1度だけたどって作る `usiPositions(from, to)`（たどれなければ局面だけ。棋譜解析と CLI の analyze-kifu で共通）
  - `moverecord.h` - 指す前の局面と指し手から棋譜の1行を作る `MoveRecord::play`（動かす駒を局面から決めて指し、表記は `KifMoveText::format`）。棋譜の読み込み（`KifLineBuilder::addMove`）と対局の着手（`GameBoard`）で共通
  - `kifuformat.cpp/.h` - 棋譜の形式（読み込み・保存・変換で共通の1つの enum）と判定。拡張子・形式・文字コード（`KifuEncoding`）・保存ダイアログの見出しは1つの表（`saveTargets()`・`savableNames()`・`readableSuffixes()`）で、保存・開くダイアログの絞り込み（`kifufilefilter` の `KifuFileFilter::forSaving`・`forOpening`。保存の見出し `saveLabel`・拡張子を補う `pathForSaving` も。QtWidgets を使わないので kifu に置く）と CLI・自動化 API の形式の選択肢もこの表から作る
  - `kifuloadparser.cpp/.h` - 棋譜の読み込み口（ファイルを1回読み、形式ごとの変換器へ振り分ける。ファイルの文字コードは形式によらず `KifuTextDecoder`（`kifutextdecoder`）の1つの規則で決める: BOM → 先頭のコメントの行の宣言（KIF・KI2 の `#KIF version=2.0 encoding=Shift_JIS`、CSA の `'CSA encoding=UTF-8`。宣言どおりに読めるときだけ従う）→ UTF-8・CP932・EUC-JP の判別）。指し手も終局も開始局面の指定もない棋譜（形式を判別できずに KIF として読んだ文など）は、GUI・CLI・自動化 API で同じく失敗にする。開始局面の規則 `startPositionProblem`（盤と持駒として成り立つか。玉の無い図と手番でない側に王手がかかった図は受け付ける）は、棋譜の読み込み・局面の読み込み（`KifuLoader::loadPositionFromSfen`。局面の貼り付け・局面集）・自動化 API の `position.set` で共通。局面集・詰将棋問題一覧のファイルの行は、検討・詰み探索に使う局面なので `SfenValidator` で厳しく読む
  - `kifparsetypes.h` - 読み込み結果（`KifParseResult`・形式ごとの `parse()` が返す `KifuParseOutcome`）と、読めない手の扱い（`ParseOptions`・`ParseReport`。ここだけで決める）
  - `kifusavefile.cpp/.h` - 棋譜の保存 `KifuSaveFile`（保存先の拡張子から形式と文字コードを決め、`write(path, generateLines)` で行を作らせて書く。行の先頭の文字コードの宣言は書き出しの文脈 `KifuExportMetadata::encoding` で書く。Shift_JIS で表せない文字があれば受け手に聞いて UTF-8 で作り直す。CLI の変換の出力は `writeLines`。既定のファイル名 `makeDefaultSaveFileName`）。保存で聞くダイアログは dialogs の `KifuSaveDialogs`
  - `kifuloader.cpp/.h` - 棋譜ファイル・貼り付けた棋譜・局面を読み（`KifuLoadParser` をワーカースレッドで）、`KifuDocument` を置き換える `KifuLoader`（合成ルートが1つ作り、全部の読み込みで使い回す）
  - `josekibook.cpp/.h` - 定跡のデータの値型 `JosekiBook`（局面のキー `SfenUtils::normalizeSfenKey()`（手数を除いた SFEN）から局面の登録を引く表1つ。同じ局面を手数違いで別々に登録したファイルは手数ごとの登録のまま持ち、引くときは同じ手数の登録、無ければ最初の登録を使う。大きな定跡も読めるよう、指し手を16ビットの番号にした詰めた形で持ち、`movesAt()` で `JosekiMove` に戻す（予想応手は `std::optional`。無ければ nullopt でファイルには "none"。値を書き換えて予想応手を残すのは `updateMove(..., NextMoveUpdate::Keep)`）。最後の定跡手を消すと登録も消える。棋譜で指された手を数えるのは `addPlayedMove`。やねうら王が予想応手 "none" の定跡手の後に先読みに使う手（次の局面で出現頻度、次に評価値が最も高い手）は `leadingMove()` で、定跡ウィンドウの表が予想応手の列に灰色で出す）と、やねうら王定跡形式の読み書き `JosekiBookFile::load()`・`save()`（ワーカースレッドから呼べる）と、定跡ファイルの拡張子・ダイアログの絞り込み（`JosekiBookFile::hasBookSuffix`・`fileFilter`。`josekibookfile`）
  - `josekibooksession.cpp/.h` - 開いている定跡ファイル（内部保持は `JosekiBookView` 1 本・変更状態・非同期の読み書き・履歴と前回のファイル）。合成ルートが1つ作り（`AppCoreServices::josekiBook()`）、起動時に `restoreSaved()` で前回の履歴を戻す。履歴と前回のファイルは変わるたびに設定に保存し、自動読込の設定も読み書きする（`autoLoadEnabled`）。定跡ウィンドウはそれを表示し、操作は ui の `JosekiBookController` が受ける。定跡を変える関数は、変えられないとき（`canEdit()` が false。読み書き中と、前回のファイルを初めて使うときに読み込む `restoreSaved`〜`startDeferredLoad` の待ちの間）は何もせず false・0件を返す。どの登録も保存はしない（定跡ウィンドウの「保存」で保存する）。エンジンの読み筋の登録 `registerEnginePv`（2手目を予想応手。登録済みの手は評価値・深さ・予想応手だけ書き換える。評価値は `valueOf` で詰みを ±(32000−手数)）、複数の棋譜から集めた手の登録 `importMoves`、別の定跡ファイルを足す `startMergeBook`（ワーカーで `JosekiBook::mergeFrom`。どれも保存はしない）。やねうら王バイナリ定跡 `.ybb` は `yaneuraoubinbookformat`・`yaneuraoubinbookonthefly`・`yaneuraoubinbookcodec` の 3 ファイルに分離し、1 局面あたりの上限（1,024 手）と翻訳済みエラーは `josekibookio` で統一する
  - `josekilines.cpp/.h` - 定跡と棋譜の手順 `JosekiLines`（`expand`: 表示中の局面から定跡手を表の順にたどって棋譜の変化の部分木（`KifuBranchTree::SubtreeEntry` の列）にする。手数・1局面の手の数・比率の下限で絞り、別の手順で同じ局面に着いたら止める。`firstDeviation`: 手順が定跡を外れた最初の手）
  - `josekiimport.cpp/.h` - 複数の棋譜ファイル・フォルダから定跡に登録する手を集める `JosekiImport`（`expandPaths`・`collect`。条件 `Options`（手数・先手/後手/勝った側・変化・最小出現回数・コメント）。1局で同じ局面と指し手は1回と数える。ワーカースレッドから呼べる）
  - **joseki/study/** - 定跡学習の教材・出題・進捗（エンジンと画面に依存しない。設計は `docs/dev/joseki-study.md`）。教材の型と上限 `josekicoursetypes.h`・文の言語と翻訳キー `josekicoursetext`・検査つきの読み込み `josekicourseparser`・同梱と利用者のコースの探索 `josekicoursecatalog`・取り込みと書き出し `josekicoursepackstorage`。学習の状況（未挑戦・学習中・完了・習得・復習の数）と絞り込みの規則は `JosekiCourseLibrary` だけで決める。出題は抽象の教材 `JosekiStudySource`（コースは `josekistudysource`、開いている定跡ファイルは `josekibookstudysource`、復習は `josekireview`）を状態機械 `JosekiStudySession` が読み、進捗は `JosekiStudyProgressRepository`（`joseki_study.sqlite`）に書く。反撃の再生は `JosekiRefutationReplay`、棋譜の戦型・囲いの判定は `JosekiOpeningDetector`
  - **library/** - 棋譜ライブラリの索引（`kifu_library.sqlite`）。走査 `KifuLibraryScanner`（ワーカースレッドで読むだけで、索引には書かない）と、索引・検索・戦績の `KifuLibraryRepository`。対局日は「2024年05月05日」などの書き方も kifu/text の `GameDateText`（CSA の `$START_TIME` への書き出しと共通）で読んで "YYYY-MM-DD" で入れる。索引に入れる値の決め方を変えたら `kSchemaVersion` を上げ、開いたときに前の版の値を直す（ファイルが変わらない棋譜はスキャンで読み直さない）。「対象フォルダの下の棋譜か」は `KifuLibraryFolders` だけで決める（ダイアログ・保存したときの反映・索引の整理で共通。ディスクに無いフォルダは登録したパスのまま比べる）。登録の解除は、残った対象フォルダのどれの下にもない棋譜を外す `removeOutside`、スキャンの後は `pruneAfterScan`（今ディスクに無い対象フォルダの棋譜は残す）。スキャン中に保存した棋譜はその場で索引に入れ、走査の結果では上書きも削除もしない（`KifuLibraryDialog::notifyFileSaved`）
  - **review/** - 過去の悪手の復習帳（対局をまたいで覚える、自分の悪手の問題）。1問の値 `MistakeQuestion`（`mistakequestion.h`。画面の文は持たない）と、保存 `MistakeDeck`（`mistake_review.sqlite`。同じ局面は1問にまとめ、1000 問を超えたら古いものから消す。解いた記録と次に復習する日は、定跡学習と同じ `JosekiStudyProgressRepository` の別のコース（番号は `kPracticalCoursePrefix` で始まり、定跡学習の「すべての進捗をリセット」では消えない）に置き、問題を消すときに記録も消す）
  - `josekimovepicker.cpp/.h` - 対局で指す定跡手を選ぶ `JosekiMovePicker`（条件 `JosekiPlayOptions`（`joseki/josekiplayoptions.h`。意味はやねうら王の定跡オプションに合わせる。出現の頻度・比率の下限は `josekitypes.h` の `meetsFrequencyLimits` で、定跡ツリー・暗記ドリルと共通。出現頻度の無い局面では絞らない。保存は `JosekiSettings::playOptions1/2`）に合い、局面で指せる手から、出現頻度に比例・評価値で選ぶ・先頭の手のどれかで選ぶ）
  - `kifupresentation.cpp/.h` - 画面に出す棋譜の表記 `KifuPresentation`（指し手・読み筋・終局語。ファイルやプロトコルには使わない）。棋譜の1行は値から作る（`entryLabel(RecordEntry, 指す前の局面)`。終局は `RecordEntry::terminal` から訳す。棋譜欄の手数と分岐の印は `numberedLabel`）。`RecordEntry::displayText` は棋譜の表記（KIF の指し手・終局語）で、表示の文字列を書き戻さない。日本語の指し手は `KifMoveText`（中国語の表記は、その駒名を中国語の字形にしたもの `KifuPresentation::kanji`。「言語に合わせる」の中国語の画面だけで、簡体字は步・飞・银・马・龙、繁体字は步。棋譜の表記は日本語のまま持つ）、段の漢数字は `ShogiNotation`、英語表記で移動元を付けるかは KI2 と同じ判定（`Ki2MoveNotation::annotate()` の `Annotation::sources`。合法手で決めるのでピンされた駒は数えない）。`Notation`・`Options` は `NotationStyle` の別名で、`options`・`revision` は `NotationStyle` へ転送する（表記の設定を変えるのは `NotationStyle::configure`）
  - `positioncollectionfile.cpp/.h` - 局面集ファイル（1行1局面）の規則 `PositionCollectionFile`（`parseLine`・`parse`、読めた行 `Line`）。局面集ビューア（`SfenCollectionDialog`）と詰将棋問題一覧（`TsumeCollection::parse`）で共有する。空行・`#` の行は読み飛ばし、行の語の分け方は position コマンドと同じ core の `UsiPosition::split`（`position`・`sfen`・`moves`・手数の欄は省ける）。手は USI の手だけ。position コマンドの行と startpos の行の手は指した後の局面（`Line::position()`）、SFEN だけの行の手は参考手順（`referenceMoves()`）。局面は core の `SfenValidator` で確かめ、それ以外は読めない行。ファイルを読む `readFile`（通常のファイルだけを上限まで読み、読めない理由は訳した文）と開くダイアログの絞り込み `fileFilter` も、ビューアと `TsumeCollectionSession::load` で共通
  - **formats/**: Format converters（テキストを読む。ファイルは `KifuLoadParser` が読んで渡す）
    - `csatosfenconverter`, `jkftosfenconverter`, etc. - 形式ごとに `parse(text, options)` を1つだけ持ち、`KifuParseOutcome` を返す（KIF・KI2 は `KifTextParser::parseKif`・`parseKi2`、BOD は `KifTextParser::parseBod`）
    - `kiftextparser.cpp/.h` - KIF・KI2 で共有する読み取り（行の分類・「変化：N手」の区切り・開始局面）。開始局面は最初の指し手より前の、コメントとしおりを除いた行だけから読む（コメントの語で変わらない）。読めない部分のある局面図・知らない手合割（局面図のない「その他」も）は、読み飛ばさずに棋譜全体を失敗にする（CSA の P 行も同じ）。指し手の文法は `kifmovegrammar`（KIF の手は KI2 の手＋移動元）
    - `kiflinebuilder.cpp/.h` - 全形式で共通の手順の組み立て（`KifLineBuilder`。指しながら `RecordEntry` を作る。1行は対局の着手と同じ `MoveRecord::play`）。棋譜に書かれた駒と手番（`WrittenMove`。KIF・KI2 の駒名と手番の印、CSA の駒種と符号、JKF の piece と color）が局面と違う手は、全形式で同じく `addMove` が断る
    - `*exporter` - 形式ごとの書き出し。KIF・KI2 の先頭（文字コード宣言・対局情報・盤面図）は `KifExporter::appendHeaderLines(ctx, out, HeaderOptions)` で共有し、KI2 の本譜と変化は `appendKi2Moves` の1つのループで書く
    - `kifunodereplay.cpp/.h` - 分岐ツリーのノードを指す前の局面と一緒にたどる `KifuNodeReplay`（`board()`・`mover()`・`previousTo()`・`canWrite(node)`・`advance(node)`・`branchFrom(parent)`。指せない手はノードの SFEN から取り直す）。KI2・JKF の書き出しが使う
    - `usencodec.cpp/.h` - USEN の符号表 `UsenCodec`（指し手の3文字と `UsiMove` の符号化と復号 `encodeMove`・`decodeMove`、開始局面 `encodePosition`・`decodePosition`、手順 `decodeLine`・`decodeLines`（"~" で1回だけ分けて本譜と変化の `UsenLine` にする。読めない指し手はその手前までの手と `UsenLine::unreadableMove` にし、どう扱うかは読み手の `ParseReport` が決める）、形式の判別に使う全体の形 `hasUsenShape`）。終局コードは作者の実装（mog-core-scala）に合わせて先頭の1文字で決め、反則の `i` の後ろの反則手は読むだけ（`UsenLine::illegalMove`。局面には指さない）。反則負け・反則勝ちと、符号の無い千日手・連続王手の千日手は書かない（`TerminalCodes::usen` が空。`j` は持将棋だけで、作者の実装は `j` を宣言勝ちとも読むので千日手には使わない。書けない終局は保存の確認で知らせる）。`UsenToSfenConverter` と `UsenExporter` が使う

- **analysis/**: 検討・詰み探索・棋譜解析セッション（GUI に依存しない）
  - `analysissession.cpp/.h` - 検討・詰み探索のセッション。検討中に表示中の局面が変わったら `KifuNavigationState::currentUsiPosition()`（開始局面からの手順）で送り直す
  - `kifuanalysissession.cpp/.h` - 棋譜解析の実行 `KifuAnalysisSession`（`start(KifuAnalysisRequest)`・`stop()`。枠 E1 のエンジンと動作状態「棋譜解析中」のリースを持ち、取り上げられたらやめる。局面は `RecordLine::usiPositions`。stop の後に bestmove を返さないエンジンは CLI と同じ10秒で打ち切り、訳した理由を出す。知らせは `plyStarted`・`plyAnalyzed`・`finished`・`errorOccurred`）。画面（結果の表・評価値グラフ・棋譜の移動）は ui の `KifuAnalysisController`
  - `engineanalysisrunner.cpp/.h` - 局面の列を1つのエンジンで順に解析する実行器 `EngineAnalysisRunner`（借りた `UsiEngineSession` を起動し、局面ごとに go infinite → 一定時間で stop → bestmove。候補手の数 `multiPv`（0 は送らない）と stop の後に bestmove を待つ上限 `replyTimeoutMs` は依頼で決める。`stop()` は解析中の局面の結果を待ち、`cancel()` は待たない）。GUI の棋譜解析と CLI の analyze・analyze-kifu で共通。1局面の結果 `PlyAnalysis` は `PlyAnalysisCollector` が multipv 1 の info と bestmove から作る（評価値は解析した局面の手番で先手から見た値 `blackScore` にし、GUI の結果の表・評価値グラフと CLI の analyze-kifu が同じ値を使う）
  - `josekistudycoordinator.cpp/.h` - 定跡学習の進行 `JosekiStudyCoordinator`（教材・復習の出題・相手の応手の間・反撃の再生・定跡外の手の解析。今できる操作は `ControlStates`）。定跡外の手は `josekideviationanalyzer`（`JosekiDeviationAnalyzer`）が内蔵 Shidare で短く読む
  - `matesearchposition.h` - 詰み探索に送る局面 `MateSearchPosition`（`forLine`: 途中局面は開始局面からの手順、開始局面は `attackerToMove` で玉の有無から決めた攻方の手番・手数1。`Position` で合わせ、文字列を組み立てない。CLI の `mate` も指し手の無い局面に `attackerToMove` をかける）

- **tsume/**: 詰将棋サブシステム（GUI に依存しない）。内部は `common/`（手数・検証・接合の上限定数 `tsumegeneratorlimits.h`）← `solver/`（共通探索・検証基盤）← `{play/, gen/}` の循環ゼロ DAG で分割されている
  - **solver/**: `matebackend.h`・`matequeryloop.h`・`asyncmatebackend`（`IAsyncMateBackend` / `MateEngineClientBackend` / `AsyncMateQueryDriver`）・`tsumedefensesearch`・`tsumesolutionsearch`・`tsumecomputescheduler`（Shidare の `shidare_tsume`：`shogi::TsumeSearch`・`shogi::TsumeDfpnSearch`（`kMaxPlies = 4096`）・`shogi::TsumeParallelDfpnSearch`・`shogi::solve_tsume`・`shogi::solve_tsume_defense` の Qt 非同期ラッパ）・`tsumelocalsolver`・`tsumepositionops`（`enumerateLegalReplies()` 含む）・`tsumemateengineclient`・`tsumeshogiverifier`・`tsumecertificationpipeline`・`tsumeverificationjob`（1回の問い合わせの上限で答えの出ないとき、生成は候補を捨て、CLI の verify-tsume は上限を延ばして調べ直す `OnTimeout`）・`tsumeimmunefilter`
  - **play/**: `tsumeanalysisservice`（共有判定サービス・キャッシュ統合・ソフト中断）・`tsumecollection`・`tsumebundledcollections`（付属の問題集の場所と手数ごとの一覧 `TsumeBundledCollections`。場所は配布の形や版で変わるので、設定にはパスでなく `bundled:<手数>` の名前で覚える）・`tsumecollectionsession`（続きから解く問題 `resumeIndex()`・今日の詰将棋 `daily()` もここ。どちらも日付と記録だけで決まる）・`tsumeevaluationcache`・`tsumeprogressrepository`・`tsumesqlitedb`・`tsumegamesession`・`tsumehint`・`tsumekifuexport`・`tsumelinereplay`・`tsumereplysurvey`・`tsumepiecerole`（「この駒の働きを調べる」）
  - **gen/**: `tsumeshogigenerator`・`tsumeretrogradegenerator`・`tsumeretrogradebeam`・`tsumeretrogradescreener`・`tsumeretrogradeops`・`tsumepositionedits`・`tsumeeditboard`・`tsumeexonops`・`tsumeexonsplicer`・`tsumesplicerunner`・`tsumefirstmovecheck`・`tsumelinemetrics`（ホットパス `Metrics` と CLI/キュレーション用 `ComplexityMetrics` / `analyzeComplexity()` を分離）・`tsumelineio`・`tsumegeneratorrunner`・`tsumeshogiexportheaderbuilder`

- **engine/**: USI (Universal Shogi Interface) エンジン連携（対局の仕組みに依存しない）
  - `usi.cpp/.h` - GUI から使うエンジン1台の窓口（局面の列の解析には `session()` の `UsiEngineSession` を渡す）
  - `engineslots.cpp/.h` - エンジンの枠 E1・E2 `EngineSlots`（対局・検討・棋譜解析・CSA 通信対局で共有）。リース・取り上げの知らせ・表示の消去だけを受け持つ。使う側は `acquire(owner, slot, name)` で move-only の `EngineLease`（`engine()`・`reset()`）を受け取り、持っている間だけ使う。手放すと枠を空ける（持ち主には知らせない）。ほかの持ち主が同じ枠を取った・`destroyEngines()` で全部の枠を破棄したときは、前の持ち主に `engineRevoked(owner)` で知らせる（枠にあるかは `holds(engine)`）。アプリの終了は `shutdown()` で、持ち主には同じく知らせるが、対局のエンジンの席（`MatchEngineSeat`）は `isShuttingDown()` を見て異常として扱わない
  - `usienginesession.cpp/.h` - 起動と初期化（usi〜readyok）と探索の切り替え。GUI と CLI の実行器が共有する。探索（`search(UsiSearchRequest)`）は最後に頼んだものだけを行い、探索中なら stop を送って結果を捨ててから始める（検討のやり直し・先読みの外れ・詰みの問い合わせは頼み直すだけ）。空の局面は受け付けない（false）。`stop()` は最後の依頼をすぐ終わらせて結果を届け、`cancelSearch()` は取りやめる。`startAsync()`・`probeAsync()` は値を返さず、起動の失敗は必ず呼び出しから戻った後に `errorOccurred` で知らせる（知らせる前に `quit()`・次の起動をしたら知らせない）ので、使う側は起動の途中の再入に備えない（`Usi::startEngine`・`MateOracle::start` も同じ）
  - `usiprotocolmachine.cpp/.h` - USI プロトコル状態機械（純粋な状態遷移とコマンド発行効果）
  - `thinkinginfoformatter.cpp/.h`・`enginesearchstatus.h` - info を思考の表の行（読み筋は `PvText`）と探索状況 `EngineSearchStatus`（数値のまま。info 1行ごとに `searchStatusUpdated` で1回送り、書式は表示する側が決める）にする
  - `usilineparser.cpp/.h` - 受信行（info・bestmove・checkmate・option・id）を型付きの値にする
  - `mateoracle.cpp/.h` - 詰みの問い合わせ（go mate）の部品 `MateOracle` と答え `MateAnswer`（`UsiCheckmate` からの変換は `MateAnswer::fromCheckmate` だけ）。GUI の詰み探索（`AnalysisSession` が枠のエンジンの `Usi::session()` を借りる）・CLI の mate・詰将棋の検査と生成（接続を自分で持つ）で1つ。go mate に bestmove で答えるエンジンの答えは `Unknown` にする（引き出し型問い合わせ元インターフェース `MateQuerySource` は `src/tsume/solver/matequeryloop.h`、非同期駆動ドライバは `src/tsume/solver/asyncmatebackend.{h,cpp}` に配置）
  - `engineprocessmanager.cpp/.h` - Engine process lifecycle
  - `usimatchhandler.cpp/.h` - 対局での USI のやり取り（先読みの当たりは ponderhit、外れは `UsiEngineSession::search` に頼み直す）。定跡手（`requestBookMove`）は探索させず、先読み中なら止めて、待つ時間の後で同じ `moveReady` で知らせる（「すぐ指させる」は `playBookMoveNow`）。指すまでの間（`setMoveDelay`。値は `enginemovedelay.h` の `EngineMoveDelay`）を決めていれば、早く届いた bestmove はその間が過ぎるまで持っておく（持っている手も「すぐ指させる」ですぐ指す）
  - `builtinenginedefaults.cpp/.h` - 内蔵エンジンの最初の設定 `BuiltinEngineDefaults`（設定がまだ保存されていなければ、起動時に1回だけ、おすすめの「軽め」と同じ算出のスレッド数とハッシュ（1 GB まで）を保存する）
  - `matchtimesource.cpp/.h` - エンジンの思考に使う時間の出どころ `MatchTimeSource`（ローカル対局は対局時計の `ClockTimeSource`、通信対局はサーバーの残り時間を返す `CsaGameCoordinator`、時計のない場合は `FixedTimeSource`）。時計の残りから USI の btime/wtime への換算は `usigotime` の `UsiGoTimeCalculator::fromClock` だけ（加算を足してある残りは加算を、まだ引いていない経過時間はその時間を引く。先読みする側の加算は引かない）

- **network/**: 通信対局（GUI に依存しない）。内部は `networksettings.h`（直下、CSA ログ設定キーは `services/logsettings.h` を再エクスポート）、`csa/`（CSA 通信対局）、`p2p/{peer,storage,match,lobby}/`（P2P 通信プロセス・記録・対局・ロビー）の DAG で分割されている
  - **csa/**: `csaclient.cpp/.h` - CSA protocol client（接続・ログイン・対局中の行の処理と送信・キープアライブ）。対局条件は値 `CsaGameSummary`（`csagamesummary`。持時間は `CsaGameSummary::Time`）で知らせ、Game_Summary の行は読み取り器 `CsaGameSummaryReader`（`csagamesummaryreader`。1行ずつ `read()` に渡し、読み終え・上限超えを状態で返す。ソケットを持たないので単体で試せる）が読む
  - `csalogin.cpp/.h` - ログインの規則 `CsaLogin`（ID・パスワード（CSA サーバープロトコル 3.1）とゲーム名（shogi-server）の検査 `check()` が問題の種類 `Issue` を返し、通信対局のダイアログは文に直すだけ。LOGIN に送るパスワードにゲーム名と手番の希望を載せる `passwordField()`）
  - `csagamecoordinator.cpp/.h` - CSA game coordination（手順と持ち時間と手番は `CsaGameProgress`。対局の状態 `gameState()` は持たずに、接続の段階を `CsaClient::ConnectionState` から、対局中・終局後・失敗を司令塔の段階 `Phase` から求める）。棋譜はローカル対局と同じ受け手（`MatchRecordSink`）に書き、動作状態も自分で持つ（接続してから通信対局を続ける間（`sessionContinues()`。ログアウト・失敗・予定の対局数を終えるまで）は `DuringCsaConnection` で、局と局の間は棋譜を見る・保存するだけ。対局の間は、棋譜を作ってから `DuringCsaGame` にし、終局では棋譜を確定してから接続中に戻すか手放す。`MatchCoordinator` と同じ順。局と局の間の「中断」（`CsaGameChannel::breakOff`）と「新規」はログアウトする）
  - `csagameseries.cpp/.h`・`csaverdictwait.cpp/.h` - 1つの接続（再接続を含む）で続ける対局の数と終局後の再接続の待ち `CsaGameSeries`、解釈できない指し手行の後のサーバーの裁定の待ち `CsaVerdictWait`（仕様 3.4）。対局条件の受け入れの判断とログの文は `CsaGameSummary::unsupportedReason`・`conditionLines`。LOGIN のパスワードを伏せるのは `CsaClient` だけ
  - `csagamechannel.cpp/.h` - 通信対局の窓口 `CsaGameChannel`（`GameChannel` の実装。操作はサーバーへ送り、入玉宣言の成否はサーバーが判定する）

- **P2P対局（`ENABLE_P2P_PLAY`、既定 ON。2026-11-14 に実験版から正式な機能にし、配布物にも入れた）**: 仕様は `docs/dev/p2p-game-spec.md`、開発方針は `docs/dev/p2p-development-strategy.md`、バイト列と JSON の形（決定的CBOR・フレーム・招待文字列・合言葉・IPC・表示名の表・共通の試験入力）は `protocol/` に1つだけ置く。対局の相手は招待で決める（不特定の相手との公開募集は実装仕様の第5版でやめた。DHT・GossipSub は持たない）。別のソフトウェアが互換の実装を作るための仕様書は `docs/dev/p2p-interop-spec.html`（`protocol/` の取り決めと、交渉・対局・再接続・証跡の検証の手順を1つにまとめたもの。フレーム・手順・定数を変えたら同時に直す。英語・簡体字・繁体字の訳 `docs/{en,zh-cn,zh-tw}/dev/p2p-interop-spec.html` も同じ版で同時に直す（正本は日本語版）。直したら冒頭の文書の版（変えた日の日付。同じ日の2回目からは `.1`）を上げ、付録 B の変更履歴に1行足して、互換実装の修正が要るかを書く。プロトコルの版を上げる決まりは 1.5節）。後続の案（協力ノードを使う合言葉・友だち一覧）は `docs/dev/p2p-invite-code-and-friends.md`。アプリ名・設定ファイル・自動化 API のソケットの名前は `src/services/appidentity.h` の1か所（P2P対局は実験版リポジトリ ShogiBoardQ-P2P で別の名前にして開発し、2026-11-11 に通常版へ取り込んで通常版の名前に戻した。開発方針 11.3節）
  - `src/game/p2p/` - ソケットも GUI も使わない部分（headless の CLI からも使う）: 決定的CBOR `P2p::Cbor`（`p2pcbor`）、条件・状態・開始合意・結果の値（`p2pprotocol`。状態と両方の承認の組 `SignedState` の読み書き（`[State, 先手の承認, 後手の承認]`）は `toCbor`・`fromCbor` の1組で、承認の厳しさは用途で選ぶ（再接続の照合は両方 64 バイト、証跡・ジャーナルは 64 バイトか空）。ルール `RulesTerms` は先手・後手の対局者の種別 `PlayerKind`（人間・エンジン）を持ち、双方が署名する開始合意の `rulesHash` に入る。双方人間の値は版 1 の Rules と同じバイト列）、Ed25519 と保護付きメモリ（`p2psignature`。libsodium）、表示名の判定（`p2pdisplayname`。表は CMake が `protocol/displayname-v1.txt` から生成。`QString::fromUtf8` は先頭の BOM を消すので、判定は受け取ったバイト列で行う）、フレームの外枠と payload（`p2pframes`）、着手の検査と時計の算術と棋譜から決まる終局（`p2pgamerules`）、証跡と検証（`p2pevidence`・`p2pevidenceverifier`）、開始までの交渉 `P2p::Negotiation` と開始後の対局 `P2p::Match`（どちらも送るフレームと知らせを返す純粋な状態機械。時刻は関数で受け、`tick()` で期限を確かめる。対局者の種別は、募集側は HELLO（エンジンのときだけ、末尾に種別を足した版 2 の形）で、申込側は START_AGREEMENT の Rules で伝える。HELLO の対応する版の一覧は `[1, 2]`（`kVersionPlayerKinds`）で、エンジンが指す対局を、版 1 だけの相手とは始めない（`UNSUPPORTED_VERSION`）。自分の消費時間・相手の手番の観測・切断の時間の記録は値 `P2p::MatchTimer`、双方が署名した手順と、そこから決まる終局（手を足すたびに1度だけ求める）は `P2p::SignedLine`、制御メッセージの通し番号・署名・1局の件数は `P2p::ControlChannel`。`Match` の状態は段階 `Phase` と、再接続の間の照合の段階 `Resync` で持つ。棋譜から終局が決まった局面（`isDecidedByRecord`）では手を作らず、相手のその後の手も承認しない（`INVALID_MOVE`。証跡の検証も、終局の後に続く State を規則違反とする）。終局の判定は1手ずつ足す `GameRules::TerminalJudge`（対局と検証で共通）。交渉から対局への引き継ぎは `Negotiation::matchSetup()`）、結果の確定のしかた `P2p::Settlement` とジャーナル・履歴に書く語（`p2psettlement`）、ジャーナルの件の形と読み戻し（`p2precordkinds`。書くのは `P2p::Match`、読み戻すのは `RecordKinds::replay` で、保存先の復旧が使う）
  - `src/network/p2p/` - 通信プロセスの起動と IPC `PeerProcess`（`peeripc` が受けたメッセージの形を、フィールドを1つずつ確かめながら型に読む（`readReply`・`readNotification`）。`PeerProcess` は読めた型だけを知らせ、JSON を外へ出さない）、通信プロセスの起動のしかた `PeerConfinement`（`peerconfinement`。引き継ぐ環境・ハンドルと OS ごとの権限の制限はここだけで決める。Linux と macOS は空の環境で記述子を引き継がずに起動するだけで（macOS は `Reach::Internet` のとき `--no-loopback` を足す）、Windows は AppContainer・ジョブ・子プロセスの禁止・緩和ポリシーを `CreateProcess` の属性で掛け、返したものをプロセスの終わりまで持つ。同じ LAN へ出る能力は、ローカルのネットワークを使うとき（`Reach::LocalNetwork`）だけ渡す。hello の `mechanisms` と照らす必須の名前は `requiredMechanisms()`）、プレイヤー鍵の保管 `P2pIdentityStore`（OS の鍵の保管庫の項目は保存先ごとに別 `keychainItemKey`）、同じ PC のプレイヤーの保存先 `P2pPlayerSlot`（1人目は `p2p/`、2人目からは `p2p-2/`…。同じ PC でアプリをいくつも動かすと、「P2P対局」を開いた順に `P2pPlayerProfile::acquire` が空いている最初の番号にする。利用者に選ばせない。2人目からは `P2pWindow` の題名と上の案内に出し、表示名も `NetworkSettings::p2pDisplayName(player)` で別に覚える）、プレイヤーの保存先 `P2pPlayerProfile`（ロックと、対局の記録・既知の相手・プレイヤー鍵の持ち主。開く `open` でジャーナルを復旧する）、対局の記録 `P2pRecordStore`（ジャーナル・証跡・履歴）、所有者だけが読み書きできる原子的な書き込み `P2pOwnerFile`（鍵・記録・既知の相手で共通）、既知の相手 `P2pKnownPeers`（変わったら `changed`、友だちの組が変わったら `friendsChanged` で知らせ、「相手」タブと友だちの在席が読み直す）、司令塔 `P2pGameCoordinator`（交渉と対局を盤・時計・棋譜・動作状態・証跡へつなぐ。送り先は `P2pTransport`。自分の手は、人間が盤で指すか、登録エンジンが指す（`PlayerSetup`）: エンジン制御は `P2pEngineController`（`src/network/p2p/match/p2penginecontroller.{h,cpp}`。`src/network/networkengineplayer.{h,cpp}` の `NetworkEnginePlayer` 経由で `MatchEngineSeat` の枠 E1 を管理）に分離し、交渉開始時に起動して初期化が済むまで開始署名を送らない（`isEngineStarting`）。エンジンに送る局面と持ち時間（`MatchTimeSource`）は `P2pEngineController` が双方の署名した手順と残り時間から作り、エンジンの手も相手の承認を受けてから盤に指す。指せない手は送らずに投了、エンジンの異常は中断（結果未確定）。回線が切れている間に投了・指せない手・入玉宣言で答えたら、持っておいてつなぎ直したときに送る（`onMatchResumed`）。知らせは `engineNotice`）、通信プロセスの窓口 `P2pLobbyService`（通信プロセスの起動・停止、招待と、開いた接続の振り分け。IPC の要求と応答・通知は `PeerIpc` の型で受け渡す。自分や相手のアドレス（IP）は通信プロセスだけが扱い、ここには届かない）、対局の窓口 `P2pGameChannel`（合成ルートが `GameChannels` を作るときに渡す。エンジンで指す対局では盤の手を受け付けず、「すぐ指させる」を司令塔へ渡す）
  - 画面: `src/dialogs/p2p/p2pwindow`（タブの上に、接続の状態・招待の経路・「接続」「切断」の帯 `p2pstatusstrip` を置き、どのタブでも見えるようにする。タブは使う順に、接続 `p2pconnectionpanel`・招待 `p2pinvitepanel`・対局中 `p2pgamepanel`・対局記録 `p2phistorypanel`・相手 `p2ppeerspanel`・設定 `p2psettingspanel`。「接続」は、相手のいる場所（「同じPC・同じLAN」か「インターネット」）・相手とのつなぎ方（「直接つなぐ」か「協力ノードの中継だけを使う」。設定の `relayOnly`）・協力ノードのアドレスを決める。つなぎ方はチェックにせず、2つの選択肢 `p2pchoicecard`（`P2pChoiceCard`）を並べて、どちらにも経路・相手に伝わるもの・要るものを出す（付けない場合の動作も読めるようにする）。選んだ組み合わせの結果（対局できる相手・招待の形・IPアドレスが見える人）を下に出し、つながらない組み合わせ（「インターネット」や中継だけで、協力ノードなし）は理由と直し方を出す。協力ノードの欄は、要る組み合わせのときと登録があるときに出し、接続している間は変えられない。文の入れ替えで要る高さが変わったら `contentResized` を出し、ウィンドウが `growToFit` で広げる（「招待」も同じ。ウィンドウはパネルの文の変更を個別に知らない。折り返すラベルの文は `DialogUtils::setWrappedText` で替える）。「招待」は、名乗る名前と対局の条件（表示名・対局者・持ち時間・先後）`p2pconditionsbox` と、「招待する」`p2pcreateinvitebox`・「招待を受ける」`p2pacceptinvitebox` の2つの枠（部品と文はそれぞれが持ち、`P2pInvitePanel` は枠を並べ、招待を作る・接続する前に表示名と条件を確かめて保存するだけ）。合言葉・招待文字列のコピーと、期限が過ぎたら消すのは `p2pinviteclipboard`（`P2pInviteClipboard`）。合言葉の付かない招待は、理由と、招待文字列を渡すことを知らせる。招待・友だちへの申し込みでつながらなかった知らせは、ロビーの `P2pLobbyService::connectAttemptFailed` の1本（つなぐ試みの種類 `ConnectAttempt`（招待文字列・同じ LAN の合言葉・協力ノードを使う合言葉・友だち）と、断られた・開かなかった・相手が閉じたの段階。文は `P2pWindowText::connectFailureText`）で、ウィンドウが1か所で受けて、招待の欄の下に出すか `connectFailureNoticeRequested` シグナル経由で `P2pGameUiController` の `NotificationPresenter` で表示する。「対局中」の状態の文（選択できるラベル）は、枠に入れずにタブの配置に直接置く（1段深くすると、配置のやり直しが上へ伝わるたびに描き直される。`tst_p2p_ui` の `gameStatusChangeDoesNotRepaintTabs`）。「対局記録」の結果は、自分から見た勝ち負け `P2pWindowText::myOutcomeText` で出す。「招待」の「対局者」は、先頭が「人間」で後に登録エンジンが並ぶ `EngineSelector`（既定は人間。選択は `NetworkSettings::p2pPlayAsEngine(player)` と `p2pEngineNameKey(player)` にプレイヤーごとに保存し、選んだエンジンが登録から消えたら人間に戻す。相手に伝える対局者を黙って別のエンジンに替えない）。アドレス（IP）は出さず、プレイヤー鍵による署名は画面で「確定」と呼ぶ。対局中も開いたまま本体の盤と行き来するので、本体の前面に固定しない独立したウィンドウ（`DialogUtils::makeIndependentWindow`）。相手・通信プロセスから届いた知らせは、利用者が使っている側のウィンドウに出す `P2pGameUiController::noticeParent`）、条件確認 `p2pconfirmdialog`（`ViewModel` / `buildViewModel()` 分離。自分と相手の手をだれが指すかを先頭に出し、エンジンの初期化が済むまで「開始」を押せない）、プレイヤー鍵 `p2pidentitydialog`（秘密消去は `SecureMemory::wipeBytes`）、共通の文 `p2pwindowtext`。`src/ui/controllers/p2pgameuicontroller` が通信プロセス・鍵・ウィンドウを「P2P対局」を開いたときに作る（合意引き分け・合意中断の申し出の箱は `p2poffercontroller` の `P2pOfferController`。ウィンドウはロビーと司令塔を表示のために読むだけで、招待と対局中の操作は意図のシグナルで知らせる。投了と合意中断はメニューと同じ `QAction` を起こす。共通の文は `P2pWindowText`）（自動化 API を有効にして起動したときは作らない。ガイドの画像を撮るためのビルド `ENABLE_P2P_DOCS_AUTOMATION`（既定 OFF。Release ではビルドできず、インストールもできない）だけは、自動化 API から操作できる）
  - 動作状態 `DuringP2pConnection`（通信プロセスを動かしている間のうち対局していない間）・`DuringP2pGame`（対局中）。対局中は検討・詰み探索・棋譜解析・定跡手の表示を止める（アプリが手の助言をしない。エンジンに指させる対局は、対局者の種別として相手に伝えたうえで、そのエンジンの思考だけを出す）。「すぐ指させる」は、自分の手をエンジンに指させている対局だけで押せる（`OperationPolicy` / `GameChannels::activeUsesEnginePlayer()`）
  - `peer/`（Rust、`shogiboardq-peer`）と `protocol/rust`（`sbq-protocol`）: リポジトリ直下の Cargo ワークスペース。自前のコードは unsafe と panic を起こしうる書き方を禁止（`Cargo.toml` の lints。unsafe を書いてよいのは、Windows で自分に掛かっている制限を確かめる Win32 API の呼び出しだけを置く `peer/win32`（`sbq-peer-win32`）と、macOS で自分にサンドボックスを掛ける libSystem の関数（と、掛ける前に作っておく CoreFoundation の主バンドル）の呼び出しだけを置く `peer/macos`（`sbq-peer-macos`）だけ）。権限の制限を掛けられる Linux・Windows・macOS だけで動く（`protocol/ipc.md` 6章）。Linux と macOS は通信プロセスが自分で掛け（Linux は Landlock・seccomp-bpf など、macOS はサンドボックス Seatbelt・親の終了の見張りなど。macOS では、ローカルのネットワークを使わないときに起動する側が `--no-loopback` を付け、loopback への発信もサンドボックスが止める）、Windows は起動する側の `PeerConfinement` が掛けたもの（AppContainer・ジョブ・子プロセスの禁止）を通信プロセスが確かめる（掛かっていなければ終了コード 3。実行ファイルを直接起動しても動かないので、`peer/tests/ipc.rs` は Linux と macOS だけ）。協力ノード（`--service`）は Linux と macOS だけ（つながっているピアの数と、`--relay` なら中継している回路の数を、変わったときに `peers=N relays=M` の形で標準エラーへ書く。接続元の IP は書かない）。自分から接続を始める相手は、利用者が指定した協力ノードと招待・対局の相手だけ。対局ストリームは開いた接続の上から動かせないので、つなぐ側は、相手との直接の接続があればその上で開く（中継でつながった直後は、直接の接続（DCUtR）ができるのを3秒まで待ち、できたら中継経由の接続を閉じてから開く。できなければ中継の上で開き、その後にできた直接の接続は閉じる。`peer/src/player/outbound.rs`）。プレイヤー通信プロセス `PlayerRuntime`（`peer/src/player/mod.rs`）は非同期タスク管理を `TaskPool`（`peer/src/player/tasks.rs`）、IPC ハンドル・ロビー状態・ネットワーク状態をサブ構造体へ整理している。対局ストリームの接続（引き取り中・合言葉の宛先へダイヤル中・開く接続を待つ・開いている途中・開いた）は、番号1つに段階1つの表 `Conns`（`peer/src/player/conns.rs`）が持ち、番号の発行・数・閉じる・connectionClosed を出すかはここだけで決める（Swarm と IPC には触れない）。libp2p の接続（経路・接続元のアドレス帯・つながった時刻）は `PeerLinks`（`peer/src/core/peerlinks.rs`）、IPC のエラーの語は `ipc::ErrorCode`、要求の処理は `peer/src/player/requests.rs` の1行ずつの表。「直接接続を使わない」（`relayOnly`）では、宛先の規則 `AddrPolicy`（`peer/src/addr/policy.rs`・`peer/src/addr/`）が Transport の層で、協力ノード以外への直接の接続を断る。ローカルのネットワーク（`sbq-local-1`。同じ PC・同じ LAN）は協力ノードなしで招待だけでつながり、LAN 側（IPv4。ポートは TCP・UDP とも 48210、使用中なら空いているポート）でも待ち受けて、接続元が loopback・私設アドレスの接続だけを受け付ける
  - 合言葉（同じ LAN の招待の短い形。2026-11-20。`protocol/README.md` 3.1節・実装仕様 3.3.1節）: ローカルのネットワークで直接つなぐ招待には、招待文字列と同じ招待を指す 12 文字ほどの合言葉を付ける（どちらか一方で1回だけ使える）。合言葉には、招待した側の LAN の中のアドレス（4件まで。Linux では回線のつながっていないインターフェースのアドレスを除く）と短い秘密だけを入れ、LAN の探索も待ち合わせのサーバーも使わない（招待文字列と同じ待受のポートへ直接つなぐ）。形と鍵の導出（Argon2id）・トークン（鍵と双方の PeerId から作る。秘密は回線に流さない）は `protocol/rust/src/code.rs`、招待に付ける・合言葉でつなぐ（相手の PeerId を決めずにつなぎ、つながった相手にトークンを送る）は `peer/src/player/codes.rs`、照合と総当たりの制限は `peer/src/player/invites.rs`。合言葉は通信プロセスが作って読み、対局・UI側は、入力された文字を `P2pWindowText::inviteInput`（全角・小文字・区切りを直す）で整えて渡すだけで、中身を読まない（IPC の `createInvite` の `code`、`inspectInvite` の `kind`）。「招待で接続する」の欄は合言葉と招待文字列のどちらも受ける。招待した側は、トークンが合えば確認の値（`SBQ-CODE-CONFIRM`）を返し、合わない接続は何も返さずに閉じる。つなぐ側の通信プロセスは確認の値を確かめてから `connectionOpened` を出し、確かめられなければ `connectionClosed` の `refused` にする（合言葉の宛先を乗っ取った機器に、条件確認まで進ませない）。招待された側は、`refused` で閉じられたときと、相手の応答の前に閉じられたとき（`P2pGameCoordinator::inviteRefused`）に、ロビーがどの試みかを添えて `connectAttemptFailed` にし、ウィンドウが理由（合言葉が違う・期限切れ・使用済み）を出す。設計の経緯は `docs/dev/p2p-invite-code-and-friends.md`
  - 協力ノードを使う合言葉（2026-11-20。`protocol/README.md` 2.2節・3.2節・実装仕様 3.3.2節）: 同じ LAN の合言葉を付けない招待（インターネット・「直接接続を使わない」）には、合言葉の待ち合わせに対応した協力ノード（`--service --meet`）につながっていれば、10 文字の合言葉（`J6HB7-H6NWR` の形。45 ビットの秘密と検査の1文字で、接続先は入らない）を付ける。招待する側は、合言葉から Argon2id で作った番号と鍵で、招待の本体を暗号化（XChaCha20-Poly1305）して協力ノードに預け、つなぐ側は同じ合言葉で引き取って復号し、招待文字列と同じ手順でつなぐ。協力ノードは、中身の分からない小さなデータをメモリにだけ、10 分まで持ち、1回引き取られたら消す（件数と頻度は接続元のアドレス帯ごとに絞る。`peer/src/service/meetstore.rs`。ストリームの読み書きと受け付けは `peer/src/service/meet.rs`）。合言葉の形・鍵・暗号化・要求と応答は `protocol/rust/src/meet.rs`、預ける・引き取る・使われた招待の分を消すのは `peer/src/player/meets.rs`。合言葉の種類は形（文字数と検査の文字）で決まり、画面の欄と IPC の入口は同じ LAN の合言葉と共通（`inspectInvite` の `kind` は `meetCode`、引き取れないときは `invite_not_found`・`invite_no_node`）。協力ノードは対局する人たちの1人が動かし、1つあれば足りる
  - 友だち一覧（2026-11-20。`protocol/README.md` 3.3節・実装仕様 3.3.3節）: 「相手」タブで友だちにした相手（`P2pKnownPeers::setFriend`。64 人まで。相手の記録とは別のファイル `peers-friends.cbor`）と、招待を渡さずに、在席が分かり、一覧から対局を申し込める。互いを友だちにした2人は、自分のプレイヤー鍵と相手のプレイヤーID から鍵交換（X25519。`SigningKey::sharedSecret`）で2人だけの秘密を作る。番号と鍵（10 分ごとに変わる）・暗号化（XChaCha20-Poly1305）は `src/game/p2p/p2pfriend`（`P2p::Friend`）、預ける・調べる・申し込みを受けるのは `src/network/p2p/lobby/p2pfriendpresence`（`P2pFriendPresence`。「友だちに在席を知らせる」（「相手」タブのチェック。`NetworkSettings::p2pSharePresence(player)`。友だちの一覧と操作のあるタブに置く）が有効で接続している間だけ預け、「相手」タブを表示していて、自分も知らせている間だけ調べる。知らせていない人の照会でも運営者に友だちの組が分かるため）。知らせの中身（接続先と申し込み用のトークン）は通信プロセスが作り（IPC の `createPresence`）、対局・UI側は読まずに暗号化して、協力ノードの待ち合わせ（`--meet`。`meetPut`・`meetGet`）で渡す。通信プロセスはプレイヤー鍵も2人だけの秘密も持たない。申し込み（`connectPresence`）は、知らせのトークンで対局ストリームを開く（受けた側の `connectionOpened` は `origin` が `friend` で、どの知らせかが番号で分かる）。受ける側は、その知らせを預けた友だちの ID を相手が名乗らなければ断り（`NegotiationConfig::expectedPlayerKey`）、条件確認画面に友だちからの申し込みであることを出す（`P2pGameCoordinator::isFriendNegotiation`）。条件は、受ける側の「接続と条件」の今の値。在席を知らせる設定の既定は無効で、協力ノードの運営者には、どの接続元どうしが友だちかが見える（所有者が受け入れた）。IPC の版は 6
  - 試験: `tst_p2p_protocol`（形式と記録。対局者の種別の4通りの Rules は `protocol/testvectors/rules.txt`）・`tst_p2p_match`（状態機械。版 1 だけの相手は、HELLO の一覧から版 2 を外して作る）・`tst_p2p_coordinator`（司令塔の結合。エンジンで指す対局は `mock_usi_match`）・`tst_p2p_endtoend`（本物の通信プロセス2つ）・`tst_p2p_sandbox`（アプリと同じ起動のしかたで通信プロセスの自己試験を動かし、禁止した操作の拒否を確かめる）。`cargo test`

- **audio/**: 駒音と秒読み音声（Qt Multimedia。core・common・services だけを使う）。値型・設定キーは `audio/config/`（`piecesoundtone.h`・`soundequalizer.h`・`byoyomisoundcue.h`）へ分離し、`widgets`・`dialogs` は再生器実体（`audio` 直下）へ依存せず `audio/config/` のみ参照する
  - `piecesoundplayer`（駒音 `PieceSoundPlayer`。`GameBoard::piecePlaced` と詰将棋対局の着手で鳴らす。音質の加工は `piecesoundprocessor`、音質の値と設定は `audio/config/piecesoundtone.h`・`AppSettings`。3バンドイコライザーの値は `audio/config/soundequalizer.h`（`SoundEqualizer`）、帯域は音ごとに `PieceSoundProcessor::kPieceBands`（駒音）・`kVoiceBands`（秒読み音声）、設定ダイアログの欄は widgets の `SoundEqualizerBox`（駒音・秒読み音声で共通）。秒読み音声の波形合成・WAV 検査・SHA-256 キャッシュ管理は `ByoyomiSoundCache`（`byoyomisoundcache.{h,cpp}`）へ分離し、鳴らす WAV（内蔵・カスタムとも）にイコライザーを掛けたファイルをキャッシュに作って鳴らす（`ByoyomiSoundPlayer::equalizedWavPath`。読めない WAV はそのまま鳴らす）。駒音の設定ダイアログは値をシグナルで知らせるだけで、`DialogLauncher` がプレイヤーに結ぶ。秒読み音声 `ByoyomiSoundPlayer`（`byoyomisoundplayer`）も同じで、設定ダイアログが試聴を頼む合図の種類は `audio/config/byoyomisoundcue.h`（`ByoyomiSoundCue`）に置く）
- **style/**: ウィジェットの書体と見た目（QWidget に依存する。analysis・network の上、models の下の層。`engine`〜`network`・`models` を参照しない）
  - `applicationfonts` - 表示言語に応じた書体 `ApplicationFonts`（Windows の offscreen（CLI の盤面画像・自動化 API・試験）は書体を読めないまま描くので、QApplication の前に `prepareOffscreenFonts` で Windows の書体のフォルダを渡し、作った直後に `useOffscreenSystemFont` で既定の書体を UI の書体にする。試験は `tests/CMakeLists.txt` の `SHOGI_TEST_OFFSCREEN_ENV` と `tests/offscreen_test_font.cpp`）
  - `applicationstyle`・`applicationrendering` - アプリ全体のスタイルと描画の設定（`ApplicationRendering::useActiveColorsWhenInactive` は、後ろに回ったウィンドウも前面と同じ色で描かせる。Qt は前面・後ろでパレットの違う部品を、切り替えのたびにすべて描き直すため）
  - `themecolors`・`themeicons` - 画面の配色（明るい・暗い）。「設定」→「画面の配色」（`AppSettings::colorScheme`。既定は OS に合わせる）で選び、起動時に `AppTheme::setScheme` で1度だけ決める（変えるには再起動）。**色はどこでも明るい配色の値で書き、描くときに `AppTheme::shade(QColor)`、スタイルシートは `AppTheme::themed(...)` を通す**（暗い配色では、色合いを保って明るさを反転する）。線画のアイコンは `QIcon(":/images/actions/…")` でなく `AppTheme::icon(path)` で作る（.ui のアイコンは起動時に `shadeActionIcons` がまとめて替える）。盤・駒・盤の矢印（利用者が選ぶ盤の配色）と、白い文字を載せる濃い色の地には通さない。試験は `tst_theme_colors`
  - `apptheme.cpp/.h`・`tablestyles.h` - 共通テーマ・カラートークン・役割プロパティ・表のスタイルシート（`AppTheme`・`TableStyles`）。役割は `AppTheme::setRole` で付け、表示した後に替えてもよい（磨き直して StyleChange を送るので、ラベルの枠の幅（役割の padding）が大きさに入る。Qt のスタイルシートは磨き直すと前に覚えた書体に戻すので、A-/A+ で替えた文字の大きさは磨き直した後で戻す）
  - `plaintooltip` - 外から来た文字列（棋譜のコメント・独自の終局語・対局情報・定跡ファイルのコメント・読み筋・エンジン名・対局者名・ファイルの場所）を、HTML として読ませずに文字のまま出すツールチップ `plainToolTip`（エスケープし、空白と改行もそのまま。区切り線で分ける段は `QStringList`）。`setToolTip`・`Qt::ToolTipRole` に外から来た文字列を入れるときはこれで包む（models・widgets で共通。自前のポップアップ `GlobalToolTip` は PlainText のラベルなので包まない）。利用者に見える文字に戻すのは `shownToolTipText`（自動化 API の部品の一覧の `tooltip`）
  - `movefont.h` - 指し手・読み筋の書体の規則 `MoveFont`（表のモデルの FontRole と `KifuMoveDelegate` で共通）
  - `boardappearance` - 対局画面の外観（駒のセット・配色・見た目）の持ち主 `BoardAppearance`（すべての盤面が共有する。`pieceStyle`・`colors`・`visuals` と、まとめた値 `AppearanceState`（`appearancestate.h`）の `state()`・`apply()`。変わったものだけを `pieceStyleChanged`・`colorsChanged`・`visualsChanged` で知らせる）。保存は `appearancesettings`（`AppearanceSettings`。外観ダイアログの大きさ・開いていたタブ・駒の絞り込みも）
  - `boardcolors.h`・`boardvisuals.h` - 配色 `BoardColors`（設定のキーと外観ダイアログの表示名の表 `fields()`）と、木目・駒の影・駒の大きさ `BoardVisuals`
  - `pieceimageprovider` - 駒の画像の解決とキャッシュ `PieceImageProvider`（駒のセットは持たず、今の駒のセットは `BoardAppearance`）
  - `piecestylecatalog` - 駒のセットの表 `PieceStyleCatalog`（ID・分類 `Family`・表示名・画像の場所）。駒のセットを足すときはこの表に1行足す（分類 `Family` の値は外観ダイアログの絞り込みの設定に保存するので、分類を足すときは `Count` の前に足して既存の値を変えない。絞り込みに出す並びは `filterFamilies()`）。同梱の2文字駒 `twochar_*` は、駒の制作と同じ生成器で書き出したもの（`tests/generate_two_char_pieces`。レシピは `tests/bundled_two_char_pieces.h`）。同梱の簡体字の駒 `simplified_*`（1文字は宋体 Noto Serif CJK SC、2文字は楷书 LXGW WenKai。字は简体中文の指し手の表記と同じ）と繁体字の2文字駒 `traditional_twochar_*`（楷書 LXGW WenKai TC。日本語の2文字駒と違う字は步・將）も同じ生成器で書き出したもの（`tests/generate_chinese_pieces`。レシピは `tests/bundled_chinese_pieces.h`。書体はリポジトリに置かない）。同梱の絵の駒 `picture_*`（すし将棋・宇宙将棋・動き方ガイド駒）は、画像の駒と同じ描き方（`PieceImageFace`）で書き出した PNG を、カスタム駒と同じ駒パックの形で置いたもの（表の `pack`。30枚そろっているときだけ使う。SVG に埋め込んだ画像は Qt SVG が縮めるときにぎざぎざになるので PNG で置く。絵と駒セットの指定は `scripts/generate_picture_pieces.py`、書き出しは `tests/generate_picture_pieces`）。駒の画像の場所は置き方によらず `resolvePiece` で引く
  - `custompiecepack`・`piecesetrecipe`・`piecesetgenerator` - カスタム駒パック（検証・取り込み・書き出し `CustomPiecePack`。仕様は `docs/dev/custom-pieces-spec.md`）と、アプリ内の駒の制作（レシピ `PieceSetRecipe`、プレビュー・保存・読み戻し `PieceSetGenerator`、フォント解決・キャッシュ `PieceFontResolver`、SVG 化 `PieceSvgSerializer`、原子的ステージング保存・ロールバック置換 `SafePackStorage`）。文字の駒は SVG で書き、文字の組み方は `piecelettering`、標準の駒の輪郭は `piecestandardshape`（`PieceStandardShape`）、木地の描画は `piecesurfacepainter`（`PieceSurfacePainter`）。1つの画像から作る画像の駒（`PieceSetRecipe::ImageFace`。駒ごとに1種類ずつ）は、利用者の画像を `pieceimagesource`（`PieceImageSource`。中身で形式を判定し、大きさの上限を確かめて長辺 1024 px に整える）で読み、`pieceimageface`（`PieceImageFace::render`。駒の形いっぱいに敷く・木地の上に載せる、重ねる文字、後手の向き）で描いて 512 px の PNG で保存する。上書き保存は `SafePackStorage::commitStagedPack()` で同一 FS 上の一時ステージングから原子的に置換し（失敗時はロールバック）、元画像 `source_<駒ID>` はパックに置くが書き出しには入れない
  - `boardappearancecatalog` - 部品ごとの見本（将棋盤・駒台・対局者情報・背景）と、おすすめの組み合わせ `combinations()`（駒のセットと部品の見本の名前）。`boardcolorpresets` は盤・駒台・背景のおすすめ配色（「詳細」の配色のコンボ）

- **board/**: 盤面編集・操作
  - `boardinteractioncontroller.cpp/.h` - 盤のクリックを移動元・移動先にし、選択・直前の手・合法な移動先のハイライトを出す（合法な移動先を出すかは保存した設定から始め、`setLegalMovesVisible` で保存する。主画面・詰将棋を解く画面・定跡手のダイアログで共通。直前の手は `showLastMove`、つまんだ駒を放すのは `cancelInput`）。クリックを手番の側の手にする処理 `moveFromClick()`（成り・不成の両方が合法なら、作るときに渡した成りの選び方の関数で尋ねる）もここにあり、主画面と詰将棋を解く画面の行き先が使う。ドラッグは行き先の `submit()` から戻った後に終える。通信対局・P2P対局で相手・サーバーへ送って確認を待つ手（`GameChannel::MoveResult::Sent`）は `showSentMove(move)` で、盤は変えずに表示だけを指した後にする（駒を移動先に出し、直前の手として示す。つまんだ駒を移動元へ戻すと、確認が届いたときに駒が跳んで見える）。確認を受けて盤が動くか `cancelPendingClick()`（終局・動作状態の変化）でやめ、盤が動かないままやめたときは直前の手の表示を元に戻す
  - `positioneditrules.cpp/.h` - 局面編集の規則 `PositionEditRules`（駒の移動 `moved` は `Position` を変える関数。盤へは `apply`・右クリックの成・不成・先後の巡回 `cyclePiece`・盤を空にする `clear` が渡す。巡回と空にする局面・置ける形の判定は .cpp の中だけ）
  - `boardinputroute.h` - 盤で指した手の行き先 `BoardInputRoute`（つまめるか・局面編集中か・着手の処理・局面編集中の右クリック `cycle`。主画面は `BoardMoveController`、詰将棋を解くダイアログは `TsumePlayDialog`、定跡手のダイアログは `JosekiMoveBoard`。局面編集の `isEditing`・`cycle` は既定で何もしない）
  - `positioneditsession.cpp/.h` - 局面編集（開始・終了・編集中の盤の操作（全駒を駒箱へ・平手・詰将棋・手番の入れ替え。メニューは `BoardModule::wireMenuActions` がつなぐ）・編集中の着手 `applyEditMove` と右クリックの巡回 `cycleEditPiece`。どちらも盤の行き先 `BoardMoveController` から渡され、盤の操作は局面を変えない）。駒箱の先後の正本もここ（`pieceBoxSide()`。盤の切り替えのボタン `pieceBoxSideClicked` を受け、盤は表示するだけ）。「編集中か」は動作状態 `DuringPositionEdit` だけで決まる

- **ui/**: UI層
  - **presenters/**: 表示への反映
    - `notificationpresenter`（ui・app の知らせ（情報・警告・エラー）の唯一の出し手。静的な `NotificationPresenter::information`・`warning`・`critical` で出し（閉じるのを待たないなら `Wait::No`）、自動化 API の `ScopedCapture` の間は記録だけする。文は PlainText。ui・app で `QMessageBox` の静的関数を使わず、`ErrorBus` にも流さない（`ErrorBus` は core の知らせを受けて出すだけ。`tst_structural_kpi`）。確認の問いは `DialogUtils::confirmAction`・widgets の `UnsavedChangesPrompt`。dialogs・widgets の知らせは `DialogUtils::warning`・`critical`・`information` で出す（文は PlainText。`tst_structural_kpi`））, `enginedisplaypresenter`（エンジンの表示の持ち主。検討の表示は `AnalysisSession` の知らせだけから決める。情報帯の手番の印は文書の対局者と通信対局の `showMatchEngine` から決め、検討・詰み探索・棋譜解析が始まったら次の対局まで出さない）, `playerinfopresenter`（盤の対局者名。決め方（対局中は対局者、対局していなければ対局情報の名前、どちらも空なら「先手」「後手」）は `PlayerInfoPresenter::boardName` の1つで、読み筋盤（`PvBoardController::showPvBoard`）も同じ名前を出す）, `evaluationgraphpresenter`（評価値グラフの点の唯一の書き手）, `kifudisplaypresenter`（棋譜欄・分岐）, `josekitreetextformatter`（定跡ツリーのステータス・詳細行整形）, `josekiopeningpresenter`（表示中の手順の戦型・囲いをステータスバーのボタンに出す `JosekiOpeningPresenter`。押されたら `courseRequested` でコースを知らせるだけで、画面を開くのは `JosekiStudyUiController`。つなぐのは `JosekiModule::wireInternal`）, `boardarrowactions`（盤の矢印を出すかの4つの切り替え `BoardArrowActions`（手番側・先読み側・検討・定跡手の checkable な `QAction`）。設定から戻し、変わるたびに保存する。思考ドック・検討タブ・定跡ウィンドウのチェックと「表示」メニューの「盤に定跡手を表示」はこれに結ぶだけ）, `gameresultpresenter`（終局の結果の帯 `GameResultPresenter`。widgets の `GameResultPanel`（棋譜欄の上）に出し、次の対局の開始・棋譜の置き換え・「×」まで残す。棋譜欄が見えていなければ false を返し、呼び出し側がダイアログで知らせる）, `thinkingconcealpresenter`（「対局中は形勢と読みを隠す」を選んだ人間対エンジンの対局の間だけ、思考・評価値グラフなどのパネルを widgets の `ConcealCover` で覆い、終局・中断で外す `ThinkingConcealPresenter`。盤の矢印も出さないよう `CandidateArrowPresenter` に頼む）, `candidatearrowpresenter`（検討・対局のエンジンの読みと、定跡ウィンドウで開いている定跡の定跡手（緑。「表示」→「盤に定跡手を表示」）の矢印。対局の矢印は E1・E2 の思考の表の最新の最善の読み筋から作り、探索中か・先読みかだけをエンジンに聞く。どれを出すかは `BoardArrowActions` の `QAction` だけを読む）, etc.
  - **controllers/**: 利用者操作の処理
    - `boardmovecontroller`（主画面の `BoardInputRoute`。行き先ごとに手を処理する。対局中の手は対局中の窓口（`GameChannels::active()`）の `GameChannel::playMove` へ渡すだけで、ローカル対局と通信対局で分けない。窓口が「送った」（`Sent`）と返した手は、盤の操作の `showSentMove` で確認待ちの表示にする。駒音と時計は司令塔（`CsaGameCoordinator::sendHumanMove`・`P2pGameCoordinator::playMove`）が送ったときに合わせる: 駒音を知らせ、表示の時計の自分の側を止める（相手の時計は確認を受けてから進める））, `boardsynccontroller`（盤面・手番・評価値グラフの同期）, `considerationuicontroller`（検討タブの操作を `AnalysisSession` へ伝えるだけ）, `usicommandcontroller`（USI ログ欄からの生コマンド送信）, `tsumesearchuicontroller`（詰み探索ダイアログ起動とセッション開始）, `mainwindowactions`・`debugscreenshotshortcut`（主画面アクション補助とデバッグ F12 スクリーンショット）, `josekiwindowcontroller`（定跡ウィンドウ（widgets の `JosekiWindow`）を作って表示中の局面に合わせ、表示中の手順が定跡を外れた手を出す。「着手」の定跡手を指し、指せるかの確かめと指せなかったときの知らせ（`NotificationPresenter`）もここで行う。「棋譜に展開...」は条件のダイアログを出し、`JosekiLines::expand` の部分木を `BranchTreeEditController::addVariationSubtree` で変化として足す。定跡そのものの操作は、ここが作る `josekibookcontroller`（`JosekiBookController`。ウィンドウの意図のシグナルを受け、ファイルの操作、定跡手の追加・編集・削除、マージ（「現在の棋譜から」は表示中の手順）を自分で行う。ドロップの振り分け、ドックを閉じるときの確認と題名の未保存の印も受け持つ。アプリの終了では、主画面の確認の後に Qt が切り離したドックを閉じるので、合成ルートの `shutdown()` が `releaseDock()` で確認を外す）。定跡の表示（「■ 停止」）・「盤の手を登録」の checkable な `QAction` を持ち、正本にする（「盤に定跡手を表示」の正本は `BoardArrowActions`）。定跡ウィンドウのボタン・チェック、盤の矢印、盤の手の登録はこの `QAction` を読む）, `josekitreebuildcoordinator`・`josekitreebrowsestate`・`josekitreewindowcontroller`（定跡ツリーの構築・ブラウズ状態機械・ウィンドウ制御）, `josekistudyuicontroller`（定跡学習を開く操作・学習中の局面を主画面の対局と検討へ渡す）・`josekicoursepackcontroller`（定跡学習の「コース管理」。取り込み・書き出し・削除・フォルダを開く）, `josekiregistrationcontroller`（思考の表・検討の表・棋譜解析の結果の表の右クリックで読み筋の最初の手を定跡に登録し、「盤の手を登録」がオンなら盤で指した手（`BranchTreeEditController::boardMoveRecorded`）と対局で指された手（`MatchRecordSession::gameMoveRecorded`。人間・エンジンとも、ローカル・通信対局とも）を登録する。定跡を変えられないとき（`JosekiBookSession::canEdit`）は押せない）, `menuwindowcontroller`（メニューウィンドウの分類と、ツールバーの「メニュー」でドックを出し入れする `toggleWindow`）, `pvboardcontroller`, `pvvariationcontroller`（`PvVariationController`。思考の表・検討の表・棋譜解析の結果の表の右クリックの「読み筋を棋譜に追加」。読み筋の開始局面と同じ局面の手を棋譜から探し（手数も同じ手を優先）、その後に合法手だけを `BranchTreeEditController::addVariationSubtree` で足す。棋譜にある手は足さず、表示中の手は変えない。足せないときは押せなくし、理由をツールチップに出す。`AnalysisModule` が作ってつなぐ）, `dialoglauncher`（結果を受ける部品のないダイアログ（設定・情報・詰将棋）を開く。成りの選択は合成ルートが `PromoteDialog::ask` を盤の操作に渡す。結果を使う部品があるダイアログはその部品が開く: 対局開始は `LocalGameUiController`、通信対局は `CsaGameUiController`、棋譜の貼り付けと局面集は `KifuFileController`。「ヘルプ」の「キーボードショートカット…」は、主画面の `QAction` から一覧を作って dialogs の `ShortcutListDialog` に渡す。ガイドとホームページは表示言語のページを開く）, `kifuclipboardcontroller`（棋譜・局面のコピー `KifuClipboardController`）, `kifufilecontroller`（棋譜の開く・保存・貼り付けと局面集ビューア（`openSfenCollection`。開いている間は1つ）。読み込みは kifu の `KifuLoader`、保存で聞くダイアログは dialogs の `KifuSaveDialogs`）, `imageexportcontroller`（盤・評価値グラフの画像のコピーと、形式を選んだ保存 `ImageExportController`。決まった場所への PNG の保存は `src/ui/controllers/screenshotservice`。F12 の撮影と自動化 API も使う）, etc.
    - `localgameuicontroller` - ローカル対局の画面操作 `LocalGameUiController`（対局の開始・待った・終局の後）。終局の結果の文は `localgameresulttext` の `LocalGameResultText`、帯のボタンは「もう一局」（`rematch`。同じ条件と局面）・「棋譜解析」と、次の強さの提案（`playSuggestedStrength`）。勝敗の記録と提案の規則は services の `StrengthAdvisor`（`strengthadvisor`。段級位のエンジンに2局続けて勝てば1つ上、続けて負ければ1つ下。終局の後は `adviseAfterGame` で、数えない対局（駒落ち・短い対局）の負けでは勧めない）だけで決める
    - `mistakereviewcontroller`・`mistakequestions`・`kifumistakedrillcontroller` - 悪手の解き直し。解析の結果の行を問題と出題にする変換は `MistakeQuestions` の1つで、今の解析の結果のドリル `KifuMistakeDrillController` と、対局をまたぐ復習帳 `MistakeReviewController`（解析が終わると自分の側の悪手・疑問手を入れる。「対局」→「過去の悪手の復習…」で dialogs の `MistakeReviewDialog` を開き、今日の復習を出題する）が使う。解く画面はどちらも定跡学習の `JosekiStudyDialog`
    - `recentkifucontroller` - 「ファイル」→「最近開いた棋譜」`RecentKifuController`（利用者が開いた・保存したファイルだけ。詰将棋の画面での保存も数え（`KifuFileController::announceSavedElsewhere`。棋譜ライブラリにも入る）、終局の自動保存は数えない）
    - `colorschemecontroller` - 「設定」→「画面の配色」`ColorSchemeController`（選んだ配色を保存し、次の起動から使うことを知らせる）
    - `mainwindowappearancecontroller` - 盤を中央に置き、ツールバーと盤の拡大・縮小・反転を受け持つ `MainWindowAppearanceController`。主画面の大きさは固定せず（Qt 標準の配置。2026-12-10 のリファクタリング d346b54f で横幅の固定とドックのドラッグの間の特別な扱いをやめた）、盤を置く中央の部品は最小の大きさを盤の大きさに合わせて盤が縮まないようにしつつ、縦方向のサイズポリシーを `QSizePolicy::Fixed` にして盤の上下に余白を作らず下段ドック（思考欄など）が伸びるようにする（拡大・縮小で合わせ直し、マスの大きさを `AppSettings::squareSize` に保存する）。保存したマスの大きさは上限で、ウィンドウに収まらない間は、ドックを最小の大きさにしたときに収まる大きさまで盤を小さくして出す（`fitBoardToWindow`。広げれば戻る。保存する値は変えない）。初めての起動では、画面に入る大きさでウィンドウを開き、低い画面では `DockRegistry::Arrangement::Compact` にする。ドックの中身は内容が欠けない最小の幅だけを決める（棋譜欄 `RecordPane::updateKifuTableWidth`）。Qt は入れた配置が今の主画面に収まる所だけをドッキングのドロップ先にするので、縦に長いドック（棋譜欄）を下段に重ねるには、主画面にその高さの余地が要る。確かめるテストは `tst_dock_drag` と GUI 監査の `windowMinimumFollowsContent`・`floatingDockReturnsBesideBoard`・`floatingDockDocksIntoBottom`
    - `csagameuicontroller` - 通信対局の画面 `CsaGameUiController`（通信対局のダイアログ（`openGameDialog`。開いて結果を受け、対局を始める）・待機ダイアログ・結果のダイアログ（結果・終局の原因の表示名 `resultText`・`causeText` もここ）・ステータスバー・盤の反転だけ。ステータスバーに出すのは司令塔の `logMessage`（状態の変化と異常）と開始・終局で、1手ごとの進行（手番・指し手の確認・送受信の行）は出さない（盤の手番の札・棋譜欄・通信ログが出している。出すと毎手ステータスバーを描き直す）。評価値・通信ログは合成ルートの `wireCrossModule()`、エラーは `MatchModule::wireInternal()` がつなぐ。盤の手は `GameChannel` を通る）
    - `commentcontroller` - コメント欄 `CommentController`（コメント欄の表示と、別の手へ移る前の未更新のコメントの確認。確認は棋譜・定跡と同じ `UnsavedChangesPrompt` で、保存は書いていた手に確定する。コメント欄（`CommentEditorPanel`）は未更新か・確定・破棄を受けるだけ。表示中の手が同じまま棋譜に手が足されたときは、書きかけの本文を残す）
    - `kifunavigationcontroller` - 棋譜ナビゲーション（ボタン・分岐）。利用者の操作（`select*`・`on*Clicked`。棋譜解析の結果の行・グラフの解析の点は `selectPlyOnLine`）は、どれも移る前の確認（作るときに渡す `Guards` の、移ってよい状態か `canBrowse`・未更新のコメントなどの `leaveGuards`）を通し、確認のダイアログの後は状態を確かめ直す。確認を通さない `go*` はプログラムからの移動だけに使う。局面送りの6つの操作は `QAction` の組（`action(Step)`）で1つだけ持ち、棋譜欄と評価値グラフのボタンの列（widgets の `StepButtons`）を `bindButtons()` で結ぶ（ボタンは向きの記号だけで、説明（ツールチップ）と有効・無効は QAction に従う。切り替えは `setStepActionsEnabled()`）
  - **policy/**: 動作状態からの規則（`widgets` 非依存）
    - `uistatepolicymanager` - 動作状態ごとのメニュー・ボタンの有効/無効（コンパイル時の表）。各ドックパネルへは直接依存せず、`navigationEnabledChanged`・`considerationStartEnabledChanged`・`recordEditEnabledChanged` シグナルで投影し、`MainWindowComposer::wireCrossModule()` が各パネル（`JosekiTreeWindow` 含む）へ接続する
    - `operationpolicy` - 盤の手の行き先 `boardInput()`（`BoardInput`。動作状態ごとの規則はここだけ）・棋譜を移ってよいか `canBrowseRecord()`（棋譜解析の間も移れる。解析は手順の写しで行うので）・保存してよいか `canSaveRecord()`・変えてよいか `canEditRecord()`・置き換えてよいか `canReplaceRecord()`・助言表示してよいか `allowsMoveAdvice()`・人間が指せる手番か・対局が進行中か
  - **docks/**: ドック
    - `floatingdockwidget` - 浮動時に独立ウィンドウ化・個別固定チェック付きタイトルバーを遅延生成する `FloatingDockWidget`（ロック判定 `isLocked()` の単一正本）
    - `dockregistry` - ドックの表 `DockRegistry`（`DockId`・`DockSpec`）。13個のドック（`Record`〜`AnalysisResults`、`JosekiTree` 含む）をこの表だけから作り（`createAll()`）、規定の場所に置き（起動時と `resetToDefault()` で同じ配置。形は `Arrangement` の2つ: ふだんの `Standard` と、低い画面で下の欄を棋譜の下（右の列）へ移す `Compact`。棋譜解析の結果はどちらも棋譜と同じ組に重ね、評価値グラフと並べて見られるようにする）、浮動・表示・位置を保存・復元する（`saveStates()`・`DockSettings::DockState`）
    - `docklayoutmanager` - 名前付きレイアウト・起動時のレイアウト・ドックの固定状態の一元管理（保存・復元・一括/個別切替・`DockRegistry::layoutReset` 時の再適用）

- **views/**: 盤の描画と入力（`views/render/` に GUI ウィジェット非依存の描画コア `boardgeometry`・`boardrenderer`・`boardstaticlayer`・`boardsurfacepainter`・`piecepainter`・`playercardlayout` を分離し、`views/` 直下に `shogiview`・`boardchromewidget`・`playercard`・`boardviewerwidget`・`scaledboardpreviewwidget`（外観設定プレビュー `BoardAppearancePreview` も継承）を配置）。対局者カードの寸法・記号・フォント合わせは `views/render/playercardlayout` に単一正本化し、`BoardChromeWidget`・`PlayerCard`・`BoardRenderer` の 3 箇所で共有する。盤・マス・駒台のセル・座標の文字・対局者カードの位置は `boardgeometry`（`BoardGeometry`。マスの大きさの範囲は `services/boardsquaresize.h` の `BoardSquareSize`）。`ShogiView` は設定を読まず、持ち主が `setSquareSize()` で渡す（本体の盤は `MainWindowAppearanceController` が `AppSettings::squareSize` を読み書きする）。盤に重ねる対局者カード・編集終了ボタン・駒箱の先後切り替えは `boardchromewidget`、局面によらない部分の画像は `boardstaticlayer`（段の漢数字は `services/notationstyle.h` の `NotationStyle::rankLabel`）、ドラッグ中の駒は `ShogiView` の `m_drag`（`startDrag`・`endDrag`）、ハイライトと矢印は `shogiviewhighlighting`（`ShogiView::highlighting()` から直接渡す）。確認待ちの手を指した後の局面は `showPendingPosition(Position)` で表示だけに出し、描くときの局面は `shownPosition()` から読む。駒箱の先後は表示だけを持つ（正本は board の `PositionEditSession`）
- **automation/**: 自動化 API（`ShogiBoardQ --automation`）。引数の表・エラーの分類などの共有部品は headless/（設計: `docs/dev/mcp-server.md`）
  - `automationserver.cpp/.h` - QLocalServer で改行区切り JSON-RPC 2.0 を待ち受け
  - `automationdispatcher.cpp/.h` - JSON-RPC 解析とメソッド表（GUI 非依存）。メソッドを呼ぶ前に引数を表で検査し（知らない引数は拒否）、既定値を補う。エラー応答（`makeError()`）は `error.code` と `error.data.slug` を分類から決める
  - `automationcommands_*.cpp` - メソッドの実装。メソッド `x.y` は `automationcommands_x.cpp`（名前空間ごとに1ファイル。登録の一覧と共有の読み取りは `automationcommands.cpp`）、`automationactionpolicy` は QAction 許可リスト。`widget.showDock` は `dock.configure` の `operation=show` と同じ処理（`AutomationCommands::showDock`）
  - `automationcontext.h` - メソッドの実装に渡すアプリの状態と部品 `AutomationContext`（動作状態は `activity` から読む）
  - `automationwidgets.cpp/.h` - ウィンドウ・部品の名前での引き当てと、操作できるかの検査（`requireWidget`・`requireInteractive`）
  - `automationparams.h` - 範囲が画面の状態で決まる引数・操作によって必須になる引数の取り出し `AutomationParams`
  - `automationinteractions.cpp/.h` - 応答の後に行う UI 操作の予約 `AutomationInteractions::queue(QueuedInteraction{target, check, perform}, response)`。`check` は予約の時点と実行の直前の2回走る（メソッドは同じ検査を予約の前に書かない）。結果（pending・running・done・failed と分類つきの error・cancelled）を記録して `ui.interaction` で返す（応答に `"queued": true` と `"interaction"` の番号）。UI を操作するメソッドはこれで予約し、`AutomationDeferredCall` を直接使うのは `app.quit` だけ。実行時の失敗は握りつぶさない。MCP サーバーは `AppClient.call_queued()` で実行を待つ
  - `automationinput.cpp/.h` - 通常のマウス入力 `AutomationInput::sendClick()`・`sendDrag()`（盤・表のセル・分岐ツリー・ドックのタイトルバー）
  - `automationwidgetadapters.cpp/.h`（読取・書込・アプリ固有を `automationwidgetadapters_{read,write,app}.cpp` へ分離） - 部品の型ごとの読み（`describe()`・`widget.text`）と書き（`writer()`・`widget.setValue`、複数行テキスト書き込み上限 `kMaxPlainTextLength`）、`isSensitive()` / `isForbidden()` 判定の表 `AutomationWidgetAdapters`。型を足すときは表に1行足す
- **headless/**: CLI・自動化 API・MCP サーバーが共有する GUI 非依存の部品（core〜analysis だけを使う。`tests/tst_layer_dependencies.cpp`）
  - `errorkinds.cpp/.h` - エラーの分類 `ErrorKind` と、語（slug）・JSON-RPC のコードの表（`ErrorKinds::slug()`・`rpcCode()`・`toJson()`。数値は `AutomationErrorCode`）、分類つきの失敗 `Failure`（分類・文・対処）。CLI（`CliOutput::fail(ErrorKind, ...)`・`fail(Failure)`）・自動化 API（`AutomationError(ErrorKind, ...)`・`AutomationError(Failure)`）・MCP サーバーで同じ失敗は同じ語にする。分類を足すときは enum と表に1行ずつ足す
  - `paramspec.cpp/.h` - 引数の表の部品 `ParamSpec`（名前・型・必須・範囲・既定値・選択肢・説明）と `OperationSpec`。JSON Schema の出力（`ParamSpecs::inputSchema()`）と検査（`validate()`）。CLI・自動化 API・MCP で共有する
  - `automationmethodspecs.cpp/.h` - 自動化 API の全メソッドの引数の表 `AutomationMethodSpecs`。メソッドは補われた値を読み、`AutomationParams` は範囲が画面の状態で決まる引数にだけ使う
  - `automationendpoint.cpp/.h` - 自動化 API の接続先 `AutomationEndpoint`（既定のソケットの場所・エンドポイントファイル・1メッセージの上限 `kMaxMessageBytes`・ソケットのパスの上限 `kMaxSocketPathBytes`）。自動化 API のサーバーと CLI の `environment` が共有する
  - `outputpath.cpp/.h`・`inputpath.cpp/.h` - 書き出し先の事前検査 `OutputPath::check`（絶対パス・ディレクトリでない・上書きの許可・置き場所。CLI の出力先と `kifu.save` で共通）と、読むファイルの事前検査 `InputPath::check`（絶対パス・存在・通常のファイル。CLI の `input_path`（`KifuConversionService`）と `kifu.load` で共通）。MCP の `paths.py` も同じ分類
  - `kifuconversionservice` - 棋譜の変換 `KifuConversionService`（CLI の convert-kifu などが使う。失敗は `Failure` で返す）。エンジンを使う実行器 `enginecatalog`・`matesearchrunner`・`tsumeverificationrunner`（`TsumeMateEngineClient` 経由で外部 USI と内蔵 Shidare 証明数探索の両対応）と局面の検証の JSON `sfenvalidationjson`（検証は core の `SfenValidator`）は CLI だけが使うので cli に置く
- **cli/**: `shogiboardq-cli`（GUI を起動しない JSON 出力コマンド。`mcp/` の MCP サーバーが呼び出す）
  - `clicommandspecs.cpp/.h`・`clicommandspecs_parse.cpp` - 全コマンドの引数の表 `CliCommandSpecs`（オプション名は引数名の `_` を `-` にしたもの）。引数パース・`usage()` 整形を `clicommandspecs_parse.cpp` に分離し、オプションの登録・使い方の文・コマンドラインから検査済みの JSON への変換（真偽値はフラグ、文字列の配列は空白区切り）をこの表から行う。コマンドの名前・実装・出力の種類（JSON か JSON Lines のイベントか）は `main.cpp` の表の1行で決め、`CliCommands::run()` が引数を表で検査してから、検査済みの JSON をコマンドに渡す（コマンドは `resolvePosition(params)`・`resolveEngine(params)`・詰将棋系の `resolveTsumeEngine(params)`（`--engine` 省略または `builtin` で内蔵 Shidare df-pn を選択）で解決する）。詰将棋向けのストリーム/制御プロトコル補助は `tsumeclihelpers.h` に分離。指し手の JSON は CLI と自動化 API で共通の `headless/recordjson`（`RecordJson::entry`・`moves`。開始局面のコメント・しおりは行にせず `addOpening` で `opening_comment`・`opening_bookmark` に書く）
  - `environment` コマンドは自動化 API の既定のソケット・エンドポイントファイル・設定ファイルの場所、1メッセージの上限とソケットのパスの上限（headless の `AutomationEndpoint`。自動化 API のサーバーも同じ値を使う）、エラーの分類の表、読み書きできるファイルの拡張子（棋譜の読み込み・変換の書き出し・アプリの保存 `kifu_save_suffixes`（保存の表 `KifuFormats::saveTargets`）・盤面画像）を出す。MCP サーバー（`mcp/shogiboardq_mcp/environment.py`）はこれを読み、場所や上限・語を Python に写さない
  - `boardimagerenderer.cpp/.h` - 盤面画像 `BoardImageRenderer`（render-board。`ShogiView` を画面に出さずに描くので、cli で views を使うのはこれだけ）
  - `describe` コマンドは CLI と自動化 API の表を JSON Schema で出す。MCP のツールのスキーマはその出力を保存した `mcp/shogiboardq_mcp/specs.json` から作る（引数名は CLI・自動化 API・MCP で同じ）ので、引数を変えたら `python3 -m shogiboardq_mcp.specs build/shogiboardq-cli`（mcp/ で）で作り直す（`mcp/tests/test_param_specs.py` が古さを検査する）。CLI は `--params-json '<JSON>'` でも引数を受け、MCP サーバーはこれで渡す。以前のオプション名は旧名（`ParamSpec::alias`・`aliasFlag`）で受け付ける
- **widgets/**: Custom Qt widgets（直下に汎用ウィジェット部品・`dialoglayout`（フッター配置 `dialogfooterlayout`・コンテンツフィット `dialogcontentfit` を分離再公開）/`dialogutils`、サブディレクトリ `widgets/panels/` にドック固有パネル群を配置。直下は `widgets/panels/`・`models`・`kifu` 非依存）
  - **panels/**: ドックのパネル（`thinkingpanel`・`gameinfopane`・`recordpane`・`considerationpanel`・`usilogpanel`・`csalogpanel`・`commenteditorpanel`・`analysisresultspanel`・`branchtreeview`・`menuwindow`・`josekiwindow`・`josekitreewindow`）はすべて `QWidget` の派生で、部品をコンストラクタで作りきる（USI・CSA の通信ログは共通の基底 `logpanel` の `LogPanel`。CSA ログの設定キーは `services/logsettings.h` を参照）。`DockRegistry` はパネルそのものをドックに入れる
  - `thinkingpanel`・`thinkingtableview`（思考の表。対局と検討タブで共用）・`pvtableview`（読み筋の表 `PvTableView`。数値の列・「盤面」ボタン（`boardRequested`）・読み筋の描き方・行の高さを受け持ち、思考の表の基底で棋譜解析の結果の表にも使う。行の右クリックのメニューの項目は受け手が `rowContextMenuAboutToShow(row, menu)` で足す）・`engineinfowidget`（思考の表の上の情報帯 `EngineInfoWidget`。手番の印・エンジン名と「項目名 値」を1行に並べる。探索状況の書式はここで決める。項目の幅は項目名と見本の値を実際に描く書体で測るだけで決め、届いた値では変えず、余りはエンジン名、さらに余れば探索手の定跡の表記に使うので、同じ幅の帯はどの項目も同じ位置に揃う。想定より長い値は `ElideLabel` が省略しツールチップで読める。1行に収まらなければエンジン名と指し手の行と数値の行に折り返す。高さは固定で親の最小の高さになるので、隠れている間は折り返さず、行を増やすのは画面に描いた後にする（タブの裏の帯は `isVisible()` でも見えている扱いのまま起動時の仮の幅で残る）。部品は大きさを固定して置くので、値の更新でレイアウトの再計算は起きない）, `gameinfopane`（対局情報。中身は `models/gameinfoeditmodel`。画面に出す文字（項目名・内容の表記と空の内容の案内文）はモデルの `GameInfoEditModel::PresentedTextRole` の1つで作り、表の描画・項目名の列幅・読み上げ・ツールチップはそれを読む）, `recordpane`（棋譜欄 `RecordPane`。上に終局の結果の帯 `gameresultpanel` の `GameResultPanel`（表示と意図のシグナルだけ）を置く。狭い画面ではしおり・コメントの列を最小の幅に含めない `setNarrowAllowed`）, `considerationpanel`（検討タブ。条件の値 `ConsiderationSettings`（services の `analysissettings.h`。範囲もそこで決める）を正本として持ち、保存は `AnalysisSettings::consideration`（`StructSetting`）、エンジンの選択は `EngineSelector::saveSelection`。開始/中止のボタンは実行の状態 `RunState` で決まる）, `evaluationchartwidget`（評価値グラフ。`EvaluationSeries` を描くだけ。表示の設定は値 `EvaluationChartSettings`（`AnalysisSettings::evalChart`）、軸は `evaluationchartrange` の `EvaluationChartRange::compute`。縦軸の既定は「勝率」。棋譜解析で付いた悪手・疑問手は、点の上に印と文で出す（`EvaluationSeries::MoveMark`）。「表示設定…」は `settingsRequested` を出し、`DialogLauncher` が dialogs の `EvaluationChartSettingsDialog` を開く）, `analysisresultspanel`（棋譜解析の結果ドック `AnalysisResultsPanel`。部品を並べ、選んだ行と絞り込みを部品の間で受け渡すだけで、部品と状態はそれぞれが持つ: 操作列と解析の進み（`RunState`・文・棒・中止・「解析を追う」・「棋譜に残す…」。解析中に別の手へ移ると「解析を追う」が外れ、盤は解析している局面を追わない）`kifuanalysiscontrolbar`、先手・後手のまとめ `kifuanalysissummaryview`、絞り込みの帯 `kifuanalysisfilterbar`（条件は models の `KifuAnalysisFilter`。替える操作を知らせるだけ）、結果の表 `kifuanalysistableview`（`KifuAnalysisTableView`。間に `KifuAnalysisFilterProxyModel` を挟むが、外とやり取りする行の番号は元のモデルのまま（`sourceRow`・`indexOfRow`）。列幅合わせも）、表と説明の境目の配分と保存 `kifuanalysissplitter`、選んだ手の説明 `kifuanalysisdetailview`。列は `KifuAnalysisListModel::Column`（判定・損失・形勢の列は `kifuanalysisdelegates` が札と棒で描き、配色と判定の札は `kifuanalysisstyle`）、モデルは `setModel()` で1度だけ結ぶ。判定は `KifuAnalysisRow::evaluate()` の1か所で、指した側の勝率の下がり幅（緩手 5%・疑問手 10%・悪手 20%。`docs/dev/kifu-analysis-judgment.md`）で決める。狭いドックでは、操作列・まとめ・絞り込みの帯・説明のそれぞれが幅に合わせて部品を隠し、ボタンと札の文字は切らない（最小の幅は `minimumSizeHint` で決め、値が替わっても変えない。`tst_kifu_analysis_panel` の `narrowDockKeepsTextReadable`）。行は「その手を指した後の局面の解析結果」で、読み筋の列には、その手を指す前の局面の読み筋（直前の行の読み筋 `KifuAnalysisListModel::bestLineRow`。先頭が「最善手」の列の手）を出す。「盤面」のボタン・説明の「最善の進行」・右クリックの「読み筋の最初の手を定跡に登録」も同じ行の読み筋を使い、指した後の局面の読み筋は説明の「実戦の進行」に出す。ドックを出すのと、「判定の基準」で判定の基準と用語（dialogs の `KifuAnalysisHelpDialog`）を開くのは `KifuAnalysisController`）, `branchtreeview`（分岐ツリーの図 `BranchTreeView`。`QGraphicsView` の派生でドックの中身そのもの。`setTree()` でツリーの変更の知らせを自分で受け、手順の末尾に1手足しただけならその手だけを描き足し、それ以外は作り直す。外とは `KifuBranchNode` の ID だけでやり取りする（`setCurrentNode(nodeId)`・`nodeActivated(nodeId)`・`nodeContextMenuAboutToShow(nodeId, menu)`・`refreshNode(nodeId)`）。行・段・折りたたみの配置は `branchtreelayout`）・`branchnodeitem`（図の1手（開始局面を含む）の図形 `BranchNodeItem`。ノード ID・行・手数を型付きのメンバで持ち、`BranchTreeItemRoles` は自動化 API のためだけに付ける）
  - `columnwidthmemory` - 利用者が決めた列幅の覚えと保存 `ColumnWidthMemory`（表の見出しに付ける。規則は1つ: 列ごとに 0 は自動、正の値は利用者が決めた幅で、表は `widthOr(column, 自動の幅)` で使う。伸び縮みする最後の列は覚えない。保存は `ListSetting<int>`。同じ設定を使う別の表が変えたら `reload()` で読み直す）。思考の表（対局の2つのエンジンの表は1つの列幅で、`ThinkingPanel` が `userColumnWidthChanged` を `reloadColumnWidths` に結ぶ）・棋譜解析の結果の表・対局情報・定跡ウィンドウが使う
  - `menubuttonwidget` - メニューウィンドウの1項目 `MenuButtonWidget`（`QAction` を実行するボタンと、お気に入りの編集中の＋・×・並べ替え）。見た目（アイコン・文字・チェックの印と、文字を全文収める大きさ）は `menubuttonface`（`MenuButtonFace`。`QPushButton` は派生させず、渡されたボタンの中身を作る）、ドラッグの開始と運ぶ中身は `menufavoritedrag`（`MenuFavoriteDrag`）が持つ
  - `panelbutton` - ドックのパネルの小さなボタン（アイコン・短い文字）の見た目と大きさ `PanelButton::setup`（32×24 を基本に文字が収まるまで広げ（文字の前にアイコンを付けるボタンはアイコンの分も）、書体が変われば測り直す）。パネルはボタンの大きさを自分で決めない
  - `boardicon.h` - 盤の印（9マスの格子）`BoardIcon`。読み筋や変化を盤で見る操作は、どの画面でも同じ印で示す: 表のセルは印だけのボタン（`TableButtonDelegate` の `Face::BoardIcon`。列の見出しは「盤面」で、セルの文字は自動化 API と読み上げの名前、説明はツールチップ。思考・検討の表（`ThinkingTableView`）・棋譜解析の結果の表・詰将棋局面生成の結果の表・詰将棋を解く画面の「応手の一覧」「この駒の働き」。後の2つは行のどこを押しても同じで、「この駒の働き」は盤に出せる行にだけ印を出す）、表の外のボタンは文の前に印を付ける（棋譜解析の「盤面で見る」は `BoardIcon::forPanelButton`、詰将棋を解く画面の「詰み手順を見る」は `forDialogButton`）。押せることを「行を押すと…」のような文で知らせない。表のセルの印の大きさは `TableButtonDelegate::boardIconSide`（ボタンの枠との間に3ピクセル以上を残して収まる、マスの幅が整数の最大の大きさ。行の高さが言語の書体で1ピクセル違っても同じ大きさになる）で、印を出す表の行は `TableButtonDelegate::minimumBoardRowHeight` より低くしない（マスの幅が2ピクセルになると線で埋まって格子に見えない）
  - `stepbuttons` - 局面送りの6つのボタンの列 `StepButtons`（棋譜欄は縦の ▲▼、評価値グラフは横の ◀▶。説明と操作は ui の `KifuNavigationController::bindButtons` が付ける）
  - `pvmovestrip` - 手順の手を押せる語にして折り返して並べる帯 `PvMoveStrip`（読み筋盤の上部と、詰将棋を解く画面の正解手順。1語が1局面で先頭は開始局面。語の部品の名前は `pvMove<番号>`。今の局面の語を盤の移動先と同じ色で塗り（checked）、そこまでの語は濃く、この先の語は薄く出す。太さを変えないので局面を送っても語は動かない。押された語は `positionRequested` で知らせるだけで、表示する局面は受け手が `setCurrent` で返す。手のない語（注記・投了）は押せない `QLabel`。手順は `setLine` で入れ替えられ、途中の語の前に押せない見出し（`PvMoveStrip::Heading`。詰将棋対局の「変化」。名前は `pvMoveHeading`）を1つ置ける）と、高さの決まった場所に置く `PvMoveStripArea`（帯と同じ枠と背景のスクロールする領域に帯を入れる。高さは `heightForRows` で行数から決め、収まらない行は縦にスクロールして、今の局面の語を、替わるたび・語を並べ直すたびに見える所へ出す。手順と今の局面は `strip()` に渡す）
  - `fontsizehelper` - A-/A+ の文字の大きさ（範囲・保存・変更の通知）
  - `fontsizecontrol` - A-/A+ のボタンの組 `FontSizeControl`（文字・見た目・大きさ・ツールチップと、範囲の端で押せなくする処理はここだけ。大きさはドックのパネルなら `PanelButton`、ダイアログと定跡ウィンドウなら `Sizing::Dialog`）。ドックのパネル（思考・検討・棋譜・対局情報・コメント・通信ログ・棋譜解析の結果・定跡ウィンドウ・メニューウィンドウ）が使う。ボタンは役割のプロパティ `FontSizeControl::kRoleProperty`（値は `decrease`・`increase`）で探せる
  - `editactions` - 元に戻す〜貼り付けの5つの `QAction` の組 `EditActions`（標準ショートカット・アイコン・実際のショートカットを添えたツールチップはここだけ。ボタンは `createButton()` で、見た目と大きさもここで決める（`PanelButton::setup` の既定。使う側は色を選ばない）。何をするか・有効にするかは使う側が決める）。貼り付けのキーは主画面の「棋譜貼り付け」と同じなので、欄の中では先に受け取る。コメント欄（`CommentEditorPanel`）と対局情報（`GameInfoPane`）が使う
  - `actionbinding` - パネルのチェックと、呼び出し側が持つ切り替えの `QAction` の結び付け `ActionBinding::bindCheckable`（QAction は必須で正本。チェックは今の値から始め、どちらを変えてももう片方が合う）。思考ドック（`ThinkingPanel`）・検討タブ（`ConsiderationPanel`）・定跡ウィンドウ（`JosekiWindow`）のチェックが使い、パネルは QAction を作らない（盤の矢印は ui の `BoardArrowActions`、定跡の表示と盤の手の登録は `JosekiWindowController` が作る）
  - `recentfilesmenu` - 「履歴」ボタンのメニュー `RecentFilesMenu`（ファイル・区切り・「履歴をクリア」、空なら「（履歴なし）」。選ばれた項目は `fileTriggered(QString)`・`clearTriggered()` で知らせる）。定跡ウィンドウ（`JosekiWindow::recentFileRequested` で知らせ、`JosekiBookController::openRecent(path)` が開く）と局面集ビューアが使う
  - `dialogfontscale` - ダイアログの A-/A+ と保存 `DialogFontScale`（ダイアログで共通。各部品を元の大きさからの差で拡大・縮小する。通信対局の待機ダイアログの通信ログの窓はパネルの A-/A+ を使い、大きさだけを `DialogUtils::rememberDialogSize` で保存する）
  - `unsavedchangesprompt` - 未保存の変更の確認 `UnsavedChangesPrompt`（保存・破棄・キャンセル。棋譜・定跡・コメント欄で共通）
  - `engineselector` - 登録エンジンを選ぶ部品 `EngineSelector`（呼び出し側が置いたコンボ・「設定」ボタン・未登録の案内に結び、一覧の読み込み・保存した選択の復元と保存（`EngineSelectionSettings::SelectionKeys`）・未登録のときの無効化を受け持つ）。設定ダイアログは dialogs にあるので開かず、`settingsRequested(EngineEntry)` で受け手に頼む（受け手は `ChangeEngineSettingsDialog::showFor(engine, parent)` で開く）。棋譜解析・詰み探索・詰将棋生成・詰将棋問題一覧・CSA通信対局のダイアログ、検討タブ、対局開始ダイアログの対局者の欄が使う
  - `timecontrolpanel`・`timecontroleditor` - 対局開始ダイアログの持ち時間のカード `TimeControlPanel`（「後手／上手に別の時間を設定」・よく使う設定・持ち時間の後の方式（なし・秒読み・1手ごとの加算。両者で1つで、選んだ方式の秒数の欄だけを出し、ほかの方式の秒数は0にする）・時間切れを負けにする。対局に使う時間 `value(index)`、保存する行の値 `rowValue(index)`、帯の表記 `describe`）と、その1行 `TimeControlEditor`（`TimeControlSide` で読み書き。今の方式と違う秒数が入ったら `byoyomiEntered`・`incrementEntered` で知らせ、パネルが方式を切り替える）
  - `tablemodelutils.h` - 表へのモデルの付け替え `TableModelUtils::setModel`（Qt が置き換えた選択モデルを解放する）
  - `josekiwindow` - 定跡ウィンドウ `JosekiWindow`（ドックのパネル。表と、いつ合わせるか（`syncUiState`）を受け持ち、上の操作列（ボタン・マージと履歴のメニュー・表示のチェック）は `josekitoolbar` の `JosekiToolBar`、局面の行（SFEN とコピー・手数違いの登録・定跡を外れた手）は `josekipositionbar` の `JosekiPositionBar`、下端の状態表示（ファイルの場所・件数・未保存の札・2秒だけ出す知らせ）は `josekistatusbar` の `JosekiStatusBar` が、部品と有効・無効・文を自分で持つ。ボタンを足すときは `JosekiToolBar` に足す。表示中の局面の定跡手を表に出し（局面の SFEN とコピーは局面の行の `ElideLabel` で、定跡の表の位置を動かさない。定跡に登録された SFEN は SFEN のツールチップ）、ファイル・定跡手の追加/編集/削除・マージ・ドロップ・棋譜への展開・着手は意図のシグナルで知らせるだけ。ダイアログは出さない（受けるのは ui の `JosekiBookController`・`JosekiWindowController`）。表の並べ替えだけはセッションに直接書く。列幅は利用者がドラッグしたときに保存する）・`josekitableview`（定跡手の表 `JosekiTableView`。ボタンの列・ダブルクリック・右クリックのメニュー（着手・編集・削除・先頭へ/上へ/下へ移動・出現頻度/評価値の順に並べる・コピー）を行の操作 `rowActionRequested` にする。並びは定跡ファイルに書く順で、盤の矢印の番号・対局の「表の先頭の手」も同じ。`JosekiBook::moveTo`・`sortMoves`）
  - `josekitreewindow` - 定跡ツリーのパネル `JosekiTreeWindow`（部品を並べることと、ui の `JosekiTreeWindowController`・`JosekiTreeBuildCoordinator` との受け渡しだけ）。部品と有効・無効・文は、操作列 `josekitreetoolbar`（`JosekiTreeToolBar`。絞り込みの条件 `FilterSettings` の欄と保存、図への表示・検索・横幅に合わせる深さの指示。自動の深さの正本は図の `isAutoDepthEnabled`）、局面送りの列 `josekitreenavigationbar`、起点までの手順 `josekitreebreadcrumbbar`、ミニ盤面の枠 `josekitreepreviewpane` がそれぞれ持つ。図は `josekitreeview`（`JosekiTreeView`。手の選択・表示の設定・キーとマウスの操作だけ）で、行の並びと折りたたみは値型 `josekitreerows`（`JosekiTreeRows`。手順で覚えるのでツリーを作り直しても保つ）、図形の寸法と描画・合流の強調は `josekitreediagram`（`JosekiTreeDiagram`）、検索は `josekitreesearch`（`JosekiTreeSearch`）が持つ
  - `settingsformbinding` - 入力欄と設定の宣言（`Setting<T>`）の対応の表 `SettingsFormBinding`（`add()` を1度書けば `load()`・`save()`・`reset()`（既定値に戻す）を同じ表で行う。対局開始・詰将棋生成・棋譜解析・詰み探索・通信対局・定跡の展開などのダイアログが使う。棋譜解析の開始・終了手数のように、欄の上限を後で決めてから戻す値は表に入れない）
- **dialogs/**: Dialog implementations (with co-located .ui files). 機能別サブディレクトリ `engine/`・`joseki/`・`kifu/`・`match/`・`p2p/`・`settings/`・`tsume/` に分割（`dialogs` 直下はサブディレクトリ非依存、`dialogs` 全体は `audio` 直下および `tsume/solver` 非依存）
  - `playersetupwidget` - 対局開始ダイアログの対局者1人の欄 `PlayerSetupWidget`（コンボの先頭が「人間」（`EngineSelector` の内蔵の項目）で、その後に登録エンジン。人間なら名前の欄、エンジンなら「エンジン設定」ボタンと「定跡を使う」・「条件…」（条件のダイアログは `JosekiPlayOptionsDialog`。定跡を開いていなければ押せない）と「強さ」（段級位。直近の勝敗から勧める強さも出す））。選択は `PlayerChoice`（`game/startgamedialogdata.h`）で読み書きし、保存したエンジンが削除されていれば人間に戻す。game の `PlayerChoice` を使うので dialogs に置く
  - `josekiexpanddialog`（定跡を棋譜に展開する条件）・`josekiimportdialog`（複数の棋譜・フォルダから定跡に登録する条件と進み具合。集めるのは `JosekiBookSession::startImport`。定跡ウィンドウへのドロップでも開く）・`josekibookmergedialog`（別の定跡ファイルを足す条件）・`josekianalysisregisterdialog`（棋譜解析の結果をまとめて登録する手数と手番）・`josekimergedialog`（表示中の手順・棋譜ファイルの本譜の手を選んで登録。「登録済」は定跡に手があるか（`hasMove`）で、登録は `importMoves`）。定跡ウィンドウの「盤の手を登録」（保存しない設定で、起動するとオフ）の登録は `JosekiRegistrationController` が行う
  - `josekistudydialog`・`josekistudytopbar`・`josekistudyboard`・`josekistudysidepanel`・`josekistudypanels`・`josekidrillstrip`・`josekistudystatuspresenter` - 定跡学習の画面。`JosekiStudyDialog` は部品を並べ、教材とモードの切り替え・キー・設定の保存・メイン画面との連携を受け持つ。上段の帯は `JosekiStudyTopBar`（表示と意図のシグナルだけ）、盤は `JosekiStudyBoard`（`BoardViewerWidget` の派生。局面・矢印・ヒントを出し、指した手を `JosekiStudyCoordinator` に渡す）、右側は `JosekiStudySidePanel`（解説と、`josekistudypanels` の部品を `JosekiStudyCoordinator` につなぐ）、手ごとの正誤の帯は `JosekiDrillStrip`、画面に出す文は `JosekiStudyStatusPresenter`（状態を持たない）が作る。定跡ファイルから始める条件は `josekibookdrillsetupdialog`
  - `josekicoursedialog`・`josekicoursedetailpane`・`josekicourselistdelegate`・`josekicoursetexts` - 定跡学習のコース一覧。一覧・絞り込み・学習画面を開く操作は `JosekiCourseDialog`、選んだコースの説明は `JosekiCourseDetailPane`、分類・難易度・状況の語は `josekicoursetexts`。コースの取り込み・書き出し・削除は頼むシグナルを出すだけ（行うのは ui の `JosekiCoursePackController`）
  - `josekimovedialog`・`josekimoveinputwidget`・`josekimoveboard` - 定跡手の追加・編集。指し手と予想応手は盤で指すか（`JosekiMoveBoard`。`BoardViewerWidget` と `BoardInteractionController` をまとめた `BoardInputRoute` の行き先で、指した手を `movePlayed` で知らせるだけで局面は進めない。大きさと向きは `JosekiSettings::josekiMoveBoardSquareSize`・`josekiMoveBoardFlipped`）、局面の合法手を画面の表記（`KifuPresentation::move`。定跡ウィンドウの表と同じく表記の設定に従う）で並べた一覧から選ぶ（`JosekiMoveInputWidget`。一覧のオブジェクト名は `<name>Combo`。予想応手は着手後の局面の合法手で、先頭が「なし」。「指し直す」は `<name>Retry`）。選んだ手の正本は一覧だけで、盤の局面は一覧の手から `JosekiMoveDialog::updateBoard` が決める。値の受け渡しは `JosekiMoveDialog::setEntry(const JosekiMove&)`・`entry()`
  - `boardappearancedialog`・`boardappearancesamples` - 対局画面の外観ダイアログ `BoardAppearanceDialog`（駒・将棋盤・背景・駒台・対局者情報の見本の一覧、「おすすめの組み合わせ」、「詳細」の色と木目・影・駒の大きさ。選んだ外観は `BoardAppearance` に書く）と、見本の画像を描く `BoardAppearanceSamples`（見えた項目だけを描く一覧の `LazySampleDelegate`）
  - `piececreatordialog`・`pieceimagepanel`・`pieceimageplacementview` - 「オリジナル駒を制作」`PieceCreatorDialog`（タブは「書体・文字」「駒面・木目・配色」「画像の駒」。右の盤のプレビューにすぐ反映する）。タブ「画像の駒」は `PieceImagePanel` が受け持ち、駒ごとの画像の設定の持ち主（変わるたびに `changed()`。画像は `loadImageFile`・「画像を選ぶ…」・ドロップで割り当てる）。配置の欄 `PieceImagePlacementView` は値を持たず、ドラッグ・ホイール・矢印キーを量だけ知らせる。元画像の無い画像の駒（書き出した駒セットを取り込んだもの）は欄を使えなくし、編集を始めるときに外観ダイアログが知らせる
  - `tsumeshogigeneratordialog`・`tsumeshogigeneratorsettingspanel`・`tsumegeneratorprogressformatter` - 詰将棋局面生成のダイアログ。ダイアログは生成の開始と停止・結果の表と書き出しを受け持ち、3 モード進捗文字列整形は `TsumeGeneratorProgressFormatter`、上段の欄（エンジンの選択・生成方式ごとの欄の出し分け・設定の保存と復元・逆算用のファイルの欄）は `TsumeshogiGeneratorSettingsPanel` が受け持って、欄の値を生成器の `Settings` にして返す（高さが変わったら `contentHeightChanged` で知らせ、ダイアログが広げる）。問題一覧ダイアログ `TsumeCollectionDialog` の非同期ロードとモーダル待機は `TsumeCollectionLoader`（`tsumecollectionloader`）へ分離
  - `changeenginesettingsdialog`・`enginesettingsoptionhandler`・`engineoptionrow`・`enginerecommendationpanel`・`enginesettingschangesbar` - エンジン設定 `ChangeEngineSettingsDialog`（開くのは `showFor`）。上段の `EngineRecommendationPanel` は PC スペック（`SystemSpec`）と用途（デフォルト・軽め・標準・性能重視。`EngineResourceAdvisor::profiles()`。デフォルトはエンジンが報告した既定値。選んだ用途は `EngineDialogSettings::engineResourceProfile`）のおすすめ値を「現在 → 適用後」の表で見せてから入力欄に入れる（保存はしない）。オプションは1つずつ `EngineOptionRow`（名前・説明・範囲と既定値・入力欄・変わった理由の札・「変更前」・「元に戻す」・注意と危険の文）で、`EngineSettingsOptionHandler` が開いたときの値と比べて変わった行に印を付ける（理由はおすすめ・既定値に戻した・手入力）。変わった項目と注意・危険の数は、スクロールの外の帯 `EngineSettingsChangesBar`（行へ移る札・変更した項目だけ表示・すべて元に戻す）と「適用（N件）」に出し、危険のまま適用すると確認する
  - `promotedialog` - 成り・不成の確認。`PromoteDialog::ask(parent)` で尋ねる（主画面・詰将棋を解く画面・定跡手のダイアログの盤の操作 `BoardInteractionController` に、作るときに渡す）
  - `pvboarddialog`・`pvline` - 読み筋盤（`PvBoardDialog(PvText)`）。読み筋1本の値 `PvLine`（`PvText` から作る。各手数の局面 `positions()`・手の表記 `moveText(ply)`・`displayPv()`・手の後に続く語 `ending()`（`KifuPresentation::pvEnding`。局面を伴わないので手数に入らない）・直前の手のハイライト `highlight(ply)` が返す `PvLine::Highlight`）。表示する手数は `BoardViewerWidget` だけが持ち、上部の帯（widgets の `PvMoveStrip`）はそれに従う
  - `tsumecollectiondialog`・`tsumecollectionhomebar`・`tsumeprogressfilterbar`・`tsumecollectionsettingspanel`・`tsumestatusbar` - 詰将棋の問題一覧 `TsumeCollectionDialog` と部品。開くと前回の問題集（初めてなら付属の一番短い手数）が出る。上の帯 `TsumeCollectionHomeBar`（続きから解く・ランダムに1題・今日の詰将棋・付属の手数のボタン）、履歴の絞り込み `TsumeProgressFilterBar`、畳んである「判定と履歴の設定」`TsumeCollectionSettingsPanel` は、表示と意図のシグナルだけを持つ。解く画面の正解・不正解は、ダイアログでなく盤の下の帯 `TsumeStatusBar` に、次に進むボタンと一緒に出す
  - `tsumeplaydialog` - 詰将棋を解く画面。対局と手順の再生は `Mode { Playing, Reviewing }`、部品の有効・無効は `controlStates()` の表1か所で決める。再生する手順は正解手順（「正解手順」）か対局で指した手順（「応手を調べる」。正解手順を見せない）で、読み筋盤と同じ手の帯（widgets の `PvMoveStripArea`。3行で、収まらない行はスクロール）に出し、今の局面の手を塗って、押した手の局面へ移る（手順と再生の位置の正本は `tsume/play/tsumelinereplay` の `TsumeLineReplay` で、帯はそれに従う。帯の語は再生している間だけ作り、対局中は残さない。手順の文字は帯の右クリックのコピー）。再生中、玉方の手番の局面では盤で玉方の応手を指せる（`TsumeLineReplay::playReply`）: 手順の応手なら1手進み、別の応手なら、その後の局面の詰みまでの手順を対局と同じ判定のサービス（`tsume/play` の `TsumeAnalysisService`）で求めて、表示中の手順を「分かれるまでの手＋応手＋詰みまでの手順」に入れ替える（帯は応手の前に「変化」の見出し。変化の中でもまた指せる。「元の手順に戻る」で分かれた局面へ戻る。確かめられなかった応手では手順を変えず、「再判定」でやり直す。自分で指した応手は駒音を鳴らし、対局と記録は変えない）。応手の後に詰む変化を出している間は、盤の上の操作列に「詰み手順を見る」を置き、応手の後の局面からの詰み手順（`TsumeLineReplay::replyMate()`）を読み筋盤（`PvBoardDialog`）で開く（開くのは1つだけ。対局に戻る・問題を替える・閉じると閉じる）。盤の上の操作列の「応手の一覧」（再生の間だけ。再生の操作欄に置くと最小の幅が広がる）は、玉方が最後に応手を選ぶ局面（`TsumeLineReplay::choicePly`）の応手をすべて並べた別のウィンドウ（`tsumereplylistwindow` の `TsumeReplyListWindow`。表は models の `TsumeReplyListModel`）を開く: 応手の後の詰みは `tsume/play/tsumereplysurvey` の `TsumeReplySurvey` が対局と同じ判定器で1つずつ確かめ（表示中の手順から分かる応手は `TsumeLineReplay::lineResult` を使い、結果は局面ごとに問題を替えるまで覚える）、長く粘る順（詰まない・手数の長い・詰んだときに攻め方に残る持ち駒の少ない応手が先）に、詰みまでの手数と残る持ち駒（`KifuPresentation::hand`）を出す。行を押すと、その結果のまま変化に入る（`TsumeLineReplay::playReplyAt`。確かめ直さない）。最下段の「棋譜をコピー」（再生の間だけ）は、表示している元の手順を本譜、この問題で表示した変化（`TsumeLineReplay::examinedLines`）を変化にした KIF をクリップボードに入れ（本体の「棋譜貼り付け…」で開ける）、その右の「棋譜を保存…」は同じ棋譜を、画面を閉じずに本体の「名前を付けて保存…」と同じ `KifuSaveDialogs::saveViaDialog` でファイルに保存する（棋譜は `tsume/play/tsumekifuexport` の `TsumeKifuExport::Record` が分岐ツリーにして、選んだ形式で `KifuExport::lines` で書く）。正解手順の応手と同じ手数で詰む変化は、盤の下に詰んだときに攻め方に残る持ち駒を並べる。正解手順の再生中に盤の駒を右クリックした「この駒の働きを調べる」（駒をつまんでいる間の右クリックは駒を放すだけ。`BoardInteractionController::hasPendingInput`）は、開始局面からその駒（表示中の局面の駒は `TsumePieceRole::originOf` で開始局面のマスに戻す）を除いた局面と正解手順に沿って比べ（`tsume/play/tsumepiecerole` の `TsumePieceRole`。除いた局面の詰み・駒が無いと同じ手数で詰まない最後の局面・駒の有無で結果の変わる応手。判定は応手の一覧と同じ `TsumeReplyBatchEvaluator`）、別のウィンドウ（`tsumepiecerolewindow` の `TsumePieceRoleWindow`。表は models の `TsumePieceRoleModel`）に出す。行を押すと、確かめた結果のまま変化を盤に出す（`TsumePlayCoordinator::choosePieceRoleFinding`）。対局中の攻め方の手番では、盤の上の操作列の「ヒント」（再生中の「応手の一覧」と同じ場所。`tsumehintcontrol` の `TsumeHintControl`）で、今の局面から詰ませるために指す駒（盤の移動元か駒台のセル）を盤の `BoardHighlightLayer::Hint` の層で光らせる（手は `tsume/play/tsumehint` の `TsumeHint` が、正解手順の上なら `TsumeGameSession::knownNextMove()`、外れていれば `TsumeAnalysisService` で今の局面の詰み手順を求めた1手目。光らせている間は「ヒント解除」、対局の局面が変わる（指す）とやめる）。「探索中止」と「再判定」は同時に出ないので同じ場所で切り替える（並べると英語の画面の最小の幅が広がる）。挑戦・正答の記録は `tsume/play/tsumegamesession`（`TsumeGameSession`）が付ける（挑戦は最初の1手を指したときに数え、開いて眺めただけでは数えない）。玉方の応手は、開始局面の判定で詰みまでの手順が分かっていて（同梱の検証済みの問題集の正解手順・判定器が返した手順）、指した手がその手順の上にある間は、探索せずに手順の次の手を指す（`knownReply()`。長手数の問題は正解の手の後でも1手ごとの探索が判定時間に収まらない）。手順を外れた手だけを探索で判定し、手順との一致では採点しない（別解は正解）。内蔵の判定は `tsume/solver/tsumedefensesearch`（`TsumeDefenseSearch`）で、Shidare の `shogi::solve_tsume_defense` を通じて反復深化の探索（`shogi::TsumeSearch`。結論が出ればそれを使う）と並列証明数探索（`shogi::TsumeParallelDfpnSearch`。df-pn）を同時に動かす（長手数の問題は、反復深化の探索では判定時間に収まらない。証明数探索が、残りの手数で詰むか・手数内に詰まないか・何手かけても詰まないかと、いちばん長く粘る応手を確かめるので、手順の分かっていない長手数の問題も、手順を外れた別解・誤った手も判定できる）
- **models/**: Qt models for lists and data binding（`shogienginethinkingmodel`・`kifuanalysislistmodel`: 思考の表・棋譜解析の結果の表。行は `ShogiInfoRecord`・`KifuAnalysisRow`（`kifuanalysisrow.h`）の値で持ち、表記の設定ごとの表示は `NotationTextCache` で覚える。詰みの評価値の表記（「3手詰」・手数の分からない詰みは「詰み」）は `scoretext` の `ScoreText` だけで作り、評価値グラフも「先手勝ち・3手詰」のようにこれを使う、`josekitablemodel`: 定跡ウィンドウの表（定跡手を画面に出す表記は、表・定跡手のダイアログ・登録の知らせ・定跡を外れた手のどれも `JosekiTableModel::moveText` だけで作る。予想応手が「なし」の手には、指した後の局面の定跡から導いた応手を灰色で出す。`setMoves` に `JosekiBookSession::leadingMove` を渡す）、`enginestatusmodel`: エンジン1台の情報欄と通信ログの行の知らせ、`evaluationseries`: 評価値グラフの点。先手から見た値で持ち、向きの直しは core の `UsiScore::blackView()`。棋譜解析の判定の印 `MoveMark` も持つ）
- **services/**: 設定の宣言と保存・登録エンジン・表記と翻訳の設定など、GUI に依存しない共有のサービス（外観は style、駒音は audio）
  - `engineprofilestore.cpp/.h` - 登録エンジンの設定（一覧・USIオプション・先読みの設定）の保存形式を知る唯一の場所（ほかの部品は設定ファイルを開かずにこの関数を使う）
  - `registeredengines.cpp/.h` - 登録エンジン1つ `EngineEntry` と一覧 `RegisteredEngines`（`load()`・名前とパスでの検索・登録名の規則 `uniqueName`・比べるときのパス `canonicalPath`。GUI・CLI と、エンジンの登録 `EngineRegistrationHandler`（一覧をこの値で持つ）で共通）。機能ごとに選んだエンジンの保存は `engineselectionsettings`（`EngineSelectionSettings::SelectionKeys`）。オプションの型は `EngineOption` 1つ（`UsiLineParser::parseOption` が返す）
  - `notationstyle.cpp/.h` - 表示言語と棋譜の表記の設定 `NotationStyle`（`Notation`・`Options`・`resolveLanguage`・`configure`・`options`・`revision`）。起動時に `ApplicationTranslations` が設定し、kifu の `KifuPresentation` が読む
- **common/**: 共有の土台（`appactivitystate`（動作状態 `AppActivityState` と持ち主のリース `ActivityLease`）・`automationmeta.h`・`branchtreeitemroles.h`・`texttruncate.h`（UTF-16 サロゲートペア対応省略）・`errorbus`・`logcategories`・`threadtypes.h`・`boundedfile.h`（利用者が選んだ棋譜・局面集を、通常のファイルだけ上限つきで読む `BoundedFile::read`）・`executabledirectory`（実行ファイルの実体のフォルダ `ExecutableDirectory::path`。翻訳の .qm・ライセンス文書・P2P対局の通信プロセスはここから探す。`QCoreApplication::applicationDirPath()` はシンボリックリンク（Arch Linux・Ubuntu のパッケージの `/usr/bin/ShogiBoardQ`）から起動するとリンクのフォルダを返すので使わない）・`recentfilelist`（新しい順・重複なし・上限つきの一覧 `RecentList<T>` と、最近使ったファイルの一覧 `RecentFileList`。定跡の `JosekiBookSession`・局面集ビューア・「最近開いた棋譜」が使い、通信対局の接続先の履歴も `RecentList` を使う））

### UI Files

Qt Designer `.ui` files are co-located with their corresponding source files:
- `src/app/mainwindow.ui` - Main window
- `src/dialogs/*.ui` - Dialog files

Auto-processed by CMake's AUTOUIC.

### Resources (`resources/`)

- `shogiboardq.qrc` - Qt resource file
- `icons/` - Application icons (.icns, .ico, .png)
- `images/`
  - `actions/` - Menu/Toolbar action icons
  - `pieces/` - Shogi piece images
- `platform/` - Platform-specific files (app.rc for Windows)
- `translations/` - Translation files (Japanese `_ja_JP.ts`, English `_en.ts`, Simplified Chinese `_zh_CN.ts`, Traditional Chinese `_zh_TW.ts`)

## Key Technologies

- **Qt 6** (Qt6専用、Qt5非対応): Widgets, Network, LinguistTools
- **C++17** required
- **CMake 3.16+** build system
- **USI Protocol** for engine communication
- **CSA Protocol** for network play

## Internationalization

The app supports 4 languages: Japanese (`ja_JP`), English (`en`), Simplified Chinese (`zh_CN`), and Traditional Chinese (`zh_TW`). Translations are in `.ts` files under `resources/translations/`. After modifying translatable strings, run `cmake --build build --target update_translations`, translate all `type="unfinished"` entries across all 4 `.ts` files, and run `cmake --build build --target translations`.

### Translation Update Guidelines

**ソースコードを修正した際は、必ず翻訳ファイルも更新すること。**

1. `tr()` でラップされた文字列を追加・変更した場合:
   ```bash
   cmake --build build --target update_translations
   ```
2. 翻訳ファイル（`.ts`）を開き、`type="unfinished"` となっている新規エントリに翻訳を追加する
3. 日本語が原文の場合は英語翻訳を、英語が原文の場合は必要に応じて日本語翻訳を追加する

### Translation Baseline (CI)

CI の `translation-check` ジョブは、未翻訳数がベースラインから増加すると fail する。
ベースラインは `resources/translations/baseline-unfinished.txt` に記録されている。

翻訳を追加したらベースラインを更新すること:
```bash
# ベースライン更新
grep -c 'type="unfinished"' resources/translations/*.ts | \
  sed 's|resources/translations/||' > resources/translations/baseline-unfinished.txt
```

### Documentation Update Guidelines

**機能を追加・変更した際は、公開ドキュメント（`docs/`）および開発者向け資料も必ず合わせて更新すること。**

1. **利用者向けガイド・ホームページ（4言語）**:
   - 新機能や画面変更を行ったときは、対応するガイドページ（`docs/{,en/,zh-cn/,zh-tw/}guide/<page>.html`）と4言語スクリーンショット（`docs/images/{,en/,zh-cn/,zh-tw/}<page>/`）を追加・更新する（手順と補助スクリプトは `scripts/docs/README.md` および `.claude/skills/guide-page/SKILL.md` を参照）。
   - ホームの機能カードや紹介文を追加・変更するときは HTML を直接編集せず、`scripts/docs/gen_home.py` を編集して `python3 scripts/docs/gen_home.py` と `python3 scripts/docs/gen_guide_index.py` を実行し、4言語の `index.html` と `guide/index.html` を再生成する。
   - 新規ガイドページを追加したときは `docs/sitemap.xml` に4言語分の `<url>` と `hreflang` を登録し、`python3 scripts/docs/check_links.py --all` でリンク切れがないことを確認する。
2. **テスト一覧の同期（CI 必須）**:
   - `tests/CMakeLists.txt` でテストを追加・削除したときは、`bash scripts/update-test-summary.sh --build-dir build` を実行して `docs/dev/test-summary.md` を更新する。

### Settings Update Guidelines

**ダイアログに関するソースコードを修正した場合は、設定の宣言の表も更新すること。**

ダイアログやウィンドウを追加・修正する際は、以下の設定を永続化するか検討する:

1. **ウィンドウサイズ**: ユーザーがリサイズ可能なダイアログは、サイズを保存・復元する
2. **フォントサイズ**: フォントサイズ調整機能（A-/A+ボタン）がある場合は、サイズを保存
3. **列幅**: テーブルやリストビューの列幅を保存
4. **最後に選択した項目**: コンボボックスの選択状態など

設定はドメイン別ヘッダー（`src/services/appsettings.h`・`src/services/gamesettings.h`・`src/services/analysissettings.h`・`src/network/networksettings.h`・`src/kifu/joseki/josekisettings.h`・`src/tsume/common/tsumeshogisettings.h`・`src/dialogs/engine/enginedialogsettings.h`・`src/ui/docks/docksettings.h`、外観は値の型と同じ層の `src/style/appearancesettings.h`）に、`Setting<T>`（`src/services/setting.h`）で**キーと既定値を1行で宣言する**。getter と setter の組やキー定数は手で書かない。

**追加手順:**
1. ドメイン別ヘッダーに `inline const Setting<T> name{"Group/key", 既定値};` を1行足す
2. 読むときは `NS::name()`、書くときは `NS::name.set(value)`、既定値は `NS::name.defaultValue()`。既定値が翻訳文や実行時の場所で決まる項目は、宣言の既定値を空にして `NS::name.valueOr(tr("..."))` で読む
3. ダイアログのウィンドウサイズと A-/A+ は `DialogFontScale::install(this, 文字の大きさの宣言, options)` に渡す（`options.size` に大きさの宣言を入れれば、作るときに戻し、閉じた（Hide の）ときに保存する。デストラクタ・`done()`・`closeEvent` で `DialogUtils::saveDialogSize` を書かない）。ダイアログに `FontSizeHelper` のメンバや A-/A+ 用の connect・`applyFontSize()` は書かない。入力欄の値は `SettingsFormBinding`（`src/widgets/settingsformbinding.h`。数値・小数・チェック・ラジオの組（位置か2択）・コンボ・文字の欄）に欄と宣言を `add()` すれば、読み込み・保存・既定値に戻すを1つの表で行える（文字は前後の空白を除いて保存し、範囲外の位置は端に寄せる）。大きさを構造体の設定（`StructSetting`）に入れない
4. 値の範囲を絞る項目は `BoundedSetting<T>{"Group/key", 既定値, 最小, 最大}`、構造体を項目ごとのキーに保存する項目は `StructSetting<T>{{SettingField<T>::of("Group/key", &T::member), ...}, 整える関数}`、配列で保存する項目は `ListSetting<T>{配列のキー, 要素のキー}`（配列のキーは実行時に作ってもよい）・`StructListSetting<T>{配列のキー, {項目...}}` で宣言する（いずれも `setting.h`。使い方は `Setting<T>` と同じ）。グループ名や番号だけ違う組は、キーを組み立てて宣言を返す関数を1つ書き、組ごとにその関数で宣言する（`JosekiSettings::playOptionsSetting`・`GameSettings::StartGame::playerSettings`）。値の範囲は宣言に書き、読む側で `qBound` し直さない（範囲は `minimum()`・`maximum()` で読める）。これらで表せない処理（以前の版の値の引き継ぎ（`GameSettings::StartGame::startingPosition`）、保存の形と値の形の換算（対局開始の時間 `Player::time`・`setTime`）、`AppearanceSettings::boardVisuals` の駒台の木目の代替のような未保存の項目の代わり、`kifuAnalysisColumnWidths`・`GameSettings::gameInfoColumnWidths` の以前の版の保存形式（1つの値）を配列に移すような引き継ぎ。列の数が変わった列幅 `AnalysisSettings::thinkingViewColumnWidths`（2つ目のエンジンの表を別に保存していた版の保存の引き継ぎも）・`JosekiSettings::josekiWindowColumnWidths`（services は models の列の enum を include できないので、列の番号は設定の側の定数にし、表の部品が `static_assert` で照らす）、小さい保存サイズを捨てる `GameSettings::jishogiScoreDialogSize()`、偶数の目標手数を直す `TsumeshogiSettings::upgradeLegacyGeneratorTargetMoves()`）が要る項目だけを関数として `.cpp` に書く。以前の版の値の引き継ぎはダイアログ・パネルの中に書かない。その場合も `SettingsCommon::openSettings()` を使う（設定ファイルを `QSettings` で直接開くのは、`beginReadArray` などでグループの状態を変えたまま読み書きを続ける配列データ（`EngineProfileStore`）だけ）

**実装例:**
```cpp
// gamesettings.h
/// 〇〇ダイアログのウィンドウサイズ（デフォルト: 800x600）
inline const Setting<QSize> myDialogSize{"SizeRelated/myDialogSize", QSize(800, 600)};
/// 〇〇ダイアログのフォントサイズ（デフォルト: 10）
inline const Setting<int> myDialogFontSize{"FontSize/myDialog", 10};

// mydialog.cpp
MyDialog::MyDialog(QWidget* parent)
    : QDialog(parent)
{
    setupUi();

    // 文字の大きさ（初期値の読み込みと変更のたびの保存）。A-/A+ を渡さなければ決定ボタンの列に作る。
    // 大きさは作るときに戻し、閉じたときに保存する
    DialogFontScale::Options fontOptions;
    fontOptions.decrease = ui->buttonFontDecrease;
    fontOptions.increase = ui->buttonFontIncrease;
    fontOptions.size = GameSettings::myDialogSize;
    DialogFontScale::install(this, GameSettings::myDialogFontSize, fontOptions);
}
```

- `DialogFontScale`（`src/widgets/dialogfontscale.h`）は各部品を元の大きさからの差で拡大・縮小する。太字や大きめの見出しは作るときに1回だけ相対の大きさを決めればよく、変更のたびに付け直さない。行の高さなどの追加の調整は `install()` が返す部品の `fontSize()`（`FontSizeHelper*`）の `fontSizeChanged` につなぐ。盤面など文字の大きさを自分で決める部品は、`DialogFontScale::exclude(widget)`（`views` 層では `AppTheme::kFontScaleExcludedProperty`）で対象外にする
- 文字の大きさの宣言の既定値を 0 にすると、未保存のときはダイアログの元の大きさから始める（補助ダイアログの `AppSettings::promotionDialogFontSize` など）
- ドックのパネルは `FontSizeHelper` を持ち（文字の大きさの範囲は設定の宣言 `BoundedSetting<int>` に書く）、ボタンを `FontSizeControl` で結ぶ（`FontSizeControl::createToolButtons(parent, helper, 縮小の名前, 拡大の名前)` か、置いたボタンを渡す）。A-/A+ の文字・見た目・大きさ・説明はパネルで決めない（ほかの小さなボタンも `PanelButton::setup` で整える）。列幅を保存する表は `ColumnWidthMemory` を付ける

## Development Environment

- **Qt Creator** is used for development

## Design Principles

- **MainWindow should stay lean**: Delegate logic to existing or new classes (coordinators, controllers, services). MainWindow should only handle MainWindow-specific responsibilities.
- When adding new features, prefer creating new classes in appropriate directories (`app/`, `controllers/`, `services/`, etc.) rather than adding code to MainWindow.
- **Deps/Hooks/Refs パターン**: `docs/dev/deps-hooks-refs-pattern.md` に従う。依存注入に3種の構造体パターン（Deps=外部依存注入、Hooks=上位層へのコールバック、Refs=親状態への参照）を使い分ける
- **スレッド安全性**: `docs/dev/threading-guidelines.md` に従う。UIアクセスはメインスレッド限定、ワーカーには値オブジェクトのみ渡す
- **層の依存**: 下の層は上の層を include しない。順に core・common → services → kifu（`model` ← `text` ← `formats` / `joseki`）→ engine → game → analysis・tsume（`common` ← `solver` ← `{play, gen}`）・network（`csa`・`p2p/{peer,storage,match,lobby}`）→ style → models → widgets（直下 ← `panels`）→ views（`render` ← 直下）→ board → dialogs（7 サブディレクトリ）→ ui（`policy` ← `presenters` ← `controllers`、`policy` は `widgets` 非依存）→ app（`modules` ← 直下）。音声 `audio` は `audio/config` を分離し、`widgets`・`dialogs` は再生器実体に依存しない。`headless` は `core`・`common`・`services`・`kifu` だけを使い、`automation`・`cli` は `MainWindow`・`dialogs`・`widgets`・`network` に依存しない（`cli` は盤面画像 `boardimagerenderer` だけが `views/render` を使う。規則は `tests/tst_layer_dependencies.cpp` が検査する）
- **クラス名の役割**: `*Wiring` はシグナルの接続だけ、`*Presenter` は表示への反映、`*Controller` は利用者操作の処理、`*Coordinator` は複数の部品にまたがる流れ、`*Session` は開始から終わりまでの状態を持つ一続きの処理（対局・検討・棋譜解析・定跡ファイル）。役割が変わったら名前も変える
- **モーダルのダイアログをまたいでポインタを持たない**: `exec()` の間はイベントループが回り、通信対局の次の局などで棋譜が作り直される。`KifuBranchNode*` は番号（`nodeId()`）で持ち、閉じた後に `KifuBranchTree::nodeAt` で引き直す（番号は再利用されない）。棋譜を移って・変えてよいかも閉じた後に確かめ直す
- **同じ操作の入口**: 規則を足す・直すときは、同じ操作の入口がほかにないかを確かめる（開始局面の読みは全形式、保存は名前を付けて・上書き・自動保存・`kifu.save`・`convert-kifu`、局面の読みは貼り付け・`position.set`・棋譜の読み込みなど）。1つの入口にだけ規則を置かない
- **本体と行き来して使うウィンドウ**: 親（本体）のあるトップレベルの部品（`QDialog`・浮動のドック）を、OS は本体の子ウィンドウとして扱い、いつも本体の前面に置く（本体を前面に出せない）。開いたまま本体の盤と行き来して使うウィンドウ（浮動のドック・P2P対局）は、`setVisible` で表示のたびに `DialogUtils::makeIndependentWindow` を呼び、通常のウィンドウの型にして OS の親子関係だけを外す（QWidget の親は残す）。親のある部品で `winId()` を呼ばない（Qt が親の子の部品（盤・ドック・ツールバー）をすべて OS の子ウィンドウに作り替え、最初の1コマが縮んで描かれる。表示の前に OS のウィンドウが要るなら `createWinId()`。確かめ方は `docs/dev/gui-runtime-debugging.md`）。短い間だけ開く補助のダイアログは親の前面のままでよい。独立したウィンドウは本体の後ろにも回るので、そこから出すダイアログの親は、見えているか・使われているかを確かめて決める
- **描き直しを増やさない**: 見た目の変わらない所・変わった所より広い範囲を描かない（確かめ方と Qt の仕組みは `docs/dev/gui-runtime-debugging.md` の「描き直しの確認」）
  - 行を足していく表（棋譜欄・思考の表・棋譜解析の結果の表・定跡の表）のモデルは、行の追加・削除で知らせられる変更をリセットで知らせない（リセットは表が見出しまで作り直す）
  - 頻繁に文の替わるラベルや、ドックの中身は、下の親まで同じ範囲を描かせない（`setAutoFillBackground`、自分で全面を塗る部品は `Qt::WA_OpaquePaintEvent`）。`QTabWidget` は配置のやり直しを受けるたびに全体を描き直すので、値の更新で部品の必要な大きさを変えない（`EngineInfoWidget` のように大きさを固定する）
  - モーダルでないウィンドウは `DialogUtils::showWindow` で表示する（`show()` だけだと、Qt が表示のときに予約した描き直しが最初の描画の後に走り、全体を2回描くことがある）
  - 盤の矢印・評価値グラフの前景のように自分で描く部品は、変わった所の範囲だけを `update` する
- **ファイルの分割**: 1ファイル1000行の上限（`tests/tst_structural_kpi.cpp`）に近づいたら、行数で `_ui`・`_draw` などに機械的に分けず、責務を別のクラスに切り出す
- **クラスの大きさ**: 1クラスのデータメンバ（`m_*`）は25個まで（同じテストの `classDataMemberLimit`。すでに超えているクラスは `knownLargeClasses()` に今の値で登録してあり、増やせない。減らしたら表の値も下げる）。上限に近づいたら、メンバを構造体にまとめて数だけ減らさず、責務を別のクラスに切り出す

## Code Style

- **所有権ルール**: `docs/dev/ownership-guidelines.md` に従う。QObject は parent ownership、非QObject は `std::unique_ptr` を基本とする。裸の `new/delete` は原則禁止
- Compiler warnings enabled: `-Wall -Wextra -Wpedantic -Wshadow -Wconversion` and more
- clang-tidy configured for unused code detection (see `.clang-tidy`)
- **Do not use lambda expressions in `connect()` statements**. Use the member function pointer syntax:
  ```cpp
  // Good
  connect(sender, &Sender::signal, receiver, &Receiver::slot);

  // Avoid
  connect(sender, &Sender::signal, [this]() { ... });
  ```
- **Avoid Qt container detachment in range-loops**: Use `std::as_const()` or `qAsConst()` to prevent detachment warnings:
  ```cpp
  // Good
  for (const auto &item : std::as_const(list)) { ... }

  // Warning: clazy-range-loop-detach
  for (const auto &item : list) { ... }
  ```
- **メンバ変数の初期化**: C++ Core Guidelines (C.45, C.48) に従い、以下のように使い分ける:
  - **ヘッダーでのインクラス初期化（NSDMI）**: デフォルト値が固定の場合に使用
  - **コンストラクタ初期化子リスト**: コンストラクタ引数に依存する値、基底クラス、`this`ポインタが必要な場合に使用
  ```cpp
  // ヘッダー (.h) - 固定のデフォルト値
  int m_count = 0;
  bool m_isReady = false;

  // コンストラクタ (.cpp) - 引数依存・基底クラス・this が必要な値
  MyClass::MyClass(Model* model, QObject* parent)
      : QObject(parent)
      , m_handler(std::make_unique<Handler>(this))
      , m_model(model)
  ```
- **Debug logging**: `docs/dev/debug-logging-guidelines.md` に従う。`qDebug()` はデバッグビルド専用。リリースビルドでは `QT_NO_DEBUG_OUTPUT` により無効化される
- **clazy 警告を出さないコーディング**: clazy level0,level1 の警告が出ないようにコードを書くこと。特に以下に注意:
  - **`clazy-fully-qualified-moc-types`**: `signals:` / `public slots:` の引数型はMOCが正規化できるよう完全修飾する。ネスト型は `ClassName::NestedType` と記述する。Qt6では `QVector` は `QList` に正規化されるため `QList` を使う
    ```cpp
    // Good - ネスト型を完全修飾
    void gameEnded(const MatchCoordinator::GameEndInfo& info);
    void gameStateChanged(CsaGameCoordinator::GameState state);

    // Bad - MOCが正規化できない
    void gameEnded(const GameEndInfo& info);
    void gameStateChanged(GameState state);
    ```
  - **`clazy-const-signal-or-slot`**: `const` メソッドやgetter（引数なし＋戻り値あり）を `signals:` / `public slots:` に置かない。`connect()` で使わないメソッドは `public:` セクションに配置する
  - **`clazy-range-loop-detach`**: 上記の `std::as_const()` を使用する
