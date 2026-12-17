// The text side of fwupdate.cpp: which release is the newest and whether it is newer than this firmware. No network
// and no hardware, on top of the String of whoever includes it: tools/fwupdate_test.cpp runs it on a computer.
#pragma once
#include <cctype>
#include <cstdlib>

// The tag ("v0.2.0") in where GitHub sends a visit to <repo>/releases/latest: <repo>/releases/tag/v0.2.0. Empty
// when it is not that (a repository with no release is sent to <repo>/releases).
static String update_tag(const String &location) {
    int at = location.indexOf("/releases/tag/");
    if (at < 0) return "";
    String tag = location.substring(at + 14, location.length());
    for (unsigned i = 0; i < tag.length(); i++) {
        if (!isalnum((unsigned char)tag[i]) && tag[i] != '.' && tag[i] != '-') return "";
    }
    return tag;
}

// "0.2.0" of "v0.2.0".
static String update_version(const String &tag) { return tag.length() && tag[0] == 'v' ? tag.substring(1, tag.length()) : tag; }

// Is version a newer than b? Number by number between the dots, a "v" in front or not: 0.10.0 is newer than 0.9.1,
// 0.2 is not newer than 0.2.0. What comes after the numbers ("-rc1") does not count.
static bool update_newer(const String &a, const String &b) {
    const char *p = a.c_str(), *q = b.c_str();
    if (*p == 'v') p++;
    if (*q == 'v') q++;
    for (;;) {
        char *pe, *qe;
        long x = strtol(p, &pe, 10), y = strtol(q, &qe, 10);
        if (x != y) return x > y;
        if (*pe != '.' && *qe != '.') return false;
        p = *pe == '.' ? pe + 1 : pe;
        q = *qe == '.' ? qe + 1 : qe;
    }
}
