// The text side of drive.cpp: what is read out of the answers of Google and of the relay. No network and no
// hardware, on top of the String of whoever includes it: tools/drive_test.cpp runs it on a computer against
// answers recorded from the real relay (in SAROO Link's repository).
#pragma once
#include <cctype>
#include <cstdio>
#include <cstring>
#include <vector>

// For a query or a form.
static String drive_escaped(const String &text) {
    String out;
    char hex[4];
    for (unsigned i = 0; i < text.length(); i++) {
        if (isalnum((uint8_t)text[i]) || strchr("-_.~", text[i])) {
            out += text[i];
        } else {
            snprintf(hex, sizeof hex, "%%%02X", (uint8_t)text[i]);
            out += hex;
        }
    }
    return out;
}

// The value of "key" in a JSON text, a string or a number, looked for from a position on.
static String drive_value(const String &text, const char *key, int from = 0) {
    int at = text.indexOf(String("\"") + key + "\"", from);
    if (at < 0) return "";
    at = text.indexOf(':', at);
    if (at < 0) return "";
    for (at++; at < (int)text.length() && isspace((uint8_t)text[at]); at++) {}
    String out;
    if (at >= (int)text.length()) return out;
    if (text[at] != '"') {
        for (; at < (int)text.length() && !strchr(",}\r\n ", text[at]); at++) out += text[at];
        return out;
    }
    for (at++; at < (int)text.length() && text[at] != '"'; at++) {
        if (text[at] == '\\' && at + 1 < (int)text.length()) at++;
        out += text[at];
    }
    return out;
}

struct DriveFile {
    String id, md5, time;  // time: when Google got it, "2026-12-13T06:41:02.123Z"
    uint32_t size;
    String name;
};

// The files of a files.list answer asked with fields=files(id,name,md5Checksum,size,createdTime), in its order.
// ponytail: one object per file with no braces inside, which is what those four fields give.
static std::vector<DriveFile> drive_files(const String &listing) {
    std::vector<DriveFile> files;
    int at = listing.indexOf("\"files\"");
    for (int open, shut; at >= 0 && (open = listing.indexOf('{', at)) >= 0 && (shut = listing.indexOf('}', open)) >= 0; at = shut) {
        String one = listing.substring(open, shut + 1);
        if (drive_value(one, "id").length()) files.push_back({drive_value(one, "id"), drive_value(one, "md5Checksum"), drive_value(one, "createdTime"), (uint32_t)drive_value(one, "size").toInt(), drive_value(one, "name")});
    }
    return files;
}
