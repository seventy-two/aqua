#!/usr/bin/env python3
"""Upscale dumped game textures with ComfyUI's RTX Video Super Resolution node and write them as PCSX2
texture replacements.

    wetrix-scripts/upscale_textures.py <dumps dir> <replacements dir> <name.png>... [--scale 4]

Dumps come from a run with RRV_PCSX2_GS_TEXTURES_DIR=<dir> RRV_PCSX2_GS_TEXTURE_SERIAL=SLUS-20162
RRV_PCSX2_GS_DUMP_TEXTURES=1 (<dir>/SLUS-20162/dumps); replacements are read from
<dir>/SLUS-20162/replacements with RRV_PCSX2_GS_LOAD_TEXTURES=1. Both stay under local/ (never
commit them: they are the game's art).

ComfyUI must already be running on 127.0.0.1:8188 (the G: install, started with
--disable-auto-launch so no browser opens), reached from WSL with curl.exe. RTX VSR works on RGB, so
each texture goes through twice: its colour (with the colour of fully transparent pixels filled in
from their neighbours, so edges get no dark halo) and its alpha as a grey image; the two are joined
again at the larger size.
"""
from __future__ import annotations

import argparse
import json
import pathlib
import subprocess
import tempfile
import time
import uuid

from PIL import Image, ImageFilter

API = "http://127.0.0.1:8188"


def curl(*args: str, data: bytes | None = None) -> bytes:
    return subprocess.run(["curl.exe", "-s", "-m", "120", *args], input=data, check=True,
                          stdout=subprocess.PIPE).stdout


def win_path(path: pathlib.Path) -> str:
    return subprocess.run(["wslpath", "-w", str(path)], check=True, text=True,
                          stdout=subprocess.PIPE).stdout.strip()


def bleed(image: Image.Image) -> Image.Image:
    """RGB of an RGBA image, with fully transparent pixels coloured from their nearest opaque area."""
    rgb = image.convert("RGB")
    alpha = image.getchannel("A")
    if alpha.getextrema()[0] > 0:
        return rgb
    known = alpha.point(lambda a: 255 if a > 0 else 0)
    filled = rgb.copy()
    for radius in (1, 2, 4, 8, 16, 32, 64):
        blurred = filled.filter(ImageFilter.BoxBlur(radius))
        weight = known.filter(ImageFilter.BoxBlur(radius))
        # Average colour of the known pixels in the window: blurred(rgb*mask) / blurred(mask).
        masked = Image.composite(filled, Image.new("RGB", filled.size), known).filter(ImageFilter.BoxBlur(radius))
        px, wpx, kpx, fpx = masked.load(), weight.load(), known.load(), filled.load()
        grown = known.copy()
        gpx = grown.load()
        for y in range(filled.height):
            for x in range(filled.width):
                if kpx[x, y] == 0 and wpx[x, y] > 0:
                    w = wpx[x, y] / 255.0
                    r, g, b = px[x, y]
                    fpx[x, y] = (min(255, int(r / w)), min(255, int(g / w)), min(255, int(b / w)))
                    gpx[x, y] = 255
        known = grown
        del blurred
        if known.getextrema()[0] == 255:
            break
    return filled


def upscale(rgb: Image.Image, scale: float, key: str) -> Image.Image:
    with tempfile.TemporaryDirectory() as scratch:
        src = pathlib.Path(scratch) / f"{key}.png"
        rgb.save(src)
        up = json.loads(curl("-F", f"image=@{win_path(src)}", "-F", "overwrite=true", f"{API}/upload/image"))
        prompt = {
            "1": {"class_type": "LoadImage", "inputs": {"image": up["name"]}},
            "2": {"class_type": "RTXVideoSuperResolution",
                  "inputs": {"images": ["1", 0], "resize_type": "scale by multiplier",
                             "resize_type.scale": scale, "quality": "ULTRA"}},
            "3": {"class_type": "SaveImage", "inputs": {"images": ["2", 0], "filename_prefix": f"wetrix-rtx/{key}"}},
        }
        body = json.dumps({"prompt": prompt, "client_id": str(uuid.uuid4())}).encode()
        res = json.loads(curl("-H", "Content-Type: application/json", "--data-binary", "@-", f"{API}/prompt", data=body))
        pid = res["prompt_id"]
        for _ in range(600):
            hist = json.loads(curl(f"{API}/history/{pid}"))
            if pid in hist and hist[pid].get("outputs"):
                info = hist[pid]["outputs"]["3"]["images"][0]
                break
            time.sleep(0.5)
        else:
            raise SystemExit(f"{key}: ComfyUI did not finish")
        out = pathlib.Path(scratch) / f"{key}-out.png"
        out.write_bytes(curl(f"{API}/view?filename={info['filename']}&subfolder={info['subfolder']}&type=output"))
        return Image.open(out).convert("RGB").copy()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("dumps", type=pathlib.Path)
    ap.add_argument("replacements", type=pathlib.Path)
    ap.add_argument("names", nargs="+")
    ap.add_argument("--scale", type=float, default=4.0)
    ap.add_argument("--tile", action="store_true",
                    help="repeating textures (the playfield ground): upscale a 3x3 tiling and keep the middle, so "
                         "the edges still meet without a seam")
    args = ap.parse_args()
    args.replacements.mkdir(parents=True, exist_ok=True)
    for name in args.names:
        image = Image.open(args.dumps / name).convert("RGBA")
        key = pathlib.Path(name).stem
        work = image
        if args.tile:
            work = Image.new("RGBA", (image.width * 3, image.height * 3))
            for ty in range(3):
                for tx in range(3):
                    work.paste(image, (tx * image.width, ty * image.height))
        colour = upscale(bleed(work), args.scale, key + "-rgb")
        alpha = upscale(work.getchannel("A").convert("RGB"), args.scale, key + "-a").convert("L")
        if args.tile:
            w, h = colour.width // 3, colour.height // 3
            colour = colour.crop((w, h, 2 * w, 2 * h))
            aw, ah = alpha.width // 3, alpha.height // 3
            alpha = alpha.crop((aw, ah, 2 * aw, 2 * ah))
        alpha = alpha.resize(colour.size, Image.LANCZOS) if alpha.size != colour.size else alpha
        # PS2 alpha runs 0..128 (128 = opaque) and the GS blends with it doubled above that; RTX sharpening
        # overshoots, so no texel may end up more opaque than the original's most opaque one.
        top = image.getchannel("A").getextrema()[1]
        alpha = alpha.point(lambda a: min(a, top))
        result = colour.copy()
        result.putalpha(alpha)
        result.save(args.replacements / name)
        print(f"{name}: {image.size} -> {result.size}", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
