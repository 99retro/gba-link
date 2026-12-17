// What the Link remembers of the games played: per game, the seconds played, when it last started and whether it
// is a favourite, its achievements unlocked of all. Kept in /played.tsv on the Link's flash, one line a game: its
// cartridge header's key, seconds, Unix time of the last start (0 not
// known), 1 favourite, then (since 0.3.2) achievements unlocked and its set's (both 0: not on RetroAchievements).
// Plain C++, so tools/played_test.cpp runs it on a computer.
#pragma once
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>

struct Played {
    uint32_t secs = 0, last = 0, fav = 0, unlocked = 0, total = 0;
};
typedef std::map<std::string, Played> PlayedMap;

// GBA Link names a game by its cartridge header's key ("BZME00D8"; library.h), not by an MD5.
inline bool played_key(const std::string &key) {
    if (key.size() < 4 || key.size() > 32) return false;
    for (char c : key)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_')) return false;
    return true;
}

inline PlayedMap played_parse(const std::string &text) {
    PlayedMap out;
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        char md5[33];
        Played p;
        unsigned long s, l, f, u = 0, t = 0;
        if (sscanf(line.c_str(), "%32s\t%lu\t%lu\t%lu\t%lu\t%lu", md5, &s, &l, &f, &u, &t) >= 4 && played_key(md5)) {
            p.secs = s, p.last = l, p.fav = f ? 1 : 0, p.unlocked = u, p.total = t;
            out[md5] = p;
        }
    }
    return out;
}

inline std::string played_format(const PlayedMap &all) {
    std::string out;
    char line[128];
    for (auto &e : all) {
        snprintf(line, sizeof line, "%s\t%lu\t%lu\t%lu\t%lu\t%lu\n", e.first.c_str(), (unsigned long)e.second.secs, (unsigned long)e.second.last,
                 (unsigned long)e.second.fav, (unsigned long)e.second.unlocked, (unsigned long)e.second.total);
        out += line;
    }
    return out;
}

// {"<md5>":{"secs":n,"last":n,"fav":true,"unlocked":n,"total":n},...}
inline std::string played_json(const PlayedMap &all) {
    std::string out = "{";
    char item[160];
    for (auto &e : all) {
        snprintf(item, sizeof item, "%s\"%s\":{\"secs\":%lu,\"last\":%lu,\"fav\":%s,\"unlocked\":%lu,\"total\":%lu}", out.size() > 1 ? "," : "",
                 e.first.c_str(), (unsigned long)e.second.secs, (unsigned long)e.second.last, e.second.fav ? "true" : "false",
                 (unsigned long)e.second.unlocked, (unsigned long)e.second.total);
        out += item;
    }
    return out + "}";
}
