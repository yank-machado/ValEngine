#include "game/maps/pixel_marks.h"
#include "engine/core/safe_file.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>

// One mark per line. Unknown lines are skipped, so that an old version opens a newer file.
static constexpr const char* kHeader = "pixels 1";

void PixelMarks::open(std::filesystem::path file) {
    file_ = std::move(file);
    all_.clear();
    std::ifstream in(file_);
    std::string line;
    if (!std::getline(in, line) || !line.starts_with(kHeader)) return;
    while (all_.size() < kMost && std::getline(in, line)) {
        std::istringstream s(line);
        std::string what;
        PixelMark m;
        int crouched = 0;
        if (s >> what >> m.feet.x >> m.feet.y >> m.feet.z >> m.aim.x >> m.aim.y >> m.aim.z >> crouched && what == "mark") {
            m.crouched = crouched != 0;
            all_.push_back(m);
        }
    }
}

bool PixelMarks::save(const std::vector<PixelMark>& all) const {
    std::error_code e;
    std::filesystem::create_directories(file_.parent_path(), e);
    std::filesystem::path fresh = file_;
    fresh += ".tmp";
    std::ofstream out(fresh, std::ios::trunc);
    out << kHeader << '\n';
    for (const PixelMark& m : all)
        out << "mark " << m.feet.x << ' ' << m.feet.y << ' ' << m.feet.z << ' ' << m.aim.x << ' ' << m.aim.y << ' ' << m.aim.z << ' ' << int(m.crouched) << '\n';
    out.close();
    return out && settleFile(fresh, file_);
}

bool PixelMarks::standsOn(const PixelMark& mark, const Vec3& feet) {
    return std::hypot(mark.feet.x - feet.x, mark.feet.y - feet.y) < kStand && std::fabs(mark.feet.z - feet.z) < 100;
}

PixelMarks::Change PixelMarks::toggle(const PixelMark& mark, const Vec3& eye) {
    constexpr float kUnder = .9998f;  // cosine of about 1 degree
    const auto toward = [&](const Vec3& p) {
        const Vec3 d = p - eye;
        return d * (1 / std::max(1.f, std::sqrt(dot(d, d))));
    };
    std::vector<PixelMark> next = all_;
    const auto same = std::find_if(next.begin(), next.end(), [&](const PixelMark& m) {
        return m.crouched == mark.crouched && standsOn(m, mark.feet) && dot(toward(m.aim), toward(mark.aim)) > kUnder;
    });
    const bool takes = same != next.end();
    if (takes) next.erase(same);
    else if (next.size() >= kMost) return Change::Full;
    else next.push_back(mark);
    if (!save(next)) return Change::Failed;
    all_ = std::move(next);
    return takes ? Change::Removed : Change::Added;
}
