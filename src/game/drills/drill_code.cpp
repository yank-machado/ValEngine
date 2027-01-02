#include "game/drills/drill_code.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <stdexcept>

// kTag, the version, "-" and, in base 64: how many bytes the drill has, their sum and the drill. The places are written as the way from the
// one before, in tenths of a centimeter, so that most of them take few letters. Base 64 is the common one, with + and /, since the chats
// take _ and * for bold and italic.
namespace {
    constexpr const char* kTag = "VALDRILL";
    constexpr int kVersion = 2;  // 2: bots that stand still
    constexpr const char* kLetters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    constexpr float kCoordinate = 10, kAngle = 1000, kSeconds = 100, kFarthest = 1e6f;
    constexpr size_t kLongestTitle = 63, kLongestMap = 32;
    enum Has { Defense = 1, Planted = 2, Still = 4 };
    enum SpotHas { Crouched = 32, Opens = 64 };  // over the weapon

    uint32_t sumOf(const std::string& bytes) {
        uint32_t h = 2166136261u;
        for (const char c : bytes) h = (h ^ uint8_t(c)) * 16777619u;
        return h;
    }

    struct Writer {
        std::string bytes;
        Vec3 last;
        void count(uint64_t v) {
            for (; v > 127; v >>= 7) bytes += char(v & 127 | 128);
            bytes += char(v);
        }
        void number(float v, float scale) {
            const int64_t n = std::llround(double(v) * scale);
            count(uint64_t(n) << 1 ^ uint64_t(n >> 63));
        }
        void text(const std::string& s) {
            count(s.size());
            bytes += s;
        }
        // rounded before the subtraction: the error does not add up along the way
        void place(const Vec3& v) {
            const auto tenths = [](float c) { return std::round(c * kCoordinate); };
            const Vec3 now{tenths(v.x), tenths(v.y), tenths(v.z)};
            for (const float d : {now.x - last.x, now.y - last.y, now.z - last.z}) number(d, 1);
            last = now;
        }
    };

    struct Reader {
        const std::string& bytes;
        size_t at = 0;
        Vec3 last;
        uint8_t byte() {
            if (at >= bytes.size()) throw std::runtime_error("short");
            return uint8_t(bytes[at++]);
        }
        uint64_t count(uint64_t most = UINT64_MAX) {
            uint64_t v = 0;
            for (int shift = 0;; shift += 7) {
                if (shift > 56) throw std::runtime_error("long number");
                const uint8_t b = byte();
                v |= uint64_t(b & 127) << shift;
                if (b < 128) break;
            }
            if (v > most) throw std::runtime_error("too many");
            return v;
        }
        float number(float scale) {
            const uint64_t v = count();
            return float(double(int64_t(v >> 1) ^ -int64_t(v & 1)) / scale);
        }
        std::string text(size_t most) {
            const size_t n = size_t(count(most));
            if (n > bytes.size() - at) throw std::runtime_error("short");
            at += n;
            return bytes.substr(at - n, n);
        }
        Vec3 place() {
            const float x = number(1), y = number(1), z = number(1);
            last = last + Vec3{x, y, z};
            const Vec3 v = last * (1 / kCoordinate);
            for (const float c : {v.x, v.y, v.z})
                if (!(std::fabs(c) < kFarthest)) throw std::runtime_error("too far");
            return v;
        }
    };

    DrillPlan readPlan(const std::string& bytes) {
        Reader r{bytes};
        DrillPlan p;
        const uint64_t has = r.count();
        p.still = has & Still;
        p.map = r.text(kLongestMap);
        p.site = r.text(kLongestMap);
        p.title = r.text(kLongestTitle);
        // they go to a file where each line is a thing
        if (!std::all_of(p.map.begin(), p.map.end(), [](unsigned char c) { return c < 128 && std::isalnum(c); })) throw std::runtime_error("bad map");
        std::erase_if(p.title, [](unsigned char c) { return c < 32 || c == 127; });
        p.seconds = int(r.count(10000));
        p.few = int(r.count(100));
        p.many = int(r.count(100));
        p.start = r.place();
        p.yaw = r.number(kAngle);
        if ((p.defense = has & Defense)) {
            p.atOnce = int(r.count(DrillPlan::kMostAtOnce));
            p.gap = r.number(kSeconds);
        }
        if (has & Planted) {
            SpikeSpot s;
            s.pos = r.place();
            s.yaw = r.number(kAngle);
            s.seconds = r.number(kSeconds);
            p.spike = s;
            p.enemies = int(r.count(DrillPlan::kMostEnemies));
        }
        Vec3 before = r.last;
        for (uint64_t left = r.count(DrillPlan::kMostSpots); left > 0; left--) {
            DrillSpot s;
            r.last = before;
            const uint8_t look = r.byte();
            s.gun = (look & 31) - 1;
            s.crouched = look & Crouched;
            const uint64_t way = r.count(DrillPlan::kMostSteps * kOpenWays + kOpenWays - 1);
            s.way = OpenWay(way % kOpenWays);
            s.pos = r.place();
            before = r.last;
            s.yaw = r.number(kAngle);
            for (uint64_t steps = way / kOpenWays; steps > 0; steps--) s.path.push_back(r.place());
            if (look & Opens) s.opens = r.place();
            p.spots.push_back(std::move(s));
        }
        if (!p.settle()) throw std::runtime_error("not a drill");
        return p;
    }
}

std::string writeDrillCode(const DrillPlan& p) {
    Writer w;
    w.count(uint64_t(p.defense ? Defense : 0) | uint64_t(p.spike ? Planted : 0) | uint64_t(p.still ? Still : 0));
    w.text(p.map);
    w.text(p.site);
    size_t cut = std::min(p.title.size(), kLongestTitle);
    while (cut < p.title.size() && cut > 0 && (uint8_t(p.title[cut]) & 0xC0) == 0x80) cut--;  // not in the middle of a letter
    w.text(p.title.substr(0, cut));
    w.count(uint64_t(p.seconds));
    w.count(uint64_t(p.few));
    w.count(uint64_t(p.many));
    w.place(p.start);
    w.number(p.yaw, kAngle);
    if (p.defense) {
        w.count(uint64_t(p.atOnce));
        w.number(p.gap, kSeconds);
    }
    if (p.spike) {
        w.place(p.spike->pos);
        w.number(p.spike->yaw, kAngle);
        w.number(p.spike->seconds, kSeconds);
        w.count(uint64_t(p.enemies));
    }
    w.count(p.spots.size());
    Vec3 before = w.last;
    for (const DrillSpot& s : p.spots) {
        w.last = before;
        w.bytes += char(s.gun + 1 | (s.crouched ? Crouched : 0) | (s.opens ? Opens : 0));
        w.count(s.path.size() * kOpenWays + uint64_t(s.way));
        w.place(s.pos);
        before = w.last;
        w.number(s.yaw, kAngle);
        for (const Vec3& v : s.path) w.place(v);
        if (s.opens) w.place(*s.opens);
    }
    Writer all;
    all.count(w.bytes.size());
    const uint32_t sum = sumOf(w.bytes);
    for (int k = 0; k < 4; k++) all.bytes += char(sum >> 8 * k & 255);
    all.bytes += w.bytes;
    // without anything new, older versions of the application can still read it
    std::string code = kTag + std::to_string(p.still ? kVersion : 1) + "-";
    uint32_t held = 0;
    int bits = 0;
    for (const char c : all.bytes) {
        held = held << 8 | uint8_t(c);
        for (bits += 8; bits >= 6; bits -= 6) code += kLetters[held >> (bits - 6) & 63];
    }
    if (bits) code += kLetters[held << (6 - bits) & 63];
    return code;
}

bool readDrillCode(const std::string& text, DrillPlan& plan, std::string& error) {
    const std::string tag = kTag;
    size_t at = text.find(tag);
    if (at == std::string::npos) {
        error = "There is no drill code in what you copied.";
        return false;
    }
    int version = 0;
    for (at += tag.size(); at < text.size() && std::isdigit(static_cast<unsigned char>(text[at])) && version < 1000; at++) version = version * 10 + text[at] - '0';
    if (version > kVersion) {
        error = "This drill code is from a newer version of ValEngine. Update yours to use it.";
        return false;
    }
    std::string all;
    uint32_t held = 0;
    int bits = 0;
    const std::string letters = kLetters;
    if (at < text.size() && text[at] == '-') at++;
    for (; at < text.size(); at++) {
        if (std::isspace(static_cast<unsigned char>(text[at]))) continue;  // a chat may break it in lines
        const size_t v = letters.find(text[at]);
        if (v == std::string::npos) break;
        held = held << 6 | uint32_t(v);
        if ((bits += 6) >= 8) all += char(held >> (bits -= 8) & 255);
    }
    try {
        Reader head{all};
        const size_t size = size_t(head.count());
        uint32_t sum = 0;
        for (int k = 0; k < 4; k++) sum |= uint32_t(head.byte()) << 8 * k;
        // what comes after the drill is something else that was written there
        const std::string bytes = all.substr(head.at, size);
        if (bytes.size() != size || sumOf(bytes) != sum) throw std::runtime_error("incomplete");
        plan = readPlan(bytes);
        return true;
    } catch (const std::exception&) {
        error = "This drill code is incomplete or was changed. Copy all of it again.";
        return false;
    }
}
