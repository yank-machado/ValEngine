// Jett: Cloudburst (C), Updraft (Q), Tailwind (E), Blade Storm (X) and the glide. Every number is the game's.
#pragma once
#include "game/abilities/ability_kit.h"

class Jett : public AbilityKit {
public:
    static constexpr int kDaggers = 5;
    Jett() { refill(); }
    const char* name() const override { return "Jett"; }
    void refill() override;
    void drop() override;
    void push(Command& c, const Player& player, const World& world, float dt) const override;
    void step(const AbilityInput& in, const Player& player, const World& world, float dt) override;
    void killed(bool byAbility) override;
    bool takesHands() const override { return hands_ != Weapon; }
    bool blocksWeapons() const override { return hands_ == Smoke || hands_ == Updraft || hands_ == Dash; }
    bool gliding() const { return gliding_; }

private:
    enum Hands { Weapon, Smoke, Updraft, Dash, Knives };
    enum Wind { Still, Priming, Primed, Bonus };  // of the dash that is getting ready
    void take(Hands what);
    void giveBack();
    void drawKnives(float ready, const char* as);
    void answer(const AbilityInput& in, const Player& player);
    bool canDash() const { return hands_ != Dash && (wind_ == Primed || wind_ == Bonus); }
    void say(const std::string& name, int id = 0, const Vec3& at = {}, float strength = 1) { events.push_back({name, id, at, strength}); }
    void shout(const std::string& name) { events.push_back({name, 0, {}, 1, true}); }
    void glide(bool glides, const AbilityInput& in, const Player& player, float dt);
    void throwSmoke(const AbilityInput& in);
    void fly(const AbilityInput& in, const World& world, float dt);
    void beginDash(const AbilityInput& in, const Player& player);
    void knives(const AbilityInput& in, float dt);
    void fill();
    void show();
    bool falls(const Command& c, const Player& player) const;

    Hands hands_ = Weapon, back_ = Weapon;  // back: what they return to
    float t_ = 0;  // since they took it
    bool returned_ = false;  // to it, in this step
    float rise_ = 9999, dashed_ = 9999;  // since the updraft and the dash began: each goes on when the other takes the hands
    int smokes_ = 2, updrafts_ = 1, dashes_ = 1;
    int smoke_ = 0;  // the one that bends; 0: none
    int lastId_ = 0;
    bool released_ = false;
    float letGo_ = -1;  // since the key of the smoke was released
    float jumpZ_ = 0;  // how high it already was when the updraft began
    Wind wind_ = Still;
    float tWind_ = 0;
    bool warned_ = false;
    Vec3 dash_;  // direction
    int daggers_ = 0;
    bool drawn_ = false;  // the knives have already been out
    bool shown_ = false;  // and were shown for long enough: until then they come out as if for the first time
    float draw_ = 0, wait_ = 0;  // seconds until they are ready, and until the next throw
    bool lastBurst_ = false;
    bool gliding_ = false;
    float tGlide_ = 9999, tGlided_ = 9999;  // seconds since the last glide began and since it ended
    float yaw_ = 0, tStraight_ = 0;  // where one looked, and seconds since it last changed
    std::array<float, kAbilities> asked_{};  // seconds that a key pressed too soon still waits
};
