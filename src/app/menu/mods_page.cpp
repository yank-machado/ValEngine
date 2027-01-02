// The page of the mods: the ones installed, with their options and what they say; a new one; and how they are made, which is docs/MODS.md.
#include "app/app.h"
#include "app/file_picker.h"
#include "app/hud_style.h"
#include "app/mods.h"
#include <windows.h>
#include <shellapi.h>
#include <algorithm>

namespace fs = std::filesystem;

namespace {
    constexpr float kLeft = 44, kWide = 388, kTop = 191, kEnd = 953, kStage = 476, kAside = 76, kHigh = 84;
    enum { Installed, Create, Help };

    std::string upper(std::string t) {
        for (char& c : t) c = char(std::toupper(static_cast<unsigned char>(c)));
        return t;
    }

    void openFolder(const fs::path& p) {
        if (!ui.unattended) ShellExecuteW(nullptr, L"open", L"explorer.exe", (L"\"" + p.wstring() + L"\"").c_str(), nullptr, SW_SHOW);
    }

    // Never by what Windows opens .lua with: where Lua is installed, that would run it.
    void edit(const fs::path& p) {
        if (!ui.unattended) ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + p.wstring() + L"\"").c_str(), nullptr, SW_SHOW);
    }

    // A page of docs/MODS.md: each "## " is a topic.
    struct Passage {
        enum Kind { Text, Bullet, Code, Row } kind = Text;
        std::string text, more;  // more: the second column of a Row
        bool head = false;       // the first row of a table
    };
    struct Topic {
        std::string name;
        std::vector<Passage> blocks;
    };

    std::string bare(std::string t) {
        std::erase(t, '`');
        const size_t a = t.find_first_not_of(' '), b = t.find_last_not_of(' ');
        return a == t.npos ? "" : t.substr(a, b - a + 1);
    }

    std::vector<Topic> topicsOf(const std::string& text) {
        std::vector<Topic> r;
        std::stringstream s(text);
        bool code = false, table = false;
        for (std::string l; std::getline(s, l);) {
            if (!l.empty() && l.back() == '\r') l.pop_back();
            if (l.starts_with("## ")) {
                r.push_back({l.substr(3), {}});
                continue;
            }
            if (r.empty()) continue;
            auto& blocks = r.back().blocks;
            if (l.starts_with("```")) {
                code = !code;
                if (code) blocks.push_back({Passage::Code, "", "", false});
                continue;
            }
            if (code) {
                blocks.back().text += (blocks.back().text.empty() ? "" : "\n") + l;
                continue;
            }
            if (l.starts_with("|")) {
                const size_t cut = l.find(" | ");
                if (cut == l.npos || l.starts_with("| ---")) continue;  // the line under the titles
                const size_t end = l.rfind('|');
                blocks.push_back({Passage::Row, bare(l.substr(1, cut - 1)), bare(l.substr(cut + 3, end - cut - 3)), !table});
                table = true;
                continue;
            }
            table = false;
            if (l.empty()) continue;
            const bool counts = l.size() > 2 && std::isdigit(static_cast<unsigned char>(l[0])) && l[1] == '.';
            if (l.starts_with("- ")) blocks.push_back({Passage::Bullet, bare(l.substr(2)), "-", false});
            else if (counts) blocks.push_back({Passage::Bullet, bare(l.substr(2)), l.substr(0, 1), false});
            else blocks.push_back({Passage::Text, bare(l), "", false});
        }
        return r;
    }

    const std::vector<Topic>& topics() {
        static const std::vector<Topic> all = topicsOf(embedded(L"MODS_EN"));
        return all;
    }
}

void App::modsPage() {
    showcase.leaveSkin();
    int& sub = subpage[ModsPage];
    sub = std::clamp(sub, 0, 2);
    kit.subtabs({"INSTALLED", "CREATE", "DOCUMENTATION"}, sub);
    if (!ui.dropped.empty()) installMod(std::exchange(ui.dropped, {}));
    sub == Installed ? modsInstalled() : sub == Create ? modsCreate() : modsHelp();
}

// A folder let go over the page. It comes turned off: it is code of someone else.
void App::installMod(const fs::path& from) {
    Mods& m = mods;
    std::error_code e;
    if (!fs::is_regular_file(from / "mod.txt", e)) {
        m.notice = "Drop the folder of a mod, the one with mod.txt inside. If it came in a ZIP, extract it first.";
        return;
    }
    const std::u8string name = from.filename().u8string();
    const fs::path home = fs::weakly_canonical(modsFolder(), e), to = newModFolder(modsFolder(), std::string(name.begin(), name.end()));
    if (fs::weakly_canonical(from, e).parent_path() == home) {
        m.notice = "This mod is already here.";
        return;
    }
    fs::create_directories(modsFolder(), e);
    fs::copy(from, to, fs::copy_options::recursive | fs::copy_options::skip_symlinks, e);
    if (e) {
        m.notice = "The folder could not be copied.";
        return;
    }
    m.notice = "Installed. Turn it on when you want it.";
    m.open = to.filename().string();
    m.scanned = -9;
    subpage[ModsPage] = Installed;
}

void App::modsInstalled() {
    Mods& m = mods;
    HudArt& art = kit.art;
    if (!m.list.empty() && !modFile(m.open)) m.open = m.list.front().id;
    kit.beginArea("mods", {kLeft, kTop}, {kWide, kEnd - 64 - kTop});
    for (size_t k = 0; k < m.list.size(); k++) {
        const ModFile& f = m.list[k];
        const ImVec2 at{kLeft, kit.areaTop() + float(k) * (kHigh + 8)};
        if (!kit.shows(at.y, kHigh)) continue;
        const bool isOpen = f.id == m.open, isOn = m.choices.mods[f.id].on;
        const auto live = m.live.find(f.id);
        const bool broken = !f.error.empty() || (live != m.live.end() && !live->second.script->error.empty());
        ImGui::PushID(f.id.c_str());
        if (kit.zone("mod", at, {kWide, kHigh})) m.open = f.id, m.notice.clear();
        ImGui::PopID();
        art.rect(at, {kWide, kHigh}, MenuKit::cream((isOpen ? .2f : .07f) + .08f * kit.warm() + .08f * kit.held()));
        kit.border(at, {kWide, kHigh}, MenuKit::cream(isOpen ? 1.f : kit.warm(.16f, .6f)));
        art.rect(at, {4, kHigh}, broken ? MenuKit::red() : isOn ? MenuKit::green() : MenuKit::cream(.25f));
        art.text(HudArt::Title, 17, {at.x + 24, at.y + 14}, kit.shortened(HudArt::Title, 17, upper(f.name), kWide - 110), MenuKit::cream());
        art.text(HudArt::Regular, 9.5f, {at.x + 24, at.y + 50}, kit.shortened(HudArt::Regular, 9.5f, f.author.empty() ? f.id : "by " + f.author, kWide - 110), MenuKit::cream(.6f));
        kit.middle(HudArt::Medium, 10, {at.x + kWide - 42, at.y + kHigh / 2}, broken ? "ERROR" : isOn ? "ON" : "OFF", broken ? MenuKit::red() : isOn ? MenuKit::green() : MenuKit::cream(.5f));
    }
    kit.endArea(std::max(1.f, float(m.list.size()) * (kHigh + 8) - 8));
    if (kit.button("OPEN MODS FOLDER", {kLeft, kEnd - 52}, {kWide, 52})) {
        std::error_code e;
        fs::create_directories(modsFolder(), e);
        openFolder(modsFolder());
    }

    const float wide = kit.width() - kAside - kStage;
    const ModFile* f = modFile(m.open);
    if (!f) {
        art.text(HudArt::Title, 33, {kStage, 176}, "NO MODS", MenuKit::cream());
        kit.paragraph(HudArt::Regular, 11, {kStage, 232}, 700, "Make one in CREATE, or drop the folder of one here.", MenuKit::cream(.7f));
        return;
    }
    const bool isOn = m.choices.mods[f->id].on;
    const auto live = m.live.find(f->id);
    const ModScript* script = live == m.live.end() ? nullptr : live->second.script.get();
    const std::string error = script && !script->error.empty() ? script->error : f->error;
    art.text(HudArt::Title, 33, {kStage, 176}, kit.shortened(HudArt::Title, 33, upper(f->name), wide), MenuKit::cream());
    art.text(HudArt::Regular, 10.5f, {kStage, 232}, (f->author.empty() ? "" : "by " + f->author + "     ") + (f->version.empty() ? "" : "version " + f->version + "     ") + "folder " + f->id, MenuKit::cream(.5f));
    float y = 262;
    if (!f->about.empty()) y += kit.paragraph(HudArt::Regular, 11.5f, {kStage, y}, wide, f->about, MenuKit::cream(.85f)) + 14;
    if (!error.empty()) {
        constexpr float kIn = 16;
        const float tall = 46 + 20 * float(1 + error.size() * 9 / size_t(wide));
        art.rect({kStage, y}, {wide, tall}, MenuKit::red(.14f));
        art.rect({kStage, y}, {4, tall}, MenuKit::red());
        art.text(HudArt::Medium, 10, {kStage + kIn, y + 10}, "STOPPED BY AN ERROR", MenuKit::red());
        kit.paragraph(HudArt::Regular, 11, {kStage + kIn, y + 32}, wide - 2 * kIn, error, MenuKit::cream());
        y += tall + 14;
    }
    if (!m.notice.empty()) y += kit.paragraph(HudArt::Regular, 11, {kStage, y}, wide, m.notice, MenuKit::green()) + 12;

    // the options, and next to them what it prints
    constexpr float kConsole = 420;
    const float bottom = kEnd - 72, rows = wide - kConsole - 28;
    const ModFile file = *f;  // what follows may read the folder again
    kit.beginPanel(("options" + file.id).c_str(), {kStage, y}, {rows, bottom - y});
    kit.section("OPTIONS");
    if (file.options.empty()) kit.note("This mod has nothing to choose.");
    for (const ModOption& o : file.options) {
        const float was = m.choices.value(file, o);
        float v = was;
        ImGui::PushID(o.id.c_str());
        if (o.kind == ModOption::Switch) kit.onOff(o.name.c_str(), v);
        else if (o.kind == ModOption::Number) kit.slider(o.name.c_str(), v, o.least, o.most, o.most - o.least > 20 ? 0 : 2);
        else if (o.kind == ModOption::Choice) {
            int which = int(v);
            if (kit.dropdown(o.name.c_str(), which, o.choices)) v = float(which);
        } else {
            const bool waits = ui.captureAction == kActionCount && m.keyOf == o.id;
            std::string now = waits ? "Press a key..." : v > 0 ? keyName(int(v)) : "No key";
            for (int a = 0; a < kActionCount && v > 0 && !waits; a++)
                if (settings.keys.t[size_t(a)][0] == int(v) || settings.keys.t[size_t(a)][1] == int(v)) now += " (also " + std::string(kActionInfos[size_t(a)].name) + ")";
            const int chosen = kit.actions(o.name, now, {"CHANGE", "CLEAR"}, (waits ? 1u : 0u) | (v > 0 ? 0u : 2u));
            if (chosen == 0) {
                m.keyOf = o.id;
                ui.captureAction = kActionCount;
                ui.captureReleased = false;
            } else if (chosen == 1) v = 0;
        }
        ImGui::PopID();
        if (v != was) setMod(file, o, v);
    }
    if (!file.options.empty() && kit.buttons({"RESET OPTIONS"}) == 0) {
        m.choices.mods[file.id].options.clear();
        m.changed = true;
        restartMod(file.id);
    }
    kit.endList();

    const float x = kStage + rows + 28, u = art.unit();
    art.text(HudArt::Title, 18, {x, y + 2}, "CONSOLE", MenuKit::cream());
    const ImVec2 at{x, y + 36}, size{kConsole, bottom - y - 36};
    art.rect(at, size, {0, 0, 0, .35f});
    kit.border(at, size, MenuKit::cream(.16f));
    if (!script || script->log.empty())
        kit.paragraph(HudArt::Regular, 10, {at.x + 14, at.y + 12}, size.x - 28, !isOn ? "The mod is off." : level.isMenu ? "What the mod prints shows up here during a match." : "What the mod prints shows up here. In the code: print(\"hi\")", MenuKit::cream(.5f));
    else {
        const size_t fit = size_t(std::max(1.f, (size.y - 20) / 22)), from = script->log.size() > fit ? script->log.size() - fit : 0;
        art.list()->PushClipRect({at.x * u, at.y * u}, {(at.x + size.x) * u, (at.y + size.y) * u}, true);
        for (size_t k = from; k < script->log.size(); k++)
            art.list()->AddText(hud::codeFont(), 16 * u, {(at.x + 14) * u, (at.y + 10 + 22 * float(k - from)) * u}, MenuKit::cream(.85f).packed(), script->log[k].c_str());
        art.list()->PopClipRect();
    }

    constexpr float kButton = 190;
    const float line = kEnd - 52;
    if (kit.button(isOn ? "TURN OFF" : "TURN ON", {kStage, line}, {kButton, 52}, isOn ? MenuKit::Look::Plain : MenuKit::Look::Main, isOn || file.error.empty())) turnMod(file.id, !isOn);
    if (kit.button("EDIT CODE", {kStage + kButton + 10, line}, {kButton, 52})) edit(file.folder / "main.lua");
    if (kit.button("OPEN FOLDER", {kStage + 2 * (kButton + 10), line}, {kButton, 52})) openFolder(file.folder);
    if (kit.button("RESTART", {kStage + 3 * (kButton + 10), line}, {kButton, 52}, MenuKit::Look::Plain, isOn)) restartMod(file.id);
    if (kit.button("DELETE", {kit.width() - kAside - kButton, line}, {kButton, 52})) m.deletes = file.id, kit.ask("delete mod");
    if (kit.confirm("delete mod", "DELETE THIS MOD", "\"" + file.name + "\" goes to the Recycle Bin, with everything in its folder.", "DELETE") && m.deletes == file.id) {
        if (!recycle(file.folder)) m.notice = "Windows did not let the folder be deleted.";
        else m.choices.mods.erase(file.id), m.changed = true, m.open.clear();
        m.scanned = -9;
    }
}

void App::modsCreate() {
    Mods& m = mods;
    HudArt& art = kit.art;
    if (!m.author[0] && !m.choices.author.empty()) std::snprintf(m.author, sizeof m.author, "%s", m.choices.author.c_str());
    art.text(HudArt::Title, 18, {kLeft, kTop}, "NAME", MenuKit::cream());
    kit.typing(m.name, sizeof m.name, "Name of the mod", {kLeft, kTop + 34}, {kWide, 50}, 12);
    art.text(HudArt::Title, 18, {kLeft, kTop + 106}, "AUTHOR", MenuKit::cream());
    kit.typing(m.author, sizeof m.author, "Who made it", {kLeft, kTop + 140}, {kWide, 50}, 12);
    const bool named = std::string(m.name).find_first_not_of(' ') != std::string::npos;
    if (kit.button("CREATE MOD", {kLeft, kTop + 214}, {kWide, 56}, MenuKit::Look::Main, named)) {
        const fs::path folder = newModFolder(modsFolder(), m.name);
        if (writeMod(folder, modTemplates()[size_t(m.from)], m.name, m.author)) {
            m.open = folder.filename().string();
            m.choices.author = m.author;
            m.notice = "It is ready and turned on. Press EDIT CODE: each time you save, the mod starts again by itself.";
            turnMod(m.open, true);
            m.name[0] = 0;
            subpage[ModsPage] = Installed;
        } else m.notice = "Could not write in the mods folder.";
    }
    kit.paragraph(HudArt::Regular, 10.5f, {kLeft, kTop + 292}, kWide, named ? "It goes to the folder mods/" + newModFolder(modsFolder(), m.name).filename().string() : "Give it a name to go on.", MenuKit::cream(.6f));

    art.text(HudArt::Title, 18, {kStage, kTop}, "BEGIN FROM", MenuKit::cream());
    const float wide = kit.width() - kAside - kStage - 24, each = (wide - 16) / 2;
    const auto& all = modTemplates();
    kit.beginArea("templates", {kStage, kTop + 36}, {wide, kEnd - kTop - 36});
    const float top = kit.areaTop();
    for (size_t k = 0; k < all.size(); k++) {
        constexpr float kTall = 112;
        const ImVec2 at{kStage + float(k % 2) * (each + 16), top + float(k / 2) * (kTall + 14)};
        if (!kit.shows(at.y, kTall)) continue;
        const bool isOpen = m.from == int(k);
        if (kit.zone(all[k].name, at, {each, kTall})) m.from = int(k);
        art.rect(at, {each, kTall}, MenuKit::cream((isOpen ? .2f : .07f) + .08f * kit.warm() + .08f * kit.held()));
        kit.border(at, {each, kTall}, MenuKit::cream(isOpen ? 1.f : kit.warm(.16f, .6f)));
        if (isOpen) art.rect(at, {4, kTall}, MenuKit::green());
        art.text(HudArt::Title, 20, {at.x + 26, at.y + 22}, all[k].name, MenuKit::cream());
        kit.paragraph(HudArt::Regular, 11, {at.x + 26, at.y + 62}, each - 52, all[k].says, MenuKit::cream(.7f));
    }
    const float rows = float((all.size() + 1) / 2) * 126;
    kit.paragraph(HudArt::Regular, 11, {kStage, top + rows + 10}, wide, "It works as it is. Create a copy, and change it little by little: DOCUMENTATION has everything a mod can do, with examples.", MenuKit::cream(.6f));
    kit.endArea(rows + 70);
}

void App::modsHelp() {
    Mods& m = mods;
    HudArt& art = kit.art;
    const auto& all = topics();
    if (all.empty()) return;
    const float pitchOf = std::min(52.f, (kEnd - kTop) / float(all.size()));
    m.topic = std::clamp(m.topic, 0, int(all.size()) - 1);
    for (size_t k = 0; k < all.size(); k++) {
        const ImVec2 at{kLeft, kTop + float(k) * pitchOf};
        const bool isOpen = m.topic == int(k);
        ImGui::PushID(int(k));
        if (kit.zone("topic", at, {kWide, pitchOf - 4})) m.topic = int(k);
        ImGui::PopID();
        art.rect(at, {kWide, pitchOf - 4}, MenuKit::cream((isOpen ? .2f : .05f) + .08f * kit.warm()));
        if (isOpen) art.rect(at, {4, pitchOf - 4}, MenuKit::green());
        art.text(HudArt::Medium, 11.5f, {at.x + 22, at.y + (pitchOf - 4) / 2 - art.measure(HudArt::Medium, 11.5f, "A").y / 2}, all[k].name, MenuKit::cream(isOpen ? 1.f : .75f));
    }
    const Topic& t = all[size_t(m.topic)];
    const float wide = kit.width() - kAside - kStage, u = art.unit();
    art.text(HudArt::Title, 33, {kStage, 176}, t.name, MenuKit::cream());
    const auto code = [&](const std::string& text, ImVec2 at, float size, const HudColor& c) { art.list()->AddText(hud::codeFont(), size * u, {at.x * u, at.y * u}, c.packed(), text.c_str()); };
    kit.beginArea(("help" + std::to_string(m.topic)).c_str(), {kStage, 244}, {wide, kEnd - 244});
    float y = 0;
    const float top = kit.areaTop();
    int n = 0;
    for (const Passage& b : t.blocks) {
        ImGui::PushID(n++);
        if (b.kind == Passage::Text) y += kit.paragraph(HudArt::Regular, 11.5f, {kStage, top + y}, wide - 20, b.text, MenuKit::cream(.85f)) + 16;
        else if (b.kind == Passage::Bullet) {
            if (b.more == "-") art.diamond({kStage + 9, top + y + 12}, 4, MenuKit::green(), true);
            else art.text(HudArt::Bold, 11.5f, {kStage + 4, top + y}, b.more, MenuKit::green());
            y += kit.paragraph(HudArt::Regular, 11.5f, {kStage + 32, top + y}, wide - 52, b.text, MenuKit::cream(.85f)) + 10;
        } else if (b.kind == Passage::Row) {
            constexpr float kFirst = 430;
            if (b.head) {
                y += 4;
                art.text(HudArt::Medium, 9.5f, {kStage + 14, top + y}, b.text, MenuKit::cream(.45f));
                art.text(HudArt::Medium, 9.5f, {kStage + kFirst, top + y}, b.more, MenuKit::cream(.45f));
                y += 24;
            } else {
                const float textWide = wide - kFirst - 34, size = art.letterHeight(HudArt::Regular, 11) * u;
                const float tall = art.font(HudArt::Regular)->CalcTextSizeA(size, 1e5f, textWide * u, b.more.c_str()).y / u + 16;
                art.rect({kStage, top + y}, {wide - 20, tall}, MenuKit::cream(.06f));
                float letters = 17;
                while (letters > 11 && hud::codeFont()->CalcTextSizeA(letters, 1e5f, 0, b.text.c_str()).x > kFirst - 28) letters -= .5f;
                code(b.text, {kStage + 14, top + y + (tall - letters) / 2}, letters, MenuKit::green());
                kit.paragraph(HudArt::Regular, 11, {kStage + kFirst, top + y + 8}, textWide, b.more, MenuKit::cream(.85f));
                y += tall + 3;
            }
        } else {
            const float lines = float(std::count(b.text.begin(), b.text.end(), '\n') + 1), tall = lines * 21 + 30;
            y += 8;
            art.rect({kStage, top + y}, {wide - 20, tall}, {0, 0, 0, .4f});
            art.rect({kStage, top + y}, {3, tall}, MenuKit::green());
            code(b.text, {kStage + 22, top + y + 15}, 17, MenuKit::cream(.95f));
            if (kit.button("COPY", {kStage + wide - 20 - 96, top + y + 10}, {86, 32})) ImGui::SetClipboardText(b.text.c_str());
            y += tall + 20;
        }
        // a table ends, and something else begins
        if (b.kind == Passage::Row && size_t(n) < t.blocks.size() && t.blocks[size_t(n)].kind != Passage::Row) y += 16;
        ImGui::PopID();
    }
    kit.endArea(y + 10);
}
