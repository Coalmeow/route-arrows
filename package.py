"""Packs a release of Route Arrows into build/release-<version>/, after ./build.sh.

Run it as `python3 -I package.py`. It needs Python 3 and nothing else, and writes only under build/:

- RouteArrows-<version>.zip: RouteArrows.asi, README.md, LICENSE and THIRD-PARTY-NOTICES.txt.
- RouteArrows-<version>-with-ViceHook.zip: the same, with the official ViceHook.dll of the release pinned below,
  unchanged, and ViceHook's LICENSE and NOTICE.md. Every name in it is its own, so that unzipping it into a mods
  folder writes over nothing but an older copy of itself.
- SHA256SUMS.txt: the checksums of the two zips, of RouteArrows.asi and of ViceHook.dll.

The ViceHook release zip is downloaded once into build/vicehook/, and used only after its sha256 was checked. The
same input gives the same bytes.
"""
import hashlib
import http.client
import io
import os
import re
import sys
import urllib.request
import zipfile

# The ViceHook release that the with-ViceHook zip carries. To raise it, after Route Arrows was tried on that release:
# set its version and URL and the two hashes its release page gives (the zip's and bin\ViceHook.dll's), then name
# the new version in README.md and THIRD-PARTY-NOTICES.txt (this script refuses to run until they do).
VICEHOOK_VERSION = "0.14.0"
VICEHOOK_URL = "https://github.com/0x000NULL/vicehook/releases/download/v0.14.0/ViceHook-0.14.0-windows-x64.zip"
VICEHOOK_ZIP_SHA256 = "c49565a51da332bc838ce322700faa8c8259f4898b311d6ed2ce27e52a61a6f4"
VICEHOOK_DLL_SHA256 = "db1dd0e7248a0ffa6cf22029a7b07bd73363ca6309f4d92b6ab5569efecaf8bc"

ZIP_DATE = (2026, 12, 17, 0, 0, 0)  # every member's date, so that two runs give the same bytes
DOWNLOAD_TIMEOUT = 60  # seconds the download may wait for data

ROOT = os.path.dirname(os.path.abspath(__file__))


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def read(rel):
    with open(os.path.join(ROOT, rel), "rb") as f:
        return f.read()


def vicehook_zip():
    """The pinned ViceHook zip's bytes: the cached copy when its hash is right, else a checked download."""
    name = VICEHOOK_URL.rsplit("/", 1)[1]
    cache = os.path.join("build", "vicehook", name)
    try:
        data = read(cache)
        if sha256(data) == VICEHOOK_ZIP_SHA256:
            return data
        print(f"{cache} has the wrong sha256: downloading it again")
    except FileNotFoundError:
        print(f"downloading {VICEHOOK_URL}")
    part = os.path.join(ROOT, cache + ".part")
    try:
        os.makedirs(os.path.dirname(part), exist_ok=True)
        with urllib.request.urlopen(VICEHOOK_URL, timeout=DOWNLOAD_TIMEOUT) as r:
            data = r.read()
        with open(part, "wb") as f:
            f.write(data)
    except (OSError, http.client.HTTPException, ValueError) as e:
        remove(part)
        sys.exit(f"expected {name} (sha256 {VICEHOOK_ZIP_SHA256}) from {VICEHOOK_URL}, but the download failed: {e}")
    got = sha256(data)
    if got != VICEHOOK_ZIP_SHA256:
        remove(part)
        sys.exit(f"expected {name} with sha256 {VICEHOOK_ZIP_SHA256}, but the download from {VICEHOOK_URL} has {got}")
    os.replace(part, os.path.join(ROOT, cache))
    return data


def remove(path):
    try:
        os.remove(path)
    except FileNotFoundError:
        pass


def vicehook_files():
    """ViceHook.dll, LICENSE and NOTICE.md out of the checked zip, the DLL checked against the pin."""
    with zipfile.ZipFile(io.BytesIO(vicehook_zip())) as z:
        try:
            dll, licence, notice = (z.read(n) for n in ("bin/ViceHook.dll", "LICENSE", "NOTICE.md"))
        except KeyError as e:
            sys.exit(f"the ViceHook {VICEHOOK_VERSION} zip has no {e}")
    got = sha256(dll)
    if got != VICEHOOK_DLL_SHA256:
        sys.exit(f"expected bin/ViceHook.dll with sha256 {VICEHOOK_DLL_SHA256}, but the zip holds {got}")
    return dll, licence, notice


def make_zip(members):
    """A flat zip of (name, bytes) in the given order: fixed date, deflate 9, mode 0644, no extra fields."""
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        for name, data in members:
            info = zipfile.ZipInfo(name, date_time=ZIP_DATE)
            info.create_system = 3  # Unix, so that the mode below is the one read back
            info.external_attr = 0o100644 << 16
            z.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
    return buf.getvalue()


def main():
    m = re.search(rb'constexpr char kVersion\[\] = "([0-9A-Za-z.+-]+)";', read("route_probe.cpp"))
    if not m:
        sys.exit('route_probe.cpp has no line constexpr char kVersion[] = "<version>";')
    version = m.group(1).decode()
    try:
        asi = read("build/RouteArrows.asi")
    except FileNotFoundError:
        sys.exit("build/RouteArrows.asi is missing: run ./build.sh first")
    if version.encode() + b"\0" not in asi:
        sys.exit(f"build/RouteArrows.asi is not version {version}, the one in route_probe.cpp: run ./build.sh first")
    readme, licence, notices = read("README.md"), read("LICENSE"), read("THIRD-PARTY-NOTICES.txt")
    for name, text in (("README.md", readme), ("THIRD-PARTY-NOTICES.txt", notices)):
        if f"ViceHook {VICEHOOK_VERSION}".encode() not in text:
            sys.exit(f"{name} does not name ViceHook {VICEHOOK_VERSION}, the release this script packs")
    dll, vh_licence, vh_notice = vicehook_files()

    plain = make_zip([("RouteArrows.asi", asi), ("README.md", readme), ("LICENSE", licence),
                      ("THIRD-PARTY-NOTICES.txt", notices)])
    full = make_zip([("RouteArrows.asi", asi), ("ViceHook.dll", dll), ("ViceHook-LICENSE.txt", vh_licence),
                     ("ViceHook-NOTICE.md", vh_notice), ("RouteArrows-README.md", readme),
                     ("RouteArrows-LICENSE.txt", licence), ("RouteArrows-THIRD-PARTY-NOTICES.txt", notices)])
    zips = ((f"RouteArrows-{version}.zip", plain), (f"RouteArrows-{version}-with-ViceHook.zip", full))
    sums = "".join(f"{sha256(d)}  {n}\n" for n, d in zips + (("RouteArrows.asi", asi), ("ViceHook.dll", dll)))

    out = os.path.join("build", f"release-{version}")
    os.makedirs(os.path.join(ROOT, out), exist_ok=True)
    for name, data in zips + (("SHA256SUMS.txt", sums.encode()),):
        with open(os.path.join(ROOT, out, name), "wb") as f:
            f.write(data)
        print(f"{sha256(data)}  {out}/{name}")
    print(f"packed ViceHook {VICEHOOK_VERSION} (ViceHook.dll {VICEHOOK_DLL_SHA256})")


if __name__ == "__main__":
    main()
