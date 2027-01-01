// Reyna: Leer (C), Devour (Q), Dismiss (E) and Empress (X), and the soul orbs that her kills leave. Every number is the game's, but for the
// ones that reyna.cpp says are ours.
#pragma once
#include "game/abilities/ability_kit.h"

class Reyna : public AbilityKit {
public:
    Reyna() { refill(); }
    const char* name() const override { return "Reyna"; }
    void refill() override;
    void drop() override;
    void push(Command& c, const Player& player, const World& world, float dt) const override;
    void step(const AbilityInput& in, const Player& player, const World& world, float dt) override;
    void killed(bool byAbility) override;
    void fell(const Vec3& middle) override;
    void hurt() override;
    bool takesHands() const override { return hands_ != Weapon; }
    bool blocksWeapons() const override { return hands_ != Weapon && hands_ != Leer; }
    float weaponFactor() const override;

    struct Orb { int id = 0; Vec3 at; float age = 0; bool used = false; };
    const std::vector<Orb>& orbs() const { return orbs_; }

private:
    enum Hands { Weapon, Leer, Thrown, Devour, Dismiss, Back, Empress };  // Back: from the Dismiss
    // What gives life. orb: the one it drinks from, which has to stay in sight; 0: none
    struct Drink { int orb = 0; float left = 0, rate = 0, wait = 0, unseen = 0; };
    void take(Hands what, const char* as, bool loud = false);
    void giveBack();
    void answer(const AbilityInput& in, const World& world);
    void throwEye(const AbilityInput& in, const World& world);
    void fly(float dt);
    void drink(const AbilityInput& in, const World& world, float dt);
    void endDismiss();
    void endGlow();
    void fill();
    void show();
    Orb* within(const AbilityInput& in, const World& world);  // the orb that can be used from here
    Orb* find(int id);
    void spend(int id, const char* as);  // an orb is over
    void say(const std::string& name, int id = 0, const Vec3& at = {}) { events.push_back({name, id, at, 1}); }

    Hands hands_ = Weapon;
    float t_ = 0;  // since they took it
    int leers_ = 2, souls_ = 2;  // charges; the Devour and the Dismiss share theirs
    bool frenzy_ = false;
    int lastId_ = 0;
    float eyeLeft_ = 0;  // how far the eye still has to fly
    struct Eye { int id = 0; Vec3 at; float age = 0; };
    std::vector<Eye> eyes_;
    std::vector<Orb> orbs_;
    std::vector<Drink> drinks_;
    int taken_ = 0;          // the orb the Dismiss took, whose glow is still there
    float glows_ = 0;        // seconds that are left of it
    float sinceHealed_ = 99, missing_ = 0;
    std::array<float, kAbilities> asked_{};  // seconds that a key pressed too soon still waits
};
