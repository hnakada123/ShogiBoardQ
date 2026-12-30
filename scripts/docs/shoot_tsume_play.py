#!/usr/bin/env python3
"""詰将棋対局のガイド（tsume-play）とホームの、詰将棋対局の画像を1言語ぶん撮る。

usage: shoot_tsume_play.py <ja_JP|en|zh_CN|zh_TW> <出力フォルダ> [ディスプレイ番号] [play|list|piece]

play（既定）: 同梱の5手詰の問題集の第1問と第36問を開き、次の8枚を <出力フォルダ>/<言語>/ に書き出す:
  tsume-play.png        開始局面（攻め方の手番）
  tsume-hint.png        開始局面で「ヒント」を押し、1手目 ▲９二馬 で動かす９一の馬が光っているところ
  tsume-refutation.png  詰まない手（▲８二馬）に玉方が応じ、盤の下に結果が出たところ
  tsume-solution.png    正解手順の3手目（▲７四馬。玉方の手番）
  tsume-variation.png   その局面で玉方の別の応手（△９五玉）を指した後の変化
  tsume-mate-line.png   「詰み手順を見る」で開いた読み筋盤（△９五玉 の後の局面から ▲８五馬 までの詰み手順）
  tsume-reply-list.png  第36問の正解手順の1手目 ▲９一飛打 の後で開いた「応手の一覧」（玉の移動2つと7通りの合駒）
  tsume-copy-kifu.png   一覧の △９二歩打 の変化を調べて「棋譜をコピー」し、本体の「棋譜貼り付け…」で取り込んだ
                        メインウィンドウ（分岐候補から △９二歩打 の変化に移り、分岐ツリーを出した）
list: 問題一覧とホームの4枚を書き出す:
  tsume-list.png        開いた直後（どの問題も未挑戦。ホームの docs/images/…/home/ に写す）
  tsume-solved.png      第1問を解いたところ（盤の下に結果と「次の問題」が出る）
  tsume-collection.png  第1問を解き、第2問を1手指して戻った後（正解・未正解の問題がある）
  tsume-play-home.png   第1問を解いた後に開いた第2問（ホームの …/home/tsume-play.png に写す）
piece: 「この駒の働きを調べる」の2枚を書き出す（同梱の5手詰の第15問。正解手順の開始局面で８一の角を調べる）:
  tsume-piece-menu.png  盤の８一の角を右クリックして開いたメニュー（盤の上の4段とメニューの範囲）
  tsume-piece-role.png  調べ終えた「この駒の働き」のウィンドウ（駒の有無で結果の変わる応手 △７一玉・△７三玉）
  メニューは自動化 API の合成のクリックではカーソルの位置に出るので、X の本物の右クリック（../x11ctl.py）で開き、
  画面から切り抜く。マスの位置は盤の画像の罫線から求める。
アプリは launch.sh で起動する（設定・履歴は作業フォルダに隔離する）。撮った画像を
docs/images/{,en/,zh-cn/,zh-tw/}tsume-play/（tsume-list.png と tsume-play-home.png は …/home/）に写す。
"""
import os
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from rpc import rpc  # noqa: E402

REPO = Path(__file__).resolve().parents[2]
COLLECTION = "bundled:5"  # 付属の5手詰の問題集（設定に覚える名前）
PLAY = "tsumePlayDialog"
LIST = "tsumeCollectionDialog"
FOLDERS = {"ja_JP": "", "en": "en", "zh_CN": "zh-cn", "zh_TW": "zh-tw"}
# 成りの確認の「成る」（翻訳ファイルの訳）
PROMOTE = {"ja_JP": "成る", "en": "Promote", "zh_CN": "成", "zh_TW": "成"}


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in FOLDERS:
        sys.exit(__doc__)
    language, out = sys.argv[1], Path(sys.argv[2]).resolve() / FOLDERS[sys.argv[1]]
    display = sys.argv[3] if len(sys.argv) > 3 else "93"
    mode = sys.argv[4] if len(sys.argv) > 4 else "play"
    if mode not in ("play", "list", "piece"):
        sys.exit(__doc__)
    name = "tsume-" + language
    out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, SBQ_FRESH="1",
               SBQ_EXTRA_INI=f"[TsumeCollection]\nfile={COLLECTION}\nengineName=")
    # launch.sh の Xvfb は認証つき（合言葉はソケットのフォルダに置かれる）
    sockets = os.environ.get("SBQ_SOCKET_DIR", f"/tmp/sbq-{os.getuid()}")
    screen_env = dict(os.environ, DISPLAY=":" + display, XAUTHORITY=f"{sockets}/xauth-{display}")
    # メインウィンドウはガイドのほかの画像と同じ大きさ（英語は文字が長いので広くする）
    width, height = ("1400", "1000") if language == "en" else ("1300", "980")
    subprocess.run([str(REPO / "scripts/docs/launch.sh"), name, language, display, width, height], check=True, env=env)

    def call(method, **params):
        reply = rpc(name, method, params)
        if "error" in reply:
            raise RuntimeError(f"{method} {params}: {reply['error']}")
        return reply["result"]

    def widget(object_name, target=PLAY):
        return next(w for w in call("widget.text", target=target)["widgets"] if w.get("object_name") == object_name)

    def wait(condition, what):
        for _ in range(200):
            try:
                if condition():
                    return
            except (RuntimeError, StopIteration):
                pass
            time.sleep(0.1)
        raise RuntimeError("timed out: " + what)

    def click(object_name):
        call("dialog.clickButton", target=PLAY, widget=object_name)
        time.sleep(0.2)

    def move(from_file, from_rank, to_file, to_rank):
        call("board.click", target=PLAY, file=from_file, rank=from_rank)
        call("board.click", target=PLAY, file=to_file, rank=to_rank)

    def shoot(image, target=PLAY):
        time.sleep(0.5)
        # target が None ならメインウィンドウ
        params = {"output_dir": str(out)} if target is None else {"target": target, "output_dir": str(out)}
        shot = call("screenshot.capture", **params)
        Path(shot["path"]).replace(out / image)
        print(out / image)

    def window(object_name=None, window_class=None):
        return next((w for w in call("dialog.list")["windows"]
                     if w["object_name"] == object_name or w["class"] == window_class), None)

    def open_problem(index):
        call("dialog.clickButton", target=LIST, widget="tsumeProblemCard", index=index)
        wait(lambda: widget("tsumeShowSolution")["enabled"], f"problem {index + 1}")

    def set_page_size(size):
        # 表示件数は「判定と履歴の設定」を開くと出る
        call("widget.click", target=LIST, widget="tsumeSettingsToggle")
        wait(lambda: widget("tsumePageSize", LIST).get("visible", True), "the settings")
        call("widget.setValue", target=LIST, widget="tsumePageSize", value=size)
        time.sleep(0.5)

    def back_to_list():
        click("tsumeBackToCollection")
        wait(lambda: window(PLAY) is None, "going back to the list")
        time.sleep(0.5)

    def shoot_list():
        shoot("tsume-list.png", LIST)
        # 第1問の正解手順 ▲９二馬 △８四玉 ▲７四馬 △９三玉 ▲９二銀成 を指す（玉方の応手は自動）
        open_problem(0)
        for squares in ((9, 1, 9, 2), (9, 2, 7, 4)):
            move(*squares)
            time.sleep(0.5)
            wait(lambda: widget("tsumeUndo")["enabled"] and widget("tsumeShowSolution")["enabled"], "the reply")
        move(8, 1, 9, 2)
        wait(lambda: window(window_class="PromoteDialog") is not None, "the promotion dialog")
        call("dialog.clickButton", target=window(window_class="PromoteDialog")["selector"], text=PROMOTE[language])
        # 正解は盤の下に出る（知らせのダイアログは出ない）
        wait(lambda: widget("tsumeOutcomeNext").get("visible", True), "the result below the board")
        shoot("tsume-solved.png")
        back_to_list()
        # 第2問は開いたところをホームの詰将棋の画像にする。最初の1手を指すと挑戦として記録される
        open_problem(1)
        shoot("tsume-play-home.png")
        move(9, 1, 9, 2)
        wait(lambda: widget("tsumeUndo")["enabled"], "the reply")
        back_to_list()
        shoot("tsume-collection.png", LIST)

    def x11(*args):
        result = subprocess.run([sys.executable, str(REPO / "scripts/x11ctl.py"), *map(str, args)], check=True,
                                capture_output=True, text=True, env=screen_env)
        return result.stdout

    def board_squares(image_path, view):
        """盤の画像の罫線から、筋ごと・段ごとのマスの中心（画面の左から・上から）を求める"""
        from PIL import Image
        image = Image.open(image_path).convert("L")
        x0, y0, width, height = (view["geometry"][k] for k in ("x", "y", "width", "height"))
        pixels = image.load()

        def lines(length, other, at):
            # 罫線は盤の端から端まで続く暗い線。暗い画素の多い列（行）を集め、等間隔に並ぶ10本を選ぶ
            dark = [sum(1 for j in range(other) if at(i, j) < 90) for i in range(length)]
            peak = max(dark)
            centers, run = [], []
            for i, count in enumerate(dark + [0]):
                if count >= peak * 0.6:
                    run.append(i)
                elif run:
                    centers.append(sum(run) / len(run))
                    run = []
            for start in range(len(centers) - 9):
                pick = centers[start:start + 10]
                gaps = [b - a for a, b in zip(pick, pick[1:])]
                if max(gaps) - min(gaps) <= 2:
                    return pick
            raise RuntimeError(f"board lines not found: {centers}")

        columns = lines(width, height, lambda i, j: pixels[x0 + i, y0 + j])
        rows = lines(height, width, lambda i, j: pixels[x0 + j, y0 + i])
        # 先手が下（反転しない）の盤は、左端が９筋、上端が一段
        file_x = {9 - n: x0 + (columns[n] + columns[n + 1]) / 2 for n in range(9)}
        rank_y = {n + 1: y0 + (rows[n] + rows[n + 1]) / 2 for n in range(9)}
        return file_x, rank_y, (columns[1] - columns[0]), (x0 + columns[0], x0 + columns[9])

    def shoot_piece():
        # 第15問（50問ずつの一覧の15枚目）の正解手順を開始局面で表示し、８一の角を右クリックする
        set_page_size("50")
        open_problem(14)
        click("tsumeShowSolution")
        wait(lambda: widget("tsumeSolutionNext")["enabled"], "the solution of problem 15")
        time.sleep(0.5)
        play = window(PLAY)
        view = next(w for w in call("widget.text", target=PLAY)["widgets"] if w.get("class") == "ShogiView")
        shot = call("screenshot.capture", target=PLAY, output_dir=str(out))
        file_x, rank_y, square, (grid_left, grid_right) = board_squares(shot["path"], view)
        Path(shot["path"]).unlink()
        # Xvfb にはウィンドウマネージャがないので、X のウィンドウの位置がそのまま画面の座標
        top = next(line.split("\t") for line in x11("list").splitlines() if repr(play["title"]) in line)
        left_x, top_y = map(int, top[2].split()[:2])
        x11("focus", top[0])
        x, y = round(left_x + file_x[8]), round(top_y + rank_y[1])
        x11("click", x, y, 3)
        popup = None
        for _ in range(50):
            popup = next((line.split("\t") for line in x11("list").splitlines() if line.endswith("or=1")), None)
            if popup:
                break
            time.sleep(0.1)
        if not popup:
            raise RuntimeError("the piece menu did not open")
        # 先頭の項目（この駒の働きを調べる）を選んだところを撮る
        x11("key", "Down")
        time.sleep(0.5)
        menu_x, menu_y, menu_w, menu_h = map(int, popup[2].split())
        # 盤（筋・段の文字を含む木の部分と、その周りの少しの背景）の上の4段とメニューの範囲。駒台は入れない
        crop_left = round(left_x + grid_left - square / 2) - 10
        crop_top = top_y + view["geometry"]["y"]
        crop_right = max(round(left_x + grid_right + square / 2) + 10, menu_x + menu_w + 16)
        crop_bottom = max(round(top_y + rank_y[4] + square / 2) + 8, menu_y + menu_h + 16)
        menu_png = out / "tsume-piece-menu.png"
        subprocess.run(["import", "-display", ":" + display, "-window", "root", "-crop",
                        f"{crop_right - crop_left}x{crop_bottom - crop_top}+{crop_left}+{crop_top}", "+repage",
                        str(menu_png)], check=True, env=screen_env)
        subprocess.run(["magick", str(menu_png), "-alpha", "off", str(menu_png)], check=True)
        print(out / "tsume-piece-menu.png")
        x11("key", "Return")
        role = "tsumePieceRoleWindow"
        wait(lambda: window(role) is not None, "the piece role window")
        # 調べている間は「… 3 / 9」のように数を出す
        for _ in range(600):
            if " / " not in widget("tsumePieceRoleStatus", role)["text"] and widget("tsumePieceRoleStatus", role)["text"]:
                break
            time.sleep(0.1)
        else:
            raise RuntimeError("timed out: checking the piece")
        shoot("tsume-piece-role.png", role)

    try:
        call("action.trigger", name="actionTsumePlay")
        wait(lambda: window(LIST) is not None, "the problem list")
        time.sleep(1.0)
        if mode == "list":
            shoot_list()
            return
        if mode == "piece":
            shoot_piece()
            return
        open_problem(0)
        shoot("tsume-play.png")

        # 「ヒント」: 1手目で動かす駒が光る。光は1.4秒で明るい→暗い→明るいを繰り返すので、押してから
        # 約1.4秒後（shoot の待ちを含む）の明るいところで撮る。撮ったら「ヒント解除」で消す
        click("tsumeHint")
        wait(lambda: widget("tsumeHintClear").get("visible", True), "the hint")
        time.sleep(0.7)
        shoot("tsume-hint.png")
        click("tsumeHintClear")

        # ▲８二馬 は残りの手数では詰まない。玉方が応じて、結果が盤の下に出る
        move(9, 1, 8, 2)
        wait(lambda: widget("tsumeUndo")["enabled"] and widget("tsumeOutcomeUndo").get("visible", True), "the refutation")
        time.sleep(0.5)
        shoot("tsume-refutation.png")

        click("tsumeUndo")
        click("tsumeShowSolution")
        wait(lambda: widget("tsumeSolutionNext")["enabled"], "the solution")
        for _ in range(3):
            click("tsumeSolutionNext")
        shoot("tsume-solution.png")

        # 3手目 ▲７四馬 の局面は玉方の手番。正解手順の △９三玉 の代わりに △９五玉 と指す
        move(8, 4, 9, 5)
        wait(lambda: widget("tsumeLeaveVariation")["enabled"], "the variation")
        shoot("tsume-variation.png")

        # 「詰み手順を見る」で、応手の後の局面からの詰み手順を読み筋盤で開く
        click("tsumeShowMateLine")
        wait(lambda: window("tsumeMateLineWindow") is not None, "the mate line window")
        shoot("tsume-mate-line.png", "tsumeMateLineWindow")

        # 「応手の一覧」: 第36問の1手目 ▲９一飛打 の後の玉方の応手（正解手順の △８二玉 はあと3手、△８三玉 と
        # 7通りの合駒はあと1手）。一覧を50問ずつにして第36問を開く
        back_to_list()
        set_page_size("50")
        open_problem(35)
        click("tsumeShowSolution")
        wait(lambda: widget("tsumeSolutionNext")["enabled"], "the solution of problem 36")
        click("tsumeSolutionNext")
        click("tsumeReplyList")
        replies = "tsumeReplyListWindow"
        wait(lambda: window(replies) is not None, "the reply list")
        # 確かめている間は「… 3 / 9」のように数を出す
        wait(lambda: "/" not in widget("tsumeReplyListStatus", replies)["text"]
             and widget("tsumeReplyListHeading", replies)["text"], "checking the replies")
        shoot("tsume-reply-list.png", replies)

        # 一覧の3行目の △９二歩打 を押して変化に入り、「棋譜をコピー」で正解手順とこの変化を棋譜にする
        call("widget.clickCell", target=replies, widget="tsumeReplyListTable", row=2, column=0)
        wait(lambda: widget("tsumeLeaveVariation")["enabled"], "the interposition variation")
        click("tsumeCopyKifu")
        # 詰将棋の画面と問題一覧を閉じ、本体の「棋譜貼り付け…」でクリップボードの棋譜を取り込む
        back_to_list()
        call("dialog.close", target=LIST)
        wait(lambda: window(LIST) is None, "closing the problem list")
        call("action.trigger", name="actionPasteKifu")
        wait(lambda: window("kifuPasteDialog") is not None, "the paste dialog")
        call("dialog.clickButton", target="kifuPasteDialog", widget="pasteFromClipboard")
        call("dialog.clickButton", target="kifuPasteDialog", widget="importKifu")
        wait(lambda: window("kifuPasteDialog") is None, "importing the game record")
        time.sleep(1.0)
        # 分岐候補の △９二歩打 を押して変化に移る（棋譜欄に変化の手と応手のコメント、分岐ツリーに変化の枝）
        call("kifu.goto", ply=2)
        call("widget.showDock", widget="BranchTreeDock")
        call("widget.clickCell", widget="kifuBranchTable", row=1, column=0)
        time.sleep(0.5)
        shoot("tsume-copy-kifu.png", None)
    finally:
        try:
            rpc(name, "app.quit")
        except OSError:
            pass


if __name__ == "__main__":
    main()
