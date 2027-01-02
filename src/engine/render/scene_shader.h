// HLSL of scene.cpp, compiled when the application starts.
#pragma once

static const char* kFx = R"(
// The scenery follows the versions VALORANT compiles for "Material Quality: Low": color, baked light and shadow, without relief,
// roughness or reflections.
// light: sun, ambient, study in w; exposure enters in the final step; eye.w: Light::open
cbuffer Q : register(b0) {
    row_major float4x4 vp, vpS;
    float4 eye, sun, sunColor, light, indirect, nv0, nv1, nv2;
    float4 bend, bendUp;  // Scene::Bend; bend.w: the piece
};

// uses: color, normal, mra, cutout; ao.w: glow; tint.w: blend power; xn, except in the effects: Low Brightness, Metallic, -, AO
cbuffer M : register(b1) {
    float4 tint, tint2, ao;
    float4 uses, uses2;
    int4 op;
    float4 xm, xn, xa, xb, xl;
};

struct Piece {
    float4 a, b, c;
    float4 lightUv, e0, s0, e1, s1;
    int colors, light, ao, glow;
    int layers, mirrored, none0, none1;
    float4 lo, hi;
};

StructuredBuffer<Piece> pieces : register(t8);
Buffer<float4> colors : register(t9);
Buffer<float4> layers : register(t11);  // three for each vertex: MeshCpu::more
Texture2D tColor : register(t0);
Texture2D tNor : register(t1);
Texture2D tMra : register(t2);
Texture2D tS : register(t3);
Texture2D tLight : register(t4);
Texture2D tColor2 : register(t5);
Texture2D tTo : register(t10);
SamplerState s0 : register(s0);
SamplerComparisonState s1 : register(s1);
SamplerState s2 : register(s2);

struct E {
    float3 p : P;
    float3 n : N;
    float2 uv : T;
    float2 l : L;
    uint id : I;
    uint v : SV_VertexID;
};

struct V {
    float4 p : SV_Position;
    float3 w : W;
    float3 n : N;
    float2 uv : T;
    float2 l : L;
    float4 color : C;
    nointerpolation uint id : I;
    float2 uv1 : T1;
    float4 uv23 : T2;
    float4 tangent : G;  // w: the side of the other one
};

float3 world(Piece e, float3 v, float k) {
    return float3(dot(e.a, float4(v, k)), dot(e.b, float4(v, k)), dot(e.c, float4(v, k)));
}

V vs(E q) {
    Piece e = pieces[q.id];
    V o;
    o.w = world(e, q.p, 1);
    if (q.id == (uint)bend.w) {
        float3 away = o.w - eye.xyz;
        float along = dot(away, bendUp.xyz);
        o.w += bend.xyz * saturate(min(1 - length(away - along * bendUp.xyz) / 30, 1 - abs(along) / 100));
    }
    o.uv = q.uv;
    o.p = mul(vp, float4(o.w, 1));
    o.id = q.id;
    o.l = q.l * e.lightUv.xy + e.lightUv.zw;
    o.color = e.colors >= 0 ? colors[e.colors + q.v] : float4(1, 1, 1, 1);
    float3 x = float3(e.a.x, e.b.x, e.c.x), y = float3(e.a.y, e.b.y, e.c.y), z = float3(e.a.z, e.b.z, e.c.z);
    float d = dot(cross(x, y), z) < 0 ? -1 : 1;  // cofactors: correct normal with scale and mirroring
    o.n = d * (cross(y, z) * q.n.x + cross(z, x) * q.n.y + cross(x, y) * q.n.z);
    o.uv1 = 0;
    o.uv23 = o.tangent = 0;
    if (e.layers >= 0) {
        uint at = e.layers + q.v * 3;
        float4 a = layers[at], b = layers[at + 1], t = layers[at + 2];
        o.uv1 = a.xy;
        o.uv23 = float4(a.zw, b.xy);
        o.tangent = float4(normalize(x * t.x + y * t.y + z * t.z), t.w * d);
    }
    return o;
}

float shadow(float3 w, float3 n) {
    float4 q = mul(vpS, float4(w + n * 6, 1));
    float2 uv = q.xy * float2(.5, -.5) + .5;
    if (any(uv != saturate(uv))) return 1;
    float r = 0;
    [unroll] for (int y = -1; y <= 1; y++) [unroll] for (int x = -1; x <= 1; x++) r += tS.SampleCmpLevelZero(s1,
        uv + float2(x, y) / 8192., q.z - .0004);
    return r / 9;
}

// The game's height fog. It does not have the glow around the sun that the file asks for: the programs leave it out.
float3 fog(float3 c, float3 w) {
    float3 r = w - eye.xyz;
    float d = length(r), res = d - nv0.w;
    if (nv0.x <= 0 || res <= 0) return c;
    float ex = nv0.w / d, q = max(-127, nv0.y * r.z * (1 - ex)), den = nv0.x * exp2(-nv0.y * (eye.z + r.z * ex - nv0.z));
    float t = max(saturate(exp2(-den * res * (abs(q) > .01 ? (1 - exp2(-q)) / q : .693147 - .240227 * q))), 1 - nv1.w);
    return c * t + nv1.rgb * (1 - t);
}

float weight(float va, float ta, float m, float p) {
    float q = (op.x & 4 ? va * (1 + ta * m) : ta * m);
    return q <= 0 ? 0 : min(1, pow(q, p));
}

// Baked map light: color in LogLUV in the top half of the texture. The bottom half has its direction, which Low does not use.
float3 bakedLight(Piece e, float2 uv) {
    float4 a = tLight.Sample(s2, uv * float2(1, .5));
    return max(0, (exp2(a.w * e.e0.w + e.s0.w) - .01858136) * (a.rgb * a.rgb * e.e0.rgb + e.s0.rgb));
}

float4 ps(V i) : SV_Target {
    Piece e = pieces[i.id];
    float4 t = uses.x > 0 ? tColor.Sample(s0, i.uv) : float4(1, 1, 1, 1);
    if (uses.w == 1) clip(t.a - .33);
    if (op.x & 524288) t = float4(t.aaa, t.b);  // drawing painted on the walls: the shape is in the blue
    if (uses.w == 3) return float4((fog(t.rgb, i.w)), 1);
    float3 n = normalize(i.n), v = normalize(eye.xyz - i.w);
    if (e.light < 0 && dot(n, v) < 0) n = -n;
    float3 color = t.rgb * tint.rgb;
    if (op.x & 2) {
        // layer B where the vertex alpha is high, cut by the relief in the texture alpha
        float2 uvB = i.uv * xm.w;
        float4 b = uses2.x > 0 ? tColor2.Sample(s0, uvB) : float4(1, 1, 1, 1);
        float ta = op.x & 2048 && uses2.x > 0 ? tColor2.Sample(s0, i.uv).a : t.a;
        if (op.x & 16) ta = 1 - ta;
        float k = weight(i.color.a, ta, xm.x, tint.w);
        if (op.x & 512) color = lerp(color, op.x & 1024 ? tint2.rgb : b.rgb * tint2.rgb, k);
    }
    float oc = 0;
    if (e.ao >= 0) {
        oc = tTo.Sample(s2, i.l).r;
        oc *= oc;
    }
    if (op.x & 8388608) {
        // the sea (EnvOcean_MAT): noise, foam and its bars are masks over the deep and the shallow color
        float q = indirect.w;
        float2 uv = float2(i.uv.x, i.uv.y + tColor.Sample(s0, i.uv + .05 * q).r * xm.x);
        float3 a = i.color.r * (1 + tColor.Sample(s0, uv * xm.y).rgb), w = tNor.Sample(s0, uv).rgb;
        a = min(pow(max(a, 1e-6), xm.z), 1);
        w = min(pow(max(w, 1e-6), xm.w), 1) * tMra.Sample(s0, float2(2 * i.uv.x - .2 * q, i.uv.y + uv.y)).rgb * i.color.g;
        color = lerp(tint2.rgb, tint.rgb, a);
        color = saturate(lerp(color, xa.rgb, w));
    }
    float3 hidden = 0;
    if (op.x & 16777216) {
        // BasaltEnv_MAT: the edges cover the whole model, as its light does, and what is between the stones glows
        float4 near = tColor.Sample(s0, i.uv * xm.w);
        color = saturate((near.rgb + tColor2.Sample(s0, (i.l - e.lightUv.zw) / max(e.lightUv.xy, 1e-6)).rgb * near.a) * i.color.rgb);
        hidden = (oc > 0 ? min(pow(oc, xm.z), 1) : 0) * ao.rgb * i.color.a;
        oc = 0;
    }
    color = lerp(color, ao.rgb, oc);
    if (op.x & 1) color *= i.color.rgb;
    color = saturate(color * xn.x);
    float3 l = 0;
    float dark = 1;  // how much of the light is made here instead of baked
    if (e.light >= 0) {
        // The sun is already baked here. The settings act by range: "ambient" on the low light and "sun" on what goes beyond it.
        l = bakedLight(e, i.l);
        float y = dot(l, float3(.3, .59, .11)), base = min(y, .6);
        l *= (base * light.y + (y - base) * light.x) / max(y, 1e-4) * indirect.rgb;
        // What nobody could see in the map was baked black, and shows when something moves the buildings: a light with open over 1 fills it.
        dark = eye.w > 1 ? 1 - smoothstep(.02, .45, y) : 0;
        if (dot(n, v) < 0) n = -n;
    }
    if (e.light < 0 && e.s0.w > 0) {
        l = e.s0.rgb * indirect.rgb;
        dark = 0;
    }
    if (dark > 0) {
        float s = shadow(i.w, n);
        float3 sky = lerp(float3(.46, .42, .38), float3(.72, .84, 1), n.z * .5 + .5);
        if (e.light >= 0) sky *= float3(1.3, 1.45, 1.9);  // as blue as the baked shade around it
        l = lerp(l, sunColor.rgb * saturate(dot(n, sun.xyz)) * s * light.x * 2 + sky * light.y * .35 * eye.w, dark);
    }
    float3 c;
    if (op.x & 262144)
        c = color;  // unlit material
    else {
        if (xb.w > 0 && xb.w <= .99) l += saturate(xb.w - dot(l, float3(.3, .59, .11))) * xl.rgb;
        c = color * (1 - saturate(xn.y)) * l * saturate(xn.w);
    }
    c += hidden;
    if (op.x & 8) {
        if (op.x & 2) c += t.rgb * t.a * ao.w;
        else {
            // BaseEnv_MAT_V4: the alpha says where it glows; pieces that change of color bring their own
            float k = t.a * ao.w;
            float3 g = e.glow ? float3(e.glow >> 20 & 1023, e.glow >> 10 & 1023, e.glow & 1023) / 102.3 : tint2.rgb;
            c = (op.x & 1048576 ? 0 : c) + (k > 0 ? min(pow(k, tint.w), 1) * g : 0);
        }
    }
    if (light.w > 0 && light.w < 10) {
        // study views (VAL_VIEW)
        float3 d = light.w == 1 ? (e.light >= 0 ? bakedLight(e, i.l) : float3(1, 0, 1)) * .5 : light.w == 2 ? color
            : light.w == 3 ? i.color.rgb : light.w == 4 ? i.color.aaa : light.w == 5 ? t.aaa : light.w == 6 ? n * .5 + .5
            : oc.xxx;
        return float4(pow(saturate(d), 1 / 2.2), 1);
    }
    float opacity = op.x & 2097152 ? weight(i.color.a, t.a, tint2.w, tint.w) : t.a * tint2.w * (op.x & 4 ? i.color.a : 1);
    return float4((fog(c, i.w)), uses.w == 2 ? opacity : 1);
}

float4 vsS(E e, out float2 uv : T) : SV_Position {
    uv = e.uv;
    return mul(vpS, float4(world(pieces[e.id], e.p, 1), 1));
}

void psS(float4 p : SV_Position, float2 uv : T) { if (uses.w == 1) clip(tColor.Sample(s0, uv).a - .33); }

float4 vsC(uint i : SV_VertexID, out float3 d : D) : SV_Position {
    float2 q = float2((i << 1) & 2, i & 2) * 2 - 1;
    float3 f = float3(vp[3].xyz), x = vp[0].xyz, y = vp[1].xyz;
    d = f + x / dot(x, x) * q.x + y / dot(y, y) * q.y;
    return float4(q, 0, 1);
}

float4 psC(float4 p : SV_Position, float3 d : D) : SV_Target {
    d = normalize(d);
    float3 c = lerp(float3(.62, .74, .86), float3(.16, .36, .72), pow(saturate(d.z), .55));
    c += sunColor.rgb * light.x * (pow(saturate(dot(d, sun.xyz)), 1500) * 6 + pow(saturate(dot(d, sun.xyz)), 24) * .12);
    return float4((c), 1);
}

// ---- Scene effects: light shaft, lamp glow, smoke, waterfalls and water. indirect.w: seconds since the start.
Texture2D tZ : register(t12);

float3 rotate(float3 p, float3 e, float a) {
    float3 q = e * dot(p, e);
    p -= q;
    return q + p * cos(a) + cross(e, p) * sin(a);
}

float spin(Piece e) {
    float2 d = float2(e.a.w, e.b.w) - eye.xy;
    return atan2(d.y, d.x) + xa.y * 6.283185;
}

V vsE(E q) {
    V o = vs(q);
    Piece e = pieces[q.id];
    float3 c = float3(e.a.w, e.b.w, e.c.w);
    int type = op.x & 15;
    if (type == 2)
        o.w = c + normalize(eye.xyz - c) * xm.y + (normalize(vp[0].xyz) * (q.uv.x - .5) - normalize(vp[1].xyz) * (q.uv.y - .5))
            * xm.x;
    if (type == 3 && op.x & 32) {
        float3 z = normalize(float3(e.a.z, e.b.z, e.c.z));
        float a = spin(e);
        o.w = c + rotate(o.w - c, z, a);
        o.n = rotate(o.n, z, a);
    }
    o.p = mul(vp, float4(o.w, 1));
    return o;
}

float4 read(Texture2D t, int i, float2 uv) { return op.x & (256 << i) ? t.Sample(s2, uv) : t.Sample(s0, uv); }
float raise(float b, float e) { return b <= 0 ? 0 : pow(b, e); }

float4 psE(V i) : SV_Target {
    Piece e = pieces[i.id];
    int type = op.x & 15;
    float t = indirect.w, a = 1;
    float3 c = tint.rgb, v = normalize(eye.xyz - i.w), n = normalize(i.n);
    float z = tZ.Load(int3(i.p.xy, 0)).r, d = 5 / max(i.p.z, 1e-9), behind = abs((z > 0 ? 5 / z : 1e7) - d);
    float2 uv = i.uv;
    if (type == 1) {
        float2 q = (op.x & 64 ? float2(uv.x, 1 - uv.y) : uv.yy) * xm.xy + xm.zw;
        a = raise(read(tColor, 0, q).r, xn.x) * xn.y;
        if (op.x & 16) a *= min(1, behind * xa.y);
        if (op.x & 32) {
            float f = 1 - abs(dot(n, v));
            a *= raise(f <= 0 ? 1 : 1 - pow(f, xn.z), xn.w) * xa.x;
        }
        if (op.x & 4096) a *= raise(i.color.a, xa.w);
        float3 b = read(tNor, 1, op.x & 128 ? float2(1 - uv.y, uv.x) : uv).rgb;
        c *= float3(raise(b.r, xa.z), raise(b.g, xa.z), raise(b.b, xa.z));
    } else if (type == 2) {
        a = raise(read(tColor, 0, uv).r, xm.z) * xm.w * min(1, behind * xn.x);
        if (op.x & 16) a *= saturate((d - xn.z) / xn.y);
    } else if (type == 3) {
        clip(dot(n, v));
        float s = t * xa.x + i.color.r * .5 + (e.a.w + e.b.w + e.c.w) * 10;
        s = frac(s / 1000) * 1000;
        float p = raise(read(tColor, 0, float2(uv.x * .1 + s * .09, uv.y * .7)).r, xm.x) * read(tNor, 1,
            float2(uv.x * .420168 + .289916, uv.y * .5 + s * .2 + .25)).r;
        float f = (1 - saturate(dot(n, v))) * .96 + .04;
        a = (p - read(tMra, 2, uv * xn.xy + s * xm.yz).r * xm.w) * i.color.a * (1 - f * f) * lerp(xn.z * xn.w, xn.z, i.color.r);
        if (op.x & 16) a *= min(1, behind * xa.z);
    } else if (type == 4) {
        clip(dot(n, v));
        float s = t * xm.w, h = e.c.w;
        c += (1 - c) * pow(max(uv.y, 0), 4);
        float3 o = read(tColor, 0, float2(uv.x * 3.5 - .3 * t, .2 * t)).rgb;
        float2 q = float2(.12857, dot(o, 1) / 13 + .12857) * 2 + float2(uv.x + .2 * t, uv.y * 4);
        c += read(tNor, 1, q).r * tint.rgb;
        a = (read(tMra, 2, (uv + h) * xm.z + s * float2(-.2, -1)).r + 1 + uv.y * (xm.x - 1)) * i.color.a * read(tColor2, 3,
            float2(uv.x, uv.y + h - .5 * s)).r * xm.y;
    } else if (type == 5) {
        clip(dot(n, v));
        float s = frac(t / 60), h = e.c.w;
        c += (dot(c, float3(.3, .59, .11)) - c) * raise(uv.y, 1.5);
        float3 o = read(tColor, 0, float2(uv.x * 3.5 - 18 * s, 12 * s)).rgb;
        s *= xm.w;
        float2 q = float2(.12857, dot(o, 1) * .02 + .12857) * 2 + (uv * float2(.2, .85) + h) * xm.z + s * float2(-.9, -60);
        c += read(tNor, 1, q).r * c;
        a = (read(tMra, 2, (uv + h) * xm.z + float2(0, -60 * s)).r + 1.2 - uv.y * (i.color.r * 5 + 1.2)) * i.color.a
            * read(tColor2, 3, float2(uv.y * .5 + h - 21 * s, uv.x)).r * xm.y;
    } else if (type == 7) {
        // the line around a bomb site. It adds over the background, as the two below. Only the one of Breeze (xn.y) turns its picture and
        // softens its edges, and only those with xn.x fade where something is right behind
        float2 q = xn.y ? float2(1 - uv.y, uv.x) * xm.zw + .5 - .5 * xm.zw : uv * xm.zw;
        float3 k = read(tColor, 0, q + t * xm.xy).rgb * c;
        return float4(k * (xn.y ? saturate(k.r) : 1) * (xn.x ? min(1, behind * xn.x) : 1), 0);
    } else if (type == 10) {
        float2 q = uv - .5;
        q = float2(q.x * xm.z - q.y * xm.w, q.x * xm.w + q.y * xm.z) + .5;
        float2 dot4 = frac(abs(q) * xn.x);
        dot4 = 4 * dot4 * (1 - dot4);
        float k = (tColor.Sample(s0, floor(q * xn.x) / xn.x + t * xm.xy).r + xn.y) * xn.z + min(dot4.x, dot4.y);
        return float4(c * saturate(round(k)), 0);
    } else if (type == 11)
        return float4(c * saturate(tColor.Sample(s0, uv).r * xm.x), 0);
    else if (type == 8) {
        clip(dot(n, v));
        a = read(tColor, 0, uv + float2(t * xm.z, 0)).r * i.color.a * xm.x * .96 * (1 - raise(1 - saturate(dot(n, v)), xm.y))
            * min(1, behind * .2);
    } else if (type == 9) {
        // still water: lit or in the shade, by a picture that covers the model
        float3 p = i.w - float3(e.a.w, e.b.w, e.c.w), x = float3(e.a.x, e.b.x, e.c.x), y = float3(e.a.y, e.b.y, e.c.y), q = float3(e.a.z, e.b.z, e.c.z);
        float2 at = float2(dot(p, cross(y, q)), dot(p, cross(q, x))) / dot(x, cross(y, q));
        float4 k = lerp(xn, float4(tint.rgb, xa.x), tColor.Sample(s0, (at - xm.xy) / xm.zw).r);
        c = k.rgb;
        a = k.a;
    } else {
        c = i.color.rgb;
        if (op.x & 16) c *= saturate(read(tColor, 0, uv + t * float2(-.015, -.01)).rgb + .85);
    }
    a = saturate(a);
    if (light.w == 10) {
        // VAL_VIEW=10: where there is an effect
        a = saturate(a * 4);
        return float4(a, 0, a, a);
    }
    return float4((fog(c, i.w)) * a, a);
}
)";
