#include "game/audio/ambience.h"
#include <algorithm>
#include <cmath>
#include <sstream>
#include <utility>
#include "engine/core/file_reader.h"

namespace {
    constexpr float kChange = .8f;  // seconds between the tone of a room and the next
    constexpr float kHeard = .002f;  // below this, -54 dB, nothing is played

    float volumeAt(const std::vector<float>& c, float dist) {
        const float x = std::clamp(dist / 250, 0.f, float(c.size() - 1));
        const size_t k = size_t(x), n = std::min(k + 1, c.size() - 1);
        return c[k] + (c[n] - c[k]) * (x - float(k));
    }
}

bool Ambience::Room::has(const Vec3& p) const {
    for (size_t i = 0; i + 3 < sides.size(); i += 4)
        if (sides[i] * p.x + sides[i + 1] * p.y + sides[i + 2] * p.z > sides[i + 3]) return false;
    return true;
}

std::shared_ptr<Ambience::Data> Ambience::read(const std::wstring& file) {
    try {
        FileReader l;
        if (!readWhole(file, l.b)) return {};
        char mark[4];
        l.copy(mark, 4);
        const bool isFirst = std::string(mark, 4) == "TRN1";  // without the rounds
        if (!isFirst && std::string(mark, 4) != "TRN2") return {};
        auto d = std::make_shared<Data>();
        d->waves.resize(l.count(12));
        for (PackedWave& w : d->waves) {
            w.channels = l.one<int>();
            w.rate = l.one<int>();
            w.data.resize(l.count(1));
            if (w.channels < 1 || w.channels > 2 || w.rate < 8000 || w.rate > 48000 || w.data.empty()
                || w.data.size() % size_t(w.channels * PackedWave::kBytes)) return {};
            l.copy(w.data.data(), w.data.size());
        }
        d->sounds.resize(l.count(4));
        for (auto& s : d->sounds) {
            s.resize(l.count(32));
            for (Voice& v : s) {
                for (float* x : {&v.gain, &v.centMin, &v.centMax, &v.lag}) *x = l.one<float>();
                v.kind = l.one<int>();
                v.pause = l.one<float>();
                v.longest = l.one<float>();
                v.waves.resize(l.count(4));
                for (int& w : v.waves)
                    if (w = l.one<int>(); w < 0 || size_t(w) >= d->waves.size()) return {};
                if (v.waves.empty()) return {};
                v.curve.resize(41);
                l.copy(v.curve.data(), v.curve.size() * 4);
            }
        }
        const auto soundOf = [&] {
            const int s = l.one<int>();
            if (s < 0 || size_t(s) >= d->sounds.size()) throw std::runtime_error("bad sound");
            return s;
        };
        d->rooms.resize(l.count(12));
        for (Room& r : d->rooms) {
            r.sound = soundOf();
            r.priority = l.one<float>();
            r.sides.resize(l.count(16) * 4);
            l.copy(r.sides.data(), r.sides.size() * 4);
        }
        d->places.resize(l.count(12));
        for (Place& p : d->places) {
            p.sound = soundOf();
            p.reach = std::max(.01f, l.one<float>());
            p.delay = isFirst ? 0 : l.one<float>();
            if (!isFirst) p.rounds.resize(l.count(4));
            for (int& r : p.rounds) r = l.one<int>();
            p.at.resize(l.count(12));
            l.copy(p.at.data(), p.at.size() * sizeof(Vec3));
        }
        return d;
    } catch (const std::exception&) { return {}; }
}

void Ambience::open(const std::wstring& file) { reading_ = std::async(std::launch::async, [file] { return read(file); }).share(); }

void Ambience::quiet(Sound& sound, Source& s) {
    for (Playing& p : s.voices) {
        if (p.id) sound.endWave(p.id);
        p.id = 0;
    }
}

void Ambience::step(Sound& sound, Source& s, float dist, float side, float level, double time) {
    const std::vector<Voice>& voices = data_->sounds[size_t(s.sound)];
    if (s.voices.empty()) {
        s.voices.resize(voices.size());
        for (size_t i = 0; i < voices.size(); i++) s.voices[i].again = time + voices[i].lag;
    }
    for (size_t i = 0; i < voices.size(); i++) {
        const Voice& v = voices[i];
        Playing& p = s.voices[i];
        const float g = v.gain * volumeAt(v.curve, dist) * level;
        if (p.id && (g < kHeard || sound.isWaveOver(p.id))) {
            if (g >= kHeard || v.kind != 1) p.again = v.kind == 0 ? 1e30 : time + std::uniform_real_distribution<float>(v.pause, v.longest + 1e-3f)(rnd_);
            sound.endWave(p.id);
            p.id = 0;
        }
        if (p.id) sound.placeWave(p.id, g, side);
        else if (v.kind == 0 && g < kHeard && time >= p.again) p.again = 1e30;  // it sounded far from here
        else if (g >= kHeard && time >= p.again) {
            const int n = int(v.waves.size());
            int k = int(rnd_() % unsigned(n));
            if (n > 1 && k == p.last) k = (k + 1) % n;
            p.last = k;
            const float cents = std::uniform_real_distribution<float>(std::min(v.centMin, v.centMax), std::max(v.centMin, v.centMax) + 1e-3f)(rnd_);
            // what never ends starts anywhere in it, like in the game (its Seek action)
            p.id = sound.startWave(data_->waves[size_t(v.waves[size_t(k)])], v.kind == 1, v.kind == 1 ? float(rnd_() % 1000) / 1000 : 0,
                std::pow(2.f, cents / 1200), g, side);
        }
    }
}

void Ambience::startRound(double time) {
    if (round_ && time - roundAt_ < .5) return;  // the same one: whoever restarts may ask more than once
    round_ = round_ % kRounds + 1;
    roundAt_ = time;
    for (size_t i = 0; data_ && i < spots_.size(); i++)
        if (!data_->places[i].rounds.empty()) spots_[i].stale = true;
}

void Ambience::update(Sound& sound, bool on, const Vec3& ear, const std::function<float(const Vec3&)>& side, double time, float dt) {
    if (!data_ && reading_.valid() && reading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        data_ = reading_.get();
        reading_ = {};
        if (!data_) return;
        std::vector<bool> isTone(data_->sounds.size());
        for (const Room& r : data_->rooms) isTone[size_t(r.sound)] = true;
        for (size_t i = 0; i < isTone.size(); i++)
            if (isTone[i]) tones_.push_back({int(i)});
        for (const Place& p : data_->places) spots_.push_back({p.sound});
    }
    if (!data_) return;
    if (!on) {
        for (Source& s : tones_) quiet(sound, s), s.level = 0;
        for (Source& s : spots_) quiet(sound, s);
        return;
    }
    const Room* in = nullptr;
    for (const Room& r : data_->rooms)
        if ((!in || r.priority > in->priority) && r.has(ear)) in = &r;
    for (Source& s : tones_) {
        const float wanted = in && in->sound == s.sound ? 1.f : 0.f;
        s.level += std::clamp(wanted - s.level, -dt / kChange, dt / kChange);
        // of equal power, so that nothing dips in between
        step(sound, s, 0, 0, std::sin(s.level * 1.57079633f), time);
    }
    for (size_t i = 0; i < spots_.size(); i++) {
        const Place& p = data_->places[i];
        if (std::exchange(spots_[i].stale, false)) {
            quiet(sound, spots_[i]);
            spots_[i].voices.clear();
        }
        if (!p.rounds.empty() && (time < roundAt_ + p.delay || std::find(p.rounds.begin(), p.rounds.end(), round_) == p.rounds.end())) continue;
        const Vec3* nearest = nullptr;
        float least = 1e30f;
        for (const Vec3& a : p.at)
            if (const float d = dot(a - ear, a - ear); d < least) least = d, nearest = &a;
        if (nearest) step(sound, spots_[i], std::sqrt(least) / p.reach, side(*nearest), 1, time);
    }
}

std::string Ambience::list() const {
    std::ostringstream o;
    if (!data_) return "no ambience\n";
    o << data_->rooms.size() << " rooms " << data_->places.size() << " places, round " << round_ << '\n';
    for (size_t i = 0; i < spots_.size(); i++)
        if (const auto& r = data_->places[i].rounds; std::find(r.begin(), r.end(), round_) != r.end())
            o << "of this round " << spots_[i].sound << " after " << data_->places[i].delay << (spots_[i].voices.empty() ? "" : " began") << '\n';
    const auto say = [&](const char* what, const std::vector<Source>& l) {
        for (const Source& s : l)
            for (const Playing& p : s.voices)
                if (p.id) o << what << ' ' << s.sound << " level " << s.level << " id " << p.id << '\n';
    };
    say("tone", tones_);
    say("place", spots_);
    return o.str();
}
