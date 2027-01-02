// The mods: what mod.txt says, what the player chose, and that the code of a mod does what it should and cannot do anything else.
#include "game/mods/mod_mesh.h"
#include "game/mods/mod_script.h"
#include "game/settings/keys.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>

namespace fs = std::filesystem;
static int failures = 0;
static void check(bool ok, const std::string& name) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", name.c_str());
    failures += !ok;
}

struct Fake : ModHost {
    Player me;
    std::vector<std::string> said, drawn, played;
    float mx = 0, my = 0, wounds = 0;
    int turns = 0;
    bool fires = false;
    double time() override { return 12.5; }
    std::string map() override { return "Ascent"; }
    Score score() override { return {7, 1, 20, 10, 3, 60}; }
    void say(const ModFile&, const std::string& t) override { said.push_back(t); }
    Player player() override { return me; }
    void setHealth(float h) override { me.health = h; }
    void push(const Vec3& v) override { me.vel = v; }
    void hurt(float d) override { me.health -= d; }
    Call called;
    int callBot(const Call& c) override { return called = c, c.at.x > 0 ? 9 : -1; }
    void dismissBot(int id) override { said.push_back("gone " + std::to_string(id)); }
    bool armBot(int id, const std::string& w) override { return id == 3 && w == "Vandal"; }
    std::optional<Order> told;
    bool order(int id, const Order* o) override { return told = o ? std::optional(*o) : std::nullopt, id == 3; }
    std::vector<std::string> bones() override { return {"Head"}; }
    std::optional<Matrix> bone(int id, const std::string& n) override { return n == "Head" && id < 5 ? std::optional(Matrix{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, float(id), 0, 0, 1}) : std::nullopt; }
    Numbers stats(const std::string& w) override { return w == "Vandal" ? Numbers{{"head", 160.f}, {"automatic", 1.f}} : Numbers{}; }
    bool changesStat(const std::string& n) override { return n == "head" || n == "automatic"; }
    Numbers changed;
    void changeStats(const ModFile&, const std::string&, const Numbers& to) override { changed = to; }
    std::vector<Shot> shots;
    bool shoot(const Shot& s) override { return shots.push_back(s), s.weapon.empty() || s.weapon == "Vandal"; }
    std::map<int, Block> solids;
    int block(const ModFile&, int id, const Block& b) override { return solids[id = id ? id : int(solids.size()) + 1] = b, id; }
    const Block* blockOf(const ModFile&, int id) override { return solids.contains(id) ? &solids[id] : nullptr; }
    void dropBlock(const ModFile&, int id) override { solids.erase(id); }
    void stop(const std::string& a) override { said.push_back("stop " + a); }
    void teleport(const Vec3& p) override { me.pos = p; }
    void look(float y, float p) override { me.yaw = y, me.pitch = p; }
    std::vector<Bot> bots() override { Bot b; b.id = 3, b.pos = at, b.head = at + Vec3{0, 0, 155}, b.health = 90, b.sees = true, b.name = "Jett", b.weapon = "Ghost"; return {b}; }
    Vec3 at{1, 2, 3};
    void hurtBot(int id, float d) override { wounds += id == 3 ? d : 0; }
    float fps() override { return 60; }
    void restart() override { said.push_back("restart"); }
    void send(const ModFile&, const std::string& n, const ModValue& v) override { said.push_back(n + std::to_string(v.index())); }
    bool setBotHealth(int id, float h) override { botLife = h; return id == 3; }
    void pushBot(int, const Vec3& v) override { botSpeed = v; }
    void teleportBot(int, const Vec3& p) override { at = p; }
    void stunBot(int, float s) override { stunned = s; }
    int aimedBot(float& d) override { return d = 500, 3; }
    std::vector<std::string> weapons() override { return {"Classic", "Vandal"}; }
    bool giveWeapon(const std::string& n) override { return n == "Vandal"; }
    void setAmmo(int a, int b) override { ammo = {a, b}; }
    Touch touch(const Vec3&, float r, float) override { return {r > 20, 2, {1, 0, 0}}; }
    void drive(const Vec3& p, const Vec3& v, bool on) override { me.pos = p, me.vel = v, me.onGround = on; }
    float between() override { return .5f; }
    void pose(const Matrix& m, const ModPose& p) override { posed = transformPoint(p.hand[1], m); }
    std::string mesh(const ModFile&, const std::string& n, const fs::path&, const Matrix& m, const ModLook& k) override { return drawn.push_back(n + k.part), meshAt = m, n == "bad.obj" ? "broken" : ""; }
    void shadow(const Matrix&, float) override { drawn.push_back("shadow"); }
    Pieces last;
    std::vector<std::string> asked;
    int points(const ModFile&, const PointSource& s, std::shared_ptr<Points>& out) override {
        asked.push_back(s.kind == s.Weapon ? s.name : std::to_string(int(s.kind)) + " " + std::to_string(s.id));
        if (s.name == "Reading") return 0;
        if (s.name == "None") return -1;
        out = std::make_shared<Points>();
        out->size = {10, 20, 30};
        for (int k = 0; k < 3; k++) { SkinPoint p; p.p = {float(k), 5, float(9 - k)}; p.u = float(k) / 4; out->list.push_back(p); }
        kept.push_back(out);
        return 1;
    }
    std::vector<std::weak_ptr<Points>> kept;
    size_t alive() const { return size_t(std::count_if(kept.begin(), kept.end(), [](const auto& k) { return !k.expired(); })); }
    bool onBody(const Points& p, float, std::vector<Spot>& out) override {
        for (const SkinPoint& k : p.list) out.push_back({k.p + Vec3{100, 0, 0}, {}});
        return true;
    }
    void pieces(Pieces&& p) override { last = std::move(p); }
    bool whole(const std::shared_ptr<Points>&, const Vec3& at) override { return at.x > 0; }
    Object object(const Vec3&, const Vec3& to) override { return to.x > 0 ? Object{4, {1, 2, 3}, {50, 60, 70}} : Object{}; }
    int doubting() override { return 2; }
    std::string keyOf(const std::string& a) override { return a == "crouch" ? "Left Ctrl" : ""; }
    int loop(const ModFile&, const fs::path& f) override { return played.push_back(f.filename().string()), 5; }
    void shapeLoop(const ModFile&, int id, float v, float p) override { shaped = {id, v, p}; }
    void endLoop(const ModFile&, int) override { shaped = {}; }
    void playMusic(const ModFile&, const fs::path& f) override { song = f.filename().string(); }
    void shapeMusic(const ModFile&, float, bool) override {}
    Music music(const ModFile&) override { return {.plays = !song.empty(), .beat = .25f}; }
    Vec3 posed;
    Matrix meshAt{};
    std::tuple<int, float, float> shaped;
    std::string song;
    Ray ray(const Vec3& a, const Vec3& b, bool) override { return {true, (a + b) * .5f, {0, 0, 1}}; }
    void effect(bool b, const Vec3&) override { said.push_back(b ? "blood" : "sparks"); }
    bool soundAt(const ModFile&, const fs::path& f, const Vec3&, float) override { return played.push_back(f.filename().string()), true; }
    View view() override { return {{0, 0, 160}, 0, 0}; }
    void setView(const View* v) override { viewed = v != nullptr; }
    void shake(float s) override { shaken = s; }
    bool rawDown(int k) override { return k == 'F'; }
    void press(const std::string& a) override { said.push_back("press " + a); }
    void polygon(const std::vector<float>& p, const ModPaint&) override { drawn.push_back("polygon" + std::to_string(p.size())); }
    float botLife = 0, stunned = 0, shaken = 0;
    Vec3 botSpeed;
    std::pair<int, int> ammo;
    bool viewed = false;
    bool clear(const Vec3&, const Vec3&) override { return true; }
    bool onScreen(const Vec3& p, float& x, float& y) override { return x = p.x, y = p.y, p.z > 0; }
    bool down(const std::string& a) override { return a == "fire" && fires; }
    void mouse(float& x, float& y, int& w) override { x = mx, y = my, w = turns; }
    bool sound(const ModFile&, const fs::path& f, float) override { return played.push_back(f.filename().string()), true; }
    bool cue(const std::string& n) override { return n == "hover" || n == "open" || n == "equip"; }
    float width() override { return 1920; }
    float textWidth(const std::string& t, const ModPaint& p) override { return float(t.size()) * p.size; }
    void text(const std::string& t, float, float, const ModPaint&) override { drawn.push_back(t); }
    void rect(float, float, float, float, const ModPaint&) override { drawn.push_back("rect"); }
    void circle(float, float, float, const ModPaint&) override {}
    void arc(float, float, float, float, float, const ModPaint&) override { drawn.push_back("arc"); }
    void line(float, float, float, float, const ModPaint&) override {}
    bool image(const ModFile&, const std::string& n, const fs::path&, float, float, float, float, const ModPaint&) override { return drawn.push_back(n), true; }
};

static void write(const fs::path& f, const std::string& t) {
    fs::create_directories(f.parent_path());
    std::ofstream(f, std::ios::binary) << t;
}

int main(int, char**) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    const fs::path all = fs::temp_directory_path() / "valengine_mods_tests";
    std::error_code e;
    fs::remove_all(all, e);
    const std::string head = "name = One\nversion = 1.2\n";
    const auto make = [&](const std::string& code, const std::string& more = "") {
        write(all / "one/mod.txt", head + more);
        write(all / "one/main.lua", code);
        return readMod(all / "one");
    };

    // mod.txt
    ModFile m = make("", "about = a = b\n# nothing\nkey go = Go | t\nkey other = Other | Mouse Button 4\nswitch s = Is | on\nnumber n = How much | 2 | 1 | 3\nchoice c = Which | B | A, B\n");
    check(m.error.empty() && m.name == "One" && m.version == "1.2" && m.about == "a = b" && m.options.size() == 5, "mod.txt is read " + m.error);
    check(m.option("go")->standard == 'T' && m.option("other")->standard == 5 && m.option("s")->standard == 1 && m.option("c")->standard == 1, "the options begin where it says");
    check(make("", "number n = Bad | 5\n").error.starts_with("mod.txt:3:"), "an error says its line");
    check(!make("", "api = 99\n").error.empty() && !make("", "what\n").error.empty() && !make("", "key k = K | Nothing\n").error.empty(), "what is wrong is refused");
    check(!readMod(all / "none").error.empty(), "a folder without mod.txt");
    check(newModFolder(all, "My Mod! 2").filename() == "my-mod-2" && newModFolder(all, "One").filename() == "one-2" && newModFolder(all, "../..").filename() == "mod", "the folder of a new one");

    // paths
    write(all / "secret.txt", "x");
    for (const char* bad : {"../secret.txt", "a/../../secret.txt", "C:/Windows/win.ini", "/secret.txt", "..\\secret.txt", "", "a//b", ".", "x/..", "main.lua:stream", "//server/x"})
        check(modPath(all / "one", bad).empty(), std::string("out of its folder: ") + bad);
    check(!modPath(all / "one", "art/icon 1.png").empty(), "a file of its folder");

    // what was chosen
    ModChoices c;
    c.author = "Me";
    c.given = {"example"};
    c.mods["one"].on = true;
    c.mods["one"].options = {{"n", 99.f}, {"go", 70.f}};
    c.mods["one"].saved = {{"t", std::string("a\tb\\\nc")}, {"n", 1234567.25}, {"is", true}, {"", std::string()}};
    c.mods["two"];
    check(c.write(all / "mods.txt"), "the choices are written");
    ModChoices back;
    check(back.read(all / "mods.txt") && back.author == "Me" && back.given == c.given && back.mods["one"].on && !back.mods["two"].on && back.mods["one"].saved == c.mods["one"].saved, "and read again");
    m = make("", "number n = How much | 2 | 1 | 3\nkey go = Go | T\n");
    check(back.value(m, *m.option("n")) == 3 && back.value(m, *m.option("go")) == 70, "what is out of the limits goes back to them");

    // the code
    Fake host;
    const auto run = [&](const std::string& code, const std::string& more = "") {
        auto s = std::make_unique<ModScript>(make(code, more), host, c);
        s->start();
        return s;
    };
    c.mods.clear();
    auto s = run("local n = 0\nfunction on_start() game.say('hi') end\nfunction on_kill(k) n = n + 1; game.say(k.weapon .. n .. tostring(k.headshot)) end\nfunction on_update(dt) player.set_health(player.get().health + dt) end");
    host.me.health = 50;
    s->event("on_kill", {}, {{"weapon", std::string("Vandal")}, {"headshot", true}});
    s->update(.5f);
    check(s->runs() && host.said == std::vector<std::string>{"hi", "Vandal1true"} && host.me.health == 50.5f, "events and the player " + s->error);
    s = run("print(1, 'a', nil) timer.after(1, function() print('once') end) local k k = timer.every(.5, function() print('again') end) timer.after(1.7, function() timer.cancel(k) end)");
    for (int i = 0; i < 40; i++) s->update(.1f);
    check(s->log.size() == 5 && s->log[0] == "1  a  nil", "print and the timers");
    s = run("print(option.n, option.s, option.c) function on_option(w, v) print(w, v) end", "number n = N | 2 | 1 | 3\nswitch s = S | on\nchoice c = C | B | A, B\n");
    check(s->log.size() == 1 && s->log[0] == "2  true  B", "the options " + s->error);
    check(!run("option.n = 3", "number n = N | 2 | 1 | 3\n")->runs() && !run("print(option.no)")->runs(), "which the mod cannot change, and have to exist");
    s = run("for _, b in ipairs(bots.list()) do bots.hurt(b.id, b.health) print(b.head.z, game.on_screen(b.x, b.y, b.z)) end player.push(1, 2, 3) player.set_speed(99)");
    check(host.wounds == 90 && s->log[0] == "158  1.0  2.0" && host.me.vel.z == 3 && s->rules[RuleSpeed] == 5, "the bots and the movement " + s->error);
    s = run("save.set('best', 5) save.set('t', 'x') save.set('gone', nil) print(save.get('best'), save.get('no', 'nothing'))");
    check(s->keeps && s->log[0] == "5  nothing" && std::get<double>(c.mods["one"].saved["best"]) == 5, "what it saves");
    check(!run("save.set('t', print)")->runs() && !run("for i = 1, 999 do save.set('k' .. i, i) end")->runs(), "and what it cannot");
    c.mods.clear();
    write(all / "one/parts/more.lua", "return {two = 2}");
    check(run("print(include('parts/more.lua').two)")->log[0] == "2", "another file of the mod");
    s = run("function on_draw() draw.text('a', 1, 2, {color = '#FF000080', align = 'center'}) draw.image('a.png', 1, 1, 9, 9) end");
    host.drawn.clear();
    s->draw();
    check(s->runs() && host.drawn == std::vector<std::string>{"a", "a.png"}, "drawing " + s->error);
    check(!run("draw.rect(1, 2, 3, 4)")->runs(), "only inside on_draw");
    s = run("function on_draw() while true do draw.rect(1, 2, 3, 4) end end");
    s->draw();
    check(!s->runs() && s->error.find("drawings") != s->error.npos, "and not without end");

    // rules, windows, tables and everything else
    s = run("rules.set('damage', 2) rules.set('infinite_ammo', true) rules.set('bots', 99) print(rules.get('damage'), rules.get('infinite_ammo'), rules.get('bots'), rules.get('recoil')) player.set_speed(2)");
    check(s->runs() && s->log[0] == "2  true  12  1", "the rules " + s->error);
    ModRules both = standardRules();
    joinRules(both, s->rules);
    joinRules(both, s->rules);
    check(both[RuleDamage] == 4 && both[RuleBots] == 12 && both[RuleSpeed] == 4 && both[RuleRecoil] == 1, "of several mods together");
    check(!run("rules.set('nothing', 1)")->runs() && !run("rules.set('damage', true)")->runs() && !run("rules.set('invincible', 1)")->runs(), "and the ones that do not exist");
    s = run("local t = {name = 'a\"b\\\\c\\n', list = {1, 2.5, true}, inside = {x = {y = -3}}} save.set('t', t) local r = save.get('t') print(r.name == t.name, r.list[2], r.list[3], r.inside.x.y, #util.decode('[]'))");
    check(s->log.size() == 1 && s->log[0] == "true  2.5  true  -3  0", "tables are saved " + s->error);
    check(!run("local t = {} t.t = t util.encode(t)")->runs() && !run("util.decode('{x')")->runs() && !run("util.decode(string.rep('[', 9999))")->runs() && !run("util.encode({print})")->runs(), "and the broken ones refused");
    c.mods.clear();
    s = run("print(util.round(2.345, 2), util.clamp(9, 0, 5), util.mix('#000000', '#FFFFFF', .5), util.rainbow(0), util.time(75), util.turn(350, 10), util.distance({x=0,y=3}, {x=4,y=0}), util.read('mod.txt'):sub(1, 4), util.read('no.txt'))");
    check(s->log.size() == 1 && s->log[0] == "2.35  5  #808080  #FF0000  1:15  20  5.0  name  nil", "the tools " + s->error + (s->log.empty() ? "" : s->log[0]));
    host.said.clear();
    s = run("game.restart() game.send('hey', 3) bots.set_health(3, 500) bots.push(3, 1, 2, 3) bots.teleport(3, 7, 8, 9) bots.stun(3, 2) weapon.set_ammo(30) print(weapon.give('Vandal'), weapon.give('Rock'), #weapon.list(), player.aims_at()) camera.set(1, 2, 3, 0, 0) camera.shake(2) world.effect('blood', 1, 2, 3) input.press('fire') print(input.key('f'), input.key('g'), world.ray(0, 0, 0, 10, 0, 0).distance, game.date().year > 2000, camera.get().z) print(world.explode(7, 8, 109, 300, 50))");
    check(s->runs() && host.said == std::vector<std::string>{"restart", "hey1", "blood", "press fire"} && host.botLife == 500 && host.botSpeed.z == 3 && host.at.x == 7 && host.stunned == 2 && host.ammo == std::pair{30, -1} && host.viewed && host.shaken == 2
            && s->log[0] == "true  false  2  3  500.0" && s->log[1] == "true  false  5  true  160" && s->log[2] == "1", "bots, weapons, camera and world " + s->error + (s->log.size() > 1 ? s->log[0] + " / " + s->log[1] : ""));
    s->event("on_nothing");
    host.at = {1, 2, 3};
    s = run("local v, on, n = 5, false, 0 function on_start() input.cursor(true) end function on_draw() ui.panel('T', 900, 500, 400, 300) if ui.button('B', 950, 530, 40, 40) then n = n + 1 end on = ui.toggle('S', 900, 600, 300, on) v = ui.slider('V', 900, 700, 400, v, 0, 10) print(n, on, util.round(v)) end");
    const auto click = [&](float x, float y) {
        host.mx = x / 1.2f, host.my = y / 1.2f, host.fires = true;
        s->update(.01f);
        host.mx = host.my = 0;
        s->draw();
        s->update(.01f);
        s->draw();
        host.fires = false;
        s->update(.01f);
        s->draw();
    };
    click(0, 0);
    click(0, 75);
    click(260, 100);
    check(s->runs() && s->grabs && s->log.back() == "1  true  10.0", "a window is used " + s->error + (s->log.empty() ? "" : s->log.back()));
    s->release();
    check(!s->grabs, "and closes with the menu");
    host.drawn.clear();
    s = run("function on_draw() draw.triangle(1, 1, 5, 5, 1, 9) draw.polygon({0, 0, 1, 1, 2, 2, 3, 3}, {color = '#FF0000'}) draw.rect(1, 1, 5, 5, {round = 4, color2 = '#000000'}) world.text('hi', 5, 5, 5) world.box(1, 1, 1, 9, 9, 9, {through = true}) world.ring(50, 0, 10, 30) world.line(1, 1, 1, 500, 1, 1) end");
    s->draw();
    check(s->runs() && host.drawn == std::vector<std::string>{"polygon6", "polygon8", "rect", "hi"}, "more drawings " + s->error);
    s = run("camera.set(1, 2, 3, 0, 0) rules.set('time', .2) function on_update() error('x') end");
    s->update(.1f);
    check(!host.viewed && s->rules == standardRules(), "what breaks gives the camera and the rules back");

    s = run("rules.set('no_hud', true) rules.set('damage', 3) rules.set('no_hud', nil) rules.set('damage', nil)");
    check(s->runs() && s->rules == standardRules(), "nil gives any rule back " + s->error);

    s = run("print(input.name('crouch'))");
    check(s->runs() && s->log.size() == 1 && s->log[0] == "Left Ctrl", "the name of a key " + s->error);

    // long lists
    const auto prints = [&](const std::string& code, const std::string& right) {
        s = run("local function p(l) local t = {} for k = 1, #l do t[k] = string.format('%g', util.round(l[k], 3)) end print(table.concat(t, ' ')) end " + code);
        const std::string got = s->log.empty() ? "" : s->log.back();
        check(s->runs() && got == right, code + " = " + got + " " + s->error);
    };
    prints("p(list.new({1, 2, 3}) * 2 + 1)", "3 5 7");
    prints("p(10 - list.new({1, 2, 3}) / list.count(3))", "9 9 9");
    prints("p(-list.count(3) % 2)", "1 0 1");
    prints("p((list.count(4) ^ 2):clamp(2, 10))", "2 4 9 10");
    prints("local l = list.count(4) p(l:above(2):pick(l, 0) + l:below(2):pick(9, l * 0))", "9 0 3 4");
    prints("local l = list.new({3, 1, 2}) p(l:order()) ", "2 3 1");
    prints("local l = list.new({3, 1, 2}) p(l:from(l:order()):into(l:order()))", "3 1 2");
    prints("local l = list.new({3, 1, 2}) print(l:sum(), l:lowest(), l:highest(), #l, l[2], l[4], list.new(0):lowest())", "6.0  1.0  3.0  3  1.0  nil  nil");
    prints("local l = list.new(3, 7) l[2] = 5 p(l:min(6):max(5.5))", "6 5.5 6");
    prints("p(list.new({0, 1}):atan(list.new({1, 0})):sin() + list.new({0, 4}):sqrt() + list.new({-1, 1}):abs():floor())", "1 4");
    prints("local a, b = list.random(5000, 1), list.random(5000, 2) print(a:lowest() >= 0, a:highest() < 1, math.abs(a:sum() / 5000 - .5) < .03, a[1] ~= b[1], a[1] == list.random(1, 1)[1])", "true  true  true  true  true");
    for (const char* bad : {"return list.new(3) + list.new(4)", "list.new(70000)", "list.new(-1)", "list.new(2)[3] = 1", "list.new({'a'})", "return list.new(2) + 'a'", "list.new(2):from(list.new({3}))", "list.new(2):into(list.new({0 / 0, 1}))",
             "list.new(2):pick(list.new(3), 1)", "local t = {} for k = 1, 1000 do t[k] = list.new(60000) end", "getmetatable(list.new(1)).__index = nil"}) {
        s = run(bad);
        check(!s->runs(), std::string("refused: ") + bad);
    }

    // the points of things, and many pieces at once
    host.kept.clear();
    s = run("local a = world.points('player') print(a.count, a.width, a.height, a.x[3], a.z[1]) print(world.points('weapon', 'Reading')) print(world.points('weapon', 'None')) world.points('bot', 3) "
        "local o = world.object(0, 0, 0, 5, 0, 0) print(o.id, o.z, o.height, world.object(0, 0, 0, -5, 0, 0)) print(bots.doubting()) "
        "function on_draw() local x, y, z, qx, qy, qz, qw = world.posed(a.model, .5) world.pieces({x = x, y = y, z = 50, size = a.size * 2, qw = qw, glow = .5, r = .5, color = '#FFFFFF', model = a.model, clear = 40}) world.whole(a.model, 1, 2, 3) end");
    s->draw();
    check(s->runs() && std::vector<std::string>(s->log.begin(), s->log.end()) == std::vector<std::string>{"3  10  30  2.0  9.0", "nil", "false", "4  3  70  nil", "2"}, "points " + s->error + (s->log.empty() ? "" : s->log[0] + "|" + s->log.back()));
    check(host.asked == std::vector<std::string>{"0 0", "Reading", "None", "1 3"}, "what it asks for");
    check(host.last.model && host.last.list.size() == 3 && host.last.list[2].p.x == 102 && host.last.list[2].p.z == 50 && host.last.list[1].size == 6 && host.last.list[1].u == .25f && host.last.list[0].color.x == .5f && host.last.clear == 40 && !host.last.glass, "and how they are drawn");
    host.last = {};
    s = run("function on_draw() world.pieces({x = list.count(5), glass = true, strong = .5, color = '#FF0000'}) end");
    s->draw();
    check(s->runs() && !host.last.model && host.last.list.size() == 5 && host.last.glass && host.last.strong == .5f && host.last.list[4].color.x == 1 && host.last.list[4].color.y == 0, "pieces of nothing " + s->error);
    host.kept.clear();
    s = run("for k = 1, 100 do world.points('player') end");
    check(s->runs() && host.alive() <= 16, "what it no longer uses goes " + s->error);
    s.reset();
    check(!host.alive(), "and all of it with the mod");
    s = run("local x = list.new({0, 0}) local part, nx, ny, nz = world.rays(x, x, x, x, x, x + 8, list.new({1, 0})) print(part[1], nz[1], part[2], nz[2])");
    check(s->runs() && s->log[0] == "0.5  1.0  1.0  0.0", "many lines " + s->error);
    for (const char* bad : {"world.points('tree')", "world.points('bot')", "local t = {} for k = 1, 17 do t[k] = world.points('player') end", "world.pieces({x = list.new(3)})", "function on_draw() world.pieces({x = 1}) end", "function on_draw() world.pieces({x = list.new(3), y = list.new(4)}) end",
             "function on_draw() world.pieces({x = list.new(4), model = world.points('player').model}) end", "function on_draw() world.pieces({x = list.new(20000)}) end", "function on_draw() for k = 1, 9 do world.pieces({x = list.new(16000)}) end end",
             "function on_draw() world.whole(world.points('player').model, 0, 0, 0) end", "function on_draw() world.posed(3) end", "world.rays(1, 2, 3, 4, 5, 6)"}) {
        s = run(bad);
        s->draw();
        check(!s->runs(), std::string("refused: ") + bad);
    }

    // models, places, steps and what goes on sounding
    s = run("local a = place.at(10, 0, 0, 90) local x, y = place.point(a, 1, 0, 0) local b = place.join(place.at(1, 0, 0), a) local r = place.join(a, place.inverse(a)) local u, v = place.point(place.around(0, 0, 0, 0, 0, 1, 90), 1, 0, 0) local _, _, up = place.point(place.at(0, 0, 0, 0, 90), 1, 0, 0) local _, _, low = place.point(place.at(0, 0, 0, 0, 0, 90), 0, 1, 0) print(util.round(x), util.round(y), util.round(b[11]), util.round(r[1]), util.round(r[10]), util.round(u), util.round(v), util.round(up), util.round(low))");
    check(s->log.size() == 1 && s->log[0] == "10.0  1.0  1.0  1.0  0.0  0.0  1.0  1.0  -1.0", "places " + s->error + (s->log.empty() ? "" : s->log[0]));
    s = run("rules.set('own_movement', true) function on_step(dt) player.drive(1, 2, 3 + dt, 4, 5, 6, false) end print(world.touch(0, 0, 0, 30, 100)) print(world.touch(0, 0, 0, 10, 100)) print(game.between())");
    s->event("on_step", {.5});
    check(s->runs() && s->rules[RuleOwnMovement] == 1 && host.me.pos.z == 3.5f && host.me.vel.z == 6 && !host.me.onGround && s->log[0] == "2.0  1.0  0.0  0.0" && s->log[1] == "nil" && s->log[2] == "0.5", "it moves the player " + s->error);
    host.drawn.clear();
    s = run("function on_draw() world.mesh('a.obj', place.at(7, 0, 0), {part = 'wheel', color = '#FF0000', glow = {lamp = 2}}) world.shadow(place.at(0, 0, 0), .5) player.pose(place.at(100, 0, 0), {seat = {0, 0, 80}, right_hand = {1, 2, 3}, bend = 20}) end");
    s->draw();
    check(s->runs() && host.drawn == std::vector<std::string>{"a.objwheel", "shadow"} && host.meshAt[12] == 7 && host.posed.x == 101, "models and the body " + s->error);
    for (const char* bad : {"world.mesh('bad.obj', place.at(0, 0, 0))", "world.mesh('../a.obj', place.at(0, 0, 0))", "world.mesh('a.obj', {1, 2})", "world.mesh('a.obj', place.at(0, 0, 0), {glow = {1}})",
             "player.pose(place.at(0, 0, 0), {seat = 3})", "for k = 1, 999 do world.mesh('a.obj', place.at(0, 0, 0)) end"}) {
        s = run("function on_draw() " + std::string(bad) + " end");
        s->draw();
        check(!s->runs(), std::string("refused: ") + bad);
    }
    host.played.clear();
    write(all / "one/songs/b.mp3", "x");
    write(all / "one/songs/a.mp3", "x");
    s = run("local n = sound.loop('e.wav', .5, 9) music.play(util.files('songs')[1]) print(n, #util.files('songs'), #util.files('none'), music.get().beat, music.get().playing)");
    check(s->runs() && host.played == std::vector<std::string>{"e.wav"} && host.shaped == std::tuple{5, .5f, 2.f} && host.song == "a.mp3" && s->log[0] == "5  2  0  0.25  true", "loops and music " + s->error);
    check(!run("util.files('..')")->runs() && !run("music.play('../a.mp3')")->runs(), "and only of its folder");
    const auto model = [&](const std::string& text, ModMesh& to, std::string& why) {
        write(all / "one/m.obj", text);
        why.clear();
        return readMesh(all / "one/m.obj", [&](const std::string& n) { return modPath(all / "one", n); }, to, why);
    };
    ModMesh mesh;
    std::string why;
    write(all / "one/m.mtl", "newmtl red\nKd 1 0 0\nPr 0.2\nPm 1\nnewmtl lamp\nKd 1 1 1\nKe 2 1 1\n");
    check(model("mtllib m.mtl\no body\nv 0 0 0\nv 1 0 0\nv 1 1 0\nv 0 1 0\nusemtl red\nf 1 2 3 4\no lamp one\nusemtl lamp\nf -4 -3 -2\no body\nf 1/1/1 2/2/2 3//3\n", mesh, why), "an .obj is read " + why);
    check(mesh.parts.size() == 2 && mesh.parts[0].count == 9 && mesh.parts[1].from == 9 && mesh.part("lamp one") == 1 && mesh.glow("lamp") == 0 && mesh.glows[0].strength == 2 && mesh.v[0].metal == 1 && mesh.v[0].color.y == 0
            && mesh.v[0].n.z == 1 && mesh.v[4].glow == 1, "with its parts, materials and normals");
    for (const char* bad : {"", "v 1 2\n", "f 1 2 3\n", "v 0 0 0\nf 1 1\n", "v 0 0 0\nf 1 1 9\n", "mtllib ../secret.txt\n", "v nan 0 0\n", "v 0 0 0\nf -9 1 1\n", "v 0 0 0\nf 99999999999999999999 1 1\n"})
        check(!model(bad, mesh, why) && !why.empty(), std::string("a broken .obj: ") + why);

    // what it cannot do
    s = run("local r = {} for _, n in ipairs({'io', 'os', 'package', 'require', 'debug', 'dofile', 'loadfile', 'load', 'loadstring', 'collectgarbage', 'warn'}) do if _G[n] ~= nil then r[#r + 1] = n end end print(#r, string.dump)");
    check(!s->log.empty() && s->log[0] == "0  nil", "no files, no programs, no compiled code");
    check(!run("include('../secret.txt')")->runs() && !run("sound.play('../../a.wav')")->runs() && !run("\x1bLua")->runs(), "nothing out of its folder");
    for (const char* slow : {"while true do end", "while true do pcall(function() while true do end end) end", "local c = coroutine.wrap(function() while true do end end) while true do pcall(c) end",
             "function f() return xpcall(f, f) end while true do f() end", "setmetatable({}, {__gc = function() while true do end end})"}) {
        auto one = std::make_unique<ModScript>(make(slow), host, c);
        one->limit = .05;
        const auto from = std::chrono::steady_clock::now();
        one->start();
        const bool stopped = !one->runs();
        const bool isGc = std::string(slow).find("__gc") != std::string::npos;
        one.reset();
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count();
        check((stopped || isGc) && took < 1.5, std::string("stops alone: ") + slow);
    }
    check(!run("local t = {} while true do t[#t + 1] = string.rep('x', 1000000) .. #t end")->runs(), "the memory has an end");
    check(!run("string.rep('x', 1 << 40)")->runs() && !run("local t = {} t[1] = nil + 1")->runs(), "errors");
    s = run("function on_update() error('bad') end function on_start() input.grab(true) player.set_gravity(.1) end");
    check(s->grabs && s->rules[RuleGravity] < .2f, "it takes the mouse");
    s->update(.1f);
    check(!s->runs() && !s->grabs && s->rules[RuleGravity] == 1 && s->error == "main.lua:1: bad", "what breaks gives everything back: " + s->error);
    check(!run("player.teleport(0/0, 0, 0)")->runs() && !run("player.push(1e300, 0, 0)")->runs(), "no broken numbers in the game");
    s = run("function on_pause() print('p') end input.grab(true)", "key k = K | T\n");
    s->press("k", true);
    s->release();
    check(!s->grabs && s->log.size() == 1, "the menu takes the mouse back " + s->error);
    host.said.clear();
    ModScript looked(make("game.say('no')"), host, c);
    check(looked.check() && !looked.runs() && host.said.empty(), "read without running");
    ModScript wrong(make("x ="), host, c);
    check(!wrong.check() && !wrong.error.empty(), "and what is wrong shows");
    s = run("x = ");
    check(s->error.starts_with("main.lua:1:"), "what is badly written: " + s->error);

    // what is about to happen: changed, multiplied or refused
    {
        using Question = ModScript::Question;
        const Question shot{{{"weapon", std::string("Vandal")}, {"first", true}}, "bullets", {{{"dx", 1.}, {"damage", 1.}, {"through", false}}}, {{"dx", 0.}, {"damage", 1.}, {"through", false}}};
        s = run("function on_fire(s) s.bullets[1].dx = 5 table.insert(s.bullets, {dx = 2, through = true}) end");
        Question q = shot;
        check(s->ask("on_fire", q) && q.list.size() == 2 && std::get<double>(q.list[0][0].second) == 5 && std::get<double>(q.list[1][0].second) == 2
            && std::get<double>(q.list[1][1].second) == 1 && std::get<bool>(q.list[1][2].second), "a bullet turned, and one more " + s->error);
        s = run("function on_fire(s) s.bullets = {} end");
        q = shot;
        check(s->ask("on_fire", q) && q.list.empty(), "no bullets");
        s = run("function on_fire() return false end");
        q = shot;
        check(!s->ask("on_fire", q), "refused");
        s = run("function on_damage(h) if h.headshot then h.damage = h.damage * 2 else return false end end");
        Question head{{{"damage", 40.}, {"headshot", true}}, nullptr, {}, {}}, body{{{"damage", 40.}, {"headshot", false}}, nullptr, {}, {}};
        check(s->ask("on_damage", head) && std::get<double>(head.table[0].second) == 80 && !s->ask("on_damage", body), "only the head");
        s = run("function on_damage(h) h.damage = 'a lot' end");
        check(s->ask("on_damage", head) && !s->runs() && s->error.find("damage") != std::string::npos, "a wrong value stops the mod, and not the game: " + s->error);
        s = run("function on_fire(s) for k = 1, 100 do s.bullets[k] = {} end end");
        q = shot;
        s->ask("on_fire", q);
        check(!s->runs() && q.list.size() == 1, "not thousands of bullets");
        s = run("function on_fire(s) while true do end end");
        q = shot;
        check(s->ask("on_fire", q) && !s->runs(), "one that never ends");

        s = run("local id = world.block({x = 10, y = 20, z = 30, width = 50, color = '#FFFFFF', stops = 'people'}) world.block(id, {height = 5}) "
                "weapon.shoot(0, 0, 0, 0, 3, 0, {through = true, damage = 2}) assert(weapon.set('Vandal', {head = 10, automatic = false})) assert(not weapon.set('Spoon', {})) "
                "assert(bots.spawn(5, 0, 0, {yaw = 90, health = 20}) == 9 and bots.spawn(-5, 0, 0) == nil) assert(bots.order(3, {go = {x = 1, y = 2, z = 3}, fire = false})) "
                "assert(bots.bone('player', 'Head')[10] == -1 and bots.bone(7, 'Head') == nil) assert(weapon.stats('Vandal').automatic == true)");
        check(s->runs() && host.solids.size() == 1 && host.solids[1].size.z == 5 && host.solids[1].size.x == 50 && host.solids[1].place[14] == 30 && host.solids[1].stops == ModHost::Block::People, "a block, and a change in it " + s->error);
        check(host.shots.size() == 1 && host.shots[0].dir.y == 1 && host.shots[0].through && host.changed.at("automatic") == 0 && host.told && host.told->go && host.told->fire == ModHost::Order::Never, "a bullet, numbers and an order");
        check(!run("world.block({wide = 5})")->runs() && !run("weapon.set('Vandal', {taste = 1})")->runs() && !run("bots.order(3, {go = 5})")->runs(), "a name nobody knows is said");
        host.said.clear();
    }

    // everything a mod can call is in the documentation, and every example of it runs
    for (const char* name : {"MODS.md"}) {
        std::ifstream f(fs::path(MODS_FOLDER).parent_path() / "docs" / name, std::ios::binary);
        const std::string text{std::istreambuf_iterator<char>(f), {}};
        std::string missing;
        host.said.clear();
        s = run("for _, t in ipairs({'game', 'player', 'bots', 'input', 'sound', 'save', 'timer', 'draw', 'rules', 'weapon', 'camera', 'world', 'ui', 'util', 'place', 'music', 'list'}) do for n in pairs(_G[t]) do game.say(t .. '.' .. n .. '(') end end");
        for (const std::string& n : host.said)
            if (text.find('`' + n) == text.npos) missing += ' ' + n;
        for (const ModRule& r : kModRuleInfos)
            if (text.find("| `" + std::string(r.name) + "` |") == text.npos) missing += std::string(" ") + r.name;
        check(host.said.size() > 80 && missing.empty(), std::string(name) + " has everything:" + missing);
        int examples = 0;
        for (size_t at = text.find("```\n"); at != text.npos; at = text.find("```\n", at + 4)) {
            const size_t end = text.find("```", at + 4);
            const std::string code = text.substr(at + 4, end - at - 4);
            at = end;
            if (code.starts_with("name = ")) continue;  // a mod.txt
            s = run(code, "key k = K | T\n");
            s->press("k", true);
            s->event("on_kill", {}, {{"weapon", std::string("Vandal")}, {"headshot", true}, {"bot", 3.}});
            ModScript::Question hit{{{"damage", 40.}, {"headshot", false}, {"health", 100.}, {"bot", 3.}, {"weapon", std::string("Vandal")}}, nullptr, {}, {}};
            s->ask("on_damage", hit);
            ModScript::Question against{{{"damage", 40.}, {"landed", true}, {"bot", 3.}, {"x", 0.}, {"y", 0.}, {"z", 0.}, {"dx", 1.}, {"dy", 0.}, {"dz", 0.}}, nullptr, {}, {}};
            s->ask("on_shot_at", against);
            const ModScript::Fields bullet{{"x", 0.}, {"y", 0.}, {"z", 0.}, {"dx", 1.}, {"dy", 0.}, {"dz", 0.}, {"damage", 1.}, {"through", false}};
            ModScript::Question shot{{{"weapon", std::string("Vandal")}, {"spread", 1.}, {"first", true}}, "bullets", {bullet}, bullet};
            s->ask("on_fire", shot);
            s->event("on_shot", {}, {{"x", 0.}, {"y", 0.}, {"z", 0.}, {"dx", 1.}, {"dy", 0.}, {"dz", 0.}, {"nx", -1.}, {"ny", 0.}, {"nz", 0.}, {"landed", true}, {"extra", false}, {"weapon", std::string("Vandal")}});
            s->event("on_start");
            s->event("on_hit", {}, {{"damage", 40.}, {"bot", 3.}});
            s->event("on_bot_spawn", {3.});
            s->event("on_message", {std::string("points"), 5., std::string("one")});
            s->event("on_death");
            s->event("on_step", {1. / 128});
            s->event("on_camera", {.01});
            s->update(.1f);
            s->draw();
            examples++;
            check(s->runs(), std::string(name) + ", example " + std::to_string(examples) + ": " + s->error);
        }
        check(examples >= 9, "the examples");
    }
    c.mods.clear();

    // the ones that come with the game
    for (const auto& f : fs::directory_iterator(MODS_FOLDER)) {
        Fake h;
        h.me.health = 100;
        h.me.alive = true;
        ModChoices none;
        ModScript one(readMod(f.path()), h, none);
        one.start();
        for (int k = 0; k < 5; k++) {
            one.update(.1f);
            one.draw();
        }
        for (const ModOption& o : one.file.options)
            if (o.kind == ModOption::Key) one.press(o.id, true);
        for (int k = 0; k < 50; k++) one.update(.1f), one.draw();
        one.event("on_kill", {}, {{"weapon", std::string("Vandal")}, {"headshot", true}, {"distance", 10.}, {"bot", 1.}});
        one.event("on_death");
        one.update(.1f);
        one.draw();
        check(one.runs(), one.file.name + " works: " + one.error);
    }
    fs::remove_all(all, e);
    std::printf(failures ? "%d failed\n" : "all passed\n", failures);
    return failures != 0;
}
