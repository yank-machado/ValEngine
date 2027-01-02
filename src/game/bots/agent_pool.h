// The agents the bots can be. All of them together take too much video memory, so only a few are loaded: the ones on the map and the
// next ones. Whoever leaves the map gives its place to another, read in the background.
#pragma once
#include "game/weapons/effects.h"
#include "game/weapons/hands.h"
#include <future>
#include <random>

struct AgentBody : Hands {
    int body = 0;  // which of the two bodies of BotSkeleton it copies
    std::string file;
    P<ID3D11ShaderResourceView> portrait;  // the one of the interface
    WeaponEffects fx;  // always on: the face of KAY/O
    mutable std::vector<int> from;  // bone of the shared body that each bone copies, filled when first drawn
};

inline constexpr const char* kAgentVersion = "TRA4";

class AgentPool {
public:
    ~AgentPool() {
        if (load_.valid()) load_.wait();
        if (playerLoad_.valid()) playerLoad_.wait();
    }
    void init(ID3D11Device* d, const std::filesystem::path& folder, unsigned seed);
    void refresh();  // reads the list again: the extraction adds agents one by one
    // One step: receives what finished loading and starts the next one. used: places on the map now. living: bots of the match.
    void step(const std::vector<int>& used, int living, bool wait = false);
    bool ready(int living) const;  // enough for everybody, or nothing else to load
    size_t known() const { return known_.size(); }
    const AgentBody* at(int place) const { return find(place).get(); }
    std::shared_ptr<const AgentBody> share(int place) const { return find(place); }
    P<ID3D11ShaderResourceView> portrait(int place) const { const AgentBody* a = at(place); return a ? a->portrait : nullptr; }
    P<ID3D11ShaderResourceView> anyPortrait();  // of one of the loaded ones, by lot
    // The agent of the player, for the body it leaves: apart from the others, which no bot takes.
    static constexpr int kPlayer = 1000;
    void wear(const std::string& file);  // once per frame; reads it in the background
    std::vector<int> bodies() const;  // for Bots::agents; without the one that is apart
    std::string apart;  // where each one is somebody else: the agent of the player, which no bot takes
    std::string only;  // tests: just this agent
    static constexpr int kMost = 13;  // on the map at the same time; more bots than this repeat them
private:
    static constexpr int kNext = 3;
    bool isApart(size_t place) const { return !apart.empty() && places_[place] && places_[place]->file == apart; }
    bool start(size_t place);
    std::shared_ptr<const AgentBody> find(int place) const {
        return place == kPlayer ? player_ : place < 0 || size_t(place) >= places_.size() ? nullptr : places_[size_t(place)];
    }
    std::shared_ptr<const AgentBody> player_;
    std::string playerFile_;  // the one in player_, or being read
    std::future<std::shared_ptr<const AgentBody>> playerLoad_;
    ID3D11Device* d_ = nullptr;
    std::filesystem::path folder_;
    std::vector<Agent> known_;
    std::vector<std::string> bad_;  // could not be read
    std::vector<std::shared_ptr<const AgentBody>> places_;
    std::vector<char> worn_;  // was on the map: gives its place when it leaves
    std::future<std::shared_ptr<const AgentBody>> load_;
    size_t loading_ = 0;
    std::string loadingFile_;
    std::mt19937 rng_;
};
