// HLSL of space_scene.cpp, compiled when the rhythm room opens. Colors are in linear light.
#pragma once

static const char kSpaceShader[] = R"(
struct Ball {
    float4 at;    // center, radius
    float4 look;  // hold, opacity, timing ring (1 far, 0 closed, negative: none), how much of the hold is left
    float4 now;   // being held, covered by shots, seconds since it broke (negative: whole), missed
};

cbuffer C : register(b0) {
    row_major float4x4 vp;
    float4 eye, ahead, right, up;  // w: time, exposure, face of the sky being painted, where the orbs are
    float4 area;  // where the player walks: smallest x and y, largest x and y
    Ball balls[24];
    float4 music[8];  // strength of each range of the sound now, from bass to treble
};

TextureCube tSky : register(t0);
Texture2D tFlat : register(t1);
SamplerState sa : register(s0);

float hash1(float n) { return frac(sin(n * 91.3458) * 47453.5453); }
float hash3(float3 p) {
    p = frac(p * .1031);
    p += dot(p, p.zyx + 31.32);
    return frac((p.x + p.y) * p.z);
}
float2 hash2(float2 p) {
    float3 q = frac(p.xyx * float3(.1031, .1030, .0973));
    q += dot(q, q.yzx + 33.33);
    return frac((q.xx + q.yz) * q.zy);
}
float noise(float3 p) {
    float3 i = floor(p), f = p - i;
    f = f * f * (3 - 2 * f);
    float4 a = float4(hash3(i), hash3(i + float3(1, 0, 0)), hash3(i + float3(0, 1, 0)), hash3(i + float3(1, 1, 0)));
    float4 b = float4(hash3(i + float3(0, 0, 1)), hash3(i + float3(1, 0, 1)), hash3(i + float3(0, 1, 1)), hash3(i + 1));
    a = lerp(a, b, f.z);
    a.xy = lerp(a.xz, a.yw, f.x);
    return lerp(a.x, a.y, f.y);
}
float fbm(float3 p) {
    float s = 0, w = .5;
    for (int k = 0; k < 6; k++) {
        s += noise(p) * w;
        p = p.yzx * 2.03 + 7.1;
        w *= .5;
    }
    return s;
}

// The work image has few bits: without this grain the dark gradients come out in bands.
float4 finish(float3 c, float a, float2 pixel) {
    float g = frac(52.9829189 * frac(dot(pixel, float2(.06711056, .00583715)))) - .5;
    return float4(max(c, 0) * (1 + g * float3(.03, .03, .06)) / max(ahead.w, .05), a);
}

struct S {
    float4 p : SV_Position;
    float2 q : Q;
};
S vsFull(uint i : SV_VertexID) {
    S o;
    o.q = float2((i << 1) & 2, i & 2) * 2 - 1;
    o.p = float4(o.q, 0, 1);
    return o;
}

// The sky is painted once, on the six faces of a cube.
float4 psPaint(S i) : SV_Target {
    float u = i.q.x, v = -i.q.y;
    int face = int(right.w + .5);
    float3 d = face == 0 ? float3(1, -v, -u) : face == 1 ? float3(-1, -v, u) : face == 2 ? float3(u, 1, v)
        : face == 3 ? float3(u, -1, -v) : face == 4 ? float3(u, -v, 1) : float3(-u, -v, -1);
    d = normalize(d);
    float h = d.z;
    float warp = fbm(d * 1.9 + 3.7);
    float clouds = fbm(d * 2.3 + warp * 1.6), fine = fbm(d * 6 + warp * 2.2 + 11);
    float3 c = lerp(float3(.017, .007, .058), float3(.006, .004, .026), saturate(h * 1.4));
    c += pow(saturate(clouds * 2.1 - .85), 2) * float3(.11, .030, .27);
    c += pow(saturate(fbm(d * 2.9 + 23 - warp) * 2.2 - 1.0), 2) * float3(.22, .025, .17);
    // the galaxy crosses the sky ahead
    float t = dot(d, normalize(float3(-.465, -.4725, .5925))) + (warp - .5) * .22;
    float dust = smoothstep(.36, .62, fine);
    c += exp(-t * t * 20) * float3(.045, .018, .12) * (.4 + 1.2 * clouds);
    c += exp(-t * t * 95) * dust * float3(.17, .08, .29);
    c += exp(-t * t * 420) * dust * dust * float3(.16, .10, .17);
    // light on the horizon, over a sea of mist
    float streak = fbm(float3(d.xy / max(length(d.xy), .05) * 2.4, h * 13) + 5);
    float2 l = float2(h - .015 - (warp - .5) * .10, h + .075 + (streak - .5) * .10);
    c += exp(-abs(l.x) * (l.x > 0 ? 9 : 14)) * float3(.045, .15, .52) * (.35 + 1.1 * streak);
    c += exp(-l.y * l.y * 420) * float3(.42, .07, .46) * smoothstep(.3, .7, streak);
    if (h < 0) c = lerp(c, float3(.035, .010, .085) * (.5 + clouds), saturate(-h * 2.6));
    return float4(c * .8, 1);
}

float3 stars(float3 d, float cells, float seed) {
    float3 a = abs(d);
    float2 g = a.x > a.y && a.x > a.z ? d.yz / d.x : a.y > a.z ? d.xz / d.y : d.xy / d.z;
    float side = a.x > a.y && a.x > a.z ? sign(d.x) : a.y > a.z ? 3 + sign(d.y) : 6 + sign(d.z);
    g *= cells;
    float2 cell = floor(g), r = hash2(cell + seed + side * 37), where = hash2(cell * 1.7 + seed * 3.1 + side * 11);
    if (r.x < .80) return 0;
    float far = length(g - cell - .15 - .7 * where), size = .035 + .045 * r.y * r.y;
    float shine = pow((r.x - .80) / .20, 4) * 1.8 + .10;
    shine *= .8 + .2 * sin(eye.w * (1 + 2 * r.y) + r.x * 90);
    return smoothstep(size * 1.9, size * .3, far) * shine * lerp(float3(.62, .72, 1), float3(1, .80, .95), where.x);
}

float4 psSky(S i) : SV_Target {
    float3 d = normalize(ahead.xyz + right.xyz * i.q.x + up.xyz * i.q.y);
    float3 c = tSky.SampleLevel(sa, d, 0).rgb;
    c += (stars(d, 34, 1) + stars(d, 62, 7) * .6) * smoothstep(-.02, .2, d.z);
    return finish(c, 1, i.p.xy);
}

struct W {
    float4 p : SV_Position;
    float3 w : W;
    nointerpolation float n : N;
};
static const float2 kQuad[6] = { {0,0},{1,0},{1,1},{0,0},{1,1},{0,1} };

W vsFloor(uint i : SV_VertexID) {
    W o;
    o.w = float3(lerp(float2(area.x, area.y), float2(up.w, area.w), kQuad[i]), 0);
    o.n = 0;
    o.p = mul(vp, float4(o.w, 1));
    return o;
}

float soundAt(int band) { return music[band / 4][band % 4]; }

// Equalizer over the line where the space meets the mist, as far as the sky: bass ahead, treble to the sides.
struct E {
    float4 p : SV_Position;
    float3 q : Q;  // across the bar, along it, height of the bar
    nointerpolation float2 n : N;  // mirrored under the horizon, distance from the middle
};
E vsMusic(uint i : SV_VertexID, uint k : SV_InstanceID) {
    float2 q = kQuad[i % 6];
    bool mirrored = i >= 6;
    float j = k / 2, along = j / 109, f = along * 31;
    float level = lerp(soundAt(int(f)), soundAt(min(int(f) + 1, 31)), frac(f));
    float height = .006 + .20 * level * (1 - .35 * along);
    float angle = (j + .5 + (q.x - .5) * .42) * .0150 * (k % 2 ? 1 : -1);
    E o;
    o.q = float3(q.x, q.y, height);
    o.n = float2(mirrored ? 1 : 0, along);
    float3 d = float3(cos(angle), sin(angle), -.05 + (mirrored ? -.42 : 1) * height * q.y);
    o.p = mul(vp, float4(eye.xyz + d * 4000, 1));
    return o;
}
float4 psMusic(E i) : SV_Target {
    // the whole gradient fits in each bar: born from the mist in magenta, through violet, to a light blue tip
    float t = i.q.y, tall = saturate(i.q.z / .16);
    float3 c = lerp(float3(.95, .06, .55), float3(.30, .10, 1.25), smoothstep(.05, .55, t));
    c = lerp(c, float3(.10, .85, 2.0), smoothstep(.45, 1, t) * (.35 + .65 * tall));
    float a = lerp(.05, .85, smoothstep(0, .9, t));
    if (i.n.x > 0) {
        c = float3(.75, .07, .75);
        a = .22 * (1 - t) * (1 - t);
    }
    a *= 1 - smoothstep(.72, 1, i.n.y);
    return finish(c * a, a * .5, i.p.xy);
}

float lineAt(float x, float width) { return exp(-abs(x) / width); }

float4 psFloor(W i) : SV_Target {
    // broken into plates toward the end
    float2 g = i.w.xy / 105, cell = floor(g), best = 0, from = 0;
    float near = 9, edge = 9;
    int x, y;
    for (y = -1; y <= 1; y++) for (x = -1; x <= 1; x++) {
        float2 c = cell + float2(x, y), d = c + .15 + .7 * hash2(c) - g;
        if (dot(d, d) < near) {
            near = dot(d, d);
            best = c;
            from = d;
        }
    }
    for (y = -2; y <= 2; y++) for (x = -2; x <= 2; x++) {
        float2 c = cell + float2(x, y), d = c + .15 + .7 * hash2(c) - g;
        if (any(c != best)) edge = min(edge, dot((from + d) * .5, normalize(d - from)));
    }
    float2 r = hash2(best + 9);
    float middle = (best.x + .15 + .7 * hash2(best).x) * 105, broken = smoothstep(area.z + 10, up.w - 30, middle);
    if (broken > .15 + .85 * r.x) discard;
    float3 to = i.w - eye.xyz;
    float dist = length(to);
    to /= dist;
    float cracks = smoothstep(area.z - 60, area.z + 90, i.w.x);
    float3 c = float3(.0065, .0045, .016) * (.7 + .6 * r.y * cracks);
    // small tiles where the player walks
    float2 t = i.w.xy / 40, e = abs(frac(t - .5) - .5) / max(fwidth(t), 1e-4);
    c += (1 - saturate(min(e.x, e.y))) * (1 - cracks) * float3(.030, .014, .075) * saturate(1.3 - dist / 900);
    c += tSky.SampleLevel(sa, reflect(to, float3(0, 0, 1)), 0).rgb * (.10 + .75 * pow(1 - abs(to.z), 3));
    float beat = .8 + .2 * sin(eye.w * 1.7 + r.x * 6) + .9 * max(soundAt(1), soundAt(3));
    c += cracks * beat * (lineAt(edge, .012) * float3(1.1, .22, .95) + lineAt(edge, .07) * float3(.16, .02, .22)) * (.35 + .65 * r.y);
    float2 rim = min(i.w.xy - area.xy, float2(1e4, area.w - i.w.y));
    float border = min(rim.x, rim.y);
    c += lineAt(border, 2.2) * float3(1.3, .35, 1.5) + lineAt(border, 16) * float3(.14, .03, .22);
    float front = i.w.x - area.z;
    c += lineAt(front, 1.8) * float3(.35, .45, 1.4) + lineAt(front, 13) * float3(.02, .04, .16);
    return finish(c, 1, i.p.xy);
}
)"
R"(
// The two sides and the back. The front one also stops the player but is not drawn: nothing comes between them and the orbs.
W vsWalls(uint i : SV_VertexID) {
    uint wall = i / 6;
    float2 q = kQuad[i % 6];
    float2 a = float2(area.x, wall == 1 ? area.w : area.y), b = wall < 2 ? float2(area.z, a.y) : float2(area.x, area.w);
    W o;
    o.n = wall;
    o.w = float3(lerp(a, b, q.x), q.y * 260);
    o.p = mul(vp, float4(o.w, 1));
    return o;
}

float4 psWalls(W i) : SV_Target {
    float2 t = float2(i.n < 1.5 ? i.w.x : i.w.y, i.w.z) / 40, e = abs(frac(t - .5) - .5) / max(fwidth(t), 1e-4);
    float mesh = 1 - saturate(min(e.x, e.y));
    float high = 1 - i.w.z / 260, close = exp(-length(i.w - eye.xyz) / 110);
    float a = high * (.13 + .55 * mesh) + close * (.08 + .45 * mesh) * high;
    return finish(lerp(float3(.16, .05, .42), float3(.42, .22, 1.1), mesh) * a, a * .55, i.p.xy);
}

// Pieces of rock adrift: boxes with their corners out of place.
W vsRocks(uint i : SV_VertexID, uint k : SV_InstanceID) {
    static const float3 corners[8] = { {-1,-1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1},{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1} };
    static const uint order[36] = { 0,2,1, 0,3,2, 4,5,6, 4,6,7, 0,1,5, 0,5,4, 1,2,6, 1,6,5, 2,3,7, 2,7,6, 3,0,4, 3,4,7 };
    float n = k * 7.13 + 1;
    float4 r = float4(hash1(n), hash1(n + 1.7), hash1(n + 3.1), hash1(n + 4.9));
    uint c = order[i];
    float3 v = corners[c] * (.55 + .45 * float3(hash1(n + c), hash1(n + c * 2.3 + 5), hash1(n + c * 3.7 + 9)));
    if (c > 3) v.xy *= 1.25;
    float far = 1200 + 3000 * r.y, size = lerp(28, 150, r.z * r.z) * (.6 + far / 2600);
    v *= size * float3(1, .8, .32);
    float turn = r.w * 6.28 + eye.w * (.02 + .05 * r.x) * (r.z > .5 ? 1 : -1), lean = (r.x - .5) * .5, s, co;
    sincos(turn, s, co);
    v.xy = float2(v.x * co - v.y * s, v.x * s + v.y * co);
    v.z += v.x * lean;
    // most of them ahead, where the player looks
    float angle = (r.x - .5) * (k % 4 ? 2.6 : 6.28);
    W o;
    o.w = v + float3(cos(angle) * far, sin(angle) * far, -far * .035 - 330 * r.w * r.w + 60 * (r.z - .3)
        + 14 * sin(eye.w * .35 + r.y * 40));
    o.n = r.w;
    o.p = mul(vp, float4(o.w, 1));
    return o;
}

float4 psRocks(W i) : SV_Target {
    float3 n = normalize(cross(ddx(i.w), ddy(i.w))), to = i.w - eye.xyz;
    float dist = length(to);
    to /= dist;
    if (dot(n, to) > 0) n = -n;
    float3 c = float3(.010, .007, .026) + saturate(n.z) * float3(.030, .026, .095) + saturate(-n.z) * float3(.09, .012, .10)
        + pow(1 - abs(dot(n, to)), 2) * float3(.05, .06, .22);
    c *= .75 + .5 * noise(i.w * .03);
    return finish(lerp(c, tSky.SampleLevel(sa, to, 0).rgb, 1 - exp(-dist / 5200)), 1, i.p.xy);
}

struct B {
    float4 p : SV_Position;
    float2 q : Q;  // from the center of the ball, in radiuses
    nointerpolation float3 s : S;
    nointerpolation uint k : K;
};

void basis(float3 center, out float3 s, out float3 r, out float3 u) {
    s = normalize(center - eye.xyz);
    r = normalize(cross(float3(0, 0, 1), s));
    u = cross(s, r);
}

B vsBalls(uint i : SV_VertexID, uint k : SV_InstanceID) {
    Ball b = balls[k];
    float3 s, r, u;
    basis(b.at.xyz, s, r, u);
    B o;
    o.q = (kQuad[i] * 2 - 1) * (b.now.z >= 0 ? 3.4 : 2.8);
    o.s = s;
    o.k = k;
    o.p = mul(vp, float4(b.at.xyz + (r * o.q.x + u * o.q.y) * b.at.w, 1));
    return o;
}

float stroke(float d, float radius, float width, float aa) { return 1 - smoothstep(width - aa, width + aa, abs(d - radius)); }

float4 psBalls(B i) : SV_Target {
    Ball b = balls[i.k];
    float d = length(i.q), aa = max(fwidth(d), 1e-4), opacity = b.look.y;
    bool hold = b.look.x > 0;
    float3 deep = hold ? float3(.004, .06, .42) : float3(.50, .075, .002), mid = hold ? float3(.02, .34, 1.25) : float3(1.25, .33, .012),
        hot = hold ? float3(.95, 1.9, 2.3) : float3(2.3, 1.45, .32);
    if (b.now.z >= 0) {
        // broken: a flash and a wave; the pieces are drawn apart
        float t = b.now.z, wave = 1 + 1.9 * (1 - exp(-t * 7)), left = saturate(1 - t / .5);
        float3 c = hot * exp(-t * 16) * exp(-d * d * 1.1) * 1.6 + mid * exp(-t * 9) * exp(-d * 1.3) * .8;
        c += lerp(mid, hot, .4) * stroke(d, wave, .05 * left, aa) * left * left;
        c *= smoothstep(3.4, 2.6, d);
        return finish(c, 0, i.p.xy);
    }
    float3 c = 0;
    float a = 0;
    bool held = b.now.x > 0, covered = b.now.y > 0;
    float inside = 1 - smoothstep(1 - aa, 1 + aa, d);
    if (inside > 0) {
        float z = sqrt(saturate(1 - d * d));
        float3 s, r, u;
        basis(b.at.xyz, s, r, u);
        float3 n = r * i.q.x + u * i.q.y - s * z;
        // round shading, from a dark side to a lit one, with few and clean colors
        float3 sunAt = normalize(float3(-.50, -.55, .72));
        float sun = dot(n, sunAt);
        c = lerp(deep * .13, deep, smoothstep(-.60, .22, sun));
        c = lerp(c, mid, smoothstep(.02, .86, sun));
        // light gathered on the far side of the glass, opposite to the sun
        c += mid * .55 * pow(saturate(dot(n, normalize(float3(-.35, .45, -.75)))), 2);
        // the mark of the orb: a flat cut gem, always facing the player
        float2 t = float2(i.q.x * .966 - i.q.y * .259, i.q.x * .259 + i.q.y * .966), m = abs(t);
        float shape = max(m.x * .866 + m.y * .5, m.y) - .42, e = max(fwidth(shape), 1e-4);
        c = lerp(c, mid * 1.15, .65 * (1 - smoothstep(0, .22, shape)));
        c = lerp(c, hot * (t.x * .5 + t.y * .866 > 0 ? 1 : .74), 1 - smoothstep(-e, e, shape));
        // the edge turns away into shadow, with light coming back from behind and a reflection of the sun
        c *= lerp(.38, 1, smoothstep(0, .55, z));
        float behind = saturate(dot(n, normalize(float3(.35, .62, -.55)))), edge = pow(1 - z, 2.2);
        c += edge * behind * lerp(mid, float3(1.5, .35, 1.5), .45) * 1.5;
        float shine = dot(n, normalize(sunAt - s));
        c += hot * (.85 * smoothstep(.978, .990, shine) + .22 * pow(saturate(shine), 14));
        if (held && covered) c *= 1.35 + .25 * sin(eye.w * 40);
        a = inside;
        c *= a;
    }
    float out1 = 1 - inside, beyond = max(d - 1, 0);
    a += out1 * .45 * exp(-beyond * 7);
    c += out1 * mid * (.26 * exp(-beyond * 5) + .10 * exp(-beyond * 1.8)) * smoothstep(2.8, 2.0, d);
    if (hold) {
        // the aura empties clockwise as the hold goes by
        float turn = frac(atan2(i.q.x, i.q.y) / 6.2831853 + 1), left = b.look.w;
        float full = left >= .999 ? 1 : smoothstep(0, .006, left - turn);
        float3 tint = held && !covered ? float3(1.6, .22, .16) : float3(.10, .85, 1.9);
        float tick = smoothstep(.62, .42, abs(frac(turn * 64) - .5) * 2);
        c += tint * tick * stroke(d, 1.22, .055, aa) * (.10 + .55 * full);
        float arc = stroke(d, 1.38, .045, aa);
        c = c * (1 - arc * .5) + arc * (tint * .10 + full * lerp(tint, 1.6, .35) * (held ? 1.3 : .8));
        a = max(a, arc * (.3 + .6 * full));
        c += tint * full * .22 * exp(-abs(d - 1.38) * 9);
        c += tint * .25 * stroke(d, 1.52, .012, aa);
    }
    if (b.look.z >= 0) {
        float radius = 1.03 + 1.6 * b.look.z, ring = stroke(d, radius, .026, aa);
        c = c * (1 - ring) + ring * lerp(mid, float3(2, 2, 2), .55);
        a = max(a, ring);
        c += mid * .16 * exp(-abs(d - radius) * 12) * (1 - ring);
    }
    if (b.now.w > 0) c = dot(c, float3(.2, .5, .3)) * float3(.55, .45, .75);
    return finish(c * opacity, a * opacity, i.p.xy);
}

struct P {
    float4 p : SV_Position;
    nointerpolation float4 c : C;
};
P vsPieces(uint i : SV_VertexID, uint k : SV_InstanceID) {
    Ball b = balls[k];
    float t = b.now.z, n = i / 3, left = 1 - t / .6;
    P o;
    o.c = 0;
    o.p = float4(0, 0, 0, 0);
    if (t < 0 || left <= 0) return o;
    float h = 1 - 2 * (n + .5) / 48, angle = n * 2.39996 + b.at.y, r1 = hash1(n + b.at.y), r2 = hash1(n * 3.1 + b.at.z);
    float3 out1 = float3(sqrt(1 - h * h) * float2(cos(angle), sin(angle)), h);
    float3 side = normalize(cross(out1, float3(.3, .2, 1))), other = cross(out1, side);
    float spin = t * (6 + 14 * r2), s, c;
    sincos(spin, s, c);
    float3 e1 = side * c + out1 * s, e2 = other;
    static const float2 tri[3] = { {-.9,-.6},{1,-.4},{-.1,1} };
    float2 q = tri[i % 3] * b.at.w * (.10 + .20 * r1) * sqrt(left);
    float3 w = b.at.xyz + out1 * b.at.w * (.85 + (1 - exp(-t * 6)) * (.9 + 2.2 * r2)) + e1 * q.x + e2 * q.y;
    w.z -= 260 * t * t;
    float3 mid = b.look.x > 0 ? float3(.03, .42, 1.5) : float3(1.5, .50, .03), hot = b.look.x > 0 ? float3(.8, 1.7, 2.1) : float3(2.2, 1.5, .4);
    o.c = float4(lerp(mid, hot, r1 * saturate(1.3 - t * 3)) * (.55 + .6 * abs(c)), 1) * saturate(left * 2.5);
    o.p = mul(vp, float4(w, 1));
    return o;
}
float4 psPieces(P i) : SV_Target { return finish(i.c.rgb, i.c.a, i.p.xy); }

// The same as softTone (renderer_shader.h), for the still image the editor shows.
float4 psStill(S i) : SV_Target {
    float3 x = tFlat.Load(int3(i.p.xy, 0)).rgb;
    float3 a = max(x, .323301), m = clamp(x, .0270874, .323301), b = max(.0270874 - x, 0);
    x = saturate((a * .701617 - .226833) / (a + .357881) + m * 1.03 - b * .11625 / (b + .112864) - .0054 - .002);
    return float4(x < .003131 ? x * 12.92 : 1.055 * pow(max(x, 1e-6), 1 / 2.4) - .055, 1);
}
)";
