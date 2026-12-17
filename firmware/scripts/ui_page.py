"""The web interface as it is served: web/index.html with English (the texts every other language falls back on),
the list of the other languages and the fonts of web/*.woff2 put in. Each other language is its own file,
/lang/<code>.json, fetched by the page when it is the one picked: the page stays small for the ESP32's Wi-Fi."""
import base64
import json
import os


def langs(root):
    """{code: the language's texts as compact JSON}, from web/lang/."""
    folder = os.path.join(root, "web", "lang")
    return {name[:-5]: json.dumps(json.load(open(os.path.join(folder, name), encoding="utf-8")), ensure_ascii=False, separators=(",", ":"))
            for name in sorted(os.listdir(folder)) if name.endswith(".json")}


def page(root):
    html = open(os.path.join(root, "web", "index.html"), encoding="utf-8").read()
    texts = langs(root)
    for mark in ("/*LANGS*/{}", "/*LANG_CODES*/[]"):
        assert html.count(mark) == 1, "web/index.html must have one %s" % mark
    for name in sorted(os.listdir(os.path.join(root, "web"))):
        if name.endswith(".woff2"):
            use = "url(%s)" % name
            assert html.count(use) == 1, "web/index.html must use %s once" % name
            html = html.replace(use, "url(data:font/woff2;base64,%s)" % base64.b64encode(open(os.path.join(root, "web", name), "rb").read()).decode())
    mark = open(os.path.join(root, "web", "mark.svg"), encoding="utf-8").read().strip()
    assert html.count("<!--MARK-->") >= 1, "web/index.html must have <!--MARK-->"
    html = html.replace("<!--MARK-->", mark)
    return html.replace("/*LANGS*/{}", '{"en":%s}' % texts["en"]).replace("/*LANG_CODES*/[]", json.dumps(sorted(texts)))
