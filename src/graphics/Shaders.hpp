#pragma once
namespace tramaxe::detail {
inline constexpr const char* shaderSource=R"HLSL(
cbuffer Scene : register(b0) {
    row_major float4x4 viewProj;
    row_major float4x4 model;
    row_major float4x4 normalModel;
    float4 materialColor;
    float4 cameraTime;
    float4 gridFocus;
};
struct VSIn { float3 pos:POSITION; float3 normal:NORMAL; };
struct VSOut {
    float4 clip:SV_POSITION;
    float3 world:TEXCOORD0;
    float3 normal:TEXCOORD1;
    float3 local:TEXCOORD2;
};
VSOut VSMain(VSIn v) {
    VSOut o;
    float4 w=mul(float4(v.pos,1),model);
    o.clip=mul(w,viewProj);
    o.world=w.xyz;
    o.normal=normalize(mul(float4(v.normal,0),normalModel).xyz);
    o.local=v.pos;
    return o;
}
float distanceToLine(float2 p, float spacing) {
    float2 g=abs(frac(p/spacing+0.5)-0.5)*spacing;
    return min(g.x,g.y);
}
float aaLine(float2 p,float spacing,float thickness) {
    float d=distanceToLine(p,spacing);
    float aa=max(fwidth(p.x)+fwidth(p.y),0.015);
    return 1.0-smoothstep(thickness,thickness+aa*0.55,d);
}
float4 PSGrid(VSOut i):SV_TARGET {
    float2 p=i.world.xz;
    float distanceFromEye=length(i.world.xz-cameraTime.xz);
    float minor=aaLine(p,2.5,0.023);
    float major=aaLine(p,25.0,0.065);
    float smallGlow=exp(-max(0,distanceToLine(p,2.5)-0.02)*3.1);
    float wideGlow=exp(-max(0,distanceToLine(p,25.0)-0.06)*0.65);
    float minorFade=1.0-smoothstep(90.0,220.0,distanceFromEye);
    float majorFade=1.0-smoothstep(480.0,960.0,distanceFromEye);
    float pulse=pow(0.5+0.5*sin(p.y*0.26-cameraTime.w*2.7),10.0);
    float ringDistance=(length(p-gridFocus.xz)-frac(cameraTime.w*0.17)*26.0)*0.30;
    float ring=exp(-ringDistance*ringDistance);
    float3 base=float3(0.006,0.012,0.035);
    float3 glowColor=float3(0.025,0.35,0.60);
    float3 lineColor=float3(0.12,0.79,1.0);
    float brightness=(minor*0.66+smallGlow*0.14)*minorFade;
    brightness+=(major*1.13+wideGlow*0.22)*majorFade;
    float3 color=base+glowColor*brightness*(0.85+pulse*0.42);
    color+=lineColor*minor*minorFade*0.65;
    color+=lineColor*major*majorFade*0.78;
    float halo=exp(-length(p-gridFocus.xz)*0.45)*0.17;
    color+=float3(0.05,0.38,0.65)*(halo+ring*0.08);
    float horizon=smoothstep(240.0,1100.0,distanceFromEye);
    color=lerp(color,float3(0.010,0.023,0.058),horizon*0.88);
    return float4(saturate(color),1);
}
float4 PSObject(VSOut i):SV_TARGET {
    float3 n=normalize(i.normal);
    float3 sun=normalize(float3(-0.45,0.93,0.20));
    float diffuse=0.17+0.74*saturate(dot(n,sun));
    float fres=pow(1.0-saturate(dot(n,normalize(cameraTime.xyz-i.world))),3.0);
    float3 color=materialColor.rgb*diffuse;
    color+=materialColor.rgb*materialColor.a*(1.15+fres*1.25);
    color+=float3(0.01,0.08,0.12)*fres;
    return float4(saturate(color),1);
}
Texture2D insetTexture : register(t0);
SamplerState insetSampler : register(s0);
float4 PSInset(VSOut i):SV_TARGET {
    float2 uv=float2(0.5+i.local.x*0.5,0.5-i.local.y*0.5);
    return insetTexture.Sample(insetSampler,uv);
}
)HLSL";
} // namespace tramaxe::detail
