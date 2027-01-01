"""Build isolated, original test media. Python 3.10+, FFmpeg 8 full, local NTFS.
python tools/fixtures.py build <new-directory>
python tools/fixtures.py lock <new-directory> --seconds 90
No downloads, no changes to permissions or pre-existing files.
"""
import argparse
from contextlib import ExitStack
import ctypes as ct
import json
import math
import os
from pathlib import Path
import random
import shutil
import subprocess
import tempfile
import time

FILMS = (
    # Name, test frequency, sky to horizon, disk, ridge colors (back to front).
    ("琥珀山谷", 263, "443757 d87868 ffc888 fff1c8 c26050 964453 653650 422a46 211e34"),
    ("苍青群岛", 421, "0b183c 146784 89ecd5 edfff5 299a9a 187a8a 125675 10324f 081934"),
    ("暮色星河", 617, "1f1750 784f99 f195a6 ffe5eb b1679e 875697 544585 362958 171538"),
)


def run(*args):
    subprocess.run(["ffmpeg", "-v", "error", "-nostdin", "-n", *map(str, args)], check=True)


def scenery(folder, idx):
    # Procedural sky and five independently moving ridgelines.
    rng = random.Random(2032 + idx)
    colors = [bytes.fromhex(s) for s in FILMS[idx][2].split()]
    width, height = 1920, 1080
    def fade(a, b, f):
        return bytes(round(x + (y - x) * f) for x, y in zip(a, b))
    frame = []
    for y in range(height):
        p = min(1.999, y / 355)
        frame.append(bytearray(fade(colors[int(p)],colors[int(p)+1],p % 1)*width))
    for _ in range(300):
        x, y = rng.randrange(width - 2), rng.randrange(480)
        r = 1 if rng.random() < .85 else 2
        col = fade(frame[y][3*x:3*x+3], colors[3], rng.uniform(.24, .85))
        for k in range(r):
            frame[y+k][3*x:3*(x+r)] = col * r
    # The disk is composed separately so it can move relative to the horizon.
    def write_layer(name, w, h, data, alpha):
        path = folder / (name + ".pam")
        depth, typ = (4,"RGB_ALPHA") if alpha else (3,"RGB")
        with path.open("xb") as f:
            f.write(f"P7\nWIDTH {w}\nHEIGHT {h}\nDEPTH {depth}\nMAXVAL 255\nTUPLTYPE {typ}\nENDHDR\n".encode())
            f.writelines(data)
        return ["-framerate", "30", "-i", str(path)]
    args = write_layer("sky", width, height, frame, False)
    r = (176, 139, 207)[idx]
    disk = []
    for y in range(-r,r):
        span = round((r*r-y*y)**.5)
        x = bytes(4*(r-span))
        disk.append(x + (colors[3]+b"\xff") * (2*span) + x)
    args.extend(write_layer("orb", 2*r, 2*r, disk, True))
    # Loop each single-frame input in memory after converting pixel formats.
    graph = ["[0:v]format=yuv420p,loop=-1:1,setpts=N/(30*TB)[sky]",
             "[1:v]format=yuva420p,loop=-1:1,setpts=N/(30*TB)[orb]",
             f"[sky][orb]overlay=x='{(1130,694,949)[idx]-r}+2*t':y='{420-r}+72*cos(t/8)'[base0]"]
    for i, color in enumerate(colors[4:]):
        speed = (6, 10, 20, 36, 60)[i]
        w, h = width + speed*30, 830
        row = (color + b"\xff")*w
        frame = [bytearray(4*w) for _ in range(h)]
        # Iterated midpoint displacement yields a continuous, seeded terrain.
        ridge = [0., 0.]
        amp = (195, 128, 170)[idx]
        while len(ridge) < w:
            a = [ridge[0]]
            for l, u in zip(ridge, ridge[1:]):
                a.extend([(l+u)/2+rng.uniform(-amp,amp), u])
            ridge = a
            amp *= .61
        start = h
        # Group equal-height rows in each column for fast slice writes.
        for x in range(w):
            y = round(275+88*i + 100*math.sin(x/(174+i*47)+i*13) + ridge[x])
            y = min(h-2, max(0,y))
            start = min(start,y)
            frame[y][x*4:x*4+4] = row[:4]
        for y in range(start+1,h):
            # Merge opaque pixels from the preceding row with bitwise OR.
            mask = int.from_bytes(frame[y-1],"little") | int.from_bytes(frame[y],"little")
            frame[y] = mask.to_bytes(w*4, "little")
        args.extend(write_layer(str(i),w,h,frame,True))
        graph.extend([f"[{2+i}:v]format=yuva420p,loop=-1:1,setpts=N/(30*TB)[r{i}]",
                      f"[base{i}][r{i}]overlay=x='-{speed}*t':y=250[base{i+1}]"])
    return args, ";".join(graph)


def film(samples, idx):
    name, freq, _ = FILMS[idx]
    path = samples / f"JP-{idx+1:02} {name}.mp4"
    with tempfile.TemporaryDirectory(dir=samples.parent) as directory:
        args, graph = scenery(Path(directory), idx)
        run(*args, "-f", "lavfi", "-i", f"sine=f={freq}:sample_rate=48000:d=30",
            "-filter_complex", graph, "-map","[base5]", "-map","7:a",
            "-t","30", "-af","volume=0.10", "-ac","2", "-c:a","aac", "-b:a","96k",
            "-c:v","libx264", "-preset","veryfast", "-crf","18", "-g","30",
            "-threads","6", "-movflags","+faststart", path)
    print(path.name, "ready", flush=True)
    return path




def long_path(p):
    return "\\\\?\\" + str(p) if os.name == "nt" else str(p)


def load_set(root, films, nested):
    target = root / ("nested" if nested else "flat")
    target.mkdir()
    heads, lengths = {}, []
    special = {"bad": [], "locked": [], "long": []}
    for n in range(10000):
        idx = n % 3
        folder = target
        if nested:
            folder /= f"JP 组 {n//1000:02}"
            folder /= f"分组 {n//100%10:02}"
            if not n % 100:
                folder.mkdir(parents=True)
        stem = f"CarmentaProbe {n+1:05} {FILMS[idx][0]}"
        if n % 37 == 15:
            stem += " 🐚"
        if n in (499, 3999):
            stem += " 超长文件名" * 35
            if len(str(folder / (stem + ".mp4"))) < 260:
                stem += " 超长文件名" * 3
            if nested:
                folder /= "层级验证" * 44
                folder.mkdir()
        if n in (9992, 9993):
            stem += " 锁定"
        if n in (9994, 9995, 9996):
            stem += " 损坏"
        if n in (9997, 9998, 9999):
            stem = "CarmentaProbe 标本 " + str([2,10,100][n-9997])
        path = folder / (stem + ".mp4")
        filename = long_path(path)
        lengths.append(len(str(path).encode("utf-16le")) // 2)
        if lengths[-1] > 259:
            special["long"].append(n+1)
        # Keep each NTFS file safely below 1024 links, even for both sets.
        key = (n//2400, idx)
        if "损坏" in stem:
            with open(filename, "xb") as f:
                f.write(b"CarmentaProbe: deliberately incomplete file\x00")
            special["bad"].append(n+1)
        elif "锁定" in stem:
            shutil.copyfile(films[idx], filename)
            special["locked"].append(n+1)
        elif key not in heads:
            shutil.copyfile(films[idx], filename)
            heads[key] = filename
        else:
            os.link(heads[key], filename)
    # Stray non-video and hidden entries must not contribute to scan count.
    (target / "CarmentaProbe 忽略.txt").write_text("not a video", encoding="utf-8")
    if os.name == "nt":
        hidden = target / "CarmentaProbe 隐藏.mp4"
        hidden.touch(exist_ok=False)
        if not ct.windll.kernel32.SetFileAttributesW(str(hidden), 2):
            raise ct.WinError()
    visible = 0
    for directory, _, names in os.walk(long_path(target)):
        for name in names:
            if name.endswith(".mp4") and not getattr(
                   os.stat(os.path.join(directory,name)), "st_file_attributes", 0) & 6:
                visible += 1
    if visible != 10000:
        raise RuntimeError(f"{target.name} expected 10000 visible files, found {visible}")
    report = {"visible_mp4":visible, "longest_utf16":max(lengths), **special}
    print(target.name, report, flush=True)
    return report


def hold(root, seconds):
    """Simulate denial of read access with share mode 0. No ACL changes."""
    from ctypes import wintypes as wt
    kernel = ct.WinDLL("kernel32", use_last_error=True)
    acquire = kernel.CreateFileW
    acquire.restype = wt.HANDLE
    acquire.argtypes = [wt.LPCWSTR,wt.DWORD,wt.DWORD,ct.c_void_p,wt.DWORD,wt.DWORD,wt.HANDLE]
    kernel.CloseHandle.argtypes = [wt.HANDLE]
    # Require the generated marker and exact paths. Don't lock arbitrary entries.
    info = json.loads((root/"manifest.json").read_text(encoding="utf8"))
    if info["fixture"] != "CarmentaProbe-1":
        raise ValueError("Not a fixture folder")
    with ExitStack() as handles:
        for dataset in ("flat","nested"):
            for i in (9992,9993):
                path = root/dataset
                if dataset == "nested":
                    path /= "JP 组 09/分组 09"
                path /= f"CarmentaProbe {i+1:05} {FILMS[i%3][0]} 锁定.mp4"
                if path.resolve() != path or path.stat().st_nlink != 1:
                    raise ValueError("Unexpected test path")
                handle = acquire(str(path), 0x80000000, 0, None, 3, 0x80, None)
                if handle == wt.HANDLE(-1).value:
                    raise ct.WinError(ct.get_last_error())
                handles.callback(kernel.CloseHandle,handle)
                try:
                    with path.open("rb"):
                        raise RuntimeError("File not locked")
                except PermissionError:
                    pass
        print(f"4 exclusive handles active for {seconds} s. Ctrl+C releases all.", flush=True)
        time.sleep(seconds)


def subtitles(folder):
    srt = ("1\n00:00:00,150 --> 00:00:03,400\nCarmenta・字幕测试\n\n"
           "2\n00:00:03,650 --> 00:00:29,900\n第二条字幕  你好，世界！\n")
    for encoding in ("utf-8", "utf-16", "gb18030"):
        (folder/f"CarmentaCaption {encoding}.srt").write_text(
            srt.replace("・", " "+encoding+" "),encoding=encoding)
    (folder/"CarmentaCaption UTF-8.vtt").write_text(
        "WEBVTT\n\n00:00:00.150 --> 00:00:29.900\nVTT  流星划过天空。\n",encoding="utf-8")
    style = """[Script Info]
ScriptType: v4.00+
PlayResX: 1280
PlayResY: 720
[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: Default,Microsoft YaHei,42,&H00FFFFFF,&H0000FFFF,&H00303030,&H00000000,0,0,0,0,100,100,0,0,1,2,0,2,30,30,70,1
[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: 0,0:00:00.15,0:00:29.90,Default,,0,0,0,,ASS  山谷里亮起了星光。
"""
    (folder/"CarmentaCaption UTF-8.ass").write_text(style,encoding="utf-8-sig")
    ssa = """[Script Info]
ScriptType: v4.00
PlayResX: 1280
PlayResY: 720
[V4 Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, TertiaryColour, BackColour, Bold, Italic, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, AlphaLevel, Encoding
Style: Default,Microsoft YaHei,42,16777215,65535,0,0,0,0,1,2,0,2,30,30,70,0,1
[Events]
Format: Marked, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
Dialogue: Marked=0,0:00:00.15,0:00:29.90,Default,,0,0,0,,SSA  天空出现了一道彩虹。
"""
    (folder/"CarmentaCaption UTF-8.ssa").write_text(ssa,encoding="utf-8-sig")


def matrix(samples, films):
    subtitles(samples)
    def output(name):
        return samples/("CarmentaMatrix "+name)
    # Distinct test frequencies for two selectable internal audio tracks.
    run("-i",films[0],"-i",films[2],
        "-i",samples/"CarmentaCaption utf-8.srt","-i",samples/"CarmentaCaption UTF-8.ass",
        "-map","0:v:0","-map","0:a:0","-map","1:a:0","-map","2:s","-map","3:s",
        "-c","copy","-c:a:1","flac","-metadata:s:a:0","title=263 Hz AAC",
        "-metadata:s:a:1","title=617 Hz FLAC","-metadata:s:s:0","title=中文字幕 SRT",
        "-metadata:s:s:1","title=中文字幕 ASS",output("01 多轨.mkv"))
    run("-display_rotation:v:0","90","-i",films[1],"-c","copy","-t","6",
        output("02 旋转90.mov"))
    for seq, (ext,vc,ac,extra) in enumerate([
        ("webm","libvpx-vp9","libopus",["-deadline","realtime","-cpu-used","7"]),
        ("mkv","libaom-av1","libvorbis",["-usage","realtime","-cpu-used","8","-row-mt","1"]),
        ("avi","mpeg4","libmp3lame",["-q:v","3"]),
        ("ts","libx264","ac3",["-preset","ultrafast"]),
        ("m2ts","libx264","ac3",["-preset","ultrafast","-mpegts_m2ts_mode","1"]),
        ("flv","flv","libmp3lame",["-q:v","5"]),
        ("wmv","wmv2","wmav2",["-q:v","4"]),
        ("mkv","libx265","eac3",["-preset","ultrafast","-x265-params","log-level=error:pools=4"]),
    ], 3):
        run("-i",films[seq%3],"-t","5","-vf","scale=640:360",
            "-c:v",vc,"-c:a",ac,"-threads","4",*extra,
            output(f"{seq:02} {vc} {ac}.{ext}"))
    run("-i",films[0],"-t","10","-vf","scale=720:576,setsar=64/45",
        "-c:v","libx264","-preset","veryfast","-c:a","copy",output("11 非方形像素.mp4"))
    run("-i",films[2],"-t","10","-vf","select='lt(t,4)+not(mod(n,2))'",
        "-fps_mode","vfr","-c:v","libx264","-preset","veryfast","-c:a","copy",
        output("12 可变帧率.mp4"))
    # Generate genuine 10-bit BT.2020 PQ values with a 600-nit reference white.
    run("-i",films[0],"-t","4","-vf",
        "scale=3840:2160,zscale=pin=709:tin=709:min=170m:rin=limited:p=709:t=linear:npl=600,"
        "format=gbrpf32le,zscale=pin=709:tin=linear:p=2020:t=smpte2084:m=2020_ncl:r=limited:npl=600,"
        "format=yuv420p10le", "-color_trc","smpte2084","-colorspace","bt2020nc",
        "-color_primaries","bt2020","-c:v","libx265","-preset","ultrafast",
        "-x265-params","log-level=error:pools=6:hdr10=1:max-cll=600,250",
        "-tag:v","hvc1","-c:a","copy",output("13 4K HDR10 HEVC.mp4"))
    result = {}
    for path in sorted(samples.iterdir()):
        if path.suffix in {".srt",".ass",".ssa",".vtt"}:
            continue
        data = subprocess.check_output(["ffprobe","-v","error","-show_entries",
            "stream=codec_name,width,height,pix_fmt,color_transfer,r_frame_rate,avg_frame_rate,"
            "sample_aspect_ratio:stream_side_data=rotation:format=duration","-of","json",str(path)])
        result[path.name] = json.loads(data)
    (samples/"CarmentaBroken 损坏.mp4").write_bytes(b"CarmentaProbe truncated file\0")
    return result


def finish(root, sets, videos):
    report = {"fixture":"CarmentaProbe-1",**sets,"media":videos}
    with (root/"manifest.json").open("x",encoding="utf-8") as file:
        json.dump(report, file, ensure_ascii=False, indent=2)
    print("Verified samples:",len(videos), "Manifest:",root/"manifest.json")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("build","lock"))
    parser.add_argument("root",type=Path)
    parser.add_argument("--seconds",type=int,default=90)
    args = parser.parse_args()
    root = args.root.resolve()
    if args.mode == "lock":
        hold(root,max(1,args.seconds))
        return
    if root.exists():
        parser.error("Use a fresh path. Never point this tool at your video library.")
    if not all(shutil.which(tool) for tool in ("ffmpeg","ffprobe")):
        parser.error("FFmpeg and FFprobe 8 full must be on PATH.")
    root.mkdir(parents=True)
    samples = root/"samples"
    samples.mkdir()
    films = [film(samples,i) for i in range(3)]
    sets = {d:load_set(root,films,d=="nested") for d in ("flat","nested")}
    finish(root,sets,matrix(samples,films))


if __name__ == "__main__":
    main()

