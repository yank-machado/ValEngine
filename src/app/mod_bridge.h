// What a mod can do to the game (game/mods/mod_script.h), answered by the application.
#pragma once
#include "app/bot_orders.h"
#include "app/mod_points.h"
#include "engine/audio/sound.h"
#include "game/bots/bots.h"
#include "engine/video/video_player.h"
#include "game/mods/mesh_view.h"
#include "game/mods/mod_script.h"
#include <future>
#include <map>
#include <memory>
#include <string>

class App;

class ModBridge : public ModHost {
public:
    explicit ModBridge(App& a) : pointsOf(a), app(a) {}
    void forget(const std::string& mod);  // its pictures, sounds and models. Only between two images
    void follow(bool playing, float volume, float dt);  // the music; once per frame, also with the menu open
    // What the mods asked for in this image, to be drawn with the map.
    struct Posed { Matrix place; ModPose pose; };
    std::vector<MeshView::Item> meshes;
    std::optional<Posed> posed;
    MeshView meshView;
    ModPoints pointsOf;
    BotOrders orders;
    void showBlocks();  // once per image: the solids in the map, and their drawing in meshes

    double time() override;
    std::string map() override;
    float fps() override;
    void restart() override;
    void send(const ModFile& who, const std::string& name, const ModValue& value) override;
    Score score() override;
    void say(const ModFile& who, const std::string& text) override;
    Player player() override;
    void setHealth(float health) override;
    void hurt(float damage) override;
    void push(const Vec3& speed) override;
    void teleport(const Vec3& to) override;
    void look(float yaw, float pitch) override;
    std::vector<Bot> bots() override;
    void hurtBot(int id, float damage) override;
    bool setBotHealth(int id, float health) override;
    void pushBot(int id, const Vec3& speed) override;
    void teleportBot(int id, const Vec3& to) override;
    void stunBot(int id, float seconds) override;
    int aimedBot(float& distance) override;
    int callBot(const Call& c) override;
    void dismissBot(int id) override;
    bool armBot(int id, const std::string& weapon) override;
    bool order(int id, const Order* o) override;
    std::vector<std::string> bones() override;
    std::optional<Matrix> bone(int id, const std::string& name) override;
    std::vector<std::string> weapons() override;
    bool giveWeapon(const std::string& name) override;
    void setAmmo(int magazine, int reserve) override;
    Numbers stats(const std::string& weapon) override;
    bool changesStat(const std::string& name) override;
    void changeStats(const ModFile& who, const std::string& weapon, const Numbers& to) override;
    bool shoot(const Shot& s) override;
    int block(const ModFile& who, int id, const Block& b) override;
    const Block* blockOf(const ModFile& who, int id) override;
    void dropBlock(const ModFile& who, int id) override;
    Ray ray(const Vec3& from, const Vec3& to, bool solid) override;
    Touch touch(const Vec3& feet, float radius, float height) override;
    void drive(const Vec3& pos, const Vec3& vel, bool onGround) override;
    float between() override;
    void pose(const Matrix& place, const ModPose& p) override;
    std::string mesh(const ModFile& who, const std::string& name, const std::filesystem::path& file, const Matrix& place, const ModLook& look) override;
    void shadow(const Matrix& place, float dark) override;
    int points(const ModFile& who, const PointSource& from, std::shared_ptr<Points>& out) override;
    bool onBody(const Points& p, float spread, std::vector<Spot>& out) override;
    void pieces(Pieces&& p) override;
    bool whole(const std::shared_ptr<Points>& p, const Vec3& at) override;
    Object object(const Vec3& from, const Vec3& to) override;
    int doubting() override;
    int loop(const ModFile& who, const std::filesystem::path& file) override;
    void shapeLoop(const ModFile& who, int id, float volume, float pitch) override;
    void endLoop(const ModFile& who, int id) override;
    void playMusic(const ModFile& who, const std::filesystem::path& file) override;
    void shapeMusic(const ModFile& who, float volume, bool paused) override;
    Music music(const ModFile& who) override;
    void effect(bool blood, const Vec3& at) override;
    bool soundAt(const ModFile& who, const std::filesystem::path& file, const Vec3& at, float volume) override;
    View view() override;
    void setView(const View* v) override;
    void shake(float strength) override;
    bool rawDown(int key) override;
    std::string keyOf(const std::string& action) override;
    void press(const std::string& action) override;
    void stop(const std::string& action) override;
    void polygon(const std::vector<float>& xy, const ModPaint& p) override;
    bool clear(const Vec3& from, const Vec3& to) override;
    bool onScreen(const Vec3& at, float& x, float& y) override;
    bool down(const std::string& action) override;
    void mouse(float& x, float& y, int& wheel) override;
    bool sound(const ModFile& who, const std::filesystem::path& file, float volume) override;
    bool cue(const std::string& name) override;
    float width() override;
    float textWidth(const std::string& text, const ModPaint& p) override;
    void text(const std::string& text, float x, float y, const ModPaint& p) override;
    void rect(float x, float y, float w, float h, const ModPaint& p) override;
    void circle(float x, float y, float r, const ModPaint& p) override;
    void arc(float x, float y, float r, float from, float to, const ModPaint& p) override;
    void line(float x1, float y1, float x2, float y2, const ModPaint& p) override;
    bool image(const ModFile& who, const std::string& name, const std::filesystem::path& file, float x, float y, float w, float h, const ModPaint& p) override;

private:
    ::Bot* bot(int id);
    void renumber();
    std::map<std::string, std::map<std::string, Numbers>> changes_;  // of each mod, of each weapon
    struct Solid { std::string mod; Block block; };
    std::map<int, Solid> blocks_;
    int nextBlock_ = 1;
    std::shared_ptr<const MeshView::Loaded> cube_, lamp_;
    SoundEvent* soundOf(const ModFile& who, const std::filesystem::path& file);
    App& app;
    std::map<std::string, std::unique_ptr<SoundEvent>> sounds_;  // "mod:<its folder>:<file>"
    struct Read { ModMesh mesh; std::string error; };
    struct Model { std::shared_ptr<const MeshView::Loaded> loaded; std::string error; std::future<Read> reading; };
    std::map<std::string, Model> models_;  // the same names
    struct Loop { std::string mod; SoundEvent sound; float volume = 1, pitch = 1; bool sounds = false; };
    std::map<int, std::unique_ptr<Loop>> loops_;
    void hush(Loop& l);
    int nextLoop_ = 1;
    // one song at a time, of the last mod that asked
    struct Song {
        std::string mod, error;
        VideoPlayer player;
        bool started = false, open = false, paused = false;
        float volume = 1, beat = 0;
        std::vector<float> bass;  // kBeats per second
        std::future<std::vector<float>> listening;
    };
    std::unique_ptr<Song> song_;
    double saidAt_ = 0;
    int said_ = 0;
};
