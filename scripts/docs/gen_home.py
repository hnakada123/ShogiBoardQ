#!/usr/bin/env python3
"""Generate docs/index.html and its en / zh-cn / zh-tw translations."""
import html
import json
import os
import struct
from urllib.parse import quote

# リポジトリの docs/（このファイルは scripts/docs/ にある）
DOCS = os.path.join(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))), "docs")
SITE = "https://hnakada123.github.io/ShogiBoardQ/"
REPO = "https://github.com/hnakada123/ShogiBoardQ"
RELEASES = REPO + "/releases"
LATEST = RELEASES + "/latest/download/"

ORDER = ["ja", "en", "zh-cn", "zh-tw"]


def png_size(rel):
    """docs/ からの相対パスにある PNG の幅と高さ（撮り直すと言語ごとに幅が変わる）。"""
    with open(os.path.join(DOCS, rel), "rb") as f:
        head = f.read(24)
    return struct.unpack(">II", head[16:24])

META = {
    "ja": {"dir": "", "lang": "ja", "hreflang": "ja", "locale": "ja_JP", "name": "日本語", "shots": "images/"},
    "en": {"dir": "en/", "lang": "en", "hreflang": "en", "locale": "en_US", "name": "English", "shots": "images/en/"},
    "zh-cn": {"dir": "zh-cn/", "lang": "zh-Hans", "hreflang": "zh-Hans", "locale": "zh_CN", "name": "简体中文", "shots": "images/zh-cn/"},
    "zh-tw": {"dir": "zh-tw/", "lang": "zh-Hant", "hreflang": "zh-Hant", "locale": "zh_TW", "name": "繁體中文", "shots": "images/zh-tw/"},
}

# (icon, guide page) — 節へリンクするときは "page#id"。各言語の "cards" もこの文字列で引く
FEATURE_GROUPS = [
    ("play", [("game", "game-play"), ("guide", "coach"), ("strength-preset", "strength-preset"), ("clock", "time-control"), ("shidare", "shidare"), ("network", "csa-game"), ("p2p", "p2p-game"), ("nyugyoku", "nyugyoku")]),
    ("analysis", [("consideration", "consideration"), ("eval-graph", "kifu-analysis"), ("mistake-drill", "mistake-drill"), ("book", "joseki"),
                  ("joseki-tree", "joseki-tree"), ("joseki-study", "joseki-study"), ("position-viewer", "kyokumenshu-viewer")]),
    ("records", [("kifu-list", "kifu-display"), ("branch-tree", "branch-tree"), ("kifu-file", "kifu-management"), ("kifu-library", "kifu-library"), ("board-edit", "board-edit"),
                 ("image-export", "image-export")]),
    ("tsume", [("tsume-play", "tsume-play"), ("mate-search", "tsumi-search"), ("tsume-generator", "tsumeshogi-generator")]),
    ("setup", [("piece", "piece-style"), ("piece", "custom-pieces"), ("appearance", "board-colors"), ("font", "gui-font"), ("dock", "dock"),
               ("menu", "menu"), ("piece-sound", "piece-sound"), ("byoyomi-sound", "byoyomi-sound"),
               ("language", "multilanguage"), ("platform", "multi-os"),
               ("settings-reset", "settings-reset")]),
    ("ai", [("ai", "mcp-server")]),
]

PIECES = ["standard", "torafu_light", "wood_walnut", "tint_sakura", "deep_ebony", "deep_navy", "sengoku",
          "chess_facet_wood", "chess_atelier_paper", "chess_ribbon_slate", "alphabet_sei_wood", "alphabet_rin_slate"]

T = {}

T["ja"] = {
    "title": "ShogiBoardQ - 将棋の対局・検討・棋譜解析・詰将棋ソフト",
    "desc": "ShogiBoardQは、USIエンジンとの対局・検討・棋譜解析、34,000題の詰将棋（3〜69手詰）、123種類の駒と自由な盤面デザインに対応した無料の将棋ソフトです。Windows・macOS・Linuxで動作します。",
    "tw_desc": "USIエンジンとの対局・検討・棋譜解析、詰将棋34,000題（3〜69手詰）、123種類の駒。Windows・macOS・Linux対応の無料将棋ソフト。",
    "nav": ["特長", "機能", "ダウンロード", "利用ガイド"],
    "share": "共有", "menu": "メニュー", "language": "表示言語", "icon_alt": "ShogiBoardQ アイコン",
    "eyebrow": "無料・オープンソースの将棋ソフト",
    "lead": "対局・検討・棋譜解析から詰将棋まで。<br>将棋の研究に必要な機能を、ひとつの画面にまとめました。",
    "cta": ["ダウンロード", "利用ガイド"],
    "platforms": "Windows / macOS / Linux",
    "window": "将棋盤Q",
    "main_alt": "ShogiBoardQのメイン画面。検討モードでエンジンが示した3つの候補手が盤上に番号付きの矢印で表示され、下の検討タブに読み筋が並んでいる",
    "main_cap": "検討モード：エンジンの候補手を盤上の矢印と読み筋で確認できます（Linuxで撮影）",
    "stats": [("123", "駒の種類"), ("34,000", "公開の詰将棋（3〜69手詰）"), ("7", "読み込める棋譜形式"), ("4", "表示言語")],
    "hl_title": "主な特長",
    "hl_desc": "研究・外観・詰将棋の3つの場面から、ShogiBoardQの使い心地を紹介します。",
    "hl": [
        {
            "kicker": "研究・解析",
            "h3": "候補手は盤上の矢印で、<br>形勢は評価値グラフで",
            "p": "内蔵の将棋エンジンShidareか登録したUSIエンジンで、任意の局面を検討モードで調べたり、棋譜全体を一括で解析したりできます。評価値グラフと解析結果の一覧から、形勢が動いた一手をすぐに見つけられます。",
            "items": [
                "候補手は番号付きの矢印で表示。持駒を打つ手は駒台から伸びます",
                "棋譜解析で各手を、指した側から見た損失で悪手・疑問手・緩手と判定し、先後別の一致率と平均損失（1手あたり）をまとめて表示。グラフは評価値と勝率（%）を切り替えられます",
                "対局中もエンジンの最善手を矢印で確認。エンジン同士の対局では双方の思考を並べて表示",
                "定跡手は盤上に緑の矢印で表示。盤の手・エンジンの読み筋・複数の棋譜から定跡を作り、対局でエンジンに使わせられます",
                "分岐ツリー・しおり・コメントで研究内容を整理",
            ],
            "links": [("consideration", "検討モード"), ("kifu-analysis", "棋譜解析"), ("mistake-drill", "実戦やり直しドリル"), ("kifu-library", "棋譜ライブラリ・個人戦績"), ("joseki", "定跡機能")],
            "alt": "棋譜解析の結果画面。評価値グラフで45手目から形勢が後手に傾いた様子と、各手の判定・損失・形勢の一覧、先手・後手の一致率と平均損失が並んでいる",
            "cap": "棋譜解析：評価値グラフと解析結果を並べて表示",
        },
        {
            "kicker": "外観",
            "h3": "123種類の駒と、<br>自由に組み合わせる盤面",
            "p": "「表示」→「対局画面の外観…」で、駒・将棋盤・背景・駒台・対局者情報を見本から選べます。プレビューで全体を確かめながら、好みの対局画面に仕上げられます。",
            "items": [
                "駒は標準・虎斑・木肌・淡色・深色・2文字駒・簡体字・繁体字・戦国文字・絵の駒・チェス風・アルファベットの123種類",
                "将棋盤・駒台は各28種類、背景は27種類、対局者情報は22種類。おすすめの組み合わせも26種類",
                "選んだ外観は読み筋盤・詰将棋・画像出力にも反映",
            ],
            "links": [("piece-style", "駒の種類"), ("custom-pieces", "カスタム駒"), ("board-colors", "対局画面の外観")],
            "alt": "対局画面の外観ウィンドウ。駒の見本から黒檀を選び、月白の将棋盤と組み合わせたプレビューを表示している",
            "cap": "対局画面の外観：「黒檀・月白」の組み合わせ",
            "pieces_label": "駒の見本",
        },
        {
            "kicker": "詰将棋",
            "h3": "34,000題の詰将棋を、<br>盤上で解く",
            "p": "3〜69手詰を各1,000題・計34,000題公開（すべて配布パッケージに同梱）。問題一覧から選び、コンピューターの玉方を相手に盤上で詰ませます。",
            "items": [
                "初期盤面のカードで問題を選び、挑戦状況で絞り込み",
                "残り手数以内に詰ませれば正解。成立する別解も正解として判定",
                "挑戦と正解の履歴と正解手順の再生で振り返り",
                "詰み探索や詰将棋局面生成（ランダム配置・逆算編集・手順接合による長手数対応、エンジン不要の内蔵詰み探索、GUI・CLI・途中保存再開）で問題づくりにも対応",
            ],
            "links": [("tsume-play", "詰将棋対局"), ("tsumeshogi-generator", "詰将棋局面生成"), ("tsumi-search", "詰み探索")],
            "alt": "詰将棋の問題一覧。5手詰の問題が初期盤面のカードで並んでいる",
            "alt2": "詰将棋対局の画面。攻方のあなたがコンピューターの玉を詰ませる",
            "cap": "問題一覧（奥）と詰将棋対局の画面（手前）",
        },
    ],
    "pieces": ["標準の駒", "淡虎斑", "胡桃", "薄桜", "黒檀", "鉄紺", "戦国文字", "Facet（木肌）", "Atelier（白）",
               "Ribbon（墨）", "端正（木肌）", "凛（墨）"],
    "more": "詳しく見る",
    # 解説記事の節（ホームと目次。記事のある言語だけに置く）。記事は (アイコン, ガイドのページ, 見出し, ホームの説明, 目次の説明)
    "columns": {
        "title": "コラム",
        "desc": "詰将棋の読み解きや中国語の駒文字など、ShogiBoardQにまつわる解説記事をまとめています。",
        "articles": [
            ("piece", "tsume-61ply-q135-83narikyo", "詰将棋61手詰 第135問「▲８三成香」の働き解説",
             "「この駒の働き」に無関係に見える32手目 △１二玉・△１三玉 が載る理由と、▲８三成香が配置として必須であることを、局面図と手順再生動画で詳しく解説します。",
             "「この駒の働き」に無関係に見える32手目 △１二玉・△１三玉 が記載される理由と、▲８三成香が配置として必須であることを、局面図・手順再生動画・判定ロジックで解説します。"),
            ("language", "chinese-piece-characters", "中国語の駒文字：簡体字・繁体字の駒と、と金が「と」のままの理由",
             "簡体字・繁体字の駒で日本語の駒からどの字を替えたのか、と金をなぜ「と」のままにしたのか、なぜ中国語の書体で描いたのかを、駒の画像と字形の図で解説します。",
             "簡体字・繁体字の駒で日本語の駒からどの字を替えたのか、と金をなぜ「と」のままにしたのか、なぜ中国語の書体で描いたのかを、駒の画像と字形の図で解説します。"),
        ],
    },
    "ft_title": "機能一覧",
    "ft_desc": "利用ガイドで、すべての機能の使い方を目的別に解説しています。",
    "engine_note": "対局・検討・解析には、内蔵の将棋エンジンShidareを登録なしで使えます。USIプロトコルに対応したほかの<a href=\"{engine}\">将棋エンジンを登録</a>して使うこともできます。参考にさせていただいた将棋対局ソフトと将棋エンジンの開発者の方々に感謝いたします。",
    "groups": {"play": "対局", "analysis": "研究・解析", "records": "棋譜・局面の操作", "tsume": "詰将棋",
               "setup": "導入・画面設定", "ai": "AI連携"},
    "cards": {
        "game-play": ("対局機能", "人間対エンジン・エンジン同士・人間同士で対局。駒落ち・持ち時間・エンジンの定跡・連続対局・中断した対局の再開に対応。"),
        "coach": ("指導対局・この手の意味", "ヒントを少しずつ見て、自分の一手とShidareの候補手を比較。駒の利きや相手の応手を盤上で確認できます。"),
        "strength-preset": ("段級位（強さ）プリセット", "エンジン設定を書き換えずに、対局開始ダイアログから内蔵 Shidare や対応エンジンの強さ（15級〜六段・全力）を1対局単位で選べます。勝敗に合わせた「おすすめの強さ」も出ます。"),
        "shidare": ("将棋エンジン Shidare", "ShogiBoardQに内蔵しているUSIエンジン。登録なしで対局・検討・解析に使え、詰将棋対局と詰将棋局面生成の内蔵の探索にも使われています。"),
        "csa-game": ("CSA通信対局", "floodgateなどCSAプロトコル対応サーバーに接続し、人間またはエンジンで通信対局できます。TLSの暗号化接続にも対応。"),
        "p2p-game": ("P2P対局", "対局サーバーを使わずに、知り合いと招待でつないで指し、開始と結果を双方で確定した対局記録を残します（Linux・Windows・macOS）。"),
        "nyugyoku": ("入玉宣言", "持将棋の点数を計算し、24点法・27点法に基づく入玉宣言を判定します。"),
        "time-control": ("持ち時間と時計", "持ち時間・秒読み・1手ごとの加算の設定と時計の見方。秒読みや残り時間のカウントダウン音声（内蔵の対局時計音・カスタム音声フォルダ対応）や、時間が少ないときの警告の色も備えています。"),
        "consideration": ("検討モード", "任意の局面でエンジンに候補手を考えさせ、複数の読み筋と矢印で比較します。読み筋は別の盤で1手ずつ再生できます。"),
        "kifu-analysis": ("棋譜解析", "棋譜全体をエンジンで解析し、各手の損失と悪手・疑問手・緩手の判定、先後別の一致率と平均損失を表示。評価値・勝率（%）グラフで形勢の推移を確認でき、結果は棋譜に残せます。"),
        "mistake-drill": ("実戦やり直しドリル", "棋譜解析で見つかった悪手・疑問手・詰み逃しの局面を抽出し、盤上で最善手を1問ずつ解き直し。反撃手順も盤上で再生できます。自分の悪手は復習帳にたまり、日をあけて解き直せます。"),
        "joseki": ("定跡機能", "やねうら王形式の定跡手を一覧と盤上の矢印で表示。エンジンに定跡を使わせた対局や、盤の手・エンジンの読み筋・複数の棋譜からの定跡づくりに対応。"),
        "joseki-tree": ("定跡ツリー", "定跡手を起点の局面から木の形に並べ、出現比率・評価値・合流を見ながら、棋譜を動かさずに読み進められます。"),
        "joseki-study": ("定跡学習", "美濃・エルモ・雁木・棒銀・四間飛車・横歩取りなど同梱21コース（後手番を含む）を解説とドリルで学び、手持ち定跡の暗記練習・Shidare簡易解析・戦型自動判定・カスタムコースにも対応。"),
        "kyokumenshu-viewer": ("局面集ビューア", "SFEN形式の局面集を盤面で閲覧し、選んだ局面をメイン画面に取り込めます。"),
        "kifu-display": ("棋譜表示", "指し手・消費時間・しおり・コメント・分岐を表示。棋譜と座標は英語式の表記にも切り替えられます。"),
        "branch-tree": ("分岐ツリー", "本譜と変化を一覧し、右クリックで本譜の入れ替えや削除ができます。盤上で指した手やエンジンの読み筋も変化として記録できます。"),
        "kifu-management": ("棋譜管理", "KIF・KI2・CSA・JKF・USI・SFEN・USENの読み書きとコピー・貼り付け、対局情報の編集に対応。"),
        "kifu-library": ("棋譜ライブラリ・個人戦績", "終局した棋譜を自動で登録し、棋譜フォルダもSQLite＋戦型・囲い自動判定で高速索引化。現在の盤面との同一局面検索や、先後別・戦型別・囲い別の個人勝率集計を行えます。"),
        "board-edit": ("盤面編集", "駒箱を使って自由に駒を配置し、作った局面から対局や検討を始められます。"),
        "image-export": ("画像エクスポート", "盤面や評価値グラフを画像として保存・コピーできます。"),
        "tsume-play": ("詰将棋対局", "付属の3〜69手詰の問題集（34,000題）や自作の局面集を盤上で解き、挑戦履歴と正解手順で振り返ります。毎日5問の「今日の詰将棋」も。"),
        "tsumi-search": ("詰み探索", "USIエンジンで詰みを探し、詰み手順を表示します。"),
        "tsumeshogi-generator": ("詰将棋局面生成", "短手数のランダム配置から逆算・編集や手順接合による長手数（最大301手）まで、内蔵の詰み探索かUSIエンジンを使ってGUIやCLIで自動生成し、余詰・駒余り・不要駒を検査して保存します。"),
        "piece-style": ("駒の種類", "標準の駒に加え、虎斑・2文字駒・簡体字・繁体字・戦国文字・絵の駒・チェス風・アルファベットなど全123種類。"),
        "custom-pieces": ("オリジナル駒・カスタム駒仕様", "アプリ内で書体・1文字/2文字・木目・配色を選んでオリジナル駒を制作。外部ツールで作った駒フォルダの読み込みにも対応。"),
        "board-colors": ("対局画面の外観", "駒・将棋盤・背景・駒台・対局者情報を見本から自由に組み合わせます。画面全体の明るい・暗いの配色も選べます。"),
        "gui-font": ("GUI全体のフォント", "メニュー・棋譜・ログ・各ダイアログの書体をまとめて変更。見本で確かめてから選べます。"),
        "dock": ("ドック機能", "棋譜・思考・評価値グラフなどのパネルを自由に配置し、レイアウトを保存できます。"),
        "menu": ("メニュー機能", "アイコン付きのメニューパネルから各操作へすばやくアクセス。お気に入りも登録できます。"),
        "piece-sound": ("駒音", "駒を指したときの駒音のオン・オフと、音量・音の高さ・音質を調整できます。"),
        "byoyomi-sound": ("秒読み音声", "残り時間が少なくなると、予告・カウント・時間切れの音で知らせます。音量・音質の調整や、自分で用意した音声ファイルにも対応。"),
        "multilanguage": ("多言語対応", "日本語・英語・中国語（簡体字／繁体字）のUIに対応。「設定」→「言語設定」で切り替えられます。"),
        "multi-os": ("クロスプラットフォーム", "Qt 6で開発し、Linux・macOS・Windowsで動作します。"),
        "settings-reset": ("設定の初期化と設定ファイル", "エンジン登録を含むすべての設定を初期値に戻す方法と、設定ファイル<code>ShogiBoardQ.ini</code>のOSごとの保存場所。"),
        "mcp-server": ("AIクライアント連携（MCP）", "Claude・Cursor・VS CodeなどのAIクライアントから、棋譜変換・解析・詰将棋生成・アプリ操作を依頼できます。"),
    },
    "dl_title": "ダウンロード",
    "dl_desc": "最新版はGitHubのリリースページから入手できます。無料でご利用いただけます。",
    "dl": {
        "windows": ("Windows", "Windows 64ビット版（x64）",
                    ["ZIPをダウンロードしてすべて展開", "<code>ShogiBoardQ.exe</code> を起動"], "Windows版（ZIP）"),
        "windows_installer": ("Windowsインストーラ", "Windows 64ビット版（x64）",
                              ["インストーラをダウンロードして実行", "「Windows によって PC が保護されました」と表示されたら「詳細情報」→「実行」", "スタートメニューからShogiBoardQを起動"],
                              "Windows版（インストーラ）"),
        "macos": ("macOS", "Apple Silicon搭載のMac",
                  ["ZIPを展開してDMGを開く", "<code>ShogiBoardQ.app</code> をアプリケーションフォルダへ", "初回起動が止められたら「システム設定」→「プライバシーとセキュリティ」で許可"],
                  "macOS版（ZIP）"),
        "linux": ("Linux", "x86_64（AppImage）",
                  ["ZIPを展開", "<code>ShogiBoardQ-linux-x86_64.AppImage</code> に実行権限を付けて起動"], "Linux版（ZIP）"),
        "arch": ("Arch Linux", "x86_64（pacman）",
                 ["ZIPを展開", "<code>sudo pacman -Syu</code> でシステムを更新", "展開したフォルダで <code>sudo pacman -U ./shogiboardq-*.pkg.tar.zst</code> を実行"],
                 "Arch Linux版（ZIP）"),
        "ubuntu": ("Ubuntu", "Ubuntu Desktop 26.04.1 LTS・26.10（x86_64）",
                   ["ZIPを展開", "<code>sudo apt update</code> でパッケージ一覧を更新", "展開したフォルダで <code>sudo apt install ./shogiboardq_*.deb</code> を実行"],
                   "Ubuntu版（ZIP）"),
        "fedora": ("Fedora", "Fedora 44・45（x86_64）",
                   ["ZIPを展開", "<code>sudo dnf upgrade <span class=\"nowrap\">--refresh</span></code> でシステムを更新", "展開したフォルダで <code>sudo dnf install ./shogiboardq-*.x86_64.rpm</code> を実行"],
                   "Fedora版（ZIP）"),
        "rhel10": ("RHEL 10系", "RHEL・AlmaLinux・Rocky Linux 10.3以降（x86_64）",
                   ["ZIPを展開し、中の <code>INSTALL.md</code> の手順でEPELを有効にする", "<code>sudo dnf upgrade <span class=\"nowrap\">--refresh</span></code> でシステムを更新", "展開したフォルダで <code>sudo dnf install ./shogiboardq-*.x86_64.rpm</code> を実行"],
                   "RHEL 10系版（ZIP）"),
    },
    "dl_note": "各パッケージには、詰将棋問題集（3〜69手詰・34,000題）と将棋エンジンShidare（定跡付き）を同梱しています。動作条件と変更点は<a href=\"{rel}\">リリースノート</a>をご覧ください。",
    "build_title": "ソースからビルド",
    "build_desc": "リポジトリをサブモジュールごと取得し、Qt 6とCMakeでビルドできます（P2P対局のビルドには Rust と libsodium も使います）。各OSの手順を利用ガイドで解説しています。",
    "build_links": ["Linux ビルド手順", "Windows ビルド手順", "macOS ビルド手順"],
    "repo": "GitHubリポジトリ",
    "license_title": "ライセンス",
    "license": [
        "ShogiBoardQは <a href=\"https://www.gnu.org/licenses/gpl-3.0.html\"><strong>GNU General Public License v3.0 (GPL-3.0)</strong></a> のもとで公開されているフリーソフトウェアです。",
        ["ソフトウェアの利用・改変・再配布は自由です。改変・利用にあたって作者への連絡は不要です。",
         "改変して配布する場合は、同じGPL-3.0ライセンスのもとでソースコードを公開する必要があります。",
         "本ソフトウェアは<strong>無保証</strong>で提供されます。いかなる場合においても、作者は本ソフトウェアの使用によって生じた損害について一切の責任を負いません。"],
        "ライセンス全文は <a href=\"{license}\">LICENSE</a> ファイルをご覧ください。",
    ],
    "foot_tag": "将棋の対局・検討・棋譜解析・詰将棋ソフト",
    "foot_site": "サイト", "foot_links": "リンク", "foot_releases": "リリース",
    "foot_discussions": "質問・要望（Discussions）", "foot_issues": "不具合の報告",
}

T["en"] = {
    "title": "ShogiBoardQ - Shogi Software for Playing, Analysis, and Tsume Shogi",
    "desc": "ShogiBoardQ is free shogi software for playing against USI engines, studying positions, analyzing game records, solving 34,000 tsume shogi puzzles (mate in 3–69), and customizing the board with 123 piece styles. It runs on Windows, macOS, and Linux.",
    "tw_desc": "Play USI engines, analyze games, and solve 34,000 tsume puzzles (mate in 3–69). Free shogi software for Windows, macOS, and Linux.",
    "nav": ["Highlights", "Features", "Download", "User Guide"],
    "share": "Share", "menu": "Menu", "language": "Language", "icon_alt": "ShogiBoardQ icon",
    "eyebrow": "Free and open-source shogi software",
    "lead": "From games and engine analysis to tsume shogi:<br>everything you need to study shogi, in one window.",
    "cta": ["Download", "User Guide"],
    "platforms": "Windows / macOS / Linux",
    "window": "ShogiBoardQ",
    "main_alt": "ShogiBoardQ main window in Consideration mode. The engine's three candidate moves are drawn on the board as numbered arrows, and their lines are listed in the Consideration tab.",
    "main_cap": "Consideration mode: compare an engine's candidate moves with on-board arrows and lines (captured on Linux with the English interface)",
    "stats": [("123", "piece styles"), ("34,000", "tsume puzzles (mate&nbsp;in&nbsp;3&#8288;–&#8288;69)"), ("7", "game record formats"), ("4", "interface languages")],
    "hl_title": "Highlights",
    "hl_desc": "A quick tour of studying, customizing, and solving puzzles in ShogiBoardQ.",
    "hl": [
        {
            "kicker": "Study &amp; Analysis",
            "h3": "Candidate moves as arrows,<br>the game's flow as a graph",
            "p": "Use the built-in Shidare engine or a USI engine you register to explore any position in Consideration mode or analyze a whole game at once. The evaluation graph and the results table take you straight to the moves where the game turned.",
            "items": [
                "Candidate moves appear as numbered arrows; drops start from the piece stand",
                "Game Analysis rates each move as a blunder, mistake or inaccuracy by the loss for the side that moved, and sums up each side's match rate and average loss; switch the chart between score and win rate (%)",
                "See the engine's best move as an arrow during games; engine-vs-engine games show both sides' thinking",
                "Book moves appear as green arrows on the board; build books from board moves, engine lines, and game records, and let engines play from them",
                "Organize your study with the branch tree, bookmarks, and comments",
            ],
            "links": [("consideration", "Consideration Mode"), ("kifu-analysis", "Game Analysis"), ("mistake-drill", "Mistake Retry Drill"), ("kifu-library", "Game Library &amp; Stats"), ("joseki", "Opening Books")],
            "alt": "Game Analysis results. The evaluation graph shows the game tilting toward White from move 45, next to a table of each move's quality, loss and position, with each side's match rate and average loss.",
            "cap": "Game Analysis: the evaluation graph beside the results table",
        },
        {
            "kicker": "Appearance",
            "h3": "123 piece styles,<br>and a board you design",
            "p": "Open View → Game Appearance… to choose pieces, board, background, piece stands, and player cards from samples, and check the whole screen in the live preview.",
            "items": [
                "123 piece styles: standard, tiger grain, wood, light, deep, 2-character, Simplified and Traditional Chinese, Sengoku Kanji, illustrated, chess-inspired, and alphabet",
                "28 boards and piece stands each, 27 backgrounds, 22 player-card styles, and 26 suggested combinations",
                "Your choice also applies to the PV board, tsume shogi, and exported images",
            ],
            "links": [("piece-style", "Piece Styles"), ("custom-pieces", "Custom Pieces"), ("board-colors", "Game Appearance")],
            "alt": "Game Appearance window with Ebony pieces selected and previewed on a Moon White board",
            "cap": "Game Appearance: the Ebony / Moon White combination",
            "pieces_label": "Sample piece styles",
        },
        {
            "kicker": "Tsume Shogi",
            "h3": "Solve 34,000 tsume shogi puzzles<br>on the board",
            "p": "1,000 puzzles each for mates in 3 to 69 plies (34,000 in total, all bundled in release packages). Pick one from the list and checkmate the king against a computer defender.",
            "items": [
                "Browse puzzles as board cards and filter them by progress",
                "Mate within the remaining moves to solve it; valid alternative solutions count too",
                "Review your attempt history and replay the solution",
                "Create puzzles with Mate Search and the Tsume Shogi Generator (random placement, retrograde editing and line splicing for long mates, a built-in solver that needs no engine, GUI/CLI, checkpoint save/resume)",
            ],
            "links": [("tsume-play", "Tsume Shogi Play"), ("tsumeshogi-generator", "Tsume Shogi Generator"), ("tsumi-search", "Mate Search")],
            "alt": "Tsume shogi puzzle list showing mate-in-5 puzzles as board cards",
            "alt2": "Tsume Shogi Play window where you attack the king defended by the computer",
            "cap": "The puzzle list (back) and the Tsume Shogi Play window (front)",
        },
    ],
    "pieces": ["Standard Pieces", "Light Tiger Grain", "Walnut", "Pale Cherry", "Ebony", "Iron Navy", "Sengoku Kanji",
               "Facet (Wood)", "Atelier (White)", "Ribbon (Ink)", "Sei (Wood)", "Rin (Ink)"],
    "more": "Learn more",
    "columns": {
        "title": "Columns",
        "desc": "In-depth articles about ShogiBoardQ, including tsume shogi analysis and how the Chinese piece characters were chosen.",
        "articles": [
            ("piece", "tsume-61ply-q135-83narikyo", "Mate in 61, Problem 135: Role of ▲+L8c",
             "Explains with diagrams and move-replay videos why the seemingly unrelated move 32 △K-1b and △K-1c appear under “Role of This Piece” and why ▲+L8c is indispensable.",
             "Explains with diagrams, move-replay videos, and detection logic why the seemingly unrelated move 32 △K-1b and △K-1c appear under “Role of This Piece” and why ▲+L8c is indispensable."),
            ("language", "chinese-piece-characters", "Chinese Piece Characters: Simplified and Traditional Pieces, and Why the Promoted Pawn Stays と",
             "Which characters the Simplified and Traditional Chinese pieces change from the Japanese pieces, why the promoted pawn stays と, and why the pieces use Chinese typefaces, explained with piece images and glyph comparisons.",
             "Which characters the Simplified and Traditional Chinese pieces change from the Japanese pieces, why the promoted pawn stays と, and why the pieces use Chinese typefaces, explained with piece images and glyph comparisons."),
        ],
    },
    "ft_title": "Features",
    "ft_desc": "The User Guide explains every feature, organized by task.",
    "engine_note": "Games and analysis can use the built-in Shidare engine without registration. You can also <a href=\"{engine}\">register</a> other shogi engines that support the USI protocol. We thank the developers of shogi engines, and the developers of the shogi applications we learned from, for their work.",
    "groups": {"play": "Playing", "analysis": "Study &amp; Analysis", "records": "Records &amp; Positions",
               "tsume": "Tsume Shogi", "setup": "Setup &amp; Appearance", "ai": "AI Integration"},
    "cards": {
        "game-play": ("Playing Games", "Human vs. engine, engine vs. engine, or human vs. human, with handicaps, clocks, opening books for engines, engine series, and resumable games."),
        "coach": ("Coaching and move explanations", "Get hints in stages, compare your move with Shidare’s candidate and replay the reply on the board."),
        "strength-preset": ("Dan/Kyu Strength Presets", "Pick an engine's dan/kyu level (15-kyu to 6-dan or Full Strength) directly in the Start Game dialog for a single game without altering saved engine profiles, with a suggested strength based on your results."),
        "shidare": ("Shidare Shogi Engine", "A USI engine built into ShogiBoardQ for play and analysis without registration. It also powers the built-in solvers of Tsume Shogi Play and the Tsume Shogi Generator."),
        "csa-game": ("CSA Network Play", "Connect to CSA-protocol servers such as floodgate, including over TLS, and play as a human or with an engine."),
        "p2p-game": ("P2P Games", "Play people you know by invitation without a game server, and keep a game record confirmed by both players (Linux, Windows and macOS)."),
        "nyugyoku": ("Entering King Declaration", "Count jishogi points and check declarations under the 24-point and 27-point rules."),
        "time-control": ("Time Control and Clocks", "Main time, byoyomi, and per-move increment, how to read the clocks, byoyomi countdown audio (built-in clock tones or custom WAV folder), and low-time warning colors."),
        "consideration": ("Consideration Mode", "Let an engine study any position, compare several lines with arrows, and replay each line on a separate board."),
        "kifu-analysis": ("Game Analysis", "Analyze a whole game: each move's loss and quality (blunder, mistake, inaccuracy), per-side match rate and average loss, and the flow on the score or win-rate (%) graph. Results can be saved in the game record."),
        "mistake-drill": ("Game Mistake Retry Drill", "Turn blunders, mistakes, and missed mates from Game Analysis into an interactive board drill, complete with opponent refutation replay. Your own mistakes go into a review list that brings them back on later days."),
        "joseki": ("Opening Books", "Show YaneuraOu-format book moves in a table and as board arrows, let engines play from the book, and build books from board moves, engine lines, and game records."),
        "joseki-tree": ("Joseki Tree", "Lay out book moves as a tree from any position, read share, score, and transpositions, and browse ahead without moving the game record."),
        "joseki-study": ("Joseki Study", "Learn 21 bundled castle and opening courses for both sides with guided lessons and drills, practice from your own joseki books, check off-book moves with Shidare, detect openings automatically, and import custom packs."),
        "kyokumenshu-viewer": ("SFEN Collection Viewer", "Browse SFEN position collections on a board and import a position into the main window."),
        "kifu-display": ("Game Record Display", "View moves, times, bookmarks, comments, and variations. Records and coordinates can use Western notation."),
        "branch-tree": ("Branch Tree", "List the main line and variations, promote or delete them, and keep moves played on the board and engine PVs as variations."),
        "kifu-management": ("Game Record Management", "Load and save KIF, KI2, CSA, JKF, USI, SFEN, and USEN, copy or paste via the clipboard, and edit game info."),
        "kifu-library": ("Game Library &amp; Personal Stats", "Finished games are added automatically. Index your game folders in SQLite with automatic opening and castle detection, instant identical-position lookup, and personal win-rate breakdowns."),
        "board-edit": ("Board Editing", "Arrange pieces freely with the piece box, then start a game or analysis from that position."),
        "image-export": ("Image Export", "Save or copy the board and the evaluation graph as images."),
        "tsume-play": ("Tsume Shogi Play", "Solve the 34,000 bundled puzzles (mate in 3–69) or your own collections on the board, review your history and solutions, and take on five puzzles a day with Today's Tsume."),
        "tsumi-search": ("Mate Search", "Search for a mate with a USI engine and show the mating line."),
        "tsumeshogi-generator": ("Tsume Shogi Generator", "Generate puzzles in the GUI or CLI with the built-in solver or a USI engine—from short random positions to long mates up to 301 plies via retrograde editing or line splicing—with uniqueness, surplus, and piece checks."),
        "piece-style": ("Piece Styles", "123 styles in all, including tiger grain, 2-character, Simplified and Traditional Chinese, Sengoku Kanji, illustrated, chess-inspired, and alphabet pieces."),
        "custom-pieces": ("Custom Pieces & Pack Spec", "Create original 1- or 2-character pieces in-app with custom fonts and wood grain, or import external piece folders following the v1 specification."),
        "board-colors": ("Game Appearance", "Combine pieces, board, background, piece stands, and player cards freely from samples, and choose a light or dark color scheme for the whole app."),
        "gui-font": ("Application Font", "Change the font of menus, game records, logs, and dialogs at once, with a live preview."),
        "dock": ("Dock Panels", "Arrange the record, thinking, graph, and other panels freely and save your layout."),
        "menu": ("Menu Panel", "Reach commands quickly from an icon menu panel, and register your favorites."),
        "piece-sound": ("Piece Sound", "Turn the move sound on or off and adjust its volume, pitch, and tone."),
        "byoyomi-sound": ("Byoyomi Sound", "Notice, tick, and timeout tones when the clock runs low. Adjust the volume and tone, or use your own sound files."),
        "multilanguage": ("Language Support", "Japanese, English, and Chinese (Simplified or Traditional) interfaces, switchable from Settings → Language."),
        "multi-os": ("Cross-Platform Support", "Built with Qt 6 for Linux, macOS, and Windows."),
        "settings-reset": ("Reset Settings &amp; Settings File", "How to reset all settings, including registered engines, and where <code>ShogiBoardQ.ini</code> is stored on each OS."),
        "mcp-server": ("AI Client Integration (MCP)", "Ask Claude, Cursor, VS Code, and other AI clients to convert records, analyze, generate puzzles, and operate the app."),
    },
    "dl_title": "Download",
    "dl_desc": "Get the latest release from GitHub. ShogiBoardQ is free to use.",
    "dl": {
        "windows": ("Windows", "64-bit Windows (x64)",
                    ["Download the ZIP and extract all files", "Run <code>ShogiBoardQ.exe</code>"], "Windows (ZIP)"),
        "windows_installer": ("Windows Installer", "64-bit Windows (x64)",
                              ["Download and run the installer", "If “Windows protected your PC” appears, choose More info → Run anyway", "Start ShogiBoardQ from the Start menu"],
                              "Windows (Installer)"),
        "macos": ("macOS", "Mac with Apple silicon",
                  ["Extract the ZIP and open the DMG", "Drag <code>ShogiBoardQ.app</code> to Applications", "If the first launch is blocked, allow it in System Settings → Privacy &amp; Security"],
                  "macOS (ZIP)"),
        "linux": ("Linux", "x86_64 (AppImage)",
                  ["Extract the ZIP", "Make <code>ShogiBoardQ-linux-x86_64.AppImage</code> executable and run it"], "Linux (ZIP)"),
        "arch": ("Arch Linux", "x86_64 (pacman)",
                 ["Extract the ZIP", "Update the system with <code>sudo pacman -Syu</code>", "In the extracted folder, run <code>sudo pacman -U ./shogiboardq-*.pkg.tar.zst</code>"],
                 "Arch Linux (ZIP)"),
        "ubuntu": ("Ubuntu", "Ubuntu Desktop 26.04.1 LTS / 26.10 (x86_64)",
                   ["Extract the ZIP", "Update the package list with <code>sudo apt update</code>", "In the extracted folder, run <code>sudo apt install ./shogiboardq_*.deb</code>"],
                   "Ubuntu (ZIP)"),
        "fedora": ("Fedora", "Fedora 44 / 45 (x86_64)",
                   ["Extract the ZIP", "Update the system with <code>sudo dnf upgrade <span class=\"nowrap\">--refresh</span></code>", "In the extracted folder, run <code>sudo dnf install ./shogiboardq-*.x86_64.rpm</code>"],
                   "Fedora (ZIP)"),
        "rhel10": ("RHEL 10", "RHEL, AlmaLinux, Rocky Linux 10.3 or later (x86_64)",
                   ["Extract the ZIP and enable EPEL as described in <code>INSTALL.md</code> (in Japanese)", "Update the system with <code>sudo dnf upgrade <span class=\"nowrap\">--refresh</span></code>", "In the extracted folder, run <code>sudo dnf install ./shogiboardq-*.x86_64.rpm</code>"],
                   "RHEL 10 (ZIP)"),
    },
    "dl_note": "Every package includes the 3–69-ply tsume shogi collections (34,000 puzzles) and the Shidare engine with its opening book. See the <a href=\"{rel}\">release notes</a> (in Japanese) for system requirements and changes.",
    "build_title": "Build from Source",
    "build_desc": "Clone the repository with its submodules and build it with Qt 6 and CMake (building P2P games also uses Rust and libsodium). The User Guide walks through each OS.",
    "build_links": ["Linux Build Guide", "Windows Build Guide", "macOS Build Guide"],
    "repo": "GitHub Repository",
    "license_title": "License",
    "license": [
        "ShogiBoardQ is free software released under the <a href=\"https://www.gnu.org/licenses/gpl-3.0.html\"><strong>GNU General Public License v3.0 (GPL-3.0)</strong></a>.",
        ["You may use, modify, and redistribute this software freely. You do not need to contact the author to use or modify it.",
         "If you distribute a modified version, you must make its source code available under the same GPL-3.0 license.",
         "This software is provided with <strong>NO WARRANTY</strong>. The author accepts no liability for any damages arising from the use of this software."],
        "For the full license text, see the <a href=\"{license}\">LICENSE</a> file.",
    ],
    "foot_tag": "Shogi software for playing, analysis, and tsume shogi",
    "foot_site": "Site", "foot_links": "Links", "foot_releases": "Releases",
    "foot_discussions": "Questions &amp; requests (Discussions)", "foot_issues": "Bug reports",
}

T["zh-cn"] = {
    "title": "ShogiBoardQ - 将棋对局、分析与诘棋软件",
    "desc": "ShogiBoardQ 是一款免费的将棋（日本象棋）软件，支持与 USI 引擎对局、局面研究和棋谱分析，提供 34,000 道诘棋题目（3～69 手诘），并提供 123 种棋子和可自由搭配的棋盘外观。可在 Windows、macOS 和 Linux 上运行。",
    "tw_desc": "与 USI 引擎对局、分析棋谱、挑战 34,000 道诘棋（3～69 手诘）。适用于 Windows、macOS、Linux 的免费将棋软件。",
    "nav": ["特色", "功能", "下载", "使用指南"],
    "share": "分享", "menu": "菜单", "language": "语言", "icon_alt": "ShogiBoardQ 图标",
    "eyebrow": "免费开源的将棋软件",
    "lead": "从对局、研究、棋谱分析到诘棋，<br>研究将棋所需的功能都集中在一个窗口中。",
    "cta": ["下载", "使用指南"],
    "platforms": "Windows / macOS / Linux",
    "window": "ShogiBoardQ",
    "main_alt": "ShogiBoardQ 主窗口的研究模式。引擎给出的 3 个候选着法以带编号的箭头显示在棋盘上，下方“研究”标签页列出了各自的主要变化。",
    "main_cap": "研究模式：通过棋盘上的箭头和主要变化比较引擎的候选着法（在 Linux 上以简体中文界面截图）",
    "stats": [("123", "种棋子样式"), ("34,000", "道公开诘棋（3～69 手诘）"), ("7", "种可读取的棋谱格式"), ("4", "种界面语言")],
    "hl_title": "主要特色",
    "hl_desc": "从研究、外观和诘棋三个场景，介绍 ShogiBoardQ 的使用体验。",
    "hl": [
        {
            "kicker": "研究与分析",
            "h3": "候选着法化作箭头，<br>形势变化一目了然",
            "p": "使用内置的将棋引擎 Shidare 或注册的 USI 引擎，即可在研究模式中分析任意局面，或一次性分析整盘棋谱。借助评价值图表和分析结果列表，可以迅速找到形势发生转折的那一手。",
            "items": [
                "候选着法以带编号的箭头显示，打入的着法从驹台引出",
                "棋谱分析根据走子一方的损失判定恶手、疑问手、缓手，并汇总先后手的一致率与平均损失，图表可切换评价值与胜率（%）",
                "对局中也能用箭头查看引擎的最佳着法；引擎对引擎时可同时显示双方的思考",
                "定跡着法以绿色箭头显示在棋盘上；可从棋盘着法、引擎的主要变化和多个棋谱注册定跡，并让引擎在对局中使用",
                "通过变化树、书签和注释整理研究内容",
            ],
            "links": [("consideration", "研究模式"), ("kifu-analysis", "棋谱分析"), ("mistake-drill", "实战错手练习"), ("kifu-library", "棋谱库与个人战绩"), ("joseki", "定跡")],
            "alt": "棋谱分析结果。评价值图表显示从第 45 手起形势倒向后手，旁边是各手的判定、损失与形势列表，以及先后手的一致率与平均损失。",
            "cap": "棋谱分析：评价值图表与分析结果并排显示",
        },
        {
            "kicker": "外观",
            "h3": "123 种棋子，<br>自由搭配棋盘外观",
            "p": "通过“视图”→“对局外观…”，可以从样本中分别选择棋子、棋盘、背景、驹台和对局者信息，并在预览中确认整体效果。",
            "items": [
                "棋子共 123 种：标准、虎纹、木纹、浅色、深色、二字棋子、简体字、繁体字、战国汉字、插画棋子、国际象棋风格和字母",
                "棋盘、驹台各 28 种，背景 27 种，对局者信息 22 种，另有 26 种推荐组合",
                "所选外观同样应用于变化棋盘、诘棋和导出的图片",
            ],
            "links": [("piece-style", "棋子样式"), ("custom-pieces", "自定义棋子"), ("board-colors", "对局外观")],
            "alt": "对局外观窗口。在棋子样本中选择了乌木，并与月白棋盘组合进行预览。",
            "cap": "对局外观：“乌木／月白”组合",
            "pieces_label": "棋子样式示例",
        },
        {
            "kicker": "诘棋",
            "h3": "在棋盘上挑战<br>34,000 道诘棋",
            "p": "公开 3～69 手诘各 1,000 道、共 34,000 道（全部随发布包附带）。从题目列表中选题，与电脑防守方对弈，在棋盘上将死对方的玉。",
            "items": [
                "以棋盘卡片浏览题目，并按挑战进度筛选",
                "在剩余手数内将死即为正解，成立的其他解法同样判为正确",
                "通过挑战记录和正解手顺回放进行复盘",
                "还可以用将死搜索和诘棋局面生成器（随机布子与面向长手数的逆推/编辑、手顺拼接，无需外部引擎的内置将死搜索，支持 GUI、CLI 与断点续传）自己出题",
            ],
            "links": [("tsume-play", "诘棋练习"), ("tsumeshogi-generator", "诘棋局面生成器"), ("tsumi-search", "将死搜索")],
            "alt": "诘棋题集列表，以棋盘卡片显示 5 手诘题目",
            "alt2": "诘棋练习窗口，由你作为攻方将死电脑防守的玉",
            "cap": "题目列表（后）与诘棋练习窗口（前）",
        },
    ],
    "pieces": ["标准棋子", "浅虎纹", "胡桃木", "淡樱", "乌木", "铁蓝", "战国汉字", "Facet（木色）", "Atelier（白色）",
               "Ribbon（墨色）", "端正（木色）", "凛（墨色）"],
    "more": "了解更多",
    "columns": {
        "title": "专栏",
        "desc": "汇集与 ShogiBoardQ 相关的解说文章，包括诘棋解析以及中文棋子文字的选择方法。",
        "articles": [
            ("piece", "tsume-61ply-q135-83narikyo", "61 手诘 第 135 题“▲８三成香”的作用解说",
             "用局面图和手顺播放视频详细解说“此棋子的作用”中为何会出现看似无关的第 32 手 △１二玉・△１三玉，以及 ▲８三成香 为何不可或缺。",
             "用局面图、手顺播放视频和判定逻辑解说“此棋子的作用”中为何会列出看似无关的第 32 手 △１二玉・△１三玉，以及 ▲８三成香 为何不可或缺。"),
            ("language", "chinese-piece-characters", "中文棋子文字：简体字・繁体字棋子，以及と金仍写作“と”的理由",
             "用棋子图片和字形对照，解说简体字・繁体字棋子换了日文棋子的哪些字、と金为什么仍写作“と”，以及为什么使用中文字体绘制。",
             "用棋子图片和字形对照，解说简体字・繁体字棋子换了日文棋子的哪些字、と金为什么仍写作“と”，以及为什么使用中文字体绘制。"),
        ],
    },
    "ft_title": "功能一览",
    "ft_desc": "使用指南按用途介绍了全部功能的用法。",
    "engine_note": "对局、研究和分析可以直接使用内置的将棋引擎 Shidare，无需注册。也可以<a href=\"{engine}\">注册</a>其他支持 USI 协议的将棋引擎来使用。在此向各位将棋引擎开发者，以及我们参考过的将棋对局软件的开发者致以谢意。",
    "groups": {"play": "对局", "analysis": "研究与分析", "records": "棋谱与局面", "tsume": "诘棋",
               "setup": "界面与设置", "ai": "AI 集成"},
    "cards": {
        "game-play": ("对局", "支持人与引擎、引擎与引擎、人与人对局，可设置让子、用时和引擎使用的定跡，还能连续对局或继续中断的对局。"),
        "coach": ("指导对局与着法解说", "逐步查看提示，将自己的着法与 Shidare 的候选着法对比，在棋盘上查看棋子的控制范围和对方的应手。"),
        "strength-preset": ("段级位（棋力）预设", "无需修改已保存的引擎配置，在对局开始窗口直接为内置 Shidare 或兼容引擎选择棋力（15 级～六段或全力），并会根据胜负推荐合适的棋力。"),
        "shidare": ("将棋引擎 Shidare", "内置于 ShogiBoardQ 的 USI 引擎。无需注册即可用于对局、研究和分析，也用于诘棋练习和诘棋局面生成器的内置搜索。"),
        "csa-game": ("CSA 网络对局", "连接 floodgate 等支持 CSA 协议的服务器，由人或引擎进行网络对局。也支持 TLS 加密连接。"),
        "p2p-game": ("P2P对局", "不经过对局服务器，通过邀请与熟人连接下棋，并保存双方确定的对局记录（Linux、Windows、macOS）。"),
        "nyugyoku": ("入玉宣言", "计算持将棋点数，按 24 点法和 27 点法判定入玉宣言。"),
        "time-control": ("用时与时钟", "持时、读秒和每手加时的设置与时钟看法，支持读秒倒计时语音（内置对局钟提示音与自定义语音文件夹）及时间不足时的警告颜色。"),
        "consideration": ("研究模式", "让引擎思考任意局面的候选着法，通过多条主要变化和箭头进行比较。主要变化可在另一个棋盘上逐手回放。"),
        "kifu-analysis": ("棋谱分析", "用引擎分析整盘棋谱，显示各手的损失与恶手・疑问手・缓手判定、先后手一致率与平均损失，并通过评价值／胜率（%）图表查看形势变化。分析结果可以保存到棋谱。"),
        "mistake-drill": ("实战错手复盘练习", "从棋谱分析结果中提取恶手、疑问手与错失诘棋局面，在棋盘上逐题重新寻找最佳着法，并可逐手回放对手的反击变化。自己的恶手会存入复习本，隔日再次练习。"),
        "joseki": ("定跡", "以列表和棋盘箭头显示 YaneuraOu 格式的定跡（开局定式）着法。可让引擎在对局中使用定跡，也能从棋盘着法、引擎的主要变化和多个棋谱注册定跡。"),
        "joseki-tree": ("定跡树", "把定跡手从起点局面排列成树形，一边查看出现比例、评价值与合流，一边在不移动棋谱的情况下往下查看。"),
        "joseki-study": ("定式学习", "通过讲解与练习模式学习美浓、Elmo、雁木、棒银、四间飞车、取横步等 21 门内置课程（含后手课程），并支持自有定式文件记忆练习、Shidare 简评、战型自动识别与自定义课程包。"),
        "kyokumenshu-viewer": ("SFEN 局面集查看器", "在棋盘上浏览 SFEN 格式的局面集，并将选中的局面导入主窗口。"),
        "kifu-display": ("棋谱显示", "显示着法、用时、书签、注释和变化。棋谱和坐标也可切换为西式记法。"),
        "branch-tree": ("变化树", "一览主线与所有变化，可通过右键菜单设为主线或删除变化，在棋盘上走的着法和引擎的主要变化也能记录为变化。"),
        "kifu-management": ("棋谱管理", "支持读取和保存 KIF、KI2、CSA、JKF、USI、SFEN、USEN，可通过剪贴板复制和粘贴，并可编辑对局信息。"),
        "kifu-library": ("棋谱库与个人战绩", "对局结束后自动登记棋谱，并使用 SQLite 与战型／围玉自动识别对棋谱文件夹进行增量索引，支持当前盘面相同局面检索以及先后手、战型与围玉胜率统计。"),
        "board-edit": ("局面编辑", "使用驹箱自由摆放棋子，并从编辑好的局面开始对局或研究。"),
        "image-export": ("图片导出", "将棋盘和评价值图表保存或复制为图片。"),
        "tsume-play": ("诘棋练习", "在棋盘上解答附带的 3～69 手诘题集（34,000 道）或自制题集，并通过挑战记录和正解手顺复盘。还有每天 5 题的“今日诘棋”。"),
        "tsumi-search": ("将死搜索", "使用 USI 引擎搜索将死，并显示将死手顺。"),
        "tsumeshogi-generator": ("诘棋局面生成器", "在 GUI 或 CLI 中用内置将死搜索或 USI 引擎自动生成诘棋（从短手数随机布子到最多 301 手的逆推/编辑与手顺拼接），检查余诘、余子与多余棋子后保存。"),
        "piece-style": ("棋子样式", "除标准棋子外，还有虎纹、二字棋子、简体字与繁体字棋子、战国汉字、插画棋子、国际象棋风格、字母等，共 123 种。"),
        "custom-pieces": ("原创棋子制作与规范", "在应用内选择字体、单字/二字、木纹与配色制作原创棋子，也支持导入外部绘图工具制作的自定义棋子文件夹。"),
        "board-colors": ("对局外观", "从样本中自由组合棋子、棋盘、背景、驹台和对局者信息。还可以选择整个界面的浅色或深色配色。"),
        "gui-font": ("应用程序字体", "一次性更改菜单、棋谱、日志和各对话框的字体，可先在预览中确认。"),
        "dock": ("停靠面板", "自由排列棋谱、思考、评价值图表等面板，并保存布局。"),
        "menu": ("菜单面板", "通过带图标的菜单面板快速执行各项操作，还可以把常用功能加入收藏。"),
        "piece-sound": ("走子音效", "开启或关闭走子音效，并调整音量、音高和音色。"),
        "byoyomi-sound": ("读秒语音", "剩余时间不多时，用预告、读秒、超时的提示音提醒你。可调整音量和音色，也支持自己准备的语音文件。"),
        "multilanguage": ("多语言", "支持日语、英语、中文（简体／繁体）界面，可在“设置”→“语言”中切换。"),
        "multi-os": ("跨平台", "基于 Qt 6 开发，可在 Linux、macOS 和 Windows 上运行。"),
        "settings-reset": ("恢复默认设置与设置文件", "将所有设置（包括引擎注册）恢复为默认值的方法，以及各操作系统上设置文件 <code>ShogiBoardQ.ini</code> 的保存位置。"),
        "mcp-server": ("AI 客户端集成（MCP）", "可以从 Claude、Cursor、VS Code 等 AI 客户端请求棋谱转换、分析、诘棋生成和应用操作。"),
    },
    "dl_title": "下载",
    "dl_desc": "可从 GitHub 发布页面获取最新版本，免费使用。",
    "dl": {
        "windows": ("Windows", "64 位 Windows（x64）",
                    ["下载 ZIP 并全部解压", "运行 <code>ShogiBoardQ.exe</code>"], "Windows 版（ZIP）"),
        "windows_installer": ("Windows 安装程序", "64 位 Windows（x64）",
                              ["下载并运行安装程序", "如果显示“Windows 已保护你的电脑”，请点击“更多信息”→“仍要运行”", "从开始菜单启动 ShogiBoardQ"],
                              "Windows 版（安装程序）"),
        "macos": ("macOS", "搭载 Apple 芯片的 Mac",
                  ["解压 ZIP 并打开 DMG", "将 <code>ShogiBoardQ.app</code> 拖到“应用程序”文件夹", "首次启动被阻止时，请在“系统设置”→“隐私与安全性”中允许"],
                  "macOS 版（ZIP）"),
        "linux": ("Linux", "x86_64（AppImage）",
                  ["解压 ZIP", "为 <code>ShogiBoardQ-linux-x86_64.AppImage</code> 添加执行权限后运行"], "Linux 版（ZIP）"),
        "arch": ("Arch Linux", "x86_64（pacman）",
                 ["解压 ZIP", "运行 <code>sudo pacman -Syu</code> 更新系统", "在解压后的文件夹中运行 <code>sudo pacman -U ./shogiboardq-*.pkg.tar.zst</code>"],
                 "Arch Linux 版（ZIP）"),
        "ubuntu": ("Ubuntu", "Ubuntu Desktop 26.04.1 LTS / 26.10（x86_64）",
                   ["解压 ZIP", "运行 <code>sudo apt update</code> 更新软件包列表", "在解压后的文件夹中运行 <code>sudo apt install ./shogiboardq_*.deb</code>"],
                   "Ubuntu 版（ZIP）"),
        "fedora": ("Fedora", "Fedora 44 / 45（x86_64）",
                   ["解压 ZIP", "运行 <code>sudo dnf upgrade <span class=\"nowrap\">--refresh</span></code> 更新系统", "在解压后的文件夹中运行 <code>sudo dnf install ./shogiboardq-*.x86_64.rpm</code>"],
                   "Fedora 版（ZIP）"),
        "rhel10": ("RHEL 10", "RHEL、AlmaLinux、Rocky Linux 10.3 或更高版本（x86_64）",
                   ["解压 ZIP，按照其中 <code>INSTALL.md</code>（日文）的步骤启用 EPEL", "运行 <code>sudo dnf upgrade <span class=\"nowrap\">--refresh</span></code> 更新系统", "在解压后的文件夹中运行 <code>sudo dnf install ./shogiboardq-*.x86_64.rpm</code>"],
                   "RHEL 10 版（ZIP）"),
    },
    "dl_note": "各安装包<wbr>均附带<wbr>诘棋题集（3～69 手诘，34,000 道）<wbr>和<wbr>将棋引擎 Shidare（含定跡文件）。系统要求<wbr>和<wbr>更新内容<wbr>请参阅<wbr><a href=\"{rel}\">发布说明</a>（日文）。",
    "build_title": "从源代码构建",
    "build_desc": "获取包含子模块的仓库后，即可使用 Qt 6 和 CMake 构建（构建P2P对局还需要 Rust 和 libsodium）。各操作系统的步骤请参阅构建指南。",
    "build_links": ["Linux 构建指南", "Windows 构建指南", "macOS 构建指南"],
    "repo": "GitHub 仓库",
    "license_title": "许可证",
    "license": [
        "ShogiBoardQ 是依据 <a href=\"https://www.gnu.org/licenses/gpl-3.0.html\"><strong>GNU 通用公共许可证第 3 版（GPL-3.0）</strong></a>发布的自由软件。",
        ["可以自由使用、修改和再分发本软件。使用或修改时无需联系作者。",
         "修改后再分发时，必须以相同的 GPL-3.0 许可证公开源代码。",
         "本软件<strong>不提供任何担保</strong>。在任何情况下，作者均不对因使用本软件而产生的任何损害承担责任。"],
        "许可证全文请参阅 <a href=\"{license}\">LICENSE</a> 文件。",
    ],
    "foot_tag": "将棋对局、研究、棋谱分析与诘棋软件",
    "foot_site": "网站", "foot_links": "链接", "foot_releases": "发布页面",
    "foot_discussions": "提问与建议（Discussions）", "foot_issues": "问题反馈",
}

T["zh-tw"] = {
    "title": "ShogiBoardQ - 將棋對局、分析與詰棋軟體",
    "desc": "ShogiBoardQ 是一款免費的將棋（日本象棋）軟體，支援與 USI 引擎對局、局面研究與棋譜分析，提供 34,000 道詰棋題目（3～69 手詰），並提供 123 種棋子與可自由搭配的棋盤外觀。可在 Windows、macOS 與 Linux 上執行。",
    "tw_desc": "與 USI 引擎對局、分析棋譜、挑戰 34,000 道詰棋（3～69 手詰）。適用於 Windows、macOS、Linux 的免費將棋軟體。",
    "nav": ["特色", "功能", "下載", "使用指南"],
    "share": "分享", "menu": "選單", "language": "語言", "icon_alt": "ShogiBoardQ 圖示",
    "eyebrow": "免費開源的將棋軟體",
    "lead": "從對局、研究、棋譜分析到詰棋，<br>研究將棋所需的功能都整合在同一個視窗中。",
    "cta": ["下載", "使用指南"],
    "platforms": "Windows / macOS / Linux",
    "window": "ShogiBoardQ",
    "main_alt": "ShogiBoardQ 主視窗的研究模式。引擎提出的 3 個候選著法以附編號的箭頭顯示在棋盤上，下方「研究」分頁列出各自的主要變化。",
    "main_cap": "研究模式：透過棋盤上的箭頭與主要變化比較引擎的候選著法（於 Linux 以繁體中文介面擷取）",
    "stats": [("123", "種棋子樣式"), ("34,000", "道公開詰棋（3～69 手詰）"), ("7", "種可讀取的棋譜格式"), ("4", "種介面語言")],
    "hl_title": "主要特色",
    "hl_desc": "從研究、外觀與詰棋三個情境，介紹 ShogiBoardQ 的使用體驗。",
    "hl": [
        {
            "kicker": "研究與分析",
            "h3": "候選著法化為箭頭，<br>形勢變化一目了然",
            "p": "使用內建的將棋引擎 Shidare 或已註冊的 USI 引擎，即可在研究模式中分析任意局面，或一次分析整盤棋譜。透過評價值圖表與分析結果列表，能迅速找出形勢轉變的那一手。",
            "items": [
                "候選著法以附編號的箭頭顯示，打入的著法從駒台延伸而出",
                "棋譜分析依走子一方的損失判定惡手、疑問手、緩手，並彙總先後手的一致率與平均損失，圖表可切換評價值與勝率（%）",
                "對局中也能以箭頭查看引擎的最佳著法；引擎對引擎時可同時顯示雙方的思考",
                "定跡著法以綠色箭頭顯示在棋盤上；可從棋盤著法、引擎的主要變化與多個棋譜註冊定跡，並讓引擎在對局中使用",
                "透過變化樹、書籤與註解整理研究內容",
            ],
            "links": [("consideration", "研究模式"), ("kifu-analysis", "棋譜分析"), ("mistake-drill", "實戰錯手練習"), ("kifu-library", "棋譜庫與個人戰績"), ("joseki", "定跡")],
            "alt": "棋譜分析結果。評價值圖表顯示自第 45 手起形勢倒向後手，旁邊是各手的判定、損失與形勢列表，以及先後手的一致率與平均損失。",
            "cap": "棋譜分析：評價值圖表與分析結果並排顯示",
        },
        {
            "kicker": "外觀",
            "h3": "123 種棋子，<br>自由搭配棋盤外觀",
            "p": "透過「檢視」→「對局外觀…」，可從樣本中分別選擇棋子、棋盤、背景、駒台與對局者資訊，並在預覽中確認整體效果。",
            "items": [
                "棋子共 123 種：標準、虎紋、木紋、淺色、深色、二字棋子、簡體字、繁體字、戰國漢字、插畫棋子、西洋棋風格與字母",
                "棋盤、駒台各 28 種，背景 27 種，對局者資訊 22 種，另有 26 種推薦組合",
                "所選外觀也會套用到變化棋盤、詰棋與匯出的圖片",
            ],
            "links": [("piece-style", "棋子樣式"), ("custom-pieces", "自訂棋子"), ("board-colors", "對局外觀")],
            "alt": "對局外觀視窗。在棋子樣本中選擇烏木，並與月白棋盤組合進行預覽。",
            "cap": "對局外觀：「烏木／月白」組合",
            "pieces_label": "棋子樣式範例",
        },
        {
            "kicker": "詰棋",
            "h3": "在棋盤上挑戰<br>34,000 道詰棋",
            "p": "公開 3～69 手詰各 1,000 道、共 34,000 道（全部隨發行套件附帶）。從題目列表選題，與電腦防守方對弈，在棋盤上將死對方的玉。",
            "items": [
                "以棋盤卡片瀏覽題目，並依挑戰進度篩選",
                "在剩餘手數內將死即為正解，成立的其他解法同樣判為正確",
                "透過挑戰紀錄與正解手順重播進行復盤",
                "也能以將死搜尋與詰棋局面生成器（隨機布子與面向長手數的逆推／編輯、手順拼接，無需外部引擎的內建將死搜尋，支援 GUI、CLI 與中斷點續傳）自行出題",
            ],
            "links": [("tsume-play", "詰棋練習"), ("tsumeshogi-generator", "詰棋局面生成器"), ("tsumi-search", "將死搜尋")],
            "alt": "詰棋題集列表，以棋盤卡片顯示 5 手詰題目",
            "alt2": "詰棋練習視窗，由你擔任攻方將死電腦防守的玉",
            "cap": "題目列表（後）與詰棋練習視窗（前）",
        },
    ],
    "pieces": ["標準棋子", "淺虎紋", "胡桃木", "淡櫻", "烏木", "鐵藍", "戰國漢字", "Facet（木色）", "Atelier（白色）",
               "Ribbon（墨色）", "端正（木色）", "凜（墨色）"],
    "more": "了解更多",
    "columns": {
        "title": "專欄",
        "desc": "彙整與 ShogiBoardQ 相關的解說文章，包含詰棋解析以及中文棋子文字的選擇方式。",
        "articles": [
            ("piece", "tsume-61ply-q135-83narikyo", "61 手詰 第 135 題「▲８三成香」的作用解說",
             "以局面圖與手順播放影片詳細解說「此棋子的作用」中為何會出現看似無關的第 32 手 △１二玉・△１三玉，以及 ▲８三成香 為何不可或缺。",
             "以局面圖、手順播放影片與判定邏輯解說「此棋子的作用」中為何會列出看似無關的第 32 手 △１二玉・△１三玉，以及 ▲８三成香 為何不可或缺。"),
            ("language", "chinese-piece-characters", "中文棋子文字：簡體字・繁體字棋子，以及と金仍寫作「と」的理由",
             "以棋子圖片和字形對照，解說簡體字・繁體字棋子換了日文棋子的哪些字、と金為什麼仍寫作「と」，以及為什麼以中文字型繪製。",
             "以棋子圖片和字形對照，解說簡體字・繁體字棋子換了日文棋子的哪些字、と金為什麼仍寫作「と」，以及為什麼以中文字型繪製。"),
        ],
    },
    "ft_title": "功能一覽",
    "ft_desc": "使用指南依用途介紹所有功能的用法。",
    "engine_note": "對局、研究與分析可以直接使用內建的將棋引擎 Shidare，無需註冊。也可以<a href=\"{engine}\">註冊</a>其他支援 USI 協定的將棋引擎來使用。在此向各位將棋引擎開發者，以及我們參考過的將棋對局軟體的開發者致上謝意。",
    "groups": {"play": "對局", "analysis": "研究與分析", "records": "棋譜與局面", "tsume": "詰棋",
               "setup": "介面與設定", "ai": "AI 整合"},
    "cards": {
        "game-play": ("對局", "支援人對引擎、引擎對引擎、人對人對局，可設定讓子、用時與引擎使用的定跡，還能連續對局或繼續中斷的對局。"),
        "coach": ("指導對局與著法解說", "逐步查看提示，將自己的著法與 Shidare 的候選著法比較，在棋盤上查看棋子的控制範圍和對方的應手。"),
        "strength-preset": ("段級位（棋力）預設", "無須修改已儲存的引擎設定，在對局開始視窗直接為內建 Shidare 或相容引擎選擇棋力（15 級～六段或全力），並會根據勝負推薦合適的棋力。"),
        "shidare": ("將棋引擎 Shidare", "內建於 ShogiBoardQ 的 USI 引擎。無需註冊即可用於對局、研究與分析，也用於詰棋練習與詰棋局面生成器的內建搜尋。"),
        "csa-game": ("CSA 網路對局", "連線至 floodgate 等支援 CSA 協定的伺服器，由人或引擎進行網路對局。也支援 TLS 加密連線。"),
        "p2p-game": ("P2P對局", "不經過對局伺服器，透過邀請與熟人連線下棋，並保存雙方確定的對局記錄（Linux、Windows、macOS）。"),
        "nyugyoku": ("入玉宣言", "計算持將棋點數，依 24 點法與 27 點法判定入玉宣言。"),
        "time-control": ("用時與時鐘", "持時、讀秒與每手加時的設定與時鐘看法，支援讀秒倒數語音（內建對局鐘提示音與自訂語音資料夾）及時間不足時的警告顏色。"),
        "consideration": ("研究模式", "讓引擎思考任意局面的候選著法，透過多條主要變化與箭頭進行比較。主要變化可在另一個棋盤上逐手重播。"),
        "kifu-analysis": ("棋譜分析", "以引擎分析整盤棋譜，顯示各手的損失與惡手・疑問手・緩手判定、先後手一致率與平均損失，並透過評價值／勝率（%）圖表查看形勢變化。分析結果可以儲存到棋譜。"),
        "mistake-drill": ("實戰錯手復盤練習", "從棋譜分析結果中擷取惡手、疑問手與錯失詰棋局面，在棋盤上逐題重新尋找最佳著法，並可逐手重播對手的反擊變化。自己的惡手會存入複習本，隔日再次練習。"),
        "joseki": ("定跡", "以列表與棋盤箭頭顯示 YaneuraOu 格式的定跡（開局定式）著法。可讓引擎在對局中使用定跡，也能從棋盤著法、引擎的主要變化與多個棋譜註冊定跡。"),
        "joseki-tree": ("定跡樹", "把定跡手從起點局面排列成樹狀，一邊查看出現比例、評價值與合流，一邊在不移動棋譜的情況下往下查看。"),
        "joseki-study": ("定式學習", "透過解說與練習模式學習美濃、Elmo、雁木、棒銀、四間飛車、取橫步等 21 門內建課程（含後手課程），並支援自有定式檔記憶練習、Shidare 簡評、戰型自動辨識與自訂課程包。"),
        "kyokumenshu-viewer": ("SFEN 局面集檢視器", "在棋盤上瀏覽 SFEN 格式的局面集，並將選取的局面匯入主視窗。"),
        "kifu-display": ("棋譜顯示", "顯示著法、用時、書籤、註解與變化。棋譜與座標也可切換為西式記法。"),
        "branch-tree": ("變化樹", "一覽主線與所有變化，可透過右鍵選單設為主線或刪除變化，在棋盤上走的著法和引擎的主要變化也能記錄為變化。"),
        "kifu-management": ("棋譜管理", "支援讀取與儲存 KIF、KI2、CSA、JKF、USI、SFEN、USEN，可透過剪貼簿複製與貼上，並可編輯對局資訊。"),
        "kifu-library": ("棋譜庫與個人戰績", "對局結束後自動登記棋譜，並使用 SQLite 與戰型／圍玉自動辨識對棋譜資料夾進行增量索引，支援目前盤面相同局面檢索以及先後手、戰型與圍玉勝率統計。"),
        "board-edit": ("局面編輯", "使用駒箱自由擺放棋子，並從編輯好的局面開始對局或研究。"),
        "image-export": ("圖片匯出", "將棋盤與評價值圖表儲存或複製為圖片。"),
        "tsume-play": ("詰棋練習", "在棋盤上解答附帶的 3～69 手詰題集（34,000 道）或自製題集，並透過挑戰紀錄與正解手順復盤。還有每天 5 題的「今日詰棋」。"),
        "tsumi-search": ("將死搜尋", "使用 USI 引擎搜尋將死，並顯示將死手順。"),
        "tsumeshogi-generator": ("詰棋局面生成器", "在 GUI 或 CLI 中以內建將死搜尋或 USI 引擎自動產生詰棋（從短手數隨機布子到最多 301 手的逆推／編輯與手順拼接），檢查餘詰、餘子與多餘棋子後儲存。"),
        "piece-style": ("棋子樣式", "除標準棋子外，還有虎紋、二字棋子、簡體字與繁體字棋子、戰國漢字、插畫棋子、西洋棋風格、字母等，共 123 種。"),
        "custom-pieces": ("原創棋子製作與規範", "在應用程式內選擇字型、單字/二字、木紋與配色製作原創棋子，也支援匯入外部繪圖工具製作的自訂棋子資料夾。"),
        "board-colors": ("對局外觀", "從樣本中自由組合棋子、棋盤、背景、駒台與對局者資訊。還可以選擇整個介面的淺色或深色配色。"),
        "gui-font": ("應用程式字型", "一次變更選單、棋譜、記錄和各對話方塊的字型，可先在預覽中確認。"),
        "dock": ("停駐面板", "自由排列棋譜、思考、評價值圖表等面板，並儲存版面設定。"),
        "menu": ("選單面板", "透過附圖示的選單面板快速執行各項操作，也能把常用功能加入收藏。"),
        "piece-sound": ("走子音效", "開啟或關閉走子音效，並調整音量、音高與音色。"),
        "byoyomi-sound": ("讀秒語音", "剩餘時間不多時，以預告、讀秒、超時的提示音提醒你。可調整音量與音色，也支援自己準備的語音檔案。"),
        "multilanguage": ("多語言", "支援日文、英文、中文（簡體／繁體）介面，可在「設定」→「語言」中切換。"),
        "multi-os": ("跨平台", "以 Qt 6 開發，可在 Linux、macOS 與 Windows 上執行。"),
        "settings-reset": ("恢復預設設定與設定檔案", "將所有設定（包括引擎註冊）恢復為預設值的方法，以及各作業系統上設定檔案 <code>ShogiBoardQ.ini</code> 的儲存位置。"),
        "mcp-server": ("AI 用戶端整合（MCP）", "可從 Claude、Cursor、VS Code 等 AI 用戶端要求棋譜轉換、分析、詰棋產生與應用程式操作。"),
    },
    "dl_title": "下載",
    "dl_desc": "可從 GitHub 發行頁面取得最新版本，免費使用。",
    "dl": {
        "windows": ("Windows", "64 位元 Windows（x64）",
                    ["下載 ZIP 並全部解壓縮", "執行 <code>ShogiBoardQ.exe</code>"], "Windows 版（ZIP）"),
        "windows_installer": ("Windows 安裝程式", "64 位元 Windows（x64）",
                              ["下載並執行安裝程式", "若顯示「Windows 已保護您的電腦」，請按「其他資訊」→「仍要執行」", "從開始功能表啟動 ShogiBoardQ"],
                              "Windows 版（安裝程式）"),
        "macos": ("macOS", "搭載 Apple 晶片的 Mac",
                  ["解壓縮 ZIP 並開啟 DMG", "將 <code>ShogiBoardQ.app</code> 拖曳到「應用程式」資料夾", "首次啟動遭到阻擋時，請在「系統設定」→「隱私權與安全性」中允許"],
                  "macOS 版（ZIP）"),
        "linux": ("Linux", "x86_64（AppImage）",
                  ["解壓縮 ZIP", "為 <code>ShogiBoardQ-linux-x86_64.AppImage</code> 加上執行權限後執行"], "Linux 版（ZIP）"),
        "arch": ("Arch Linux", "x86_64（pacman）",
                 ["解壓縮 ZIP", "執行 <code>sudo pacman -Syu</code> 更新系統", "在解壓縮後的資料夾中執行 <code>sudo pacman -U ./shogiboardq-*.pkg.tar.zst</code>"],
                 "Arch Linux 版（ZIP）"),
        "ubuntu": ("Ubuntu", "Ubuntu Desktop 26.04.1 LTS / 26.10（x86_64）",
                   ["解壓縮 ZIP", "執行 <code>sudo apt update</code> 更新套件清單", "在解壓縮後的資料夾中執行 <code>sudo apt install ./shogiboardq_*.deb</code>"],
                   "Ubuntu 版（ZIP）"),
        "fedora": ("Fedora", "Fedora 44 / 45（x86_64）",
                   ["解壓縮 ZIP", "執行 <code>sudo dnf upgrade <span class=\"nowrap\">--refresh</span></code> 更新系統", "在解壓縮後的資料夾中執行 <code>sudo dnf install ./shogiboardq-*.x86_64.rpm</code>"],
                   "Fedora 版（ZIP）"),
        "rhel10": ("RHEL 10", "RHEL、AlmaLinux、Rocky Linux 10.3 或更新版本（x86_64）",
                   ["解壓縮 ZIP，依其中 <code>INSTALL.md</code>（日文）的步驟啟用 EPEL", "執行 <code>sudo dnf upgrade <span class=\"nowrap\">--refresh</span></code> 更新系統", "在解壓縮後的資料夾中執行 <code>sudo dnf install ./shogiboardq-*.x86_64.rpm</code>"],
                   "RHEL 10 版（ZIP）"),
    },
    "dl_note": "各套件<wbr>皆附有<wbr>詰棋題集（3～69 手詰，34,000 道）<wbr>與<wbr>將棋引擎 Shidare（含定跡檔案）。系統需求<wbr>與<wbr>更新內容<wbr>請參閱<wbr><a href=\"{rel}\">發行說明</a>（日文）。",
    "build_title": "從原始碼建置",
    "build_desc": "取得含子模組的儲存庫後，即可使用 Qt 6 與 CMake 建置（建置P2P對局還需要 Rust 和 libsodium）。各作業系統的步驟請參閱建置指南。",
    "build_links": ["Linux 建置指南", "Windows 建置指南", "macOS 建置指南"],
    "repo": "GitHub 儲存庫",
    "license_title": "授權",
    "license": [
        "ShogiBoardQ 是依據 <a href=\"https://www.gnu.org/licenses/gpl-3.0.html\"><strong>GNU 通用公眾授權條款第 3 版（GPL-3.0）</strong></a>發布的自由軟體。",
        ["可自由使用、修改與再散布本軟體。使用或修改時無須聯絡作者。",
         "修改後再散布時，必須以相同的 GPL-3.0 授權公開原始碼。",
         "本軟體<strong>不提供任何擔保</strong>。在任何情況下，作者均不對因使用本軟體所產生的任何損害負責。"],
        "授權條款全文請參閱 <a href=\"{license}\">LICENSE</a> 檔案。",
    ],
    "foot_tag": "將棋對局、研究、棋譜分析與詰棋軟體",
    "foot_site": "網站", "foot_links": "連結", "foot_releases": "發行頁面",
    "foot_discussions": "提問與建議（Discussions）", "foot_issues": "問題回報",
}

DL_FILES = {
    "windows": "ShogiBoardQ-windows.zip",
    "windows_installer": "ShogiBoardQ-windows-setup.exe",
    "macos": "ShogiBoardQ-macos.zip",
    "linux": "ShogiBoardQ-linux.zip",
    "arch": "ShogiBoardQ-arch-linux.zip",
    "ubuntu": "ShogiBoardQ-ubuntu.zip",
    "fedora": "ShogiBoardQ-fedora.zip",
    "rhel10": "ShogiBoardQ-rhel10.zip",
}
BUILD_PAGES = ["linux-build-and-release", "windows-build-and-release", "macos-build-and-release"]

GITHUB_SVG = ('<svg viewBox="0 0 16 16" fill="currentColor" aria-hidden="true"><path d="M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82.64-.18 1.32-.27 2-.27.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38A8.013 8.013 0 0016 8c0-4.42-3.58-8-8-8z"/></svg>')
X_SVG = ('<svg width="14" height="14" viewBox="0 0 24 24" fill="currentColor" aria-hidden="true"><path d="M18.244 2.25h3.308l-7.227 8.26 8.502 11.24H16.17l-5.214-6.817L4.99 21.75H1.68l7.73-8.835L1.254 2.25H8.08l4.713 6.231zm-1.161 17.52h1.833L7.084 4.126H5.117z"/></svg>')
GLOBE_SVG = ('<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" aria-hidden="true"><circle cx="12" cy="12" r="9"/><path d="M3 12h18M12 3c2.5 2.7 3.8 5.7 3.8 9s-1.3 6.3-3.8 9c-2.5-2.7-3.8-5.7-3.8-9S9.5 5.7 12 3Z"/></svg>')

MENU_SCRIPT = """<script>
document.addEventListener('click', function (event) {
    document.querySelectorAll('.lang-menu[open]').forEach(function (menu) {
        if (!menu.contains(event.target)) menu.removeAttribute('open');
    });
});
document.addEventListener('keydown', function (event) {
    if (event.key !== 'Escape') return;
    document.querySelectorAll('.lang-menu[open]').forEach(function (menu) {
        menu.removeAttribute('open');
        menu.querySelector('summary').focus();
    });
});
</script>"""


def page(code):
    t = T[code]
    m = META[code]
    up = "../" if m["dir"] else ""
    img = up + "images/"
    shots = up + m["shots"]
    main_w, main_h = png_size(m["shots"] + "screenshot-main.png")
    # その言語の利用ガイドの目次があればそこへ、なければ英語版へ
    guide = "guide/" if os.path.exists(os.path.join(DOCS, m["dir"], "guide", "index.html")) else "../en/guide/"
    url = SITE + m["dir"]
    css_v = "20261024"
    columns = t.get("columns")
    columns_nav = f'            <li><a href="#columns">{columns["title"]}</a></li>\n' if columns else ""
    columns_foot = f'                <li><a href="#columns">{columns["title"]}</a></li>\n' if columns else ""
    # 「機能」（地の色あり）の後は、コラム → ダウンロード → ライセンスで地の色を交互にする
    download_cls, license_cls = ("section section--alt", "section") if columns else ("section", "section section--alt")

    def gl(slug):
        # 翻訳済みのガイドがあればその言語のページへ、なければ英語版へ（# 以降はページ内の節）
        page, sep, frag = slug.partition("#")
        if os.path.exists(os.path.join(DOCS, m["dir"], "guide", page + ".html")):
            return "guide/" + page + ".html" + sep + frag
        return up + "en/guide/" + page + ".html" + sep + frag

    def lang_href(target):
        if target == code:
            return "index.html"
        return up + META[target]["dir"] + "index.html"

    e = html.escape
    out = []
    w = out.append

    alternates = "\n".join(
        f'    <link rel="alternate" hreflang="{META[c]["hreflang"]}" href="{SITE + META[c]["dir"]}">' for c in ORDER)
    share = ("https://x.com/intent/post?url=" + quote(url, safe="") + "&amp;text=" + quote(t["title"], safe=""))
    ld = {
        "@context": "https://schema.org",
        "@type": "SoftwareApplication",
        "name": "ShogiBoardQ",
        "url": url,
        "description": t["desc"],
        "applicationCategory": "GameApplication",
        "operatingSystem": "Windows, macOS, Linux",
        "inLanguage": m["hreflang"],
        "image": SITE + m["shots"] + "screenshot-main.png",
        "license": "https://www.gnu.org/licenses/gpl-3.0.html",
        "downloadUrl": RELEASES + "/latest",
        "offers": {"@type": "Offer", "price": "0", "priceCurrency": "JPY"},
    }
    # 画像を差し替えたら版を上げる（X などが古い取得結果を使い続けないよう URL を変える）
    og_image = SITE + ("images/" if code == "ja" else m["shots"]) + "og-image.png?v=20261214"

    w(f"""<!DOCTYPE html>
<html lang="{m['lang']}">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>{e(t['title'])}</title>
    <meta name="description" content="{e(t['desc'])}">
    <meta name="google-site-verification" content="6uVKShyfeRaK8nx6ROgoIuBXb2qdMtwgX8NJfiBrwVM" />
{alternates}
    <link rel="alternate" hreflang="x-default" href="{SITE}">
    <link rel="canonical" href="{url}">
    <!-- Open Graph -->
    <meta property="og:type" content="website">
    <meta property="og:url" content="{url}">
    <meta property="og:title" content="{e(t['title'])}">
    <meta property="og:description" content="{e(t['desc'])}">
    <meta property="og:image" content="{og_image}">
    <meta property="og:image:width" content="1200">
    <meta property="og:image:height" content="630">
    <meta property="og:locale" content="{m['locale']}">
""")
    for c in ORDER:
        if c != code:
            w(f'    <meta property="og:locale:alternate" content="{META[c]["locale"]}">\n')
    w(f"""    <meta property="og:site_name" content="ShogiBoardQ">
    <!-- Twitter Card -->
    <meta name="twitter:card" content="summary_large_image">
    <meta name="twitter:title" content="{e(t['title'])}">
    <meta name="twitter:description" content="{e(t['tw_desc'])}">
    <meta name="twitter:image" content="{og_image}">
    <link rel="icon" type="image/png" href="{img}shogiboardq-icon.png">
    <link rel="stylesheet" href="{up}css/style.css?v={css_v}">
    <link rel="stylesheet" href="{up}css/home.css?v={css_v}">
    <script type="application/ld+json">
{json.dumps(ld, ensure_ascii=False, indent=4)}
    </script>
</head>
<body class="home">

<!-- Navigation -->
<nav class="site-nav">
    <div class="nav-inner">
        <a href="#top" class="nav-logo"><img src="{img}shogiboardq-icon.png" alt="" width="28" height="28"><span>ShogiBoardQ</span></a>
        <ul class="nav-links" id="guide-nav" onclick="if (event.target.closest('a')) {{ this.classList.remove('open'); document.querySelector('.nav-toggle').setAttribute('aria-expanded', 'false'); }}">
            <li><a href="#highlights">{t['nav'][0]}</a></li>
            <li><a href="#features">{t['nav'][1]}</a></li>
{columns_nav}            <li><a href="#download">{t['nav'][2]}</a></li>
            <li><a href="{guide}index.html">{t['nav'][3]}</a></li>
            <li><a href="{REPO}">GitHub</a></li>
            <li>
                <a href="{share}" target="_blank" rel="noopener noreferrer" class="share-btn-x">
                    {X_SVG}
                    {t['share']}
                </a>
            </li>
        </ul>
        <details class="lang-menu">
            <summary aria-label="{t['language']}">{GLOBE_SVG}<span>{m['name']}</span></summary>
            <ul>
""")
    for c in ORDER:
        cur = ' aria-current="page"' if c == code else ""
        w(f'                <li><a href="{lang_href(c)}" lang="{META[c]["lang"]}" hreflang="{META[c]["hreflang"]}"{cur}>{META[c]["name"]}</a></li>\n')
    w(f"""            </ul>
        </details>
        <button class="nav-toggle" aria-label="{t['menu']}" aria-controls="guide-nav" aria-expanded="false" onclick="const menu = document.getElementById('guide-nav'); this.setAttribute('aria-expanded', menu.classList.toggle('open'));">
            <span></span><span></span><span></span>
        </button>
    </div>
</nav>

<main id="top">

<!-- Hero -->
<header class="home-hero">
    <div class="home-hero__inner">
        <img src="{img}shogiboardq-icon.png" alt="{t['icon_alt']}" class="home-hero__icon" width="96" height="96">
        <p class="home-hero__eyebrow">{t['eyebrow']}</p>
        <h1>ShogiBoardQ</h1>
        <p class="home-hero__lead">{t['lead']}</p>
        <div class="home-hero__actions">
            <a href="#download" class="btn btn--wood"><img src="{img}icons/download.svg" alt="">{t['cta'][0]}</a>
            <a href="{guide}index.html" class="btn btn--ghost">{t['cta'][1]}</a>
        </div>
        <p class="home-hero__meta"><span>{t['platforms']}</span><span><span lang="ja">日本語</span> / <span lang="en">English</span> / <span lang="zh-Hans">简体中文</span> / <span lang="zh-Hant">繁體中文</span></span></p>
    </div>
    <figure class="home-hero__shot">
        <div class="window-frame">
            <div class="window-frame__bar" aria-hidden="true">{t['window']}</div>
            <a href="{shots}screenshot-main.png"><img src="{shots}screenshot-main.png" alt="{e(t['main_alt'])}" width="{main_w}" height="{main_h}"></a>
        </div>
        <figcaption>{t['main_cap']}</figcaption>
    </figure>
</header>

<!-- Stats -->
<div class="stats">
    <ul class="stats__grid">
""")
    for value, label in t["stats"]:
        w(f'        <li class="stats__item"><span class="stats__value">{value}</span><span class="stats__label">{label}</span></li>\n')
    w(f"""    </ul>
</div>

<!-- Highlights -->
<section id="highlights" class="section">
    <div class="section-inner">
        <h2 class="section-title">{t['hl_title']}</h2>
        <p class="section-desc">{t['hl_desc']}</p>
""")
    kicker_icons = ["eval-graph", "appearance", "tsume-play"]
    for i, h in enumerate(t["hl"]):
        rev = " highlight--reverse" if i % 2 == 1 else ""
        w(f"""
        <article class="highlight{rev}">
            <div class="highlight__text">
                <p class="highlight__kicker"><img src="{img}icons/{kicker_icons[i]}.svg" alt="">{h['kicker']}</p>
                <h3>{h['h3']}</h3>
                <p>{h['p']}</p>
""")
        if i == 1:
            w(f'                <ul class="piece-row" aria-label="{h["pieces_label"]}">\n')
            for f, name in zip(PIECES, t["pieces"]):
                w(f'                    <li><img src="{img}pieces/showcase/{f}.png" alt="{e(name)}" title="{e(name)}" width="40" height="40" loading="lazy"></li>\n')
            w('                </ul>\n')
        w('                <ul class="check-list">\n')
        for item in h["items"]:
            w(f"                    <li>{item}</li>\n")
        w('                </ul>\n                <p class="link-row">\n')
        for slug, label in h["links"]:
            w(f'                    <a href="{gl(slug)}">{label} &rarr;</a>\n')
        w('                </p>\n            </div>\n')
        if i == 0:
            # 主画面の横幅は中身に合わせて決まるので、大きさは画像から読む
            analysis_w, analysis_h = png_size(m["shots"] + "home/analysis.png")
            w(f"""            <figure class="shot">
                <a href="{shots}home/analysis.png"><img src="{shots}home/analysis.png" alt="{e(h['alt'])}" width="{analysis_w}" height="{analysis_h}" loading="lazy"></a>
                <figcaption>{h['cap']}</figcaption>
            </figure>
""")
        elif i == 1:
            w(f"""            <figure class="shot">
                <a href="{shots}home/appearance.png"><img src="{shots}home/appearance.png" alt="{e(h['alt'])}" width="1180" height="800" loading="lazy"></a>
                <figcaption>{h['cap']}</figcaption>
            </figure>
""")
        else:
            # 詰将棋を解く画面の大きさは言語と撮った版で変わるので、PNG から読む
            play_w, play_h = png_size(m["shots"] + "home/tsume-play.png")
            w(f"""            <figure class="shot">
                <div class="shot-stack">
                    <a href="{shots}home/tsume-list.png" class="shot-stack__back"><img src="{shots}home/tsume-list.png" alt="{e(h['alt'])}" width="1100" height="800" loading="lazy"></a>
                    <a href="{shots}home/tsume-play.png" class="shot-stack__front"><img src="{shots}home/tsume-play.png" alt="{e(h['alt2'])}" width="{play_w}" height="{play_h}" loading="lazy"></a>
                </div>
                <figcaption>{h['cap']}</figcaption>
            </figure>
""")
        w("        </article>\n")
    w(f"""    </div>
</section>

<!-- Features -->
<section id="features" class="section section--alt">
    <div class="section-inner">
        <h2 class="section-title">{t['ft_title']}</h2>
        <p class="section-desc">{t['ft_desc']}</p>
        <p class="feature-intro"><img src="{img}icons/engine.svg" alt=""><span>{t['engine_note'].format(engine=gl('game-play#engine-registration'))}</span></p>
""")
    for gkey, items in FEATURE_GROUPS:
        w(f"""
        <div class="feature-group">
            <h3 class="feature-group__title">{t['groups'][gkey]}</h3>
            <ul class="mini-grid">
""")
        for icon, slug in items:
            title, desc = t["cards"][slug]
            w(f"""                <li><a href="{gl(slug)}" class="mini-card">
                    <span class="mini-card__icon"><img src="{img}icons/{icon}.svg" alt=""></span>
                    <div class="mini-card__text"><h4>{title}</h4><p>{desc}</p></div>
                </a></li>
""")
        w("            </ul>\n        </div>\n")
    w("""    </div>
</section>
""")
    if columns:
        w(f"""
<!-- Columns -->
<section id="columns" class="section">
    <div class="section-inner">
        <h2 class="section-title">{columns['title']}</h2>
        <p class="section-desc">{columns['desc']}</p>
        <ul class="mini-grid">
""")
        for icon, slug, title, desc, _ in columns["articles"]:
            w(f"""            <li><a href="{gl(slug)}" class="mini-card">
                <span class="mini-card__icon"><img src="{img}icons/{icon}.svg" alt=""></span>
                <div class="mini-card__text"><h4>{title}</h4><p>{desc}</p></div>
            </a></li>
""")
        w("""        </ul>
    </div>
</section>
""")
    w(f"""
<!-- Download -->
<section id="download" class="{download_cls}">
    <div class="section-inner">
        <h2 class="section-title">{t['dl_title']}</h2>
        <p class="section-desc">{t['dl_desc']}</p>
        <ul class="download-grid">
""")
    for os_key in DL_FILES:
        name, arch, steps, button = t["dl"][os_key]
        w(f"""            <li class="dl-card">
                <h3>{name}</h3>
                <p class="dl-card__arch">{arch}</p>
                <ol>
""")
        for s in steps:
            w(f"                    <li>{s}</li>\n")
        w(f"""                </ol>
                <a href="{LATEST}{DL_FILES[os_key]}" class="btn btn--accent"><img src="{img}icons/download.svg" alt="">{button}</a>
            </li>
""")
    w(f"""        </ul>
        <p class="dl-note">{t['dl_note'].format(rel=RELEASES + '/latest')}</p>

        <div class="build-box" id="build">
            <h3><img src="{img}icons/code.svg" alt="">{t['build_title']}</h3>
            <p>{t['build_desc']}</p>
            <div class="build-box__links">
""")
    for label, slug in zip(t["build_links"], BUILD_PAGES):
        w(f'                <a href="{gl(slug)}" class="btn btn--outline">{label}</a>\n')
    w(f"""                <a href="{REPO}" class="btn btn--outline">{GITHUB_SVG}{t['repo']}</a>
            </div>
        </div>
    </div>
</section>

<!-- License -->
<section id="license" class="{license_cls}">
    <div class="section-inner">
        <h2 class="section-title">{t['license_title']}</h2>
        <div class="license-content">
            <p>{t['license'][0]}</p>
            <ul class="license-points">
""")
    for li in t["license"][1]:
        w(f"                <li>{li}</li>\n")
    w(f"""            </ul>
            <p class="license-link">{t['license'][2].format(license=REPO + '/blob/main/LICENSE')}</p>
        </div>
    </div>
</section>

</main>

<!-- Footer -->
<footer class="home-footer">
    <div class="home-footer__inner">
        <div>
            <p class="home-footer__brand"><img src="{img}shogiboardq-icon.png" alt="" width="32" height="32">ShogiBoardQ</p>
            <p>{t['foot_tag']}</p>
        </div>
        <nav aria-label="{t['foot_site']}">
            <h2>{t['foot_site']}</h2>
            <ul>
                <li><a href="#highlights">{t['nav'][0]}</a></li>
                <li><a href="#features">{t['nav'][1]}</a></li>
{columns_foot}                <li><a href="#download">{t['nav'][2]}</a></li>
                <li><a href="{guide}index.html">{t['nav'][3]}</a></li>
            </ul>
        </nav>
        <nav aria-label="{t['foot_links']}">
            <h2>{t['foot_links']}</h2>
            <ul>
                <li><a href="{REPO}">GitHub</a></li>
                <li><a href="{RELEASES}">{t['foot_releases']}</a></li>
                <li><a href="{REPO}/discussions">{t['foot_discussions']}</a></li>
                <li><a href="{REPO}/issues">{t['foot_issues']}</a></li>
            </ul>
        </nav>
        <nav aria-label="{t['language']}">
            <h2>{t['language']}</h2>
            <ul>
""")
    for c in ORDER:
        cur = ' aria-current="page"' if c == code else ""
        w(f'                <li><a href="{lang_href(c)}" lang="{META[c]["lang"]}" hreflang="{META[c]["hreflang"]}"{cur}>{META[c]["name"]}</a></li>\n')
    w(f"""            </ul>
        </nav>
    </div>
    <p class="home-footer__copy">&copy; 2025 ShogiBoardQ</p>
</footer>

{MENU_SCRIPT}

</body>
</html>
""")
    return "".join(out)


if __name__ == "__main__":
    for code in ORDER:
        path = os.path.join(DOCS, META[code]["dir"], "index.html")
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(page(code))
        print("wrote", path)
