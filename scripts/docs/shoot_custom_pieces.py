#!/usr/bin/env python3
"""オリジナル駒の制作のガイド（custom-pieces）の画像を1言語ぶん撮る。

usage: shoot_custom_pieces.py <ja_JP|en|zh_CN|zh_TW> <出力フォルダ> [ディスプレイ番号]

「対局画面の外観…」の「駒」タブの「制作…」から「オリジナル駒を制作」を開き、次の3枚を
<出力フォルダ>/<言語>/ に書き出す:
  creator-font-twochar.png    「書体・文字」タブ。名前・作者・ライセンスを入れ、表記プリセットで
                              「2文字駒（新字体・成駒1文字）」を選んだところ（書体は同梱の楷書体、肉付けは 3 になる）
  creator-surface-grain.png   「駒面・木目・配色」タブ。木肌プリセットで「淡虎斑」を選び、プレビューを
                              「成駒・持駒の見本」にしたところ
  appearance-pieces-bar.png   保存した後の「対局画面の外観」の「駒」タブ（作った駒が一覧の最後に選ばれている）
アプリは launch.sh で起動する（設定・カスタム駒のフォルダは作業フォルダに隔離する）。撮った画像を
docs/images/{,en/,zh-cn/,zh-tw/}custom-pieces/ に写す。
"""
import os
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from rpc import rpc  # noqa: E402

REPO = Path(__file__).resolve().parents[2]
FOLDERS = {"ja_JP": "", "en": "en", "zh_CN": "zh-cn", "zh_TW": "zh-tw"}
# 画像に写す駒セットの名前と作者（名前は入力欄の例と同じ）
NAMES = {
    "ja_JP": ("自作の楷書二字駒", "山田"),
    "en": ("Custom Kaisho 2-Char", "Yamada"),
    "zh_CN": ("自制楷书二字棋子", "山田"),
    "zh_TW": ("自製楷書二字棋子", "山田"),
}
# 表記プリセット「2文字駒（新字体・成駒1文字）」と、木肌プリセット「淡虎斑」の番号
LETTERING_PRESET = 3
SURFACE_PRESET = 1


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in FOLDERS:
        sys.exit(__doc__)
    language, out = sys.argv[1], Path(sys.argv[2]).resolve() / FOLDERS[sys.argv[1]]
    display = sys.argv[3] if len(sys.argv) > 3 else "93"
    name = "pieces-" + language
    out.mkdir(parents=True, exist_ok=True)
    width, height = ("1400", "1000") if language == "en" else ("1300", "980")
    subprocess.run([str(REPO / "scripts/docs/launch.sh"), name, language, display, width, height],
                   check=True, env=dict(os.environ, SBQ_FRESH="1"))

    def call(method, **params):
        reply = rpc(name, method, params)
        if "error" in reply:
            raise RuntimeError(f"{method} {params}: {reply['error']}")
        return reply["result"]

    def window(class_name):
        """ウィンドウの題名は言語で変わるので、クラスの名前で探す"""
        return next(w["selector"] for w in call("dialog.list")["windows"] if w["class"] == class_name)

    def wait(condition, what):
        for _ in range(200):
            try:
                if condition():
                    return
            except (RuntimeError, StopIteration):
                pass
            time.sleep(0.1)
        raise RuntimeError("timed out: " + what)

    def shoot(image, target):
        time.sleep(0.8)
        shot = call("screenshot.capture", target=target, output_dir=str(out))
        Path(shot["path"]).replace(out / image)
        print(out / image)

    try:
        call("action.trigger", name="actionBoardAppearance")
        wait(lambda: window("BoardAppearanceDialog"), "appearance dialog")
        appearance = window("BoardAppearanceDialog")
        call("widget.click", target=appearance, widget="createCustomPieceButton")
        wait(lambda: window("PieceCreatorDialog"), "piece creator")
        creator = window("PieceCreatorDialog")

        def set_value(widget, value):
            call("widget.setValue", target=creator, widget=widget, value=value)
            time.sleep(0.3)

        title, author = NAMES[language]
        set_value("pieceCreatorNameEdit", title)
        set_value("pieceCreatorAuthorEdit", author)
        set_value("pieceCreatorLicenseEdit", "CC-BY-4.0")
        set_value("pieceCreatorLetteringPresetCombo", LETTERING_PRESET)
        shoot("creator-font-twochar.png", creator)

        set_value("pieceCreatorTabs", 1)
        set_value("pieceCreatorSurfacePresetCombo", SURFACE_PRESET)
        set_value("pieceCreatorPreviewPosition", 1)
        shoot("creator-surface-grain.png", creator)

        call("widget.click", target=creator, widget="savePieceSetButton")
        wait(lambda: not any(w["class"] == "PieceCreatorDialog" for w in call("dialog.list")["windows"]),
             "piece creator to close")
        shoot("appearance-pieces-bar.png", window("BoardAppearanceDialog"))
    finally:
        try:
            call("app.quit")
        except (RuntimeError, OSError):
            pass


if __name__ == "__main__":
    main()
