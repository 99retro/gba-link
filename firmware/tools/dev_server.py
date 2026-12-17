#!/usr/bin/env python3
"""The Link's page on a computer, with a made-up GBA behind it: python3 tools/dev_server.py [port], then open
http://localhost:8790/. The page is the one the firmware serves (scripts/ui_page.py); the API answers with a game
running (The Minish Cap), a library, save copies, Drive and Discord linked. Nothing here talks to a real Link."""
import json
import os
import sys
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "scripts"))
from ui_page import langs, page  # noqa: E402

NOW = int(time.time())
BADGE = "https://media.retroachievements.org/Badge/%s.png"
STATUS = {
    "version": "0.2.0", "uptime": 5400, "time": NOW, "lang": "en", "tz": "<-03>3", "memory": 92, "psram": 7210,
    "flash": {"used": 212, "total": 6912}, "agent": {"gap_us": 100},
    "wifi": {"setup": False, "ssid": "MyWiFi", "ip": "192.168.31.101", "rssi": -55, "mac": "C4:9E:7E:13:2B:2C"},
    "ra": {"status": "playing The Legend of Zelda: The Minish Cap", "user": "hudsonbrendon", "login": 0, "score": 4210,
           "game": "The Legend of Zelda: The Minish Cap", "header": "GBAZELDA MC", "key": "BZME00D8", "present": True,
           "need_hash": False, "loaded": True, "id": 2766, "icon": "https://media.retroachievements.org/Images/040395.png",
           "presence": "Exploring Hyrule Town · 4 hearts", "unlocked": 12, "total": 66, "points": 140,
           "unlock": {"title": "Kinstone Fusion", "description": "Fuse a Kinstone", "points": 5, "badge": BADGE % "112345", "at": NOW - 40, "n": 1},
           "words": 45, "frame_ms": 83, "frames": 18234, "aborted": 3, "link_words": 1003000, "link_repeats": 2300, "link_mismatches": 41, "agent": 3},
    "mqtt": "192.168.31.10:1883 connected",
    "discord": {"state": "on", "code": "", "url": "", "expires": 0, "account": "hudson", "error": "",
                "shown": {"name": "The Legend of Zelda: The Minish Cap", "details": "Exploring Hyrule Town · 4 hearts"}},
    "update": {"version": "0.2.0", "latest": "0.2.0", "newer": False, "auto": True, "state": ""},
}
ACH = [{"title": t, "description": d, "points": p, "unlocked": u, "progress": "", "percent": 0, "badge": BADGE % (b if u else b + "_lock")}
       for t, d, p, u, b in [("Kinstone Fusion", "Fuse a Kinstone", 5, True, "112345"), ("Picori Blade", "Get the Picori Blade", 10, True, "112346"),
                             ("Deepwood Shrine", "Clear the Deepwood Shrine", 10, True, "112347"), ("Cave of Flames", "Clear the Cave of Flames", 10, False, "112348"),
                             ("Fortress of Winds", "Clear the Fortress of Winds", 10, False, "112349"), ("Four Sword", "Forge the Four Sword", 25, False, "112350")]]
LIB = [{"key": "BZME00D8", "md5": "a104896da0047abe8bee2a6e3f4c7290", "save": "EEPROM", "name": "Legend of Zelda, The - The Minish Cap (U).gba"},
       {"key": "AXVE0100", "md5": "f34784a3aa1aa2d33ff1d4ba3b33b0f3", "save": "FLASH1M", "name": "Pokemon - Ruby Version (U).gba"},
       {"key": "AMKE0089", "md5": "", "save": "EEPROM", "name": "Mario Kart - Super Circuit (U).gba"},
       {"key": "BPEE0024", "md5": "605b89b67018abcea91e693a4dd25be3", "save": "FLASH1M", "name": "Pokemon - Emerald Version (U).gba"}]
PLAYED = {"BZME00D8": {"secs": 15400, "last": NOW - 5400, "fav": True, "unlocked": 12, "total": 66},
          "AXVE0100": {"secs": 72000, "last": NOW - 86400 * 3, "fav": False, "unlocked": 30, "total": 54},
          "BPEE0024": {"secs": 3600, "last": NOW - 86400 * 9, "fav": False, "unlocked": 4, "total": 92}}
SAVES = {"busy": "", "progress": 100, "error": "", "games": [
    {"key": "BZME00D8", "name": "Legend of Zelda, The - The Minish Cap (U).gba", "save": "EEPROM",
     "copies": [{"path": "/saves/BZME00D8/%010d.sav" % (NOW - i * 600), "time": NOW - i * 600, "size": 8192} for i in range(3)]},
    {"key": "AXVE0100", "name": "Pokemon - Ruby Version (U).gba", "save": "FLASH1M",
     "copies": [{"path": "/saves/AXVE0100/%010d.sav" % (NOW - 86400 * 3), "time": NOW - 86400 * 3, "size": 65536}]}]}
DRIVE = {"state": "on", "code": "", "url": "", "expires": 0, "account": "hudson@example.com", "folder": "GBA Link", "busy": "", "queued": 0,
         "last": "2026-12-17T05:10:00Z", "error": "", "fetched": "",
         "versions": [{"id": "x%d" % i, "name": "The Legend of Zelda - The Minish Cap 2026-12-17 0%d-10.sav" % (3 - i), "time": "2026-12-17T0%d:10:00Z" % (6 - i), "size": 8192} for i in range(3)]}
LOG = "03:10:02 GBA Link 0.2.0 starting\n03:10:04 wifi: MyWiFi, http://192.168.31.101/\n03:10:06 ra: logged in as hudsonbrendon\n03:10:09 ra: playing The Legend of Zelda: The Minish Cap\n03:10:09 ra: 12 of 66 achievements unlocked, watching 45 words\n03:11:09 saves: copy of BZME00D8, 8192 bytes\n03:11:12 drive: /saves/BZME00D8/1797477069.sav sent\n03:40:40 ra: UNLOCKED Kinstone Fusion: Fuse a Kinstone (5)\n"


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def send(self, body, kind="application/json", code=200):
        data = body if isinstance(body, bytes) else (json.dumps(body) if not isinstance(body, str) else body).encode()
        self.send_response(code)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        path = urlparse(self.path).path
        if path == "/":
            return self.send(page(ROOT), "text/html; charset=utf-8")
        if path.startswith("/lang/"):
            return self.send(langs(ROOT).get(path[6:-5], "{}"))
        answers = {"/api/status": STATUS, "/api/achievements": ACH, "/api/library": LIB, "/api/played": PLAYED, "/api/saves": SAVES,
                   "/api/drive": DRIVE, "/api/discord": STATUS["discord"], "/api/mqtt": {"host": "192.168.31.10", "port": 1883, "user": "mqtt", "status": STATUS["mqtt"]},
                   "/api/log": LOG, "/api/update": STATUS["update"], "/api/wifi/scan": [{"ssid": "MyWiFi", "rssi": -55, "open": False}]}
        if path in answers:
            return self.send(answers[path], "text/plain; charset=utf-8" if path == "/api/log" else "application/json")
        if path == "/api/saves/file":
            return self.send(bytes(8192), "application/octet-stream")
        self.send("not found", "text/plain", 404)

    def do_POST(self):
        length = int(self.headers.get("Content-Length") or 0)
        form = parse_qs(self.rfile.read(length).decode(errors="replace"))
        path = urlparse(self.path).path
        if path == "/api/library":
            return self.send({"added": len(form.get("lines", [""])[0].splitlines()), "refused": 0})
        if path in ("/api/drive",):
            return self.send(DRIVE)
        if path == "/api/discord":
            return self.send(STATUS["discord"])
        if path == "/update":
            return self.send(STATUS["update"])
        self.send({"ok": True})


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8790
    print("http://localhost:%d/" % port)
    ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
