// 0.108.0: live RT off / on comparison: the game's lamp shader runs twice, once as the game has it and once without the
// lamps and sun shadow maps that ray tracing replaces.
cbuffer C : register(b0)
{
    uint Mode;  // 0 = the game's lamps back in its list (our copy, see LightCopy), 1 = emptied, 2 = its shadow data without the sun
};
ByteAddressBuffer   Src : register(t0);
RWByteAddressBuffer Dst : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    const uint i = tid.x;
    if (Mode < 2u)
    {
        if (i < 6u)
            Dst.Store(65760u + i * 4u, Mode == 1u ? 0u : Dst.Load(65536u + i * 4u));
        return;
    }
    if (i >= 80u)
        return;
    uint4 row = Src.Load4(i * 16u);  // SceneShadowData, 1280 B; row 64 = cascade count, ?, focus shadow bits, ?
    if (i == 64u)
        row.xz = 0u;
    Dst.Store4(i * 16u, row);
}
