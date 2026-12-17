#!/usr/bin/env python3
"""Every text of docs/index.html, privacy.html and roms.html has a translation in each docs/lang/<code>.json, with the same HTML in it.

    python3 tools/check_lang.py          checks, and rewrites docs/lang/en.json from the pages
"""
import json, pathlib, re, sys

docs = pathlib.Path(__file__).resolve().parent.parent / "docs"
english = {}
for name in ("index.html", "privacy.html", "roms.html"):
    page = (docs / name).read_text()
    for m in re.finditer(r'<(\w+)([^>]*?)data-i="([^"]+)"([^>]*)>(.*?)</\1>', page, re.S):
        english[m.group(3)] = m.group(5).strip()
    for m in re.finditer(r'data-i-alt="([^"]+)"[^>]*?alt="([^"]*)"', page):
        english[m.group(1)] = m.group(2)
    for m in re.finditer(r'data-by="([^"]*)"\s+data-i-by="([^"]+)"', page):
        english[m.group(2)] = m.group(1)
(docs / "lang" / "en.json").write_text(json.dumps(english, ensure_ascii=False, indent=1) + "\n")
SCRIPT = {"meta_description"}  # texts only a script uses
tags = lambda text: sorted(re.findall(r"<[^>]+>", text))
bad = 0
for path in sorted((docs / "lang").glob("*.json")):
    if path.name == "en.json":
        continue
    other = json.loads(path.read_text())
    for key in english:
        if key not in other:
            bad += 1; print(f"{path.name}: {key} is missing")
        elif tags(other[key]) != tags(english[key]):
            bad += 1; print(f"{path.name}: {key} has different HTML")
    for key in other.keys() - english.keys() - SCRIPT:
        bad += 1; print(f"{path.name}: {key} is not on the page")
    for key in SCRIPT - other.keys():
        bad += 1; print(f"{path.name}: {key} is missing")
print(f"{len(english)} texts, {bad} problems")
sys.exit(1 if bad else 0)
