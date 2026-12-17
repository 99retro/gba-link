// Cheat codes for the running game, as the Link applies them: plain writes it puts back into the
// GBA's work RAM a couple of times a second (agent v4 on). Kept free of Arduino for the host test
// (tools/test_cheats.cpp).
//   AAAAAAAA:VV  or  AAAAAAAA:VVVV   a byte or a halfword at that address
//   3AAAAAAA 00VV                    CodeBreaker, unencrypted: a byte at 0AAAAAAA
//   8AAAAAAA VVVV                    CodeBreaker, unencrypted: a halfword at 0AAAAAAA
// CodeBreaker's master code (0/1 lines) is skipped: the Link needs no hook in the game. Lines that
// start with # are off. Only EWRAM (02xxxxxx) and IWRAM (03xxxxxx) are written.
#pragma once
#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string>
#include <vector>

struct Cheat {
    uint32_t address;
    uint16_t value;
    uint8_t size;  // 1 or 2
};

static inline bool cheat_ram(uint32_t a, int size) {
    return (a >= 0x02000000 && a + size <= 0x02040000) || (a >= 0x03000000 && a + size <= 0x03008000);
}

// One line: 1 a cheat in out, 0 nothing to do (blank, off, master code), -1 not understood.
static inline int cheat_line(std::string s, Cheat &out) {
    std::string h;
    for (char c : s) {
        if (c == '#') return h.empty() ? 0 : -1;
        if (isxdigit((unsigned char)c)) h += c;
        else if (c != ' ' && c != '\t' && c != ':' && c != '\r' && c != '-') return -1;
    }
    if (h.empty()) return 0;
    bool colon = s.find(':') != std::string::npos;
    uint32_t a;
    if (colon && (h.size() == 10 || h.size() == 12)) {
        a = strtoul(h.substr(0, 8).c_str(), nullptr, 16);
        out = {a, (uint16_t)strtoul(h.substr(8).c_str(), nullptr, 16), (uint8_t)(h.size() == 10 ? 1 : 2)};
    } else if (!colon && h.size() == 12) {
        char t = toupper(h[0]);
        a = strtoul(h.substr(1, 7).c_str(), nullptr, 16);
        uint16_t v = strtoul(h.substr(8).c_str(), nullptr, 16);
        if (t == '0' || t == '1') return 0;
        if (t == '3') out = {a, (uint16_t)(v & 0xFF), 1};
        else if (t == '8') out = {a, v, 2};
        else return -1;
    } else return -1;
    if ((out.size == 2 && (out.address & 1)) || !cheat_ram(out.address, out.size)) return -1;
    return 1;
}

// All the cheats in text; bad gets the numbers (from 1) of the lines not understood.
static inline std::vector<Cheat> cheats_parse(const std::string &text, std::vector<int> *bad = nullptr) {
    std::vector<Cheat> list;
    size_t at = 0;
    for (int n = 1; at <= text.size(); n++) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        Cheat c;
        int r = cheat_line(text.substr(at, end - at), c);
        if (r > 0) list.push_back(c);
        else if (r < 0 && bad) bad->push_back(n);
        at = end + 1;
    }
    return list;
}
