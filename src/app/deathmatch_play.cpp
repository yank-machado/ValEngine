// The deathmatch in the hands of whoever plays: going in and out of it, what each kill and each pack gives, what the announcer says, and
// its pages in the menu. Its rules are in game/deathmatch/deathmatch.h.
#include "app/app.h"
#include "game/modes/ranks.h"
#include "game/ui/language.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

void App::playDeathmatch() {
    if (!deathmatchView.isReady()) {
        deathmatchError.clear();
        deathmatchView.init(renderer, dataFolder / L"Deathmatch.dm", deathmatchError);
    }
    auto starts = deathmatchView.starts(textOf(level.name));
    if (starts.empty()) {
        if (deathmatchError.empty()) deathmatchError = "this map has none";
        return tellOfDrills(tr("The deathmatch of this map could not be read from your VALORANT."));
    }
    drillFile.clear();
    editor.reset();
    bots.pilot = nullptr;
    drill = std::make_unique<Deathmatch>(std::move(starts), level.world(), ways.valid() ? ways.get() : nullptr, int(settings.deathmatchGoal));
    changeMatch({});
    chat.say(ChatLog::Channel::Match, drillTitle + ", " + tr(kRanks[size_t(settings.botsRank)].name) + tr(" bots, ") + std::to_string(deathmatch()->goal()) + tr(" kills to win"), time);
    ui.menuOpen = ui.shopOpen = false;
}

// Every life begins with the weapons full.
void App::standUp() {
    const Deathmatch::Stand& at = deathmatch()->stand();
    level.start = {};
    level.start.pos = at.feet + Vec3{0, 0, 1};
    level.startYaw = at.yaw;
    backToStart();
    life = kFullLife;
    matchMoment.kills = 0;
    matchMoment.toldShop = false;
    if (weapon.ready()) weapon.reset();
}

void App::returnToMatch() {
    deathmatch()->comeBack();
    standUp();
    modEvent("on_spawn");
}

// Comp_GameMode_KillReload: a moment after the kill, for the gun in the hand.
void App::rewardKills(int kills) {
    if (!deathmatch() || kills <= 0) return;
    matchMoment.kills += kills;
    matchMoment.rewardAt = time + Deathmatch::kAmmoAfter;
}

// The game closes the shop with the first shot of each life.
bool App::mayBuy() {
    const Deathmatch* d = deathmatch();
    if (!d || d->mayBuy()) return true;
    if (!std::exchange(matchMoment.toldShop, true))
        chat.say(ChatLog::Channel::Match, tr("You already fired in this life: the shop opens again after you die."), time);
    return false;
}

void App::stepDeathmatch() {
    Deathmatch* d = deathmatch();
    if (!d) return;
    d->setRank(int(settings.botsRank));
    const Vec3 ear = camera.eye;
    for (const BotKill& k : std::exchange(bots.kills, {})) {
        if (size_t(k.by) >= bots.list.size() || size_t(k.who) >= bots.list.size()) continue;
        gameHud.killed({fighterOf(k.by + 1), fighterOf(k.who + 1), gunName(k.gun), k.head, k.wall}, time);
        const Vec3 at = bots.list[size_t(k.who)].j.pos, away = at - ear;
        if (const AgentBody* a = narrates() ? botRenderer.agents.at(bots.list[size_t(k.who)].agent) : nullptr)
            narrator.deathOf(sound, a->file, std::sqrt(dot(away, away)), sideOf(at, ear));
    }
    const bool took = d->tookPack() && life > 0;
    if (took) {
        matchMoment.packs++;
        life = kFullLife;
        if (weapon.ready()) {
            weapon.bullets = weapon.num().magazine;
            weapon.reserve = weapon.num().reserve;
            for (const std::string& name : loadout)
                if (name != weapon.name()) weapon.refill(name);
        }
    }
    if (matchMoment.kills > 0 && time >= matchMoment.rewardAt) {
        const int more = Deathmatch::kAmmo * std::exchange(matchMoment.kills, 0);
        if (hand != 2 && weapon.ready() && life > 0) {
            matchMoment.rewards++;
            weapon.bullets = std::min(weapon.bullets + more, weapon.num().magazine);
            weapon.reserve = std::min(weapon.reserve + more, weapon.num().reserve);
        }
    }
    for (const Deathmatch::Call& c : d->calls)
        if (c.kind != Deathmatch::Call::Minute) {
            matchMoment.left = c.kind == Deathmatch::Call::Ten ? 10 : c.kind == Deathmatch::Call::Five ? 5 : 1;
            matchMoment.who = c.who;
            matchMoment.announcedAt = time;
        }
    if (narrates())
        for (const Deathmatch::Call& c : d->calls) {
            constexpr const char* kSaid[]{"one-minute", "10-kills", "5-kills", "1-kill"};
            narrator.say(sound, {VoiceLine{true, {kSaid[c.kind]}, 3}});
        }
    d->calls.clear();
    deathmatchView.update(*d, took, hasSound ? &sound : nullptr, spikeEar());
}

void App::narrateDeathmatch() {
    const Deathmatch* d = deathmatch();
    Narration::Lines lines;
    if (narrator.ready()) {
        if (d->wait() > 0) {
            if (!std::exchange(matchMoment.toldMode, true)) lines = {VoiceLine{true, {"deathmatch"}, 3}};
        } else if (!std::exchange(matchMoment.toldStart, true) && matchTime < 2) lines = {VoiceLine{true, {"fight"}, 3}};
    }
    narrator.say(sound, lines);
    if (!d->ended()) narrator.say(sound, narration.step(dt, -1, std::nullopt));
}

GameHud::Fighter App::fighterOf(int who) const {
    if (who <= 0) return fighter(-1);
    return size_t(who) <= bots.list.size() ? fighter(std::max(bots.list[size_t(who - 1)].agent, 0)) : GameHud::Fighter{};
}

void App::hudDeathmatch() {
    const Deathmatch& d = *deathmatch();
    std::vector<GameHud::Card> cards;
    for (const int who : d.standings()) cards.push_back({fighterOf(who).face, d.fighter(who).kills, who == 0});
    gameHud.drawCards(cards, d.goal(), std::ceil(d.wait() > 0 ? d.wait() : *d.clock()));
    const GameHud::Fighter f = fighterOf(matchMoment.who);
    const int left = matchMoment.left;
    gameHud.drawAnnouncement({std::to_string(left) + (left == 1 ? tr(" KILL REMAINING") : tr(" KILLS REMAINING")), f.name, f.face, left, f.me, float(time - matchMoment.announcedAt)});
    if (const Deathmatch::Fighter& me = d.fighter(0); me.streak > 0 && !d.ended()) {
        constexpr std::array kTitles{trLater("SINGLE KILL"), trLater("DOUBLE KILL"), trLater("TRIPLE KILL"), trLater("QUADRAKILL"), trLater("PENTAKILL")};
        const size_t n = size_t(me.streak);
        const std::string title = n <= kTitles.size() ? std::string(tr(kTitles[n - 1])) : tr("OVERKILL x ") + std::to_string(n - kTitles.size());
        gameHud.drawStreak({title, me.left / me.window, me.window - me.left});
    }
    if (const Drill::News news = d.news(); !news.text.empty()) gameHud.drawOutcome({tr(news.text), news.with, news.good, news.since, news.left});
}

void App::boardDeathmatch() {
    const Deathmatch& d = *deathmatch();
    const auto text = [](int n) { return std::to_string(n); };
    std::vector<GameHud::Board> rows;
    for (const int who : d.standings()) {
        const GameHud::Fighter f = fighterOf(who);
        const Deathmatch::Fighter& s = d.fighter(who);
        const Bot* b = who > 0 && size_t(who) <= bots.list.size() ? &bots.list[size_t(who - 1)] : nullptr;
        rows.push_back({f.face, f.name, text(d.goal()) + tr(" kills to win"), who ? b && b->alive : alive,
            {{tr("KILLS"), 144, {text(s.kills)}}, {"KDA", 144, {text(s.kills), text(s.deaths), "0"}},
                {tr("LOADOUT"), 180, {}, who == 0 ? gunName(gunInHand()) : b ? gunName(b->gun) : ""}, {tr("PING"), 66, {"0"}}}, who == 0});
    }
    gameHud.drawBoard(rows);
}

// What whoever plays chooses. It is the same for every map.
void App::deathmatchRows() {
    std::vector<std::string> ranks;
    for (const RankSkill& r : kRanks) ranks.push_back(tr(r.name));
    int rank = int(settings.botsRank);
    if (kit.dropdown(tr("Difficulty of the Bots"), rank, ranks)) settings.botsRank = float(rank);
    kit.slider(tr("Kills to Win"), settings.deathmatchGoal, float(Deathmatch::kLeastGoal), float(Deathmatch::kMostGoal), 0, tr("In VALORANT it is 40. With nobody there after 9 minutes, the one with the most kills wins."));
}

// In the menu over the match.
void App::deathmatchPage() {
    if (deathmatch()) {
        if (kit.side(tr("LEAVE THE DEATHMATCH"))) {
            leaveDrill();
            ui.menuOpen = false;
            return;
        }
        kit.sideText(tr("Another number of kills to win is for the next match: RESTART begins it."));
    } else if (kit.side(tr("PLAY DEATHMATCH"), MenuKit::Look::Green)) return playDeathmatch();
    if (drillNoticeShows()) kit.sideText(drillNotice);
    kit.beginList("deathmatch", MenuKit::kUnderSubtabs);
    kit.section(tr("DEATHMATCH"));
    deathmatchRows();
    kit.note(tr("You against 13 bots, each one for itself. A kill gives 30 bullets back to the gun in your hand, and whoever dies leaves a pack: walk over it for all your life and ammo."));
    kit.endList();
}
