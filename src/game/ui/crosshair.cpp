#include "game/ui/crosshair.h"
#include "game/ui/language.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

const unsigned kCrosshairColors[8] = {0xFFFFFF, 0x00FF00, 0x7FFF00, 0xDFFF00, 0xFFFF00, 0x00FFFF, 0xFF00FF, 0xFF0000};

static unsigned colorOf(int color, bool own, unsigned rgba) {
    return own || color > 7 ? rgba >> 8 : kCrosshairColors[std::clamp(color, 0, 7)];
}

unsigned CrosshairLayer::finalColor() const { return colorOf(color, customColor, rgba); }
unsigned ScopeCrosshair::finalColor() const { return colorOf(color, customColor, rgba); }

namespace {
    // One visit per key, in the order the game exports. The same list is used for reading and writing.
    struct Num {
        float lo, hi;
        bool whole;
    };

    template <class V> void lines(V& v, char k, CrosshairLines& l, float maxLength, float maxOffset) {
        const auto n = [k](const char* s) { return std::string(1, k) + s; };
        v(n("b"), l.shows);
        v(n("t"), l.thickness, Num{0, 10, true});
        v(n("l"), l.length, Num{0, maxLength, true});
        v(n("v"), l.vertical, Num{0, 20, true});
        v(n("g"), l.separate);
        v(n("o"), l.offset, Num{0, maxOffset, true});
        v(n("a"), l.opacity, Num{0, 1, false});
        v(n("m"), l.movement);
        v(n("f"), l.shot);
        v(n("s"), l.movementScale, Num{0, 3, false});
        v(n("e"), l.firingScale, Num{0, 3, false});
    }

    template <class V> void screen(V& v, CrosshairLayer& m, Crosshair* general) {
        v("c", m.color, 8);
        v.color("u", m.rgba);
        v("h", m.outline);
        v("t", m.outlineThickness, Num{1, 6, true});
        v("o", m.outlineOpacity, Num{0, 1, false});
        v("d", m.point);
        v("b", m.customColor);
        v("z", m.dotThickness, Num{1, 6, true});
        v("a", m.dotOpacity, Num{0, 1, false});
        if (general) {
            v("f", general->fadeOnShot);
            v("s", general->spectated);
        }
        v("m", m.noMinError);
        lines(v, '0', m.inside, 20, 20);
        lines(v, '1', m.outside, 10, 40);
    }

    template <class V> void section(V& v, char s, Crosshair& c) {
        if (s == '0') {
            v("p", c.primaryWhenAiming);
            v("c", c.primaryForAll);
            v("s", c.advanced);
        } else if (s == 'P') screen(v, c.primary, &c);
        else if (s == 'A') screen(v, c.sight, nullptr);
        else {
            v("b", c.scope.customColor);
            v("c", c.scope.color, 8);
            v.color("t", c.scope.rgba);
            v("d", c.scope.point);
            v("s", c.scope.size, Num{0, 4, false});
            v("o", c.scope.opacity, Num{0, 1, false});
        }
    }

    struct Reading {
        std::string lookupKey, value;
        bool found = false, suits = true;

        bool number(float& f) {
            char* end = nullptr;
            f = std::strtof(value.c_str(), &end);
            return suits = !value.empty() && end && !*end && std::isfinite(f);
        }

        void operator()(const std::string& k, bool& b) {
            if (k != lookupKey) return;
            found = true;
            if (float f; number(f)) {
                suits = f == 0 || f == 1;
                if (suits) b = f != 0;
            }
        }

        void operator()(const std::string& k, int& i, int hi) {
            if (k != lookupKey) return;
            found = true;
            if (float f; number(f)) {
                suits = f >= 0 && f <= float(hi) && f == std::floor(f);
                if (suits) i = int(f);
            }
        }

        void operator()(const std::string& k, float& x, Num n) {
            if (k != lookupKey) return;
            found = true;
            if (float f; number(f)) {
                suits = f >= n.lo && f <= n.hi && (!n.whole || f == std::floor(f));
                if (suits) x = f;
            }
        }

        void color(const std::string& k, unsigned& c) {
            if (k != lookupKey) return;
            found = true;
            suits = value.size() == 8 && std::all_of(value.begin(), value.end(), [](unsigned char q) {
                return std::isxdigit(q) != 0;
            });
            if (suits) c = unsigned(std::strtoul(value.c_str(), nullptr, 16));
        }
    };

    struct Listing {
        std::vector<std::pair<std::string, std::string>> r;

        static std::string text(float f) {
            char b[32];
            std::snprintf(b, sizeof b, "%.3f", double(f));
            std::string s = b;
            while (s.back() == '0') s.pop_back();
            if (s.back() == '.') s.pop_back();
            return s;
        }

        void operator()(const std::string& k, bool& b) { r.push_back({k, b ? "1" : "0"}); }
        void operator()(const std::string& k, int& i, int) { r.push_back({k, std::to_string(i)}); }
        void operator()(const std::string& k, float& f, Num) { r.push_back({k, text(f)}); }

        void color(const std::string& k, unsigned& c) {
            char b[16];
            std::snprintf(b, sizeof b, "%08X", c);
            r.push_back({k, b});
        }
    };
}

bool parseCode(const std::string& code, Crosshair& c, std::string& error) {
    std::vector<std::string> p(1);
    for (char q : code)
        if (q == ';') p.emplace_back();
        else if (!std::isspace(static_cast<unsigned char>(q)))
            p.back() += q;
    if (p.size() > 1 && p.back().empty()) p.pop_back();
    if (p[0] != "0") {
        error = tr("The code must start with 0");
        return false;
    }
    Crosshair n;
    n.name = c.name;
    char s = '0';
    std::set<char> views;
    std::set<std::string> loadedOnes;
    for (size_t i = 1; i < p.size();) {
        if (p[i] == "P" || p[i] == "A" || p[i] == "S") {
            s = p[i][0];
            if (!views.insert(s).second) {
                error = tr("Section ") + p[i] + tr(" appears twice");
                return false;
            }
            i++;
            continue;
        }
        if (i + 1 >= p.size() || p[i].empty()) {
            error = tr("Incomplete code near \"") + p[i] + "\"";
            return false;
        }
        Reading l;
        l.lookupKey = p[i];
        l.value = p[i + 1];
        section(l, s, n);
        if (!l.found) n.others.push_back({std::string(1, s) + ":" + p[i], p[i + 1]});
        else if (!l.suits) {
            error = tr("Invalid value: ") + p[i] + ";" + p[i + 1];
            return false;
        }
        loadedOnes.insert(std::string(1, s) + p[i]);
        i += 2;
    }
    // Without its own vertical length, it follows the horizontal one.
    const auto joins = [&](CrosshairLines& l, const char* k) { if (!l.separate && !loadedOnes.count(k)) l.vertical = l.length; };
    joins(n.primary.inside, "P0v");
    joins(n.primary.outside, "P1v");
    joins(n.sight.inside, "A0v");
    joins(n.sight.outside, "A1v");
    c = std::move(n);
    return true;
}

std::string writeCode(const Crosshair& c) {
    Crosshair player = c, standard;
    const auto joins = [](CrosshairLines& l) { if (!l.separate) l.vertical = l.length; };
    for (CrosshairLayer* m : {&player.primary, &player.sight}) {
        joins(m->inside);
        joins(m->outside);
    }
    std::string r = "0";
    for (char s : {'0', 'P', 'A', 'S'}) {
        Listing a, b;
        section(a, s, player);
        section(b, s, standard);
        std::string t;
        bool sep0 = false, sep1 = false;
        for (const auto& [k, v] : a.r) {
            if (k == "0g") sep0 = v == "1";
            if (k == "1g") sep1 = v == "1";
        }
        for (size_t i = 0; i < a.r.size(); i++) {
            const auto& [k, v] = a.r[i];
            if (v == b.r[i].second || (k == "0v" && !sep0) || (k == "1v" && !sep1)) continue;
            t += ";" + k + ";" + v;
        }
        for (const auto& [k, v] : c.others)
            if (k[0] == s) t += ";" + k.substr(2) + ";" + v;
        if (s == '0') r += t;
        else if (!t.empty() || s == 'P')
            r += std::string(";") + s + t;
    }
    return r;
}

std::vector<Trace> crosshairStrokes(const CrosshairLayer& m, float cx, float cy, float shot, float movement, float minimum,
    float top) {
    std::vector<Trace> r;
    const float x = std::floor(cx), y = std::floor(cy);
    for (const CrosshairLines* l : {&m.inside, &m.outside}) {
        if (!l->shows || l->thickness <= 0 || l->opacity <= 0) continue;
        const float outside = std::round(l->offset + (l->shot ? std::max(0.f, shot - (m.noMinError ? minimum : 0))
            * l->firingScale : 0) + (l->movement ? movement * l->movementScale : 0)), g = l->thickness, h = l->length,
            v = l->separate ? l->vertical : l->length;
        // odd thickness has no exact middle on screen: the game moves the extra pixel up and to the left
        const float odd = float(int(g) % 2), a = std::floor(-g / 2);
        if (h > 0) {
            r.push_back({x + outside, y + a, x + outside + h, y + a + g, l->opacity});
            r.push_back({x - outside - odd - h, y + a, x - outside - odd, y + a + g, l->opacity});
        }
        if (v > 0) {
            r.push_back({x + a, y + outside, x + a + g, y + outside + v, l->opacity});
            if (top > 0)
                r.push_back({x + a, y - outside - odd - v, x + a + g, y - outside - odd, l->opacity * top, true});
        }
    }
    if (m.point && m.dotOpacity > 0) {
        const float a = -std::ceil(m.dotThickness / 2);
        r.push_back({x + a, y + a, x + a + m.dotThickness, y + a + m.dotThickness, m.dotOpacity});
    }
    return r;
}

bool roundCrosshair(const std::string& a) { return a == "Shorty" || a == "Bucky" || a == "Judge"; }

Jump weaponJump(const std::string& a) {
    if (roundCrosshair(a))
        return {25, .275f, 200, .25f};  // CircleCrosshairHud
    if (a == "Classic" || a == "Ghost" || a == "Bandit" || a == "Guardian")
        return {.45f, .9f, 100, .25f};  // FastSemiCrosshairHud
    if (a == "Sheriff" || a == "Marshal" || a == "Outlaw" || a == "Operator")
        return {.45f, 1.1f, 100, .25f};  // SlowSemiCrosshairHud
    return {.45f, .5f, 100, .25f};  // LineCrosshairHud
}

float openness(const Jump& s, float error, float t, float fireRate) {
    const float recovery = std::max(1e-3f, std::min(s.maxReturn, s.returnPerShot / 100 / std::max(fireRate, .1f)));
    return error + std::max(s.minimum, error * s.perAngle / 100) * std::clamp(1 - t / recovery, 0.f, 1.f);
}
