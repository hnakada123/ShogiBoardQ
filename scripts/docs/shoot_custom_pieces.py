#!/usr/bin/env python3
"""オリジナル駒の制作のガイド（custom-pieces）の画像を1言語ぶん撮る。

usage: shoot_custom_pieces.py <ja_JP|en|zh_CN|zh_TW> <出力フォルダ> [ディスプレイ番号]

「対局画面の外観…」の「駒」タブの「制作…」から「オリジナル駒を制作」を開き、次の4枚を
<出力フォルダ>/<言語>/ に書き出す:
  creator-font-twochar.png    「書体・文字」タブ。名前・作者・ライセンスを入れ、表記プリセットで
                              「2文字駒（新字体・成駒1文字）」を選んだところ（書体は同梱の楷書体、肉付けは 3 になる）
  creator-surface-grain.png   「駒面・木目・配色」タブ。木肌プリセットで「淡虎斑」を選び、プレビューを
                              「成駒・持駒の見本」にしたところ
  appearance-pieces-bar.png   保存した後の「対局画面の外観」の「駒」タブ（作った駒が一覧の最後に選ばれている）
  creator-image-piece.png     もう一度「制作…」を開いた「画像の駒」タブ。「作る駒」で銀を選び、「画像を選ぶ…」で
                              見本の犬の絵（sample_images/dog.png）を割り当てたところ（保存はしない）
「画像を選ぶ…」のボタンとファイル選択の画面は、自動化 API からは操作できない（任意のファイルを選ばせないための
アプリの制限）ので、この Xvfb の画面へ X の入力を送って操作する（x11ctl.py。ボタンは隣の部品の位置から場所を
求めて押し、ファイルの場所はキーで打つ。小文字・数字・/ - . だけを打てるので、絵を SBQ_SOCKET_DIR に写して使う）。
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
# 「画像の駒」タブの番号、「作る駒」の銀の番号、見本の絵、画像の大きさ（%）
IMAGE_TAB = 2
IMAGE_PIECE = 3
SAMPLE_IMAGE = REPO / "scripts/docs/sample_images/dog.png"
IMAGE_SCALE = 95
# X のキー入力で打てる文字（x11ctl.py は Shift を押さない）
KEYSYMS = {"/": "slash", "-": "minus", ".": "period"}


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

    socket_dir = Path(os.environ.get("SBQ_SOCKET_DIR", f"/tmp/sbq-{os.getuid()}"))
    x_env = dict(os.environ, DISPLAY=":" + display, XAUTHORITY=str(socket_dir / f"xauth-{display}"))

    def x11(*args):
        done = subprocess.run([sys.executable, str(REPO / "scripts/x11ctl.py"), *args], env=x_env,
                              capture_output=True, text=True, check=True)
        return done.stdout.strip()

    def choose_file(path):
        """開いているファイル選択の画面に、ファイルの場所を打って開く"""
        keys = []
        for char in str(path):
            if not (char in KEYSYMS or (char.isascii() and (char.islower() or char.isdigit()))):
                raise RuntimeError(f"cannot type {char!r} of {path}: set SBQ_SOCKET_DIR to a lower-case path")
            keys.append(KEYSYMS.get(char, char))
        wait(lambda: file_dialog_title(), "file dialog")
        window_id = x11("wait", file_dialog_title(), "10")
        x11("focus", window_id)
        time.sleep(0.5)
        x11("key", *keys)
        time.sleep(0.5)
        x11("key", "Return")

    def click_image_chooser(creator):
        """「画像を選ぶ…」を押す。ボタンは自動化 API に出ないので、「作る駒」の欄の左端と、右隣の「画像を外す」の間を押す"""
        def box(widget):
            return call("widget.text", target=creator, widget=widget)["widgets"][0]["geometry"]

        field, remove = box("pieceImagePieceCombo"), box("pieceImageRemoveButton")
        title = next(w["title"] for w in call("dialog.list")["windows"] if w["class"] == "PieceCreatorDialog")
        window_id = x11("wait", title, "10")
        x11("focus", window_id)
        left, top = (int(n) for n in x11("geom", window_id).split()[:2])
        x11("click", str(left + (field["x"] + remove["x"]) // 2), str(top + remove["y"] + remove["height"] // 2))

    def file_dialog_title():
        return next(w["title"] for w in call("dialog.list")["windows"]
                    if w["class"] in ("KDEPlatformFileDialog", "QFileDialog") and w["visible"])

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

        # 画像の駒: 新しく「制作…」を開き、銀に見本の絵を割り当てる（保存しない）
        sample = socket_dir / "dog.png"
        sample.write_bytes(SAMPLE_IMAGE.read_bytes())
        call("widget.click", target=appearance, widget="createCustomPieceButton")
        wait(lambda: window("PieceCreatorDialog"), "piece creator")
        creator = window("PieceCreatorDialog")
        set_value("pieceCreatorTabs", IMAGE_TAB)
        set_value("pieceImagePieceCombo", IMAGE_PIECE)
        click_image_chooser(creator)
        choose_file(sample)
        wait(lambda: call("widget.text", target=creator, widget="pieceImageRemoveButton")["widgets"][0]["enabled"],
             "image to be assigned")
        # カーソルがボタンの上に残ると、ボタンが色づいて写る。画面の右下の隅（ウィンドウの無い所）へどかす
        x11("click", "9999", "9999")
        set_value("pieceImageScaleSpin", IMAGE_SCALE)
        shoot("creator-image-piece.png", creator)
        call("dialog.close", target=creator)
        sample.unlink()
    finally:
        try:
            call("app.quit")
        except (RuntimeError, OSError):
            pass


if __name__ == "__main__":
    main()
