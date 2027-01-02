#include "app/drills/drill_editor.h"
#include "game/ui/language.h"
#include "game/settings/keys.h"
#include <algorithm>
#include <cmath>
#include <windows.h>

namespace {
    constexpr float kFar = 20000;

    float flat(const Vec3& a, const Vec3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
    float away(const Vec3& v) { return std::sqrt(dot(v, v)); }
    float yawTo(const Vec3& from, const Vec3& to) { return std::atan2(to.y - from.y, to.x - from.x); }
}

// The floor under what is pointed at. Against a wall, the floor next to it.
DrillEditor::Aim DrillEditor::look(const Vec3& dir, const World& world) const {
    Aim a;
    const RayHit hit = world.raycast(eye, eye + dir * kFar);
    const float until = hit.found ? hit.t * kFar : kFar;
    float nearest = until + 60;
    for (size_t i = 0; i < plan.spots.size(); i++) {
        const DrillSpot& s = plan.spots[i];
        const float t = capsuleRadius(eye, dir, s.pos + Vec3{0, 0, 30}, s.pos + Vec3{0, 0, s.crouched ? 125.f : 165.f}, 34);
        if (t >= 0 && t < nearest) nearest = t, a.spot = int(i);
    }
    if (!hit.found) return a;
    a.at = eye + dir * until;
    const Vec3 n = dot(hit.n, dir) > 0 ? hit.n * -1 : hit.n;
    Vec3 p = a.at + (n.z < .7f ? Vec3{n.x, n.y, 0} * 46 : Vec3{});
    for (int k = 0; k < 5; k++) {
        const RayHit floor = world.raycast(p + Vec3{0, 0, 30}, p - Vec3{0, 0, 1500}, true);
        if (!floor.found) return a;
        a.found = true;
        a.ground = {p.x, p.y, p.z + 30 - 1530 * floor.t};
        // what is lower than a step does not count
        const GroundContact c = world.deeper(a.ground + Vec3{0, 0, 46}, 42, 150);
        if (c.background <= 1) {
            a.fits = true;
            return a;
        }
        if (world.deeper(a.ground + Vec3{0, 0, 46}, 42, 110).background <= 1) {
            a.fits = a.low = true;
            return a;
        }
        p = a.ground + Vec3{c.n.x, c.n.y, 0} * (c.background + 1);
    }
    return a;
}

int DrillEditor::stepAt(const Vec3& ground) const {
    if (!plan.defense || selected_ < 0 || size_t(selected_) >= plan.spots.size()) return -1;
    const std::vector<Vec3>& path = plan.spots[size_t(selected_)].path;
    for (size_t i = 0; i < path.size(); i++)
        if (away(path[i] - ground) < kRing * 1.3f) return int(i);
    return -1;
}

// Whether each path can be walked: one of those that changed per frame.
void DrillEditor::checkPaths(const World& world) {
    paths_.resize(plan.spots.size());
    rehearsal.watched.resize(plan.spots.size());
    const auto same = [](const Vec3& a, const Vec3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
    for (size_t i = 0; i < paths_.size(); i++) {
        const DrillSpot &s = plan.spots[i], &q = paths_[i].as;
        const bool walked = same(s.pos, q.pos) && s.way == q.way && std::equal(s.path.begin(), s.path.end(), q.path.begin(), q.path.end(), same);
        if (walked && s.yaw == q.yaw && same(plan.start, paths_[i].start)) continue;
        rehearsal.watched[i] = watched(s, plan.start, world);
        paths_[i] = {s, plan.start, walked ? paths_[i].blocked : blockedAt(s, world, map)};
        return;
    }
}

void DrillEditor::remember() {
    constexpr size_t kMost = 200;
    past_.push_back(plan);
    if (past_.size() > kMost) past_.erase(past_.begin());
}

void DrillEditor::undo() {
    if (past_.empty()) return;
    plan.spots = std::move(past_.back().spots);
    plan.start = past_.back().start;
    plan.spike = past_.back().spike;
    plan.yaw = past_.back().yaw;
    past_.pop_back();
    if (!chosen()) selected_ = -1;
    save();
}

bool DrillEditor::onSite(const Vec3& ground) const {
    return sites && std::any_of(sites->begin(), sites->end(), [&](const BombSite& s) { return s.holds(ground); });
}

void DrillEditor::update(const Input& in, const World& world) {
    sinceRefused_ += in.dt;
    const Vec3 dir{std::cos(in.yaw) * std::cos(in.pitch), std::sin(in.yaw) * std::cos(in.pitch), std::sin(in.pitch)};
    const Vec3 right{-std::sin(in.yaw), std::cos(in.yaw), 0};
    Vec3 wish = dir * in.forward + right * in.side + Vec3{0, 0, in.up};
    if (const float n = std::sqrt(dot(wish, wish)); n > 1) wish = wish * (1 / n);
    speed_ = speed_ + (wish * (in.fast ? 2600.f : 1000.f) - speed_) * (1 - std::exp(-in.dt * 12));
    eye = eye + speed_ * in.dt;

    std::array<bool, 260> down{};
    for (int k : {VK_LBUTTON, VK_RBUTTON, kWheelUp, kWheelDown, int('C'), int('E'), int('Q'), int('X'), int('Z'), int('P'), int('F'), int('G'), VK_DELETE})
        down[size_t(k)] = in.isDown(k);
    const auto pressed = [&](int k) { return down[size_t(k)] && !wasDown_[size_t(k)]; };
    aim_ = look(dir, world);

    if (pressed('F')) rehearsal.playing = !rehearsal.playing;
    if (pressed('Z') && drag_ == Drag::None) undo();
    if (pressed(VK_LBUTTON) && drag_ == Drag::None) {
        moved_ = false;
        if (aim_.spot >= 0) {
            selected_ = aim_.spot;
            grabbed_ = aim_.ground;
            drag_ = Drag::Move;
        } else if (aim_.found && stepAt(aim_.ground) >= 0) {
            step_ = stepAt(aim_.ground);
            grabbed_ = aim_.ground;
            drag_ = Drag::Step;
        } else if (aim_.fits && plan.spots.size() < size_t(DrillPlan::kMostSpots)) {
            remember();
            DrillSpot s;
            // looks at who puts it there, with the weapon of the last one
            s.gun = chosen() ? chosen()->gun : plan.spots.empty() ? s.gun : plan.spots.back().gun;
            s.pos = aim_.ground;
            s.yaw = yawTo(s.pos, eye);
            s.crouched = aim_.low;
            plan.spots.push_back(s);
            selected_ = int(plan.spots.size()) - 1;
            drag_ = Drag::New;
        } else selected_ = -1;
    }
    if (pressed(VK_RBUTTON) && drag_ == Drag::None && chosen() && aim_.found) {
        remember();
        drag_ = Drag::Look;
    }
    if (DrillSpot* s = chosen()) {
        constexpr float kTurns = 70, kMoves = 35;  // cm from where the button went down
        if (drag_ == Drag::New && down[VK_LBUTTON] && aim_.found && flat(aim_.at, s->pos) > kTurns) s->yaw = yawTo(s->pos, aim_.at);
        if (drag_ == Drag::Look && down[VK_RBUTTON] && aim_.found && flat(aim_.at, s->looksFrom()) > 20) s->yaw = yawTo(s->looksFrom(), aim_.at);
        if (drag_ == Drag::Move && down[VK_LBUTTON] && aim_.fits && (moved_ || flat(aim_.ground, grabbed_) > kMoves)) {
            if (!std::exchange(moved_, true)) remember();
            s->pos = aim_.ground;
            s->crouched |= aim_.low;
        }
        if (drag_ == Drag::Step && down[VK_LBUTTON] && aim_.fits && !aim_.low && (moved_ || flat(aim_.ground, grabbed_) > 10)) {
            if (!std::exchange(moved_, true)) remember();
            s->path[size_t(step_)] = aim_.ground;
        }
    }
    if ((drag_ == Drag::Look && !down[VK_RBUTTON]) || ((drag_ == Drag::New || drag_ == Drag::Move || drag_ == Drag::Step) && !down[VK_LBUTTON])) {
        if ((drag_ != Drag::Move && drag_ != Drag::Step) || moved_) save();
        drag_ = Drag::None;
    }
    if (drag_ == Drag::None) {
        const auto change = [&](auto&& what) {
            remember();
            what();
            save();
        };
        if (DrillSpot* s = chosen()) {
            if (const int turns = int(pressed(kWheelUp)) - int(pressed(kWheelDown)))
                change([&] { s->gun = (s->gun + 1 + turns + kBotGuns + 1) % (kBotGuns + 1) - 1; });
            if (pressed('C')) change([&] { s->crouched = !s->crouched; });
            constexpr int kPathWays = kOpenWays - 1;
            if (pressed('Q') && (s->opens || !s->path.empty())) change([&] { s->way = OpenWay((int(s->way) + 1) % (plan.defense ? kPathWays : kOpenWays)); });
            if (pressed('E') && plan.defense) {
                // on a point of the path, takes it out; anywhere else, one more
                if (const int at = aim_.found ? stepAt(aim_.ground) : -1; at >= 0) change([&] { s->path.erase(s->path.begin() + at); });
                else if (const Vec3 from = s->looksFrom(); aim_.fits && !aim_.low && flat(aim_.ground, from) > 45 && s->path.size() < size_t(DrillPlan::kMostSteps))
                    change([&] {
                        s->path.push_back(aim_.ground);
                        // to where the player holds, if it can be seen from there
                        const Vec3 eyes{0, 0, 165};
                        s->yaw = world.raycast(aim_.ground + eyes, plan.start + eyes).found ? yawTo(from, aim_.ground) : yawTo(aim_.ground, plan.start);
                    });
            } else if (pressed('E')) {
                const bool there = aim_.spot != selected_ && aim_.fits && flat(aim_.ground, s->pos) > 45;
                if (there) change([&] { s->opens = aim_.ground; });
                else if (s->opens && (aim_.spot == selected_ || aim_.found)) change([&] { s->opens.reset(); });
            }
            if (pressed('X') || pressed(VK_DELETE)) change([&] {
                plan.spots.erase(plan.spots.begin() + selected_);
                selected_ = -1;
            });
        }
        if (pressed('G') && aim_.found) {
            constexpr float kOnIt = 60;
            if (plan.spike && flat(aim_.ground, plan.spike->pos) < kOnIt) change([&] { plan.spike.reset(); });
            else if (!sites) refuse(tr("STILL READING THE BOMB SITES"));
            else if (sites->empty()) refuse(tr("THIS MAP HAS NO BOMB SITE"));
            else if (!onSite(aim_.ground)) refuse(tr("THE SPIKE ONLY GOES ON A BOMB SITE"));
            else if (!aim_.fits) refuse(tr("NO ROOM TO PLANT IT THERE"));
            else change([&] { plan.spike = SpikeSpot{aim_.ground, in.yaw, plan.spike ? plan.spike->seconds : Spike::kFuse}; });
        }
        if (pressed('P') && aim_.fits && !aim_.low) change([&] {
            plan.start = aim_.ground;
            plan.yaw = in.yaw;
        });
    }
    wasDown_ = down;
    if (plan.defense && drag_ == Drag::None) checkPaths(world);

    // Whether each mark is behind something: a few searches per frame. The start of the player is the last one.
    const size_t marks = plan.spots.size() + 1;
    shown_.resize(marks, 1);
    inSight_.resize(marks, 1);
    for (int k = 0; k < 3; k++) {
        next_ = (next_ + 1) % marks;
        const Vec3 at = (next_ + 1 == marks ? plan.start : plan.spots[next_].pos) + Vec3{0, 0, 60};
        inSight_[next_] = !world.raycast(eye, at).found;
    }
    for (size_t i = 0; i < marks; i++) shown_[i] += ((inSight_[i] ? 1.f : .3f) - shown_[i]) * (1 - std::exp(-in.dt * 10));
}
