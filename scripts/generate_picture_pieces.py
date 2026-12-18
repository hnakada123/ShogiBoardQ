#!/usr/bin/env python3
"""同梱の絵の駒（resources/images/pieces/picture_*）を作り直す。

駒ごとの絵を図形で描いて PNG にし（rsvg-convert）、tests/generate_picture_pieces に渡して、
アプリの「画像の駒」と同じ描き方（木肌・絵の配置・重ねる文字）で駒の PNG（駒パックの形）にする。
絵はこのスクリプトの図形だけで描いていて、ほかの画像は使わない。

  ninja -C build generate_picture_pieces
  python3 scripts/generate_picture_pieces.py --output /tmp/shogiboardq-picture-pieces

要るもの: Python 3、rsvg-convert（librsvg）、-DBUILD_TESTING=ON で構成したビルド、
「動き方ガイド駒」の文字に使う Noto Serif CJK JP。出力した3フォルダを確かめてから
resources/images/pieces/ の同名フォルダへ反映する。
"""
import argparse
import json
import math
import subprocess
import sys
import tempfile
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
PIECES = ['fu', 'kyou', 'kei', 'gin', 'kin', 'kaku', 'hi', 'ou', 'gyoku',
          'to', 'narikyou', 'narikei', 'narigin', 'uma', 'ryuu']


def svg(body, bg=''):
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="800" height="800" viewBox="0 0 800 800">'
            + bg + body + '</svg>')


def mirror(s):
    return s + '<g transform="translate(800,0) scale(-1,1)">' + s + '</g>'


# ---------------------------------------------------------------- すし将棋
NORI = '#1c2620'
RICE = '#fbf7ec'
RICE_LINE = '#d6ccb4'


def gold_leaf(cx, cy):
    """ねたの上にのせる大きな金箔1枚と、まわりの小さなかけら（盤の大きさでも金色のかたまりに見える大きさ）"""
    leaf = (f'<path d="M{cx - 128} {cy - 12} L{cx - 44} {cy - 84} L{cx + 104} {cy - 62} L{cx + 134} {cy + 26} '
            f'L{cx + 30} {cy + 82} L{cx - 96} {cy + 56} Z" fill="#f9c61e" stroke="#9a6c00" stroke-width="8" '
            'stroke-linejoin="round"/>'
            f'<path d="M{cx - 74} {cy - 14} L{cx - 20} {cy - 50} L{cx + 76} {cy - 34}" fill="none" stroke="#fff3b0" '
            'stroke-width="12" stroke-linecap="round" stroke-linejoin="round"/>')
    flecks = ''.join(
        f'<rect x="{cx + dx}" y="{cy + dy}" width="40" height="40" fill="#f9c61e" stroke="#9a6c00" stroke-width="6" '
        f'transform="rotate({r} {cx + dx + 20} {cy + dy + 20})"/>'
        for dx, dy, r in [(-196, -92, 18), (150, -116, 40), (164, 44, -16)])
    return leaf + flecks


GOLD_LEAF = gold_leaf(400, 352)
GOLD_LEAF_MAKI = gold_leaf(400, 300)


def grains(pts):
    return ''.join(f'<ellipse cx="{x}" cy="{y}" rx="16" ry="8" fill="#e6dcc2" transform="rotate({r} {x} {y})"/>'
                   for x, y, r in pts)


def nigiri(top, extra=''):
    rice = (f'<rect x="170" y="420" width="460" height="190" rx="86" fill="{RICE}" stroke="{RICE_LINE}" stroke-width="8"/>'
            + grains([(250, 560, 20), (330, 580, -15), (420, 572, 10), (510, 578, -25), (575, 548, 30)]))
    clip = ('<clipPath id="t"><path d="M128 430 Q140 280 400 270 Q660 280 672 430 Q676 492 622 490 L178 490 '
            'Q124 492 128 430 Z"/></clipPath>')
    return svg(rice + clip + f'<g clip-path="url(#t)">{top}</g>' + extra)


def stripes(color, width, xs, slant=90):
    return ''.join(f'<path d="M{x} 520 Q{x + slant * 0.6:.0f} 380 {x + slant} 240" fill="none" stroke="{color}" '
                   f'stroke-width="{width}" stroke-linecap="round"/>' for x in xs)


FULL = '<rect x="100" y="240" width="600" height="280" fill="{}"/>'


def gunkan(top):
    return svg(f'<ellipse cx="400" cy="392" rx="200" ry="74" fill="{RICE}"/>'
               f'<path d="M200 392 L200 560 Q200 640 400 640 Q600 640 600 560 L600 392 Q600 466 400 466 '
               f'Q200 466 200 392 Z" fill="{NORI}"/>'
               f'<path d="M232 470 L232 590" stroke="#34443a" stroke-width="12" stroke-linecap="round"/>' + top)


def maki(fill):
    return svg(f'<circle cx="400" cy="440" r="196" fill="{NORI}"/><circle cx="400" cy="440" r="166" fill="{RICE}"/>'
               + grains([(310, 368, 30), (492, 358, -20), (300, 514, -30), (500, 522, 25), (400, 566, 0),
                         (400, 312, 5)]) + fill)


def dots(cx, cy, rx, ry, r, colors, n):
    out = ''
    for i in range(n):
        a = i * 2.399963
        d = math.sqrt((i + 0.5) / n)
        out += (f'<circle cx="{cx + rx * d * math.cos(a):.0f}" cy="{cy + ry * d * math.sin(a):.0f}" r="{r}" '
                f'fill="{colors[i % len(colors)]}"/>')
    return out


def sushi():
    art = {}
    # 王: 大とろ
    art['ou'] = nigiri(FULL.format('#f29a94') + stripes('#fde4de', 16, range(110, 640, 62)))
    # 玉: 玉子
    art['gyoku'] = svg(
        f'<rect x="170" y="440" width="460" height="180" rx="82" fill="{RICE}" stroke="{RICE_LINE}" stroke-width="8"/>'
        '<rect x="150" y="270" width="500" height="200" rx="34" fill="#f7cc45"/>'
        '<path d="M170 336 H630 M170 402 H630" stroke="#e0a726" stroke-width="10"/>'
        f'<rect x="352" y="258" width="96" height="374" rx="10" fill="{NORI}"/>')
    # 飛: とびこ
    art['hi'] = gunkan('<ellipse cx="400" cy="376" rx="192" ry="84" fill="#ef7f1f"/>'
                       + dots(400, 368, 172, 68, 15, ['#ffb246', '#f8962a', '#ffc56a'], 70))
    # 竜: いくら
    art['ryuu'] = gunkan('<ellipse cx="400" cy="372" rx="192" ry="86" fill="#c93a16"/>' + ''.join(
        f'<circle cx="{x}" cy="{y}" r="46" fill="#f4692a" stroke="#d24a14" stroke-width="5"/>'
        f'<circle cx="{x - 14}" cy="{y - 15}" r="11" fill="#ffd6b0"/>'
        for x, y in [(262, 372), (354, 398), (446, 398), (538, 372), (308, 322), (400, 334), (492, 322)]))
    # 角: 箱ずし
    art['kaku'] = svg(
        '<path d="M190 450 L290 330 L690 330 L590 450 Z" fill="#f18f6c"/>'
        '<path d="M250 450 L350 330 M350 450 L450 330 M450 450 L550 330" stroke="#fbc5ae" stroke-width="14"/>'
        f'<path d="M590 450 L690 330 L690 500 L590 620 Z" fill="#e9e1cb"/>'
        '<path d="M590 450 L690 330 L690 366 L590 486 Z" fill="#d9744f"/>'
        f'<rect x="190" y="450" width="400" height="170" fill="{RICE}" stroke="{RICE_LINE}" stroke-width="8"/>'
        '<rect x="190" y="450" width="400" height="36" fill="#e67f5c"/>'
        + grains([(260, 540, 20), (340, 580, -15), (430, 546, 10), (520, 584, -25)]))
    # 馬: うに
    art['uma'] = gunkan('<ellipse cx="400" cy="374" rx="190" ry="82" fill="#d98a1e"/>' + ''.join(
        f'<ellipse cx="{x}" cy="{y}" rx="92" ry="44" fill="#f3b33c" stroke="#d98a1e" stroke-width="6" '
        f'transform="rotate({r} {x} {y})"/>'
        f'<path d="M{x - 50} {y} H{x + 50}" stroke="#e09a26" stroke-width="7" stroke-dasharray="8 12" '
        f'transform="rotate({r} {x} {y})"/>'
        for x, y, r in [(310, 350, -14), (488, 352, 14), (400, 400, 0), (400, 318, 4)]))
    # 金: いなり
    art['kin'] = svg(
        '<path d="M176 580 Q140 420 226 322 Q400 262 574 322 Q660 420 624 580 Q400 636 176 580 Z" fill="#dc9a38"/>'
        '<path d="M176 580 Q168 520 178 470 Q400 560 622 470 Q632 520 624 580 Q400 636 176 580 Z" fill="#c9832a"/>'
        '<path d="M250 340 Q230 420 244 500 M400 300 Q392 410 400 520 M550 340 Q570 420 556 500" fill="none" '
        'stroke="#b36f1e" stroke-width="9" stroke-linecap="round"/>'
        '<path d="M262 318 Q400 268 538 318" fill="none" stroke="#f2bd60" stroke-width="12" stroke-linecap="round"/>')
    # 銀: しめさば
    saba = (FULL.format('#ecc9b6') + '<path d="M100 240 H700 V392 Q400 352 100 392 Z" fill="#8ea9bf"/>'
            + ''.join(f'<path d="M{x} 250 q26 30 0 60 q-26 30 0 62" fill="none" stroke="#35506a" stroke-width="14" '
                      'stroke-linecap="round"/>' for x in range(170, 660, 58))
            + '<path d="M190 316 Q400 284 610 316" fill="none" stroke="#e8f2f8" stroke-width="9" stroke-linecap="round" '
              'opacity="0.85"/>')
    art['gin'] = nigiri(saba)
    art['narigin'] = nigiri(saba, GOLD_LEAF)
    # 桂: えび
    ebi = (FULL.format('#fde2d2') + ''.join(
        f'<path d="M{x} 250 Q{x + 34} 370 {x} 500" fill="none" stroke="#ee6332" stroke-width="30"/>'
        for x in range(170, 640, 84)))
    tail = ('<path d="M650 400 L748 316 Q770 372 728 408 Q776 438 758 500 L650 452 Z" fill="#e9522a"/>'
            '<path d="M660 420 L744 372 M664 436 L748 462" stroke="#c13c18" stroke-width="7" stroke-linecap="round"/>')
    art['kei'] = nigiri(ebi, tail)
    art['narikei'] = nigiri(ebi, tail + GOLD_LEAF)
    # 香: お新香巻き
    shinko = ('<rect x="334" y="374" width="132" height="132" rx="22" fill="#f1bf24"/>'
              '<rect x="364" y="404" width="72" height="72" rx="14" fill="#f8dc6c"/>')
    art['kyou'] = maki(shinko)
    art['narikyou'] = maki(shinko).replace('</svg>', GOLD_LEAF_MAKI + '</svg>')
    # 歩: かっぱ巻き
    kappa = ('<circle cx="400" cy="440" r="70" fill="#5fae4a"/><circle cx="400" cy="440" r="50" fill="#bfe39a"/>'
             + ''.join(f'<ellipse cx="{400 + 26 * math.cos(math.radians(a)):.0f}" '
                       f'cy="{440 + 26 * math.sin(math.radians(a)):.0f}" rx="8" ry="5" fill="#f4f7d8"/>'
                       for a in range(0, 360, 60)))
    art['fu'] = maki(kappa)
    art['to'] = maki(kappa).replace('</svg>', GOLD_LEAF_MAKI + '</svg>')
    return art


# ---------------------------------------------------------------- 宇宙将棋
def sky(body):
    stars = ''.join(
        f'<circle cx="{(i * 197 + 61) % 800}" cy="{(i * 331 + 97) % 800}" r="{2 + i % 3}" fill="#ffffff" '
        f'opacity="{0.35 + (i % 4) * 0.15:.2f}"/>' for i in range(46))
    return svg(body, '<rect width="800" height="800" fill="#0e1738"/>'
               '<circle cx="400" cy="360" r="330" fill="#16245a" opacity="0.6"/>' + stars)


def star_path(cx, cy, ro, ri, n=5, rot=-90):
    pts = []
    for i in range(n * 2):
        r = ro if i % 2 == 0 else ri
        a = math.radians(rot + i * 180 / n)
        pts.append(f'{cx + r * math.cos(a):.1f} {cy + r * math.sin(a):.1f}')
    return 'M' + ' L'.join(pts) + ' Z'


def planet(r, base, body, cy=360):
    return (f'<clipPath id="p"><circle cx="400" cy="{cy}" r="{r}"/></clipPath>'
            f'<circle cx="400" cy="{cy}" r="{r}" fill="{base}"/><g clip-path="url(#p)">{body}'
            f'<circle cx="470" cy="{cy + 50}" r="{r * 1.25:.0f}" fill="none" stroke="#000000" stroke-width="{r * 0.55:.0f}" '
            f'opacity="0.16"/></g>')


def space():
    art = {}
    cy = 360
    # 王: 太陽
    rays = ''.join(
        f'<path d="M400 {cy - 290} L436 {cy - 196} L364 {cy - 196} Z" fill="#ff9a1c" transform="rotate({a} 400 {cy})"/>'
        for a in range(0, 360, 30))
    art['ou'] = sky(rays + f'<circle cx="400" cy="{cy}" r="192" fill="#ffbe2e"/>'
                    f'<circle cx="400" cy="{cy}" r="146" fill="#ffd85e"/>')
    # 玉: 地球
    land = ('<path d="M250 250 Q330 200 400 250 Q430 310 370 350 Q330 420 280 380 Q220 330 250 250 Z" fill="#4dbf6a"/>'
            '<path d="M470 330 Q560 300 590 380 Q570 470 500 500 Q450 450 470 330 Z" fill="#4dbf6a"/>'
            '<path d="M300 470 Q380 450 400 510 Q370 560 320 548 Z" fill="#4dbf6a"/>'
            '<ellipse cx="330" cy="300" rx="90" ry="20" fill="#ffffff" opacity="0.85"/>'
            '<ellipse cx="500" cy="440" rx="80" ry="18" fill="#ffffff" opacity="0.85"/>'
            '<ellipse cx="420" cy="200" rx="70" ry="16" fill="#ffffff" opacity="0.85"/>')
    art['gyoku'] = sky(planet(196, '#2a7de1', land))
    # 飛: 彗星
    art['hi'] = sky(
        '<path d="M318 250 Q300 560 400 760 Q500 560 482 250 Z" fill="#5db4ff" opacity="0.55"/>'
        '<path d="M352 250 Q346 500 400 680 Q454 500 448 250 Z" fill="#bfe4ff" opacity="0.85"/>'
        '<circle cx="400" cy="232" r="118" fill="#8fd0ff" opacity="0.4"/>'
        '<circle cx="400" cy="232" r="82" fill="#f3fbff"/>')
    # 竜: 渦巻銀河
    arms = ''
    for off in (0, 180):
        pts = []
        for i in range(60):
            t = i / 59 * 3.6 * math.pi / 2
            r = 30 + 46 * t
            a = t + math.radians(off)
            pts.append(f'{400 + r * math.cos(a):.0f} {cy + r * math.sin(a) * 0.5:.0f}')
        arms += (f'<path d="M{" L".join(pts)}" fill="none" stroke="#b6a4ff" stroke-width="34" stroke-linecap="round" '
                 'stroke-linejoin="round" opacity="0.85"/>'
                 f'<path d="M{" L".join(pts)}" fill="none" stroke="#f0eaff" stroke-width="10" stroke-linecap="round" '
                 'stroke-linejoin="round"/>')
    art['ryuu'] = sky(f'<g transform="rotate(-24 400 {cy})"><ellipse cx="400" cy="{cy}" rx="300" ry="150" '
                      f'fill="#5a45c8" opacity="0.45"/>{arms}<circle cx="400" cy="{cy}" r="66" fill="#ffe9a8" '
                      f'opacity="0.5"/><circle cx="400" cy="{cy}" r="40" fill="#fff6d8"/></g>')
    # 角: 流れ星
    art['kaku'] = sky(
        '<path d="M560 200 L170 610" stroke="#ffd84a" stroke-width="70" stroke-linecap="round" opacity="0.28"/>'
        '<path d="M560 200 L250 530" stroke="#ffe680" stroke-width="34" stroke-linecap="round" opacity="0.7"/>'
        '<path d="M560 200 L340 436" stroke="#fff6c8" stroke-width="14" stroke-linecap="round"/>'
        f'<path d="{star_path(566, 196, 112, 46, rot=-70)}" fill="#fff0a0" stroke="#ffc928" stroke-width="8" '
        'stroke-linejoin="round"/>')
    # 馬: 馬頭星雲
    cloud = ''.join(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{c}" opacity="{o}"/>' for x, y, r, c, o in [
        (300, 300, 220, '#8a2f7a', 0.6), (520, 330, 210, '#c2417a', 0.55), (400, 480, 240, '#e0608f', 0.5),
        (250, 520, 170, '#f08aa8', 0.45), (560, 520, 160, '#ff9db5', 0.45), (420, 250, 140, '#f6b0c8', 0.35)])
    horse = ('<path d="M292 800 Q276 590 338 468 Q300 476 262 500 Q226 522 200 498 Q176 468 204 428 '
             'Q262 344 322 270 Q318 204 352 150 Q384 190 386 236 Q486 258 540 356 Q600 470 590 800 Z" fill="#150f2c"/>'
             '<path d="M386 236 Q470 300 500 420 Q520 520 516 640" fill="none" stroke="#3a2a5c" stroke-width="14" '
             'stroke-linecap="round" stroke-dasharray="40 26"/>')
    art['uma'] = sky(cloud + horse + ''.join(
        f'<circle cx="{x}" cy="{y}" r="6" fill="#ffffff"/>' for x, y in [(150, 200), (640, 180), (680, 420), (120, 380)]))
    # 金: 金星
    venus = ('<path d="M150 260 Q400 200 650 280" fill="none" stroke="#f6e09a" stroke-width="44"/>'
             '<path d="M150 380 Q400 300 650 400" fill="none" stroke="#d8a53c" stroke-width="40"/>'
             '<path d="M150 470 Q400 420 650 500" fill="none" stroke="#f6e09a" stroke-width="34"/>')
    art['kin'] = sky(f'<circle cx="400" cy="{cy}" r="226" fill="#f3cf6a" opacity="0.22"/>' + planet(194, '#ecc45c', venus))
    # 銀: 三日月 / 成銀: 満月
    art['gin'] = sky(
        '<mask id="c"><rect width="800" height="800" fill="#ffffff"/><circle cx="492" cy="322" r="176" fill="#000000"/></mask>'
        f'<circle cx="400" cy="{cy}" r="200" fill="#e4e9f1" mask="url(#c)"/>'
        '<circle cx="262" cy="330" r="20" fill="#c3cad6" mask="url(#c)"/>'
        '<circle cx="300" cy="460" r="28" fill="#c3cad6" mask="url(#c)"/>'
        f'<path d="{star_path(560, 250, 44, 18, 4, 0)}" fill="#fff6c8"/>')
    art['narigin'] = sky(
        f'<circle cx="400" cy="{cy}" r="236" fill="#ffe27a" opacity="0.2"/>'
        f'<circle cx="400" cy="{cy}" r="198" fill="#f6d868"/>' + ''.join(
            f'<circle cx="{x}" cy="{y}" r="{r}" fill="#dcb84a"/>'
            for x, y, r in [(320, 290, 40), (470, 330, 26), (360, 440, 30), (490, 460, 44), (290, 400, 16)]))
    # 桂: 木星 / 成桂: 土星
    bands = ''.join(f'<rect x="150" y="{y}" width="500" height="{h}" fill="{c}"/>' for y, h, c in [
        (170, 50, '#c98f5e'), (250, 36, '#f3e0c6'), (310, 56, '#b9744a'), (400, 30, '#f3e0c6'),
        (450, 54, '#c98f5e'), (526, 40, '#a8683f')])
    art['kei'] = sky(planet(198, '#e3bb8c', bands + '<ellipse cx="478" cy="420" rx="56" ry="32" fill="#c8482e"/>'))
    sbands = ''.join(f'<rect x="200" y="{y}" width="400" height="{h}" fill="{c}"/>' for y, h, c in [
        (250, 34, '#d2a65a'), (316, 26, '#f5e3ae'), (372, 40, '#c99548'), (440, 30, '#f5e3ae')])
    art['narikei'] = sky(
        f'<g transform="rotate(-20 400 {cy})">'
        f'<ellipse cx="400" cy="{cy}" rx="300" ry="86" fill="none" stroke="#f1dfae" stroke-width="40"/>'
        f'<ellipse cx="400" cy="{cy}" rx="300" ry="86" fill="none" stroke="#b58c48" stroke-width="6"/>'
        + planet(150, '#e8c77e', sbands, cy) +
        f'<path d="M100 {cy} A300 86 0 0 0 700 {cy}" fill="none" stroke="#f1dfae" stroke-width="40"/>'
        f'<path d="M100 {cy} A300 86 0 0 0 700 {cy}" fill="none" stroke="#b58c48" stroke-width="6"/></g>')
    # 香: ロケット / 成香: 人工衛星
    rocket = (
        '<path d="M330 520 Q400 760 470 520 Z" fill="#ff9a1c"/><path d="M362 520 Q400 660 438 520 Z" fill="#ffe27a"/>'
        + mirror('<path d="M304 400 L206 560 L304 532 Z" fill="#e5483a"/>') +
        '<path d="M400 90 Q506 200 506 420 L506 530 L294 530 L294 420 Q294 200 400 90 Z" fill="#f1f4f8"/>'
        '<path d="M400 90 Q462 154 490 256 L310 256 Q338 154 400 90 Z" fill="#e5483a"/>'
        '<circle cx="400" cy="356" r="54" fill="#64b9ee" stroke="#b9c3d0" stroke-width="14"/>'
        '<rect x="294" y="486" width="212" height="44" fill="#b9c3d0"/>')
    art['kyou'] = sky(rocket)
    panel = ('<rect x="96" y="300" width="204" height="120" fill="#2c6fd6" stroke="#9fc4ff" stroke-width="8"/>'
             '<path d="M164 300 V420 M232 300 V420 M96 360 H300" stroke="#9fc4ff" stroke-width="6"/>'
             '<rect x="300" y="348" width="44" height="24" fill="#c9d1dc"/>')
    art['narikyou'] = sky(
        f'<ellipse cx="400" cy="{cy}" rx="350" ry="150" fill="none" stroke="#9db2e8" stroke-width="8" '
        f'stroke-dasharray="26 22" opacity="0.7" transform="rotate(-18 400 {cy})"/>'
        f'<g transform="rotate(-18 400 {cy})">' + mirror(panel) +
        '<rect x="336" y="280" width="128" height="160" rx="14" fill="#e3e8ef" stroke="#aab4c2" stroke-width="8"/>'
        '<rect x="360" y="306" width="80" height="50" rx="6" fill="#f4c430"/>'
        '<path d="M400 280 V214" stroke="#c9d1dc" stroke-width="12"/>'
        '<path d="M340 214 Q400 150 460 214 Z" fill="#e3e8ef" stroke="#aab4c2" stroke-width="8"/>'
        '<circle cx="400" cy="398" r="14" fill="#e5483a"/></g>')
    # 歩: 星 / と: 一等星
    art['fu'] = sky(f'<path d="{star_path(400, cy, 150, 64)}" fill="#ffd84a" stroke="#e0a81c" stroke-width="10" '
                    'stroke-linejoin="round"/>')
    art['to'] = sky(
        f'<circle cx="400" cy="{cy}" r="250" fill="#ffe27a" opacity="0.16"/>'
        f'<circle cx="400" cy="{cy}" r="190" fill="#ffe27a" opacity="0.22"/>'
        f'<path d="{star_path(400, cy, 300, 30, 4, 0)}" fill="#fff6c8"/>'
        f'<path d="{star_path(400, cy, 190, 34, 4, 45)}" fill="#fff6c8" opacity="0.8"/>'
        f'<path d="{star_path(400, cy, 170, 72)}" fill="#ffd84a" stroke="#fff6c8" stroke-width="10" '
        'stroke-linejoin="round"/>')
    return art


# ---------------------------------------------------------------- 動き方ガイド駒
STEP = '#1b4a8f'
SLIDE = '#c81e2b'
JUMP = '#1f7a3d'


def arrow(dx, dy, kind):
    n = math.hypot(dx, dy)
    ux, uy = dx / n, dy / n
    px, py = -uy, ux
    diag = dx != 0 and dy != 0
    if kind == 'step':
        r0, r1, w, head, color = 84, (300 if diag else 232), 34, 62, STEP
    elif kind == 'slide':
        r0, r1, w, head, color = 84, (520 if diag else 386), 40, 70, SLIDE
    else:
        r0, r1, w, head, color = 96, n, 28, 62, JUMP
    x0, y0 = 400 + ux * r0, 400 + uy * r0
    tx, ty = 400 + ux * r1, 400 + uy * r1
    bx, by = tx - ux * head * 1.25, ty - uy * head * 1.25
    dash = ' stroke-dasharray="34 26"' if kind == 'jump' else ''
    s = (f'<path d="M{x0:.0f} {y0:.0f} L{bx:.0f} {by:.0f}" stroke="{color}" stroke-width="{w}"{dash}/>'
         f'<path d="M{tx:.0f} {ty:.0f} L{bx + px * head:.0f} {by + py * head:.0f} '
         f'L{bx - px * head:.0f} {by - py * head:.0f} Z" fill="{color}"/>')
    if kind == 'slide':
        cx, cy = bx - ux * head * 0.95, by - uy * head * 0.95
        s += (f'<path d="M{cx + ux * head * 1.25:.0f} {cy + uy * head * 1.25:.0f} L{cx + px * head:.0f} '
              f'{cy + py * head:.0f} L{cx - px * head:.0f} {cy - py * head:.0f} Z" fill="{color}" '
              f'stroke="#ffffff" stroke-width="8" stroke-linejoin="round"/>')
    return s


ORTH = [(0, -1), (1, 0), (0, 1), (-1, 0)]
DIAG = [(1, -1), (1, 1), (-1, 1), (-1, -1)]
GOLD = [(0, -1), (1, -1), (-1, -1), (1, 0), (-1, 0), (0, 1)]
MOVES = {
    'fu': [((0, -1), 'step')],
    'kyou': [((0, -1), 'slide')],
    'kei': [((-170, -340), 'jump'), ((170, -340), 'jump')],
    'gin': [(d, 'step') for d in [(0, -1), (1, -1), (-1, -1), (1, 1), (-1, 1)]],
    'kin': [(d, 'step') for d in GOLD],
    'kaku': [(d, 'slide') for d in DIAG],
    'hi': [(d, 'slide') for d in ORTH],
    'ou': [(d, 'step') for d in ORTH + DIAG],
    'uma': [(d, 'slide') for d in DIAG] + [(d, 'step') for d in ORTH],
    'ryuu': [(d, 'slide') for d in ORTH] + [(d, 'step') for d in DIAG],
}
MOVES['gyoku'] = MOVES['ou']
for p in ('to', 'narikyou', 'narikei', 'narigin'):
    MOVES[p] = MOVES['kin']


def guide():
    art = {}
    for p in PIECES:
        body = ''.join(arrow(dx, dy, kind) for (dx, dy), kind in MOVES[p])
        body += '<circle cx="400" cy="400" r="62" fill="#2a2420"/><circle cx="400" cy="400" r="30" fill="#f6ecd2"/>'
        if p == 'kei':
            body = f'<g transform="translate(0,150)">{body}</g>'
        elif p in ('fu', 'kyou'):
            body = f'<g transform="translate(0,130)">{body}</g>'
        art[p] = svg(body)
    return art


# ---------------------------------------------------------------- 書き出し
# 駒セットの指定。木肌は「オリジナル駒を制作」の木肌のプリセット、fit・scale・offx・offy・label・labelSize・upright は
# 「画像の駒」タブの配置（敷き方・大きさ・位置・文字の場所と大きさ・後手で絵を正立させるか）
SETS = [
    dict(id='picture_sushi', art=sushi, over={'kei': {'offx': -5}, 'narikei': {'offx': -5}},
         surface='wood_pale', font='bundled',
         defaults=dict(fit='surface', scale=142, offy=3, label='top', labelSize=100, upright=True)),
    dict(id='picture_space', art=space,
         surface='deep_navy', font='bundled', ink='#fdf6e0', promoted='#ff6a45',
         defaults=dict(fit='cover', scale=100, label='bottom', labelSize=100, upright=False)),
    dict(id='picture_moves', art=guide,
         surface='tint_linen', fontFamily='Noto Serif CJK JP',
         defaults=dict(fit='surface', scale=124, label='bottom', labelSize=110, upright=False)),
]


def main():
    parser = argparse.ArgumentParser(description='同梱の絵の駒（picture_*）を作り直す')
    parser.add_argument('--output', required=True, type=Path, help='駒の SVG を書き出すフォルダ')
    parser.add_argument('--tool', type=Path, default=REPO / 'build/tests/generate_picture_pieces',
                        help='tests/generate_picture_pieces をビルドした実行ファイル')
    parser.add_argument('--art', type=Path, help='駒ごとの絵（SVG・PNG）を残すフォルダ（省くと一時フォルダ）')
    args = parser.parse_args()
    if not args.tool.is_file():
        sys.exit(f'道具がありません: {args.tool}（ninja -C build generate_picture_pieces でビルドする）')

    with tempfile.TemporaryDirectory() as scratch:
        art_root = args.art or Path(scratch)
        specs = []
        for conf in SETS:
            art_dir = art_root / conf['id']
            art_dir.mkdir(parents=True, exist_ok=True)
            images = {}
            drawn = conf['art']()
            for piece in PIECES:
                (art_dir / f'{piece}.svg').write_text(drawn[piece], encoding='utf-8')
                subprocess.run(['rsvg-convert', '-w', '800', '-h', '800', '-o', str(art_dir / f'{piece}.png'),
                                str(art_dir / f'{piece}.svg')], check=True)
                images[piece] = dict({'path': str(art_dir / f'{piece}.png')}, **conf.get('over', {}).get(piece, {}))
            spec = {key: value for key, value in conf.items() if key not in ('art', 'over')}
            specs.append(dict(spec, images=images))
        spec_path = art_root / 'picture_pieces.json'
        spec_path.write_text(json.dumps(specs, ensure_ascii=False, indent=1), encoding='utf-8')
        args.output.mkdir(parents=True, exist_ok=True)
        subprocess.run([str(args.tool), str(REPO / 'resources/images/pieces'), str(spec_path), str(args.output)],
                       check=True)


if __name__ == '__main__':
    main()
