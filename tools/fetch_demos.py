#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The audio files a page links to, into rec/ (recordings of a real ESQ-1 to compare the engine with).

    tools/fetch_demos.py [URL] [--list] [--dir rec]

Reads the page (default: Synthmania's ESQ-1 page), finds every link to an .mp3 / .wav / .ogg / .m4a, and
downloads the ones not yet in the directory, one every second and a half. --list only prints them.
It says what it is (a script, no browser's name): a site that refuses scripts refuses this one, and then the
files are for a browser to fetch. The recordings are their owners': rec/ is not kept in git."""
import re, sys, time, urllib.error, urllib.parse, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PAGE = "https://synthmania.com/esq-1.htm"
HEADERS = {"User-Agent": "esq-demo-fetch/1.0 (a personal script; one file every 1.5 s)",
           "Accept": "text/html,audio/*;q=0.9,*/*;q=0.8"}
AUDIO = re.compile(r"""(?:href|src)\s*=\s*["']([^"']+\.(?:mp3|wav|ogg|m4a))["']""", re.I)


def get(url):
    with urllib.request.urlopen(urllib.request.Request(url, headers=HEADERS), timeout=60) as r:
        return r.read()


def main():
    a = sys.argv[1:]
    only_list = "--list" in a
    out = ROOT / (a[a.index("--dir") + 1] if "--dir" in a else "rec")
    urls = [v for v in a if v.startswith("http")]
    page = urls[0] if urls else PAGE
    try:
        html = get(page).decode("latin-1")
    except urllib.error.HTTPError as e:
        raise SystemExit(f"fetch_demos: {page}: HTTP {e.code} {e.reason}. The site does not serve this script: "
                         f"save the files with a browser into {out}/")
    links = sorted({urllib.parse.urljoin(page, m) for m in AUDIO.findall(html)})
    print(f"{page}: {len(links)} audio files")
    if only_list or not links:
        print("\n".join(links))
        return
    out.mkdir(exist_ok=True)
    got = 0
    for i, u in enumerate(links):
        f = out / urllib.parse.unquote(u.rsplit("/", 1)[1])
        if f.exists() and f.stat().st_size:
            continue
        try:
            f.write_bytes(get(u))
        except urllib.error.HTTPError as e:
            print(f"  {u}: HTTP {e.code}")
            continue
        got += 1
        print(f"  {i + 1}/{len(links)} {f.name} ({f.stat().st_size // 1024} KB)")
        time.sleep(1.5)
    print(f"{got} downloaded into {out}/")


if __name__ == "__main__":
    main()
