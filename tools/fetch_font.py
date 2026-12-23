#!/usr/bin/env python3
"""Download the latest Fusion Pixel 10px monospaced zh_hans BDF font.

Run once before the first build (or after deleting the fetched font):

    python tools/fetch_font.py

The font is fetched from the upstream GitHub release of
https://github.com/TakWolf/fusion-pixel-font and stored in
third_party/fusion-pixel-font/ (gitignored; not redistributed in the repo).
Requires network access; Python standard library only.
"""

import argparse
import io
import json
import os
import sys
import tempfile
import urllib.request
import zipfile
from pathlib import Path

API_URL = "https://api.github.com/repos/TakWolf/fusion-pixel-font/releases/latest"
ASSET_PREFIX = "fusion-pixel-font-10px-monospaced-bdf-"
TARGET_BDF = "fusion-pixel-10px-monospaced-zh_hans.bdf"
TARGET_LICENSE = "OFL.txt"


def http_get(url, dest=None, timeout=120):
    req = urllib.request.Request(url, headers={"User-Agent": "c210-fw-font-fetcher"})
    with urllib.request.urlopen(req, timeout=timeout) as resp:
        if dest is None:
            return resp.read()
        with open(dest, "wb") as f:
            while True:
                chunk = resp.read(1024 * 64)
                if not chunk:
                    break
                f.write(chunk)
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--force", action="store_true", help="re-download even if the BDF already exists")
    args = ap.parse_args()

    repo_root = Path(__file__).resolve().parent.parent
    out_dir = repo_root / "third_party" / "fusion-pixel-font"
    bdf_path = out_dir / TARGET_BDF

    if bdf_path.exists() and not args.force:
        print(f"font already present: {bdf_path}")
        return 0

    print("querying latest release ...")
    try:
        release = json.loads(http_get(API_URL).decode("utf-8"))
    except Exception as exc:
        print(f"error: failed to query GitHub release: {exc}", file=sys.stderr)
        return 1

    tag = release.get("tag_name", "?")
    asset = None
    for item in release.get("assets", []):
        name = item.get("name", "")
        if name.startswith(ASSET_PREFIX) and name.endswith(".zip"):
            asset = item
            break
    if asset is None:
        print("error: 10px monospaced BDF asset not found in latest release", file=sys.stderr)
        return 1

    print(f"downloading {asset['name']} ({tag}) ...")
    tmp = tempfile.NamedTemporaryFile(delete=False, suffix=".zip")
    tmp.close()
    try:
        try:
            http_get(asset["browser_download_url"], dest=tmp.name, timeout=300)
        except Exception as exc:
            print(f"error: download failed: {exc}", file=sys.stderr)
            return 1

        out_dir.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(tmp.name) as zf:
            names = zf.namelist()
            bdf_name = next((n for n in names if os.path.basename(n) == TARGET_BDF), None)
            if bdf_name is None:
                print("error: zh_hans BDF not found in archive", file=sys.stderr)
                return 1
            with zf.open(bdf_name) as src, open(bdf_path, "wb") as dst:
                dst.write(src.read())
            lic_name = next((n for n in names if os.path.basename(n) == TARGET_LICENSE and "/" not in n.strip("/")), None)
            if lic_name is not None:
                with zf.open(lic_name) as src, open(out_dir / TARGET_LICENSE, "wb") as dst:
                    dst.write(src.read())
        print(f"saved {bdf_path} ({bdf_path.stat().st_size} bytes, release {tag})")
    finally:
        try:
            os.unlink(tmp.name)
        except OSError:
            pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
