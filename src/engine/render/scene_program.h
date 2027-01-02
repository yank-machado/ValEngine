// What a program of the game finds around it when the scene paints with it: goes after scene_shader.h, with the code that SceneryPrograms
// (tools/extractor) wrote between the two halves.
#pragma once

static const char* kProgramStart = R"(
cbuffer View : register(b2) { float4 view[256]; };
cbuffer Numbers : register(b3) { float4 m[1024]; };
Texture2D tp0 : register(t16), tp1 : register(t17), tp2 : register(t18), tp3 : register(t19), tp4 : register(t20), tp5 : register(t21),
    tp6 : register(t22), tp7 : register(t23), tp8 : register(t24), tp9 : register(t25), tp10 : register(t26), tp11 : register(t27);
TextureCube cp0 : register(t16), cp1 : register(t17), cp2 : register(t18), cp3 : register(t19), cp4 : register(t20), cp5 : register(t21),
    cp6 : register(t22), cp7 : register(t23), cp8 : register(t24), cp9 : register(t25), cp10 : register(t26), cp11 : register(t27);
SamplerState sp0 : register(s3), sp1 : register(s4), sp2 : register(s5), sp3 : register(s6), sp4 : register(s7), sp5 : register(s8),
    sp6 : register(s9), sp7 : register(s10);
static float4 baked[8], place[31], sunlight[2];
static bool gone = false;  // the compiler fails with more than one discard

struct Inputs {
    float4 uv01, uv23, color, baked, world, tangent, normal, at;
    uint4 front;
};

float4 painted(Inputs q) {
    uint4 o0 = 0;
)";

static const char* kProgramEnd = R"(
    return asfloat(o0);
}

float4 psP(V i, bool front : SV_IsFrontFace) : SV_Target {
    Piece e = pieces[i.id];
    if (e.glow) {  // what the map lights in a color of its own
        float4 own = ps(i);
        return uses.w == 2 ? float4(own.rgb * own.a, own.a) : own;
    }
    Inputs q;
    q.uv01 = float4(i.uv, i.uv1);
    q.uv23 = i.uv23;
    q.color = i.color;
    q.baked = float4(i.l, 0, 0);
    q.world = float4(i.w, 1);
    q.tangent = float4(i.tangent.xyz, 0);
    q.normal = float4(normalize(i.n), i.tangent.w);
    q.at = i.p;
    q.front = front == (e.mirrored != 0) ? 0xffffffff : 0;
    baked = (float4[8])0;
    if (e.light >= 0) {
        baked[4] = e.e0;
        baked[5] = e.e1;  // its direction, that only some programs of Low read
        baked[6] = e.s0;
        baked[7] = e.s1;
    } else if (e.s0.w > 0) {
        baked[6] = e.s0;  // the light of the air around it
        baked[7] = float4(0, 0, 0, 1);
    } else {
        // without baked light: that of the sun and of the sky, as the other materials take it
        float3 n = q.normal.xyz * (dot(i.n, eye.xyz - i.w) < 0 ? -1 : 1);
        baked[6] = float4((sunColor.rgb * saturate(dot(n, sun.xyz)) * shadow(i.w, n) * 2
            + lerp(float3(.46, .42, .38), float3(.72, .84, 1), n.z * .5 + .5) * .35) / indirect.rgb, log2(1.01858136));
        baked[7] = float4(0, 0, 0, 1);
    }
    place = (float4[31])0;
    place[2] = float4(e.a.x, e.b.x, e.c.x, 0);
    place[3] = float4(e.a.y, e.b.y, e.c.y, 0);
    place[4] = float4(e.a.z, e.b.z, e.c.z, 0);
    place[5] = float4(e.a.w, e.b.w, e.c.w, 1);
    // the way back, where the world begins in the camera or not does not matter: the tile is zero
    float3 back0 = cross(place[3].xyz, place[4].xyz), back1 = cross(place[4].xyz, place[2].xyz), back2 = cross(place[2].xyz, place[3].xyz);
    float size = dot(place[2].xyz, back0);
    place[6] = float4(back0.x, back1.x, back2.x, 0) / size;
    place[7] = float4(back0.y, back1.y, back2.y, 0) / size;
    place[8] = float4(back0.z, back1.z, back2.z, 0) / size;
    place[9] = float4(-(place[5].x * place[6].xyz + place[5].y * place[7].xyz + place[5].z * place[8].xyz), 1);
    place[29] = float4(e.lo.xyz, 0);
    place[30] = float4(e.hi.xyz, 0);
    float3 mid = (e.lo.xyz + e.hi.xyz) * .5, far = abs(e.hi.xyz - e.lo.xyz) * .5;
    place[23] = float4(mid.x * place[2].xyz + mid.y * place[3].xyz + mid.z * place[4].xyz + place[5].xyz,
        length(far * float3(length(place[2].xyz), length(place[3].xyz), length(place[4].xyz))));
    sunlight[0] = float4(sunColor.rgb * 2.228, 0);
    sunlight[1] = float4(sun.xyz, 0);
    float4 result = painted(q);
    result.rgb = max(0, result.rgb);
    float3 color = fog(result.rgb, i.w);
    if (gone) discard;
    if (uses.w == 2) {
        // what is added to the picture brings its opacity inside, and the fog only takes from it
        if (op.x & 33554432) return float4(max(0, color - fog(0, i.w)), 0);
        float a = saturate(result.a);
        return float4(color * a, a);
    }
    return float4(color, 1);
}
)";
