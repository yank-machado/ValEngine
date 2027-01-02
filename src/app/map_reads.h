// The maps the player asks for in the main menu, read from VALORANT one at a time while everything else goes on, also from one place to another.
#pragma once
#include "game/weapons/skins.h"
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The maps of the game: the name of its files and what it is called.
const std::vector<std::pair<std::wstring, std::string>>& gameMaps();

// A map in the main menu.
struct MapCard {
    std::wstring map;
    std::string title;
    bool isHere;  // in the data folder; the others of the game can be added
};

class MapReads {
public:
    explicit MapReads(const std::filesystem::path& data);
    ~MapReads();
    enum class State { None, Waiting, Reading, Failed };
    void want(const std::wstring& map);  // not one that is here and of this version
    void renew();  // once: the maps read by a version before this one
    void hurry(const std::wstring& map);  // of the ones in line, this goes first
    // Every map of the game goes, with what comes with it, and what was being read stops. The one being played goes when the player leaves it.
    // Ascent is read again, as in the installation. How many went, and how many could not.
    std::pair<int, int> deleteAll(const std::wstring& playing);
    void enter(const std::wstring& place);  // the player is in another place
    bool deletesLater() const { return !later_.empty(); }
    void step();
    State of(const std::wstring& map) const;
    bool renews(const std::wstring& map) const;  // it is being read again, or waits for it: it was here before
    int ended() const { return ended_; }  // how many readings came to their end: what is in the folder changed
    bool isReading() const { return !queue_.empty(); }
    const std::wstring& now() const { return now_; }  // empty: none
    std::string failure(const std::wstring& map) const;
    std::string doing() const;  // the step it is at, for the screen
    float part() const;  // about how much of it is done, from 0 to 1
private:
    void drop(const std::wstring& map) const;  // what was left of a reading that did not end
    bool erase(const std::wstring& map) const;
    std::filesystem::path data_;
    GameReader reader_;
    std::vector<std::wstring> queue_;  // the first one is being read
    std::wstring now_;
    std::vector<std::wstring> again_;  // the ones of queue_ that were here when they were asked for
    std::wstring later_;  // to delete when the player leaves it
    bool renewed_ = false;
    int ended_ = 0;
    std::map<std::wstring, std::string> failures_;
};
