#!/usr/bin/env python3
"""駒の種類のガイド（piece-style）の盤面画像（マス100・1440×1130）を、駒のセットごとに1言語ぶん撮る。

usage: shoot_piece_boards.py <ja_JP|en|zh_CN|zh_TW> <出力フォルダ> <ディスプレイ番号> <駒のセットのID>...
  例: shoot_piece_boards.py ja_JP build/docwork/shots 95 twochar_torafu_light twochar_deep_ebony

<出力フォルダ>/<言語>/pieces-<ID>.png を書き出す（`docs/images` と同じ並び）。駒のセットごとにアプリを
launch.sh で起動し直す（設定は作業フォルダに隔離する）。マス100の主画面は幅1920を超え、
screenshot.capture は縮小して返すので、Xvfb の画面を import で撮って盤の部品（ShogiView）の範囲を
切り抜く。ディスプレイは、ほかの大きさの Xvfb が動いていない番号を渡す（2560x1800 で起動する）。
"""
import os
import subprocess
import sys
import time
from pathlib import Path

from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from rpc import rpc  # noqa: E402

REPO = Path(__file__).resolve().parents[2]
FOLDERS = {"ja_JP": "", "en": "en", "zh_CN": "zh-cn", "zh_TW": "zh-tw"}


def shoot(language, out, display, style):
    name = "pieceboard-" + language
    env = dict(os.environ, SBQ_FRESH="1", SBQ_SCREEN="2560x1800x24",
               SBQ_EXTRA_INI=f"[SizeRelated]\nsquareSize=100\n\n[UI]\npieceStyle={style}")
    subprocess.run([str(REPO / "scripts/docs/launch.sh"), name, language, display, "1900", "1720"],
                   check=True, env=env)

    def call(method, **params):
        reply = rpc(name, method, params)
        if "error" in reply:
            raise RuntimeError(f"{method} {params}: {reply['error']}")
        return reply["result"]

    try:
        time.sleep(1.5)
        view = next(w for w in call("widget.text", target="main")["widgets"] if w.get("class") == "ShogiView")
        box = view["geometry"]
        # ウィンドウマネージャーが無いので、主画面は画面の左上にある
        root = out / "root.png"
        socket_dir = os.environ.get("SBQ_SOCKET_DIR", f"/tmp/sbq-{os.getuid()}")
        subprocess.run(["import", "-window", "root", str(root)], check=True,
                       env=dict(os.environ, DISPLAY=f":{display}", XAUTHORITY=f"{socket_dir}/xauth-{display}"))
        image = Image.open(root).convert("RGB")
        if box["x"] + box["width"] > image.width or box["y"] + box["height"] > image.height:
            raise RuntimeError(f"the board {box} does not fit in the screen {image.size}")
        image.crop((box["x"], box["y"], box["x"] + box["width"], box["y"] + box["height"])).save(
            out / f"pieces-{style}.png")
        root.unlink()
        print(out / f"pieces-{style}.png", (box["width"], box["height"]))
    finally:
        try:
            call("app.quit")
        except (RuntimeError, OSError):
            pass
        time.sleep(1.0)


def main():
    if len(sys.argv) < 5 or sys.argv[1] not in FOLDERS:
        sys.exit(__doc__)
    language, display = sys.argv[1], sys.argv[3]
    out = Path(sys.argv[2]).resolve() / FOLDERS[language]
    out.mkdir(parents=True, exist_ok=True)
    for style in sys.argv[4:]:
        shoot(language, out, display, style)


if __name__ == "__main__":
    main()
