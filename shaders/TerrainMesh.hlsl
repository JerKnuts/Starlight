// 0.65.0 (P65): the drawn ground as vertex grids for ray tracing, from the game's own height clipmap. The maths is the
// game's terrain domain shader (RT_FINDINGS "Terrain geometry"): terrain xy * 0.78125 = world xy; level L has a texel
// every 2^L terrain units; row L of the constants = level origin / 16 (xy) and texel offset (zw), row 5 = height min / max.
// kLevels nested grids of 256 x 256 quads around the camera; the middle of level L is left to level L-1 (by the indices).

cbuffer Terrain : register(b0) { float4 Rows[11]; };
cbuffer PerScene : register(b1) { float4 PerSceneRows[1]; };  // row 0 = camera world position
Texture2DArray<float> Height : register(t0);
RWByteAddressBuffer   Out    : register(u0);  // float3 per vertex, kSide * kSide per level

static const uint  kSide = 257u;
static const uint  kLevels = 5u;
static const float kMetres = 0.78125f;

float HeightAt(float2 xy, uint level, float step, out bool inside)
{
    const float2 d = (xy - Rows[level].xy * 16.0f) / step;
    inside = max(abs(d.x), abs(d.y)) <= 511.0f;  // past the texture's window it wraps onto another place
    const int2 texel = (int2(floor(d + Rows[level].zw + 0.5f)) + 512) & 1023;
    return lerp(Rows[5].x, Rows[5].y, Height.Load(int4(texel, level, 0)));
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint level = id.z;
    if (id.x >= kSide || id.y >= kSide || level >= kLevels)
        return;
    const float step = float(1u << level);
    // one centre for all levels, on the coarsest grid (32 units = 25 m), so every level's hole matches the finer one
    const float2 centre = floor(PerSceneRows[0].xy / kMetres / 32.0f + 0.5f) * 32.0f;
    const float2 xy = centre + (float2(id.xy) - 128.0f) * step;

    bool inside;
    float z = HeightAt(xy, level, step, inside);
    // the outer edge meets a grid twice as coarse: its in-between points go onto that grid's line, or cracks open
    if (level + 1u < kLevels)
    {
        float2 side = 0.0f;
        if ((id.x == 0u || id.x == kSide - 1u) && (id.y & 1u))
            side = float2(0.0f, step);
        else if ((id.y == 0u || id.y == kSide - 1u) && (id.x & 1u))
            side = float2(step, 0.0f);
        if (any(side != 0.0f))
        {
            bool a, b;
            z = 0.5f * (HeightAt(xy - side, level, step, a) + HeightAt(xy + side, level, step, b));
        }
    }
    float x = xy.x * kMetres;
    // 0.66.1: heights far from the camera can only be wrong constants; a mesh of giant spikes would stall every ray
    if (!inside || !(abs(z - PerSceneRows[0].z) < 10000.0f))
        x = asfloat(0x7FC00000u);  // a NaN x makes the triangle inactive
    Out.Store3((level * kSide * kSide + id.y * kSide + id.x) * 12u, asuint(float3(x, xy.y * kMetres, z)));
}
