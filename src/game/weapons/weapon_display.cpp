// The weapon on display, as the Collection shows it: turned to be seen from the side, whatever way its file has it.
#include "game/weapons/weapon_internal.h"

void Weapon::display(Renderer& v, const Camera& cam, const Light& light, const Vec3& air, const Vec3& sun, const Display& d, float dt,
    float sunVisible) {
    if (!item_) return;
    if (!action_.empty()) {
        // it was born being drawn
        cut(true);
        for (Splice& e : splice_) e.clear();
        requestedFx_.clear();
        actionFx_.clear();
        shownBullets_ = 99;
        shownMagazine_ = true;
    }
    shownHold_ = false;  // the spare magazine waits out of the view of the hands
    tStep_ += dt;
    tRest_ += dt;
    tIdle_ += dt;
    dtFx_ = dt;
    run(dt);
    if (item_->skinPack) item_->skinPack->fx.walk(dt);
    display_ = &d;
    draw(v, cam, light, air, sunVisible, sun);
    display_ = nullptr;
}

void Weapon::lay(Renderer& v, const Camera& cam, const Light& light, const Vec3& air, float sunVisible, const Vec3& sun, const Matrix& at, float dt) {
    lies_ = &at;
    display(v, cam, light, air, sun, {}, dt, sunVisible);
    lies_ = nullptr;
}

Weapon::Look Weapon::surface(Renderer& v, const Matrix& at) {
    Look r;
    gathers_ = &r;
    lay(v, {}, {}, {}, 1, {0, 0, 1}, at, 0);
    gathers_ = nullptr;
    return r;
}

// The longest side goes across the screen, with the muzzle or the tip to the left as in the pictures of the game, and the second one up.
Weapon::SideView Weapon::sideOf(const Model& m, const std::vector<Matrix>& g, int muzzle, const std::vector<OnIt>& onIt) {
    float low[3]{1e9f, 1e9f, 1e9f}, high[3]{-1e9f, -1e9f, -1e9f};
    // a chain hangs out of the picture: only what it holds is framed
    const auto sizeOf = [&](size_t b) {
        const Vec3 d = m.boxes[b].second - m.boxes[b].first;
        return std::max({d.x, d.y, d.z});
    };
    float largest = 0;
    for (size_t b = 0; b < m.boxes.size(); b++) largest = std::max(largest, sizeOf(b));
    bool hangs = false;
    const auto add = [&](const std::pair<Vec3, Vec3>& box, const Matrix& w) {
        const auto& [least, most] = box;
        for (int k = 0; k < 8; k++) {
            const Vec3 p = ::transformPoint({k & 1 ? most.x : least.x, k & 2 ? most.y : least.y, k & 4 ? most.z : least.z}, w);
            const float at[3]{p.x, p.y, p.z};
            for (int e = 0; e < 3; e++) {
                low[e] = std::min(low[e], at[e]);
                high[e] = std::max(high[e], at[e]);
            }
        }
    };
    const auto isEmpty = [](const std::pair<Vec3, Vec3>& box) { return box.first.x > box.second.x; };  // a bone without vertices
    for (size_t b = 0; b < g.size() && b < m.boxes.size(); b++) {
        const Matrix w = m.inverse[b] * g[b];
        if (isEmpty(m.boxes[b]) || w[0] * w[0] + w[1] * w[1] + w[2] * w[2] < .01f) continue;  // or hidden
        if (m.names[b].starts_with("Chain") && sizeOf(b) < largest) {
            hangs = true;
            continue;
        }
        add(m.boxes[b], w);
    }
    for (const OnIt& o : onIt)
        for (size_t b = 0; b < o.g.size() && b < o.m->boxes.size(); b++)
            if (!isEmpty(o.m->boxes[b])) add(o.m->boxes[b], o.m->inverse[b] * o.g[b]);
    size_t order[3]{0, 1, 2};
    std::sort(order, order + 3, [&](size_t a, size_t b) { return high[a] - low[a] > high[b] - low[b]; });
    const auto [across, up, away] = order;
    // the hand holds a knife at the origin, and the muzzle of a gun is its far end
    const float middle = (low[across] + high[across]) / 2, tip = muzzle < 0 ? middle : g[size_t(muzzle)][12 + across] - middle;
    Matrix t{};
    t[across * 4 + 1] = tip > 0 ? -1.f : 1.f;
    t[up * 4 + 2] = 1;
    const bool even = (across + 1) % 3 == up;  // the third side goes where nothing is mirrored
    t[away * 4] = (even ? 1.f : -1.f) * t[across * 4 + 1];
    t[15] = 1;
    for (size_t e = 0; e < 3; e++)
        for (size_t c = 0; c < 3; c++) t[12 + c] -= (low[e] + high[e]) / 2 * t[e * 4 + c];
    const float room = hangs ? 1.5f : 1;
    return {t, {(high[away] - low[away]) / 2, (high[across] - low[across]) / 2 * room, (high[up] - low[up]) / 2 * room}};
}

// Those of a pair go one under the other.
void Weapon::seeSide(const std::vector<Matrix>& ga) {
    seenOf_ = &package(1);
    std::vector<OnIt> onIt;
    const Package* owner = nullptr;
    for (const Piece& p : pieces(owner)) {
        const int o = model(1).bone(p.bone.c_str());
        if (o < 0) continue;
        OnIt& one = onIt.emplace_back(OnIt{&p.m, globals(p.m, aimPose(p, false))});
        for (Matrix& g : one.g) g = g * Matrix{p.scale, 0, 0, 0, 0, p.scale, 0, 0, 0, 0, p.scale, 0, 0, 0, 0, 1} * ga[size_t(o)];
    }
    sides_ = {sideOf(model(1), ga, num().knife.exists ? -1 : model(1).bone("Muzzle"), onIt)};
    for (size_t i = 0; i < others_.size(); i++) sides_.push_back(sideOf(package(1).others[i].m, others_[i].g, -1));
    // much smaller than the first, it is a piece the hands put away, such as the shrunken staff: it is not shown
    for (size_t i = 1; i < sides_.size(); i++)
        if (sides_[i].half.y < sides_[0].half.y * .4f) sides_[i] = {};
    seen_ = {};
    float tall = 0;
    int shown = 0;
    for (const SideView& s : sides_) {
        if (s.half.y <= 0) continue;
        shown++;
        seen_ = {std::max(seen_.x, s.half.x), std::max(seen_.y, s.half.y), 0};
        tall += 2 * s.half.z;
    }
    const float gap = seen_.y * .12f;
    seen_.z = (tall + gap * float(shown - 1)) / 2;
    float top = seen_.z;
    for (SideView& s : sides_) {
        if (s.half.y <= 0) continue;
        s.turned[14] += top - s.half.z;
        top -= 2 * s.half.z + gap;
    }
}

Matrix Weapon::onDisplay(const Camera& cam, float aspect) const {
    if (lies_) return *lies_;
    const Display& d = *display_;
    const float y = std::tan(cam.fovH * kRad / 2) * 9 / 16, x = y * aspect, away = std::max(seen_.y / (d.wide * x), seen_.z / (d.tall * y)) + seen_.x;
    const float ct = std::cos(d.turn), st = std::sin(d.turn), cl = std::cos(d.lift), sl = std::sin(d.lift);
    const Vec3 at = cam.eye + Vec3{away, d.x * x * away, d.y * y * away};
    return Matrix{ct, st, 0, 0, -st, ct, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1} * Matrix{cl, 0, sl, 0, 0, 1, 0, 0, -sl, 0, cl, 0, at.x, at.y, at.z, 1};
}
