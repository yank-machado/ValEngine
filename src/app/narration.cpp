// The narration: tells the rules what happened and plays the lines they answer.
#include "app/app.h"
#include <algorithm>
#include <cmath>

namespace {
    constexpr double kTooLate = 3;  // seconds of match after which the line of the start makes no sense anymore
}

// The files are read from the game once, the voice of the agent in use first.
void App::pollVoices() {
    narrator.keepsList = test.on;
    narrator.update(time);  // the skins speak through it even with the narration off
    if (!hasWeapons || agents.empty() || !narrates()) return;
    narrator.use(agentInUse);
    if (std::exchange(voicesAsked, true)) return;
    const auto current = [&](const std::string& who) { return isCurrent(Narrator::fileOf(dataFolder / L"voices", who), Narrator::kVersion); };
    if (!current(Narrator::kAnnouncer) || !std::all_of(agents.begin(), agents.end(), [&](const Agent& a) { return current(a.file); }))
        readings.start(GameData::Voices, {agentInUse});
}

void App::narrate() {
    if (const bool did = std::exchange(narrated, narrates()); !narrated) {
        if (did) narrator.silence(sound);
        waitsToStart = false;
        return;
    }
    if (deathmatch()) return narrateDeathmatch();
    if (drill && drill->wait() > 0) {
        waitsToStart = true;
        return;
    }
    if (!botsActive()) return;
    if (matchTime > kTooLate && !(drill && drill->remaining() >= 0)) waitsToStart = false;
    if (waitsToStart && narrator.ready()) {
        waitsToStart = false;
        const auto score = drill ? drill->score() : std::nullopt;
        toldWin = false;
        const Spike* s = spikeHere();
        narrator.say(sound, s ? narration.planted(s->ours()) : narration.start(false, score ? score->first - score->second : 0));
    }
    if (const Spike* s = spikeHere(); s && s->state() == (s->ours() ? Spike::Exploded : Spike::Defused) && !std::exchange(toldWin, true) && !bots.fallen)
        narrator.say(sound, narration.wonBySpike(!s->ours(), drill->remaining()));
    // whoever the explosion kills is no news
    if (const Spike* s = spikeHere(); s && s->state() == Spike::Exploded) return narrator.say(sound, {});
    narrator.say(sound, narration.step(dt, drill ? drill->remaining() : -1, drill ? drill->clock() : std::nullopt));
}

// later: the ones the same bullet killed and that will be told after this one
void App::narrateKill(const Hit& hit, bool knifed, int later) {
    if (!narrates()) return;
    const AgentBody* a = botRenderer.agents.at(hit.agent);
    const std::string victim = a ? a->file : "";
    const Vec3 ear = player.pos + Vec3{0, 0, player.eye};
    if (hit.who >= 0 && size_t(hit.who) < bots.list.size()) {
        const Vec3 at = bots.list[size_t(hit.who)].j.pos, d = at - ear;
        narrator.deathOf(sound, victim, std::sqrt(dot(d, d)), sideOf(at, ear));
    }
    const int left = drill ? drill->remaining() : -1;
    // with their spike on the ground the round is won by defusing it, dead or alive
    const Spike* s = spikeHere();
    narrator.say(sound, narration.kill({victim, hit.region == Head, knifed, (knifed ? knife : weapon).speaks(), life, left < 0 ? -1 : left + later, !s || s->ours()}));
    if (const Deathmatch* d = deathmatch()) {
        const int streak = d->number() - later;
        if (streak == 6 || streak == 10) narrator.say(sound, {VoiceLine{true, {streak == 6 ? "spree" : "quick-kills"}, 3}});
    }
}
