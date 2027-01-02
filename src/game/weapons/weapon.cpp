// Life of the weapon in hand: request, arrival, draw, store and the queries of the application.
#include "game/weapons/weapon_internal.h"
#include <fstream>
#include <filesystem>

void Weapon::launch() {
    std::shared_ptr<Item> equal, same;
    for (const auto& g : stored_)
        if (g->name == requestedName_) {
            same = g;
            if (g->skin == requestedSkin_) equal = g;
        }
    reading_ = std::async(std::launch::async, [=, d = dev_, name = requestedName_, file = requestedFile_, skin = requestedSkin_] {
        if (equal) return equal;
        auto i = std::make_shared<Item>();
        i->name = name;
        i->skin = skin;
        i->base = same ? same->base : read(d, file, nullptr);
        if (!skin.empty()) i->skinPack = read(d, skin, i->base.get());
        if (i->skinPack && !i->skinPack->turns.empty()) {
            const std::filesystem::path p(skin);
            if (const auto form = p.parent_path() / (p.stem().wstring() + L"~form.weapon"); std::filesystem::exists(form))
                i->other = read(d, form.wstring(), i->base.get());
        }
        if (i->skinPack) {
            static unsigned turn = 0;
            i->skinPack->fx.isNew = i->skinPack->fx.state = i->skinPack->fx.picks
                ? int((unsigned(std::chrono::steady_clock::now().time_since_epoch().count() / 1000)
                + turn++) % unsigned(i->skinPack->fx.states)) : 0;
        }
        return i;
    });
}

void Weapon::ask(Renderer& v, const std::string& name, const std::wstring& file, const std::wstring& skin, unsigned side) {
    tRequest_ = std::chrono::steady_clock::now();
    dev_ = v.dev();
    requestedName_ = name;
    requestedFile_ = file;
    requestedSkin_ = skin;
    requestedSide_ = side;
    draw_ = Draw::Normal;
    leaving_ = item_ != nullptr;
    if (reading_.valid()) other_ = true;
    else launch();
}

void Weapon::forget(const std::string& name) {
    for (const auto& g : stored_)
        if (g->name == name) retired_.push_back(g);  // a sound of it may still be playing
    std::erase_if(stored_, [&](const auto& g) { return g->name == name; });
}

void Weapon::renumber() {
    if (!item_) return;
    num_ = item_->base->num;
    if (const auto c = changes.find(item_->name); c != changes.end()) changeStats(num_, c->second);
}

int Weapon::receive(Sound& sound, std::string& error, bool waitFor) {
    if (!reading_.valid()) return -1;
    if (!waitFor && reading_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return 0;
    try {
        auto isNew = reading_.get();
        if (other_) {
            other_ = false;
            launch();
            return 0;
        }
        readMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tRequest_).count();
        // Keeps the last weapons used: going back to them is immediate. Sounds stop before the oldest one is released.
        const bool only = item_ && item_->name == isNew->name;
        std::erase(stored_, isNew);
        stored_.push_back(isNew);
        if (stored_.size() > keeps) {
            if (!silent) sound.muteAll();
            stored_.erase(stored_.begin());
        }
        quiet(sound);
        leaving_ = away_ = false;
        wasCut_ = false;
        falling_.clear();
        eject_.clear();
        ofAction_.clear();
        hasPrevious_ = false;
        flights_.clear();
        putOut();
        if (item_) ammo_[item_->name] = {bullets, reserve};
        item_ = std::move(isNew);
        seenOf_ = nullptr;  // another one may be born in the place of one already released
        pendingOwner_ = ofOthers_ = nullptr;
        side_ = requestedSide_;
        if (!retired_.empty()) {
            if (!silent) sound.muteAll();
            retired_.clear();
        }
        putOut();
        renumber();
        recoil_.use(&num_);
        fx_.forget();
        for (const auto& p : {item_->base, item_->skinPack, item_->other})
            if (p) fx_.prepare(p, p->fx, p->pin);
        unseen_ = 0;
        if (only) {
            startAction(drawing());
            aim_ = view_ = 0;
            way_ = {};
            wanted_ = 0;
            trigger_.stopBurst();
        } else {
            zero();
            if (const auto m = ammo_.find(item_->name); m != ammo_.end()) {
                bullets = m->second.first;
                reserve = m->second.second;
            }
        }
        return 1;
    } catch (const std::exception& e) {
        error = e.what();
        leaving_ = away_ = false;
        if (other_) {
            other_ = false;
            leaving_ = item_ != nullptr;
            launch();
        } else if (item_)
            startAction(names::kEquip);
        return 2;
    }
}

bool Weapon::init(Renderer& v, std::string& error) try {
    ID3D11Device* d = v.dev();
    auto c = [&](HRESULT hr) { if (FAILED(hr)) throw std::runtime_error("Direct3D refused a weapon resource"); };
    pi_.init(d);
    fx_.init(d);
    flying_.init(d);
    auto vs = [&](const char* f, auto& o) {
        const auto b = compileModel(f, "vs_5_0");
        c(d->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &o));
    };
    auto ps = [&](const char* f, auto& o) {
        const auto b = compileModel(f, "ps_5_0");
        c(d->CreatePixelShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &o));
    };
    vs("vsM", vsM_);
    ps("psM", psM_);
    vs("vsC", vsC_);
    ps("psC", psC_);
    CD3D11_DEPTH_STENCIL_DESC zd(D3D11_DEFAULT);
    zd.DepthFunc = D3D11_COMPARISON_GREATER_EQUAL;
    zd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    c(d->CreateDepthStencilState(&zd, &dsM_));
    CD3D11_BLEND_DESC bd(D3D11_DEFAULT);
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    c(d->CreateBlendState(&bd, &bl_));
    bd.RenderTarget[0].SrcBlend = bd.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
    c(d->CreateBlendState(&bd, &blSum_));
    const CD3D11_BUFFER_DESC qt(16, D3D11_BIND_CONSTANT_BUFFER);
    c(d->CreateBuffer(&qt, nullptr, &cbTrace_));
    return true;
}

catch (const std::exception& e) {
    error = e.what();
    return false;
}

void Weapon::reset() {
    ammo_.clear();
    zero();
}

void Weapon::forget() {
    if (reading_.valid()) return;
    putOut();
    fx_.forget();
    item_.reset();
    stored_.clear();
    seenOf_ = nullptr;
}

void Weapon::quiet(Sound& sound) {
    for (const Sounding& s : sounding_) sound.stop(*s.e);
    sounding_.clear();
    for (auto* l : {&attached_, &tails_}) {
        for (SoundEvent* e : *l) sound.stop(*e);
        l->clear();
    }
}

void Weapon::leaveTail(Sound& sound, SoundEvent& e) {
    sound.stopLoops(e);
    if (std::ranges::find(tails_, &e) == tails_.end()) tails_.push_back(&e);
}

void Weapon::store(Sound& sound) {
    if (!item_) return;
    quiet(sound);
    away_ = true;
    draw_ = Draw::Normal;
    aim_ = view_ = 0;
    way_ = {};
    wanted_ = 0;
    trigger_.letGo();
    opens_ = false;
    tShot_ = tArmShot_ = 99;
    recoil_.reset(++seed_);
    cut(true);
}

// The game ends every effect of an equippable that leaves the hand, and the permanent ones are born again when it is drawn. Here
// they stood still while the weapon was away and went on, over the new equip, from where they were.
void Weapon::putOut() {
    fx_.clear();
    requestedFx_.clear();
    actionFx_.clear();
    livesFx_.clear();
    newFx_ = true;
    if (item_ && item_->skinPack) item_->skinPack->fx.rested = true;
}

void Weapon::zero() {
    if (!item_) return;
    bullets = num().magazine;
    reserve = num().reserve;
    shots = 0;
    marks_.clear();
    nextMark_ = 0;
    tShot_ = tArmShot_ = 99;
    trigger_.zero();
    closes_ = 0;
    aim_ = view_ = 0;
    way_ = {};
    level_ = wanted_ = 0;
    opens_ = false;
    tSight_ = 99;
    recoil_.reset(++seed_);
    newSpring_ = true;
    if (item_->skinPack) item_->skinPack->fx.zero();
    if (item_->skinPack)
        item_->skinPack->fx.rollPaint(unsigned(std::chrono::steady_clock::now().time_since_epoch().count() / 1000));
    startAction(drawing());
}

Weapon::Match Weapon::match;

void Weapon::clearKills() {
    match.total = match.inRound = 0;
    if (item_ && item_->skinPack) item_->skinPack->fx.zero();
}

std::string Weapon::skinColor() const {
    if (!item_ || !item_->skinPack) return "";
    std::string s = std::filesystem::path(item_->skin).stem().string();
    if (const size_t n = s.size(); n > 2 && s[n - 2] == '~') s.resize(n - 2);
    return s;
}

const Weapon::Line* Weapon::line() const {
    const Package* p = item_ ? item_->skinPack.get() : nullptr;
    return p && !p->voiceLines.empty() ? &p->voiceLines[size_t(p->fx.isNew) % p->voiceLines.size()] : nullptr;
}

// Bullet by bullet reload: the clip has an intro, a segment that repeats for each bullet and an outro.
float Weapon::time(const Anim& a) const {
    if (!reloading() || !reload().perBullet) return tAction_;
    auto part = [&](const char* n, float lacking) {
        const auto i = a.parts.find(n);
        return i == a.parts.end() ? lacking : i->second;
    };
    const float ini = part("Reload_Loop", a.dur * .11f), end = part("Reload_Exit", a.dur * .33f);
    const Reload& r = reload();
    return phase_ == 0 ? ini * std::min(1.f, tAction_ / std::max(r.intro, 1e-3f)) : phase_ == 1
        ? ini + (end - ini) * std::min(1.f, tAction_ / r.duration) : end + tAction_;
}
