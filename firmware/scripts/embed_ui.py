"""PlatformIO pre-build step: pack web/index.html (the whole web interface, with the languages of
web/lang/ put in) into src/ui.h, gzipped, which is also how it is served."""
import gzip
import hashlib
import os
import sys

Import("env")  # noqa: F821  (provided by PlatformIO)

ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
sys.path.insert(0, os.path.join(ROOT, "scripts"))
from ui_page import page as build_page, langs  # noqa: E402



def array(name, data):
    rows = [", ".join(str(b) for b in data[i:i + 24]) for i in range(0, len(data), 24)]
    return f"static const uint8_t {name}[] PROGMEM = {{\n    " + ",\n    ".join(rows) + "\n};\n"


def etag(data):
    return "\"\\\"%s\\\"\"" % hashlib.sha1(data).hexdigest()[:16]


page = build_page(ROOT)
packed = gzip.compress(page.encode("utf-8"), 9, mtime=0)
other = {code: gzip.compress(text.encode("utf-8"), 9, mtime=0) for code, text in langs(ROOT).items() if code != "en"}
with open(os.path.join(ROOT, "src", "ui.h"), "w") as out:
    out.write("// Generated from web/ by scripts/embed_ui.py: the web interface and its languages, gzipped. Do not edit.\n"
              "#pragma once\n#include <Arduino.h>\n\n"
              f"static const uint32_t UI_SIZE = {len(packed)};\n"
              f"static const char UI_ETAG[] = {etag(packed)};\n" + array("UI", packed))
    for n, data in enumerate(other.values()):
        out.write(array(f"UI_LANG_{n}", data))
    out.write("struct UiLang { const char *path; const uint8_t *data; uint32_t size; const char *etag; };\n"
              "static const UiLang UI_LANGS[] = {\n" + "".join(f'    {{"/lang/{code}.json", UI_LANG_{n}, {len(data)}, {etag(data)}}},\n'
                                                          for n, (code, data) in enumerate(other.items())) + "};\n")
print(f"web interface: {len(page)} bytes, {len(packed)} gzipped; {len(other)} more languages, {sum(map(len, other.values()))} gzipped")
