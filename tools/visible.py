"""Measure visible synthetic frames in one newly launched Carmenta.

Python 3.10+ x64 on an unlocked Windows desktop. Provide the flat directory
from fixtures.py. Do not cover or move the test window. No screen capture,
BitBlt, pixel files or system-wide input hooks are used. Each point is read
only while WindowFromPoint identifies the child process and its main HWND.

python tools/visible.py --exe path/to/Carmenta.exe --fixture path/to/flat --out timing.json
"""
import argparse
from collections import Counter
import ctypes as ct
from ctypes import wintypes as wt
from dataclasses import dataclass
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import sys
import threading
import time

user = ct.WinDLL("user32",use_last_error=True)
gdi = ct.WinDLL("gdi32",use_last_error=True)
user.SetThreadDpiAwarenessContext.argtypes = [ct.c_void_p]
user.SetThreadDpiAwarenessContext.restype = ct.c_void_p
user.GetWindowThreadProcessId.argtypes = [wt.HWND,ct.POINTER(wt.DWORD)]
user.GetClientRect.argtypes = [wt.HWND,ct.POINTER(wt.RECT)]
user.ClientToScreen.argtypes = [wt.HWND,ct.POINTER(wt.POINT)]
user.GetWindow.argtypes = [wt.HWND,wt.UINT]
user.GetWindow.restype = wt.HWND
user.SetWindowPos.argtypes = [wt.HWND,wt.HWND,ct.c_int,ct.c_int,ct.c_int,ct.c_int,wt.UINT]
user.GetAncestor.argtypes = [wt.HWND,wt.UINT]
user.GetAncestor.restype = wt.HWND
user.IsWindowVisible.argtypes = user.IsIconic.argtypes = [wt.HWND]
user.WindowFromPoint.argtypes = [wt.POINT]
user.WindowFromPoint.restype = wt.HWND
user.GetDC.argtypes = [wt.HWND]
user.GetDC.restype = wt.HDC
user.ReleaseDC.argtypes = [wt.HWND,wt.HDC]
gdi.GetPixel.argtypes = [wt.HDC,ct.c_int,ct.c_int]
gdi.GetPixel.restype = wt.DWORD
CALLBACK = ct.WINFUNCTYPE(wt.BOOL,wt.HWND,wt.LPARAM)

POINTS = ((.24,.32),(.72,.34),(.40,.40))
COLORS = ("amber","teal","violet")
NAMES = ("琥珀山谷","苍青群岛","暮色星河")
LINE = re.compile(rb"^(\d+(?:\.\d+)?) (activate|texture|hwcopy|decoded|error) (-?\d+(?:\.\d+)?)$")


def now():
    return time.perf_counter()*1000


def owner(hwnd):
    if not hwnd:
        return None
    pid = wt.DWORD()
    user.GetWindowThreadProcessId(hwnd,ct.byref(pid))
    return pid.value


def find_window(pid):
    candidates = []
    @CALLBACK
    def collect(hwnd,_):
        if (owner(hwnd) == pid and user.IsWindowVisible(hwnd)
                and not user.IsIconic(hwnd) and not user.GetWindow(hwnd,4)):
            rect = wt.RECT()
            if user.GetClientRect(hwnd,ct.byref(rect)) and rect.right>=320 and rect.bottom>=200:
                candidates.append(hwnd)
        return True
    user.EnumWindows(collect,0)
    return candidates[0] if len(candidates)==1 else None


def shade(pixel):
    # The first two samples fall in the sky, the third can cross a pale disk.
    # Allow for BT.601/709 conversion, letterboxing and moderate brightness shifts.
    r,g,b = pixel & 255, pixel>>8 & 255, pixel>>16 & 255
    if r>115 and g>46 and r-g>=40 and r-b>=43 and g>=b-14:
        return "amber"
    if b>=88 and g-r>=35 and b-r>=52 and b>=g-20:
        return "teal"
    if b>=90 and r-g>=18 and b-g>=37 and b>=r-42:
        return "violet"
    return "other"


def belongs(point,hwnd,pid):
    top = user.WindowFromPoint(point)
    return bool(top and owner(top)==pid and user.GetAncestor(top,2)==hwnd)


def sample(hwnd,pid):
    if not hwnd or owner(hwnd)!=pid or not user.IsWindowVisible(hwnd) or user.IsIconic(hwnd):
        return "hidden"
    rect,origin = wt.RECT(),wt.POINT()
    if not user.GetClientRect(hwnd,ct.byref(rect)) or not user.ClientToScreen(hwnd,ct.byref(origin)):
        return "geometry"
    if rect.right<320 or rect.bottom<200:
        return "geometry"
    points = [wt.POINT(origin.x+int(x*rect.right),origin.y+int(y*rect.bottom)) for x,y in POINTS]
    if not all(belongs(p,hwnd,pid) for p in points):
        return "occluded"
    # Screen-space GetPixel measures the visible desktop composite. A private
    # render texture or a window DC is not proof the user can see a frame.
    dc = user.GetDC(None)
    if not dc:
        return "read_error"
    votes = Counter()
    try:
        for p in points:
            if not belongs(p,hwnd,pid):
                return "occluded"
            pixel = gdi.GetPixel(dc,p.x,p.y)
            if pixel == 0xffffffff:
                return "read_error"
            if not belongs(p,hwnd,pid):
                return "occluded"
            votes[shade(pixel)] += 1
    finally:
        user.ReleaseDC(None,dc)
    for color in COLORS:
        if votes[color]>=2:
            return color
    return "other"


@dataclass
class Reading:
    start: float
    end: float
    label: str


def measure(exe,fixture,seconds,topmost=True,mode='visible'):
    env = dict(os.environ,CARMENTA_PROBE=mode,CARMENTA_SECONDS=str(seconds),
               CARMENTA_FIXTURE=fixture.as_posix())
    events,readings = [],[]
    wake = threading.Event()
    beginning = now()
    process = subprocess.Popen([str(exe)],cwd=exe.parent,env=env,stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,
                               creationflags=subprocess.CREATE_NO_WINDOW)
    def collect():
        for raw in process.stdout:
            match = LINE.fullmatch(raw.strip())
            if not match:
                continue
            timestamp,key,value = match.groups()
            events.append((float(timestamp),key.decode("ascii"),float(value)))
            if key==b"activate":
                wake.set()
                print(raw.strip().decode("ascii"),flush=True)
    reader = threading.Thread(target=collect,daemon=True)
    reader.start()
    try:
        hwnd = None
        busy_until = 0
        while process.poll() is None:
            if now()-beginning > (seconds+40)*1000:
                raise RuntimeError("Probe did not exit within the timeout")
            if wake.is_set():
                wake.clear()
                busy_until = now()+600
            if not hwnd or owner(hwnd)!=process.pid:
                hwnd = find_window(process.pid)
                # Only raise the newly launched test client. No activation,
                # repositioning, forced focus, input injection or policy writes.
                if hwnd and topmost and owner(hwnd)==process.pid:
                    if not user.SetWindowPos(hwnd,-1,0,0,0,0,0x0013):
                        raise ct.WinError(ct.get_last_error())
            start = now()
            label = sample(hwnd,process.pid)
            readings.append(Reading(start,now(),label))
            # Poll only in this external test process. Wake immediately on an
            # activation message, retaining pre-trigger samples for stale checks.
            if now()<busy_until:
                # Python 3.11+ uses a high-resolution waitable timer here.
                time.sleep(.0006)
            else:
                wake.wait(.032)
        reader.join(timeout=3)
        if reader.is_alive():
            raise RuntimeError("The probe output pipe stayed open")
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=8)
        process.stdout.close()
    if mode=="burst":
        activations=[e for e in events if e[1]=="activate"]
        if len(activations)!=21 or activations[-1][2]!=2:raise RuntimeError("Expected 20 switches ending on row 2")
        # Only first and final selections should be presented. Discard superseded generations.
        events=[e for e in events if e[1]!="activate" or e in (activations[0],activations[-1])]
    data=summarize(events,readings,beginning,now(),process.returncode)
    if mode=="burst":
        data["complete"]=data["verified"]==data["count"]==2 and process.returncode==0
        data["burst_ms"]=round(activations[-1][0]-activations[1][0],3)
    return data


def stats(values):
    if not values:
        return None
    return {"count":len(values),"median":round(statistics.median(values),3),
            "p95":round(sorted(values)[math.ceil(.95*len(values))-1],3),"max":round(max(values),3)}


def summarize(events,readings,beginning,finish,exit_code):
    activations = [(t,int(v)) for t,k,v in events if k=="activate"]
    records = []
    for i,(timestamp,row) in enumerate(activations):
        stop = activations[i+1][0] if i+1<len(activations) else finish
        wanted = COLORS[row%3] if 0<=row<499 else None
        result = {"index":i,"row":row,"expected":wanted,"activation_qpc_ms":timestamp,
                  "verified":False}
        records.append(result)
        if not wanted or timestamp<beginning or stop<=timestamp or timestamp>=finish:
            result["reason"]="invalid_event_or_clock"
            continue
        phase = [(t,k,v) for t,k,v in events if timestamp<=t<stop]
        result["hwcopy_reported"] = next((bool(v) for t,k,v in phase if k=="hwcopy"),None)
        prior = next((x for x in reversed(readings) if x.end<timestamp),None)
        if prior and prior.label==wanted:
            result["reason"]="same_color_before_activation"
            continue
        samples = [x for x in readings if timestamp<=x.start and x.end<stop]
        # Confirm the new color twice. Charge the latency of the first reading
        # including all pixel reads, never a command return or decoder event.
        hit = next((j for j in range(len(samples)-1)
                    if samples[j].label==samples[j+1].label==wanted),None)
        relevant = samples if hit is None else samples[:hit+2]
        invalid = Counter(x.label for x in relevant if x.label not in (*COLORS,"other"))
        if invalid:
            result["unavailable"]=dict(invalid)
            result["reason"]="visibility_not_confirmed"
        elif hit is None:
            result["reason"]="expected_color_not_confirmed"
            result["observed"]=dict(Counter(x.label for x in samples))
        elif any(k=="error" for _,k,_ in phase):
            result["reason"]="player_reported_error"
        else:
            first = samples[hit]
            previous = samples[hit-1].start if hit else timestamp
            result.update(verified=True,visible_qpc_ms=round(first.end,3),
                          visible_ms=round(first.end-timestamp,3),
                          observation_interval_ms=round(first.end-previous,3))
    verified = [r for r in records if r["verified"]]
    switches = [r["visible_ms"] for r in verified if r["index"]]
    first = records[0].get("visible_ms") if records else None
    complete = (exit_code==0 and len(verified)==len(records) and
                {r["expected"] for r in verified}==set(COLORS))
    return {"complete":complete,"exit_code":exit_code,
            "method":"QPC activation to first of two consecutive visible matching samples (2/3 points)",
            "points":POINTS,"count":len(records),"verified":len(verified),
            "initial_ms":first,"switches_ms":stats(switches),
            "verified_interval_ms":stats([r["observation_interval_ms"] for r in verified]),
            "events":records}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe",type=Path,required=True)
    parser.add_argument("--fixture",type=Path,required=True)
    parser.add_argument("--seconds",type=int,default=20)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--mode",choices=['visible','burst','software'],default='visible')
    parser.add_argument("--no-topmost",action="store_true",help="Do not raise the child above other windows")
    args = parser.parse_args()
    exe,fixture = args.exe.resolve(),args.fixture.resolve()
    if not exe.is_file() or exe.name.casefold()!="carmenta.exe":
        parser.error("Provide the built Carmenta.exe")
    if not 10<=args.seconds<=120:
        parser.error("Use 10 to 120 seconds")
    if args.out.exists() or not args.out.parent.is_dir():
        parser.error("Choose a fresh JSON output in an existing directory")
    if not all((fixture/f"CarmentaProbe {i:05} {n}.mp4").is_file() for i,n in enumerate(NAMES,1)):
        parser.error("Expected the flat set from fixtures.py")
    if not user.SetThreadDpiAwarenessContext(-4):
        raise ct.WinError(ct.get_last_error())
    report = measure(exe,fixture,args.seconds,not args.no_topmost,args.mode)
    with args.out.open("x",encoding="utf-8") as file:
        json.dump(report,file,indent=2)
    print(json.dumps(report,indent=2))
    return 0 if report["complete"] else 2


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (RuntimeError,OSError,subprocess.SubprocessError) as exc:
        raise SystemExit(str(exc)) from None
