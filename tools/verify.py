"""Run the interactive acceptance suite on synthetic media. Windows x64, Python 3.10+."""
import subprocess
import argparse
import json
import sys
from pathlib import Path
import time

HERE = Path(__file__).resolve().parent

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--root", required=True, type=Path, help="fixtures.py build output, containing flat/nested/samples")
    parser.add_argument("--out", required=True, type=Path, help="New report folder outside the media trees")
    parser.add_argument("--stress", action="store_true",help="Also exercise the UI for 30 minutes")
    parser.add_argument("--playback",action="store_true",help="Focus on privacy, fullscreen, picture, seeking, queues and playback performance")
    parser.add_argument("--skip-visible", action="store_true",help="Mark physical screen measurement unverified")
    parser.add_argument("--large-root",type=Path,help="Optional large_fixture.py output, containing media/Carmenta-Large.mp4")
    args = parser.parse_args()
    exe, root, out = args.exe.resolve(), args.root.resolve(), args.out.resolve()
    if not exe.is_file() or not (root/"manifest.json").is_file() or out.is_relative_to(root):
        parser.error("Check the executable, manifest and report paths")
    if args.large_root:
        large=args.large_root.resolve()
        if not (large/"media"/"Carmenta-Large.mp4").is_file() or out.is_relative_to(large):
            parser.error("Check the large synthetic dataset and use a separate report directory")
    out.mkdir(parents=True, exist_ok=False)
    failures, checks = [], {}
    def check(name, value):
        checks[name] = bool(value)
        print("PASS" if value else "CHECK", name, flush=True)
        if not value: failures.append(name)
    def invoke(script,*params,allow_fail=False):
        code = subprocess.run([sys.executable,"-B",HERE/script,*map(str,params)]).returncode
        if not allow_fail and code: raise SystemExit(f"{script} exited with {code}")
        return code
    def run(mode, seconds=45):
        folder = "samples" if mode in ("matrix","hdr") else "nested" if mode=="nested" else "flat"
        output = out/(mode+".json")
        code = invoke("benchmark.py","--exe",exe,"--fixture",large/"media" if mode=="large" else root/folder,"--out",output,
                      "--mode",mode,"--seconds",seconds,allow_fail=True)
        data=json.loads(output.read_text(encoding="utf-8"))
        s=data["summary"]
        check(mode+" clean exit",not code and s["exit"]==0 and s["ended"] and not s["qml_warnings"])
        if mode not in ("matrix","locked","hdr"): check(mode+" no file errors",not s["decode_errors"])
        return data
    def vals(data,key):
        return [float(e[2]) for e in data["events"] if e[1]==key and len(e)>=3]
    def one(data,key):
        return next(iter(vals(data,key)),None)
    def when(data,key):
        return next((e[0] for e in data["events"] if e[1]==key),float("inf"))
    invoke("audit.py")
    invoke("privacy.py","snapshot",out/"private-baseline.json")
    d=run("privacy")
    time.sleep(4)
    check("no observed changes",invoke("privacy.py","compare",out/"private-baseline.json","--out",out/"delta.json",allow_fail=True)==0)
    check("in-app selection and drag",all(one(d,k)==n for k,n in [
        ("openKey",1),("pathKey",1),("firstPhase",2),("afterNext",1),("afterCtrl",2),("afterPrev",1),
        ("opened",1),("drag",1),("dropped",4),("moved",3)]) and (one(d,"thumbs") or 0)>0)
    if not args.playback:
        run("idle")
        check("flat 10000",one(run("browser"),"scanned")==10000)
        d=run("early")
        check("activate during scan",when(d,"activate")<when(d,"scanned") and d["summary"]["textures"]>=1)
        check("nested 10000 + 10 directories",one(run("nested"),"scanned")==10010)
        check("long path",one(run("longpath"),"texture")==499)
    d=run("keys")
    check("W and S change volume by five",one(d,"volumeUp")==5 and one(d,"volumeBack")==0)
    check("D plays the next item once and A goes back",
          one(d,"keyD")==one(d,"heldD")==1 and one(d,"playingD")==2 and one(d,"keyA")==0)
    check("WASD ignores modified keys and text fields",one(d,"volumeGuard")==0
          and one(d,"altGuard")==one(d,"pathGuard")==one(d,"searchGuard")==1)
    check("pause, fullscreen, exit and help",all(one(d,k)==v for k,v in [("paused",3),("full",1),("normal",1),("help",1)]))
    d=run("fullscreen")
    check("slow double click, screen geometry and key repeat",all(one(d,k)==1 for k in
          ("doubleFull","screenSize","noRepeat","normalBounds")) and one(d,"playingFull")==2)
    check("fullscreen from maximized, minimize, restore and back",all(one(d,k)==1 for k in
          ("max","maxFull","wasHidden","minRestored","maxBack","afterMax")))
    check("Alt+Enter, F and pause preserved",one(d,"altFull")==one(d,"lastBounds")==1
          and one(d,"pausedFull")==one(d,"pausedBack")==3 and one(d,"afterFull")>one(d,"beforeFull"))
    d=run("quality")
    check("enhancement switch and preset while paused",one(d,"original")==0 and one(d,"enhanced")==65
          and one(d,"strong")==100 and one(d,"phaseOn")==3)
    check("split view and divider",one(d,"split")==one(d,"whole")==1 and abs((one(d,"divider") or 0)-.32)<.01)
    check("enhanced fullscreen, original restored without reload",one(d,"qualityFull")==one(d,"qualityOff")==1
          and d["summary"]["commands"]==1 and d["summary"]["textures"]==1)
    check("controls hide with stationary cursor",one(d,"controlsHidden")==1)
    d=run("seektest")
    check("seek/speed/pause",all(one(d,k)!=None for k in ("pos","slow","fast","reset","pausedAt"))
          and one(d,"fast")-one(d,"slow")>2 and abs(one(d,"pausedAt")-one(d,"reset"))<0.2)
    for mode in (["scrub","large"] if args.large_root else ["scrub"]):
        d=run(mode)
        targets=[1190,10,600,1198] if mode=="large" else [22.5,7.5,15]
        got=vals(d,"seek-dispatch")
        sequence=[e[1] for e in d["events"] if e[1] in ("release","click","seek-dispatch","grab")]
        expected=["grab","release","seek-dispatch"]*2+["click","seek-dispatch"]
        if mode=="large": expected+=["grab","release","seek-dispatch"]
        check(mode+" exactly one seek per release, none on hold/cancel",sequence==expected and
              len(got)==len(targets) and all(abs(a-b)<.15 for a,b in zip(got,targets)) and
              vals(d,"scrub-settled")==[1]*len(targets) and all(vals(d,"held")))
        check(mode+" preserved play, pause and cancel",one(d,"playingAfter")==2 and one(d,"pauseAfter")==3
              and one(d,"advanced")>one(d,"afterDrag")>=targets[0]-.05 and one(d,"lastPhase")==2
              and one(d,"cancelled")==1 and all(abs(one(d,k)-targets[1])<.15 for k in ("afterPaused","stillPaused","afterCancel"))
              and abs(one(d,"clickedAt")-targets[2])<2.0)
        if mode=="large":
            check("64-bit file, thumbnail and end",one(d,"large-policy")==1 and one(d,"file-size")>4294967296
                  and max(vals(d,"stream-pos"),default=0)>4294967296
                  and one(d,"largeThumbs")>=1 and one(d,"nearEnd")>1197 and one(d,"ended")==4)
    for mode in ("grid","gridSmall"):
        d=run(mode)
        check(mode+" previews, two drags and preserved playback",one(d,"gridColumns")>=2
              and one(d,"previews")>0 and one(d,"move")==one(d,"moveBack")==1 and one(d,"shifted")==4
              and one(d,"destination")==one(d,"sameRow")==one(d,"gridAgain")==2 and one(d,"stillPlaying")==2
              and d["summary"]["commands"]==1)
        if mode=="grid":
            check("pointer drag and Alt+Right/Down",one(d,"pointerDest")==0 and one(d,"keyRight")==1
                  and one(d,"keyDown")==1+one(d,"gridColumns"))
    d=run("burst")
    check("20 switches within 1 s and third item active",d["summary"]["commands"]==21 and
          when(d,"burst-end")-when(d,"burst-start")<=1000 and one(d,"final")==2 and one(d,"matches")==1 and one(d,"phase")==2 and vals(d,"sameSource")[-1:]==[1])
    if not args.playback:
        d=run("eof")
        check("next / removed / clear / end / replay",all(one(d,k)==n for k,n in [
            ("advance",1),("removed",2),("clear",2),("end",4),("replay",2)]))
        d=run("background")
        check("minimized over 12 s and restored on second item",
              one(d,"hidden")==1 and one(d,"backgroundRow")==1 and (one(d,"backgroundPosition") or 0)>10
              and d["summary"]["commands"]==2 and one(d,"restored")==1)
        d=run("matrix")
        check("13 formats and recovery after known-bad file",vals(d,"texture")==list(range(1,14))+[1] and one(d,"faultPhase")==5)
        check("tracks and subtitles",one(d,"audio2")==one(d,"sub2")==1 and vals(d,"subId")==list(range(3,9)) and -1 not in vals(d,"caption"))
        d=run("software")
        check("software decode",d["summary"]["textures"]==5 and not d["summary"]["hardware"])
        lock=subprocess.Popen([sys.executable,"-B",str(HERE/"fixtures.py"),"lock",str(root),"--seconds","12"],stdout=subprocess.PIPE)
        try:
            if b"exclusive handles" not in lock.stdout.readline():raise RuntimeError("Test handles not acquired")
            d=run("locked")
            check("exclusive handles and recovery",one(d,"locked1")==one(d,"locked2")==5 and one(d,"texture")==0)
        finally:
            lock.wait(timeout=18)
    d=run("profile")
    check("recorded frames and 2 drags",d["summary"]["frames"] and one(d,"landed")==2)
    if not args.skip_visible:
        check("screen sampling coverage",invoke("visible.py","--exe",exe,"--fixture",root/"flat","--out",out/"visible.json",allow_fail=True)==0)
    if args.stress:
        d=run("stress",1800)
        check("30 min, 200+ switches",d["summary"]["wall_s"]>=1800 and d["summary"]["textures"]>200)
    (out/"checks.json").write_text(json.dumps(checks,indent=2),encoding="utf-8")
    print("Inspect timings separately. Refresh Explorer Home and check synthetic names. Keep private-baseline.json private.")
    return int(bool(failures))

if __name__=="__main__":
    sys.exit(main())
