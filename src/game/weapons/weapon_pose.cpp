// Which animation plays and the pose it gives: actions, blends, sway and the bones of arms, weapon and pieces.
#include "game/weapons/weapon_internal.h"

const Weapon::Anim* Weapon::anim(const std::string& n, int m) const {
    if (item_->skinPack) {
        // In the middle of an action that changed the knife's form, the arms go on with what they were doing.
        const bool acts = !action_.empty() && n == action_;
        if (item_->acting && acts && m) return anim(names::kArrive, m);
        const Package& s = item_->acting && acts ? *item_->acting : item_->turned && !acts ? *item_->other : *item_->skinPack;
        // the skin's weapon has its own bones
        if (inspects_ > 1 && n == names::kInspect)
            for (int k = inspects_ - 1; k > 0; k--)
                if (const auto step = s.anims.find({n + '#' + std::to_string(k), m}); step != s.anims.end()) return &step->second;
        const auto i = s.anims.find({n, m});
        if (i != s.anims.end()) return &i->second;
        if (m) return nullptr;
    }
    const auto i = item_->base->anims.find({n, m});
    return i == item_->base->anims.end() ? nullptr : &i->second;
}

const char* Weapon::drawing() const { return draw_ != Draw::Normal && item_ && anim(names::kFastEquip, 0) ? names::kFastEquip : names::kEquip; }

// Knives with two forms (Nocturnum, Naru-Kami, Holoflare and Protocol) alternate between them: the first two in the middle of the
// inspection, with another model, the others on each swing, where only the grip changes and the swing itself goes to its end.
void Weapon::changeForm() {
    if (!item_->other || item_->acting || item_->turned) return;
    if (!item_->skinPack->reshapes) {
        item_->turned = true;
        return;
    }
    item_->acting = item_->skinPack;
    std::swap(item_->skinPack, item_->other);
    for (int im = 1; im < 3; im++) splice_[im].clear();
    fx_.turnOff(names::kAlways);
    fx_.turnOff(names::kAimIdle);
    newFx_ = true;
}

void Weapon::settleForm() {
    if (!item_) return;
    item_->acting.reset();
    if (!item_->turned) return;
    item_->turned = false;
    std::swap(item_->skinPack, item_->other);
}

void Weapon::startAction(const char* n) {
    const bool splice = item_ && std::strcmp(n, names::kEquip) && std::strcmp(n, names::kFastEquip);
    const PoseSnapshot before = splice ? snapshot() : PoseSnapshot{};
    const bool fromInspection = action_ == names::kInspect;
    if (!action_.empty()) wasCut_ = true;
    settleForm();
    quick_ = item_ && draw_ == Draw::Quick && !std::strcmp(n, names::kFastEquip);
    if (!splice) {
        draw_ = Draw::Normal;
        for (Splice& e : splice_) e.clear();
        // Knives with two grips come out in either of them. The files only show the change on the swings; the roll on the pullout is
        // how players see them in the game.
        if (item_ && item_->other && !item_->skinPack->reshapes
            && std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 2)
            std::swap(item_->skinPack, item_->other);
    }
    if (item_ && item_->skinPack && !std::strcmp(n, names::kInspect))
        item_->skinPack->fx.pick(unsigned(std::chrono::steady_clock::now().time_since_epoch().count() / 1000));
    requestedFx_.push_back({n, {}});
    if (item_ && item_->skinPack && !std::strcmp(n, names::kInspect))
        if (!match.started) item_->skinPack->fx.change(item_->skinPack->fx.isNew + 1);
    if (!splice && item_ && item_->skinPack) item_->skinPack->fx.wearPlayerVariant();
    action_ = n;
    inspects_ = std::strcmp(n, names::kInspect) ? 0 : std::min(inspects_ + 1, 8);
    tAction_ = 0;
    tSound_ = -1;
    phase_ = 0;
    full_ = false;
    if (!splice) return;
    // Swings whose montage declares no blend cut straight in, as in the game. Blended, the first tenth of a second, almost the whole
    // swing, mixed two grips and the knife floated beside the hand.
    // A knife's inspection that is cancelled leaves at once (CancelInspect destroys its effect, which stops the montage with no
    // blend): what comes next starts from the idle pose.
    if (const Anim* a = num().knife.exists ? anim(action_, 0) : nullptr; a && !a->additive && (a->enters <= 0 || fromInspection)) {
        for (Splice& e : splice_) e.clear();
        return;
    }
    stitch(before, kSplice);
    // One montage over another: the new one fades in over the old. With the difference added on top of the pose, two grips that
    // turn the same way added up and bent the fingers backwards.
    if (num().knife.exists)
        for (int im = 0; im < 3; im++)
            if (const Anim* a = anim(action_, im); a && !a->additive && a->enters > 0 && !splice_[im].dif.empty()) {
                splice_[im].dif.clear();
                splice_[im].from = before[size_t(im)];
                splice_[im].dur = a->enters;
            }
}

// Animation notifies between two instants. end: the action finished or was cut, and what it hid comes back.
void Weapon::notify(const std::string& action, float from, float until, bool end) {
    for (int im = 0; im < 3; im++) {
        const Anim* a = anim(action, im);
        if (!a || (im == 2 && anim(action, 1) && !anim(action, 1)->banners.empty())) continue;
        for (const auto& v : a->banners) {
            if (v.type >= 10)
                continue;  // curves: see turnOff()
            if (end ? !v.end || v.t <= until : v.t <= from || v.t > until) continue;
            if (v.type <= 2) eject_.push_back(v.type - 1);
            else if (v.type == 3) shownBullets_ = v.valid ? 99 : 0;
            else if (v.type == 4) shownMagazine_ = v.valid != 0;
            else shownHold_ = v.valid != 0;
        }
    }
}

// End of an action. stop: it was cut, and the sounds its montage started stop with it (the game's Aud_AnimNotify ties each sound
// to the montage). If it finished by itself, they play to the end.
void Weapon::cut(bool stop) {
    if (action_.empty()) return;
    const PoseSnapshot before = snapshot();
    if (stop) wasCut_ = true;
    action_.clear();
    settleForm();
    stitch(before, kSplice);
}

Weapon::PoseSnapshot Weapon::snapshot() const {
    PoseSnapshot r;
    const Anim* t = nullptr;
    if (item_)
        for (int im = 0; im < 3; im++) {
            r[size_t(im)] = core(im, false, t);
            spliced(im, r[size_t(im)]);
        }
    return r;
}

// which: one bit per model (1 arms, 2 weapon, 4 attachments). jump: a bone that moved more than this swapped places while hidden
// (the bullet returning to the magazine) and does not slide there.
void Weapon::stitch(const PoseSnapshot& before, float dur, int whichOnes, float jump) {
    const Anim* t = nullptr;
    for (int im = 0; im < 3; im++) {
        if (!(whichOnes >> im & 1)) continue;
        Splice& e = splice_[im];
        e.from.clear();
        const auto isNew = core(im, false, t);
        const auto& a = before[size_t(im)];
        if (a.size() != isNew.size()) {
            e.dif.clear();
            continue;
        }
        e.dif.resize(a.size());
        e.t = 0;
        e.dur = dur;
        e.ofShot = false;
        for (size_t i = 0; i < a.size(); i++) {
            const Vec3 d = a[i].t - isNew[i].t;
            e.dif[i] = dot(d, d) > jump * jump ? Bone{Quat{}, {}, {}} : Bone{normal(a[i].r * inverse(isNew[i].r)), d,
                a[i].s - isNew[i].s};
        }
    }
}

void Weapon::spliced(const Splice& e, std::vector<Bone>& r) {
    if (e.fades() && e.from.size() == r.size()) {
        for (size_t i = 0; i < r.size(); i++) r[i] = mix(e.from[i], r[i], e.t / e.dur);
        return;
    }
    if (e.t >= e.dur || e.dif.size() != r.size()) return;
    const float x = e.t / e.dur, k = 1 - x * x * x * (10 - 15 * x + 6 * x * x);
    for (size_t i = 0; i < r.size(); i++) {
        r[i].r = normal(mix(Quat{}, e.dif[i].r, k) * r[i].r);
        r[i].t = r[i].t + e.dif[i].t * k;
        r[i].s = r[i].s + e.dif[i].s * k;
    }
}

// A sight that opens or closes with its own animation, reversed midway: the new animation starts at the point that matches the
// one on screen.
float Weapon::sightSwap() const {
    const Package* d;
    for (const Piece& p : pieces(d))
        if (!p.type) {
            const float ab = p.clip[0].q.empty() ? 0 : p.clip[0].dur, fe = p.clip[1].q.empty() ? ab : p.clip[1].dur,
                went = opens_ ? fe : ab;
            return went > 0 && tSight_ < went ? (1 - tSight_ / went) * (opens_ ? ab : fe) : 0;
        }
    return 0;
}

float Weapon::inLoop(const Anim& a, float t) {
    return a.loop < 0 || t < a.dur ? t : a.loop + std::fmod(t - a.loop, std::max(a.dur - a.loop, 1e-3f));
}

// Weapon trailing the camera, with the numbers and math of the game's animation program (FP_Core_AnimGraph): two springs follow
// the view rotation and their lag,
// in degrees, chooses how much of each look pose is applied. Assumption: the game computes the spring in code; here it is
// Unreal's usual damped spring.
// SplashX hanging bone: a weight 4.7 cm from the pin, with damping 10 from the physics file, inside the weapon. Gravity and
// animation jolts move it; the water in the tanks follows the angle.
// Outputs the roll and pitch of the bone in the world, in degrees, as Unreal measures them.
void Weapon::hang(float dt, const Matrix& bone, const Matrix& world, float (&exits)[2]) {
    const auto rotates = [](const Vec3& v, const Matrix& m) {
        return Vec3{v.x * m[0] + v.y * m[4] + v.z * m[8], v.x * m[1] + v.y * m[5] + v.z * m[9],
            v.x * m[2] + v.y * m[6] + v.z * m[10]};
    };
    const auto uni = [](const Vec3& v) {
        const float t = std::sqrt(dot(v, v));
        return t > 1e-6f ? v * (1 / t) : Vec3{ 0, 0, -1 };
    };
    const Vec3 ex{world[0], world[1], world[2]}, ey{world[4], world[5], world[6]}, ez{world[8], world[9], world[10]};
    const Vec3 g = Vec3{-uni(ex).z, -uni(ey).z, -uni(ez).z} * 980.f, pin{bone[12], bone[13], bone[14]};
    Plumb& p = plumb_;
    constexpr float L = 4.7f, brake = 10;
    if (p.isNew || dt > .25f) {
        p = {};
        p.isNew = false;
        p.d = uni(g);
        p.p = pin;
    }
    if (dt > 1e-5f) {
        const Vec3 vp = (pin - p.p) * (1 / dt);
        Vec3 a = (vp - p.vp) * (-1 / dt);
        if (const float t = std::sqrt(dot(a, a)); t > 10000) a = a * (10000 / t);
        p.p = pin;
        p.vp = vp;
        const int n = std::clamp(int(std::ceil(dt * 480)), 1, 64);
        const float h = dt / float(n);
        for (int i = 0; i < n; i++) {
            Vec3 f = (g + a) * (1 / L);
            f = f - p.d * dot(f, p.d);
            p.v = (p.v + f * h) * std::exp(-brake * h);
            p.v = p.v - p.d * dot(p.v, p.d);
            p.d = uni(p.d + p.v * h);
        }
    }
    Vec3 b[3];
    for (size_t i = 0; i < 3; i++) b[i] = uni(rotates({bone[i * 4], bone[i * 4 + 1], bone[i * 4 + 2]}, world));
    const Vec3 from = b[2] * -1.f, to = uni(rotates(p.d, world)), k = cross(from, to);
    const float c = dot(from, to);
    if (c > -.999f)
        for (Vec3& e : b) e = e * c + cross(k, e) + k * (dot(k, e) / (1 + c));
    const float yaws = std::atan2(b[0].y, b[0].x);
    const Vec3 side{-std::sin(yaws), std::cos(yaws), 0};
    exits[1] = std::atan2(b[0].z, std::hypot(b[0].x, b[0].y)) * 57.29578f;
    exits[0] = std::atan2(dot(b[2], side), dot(b[1], side)) * 57.29578f;
}

void Weapon::applySway(float dt, float yaw, float tilt, bool onGround) {
    const WeaponStats& n = num();
    const float target[2] = {yaw / kRad, tilt / kRad};
    float rotates[2];
    for (int e = 0; e < 2; e++) {
        rotates[e] = std::remainder(target[e] - looked_[e], 360.f);
        looked_[e] = target[e];
    }
    const float side = leftHanded ? -1.f : 1.f;  // in the mirror, what goes to one side has to be asked for to the other
    rotates[0] *= side;
    if (newSpring_ || std::abs(rotates[0]) > 170) {
        newSpring_ = false;
        for (Spring& m : springs_) m = {};
        rotates[0] = rotates[1] = 0;
        for (float& x : incl_) x = 0;
        tAir_ = air_ = 0;
        tGround_ = 99;
        inAir_ = false;
    }
    for (size_t i = 0; i < 2; i++) {
        springs_[i].step(rotates, n.springs[i][0], n.springs[i][1], dt);
        // rifles: the file limits the weight change to 3 per second; pistols and the Operator have no limit
        for (size_t sight = 0; sight < 2; sight++) springs_[i].show(springs_[i].weight[sight], n.looks[i][sight].limit, n.looks[i][sight].degrees, dt);
    }
    // While walking, the weapon shifts, tilts and lowers. Applies when not aiming; the math comes from the same program.
    const float g = yaw, vx = (walking.x * std::cos(g) + walking.y * std::sin(g)) * .005f,
        vy = (-walking.x * std::sin(g) + walking.y * std::cos(g)) * .005f * side, strength = n.zoom.empty() ? .67f : 1.f;
    // Curve_FP_ProcedulraBobAlpha, over the speed with nothing in the hands: with a rifle it never gets to the end of the curve.
    constexpr float kFreeSpeed = 675 * .005f, kFrom = .2f, kArrives = 1.4955564f;
    const float t = std::clamp((std::hypot(vx, vy) / kFreeSpeed - kFrom) / (1 - kFrom), 0.f, 1.f),
        lower = std::max(0.f, t * t * (3 - 2 * t) + t * t * (t - 1) * kArrives * (1 - kFrom) - turnsOff(12)) * (n.zoom.empty() ? .8f : 1.f),
        now[4] = {vx * strength, vy * strength, vy * (vy >= 0 ? 1.6f : 2.f) * strength, lower};
    // straight from the velocity, with no smoothing: what makes the weapon swing when changing sides
    std::copy(std::begin(now), std::end(now), incl_);
    if (inAir_ != !onGround) {
        inAir_ = !onGround;
        if (inAir_) tAir_ = 0;
        else tGround_ = tAir_ > .15f ? 0.f : 99.f;
    }
    tAir_ += dt;
    air_ = std::clamp(air_ + (inAir_ ? dt : -dt) / .1f, 0.f, 1.f);
    tGround_ += dt;
}

// How much the current action turns off the sway (0 to 1). These are curves recorded in the arms montage; without a curve, as in
// most weapon inspections, the sway continues.
float Weapon::turnsOff(int type) const {
    const Anim* a = action_.empty() ? nullptr : anim(action_, 0);
    if (!a) return 0;
    const float t = inLoop(*a, time(*a));
    const Anim::Banner *from = nullptr, *until = nullptr;
    for (const auto& v : a->banners)
        if (v.type == type) {
            if (v.t <= t) from = &v;
            else if (!until)
                until = &v;
        }
    if (!from && !until) return 0;
    const float x = from && until ? from->valid + (until->valid - from->valid) * (t - from->t) / std::max(1e-4f,
        until->t - from->t) : float((from ? from : until)->valid);
    // the curve weighs as much as its montage: it fades with it, and the sway does not come back all at once when the action ends
    const float leaves = a->left(t, .08f);
    return std::clamp(x / 1000 * std::min(std::clamp(tAction_ / .08f, 0.f, 1.f), leaves), 0.f, 1.f);
}

Vec3 Weapon::hand() const {
    const Model& m = model(0);
    const int o = m.bone("R_Hand");
    if (o < 0) return {};
    const auto g = globals(m, layer(0, false));
    return {g[size_t(o)][12], g[size_t(o)][13], g[size_t(o)][14]};
}

// Moves the bone that carries the weapon and takes both hands along, bending the elbows, as the game does.
// Hands attached to the weapon, as in the game's animation program (FP_Core_AnimGraph): after the additive animations and the
// weapon tilt (WeaponGameOverride bone),
// the right hand returns through two bones (TwoBoneIK) to where the animation left it on the weapon. While aiming the game skips
// this part. The left hand is handled by hold().
void Weapon::move(std::vector<Bone>& r) const {
    const float released = 1 - view_;
    if (released <= 0) return;
    const Model& m = model(0);
    const int o = m.bone("WeaponGameOverride");
    if (o < 0) return;
    const auto g = globals(m, r);
    std::vector<Quat> q(r.size());
    for (size_t i = 0; i < r.size(); i++) q[i] = m.parents[i] < 0 ? r[i].r : q[size_t(m.parents[i])] * r[i].r;
    auto place = [&](int i) { return Vec3{g[size_t(i)][12], g[size_t(i)][13], g[size_t(i)][14]}; };
    auto turnAround = [](Quat a, Vec3 v) {
        const Quat z = a * Quat{v.x, v.y, v.z, 0} * inverse(a);
        return Vec3{z.x, z.y, z.z};
    };
    const float pitch = (-.1f * incl_[0] + .5f * incl_[3]) * kRad / 2 * released, roll = incl_[2] * kRad / 2 * released;
    const Quat spin{-std::sin(roll) * std::cos(pitch), -std::cos(roll) * std::sin(pitch), -std::sin(roll) * std::sin(pitch),
        std::cos(roll) * std::cos(pitch)};
    const Vec3 axis = place(o), walks = Vec3{-5 * incl_[3], -.6f * incl_[1], -.1f * incl_[0] - 1.25f * incl_[3]} * released;
    auto isNew = [&](Vec3 p) { return axis + turnAround(spin, p - axis) + walks; };
    auto between = [&](Vec3 a, Vec3 b) {
        const Vec3 c = cross(a, b);
        return normal(Quat{c.x, c.y, c.z, std::sqrt(dot(a, a) * dot(b, b)) + dot(a, b)});
    };
    for (const auto& [side, attached] : {std::pair{"R_Hand", "R_Weapon_HandTarget"}}) {
        const int hand = m.bone(side);
        if (hand < 0) continue;
        const int cot = m.parents[size_t(hand)], omb = cot < 0 ? -1 : m.parents[size_t(cot)], target = m.bone(attached) >= 0
            ? m.bone(attached) : hand;
        if (omb < 0) continue;
        const Vec3 a = place(omb), b = place(cot), c = place(hand), c2 = isNew(place(target));
        const float l1 = std::sqrt(dot(b - a, b - a)), l2 = std::sqrt(dot(c - b, c - b));
        Vec3 d = c2 - a;
        const float straight = std::sqrt(dot(d, d));
        if (l1 < 1e-3f || l2 < 1e-3f || straight < 1e-3f) continue;
        d = d * (1 / straight);
        const float al = std::clamp(straight, std::abs(l1 - l2) + 1e-2f, (l1 + l2) * .9999f),
            x = (l1 * l1 - l2 * l2 + al * al) / (2 * al), y = std::sqrt(std::max(0.f, l1 * l1 - x * x));
        Vec3 lad = b - a - d * dot(b - a, d);
        const float nl = std::sqrt(dot(lad, lad));
        if (nl < 1e-3f) continue;
        const Vec3 b2 = a + d * x + lad * (y / nl), c3 = a + d * al;
        const Quat qo = between(b - a, b2 - a) * q[size_t(omb)], qc = between(c - b, c3 - b2) * q[size_t(cot)],
            qm = spin * q[size_t(target)];
        const int parent = m.parents[size_t(omb)];
        auto per = [&](int i, const Quat& newSpin) { r[size_t(i)].r = normal(mix(r[size_t(i)].r, newSpin, released)); };
        per(omb, normal(parent < 0 ? qo : inverse(q[size_t(parent)]) * qo));
        per(cot, normal(inverse(qo) * qc));
        per(hand, normal(inverse(qc) * qm));
    }
    if (const int parent = m.parents[size_t(o)]; parent >= 0) {
        // and the weapon, attached to this bone
        const Bone end{normal(inverse(q[size_t(parent)]) * (spin * q[size_t(o)])),
            turnAround(inverse(q[size_t(parent)]), axis + walks - place(parent)), r[size_t(o)].s};
        r[size_t(o)] = mix(r[size_t(o)], end, released);
    }
}

// Does the left hand touch the melee weapon in the idle pose? The hand counts as touching when its bone is this close to the box
// around the weapon (cm). Our choice: on two-handed weapons it is up to 6, on the others 16 or more.
static constexpr float kGrip = 10;

// Guns follow their own bone, smoother than the hand's. A swing turns the whole arm in one or two recorded frames, and between them
// that bone takes a straight line while the hand goes around: the knife left the palm by up to 4 cm. It stays in the hand's socket.
int Weapon::carrier() const {
    const Model& arms = model(0);
    const int own = num().knife.exists ? -1 : arms.bone("R_WeaponMaster");
    return own >= 0 ? own : arms.bone("R_WeaponPoint");
}

bool Weapon::twoHands() const {
    if (ofHands_ == &package(1)) return twoHands_;
    ofHands_ = &package(1);
    twoHands_ = false;
    const Model &arms = model(0), &weapon = model(1);
    const Anim* idle = anim(names::kIdle, 0);
    const int hand = arms.bone("L_Hand"), root = weapon.bone("Root"), owner = carrier();
    if (!idle || idle->additive || hand < 0 || root < 0 || owner < 0) return false;
    const auto g = globals(arms, idle->q[0]);
    const Matrix& h = g[size_t(hand)];
    const Vec3 p = ::transformPoint({h[12], h[13], h[14]}, rigidInverse(inSocket() * g[size_t(owner)]));
    // The box is of the weapon as it is held: the model of a fan is open, and closed in the hand it is a third of that.
    const Anim* own = anim(names::kIdle, 1);
    const auto gw = globals(weapon, own && !own->additive && !own->q.empty() ? own->q[0] : weapon.base);
    Vec3 low{1e9f, 1e9f, 1e9f}, high = low * -1;
    for (size_t b = 0; b < weapon.boxes.size(); b++) {
        const auto& [s, l] = weapon.boxes[b];
        if (s.x > l.x) continue;
        const Matrix place = weapon.inverse[b] * gw[b];
        for (int k = 0; k < 8; k++) {
            const Vec3 q = ::transformPoint({k & 1 ? l.x : s.x, k & 2 ? l.y : s.y, k & 4 ? l.z : s.z}, place);
            low = {std::min(low.x, q.x), std::min(low.y, q.y), std::min(low.z, q.z)};
            high = {std::max(high.x, q.x), std::max(high.y, q.y), std::max(high.z, q.z)};
        }
    }
    const Vec3 out = {std::max({low.x - p.x, p.x - high.x, 0.f}), std::max({low.y - p.y, p.y - high.y, 0.f}),
        std::max({low.z - p.z, p.z - high.z, 0.f})};
    const float away = std::sqrt(dot(out, out));
    return twoHands_ = away < kGrip;
}

// Left hand attached to the weapon: its place comes from the pose that holds the weapon (idle, aim, shot, reload), before
// breathing, walking, jumping, turning the view and tilting. After all of that moves the weapon,
// the arm bends until the hand lands on the same place of the weapon, also while aiming. Without it each movement takes the
// hand and the weapon along different paths, and the hand slips up to 4 cm.
void Weapon::hold(std::vector<Bone>& r, const std::vector<Bone>& clean) const {
    const Model& m = model(0);
    const int hand = m.bone("L_Hand"), weapon = carrier();
    if (hand < 0 || weapon < 0) return;
    const int cot = m.parents[size_t(hand)], omb = cot < 0 ? -1 : m.parents[size_t(cot)];
    if (omb < 0) return;
    const auto spins = [&](const std::vector<Bone>& p) {
        std::vector<Quat> q(p.size());
        for (size_t i = 0; i < p.size(); i++) q[i] = m.parents[i] < 0 ? p[i].r : q[size_t(m.parents[i])] * p[i].r;
        return q;
    };
    auto turnAround = [](Quat a, Vec3 v) {
        const Quat z = a * Quat{v.x, v.y, v.z, 0} * inverse(a);
        return Vec3{z.x, z.y, z.z};
    };
    const auto g0 = globals(m, clean), g = globals(m, r);
    const auto q0 = spins(clean), q = spins(r);
    auto where = [](const std::vector<Matrix>& x, int i) { return Vec3{x[size_t(i)][12], x[size_t(i)][13], x[size_t(i)][14]}; };
    const Quat takes = normal(q[size_t(weapon)] * inverse(q0[size_t(weapon)])), qm = takes * q0[size_t(hand)];
    const Vec3 target = where(g, weapon) + turnAround(takes, where(g0, hand) - where(g0, weapon)), a = where(g, omb),
        b = where(g, cot), c = where(g, hand);
    auto between = [&](Vec3 u, Vec3 v) {
        const Vec3 x = cross(u, v);
        return normal(Quat{x.x, x.y, x.z, std::sqrt(dot(u, u) * dot(v, v)) + dot(u, v)});
    };
    const float l1 = std::sqrt(dot(b - a, b - a)), l2 = std::sqrt(dot(c - b, c - b));
    Vec3 d = target - a;
    const float straight = std::sqrt(dot(d, d));
    if (l1 < 1e-3f || l2 < 1e-3f || straight < 1e-3f) return;
    d = d * (1 / straight);
    const float al = std::clamp(straight, std::abs(l1 - l2) + 1e-2f, (l1 + l2) * .9999f),
        x = (l1 * l1 - l2 * l2 + al * al) / (2 * al), y = std::sqrt(std::max(0.f, l1 * l1 - x * x));
    Vec3 lad = b - a - d * dot(b - a, d);
    const float nl = std::sqrt(dot(lad, lad));
    if (nl < 1e-3f) return;
    const Vec3 b2 = a + d * x + lad * (y / nl), c2 = a + d * al;
    const Quat qo = between(b - a, b2 - a) * q[size_t(omb)], qc = between(c - b, c2 - b2) * q[size_t(cot)];
    const int parent = m.parents[size_t(omb)];
    r[size_t(omb)].r = normal(parent < 0 ? qo : inverse(q[size_t(parent)]) * qo);
    r[size_t(cot)].r = normal(inverse(qo) * qc);
    r[size_t(hand)].r = normal(inverse(qc) * qm);
    std::vector<char> itsOwn(r.size(), 0);
    itsOwn[size_t(hand)] = 1;
    for (size_t i = size_t(hand) + 1; i < r.size(); i++)
        if (m.parents[i] >= 0 && itsOwn[size_t(m.parents[i])]) {
            // the fingers too: jumping and turning the view opened and closed them on top of the weapon
            itsOwn[i] = 1;
            r[i] = clean[i];
        }
}

std::vector<Bone> Weapon::sample(const Anim& a, float t, bool repeats) const {
    const float n = float(a.q.size() - 1), d = std::max(a.dur, 1e-3f);
    float x = repeats ? std::fmod(t, d) / d * n : std::min(t / d, 1.f) * n;
    const size_t i = size_t(x), k = std::min(i + 1, a.q.size() - 1);
    x -= float(i);
    std::vector<Bone> r(a.q[0].size());
    const bool jumps = a.jump && k == a.jump && x > 0;
    // A piece that moves more than a meter from one recorded frame to the next was put away or brought back, it did not fly there:
    // halfway, the Mystbloom flower showed up for an instant away from the hand.
    const auto gone = [&](size_t o) { const Vec3 v = a.q[k][o].t - a.q[i][o].t; return dot(v, v) > 100 * 100; };
    for (size_t o = 0; o < r.size(); o++)
        r[o] = jumps && a.jumps[o] ? a.q[k][o] : gone(o) ? a.q[i][o] : mix(a.q[i][o], a.q[k][o], x);
    return r;
}

// Pose of a model. In layered skins the weapon comes from two poses: the common weapon's and the attachments', joined bone by
// bone using the weight the skin declares.
std::vector<Bone> Weapon::pose(int im, bool noShot) const {
    std::vector<Bone> r = layer(im, noShot);
    if (im != 1) return r;
    // what the hits set spinning: around X of the model, whatever way the piece points
    for (size_t i = 0; i < running_.size() && i < package(1).spins.size(); i++) {
        const Model& m = model(1);
        const Spin& g = package(1).spins[i];
        const int o = g.recovery < 0 ? m.bone(g.bone.c_str()) : -1;
        if (o < 0) continue;
        Quat above{0, 0, 0, 1};
        for (int k = m.parents[size_t(o)]; k >= 0; k = m.parents[size_t(k)]) above = r[size_t(k)].r * above;
        const float h = running_[i].ang * kRad / 2;
        r[size_t(o)].r = normal(inverse(above) * Quat{-std::sin(h), 0, 0, std::cos(h)} * above * r[size_t(o)].r);
    }
    const auto& w = package(1).attachment;
    if (w.empty()) return r;
    const auto e = layer(2, noShot);
    for (size_t i = 0; i < r.size(); i++)
        if (w[i] > 0) r[i] = w[i] >= 1 ? e[i] : mix(r[i], e[i], w[i]);
    const float mv = view_;
    const Model& m = model(1);  // an additive "idle" attachment applies to the whole weapon
    if (const Anim* a = anim(names::kIdleOnce, 2); a && tIdle_ < a->dur)
        add(m, r, a, tIdle_, false, std::min(1.f, (a->dur - tIdle_) / .25f) * std::min(1.f, tIdle_ / .1f) * (1 - mv));
    if (const Anim* a = anim(names::kIdle, 2)) add(m, r, a, tStep_, true, anim(names::kAim, 2) ? 1 - mv : 1.f);
    if (const Anim* a = anim(names::kAim, 2)) add(m, r, a, tStep_, true, mv);
    if (const Anim* a = anim(names::kRun, 2)) add(m, r, a, tStep_, true, weight_ * (1 - mv));
    if (const Anim* a = anim(names::kUnstable, 2))
        // strength read from the skin's animation program
        add(m, r, a, tStep_, true, (1 - float(bullets) / float(std::max(1, num().magazine))) * (aim_ >= 1 ? .1f : .6f));
    for (size_t i = 0; i < running_.size() && i < package(1).spins.size(); i++)
        if (const int o = m.bone(package(1).spins[i].bone.c_str()); o >= 0) {
            const float h = running_[i].ang * kRad / 2;
            r[size_t(o)].r = normal(r[size_t(o)].r * Quat{0, 0, std::sin(h), std::cos(h)});
        }
    return r;
}

void Weapon::struck() {
    if (item_ && item_->skinPack) item_->skinPack->fx.tHit = 0;
}

// Pieces that spin by themselves: they speed up while the weapon fires and slowly return to the idle speed.
void Weapon::run(float dt) {
    const auto& gs = package(1).spins;
    if (running_.size() != gs.size()) {
        running_.assign(gs.size(), {});
        for (size_t i = 0; i < gs.size(); i++) running_[i] = {gs[i].start, gs[i].still, 0};
    }
    const bool shoots = firing();
    auto until = [](float x, float target, float step) {
        return x < target ? std::min(target, x + step) : std::max(target, x - step);
    };
    for (size_t i = 0; i < gs.size(); i++) {
        Running& k = running_[i];
        const Spin& g = gs[i];
        if (g.recovery < 0) {
            k.ang = std::fmod(k.ang + g.shooting * (item_->skinPack ? item_->skinPack->fx.heated : 0) * dt, 360.f);
            continue;
        }
        k.factor = until(k.factor, shoots ? g.shooting : g.loose, (shoots ? g.rises : g.descends) * dt);
        k.vel = shoots ? g.still * k.factor : k.vel + (g.still - k.vel) * std::min(1.f, dt * g.recovery);
        k.ang = std::fmod(k.ang + k.vel * dt, 360.f);
    }
}

// Additive animation: 1 applies the rotation in model space, 2 in the bone's own space, as the animation declares.
void Weapon::add(const Model& m, std::vector<Bone>& r, const Anim* a, float t, bool rep, float weight) const {
    if (!a || !a->additive || weight <= 0) return;
    const auto q = sample(*a, t, rep);
    std::vector<Quat> before(r.size()), after(r.size());
    for (size_t i = 0; i < r.size(); i++) {
        const int parent = m.parents[i];
        r[i].t = r[i].t + q[i].t * weight;
        if (a->additive == 2) {
            r[i].r = normal(mix(Quat{}, q[i].r, weight) * r[i].r);
            continue;
        }
        before[i] = parent < 0 ? r[i].r : before[parent] * r[i].r;
        after[i] = normal(mix(Quat{}, q[i].r, weight) * before[i]);
        r[i].r = parent < 0 ? after[i] : normal(inverse(after[parent]) * after[i]);
    }
}

// Aim pose: opens and closes with its own animations. open: only the final pose, used to center the view.
std::vector<Bone> Weapon::aimPose(const Piece& p, bool opened) const {
    auto at = [&](const Piece::Clip& c, float t, bool repeats) {
        const float n = float(c.q.size() - 1), d = std::max(c.dur, 1e-3f), x = (repeats ? std::fmod(t, d) : std::min(t, d)) / d
            * n;
        const size_t i = size_t(x), k = std::min(i + 1, c.q.size() - 1);
        std::vector<Bone> r = c.q[i];
        for (size_t o = 0; o < r.size(); o++) r[o] = mix(c.q[i][o], c.q[k][o], x - float(i));
        return r;
    };
    const auto &open = p.clip[0], &close = p.clip[1], &stopped = p.clip[2];
    if (opened) return !stopped.q.empty() ? stopped.q[0] : !open.q.empty() ? open.q.back() : p.m.base;
    if (!opened && !action_.empty() && !opens_ && aim_ <= 0)
        for (const auto& v : package(1).liveSights)
            if (v.action == action_ && tAction_ < v.dur && !v.q.empty() && v.q[0].size() == p.m.names.size()) {
                const float f = tAction_ / std::max(v.dur, 1e-3f) * float(v.q.size() - 1);
                const size_t a = std::min(size_t(f), v.q.size() - 1), b = std::min(a + 1, v.q.size() - 1);
                std::vector<Bone> r = v.q[a];
                for (size_t o = 0; o < r.size(); o++) r[o] = mix(v.q[a][o], v.q[b][o], f - float(a));
                return r;
            }
    if (opens_)
        return !open.q.empty() && (tSight_ < open.dur || stopped.q.empty()) ? at(open, tSight_, false) : !stopped.q.empty()
            ? at(stopped, tStep_, true) : p.m.base;
    return !close.q.empty() ? at(close, tSight_, false) : !open.q.empty() ? at(open, std::max(0.f, open.dur - tSight_), false)
        : !stopped.q.empty() ? at(stopped, tStep_, true) : p.m.base;
}

// im: 0 arms, 1 weapon, 2 skin attachments (same bones as the weapon).
std::vector<Bone> Weapon::core(int im, bool noShot, const Anim*& shot) const {
    const Model& m = model(im ? 1 : 0);
    const Anim* p = anim(names::kIdle, im);
    const bool whole = p && !p->additive;
    std::vector<Bone> r = whole ? sample(*p, im == 1 ? tRest_ : tStep_, true) : m.base;
    const float mv = view_;
    auto join = [&](const std::vector<Bone>& q, float k) {
        if (k > 0)
            for (size_t i = 0; i < r.size(); i++) r[i] = mix(r[i], q[i], k);
    };
    if (const Anim* c = im ? anim(names::kRun, im) : nullptr; c && !c->additive)
        join(sample(*c, tStep_, true), weight_ * (1 - mv));
    if (const Anim* z = anim(names::kAim, im); z && !z->additive) join(sample(*z, tStep_, true), mv);
    // While aiming, the game only plays the sight's own animation on the arms (precision ones leave the sight and use the common
    // one). Without it, the previous shot's animation finishes by itself: cut midway, the weapon jumped.
    const float tt = im ? tShot_ : tArmShot_;
    shot = tt < 90 ? anim(im ? shotAnim_ : armShot_, im) : nullptr;
    if (shot && tt >= shot->dur) shot = nullptr;
    if (noShot) shot = nullptr;
    // Our choice: a shot fired before aiming loses strength as the sight opens, so the sight reaches the center steady.
    const WeaponInfo* which = findWeapon(item_->name);
    const bool needs = which && which->closes > 0;
    // back to the sight after the shot, the bolt still moves; without losing strength it pulled the scope off center
    const float stays = needs ? 1 - mv : im || armShot_ == names::kShootAiming ? 1.f : 1 - mv;
    if (shot && !shot->additive && action_.empty())
        join(sample(*shot, tt, false), im ? stays : std::min(std::clamp(tt / .02f, 0.f, 1.f),
            std::clamp((shot->dur - tt) / std::max(shot->exits, .05f), 0.f, 1.f)) * stays);
    // Once the magazine is in, aiming again takes over from what is left of the reload. Kept whole under the sight, it leaned the
    // weapon and let go all at once when it ended.
    const bool holds = reloading() && (reload().perBullet ? phase_ < 2 : tAction_ < reload().intro + reload().duration);
    if (const Anim* a = action_.empty() ? nullptr : anim(action_, im); a && !a->additive) {
        const float ta = inLoop(*a, time(*a)), exits = a->left(ta, .05f), k = std::min(a->enters <= 0 || phase_ > 0 || splice_[im].fades() ? 1.f : std::clamp(tAction_ / a->enters, 0.f, 1.f), exits)
            * (holds ? 1.f : 1 - mv);
        if (!im) join(sample(*a, ta, false), k);
        else if (k > 0) {
            // Pieces that spin nonstop in both animations (ChronoVoid spheres): the shortest path changes side in the middle of
            // the blend and the piece jumped. Our choice: it keeps going the way it already was.
            const auto q = sample(*a, ta, false);
            auto& v = recovery_[im];
            if (v.size() != r.size() || tAction_ < recoveryTime_[im] || actionLoop_[im] != action_ || k >= 1)
                v.assign(r.size(), Quat{});
            recoveryTime_[im] = tAction_;
            actionLoop_[im] = action_;
            for (size_t i = 0; i < r.size(); i++) {
                Quat d = normal(inverse(r[i].r) * q[i].r);
                const Quat& u = v[i];
                const bool isNew = k >= 1 || (u.x == 0 && u.y == 0 && u.z == 0 && u.w == 1);
                if (isNew ? d.w < 0 : d.x * u.x + d.y * u.y + d.z * u.z + d.w * u.w < 0) d = {-d.x, -d.y, -d.z, -d.w};
                if (k < 1) v[i] = d;
                r[i] = {k >= 1 ? q[i].r : normal(r[i].r * partOfLap(d, k)), r[i].t + (q[i].t - r[i].t) * k,
                    r[i].s + (q[i].s - r[i].s) * k};
            }
        }
    }
    return r;
}

std::vector<Bone> Weapon::layer(int im, bool noShot) const {
    const Anim* shot = nullptr;
    std::vector<Bone> r = core(im, noShot, shot);
    if (!noShot || !splice_[im].ofShot) spliced(im, r);
    const Model& m = model(im ? 1 : 0);
    const float mv = view_, tt = im ? tShot_ : tArmShot_;
    const WeaponInfo* which = findWeapon(item_->name);
    const bool needs = which && which->closes > 0;
    // back to the sight after the shot, the bolt still moves; without losing strength it pulled the scope off center
    const float stays = needs ? 1 - mv : im || armShot_ == names::kShootAiming ? 1.f : 1 - mv;
    std::vector<Bone> clean;
    if (im == 0) {
        clean = r;
        if (shot) add(m, clean, shot, tt, false, std::clamp((shot->dur - tt) / .1f, 0.f, 1.f) * stays);
    }
    // Breathing, walking, jumping and landing come after the action, with a single weight: 1, minus 0.6 while firing, minus the
    // montage curve (FP_Core_AnimGraph).
    if (im == 0) {
        const float only = std::max(0.f, 1 - .6f * std::clamp((.35f - tShot_) / .2f, 0.f, 1.f) - turnsOff(10));
        add(m, r, anim(names::kBreathe, 0), tStep_, true, (1 - weight_) * (1 - mv) * only);
        add(m, r, anim(names::kRun, 0), tStep_, true, weight_ * (1 - mv) * (1 - walks_) * only);
        add(m, r, anim(names::kWalk, 0), tStep_, true, weight_ * (1 - mv) * walks_ * only);
        add(m, r, anim(names::kAimRunning, 0), tStep_, true, weight_ * mv * only);
        if (const Anim* a = anim(names::kJump, 0); a && air_ > 0)
            // one fades into the other: swapped at once on landing, the weapon jumped up to 9 cm in a frame
            add(m, r, a, tAir_, false, air_ * (1 - mv) * only);
        if (const Anim* a = anim(names::kLand, 0); a && !inAir_ && tGround_ < a->dur)
            add(m, r, a, tGround_, false, std::min(std::clamp((a->dur - tGround_) / .15f, 0.f, 1.f), 1 - air_) * (1 - mv) * only);
    }
    if (im == 1 && package(1).attachment.empty())
        for (const char* n : {names::kIdle, names::kRun, names::kAim})
            if (const Anim* a = anim(n, 1))
                add(m, r, a, tStep_, true, n[0] == 'p' ? 1.f : n[0] == 'c' ? weight_ * (1 - mv) : mv);
    if (shot)
        // the arms' shot montages fade in 0.1 s
        add(m, r, shot, tt, false, im ? stays : std::clamp((shot->dur - tt) / .1f, 0.f, 1.f) * stays);
    if (im == 0) {
        static const char* const look[2][4] = {{names::kLook1E, names::kLook1W, names::kLook1N, names::kLook1S},
            {names::kLook2E, names::kLook2W, names::kLook2N, names::kLook2S}}, * const aimLook[2][4] =
            {{names::kLook1AimE, names::kLook1AimW, names::kLook1AimN, names::kLook1AimS},
            {names::kLook2AimE, names::kLook2AimW, names::kLook2AimN, names::kLook2AimS}};
        const float closes = 1 - turnsOff(11);
        for (size_t i = 0; i < 2; i++) {
            const bool swap = num().looks[i][1].poses >= 0;
            for (size_t e = 0; e < 4; e++) {
                const float f = (i ? 1 - .8f * mv : 1.f) * closes;
                add(m, r, anim(look[i][e], 0), 0, false, springs_[i].weight[0][e] * f * (swap ? 1 - mv : 1.f));
                if (swap && mv > 0) add(m, r, anim(aimLook[i][e], 0), 0, false, springs_[i].weight[1][e] * f * mv);
            }
        }
        move(r);
        // most melee weapons are held by the right hand alone and the left one follows its own animation; on hammers and staffs it
        // also grips the handle, and walking slid the handle out of it
        if (!num().knife.exists || twoHands()) hold(r, clean);
    }
    return r;
}

std::vector<Matrix> Weapon::globals(const Model& m, const std::vector<Bone>& p) const {
    std::vector<Matrix> g(p.size());
    std::vector<Bone> o(p.size());
    for (size_t i = 0; i < p.size(); i++) {
        o[i] = m.parents[i] < 0 ? p[i] : inside(p[i], o[size_t(m.parents[i])]);
        g[i] = matrix(o[i]);
    }
    return g;
}

// Named place on the weapon: a bone or a socket.
bool Weapon::transformPoint(const std::string& n, const std::vector<Matrix>& ga, Matrix& m) const {
    const Model& a = model(1);
    if (const int o = a.bone(n.c_str()); o >= 0) {
        m = ga[size_t(o)];
        return true;
    }
    for (const Package* p : {&package(1), static_cast<const Package*>(item_->base.get())})
        for (const FxPoint& k : p->fx.points)
            if (_stricmp(k.name.c_str(), n.c_str()) == 0)
                if (const int o = a.bone(k.bone.c_str()); o >= 0) {
                    m = matrix(k.local) * ga[size_t(o)];
                    return true;
                }
    return false;
}
