#!/usr/bin/env python3
"""詰将棋対局のガイド（tsume-play）とホームの、詰将棋対局の画像を1言語ぶん撮る。

usage: shoot_tsume_play.py <ja_JP|en|zh_CN|zh_TW> <出力フォルダ> [ディスプレイ番号] [play|list]

play（既定）: 同梱の5手詰の問題集の第1問と第36問を開き、次の8枚を <出力フォルダ>/<言語>/ に書き出す:
  tsume-play.png        開始局面（攻め方の手番）
  tsume-hint.png        開始局面で「ヒント」を押し、1手目 ▲９二馬 で動かす９一の馬が光っているところ
  tsume-refutation.png  詰まない手（▲８二馬）に玉方が応じ、知らせを閉じた後
  tsume-solution.png    正解手順の3手目（▲７四馬。玉方の手番）
  tsume-variation.png   その局面で玉方の別の応手（△９五玉）を指した後の変化
  tsume-mate-line.png   「詰み手順を見る」で開いた読み筋盤（△９五玉 の後の局面から ▲８五馬 までの詰み手順）
  tsume-reply-list.png  第36問の正解手順の1手目 ▲９一飛打 の後で開いた「応手の一覧」（玉の移動2つと7通りの合駒）
  tsume-copy-kifu.png   一覧の △９二歩打 の変化を調べて「棋譜をコピー」し、本体の「棋譜貼り付け…」で取り込んだ
                        メインウィンドウ（分岐候補から △９二歩打 の変化に移り、分岐ツリーを出した）
list: 問題一覧とホームの3枚を書き出す:
  tsume-list.png        開いた直後（どの問題も未挑戦。ホームの docs/images/…/home/ に写す）
  tsume-collection.png  第1問を解き、第2問を開いて戻った後（正答済み・挑戦済みの問題がある）
  tsume-play-home.png   第1問を解いた後に開いた第2問（挑戦済み・未正答。ホームの …/home/tsume-play.png に写す）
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
COLLECTION = REPO / "data/tsumeshogi/tsume_5ply_1000_20261001.txt"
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
    if mode not in ("play", "list"):
        sys.exit(__doc__)
    name = "tsume-" + language
    out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, SBQ_FRESH="1",
               SBQ_EXTRA_INI=f"[TsumeCollection]\nfile={COLLECTION}\nengine=@hayanagi")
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
        wait(lambda: window(window_class="QMessageBox") is not None, "the notice of the solution")
        call("dialog.close", target=window(window_class="QMessageBox")["selector"])
        wait(lambda: window(window_class="QMessageBox") is None, "closing the notice")
        back_to_list()
        # 第2問は開いて戻るだけ（挑戦だけが記録される）。ホームの詰将棋の画像は、開いたところ（挑戦済み・未正答）
        open_problem(1)
        shoot("tsume-play-home.png")
        back_to_list()
        shoot("tsume-collection.png", LIST)

    try:
        call("action.trigger", name="actionTsumePlay")
        wait(lambda: window(LIST) is not None, "the problem list")
        time.sleep(1.0)
        if mode == "list":
            shoot_list()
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

        # ▲８二馬 は残りの手数では詰まない。玉方が応じた1秒後に出る知らせを閉じる
        move(9, 1, 8, 2)

        def notice():
            return next((w for w in call("dialog.list")["windows"] if w["class"] == "QMessageBox"), None)
        wait(lambda: notice() is not None, "the notice of the refutation")
        call("dialog.close", target=notice()["selector"])
        wait(lambda: notice() is None, "closing the notice")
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
        call("widget.setValue", target=LIST, widget="tsumePageSize", value="50")
        time.sleep(0.5)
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
