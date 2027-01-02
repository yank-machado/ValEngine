// The running application: owns every system and calls them in order, once per frame. Each group of methods lives in its own
// file (loadout.cpp, combat.cpp, simulation.cpp, drawing.cpp, hud.cpp, the ones in menu/ and test_run.cpp).
#pragma once
#include "app/chat.h"
#include "app/drills/drill_editor.h"
#include "app/frame_clock.h"
#include "app/game_data.h"
#include "app/game_hud/game_hud.h"
#include "app/map_parts.h"
#include "app/menu/crosshair_tab.h"
#include "app/menu/menu_kit.h"
#include "app/menu/settings_tabs.h"
#include "app/menu/showcase.h"
#include "app/menu/skin_pictures.h"
#include "app/menu/tap_page.h"
#include "app/menu/training_page.h"
#include "app/options.h"
#include "app/pixels.h"
#include "app/program.h"
#include "app/rhythm/hit_sounds.h"
#include "app/rhythm/rhythm_stage.h"
#include "app/training_log_play.h"
#include "app/window.h"
#include "engine/audio/sound.h"
#include "engine/render/glass.h"
#include "engine/render/gpu_timer.h"
#include "engine/render/renderer.h"
#include "engine/render/scene.h"
#include "engine/render/sign.h"
#include "game/audio/narrator.h"
#include "game/audio/ambience.h"
#include "game/audio/surface_sounds.h"
#include "game/bots/bot_renderer.h"
#include "game/deathmatch/deathmatch_view.h"
#include "game/drills/drill.h"
#include "game/drills/horde_drill.h"
#include "game/modes/scoreboard.h"
#include "game/modes/training.h"
#include "game/maps/level.h"
#include "game/maps/portals.h"
#include "game/maps/map_use.h"
#include "game/maps/ways.h"
#include "game/modes/game_mode.h"
#include "game/settings/settings.h"
#include "app/mod_bridge.h"
#include "game/abilities/ability_view.h"
#include "game/spike/defuse.h"
#include "game/spike/spike_view.h"
#include "game/ui/countdown.h"
#include "game/ui/kill_banner.h"
#include "game/weapons/impacts.h"
#include "game/weapons/skins.h"
#include "game/weapons/weapon.h"
#include <atomic>
#include <array>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <imgui.h>

std::string mapTitle(const std::wstring& map);  // the name people know it by, and not the one of its file
std::string mapName(const std::wstring& map);  // the same, as in a sentence

class App {
public:
    App(Options options, Program& program);
    int run(HINSTANCE instance);

private:
    // app.cpp
    void selectLanguage();
    std::string levelTitle() const;
    bool openWindow(HINSTANCE instance);
    bool loadLevel();
    void startGear();
    bool startRhythm();
    void findWays();
    void openBackdrop();
    void dropDrawnMap();
    void startClock();
    void whileLoading(const std::vector<std::function<void()>>& jobs);
    void drawLoading(float gap);  // gap: seconds since the one before
    void loadingPicture(float done, float alpha);
    void leaveLoading();
    std::atomic<float> loadingDone = 0;  // from 0 to 1, as each thing gets ready
    float loadingShown = 0, loadingLeft = 0;  // the bar, and how much of the picture is still over the place
    bool frame();  // false: the video failed
    void showScreen();  // between two frames: the resolution chosen in the menu
    void beginInterface();  // of a frame: the mouse and the size are the ones of the screen, not of the window
    void advanceClock();
    void close();
    void message(const std::string& text, const char* title, UINT icon) const;
    bool playing() const { return !ui.menuOpen && (ui.focused || test.on); }
    const Camera& viewCamera() const { return test.hasCamera ? test.camera : camera; }
    double elapsed() const { return time - startTime; }  // seconds since the match opened

    // loadout.cpp: weapons, skins and everything read from the game in the background
    void startWeapons();
    void startKnife();
    void startReaders();
    void readSavedLoadout();
    void saveLoadout();
    // Weapon or skin change. Empty color: standard look. take: puts it in the hand, or else only the look changes
    void use(const std::string& name, const std::string& color, bool take = true);
    void pollReaders();
    void pollSkinText();
    void pollRefresher();  // what an update changed in the files read from the game
    bool refreshes() const { return !test.on || test.refresh; }
    std::string skinName(const Skin& skin) const { return "skins/" + textOf(skinFile(dataFolder, skin).filename()); }
    void pollWeapons();
    void changeHand();
    static constexpr const char* kKnife = "Knife";  // its data file and its line in the loadout
    void requestKnife();
    void startHands();
    void useHands(const std::string& agent);  // by the name of its file
    void pollHands();
    const char* agentName() const;
    void connectImpacts();
    void connectSurfaces();
    void readStatsFile();
    std::vector<Skin>& skinsOf(const std::string& name);
    const Skin* findSkin(const std::string& name, const std::string& color);
    std::filesystem::path weaponFile(const std::string& name) const { return dataFolder / (name + ".weapon"); }
    friend class Setup;
    bool setup();  // setup.cpp
    std::string readingLine() const;  // the two things that may be going on, as the screen says them
    void drawReading();
    static bool isCurrent(const std::filesystem::path& file, const char* version = "TRAm");  // false for a file of another version
    static int slotOf(const std::string& name);

    // combat.cpp: who hits whom
    void readBots();
    void startBots();
    void connectCombat();
    bool botsActive() const;
    void restartBots();
    void restartDrill();
    void drillKills();
    void backToStart();
    void respawn();
    void suffer(const Vec3& eye);
    void die(int region, const Vec3& dir);  // dir: where the blow goes
    BotGun gunInHand() const;
    void leaveBody();
    float darkness() const;  // of the end of the player, from 0 to 1
    void hearSteps(const Vec3& ear);
    float detourTo(const Vec3& at, const Vec3& ear) const;
    float sideOf(const Vec3& from, const Vec3& ear) const;  // from -1 (left) to 1 (right) of who looks ahead
    int surfaceUnder(const Vec3& feet, int otherwise) const;
    void playerShot(std::vector<Bullet>& bullets, const Damage& damage, bool isNew);
    void tellShot(const std::vector<Bullet>& bullets);  // the mods
    void rhythmShot(std::vector<Bullet>& bullets);
    void rhythmKills();
    bool showsBanner() const;
    void celebrateKill(Weapon& by, bool head = false);
    void hitSound(Judgement judgement);
    void knifeSwing(const KnifeSwing& swing, int which);
    void feedKill(const Hit& hit, const std::string& weaponName, bool wall);

    // training_play.cpp: what is kept of each session, to see the progress
    void startTraining();
    void beginTraining();  // the numbers of the scoreboard are at zero, or the difficulty changed
    void keepTraining();  // what was done so far
    void watchTraining();  // once per frame, before the shots
    void watchTargets();
    std::string trainingPlace() const;  // empty: nothing here is training
    std::string trainingLevel() const;
    void trainingPage();

    // training_log_play.cpp: the detailed log, and the last shots explained on the screen
    std::string logPlace() const;  // empty: nothing is written
    void beginLog(const std::string& when);
    void endLog();
    void forgetTargets();
    void hideTarget(LoggedTarget& target, bool isAlive);
    LoggedTarget& targetOf(size_t who);  // who: place in Bots::list
    AimOffset offsetOf(size_t who) const;
    AimOffset nearestSeen() const;
    bool tellsShots() const;
    bool logLooks() const;
    void logTarget(size_t who, bool isAlive, bool inView);
    std::array<std::pair<const char*, const std::string*>, 9> failures() const;  // the error of each part; empty: none
    void logError(const char* of, const std::string& text, const Vec3* at = nullptr, int surface = -1);
    void logErrors();
    void logFrame();
    void logMark();
    void struck(const Hit& hit);
    ShotStory askShot(bool fights) const;  // before the damage is done. fights: there is someone to hit
    void tellShot(const ShotStory& story, const std::vector<LoggedHit>& hits);
    void logKnife(const Hit& hit);
    void logEnemyShot(const BotShot& shot, float left);
    void logDeath(const BotShot& shot);
    void hudShots();
    void trainingRows();

    // simulation.cpp: keys, movement and weapon
    void readKeys();
    void captureKey();
    Command handsCommand();
    Command testCommand();
    void simulate();
    void leaveFallZones();
    void dieOfMap(const std::string& by);
    void playSteps(const MovementSettings& mov);  // after each step of the movement
    void placeCamera();
    float zoomedFov() const;
    void updateWeapons();
    WeaponButtons handsButtons(bool fire) const;

    // spike_play.cpp
    Spike* spikeHere();  // null without one
    SpikeView::Ear spikeEar() const;
    void pollSpike();
    bool canDefuse();
    void holdDefuse(Command& c);
    void lookAhead(Command c, const MovementSettings& mov);
    void letDefuse();
    void dropDefuse(bool instant = true);  // the weapon comes back at once
    void pickStrongest();
    void feelExplosion();
    void seeSpike(bool runs);
    void hudSpike();

    // pixels_play.cpp
    bool takesPixels() const;
    void updatePixels();  // once per frame, while playing
    void hudPixels();
    void pixelRows();

    // deathmatch_play.cpp
    Deathmatch* deathmatch() const { return dynamic_cast<Deathmatch*>(drill.get()); }  // null in anything else
    void playDeathmatch();
    void standUp();  // where the deathmatch says
    void returnToMatch();
    void stepDeathmatch();  // once per frame, while playing
    void rewardKills(int kills);
    bool mayBuy();
    void narrateDeathmatch();
    void hudDeathmatch();
    void boardDeathmatch();
    GameHud::Fighter fighterOf(int who) const;  // as in Deathmatch
    void deathmatchRows();
    void deathmatchPage();

    // abilities.cpp
    bool usesAbilities() const;
    bool abilityInHand() const;  // the weapon is away
    void pollAbilities();
    void refillAbilities();
    void abilityKeys();
    void pushAbilities(Command& c, float step) const;
    void stepAbilities(const Command& c);
    void applyAbilities();
    void playAbilities();
    void abilityShot(const AbilityShot& shot);
    void hudAbilities();

    // simulation.cpp, ropes.cpp and portals.cpp: what the map does
    void resetPlace();  // the doors, the portals and the rooms, for a new round
    void stepParts();
    void hudUse();
    int useKey() const;
    SoundEvent* ropeSound(const std::string& name);
    const Rope* ropeAtHand() const;
    void ropeKey();
    void stepRopes();
    void stepPortals();
    void lightPortals();
    void showCrossings();
    void portalSound(size_t which, const Vec3& at, bool own);
    void endFall();
    const Rope* ropeHeld = nullptr;
    const char* ropeLoop = nullptr;  // the sound of going along it
    float windSince = -1;  // seconds since falling into the void; -1: not falling

    // drawing.cpp
    void renderWorld(bool advance);  // advance: effects only move while playing

    // hud.cpp: what is over the image while playing
    void drawHud();
    float squeeze() const;
    void hudCrosshair();
    void hudHitboxes();
    void loadHud();
    void roundSounds();
    void stopRoundSounds();
    void narrate();  // narration.cpp: once per frame, while playing
    void narrateKill(const Hit& hit, bool knifed, int later = 0);
    bool narrates() const { return hasSound && settings.narration > 0 && !rhythm && !editor; }
    void pollVoices();
    void hudTop();
    void hudBoard();
    Vitals lifeAndArmor() const;
    void hudGame();  // the panels of the game
    std::string nameOf(const std::string& agentFile) const;
    void hitEffect(const Hit& hit, const Vec3& at, const Vec3& dir, float falloff);  // blood or sparks, which follow the body
    GameHud::Fighter fighter(int agent) const;  // of a bot; -1: the player
    void hudInfo();
    bool weaponInHand() const { return weapon.ready() && hand != 2 && !defuse.busy() && !abilityInHand(); }

    // chat_play.cpp: what the program tells whoever plays, in the chat of the game
    void startChat();
    void updateChat();  // once per frame
    void chatErrors();
    void chatMatch();
    bool chatShows() const;
    bool chatPopups() const;
    void hudChat();

    // menu/buy_menu.cpp: only changes the weapon
    void drawShop();
    void shopStats(const std::string& viewed, ImVec2 at);
    void shopDamage(const Shot& shot, ImVec2 at, const std::string& title);
    bool shopTile(const WeaponInfo& weapon, ImVec2 at, ImVec2 size, bool& over);
    void buy(const std::string& weaponName);

    // menu/pause_menu.cpp: the menu over the match, which is also the main menu
    enum Page { MatchPage, CollectionPage, GeneralPage, ControlsPage, CrosshairPage, VideoPage, AudioPage, TrainingTab, ModsPage, kPages };
    static constexpr int kHordeTab = 2;  // of MatchPage, in a map: after attack and defense, and before the deathmatch and the options
    void drawMenu();
    void say(MenuKit::Cue cue);
    void menuSounds();  // once per frame: the volume, and what opens and closes
    void matchPage();
    void matchSide();
    void abilityRow();
    void rangeRows();
    void skinTestRows();
    void restartMatch();
    void go(const std::wstring& map, const std::filesystem::path& drill = {}, bool deathmatch = false, bool horde = false);  // closes this place and opens another

    // menu/main_menu.cpp
    void playPage();
    bool placeCard(const std::wstring& map, ImVec2 at, ImVec2 size, const std::string& title, const std::string& about, bool isChosen = false, bool isHere = true);
    void mapsPage();
    void mapDrills(const std::wstring& map, const std::string& title);
    void addMap(const std::wstring& map, ImVec2 at, ImVec2 size);
    bool updates(const std::wstring& map) const;
    enum class CardPress { None, Play, Share };
    CardPress drillCard(ImVec2 at, ImVec2 size, const SavedDrill& drill);

    void generalPage();
    void importValorantSettings();

    // menu/collection.cpp: the only place where a skin is chosen
    void collectionPage();
    void collectionGrid();
    void collectionSlot(const std::string& weaponName, ImVec2 at, ImVec2 size);
    void collectionSkins();
    void collectionAgents();
    void collectionReading(ImVec2 at, float wide);
    void collectionCard(ImVec2 at, ImVec2 size, const std::string& name);
    void collectionSquare(ImVec2 at, const std::string& weaponName, const Skin* look, bool isOpen, bool isWorn);
    void deleteAllSkins();
    void deleteAllMaps();

    // mods.cpp and menu/mods_page.cpp
    friend class ModBridge;
    friend class ModPoints;
    struct Mods {
        struct Live {
            std::unique_ptr<ModScript> script;
            size_t stamp = 0;  // of its files
            bool runs = false, told = false;  // runs: false in the menu, where it is only read; told: the chat already said why it stopped
        };
        struct Event {
            const char* name;
            std::vector<ModValue> values;
            ModScript::Fields table;
        };
        ModBridge bridge;
        ModChoices choices;
        std::vector<ModFile> list;
        std::map<std::string, Live> live;  // the ones that are on
        std::vector<Event> events;  // since the last frame
        bool changed = false, grabs = false, played = false;
        double scanned = -9, wrote = -9;
        ModRules rules = standardRules();  // of all of them together
        bool restarts = false;
        int asking = 0;  // a mod is being asked in the middle of something: what would pull it from under the feet waits in later
        std::vector<std::function<void()>> later;
        std::vector<ModHost::Shot> shots;  // that do not come out of the weapon
        bool extra = false;                // one of them is flying
        std::string cause;                 // what is hurting the bots
        std::optional<ModHost::View> view;  // where a mod put the camera
        float shakes = 0;
        float floor = -1e9f;  // the last one the player stood on, for the fall zones
        std::array<bool, kActionCount> presses{}, pressing{}, stops{};  // what the mods press, and what they hide from the game
        // what was so in the frame before, to tell them when it changes
        struct { bool onGround = true, reloading = false, alive = true; std::string weapon; float fell = 0; std::vector<char> bots; } was;
        std::array<bool, kActionCount> valid{}, kept{};  // the keys of this frame, before they were taken; and the ones still taken
        long mouseX = 0, mouseY = 0;
        // the page
        std::string open, notice, deletes, keyOf;  // keyOf: the option whose key is being chosen
        char name[40]{}, author[40]{};
        int from = 0, topic = 0;  // from: the template
        explicit Mods(App& a) : bridge(a) {}
    } mods{*this};
    std::filesystem::path modsFolder() const;
    ModFile* modFile(const std::string& id);
    void startMods();
    void scanMods();
    void turnMod(const std::string& id, bool on);
    void restartMod(const std::string& id);
    void setMod(const ModFile& f, const ModOption& o, float value);
    void modEvent(const char* name, std::vector<ModValue> values = {}, ModScript::Fields table = {});
    void modKeys();
    bool askMods(const char* name, ModScript::Question& q);  // false: it does not happen
    void modLater(std::function<void()> f);
    void connectMods();
    void modShots();
    void modNews();
    float modRule(ModRuleId r) const { return mods.rules[r]; }
    BotRules modded(BotRules r) const;
    bool ownMovement() const { return alive && mods.rules[RuleOwnMovement] > 0; }  // a mod moves the player
    void modNow(const char* name, float dt);  // an event that does not wait for the next frame
    bool outside() const;  // the camera is out of the eyes, by a mod
    void modCamera();
    struct Aim { Vec3 eye; float yaw = 0, pitch = 0; };
    Aim aim() const;  // where the shots come from and go to
    void drawMods();
    void standBody(float since);  // the body of the player, seen from outside
    void closeMods();
    void modsPage();
    void modsInstalled();
    void modsCreate();
    void modsHelp();
    void installMod(const std::filesystem::path& folder);

    // drills/drills_tab.cpp: the drills made in the editor
    bool takesDrills() const;
    std::filesystem::path drillsFolder() const;
    void changeMatch(const std::optional<DrillPlace>& place, const std::string& title = {});  // empty: the map as it was
    void playDrill(const std::filesystem::path& file);
    void editDrill(const std::filesystem::path& file);
    void newDrill(bool defense);
    void leaveDrill();
    void drillKeys();
    void editorFrame();
    void playHorde(bool here);  // here: where the player is; if not, in the most open place of the map
    HordeDrill* horde() const { return dynamic_cast<HordeDrill*>(drill.get()); }  // null: another drill, or none
    void hordePage();
    void drillRows();  // what whoever plays chooses, in any drill
    void drillsPage();
    void planRows();
    const std::vector<SavedDrill>& drillsOf(const std::string& map);
    void drillList(bool defense);
    void shareDrill(const std::filesystem::path& file);  // its code goes to the clipboard
    const DrillPlan* importDrill();  // the one of the code in the clipboard, already saved; null: there is none, and the notice says why
    void tellOfDrills(const std::string& text) { drillNotice = text, drillNoticeAt = time; }
    bool drillNoticeShows() const { return !drillNotice.empty() && time - drillNoticeAt < 10; }
    void loadoutCard(ImVec2 at);
    bool updateReady();  // a new version is in play/next: downloaded, or left there by tools/dev.ps1 publish
    void startUpdater();
    void pollUpdater();
    void updateButton(bool isSide);  // in the main menu, or in the column of the Esc menu
    void openUpdate(const std::wstring& map);  // closes this one, puts the new version in and opens it

    // test_run.cpp: only with --test
    void testSettings();
    void testHunt();
    void testClicks();
    void testRhythm();
    bool testFires() const;
    WeaponButtons testButtons(bool fire);
    void testSequence();
    void testSound();
    void testMatch();
    void testStrip();
    void testTour();
    void testFinish();

    const Options options;
    TestOptions test;

    Program& program;
    Renderer& renderer;
    Settings settings;
    std::filesystem::path settingsFile;
    HWND window = nullptr;
    float dpi = 1;
    Level level;
    std::shared_future<std::shared_ptr<const Ways>> ways;
    std::unique_ptr<GameMode> mode;
    Scene scene;
    MapPartsPlay parts{renderer, scene, sound, impacts, level.map};
    PixelsPlay pixels;
    bool pixelsOpen = false;  // the marks of this map were read
    Portals portals;
    MapUse mapUse;  // of the bots
    Sign sign;
    Glass glass;
    std::unique_ptr<RhythmStage> rhythm;  // only in the rhythm room
    std::unique_ptr<Drill> drill;  // only in a drill of a map
    std::string drillTitle, drillNotice, settingsNotice;
    double drillNoticeAt = 0, drillSharedAt = -9, settingsNoticeAt = -99;
    DrillPlan importedDrill;
    std::unique_ptr<DrillEditor> editor;  // instead of the drill, while it is being made
    std::filesystem::path drillShared;
    std::filesystem::path drillFile, drillToDelete;  // drillFile: the one open, made in the editor
    struct DrillList {
        std::vector<SavedDrill> drills;
        double read = 0;
    };
    std::map<std::string, DrillList> drillLists;  // of each map, read again every second
    std::vector<MapCard> mapCards;
    double mapsRead = 0;
    int mapsEnded = 0;  // MapReads::ended, when they were looked for
    bool drillKeyDown = false;
    std::optional<std::pair<Player, float>> drillHome;  // where one starts in the map without a drill
    int drillStreak = 0;  // the last one seen
    Weapon weapon;
    std::string weaponError;
    HitSounds hitSounds;
    std::vector<std::pair<int, size_t>> partsHeard;  // a part of the map and one of its sounds
    Ambience ambience;  // before sound, which plays from its memory
    Sound sound;
    std::string soundError;
    bool hasSound = false;
    float sunVisible = 1, sunTarget = 1;
    Vec3 sunFrom{1e9f, 0, 0};  // where the player was when the sun was last looked for

    // Weapons and skins live next to the map. Whatever was not read from the game yet is read once, when requested, and kept in
    // this PC's data folder.
    const std::filesystem::path dataFolder;
    GameReader reader;
    GameReader skinTextReader;
    bool triedSkinText = false;
    double checkedSkinText = 0;
    size_t skinTextLines = 0;
    GameReader& extractor;
    Readings readings;  // the rest of what is read while one plays
    Progress& extraction;
    int& extracting;
    Refresher& refresher;
    MapReads& mapReads;
    double extractionChecked = 0, readChecked = 0;
    std::map<std::string, std::vector<Skin>> skins;
    // What each weapon rolled when it was born, for the skins whose pieces vary: it stays until another one is bought or it changes skin.
    struct Born {
        std::string color;
        unsigned grip = 0, side = 0;
    };
    std::map<std::string, Born> born;
    std::map<std::string, std::string> skinInUse;  // weapon -> path of the skin in use

    struct Request {
        std::string weapon, color;
        bool reading = false, take = true;
    } request;

    std::string wantedWeapon = "Vandal", weaponNotice;
    std::array<std::string, 2> loadout{"Vandal", "Classic"};  // primary and secondary
    int hand = 0;  // 0 primary, 1 secondary, 2 knife
    int previousHand = 0, lastHand = 1;
    int abilityHand = 0;  // what was in the hand when the ability took its place
    bool hasWeapons = false;
    char filter[192]{};
    std::string previousFilter;
    std::ofstream traceFile;

    Showcase showcase{renderer, sound, kit, pictures};

    // Knife: a weapon of its own, always loaded, to draw instantly. The file is read from the game once, in the background.
    Weapon knife;
    std::string knifeError;
    Vec3 knifeEye, knifeDir;

    // Bots: the file also lives next to the map. They spawn at points where one can stand, reached from the player's spawn.
    Bots bots;
    BotRenderer botRenderer;
    BotSkeleton botSkeleton;  // read and not in use yet
    std::string botsError;
    float drawAlpha = 1;  // fraction of the step between the last two states

    Impacts impacts;
    bool impactsRead = false;
    std::string bulletLog;  // what each bullet of a test went through
    std::string impactsError;
    const std::filesystem::path impactsFile;
    bool skyRead = false;  // of the skins map

    // The spike of the drills that have one, and the player defusing it.
    SpikeView spikeView;
    std::string spikeError;
    const std::filesystem::path spikeFile;
    Defuse defuse;

    // The deathmatch: what is on the ground, the bullets that the last kills will give, and what was already told.
    DeathmatchView deathmatchView;
    std::string deathmatchError;
    struct MatchMoment {
        int kills = 0;  // not given yet
        double rewardAt = 0;
        bool toldMode = false, toldStart = false, toldShop = false;
        int rewards = 0, packs = 0;  // how many it gave, for the tests
        int left = 0, who = 0;  // the last announcement: kills left for a fighter
        double announcedAt = -99;
    } matchMoment;

    // The abilities of the agent in use; null: it has none yet.
    std::unique_ptr<AbilityKit> abilities;
    AbilityView abilityView;
    AbilityInput abilityClicks;  // since the last step
    std::string abilitiesOf, abilitiesError;
    bool abilityTook = false, abilityKill = false;  // took: the hands; kill: the one being celebrated

    // Steps of the agent in use and bullets on walls, by the material.
    SurfaceSounds surfaceSounds;
    Footsteps footsteps;
    int groundSurface = 1;  // of the last ground stepped on
    const std::filesystem::path surfacesFolder;

    // The announcer and the voices of the agents.
    Narration narration;
    Narrator narrator;
    bool narrated = false, toldWin = false;  // narrated: in the last frame
    bool voicesAsked = false, waitsToStart = true;  // waitsToStart: the round that is about to begin has no line yet

    // Stats of the 20 weapons, for the shop's price and damage table: read from the game once.
    const std::filesystem::path statsFile;
    std::map<std::string, WeaponStats> statsOf;

    // Kill banners: those of all collections are read once, in the background. For a skin not in the list yet (weapon read
    // later), only the list is rebuilt.
    KillBanner banner;
    std::string bannerError;
    const std::filesystem::path bannersFolder;
    bool readingSkull = false, listRebuilt = false;

    // The HUD of the game: its drawings and fonts are read once.
    GameHud gameHud;
    Countdown countdown;
    bool roundEnded = false;  // the end of this round was already heard
    std::string hudError;
    const std::filesystem::path hudFile;

    GameChat chat;
    double frameGap = 0;  // seconds of the last frame, however long

    // First person hands of the agents: a look of its own, the same for every weapon and knife.
    const std::filesystem::path handsFolder;
    void pollAgents();
    Scoreboard scoreboard;
    ReactionClock reactions;
    Training training;
    TrainingRecord record;
    double inputAt = 0;  // when the keys of this frame were read
    std::vector<Agent> agents;
    std::string agentInUse = "Wushu", agentLoading;  // Wushu: the name Jett has in the files
    std::future<std::shared_ptr<const Hands>> handsLoad;

    // Player
    Player player, previousPlayer;
    Player shown;  // the player now, between two steps: what the camera follows
    float yaw = 0, pitch = 0;
    Camera camera;
    float life = kFullLife, mended = 0;  // mended: see vitalsOf
    bool alive = true;  // decided once per frame, before the bots shoot
    int deaths = 0;
    double diedAt = 0;
    double matchTime = 0;  // seconds played since the match began
    bool triggerReleased = true, jumpRequested = false;

    // Keys: the current state, with the wheel valid for one frame.
    std::array<bool, kKeyCount> pressed{};
    // held: without the wheel, which the game presses and releases at once. It jumps, but it does not hold the jump.
    std::array<bool, kActionCount> valid{}, held{}, clicked{}, wasValid{};
    long mouseX = 0, mouseY = 0;  // counts of this frame
    bool hands = true;  // false: a test without keys or mouse walks by itself
    bool windowWasOpen = false;
    Toggle crouches, walks;
    bool slowly = false;  // walking, not running
    float handsPace = 0;  // with an ability in them: the share of the speed of how the player moves

    // Menus
    MenuKit kit{gameHud.art};
    SettingsTabs settingsTabs{kit, settings, renderer};
    CrosshairTab crosshairTab{kit, settings};
    SkinPictures pictures;
    TrainingPage trainingCharts{kit};
    TapPage tapPage{kit, settings};
    TapKeys taps;
    int page = MatchPage;
    std::array<int, kPages> subpage{};
    struct Shelf {
        std::string weapon, color;  // open in the Collection, and the skin being looked at
        bool agents = false;
        std::string agent;
    } shelf;
    // What the menu shows. When something else is chosen, this one goes away before the other comes.
    struct View {
        int page = 0;
        std::array<int, kPages> subpage{};
        Shelf shelf;
        std::string whole() const { return std::to_string(page) + '/' + shelf.weapon + (shelf.agents ? "/agents" : ""); }
        std::string key() const { return whole() + '/' + std::to_string(subpage[size_t(page)]); }
    } seen;
    double seenAt = -9, leftAt = -1;  // the last frame of the menu; since when it goes away, -1: it does not
    bool keepsSubtabs = false;  // the last change was between two pages of the same tab
    bool menuWasOpen = false, shopWasOpen = false;
    std::string cuesSaid;  // measured by the test, as the next one
    float menuPeak = 0;
    std::string bought;  // being read from the game: the buy menu waits for it

    // Clock
    Limiter limiter;
    double time = 0, startTime = 0, previousTime = 0, stepTime = 0;  // stepTime: time still to simulate
    float dt = 0;
    std::vector<float> durations;
    float averageFps = 0, worstFps = 0;
    double infoAt = 0;

    // Milliseconds of each part of the frame, and the memory of the program. The screen shows the average of the last half second.
    struct FrameCost { double game = 0, render = 0, gpu = 0; } costSum, cost;
    double frameStart = 0;
    float memoryMb = 0;
    GpuTimer gpuTimer;

    // Measured by the test
    struct Measures {
        long frames = 0;
        int maxVoices = 0, swaps = 0, shotsAgainst = 0;
        float soundPeak = 0, peakSpeed = 0, longestFrame = 0, damageTaken = 0;
        double drawMs = 0, stepMs = 0, pointsMs = 0, openingMs = 0;  // opening: from the call until the place can be played
        Vec3 handMin{1e9f, 1e9f, 1e9f}, handMax{-1e9f, -1e9f, -1e9f};
    } measures;

    bool testReloaded = false, testMatchSet = false;
    size_t testStep = 0;
};
