#include "app/bot_orders.h"
#include <cmath>

bool BotOrders::give(size_t which, Bot& b, const ModHost::Order* o, const Ways* ways, const World& world) {
    b.watches.reset();
    b.faces.reset();
    b.pinned.reset();
    b.holdsFire = b.sprays = false;
    b.pace = 1;
    const bool had = b.ordered;
    b.ordered = o != nullptr;
    if (!o) {
        all_.erase(which);
        return true;
    }
    One& one = all_[which];
    const auto before = had ? one.order.go : std::nullopt;
    one.order = *o;
    b.watches = o->look;
    b.holdsFire = o->fire == o->Never;
    b.sprays = o->fire == o->Always;
    b.pace = o->speed;
    if (!o->go) return true;
    // asked again for the same place, as in every frame, it goes on along the same way
    constexpr float kSame = 30, kMost = 30000;
    if (const Vec3 d = before ? *before - *o->go : Vec3{1e6f, 0, 0}; dot(d, d) < kSame * kSame) return true;
    std::vector<Vec3> path = ways ? ways->walk(world, b.j.pos, *o->go, kMost) : std::vector<Vec3>{};
    const Vec3 d = *o->go - b.j.pos;
    if (one.run.begin(std::move(path), std::atan2(d.y, d.x))) return true;
    b.ordered = false;
    all_.erase(which);
    return false;
}

void BotOrders::follow(size_t which, Bot& b, Command& c, float dt) {
    const auto i = all_.find(which);
    if (i == all_.end()) return;
    One& one = i->second;
    const ModHost::Order& o = one.order;
    if (o.at) b.pinned = o.at;
    else if (o.go) {
        c = one.run.move(b, dt);
        if (!one.run.there()) b.faces = one.run.faces(b.j.pos);
    } else if (o.still) c.forward = o.forward, c.side = o.side;
    c.yaw = b.yaw;
    c.crouch |= o.crouch;
    c.walk |= o.walk;
    c.jump |= o.jump;
}

bool BotOrders::arrived(size_t which, const Bot& b) const {
    const auto i = all_.find(which);
    if (!b.ordered || i == all_.end() || !i->second.order.go) return false;
    // somebody may be standing right there
    constexpr float kNear = 100;
    const Vec3 d = *i->second.order.go - b.j.pos;
    return dot(d, d) < kNear * kNear || (i->second.run.there() && !i->second.run.stuck());
}
