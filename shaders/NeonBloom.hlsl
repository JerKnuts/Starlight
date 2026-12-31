// 0.113.0 (P96): glow around neon on the upscaled HDR picture (src/Bloom.cpp). Not ray tracing: the picture is shrunk to a
// chain of small ones, its bright strongly coloured points are kept, those are shrunk and summed back up, and the sum is added
// to the picture. "Bright" is measured against the picture's own average, so it does not depend on the game's exposure.
#include "CompareSide.hlsli"

cbuffer C : register(b0)
{
    uint2  Size;       // of the output of this pass
    uint   Mode;       // Down: 1 = from the picture itself (measure it)
    float  Strength;
    float  Threshold;  // times the picture's average
    float  Levels;     // how many glow sizes were summed
    uint   SideOn;     // live comparison: nothing on the "off" side
    float2 Side;
};
Texture2D<float4>   Src : register(t0);
Texture2D<float4>   Avg : register(t1);  // the smallest shrunk picture: alpha = log brightness
RWTexture2D<float4> Dst : register(u0);
SamplerState        Linear : register(s0);

float3 Safe(float3 c) { return any(isnan(c)) || any(isinf(c)) ? 0.0f : clamp(c, 0.0f, 60000.0f); }

// Half size (quarter size from the picture): four smooth taps.
[numthreads(8, 8, 1)]
void Down(uint3 tid : SV_DispatchThreadID)
{
    if (any(tid.xy >= Size))
        return;
    const float2 uv = (float2(tid.xy) + 0.5f) / float2(Size), o = 0.25f / float2(Size);
    float4 sum = 0.0f;
    for (uint i = 0u; i < 4u; ++i)
    {
        const float4 s = Src.SampleLevel(Linear, uv + o * float2((i & 1u) ? 1.0f : -1.0f, (i & 2u) ? 1.0f : -1.0f), 0.0f);
        const float3 c = Safe(s.rgb);
        sum += float4(c, Mode == 1u ? log(max(dot(c, float3(0.2126f, 0.7152f, 0.0722f)), 1e-5f)) : s.a);
    }
    Dst[tid.xy] = sum * 0.25f;
}

// What glows: far brighter than the picture's average and strongly coloured.
[numthreads(8, 8, 1)]
void Bright(uint3 tid : SV_DispatchThreadID)
{
    if (any(tid.xy >= Size))
        return;
    uint w, h;
    Avg.GetDimensions(w, h);
    float total = 0.0f;
    for (uint y = 0u; y < h; ++y)
        for (uint x = 0u; x < w; ++x)
            total += Avg.Load(int3(x, y, 0)).a;
    const float average = max(exp(total / float(w * h)), 0.005f);
    const float3 c = Src.Load(int3(tid.xy, 0)).rgb;
    const float top = max(c.r, max(c.g, c.b)), bottom = min(c.r, min(c.g, c.b));
    const float colour = (top - bottom) / max(top, 1e-5f);
    const float keep = smoothstep(Threshold, 2.0f * Threshold, top / average) * smoothstep(0.35f, 0.7f, colour);
    Dst[tid.xy] = float4(c * keep, 0.0f);
}

// A smaller glow added onto the next larger one.
[numthreads(8, 8, 1)]
void Up(uint3 tid : SV_DispatchThreadID)
{
    if (any(tid.xy >= Size))
        return;
    uint w, h;
    Src.GetDimensions(w, h);
    const float2 uv = (float2(tid.xy) + 0.5f) / float2(Size), o = 0.5f / float2(w, h);
    float3 sum = 0.0f;
    for (uint i = 0u; i < 4u; ++i)
        sum += Src.SampleLevel(Linear, uv + o * float2((i & 1u) ? 1.0f : -1.0f, (i & 2u) ? 1.0f : -1.0f), 0.0f).rgb;
    Dst[tid.xy] = float4(Dst[tid.xy].rgb + sum * 0.25f, 0.0f);
}

// The glow onto the picture.
[numthreads(8, 8, 1)]
void Add(uint3 tid : SV_DispatchThreadID)
{
    if (any(tid.xy >= Size))
        return;
    const float2 uv = (float2(tid.xy) + 0.5f) / float2(Size);
    if (SideOn != 0u && CompareSide(uv.x, Side) < 0.0f)
        return;
    const float3 glow = Src.SampleLevel(Linear, uv, 0.0f).rgb * (Strength / Levels);
    if (any(glow > 1e-4f))
        Dst[tid.xy] = float4(Dst[tid.xy].rgb + glow, Dst[tid.xy].a);
}
