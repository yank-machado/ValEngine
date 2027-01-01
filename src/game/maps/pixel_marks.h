// The pixels whoever plays marked in a map: where to stand and the point to aim at from there. A text file for each map.
#pragma once
#include "engine/physics/collision.h"
#include <filesystem>
#include <vector>

struct PixelMark {
    Vec3 feet, aim;
    bool crouched = false;
};

class PixelMarks {
public:
    static constexpr float kStand = 60;  // cm: closer than this to where a mark was made is standing on it
    static constexpr size_t kMost = 500;
    enum class Change { Added, Removed, Full, Failed };  // Failed: could not be saved, and nothing changed

    void open(std::filesystem::path file);  // one that does not exist has no marks yet
    // Marks it, or takes out the one already there: made from this place and with its point under the crosshair.
    Change toggle(const PixelMark& mark, const Vec3& eye);
    static bool standsOn(const PixelMark& mark, const Vec3& feet);
    const std::vector<PixelMark>& all() const { return all_; }
private:
    bool save(const std::vector<PixelMark>& all) const;
    std::filesystem::path file_;
    std::vector<PixelMark> all_;
};
