// 0.108.0: live RT off / on comparison. Now = a pass's picture with ray tracing, Kept = the same picture as the game made
// it. Points on the "off" side get the game's own value back. 4 bytes a pixel, or 1 (Bytes = 1, the sun shadow mask).
#include "CompareSide.hlsli"
cbuffer C : register(b0)
{
    uint2  Size;
    uint   Pitch;
    uint   Bytes;
    float2 Side;
};
ByteAddressBuffer   Kept : register(t0);
RWByteAddressBuffer Now  : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    const uint per = Bytes == 1u ? 4u : 1u;  // pixels in one 4-byte word
    const uint2 p = uint2(tid.x * per, tid.y);
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    uint mask = 0u;
    for (uint i = 0u; i < per; ++i)
    {
        if (CompareSide((float(p.x + i) + 0.5f) / float(Size.x), Side) < 0.0f)
            mask |= per == 1u ? 0xFFFFFFFFu : (255u << (i * 8u));
    }
    if (mask == 0u)
        return;
    const uint at = p.y * Pitch + tid.x * 4u;
    Now.Store(at, (Now.Load(at) & ~mask) | (Kept.Load(at) & mask));
}
