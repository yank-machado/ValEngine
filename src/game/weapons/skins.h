// Skin list and background reading of the game, with a log of what is being read.
#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

struct Skin {
    std::string name, color, level;  // original label and paths from the base list
    std::string chinese, variant, terms;

    std::string_view family() const;
    std::string_view title() const;
    std::string_view variantName() const;
    std::string displayName() const;
};

class SkinQuery {
public:
    explicit SkinQuery(std::string_view input);
    bool matches(const Skin* skin) const;  // null is the standard look
private:
    struct Term { std::string text; bool exclude; };
    std::vector<std::vector<Term>> alternatives_;
};

class GameReader {
public:
    ~GameReader();
    explicit GameReader(std::filesystem::path cache, const wchar_t* log = L"read.log");
    bool available() const { return !exe_.empty(); }
    bool running() const { return process_ != nullptr; }
    bool init(const std::vector<std::string>& args);  // false if a read is already in progress or if it did not start
    void stop();  // ends the read; what was already saved stays
    int check();  // -1 nothing, 0 reading, 1 finished well, 2 failed
    const std::vector<std::string>& log() const { return lines_; }
    int result() const { return result_; }  // of the last read that ended, as check gives it; 0 without one
    std::string failure() const;  // what the log says went wrong
private:
    void readLog();
    std::filesystem::path cache_, exe_, log_;
    void* process_ = nullptr;
    int result_ = 0;
    std::vector<std::string> lines_;
};

std::string screenLogLine(const std::string& logLine);  // empty when it is not meant to be shown
std::vector<Skin> loadSkins(const std::filesystem::path& file);
bool needsSkinText(const std::filesystem::path& file);

// Progress of the extraction of all skins, taken from the log. False if there are no numbers yet.
struct Progress {
    int doneCount = 0, total = 0, failures = 0, seconds = -1;
    std::string name;
};

bool progress(const std::vector<std::string>& log, Progress& a);

// Deletes every skin file already read, of weapons and knives: how many went and how many could not.
std::pair<int, int> deleteSkins(const std::filesystem::path& cache);
std::filesystem::path skinFile(const std::filesystem::path& cache, const Skin& s);
