// Loose magazine, casings and the drawing of the weapon on screen.
#include "game/weapons/weapon_internal.h"
#include "engine/render/model_points.h"
#include <random>

// Named place of a model: a bone, a socket or, unknown, its root.
static Matrix placeOn(const Model& m, const std::vector<FxPoint>& points, const std::vector<Matrix>& g, const std::string& n) {
    if (const int o = m.bone(n.c_str()); o >= 0) return g[size_t(o)];
    for (const FxPoint& k : points)
        if (_stricmp(k.name.c_str(), n.c_str()) == 0)
            if (const int o = m.bone(k.bone.c_str()); o >= 0) return matrix(k.local) * g[size_t(o)];
    return {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

// Loose pieces trailing the movement (Cyrax spike, Popmonz capsules). This is the public math of the KawaiiPhysics node, with the
// skin's numbers: the tip keeps its speed, feels part of what the weapon moved and turned in the world,
// returns to the animation's place and keeps its distance from the bone that holds it. Our choice: the factors, which in the game
// apply per frame at 60 per second, follow real time.
void Weapon::release(std::vector<Matrix>& g, const Matrix& world, float dt) {
    const Package& p = package(1);
    if (p.looseParts.empty()) return;
    const Model& m = model(1);
    const bool isNew = pendingOwner_ != &p || pendulums_.size() != p.looseParts.size();
    if (isNew) {
        pendingOwner_ = &p;
        pendulums_.assign(p.looseParts.size(), {});
    }
    const Matrix walks = isNew || isMirrored(previousOwner_) != isMirrored(world) ? Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1} : previousOwner_ * rigidInverse(world);
    if (isNew || dt > 0) previousOwner_ = world;
    dt = std::min(dt, .1f);
    const float n = dt * 60;
    auto size = [](const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); };
    turned_.assign(p.looseParts.size(), 0);
    Vec3 went{walks[12], walks[13], walks[14]};
    if (size(went) > 300) went = {};
    const float cosG = std::clamp((walks[0] + walks[5] + walks[10] - 1) / 2, -1.f, 1.f);
    // a turn that is too sudden does not count, as in the game (10 degrees per frame)
    const bool jumped = std::acos(cosG) / kRad > 10 * std::max(1.f, n);
    auto spin = [](const Vec3& v, const Matrix& r) {
        return Vec3{v.x * r[0] + v.y * r[4] + v.z * r[8], v.x * r[1] + v.y * r[5] + v.z * r[9],
            v.x * r[2] + v.y * r[6] + v.z * r[10]};
    };
    auto between = [&](Vec3 a, Vec3 b) {
        const float la = size(a), lb = size(b);
        if (la < 1e-4f || lb < 1e-4f) return Quat{};
        a = a * (1 / la);
        b = b * (1 / lb);
        return normal(Quat{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x,
            1 + a.x * b.x + a.y * b.y + a.z * b.z});
    };
    for (size_t s = 0; s < p.looseParts.size(); s++) {
        const Loose& c = p.looseParts[s];
        const int root = m.bone(c.bone.c_str());
        if (root < 0) continue;
        Pendulum& q = pendulums_[s];
        auto place = [&](size_t i) { return Vec3{g[i][12], g[i][13], g[i][14]}; };
        std::vector<int> branch, children(g.size(), 0);
        std::vector<char> inside(g.size(), 0);
        for (size_t i = size_t(root); i < g.size(); i++)
            if (int(i) == root || (m.parents[i] >= 0 && inside[size_t(m.parents[i])])) {
                inside[i] = 1;
                branch.push_back(int(i));
                if (int(i) != root) children[size_t(m.parents[i])]++;
            }
        if (q.where.size() != g.size()) {
            q.where.resize(g.size());
            for (size_t i = 0; i < g.size(); i++) q.where[i] = place(i);
            q.before = q.where;
        }
        for (int i : branch) {
            const size_t o = size_t(i);
            if (i == root) {
                q.before[o] = q.where[o];
                q.where[o] = place(o);
                continue;
            }
            if (dt <= 0) continue;
            const size_t parent = size_t(m.parents[o]);
            Vec3 x = q.where[o];
            const Vec3 vel = (x - q.before[o]) * std::pow(1 - c.loses, n), was = x;
            q.before[o] = x;
            x = x + vel;
            x = x + went * (1 - c.worldPos);
            if (!jumped) x = x + (spin(was, walks) - was) * (1 - c.worldSpin);
            const Vec3 turnsOn = place(o) - place(parent), base = q.where[parent] + turnsOn;
            x = x + (base - x) * (1 - std::pow(1 - c.recovery, n));
            Vec3 d = x - q.where[parent];
            const float comp = size(turnsOn);
            if (c.limit > 0 && comp > 1e-4f && size(d) > 1e-4f) {
                const float ang = std::acos(std::clamp((d.x * turnsOn.x + d.y * turnsOn.y + d.z * turnsOn.z) / (size(d) * comp),
                    -1.f, 1.f)) / kRad;
                if (ang > c.limit)
                    d = spin(turnsOn, matrix(Bone{mix(Quat{}, between(turnsOn, d), c.limit / ang), {}, {1, 1, 1}}));
            }
            q.where[o] = q.where[parent] + d * (comp / std::max(1e-4f, size(d)));
        }
        // The holding bone turns towards the tip, in proportion to the weight; attached pieces go along.
        const std::vector<Matrix> old = g;
        std::vector<Quat> turns(g.size());
        for (int i : branch)
            if (i != root && children[size_t(m.parents[size_t(i)])] == 1) {
                const size_t o = size_t(i), parent = size_t(m.parents[o]);
                turns[parent] = mix(Quat{}, between(place(o) - place(parent), q.where[o] - q.where[parent]),
                    std::clamp(c.weight, 0.f, 1.f));
                turned_[s] = std::max(turned_[s], 2 * std::acos(std::clamp(std::abs(turns[parent].w), 0.f, 1.f)) / kRad);
            }
        for (int i : branch) {
            const size_t o = size_t(i), parent = size_t(std::max(0, m.parents[o]));
            Vec3 t{old[o][12], old[o][13], old[o][14]};
            if (i != root)
                t = Vec3{g[parent][12], g[parent][13], g[parent][14]}
                    + spin(t - Vec3{old[parent][12], old[parent][13], old[parent][14]},
                    matrix(Bone{turns[parent], {}, {1, 1, 1}}));
            Matrix r = old[o] * matrix(Bone{turns[o], {}, {1, 1, 1}});
            r[12] = t.x;
            r[13] = t.y;
            r[14] = t.z;
            g[o] = r;
        }
    }
}

// smaller: the game draws what fell with the scene's field of view, not the weapon's, so it shrinks when it leaves it.
// Casings and magazines that left the weapon. Speed and cone come from the game; the magazine takes the hand's speed. Assumption:
// with no ground hit, they vanish in the time the game declares (the magazine, in 1.5 s).
void Weapon::fall(float dt, const Matrix& space, const std::vector<Matrix>& ga, const Matrix& worldB, float smallest) {
    auto rotate = [](Vec3 v, const Matrix& m) {
        return Vec3{v.x * m[0] + v.y * m[4] + v.z * m[8], v.x * m[1] + v.y * m[5] + v.z * m[9],
            v.x * m[2] + v.y * m[6] + v.z * m[10]};
    };
    for (Falling& c : falling_) {
        c.t += dt;
        c.vel.z -= 980 * dt;
        const float a = c.rotates * dt;
        const Vec3 p{c.m[12], c.m[13], c.m[14]}, e = c.axis;
        Matrix n = c.m;
        for (int l = 0; l < 3; l++) {
            const Vec3 v{c.m[l * 4], c.m[l * 4 + 1], c.m[l * 4 + 2]}, r = v * std::cos(a) + cross(e, v) * std::sin(a) + e
                * (dot(e, v) * (1 - std::cos(a)));
            n[l * 4] = r.x;
            n[l * 4 + 1] = r.y;
            n[l * 4 + 2] = r.z;
        }
        const Vec3 q = p + c.vel * dt;
        n[12] = q.x;
        n[13] = q.y;
        n[14] = q.z;
        c.m = n;
    }
    std::erase_if(falling_, [](const Falling& c) { return c.t > c.life; });
    Matrix magazine{};
    const int o = model(1).bone("Magazine_Main");
    const bool found = o >= 0;
    if (found) magazine = ga[size_t(o)] * space;
    std::uniform_real_distribution<float> u(-1, 1);
    static std::mt19937 rnd{7};
    for (int type : eject_) {
        const Package& p = package(1);
        const Ejects& e = p.mun.released[type];
        if (!e.found || (type == 0 && !e.hasModel) || (type == 1 && (!found || !package(2).hasMagazine)) || falling_.size() > 40)
            continue;
        Falling c;
        c.type = type;
        c.owner = &p;
        Matrix m;
        if (!type && !transformPoint(e.point, ga, m)) continue;
        c.m = (type ? magazine : m * space) * worldB;
        if (e.inherits) {
            if (hasPrevious_ && dt > 1e-5f)
                c.vel = rotate(Vec3{magazine[12] - previousMagazine_[12], magazine[13] - previousMagazine_[13],
                    magazine[14] - previousMagazine_[14]} * (1 / dt), worldB);
            c.axis = normalize(rotate({0, 1, 0}, c.m));
            c.rotates = 2 * u(rnd);
        } else {
            Vec3 d = normalize(e.dir);
            const float h = u(rnd) * e.coneH * kRad, v = u(rnd) * e.coneV * kRad, x = d.x * std::cos(h) - d.y * std::sin(h),
                y = d.x * std::sin(h) + d.y * std::cos(h);
            d = normalize(Vec3{x, y, d.z + std::tan(std::clamp(v, -1.2f, 1.2f))});
            c.vel = rotate(d, c.m) * (e.min + (e.max - e.min) * (u(rnd) * .5f + .5f));
            c.axis = normalize(rotate(Vec3{u(rnd), u(rnd), 1}, c.m));
            c.rotates = e.spin > 0 ? e.spin * kRad : 12 + 8 * u(rnd);
        }
        c.life = e.life > 0 ? std::max(e.life, .35f) : 1.5f;
        for (int l = 0; l < 3; l++)
            for (int k = 0; k < 3; k++) c.m[l * 4 + k] *= smallest;
        c.vel = c.vel * smallest;
        falling_.push_back(c);
    }
    eject_.clear();
    if (found) {
        previousMagazine_ = magazine;
        hasPrevious_ = true;
    }
}

// Name of the current action in a list of animations: the inspection can have one for each press.
std::string Weapon::actionStep(const std::map<std::string, Anim>& anims) const {
    if (action_ == names::kInspect)
        for (int k = inspects_ - 1; k > 0; k--)
            if (const std::string step = action_ + '#' + std::to_string(k); anims.contains(step)) return step;
    return action_;
}

// Starts the effects of an action: the skin's, if it replaces that action, or the common weapon's.
void Weapon::effect(const std::string& request, const std::array<float, 3>& errors) {
    const bool kill = request.starts_with(names::kKill) || request.starts_with(names::kClose), sight = kill ? aim_ > .5f
        : request.ends_with("+") || request == names::kShootAiming;
    const std::string a = !kill && request.ends_with("+") ? request.substr(0, request.size() - 1) : request;
    const std::shared_ptr<Package>& p = item_->skinPack && (a == names::kAlways || a.starts_with(names::kKill)
        || a.starts_with(names::kClose) || (a.starts_with(names::kSight) ? !item_->skinPack->pieces.empty() : item_->skinPack->fx.swap(a)))
        ? item_->skinPack : item_->base;
    std::string which = a;
    if (a == names::kInspect)
        for (int k = 1; k < inspects_; k++)
            if (const std::string step = a + '#' + std::to_string(k);
                std::ranges::any_of(p->fx.places, [&](const FxPlace& l) { return l.action == step; }))
                which = step;
    fx_.bind(p, p->fx, p->pin, which, sight, errors);
}

// The weapon is drawn with its own field of view: the tracer starts at the point of the world that shows in the same place.
void Weapon::launchFlights(const Particles::WhereIs& where, const Camera& cam, float fov) {
    if (flights_.empty()) return;
    const auto flights = std::exchange(flights_, {});
    Matrix m;
    if (!where("MuzzlePoint", m)) return;
    const float cy = std::cos(cam.yaw), sy = std::sin(cam.yaw), cp = std::cos(cam.tilt), sp = std::sin(cam.tilt);
    const Vec3 x{cy * cp, sy * cp, sp}, y{-sy, cy, 0}, z{-cy * sp, -sy * sp, cp}, d = Vec3{m[12], m[13], m[14]} - cam.eye;
    const float k = std::tan(cam.fovH * kRad / 2) / std::tan(fov * kRad / 2);
    const Vec3 from = cam.eye + x * dot(d, x) + y * (dot(d, y) * k) + z * (dot(d, z) * k);
    for (const Flight& f : flights) {
        const FxPlace* found = nullptr;
        std::shared_ptr<Package> of;
        for (const char* action : {f.alt ? names::kTracerAlt : names::kTracer, names::kTracer})
            for (const auto& p : {item_->skinPack, item_->base}) {
                if (found || !p) continue;
                int color = 0;
                for (const FxPlace& l : p->fx.places)
                    if (l.action == action) {
                        // one for each color the skin rolls
                        if (!found || color == p->fx.color) found = &l;
                        color++;
                    }
                of = p;
            }
        if (found) flying_.trace(of, of->fx, of->pin, *found, from, f.to, f.shot);
    }
}

void Weapon::drawAir(Renderer& v, const Camera& cam, const Light& light, const Vec3& air, float sunVisible, const Vec3& sun) {
    flying_.step(dtFx_, 0, [](const std::string&, Matrix&) { return false; }, {});
    if (!flying_.count()) return;
    PaintFrame q;
    q.cam = cam;
    q.aspect = v.aspect();
    q.width = v.width();
    q.height = v.height();
    q.air(air);
    q.sun = sun;
    q.sunColor = Vec3{1, .9f, .75f} * (light.sun * (.2f + .8f * sunVisible));
    q.reflection = item_->base->reflection.Get();
    pi_.models(v.ctx());
    pi_.originals.frame(v.ctx(), q);
    pi_.originals.scene(v.copyScene());
    ID3D11ShaderResourceView *z = nullptr, *mk = nullptr;
    v.copyDepth(z, mk);
    pi_.originals.depth(z, mk);
    flying_.draw(v, pi_.originals, cam);
    pi_.originals.depth(nullptr, nullptr);
}

void Weapon::draw(Renderer& v, const Camera& cam, const Light& light, const Vec3& air, float sunVisible, const Vec3& sun) {
    drawn.reset();
    if (!item_ || away_ || (leaving_ && item_->name != requestedName_)) return;
    ID3D11DeviceContext* x = v.ctx();
    ModelFrame q{};
    cameraMatrix(cam, v.aspect(), q.vp);
    std::memcpy(q.eye, &cam.eye, 12);
    std::memcpy(q.sun, &sun, 12);
    q.sun[3] = sunVisible;
    q.light[0] = light.sun;
    q.light[1] = light.ambient;
    q.light[2] = light.exposure;
    for (size_t i = 0; i < marks_.size(); i++) {
        std::memcpy(q.mark[i * 2], &marks_[i].p, 12);
        std::memcpy(q.mark[i * 2 + 1], &marks_[i].n, 12);
    }
    pi_.climb(x, pi_.cb.Get(), &q, sizeof q);
    pi_.bind(x);
    if (!marks_.empty()) {
        x->OMSetDepthStencilState(dsM_.Get(), 0);
        x->OMSetBlendState(bl_.Get(), nullptr, ~0u);
        x->IASetInputLayout(nullptr);
        x->VSSetShader(vsM_.Get(), nullptr, 0);
        x->PSSetShader(psM_.Get(), nullptr, 0);
        x->DrawInstanced(6, UINT(marks_.size()), 0, 0);
    }
    if (!noEffects && !display_) drawAir(v, cam, light, air, sunVisible, sun);
    // The weapon is drawn over the scene, with the depth cleared, so it does not go through walls.
    const bool inLens = scope();  // at full zoom the game hides the weapon and shows the scope border
    if (!lies_) v.clearDepth();
    Camera cam1 = cam;
    cam1.fovH = display_ ? cam.fovH : kWeaponFov;
    if (!num().zoom.empty())
        // in scopes the weapon's field of view only narrows together with the border; narrowing earlier would show the whole
        // weapon up to 14 times larger in the last frames of the opening. Swapping both on the same frame is our choice
        cam1.fovH += (aimingFov(item_->name, num().zoom[size_t(level_)].fov1P) - kWeaponFov) * (lens() ? float(inLens) : aim_);
    cameraMatrix(cam1, v.aspect(), q.vp);
    pi_.climb(x, pi_.cb.Get(), &q, sizeof q);
    pi_.models(x);
    PaintFrame qp;
    qp.cam = cam;
    qp.fov = cam1.fovH;
    qp.aspect = v.aspect();
    qp.width = v.width();
    qp.height = v.height();
    qp.air(air);
    qp.sun = sun;
    qp.sunColor = Vec3{1, .9f, .75f} * (light.sun * (.2f + .8f * sunVisible));
    qp.reflection = item_->base->reflection.Get();
    pi_.originals.frame(x, qp);
    struct Part {
        const Model* m;
        BoneMatrices os;
        const std::vector<MaterialCpu>* mat;
        const Package* owner;
        Matrix root;
        const Hands* agent = nullptr;  // drawn with its own textures and paints
    };
    std::vector<Part> parts;
    parts.reserve(16);
    Matrix sight{};
    const Model* mSight = nullptr;
    std::vector<Matrix> gSight;
    const Piece* ofLens = nullptr;
    Matrix mLens{};
    const auto gb = globals(model(0), pose(0));
    auto ga = globals(model(1), pose(1));
    // The magazines are pieces of the common weapon even when the skin covers it with its own model: they follow the common pose.
    // On the RGX, whose own model does not move on reload, the hand came back empty.
    auto gCommon = ga;
    if (!package(1).attachment.empty()) {
        const auto common = globals(model(1), layer(1, false));
        for (const char* n : {"Magazine_Main", "Magazine_Extra"})
            if (const int o = model(1).bone(n); o >= 0) gCommon[size_t(o)] = common[size_t(o)];
    }
    const bool shook = view_ > 0 && tShot_ < 2;
    const auto gm = shook ? globals(model(1), pose(1, true)) : ga;
    const float cy = std::cos(cam.yaw), sy = std::sin(cam.yaw), cp = std::cos(cam.tilt), sp = std::sin(cam.tilt);
    // On equip and reload the game shrinks the right hand (down to 0.8). The weapon does not shrink along: the left hand, which
    // stays at normal size, only fits it at size 1.
    const int oWeapon = carrier();
    const auto socketOf = [&](const std::vector<Matrix>& arms) {
        Matrix m = arms[size_t(oWeapon)];
        for (int l = 0; l < 3; l++) {
            const float e = 1 / std::max(1e-3f, std::sqrt(m[l * 4] * m[l * 4] + m[l * 4 + 1] * m[l * 4 + 1] + m[l * 4 + 2] * m[l * 4 + 2]));
            for (int c = 0; c < 3; c++) m[l * 4 + c] *= e;
        }
        return m;
    };
    const Matrix socket = socketOf(gb);
    // the aim center comes from the pose without the shot: the kick shows on the weapon, not on the camera
    const Matrix socketM = shook ? socketOf(globals(model(0), pose(0, true))) : socket;
    const Matrix eye{cy * cp, sy * cp, sp, 0, -sy, cy, 0, 0, -cy * sp, -sy * sp, cp, 0, cam.eye.x, cam.eye.y, cam.eye.z, 1},
        ofCam{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -kArmsEye, 1}, inHand = leftHanded ? mirrored(eye) : eye;
    // While aiming, the piece's aim point (ScopeTarget) stays at the center of the view. The game blends the weapon at the hip with
    // the weapon already centered, on the curve of the weapon (view_). The pose does that way by itself, except for what the raised
    // pose lacks to reach the center: that is what comes in here, with the same weight.
    Matrix worldB = ofCam * inHand;
    const float mv = view_;
    if (const Package* d; mv > 0) {
        std::vector<Matrix> gRaised = gm;
        Matrix socketRaised = socketM;
        if (mv < 1 && !inLens) {
            view_ = 1;
            gRaised = globals(model(1), pose(1, true));
            socketRaised = socketOf(globals(model(0), pose(0, true)));
            view_ = mv;
        }
        for (const Piece& p : pieces(d)) {
            const int o = model(1).bone(p.bone.c_str()), st = p.m.bone("ScopeTarget");
            if (o < 0 || st < 0) continue;
            const Matrix k = globals(p.m, aimPose(p, true))[size_t(st)] * Matrix{p.scale, 0, 0, 0, 0, p.scale, 0, 0, 0, 0,
                p.scale, 0, 0, 0, 0, 1} * gRaised[size_t(o)] * inSocket() * socketRaised * ofCam;
            target_[0] = k[12];
            target_[1] = k[13];
            target_[2] = k[14];
            Matrix c = ofCam;
            // the border that covers the screen is in place from its first frame (our choice)
            const float goes = inLens ? 1 : mv;
            if (inLens || !lens())
                /* in scopes the file's distance is for the border: before it, it brought the cropped shoulder into the screen */
                c[12] += (num().sightDistance - k[12]) * goes;
            c[12] += recoil_.sightKick() * mv;
            c[13] -= k[13] * goes;
            c[14] -= k[14] * goes;
            worldB = c * inHand;
        }
    }
    // While aiming the weapon turns with the recoil, around the eye, so the aim point lands where the bullet goes. The weapon is
    // drawn with another field of view, so the angle is corrected by it.
    if (view_ > 0) {
        const Deviation rotates = recoil_.weapon(view_);
        const float f = std::tan(cam1.fovH * kRad / 2) / std::tan(cam.fovH * kRad / 2),
            rises = std::atan(std::tan(rotates.vertical * kRad) * f), turns = std::atan(std::tan(rotates.lateral * kRad) * f),
            cg = std::cos(turns), sg = std::sin(turns), ci = std::cos(rises), si = std::sin(rises);
        Matrix recovery{};
        for (int l = 0; l < 3; l++)
            for (int c = 0; c < 3; c++) recovery[size_t(l * 4 + c)] = eye[size_t(c * 4 + l)];
        recovery[15] = 1;
        for (int c = 0; c < 3; c++)
            recovery[size_t(12 + c)] = -(cam.eye.x * eye[size_t(c * 4)] + cam.eye.y * eye[size_t(c * 4 + 1)] + cam.eye.z
                * eye[size_t(c * 4 + 2)]);
        worldB = worldB * recovery * Matrix{cg * ci, sg * ci, si, 0, -sg, cg, 0, 0, -cg * si, -sg * si, ci, 0, 0, 0, 0, 1} * eye;
    }
    Matrix onStage{};
    if (display_) {
        if (seenOf_ != &package(1)) {
            poseOthers(0, gb, ga, worldB);
            seeSide(ga);
        }
        onStage = onDisplay(cam, v.aspect());
        worldB = rigidInverse(inSocket() * socket) * sides_[0].turned * onStage;
    }
    const Matrix worldA = inSocket() * socket * worldB;
    if (!display_ && !inLens) drawn = {ga[0] * worldA, cam1.fovH};
    release(ga, worldA, dtFx_);
    if (traceOut) {
        // measurement: where the sight appears in the view and where the left hand is relative to the weapon, frame by frame
        auto inView = [&](const Matrix& w) {
            const Vec3 p{w[12] - cam.eye.x, w[13] - cam.eye.y, w[14] - cam.eye.z};
            return std::array<float, 3>{p.x * eye[0] + p.y * eye[1] + p.z * eye[2], p.x * eye[4] + p.y * eye[5] + p.z * eye[6],
                p.x * eye[8] + p.y * eye[9] + p.z * eye[10]};
        };
        std::array<float, 3> s{}, h{};
        if (const Package* d; true)
            for (const Piece& p : pieces(d)) {
                const int o = model(1).bone(p.bone.c_str()), st = p.m.bone("ScopeTarget");
                if (o >= 0 && st >= 0) {
                    s = inView(globals(p.m, aimPose(p, false))[size_t(st)] * Matrix{p.scale, 0, 0, 0, 0, p.scale, 0, 0, 0, 0,
                        p.scale, 0, 0, 0, 0, 1} * ga[size_t(o)] * worldA);
                    break;
                }
            }
        const Matrix &l = gb[size_t(std::max(0, model(0).bone("L_Hand")))], &e = socket;
        const Vec3 k{l[12] - e[12], l[13] - e[13], l[14] - e[14]};
        h = {k.x * e[0] + k.y * e[1] + k.z * e[2], k.x * e[4] + k.y * e[5] + k.z * e[6], k.x * e[8] + k.y * e[9] + k.z * e[10]};
        if (shortTrace) {
            // only what moves the screen: sight, weapon, camera and zoom
            const auto r = inView(ga[0] * worldA);
            const Matrix g = ga[0] * worldA;
            const Deviation c = camera();
            auto d = [&](int l, int e) {
                return g[size_t(l * 4)] * eye[size_t(e * 4)] + g[size_t(l * 4 + 1)] * eye[size_t(e * 4 + 1)]
                    + g[size_t(l * 4 + 2)] * eye[size_t(e * 4 + 2)];
            };
            *traceOut << tStep_ << ' ' << aim_ << ' ' << shots << ' ' << s[0] << ' ' << s[1] << ' ' << s[2] << ' ' << r[0] << ' '
                << r[1] << ' ' << r[2] << ' ' << d(0, 0) * 57.3f << ' ' << d(0, 1) * 57.3f << ' ' << d(0, 2) * 57.3f << ' '
                << d(1, 1) * 57.3f << ' ' << c.vertical << ' ' << c.lateral << ' ' << zoom() << ' ' << inLens << ' ' << cam1.fovH
                << ' ' << cam.fovH << ' ' << (action_.empty() ? "-" : action_) << '\n';
        } else {
            *traceOut << tStep_ << ' ' << aim_ << ' ' << shots << ' ' << s[0] << ' ' << s[1] << ' ' << s[2] << ' ' << h[0] << ' '
                << h[1] << ' ' << h[2] << ' ' << (action_.empty() ? "-" : action_);
            for (float a : turned_) *traceOut << ' ' << a;
            if (const Package* d2; true)
                for (const Piece& p : pieces(d2))
                    if (const int o = model(1).bone(p.bone.c_str()); o >= 0) {
                        const auto z = inView(ga[size_t(o)] * worldA);
                        *traceOut << " | " << p.bone << ' ' << z[0] << ' ' << z[1] << ' ' << z[2];
                    }
            {
                const auto z = inView(ga[0] * worldA);
                *traceOut << " | root " << z[0] << ' ' << z[1] << ' ' << z[2];
                const Matrix w = ga[0] * worldA;
                for (size_t a = 0; a < 3; a++) {
                    const auto t = inView(matrix({{}, Vec3{a == 0 ? 10.f : 0, a == 1 ? 10.f : 0, a == 2 ? 10.f : 0}, {1, 1, 1}}) * w);
                    *traceOut << ' ' << t[0] - z[0] << ' ' << t[1] - z[1] << ' ' << t[2] - z[2];
                }
                const auto y = inView(l * worldB);
                *traceOut << " | left " << y[0] << ' ' << y[1] << ' ' << y[2];
            }
            // the right hand in weapon space: still while the grip does not change
            if (const int rh = model(0).bone("R_Hand"); rh >= 0) {
                const Matrix& r = gb[size_t(rh)];
                const Vec3 w{r[12] - e[12], r[13] - e[13], r[14] - e[14]};
                *traceOut << " | right " << w.x * e[0] + w.y * e[1] + w.z * e[2] << ' ' << w.x * e[4] + w.y * e[5] + w.z * e[6] << ' '
                    << w.x * e[8] + w.y * e[9] + w.z * e[10];
            }
            // the whole left hand, finger by finger, in weapon space
            {
                const Model& mb = model(0);
                const int lh = mb.bone("L_Hand");
                std::vector<char> da(gb.size(), 0);
                if (lh >= 0)
                    for (size_t o = size_t(lh); o < gb.size(); o++)
                        if (int(o) == lh || (mb.parents[o] >= 0 && da[size_t(mb.parents[o])])) {
                            da[o] = 1;
                            const Vec3 w{gb[o][12] - e[12], gb[o][13] - e[13], gb[o][14] - e[14]};
                            *traceOut << " | m:" << mb.names[o] << ' ' << w.x * e[0] + w.y * e[1] + w.z * e[2] << ' ' << w.x
                                * e[4] + w.y * e[5] + w.z * e[6] << ' ' << w.x * e[8] + w.y * e[9] + w.z * e[10];
                        }
            }
            for (size_t o = 1; o < ga.size(); o++)
                *traceOut << " | b:" << model(1).names[o] << ' ' << ga[o][12] - ga[0][12] << ' ' << ga[o][13] - ga[0][13] << ' '
                    << ga[o][14] - ga[0][14] << ' ' << ga[o][0] * 10 << ' ' << ga[o][5] * 10;
            *traceOut << '\n';
        }
    }
    const int oMagazine = model(1).bone("Magazine_Main");
    for (int im = 0; im < 3; im++) {
        if (im == 0 && display_) continue;
        if (im == 0 && hands) {
            const auto& g = handsPose_.of(*hands, model(0), gb, worldB, dtFx_);
            BoneMatrices os{};
            for (size_t i = 0; i < g.size(); i++) os[i] = hands->model.inverse[i] * g[i] * worldB;
            parts.push_back({&hands->model, os, &hands->mat, nullptr, worldB, hands.get()});
            continue;
        }
        const Model& m = model(im);
        BoneMatrices os{};
        if (im == 2 && (oMagazine < 0 || !package(2).hasMagazine || !shownMagazine_)) break;
        if (im == 2) os[0] = gCommon[size_t(oMagazine)] * worldA;
        else {
            const auto& g = im ? ga : gb;
            for (size_t i = 0; i < g.size(); i++) os[i] = m.inverse[i] * g[i] * (im ? worldA : worldB);
        }
        // each piece has its own local space, as in the game: materials that measure distance (Ayakashi materialization) count
        // from it
        parts.push_back({&m, os, &package(im).mat, &package(im), im == 2 ? os[0] : im ? worldA : worldB});
    }
    const Ammo& mu = package(1).mun;
    auto attach = [&](const Model& m, const Package& p, const Matrix& where) {
        BoneMatrices os{};
        os[0] = where;
        parts.push_back({&m, os, &p.mat, &p, where});
    };
    if (const int o = model(1).bone("Magazine_Extra"); o >= 0 && mu.hasSecond && shownHold_ && (mu.second == 1 || reloading()))
        attach(mu.seg, package(1), gCommon[size_t(o)] * worldA);
    if (mu.hasBullet)
        for (int k = 0; k < std::min(mu.count, shownBullets_); k++)
            if (Matrix m; transformPoint(k ? mu.point + std::to_string(k + 1) : mu.point, ga, m))
                attach(mu.bullet, package(1), m * worldA);
    fall(dtFx_, inSocket() * socket, gCommon, worldB,
        std::tan(cam1.fovH * kRad / 2) / std::tan(cam.fovH * kRad / 2));
    for (const Falling& c : falling_)
        if (c.owner == &package(1)) {
            const Model* m = c.type ? &model(2) : &mu.released[0].m;
            attach(*m, package(c.type ? 2 : 1), c.m);
        }
    if (package(1).hasJoined) {
        // attachment with its own bones: those with the same name follow the weapon
        const Model& m = package(1).joined;
        std::vector<Matrix> g(m.names.size());
        BoneMatrices os{};
        for (size_t i = 0; i < g.size(); i++) {
            const int o = model(1).bone(m.names[i].c_str());
            g[i] = o >= 0 ? ga[size_t(o)] : m.parents[i] < 0 ? matrix(m.base[i]) : matrix(m.base[i]) * g[size_t(m.parents[i])];
            os[i] = m.inverse[i] * g[i] * worldA;
        }
        parts.push_back({&m, os, &package(1).mat, &package(1), worldA});
    }
    poseOthers(dtFx_, gb, ga, worldB);
    if (display_)
        for (size_t i = 0; i < others_.size() && i + 1 < sides_.size(); i++) others_[i].world = sides_[i + 1].turned * onStage;
    if (traceOut && !shortTrace && !others_.empty()) {
        // the other weapons, bone by bone, in the space of the view
        *traceOut << "others " << tStep_;
        for (size_t i = 0; i < others_.size(); i++)
            for (size_t b = 0; b < others_[i].g.size(); b++) {
                const Matrix m = others_[i].g[b] * others_[i].world;
                const Vec3 p{m[12] - cam.eye.x, m[13] - cam.eye.y, m[14] - cam.eye.z};
                *traceOut << " | o" << i << ':' << package(1).others[i].m.names[b];
                for (size_t a = 0; a < 3; a++) *traceOut << ' ' << p.x * eye[a * 4] + p.y * eye[a * 4 + 1] + p.z * eye[a * 4 + 2];
            }
        *traceOut << '\n';
    }
    for (size_t i = 0; i < others_.size(); i++) {
        const Other& o = package(1).others[i];
        const OtherState& s = others_[i];
        BoneMatrices os{};
        for (size_t k = 0; k < s.g.size() && k < os.size(); k++) os[k] = o.m.inverse[k] * s.g[k] * s.world;
        parts.push_back({&o.m, os, &package(1).mat, &package(1), s.world});
        for (const Extra& e : o.extras) attach(e.m, package(1), matrix(e.local) * placeOn(o.m, o.points, s.g, e.point) * s.world);
    }
    for (const Extra& e : package(1).extras)
        if (!e.point.starts_with(names::kPiece) && (!e.options || int(side_ % unsigned(e.options)) == e.option)) {
            // extra skin pieces: attached to a bone or to a socket of the weapon
            const Model& a = model(1);
            Matrix p{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            if (const int o = a.bone(e.point.c_str()); o >= 0) p = ga[size_t(o)];
            else
                for (const FxPoint& k : package(1).fx.points)
                    if (_stricmp(k.name.c_str(), e.point.c_str()) == 0)
                        if (const int q2 = a.bone(k.bone.c_str()); q2 >= 0) {
                            p = matrix(k.local) * ga[size_t(q2)];
                            break;
                        }
            BoneMatrices os{};
            const Matrix root = matrix(e.local) * p * worldA;
            os[0] = root;
            if (!e.action.empty()) {
                // character with its own bones: only appears during its action
                if (action_ != e.action || tAction_ >= e.dur) continue;
                const float f = tAction_ / std::max(e.dur, 1e-3f) * float(e.q.size() - 1);
                const size_t i0 = std::min(size_t(f), e.q.size() - 1), i1 = std::min(i0 + 1, e.q.size() - 1);
                std::vector<Bone> q(e.m.names.size());
                for (size_t i = 0; i < q.size(); i++) q[i] = mix(e.q[i0][i], e.q[i1][i], f - float(i0));
                const auto g = globals(e.m, q);
                for (size_t i = 0; i < g.size() && i < os.size(); i++) os[i] = e.m.inverse[i] * g[i] * root;
            }
            parts.push_back({&e.m, os, &package(1).mat, &package(1), root});
        }
    bool muted = false;
    Matrix barrelPiece{};
    bool hasBarrel = false;
    const Package* owner;
    for (const Piece& p : pieces(owner)) {
        const int o = model(1).bone(p.bone.c_str());
        if (o < 0) continue;
        muted |= p.type == 1;
        const float e = p.scale;
        const auto g = globals(p.m, p.type ? p.m.base : aimPose(p, false));
        const Matrix mp = Matrix{e, 0, 0, 0, 0, e, 0, 0, 0, 0, e, 0, 0, 0, 0, 1} * ga[size_t(o)] * worldA;
        if (const int k = p.m.bone("Muzzle"); p.type == 1 && k >= 0) {
            barrelPiece = g[size_t(k)] * mp;
            hasBarrel = true;
        }
        BoneMatrices os{};
        for (size_t i = 0; i < g.size(); i++) os[i] = p.m.inverse[i] * g[i] * mp;
        parts.push_back({&p.m, os, aim_ > .5f && p.hasScopeFrame ? &owner->noGlass : &owner->mat, owner, mp});
        const std::string mine = p.type ? names::kPiece1Prefix : names::kPiece0Prefix;
        for (const Extra& x1 : owner->extras)
            if (x1.point.starts_with(mine)) {
                // outline of the sight and of the silencer
                const int b = p.m.bone(x1.point.c_str() + mine.size());
                BoneMatrices o1{};
                o1[0] = matrix(x1.local) * (b >= 0 ? g[size_t(b)] * mp : mp);
                parts.push_back({&x1.m, o1, &owner->mat, owner, o1[0]});
            }
        if (p.type == 0) {
            sight = mp;
            mSight = &p.m;
            gSight = g;
            if (const int st = p.m.bone("ScopeTarget"); inLens && p.hasScopeFrame && st >= 0) {
                const Matrix b = g[size_t(st)] * mp;
                ofLens = &p;
                mLens = {inHand[0], inHand[1], inHand[2], 0, inHand[4], inHand[5], inHand[6], 0, inHand[8], inHand[9], inHand[10], 0,
                    b[12], b[13], b[14], 1};
            }
        }
    }
    if (Package* s = item_->skinPack.get()) {
        if (match.mvp && !s->fx.mvp) s->fx.tCrown = 0;
        s->fx.mvp = match.mvp;
        s->fx.sight = aim_ > .5f;
        if (const int o = model(1).bone("Dynamic_Anchor"); o >= 0) hang(dtFx_, ga[size_t(o)], worldA, s->fx.hangs);
    }
    if (Package* s = item_->skinPack.get(); s && !noEffects)
        // the action that changed the form lit the old one
        s->fx.applyGlows(x, s->pin, item_->acting ? std::string() : action_, tAction_, shotAnim_, tShot_, match.total, 1 / std::max(.5f, num().shot.fireRate));
    if (item_->skinPack) item_->skinPack->fx.killed = match.total;
    if (item_->skinPack) item_->skinPack->fx.dress(item_->skinPack->mat.size(), item_->acting ? std::string() : action_, tAction_, shotAnim_, tShot_);
    if (ofLens) {
        BoneMatrices os{};
        os[0] = mLens;
        parts.clear();
        parts.push_back({&ofLens->scopeFrame, os, &owner->mat, owner, mLens});
    }
    if (const Package& p = package(1); unseen_ < 4 && !inLens) {
        BoneMatrices os{};
        for (Matrix& m : os) m = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, worldA[12], worldA[13], worldA[14], 1};
        const Piece* l = lens();
        if (const Model* m = unseen_ == 0 ? &p.mun.released[0].m : unseen_ == 1 ? &p.mun.bullet : unseen_ == 2 ? &p.mun.seg : l
            ? &l->scopeFrame : nullptr)
            parts.push_back({m, os, unseen_ < 3 ? &p.mat : &owner->mat, unseen_ < 3 ? &p : owner, worldA});
        unseen_++;
    }
    if (lies_ && others_.empty()) {
        // what waits for the hands beside the weapon, as the spare rounds, does not lie with it
        const Matrix back = rigidInverse(*lies_);
        const Vec3 half = sides_[0].half * 1.1f;
        std::erase_if(parts, [&](const Part& p) {
            if (p.m->names.size() != 1) return false;
            const Vec3 at = ::transformPoint(::transformPoint((p.m->smallest + p.m->largest) * .5f, p.os[0]), back);
            return std::abs(at.y) > half.y || std::abs(at.z) > half.z;
        });
    }
    if (gathers_) {
        std::map<const Package*, int> from;
        for (const Part& p : parts) {
            if (p.agent || !p.owner) continue;
            const Package& q = *p.owner;
            const auto [place, isNew] = from.try_emplace(&q, int(gathers_->mat.size()));
            if (isNew) {
                const int firstTex = int(gathers_->tex.size());
                for (MaterialCpu m : q.mat) {
                    if (m.color >= 0) m.color += firstTex;
                    gathers_->mat.push_back(m);
                }
                gathers_->tex.insert(gathers_->tex.end(), q.tex.begin(), q.tex.end());
            }
            if (p.os.empty()) continue;
            const Matrix& first = p.os[0];
            const float scale = std::max(.01f, std::sqrt(first[0] * first[0] + first[1] * first[1] + first[2] * first[2]));
            for (SkinPoint k : pointsOf(v.ctx(), *p.m, cell / scale)) {
                const int mat = q.fx.wears.empty() ? k.material : q.fx.wears[size_t(k.material)];
                if (mat < 0 || !q.mat[size_t(mat)].mode || (size_t(mat) < q.pin.size() && q.pin[size_t(mat)].exists && q.pin[size_t(mat)].blend > 1)) continue;
                const Matrix& w = p.os[k.bone[std::max_element(k.weight, k.weight + 4) - k.weight]];
                if (w[0] * w[0] + w[1] * w[1] + w[2] * w[2] < .01f) continue;  // a hidden piece
                k.p = ::transformPoint(k.p, w);
                k.size = cell;
                k.material = place->second + mat;
                k.bone[0] = 0;
                std::fill(k.weight, k.weight + 4, 0.f);
                k.weight[0] = 1;
                gathers_->points.push_back(k);
            }
        }
        return;
    }
    const auto swapOf = [](const Part& p) { return p.agent || p.owner->fx.wears.empty() ? nullptr : &p.owner->fx.wears; };
    const auto drawPart = [&](const Part& p, const int* priority) {
        pi_.originals.mark = p.agent || p.m == &model(0) ? Paints::kHands : Paints::kWeapon;
        pi_.draw(x, *p.m, p.os, *p.mat, p.agent ? p.agent->tex : p.owner->tex, p.agent ? p.agent->pin : p.owner->pin, p.root,
            priority != nullptr, swapOf(p), priority);
    };
    for (const Part& p : parts) drawPart(p, nullptr);
    // Effects of the skin or of the weapon. Each one is attached to a named bone or socket.
    const Particles::WhereIs where = [&](const std::string& request, Matrix& m) {
        std::string n = request;
        if (n == "MuzzlePoint_Silencer") {
            // the tip of the silencer is in its own model
            if (hasBarrel) {
                m = barrelPiece;
                return true;
            }
            n = "MuzzlePoint";
        }
        if (n.starts_with(names::kHandsPrefix)) {
            const int o = hands ? hands->model.bone(n.c_str() + std::strlen(names::kHandsPrefix)) : -1;
            if (o < 0 || size_t(o) >= handsPose_.now().size()) return false;
            m = handsPose_.now()[size_t(o)] * worldB;
            return true;
        }
        if (const size_t s = n.find('>'); s != n.npos && n.starts_with(names::kOtherPrefix)) {
            // attached to another weapon of the skin; without a slot, to the first one
            const size_t from = std::strlen(names::kOtherPrefix);
            const std::string slot = n.substr(from, s - from);
            for (size_t i = 0; i < others_.size(); i++)
                if (const Other& o = package(1).others[i]; slot.empty() || o.slot == slot) {
                    m = placeOn(o.m, o.points, others_[i].g, n.substr(s + 1)) * others_[i].world;
                    return true;
                }
            n = n.substr(s + 1);
        }
        if (const size_t s = n.find('>'); s != n.npos) {
            // attached to the sight or to the arms. An unknown name stays at the piece's root, as in Unreal
            const bool body = n[0] == 'c' && n[1] == 'o';
            if (!body && n[0] != 'm') return false;
            const Model* d = body ? &model(0) : mSight;
            if (!d) return false;
            const auto& g = body ? gb : gSight;
            const Matrix& w = body ? worldB : sight;
            const std::string only = n.substr(s + 1);
            m = w;
            if (only.empty() || only == "None") return true;
            if (const int o = d->bone(only.c_str()); o >= 0) {
                m = g[size_t(o)] * w;
                return true;
            }
            for (const Package* p : {&package(1), static_cast<const Package*>(item_->base.get())})
                for (const FxPoint& k : p->fx.points)
                    if (_stricmp(k.name.c_str(), n.c_str()) == 0)
                        if (const int o = d->bone(k.bone.c_str()); o >= 0) {
                            m = matrix(k.local) * g[size_t(o)] * w;
                            return true;
                        }
            return true;
        }
        const Model& a = model(1);
        if (n.empty() || n == "None") {
            m = worldA;
            return true;
        }
        if (const int o = a.bone(n.c_str()); o >= 0) {
            m = ga[size_t(o)] * worldA;
            return true;
        }
        for (const Package* p : {&package(1), static_cast<const Package*>(item_->base.get())})
            for (const FxPoint& k : p->fx.points)
                if (_stricmp(k.name.c_str(), n.c_str()) == 0)
                    if (const int o = a.bone(k.bone.c_str()); o >= 0) {
                        m = matrix(k.local) * ga[size_t(o)] * worldA;
                        return true;
                    }
        m = worldA;
        // socket whose bone the weapon lacks: in Unreal the whole piece applies (the laser that grows in the Solarstride
        // inspection)
        return true;
    };
    if (item_->skinPack) {
        WeaponEffects& e = item_->skinPack->fx;
        const int before = std::exchange(e.killsNow, match.total);
        const bool grew = before != e.killsNow && std::ranges::any_of(e.places, [&](const FxPlace& l) {
            const auto in = [&](int k) { return float(k) >= l.minError && float(k) < l.maxError; };
            return l.errorType == 3 && l.action == names::kAlways && in(before) != in(e.killsNow);
        });
        if (grew && !newFx_ && fx_.has(names::kAlways)) {
            fx_.turnOff(names::kAlways);
            effect(names::kAlways);
        }
    }
    if (newFx_) {
        smoking_ = false;
        smokes_ = 0;
        newFx_ = false;
        effect(names::kAlways);
        effect(names::kAimIdle);
        fxHands_ = nullptr;
    }
    // after they were placed once: an effect that finds no bone ends for good
    if ((!hands || handsPose_.holds(hands.get())) && hands.get() != std::exchange(fxHands_, hands.get())) {
        fx_.turnOff(names::kOfHands);
        if (hands) fx_.bind(hands, hands->fx, hands->pin, names::kOfHands, false, {});
    }
    // the variant changed: what stays on all the time belongs to the old one
    if (const int variant = item_->skinPack ? item_->skinPack->fx.isNew : 0; variant != std::exchange(fxVariant_, variant)
        && item_->skinPack && item_->skinPack->fx.varies())
        for (const char* n : {names::kAlways, names::kAimIdle, names::kSight})
            if (fx_.has(n)) {
                fx_.turnOff(n);
                effect(n);
            }
    for (const auto& [n, error] : requestedFx_) {
        if (n.starts_with(names::kShoot)) effect(n, error);
        else if (n.starts_with(names::kKill)) {
            const std::string k = std::to_string(killFx_);
            const auto turnsOn = [&](const std::string& q) {
                if (item_->skinPack)
                    for (const FxPlace& l : item_->skinPack->fx.places)
                        if (l.action == q + k || (killFx_ >= 6 && l.action == q + "6+")) {
                            effect(l.action == q + k ? q + k : q + "6+");
                            return true;
                        }
                return false;
            };
            // the swap brings the same sparks here as in the inspection
            if (n == names::kFinalKill && item_->skinPack && item_->skinPack->fx.varies()) effect(names::kInspect);
            if (n != names::kFinalKill || !turnsOn(names::kClose)) {
                effect(names::kKill);
                turnsOn(names::kKill);
            }
        } else if (n == names::kSightOpen) {
            effect(n);
            effect(names::kSight);
        } else if (n == names::kSightClose) {
            fx_.turnOff(names::kSightOpen);
            fx_.turnOff(names::kSight);
            effect(n);
        } else {
            if (num().knife.exists) fx_.destroy(names::kInspect);
            if (!actionFx_.empty() && !livesFx_.contains(actionFx_)) fx_.turnOff(actionFx_);
            // an attack or an inspection interrupts the previous ones; what the equip lit goes on
            for (auto i = livesFx_.begin(); i != livesFx_.end();)
                if (i->first == names::kEquip && n != names::kEquip) i++;
                else {
                    fx_.turnOff(i->first);
                    i = livesFx_.erase(i);
                }
            effect(n);
            actionFx_ = n;
            if (item_->skinPack)
                if (const auto l = item_->skinPack->lives.find(n); l != item_->skinPack->lives.end()) livesFx_[n] = l->second;
            finishedFx_ = false;
        }
    }
    requestedFx_.clear();
    for (auto i = livesFx_.begin(); i != livesFx_.end();)
        if ((i->second -= dtFx_) > 0) i++;
        else {
            fx_.turnOff(i->first);
            i = livesFx_.erase(i);
        }
    if (action_.empty() && !actionFx_.empty() && !livesFx_.contains(actionFx_)) {
        if (actionFx_ == names::kInspect || tShot_ < .1f) {
            fx_.turnOff(actionFx_);
            actionFx_.clear();
        } else if (!finishedFx_) {
            fx_.finishUp(actionFx_);
            finishedFx_ = true;
        }
    }
    // Barrel smoke: starts when the burst passes the weapon's limit and stays until some time after the last shot
    // (FXC_Gun_WhileEquipped_1P_Base).
    {
        auto finds = [](const std::shared_ptr<Package>& p) -> const FxPlace* {
            if (p)
                for (const FxPlace& l : p->fx.places)
                    if (l.action == names::kSmoke) return &l;
            return nullptr;
        };
        const FxPlace* s = finds(item_->skinPack);
        const std::shared_ptr<Package>& from = s ? item_->skinPack : item_->base;
        if (!s) s = finds(item_->base);
        if (s) {
            if (recoil_.currentBurst() > s->minError && tShot_ < std::max(.12f, s->maxError)) smokes_ = s->maxError;
            else smokes_ -= dtFx_;
            if ((smokes_ > 0) != smoking_) {
                smoking_ = !smoking_;
                if (smoking_) fx_.bind(from, from->fx, from->pin, names::kSmoke, false, {});
                else fx_.turnOff(names::kSmoke);
            }
        }
    }
    // The game changes state at the equip or reload time, before the animation ends; hidden effects return at that moment.
    const int fxState = (action_ == names::kEquip && tAction_ < num().equip ? 4 : reloading()
        && (reload().perBullet ? phase_ < 2 : tAction_ < reload().intro + reload().duration) ? 8 : action_ == names::kInspect ? 16
        : firing() ? 2 | (aim_ > .5f ? 512 : 128) : 1 | (aim_ > .5f ? 256 : 64)) | (aim_ > .5f ? 32 : 0);
    launchFlights(where, cam, cam1.fovH);
    fx_.step(dtFx_, fxState, where, eye);
    dtFx_ = 0;
    if (!inLens) fx_.warm(x, pi_.originals);
    // The transparent parts and the effects go in one queue.
    std::vector<Particles::Layer> layers;
    for (const Part& p : parts) {
        std::map<int, bool> levels;
        Painter::priorities(*p.m, *p.mat, p.agent ? p.agent->pin : p.owner->pin, swapOf(p), levels);
        const Vec3 away = ::transformPoint((p.m->smallest + p.m->largest) * .5f, p.root) - cam.eye;
        for (const auto& [level, bends] : levels)
            layers.push_back({level, std::sqrt(dot(away, away)), bends, [&drawPart, &p, priority = level] { drawPart(p, &priority); }});
    }
    std::stable_sort(layers.begin(), layers.end(), [](const auto& a, const auto& b) { return a.priority < b.priority; });
    pi_.originals.scene(inLens ? nullptr : v.copyScene());
    if (!inLens) {
        ID3D11ShaderResourceView *z = nullptr, *mk = nullptr;
        v.copyDepth(z, mk);
        pi_.originals.depth(z, mk);
    }
    // the ones of a knife are made for the view of the hands: on display they would cover it
    const bool bare = display_ && num().knife.exists;
    if (!noEffects && !inLens && !bare) fx_.draw(v, pi_.originals, cam, layers);
    else for (const Particles::Layer& l : layers) l.draw();
    pi_.originals.depth(nullptr, nullptr);
    if (ofLens)
        for (const auto& k : ofLens->traces)
            if (noScopeDot && k.l <= 24) continue;
            else if (const Paint& p = owner->pin[size_t(k.mat)]; p.exists && k.vs) {
                // reticle: the size comes from the game, for a 1080-line screen
                const float d[4] = {k.l / 1080 / v.aspect(), k.a / 1080, 0, 0};
                x->UpdateSubresource(cbTrace_.Get(), 0, nullptr, d, 0, 0);
                pi_.originals.bind(x, p, true);
                x->IASetInputLayout(nullptr);
                x->VSSetShader(k.vs.Get(), nullptr, 0);
                x->VSSetConstantBuffers(13, 1, cbTrace_.GetAddressOf());
                x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
                x->Draw(4, 0);
                x->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
                x->OMSetBlendState(nullptr, nullptr, ~0u);
                x->RSSetState(nullptr);
            }
    const int barrel = model(1).bone("Muzzle");
    constexpr float kFlash = .045f;
    const auto hasFlash = [&](const Package* p) {
        return p && std::any_of(p->fx.places.begin(), p->fx.places.end(), [](const FxPlace& l) {
            return l.action == names::kShoot;
        });
    };
    if (barrel >= 0 && !inLens && tShot_ < kFlash && !hasFlash(item_->skinPack.get()) && !hasFlash(item_->base.get())) {
        const Matrix mc = ga[size_t(barrel)] * worldA;
        const float data4[8] = {mc[12], mc[13], mc[14], (muted ? .05f : .16f) * (1 - aim_ * .4f), float(shots % 97) * 2.4f,
            1 - tShot_ / kFlash, 0, v.aspect()};
        std::memcpy(q.mark, data4, sizeof data4);
        pi_.climb(x, pi_.cb.Get(), &q, sizeof q);
        x->OMSetDepthStencilState(dsM_.Get(), 0);
        x->OMSetBlendState(blSum_.Get(), nullptr, ~0u);
        x->IASetInputLayout(nullptr);
        x->VSSetShader(vsC_.Get(), nullptr, 0);
        x->PSSetShader(psC_.Get(), nullptr, 0);
        x->Draw(6, 0);
        x->OMSetBlendState(nullptr, nullptr, ~0u);
    }
}

// Pose and place of the other weapons of a melee skin, attached to a socket of the arms.
void Weapon::poseOthers(float dt, const std::vector<Matrix>& arms, const std::vector<Matrix>& weapon, const Matrix& worldB) {
    const auto& others = package(1).others;
    const bool isNew = ofOthers_ != &package(1) || others_.size() != others.size();
    if (isNew) others_.assign(others.size(), {});
    ofOthers_ = &package(1);
    for (size_t i = 0; i < others.size(); i++) {
        const Other& o = others[i];
        OtherState& s = others_[i];
        std::vector<Bone> r = o.m.base;
        const auto still = o.anims.find(names::kIdle);
        if (still != o.anims.end()) {
            if (still->second.additive) add(o.m, r, &still->second, tStep_, true, 1);
            else r = sample(still->second, tStep_, true);
        }
        const std::string acts = actionStep(o.anims);
        if (const auto a = o.anims.find(acts); !action_.empty() && a != o.anims.end()) {
            const Anim& n = a->second;
            const float t = inLoop(n, tAction_), k = std::min(n.enters <= 0 ? 1.f : std::clamp(tAction_ / n.enters, 0.f, 1.f),
                n.left(t, .05f));
            if (n.additive) add(o.m, r, &n, t, false, k);
            else {
                const auto q = sample(n, t, false);
                for (size_t b = 0; b < r.size(); b++) r[b] = mix(r[b], q[b], k);
            }
        }
        // the action changed: it starts from the pose on screen, except on equip and on swings that cut straight in
        const auto swing = o.anims.find(acts);
        const bool cuts = num().knife.exists && swing != o.anims.end() && swing->second.enters <= 0;
        if (!s.pose.empty() && (s.action != action_ || tAction_ < s.t)) {
            s.splice.dif.clear();
            if (!equipping() && !cuts && s.action != names::kInspect) {
                s.splice.t = 0;
                s.splice.dur = kSplice;
                for (size_t b = 0; b < r.size(); b++)
                    s.splice.dif.push_back({normal(s.pose[b].r * inverse(r[b].r)), s.pose[b].t - r[b].t, s.pose[b].s - r[b].s});
            }
        }
        s.action = action_;
        s.t = tAction_;
        spliced(s.splice, r);
        s.splice.t += dt;
        s.pose = r;
        s.g = globals(o.m, r);
        if (o.follows)
            for (size_t b = 0; b < s.g.size(); b++)
                if (const int k = model(1).bone(o.m.names[b].c_str()); k >= 0) s.g[b] = weapon[size_t(k)];
        Matrix p = arms[size_t(std::max(0, model(0).bone("L_Hand")))];
        if (const int k = model(0).bone(o.point.c_str()); k >= 0) p = arms[size_t(k)];
        else
            for (const FxPoint& k2 : item_->base->fx.points)
                if (_stricmp(k2.name.c_str(), (names::kBodyPrefix + o.point).c_str()) == 0)
                    if (const int b = model(0).bone(k2.bone.c_str()); b >= 0) p = matrix(k2.local) * arms[size_t(b)];
        // with the socket's scale (SnapToTarget): the animations shrink it to hide this weapon
        s.world = matrix(o.local) * p * worldB;
    }
}
