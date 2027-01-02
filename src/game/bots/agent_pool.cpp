#include "game/bots/agent_pool.h"
#include <algorithm>

static std::shared_ptr<const AgentBody> readAgent(ID3D11Device* d, const std::filesystem::path& file, const std::string& name) {
    auto r = std::make_shared<AgentBody>();
    FileReader l = openLook(file, kAgentVersion);
    readLook(l, d, *r);
    r->body = std::clamp(l.one<int>(), 0, 1);
    r->file = name;
    if (const int i = l.one<int>(); i >= 0 && size_t(i) < r->tex.size()) r->portrait = r->tex[size_t(i)];
    r->fx.read(l, d, r->mat.size(), false);
    return r;
}

void AgentPool::init(ID3D11Device* d, const std::filesystem::path& folder, unsigned seed) {
    d_ = d;
    folder_ = folder;
    rng_.seed(seed);
    refresh();
}

void AgentPool::refresh() {
    known_ = loadAgents(folder_);
    if (!only.empty()) std::erase_if(known_, [&](const Agent& a) { return a.name != only && a.file != only; });
}

void AgentPool::wear(const std::string& file) {
    if (playerLoad_.valid()) {
        if (playerLoad_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        try { player_ = playerLoad_.get(); } catch (const std::exception&) { player_ = nullptr; }
    }
    if (file == playerFile_ || std::none_of(known_.begin(), known_.end(), [&](const Agent& a) { return a.file == file; })) return;
    playerFile_ = file;
    playerLoad_ = std::async(std::launch::async, [d = d_, path = folder_ / (file + ".agent"), file] { return readAgent(d, path, file); });
}

bool AgentPool::start(size_t place) {
    std::vector<const Agent*> choices;
    for (const Agent& a : known_)
        if (a.file != apart && std::none_of(places_.begin(), places_.end(), [&](const auto& p) { return p && p->file == a.file; })
            && std::find(bad_.begin(), bad_.end(), a.file) == bad_.end())
            choices.push_back(&a);
    if (choices.empty()) return false;
    loadingFile_ = choices[rng_() % choices.size()]->file;
    loading_ = place;
    load_ = std::async(std::launch::async, [d = d_, file = folder_ / (loadingFile_ + ".agent"), name = loadingFile_] {
        return readAgent(d, file, name);
    });
    return true;
}

void AgentPool::step(const std::vector<int>& used, int living, bool wait) {
    living = std::min(living, kMost);
    if (places_.size() < size_t(living + kNext)) {
        places_.resize(size_t(living + kNext));
        worn_.resize(places_.size());
    }
    auto onMap = [&](size_t i) { return std::find(used.begin(), used.end(), int(i)) != used.end(); };
    for (size_t i = 0; i < places_.size(); i++) if (onMap(i)) worn_[i] = 1;
    do {
        if (load_.valid()) {
            if (!wait && load_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
            try {
                auto fresh = load_.get();
                if (onMap(loading_)) return;  // its place was taken meanwhile; another one will come
                places_[loading_] = std::move(fresh);
                worn_[loading_] = 0;
            } catch (const std::exception&) { bad_.push_back(loadingFile_); }
        }
        size_t place = places_.size();
        for (size_t i = 0; i < places_.size(); i++)
            if (!places_[i] || (place == places_.size() && (worn_[i] || isApart(i)) && !onMap(i))) {
                place = i;
                if (!places_[i]) break;
            }
        if (place == places_.size() || !start(place)) return;
    } while (wait);
}

bool AgentPool::ready(int living) const {
    int n = 0;
    for (size_t i = 0; i < places_.size(); i++) n += places_[i] && !isApart(i);
    living = std::min(living, kMost);
    // without a place for each one yet, it has not begun to read them
    return n >= living || (!load_.valid() && places_.size() >= size_t(living + kNext));
}

P<ID3D11ShaderResourceView> AgentPool::anyPortrait() {
    std::vector<int> loaded;
    for (size_t i = 0; i < places_.size(); i++) if (places_[i] && places_[i]->portrait) loaded.push_back(int(i));
    return loaded.empty() ? nullptr : portrait(loaded[rng_() % loaded.size()]);
}

std::vector<int> AgentPool::bodies() const {
    std::vector<int> r;
    for (size_t i = 0; i < places_.size(); i++) r.push_back(places_[i] && !isApart(i) ? places_[i]->body : -1);
    return r;
}
