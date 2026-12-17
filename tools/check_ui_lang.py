#!/usr/bin/env python3
"""Every key the Link's page uses (firmware/web/index.html: T("key") and data-t="key") is in
en.json, and every firmware/web/lang/<code>.json has exactly en.json's keys, with the same %s count.

    python3 tools/check_ui_lang.py
"""
import json, pathlib, re, sys

web = pathlib.Path(__file__).resolve().parent.parent / "firmware" / "web"
page = (web / "index.html").read_text(encoding="utf-8")
used = set(re.findall(r"""\bT\(["']([\w-]+)["']\)""", page)) | set(re.findall(r'data-t="([\w-]+)"', page))
english = json.loads((web / "lang" / "en.json").read_text(encoding="utf-8"))
bad = [f"en.json: {k!r} is used by the page and missing" for k in sorted(used - english.keys())]
files = sorted((web / "lang").glob("*.json"))
for path in files:
    other = json.loads(path.read_text(encoding="utf-8"))
    bad += [f"{path.name}: {k!r} is missing" for k in sorted(english.keys() - other.keys())]
    bad += [f"{path.name}: {k!r} is not in en.json" for k in sorted(other.keys() - english.keys())]
    bad += [f"{path.name}: {k!r} has a different number of %s" for k, v in other.items()
            if isinstance(v, str) and k in english and v.count("%s") != str(english[k]).count("%s")]
print("\n".join(bad + [f"{len(english)} texts, {len(files)} languages, {len(bad)} problems"]))
sys.exit(1 if bad else 0)
