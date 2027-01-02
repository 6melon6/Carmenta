"""Conservative static scan of application sources, including comments/strings.

Run: python tools/audit.py
Use --json for a machine-readable inventory. A zero result only establishes
absence of unreviewed matches in the listed files. Dynamically loaded code,
third-party behavior and actual Shell history require separate verification.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

RULES = {
    "system-dialog": (
        r"\b(?:IFile(?:Open|Save)?Dialog\w*|CLSID_File(?:Open|Save)Dialog|"
        r"(?:GetOpenFileName|GetSaveFileName|SHBrowseForFolder|PickIconDlg)[AW]?|"
        r"File(?:Open|Save)Picker|FolderPicker|Q?FileDialog|FolderDialog|"
        r"QPlatformFileDialogHelper|QWindowsNativeFileDialog|QtQuick\.Dialogs|"
        r"Qt\.labs\.platform)\b"
    ),
    "recent-shell": (
        r"\b(?:SHAddToRecentDocs|ShellExecute(?:Ex)?[AW]?|IFileOperation\w*|"
        r"SHFileOperation[AW]?|SHOpenFolderAndSelectItems|Shell_NotifyIcon[AW]?|"
        r"ICustomDestinationList|IApplicationDestinations|IApplicationDocumentLists|"
        r"IObjectCollection|QWinJumpList\w*|SHARD_\w+|RecentDocs|AutomaticDestinations|"
        r"CustomDestinations|QSystemTrayIcon|IToastNotification\w*|"
        r"ToastNotificationManager|UserActivityChannel|UserActivitySession)\b"
    ),
    "shell-enumeration": (
        r"\b(?:IThumbnailProvider|IThumbnailCache|IExtractImage2?|IShellItem\w*|"
        r"IShellFolder2?|IPreviewHandler\w*|SHGetDesktopFolder|SHGetFileInfo[AW]?|"
        r"SHCreateItem\w*|SHParseDisplayName|SHGetImageList|SHGetPropertyStore\w*|"
        r"IPropertyStore\w*|QFileSystemModel|QFileIconProvider|FolderListModel)\b"
    ),
    "external-launch": (
        r"\b(?:QDesktopServices|openUrlExternally|QProcess|WinExec|"
        r"CreateProcess(?:AsUser|WithLogon|WithToken)?[AW]?|"
        r"_?w?system(?=\s*\()|_?w?popen(?=\s*\()|"
        r"explorer\.exe|mpv\.exe|vlc\.exe|wmplayer\.exe)\b"
    ),
    "network-web": (
        r"\b(?:QNetworkAccessManager|QNetworkRequest|QTcpSocket|QUdpSocket|"
        r"QWebEngine\w*|QtWebEngine\w*|WebView2?\w*|XMLHttpRequest|"
        r"WinHttp\w*|InternetOpen\w*|InternetConnect\w*|URLDownloadToFile[AW]?|"
        r"WSAStartup|(?:https?|rtsp|rtmp|ftp|smb|wss?)://)"
    ),
    "system-modification": (
        r"\b(?:Reg(?:Set|Create|Delete)\w*|SHSetValue[AW]?|RegisterHotKey|"
        r"RegisterApplicationRestart|IShellLink[AW]?|ITaskService|"
        r"CreateService[AW]?|SetFileAttributes[AW]?|SetFileTime|"
        r"SetFileInformationByHandle|MoveFile(?:Ex)?[AW]?|DeleteFile[AW]?)\b"
    ),
}


def audit(root):
    files, hits, missing = [], [], []
    for folder in ("src","qml"):
        count = len(files)
        for path in sorted((root/folder).rglob("*")):
            if path.suffix.lower() not in {
                    ".cpp",".c",".cc",".cxx",".h",".hpp",".inl",".def",".qml",".js",".mjs",".qrc"}:
                continue
            name = path.relative_to(root).as_posix()
            blob = path.read_bytes()
            source = blob.decode("utf-8-sig")
            files.append({"path":name,"sha256":hashlib.sha256(blob).hexdigest()})
            for rule, pattern in RULES.items():
                for m in re.finditer(pattern,source,re.IGNORECASE):
                    # The single user-confirmed, same-directory rename has a
                    # separate audit boundary. No other file mutator is exempt.
                    if (rule=="system-modification" and name=="src/Library.cpp"
                            and source.count("SetFileInformationByHandle")==1
                            and source.startswith("SetFileInformationByHandle(handle.get(), FileRenameInfo, info, length)",m.start())
                            and "info->ReplaceIfExists = FALSE;" in source):
                        continue
                    hits.append({"file":name,"line":1+source.count("\n",0,m.start()),
                                 "rule":rule,"token":m.group(0)})
        if count == len(files):
            missing.append(folder)
    return {"files":files,"hits":hits,"missing":missing,"rules":list(RULES)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root",type=Path,default=Path(__file__).resolve().parents[1])
    parser.add_argument("--json",action="store_true")
    options = parser.parse_args()
    result = audit(options.root)
    if options.json:
        print(json.dumps(result,indent=2))
    else:
        print(f"{len(result['files'])} source files, {len(RULES)} rule groups, {len(result['hits'])} hits")
        for item in result["hits"]:
            print("{file}:{line} [{rule}] {token}".format(**item))
        for name in result["missing"]:
            print("Missing/empty scope:",name)
    return 2 if result["missing"] else 1 if result["hits"] else 0


if __name__ == "__main__":
    sys.exit(main())
