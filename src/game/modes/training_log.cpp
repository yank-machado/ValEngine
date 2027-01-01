#include "game/modes/training_log.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

std::string LogLine::quoted(const std::string& v) {
    std::string r = "\"";
    for (const char c : v)
        if (c == '"' || c == '\\') r += '\\', r += c;
        else if (static_cast<unsigned char>(c) < 32) {
            char t[8];
            std::snprintf(t, sizeof t, "\\u%04x", unsigned(c));
            r += t;
        } else r += c;
    return r + "\"";
}

std::string LogLine::written(double v, int decimals) {
    if (!std::isfinite(v)) return "null";
    char t[64];
    std::snprintf(t, sizeof t, "%.*f", decimals, v);
    std::string r = t;
    if (r.find('.') != r.npos) {
        while (r.back() == '0') r.pop_back();
        if (r.back() == '.') r.pop_back();
    }
    return r == "-0" ? "0" : r;
}

LogLine& LogLine::raw(const char* key, const std::string& json) {
    text_ += ",\"" + std::string(key) + "\":" + json;
    return *this;
}

LogLine& LogLine::number(const char* key, double v, int decimals) { return raw(key, written(v, decimals)); }

LogLine& LogLine::list(const char* key, const std::vector<double>& v, int decimals) {
    std::string r = "[";
    for (const double x : v) r += (r.size() > 1 ? "," : "") + written(x, decimals);
    return raw(key, r + "]");
}

const char* whyOf(int hit, int withoutRoll, int aimOnly, bool hasTarget) {
    if (hit > withoutRoll) return "luck";
    if (hit < withoutRoll) return "spread";
    if (hit < aimOnly) return "recoil";
    if (hit) return "hit";
    return hasTarget ? "aim" : nullptr;
}

double partOf(std::vector<double> v, double part) {
    if (v.empty()) return 0;
    const auto at = v.begin() + std::ptrdiff_t(std::min(double(v.size() - 1), std::floor(double(v.size()) * part)));
    std::nth_element(v.begin(), at, v.end());
    return *at;
}

void TrainingLog::open(const std::string& when, const LogLine& first, double now) {
    close();
    if (folder_.empty()) return;
    name_ = when;
    for (char& c : name_) c = c == ' ' ? '_' : c == ':' ? '-' : c;
    since_ = flushed_ = now;
    open_ = true;
    addAt(first, now, now);
    first_ = std::move(waiting_);
    waiting_.clear();
}

void TrainingLog::addAt(const LogLine& line, double at, double now) {
    if (!open_) return;
    std::string text = line.done();
    // the time comes right after the type
    const size_t comma = text.find(',');
    text.insert(comma == text.npos ? text.size() - 1 : comma, ",\"t\":" + LogLine::written(at - since_, 4));
    waiting_ += text + "\n";
    constexpr size_t kLarge = 1 << 22;
    if (!kept_ && waiting_.size() > kLarge) waiting_.erase(0, waiting_.find('\n', kLarge / 2) + 1);  // a long walk without a shot
    if (kept_ && now - flushed_ > 1) {
        flush();
        flushed_ = now;
    }
}

// The files of this folder that are not of a session stay.
static void forgetOld(const std::filesystem::path& folder, size_t most) {
    std::vector<std::filesystem::path> all;
    std::error_code e;
    for (std::filesystem::directory_iterator i(folder, e), end; !e && i != end; i.increment(e))
        if (i->path().extension() == ".jsonl" && i->path().stem().string().size() >= 19 && i->path().stem().string()[10] == '_') all.push_back(i->path());
    std::sort(all.begin(), all.end());
    for (size_t k = 0; k + most < all.size(); k++) {
        std::filesystem::remove(all[k], e);
        for (int n = 1; std::filesystem::remove(folder / (all[k].stem().string() + "_mark" + std::to_string(n) + ".bmp"), e); n++) {}
    }
}

void TrainingLog::keep() {
    if (!open_ || kept_) return;
    std::error_code e;
    std::filesystem::create_directories(folder_, e);
    // two in the same second
    const std::string base = name_;
    for (int n = 2; std::filesystem::exists(folder_ / (name_ + ".jsonl"), e) && n < 100; n++) name_ = base + "_" + std::to_string(n);
    file_.open(folder_ / (name_ + ".jsonl"), std::ios::binary | std::ios::trunc);
    if (!file_) {
        open_ = false;
        return;
    }
    kept_ = true;
    file_ << first_;
    flush();
    forgetOld(folder_, kSessions);
}

void TrainingLog::flush() {
    file_ << waiting_ << std::flush;
    waiting_.clear();
}

void TrainingLog::close() {
    if (kept_) flush();
    file_.close();
    waiting_.clear();
    first_.clear();
    open_ = kept_ = false;
}
