#include "game/mods/mod_mesh.h"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <map>
#include <string_view>

namespace {
    struct Material { Vec3 color{.8f, .8f, .8f}; float rough = .7f, metal = 0; uint32_t glow = 0; };

    // The words of a line, one by one.
    struct Words {
        std::string_view line;
        std::string_view next() {
            const size_t a = line.find_first_not_of(" \t\r");
            if (a == line.npos) return line = {}, line;
            const size_t b = std::min(line.find_first_of(" \t\r", a), line.size());
            const std::string_view w = line.substr(a, b - a);
            line.remove_prefix(b);
            return w;
        }
        std::string rest() {
            const size_t a = line.find_first_not_of(" \t\r"), b = line.find_last_not_of(" \t\r");
            return a == line.npos ? "" : std::string(line.substr(a, b - a + 1));
        }
        bool number(float& to) {
            const std::string_view w = next();
            return !w.empty() && std::from_chars(w.data(), w.data() + w.size(), to).ec == std::errc() && std::isfinite(to);
        }
        bool point(Vec3& to) { return number(to.x) && number(to.y) && number(to.z); }
    };

    bool readAll(const std::filesystem::path& file, std::string& to) {
        std::error_code e;
        const auto size = std::filesystem::file_size(file, e);
        std::ifstream f(file, std::ios::binary);
        if (e || !f || size > ModMesh::kBytes) return false;
        to.resize(size_t(size));
        f.read(to.data(), std::streamsize(size));
        return bool(f);
    }

    template <class F> bool lines(const std::string& text, F&& each) {
        for (size_t at = 0; at < text.size();) {
            const size_t end = std::min(text.find('\n', at), text.size());
            if (!each(Words{std::string_view(text).substr(at, end - at)})) return false;
            at = end + 1;
        }
        return true;
    }

    void readMaterials(const std::string& text, std::map<std::string, Material>& all, ModMesh& to) {
        Material* m = nullptr;
        std::string name;
        lines(text, [&](Words w) {
            const std::string_view what = w.next();
            if (what == "newmtl") m = &(all[name = w.rest()] = {});
            else if (!m) return true;
            else if (Vec3 c; what == "Kd" && w.point(c)) m->color = c;
            else if (what == "Pr") w.number(m->rough);
            else if (what == "Pm") w.number(m->metal);
            else if (what == "Ke" && w.point(c) && std::max({c.x, c.y, c.z}) > 0 && to.glows.size() < ModMesh::kGlows) {
                to.glows.push_back({name, std::min(std::max({c.x, c.y, c.z}), 20.f)});
                m->glow = uint32_t(to.glows.size());
            }
            return true;
        });
    }
}

int ModMesh::part(const std::string& name) const {
    for (size_t k = 0; k < parts.size(); k++)
        if (parts[k].name == name) return int(k);
    return -1;
}

int ModMesh::glow(const std::string& name) const {
    for (size_t k = 0; k < glows.size(); k++)
        if (glows[k].name == name) return int(k);
    return -1;
}

bool readMesh(const std::filesystem::path& file, const std::function<std::filesystem::path(const std::string&)>& find, ModMesh& to, std::string& error) {
    std::string text;
    if (!readAll(file, text)) return error = "it could not be read, or is bigger than 60 MB", false;
    to = {};
    std::vector<Vec3> points, colors, normals;
    std::map<std::string, Material> materials;
    Material now;
    // the triangles of each part, as an object may come in pieces
    std::vector<std::vector<uint32_t>> triangles;
    size_t part = 0;
    int line = 0;
    const auto into = [&](const std::string& name) {
        const int known = to.part(name);
        if (known >= 0) return part = size_t(known), true;
        if (to.parts.size() >= ModMesh::kParts) return false;
        to.parts.push_back({name});
        triangles.emplace_back();
        return part = to.parts.size() - 1, true;
    };
    const auto fails = [&](const char* why) { return error = "line " + std::to_string(line) + ": " + why, false; };
    const bool good = lines(text, [&](Words w) {
        line++;
        const std::string_view what = w.next();
        if (what == "v") {
            Vec3 p, c{1, 1, 1};
            if (!w.point(p)) return fails("a point needs three numbers");
            if (!w.point(c)) c = {1, 1, 1};
            if (points.size() >= ModMesh::kVertices) return fails("too many points");
            points.push_back(p);
            colors.push_back(c);
        } else if (what == "vn") {
            Vec3 n;
            if (!w.point(n)) return fails("a normal needs three numbers");
            normals.push_back(n);
        } else if (what == "o" || what == "g") {
            if (!into(w.rest())) return fails("more than 64 parts");
        } else if (what == "mtllib") {
            std::string more;
            const auto from = find(w.rest());
            if (from.empty() || !readAll(from, more)) return fails("the .mtl is not in the folder of the mod");
            readMaterials(more, materials, to);
        } else if (what == "usemtl") {
            const auto m = materials.find(w.rest());
            now = m == materials.end() ? Material{} : m->second;
        } else if (what == "f") {
            if (to.parts.empty() && !into("")) return false;
            std::vector<uint32_t> corners;
            bool flat = false;
            for (std::string_view c = w.next(); !c.empty(); c = w.next()) {
                // point/texture/normal, from 1, or from the end when negative
                std::array<long long, 3> at{};
                for (size_t k = 0; k < 3 && !c.empty(); k++) {
                    const size_t end = std::min(c.find('/'), c.size());
                    std::from_chars(c.data(), c.data() + end, at[k]);
                    c.remove_prefix(std::min(end + 1, c.size()));
                }
                const long long p = at[0] < 0 ? (long long)points.size() + at[0] : at[0] - 1, n = at[2] < 0 ? (long long)normals.size() + at[2] : at[2] - 1;
                if (p < 0 || p >= (long long)points.size()) return fails("a face asks for a point that is not there");
                if (to.v.size() >= ModMesh::kVertices) return fails("more than 400000 corners");
                const Vec3& tint = colors[size_t(p)];
                ModVertex v{points[size_t(p)], {}, {now.color.x * tint.x, now.color.y * tint.y, now.color.z * tint.z}, std::clamp(now.rough, .05f, 1.f), std::clamp(now.metal, 0.f, 1.f), now.glow};
                if (n >= 0 && n < (long long)normals.size()) v.n = normals[size_t(n)];
                else flat = true;
                corners.push_back(uint32_t(to.v.size()));
                to.v.push_back(v);
            }
            if (corners.size() < 3) return fails("a face needs three points");
            if (flat) {
                const Vec3 n = cross(to.v[corners[1]].p - to.v[corners[0]].p, to.v[corners[2]].p - to.v[corners[0]].p);
                const float size = std::max(1e-9f, std::sqrt(dot(n, n)));
                for (const uint32_t c : corners) to.v[c].n = n * (1 / size);
            }
            for (size_t k = 2; k < corners.size(); k++) triangles[part].insert(triangles[part].end(), {corners[0], corners[k - 1], corners[k]});
        }
        return true;
    });
    if (!good) return false;
    for (size_t k = 0; k < to.parts.size(); k++) {
        to.parts[k].from = uint32_t(to.i.size());
        to.parts[k].count = uint32_t(triangles[k].size());
        to.i.insert(to.i.end(), triangles[k].begin(), triangles[k].end());
    }
    return to.i.empty() ? (error = "there is nothing in it", false) : true;
}
