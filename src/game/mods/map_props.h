// The loose objects of a map (boxes, barrels, vases, benches), for who wants to become one of them. Independent of window and video.
#pragma once
#include "engine/assets/map_file.h"
#include "engine/render/skin_points.h"
#include <functional>
#include <map>

class MapProps {
public:
    struct Prop {
        int piece = 0, mesh = 0;  // places in MapCpu
        float m[16];
        std::vector<int> materials;
        Vec3 middle;
        float radius = 0;
        Vec3 low, high;
        std::string name;
    };
    std::vector<Prop> list;
    std::vector<MaterialCpu> materials;  // the tint already as dark as the map shows it
    void take(const MapCpu& map);  // before the drawing data is dropped
    // The triangles of the mesh of a piece, three corners for each, where the map was sent to: only what is looked at comes back.
    std::function<std::vector<SkinPoint>(int piece)> read;
    // The one in front of a ray; -1: none. until: in and out, how far it may be and how far it is.
    int aim(const Vec3& from, const Vec3& dir, float& until);
    // Its surface, standing on the origin.
    std::vector<SkinPoint> points(int which);
    Vec3 base(int which) const;  // the middle of its underside, in the map
private:
    const std::vector<SkinPoint>& corners(const Prop& p);
    std::map<int, std::vector<SkinPoint>> corners_;  // of each mesh
};
