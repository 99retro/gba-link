// The text side of discord.cpp: what the Link shows on Discord for what the GBA is doing, and what it reads out of
// Discord's answers. No network and no hardware, on top of the String of whoever includes it: tools/discord_test.cpp
// runs it on a computer.
#pragma once
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>

// What the GBA is doing (main.cpp's link_now(), also GET /api/now).
struct LinkNow {
    const char *where = "off";  // off, menu or game
    String game, md5;           // game: RetroAchievements' title, else its folder on the card
    uint32_t since = 0, secs = 0;  // since: when this game started (Unix time, 0 not known); secs: its time in all
    String user, icon, presence;   // RetroAchievements: who, the game's icon (an image URL), its line of what goes on
    uint32_t game_id = 0, unlocked = 0, total = 0, points = 0;
    String unlock_title, unlock_badge;  // the last achievement unlocked since power on
    uint32_t unlock_points = 0, unlock_at = 0, unlocks = 0;
};

// ponytail: SAROO Link's app on Discord's developer portal (a public client, no secret); GBA Link gets its own when
// someone registers it, and only this line changes.
static const char *const DISCORD_APP = "1582898179614048408";
static const char *const DISCORD_ICON = "https://99retro.github.io/gba-link/icon.png";
static const uint32_t DISCORD_UNLOCK_SHOWN = 60;  // seconds an unlock stays the line under the game

// A JSON string literal, quotes included.
static String discord_json(const String &text) {
    String out = "\"";
    for (unsigned i = 0; i < text.length(); i++) {
        char c = text[i];
        if (c == '"' || c == '\\') out += '\\', out += c;
        else if ((uint8_t)c < 0x20) out += ' ';
        else out += c;
    }
    return out + "\"";
}

// At most n bytes (Discord's limit for each text is 128) without cutting a UTF-8 character; Discord wants 2 at least.
static String discord_cut(const String &text, unsigned n = 128) {
    if (text.length() < 2) return "";
    if (text.length() <= n) return text;
    while (n && ((uint8_t)text[n] & 0xC0) == 0x80) n--;
    return text.substring(0, n);
}

// The texts, in the page's language: T(english, portuguese) (main.cpp's link_text).
typedef const char *(*DiscordT)(const char *en, const char *pt);
const char *link_text(const char *en, const char *pt);

static String discord_achievements(const LinkNow &n, DiscordT T) {
    char line[96];
    snprintf(line, sizeof line, T("%u/%u achievements · %u points", "%u/%u conquistas · %u pontos"), (unsigned)n.unlocked, (unsigned)n.total, (unsigned)n.points);
    return line;
}

// The activity for Discord (one object of a headless session's "activities"), "" for nothing to show. now: Unix
// time (0 not known), for the unlock just made and for a game that does not know when it started.
static String discord_activity(const LinkNow &n, DiscordT T, uint32_t now, uint32_t first_seen) {
    String name, details, state, image = DISCORD_ICON, text = "GBA Link", buttons;
    uint32_t start = 0;
    if (!strcmp(n.where, "menu")) {
        name = "Game Boy Advance", details = T("In the EZ-Flash's menu", "No menu do EZ-Flash"), state = T("Picking a game", "Escolhendo um jogo");
    } else if (!strcmp(n.where, "game")) {
        name = n.game.length() ? n.game : String("Game Boy Advance");
        String achievements = n.total ? discord_achievements(n, T) : String();
        if (n.unlock_title.length() && n.unlock_at && now && now - n.unlock_at < DISCORD_UNLOCK_SHOWN) {
            char line[160];
            snprintf(line, sizeof line, T("Unlocked %s (+%u)", "Desbloqueou %s (+%u)"), n.unlock_title.c_str(), (unsigned)n.unlock_points);
            details = line;
        } else if (n.presence.length()) {
            details = n.presence;
        } else if (n.game_id && !n.total) {
            details = T("No achievements for this game yet", "Sem conquistas para este jogo ainda");
        } else {
            details = "Game Boy Advance";
        }
        state = achievements.length() ? achievements : String("Game Boy Advance · EZ-Flash");
        if (n.icon.length()) image = n.icon, text = n.game;
        start = n.since ? n.since : first_seen;
        if (n.game_id) buttons += "{\"label\":" + discord_json(discord_cut(T("Achievements", "Conquistas"), 32)) + ",\"url\":\"https://retroachievements.org/game/" + String(n.game_id) + "\"}";
        if (n.user.length()) buttons += String(buttons.length() ? "," : "") + "{\"label\":" + discord_json(discord_cut(T("Profile: ", "Perfil: ") + n.user, 32)) +
                                        ",\"url\":\"https://retroachievements.org/user/" + n.user + "\"}";
    } else {
        return "";
    }
    String out = String("{\"type\":0,\"flags\":0,\"application_id\":\"") + DISCORD_APP + "\",\"platform\":\"desktop\",\"name\":" + discord_json(discord_cut(name)) +
                 ",\"details\":" + discord_json(discord_cut(details)) + ",\"state\":" + discord_json(discord_cut(state));
    if (start) out += ",\"timestamps\":{\"start\":" + String(start) + "000}";
    out += ",\"assets\":{\"large_image\":" + discord_json(image) + ",\"large_text\":" + discord_json(discord_cut(text)) +
           (image != DISCORD_ICON ? String(",\"small_image\":") + discord_json(DISCORD_ICON) + ",\"small_text\":\"GBA Link\"" : String()) + "}";
    if (buttons.length()) out += ",\"buttons\":[" + buttons + "]";
    return out + "}";
}

// The value of "key" in a JSON text, a string or a number (drive_text.h's drive_value, for an answer of Discord).
static String discord_value(const String &text, const char *key) {
    int at = text.indexOf(String("\"") + key + "\"");
    if (at < 0) return "";
    at = text.indexOf(':', at);
    if (at < 0) return "";
    for (at++; at < (int)text.length() && isspace((uint8_t)text[at]); at++) {}
    String out;
    if (at >= (int)text.length()) return out;
    if (text[at] != '"') {
        for (; at < (int)text.length() && !strchr(",}\r\n ", text[at]); at++) out += text[at];
        return out == "null" ? String() : out;
    }
    for (at++; at < (int)text.length() && text[at] != '"'; at++) {
        if (text[at] == '\\' && at + 1 < (int)text.length()) at++;
        out += text[at];
    }
    return out;
}
