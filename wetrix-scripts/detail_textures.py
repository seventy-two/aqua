#!/usr/bin/env python3
"""Make 4096x4096 replacements for the big scenery textures (the playfield ground and the sky), with real detail
rather than only an upscale.

    wetrix-scripts/detail_textures.py <dumps dir> <out dir> <jobs.json>

jobs.json is a list of {"name": "<dump>.png", "mode": "land" | "stars" | "smooth", "prompt": "..."}:

  land    The ground is one texture stretched once over the board, so at 4K each texel of a 256 texture covers
          about eight pixels. Krea img2img (the G: ComfyUI) adds detail in two passes: the whole picture at 1024,
          then RTX 2x and overlapping 1024 tiles at 2048, then RTX 2x to 4096. After each pass the original's
          broad colour is put back (only fine detail is new), so the layout, veins and edges stay the game's.
  stars   Space skies. The sky is built from panels whose texture coordinates do not meet at the edges; the
          original's smooth gas hides the break, sharp detail shows it. So the gas stays smooth (RTX 4x of a 3x3
          tiling, middle kept, then resized to 4096) and the detail is a procedural star field that wraps.
  smooth  Other skies (clouds, sunsets): the same smooth base with a very light, wrapping grain.

Alpha is the original's, resized. ComfyUI must be running on 127.0.0.1:8188 (started with
--disable-auto-launch, so no browser opens); it is reached from WSL with curl.exe. Dumps and outputs are the
game's art: keep them under local/, never commit them.
"""
from __future__ import annotations

import argparse
import json
import pathlib
import subprocess
import tempfile
import time
import uuid

import numpy as np
from PIL import Image, ImageFilter

API = "http://127.0.0.1:8188"
SIZE = 4096


def curl(*args: str, data: bytes | None = None) -> bytes:
    return subprocess.run(["curl.exe", "-s", "-m", "300", *args], input=data, check=True,
                          stdout=subprocess.PIPE).stdout


def win_path(path: pathlib.Path) -> str:
    return subprocess.run(["wslpath", "-w", str(path)], check=True, text=True,
                          stdout=subprocess.PIPE).stdout.strip()


def run(graph: dict, out_node: str, scratch: str, key: str) -> Image.Image:
    body = json.dumps({"prompt": graph, "client_id": str(uuid.uuid4())}).encode()
    res = json.loads(curl("-H", "Content-Type: application/json", "--data-binary", "@-", f"{API}/prompt", data=body))
    if "prompt_id" not in res:
        raise SystemExit(json.dumps(res)[:2000])
    pid = res["prompt_id"]
    for _ in range(2400):
        hist = json.loads(curl(f"{API}/history/{pid}"))
        if pid in hist:
            if hist[pid].get("status", {}).get("status_str") == "error":
                raise SystemExit(json.dumps(hist[pid]["status"])[:3000])
            if hist[pid].get("outputs"):
                info = hist[pid]["outputs"][out_node]["images"][0]
                break
        time.sleep(0.5)
    else:
        raise SystemExit(f"{key}: ComfyUI did not finish")
    out = pathlib.Path(scratch) / f"{key}-out.png"
    out.write_bytes(curl(f"{API}/view?filename={info['filename']}&subfolder={info['subfolder']}&type=output"))
    return Image.open(out).convert("RGB").copy()


def upload(image: Image.Image, scratch: str, key: str) -> str:
    path = pathlib.Path(scratch) / f"{key}.png"
    image.save(path)
    return json.loads(curl("-F", f"image=@{win_path(path)}", "-F", "overwrite=true", f"{API}/upload/image"))["name"]


def krea(image: Image.Image, prompt: str, denoise: float, seed: int, scratch: str, key: str) -> Image.Image:
    """Krea 2 turbo img2img, the settings of the owner's 'Krea - i2i' workflow (8 steps, euler/beta, shift 3.99)."""
    graph = {
        "1": {"class_type": "UNETLoader", "inputs": {"unet_name": "krea2_turbo_nvfp4.safetensors", "weight_dtype": "default"}},
        "2": {"class_type": "CLIPLoader", "inputs": {"clip_name": "qwen3vl_4b_fp8_scaled.safetensors", "type": "krea2", "device": "default"}},
        "3": {"class_type": "VAELoader", "inputs": {"vae_name": "qwen_image_vae.safetensors"}},
        "4": {"class_type": "ModelSamplingAuraFlow", "inputs": {"model": ["1", 0], "shift": 3.99}},
        "5": {"class_type": "CLIPTextEncode", "inputs": {"clip": ["2", 0], "text": prompt}},
        "6": {"class_type": "ConditioningZeroOut", "inputs": {"conditioning": ["5", 0]}},
        "7": {"class_type": "LoadImage", "inputs": {"image": upload(image, scratch, key)}},
        "8": {"class_type": "VAEEncode", "inputs": {"pixels": ["7", 0], "vae": ["3", 0]}},
        "9": {"class_type": "KSampler", "inputs": {"model": ["4", 0], "positive": ["5", 0], "negative": ["6", 0],
              "latent_image": ["8", 0], "seed": seed, "steps": 8, "cfg": 1.0, "sampler_name": "euler",
              "scheduler": "beta", "denoise": denoise}},
        "10": {"class_type": "VAEDecode", "inputs": {"samples": ["9", 0], "vae": ["3", 0]}},
        "11": {"class_type": "SaveImage", "inputs": {"images": ["10", 0], "filename_prefix": f"wetrix-detail/{key}"}},
    }
    out = run(graph, "11", scratch, key)
    return out if out.size == image.size else out.resize(image.size, Image.LANCZOS)


def rtx(image: Image.Image, scale: float, scratch: str, key: str) -> Image.Image:
    graph = {
        "1": {"class_type": "LoadImage", "inputs": {"image": upload(image, scratch, key)}},
        "2": {"class_type": "RTXVideoSuperResolution", "inputs": {"images": ["1", 0], "resize_type": "scale by multiplier",
              "resize_type.scale": scale, "quality": "ULTRA"}},
        "3": {"class_type": "SaveImage", "inputs": {"images": ["2", 0], "filename_prefix": f"wetrix-detail/{key}"}},
    }
    return run(graph, "3", scratch, key)


def wrap_blur(a: np.ndarray, radius: float) -> np.ndarray:
    """Gaussian blur that wraps round the edges (blur a 3x3 tiling, keep the middle)."""
    h, w = a.shape[:2]
    big = Image.fromarray(np.clip(np.tile(a, (3, 3, 1)), 0, 255).astype(np.uint8))
    return np.asarray(big.filter(ImageFilter.GaussianBlur(radius))).astype(np.float32)[h:2 * h, w:2 * w]


def keep_colour(detail: np.ndarray, base: np.ndarray, radius: float) -> np.ndarray:
    """Fine detail from `detail`, everything broader than `radius` from `base`."""
    return detail - wrap_blur(detail, radius) + wrap_blur(base, radius)


def tiled(image: Image.Image, prompt: str, denoise: float, seed: int, scratch: str, key: str,
          tile: int = 1024, overlap: int = 256) -> np.ndarray:
    """Krea img2img over overlapping tiles, feathered together (mirrored at the edges)."""
    a = np.asarray(image).astype(np.float32)
    h, w = a.shape[:2]
    big = np.pad(a, ((overlap, overlap), (overlap, overlap), (0, 0)), mode="reflect")
    H, W = big.shape[:2]
    acc = np.zeros_like(big)
    wsum = np.zeros((H, W, 1), np.float32)
    step = tile - overlap
    ys = list(range(0, H - tile + 1, step))
    xs = list(range(0, W - tile + 1, step))
    ys += [H - tile] if ys[-1] != H - tile else []
    xs += [W - tile] if xs[-1] != W - tile else []
    ramp = np.clip(np.minimum(np.arange(tile) + 1, tile - np.arange(tile)).astype(np.float32) / overlap, 0, 1)
    feather = (ramp[None, :] * ramp[:, None])[..., None] + 1e-4
    k = 0
    for y in ys:
        for x in xs:
            part = Image.fromarray(np.clip(big[y:y + tile, x:x + tile], 0, 255).astype(np.uint8))
            out = krea(part, prompt, denoise, seed + 100 + k, scratch, f"{key}-t{k}")
            acc[y:y + tile, x:x + tile] += np.asarray(out).astype(np.float32) * feather
            wsum[y:y + tile, x:x + tile] += feather
            k += 1
    return (acc / wsum)[overlap:overlap + h, overlap:overlap + w]


def land(src: Image.Image, prompt: str, scratch: str, key: str, seed: int = 7) -> Image.Image:
    base = rtx(src, 1024 / src.width, scratch, key + "-base") if src.width < 1024 else src.resize((1024, 1024), Image.LANCZOS)
    first = krea(base, prompt, 0.3, seed, scratch, key + "-p1")
    first = keep_colour(np.asarray(first).astype(np.float32), np.asarray(base).astype(np.float32), 6)
    mid = rtx(Image.fromarray(np.clip(first, 0, 255).astype(np.uint8)), 2, scratch, key + "-up1")
    second = tiled(mid, prompt, 0.4, seed, scratch, key)
    second = keep_colour(second, np.asarray(mid).astype(np.float32), 12)
    return rtx(Image.fromarray(np.clip(second, 0, 255).astype(np.uint8)), SIZE / 2048, scratch, key + "-up2")


def smooth_base(src: Image.Image, scratch: str, key: str) -> Image.Image:
    """RTX 4x of a 3x3 tiling, middle kept (so it still wraps), resized to SIZE."""
    w, h = src.size
    work = Image.new("RGB", (w * 3, h * 3))
    for ty in range(3):
        for tx in range(3):
            work.paste(src, (tx * w, ty * h))
    up = rtx(work, 4, scratch, key + "-smooth")
    uw, uh = up.width // 3, up.height // 3
    return up.crop((uw, uh, 2 * uw, 2 * uh)).resize((SIZE, SIZE), Image.LANCZOS)


def wrap_noise(rng: np.random.Generator, n: int, cell: int) -> np.ndarray:
    q = n // cell
    noise = rng.random((q, q)).astype(np.float32)
    big = Image.fromarray((np.tile(noise, (3, 3)) * 255).astype(np.uint8)).resize((3 * n, 3 * n), Image.BICUBIC)
    return np.asarray(big).astype(np.float32)[n:2 * n, n:2 * n] / 255


def stars(base: Image.Image, seed: int) -> Image.Image:
    """Screen a wrapping star field (mostly faint, a few bright with a halo) and faint dust over the base."""
    b = np.asarray(base).astype(np.float32) / 255
    n = b.shape[0]
    rng = np.random.default_rng(seed)
    light = np.zeros_like(b)

    def splat(x: int, y: int, r: float, col: np.ndarray, amp: float) -> None:
        k = int(np.ceil(r * 3)) + 1
        d = np.arange(-k, k + 1)
        g = np.exp(-(d[None, :] ** 2 + d[:, None] ** 2) / (2 * r * r)) * amp
        light[np.ix_((y + d) % n, (x + d) % n)] += g[..., None] * col

    cols = np.array([[1.0, 0.85, 1.0], [1.0, 0.55, 0.9], [0.85, 0.8, 1.0], [1.0, 1.0, 1.0], [0.75, 0.7, 1.0]])
    for _ in range(9000):
        x, y = rng.integers(0, n, 2)
        m = rng.random() ** 3
        splat(x, y, 0.7 + 1.6 * m, cols[rng.integers(0, len(cols))], 0.25 + 0.9 * m)
    for _ in range(60):
        x, y = rng.integers(0, n, 2)
        c = cols[rng.integers(0, len(cols))]
        splat(x, y, 2.2, c, 1.0)
        splat(x, y, 9, c, 0.12)
    out = b * (0.94 + 0.12 * wrap_noise(rng, n, 4)[..., None])
    out = 1 - (1 - out) * (1 - np.clip(light, 0, 1))
    return Image.fromarray((np.clip(out, 0, 1) * 255).astype(np.uint8))


def grain(base: Image.Image, seed: int) -> Image.Image:
    b = np.asarray(base).astype(np.float32)
    rng = np.random.default_rng(seed)
    out = b * (0.97 + 0.06 * wrap_noise(rng, b.shape[0], 2)[..., None])
    return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("dumps", type=pathlib.Path)
    ap.add_argument("out", type=pathlib.Path)
    ap.add_argument("jobs", type=pathlib.Path)
    ap.add_argument("--only", nargs="*", help="names to do (default: every job whose output is missing)")
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    for job in json.loads(args.jobs.read_text()):
        name = job["name"]
        if args.only and name not in args.only:
            continue
        if not args.only and (args.out / name).exists():
            continue
        start = time.time()
        src = Image.open(args.dumps / name).convert("RGBA")
        key = pathlib.Path(name).stem[:24]
        with tempfile.TemporaryDirectory() as scratch:
            rgb = src.convert("RGB")
            if job["mode"] == "land":
                result = land(rgb, job["prompt"], scratch, key)
            elif job["mode"] == "stars":
                result = stars(smooth_base(rgb, scratch, key), seed=1)
            elif job["mode"] == "smooth":
                result = grain(smooth_base(rgb, scratch, key), seed=1)
            else:
                raise SystemExit(f"{name}: unknown mode {job['mode']}")
        alpha = src.getchannel("A")
        if alpha.getextrema()[0] < alpha.getextrema()[1]:
            top = alpha.getextrema()[1]
            result.putalpha(alpha.resize(result.size, Image.LANCZOS).point(lambda a: min(a, top)))
        else:
            result.putalpha(Image.new("L", result.size, alpha.getextrema()[0]))
        result.save(args.out / name)
        print(f"{name}: {job['mode']} {src.size} -> {result.size} in {time.time() - start:.0f} s", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
