"""Silent WGC recording of one fixed-size Carmenta.exe client, never the desktop.

Use a clean synthetic-media demo only. Keep the target restored and fixed in
size until the clip ends. The app itself needs no capture package or FFmpeg.
Python 3.13 x64, windows-capture 2.0.1, numpy 2.4.1, opencv-python 4.13.0.92,
FFmpeg / ffprobe 8.0.1. Example:
  python tools/record.py --pid 1234 --out demo.mp4 --seconds 40 --cursor
"""
import argparse
import ctypes as ct
from ctypes import wintypes as wt
from dataclasses import dataclass
import json

from pathlib import Path
import shutil
import subprocess
import tempfile
import threading
import time

from windows_capture import WindowsCapture

USER = ct.WinDLL("user32", use_last_error=True)
KERNEL = ct.WinDLL("kernel32", use_last_error=True)
DWM = ct.WinDLL("dwmapi")
USER.SetThreadDpiAwarenessContext.argtypes = [ct.c_void_p]
USER.SetThreadDpiAwarenessContext.restype = ct.c_void_p
USER.GetWindowThreadProcessId.argtypes = [wt.HWND,ct.POINTER(wt.DWORD)]
USER.GetClientRect.argtypes = [wt.HWND,ct.POINTER(wt.RECT)]
USER.GetWindowRect.argtypes = [wt.HWND,ct.POINTER(wt.RECT)]
USER.ClientToScreen.argtypes = [wt.HWND,ct.POINTER(wt.POINT)]
USER.IsWindowVisible.argtypes = USER.IsIconic.argtypes = [wt.HWND]
USER.GetWindow.argtypes = [wt.HWND,ct.c_uint]
USER.GetWindow.restype = wt.HWND
KERNEL.OpenProcess.argtypes = [wt.DWORD,wt.BOOL,wt.DWORD]
KERNEL.OpenProcess.restype = wt.HANDLE
KERNEL.QueryFullProcessImageNameW.argtypes = [
    wt.HANDLE,wt.DWORD,wt.LPWSTR,ct.POINTER(wt.DWORD)]
KERNEL.CloseHandle.argtypes = [wt.HANDLE]
DWM.DwmGetWindowAttribute.argtypes = [wt.HWND,wt.DWORD,ct.c_void_p,wt.DWORD]
CALLBACK = ct.WINFUNCTYPE(wt.BOOL,wt.HWND,wt.LPARAM)


def owner(hwnd):
    pid = wt.DWORD()
    USER.GetWindowThreadProcessId(hwnd,ct.byref(pid))
    return pid.value


def player_window(pid):
    proc = KERNEL.OpenProcess(0x1000,False,pid)
    if not proc:
        raise ct.WinError(ct.get_last_error())
    try:
        buf = ct.create_unicode_buffer(32768)
        length = wt.DWORD(len(buf))
        if not KERNEL.QueryFullProcessImageNameW(proc,0,buf,ct.byref(length)):
            raise ct.WinError(ct.get_last_error())
        if Path(buf.value).name.casefold() != "carmenta.exe":
            raise RuntimeError("PID must point to the running Carmenta.exe")
    finally:
        KERNEL.CloseHandle(proc)
    candidates = []
    @CALLBACK
    def collect(hwnd,_):
        if (owner(hwnd)==pid and USER.IsWindowVisible(hwnd)
                and not USER.IsIconic(hwnd) and not USER.GetWindow(hwnd,4)):
            rect = wt.RECT()
            if USER.GetClientRect(hwnd,ct.byref(rect)) and rect.right>=320 and rect.bottom>=200:
                candidates.append(hwnd)
        return True
    USER.EnumWindows(collect,0)
    if len(candidates)!=1:
        raise RuntimeError("Expected one visible, restored Carmenta window for the PID")
    return candidates[0]


@dataclass(frozen=True)
class Geometry:
    width: int
    height: int
    origin: tuple
    bounds: tuple

    def crop(self,w,h):
        # Some systems expose extended frame bounds, others use the outer
        # rectangle. All candidates refer to the same isolated WGC texture.
        if (w,h) == (self.width,self.height):
            return 0,0
        for x,y,r,b in self.bounds:
            if (r-x,b-y) != (w,h):
                continue
            dx,dy = self.origin[0]-x, self.origin[1]-y
            if dx>=0 and dy>=0 and dx+self.width<=w and dy+self.height<=h:
                return dx,dy
        raise RuntimeError(f"Unrecognized WGC dimensions {w}x{h} for client {self.width}x{self.height}")


def geometry(hwnd,pid):
    if owner(hwnd)!=pid or not USER.IsWindowVisible(hwnd) or USER.IsIconic(hwnd):
        raise RuntimeError("The window closed or was minimized")
    point,client = wt.POINT(),wt.RECT()
    if not USER.GetClientRect(hwnd,ct.byref(client)) or not USER.ClientToScreen(hwnd,ct.byref(point)):
        raise ct.WinError(ct.get_last_error())
    bounds = []
    rect = wt.RECT()
    if DWM.DwmGetWindowAttribute(hwnd,9,ct.byref(rect),ct.sizeof(rect))==0:
        bounds.append((rect.left,rect.top,rect.right,rect.bottom))
    if USER.GetWindowRect(hwnd,ct.byref(rect)):
        bounds.append((rect.left,rect.top,rect.right,rect.bottom))
    return Geometry(client.right,client.bottom,(point.x,point.y),tuple(bounds))


def capture(hwnd,pid,output,seconds,cursor):
    if not USER.SetThreadDpiAwarenessContext(-4):
        raise ct.WinError(ct.get_last_error())
    initial = geometry(hwnd,pid)
    w,h = initial.width & ~1,initial.height & ~1
    # Explicit HWND only. No monitor index, title matching or desktop fallback.
    source = WindowsCapture(window_hwnd=hwnd,cursor_capture=cursor)
    ready,closed = threading.Event(),threading.Event()
    latest = [None]
    errors = []
    last_copy = [0.]
    fps = 30
    num_frames = round(seconds*fps)

    @source.event
    def on_frame_arrived(frame,capture_control):
        try:
            t = time.monotonic()
            if t-last_copy[0] < .6/fps:
                return
            if owner(hwnd)!=pid:
                raise RuntimeError("Window identity changed")
            x,y = initial.crop(frame.width,frame.height)
            # Drop stale frames and keep only one owned contiguous BGRA copy.
            latest[0] = frame.frame_buffer[y:y+h,x:x+w,:].copy(order="C")
            last_copy[0] = t
            ready.set()
        except Exception as exc:
            if not errors:
                errors.append(exc)
            closed.set()
            ready.set()
            capture_control.stop()

    @source.event
    def on_closed():
        closed.set()
        ready.set()

    encoder = None
    controller = source.start_free_threaded()
    try:
        if not ready.wait(5):
            raise RuntimeError("WGC delivered no frames")
        if errors:
            raise errors[0]
        if closed.is_set():
            raise RuntimeError("Window closed before the first frame")
        command = [
            "ffmpeg","-hide_banner","-loglevel","error","-nostdin","-n",
            "-f","rawvideo","-pixel_format","bgra","-video_size",f"{w}x{h}",
            "-framerate",str(fps),"-i","pipe:0","-an",
            "-vf","scale=out_color_matrix=bt709:in_range=full:out_range=limited,format=yuv420p",
            "-color_primaries","bt709","-colorspace","bt709","-color_trc","bt709",
            "-c:v","libx264","-crf","16","-preset","veryfast","-threads","6",
            "-movflags","+faststart",str(output)]
        encoder = subprocess.Popen(command,stdin=subprocess.PIPE,creationflags=subprocess.CREATE_NO_WINDOW)
        start = time.monotonic()
        print(f"RECORDING {w}x{h} 30fps {num_frames} frames",flush=True)
        for n in range(num_frames):
            delay = start+n/fps-time.monotonic()
            if delay>0:
                closed.wait(delay)
            if errors:
                raise errors[0]
            if closed.is_set():
                raise RuntimeError("Closed before the end")
            if n%6==0 and geometry(hwnd,pid)!=initial:
                raise RuntimeError("Window moved or resized during recording")
            if delay < -1.5:
                raise RuntimeError("Encoder exceeded 1.5s backlog, use a smaller window")
            # WGC emits no frames for a still window. Sampling latest at a
            # fixed cadence preserves elapsed time even when there is no motion.
            encoder.stdin.write(memoryview(latest[0]).cast("B"))
    finally:
        try:
            if not controller.is_finished():
                controller.stop()
        finally:
            if encoder:
                try:
                    encoder.stdin.close()
                finally:
                    try:
                        status = encoder.wait(timeout=12)
                    except subprocess.TimeoutExpired:
                        encoder.kill()
                        encoder.wait()
                        raise
    if status:
        raise RuntimeError(f"FFmpeg failed with code {status}")
    result = json.loads(subprocess.check_output([
        "ffprobe","-v","error","-of","json","-show_entries",
        "stream=codec_name,width,height,nb_frames:format=duration",str(output)],
        creationflags=subprocess.CREATE_NO_WINDOW))
    if (len(result["streams"])!=1 or result["streams"][0].get("codec_name")!="h264"
            or int(result["streams"][0].get("nb_frames",0))!=num_frames):
        raise RuntimeError("Unexpected stream or frame count")
    print(json.dumps(result),flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pid",type=int,required=True)
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--seconds",type=int,default=40,choices=range(1,61),metavar="1..60")
    parser.add_argument("--cursor",action="store_true")
    args = parser.parse_args()
    path = args.out.resolve()
    if args.pid<=0 or args.pid>0xffffffff:
        parser.error("A positive Windows PID is required")
    if path.exists() or path.suffix.lower()!=".mp4" or not path.parent.is_dir():
        parser.error("Choose a fresh .mp4 path in an existing folder")
    if not all(shutil.which(name) for name in ("ffmpeg","ffprobe")):
        parser.error("FFmpeg and ffprobe must be on PATH")
    if not USER.SetThreadDpiAwarenessContext(-4):
        raise ct.WinError(ct.get_last_error())
    hwnd = player_window(args.pid)
    with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
        staged = Path(tmp)/"window.mp4"
        capture(hwnd,args.pid,staged,args.seconds,args.cursor)
        # On Windows rename fails if the destination has appeared in between.
        staged.rename(path)


if __name__ == "__main__":
    try:
        main()
    except (RuntimeError,OSError,subprocess.SubprocessError) as exc:
        raise SystemExit(str(exc)) from None
