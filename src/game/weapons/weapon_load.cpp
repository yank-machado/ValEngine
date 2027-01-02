// Reading of the .weapon file, in a thread of its own.
#include "game/weapons/weapon_internal.h"
#include "engine/core/chunks.h"
#include "engine/core/file_reader.h"
#include "engine/render/shader.h"
#include <d3dcompiler.h>
#include <filesystem>
#include <fstream>

static P<ID3D11VertexShader> screenProgram(ID3D11Device* d, const std::vector<char>& pixel) {
    P<ID3D11ShaderReflection> r;
    D3D11_SHADER_DESC sd{};
    if (FAILED(D3DReflect(pixel.data(), pixel.size(), IID_PPV_ARGS(&r))) || FAILED(r->GetDesc(&sd))) return {};
    std::map<UINT, std::pair<std::string, std::string>> fields;
    for (UINT i = 0; i < sd.InputParameters; i++) {
        D3D11_SIGNATURE_PARAMETER_DESC q{};
        r->GetInputParameterDesc(i, &q);
        const std::string n = q.SemanticName;
        if (q.SystemValueType == D3D_NAME_IS_FRONT_FACE || fields.count(q.Register)) continue;
        const bool pos = q.SystemValueType == D3D_NAME_POSITION;
        const std::string v = pos ? "p" : n == "COLOR" ? "1" : n != "TEXCOORD" ? "0" : q.SemanticIndex < 4 ? "float4(uv, uv)"
            : q.SemanticIndex == 7 ? "float4(0, 0, 0, 1)" : q.SemanticIndex == 10 ? "float4(1, 0, 0, 0)" : q.SemanticIndex == 11
            ? "float4(0, 0, 1, 1)" : "p";
        fields[q.Register] = {pos ? "SV_POSITION" : n + std::to_string(q.SemanticIndex), v};
    }
    std::string e, c;
    UINT k = 0;
    for (const auto& [reg, x] : fields) {
        for (; k < reg; k++) {
            e += "float4 v" + std::to_string(k) + ":UNUSED" + std::to_string(k) + ";";
            c += "o.v" + std::to_string(k) + "=0;";
        }
        const std::string v = "v" + std::to_string(k++);
        e += "float4 " + v + ":" + x.first + ";";
        c += "o." + v + "=" + x.second + ";";
    }
    const std::string f = "cbuffer C:register(b13){float4 t;} struct S{" + e
        + "}; S main(uint i:SV_VertexID){float2 uv=float2(i&1,i>>1); float4 p=float4((uv.x*2-1)*t.x,(1-uv.y*2)*t.y,1,1); S o; "
        + c + " return o;}";
    P<ID3DBlob> b, er;
    P<ID3D11VertexShader> vs;
    if (SUCCEEDED(compileShader(f.data(), f.size(), "main", "vs_5_0", 0, &b, &er)))
        d->CreateVertexShader(b->GetBufferPointer(), b->GetBufferSize(), nullptr, &vs);
    return vs;
}

std::shared_ptr<Weapon::Package> Weapon::read(ID3D11Device* d, const std::wstring& file, const Package* base) {
    auto pac = std::make_shared<Package>();
    Package& q0 = *pac;
    const bool eBase = !base;
    const Package& b0 = eBase ? q0 : *base;
    FileReader l;
    if (!readWhole(file, l.b)) throw std::runtime_error("could not open the weapon file");
    joinChunks(l.b, file);
    char mark[4];
    l.copy(mark, 4);
    if (std::memcmp(mark, eBase ? "TRAm" : "TRAt", 4)) throw std::runtime_error("weapon file from another version");
    std::vector<TextureCpu> ts;
    std::vector<PaintCpu> pt;
    readMaterials(l, ts, q0.mat);
    readPaints(l, pt, q0.mat.size(), ts.size());
    if (!eBase && (q0.portrait = l.one<int>()) >= int(ts.size())) throw std::runtime_error("bad portrait");
    if (eBase)
        if (TextureCpu r{110, 0, 128, 128, {}}; const size_t n = l.count(4)) {
            // reflection: levels filtered by the extractor, six faces each
            if (n != 8) throw std::runtime_error("bad weapon reflection");
            r.mips.resize(n);
            for (size_t k = 0; k < n; k++) {
                const size_t q = l.count(2), side = size_t(128) >> k;
                if (q != side * side * 24) throw std::runtime_error("bad weapon reflection");
                r.mips[k].resize(q * 2);
                l.copy(r.mips[k].data(), q * 2);
            }
            q0.reflection = createTextures(d, {r})[0];
        }
    auto bone = [&] {
        Bone o;
        l.copy(&o, 40);
        return o;
    };
    if ((l.one<int>() != 0) != eBase) throw std::runtime_error(eBase ? "weapon without arms" : "not a skin file");
    if (eBase) q0.mod[0] = readModel(l, d, q0.mat.size());
    q0.mod[1] = readModel(l, d, q0.mat.size());
    if (q0.hasMagazine = l.one<int>() != 0) q0.mod[2] = readModel(l, d, q0.mat.size());
    for (size_t n = l.count(12); n--;) {
        Piece p;
        p.type = l.one<int>();
        p.bone = l.text();
        p.scale = l.one<float>();
        p.m = readModel(l, d, q0.mat.size());
        for (auto& c : p.clip) {
            c.q.resize(l.count(4));
            c.dur = l.one<float>();
            for (auto& q : c.q) {
                q.resize(p.m.names.size());
                for (auto& o : q) o = bone();
            }
        }
        if (p.hasScopeFrame = l.one<int>() != 0) p.scopeFrame = readModel(l, d, q0.mat.size());
        p.traces.resize(l.count(12));
        for (auto& k : p.traces) {
            k.mat = l.one<int>();
            k.l = l.one<float>();
            k.a = l.one<float>();
            if (k.mat < 0 || size_t(k.mat) >= q0.mat.size()) throw std::runtime_error("bad reticle");
            if (pt[size_t(k.mat)].exists) k.vs = screenProgram(d, pt[size_t(k.mat)].ps.code);
        }
        q0.pieces.push_back(std::move(p));
    }
    {
        Ammo& u = q0.mun;
        u.second = l.one<int>();
        if (u.hasSecond = l.one<int>() != 0) u.seg = readModel(l, d, q0.mat.size());
        u.point = l.text();
        u.count = std::clamp(l.one<int>(), 0, 32);
        u.shows = l.one<int>() != 0;
        u.hidesOnShot = l.one<int>() != 0;
        if (u.hasBullet = l.one<int>() != 0) u.bullet = readModel(l, d, q0.mat.size());
        for (Ejects& e : u.released) {
            if (!(e.found = l.one<int>() != 0)) continue;
            e.point = l.text();
            float v[10];
            l.copy(v, sizeof v);
            e.min = v[0];
            e.max = v[1];
            e.dir = {v[2], v[3], v[4]};
            e.coneH = v[5];
            e.coneV = v[6];
            e.inherits = v[7] > 0;
            e.life = v[8];
            e.spin = v[9];
            if (e.hasModel = l.one<int>() != 0) e.m = readModel(l, d, q0.mat.size());
        }
        for (int& n : u.onShot) n = l.one<int>();
    }
    q0.attachment.resize(l.count(4));
    if (!q0.attachment.empty()) l.copy(q0.attachment.data(), q0.attachment.size() * 4);
    if (!q0.attachment.empty() && q0.attachment.size() != q0.mod[1].names.size())
        throw std::runtime_error("bad skin layers");
    q0.fx.read(l, d, q0.mat.size(), !eBase);
    for (size_t n = l.count(20); n--;) {
        const std::string name = l.text();
        const int mo = l.one<int>();
        if (mo < 0 || mo > 2) throw std::runtime_error("bad animation");
        Anim& a = q0.anims[{name, mo}];
        a.owner = &q0;
        a.enters = l.one<float>();
        a.exits = l.one<float>();
        for (size_t k = l.count(8); k--;) {
            const std::string s = l.text();
            a.parts[s] = l.one<float>();
        }
        for (size_t k = l.count(16); k--;) {
            Anim::Banner v;
            v.t = l.one<float>();
            v.type = l.one<int>();
            v.valid = l.one<int>();
            v.end = l.one<int>();
            if (v.type == 13) a.leaves = float(v.valid) / 1000;
            else a.banners.push_back(v);
        }
        for (size_t k = l.count(8); k--;) {
            const float t = l.one<float>();
            a.sounds.push_back({t, l.one<int>()});
        }
        a.loop = l.one<float>();
        a.additive = l.one<int>();
        a.dur = l.one<float>();
        a.q.resize(l.count(40));
        if (a.q.empty()) throw std::runtime_error("empty animation");
        for (auto& q : a.q) {
            q.resize((mo ? q0 : b0).mod[mo ? 1 : 0].names.size());
            for (auto& o : q) o = bone();
        }
    }
    q0.shot[0] = l.one<int>();
    q0.shot[1] = l.one<int>();
    q0.shot[2] = l.one<int>();
    q0.kills.resize(l.count(4));
    for (int& a : q0.kills) a = l.one<int>();
    for (size_t n = l.count(8); n--;) {
        ActionSound a;
        a.action = l.text();
        a.sound = l.one<int>();
        a.lag = l.one<float>();
        if (!eBase) a.tail = l.one<int>() != 0;
        q0.ofEffect.push_back(a);
    }
    for (size_t n = l.count(12); n--;) {
        Line f;
        f.shot = l.one<int>();
        for (size_t k = l.count(8); k--;) {
            ActionSound a;
            a.action = l.text();
            a.sound = l.one<int>();
            f.actions.push_back(a);
        }
        f.kills.resize(l.count(4));
        for (int& a : f.kills) a = l.one<int>();
        q0.voiceLines.push_back(std::move(f));
    }
    for (size_t n = l.count(8); n--;) {
        ActionSound a;
        a.action = l.text();
        a.sound = l.one<int>();
        q0.voice.push_back(a);
    }
    q0.events = readEvents(l);
    const int ne = int(q0.events.size());
    for (const auto& a : q0.voice)
        if (a.sound < 0 || a.sound >= ne) throw std::runtime_error("missing voice line");
    for (int a : q0.kills)
        if (a < 0 || a >= ne) throw std::runtime_error("missing kill sound");
    for (const auto& a : q0.ofEffect)
        if (a.sound < 0 || a.sound >= ne) throw std::runtime_error("missing effect sound");
    for (const Line& f : q0.voiceLines) {
        bool good = f.shot >= -1 && f.shot < ne;
        for (const auto& a : f.actions) good &= a.sound >= 0 && a.sound < ne;
        for (int a : f.kills) good &= a >= 0 && a < ne;
        if (!good) throw std::runtime_error("missing state sound");
    }
    for (const auto& a : q0.anims)
        for (const auto& s : a.second.sounds)
            if (s.second < 0 || s.second >= ne) throw std::runtime_error("missing sound");
    for (int t : q0.shot)
        if (t < -1 || t >= ne) throw std::runtime_error("missing shot sound");
    if (eBase) {
        Table t;
        for (size_t n = l.count(8); n--;) {
            const std::string name = l.text();
            auto& v = t[name];
            v.resize(l.count(4));
            if (!v.empty()) l.copy(v.data(), v.size() * 4);
        }
        q0.num = WeaponStats::assemble(t);
    }
    if (!eBase) {
        if (q0.hasJoined = l.one<int>() != 0) q0.joined = readModel(l, d, q0.mat.size());
        for (size_t n = l.count(32); n--;) {
            Spin g;
            g.bone = l.text();
            for (float* x : {&g.still, &g.start, &g.shooting, &g.rises, &g.loose, &g.descends, &g.recovery})
                *x = l.one<float>();
            q0.spins.push_back(g);
        }
        for (size_t n = l.count(28); n--;) {
            Loose s;
            s.bone = l.text();
            for (float* x : {&s.loses, &s.recovery, &s.worldPos, &s.worldSpin, &s.limit, &s.weight}) *x = l.one<float>();
            q0.looseParts.push_back(s);
        }
        for (size_t n = l.count(48); n--;) {
            Extra e;
            e.point = l.text();
            e.local = bone();
            if (l.one<int>() == 0) {
                if (e.point.starts_with(names::kSightPrefix)) {
                    LiveSight v;
                    v.action = e.point.substr(5);
                    v.dur = l.one<float>();
                    v.q.resize(l.count(40));
                    const size_t no = l.count(40);
                    for (auto& q : v.q) {
                        q.resize(no);
                        for (auto& o : q) o = bone();
                    }
                    q0.liveSights.push_back(std::move(v));
                }
                continue;
            }
            e.m = readModel(l, d, q0.mat.size());
            if (e.point.starts_with(names::kOptionPrefix)) {
                if (sscanf_s(e.point.c_str() + std::strlen(names::kOptionPrefix), "%d/%d", &e.option, &e.options) != 2 || e.options < 1)
                    throw std::runtime_error("piece with a wrong option");
                e.point.erase(0, e.point.rfind('>') + 1);
            }
            if (e.point.starts_with(names::kCharacterPrefix)) {
                e.action = e.point.substr(11);
                e.point = "Root";
                e.dur = l.one<float>();
                e.q.resize(l.count(40));
                if (e.q.empty()) throw std::runtime_error("character without animation");
                for (auto& q : e.q) {
                    q.resize(e.m.names.size());
                    for (auto& o : q) o = bone();
                }
            }
            q0.extras.push_back(std::move(e));
        }
        if (b0.num.knife.exists) {
            q0.combo = std::clamp(l.one<int>(), 1, 5);
            for (size_t n = l.count(60); n--;) {
                Other o;
                o.slot = l.text();
                o.point = l.text();
                o.local = bone();
                o.follows = l.one<int>() != 0;
                o.m = readModel(l, d, q0.mat.size());
                o.points.resize(l.count(48));
                for (auto& p : o.points) {
                    p.name = l.text();
                    p.bone = l.text();
                    p.local = bone();
                }
                for (size_t k = l.count(48); k--;) {
                    Extra e;
                    e.point = l.text();
                    e.local = bone();
                    if (l.one<int>() == 0) continue;
                    e.m = readModel(l, d, q0.mat.size());
                    o.extras.push_back(std::move(e));
                }
                for (size_t k = l.count(28); k--;) {
                    Anim& a = o.anims[l.text()];
                    a.owner = &q0;
                    for (float* x : {&a.enters, &a.exits, &a.loop, &a.dur}) *x = l.one<float>();
                    a.additive = l.one<int>();
                    a.q.resize(l.count(40));
                    if (a.q.empty()) throw std::runtime_error("empty animation");
                    for (auto& q : a.q) {
                        q.resize(o.m.names.size());
                        for (auto& b : q) b = bone();
                    }
                }
                q0.others.push_back(std::move(o));
            }
            if (l.p < l.b.size()) {
                q0.turns.resize(l.count(8));
                for (auto& t : q0.turns) {
                    t.action = l.text();
                    t.at = l.one<float>();
                }
                q0.reshapes = l.one<int>() != 0;
                for (size_t n = l.count(8); n--;) {
                    const std::string a = l.text();
                    const float life = l.one<float>();
                    q0.lives[a] = life > 0 ? life : 1e9f;
                }
                q0.fx.lives = !q0.lives.empty();
            }
        }
    }
    if (q0.mod[1].bone("Root") < 0 || (eBase && (!q0.anims.count({names::kIdle, 0}) || q0.mod[0].bone("Camera") < 0
        || q0.mod[0].bone("R_WeaponPoint") < 0)))
        throw std::runtime_error("missing bones or idle pose");
    // Knives whose animation program receives its idle only while playing (the whip of Gunslinger 2) have none in the file and went
    // back to the model's straight pose, loose from the hand. The equip ends where the idle begins, so its last frame stays.
    if (!eBase && base->num.knife.exists) {
        auto rests = [](const Anim& equip) {
            Anim a;
            a.owner = equip.owner;
            a.dur = 1;
            a.q = {equip.q.back()};
            return a;
        };
        const auto e = q0.anims.find({names::kEquip, 1});
        if (e != q0.anims.end() && !e->second.additive && !q0.anims.count({names::kIdle, 1}))
            q0.anims[{names::kIdle, 1}] = rests(e->second);
        for (Other& o : q0.others)
            if (const auto i = o.anims.find(names::kEquip); i != o.anims.end() && !i->second.additive
                && !o.anims.count(names::kIdle))
                o.anims[names::kIdle] = rests(i->second);
    }
    // Where the weapon attaches: the hand bone (R_WeaponPoint) turns with the hand, and between two recorded frames its math
    // leaves the curve and the weapon shakes (the Operator hand turns 60 degrees in 0.02 s when releasing the bolt).
    // The weapon's own bone (WeaponGameOverride) is smooth. R_WeaponMaster, its unused child, stores the hand socket measured
    // in it, frame by frame.
    // Some animations were resampled to a broken rate (the equip and the reload of the Operator, 49.7 per second), and a hand that
    // turns fast is out of place in the frames themselves: the socket shook half a centimeter over a weapon it never leaves in the
    // others. In these the socket only takes places that hold.
    if (const Model& mb = eBase ? q0.mod[0] : base->mod[0]; true) {
        const int wp = mb.bone("R_WeaponPoint"), owner = mb.bone("WeaponGameOverride"), vacant = mb.bone("R_WeaponMaster");
        if (wp >= 0 && owner >= 0 && vacant >= 0 && mb.parents[size_t(vacant)] == owner) {
            auto climb = [&](const std::vector<Bone>& p, int i) {
                std::pair<Quat, Matrix> r{p[size_t(i)].r, matrix(p[size_t(i)])};
                for (int a = mb.parents[size_t(i)]; a >= 0; a = mb.parents[size_t(a)])
                    r = {p[size_t(a)].r * r.first, r.second * matrix(p[size_t(a)])};
                return r;
            };
            for (auto& [lookupKey, a] : q0.anims)
                if (lookupKey.second == 0 && !a.additive) {
                    for (auto& p : a.q) {
                        if (p.size() != mb.parents.size()) continue;
                        const auto [qp, mp] = climb(p, wp);
                        const auto [qd, md] = climb(p, owner);
                        const float d[3]{mp[12] - md[12], mp[13] - md[13], mp[14] - md[14]};
                        float t[3];
                        for (int e = 0; e < 3; e++) {
                            const float* l = &md[size_t(e) * 4];
                            t[e] = (d[0] * l[0] + d[1] * l[1] + d[2] * l[2]) / std::max(1e-6f,
                                l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
                        }
                        p[size_t(vacant)] = {normal(inverse(qd) * qp), {t[0], t[1], t[2]}, {1, 1, 1}};
                    }
                    const float rate = float(a.q.size() - 1) / std::max(a.dur, 1e-3f), beat = rate / 30;
                    if (b0.num.knife.exists || a.q.size() < 8 || std::abs(beat - std::round(beat)) < .02f) continue;
                    // the usual place: the frame with the smallest distance to all the others
                    size_t usual = 0;
                    float least = 1e30f;
                    for (size_t i = 0; i < a.q.size(); i++) {
                        float sum = 0;
                        for (const auto& p : a.q) {
                            const Vec3 d = p[size_t(vacant)].t - a.q[i][size_t(vacant)].t;
                            sum += std::sqrt(dot(d, d));
                        }
                        if (sum < least) {
                            least = sum;
                            usual = i;
                        }
                    }
                    // A handoff stays in its new place (the Classic's own bone drops 2.6 cm at the end of the reload); the shake
                    // never holds one.
                    constexpr size_t kHolds = 6;
                    Bone still = a.q[usual][size_t(vacant)];
                    for (size_t i = 0; i < a.q.size(); i++) {
                        const Bone here = a.q[i][size_t(vacant)];
                        bool holds = i + kHolds <= a.q.size();
                        for (size_t k = i + 1; holds && k < i + kHolds; k++) {
                            const Vec3 d = a.q[k][size_t(vacant)].t - here.t;
                            holds = dot(d, d) < .1f * .1f;
                        }
                        if (holds) still = here;
                        a.q[i][size_t(vacant)] = still;
                    }
                }
        }
    }
    if (const Model& mb = b0.mod[0]; b0.num.knife.exists) {
        const int hand = mb.bone("L_Hand"), arm = mb.bone("L_Clavicle");
        for (auto& [lookupKey, a] : q0.anims) {
            if (lookupKey.second != 0 || a.additive || hand < 0 || arm < 0) continue;
            Vec3 last;
            for (size_t k = 0; k < a.q.size() && !a.jump; k++) {
                Matrix g = matrix(a.q[k][size_t(hand)]);
                for (int i = mb.parents[size_t(hand)]; i >= 0; i = mb.parents[size_t(i)]) g = g * matrix(a.q[k][size_t(i)]);
                const Vec3 h{g[12], g[13], g[14]}, d = h - last;
                if (k && dot(d, d) > 35 * 35 && std::abs(last.y) > last.x * .85f) a.jump = k;
                last = h;
            }
            if (!a.jump) continue;
            a.jumps.assign(mb.names.size(), 0);
            for (size_t i = 0; i < a.jumps.size(); i++)
                a.jumps[i] = int(i) == arm || (mb.parents[i] >= 0 && a.jumps[size_t(mb.parents[i])]);
        }
    }
    // Scope glass: dark from outside; transparent while aiming.
    for (auto& m : q0.mat)
        if (m.name.find("Glass") != m.name.npos) {
            m.color = m.normal = m.mra = m.color2 = -1;
            m.options &= ~(32 | 64);
            m.tint[0] = .015f;
            m.tint[1] = .022f;
            m.tint[2] = .035f;
        }
    for (size_t i = 0; i < q0.mat.size() && i < pt.size(); i++)
        if (!q0.mat[i].mode && pt[i].exists)
            q0.mat[i].mode = 3;  // 3: only exists with the game's program, our version cannot draw it
    q0.noGlass = q0.mat;
    for (auto& m : q0.noGlass)
        if (m.name.find("Glass") != m.name.npos) m.mode = 0;
    smoothGradients(ts, pt);
    q0.tex = createTextures(d, ts);
    q0.pin = Paints::create(d, pt, q0.tex);
    return pac;
}
