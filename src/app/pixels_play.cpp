// The player and the pixels of the map: the keys, what is drawn and the options.
#include "app/app.h"

// In a map of the game, with or without a drill, but not while one is being made.
bool App::takesPixels() const { return takesDrills() && !editor; }

void App::updatePixels() {
    if (!takesPixels()) return pixels.forget();
    if (!pixelsOpen) {
        pixelsOpen = true;
        pixels.open(dataFolder.parent_path() / L"pixels" / (level.name + L".pixels"));
    }
    if (clicked[ActAngles]) settings.pixelOpenings = settings.pixelOpenings > 0 ? 0.f : 1.f;
    if (clicked[ActMarkPixel] && alive) {
        const PixelsPlay::Told told = pixels.mark(level.world(), player, camera);
        chat.say(told.good ? ChatLog::Channel::System : ChatLog::Channel::Warning, told.text, time);
        if (told.good) settings.pixelMarks = 1;  // what has just been marked is seen
    }
    if (settings.pixelOpenings <= 0) return pixels.forget();
    using namespace std::chrono_literals;
    const bool known = ways.valid() && ways.wait_for(0s) == std::future_status::ready;
    if (alive) pixels.look(level.world(), known ? ways.get().get() : nullptr, camera.eye, time);
}

void App::hudPixels() {
    if (takesPixels() && alive)
        pixels.draw(gameHud.art, level.world(), viewCamera(), renderer.aspect(), player.pos, settings.pixelOpenings > 0, settings.pixelMarks > 0);
}

void App::pixelRows() {
    const auto key = [&](Action a) { return keyName(settings.keys.t[a][settings.keys.t[a][0] ? 0 : 1]); };
    kit.section("PIXELS");
    kit.onOff("Show Where Angles Open", settings.pixelOpenings, ("Orange lines at the height of a head, where an enemy would first be seen from where you are. "
        + key(ActAngles) + " turns them on and off.").c_str());
    kit.onOff("Show Marked Pixels", settings.pixelMarks, ("Stand in a ring to see where to aim from it. " + key(ActMarkPixel)
        + " marks the place you are in and what is under the crosshair; on a marked one, it takes it out.").c_str());
}
