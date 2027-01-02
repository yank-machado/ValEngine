// What the application tells in the chat, and when it is seen and heard. The words are in app/chat.cpp; whoever adds something to say calls
// chat.say from anywhere.
#include "app/app.h"
#include "game/ui/language.h"
#include <utility>

void App::startChat() {
    chat.keepIn(test.on ? test.folder / L"chat.txt" : dataFolder / L"chat.log");
    chat.say(ChatLog::Channel::System, "ValEngine " + options.version + tr(" on ") + (inEnglish() ? mapName(level.name) : levelTitle()), time);
}

void App::updateChat() {
    chat.readings(readings, time);
    const Skin* pending = request.color.empty() ? nullptr : findSkin(request.weapon, request.color);
    chat.skin(request.reading, reader, pending ? pending->displayName() + " (" + tr(request.weapon) + ")" : tr("the ") + tr(request.weapon), time);
    chat.map(mapReads.now().empty() ? "" : mapTitle(mapReads.now()), [this](const std::string& title) {
        for (const auto& [map, name] : gameMaps())
            if (name == title) return mapReads.failure(map);
        return std::string{};
    }, time);
    chat.refresh(refresher.news(), refresher.failures(), refresher.failure(), time);
    chat.allSkins(extraction, extracting, time);
    chatErrors();
    // what is slow while opening, or right after a menu, is expected
    chat.stops(!playing() || ui.shopOpen || elapsed() < 5, frameGap, player.pos, time);
    if (drill) chat.round(*drill, scoreboard, matchTime, time, deathmatch() ? drillTitle : "");
    if (rhythm && chat.songEnds(rhythm->ended())) {
        const RhythmStage::Standing s = rhythm->standing();
        chat.song(s.title, s.score, s.accuracy, s.bestCombo, s.misses, time);
    }
    chat.version(updateReady(), time);
    if (hasSound && gameHud.art.ready() && chat.ticks(chat.open || chatPopups(), elapsed(), time)) sound.play(gameHud.art.sounds[HudArt::ChatTick]);
}

void App::chatErrors() {
    for (const auto& [name, error] : failures()) chat.error(name, *error, time);
    chat.notice(weaponNotice, reader, time);
}

void App::chatMatch() {
    if (rhythm) chat.forgetMatch();
    else chat.matchOver(scoreboard, matchTime, deaths, time);
}

// Whether the chat has its place: over the game, but not over a menu or the editor of drills.
bool App::chatShows() const { return gameHud.art.ready() && !ui.menuOpen && !editor && !(rhythm && rhythm->isEditing()); }

// Whether new messages come up: as in the game, not without the HUD.
bool App::chatPopups() const { return settings.showHud > 0 && settings.showChat > 0; }

void App::hudChat() {
    const auto& keys = settings.keys.t[ActChat];
    gameHud.drawChat(chat.log(), chat.open, chatPopups(), tr("Mouse wheel scrolls, ") + tr(keyName(keys[0] ? keys[0] : keys[1])) + tr(" closes"));
}
