#!/usr/bin/env python3
"""詰将棋対局のガイド（tsume-play）の、対局画面の画像を1言語ぶん撮る。

usage: shoot_tsume_play.py <ja_JP|en|zh_CN|zh_TW> <出力フォルダ> [ディスプレイ番号]

同梱の5手詰の問題集の第1問を開き、次の4枚を <出力フォルダ>/<言語>/ に書き出す:
  tsume-play.png        開始局面（攻め方の手番）
  tsume-refutation.png  詰まない手（▲８二馬）に玉方が応じ、知らせを閉じた後
  tsume-solution.png    正解手順の3手目（▲７四馬。玉方の手番）
  tsume-variation.png   その局面で玉方の別の応手（△９五玉）を指した後の変化
アプリは launch.sh で起動する（設定・履歴は作業フォルダに隔離する）。撮った画像を
docs/images/{,en/,zh-cn/,zh-tw/}tsume-play/ に写す。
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
FOLDERS = {"ja_JP": "", "en": "en", "zh_CN": "zh-cn", "zh_TW": "zh-tw"}


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in FOLDERS:
        sys.exit(__doc__)
    language, out = sys.argv[1], Path(sys.argv[2]).resolve() / FOLDERS[sys.argv[1]]
    display = sys.argv[3] if len(sys.argv) > 3 else "93"
    name = "tsume-" + language
    out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, SBQ_FRESH="1",
               SBQ_EXTRA_INI=f"[TsumeCollection]\nfile={COLLECTION}\nengine=@hayanagi")
    subprocess.run([str(REPO / "scripts/docs/launch.sh"), name, language, display, "1300", "980"], check=True, env=env)

    def call(method, **params):
        reply = rpc(name, method, params)
        if "error" in reply:
            raise RuntimeError(f"{method} {params}: {reply['error']}")
        return reply["result"]

    def widget(object_name):
        return next(w for w in call("widget.text", target=PLAY)["widgets"] if w.get("object_name") == object_name)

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

    def shoot(image):
        time.sleep(0.5)
        shot = call("screenshot.capture", target=PLAY, output_dir=str(out))
        Path(shot["path"]).replace(out / image)
        print(out / image)

    try:
        call("action.trigger", name="actionTsumePlay")
        wait(lambda: any(w["object_name"] == "tsumeCollectionDialog" for w in call("dialog.list")["windows"]),
             "the problem list")
        time.sleep(1.0)
        call("dialog.clickButton", target="tsumeCollectionDialog", widget="tsumeProblemCard", index=0)
        wait(lambda: widget("tsumeShowSolution")["enabled"], "the first problem")
        shoot("tsume-play.png")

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
    finally:
        try:
            rpc(name, "app.quit")
        except OSError:
            pass


if __name__ == "__main__":
    main()
