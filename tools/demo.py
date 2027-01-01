"""Capture just Carmenta's synthetic demo on Windows. No desktop or audio capture."""
import argparse
import os
import subprocess
import sys
from pathlib import Path

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe",type=Path,required=True)
    parser.add_argument("--fixture",type=Path,required=True)
    parser.add_argument("--out",type=Path,required=True)
    args=parser.parse_args()
    exe=args.exe.resolve()
    root=args.fixture.resolve()
    if exe.name.lower()!="carmenta.exe" or not (root/"CarmentaProbe 00001 琥珀山谷.mp4").is_file():
        parser.error("Use Carmenta.exe and the synthetic flat directory")
    if args.out.exists():parser.error("Output exists")
    env=dict(os.environ,CARMENTA_PROBE="demo",CARMENTA_FIXTURE=root.as_posix(),CARMENTA_SECONDS="60")
    with subprocess.Popen([str(exe)],cwd=exe.parent,stdout=subprocess.PIPE,env=env) as p:
        for line in p.stdout:
            if b" window" in line:
                rec=subprocess.Popen([sys.executable,"-B",str(Path(__file__).with_name("record.py")),
                    "--pid",str(p.pid),"--seconds","37","--out",str(args.out.resolve())])
                break
        else:raise RuntimeError("No visible window")
        for line in p.stdout:
            if b"qml " in line or b"error " in line or b"activate " in line or b"done " in line:
                print(line.decode("utf-8","replace").strip(),flush=True)
        if rec.wait() or p.wait():raise RuntimeError("Check recorder and player output")

if __name__=="__main__":main()
