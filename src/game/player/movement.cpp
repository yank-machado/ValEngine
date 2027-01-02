#include "game/player/movement.h"
#include <algorithm>
#include <cmath>

constexpr float kWalkable = 0.7f;  // maximum slope one can stand on
constexpr float kSlack = 0.02f;
constexpr float kSteepest = 1.02f;  // climb for each uu walked on that slope

float horizontalSpeed(const Player& j) { return std::hypot(j.vel.x, j.vel.y); }

// Curve segment between two points with slopes, as in the game's curves.
static float curve(float t, float t0, float v0, float s0, float t1, float v1, float s1) {
    const float d = t1 - t0, u = std::clamp((t - t0) / d, 0.0f, 1.0f), u2 = u * u, u3 = u2 * u;
    return (2 * u3 - 3 * u2 + 1) * v0 + (u3 - 2 * u2 + u) * d * s0 + (3 * u2 - 2 * u3) * v1 + (u3 - u2) * d * s1;
}

float landingSlowdown(float t) {
    const float u = t / 0.5f;
    if (u >= 1 || u <= 0.03f) return 1;
    return u < 0.1f ? curve(u, 0.03f, 1, -1.6143f, 0.1f, 0.5f, 0) : u < 0.5f ? 0.5f : curve(u, 0.5f, 0.5f, 0, 1, 1, 2.1377f);
}

float tagSlowdown(Tag tag, float t) {
    struct Kind { float lasts, speed, out, in; };
    static constexpr Kind kinds[] = {{0.75f, 0.275f, 0, 1.4396f}, {0.5f, 0.7f, 0.05695f, 0.77251f}, {0.35f, 0.75f, 0, 0.63454f}};
    const Kind& k = kinds[size_t(tag)];
    const float u = t / k.lasts;
    return u >= 1 ? 1 : curve(u, 0, k.speed, k.out, 1, 1, k.in);
}

float tagged(const Player& j) {
    float least = 1;
    for (size_t k = 0; k < j.tTagged.size(); k++) least = std::min(least, tagSlowdown(Tag(k), j.tTagged[k]));
    return 1 - least;
}

static bool free(const Vec3& p, float radius, float height, const World& m) {
    return m.deeper(p, radius, height).background <= kSlack * 2;
}

struct Contacts {
    bool ground = false, ceiling = false, wall = false;
    float groundZ = -1e30f;
};

// Landing on an edge, as the game's own code does it (IsValidLandingSpot and ComputeFloorDist): what is barely touched at the side
// of the body does not hold it, and whoever falls onto an edge higher than the feet is taken up to it, standing or crouched.
constexpr float kBarely = 0.15f;
constexpr float kStepUp = 45;  // MaxStepHeight: no edge higher than this above the feet
constexpr float kHolds = 0.7f;  // of the radius: how far from an edge the round base still stands on it; taking the body there is ours
static float pulledUp(float radius, float height) { return std::min(kStepUp, .9f * (height * .5f - radius)); }

// An edge with the wall going on right above it, as where two pieces of a wall meet: nothing to stand on.
static bool insideWall(const GroundContact& t, const Vec3& body, const World& world) {
    const Vec3 in{t.point.x - body.x, t.point.y - body.y, 0};
    const float away = std::hypot(in.x, in.y);
    if (away < 1) return false;
    const Vec3 above = t.point + Vec3{0, 0, 2}, way = in * (1 / away);
    return world.raycast(above - way * 2, above + way * 2, true).found;
}

// Pushes the capsule out of the geometry and removes the velocity against each surface.
static Contacts detach(Player& j, float radius, float stair, const World& world) {
    Contacts c;
    for (int i = 0; i < 8; i++) {
        const GroundContact t = world.deeper(j.pos, radius, j.height);
        if (!t.found || t.background <= kSlack * .5f) break;
        const bool edge = t.faceZ >= kWalkable && t.n.z > 0 && t.n.z < t.faceZ - 0.05f, seam = edge && insideWall(t, j.pos, world);
        const float sideways = std::hypot(t.point.x - j.pos.x, t.point.y - j.pos.y);
        // Whoever falls onto an edge ends up on top of it at once; the camera gets there gradually.
        if (const float up = t.point.z - j.pos.z; !j.onGround && edge && !seam && j.vel.z <= 0 && t.n.z < kWalkable
            && sideways < radius - kBarely && up <= pulledUp(radius, j.height)) {
            const float in = std::max(0.f, 1 - radius * kHolds / sideways);
            const Vec3 top{j.pos.x + (t.point.x - j.pos.x) * in, j.pos.y + (t.point.y - j.pos.y) * in, t.point.z + kSlack};
            if (free(top, radius, j.height, world)) {
                j.smooth = std::clamp(j.smooth - (top.z - j.pos.z), -stair, stair);
                j.pos = top;
                j.vel.z = 0;
                c.ground = true;
                c.groundZ = std::max(c.groundZ, t.point.z);
                continue;
            }
        }
        // Edge of a low floor: whoever walks climbs it in an arc, without losing speed.
        if (j.onGround && !seam && t.faceZ >= kWalkable && t.n.z > 0.001f && t.n.z < kWalkable && t.point.z - j.groundZ <= stair) {
            const float dist = radius - t.background, h2 = dist * dist * (1 - t.n.z * t.n.z);
            j.pos.z += std::sqrt(std::max(0.0f, radius * radius - h2)) - dist * t.n.z;
            c.ground = true;
            c.groundZ = std::max(c.groundZ, t.point.z);
            if (j.vel.z < 0) j.vel.z = 0;
            continue;
        }
        // In the air, the edge of a floor higher than what the jump reaches is a wall: the base of the body counts as flat.
        if (!j.onGround && edge
            && (t.point.z > j.pos.z + pulledUp(radius, j.height) || seam)) {
            const float h = std::sqrt(std::max(0.0f, 1 - t.n.z * t.n.z));
            if (h > 0.05f) {
                const Vec3 n{t.n.x / h, t.n.y / h, 0};
                j.pos = j.pos + n * std::max(kSlack, radius - (radius - t.background) * h);
                const float d = dot(j.vel, n);
                if (d < 0) {
                    j.vel = j.vel - n * d;
                    c.wall = true;
                }
                continue;
            }
        }
        if (t.n.z > 0 && t.faceZ >= kWalkable && !seam && (j.onGround || sideways < radius - kBarely)) {
            c.ground = true;
            c.groundZ = std::max(c.groundZ, t.point.z);
        }
        if (t.n.z >= kWalkable) {
            // no sliding on the slope
            j.pos.z += t.background / t.n.z;
            if (j.vel.z < 0) j.vel.z = 0;
            continue;
        }
        j.pos = j.pos + t.n * t.background;
        Vec3 n = t.n;
        if (n.z < -kWalkable) {
            c.ceiling = true;
            if (j.vel.z > 0) j.vel.z = 0;
            continue;
        }
        if (j.onGround) {
            // a wall does not lift whoever walks
            const float h = std::hypot(n.x, n.y);
            if (h > 1e-4f) n = {n.x / h, n.y / h, 0};
        }
        const float d = dot(j.vel, n);
        if (d < 0) {
            j.vel = j.vel - n * d;
            c.wall = true;
        }
    }
    return c;
}

// Descends until it touches, at most "dist". Returns true if it found a floor.
static bool descend(Player& j, float dist, float radius, float stair, const World& world, float& groundZ) {
    const float z0 = j.pos.z;
    const Vec3 v = j.vel;
    for (float d = 0; d < dist;) {
        const float p = std::min(4.0f, dist - d);
        d += p;
        j.pos.z -= p;
        const Contacts c = detach(j, radius, stair, world);
        if (c.ground) {
            groundZ = c.groundZ;
            j.vel = v;
            return true;
        }
    }
    j.pos.z = z0;
    j.vel = v;
    return false;
}

static void moveHorizontal(Player& j, float dt, const MovementSettings& a, const World& world) {
    const Player ini = j;
    const float dx = j.vel.x * dt, dy = j.vel.y * dt;
    j.pos.x += dx;
    j.pos.y += dy;
    const Contacts c = detach(j, a.radius, a.stair, world);
    if (c.ground) j.groundZ = std::max(j.groundZ, c.groundZ);
    j.wall = c.wall ? Vec3{j.vel.x - ini.vel.x, j.vel.y - ini.vel.y, 0} : Vec3{};
    if (!c.wall || !ini.onGround) return;
    Player s = ini;
    s.pos.z += a.stair;  // tries to climb the step
    if (!free(s.pos, a.radius, s.height, world)) return;
    s.pos.x += dx;
    s.pos.y += dy;
    if (!free(s.pos, a.radius, s.height, world)) detach(s, a.radius, a.stair, world);
    float z = 0;
    if (!descend(s, a.stair + 1, a.radius, a.stair, world, z) || z - ini.groundZ > a.stair) return;
    auto dist = [&](const Player& q) { return std::hypot(q.pos.x - ini.pos.x, q.pos.y - ini.pos.y); };
    if (dist(s) > dist(j) + 0.01f) {
        s.groundZ = z;
        s.vel.z = ini.vel.z;
        s.wall = {};
        j = s;
    }
}

// Capsule against capsule: characters do not go through each other. The one walking is the one displaced; standing on top is
// possible. Returns true if supported.
static bool againstBodies(Player& j, const MovementSettings& a, const World& world, const std::vector<OtherBody>& bodies) {
    bool support = false;
    const float joined = a.radius * 2;
    for (const OtherBody& o : bodies) {
        if (j.pos.z >= o.pos.z + o.height || o.pos.z >= j.pos.z + j.height) continue;
        // height between the centers of the ends that touch
        const float above = j.pos.z + joined - (o.pos.z + o.height), below = o.pos.z + joined - (j.pos.z + j.height),
            dz = above > 0 ? above : below > 0 ? -below : 0;
        float dx = j.pos.x - o.pos.x, dy = j.pos.y - o.pos.y, d = std::hypot(dx, dy);
        const float nearby = std::sqrt(std::max(0.0f, joined * joined - dz * dz));
        if (d >= nearby) continue;
        if (dz >= joined * kWalkable) {
            j.pos.z += std::sqrt(joined * joined - d * d) - dz;
            if (j.vel.z < 0) j.vel.z = 0;
            support = true;
            continue;
        }
        if (d < 1e-3f) {
            dx = 1;
            dy = 0;
            d = 1;
        }
        dx /= d;
        dy /= d;
        j.pos.x = o.pos.x + dx * nearby;
        j.pos.y = o.pos.y + dy * nearby;
        if (const float v = j.vel.x * dx + j.vel.y * dy; v < 0) {
            j.vel.x -= dx * v;
            j.vel.y -= dy * v;
        }
        detach(j, a.radius, a.stair, world);  // pushed against a wall, the wall wins
    }
    return support;
}

namespace {
    // Curve_RopeAscender_DesiredSpeed: how fast the body goes to the rope, by how far it is from it.
    float pullTo(float away) {
        constexpr float kFar = 500, kMost = 15000, kLeaves = 7.628391f * kFar, kArrives = 34.645374f * kFar;
        const float t = std::min(away / kFar, 1.f), t2 = t * t, t3 = t2 * t;
        return (t3 - 2 * t2 + t) * kLeaves + (t3 - t2) * kArrives + (3 * t2 - 2 * t3) * kMost;
    }

    // AngleToPlaneVsSpeed of ForceModule_RopeAscender: full speed up to 60 degrees of the plane, a fifth of it at 90.
    float wayOf(float degrees) {
        const float d = degrees <= 90 ? degrees : 180 - degrees;
        const float v = d <= 60 ? 1 : 1 - .8f * (d - 60) / 30;
        return std::clamp(degrees <= 90 ? v : -v, -.79f, .79f);
    }

    constexpr float kTagOnRope = .85f;  // TagModifier: how much of the slowdown of the hits counts
    constexpr float kRopeReach = 220;  // UseDistance (UsableTunings, PC)

    Vec3 limited(const Vec3& v, float most) {
        const float size = std::sqrt(dot(v, v));
        return size > most ? v * (most / size) : v;
    }

    Vec3 middleOf(const Player& j) { return j.pos + Vec3{0, 0, j.height * .5f}; }
}

bool reaches(const Player& j, const Rope& r) {
    constexpr float kRadius = 42;
    return !j.rope && j.tOffRope > r.holdsAfter && r.zone.touches(j.pos, kRadius, j.height) && r.nearest(middleOf(j)).away <= kRopeReach;
}

void holdRope(Player& j, const Rope& r) {
    j.rope = &r;
    j.tRope = j.ropeSpeed = 0;
    j.mayJumpOff = j.onGround = false;
}

bool mayLetGo(const Player& j) { return j.rope && !j.rope->automatic && j.tRope > j.rope->leavesAfter; }

// The fall counts from there.
void letGo(Player& j) {
    j.rope = nullptr;
    j.tOffRope = j.ropeSpeed = 0;
    j.peakFeet = j.pos.z;
    j.output = j.apex = j.pos.z + j.height * .5f;
}

// JumpOff: to where the keys say, or backwards, with half of a jump.
static void jumpOff(Player& j, const Command& c, const MovementSettings& a, float top) {
    const float s = std::sin(c.yaw), k = std::cos(c.yaw);
    Vec3 to{k * c.forward - s * c.side, s * c.forward + k * c.side, 0};
    const float size = std::hypot(to.x, to.y);
    to = size > 1e-4f ? to * (1 / size) : Vec3{-k, -s, 0};
    to = to * (a.maxSpeed * a.weaponFactor * top * (c.walk ? a.walkFactor : 1));
    to.z = 2 * a.jumpHeight / a.jumpTime;
    j.vel = j.vel + limited(to - j.vel, j.rope->sideways);
    letGo(j);
}

// ForceModule_RopeAscender: no gravity nor friction, only a force to the speed wanted, along the rope and towards it. False: let go of it.
static bool stepRope(Player& j, const Command& c, const MovementSettings& a, const World& world, float dt, float tagged) {
    const Rope& r = *j.rope;
    j.tRope += dt;
    if (!r.automatic) {
        if (!c.jump && !c.jumpHeld) j.mayJumpOff = true;
        else if (j.mayJumpOff) {
            jumpOff(j, c, a, tagged);
            return false;
        }
    }
    const Rope::Place q = r.nearest(middleOf(j));
    float way = r.automatic ? 1.f : 0.f;
    if (const float size = std::hypot(c.forward, c.side); !r.automatic && size > 1e-4f) {
        const float s = std::sin(c.yaw), k = std::cos(c.yaw), flat = std::cos(c.pitch);
        const Vec3 look{k * flat, s * flat, std::sin(c.pitch)}, right{-s, k, 0};
        const float side = -dot(r.plane, look * (c.forward / size) + right * (c.side / size));
        way = wayOf(std::acos(std::clamp(side, -1.f, 1.f)) * 57.2957795f);
    }
    j.ropeSpeed = way * (c.walk ? r.walk : r.run) * (1 - (1 - tagged) * kTagOnRope);
    const Vec3 middle = middleOf(j);
    Vec3 wanted = q.ahead * j.ropeSpeed;
    if (q.away > 1e-3f) wanted = wanted + (q.at - middle) * (pullTo(q.away) / q.away);
    const Vec3 force = (wanted - j.vel) * (1 / dt), up = r.up * dot(force, r.up);
    j.vel = j.vel + (limited(up, dot(up, j.vel) > 0 ? r.acceleration : r.braking) + limited(force - up, r.sideways)) * dt;
    if (r.automatic) j.pos = j.pos + j.vel * dt;  // our choice: in the game it goes through the walls made only for who is off it
    else {
        moveHorizontal(j, dt, a, world);
        j.pos.z += j.vel.z * dt;
        if (detach(j, a.radius, 0, world).ground && j.vel.z < 0) j.vel.z = 0;
    }
    j.onGround = false;
    j.peakFeet = j.pos.z;
    j.output = j.apex = j.pos.z + j.height * .5f;
    j.tLanded = 9;
    // past the ends
    const float next = r.nearest(middleOf(j)).key + way * .001f;
    constexpr float kEndsAfter = .6f;  // of the force; the one of the rope is for the key
    if (j.tRope >= kEndsAfter && (next < 0 || next > r.last())) letGo(j);
    return true;
}

void stepMovement(Player& j, const Command& c, const MovementSettings& a, const World& world, float dt,
    const std::vector<OtherBody>* bodies) {
    // Crouching: the height changes gradually and only rises if there is room.
    const float target = c.crouch ? a.crouchedHeight : a.height;
    const float step = (a.height - a.crouchedHeight) / std::max(0.01f, a.crouchTime) * dt, before = j.height;
    const float fresh = before < target ? std::min(target, before + step) : std::max(target, before - step);
    Vec3 pe = j.pos;
    if (!j.onGround)
        pe.z += (before - fresh) * 0.5f;  // in the air the body shrinks around the middle: the feet go up
    if (fresh <= before || free(pe, a.radius, fresh, world)) {
        j.height = fresh;
        j.pos = pe;
    } else if (!j.onGround && free(j.pos, a.radius, fresh, world))
        j.height = fresh;
    const float t = std::clamp((j.height - a.crouchedHeight) / std::max(1.0f, a.height - a.crouchedHeight), 0.0f, 1.0f);
    j.eye = a.crouchedEye + (a.standingEye - a.crouchedEye) * t;

    if (j.rope) {
        float held = 1;
        for (size_t i = 0; i < j.tTagged.size(); i++) held = std::min(held, tagSlowdown(Tag(i), j.tTagged[i] + dt));
        if (stepRope(j, c, a, world, dt, 1 + (held - 1) * a.slowWhenHit)) {
            for (float& x : j.tTagged) x += dt;
            j.smooth = j.smoothSpeed = j.climb = 0;
            return;
        }
    }
    j.tOffRope += dt;

    // Wanted direction; diagonal is not faster.
    const float s = std::sin(c.yaw), k = std::cos(c.yaw);
    float dx = k * c.forward - s * c.side, dy = s * c.forward + k * c.side;
    const float tam = std::hypot(dx, dy);
    if (tam > 1) {
        dx /= tam;
        dy /= tam;
    }

    // The forces of the abilities come before everything, as in the game (ApplyAccumulatedForces): friction and gravity already act on
    // the speed they gave.
    const bool wasWalking = j.onGround;
    bool jumped = false;
    j.vel = j.vel + c.force * dt;
    if (j.onGround && j.vel.z > 0 && c.force.z > 0) {
        j.onGround = false;
        jumped = true;
    }

    // Factors of each state, in the order of the game's tables: walking, running, in the air, crouched.
    struct State { float vel, accel, friction, minFriction, braking; };
    const State e = !j.onGround ? State{a.airFactor, 4, 0, 0, 0} : c.crouch ? State{a.crouchFactor, 0.5f, 1.55f, 1.55f, 1}
        : c.walk ? State{a.walkFactor, 0.55f, 0.9f, 1.45f, 0.55f} : State{1, 1, 1, 1, 1};
    j.tLanded += dt;
    float tagged = 1;
    for (size_t k = 0; k < j.tTagged.size(); k++) tagged = std::min(tagged, tagSlowdown(Tag(k), j.tTagged[k] += dt));
    const float fell = 1 + (landingSlowdown(j.tLanded) - 1) * j.landingForce * a.slowOnLanding,
        shot = 1 + (tagged - 1) * a.slowWhenHit;
    const float maxV = a.maxSpeed * a.weaponFactor * c.top * e.vel * shot * (j.onGround ? fell : 1.0f);

    const float v0 = horizontalSpeed(j);
    // As the game's own code does it (ShooterCharacterMovement): friction and braking add up and take speed, whatever the requested
    // way, and then the acceleration comes in. The weight of the weapon scales everything but the proportional friction.
    const float accel = a.acceleration * e.accel * a.weaponFactor * c.quick;
    if (j.onGround) {
        float loss = std::max(v0 * a.friction * e.friction, a.minFriction * e.minFriction * a.weaponFactor);
        if (tam < 1e-4f) loss += a.braking * e.braking * a.weaponFactor;
        const float f = v0 > 0 ? std::max(0.0f, v0 - loss * dt) / v0 : 0;
        j.vel.x = j.vel.x * f + dx * accel * dt;
        j.vel.y = j.vel.y * f + dy * accel * dt;
    } else if (tam > 0.01f) {
        const float d = std::min(1.0f, tam);
        float ux = dx / d, uy = dy / d;
        const float along = v0 > 1 ? (j.vel.x * ux + j.vel.y * uy) / v0 : 1;
        const float against = along <= -0.8660254f ? a.airCounter : 1.0f;  // cosine of 150 degrees
        // Forward and sideways keys together, between 45 and 90 degrees of the movement: only the sideways part counts. With one
        // key alone the request stays whole, which is what makes the air strafe.
        if (v0 > a.airLimit && along > 0 && along < 0.70710678f && std::fabs(c.forward) > 0.15f && std::fabs(c.side) > 0.15f) {
            const float sx = ux - j.vel.x / v0 * along, sy = uy - j.vel.y / v0 * along, size = std::hypot(sx, sy);
            ux = sx / size;
            uy = sy / size;
        }
        const float joined = j.vel.x * ux + j.vel.y * uy;
        const float gain = std::clamp(a.airLimit - joined, 0.0f, accel * d * a.airControl * against * dt);
        j.vel.x += ux * gain;
        j.vel.y += uy * gain;
    }
    const float v1 = horizontalSpeed(j);
    const float falloff = shot < 1 || (j.onGround && fell < 1) ? 10000.0f : a.overspeedDecay;
    const float ceiling = std::max(maxV, v0 - falloff * dt);
    if (v1 > ceiling) {
        j.vel.x *= ceiling / v1;
        j.vel.y *= ceiling / v1;
    }

    // Total jump height and time define gravity and impulse.
    const float g = 8 * a.jumpHeight / (a.jumpTime * a.jumpTime) * c.gravity;
    const float zBefore = j.pos.z;
    j.peakFeet = j.onGround ? j.pos.z : std::max(j.peakFeet, j.pos.z);
    if (j.onGround) j.output = j.apex = j.pos.z + j.height * 0.5f;
    if (c.jump && j.onGround) {
        j.vel.z = 4 * a.jumpHeight / a.jumpTime;
        j.onGround = false;
        jumped = true;
        if (j.height < a.height - 1) {
            j.vel.x *= a.crouchedJump;
            j.vel.y *= a.crouchedJump;
        }
    }

    moveHorizontal(j, dt, a, world);
    const bool hadBeen = j.onGround;
    j.pos.z += j.vel.z * dt - 0.5f * g * dt * dt;
    j.vel.z -= g * dt;
    const Contacts q = detach(j, a.radius, a.stair, world);
    if (q.ground && j.vel.z <= 0) {
        j.onGround = true;
        j.groundZ = q.groundZ;
        j.vel.z = 0;
    } else if (hadBeen && j.vel.z <= 0) {
        // goes down slopes and steps without floating
        float z = 0;
        j.onGround = descend(j, a.stair, a.radius, a.stair, world, z);
        if (j.onGround) {
            j.groundZ = z;
            j.vel.z = 0;
        }
    } else j.onGround = false;
    if (bodies && againstBodies(j, a, world, *bodies)) {
        j.onGround = true;
        j.groundZ = j.pos.z;
    }

    // Landing: the slowdown depends on how far it fell, compared with how far it had risen.
    const float middle = j.pos.z + j.height * 0.5f;
    if (!j.onGround) {
        j.apex = std::max(j.apex, middle);
        if (j.vel.z < 0) j.tLanded = 9;
    } else if (!wasWalking) {
        const float rises = j.apex - j.output, decay = std::max(0.0f, j.apex - middle);
        if (decay > 5) {
            j.tLanded = 0;
            j.landingForce = (rises > 0 ? std::min(1.0f, decay / rises) : 1.0f) * std::min(1.0f, decay / 100);
        }
    }
    // Camera: the body climbs the step at once and takes the slope of the ground at once; the view gets there gradually, without a
    // jolt, and on an even slope it does not stay behind.
    constexpr float kFollows = 28;  // 1/s
    if (wasWalking && !jumped) {
        const float dz = j.pos.z - zBefore;
        float climb = j.onGround ? dz / dt : j.vel.z;
        // no slope one can walk on goes up or down this fast
        if (j.onGround && std::fabs(climb) > kSteepest * std::max(v0, horizontalSpeed(j)) + 1) {
            climb = j.climb;
            j.smooth = std::clamp(j.smooth - (dz - climb * dt), -a.stair, a.stair);
        }
        j.smoothSpeed -= climb - j.climb;
        j.climb = climb;
    }
    if (!j.onGround || !wasWalking) j.climb = 0;
    j.smooth += j.smoothSpeed * dt;
    j.smoothSpeed -= (kFollows * j.smooth + 2 * j.smoothSpeed) * kFollows * dt;
}
