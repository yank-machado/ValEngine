// A 3D model of a mod: an .obj of its folder and the .mtl it names, as Blender writes them. In centimetres, with the front to +X and up to +Z.
// Independent of window and video.
#pragma once
#include "engine/physics/collision.h"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

struct ModVertex {
    Vec3 p, n, color;  // color: in linear light
    float rough = .7f, metal = 0;
    uint32_t glow = 0;  // which of ModMesh::glows gives it light, from 1; 0: none
};

struct ModMesh {
    static constexpr size_t kVertices = 400000, kGlows = 15, kParts = 64, kBytes = 60'000'000;
    struct Part { std::string name; uint32_t from = 0, count = 0; };  // of i: what an "o" or a "g" has
    struct Glow { std::string name; float strength = 0; };            // a material with Ke
    std::vector<ModVertex> v;
    std::vector<uint32_t> i;
    std::vector<Part> parts;
    std::vector<Glow> glows;
    int part(const std::string& name) const;  // -1: there is none
    int glow(const std::string& name) const;
};

// find: the file of the mod with a name, or an empty path. False, and why, when it cannot be used.
bool readMesh(const std::filesystem::path& file, const std::function<std::filesystem::path(const std::string&)>& find, ModMesh& to, std::string& error);
