// 0.110.0 (P7): sun shafts in fog. Runs right after the game's fog light pass (VolumetricLightingProcessLights) on the
// 256x192x96 volume it just wrote. While RT sun shadows are on, the game's sun shadow maps are empty, so its fog gets sun
// everywhere, also behind walls and under roofs. This traces a ray toward the sun per fog cell (or per 2x2 cells) and takes
// the game's own sun term out of the blocked ones. The term is worked out exactly as that shader does it (variant 86,
// read 2026-12-29; docs/RT_FINDINGS.md "Sun in the game's fog"), so lamps and ambient light in the cell stay untouched.
// The game's tables are bound as they are; only space7 is ours. The game's own temporal and spatial filters run afterwards.

RaytracingAccelerationStructure Scene : register(t0, space7);
RWByteAddressBuffer             Stats : register(u0, space7);  // running counts, read back now and then
cbuffer Params : register(b0, space7)
{
    uint  Frame;
    uint  Flags;    // 1 = one ray per cell (else per 2x2 cells), 2 = blocked sun shown red, 4 = count
    float MaxDistance;
    float Strength;  // 0.110.1: sunlight in the haze the sun does reach, x the game's (1 = as the game)
};

cbuffer SharedFrame  : register(b0, space2) { uint4 FrameRow; };              // noise texture, frame, noise offset
cbuffer PerScene     : register(b0, space3) { float4 PerSceneRows[3313]; };
cbuffer SceneShadow  : register(b1, space3) { float4 ShadowRows[67]; };
cbuffer TerrainDesc  : register(b2, space3) { float4 TerrainRows[11]; };
cbuffer LightFeature : register(b1, space4) { float4 FeatureRows[4096]; };
cbuffer LightData    : register(b2, space4) { float4 LightRows[4096]; };
cbuffer FogData      : register(b3, space4)
{
    uint4  FogDim;  // xyz = volume size
    float4 FogZ;    // x = slice exponent, y = nearest, z = farthest, w = camera near
    float4 FogC2;   // x = camera far, y and z = light strengths, w = direction strength
    float4 FogC3;
    uint4  FogC4;   // z = frames in the depth jitter
};
Texture3D<uint2>     Material : register(t0, space4);  // packed scattering colour, direction, density
struct LightRanges { uint4 a, b, sun; };                // sun.x = the sun's light record, sun.y = there is one
StructuredBuffer<LightRanges> Ranges : register(t1, space4);
Texture3D<float3>    AirLight : register(t3, space4);  // how much sun gets through the air above
RWTexture3D<float4>  FogVol   : register(u0, space4);
SamplerState LinearWrap  : register(s14, space2);
SamplerState LinearClamp : register(s15, space2);

static const uint kNoTexture = 0x40000000u;

uint Next(inout uint st)
{
    st = st * 747796405u + 2891336453u;
    uint w = ((st >> ((st >> 28) + 4u)) ^ st) * 277803737u;
    return (w >> 22) ^ w;
}
float Rand(inout uint st) { return float(Next(st) >> 8) * (1.0f / 16777216.0f); }

float SliceZ(float slice) { return FogZ.y + (FogZ.z - FogZ.y) * pow(slice / float(FogDim.z), FogZ.x); }

// The game's own depth jitter, so the sun term below is worked out at the very point the game used.
float DepthJitter(uint2 cell)
{
    Texture2D<float4> noise = ResourceDescriptorHeap[FrameRow.x];
    const float2 at = fmod(float2(cell) + float2(uint2(asfloat(FrameRow.zw))), 16.0f);
    return frac(noise[uint2(at)].x + float(FrameRow.y % max(FogC4.z, 1u)) * 0.618034f);
}

float3 CellPos(float2 cell, float viewZ)  // relative to the camera, world axes
{
    const float2 uv = cell / float2(FogDim.xy);
    const float depth = (FogC2.x * FogZ.w / viewZ - FogZ.w) / (FogC2.x - FogZ.w);
    const float4 h = (uv.x * 2.0f - 1.0f) * PerSceneRows[13] + (1.0f - uv.y * 2.0f) * PerSceneRows[14] + depth * PerSceneRows[15] + PerSceneRows[16];
    return h.xyz / h.w;
}

// The two cloud layers' shadow (light = the way the sunlight travels).
float CloudShadow(float3 W, float3 light)
{
    if (!(light.z < 0.0f))
        return 1.0f;
    const float2 mixRow = PerSceneRows[318].xy;
    const float fade = saturate(-light.z * mixRow.y);
    float p = 1.0f;
    [unroll] for (uint i = 0; i < 2; ++i)
    {
        const float4 a = PerSceneRows[314 + i * 2], b = PerSceneRows[315 + i * 2];
        if (!(b.x > 0.0f))
            continue;
        const float2 hit = W.xy + light.xy * ((a.w - W.z) / light.z);
        Texture2D<float4> cloud = ResourceDescriptorHeap[asuint(b.y)];
        const float weight = min((i == 0 ? 1.0f - mixRow.x : mixRow.x) * 2.0f, 1.0f);
        const float lit = saturate(1.0f - b.x * cloud.SampleLevel(LinearWrap, hit * a.z - a.xy, 0.0f).x * weight) * p;
        p = lerp(p, lit, fade);
    }
    return p;
}

// The far terrain's height shadow.
float TerrainShadow(float3 W)
{
    const uint2 maps = asuint(TerrainRows[6].zw);
    if (any(maps == kNoTexture))
        return 1.0f;
    Texture2DArray<float4> heights = ResourceDescriptorHeap[maps.x];
    Texture2DArray<float4> shades = ResourceDescriptorHeap[maps.y];
    const float2 centre = TerrainRows[7].yz;
    const float level = clamp(log2(max(length(W.xy - centre * 12.5f) * 0.005f, 1.0f)), 0.0f, 4.0f);
    const uint l0 = uint(level), l1 = min(l0 + 1u, 4u);
    const float4 r65 = ShadowRows[65];
    float vis[2];
    [unroll] for (uint i = 0; i < 2; ++i)
    {
        const uint l = i == 0 ? l0 : l1;
        const float e = exp2(-float(l));
        const float2 uv = W.xy * (e * 0.00125f) + 0.50048828125f - centre * (e * 0.015625f);
        const float2 q = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
        const float2 r = float2(r65.x * q.x - r65.y * q.y, r65.x * q.y + r65.y * q.x);
        const float3 at = float3(r.x * 0.5f + 0.5f, 0.5f - r.y * 0.5f, float(l));
        const float height = lerp(TerrainRows[5].y, TerrainRows[5].x, heights.SampleLevel(LinearClamp, at, 0.0f).x);
        vis[i] = saturate(((r65.z - r65.w) * shades.SampleLevel(LinearClamp, at, 0.0f).x + W.z - height + r65.w) / r65.z);
    }
    return lerp(vis[0], vis[1], smoothstep(ShadowRows[66].x, ShadowRows[66].y, frac(level)));
}

// The sunlight the game added to this cell.
float3 SunInCell(uint2 packed, uint sun, float3 posRel, float3 viewDir, float viewDepth)
{
    const float density = f16tof32(packed.y >> 16);
    const float3 scatter = density * float3((packed.x >> 8) & 511u, (packed.x >> 17) & 1023u, ((packed.y << 5) | (packed.x >> 27)) & 511u) /
                           float3(511.0f, 1023.0f, 511.0f);
    const float3 W = posRel + PerSceneRows[0].xyz;
    const float4 air = PerSceneRows[2977];
    const float3 through = 1.0f + air.w * (max(AirLight.SampleLevel(LinearClamp, (W - air.xyz) * PerSceneRows[2976].xyz, 0.0f), 0.0f) - 1.0f);
    const float g = FogC2.w * (float(packed.x & 255u) * 0.007874016f - 1.007874016f);
    const float q = max(1.0f + g * g - 2.0f * g * dot(-viewDir, LightRows[sun * 8 + 1].xyz), 1.1920929e-7f);
    const float phase = 0.0795774683f * (1.0f - g * g) / (q * sqrt(q));
    float lit = 1.0f;
    const uint cascades = min(asuint(ShadowRows[64].x), 4u);
    if ((asuint(LightRows[sun * 8].x) & 0x100000u) != 0u && cascades != 0u)  // the sun maps themselves are empty = 1
    {
        // the game takes the sun's direction for the clouds from the cascade the cell falls in; they differ a little
        uint c = 0;
        while (c + 1u < cascades && !(viewDepth < ShadowRows[34 + c * 9].z))
            ++c;
        lit = min(CloudShadow(W, ShadowRows[33 + c * 9].xyz), TerrainShadow(W));
    }
    return scatter * through * LightRows[sun * 8 + 3].xyz * (phase * lit * FogC2.y * FogC2.z * FeatureRows[sun * 8 + 7].w);
}

// One sun ray, by the rules of the RT sun shadows (SunTrace.hlsli), so the shafts agree with the shadows on the ground.
struct SunHit { bool any, front, giant, tile; float t; };

// 0.42.5 in SunTrace.hlsli: a flat, level ground tile of the distant ground.
static const float kTileHeight = 3.0f;
bool IsGroundTile(float3x4 m) { return dot(float3(m[0][0], m[1][0], m[2][0]), float3(m[0][0], m[1][0], m[2][0])) < 40.0f * 40.0f; }

template<uint RAYFLAGS>
SunHit SunRay(RayDesc ray, inout uint st)
{
    // Leaves and grates: half of the triangles met let the light through, picked at random. Reading each one's cutout
    // picture would cost far more, and a fog cell is much larger than a leaf.
    RayQuery<RAYFLAGS | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(Scene, RAY_FLAG_NONE, 0x83u, ray);
    uint tried = 0;
    while (q.Proceed())
    {
        const uint group = q.CandidateInstanceContributionToHitGroupIndex();
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE || group == 1u)
            continue;  // the player's own body in first person casts no shadow
        if (group == 2u || (Next(st) & 1u) != 0u)  // people block fully
            q.CommitNonOpaqueTriangleHit();
        else if (++tried >= 16u)
            q.Abort();
    }
    SunHit h;
    h.any = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    h.t = h.any ? q.CommittedRayT() : 0.0f;
    h.front = h.any && q.CommittedTriangleFrontFace();
    h.giant = h.any && q.CommittedInstanceContributionToHitGroupIndex() == 3u;
    h.tile = h.giant && IsGroundTile(q.CommittedObjectToWorld3x4());
    return h;
}

bool Hidden(float3 origin, float3 dir, inout uint st)
{
    RayDesc ray;
    ray.Origin = origin;
    ray.Direction = dir;
    ray.TMin = 0.0f;
    ray.TMax = MaxDistance;
    [loop] for (uint tries = 0; tries < 5; ++tries)
    {
        // any hit first (cheap); only when that one doesn't count, step through them in order
        SunHit h;
        if (tries == 0)
            h = SunRay<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH>(ray, st);
        else
            h = SunRay<RAY_FLAG_NONE>(ray, st);
        if (!h.any)
            return false;
        // don't count: the inside of a coarse distant-detail block, distant ground just overhead, things held or worn
        const bool pass = (!h.front && h.giant) || (h.tile && h.t * dir.z < kTileHeight) ||
                          length(origin + dir * h.t - PerSceneRows[0].xyz) < 1.0f;
        if (!pass)
            return true;
        if (tries != 0)
            ray.TMin = h.t + 0.01f;
    }
    return true;
}

[numthreads(4, 4, 4)]  // one thread per 2x2 cells
void main(uint3 id : SV_DispatchThreadID)
{
    const uint sun = Ranges[0].sun.x;
    if (Ranges[0].sun.y == 0u || sun >= 512u || !(FeatureRows[sun * 8 + 7].w > 0.0f) || !any(LightRows[sun * 8 + 3].xyz > 0.0f))
        return;

    // The light record is in camera space (x right, y up, z forward).
    const float3 f = normalize(PerSceneRows[16].xyz);
    const float3 r = normalize(PerSceneRows[13].xyz - dot(PerSceneRows[13].xyz, f) * f);
    const float3 u = cross(r, f);
    const float3 travel = LightRows[sun * 8 + 1].xyz;
    const float3 toSun = -normalize(r * travel.x + u * travel.y + f * travel.z);

    uint st = (id.x * 1973u + id.y * 9277u + id.z * 26699u + Frame * 104729u) | 1u;
    Next(st);
    const bool every = (Flags & 1u) != 0u;
    uint cells = 0, rays = 0, blocked = 0;
    uint2 packed[4];
    bool fog[4];
    uint first = Next(st) & 3u, chosen = 4u;
    uint i;
    [unroll] for (i = 0; i < 4; ++i)
    {
        packed[i] = Material[uint3(id.xy * 2u + uint2(i & 1u, i >> 1), id.z)];
        const uint3 colour = uint3((packed[i].x >> 8) & 511u, (packed[i].x >> 17) & 1023u, ((packed[i].y << 5) | (packed[i].x >> 27)) & 511u);
        // cells behind walls are already empty here, so they cost nothing
        fog[i] = any(f16tof32(packed[i].y >> 16) * float3(colour) / float3(511.0f, 1023.0f, 511.0f) > 0.0005f);
        cells += fog[i] ? 1u : 0u;
    }
    if (cells == 0u)
        return;
    [unroll] for (i = 0; i < 4; ++i)
        if (chosen == 4u && fog[(first + i) & 3u])
            chosen = (first + i) & 3u;

    bool oneHit = false;
    if (!every)
    {
        const uint2 cell = id.xy * 2u + uint2(chosen & 1u, chosen >> 1);
        const float3 p = CellPos(float2(cell) + float2(Rand(st), Rand(st)), SliceZ(float(id.z) + DepthJitter(cell)));
        oneHit = Hidden(p + PerSceneRows[0].xyz, toSun, st);
        rays = 1u;
        blocked = oneHit ? 1u : 0u;
    }
    const bool boost = Strength > 1.0f;
    [loop] for (i = 0; i < 4; ++i)
    {
        if (!fog[i] || (!every && !oneHit && !boost))
            continue;
        const uint2 cell = id.xy * 2u + uint2(i & 1u, i >> 1);
        const float viewZ = SliceZ(float(id.z) + DepthJitter(cell));
        bool hit = oneHit;
        if (every)
        {
            hit = Hidden(CellPos(float2(cell) + float2(Rand(st), Rand(st)), viewZ) + PerSceneRows[0].xyz, toSun, st);
            ++rays;
            blocked += hit ? 1u : 0u;
        }
        if (!hit && !boost)
            continue;
        const float3 posRel = CellPos(float2(cell) + 0.5f, viewZ);
        const float3 view = normalize(float3(dot(posRel, r), dot(posRel, u), dot(posRel, f)));
        const float3 gone = SunInCell(packed[i], sun, posRel, view, dot(posRel, f));
        if (!all(isfinite(gone)))
            continue;
        const float4 v = FogVol[uint3(cell, id.z)];
        const float3 left = max(v.rgb + (hit ? -gone : gone * (Strength - 1.0f)), 0.0f);
        const float red = dot(gone, float3(0.2126f, 0.7152f, 0.0722f)) * 4.0f;
        FogVol[uint3(cell, id.z)] = float4((Flags & 2u) != 0u && hit ? left + float3(red, 0.0f, 0.0f) : left, v.a);
    }

    if ((Flags & 4u) != 0u)
    {
        const uint c = WaveActiveSum(cells), n = WaveActiveSum(rays), b = WaveActiveSum(blocked);
        if (WaveIsFirstLane())
        {
            uint old;
            Stats.InterlockedAdd(0, c, old);
            Stats.InterlockedAdd(4, n, old);
            Stats.InterlockedAdd(8, b, old);
            Stats.Store4(16, uint4(asuint(toSun), asuint(LightRows[sun * 8].x)));
            Stats.Store4(32, uint4(asuint(LightRows[sun * 8 + 3].xyz), asuint(FeatureRows[sun * 8 + 7].w)));
        }
    }
}
