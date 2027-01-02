#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "game/settings/valorant_config.h"
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <map>
#include <sstream>
#include <string_view>

namespace {
    // Minimal read-only JSON parser for Riot's SavedCrosshairProfileData and BackupKeybinds.json.
    struct Json {
        enum Kind { Null, Bool, Number, String, Array, Object } kind = Null;
        bool boolean = false;
        double number = 0;
        std::string text;
        std::vector<Json> items;
        std::map<std::string, Json> fields;

        const Json* get(const std::string& key) const {
            if (kind != Object) return nullptr;
            const auto it = fields.find(key);
            return it == fields.end() ? nullptr : &it->second;
        }
        bool asBool(bool fallback) const { return kind == Bool ? boolean : fallback; }
        double asNumber(double fallback) const { return kind == Number && std::isfinite(number) ? number : fallback; }
        std::string asString(const std::string& fallback = {}) const { return kind == String ? text : fallback; }
    };

    class JsonParser {
    public:
        explicit JsonParser(std::string_view src) : s_(src) {}

        bool parse(Json& out) {
            skip();
            if (!value(out, 0)) return false;
            skip();
            return i_ == s_.size();
        }

    private:
        static constexpr int kMaxDepth = 64;
        std::string_view s_;
        size_t i_ = 0;

        void skip() {
            while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\r' || s_[i_] == '\n')) i_++;
        }

        bool take(char c) {
            if (i_ < s_.size() && s_[i_] == c) {
                i_++;
                return true;
            }
            return false;
        }

        bool keyword(std::string_view word) {
            if (s_.substr(i_, word.size()) != word) return false;
            i_ += word.size();
            return true;
        }

        static void appendUtf8(std::string& out, uint32_t cp) {
            if (cp <= 0x7F) out.push_back(char(cp));
            else if (cp <= 0x7FF) {
                out.push_back(char(0xC0 | (cp >> 6)));
                out.push_back(char(0x80 | (cp & 0x3F)));
            } else if (cp <= 0xFFFF) {
                out.push_back(char(0xE0 | (cp >> 12)));
                out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(char(0x80 | (cp & 0x3F)));
            } else if (cp <= 0x10FFFF) {
                out.push_back(char(0xF0 | (cp >> 18)));
                out.push_back(char(0x80 | ((cp >> 12) & 0x3F)));
                out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(char(0x80 | (cp & 0x3F)));
            }
        }

        bool hex4(uint32_t& out) {
            if (i_ + 4 > s_.size()) return false;
            uint32_t v = 0;
            for (int k = 0; k < 4; k++) {
                const char c = s_[i_++];
                v <<= 4;
                if (c >= '0' && c <= '9') v |= uint32_t(c - '0');
                else if (c >= 'a' && c <= 'f') v |= uint32_t(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') v |= uint32_t(c - 'A' + 10);
                else return false;
            }
            out = v;
            return true;
        }

        bool string(std::string& out) {
            if (!take('"')) return false;
            out.clear();
            while (i_ < s_.size()) {
                const char c = s_[i_++];
                if (c == '"') return true;
                if (c == '\\') {
                    if (i_ >= s_.size()) return false;
                    const char e = s_[i_++];
                    switch (e) {
                        case '"': case '\\': case '/': out.push_back(e); break;
                        case 'b': out.push_back('\b'); break;
                        case 'f': out.push_back('\f'); break;
                        case 'n': out.push_back('\n'); break;
                        case 'r': out.push_back('\r'); break;
                        case 't': out.push_back('\t'); break;
                        case 'u': {
                            uint32_t cp = 0;
                            if (!hex4(cp)) return false;
                            if (cp >= 0xD800 && cp <= 0xDBFF && i_ + 6 <= s_.size() && s_[i_] == '\\' && s_[i_ + 1] == 'u') {
                                i_ += 2;
                                uint32_t low = 0;
                                if (!hex4(low) || low < 0xDC00 || low > 0xDFFF) return false;
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                            }
                            appendUtf8(out, cp);
                            break;
                        }
                        default: return false;
                    }
                } else if (static_cast<unsigned char>(c) < 0x20) return false;
                else out.push_back(c);
            }
            return false;
        }

        bool number(double& out) {
            const size_t start = i_;
            if (i_ < s_.size() && s_[i_] == '-') i_++;
            if (i_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[i_]))) return false;
            while (i_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[i_]))) i_++;
            if (i_ < s_.size() && s_[i_] == '.') {
                i_++;
                if (i_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[i_]))) return false;
                while (i_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[i_]))) i_++;
            }
            if (i_ < s_.size() && (s_[i_] == 'e' || s_[i_] == 'E')) {
                i_++;
                if (i_ < s_.size() && (s_[i_] == '+' || s_[i_] == '-')) i_++;
                if (i_ >= s_.size() || !std::isdigit(static_cast<unsigned char>(s_[i_]))) return false;
                while (i_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[i_]))) i_++;
            }
            const std::string token(s_.substr(start, i_ - start));
            char* end = nullptr;
            out = std::strtod(token.c_str(), &end);
            return end && *end == '\0' && std::isfinite(out);
        }

        bool value(Json& out, int depth) {
            if (depth > kMaxDepth || i_ >= s_.size()) return false;
            const char c = s_[i_];
            if (c == '"') {
                out.kind = Json::String;
                return string(out.text);
            }
            if (c == '{') {
                i_++;
                out.kind = Json::Object;
                skip();
                if (take('}')) return true;
                while (true) {
                    std::string key;
                    if (!string(key)) return false;
                    skip();
                    if (!take(':')) return false;
                    skip();
                    Json v;
                    if (!value(v, depth + 1)) return false;
                    out.fields[std::move(key)] = std::move(v);
                    skip();
                    if (take('}')) return true;
                    if (!take(',')) return false;
                    skip();
                }
            }
            if (c == '[') {
                i_++;
                out.kind = Json::Array;
                skip();
                if (take(']')) return true;
                while (true) {
                    Json v;
                    if (!value(v, depth + 1)) return false;
                    out.items.push_back(std::move(v));
                    skip();
                    if (take(']')) return true;
                    if (!take(',')) return false;
                    skip();
                }
            }
            if (keyword("true")) {
                out.kind = Json::Bool;
                out.boolean = true;
                return true;
            }
            if (keyword("false")) {
                out.kind = Json::Bool;
                out.boolean = false;
                return true;
            }
            if (keyword("null")) {
                out.kind = Json::Null;
                return true;
            }
            out.kind = Json::Number;
            return number(out.number);
        }
    };

    bool parseJson(std::string_view text, Json& out) { return JsonParser(text).parse(out); }

    std::string trim(std::string_view s) {
        size_t a = 0, b = s.size();
        while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
        return std::string(s.substr(a, b - a));
    }

    std::string lower(std::string s) {
        for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }

    bool readFile(const std::filesystem::path& path, std::string& out) {
        std::ifstream in(path, std::ios::binary);
        if (!in) return false;
        std::ostringstream ss;
        ss << in.rdbuf();
        out = ss.str();
        return true;
    }

    std::map<std::string, std::string> readRiotIni(const std::string& content) {
        std::map<std::string, std::string> out;
        std::istringstream in(content);
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const size_t eq = line.find('=');
            const size_t sep = line.find("::");
            if (eq == std::string::npos || sep == std::string::npos || sep > eq) continue;
            const std::string key = trim(std::string_view(line).substr(sep + 2, eq - sep - 2));
            if (!key.empty()) out[key] = trim(std::string_view(line).substr(eq + 1));
        }
        return out;
    }

    bool parseFloat(const std::string& s, float& out) {
        char* end = nullptr;
        const float v = std::strtof(s.c_str(), &end);
        if (s.empty() || !end || *end != '\0' || !std::isfinite(v)) return false;
        out = v;
        return true;
    }

    bool parseBool(const std::string& s, bool& out) {
        const std::string v = lower(s);
        if (v == "true" || v == "1") {
            out = true;
            return true;
        }
        if (v == "false" || v == "0") {
            out = false;
            return true;
        }
        return false;
    }

    float roundStep(float v, float lo, float hi, bool whole) {
        v = std::clamp(v, lo, hi);
        return whole ? std::round(v) : std::round(v * 1000.f) / 1000.f;
    }

    unsigned packRgba(const Json* obj) {
        const auto byte = [&](const char* k) -> unsigned {
            const Json* f = obj ? obj->get(k) : nullptr;
            return unsigned(std::clamp(int(std::lround(f ? f->asNumber(255) : 255)), 0, 255));
        };
        return (byte("r") << 24) | (byte("g") << 16) | (byte("b") << 8) | byte("a");
    }

    void readColor(const Json* colorObj, bool useCustom, const Json* customObj, int& color, unsigned& rgba, bool& customColor) {
        if (useCustom) {
            color = 8;
            customColor = true;
            rgba = packRgba(customObj);
            return;
        }
        const unsigned packed = packRgba(colorObj);
        const unsigned rgb = packed >> 8;
        for (int i = 0; i < 8; i++) {
            if (kCrosshairColors[i] == rgb) {
                color = i;
                customColor = false;
                rgba = packed;
                return;
            }
        }
        color = 8;
        customColor = true;
        rgba = packed;
    }

    void readLines(const Json* obj, CrosshairLines& l, float maxLen, float maxOff) {
        if (!obj || obj->kind != Json::Object) return;
        const auto flag = [&](const char* k, bool& dst) { if (const Json* f = obj->get(k)) dst = f->asBool(dst); };
        const auto num = [&](const char* k, float& dst, float lo, float hi, bool whole) {
            if (const Json* f = obj->get(k)) dst = roundStep(float(f->asNumber(dst)), lo, hi, whole);
        };
        flag("bShowLines", l.shows);
        num("lineThickness", l.thickness, 0, 10, true);
        num("lineLength", l.length, 0, maxLen, true);
        l.vertical = l.length;
        flag("bAllowVertScaling", l.separate);
        if (l.separate) num("lineLengthVertical", l.vertical, 0, 20, true);
        num("lineOffset", l.offset, 0, maxOff, true);
        num("opacity", l.opacity, 0, 1, false);
        flag("bShowMovementError", l.movement);
        flag("bShowShootingError", l.shot);
        num("movementErrorScale", l.movementScale, 0, 3, false);
        num("firingErrorScale", l.firingScale, 0, 3, false);
    }

    void readLayer(const Json* obj, CrosshairLayer& m, Crosshair* general) {
        if (!obj || obj->kind != Json::Object) return;
        const bool own = obj->get("bUseCustomColor") && obj->get("bUseCustomColor")->asBool(false);
        readColor(obj->get("color"), own, obj->get("colorCustom"), m.color, m.rgba, m.customColor);
        const auto flag = [&](const char* k, bool& dst) { if (const Json* f = obj->get(k)) dst = f->asBool(dst); };
        const auto num = [&](const char* k, float& dst, float lo, float hi, bool whole) {
            if (const Json* f = obj->get(k)) dst = roundStep(float(f->asNumber(dst)), lo, hi, whole);
        };
        flag("bHasOutline", m.outline);
        num("outlineThickness", m.outlineThickness, 1, 6, true);
        num("outlineOpacity", m.outlineOpacity, 0, 1, false);
        flag("bDisplayCenterDot", m.point);
        num("centerDotSize", m.dotThickness, 1, 6, true);
        num("centerDotOpacity", m.dotOpacity, 0, 1, false);
        flag("bFixMinErrorAcrossWeapons", m.noMinError);
        if (general) {
            flag("bFadeCrosshairWithFiringError", general->fadeOnShot);
            flag("bShowSpectatedPlayerCrosshair", general->spectated);
        }
        readLines(obj->get("innerLines"), m.inside, 20, 20);
        readLines(obj->get("outerLines"), m.outside, 10, 40);
    }

    Crosshair readCrosshairProfile(const Json& profile, size_t index) {
        Crosshair c;
        std::string name = profile.get("profileName") ? profile.get("profileName")->asString() : "";
        for (char& ch : name)
            if (ch == '\t' || ch == '\r' || ch == '\n') ch = ' ';
        name = trim(name);
        c.name = name.empty() ? "Profile " + std::to_string(index + 1) : name;
        if (const Json* f = profile.get("bUsePrimaryCrosshairForADS")) c.primaryWhenAiming = f->asBool(c.primaryWhenAiming);
        if (const Json* f = profile.get("bUseCustomCrosshairOnAllPrimary")) c.primaryForAll = f->asBool(c.primaryForAll);
        if (const Json* f = profile.get("bUseAdvancedOptions")) c.advanced = f->asBool(c.advanced);
        readLayer(profile.get("primary"), c.primary, &c);
        if (!c.primaryWhenAiming) readLayer(profile.get("aDS"), c.sight, nullptr);
        if (const Json* s = profile.get("sniper"); s && s->kind == Json::Object) {
            const bool own = s->get("bUseCustomCenterDotColor") && s->get("bUseCustomCenterDotColor")->asBool(false);
            readColor(s->get("centerDotColor"), own, s->get("centerDotColorCustom"), c.scope.color, c.scope.rgba, c.scope.customColor);
            if (const Json* f = s->get("bDisplayCenterDot")) c.scope.point = f->asBool(c.scope.point);
            if (const Json* f = s->get("centerDotSize")) c.scope.size = roundStep(float(f->asNumber(c.scope.size)), 0, 4, false);
            if (const Json* f = s->get("centerDotOpacity")) c.scope.opacity = roundStep(float(f->asNumber(c.scope.opacity)), 0, 1, false);
        }
        return c;
    }

    // The names of the game's DefaultInput.ini. Equip Spike (Activate_Level) has no key of its own here.
    int actionOf(const std::string& name) {
        static const std::pair<const char*, Action> kMap[]{
            {"PrimaryTrigger", ActFire}, {"SecondaryTrigger", ActAim}, {"Reload", ActReload}, {"Jump", ActJump},
            {"Crouch", ActCrouch}, {"Walk", ActWalk}, {"Activate_Primary", ActPrimary}, {"Activate_Secondary", ActSecondary},
            {"Activate_Melee", ActMelee}, {"EquipLastUsed", ActLastWeapon}, {"Activate_GrenadeAbility", ActAbilityC}, {"Activate_Ability1", ActAbilityQ},
            {"Activate_Ability2", ActAbilityE}, {"Activate_Ultimate", ActUltimate}, {"Inspect", ActInspect},
            {"UseObject", ActUse}, {"UseAlternateObject", ActSpike}, {"ToggleShop", ActShop},
            {"ShowScoreboard", ActScoreboard}, {"TeamChat", ActChat}};
        for (const auto& [k, a] : kMap)
            if (name == k) return a;
        return -1;
    }

    int keyCodeOf(const std::string& name) {
        if (name.size() == 1 && name[0] >= 'A' && name[0] <= 'Z') return int(name[0]);
        static const std::pair<const char*, int> kMap[]{
            {"None", 0}, {"LeftMouseButton", VK_LBUTTON}, {"RightMouseButton", VK_RBUTTON},
            {"MiddleMouseButton", VK_MBUTTON}, {"ThumbMouseButton", VK_XBUTTON1}, {"ThumbMouseButton2", VK_XBUTTON2},
            {"MouseScrollUp", kWheelUp}, {"MouseScrollDown", kWheelDown},
            {"BackSpace", VK_BACK}, {"Tab", VK_TAB}, {"Enter", VK_RETURN}, {"Pause", VK_PAUSE},
            {"CapsLock", VK_CAPITAL}, {"SpaceBar", VK_SPACE}, {"PageUp", VK_PRIOR}, {"PageDown", VK_NEXT},
            {"End", VK_END}, {"Home", VK_HOME}, {"Left", VK_LEFT}, {"Up", VK_UP}, {"Right", VK_RIGHT}, {"Down", VK_DOWN},
            {"Insert", VK_INSERT}, {"Delete", VK_DELETE},
            {"Zero", '0'}, {"One", '1'}, {"Two", '2'}, {"Three", '3'}, {"Four", '4'},
            {"Five", '5'}, {"Six", '6'}, {"Seven", '7'}, {"Eight", '8'}, {"Nine", '9'},
            {"NumPadZero", VK_NUMPAD0}, {"NumPadOne", VK_NUMPAD1}, {"NumPadTwo", VK_NUMPAD2}, {"NumPadThree", VK_NUMPAD3},
            {"NumPadFour", VK_NUMPAD4}, {"NumPadFive", VK_NUMPAD5}, {"NumPadSix", VK_NUMPAD6}, {"NumPadSeven", VK_NUMPAD7},
            {"NumPadEight", VK_NUMPAD8}, {"NumPadNine", VK_NUMPAD9},
            {"Multiply", VK_MULTIPLY}, {"Add", VK_ADD}, {"Subtract", VK_SUBTRACT}, {"Decimal", VK_DECIMAL}, {"Divide", VK_DIVIDE},
            {"F1", VK_F1}, {"F2", VK_F2}, {"F3", VK_F3}, {"F4", VK_F4}, {"F5", VK_F5}, {"F6", VK_F6},
            {"F7", VK_F7}, {"F8", VK_F8}, {"F9", VK_F9}, {"F10", VK_F10}, {"F11", VK_F11}, {"F12", VK_F12},
            {"NumLock", VK_NUMLOCK}, {"ScrollLock", VK_SCROLL},
            {"LeftShift", VK_LSHIFT}, {"RightShift", VK_RSHIFT}, {"LeftControl", VK_LCONTROL}, {"RightControl", VK_RCONTROL},
            {"LeftAlt", VK_LMENU}, {"RightAlt", VK_RMENU},
            {"Semicolon", VK_OEM_1}, {"Equals", VK_OEM_PLUS}, {"Comma", VK_OEM_COMMA}, {"Hyphen", VK_OEM_MINUS},
            {"Period", VK_OEM_PERIOD}, {"Slash", VK_OEM_2}, {"Tilde", VK_OEM_3},
            {"LeftBracket", VK_OEM_4}, {"Backslash", VK_OEM_5}, {"RightBracket", VK_OEM_6}, {"Apostrophe", VK_OEM_7}};
        for (const auto& [k, code] : kMap)
            if (name == k) return code;
        return -1;
    }

    // A key of a single agent ("characterName") is not the one of all of them.
    bool isForAll(const Json& entry) {
        const std::string agent = entry.get("characterName") ? entry.get("characterName")->asString() : "";
        return agent.empty() || agent == "None";
    }

    // With Shift, Ctrl or Alt: there is no such key here, and the standard one stays.
    bool isCombination(const Json& entry) {
        for (const char* k : {"shift", "ctrl", "alt", "cmd"})
            if (const Json* f = entry.get(k); f && f->asBool(false)) return true;
        return false;
    }

    // The file only has what differs from the standard keys of the game, which are the ones here too.
    int importKeybinds(Keys& keys, const std::filesystem::path& file) {
        std::string raw;
        if (!readFile(file, raw)) return 0;
        Json root;
        if (!parseJson(raw, root) || root.kind != Json::Object) return 0;

        Keys next;
        next.standard();
        next.t[ActRestart] = {};
        if (const Json* actions = root.get("actionMappings"); actions && actions->kind == Json::Array) {
            for (const Json& entry : actions->items) {
                if (!isForAll(entry) || isCombination(entry)) continue;
                const int act = actionOf(entry.get("name") ? entry.get("name")->asString() : "");
                const int slot = entry.get("bindIndex") ? int(entry.get("bindIndex")->asNumber(-1)) : -1;
                const int code = keyCodeOf(entry.get("key") ? entry.get("key")->asString() : "");
                if (act >= 0 && (slot == 0 || slot == 1) && code >= 0) next.bind(act, slot, code);
            }
        }
        if (const Json* axes = root.get("axisMappings"); axes && axes->kind == Json::Array) {
            for (const Json& entry : axes->items) {
                if (!isForAll(entry)) continue;
                const std::string name = entry.get("name") ? entry.get("name")->asString() : "";
                const int slot = entry.get("bindIndex") ? int(entry.get("bindIndex")->asNumber(-1)) : -1;
                const int code = keyCodeOf(entry.get("key") ? entry.get("key")->asString() : "");
                const double scale = entry.get("scale") ? entry.get("scale")->asNumber(1) : 1;
                int act = -1;
                if (name == "MoveForward") act = scale >= 0 ? ActForward : ActBack;
                else if (name == "MoveRight") act = scale >= 0 ? ActRight : ActLeft;
                if (act >= 0 && (slot == 0 || slot == 1) && code >= 0) next.bind(act, slot, code);
            }
        }

        // VALORANT has no drill to restart: that key stays as it was, unless the game uses it for something else
        for (size_t s = 0; s < 2; s++) {
            const int k = keys.t[ActRestart][s];
            const bool used = std::any_of(next.t.begin(), next.t.end(), [&](const auto& a) { return a[0] == k || a[1] == k; });
            if (k && !used) next.t[ActRestart][s] = k;
        }

        Keys base;
        base.standard();
        base.t[ActRestart] = next.t[ActRestart];
        int changed = 0;
        for (size_t i = 0; i < kActionCount; i++)
            for (size_t s = 0; s < 2; s++)
                if (next.t[i][s] != base.t[i][s]) changed++;
        keys = next;
        return changed;
    }
}

std::filesystem::path valorantConfigFolder() {
    wchar_t* local = nullptr;
    size_t len = 0;
    if (_wdupenv_s(&local, &len, L"LOCALAPPDATA") != 0 || !local) return {};
    const std::filesystem::path dir = std::filesystem::path(local) / L"VALORANT" / L"Saved" / L"Config";
    std::free(local);
    return dir;
}

std::vector<std::filesystem::path> valorantAccounts(const std::filesystem::path& configDir) {
    struct Entry {
        std::filesystem::path dir;
        std::filesystem::file_time_type modified;
    };
    std::vector<Entry> found;
    std::error_code e;
    if (configDir.empty() || !std::filesystem::is_directory(configDir, e)) return {};
    for (const auto& item : std::filesystem::directory_iterator(configDir, e)) {
        if (!item.is_directory(e)) continue;
        const auto ini = item.path() / L"Windows" / L"RiotUserSettings.ini";
        if (!std::filesystem::is_regular_file(ini, e)) continue;
        // the keys are written on every visit to the game, and the settings only when they change
        auto modified = std::filesystem::last_write_time(ini, e);
        std::error_code none;
        const auto keys = std::filesystem::last_write_time(item.path() / L"WindowsClient" / L"BackupKeybinds.json", none);
        if (!none) modified = std::max(modified, keys);
        found.push_back({item.path(), modified});
    }
    std::sort(found.begin(), found.end(), [](const Entry& a, const Entry& b) {
        if (a.modified != b.modified) return a.modified > b.modified;
        return a.dir.filename() < b.dir.filename();
    });
    std::vector<std::filesystem::path> out;
    out.reserve(found.size());
    for (auto& f : found) out.push_back(std::move(f.dir));
    return out;
}

bool importValorantConfig(Settings& settings, const std::filesystem::path& accountDir, ValorantImport& result, std::string& error) {
    error.clear();
    result = {};
    const auto iniPath = accountDir / L"Windows" / L"RiotUserSettings.ini";
    std::string content;
    if (!readFile(iniPath, content)) {
        error = "Could not read VALORANT settings file.";
        return false;
    }

    const auto ini = readRiotIni(content);
    if (ini.empty()) {
        error = "The VALORANT settings file is empty.";
        return false;
    }
    Settings next = settings;

    // The file only has what differs from the standard of the game: what is missing is the standard, read from the setting of that
    // name in the game files (/Game/Settings/DataAssets).
    const auto readNumber = [&](const char* key, float& target, float lo, float hi, bool round3) -> bool {
        const auto it = ini.find(key);
        float v = 1;
        if (it != ini.end() && !parseFloat(it->second, v)) return false;
        v = std::clamp(v, lo, hi);
        target = round3 ? std::round(v * 1000.f) / 1000.f : std::round(v * 10000.f) / 10000.f;
        return true;
    };
    const auto readFlag = [&](const char* key, float& target, bool standard, bool invert = false) {
        const auto it = ini.find(key);
        bool b = standard;
        if (it == ini.end() || parseBool(it->second, b)) target = b != invert ? 1.f : 0.f;
    };

    result.sens = readNumber("MouseSensitivity", next.sens, .001f, 10.f, false);
    readNumber("MouseSensitivityADS", next.adsSens, .01f, 10.f, true);
    readNumber("MouseSensitivityZoomed", next.scopeSens, .01f, 10.f, true);
    readFlag("HoldInputForADS", next.toggleAim, false, true);
    readFlag("HoldInputForSniperScopes", next.toggleScope, false, true);
    readFlag("ToggleCrouch", next.toggleCrouch, false);
    readFlag("ToggleWalk", next.toggleWalk, false);
    readFlag("LeftHanded", next.leftHanded, false);
    readFlag("AutoEquipPrioritizeStrongest", next.autoEquip, false);
    readFlag("ShowBulletTracers", next.tracers, true);
    readFlag("ShowBlood", next.blood, true);

    if (const auto it = ini.find("ColorBlindMode"); it == ini.end()) next.outlineColor = 0;
    else {
        float cb = 0;
        if (parseFloat(it->second, cb)) {
            const int mode = int(std::lround(cb));
            // VALORANT: 0 Red, 1 Purple (Tritanopia), 2 Yellow (Deuteranopia), 3 Yellow (Protanopia)
            next.outlineColor = mode == 0 ? 0.f : mode == 1 ? 1.f : 2.f;
        }
    }

    if (const auto it = ini.find("SavedCrosshairProfileData"); it != ini.end()) {
        Json parsed;
        bool ok = parseJson(it->second, parsed);
        if (ok && parsed.kind == Json::String) {
            const std::string inner = std::move(parsed.text);
            parsed = {};
            ok = parseJson(inner, parsed);
        }
        if (ok && parsed.kind == Json::Object) {
            if (const Json* profiles = parsed.get("profiles"); profiles && profiles->kind == Json::Array && !profiles->items.empty()) {
                std::vector<Crosshair> loaded;
                const size_t count = std::min(profiles->items.size(), kMaxCrosshairs);
                loaded.reserve(count);
                for (size_t i = 0; i < count; i++)
                    if (profiles->items[i].kind == Json::Object) loaded.push_back(readCrosshairProfile(profiles->items[i], i));
                if (!loaded.empty()) {
                    const int cur = parsed.get("currentProfile") ? int(parsed.get("currentProfile")->asNumber(0)) : 0;
                    next.crosshairs = std::move(loaded);
                    next.currentCrosshair = float(std::clamp(cur, 0, int(next.crosshairs.size()) - 1));
                    result.crosshairs = int(next.crosshairs.size());
                }
            }
        }
    }

    result.keys = importKeybinds(next.keys, accountDir / L"WindowsClient" / L"BackupKeybinds.json");
    result.account = accountDir.filename().string();
    settings = std::move(next);
    return true;
}

bool importLatestValorantConfig(Settings& settings, ValorantImport& result, std::string& error, const std::filesystem::path& configDir) {
    const auto accounts = valorantAccounts(configDir);
    if (accounts.empty()) {
        error = "No local VALORANT settings found on this PC.";
        return false;
    }
    return importValorantConfig(settings, accounts.front(), result, error);
}
