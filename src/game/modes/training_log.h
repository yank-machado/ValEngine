// The detailed log of a training session: a JSON object in each line, with everything that explains a shot. docs/TRAINING_LOG.md says what
// each field is. Only rules: who plays and what happens comes from the application.
#pragma once
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

// A line. What is not a number is written as null.
class LogLine {
public:
    explicit LogLine(const char* type) : text_("{\"type\":\"" + std::string(type) + "\"") {}
    LogLine& number(const char* key, double v, int decimals = 2);
    LogLine& flag(const char* key, bool on) { return raw(key, on ? "true" : "false"); }
    LogLine& text(const char* key, const std::string& v) { return raw(key, quoted(v)); }
    LogLine& list(const char* key, const std::vector<double>& v, int decimals = 2);
    LogLine& raw(const char* key, const std::string& json);
    LogLine& nothing(const char* key) { return raw(key, "null"); }
    std::string done() const { return text_ + "}"; }
    static std::string quoted(const std::string& v);
    static std::string written(double v, int decimals);
private:
    std::string text_;
};

// What took the bullet to where it went. Regions: 0 none, and then the better the greater.
const char* whyOf(int hit, int withoutRoll, int aimOnly, bool hasTarget);  // null: nothing explains it

double partOf(std::vector<double> values, double part);  // the value below which that part of them is; 0 without any

class TrainingLog {
public:
    static constexpr int kVersion = 1;
    static constexpr size_t kSessions = 60;  // the newest ones stay

    TrainingLog() = default;
    TrainingLog(TrainingLog&&) = default;
    TrainingLog& operator=(TrainingLog&&) = default;
    ~TrainingLog() { close(); }
    void keepIn(const std::filesystem::path& folder) { folder_ = folder; }
    // when: 2027-01-31 18:05:00. first: the line of the session
    void open(const std::string& when, const LogLine& first, double now);
    void startAt(double now) { since_ = flushed_ = now; }  // for a session opened before the clock was running
    bool isOpen() const { return open_; }
    void add(const LogLine& line, double now) { addAt(line, now, now); }
    void addAt(const LogLine& line, double at, double now);  // at: when it happened
    void keep();  // from here on the session is worth a file: until then it is only in the memory
    void close();
    const std::filesystem::path& folder() const { return folder_; }
    const std::string& name() const { return name_; }  // of the file, without the extension
private:
    void flush();
    std::filesystem::path folder_;
    std::string name_, first_, waiting_;
    std::ofstream file_;
    bool open_ = false, kept_ = false;
    double since_ = 0, flushed_ = 0;
};
