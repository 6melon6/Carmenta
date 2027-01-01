"""Generate a 20-minute H.264/AAC MP4 with a visible clock. Requires FFmpeg
with libx264 and drawtext, ffprobe, a local NTFS/exFAT volume and 8 GiB free.

    python -B tools/large_fixture.py qa-large --dry-run
    python -B tools/large_fixture.py qa-large
    python -B tools/large_fixture.py qa-large --verify

Open the media subdirectory in Carmenta. Seek to 00:19:50, check the clock
and then seek back to 00:00:10. The generator never reads user media.
"""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import time


DURATION = 1200
LATE = 1190
GIB = 1 << 30


def command(target):
    font = Path(os.environ.get("SystemRoot", "C:/Windows")) / "Fonts/consola.ttf"
    if not font.is_file():
        raise SystemExit("Missing Windows Consolas font.")
    location = font.as_posix().replace(":", r"\:")
    overlay = (f"drawtext=fontfile='{location}':fontsize=74:fontcolor=white:"
               "box=1:boxcolor=black@0.85:boxborderw=24:x=(w-text_w)/2:y=(h-text_h)/2:"
               r"text='CARMENTA   %{pts\:hms}'")
    # Real, independently timestamped compressed frames. No sparse files,
    # repeated concatenation, padding packets or CBR filler.
    return [
        "ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", "-n",
        "-f", "lavfi", "-i", f"testsrc2=size=1920x1080:rate=30:duration={DURATION}",
        "-f", "lavfi", "-i", f"sine=frequency=277:sample_rate=48000:duration={DURATION}",
        "-vf", overlay, "-c:v", "libx264", "-preset", "ultrafast", "-threads", "8",
        "-b:v", "41800k", "-maxrate", "42800k", "-bufsize", "80000k", "-g", "120",
        "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
        "-c:a", "aac", "-b:a", "128k", "-af", "volume=0.025", "-ac", "2",
        "-metadata", "title=Carmenta 20 min seek test", str(target)
    ]


def probe(target, *arguments):
    raw = subprocess.check_output(["ffprobe", "-v", "error", *arguments,
                                   "-of", "json", str(target)])
    return json.loads(raw)


def verify(target):
    media = probe(target, "-show_entries",
                  "stream=codec_name,width,height,avg_frame_rate,nb_frames,channels,sample_rate:"
                  "format=duration,size,bit_rate")
    video, audio = media["streams"]
    fmt = media["format"]
    size = int(fmt["size"])
    if not (size > 4*GIB and size == target.stat().st_size
            and abs(float(fmt["duration"])-DURATION) < 0.1
            and video["codec_name"] == "h264"
            and (video["width"], video["height"]) == (1920, 1080)
            and video["avg_frame_rate"] == "30/1"
            and int(video["nb_frames"]) == DURATION*30
            and audio["codec_name"] == "aac" and audio["channels"] == 2
            and int(audio["sample_rate"]) == 48000):
        raise SystemExit("Fixture size or streams do not match the test requirements.")

    packets = probe(target, "-select_streams", "v:0", "-read_intervals", f"{LATE}%+#1",
                    "-show_entries", "packet=pts_time,pos,flags")["packets"]
    packet = packets[0]
    if (int(packet["pos"]) <= 4*GIB or "K" not in packet["flags"]
            or abs(float(packet["pts_time"])-LATE) > 4.1):
        raise SystemExit("No nearby video keyframe beyond the 32-bit offset limit.")

    # Seek both ways and decode video AND audio for two seconds at each position.
    for sec in (LATE, 10, DURATION-2):
        subprocess.run(["ffmpeg", "-nostdin", "-v", "error", "-xerror",
                        "-ss", str(sec), "-i", str(target), "-t", "2",
                        "-map", "0:v:0", "-map", "0:a:0", "-abort_on", "empty_output_stream",
                        "-f", "null", "-"], check=True)
    return {"streams": media["streams"], "format": fmt,
            "size_gib": round(size/GIB, 3), "late_keyframe": packet,
            "decoded_seconds_from": [LATE, 10, DURATION-2]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path, help="New local fixture folder")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--dry-run", action="store_true")
    mode.add_argument("--verify", action="store_true", help="Recheck an existing fixture")
    args = parser.parse_args()
    root = args.root.resolve()
    target = root / "media" / "Carmenta-Large.mp4"
    if args.dry_run:
        print(json.dumps(command(target), indent=2))
        return
    if not args.verify:
        if root.exists():
            parser.error("Choose a new folder or use --verify.")
        if not root.parent.is_dir() or shutil.disk_usage(root.parent).free < 8*GIB:
            parser.error("Parent must exist and have 8 GiB free.")
        cmd = command(target)
        root.mkdir()
        target.parent.mkdir()
        print("Encoding a 20-minute synthetic clip. Allow about 6 GiB.", flush=True)
        start = time.monotonic()
        subprocess.run(cmd, check=True)
        print(f"Encoded in {time.monotonic()-start:.1f} s", flush=True)
    report = json.dumps(verify(target), indent=2)
    if not args.verify:
        with (root / "manifest.json").open("x", encoding="utf-8") as out:
            out.write(report + "\n")
    print(report)


if __name__ == "__main__":
    main()
