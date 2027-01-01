// Buttons, shots, reload, knife swings and kills.
#include "game/weapons/weapon_internal.h"
#include <random>

// Counter and effects. Returns the kill's number in the round, from 0.
int Weapon::addKill() {
    match.total++;
    WeaponEffects* fx = item_->skinPack ? &item_->skinPack->fx : nullptr;
    const bool swaps = match.last && fx && fx->varies();
    if (match.loops && match.inRound >= 5) match.inRound = 0;
    match.inRound++;
    const int kills = match.inRound - 1;
    killFx_ = match.inRound;
    // ORA: only the kill that ends the round swaps the variant, to the option numbered like the kills (5 or more: the first).
    // While the menu says every kill is the last one, each one brings another variant. When the option is the variant already on
    // the weapon, the next one comes. Both are our choice.
    if (swaps) {
        const int option = match.inRound % 5;
        fx->change(option == fx->isNew ? option + 1 : option, true);
    }
    if (fx) {
        fx->tKill = 0;
        fx->aimedKill = aim_ > .5f;
    }
    requestedFx_.push_back({match.last ? names::kFinalKill : names::kKill, {}});
    return kills;
}

void Weapon::Package::show(const P<ID3D11ShaderResourceView>& victim) {
    if (portrait < 0 || !victim) return;
    auto& shown = tex[size_t(portrait)];
    for (Paint& p : pin)
        for (Paint::Side& s : p.side) std::replace(std::begin(s.tex), std::end(s.tex), shown.Get(), victim.Get());
    shown = victim;
}

void Weapon::silentKill() {
    if (!item_) return;
    addKill();
    if (item_->skinPack) item_->skinPack->show(match.victim);
}

void Weapon::killSound(Sound& sound, bool head, bool plain) {
    if (!item_) return;
    const int kills = addKill();
    if (item_->skinPack) item_->skinPack->show(match.victim);
    if (plain) {
        const std::vector<int>& l = item_->base->kills;
        const bool played = onKill && onKill(kills + 1, head, 0);
        if (!l.empty() && !played) sound.play(item_->base->events[size_t(l[std::min(size_t(kills), l.size() - 1)])]);
        return;
    }
    Package& p = item_->skinPack && (!item_->skinPack->kills.empty() || !item_->skinPack->voiceLines.empty()) ? *item_->skinPack : *item_->base;
    const Line* f = item_->skinPack && !item_->skinPack->voiceLines.empty()
        ? &item_->skinPack->voiceLines[size_t(item_->skinPack->fx.isNew) % item_->skinPack->voiceLines.size()] : nullptr;
    // the banner and its sound are those of the variant on the weapon; the kill that ends the round has already swapped it
    const std::vector<int>& l = f && !f->kills.empty() ? f->kills : p.kills;
    const bool alreadyPlayed = onKill && onKill(kills + 1, head, item_->skinPack ? item_->skinPack->fx.isNew : 0);
    if (!l.empty() && !alreadyPlayed) sound.play(p.events[size_t(l[std::min(size_t(kills), l.size() - 1)])]);
    // Skin voice: the rarest line that fits. The game rolls when to speak; always trying to is our choice.
    if (item_->skinPack && !item_->skinPack->voice.empty()) {
        const std::string tally = std::to_string(kills + 1);
        const ActionSound* v = nullptr;
        for (const auto& a : item_->skinPack->voice)
            if (a.action == tally) {
                v = &a;
                break;
            } else if (a.action == names::kHead && head) v = &a;
            else if (a.action == names::kKill && !v)
                v = &a;
        if (v && onSpeak) onSpeak({item_->skinPack, &item_->skinPack->events[size_t(v->sound)]}, tally == "5" ? 3 : 1);
    }
}

void Weapon::bulletsInWorld(std::vector<Bullet>& bs, float range, const Damage& d, bool isNew, const World& world) {
    range = std::min(range, 20000.f);
    for (Bullet& b : bs) b.path = crosses ? crosses(world, b.from, b.dir, range) : crossWalls(world, b.from, b.dir, range, {}, {});
    if (onShoot) onShoot(bs, d, isNew);
    for (const Bullet& b : bs)
        for (const Touch& t : b.path.touches) {
            if (b.didHit && t.dist >= b.hitAt) break;
            if (onImpact) {
                onImpact(b, t);
                continue;
            }
            const Mark m{b.from + b.dir * t.dist, t.n};
            if (marks_.size() < 64) marks_.push_back(m);
            else marks_[nextMark_++ % 64] = m;
        }
}

void Weapon::fire(bool alt, const ShotState& e, const Vec3& eye, float yaw, float tilt, const World& world, Sound& sound) {
    const WeaponStats& n = num();
    const Shot& t = alt ? n.alt : n.shot;
    bullets = std::max(0, bullets - t.spends);
    shots++;
    const bool cutOff = !action_.empty();
    const PoseSnapshot before = cutOff ? snapshot() : PoseSnapshot{};
    if (cutOff) wasCut_ = true;
    tShot_ = 0;
    tBannerShot_ = -1;
    aimingShot_ = e.aiming;
    action_.clear();
    if (package(1).mun.onShot[alt && !e.aiming ? 2 : e.aiming ? 1 : 0]) eject_.push_back(0);
    if (package(1).mun.hidesOnShot) shownBullets_ = std::min(shownBullets_, bullets);
    shotAnim_ = alt && !e.aiming && anim(names::kShootAlt, 0) ? names::kShootAlt : e.aiming && anim(names::kShootAiming, 0)
        ? names::kShootAiming : names::kShoot;
    if (const WeaponInfo* i = findWeapon(item_->name); !e.aiming || shotAnim_ == names::kShootAiming || (i && i->closes > 0)) {
        armShot_ = shotAnim_;
        tArmShot_ = 0;
    }
    if (cutOff) stitch(before, kSplice);
    requestedFx_.push_back({shotAnim_ == names::kShoot && e.aiming ? names::kShootAdditive : shotAnim_, recoil_.errors(e, alt)});
    if (item_->skinPack) item_->skinPack->fx.shotError = recoil_.errorShare(e, alt);
    {
        Package& p = item_->skinPack && (item_->skinPack->shot[0] >= 0 || !item_->skinPack->voiceLines.empty()) ? *item_->skinPack : *item_->base;
        int s = p.shot[alt && !e.aiming ? 2 : e.aiming ? 1 : 0];
        if (s < 0) s = p.shot[0];
        if (const Line* f = line(); f && f->shot >= 0) s = f->shot;
        if (s >= 0) sound.play(p.events[size_t(s)]);
    }
    auto direction = [&](float v, float l) {
        const float g = yaw + l * kRad, h = tilt + v * kRad;
        return Vec3{std::cos(g) * std::cos(h), std::sin(g) * std::cos(h), std::sin(h)};
    };
    std::vector<Bullet> bs;
    const int ofBurst = int(std::lround(recoil_.currentBurst()));
    const auto ds = recoil_.fire(e, alt, shotDelay_);
    for (const Deviation& d : ds) bs.push_back({eye, direction(d.vertical, d.lateral)});
    bulletsInWorld(bs, t.range, t.damage, true, world);
    if (tracers)
        for (const Bullet& b : bs) flights_.push_back({b.from + b.dir * (b.didHit ? b.hitAt : b.path.until), alt && !e.aiming, ofBurst});
    if (alt && n.altExplodes && !bs[0].didHit && bs[0].path.touches.empty()) {
        // Bucky: the slug turns into fragments after 7.5 m
        std::vector<Bullet> es;
        const Vec3 from = eye + bs[0].dir * t.range;
        for (int i = 0; i < 5; i++) {
            const float r = kExplosion * std::sqrt((float((shots * 7 + i * 3) % 11) + 1) / 12),
                a = float(i) * 1.2566f + float(shots);
            es.push_back({from, direction(ds[0].vertical + r * std::sin(a), ds[0].lateral + r * std::cos(a))});
        }
        bulletsInWorld(es, n.shot.range, n.shot.damage, false, world);
    }
    if (const WeaponInfo* i = findWeapon(item_->name); i && i->closes && e.aiming)
        closes_ = 1 / (n.shot.fireRate * n.zoomFireRate * stim.fires);  // the scope waits for the whole firing state (DoesPreventZoomWhileFiring)
}

void Weapon::update(float dt, const WeaponButtons& b, ShotState state, const Vec3& eye, float yaw, float tilt, const World& world,
    Sound& sound) {
    if (!item_) return;
    if (leaving_) {
        quiet(sound);
        return;
    }
    const WeaponStats& n = num();
    const WeaponInfo* info = findWeapon(item_->name);
    const bool clicked = b.shoot && !wasFirePressed_, clickedAim = b.aim && !wasAimPressed_,
        clickedInspect = b.inspect && !wasInspectPressed_;
    wasFirePressed_ = b.shoot;
    wasAimPressed_ = b.aim;
    wasInspectPressed_ = b.inspect;
    request_ = clicked ? .12f : std::max(0.f, request_ - dt);
    altRequest_ = clickedAim && info ? info->altQueue : std::max(0.f, altRequest_ - dt);
    closes_ = std::max(0.f, closes_ - dt);
    // The weapon's shot animation does not return to the idle pose by itself: without a splice, the whole weapon jumped about 1
    // degree on the frame it ended (15 of the 20 weapons).
    int ends = 0;
    if (action_.empty() && tShot_ < 90)
        for (int im = 1; im < 3; im++)
            if (const Anim* a = anim(shotAnim_, im); a && tShot_ < a->dur && tShot_ + dt >= a->dur) ends |= 1 << im;
    const PoseSnapshot beforeEnd = ends ? snapshot() : PoseSnapshot{};
    applySway(dt, yaw, tilt, state.onGround);
    run(dt);
    dtFx_ += dt;
    const float acts = (quick_ ? dt * n.quickPace : dt) / (equipping() ? stim.equips : reloading() ? stim.reloads : 1);
    tAction_ += acts;
    for (Splice& e : splice_) e.t += dt;
    tShot_ += dt;
    const float armBefore = tArmShot_ > 0 ? tArmShot_ : -1;
    tArmShot_ += dt;
    tStep_ += dt;
    // The idle of a knife's pieces starts over each time it comes back on screen (bReinitializeOnBecomingRelevant): its first frame
    // is the one the swings end on. Left running underneath, the Divergence cube turned at once at the end of each swing.
    const Anim* over = num().knife.exists && !action_.empty() ? anim(action_, 1) : nullptr;
    const bool covers = over && !over->additive && (over->loop >= 0 || tAction_ < over->dur - std::max(over->exits, .05f));
    tRest_ = covers ? 0 : num().knife.exists ? tRest_ + dt : tStep_;
    // time since the weapon came to rest after an action
    tIdle_ = action_.empty() ? tIdle_ + dt : 0;
    if (item_ && item_->skinPack) {
        for (const auto& t : item_->skinPack->turns)
            if (t.action == action_ && tAction_ >= t.at && tAction_ - acts < t.at) {
                changeForm();
                break;
            }
        if (action_ != names::kInspect) item_->skinPack->fx.inspectionCut();
        item_->skinPack->fx.walk(dt);
    }
    // Movement, in FP_Core_AnimGraph: a state for standing still, one for walking and one for running, 0.3 s from one to the other,
    // and the whole over the breathing by MovementAdditiveAlpha, which has no smoothing. Its formula is native; the share of the
    // top speed gives the swing measured in a video of the game.
    const auto to = [&](float& x, bool on) { x = std::clamp(x + (on ? dt : -dt) / .3f, 0.f, 1.f); };
    to(moves_, state.onGround && state.speed > .02f);
    to(walks_, slowly || state.crouched);
    weight_ = moves_ * moves_ * (3 - 2 * moves_) * std::clamp(pace, 0.f, 1.f);
    if (ends) {
        stitch(beforeEnd, kSplice, ends, 3);
        for (int im = 1; im < 3; im++)
            if (ends >> im & 1) splice_[im].ofShot = true;
    }
    const bool wasCut = std::exchange(wasCut_, false);
    if (wasCut) {
        for (SoundEvent* e : attached_) sound.stop(*e);
        attached_.clear();
    }
    if (action_.empty()) {
        // the action ended: what loops stops, the rest finishes by itself
        for (SoundEvent* e : attached_) leaveTail(sound, *e);
        attached_.clear();
    }
    const Anim* at = action_.empty() ? nullptr : anim(action_, 0);
    auto play = [&](float t) {
        if (at)
            for (const auto& s : at->sounds)
                if (s.first > tSound_ && s.first <= t) {
                    SoundEvent& e = at->owner->events[size_t(s.second)];
                    sound.play(e, 0, true);
                    attached_.push_back(&e);
                }
        tSound_ = t;
    };
    // what the hands do to the weapon after a shot: the bolt of the Operator, the lever of the Marshal, the pump of the Bucky
    if (const Anim* shot = action_.empty() && tArmShot_ < 90 ? anim(armShot_, 0) : nullptr)
        for (const auto& s : shot->sounds)
            if (s.first > armBefore && s.first <= tArmShot_) sound.play(shot->owner->events[size_t(s.second)]);
    auto refill = [&](int q) {
        q = std::min({q, n.magazine - bullets, reserve});
        bullets += q;
        if (!infiniteReserve) reserve -= q;
        full_ = true;
    };
    bool attachedTo = equipping() && tAction_ < (quick_ ? n.quickEquip * n.quickPace : action_ == names::kFastEquip ? n.instantEquip : n.equip);
    if (reloading()) {
        const Reload& r = reload();
        if (!r.perBullet) {
            if (!full_ && tAction_ >= r.intro + r.refill) refill(n.magazine);
            attachedTo = tAction_ < r.intro + r.duration;
            if (at) play(tAction_);
        } else {
            if (phase_ == 1 && !full_ && tAction_ >= r.refill) refill(1);
            if (at) play(time(*at));
            if (phase_ == 0 && tAction_ >= r.intro) {
                tAction_ -= r.intro;
                phase_ = 1;
            } else if (phase_ == 1 && tAction_ >= r.duration) {
                tAction_ -= r.duration;
                full_ = false;
                if (bullets >= n.magazine || reserve <= 0) phase_ = 2;
                else if (at) {
                    phase_ = 1;
                    const float t0 = tAction_;
                    tAction_ = 0;
                    tSound_ = time(*at) - 1e-3f;
                    tAction_ = t0;
                }
            }
            // bullet by bullet (Marshal and Bucky), the shot cuts the reload with what is already in
            attachedTo = phase_ < 2 && !(bullets > 0 && request_ > 0);
        }
    } else if (at && at->loop >= 0) {
        // looping action: the sounds of the repeated segment return on every lap
        const float t = inLoop(*at, tAction_);
        if (t < tSound_) {
            play(at->dur);
            tSound_ = at->loop - 1e-4f;
        }
        play(t);
    } else if (at)
        play(tAction_);
    // Notifies of the action and of the shot, and the sounds that live as long as the action's effect.
    if (ofAction_ != action_ || (!action_.empty() && tAction_ < tStart_)) {
        if (!ofAction_.empty()) notify(ofAction_, 0, tBanner_, true);
        // An effect that ends waits for its sound to finish (AddTailForSound): only what repeats without end stops with it. Cut in
        // the middle, the sounds without a tail stop, and a knife's inspection is destroyed with all it had (CancelInspect).
        const bool destroyed = n.knife.exists && ofAction_ == names::kInspect;
        for (const Sounding& s : sounding_)
            if (wasCut && (destroyed || !s.tail)) sound.stop(*s.e);
            else leaveTail(sound, *s.e);
        sounding_.clear();
        ofAction_ = action_;
        tBanner_ = -1;
        if (equipping()) {
            shownBullets_ = package(1).mun.shows ? 99 : 0;
            shownMagazine_ = shownHold_ = true;
        }
        if (!action_.empty()) {
            Package& p = item_->skinPack && item_->skinPack->fx.swap(action_) ? *item_->skinPack : *item_->base;
            const Line* f = line();
            std::vector<ActionSound> ofLine;
            if (f)
                for (const auto& s : f->actions)
                    if (s.action == action_) ofLine.push_back(s);
            auto plays = [&](Package& d, const ActionSound& s) {
                SoundEvent& e = d.events[size_t(s.sound)];
                sound.play(e, s.lag, true);
                sounding_.push_back({&e, s.tail});
            };
            if (!ofLine.empty())
                plays(*item_->skinPack, ofLine[size_t(seed_ + unsigned(tAction_ * 1e6f) + unsigned(tStep_ * 1000)) % ofLine.size()]);
            else
                for (const auto& s : p.ofEffect)
                    if (s.action == action_) plays(p, s);
            if (item_->skinPack)
                for (const auto& v : item_->skinPack->voice)
                    if (v.action == action_) {
                        SoundEvent& e = item_->skinPack->events[size_t(v.sound)];
                        sound.play(e, 0, true);
                        attached_.push_back(&e);
                    }
        }
    }
    tStart_ = tAction_;
    if (at) {
        const float t = inLoop(*at, time(*at));
        if (t < tBanner_) tBanner_ = t - 1e-3f;
        notify(action_, tBanner_, t, false);
        tBanner_ = t;
    }
    if (tShot_ < 90 && action_.empty()) {
        notify(shotAnim_, tBannerShot_, tShot_, false);
        tBannerShot_ = tShot_;
    }
    if (!action_.empty() && (!at || (at->loop < 0 && time(*at) >= at->dur)) && !attachedTo) cut(false);

    if (n.knife.exists) {
        state_ = state;
        knifeStep(dt, b, clickedInspect, attachedTo, sound);
        return;
    }
    // Aiming: hold or toggle. Toggling goes through every zoom level; holding stays in the first one, as in the game.
    const int levels = int(n.zoom.size());
    const bool ofScope = lens() != nullptr, toggle = ofScope ? b.toggleScope : b.toggleAim;
    if (!levels) wanted_ = 0;
    else if (reloading() || equipping()) {
        if (attachedTo) wanted_ = 0;
        else if (!toggle)
            wanted_ = b.aim;
    }
    if (levels && !attachedTo) {
        if (!toggle) wanted_ = b.aim;
        else if (clickedAim)
            wanted_ = (wanted_ + 1) % (levels + 1);
    }
    const bool target = wanted_ > 0 && !attachedTo && closes_ <= 0;
    if (target && action_ == names::kInspect) cut(true);
    if (target) level_ = wanted_ - 1;
    tSight_ += dt;
    if (target != opens_) {
        opens_ = target;
        tSight_ = sightSwap();
        requestedFx_.push_back({target ? names::kSightOpen : names::kSightClose, {}});
    }
    const float takes = std::max(n.zoomTime[target ? 0 : 1], 1e-4f);
    aim_ = std::clamp(aim_ + (target ? dt : -dt) / takes, 0.f, 1.f);
    way_.step(n, dt, target);
    view_ = way_.at;
    state.aiming = aim_ >= 1;
    state.sight = aim_;
    state_ = state;
    // the recoil counts the time between shots by the fire rate of the weapon: faster, the same count goes by sooner
    recoil_.step(dt * stim.settles, state);
    if (attachedTo) remaining_ = 0;
    // As in the game, each press starts the inspection over, as long as the weapon is doing nothing else.
    if (clickedInspect && !attachedTo && !b.shoot && aim_ <= 0 && !reloading())
        startAction(names::kInspect);
    if (!attachedTo && !reloading() && ((b.reload && bullets < n.magazine) || (bullets == 0 && remaining_ == 0 && wait_ <= 0))
        && reserve > 0) {
        remaining_ = 0;
        startAction(bullets == 0 && n.empty.exists && anim(names::kReloadEmpty, 0) ? names::kReloadEmpty : names::kReload);
        return;
    }

    const bool burst = n.alt.exists && levels && n.alt.burst > 1, altReleased = n.alt.exists && !levels;
    if (burst && state.aiming && remaining_ == 0 && request_ > 0 && !attachedTo && wait_ <= dt) {
        remaining_ = n.alt.burst;
        request_ = 0;
    }
    if (!state.aiming) remaining_ = 0;
    const bool normal = !(burst && state.aiming) && (n.automatic ? b.shoot || request_ > 0 : request_ > 0),
        alternating = altReleased && altRequest_ > 0;
    const bool active = !attachedTo && (normal || alternating || remaining_ > 0);
    // Odin: the gain grows while the trigger is down and goes away on release (Buff_MG_FiringRate)
    hot_ = tShot_ < .3f && b.shoot && !state.aiming ? hot_ + dt : 0;
    static const Curve kHeat{2, 0, 0, 0, 0, 2, 3, .3f, .15208746f, .15208746f};
    wait_ = std::max(wait_ - dt, active ? -dt : 0.f);  // keeps the leftover of the frame so the fire rate does not depend on the FPS
    while (active && bullets > 0 && wait_ <= 0) {
        shotDelay_ = std::clamp(-wait_, 0.f, dt);
        if (remaining_ > 0) {
            fire(true, state, eye, yaw, tilt, world, sound);
            remaining_--;
            // BurstRecoveryTime starts once the last shot's own interval is over: Bulldog 2.1 bursts per second, Stinger 2.1
            wait_ += (1 / n.alt.fireRate + (remaining_ > 0 && bullets > 0 ? 0 : n.alt.pause)) / stim.fires;
            if (remaining_ == 0 || bullets == 0) {
                remaining_ = 0;
                break;
            }
            continue;
        }
        const bool alt = alternating && !normal;
        const float cad = alt ? n.alt.fireRate : n.shot.fireRate * (state.aiming ? n.zoomFireRate : info && info->heats ? 1 + curveValue(kHeat, hot_) : 1);
        wait_ += 1 / (cad * stim.fires);
        (alt ? altRequest_ : request_) = 0;
        fire(alt, state, eye, yaw, tilt, world, sound);
        if (alt || !n.automatic) break;
    }
}

// Knife swings, in Ability_Melee_Base order: the quick ones in sequence (three, or as many as the skin says) and the heavy one. After each swing the game waits a
// little for the next; once the wait is over, the sequence returns to the first.
// Holding the button keeps swinging (game inputs stay valid while the key is down). Inspecting only works while standing still.
std::string Weapon::hitSound() const {
    if (!item_) return {};
    for (const Package* p : {item_->skinPack.get(), item_->base.get()})
        if (p)
            for (const ActionSound& s : p->ofEffect)
                if (s.action == names::kHitSound) return p->events[size_t(s.sound)].name;
    return {};
}

void Weapon::knifeStep(float dt, const WeaponButtons& b, bool clickedInspect, bool attachedTo, Sound& sound) {
    static const char* const names[] = {names::kAttack1, names::kAttack2, names::kAttack3, names::kAttackAlt,
        names::kAttack4, names::kAttack5};
    static const int order[] = {0, 1, 2, 4, 5};  // of the sequence; 3 is the heavy one
    const KnifeStats& f = num().knife;
    if (attachedTo) {
        swing_ = -1;
        next_ = 0;
        knifeWait_ = 0;
        return;
    }
    if (swing_ >= 0) {
        const KnifeSwing& g = f.swings[size_t(swing_)];
        tSwing_ += dt;
        if (!didHit_ && tSwing_ >= g.when) {
            didHit_ = true;
            if (onSwing) onSwing(g, swing_);
        }
        if (tSwing_ < g.lasts) return;
        tSwing_ -= g.lasts;
        next_ = swing_ == 3 ? 0 : (next_ + 1) % package(1).combo;
        knifeWait_ = swing_ == 3 ? 0 : f.wait;
        swing_ = -1;
    } else {
        tSwing_ = 0;
        knifeWait_ -= dt;
        if (knifeWait_ <= 0) next_ = 0;
    }
    if (b.shoot || b.aim) {
        swing_ = b.shoot ? order[next_] : 3;
        didHit_ = false;
        swings++;
        startAction(names[swing_]);
        tAction_ = tSwing_;
    } else if (clickedInspect && knifeWait_ <= 0)
        startAction(names::kInspect);
}
