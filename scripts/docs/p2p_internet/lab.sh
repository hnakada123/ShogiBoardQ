#!/bin/bash
# インターネット越しの P2P対局を撮るための Docker のコンテナを動かす（ホストで実行する）。
#
#   lab.sh up        コンテナを起動し、中にネットワーク・協力ノード・Xvfb を用意する
#   lab.sh down      コンテナを止める（作業フォルダの持ち主をホストの利用者に戻す）
#   lab.sh exec ...  コンテナの中でコマンドを実行する（例: lab.sh exec /repo/scripts/docs/p2p_internet/inside.sh player ja-A ja_JP A）
#   lab.sh rpc <名前> <メソッド> [JSON]
#                    コンテナの中のアプリの自動化 API を呼ぶ
#
# アプリは撮影用のビルド（cmake -DENABLE_P2P_PLAY=ON -DENABLE_P2P_DOCS_AUTOMATION=ON。既定 build-p2p-docs）を使う。
# コンテナはホストの /usr を読み取り専用で見せるので、ホストでビルドしたアプリ・書体・ロケールがそのまま動く
# （ホストと同じ Arch Linux の基本イメージ archlinux:latest を使う）。ネットワークはコンテナの中だけにあり、
# 外とはつながらない（--network none）。
#
# 環境変数: SBQ_P2P_WORK（作業フォルダ。既定 /tmp/sbq-p2p-lab-<uid>）、SBQ_BUILD（ビルドのフォルダ名）
set -euo pipefail
REPO=$(cd "$(dirname "$0")/../../.." && pwd)
WORK=${SBQ_P2P_WORK:-/tmp/sbq-p2p-lab-$(id -u)}
NAME=sbq-p2p-lab
INSIDE=/repo/scripts/docs/p2p_internet/inside.sh

case ${1:-} in
    up)
        umask 077
        if [ -e "$WORK" ] && { [ -L "$WORK" ] || [ ! -d "$WORK" ] || [ ! -O "$WORK" ]; }; then
            echo "Refusing unsafe work directory: $WORK" >&2
            exit 1
        fi
        mkdir -m 700 -p "$WORK"
        chmod 700 "$WORK"
        cp ~/.config/kdeglobals "$WORK/kdeglobals" 2>/dev/null || true
        # --privileged は使わず、ip netns / nft / sysctl / peer の seccomp に必要な最小限の権限だけを付与する
        docker run -d --rm --name "$NAME" \
            --cap-drop=ALL --cap-add=NET_ADMIN --cap-add=SYS_ADMIN \
            --cap-add=CHOWN --cap-add=DAC_OVERRIDE --cap-add=FOWNER --cap-add=SETUID --cap-add=SETGID \
            --security-opt seccomp=unconfined --network none \
            -v /usr:/usr:ro -v /etc/fonts:/etc/fonts:ro -v /etc/localtime:/etc/localtime:ro \
            -v "$REPO:/repo:ro" -v "$WORK:/work" \
            -e SBQ_BUILD="${SBQ_BUILD:-build-p2p-docs}" \
            archlinux:latest sleep infinity > /dev/null
        # 前に使った作業フォルダは、down がホストの利用者の持ち物に戻している。コンテナの中の利用者（root）の
        # 持ち物に戻す（協力ノードは、ほかの利用者の持ち物の識別鍵を使わない）
        docker exec "$NAME" chown -R 0:0 /work
        docker exec "$NAME" "$INSIDE" up
        ;;
    down)
        docker exec "$NAME" chown -R "$(id -u):$(id -g)" /work 2>/dev/null || true
        docker stop -t 2 "$NAME" > /dev/null
        ;;
    exec)
        shift
        docker exec "$NAME" "$@"
        ;;
    rpc)
        shift
        docker exec "$NAME" python3 /repo/scripts/docs/rpc.py "/work/run/$1.sock" "${@:2}"
        ;;
    *)
        sed -n '2,15p' "$0"; exit 2 ;;
esac
