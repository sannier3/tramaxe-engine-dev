#pragma once
// HLSL sources of the D3D11 renderer, compiled at startup (and by tests/shader_tests.cpp).
// Entry points: VSObject, VSShadow, VSImpostor, VSGrid, VSFullscreen,
//               PSObject, PSImpostor, PSGrid, PSComposite, PSTonemap.
namespace tramaxe::detail {

struct ShaderEntry { const char* name; const char* profile; };
inline constexpr ShaderEntry shaderEntries[] = {
    {"VSObject","vs_5_0"}, {"VSShadow","vs_5_0"}, {"VSImpostor","vs_5_0"},
    {"VSGrid","vs_5_0"}, {"VSFullscreen","vs_5_0"},
    {"PSObject","ps_5_0"}, {"PSImpostor","ps_5_0"}, {"PSGrid","ps_5_0"},
    {"PSComposite","ps_5_0"}, {"PSTonemap","ps_5_0"},
};

inline constexpr const char* shaderSource=R"HLSL(
cbuffer Frame : register(b0) {
    row_major float4x4 viewProj;
    row_major float4x4 lightViewProj;
    float4 cameraTime;    // xyz camera position, w time (s)
    float4 sunDirection;  // xyz direction travelled by light, w intensity
    float4 sunColor;      // rgb linear, w 1 when shadows are enabled
    float4 skyAmbient;    // rgb linear, w exposure
    float4 groundAmbient; // rgb linear, w shadow texel size in meters
    float4 gridFocus;     // xyz focus point of the grid effects
};

Texture2D<float> shadowMap : register(t0);
Texture2D sourceTexture : register(t1);
SamplerComparisonState shadowSampler : register(s0);
SamplerState linearSampler : register(s1);

// ---- Helpers -------------------------------------------------------------------------
float3 rotateByQuat(float4 q, float3 v) {
    float3 t = 2.0 * cross(q.xyz, v);
    return v + q.w * t + cross(q.xyz, t);
}

float3 srgbToLinear(float3 c) {
    float3 low = c / 12.92;
    float3 high = pow((c + 0.055) / 1.055, 2.4);
    return lerp(high, low, step(c, 0.04045));
}

float shadowFactor(float3 world, float3 normal) {
    if(sunColor.w < 0.5) return 1.0;
    // Normal offset: push the lookup out of the surface by ~1.5 texels to avoid acne.
    float3 p = world + normal * groundAmbient.w * 1.5;
    float4 l = mul(float4(p, 1), lightViewProj);
    float3 ndc = l.xyz / l.w;
    float2 uv = float2(ndc.x * 0.5 + 0.5, 0.5 - ndc.y * 0.5);
    if(any(uv < 0.0) || any(uv > 1.0) || ndc.z > 1.0) return 1.0;
    float width, height;
    shadowMap.GetDimensions(width, height);
    float2 texel = 1.0 / float2(width, height);
    float sum = 0.0;
    [unroll] for(int y = -1; y <= 1; ++y)
        [unroll] for(int x = -1; x <= 1; ++x)
            sum += shadowMap.SampleCmpLevelZero(shadowSampler, uv + float2(x, y) * texel, ndc.z);
    return sum / 9.0;
}

// albedo: linear color; emission: self-illumination factor.
float3 shade(float3 albedo, float emission, float3 n, float3 world) {
    float3 L = -sunDirection.xyz;
    float3 V = normalize(cameraTime.xyz - world);
    float ndl = saturate(dot(n, L));
    float shadow = ndl > 0.0 ? shadowFactor(world, n) : 1.0;
    float3 sun = sunColor.rgb * sunDirection.w;
    float3 ambient = lerp(groundAmbient.rgb, skyAmbient.rgb, n.y * 0.5 + 0.5);
    float3 h = normalize(L + V);
    float specular = pow(saturate(dot(n, h)), 48.0) * 0.18 * ndl;
    float fresnel = pow(1.0 - saturate(dot(n, V)), 3.0);
    float3 color = albedo * (ambient + sun * ndl * shadow) + sun * specular * shadow;
    color += albedo * emission * (1.15 + fresnel * 1.25);
    color += float3(0.0007, 0.0074, 0.0137) * fresnel;
    return color;
}

// ---- Instanced meshes (boxes, mesh spheres) --------------------------------------------
struct MeshIn {
    float3 pos : POSITION;
    float3 normal : NORMAL;
    float4 rotation : INST_ROT;
    float4 positionEmission : INST_POS;
    float4 scale : INST_SCALE;
    float4 color : INST_COLOR;
};
struct ObjectOut {
    float4 clip : SV_POSITION;
    float3 world : TEXCOORD0;
    float3 normal : TEXCOORD1;
    nointerpolation float4 color : COLOR0; // rgb linear albedo, a emission
};
float3 instanceWorld(MeshIn v) {
    return rotateByQuat(v.rotation, v.pos * v.scale.xyz) + v.positionEmission.xyz;
}
ObjectOut VSObject(MeshIn v) {
    ObjectOut o;
    o.world = instanceWorld(v);
    o.clip = mul(float4(o.world, 1), viewProj);
    o.normal = rotateByQuat(v.rotation, v.normal / v.scale.xyz); // inverse-transpose for T*R*S
    o.color = float4(v.color.rgb, v.positionEmission.w);
    return o;
}
float4 VSShadow(MeshIn v) : SV_POSITION {
    return mul(float4(instanceWorld(v), 1), lightViewProj);
}
float4 PSObject(ObjectOut i) : SV_TARGET {
    return float4(shade(i.color.rgb, i.color.a, normalize(i.normal), i.world), 1);
}

// ---- Sphere impostors: one quad per sphere, ray-traced per pixel -------------------------
struct ImpostorIn {
    float4 rotation : INST_ROT;
    float4 positionEmission : INST_POS;
    float4 scale : INST_SCALE;
    float4 color : INST_COLOR;
    uint vertexId : SV_VertexID;
};
struct ImpostorOut {
    float4 clip : SV_POSITION;
    float3 world : TEXCOORD0;
    nointerpolation float4 sphere : TEXCOORD1; // xyz center, w radius
    nointerpolation float4 color : COLOR0;
};
ImpostorOut VSImpostor(ImpostorIn v) {
    ImpostorOut o;
    float3 center = v.positionEmission.xyz;
    float radius = 0.5 * v.scale.x;
    float3 toCenter = center - cameraTime.xyz;
    float d = max(length(toCenter), 1e-4);
    float3 forward = toCenter / d;
    float3 up = abs(forward.y) > 0.99 ? float3(1, 0, 0) : float3(0, 1, 0);
    float3 right = normalize(cross(up, forward));
    float3 upAxis = cross(forward, right);
    // Half-size of the quad through the center that exactly covers the silhouette cone.
    float size = min(radius * d * rsqrt(max(d * d - radius * radius, 1e-6)), radius * 64.0);
    float2 corner = float2((v.vertexId & 1) ? 1.0 : -1.0, (v.vertexId & 2) ? 1.0 : -1.0);
    o.world = center + (right * corner.x + upAxis * corner.y) * size;
    o.clip = mul(float4(o.world, 1), viewProj);
    o.sphere = float4(center, radius);
    o.color = float4(v.color.rgb, v.positionEmission.w);
    return o;
}
struct ImpostorPixel {
    float4 color : SV_TARGET;
    float depth : SV_DepthLessEqual; // the hit is always in front of the quad: keeps early-Z
};
ImpostorPixel PSImpostor(ImpostorOut i) {
    float3 eye = cameraTime.xyz;
    float3 dir = normalize(i.world - eye);
    float3 oc = eye - i.sphere.xyz;
    float b = dot(oc, dir);
    float c = dot(oc, oc) - i.sphere.w * i.sphere.w;
    float discriminant = b * b - c;
    if(discriminant < 0.0) discard;
    float t = -b - sqrt(discriminant);
    if(t < 0.0) discard;
    float3 hit = eye + dir * t;
    float3 n = (hit - i.sphere.xyz) / i.sphere.w;
    float4 clip = mul(float4(hit, 1), viewProj);
    ImpostorPixel o;
    o.color = float4(shade(i.color.rgb, i.color.a, n, hit), 1);
    o.depth = clip.z / clip.w;
    return o;
}

// ---- Procedural ground grid ---------------------------------------------------------------
struct GridIn { float3 pos : POSITION; float3 normal : NORMAL; };
struct GridOut { float4 clip : SV_POSITION; float3 world : TEXCOORD0; };
GridOut VSGrid(GridIn v) {
    GridOut o;
    o.world = v.pos;
    o.clip = mul(float4(v.pos, 1), viewProj);
    return o;
}
float distanceToLine(float2 p, float spacing) {
    float2 g = abs(frac(p / spacing + 0.5) - 0.5) * spacing;
    return min(g.x, g.y);
}
float aaLine(float2 p, float spacing, float thickness) {
    float d = distanceToLine(p, spacing);
    float aa = max(fwidth(p.x) + fwidth(p.y), 0.015);
    return 1.0 - smoothstep(thickness, thickness + aa * 0.55, d);
}
float4 PSGrid(GridOut i) : SV_TARGET {
    float2 p = i.world.xz;
    float distanceFromEye = length(i.world.xz - cameraTime.xz);
    float minor = aaLine(p, 2.5, 0.023);
    float major = aaLine(p, 25.0, 0.065);
    float smallGlow = exp(-max(0, distanceToLine(p, 2.5) - 0.02) * 3.1);
    float wideGlow = exp(-max(0, distanceToLine(p, 25.0) - 0.06) * 0.65);
    float minorFade = 1.0 - smoothstep(90.0, 220.0, distanceFromEye);
    float majorFade = 1.0 - smoothstep(480.0, 960.0, distanceFromEye);
    float pulse = pow(0.5 + 0.5 * sin(p.y * 0.26 - cameraTime.w * 2.7), 10.0);
    float ringDistance = (length(p - gridFocus.xz) - frac(cameraTime.w * 0.17) * 26.0) * 0.30;
    float ring = exp(-ringDistance * ringDistance);
    float3 base = float3(0.006, 0.012, 0.035);
    float3 glowColor = float3(0.025, 0.35, 0.60);
    float3 lineColor = float3(0.12, 0.79, 1.0);
    float brightness = (minor * 0.66 + smallGlow * 0.14) * minorFade;
    brightness += (major * 1.13 + wideGlow * 0.22) * majorFade;
    float3 color = base + glowColor * brightness * (0.85 + pulse * 0.42);
    color += lineColor * minor * minorFade * 0.65;
    color += lineColor * major * majorFade * 0.78;
    float halo = exp(-length(p - gridFocus.xz) * 0.45) * 0.17;
    color += float3(0.05, 0.38, 0.65) * (halo + ring * 0.08);
    float horizon = smoothstep(240.0, 1100.0, distanceFromEye);
    color = lerp(color, float3(0.010, 0.023, 0.058), horizon * 0.88);
    // The grid was designed in sRGB: convert, then darken it where objects cast shadows.
    float3 linearColor = srgbToLinear(saturate(color));
    linearColor *= lerp(0.40, 1.0, shadowFactor(i.world, float3(0, 1, 0)));
    return float4(linearColor, 1);
}

// ---- Full-screen passes ----------------------------------------------------------------
struct FullscreenOut { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };
FullscreenOut VSFullscreen(uint id : SV_VertexID) {
    FullscreenOut o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    o.uv = uv;
    return o;
}
float4 PSComposite(FullscreenOut i) : SV_TARGET {
    return sourceTexture.Sample(linearSampler, i.uv);
}
// Khronos PBR Neutral: near-identity below ~0.76, smooth highlight roll-off, faithful hues.
float3 neutralToneMap(float3 color) {
    const float startCompression = 0.8 - 0.04;
    const float desaturation = 0.15;
    float x = min(color.r, min(color.g, color.b));
    float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    color -= offset;
    float peak = max(color.r, max(color.g, color.b));
    if(peak < startCompression) return color;
    const float d = 1.0 - startCompression;
    float newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;
    float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return lerp(color, newPeak.xxx, g);
}
float4 PSTonemap(FullscreenOut i) : SV_TARGET {
    float3 hdr = sourceTexture.Load(int3(i.pos.xy, 0)).rgb * skyAmbient.w;
    return float4(neutralToneMap(max(hdr, 0.0)), 1); // written to an sRGB view
}
)HLSL";

} // namespace tramaxe::detail
