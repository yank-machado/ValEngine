// HLSL of mesh_view.cpp, compiled the first time a mod draws a model. The light is the one matheuscamargo44 made for the motorcycle.
#pragma once

static const char kMeshShader[] = R"(
cbuffer C : register(b0) {
    row_major float4x4 vp;
    row_major float4x4 place;
    float4 eye;     // w: how dark a shadow is
    float4 sun;     // where it is, and how much of it arrives
    float4 air;     // ambient light; w: exposure
    float4 tint;
    float4 glow[4]; // of each light of the model, from 1
};

struct V {
    float4 p : SV_Position;
    float3 w : W;
    float3 n : N;
    float3 color : C;
    float2 look : L;
    nointerpolation uint light : G;
};

V vs(float3 p : P, float3 n : N, float3 c : C, float2 look : L, uint light : G) {
    V o;
    o.w = mul(float4(p, 1), place).xyz;
    o.n = mul(float4(n, 0), place).xyz;
    o.p = mul(vp, float4(o.w, 1));
    o.color = c * tint.rgb;
    o.look = look;
    o.light = light;
    return o;
}

float4 ps(V i) : SV_Target {
    float3 n = normalize(i.n + 1e-6), v = normalize(eye.xyz - i.w);
    if (i.light) return float4(i.color * glow[i.light / 4][i.light % 4] * (.55 + .45 * saturate(dot(n, v))) / air.w, 1);
    if (dot(n, v) < 0) n = normalize(n - v * dot(n, v) * 1.02);
    float rough = i.look.x, metal = i.look.y, a = rough * rough, a2 = max(a * a, .002);
    float3 h = normalize(sun.xyz + v), f0 = lerp(.04, i.color, metal);
    float nl = saturate(dot(n, sun.xyz)), nv = saturate(dot(n, v)) + .02, nh = saturate(dot(n, h)), vh = saturate(dot(v, h));
    float d = a2 / (3.14159 * pow(nh * nh * (a2 - 1) + 1, 2)), k = (rough + 1) * (rough + 1) / 8;
    float g = 1 / ((nl * (1 - k) + k) * (nv * (1 - k) + k) * 4);
    float3 f = f0 + (1 - f0) * pow(1 - vh, 5);
    float3 solar = float3(1, .9, .75) * sun.w * nl;
    float open = lerp(.55, 1, n.z * .5 + .5);
    float3 r = reflect(-v, n);
    float3 fr = (f0 + (max(1 - rough, f0) - f0) * pow(1 - nv, 5)) * lerp(1, .35, rough * (1 - metal));
    // a sky, a horizon and a floor in the reflections
    float soft = .08 + rough * .6;
    float3 around = lerp(float3(.34, .31, .29), lerp(float3(1.25, 1.2, 1.15), float3(.85, 1, 1.25), saturate(r.z)), smoothstep(-soft, soft, r.z + .02));
    float3 c = i.color * (1 - metal) * (air.rgb * open + solar) + air.rgb * around * fr * lerp(.45, 1, open)
        + min(d * g, 12) * f * solar * 3.14159 * .5;
    return float4(c * .5, 1);
}

struct S {
    float4 p : SV_Position;
    float2 q : Q;
};

S vsShadow(uint v : SV_VertexID) {
    S o;
    o.q = float2(v == 1 || v == 2 || v == 4, v == 2 || v == 4 || v == 5) * 2 - 1;
    o.p = mul(vp, mul(float4(o.q, 0, 1), place));
    o.p.z *= 1.002;
    return o;
}

float4 psShadow(S i) : SV_Target {
    float s = saturate(1.7 * saturate(1 - length(i.q)));
    return float4(0, 0, 0, s * s * .8 * eye.w);
}
)";
