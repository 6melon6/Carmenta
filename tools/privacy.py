"""Read-only Windows Recent/Jump List/RecentDocs inventory and comparison.

python tools/privacy.py snapshot work/before.json
# Exercise the app, close it, allow Shell writes to settle.
python tools/privacy.py compare work/before.json --out work/delta.json

Only salted IDs, hashes, timestamps, and fixture-hit booleans leave memory.
Exit code 0 = no changes, 2 = changes, 3 = incomplete coverage. A change
does not in itself establish which process made it. Run in an idle session.
"""
import argparse

from datetime import datetime, timezone
import hashlib
import hmac
import json
import os
from pathlib import Path
import secrets
import sys
import winreg

BASE = Path(os.environ["APPDATA"]) / "Microsoft/Windows/Recent"
REG = r"Software\Microsoft\Windows\CurrentVersion\Explorer\RecentDocs"
SCOPES = ("Recent", "AutomaticDestinations", "CustomDestinations", "RecentDocs")
MARKERS = ("CarmentaProbe", "JP-01 琥珀山谷", "JP-02 苍青群岛", "JP-03 暮色星河",
           "CarmentaMatrix", "CarmentaCaption", "CarmentaBroken")


def sample(salt, markers):
    entries = {k:{} for k in SCOPES}
    roots = {k:"present" for k in SCOPES}
    errors = []
    needles = [marker.encode(enc).lower() for marker in markers
               for enc in ("utf-16le", "utf-8", "gb18030")]
    overlap = max(map(len, needles))
    hits = lambda data: any(x in data for x in needles)

    def digest(data):
        return hmac.new(salt, data, hashlib.sha256).hexdigest()

    def keyid(name):
        return digest(name.casefold().encode("utf-16le", "surrogatepass"))

    def record_error(scope, which, error):
        errors.append({"scope":scope, "id":keyid(which)[:16],
                       "reason":getattr(error, "winerror", None) or type(error).__name__})

    def files(path, scope):
        try:
            with os.scandir(path) as scan:
                for found in scan:
                    rel = str(Path(found.path).relative_to(BASE))
                    sub = found.name if scope == SCOPES[0] and found.name in SCOPES[1:3] else scope
                    try:
                        stat = found.stat(follow_symlinks=False)
                        if stat.st_file_attributes & 0x400:
                            raise ValueError("reparse point")
                        if found.is_dir(follow_symlinks=False):
                            files(found.path, sub)
                            continue
                        mac = hmac.new(salt,digestmod=hashlib.sha256)
                        hit = hits(rel.encode("utf-16le","surrogatepass").lower())
                        tail = b""
                        with open(found.path,"rb") as f:
                            for block in iter(lambda:f.read(256*1024), b""):
                                mac.update(block)
                                data = tail + block.lower()
                                if not hit:
                                    hit = hits(data)
                                tail = data[-overlap:]
                            end_stat = os.fstat(f.fileno())
                        if end_stat.st_mtime_ns != stat.st_mtime_ns or end_stat.st_size != stat.st_size:
                            raise RuntimeError("file changed during snapshot")
                        entries[sub][keyid(rel)] = {
                            "digest":mac.hexdigest(), "mtime_ns":stat.st_mtime_ns,
                            "bytes":stat.st_size, "attributes":stat.st_file_attributes, "marker":hit}
                    except (OSError,RuntimeError,ValueError) as exc:
                        record_error(sub,rel,exc)
        except OSError as exc:
            record_error(scope,str(path),exc)

    def registry(subkey=""):
        section = SCOPES[3]
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER,REG+subkey,0,winreg.KEY_READ) as key:
                children, values, timestamp = winreg.QueryInfoKey(key)
                entries[section][keyid("K"+subkey)] = {
                    "mtime_100ns":timestamp, "marker":hits(subkey.encode("utf-16le").lower())}
                for n in range(values):
                    name, value, kind = winreg.EnumValue(key, n)
                    if isinstance(value,bytes):
                        data = value
                    elif isinstance(value,str):
                        data = value.encode("utf-16le","surrogatepass")
                    else:
                        data = repr(value).encode("utf-16le","surrogatepass")
                    ref = "V"+subkey+"\0"+name
                    entries[section][keyid(ref)] = {
                        "type":kind, "digest":digest(data),
                        "marker":hits(data.lower()) or hits(ref.encode("utf-16le").lower())}
                for n in range(children):
                    registry(subkey+"\\"+winreg.EnumKey(key,n))
                if (children,values,timestamp) != winreg.QueryInfoKey(key):
                    raise RuntimeError("key changed during snapshot")
        except FileNotFoundError as exc:
            if subkey:
                record_error(section,subkey,exc)
            else:
                roots[section]="absent"
        except (OSError,RuntimeError) as exc:
            record_error(section,subkey,exc)

    for i,name in enumerate(SCOPES[:3]):
        location = BASE / name if i else BASE
        try:
            info = location.stat(follow_symlinks=False)
            if info.st_file_attributes & 0x400:
                roots[name]="reparse"
                record_error(name, ".", ValueError())
        except FileNotFoundError:
            roots[name]="absent"
        except OSError as exc:
            record_error(name,".",exc)
    if roots["Recent"] == "present":
        files(BASE,"Recent")
    registry()
    return {
        "schema":1, "utc":datetime.now(timezone.utc).isoformat(), "salt":salt.hex(),
        "root_id":keyid(str(BASE)), "roots":roots, "items":entries, "errors":errors}


def delta(before,after):
    if before["root_id"] != after["root_id"] or before["schema"] != after["schema"]:
        raise SystemExit("Run both steps under the same profile and with the same script version.")
    report = {"start_utc":before["utc"], "end_utc":after["utc"],
              "incomplete":bool(before["errors"] or after["errors"]),
              "errors_before":before["errors"],"errors_after":after["errors"],
              "changes":0, "new_marker_hits":0, "scopes":{}}
    for name in SCOPES:
        old,new = before["items"][name],after["items"][name]
        row = {"root_before":before["roots"][name], "root_after":after["roots"][name],
               "before":len(old), "after":len(new),
               "added":0, "changed":0, "removed":0, "details":[]}
        report["changes"] += row["root_before"] != row["root_after"]
        for ident in sorted(set(old) | set(new)):
            a,b = old.get(ident),new.get(ident)
            if a == b:
                continue
            op = "added" if a is None else "removed" if b is None else "changed"
            row[op]+=1
            report["changes"] += 1
            prev,now = bool(a and a["marker"]),bool(b and b["marker"])
            report["new_marker_hits"] += now and not prev
            row["details"].append({"id":ident[:16], "change":op,
                                  "marker_before":prev,"marker_after":now})
        report["scopes"][name] = row
    return report


def save(path, obj):
    data = json.dumps(obj, indent=2, ensure_ascii=True)
    if path:
        target = Path(path).resolve()
        if target.is_relative_to(BASE.resolve()):
            raise SystemExit("Use a fresh file outside Recent.")
        with target.open("x",encoding="utf-8") as output:
            output.write(data+"\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode",choices=("snapshot","compare"))
    parser.add_argument("baseline",type=Path)
    parser.add_argument("--out",type=Path,help="Optional fresh path for the comparison report")
    args = parser.parse_args()
    if args.mode == "snapshot":
        if args.out:
            parser.error("--out is for compare")
        result = sample(secrets.token_bytes(32),MARKERS)
        save(args.baseline,result)
        print(json.dumps({"utc":result["utc"], "roots":result["roots"],
                         "counts":{k:len(v) for k,v in result["items"].items()},
                         "errors":result["errors"]},indent=2))
        return 3 if result["errors"] else 0
    before = json.loads(args.baseline.read_text(encoding="utf-8"))
    after = sample(bytes.fromhex(before["salt"]),MARKERS)
    result = delta(before,after)
    save(args.out,result)
    print(json.dumps(result,indent=2))
    return 3 if result["incomplete"] else 2 if result["changes"] else 0


if __name__ == "__main__":
    sys.exit(main())
