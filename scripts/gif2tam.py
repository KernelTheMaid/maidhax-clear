#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
gif2tam.py — конвертер .gif -> png-кадры в формате модуля Tamagotchi (maidhax).

Формат модуля: папка тамагочи, внутри кадры doom-like именованием
<anim><N>.png (idle1.png, idle2.png, ..., walk1.png, ...) и info.json.

Каждый входной .gif = одна анимация; имя анимации берётся из имени файла
(idle.gif -> idle1.png, idle2.png...), либо задаётся --anim (только для
одного входного файла).

fps берётся из длительностей кадров gif; пишется в info.json -> anims.<имя>.fps.
info.json не затирается: существующие поля сохраняются, недостающие добавляются.

Зависимости: Pillow  (pip install Pillow)

Примеры:
  python3 scripts/gif2tam.py idle.gif                          # out = ./idle_tam/
  python3 scripts/gif2tam.py idle.gif walk.gif -o Barsik       # две анимации
  python3 scripts/gif2tam.py cat.gif --anim idle --name Barsik --height 128
  python3 scripts/gif2tam.py idle.gif --scale 0.5 --fps 10     # ручной fps
"""

import argparse
import json
import os
import sys

try:
    from PIL import Image, ImageSequence
except ImportError:
    sys.exit("Нужен Pillow: pip install Pillow")


def parse_args():
    p = argparse.ArgumentParser(
        description="Конвертер .gif -> png-кадры для модуля Tamagotchi (maidhax)")
    p.add_argument("gifs", nargs="+", help="входные .gif (каждый = одна анимация)")
    p.add_argument("-o", "--out", default=None,
                   help="папка тамагочи (по умолчанию <имя_первого_gif>_tam)")
    p.add_argument("--anim", default=None,
                   help="имя анимации (только при одном gif; по умолчанию — имя файла)")
    p.add_argument("--name", default=None, help="имя тамагочи для info.json")
    p.add_argument("--height", type=float, default=96.0,
                   help="высота спрайта на экране, px (по умолчанию 96)")
    p.add_argument("--fps", type=float, default=None,
                   help="fps анимации (по умолчанию — из длительностей кадров gif)")
    p.add_argument("--scale", type=float, default=1.0,
                   help="масштаб кадров при конвертации (по умолчанию 1.0)")
    p.add_argument("--static", action="store_true",
                   help="прописать \"static\": true в info.json")
    return p.parse_args()


def gif_fps(img, forced):
    if forced:
        return forced
    durs = []
    for frame in ImageSequence.Iterator(img):
        d = frame.info.get("duration", 0)
        if d and d > 0:
            durs.append(d)
    if not durs:
        return 6.0
    return round(1000.0 / (sum(durs) / len(durs)), 2)


def convert_gif(path, outdir, anim_name, scale):
    img = Image.open(path)
    if getattr(img, "n_frames", 1) < 2:
        print(f"  [!] предупреждение: {path} — не анимированный (1 кадр)")

    frames = []
    for i, frame in enumerate(ImageSequence.Iterator(img), start=1):
        f = frame.convert("RGBA")
        if scale != 1.0:
            f = f.resize((max(1, int(f.width * scale)),
                          max(1, int(f.height * scale))), Image.LANCZOS)
        out = os.path.join(outdir, f"{anim_name}{i}.png")
        f.save(out)
        frames.append(out)
    return frames, gif_fps(img, ARGS.fps)


def merge_info(outdir, name, height, anim_fps):
    info_path = os.path.join(outdir, "info.json")
    info = {}
    if os.path.exists(info_path):
        with open(info_path, encoding="utf-8") as f:
            info = json.load(f)

    info.setdefault("name", name)
    info.setdefault("height", height)
    info.setdefault("messages", [])
    if ARGS.static:
        info["static"] = True

    anims = info.setdefault("anims", {})
    for anim, fps in anim_fps.items():
        entry = anims.get(anim)
        if not isinstance(entry, dict):
            entry = {}
        if fps is not None and "fps" not in entry:
            entry["fps"] = fps
        anims[anim] = entry

    with open(info_path, "w", encoding="utf-8") as f:
        json.dump(info, f, ensure_ascii=False, indent=2)
    return info_path


def main():
    global ARGS
    ARGS = parse_args()

    if ARGS.anim and len(ARGS.gifs) > 1:
        sys.exit("--anim работает только с одним входным gif")

    outdir = ARGS.out or (os.path.splitext(
        os.path.basename(ARGS.gifs[0]))[0] + "_tam")
    os.makedirs(outdir, exist_ok=True)

    anim_fps = {}
    for gif in ARGS.gifs:
        if not os.path.isfile(gif):
            sys.exit(f"не найден файл: {gif}")
        anim = ARGS.anim or os.path.splitext(os.path.basename(gif))[0]
        if not anim or any(c in anim for c in "/\\"):
            sys.exit(f"кривое имя анимации: '{anim}'")

        frames, fps = convert_gif(gif, outdir, anim, ARGS.scale)
        anim_fps[anim] = fps
        print(f"[+] {gif} -> {len(frames)} кадров: "
              f"{anim}1.png ... {anim}{len(frames)}.png (fps={fps})")

    info_path = merge_info(outdir, ARGS.name or os.path.basename(outdir),
                           ARGS.height, anim_fps)
    print(f"[+] info.json: {info_path}")
    print(f"Готово. Папку '{outdir}' кинь в "
          f"Android/data/com.catsbit.sandbox3d/files/tamagochi/")


if __name__ == "__main__":
    main()
