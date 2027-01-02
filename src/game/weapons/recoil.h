// Recoil and spread of any weapon. Angles in degrees. Independent of window and video.
// The numbers and curves come from the game files.
#pragma once
#include "game/weapons/weapon_stats.h"
#include <array>
#include <memory>
#include <random>

// speed: fraction of the maximum with the weapon in hand; aiming: sight fully open; sight: 0 released to 1 aiming
struct ShotState {
    float speed = 0;
    bool onGround = true, crouched = false, aiming = false, onRope = false;
    float sight = 0;
};

struct Deviation { float vertical = 0, lateral = 0; };  // positive: up and to the right

class Recoil {
public:
    void use(const WeaponStats* n) { n_ = n; }  // must stay alive while the recoil is in use
    void reset(unsigned seed);
    void step(float dt, const ShotState& e);
    // Deviation of each bullet of the shot relative to the aim; then adds the shot to the burst. alt: alternate fire.
    // lag: how long ago, within the frame, the shot was fired; rate: shots per second until the next one (0: the one of the file)
    std::vector<Deviation> fire(const ShotState& e, bool alt = false, float lag = 0, float rate = 0);
    // How the last shot was decided, to explain it afterwards. base: the recoil, known before the roll; each bullet is that plus its roll.
    struct Roll {
        Deviation base;
        std::array<float, 3> cone{};  // as in errors
        float burst = 0;
        bool swapped = false, alt = false;  // swapped: the recoil was rolled to go to the other side
        std::vector<Deviation> bullets;
    };
    const Roll& lastRoll() const { return roll_; }
    float error(const ShotState& e, bool alt = false) const;  // current maximum opening of the cone
    float errorShare(const ShotState& e, bool alt = false) const;  // 0 to 1, up to the largest opening of the burst
    std::array<float, 3> errors(const ShotState& e, bool alt = false) const;  // from shots only, from movement only and total
    Deviation recoil(const ShotState& e, bool alt = false) const;  // where the bullet goes, without the roll
    Deviation camera() const;  // how far the view leaves its place: part of the recoil, plus the kick of the last shot
    // how much the weapon turns beyond the camera while aiming: the aim point shows where the bullet goes
    Deviation weapon(float sight) const;
    float sightKick() const;  // cm the last shot takes the weapon away from the eye; only shots with the sight fully open
    float stillError(const ShotState& e) const;  // opening of the first shot in this state, without the movement part
    float crosshairOpacity() const;
    float burst(int k = 0) const { return index(k); }
    float currentBurst() const { return index(active_); }
private:

    // Each set of the game remembers only its own shots. n: burst bullets after the last shot; from: values at the instant of the
    // shot (burst, error, vertical, lateral).
    struct Memory {
        float n = 0, bank = 0, sinceShot = 99, interval = .1f, moveError = 0, timesV = 1, timesL = 1, side = 1, sideOf = 1,
            sinceSwap = 99, chance = 0;
        std::array<float, 4> from{};
    };

    int which(const ShotState& e, bool alt) const {
        return alt && n_->altStability.exists ? 2 : e.aiming && n_->sight.exists ? 1 : 0;
    }

    const Stability& stabilityOf(int k) const { return k == 2 ? n_->altStability : k == 1 ? n_->sight : n_->released; }
    const WeaponStats::Kick& shown() const { return active_ == 2 ? n_->altKick : n_->kick; }
    size_t state(const Stability& s, const ShotState& e) const;
    // how much of the path the last shot already covered, and how much of the return is done (without the shape)
    float rises(int k) const, recovery(int k) const;
    float between(int k, float from, float until, float zero) const;
    float index(int k) const;
    float sideNow(int k) const;
    Deviation recoilOf(int k) const;
    Deviation kick() const;
    Deviation rawCamera() const, rawWeapon() const;

    // Whatever would change the view at once (recoil the file says returns in zero time, new shot with another set) starts from
    // where it was and fades in kSmooth.
    struct Rest {
        Deviation v;
        float t = 9;
        Deviation now() const;
        void sum(Deviation before, Deviation after);
    } camRest_, weaponRest_;

    float shotAim_ = 0;
    float sightFrom_ = 0;  // sightKick() when the last shot came
    bool leftScope_ = false;  // the scope closed after the last shot
    const WeaponStats* n_ = nullptr;
    std::array<Memory, 3> m_;
    Roll roll_;
    int active_ = 0;
    float sinceGround_ = 99, sinceRun_ = 99;
    bool inAir_ = false;
    std::mt19937 rng_{1};
};
