#include "engine/core/file_reader.h"
#include "engine/render/model.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace {
    // the events come with the volume of each voice after them, so they are read one by one
    void readPlaced(FileReader& l, std::vector<PartSound>& to) {
        for (size_t left = l.count(8); left > 0; left--) {
            PartSound s;
            s.event = readEvent(l);
            s.curves.assign(s.event.voices.size(), std::vector<float>(41));
            for (auto& c : s.curves) l.copy(c.data(), 164);
            to.push_back(std::move(s));
        }
    }

    void readPrograms(FileReader& l, MapCpu& m) {
        m.programs.resize(l.count(8));
        for (std::string& s : m.programs) {
            s = l.text();
            l.one<int>();  // whether it reads more than one layer: the meshes already bring them
        }
        m.painted.resize(m.materials.size());
        for (PaintedCpu& p : m.painted) {
            p.program = l.one<int>();
            if (p.program < 0) continue;
            p.numbers.resize(l.count(4));
            l.copy(p.numbers.data(), p.numbers.size() * 4);
            p.textures.resize(l.count(4));
            l.copy(p.textures.data(), p.textures.size() * 4);
            p.samplers.resize(l.count(4));
            l.copy(p.samplers.data(), p.samplers.size() * 4);
            p.since = l.one<int>();
            p.lives.resize(l.count(p.numbers.size() * 4));
            for (auto& s : p.lives) {
                s.resize(p.numbers.size());
                l.copy(s.data(), s.size() * 4);
            }
            if (p.since >= int(p.numbers.size())) throw std::runtime_error("bad program of a material");
            if (p.program >= int(m.programs.size()) || p.textures.size() > 12 || p.samplers.size() > 8 || p.numbers.size() % 4)
                throw std::runtime_error("bad program of a material");
            for (int t : p.textures)
                if (t < 0 || t >= int(m.textures.size())) throw std::runtime_error("bad texture of a program");
        }
    }

    void readParts(FileReader& l, MapCpu& m, bool byThemselves, bool turning) {
        m.parts.resize(l.count(76));
        for (size_t k = 0; k < m.parts.size(); k++) {
            PartCpu& p = m.parts[k];
            p.name = l.text();
            p.opens = l.one<Vec3>();
            for (float* v : {&p.openTime, &p.closeTime, &p.wait, &p.life}) *v = l.one<float>();
            p.touch = l.one<int>() != 0;
            p.door = l.one<int>() != 0;
            const auto pieceAt = [&](int i, int least) {
                if (i < least || i >= int(m.pieces.size())) throw std::runtime_error("bad piece of a part");
                return i;
            };
            // before, always one, even when there was none
            p.switches.resize(turning ? l.count(108) : 1);
            const bool has = turning || l.one<int>() != 0;
            for (PartCpu::Switch& s : p.switches) {
                l.copy(s.at, 64);
                s.place = {s.at[12], s.at[13], s.at[14]};
                s.lamp = pieceAt(l.one<int>(), -1);
                s.lever = pieceAt(l.one<int>(), -1);
                s.pivot = l.one<Vec3>();
                s.axis = l.one<Vec3>();
                s.leverTurn = l.one<float>();
                s.leverTime = l.one<float>();
                if (!turning) continue;
                s.reach = l.one<float>();
                s.counts = l.one<int>() != 0;
                s.gem = l.one<int>() != 0;
            }
            if (!has) p.switches.clear();
            if (turning) {
                p.turns = l.one<float>();
                p.hinge = l.one<Vec3>();
                p.way.resize(l.count(4));
                for (float& x : p.way) x = l.one<float>();
                p.closedBy = l.one<int>();
                p.crushes = l.one<int>() != 0;
                if (p.closedBy >= int(m.parts.size()) || p.way.size() == 1) throw std::runtime_error("bad movement of a part");
            }
            l.copy(p.at, 64);
            for (std::string* s : {&p.effect, &p.breaks, &p.starts, &p.ends}) *s = l.text();
            p.closes = byThemselves ? l.text() : p.starts;
            p.closed = byThemselves ? l.text() : p.ends;
            p.byItself = byThemselves && l.one<int>() != 0;
            if (p.byItself) {
                for (TurnedZone* z : {&p.watched, &p.doorway}) {
                    for (Vec3& a : z->axis) a = l.one<Vec3>();
                    z->offset = l.one<Vec3>();
                }
                for (float* v : {&p.stays, &p.rests, &p.curve}) *v = l.one<float>();
            }
            p.pieces.resize(l.count(8));
            for (PartCpu::Piece& i : p.pieces) {
                i.index = pieceAt(l.one<int>(), 0);
                const int follows = l.one<int>();
                i.showsLife = follows & 1;
                i.stays = follows & 2;
                i.paints = follows & 4;
            }
            std::vector<std::array<Vec3, 3>> faces(l.count(38));
            if (faces.empty() || m.parts.size() > 200) throw std::runtime_error("bad part of the map");
            l.copy(faces.data(), faces.size() * 36);
            p.box = {faces[0][0], faces[0][0]};
            m.collision.partReaches(int(k), p.opens);
            if (p.turns) m.collision.partTurns(int(k), p.hinge);
            for (const auto& f : faces) {
                const int who = l.one<unsigned char>(), surface = l.one<unsigned char>();
                m.collision.add(f[0], f[1], f[2], who, surface, int(k));
                for (const Vec3& v : f) {
                    p.box.min = {std::min(p.box.min.x, v.x), std::min(p.box.min.y, v.y), std::min(p.box.min.z, v.z)};
                    p.box.max = {std::max(p.box.max.x, v.x), std::max(p.box.max.y, v.y), std::max(p.box.max.z, v.z)};
                }
            }
        }
        readPlaced(l, m.partSounds);
    }

    TurnedZone zoneOf(FileReader& l) {
        TurnedZone z;
        for (Vec3& a : z.axis) a = l.one<Vec3>();
        z.offset = l.one<Vec3>();
        return z;
    }

    void readRopes(FileReader& l, MapCpu& m) {
        m.ropes.resize(l.count(100));
        for (Rope& r : m.ropes) {
            r.points.resize(l.count(12));
            if (r.points.size() < 2) throw std::runtime_error("bad rope");
            l.copy(r.points.data(), r.points.size() * 12);
            r.up = l.one<Vec3>();
            r.plane = l.one<Vec3>();
            for (float* v : {&r.run, &r.walk, &r.acceleration, &r.braking, &r.sideways, &r.holdsAfter, &r.leavesAfter}) *v = l.one<float>();
            r.automatic = l.one<int>() != 0;
            r.zone = zoneOf(l);
            r.piece = l.one<int>();
            if (r.piece < -1 || r.piece >= int(m.pieces.size())) throw std::runtime_error("bad piece of a rope");
        }
        m.winds.resize(l.count(52));
        for (WindCpu& q : m.winds) {
            q.zone = zoneOf(l);
            q.floor = l.one<float>();
        }
        const size_t sounds = l.count(8);
        for (size_t k = 0; k < sounds; k++) m.ropeSounds.push_back(readEvent(l));
    }

    void readPortals(FileReader& l, MapCpu& m) {
        m.portals.resize(l.count(100));
        for (PortalCpu& p : m.portals) {
            p.zone = zoneOf(l);
            p.from = l.one<Vec3>();
            p.fromYaw = l.one<float>();
            p.to = l.one<Vec3>();
            for (float* v : {&p.toYaw, &p.delay, &p.rests, &p.nearer}) *v = l.one<float>();
            p.enterAt = l.one<Vec3>();
            p.arriveAt = l.one<Vec3>();
            for (std::string* s : {&p.enters, &p.arrives, &p.leaves, &p.throwsOut}) *s = l.text();
            p.lights.resize(l.count(68));
            for (auto& q : p.lights) {
                q.name = l.text();
                l.copy(q.at, 64);
            }
        }
        readPlaced(l, m.portalSounds);
    }
}

bool loadMap(const std::wstring& file, MapCpu& m, std::string& error) try {
    FileReader l;
    if (!readWhole(file, l.b)) {
        error = "could not open the map file";
        return false;
    }
    char mark[4];
    l.copy(mark, 4);
    const auto is = [&](int version) { return std::memcmp(mark, kMapVersions[version], 4) == 0; };
    const bool painted = is(0), turning = painted || is(1), hasPortals = turning || is(2), byThemselves = hasPortals || is(3),
        hasSteps = byThemselves || is(4), hasRopes = hasSteps || is(5), orientedZones = hasRopes || is(6);
    if (!orientedZones && !is(7)) {
        error = "map file from another version; convert it again";
        return false;
    }
    m.sun = l.one<Vec3>();
    m.sunColor = l.one<Vec3>();
    m.indirectLight = l.one<Vec3>();
    l.copy(m.fog, 48);
    m.reflection.resize(l.count(4));
    for (size_t k = 0; k < m.reflection.size(); k++) {
        auto& q = m.reflection[k];
        q.resize(l.count(2));
        if (k > 7 || q.size() != (size_t(128) >> k) * (size_t(128) >> k) * 24)
            throw std::runtime_error("bad reflection");
        l.copy(q.data(), q.size() * 2);
    }
    m.spawnPoints.resize(l.count(16));
    for (auto& i : m.spawnPoints) {
        i.pos = l.one<Vec3>();
        i.yaw = l.one<float>();
    }
    readMaterials(l, m.textures, m.materials);
    for (auto& a : m.materials) l.copy(a.x, 80);
    const int nt = int(m.textures.size());
    if (painted) readPrograms(l, m);
    m.meshes.resize(l.count(16));
    for (auto& a : m.meshes) {
        a.name = l.text();
        const int nv = l.one<int>(), ni = l.one<int>(), ns = l.one<int>();
        const size_t remaining = l.b.size() - l.p;
        if (nv < 0 || ni < 0 || ns < 0 || size_t(nv) * 40 + size_t(ni) * 4 + size_t(ns) * 12 > remaining)
            throw std::runtime_error("bad mesh");
        a.v.resize(nv);
        l.copy(a.v.data(), a.v.size() * sizeof(Vertex));
        a.i.resize(ni);
        l.copy(a.i.data(), a.i.size() * 4);
        a.s.resize(ns);
        l.copy(a.s.data(), a.s.size() * sizeof(SectionCpu));
        for (auto& s : a.s)
            if (s.start < 0 || s.total < 0 || s.start > ni - s.total) throw std::runtime_error("bad section");
    }
    for (int i; painted && (i = l.one<int>()) != -1;) {
        if (i < 0 || i >= int(m.meshes.size())) throw std::runtime_error("bad mesh");
        MeshCpu& a = m.meshes[size_t(i)];
        if (a.v.size() * 48 > l.b.size() - l.p) throw std::runtime_error("bad mesh");
        a.more.resize(a.v.size() * 12);
        l.copy(a.more.data(), a.more.size() * 4);
    }
    m.colors.resize(l.count(4));
    l.copy(m.colors.data(), m.colors.size() * 4);
    m.pieces.resize(l.count(164));
    for (auto& a : m.pieces) {
        a.mesh = l.one<int>();
        l.copy(a.m, 64);
        a.materials.resize(l.count(4));
        l.copy(a.materials.data(), a.materials.size() * 4);
        a.surfaces.resize(a.materials.size());
        l.copy(a.surfaces.data(), a.surfaces.size());
        a.colors = l.one<int>();
        a.light = l.one<int>();
        a.shadow = l.one<int>();
        l.copy(a.lightDecal, 80);
        if (a.mesh < 0 || a.mesh >= int(m.meshes.size())) throw std::runtime_error("bad part");
        if (a.light < -1 || a.light >= nt || a.shadow < -1 || a.shadow >= nt || a.colors < -1
            || (a.colors >= 0 && a.colors + m.meshes[a.mesh].v.size() > m.colors.size()))
            throw std::runtime_error("bad part lighting");
        for (int k : a.materials)
            if (k < 0 || k >= int(m.materials.size())) throw std::runtime_error("bad part material");
    }
    for (int only = 0; only < (hasSteps ? 4 : 3); only++) {
        World& to = only < 3 ? m.collision : m.steps;
        std::vector<std::array<Vec3, 3>> ts(l.count(37));
        if (!ts.empty()) l.copy(ts.data(), ts.size() * 36);
        std::vector<unsigned char> ps(ts.size());
        if (!ps.empty()) l.copy(ps.data(), ps.size());
        to.expect(ts.size());
        for (size_t i = 0; i < ts.size(); i++) to.add(ts[i][0], ts[i][1], ts[i][2], only % 3, ps[i]);
    }
    if (orientedZones) {
        m.fallZones.resize(l.count(52));
        for (auto& q : m.fallZones) {
            for (Vec3& a : q.axis) a = l.one<Vec3>();
            q.offset = l.one<Vec3>();
            q.minZ = l.one<float>();
        }
    } else {
        m.fallZones.resize(l.count(24));
        for (auto& q : m.fallZones) {
            const Vec3 mn = l.one<Vec3>(), mx = l.one<Vec3>();
            q = FallZone::fromBox({mn, mx});
        }
    }
    readParts(l, m, byThemselves, turning);
    if (hasRopes) readRopes(l, m);
    if (hasPortals) readPortals(l, m);
    m.collision.prepare();
    m.steps.prepare();
    return true;
}

catch (const std::exception& e) {
    error = e.what();
    return false;
}
