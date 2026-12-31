#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""离线生成 33866 的静音试色演示和同帧对照图。需要 C++17、Pillow 10.1+、FFmpeg、ffprobe。"""
import argparse
from bisect import bisect_right
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
FF = ["ffmpeg", "-nostdin", "-hide_banner", "-loglevel", "error"]
COLORS = [(0, "蓝焰"), (45, "紫晶"), (100, "绯樱"), (160, "琥珀"), (260, "翡翠"), (316, "冰川")]
# Simulated taps. Only this local demo changes hue automatically.
TAPS = [0, 50, 100, 150, 190, 240, 290]
FRAMES = 331
N = 240 * 240 * 3


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def render(binary, mode, hues):
    cmd = [str(binary), str(ROOT / "assets/33866.fgs"), mode]
    data = subprocess.check_output(cmd, input=(" ".join(map(str, hues)) + "\n").encode())
    check(len(data) == len(hues) * N, "导出帧数据不完整")
    return data


def sheet(path, frames, font):
    def face(size):
        return ImageFont.truetype(str(font), size) if font else ImageFont.load_default(size)

    canvas = Image.new("RGB", (820, 644), "black")
    draw = ImageDraw.Draw(canvas)
    white, silver, line = "#ecf2fc", "#a9b6cc", "#1e2b3e"
    draw.text((38, 43), "蓝焰斗鱼   /   色相对照" if font else "BLUE FLAME", font=face(26),
              fill=white, anchor="lm")
    draw.text((782, 45), "33866   /   RGB565", font=face(15), fill=silver, anchor="rm")
    for y in (84, 354):
        draw.line((36, y, 784, y), fill=line)
    swatches = ["#367bff", "#9e60ef", "#ee538a", "#ff9b42", "#37ce88", "#32cce4"]
    for i, (h, name) in enumerate(COLORS):
        x, y = 150 + (i % 3) * 260, 211 + (i // 3) * 270
        rgb = Image.frombytes("RGB", (240, 240), frames[N*i:N*(i+1)])
        # Label only unused black space outside the fish.
        canvas.paste(rgb, (x-120, y-120))
        draw.ellipse((x-61, y+92, x-53, y+100), fill=swatches[i])
        draw.text((x-42, y+96), name if font else f"{i+1:02d}", font=face(18),
                  fill=white, anchor="lm")
        draw.text((x+60, y+96), f"{h}°", font=face(16), fill=silver, anchor="rm")
    canvas.save(path)
    with Image.open(path) as saved:
        for i in range(6):
            x, y = 150 + (i % 3) * 260, 211 + (i // 3) * 270
            src = Image.frombytes("RGB", (240, 240), frames[N*i:N*(i+1)])
            check(src.getbbox() and src.getbbox()[3] <= 190, "标签覆盖鱼体")
            check(saved.crop((x-120, y-120, x+120, y+70)).tobytes()
                  == frames[N*i:N*i+190*720], "PNG 鱼体与原始渲染不一致")
    print("PASS same-pose PNG: 6 distinct RGB images, native pixels verified")


def video(path, frames):
    raw = FF + ["-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "240x240",
                "-framerate", "20", "-i", "pipe:0"]
    subprocess.run(raw + ["-an", "-c:v", "libx264", "-crf", "9", "-preset", "slow",
                          "-pix_fmt", "yuv420p", "-movflags", "+faststart", str(path)],
                   input=frames, check=True)
    info = subprocess.check_output(["ffprobe", "-v", "error", "-show_streams",
                                    "-of", "json", str(path)])
    streams = json.loads(info)["streams"]
    meta = streams[0]
    check(len(streams) == 1 and meta["codec_name"] == "h264"
          and meta["width"] == meta["height"] == 240 and int(meta["nb_frames"]) == FRAMES
          and meta["avg_frame_rate"] == "20/1", "MP4 视频规格有误")
    stats = subprocess.check_output(raw + [
        "-i", str(path), "-filter_complex",
        "[0:v]format=gbrp[a];[1:v]format=gbrp[b];[a][b]psnr=stats_file=-:shortest=1",
        "-f", "null", "-"], input=frames)
    scores = [float(x) for x in re.findall(rb"psnr_avg:([0-9.]+)", stats)]
    check(len(scores) == FRAMES and min(scores) > 35, "逐帧视频比对未通过")
    print(f"PASS silent MP4, H.264 240x240 20fps, {FRAMES} frames, {FRAMES/20:.2f} s, "
          f"min RGB PSNR {min(scores):.2f} dB")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="输出目录")
    parser.add_argument("--font", type=Path, help="本地中文字体路径，可指定 TTF 或 TTC")
    args = parser.parse_args()
    folder = args.folder.resolve()
    folder.mkdir(parents=True, exist_ok=True)
    names = ["33866-hue.mp4", "33866-palette.png"]
    check(not any((folder / name).exists() for name in names), "请在新目录导出，避免覆盖旧文件")
    with TemporaryDirectory(prefix="blue-", dir=folder) as tmp:
        binary = Path(tmp) / "render"
        cmd = [os.environ.get("CXX", "c++"), "-std=c++17", "-O2", "-DBLUE_SKU=33866",
               "-Wall", "-Wextra", "-Werror", "-Isrc", "src/Blue.cpp", "tools/preview.cpp",
               "-o", str(binary)]
        if sys.platform != "darwin":
            cmd.append("-lcrypto")
        subprocess.run(cmd, cwd=ROOT, check=True)
        order = [h for h, _ in COLORS] + [0]
        print("Simulated taps:", " / ".join(f"{n/20:g}s {h}°" for n, h in zip(TAPS, order)))
        stills = render(binary, "same", order)
        check(stills[:N] == stills[-N:] and len(set(stills[i*N:(i+1)*N] for i in range(6))) == 6,
              "色相重复或恢复原色失败")
        sheet(Path(tmp) / names[1], stills, args.font)
        script = [order[bisect_right(TAPS, i)-1] for i in range(FRAMES)]
        raw = render(binary, "swim", script)
        original = render(binary, "swim", [0] * FRAMES)
        for i, h in enumerate(script):
            a, b = i*N, (i+1)*N
            check((raw[a:b] == original[a:b]) == (h == 0), f"第 {i} 帧色相异常")
        print("PASS all tinted frames differ from native, original and restored ranges byte-exact")
        video(Path(tmp) / names[0], raw)
        for name in names:
            (Path(tmp) / name).rename(folder / name)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        sys.exit(str(exc))
