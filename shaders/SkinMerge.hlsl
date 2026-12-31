// 0.89.0 (P79): adds the RT lamps' diffuse light on skin into the game's direct diffuse, just before SeparableSSS blurs it
// (packing: docs/RT_FINDINGS.md "Skin blur and the direct light packing"). Buf = a copy of the two textures.
#include "CompareSide.hlsli"
cbuffer C : register(b0)
{
    uint2 Size;      // lamp pass size
    uint  Pitch;     // row pitch of both copies
    uint  ChromaAt;  // byte offset of the chroma copy in Buf
    uint  SkinAt;    // byte offset of the skin plane in Skin: 16 B counters, then uint2 (R11G11B10 light, stamp) per pixel
    uint  Stamp;     // this frame's lamp pass
    float Strength;  // 0.89.1: share of the lamp light added (the key steps it)
    uint  Comparing; // 0.108.0: 1 = the live comparison is on: nothing is added on its "off" side
    float2 CmpSide;
};
RWByteAddressBuffer Buf : register(u0);   // [0) R16G16 luminance (x diffuse), [ChromaAt) RGBA8 chroma (xy diffuse)
RWByteAddressBuffer Skin : register(u1);

float Unpack11(uint v, uint bits)  // unsigned small float, 5 exponent bits
{
    const uint e = v >> bits, m = v & ((1u << bits) - 1u);
    return e == 0u ? float(m) * exp2(-14.0f - float(bits)) : exp2(float(e) - 15.0f) * (1.0f + float(m) / float(1u << bits));
}

[numthreads(8, 8, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    const uint2 p = tid.xy;
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    const uint2 s = Skin.Load2(SkinAt + 16u + (p.y * Size.x + p.x) * 8u);
    if (s.y != Stamp || s.x == 0u)
        return;
    if (Comparing != 0u && CompareSide((float(p.x) + 0.5f) / float(Size.x), CmpSide) < 0.0f)
        return;
    float3 add = float3(Unpack11(s.x & 0x7FFu, 6), Unpack11((s.x >> 11) & 0x7FFu, 6), Unpack11(s.x >> 22, 5)) * Strength;
    const uint lumAt = p.y * Pitch + p.x * 4u, chrAt = ChromaAt + lumAt;
    const uint lum = Buf.Load(lumAt), chr = Buf.Load(chrAt);
    // decode what is there, exactly as SeparableSSS reads it
    const uint code = uint(float(lum & 0xFFFFu) / 65535.0f * 16383.0f);
    float3 rgb = 0.0f;
    if (code != 0u)
    {
        const float a = float(uint(float(chr & 255u) / 255.0f * 511.0f));
        const float b = float(uint(float((chr >> 8) & 255u) / 255.0f * 511.0f));
        const float u = (a + 0.5f) / 820.0f, v = (b + 0.5f) / 820.0f;
        const float k = 1.0f / (12.0f + 6.0f * u - 16.0f * v);
        const float x = 9.0f * u * k, y = 4.0f * v * k;
        const float Y = exp((float(code) + 0.5f) * (40.0f / 16384.0f) - 20.0f);
        const float3 XYZ = float3(Y / y * x, Y, (1.0f - x - y) * Y / y);
        rgb = max(float3(dot(XYZ, float3(3.2405f, -1.5373f, -0.4985f)), dot(XYZ, float3(-0.9693f, 1.8760f, 0.0416f)),
                         dot(XYZ, float3(0.0556f, -0.2040f, 1.0572f))), 0.0f);
    }
    rgb += add;
    // encode, as SeparableSSS writes it
    const float3 XYZ = float3(dot(rgb, float3(0.4124f, 0.3576f, 0.1805f)), dot(rgb, float3(0.2126f, 0.7152f, 0.0722f)),
                              dot(rgb, float3(0.0193f, 0.1192f, 0.9505f)));
    const uint newCode = uint(clamp((log(max(XYZ.y, 1e-30f)) + 20.0f) * 409.6f, 0.0f, 16383.0f));
    if (newCode == 0u)
        return;
    const float den = max(XYZ.x + 15.0f * XYZ.y + 3.0f * XYZ.z, 1e-7f);
    const uint na = uint(clamp(3280.0f * XYZ.x / den, 0.0f, 511.0f));
    const uint nb = uint(clamp(7380.0f * XYZ.y / den, 0.0f, 511.0f));
    // round the 16-bit value up so reading it back gives the same code; the specular halves stay as they were
    Buf.Store(lumAt, (lum & 0xFFFF0000u) | (((newCode * 65535u) + 16382u) / 16383u));
    Buf.Store(chrAt, (chr & 0xFFFF0000u) | uint(float(na) / 511.0f * 255.0f + 0.5f) | (uint(float(nb) / 511.0f * 255.0f + 0.5f) << 8));
    Skin.InterlockedAdd(SkinAt, 1u);
}
