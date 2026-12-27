// Probe for debugging the TLAS: for each sample pixel, traces (a) a primary ray from the camera and
// (b) a sun ray from the surface, and dumps what each hit, including that instance's records, into a
// buffer the CPU reads back.
// 0.1.19: sample 0 is the screen centre (`Pixel`), samples 1..GridX*GridY are a grid over the screen.
// 0.1.25: the sun ray runs the same alpha test as the shadow pass (shared AlphaTest.hlsli) and records up
// to 4 alpha-tested candidates it met; each hit's material entry is dumped too.
// Each sample takes SampleBytes (1536) at sample * 1536. Layout within a sample (bytes):
//   0 magic, 4 primary status, 8 primary t, 12 depth distance, 16 primary instance index, 20 primary prim index,
//   24 depth (raw), 28 primary mesh index, 32 sun status, 36 sun t, 40 sun instance index, 44 sun prim index,
//   48 sun mesh index, 52 world x, 56 world y, 60 world z
//   64..159  primary instance record (96)   160..239 primary LOD entries (4 x 20)   240..291 primary mesh record (52)
//   292 toSun xyz (sample 0), 304 PerScene row 16 xyz (sample 0), 316 sun hit front face (1/0)
//   688 0.6.70 the sun pass's own answer: bit 0 blocked, 1 character contact, 2 contact, 3 sun ray, 4 front face,
//       5 started at our surface; 692 blocking instance, 696 distance, 700 start-inside object
//   1520 0.6.71 contact-ray blocker instance, 1524 its distance, 1528 hit group | front << 8 | alpha-tested << 9,
//        1532 the pixel's own instance as the pass found it
//   1536 0.6.80 water ray (mask 0x40, the RT water pass's own test): hit, 1540 distance, 1544 instance, 1548 its LOD dword
//   1552 0.6.80 every object the camera ray passes up to 5 m past the surface, any mask (count, max 8), then at 1556
//        8 x { instance, distance, LOD dword } (12 B each)
//   1664 0.37.0 reflection ray from the surface, mirrored about a flat horizontal surface (up = +z, a puddle): hit, 1668 t,
//        1672 instance, 1676 hit group | front << 8, 1680 hit xyz, 1692 direction xyz, 1704 origin xyz, 1716 1 = not traced
//        (the mirrored ray points down or the pixel is sky); 1720 "ground below" ray (mask 0x01, 3 m above the surface,
//        straight down): hit, 1724 t, 1728 instance, 1732 hit group | front << 8
//   1792..2019 reflection hit instance record, LODs, mesh (228)   2020..2247 ground-below hit instance record, LODs, mesh (228)
//   2248 0.85.0 the slowdown trap (every sample): longest edge of the hit triangle in metres (-1 = not readable), 2252 metres
//        between the ray's hit and the same point on the mesh data as it is now (-1 = not readable), 2256 triangles the
//        camera ray crosses up to 5 m past the surface (max 4096), 2260 the instance with most of them, 2264 its mesh, 2268 its LOD dword
//   320..415 sun instance record (96)       416..495 sun LOD entries (80)           496..547 sun mesh record (52)
//   552 alpha candidate count
//   560..687 up to 4 alpha candidates, 32 B each: +0 instance, +4 type | material << 8 | alpha mode << 24, +8 opacity texture,
//            +12 threshold, +16 u, +20 v, +24 alpha (-1 = treated as solid), +28 ray t with bit 0 = counted as solid
//   704..1071  primary hit material entry (288 or 368 B)   1072..1439 sun hit material entry
//   1440..1503 0.1.28 UV fetch debug for the first alpha candidate: +0 instance, +4 prim, +8 mesh, +12 firstIndex,
//              +16..+24 vertex indices, +28 UV handle, +32..+40 raw UV words, +44 index window slot, +48 index dword,
//              +52 vertex count, +56 position handle

RaytracingAccelerationStructure Scene     : register(t0, space1);
Texture2D<float>                Depth     : register(t0);
ByteAddressBuffer               Instances : register(t1);
ByteAddressBuffer               Lods      : register(t2);
ByteAddressBuffer               Meshes    : register(t3);
ByteAddressBuffer               Materials : register(t4);
ByteAddressBuffer               VegMaterials : register(t5);
ByteAddressBuffer               AlphaParams : register(t6);  // 0.1.26
ByteAddressBuffer               IndexPool   : register(t7);  // 0.1.29: geometry pool (table +7)
RWByteAddressBuffer             Out       : register(u1);
SamplerState                    AlphaSampler : register(s0, space1);

cbuffer PerScene : register(b0) { float4 PerSceneRows[17]; };
cbuffer ContactData : register(b1) { float4 ContactRows[6]; };
cbuffer Params : register(b2)
{
    uint2 Extent;
    uint2 Pixel;
    float BiasBase;
    float BiasPerUnit;
    uint  GridX;
    uint  GridY;
    uint  MaterialCount;
    uint  VegMaterialCount;
    uint  AlphaParamsCount;  // 0.1.26
    uint  ProbeFlags;  // 0.5.184: bit 0 = rigid objects use LOD entry 1 (was padding)
    uint  SoftFlags;   // 0.6.70: the next four are the sun pass's own settings, for SunTrace.hlsli
    float DepthScale;
    float MaxDistance;
    uint  AlphaFlags;
};

static const uint SampleBytes = 2304;  // 0.37.0: 1664 -> 2304 (reflection ray layer, sample 0 only)
// was: 1664  // 0.1.28: 1440..1503 holds the UV fetch debug; 0.6.80: 1536 -> 1664 (water layer)

#define RT_RIGID_LOD1 (ProbeFlags & 1u)  // 0.5.184
#include "AlphaTest.hlsli"

// 0.1.21: the contact-shadow light vector (Data row 5) is in CAMERA space (x right, y up, z forward)
// and points toward the light. Rotate it to world space with the camera basis from the inverse
// view-projection rows (13 = right, 16 = forward).
float3 SunDirectionWorld()
{
    const float3 f = normalize(PerSceneRows[16].xyz);
    const float3 r = normalize(PerSceneRows[13].xyz - dot(PerSceneRows[13].xyz, f) * f);
    const float3 u = cross(r, f);
    const float3 v = ContactRows[5].xyz;
    return normalize(r * v.x + u * v.y + f * v.z);
}

static const uint kSolidMask = 0x83u;  // as RtSunShadow.hlsl
#include "SunTrace.hlsli"

// 0.6.70: what the sun pass decides at this pixel (toward the centre of the sun, before its filtering).
void SunPassAnswer(uint o, float2 ndc, float depth, float3 toSun)
{
    uint flags = 0u, inst = 0xFFFFFFFFu;
    float t = -1.0f;
    if (depth > 0.0f)
    {
        const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + depth * PerSceneRows[15] + PerSceneRows[16];
        const float3 posRel = h.xyz / h.w;  // the pass reads the raw depth, then scales by DepthScale
        const float viewDist = length(posRel);
        bool fromTlas;
        const float3 origin = ShadowRayOrigin(posRel, viewDist, toSun, fromTlas);
        const float selfGap = 0.1f + viewDist * (fromTlas ? 0.02f : 0.06f);
        const float3 pw = PerSceneRows[0].xyz + posRel * DepthScale;
        if (!g_pixelOnChar && CharContactShadow(pw, toSun, viewDist))
            flags |= 2u;
        if (!g_pixelOnChar && ContactShadow(pw, toSun, viewDist))
            flags |= 4u;
        float hitT;
        if (TraceSun(origin, toSun, selfGap, hitT))
        {
            flags |= 8u;
            RayDesc r;
            r.Origin = origin;
            r.Direction = toSun;
            r.TMin = max(hitT - 0.011f, 0.0f);
            r.TMax = MaxDistance;
            bool front, giant;
            if (TraceSunNearest(r, hitT, front, giant, inst))
            {
                t = hitT;
                flags |= front ? 16u : 0u;
            }
        }
        if (flags & 14u)
            flags |= 1u;
        flags |= fromTlas ? 32u : 0u;
    }
    Out.Store(o + 688, flags);
    Out.Store(o + 692, inst);
    Out.Store(o + 696, asuint(t));
    Out.Store(o + 700, g_shellInst);
    // 0.6.71: what the contact ray hit (the spaceport wall patch said "contact ray" with no instance)
    Out.Store(o + 1520, (flags & 4u) ? g_contactInst : 0xFFFFFFFFu);
    Out.Store(o + 1524, asuint((flags & 4u) ? g_contactT : -1.0f));
    Out.Store(o + 1528, (flags & 4u) ? g_contactBits : 0u);
    Out.Store(o + 1532, g_pixelInst);
}

// 0.37.13: sun watch (soak monitor, ProbeFlags bit 1): every frame, 32 bytes per grid point with what the sun pass decides:
// 0 flags (bit 0 blocked, 1 character contact, 2 contact, 3 sun ray), 4 blocker instance, 8 distance, 12 its LOD dword,
// 16 its mesh, 20 its size (m), 24 pixel distance, 28 magic.
void SunWatch(uint sample)
{
    const float2 uv = (float2(sample % GridX, sample / GridX) + 0.5f) / float2(GridX, GridY);
    uint2 depthSize;
    Depth.GetDimensions(depthSize.x, depthSize.y);
    const float depth = Depth[min(uint2(uv * float2(depthSize)), depthSize - 1)];
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const uint o = sample * 32u;
    uint flags = 0u, inst = 0xFFFFFFFFu, bucket = 0u, mesh = 0u;
    float t = -1.0f, size = 0.0f, viewDist = 0.0f;
    if (depth > 0.0f)
    {
        const float3 toSun = SunDirectionWorld();
        const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + depth * PerSceneRows[15] + PerSceneRows[16];
        const float3 posRel = h.xyz / h.w;
        viewDist = length(posRel);
        bool fromTlas;
        const float3 origin = ShadowRayOrigin(posRel, viewDist, toSun, fromTlas);
        const float selfGap = 0.1f + viewDist * (fromTlas ? 0.02f : 0.06f);
        const float3 pw = PerSceneRows[0].xyz + posRel * DepthScale;
        if (!g_pixelOnChar && CharContactShadow(pw, toSun, viewDist))
            flags |= 2u;
        if (!g_pixelOnChar && ContactShadow(pw, toSun, viewDist))
        {
            flags |= 4u;
            inst = g_contactInst;
            t = g_contactT;
        }
        float hitT;
        if (TraceSun(origin, toSun, selfGap, hitT))
        {
            flags |= 8u;
            RayDesc r;
            r.Origin = origin;
            r.Direction = toSun;
            r.TMin = max(hitT - 0.011f, 0.0f);
            r.TMax = MaxDistance;
            bool front, giant;
            uint sunInst = 0xFFFFFFFFu;
            if (TraceSunNearest(r, hitT, front, giant, sunInst))
            {
                t = hitT;
                inst = sunInst;
            }
        }
        if (flags & 14u)
            flags |= 1u;
        // 0.66.1: only real records. The terrain (0.65.0, 0xFFFFFF) read 1.3 GB past the buffer here: GPU hang.
        if (inst < 0x80000u)
        {
            bucket = Lods.Load(inst * 80u);
            mesh = RecordMesh(inst);
            const uint mb = mesh * 52u;
            size = asfloat(Meshes.Load(mb + 48u)) * 32767.0f * ((Meshes.Load(mb) & 0x40000000u) ? 2.0f : 1.0f)
                 * asfloat(Instances.Load(inst * 96u + 44u));
        }
    }
    Out.Store4(o, uint4(flags, inst, asuint(t), bucket));
    Out.Store4(o + 16u, uint4(mesh, asuint(size), asuint(viewDist), 0x57534E53u));
}

void DumpInstance(uint instance, uint base, out uint mesh)  // base includes the sample offset
{
    if (instance >= 0x80000u)  // 0.65.0: the terrain has no instance record
    {
        for (uint z = 0; z < 228; z += 4)
            Out.Store(base + z, 0u);  // 0.66.1: not the last probe's record
        mesh = 0u;
        return;
    }
    for (uint i = 0; i < 96; i += 4)
        Out.Store(base + i, Instances.Load(instance * 96 + i));
    for (uint j = 0; j < 80; j += 4)
        Out.Store(base + 96 + j, Lods.Load(instance * 80 + j));
    mesh = RecordMesh(instance);
    for (uint k = 0; k < 52; k += 4)
        Out.Store(base + 176 + k, Meshes.Load(mesh * 52 + k));
}

void DumpMaterial(uint instance, uint base)
{
    if (instance >= 0x80000u)
        return;
    const uint bucket = Lods.Load(instance * 80);  // 0.5.218: entry 0 again, the material the cutout test uses
    const uint material = (bucket >> 13) & 0x7FFFu, type = bucket & 0x1Fu;
    if (type == 0 && material < MaterialCount)
    {
        for (uint i = 0; i < 288; i += 4)
            Out.Store(base + i, Materials.Load(material * 288 + i));
    }
    else if (type == 3 && material < VegMaterialCount)
    {
        for (uint i = 0; i < 368; i += 4)
            Out.Store(base + i, VegMaterials.Load(material * 368 + i));
    }
    else
    {
        for (uint i = 0; i < 368; i += 4)
            Out.Store(base + i, 0u);  // the readback buffer is reused between probes
    }
}

// 0.85.0: the slowdown trap (3080, 2026-12-26: every ray pass 10-60x slower while large objects covered the screen in
// front of what the game draws). Scrambled mesh copies show as huge or misplaced triangles and as many triangles along a
// ray; a stand-in the game doesn't draw keeps ordinary ones.
float3 TrapPosition(ByteAddressBuffer vb, uint base, uint i)
{
    const uint a = base + i * 6;
    const int3 v = int3(LoadU16(vb, a) << 16, LoadU16(vb, a + 2) << 16, LoadU16(vb, a + 4) << 16) >> 16;
    return float3(v) / 32767.0f;
}

void TrapTriangle(uint o, uint inst, uint prim, float2 bary, float3x4 o2w, float3 hitPos)
{
    float longest = -1.0f, off = -1.0f;
    if (inst < 0x80000u && (Instances.Load(inst * 96 + 4) >> 24) == 0u)  // not the terrain, not skinned
    {
        const uint mb = RecordMesh(inst) * 52;
        const uint handle = Meshes.Load(mb + 0);
        if ((handle & 0x3FFFu) >= 8u)
        {
            ByteAddressBuffer vb = ResourceDescriptorHeap[NonUniformResourceIndex(kBindlessBase + (handle & 0x3FFFu))];
            const uint vbase = (handle >> 6) & 0xFFFF00u, first = Meshes.Load(mb + 36) + prim * 3;
            float3 p[3];
            [unroll] for (uint k = 0; k < 3; ++k)
                p[k] = mul(o2w, float4(TrapPosition(vb, vbase, LoadU16(IndexPool, (first + k) * 2)), 1.0f));
            longest = max(length(p[1] - p[0]), max(length(p[2] - p[1]), length(p[0] - p[2])));
            off = length(p[0] * (1.0f - bary.x - bary.y) + p[1] * bary.x + p[2] * bary.y - hitPos);
        }
    }
    Out.Store2(o + 2248, uint2(asuint(longest), asuint(off)));
}

void TrapCrossed(uint o, RayDesc ray, float tMax)
{
    ray.TMax = tMax;
    RayQuery<RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(Scene, RAY_FLAG_NONE, 0x83u, ray);
    uint n = 0u, most = 0xFFFFFFFFu, lead = 0u;
    while (n < 4096u && q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        ++n;
        const uint id = q.CandidateInstanceID();  // majority vote: the object with most of the triangles
        if (lead == 0u)
        {
            most = id;
            lead = 1u;
        }
        else if (id == most)
            ++lead;
        else
            --lead;
    }
    const bool known = most < 0x80000u;
    Out.Store4(o + 2256, uint4(n, most, known ? RecordMesh(most) : 0u, known ? Lods.Load(most * 80) : 0u));
}

[numthreads(64, 1, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    const uint sample = tid.x;
    if (ProbeFlags & 2u)  // 0.37.13
    {
        if (sample < GridX * GridY)
            SunWatch(sample);
        return;
    }
    if (sample > GridX * GridY)
        return;
    const uint o = sample * SampleBytes;
    uint2 depthSize;
    Depth.GetDimensions(depthSize.x, depthSize.y);
    float2 uv;
    if (sample == 0)
        uv = (float2(min(Pixel, Extent - 1)) + 0.5f) / float2(Extent);
    else
        uv = (float2((sample - 1) % GridX, (sample - 1) / GridX) + 0.5f) / float2(GridX, GridY);
    const float depth = Depth[min(uint2(uv * float2(depthSize)), depthSize - 1)];
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    // 0.6.21: world depths are 0..0.99 (viewport depth range), first person 0.99..1: stretch world depths back to 0..1, as
    // the GI, lamp and reflection passes now do. The probe then reports where those passes put the surface.
    const float depthN = depth < 0.99f ? depth / 0.99f : depth;
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + max(depthN, 1e-7f) * PerSceneRows[15] + PerSceneRows[16];
    const float3 posRel = h.xyz / h.w;
    const float dist = length(posRel);
    const float3 world = posRel + PerSceneRows[0].xyz;

    Out.Store(o + 0, 0x52545052u);  // 'RTPR'
    Out.Store(o + 12, asuint(dist));
    Out.Store(o + 24, asuint(depth));
    Out.Store3(o + 52, asuint(world));

    RayDesc primary;
    primary.Origin = PerSceneRows[0].xyz;
    primary.Direction = posRel / dist;
    primary.TMin = 0.4f;  // 0.5.207: past the player's own first-person body (the soak monitor's probes kept hitting it 1-3 cm out)
    primary.TMax = 100000.0f;
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> pq;
    pq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x83, primary);  // 0.6.29: + giant phantoms  // 0.5.60: solid + glass, as the sun shadow pass (0x04 effect volumes excluded)
    pq.Proceed();
    const bool pHit = pq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    Out.Store(o + 4, pHit ? 1u : 0u);
    Out.Store(o + 8, asuint(pHit ? pq.CommittedRayT() : -1.0f));
    Out.Store(o + 16, pHit ? pq.CommittedInstanceID() : 0xFFFFFFFFu);
    Out.Store(o + 20, pHit ? pq.CommittedPrimitiveIndex() : 0xFFFFFFFFu);
    uint mesh = 0xFFFFFFFFu;
    if (pHit)
    {
        DumpInstance(pq.CommittedInstanceID(), o + 64, mesh);
        DumpMaterial(pq.CommittedInstanceID(), o + 704);
    }
    Out.Store(o + 28, mesh);
    Out.Store2(o + 2248, uint2(asuint(-1.0f), asuint(-1.0f)));
    if (pHit)
        TrapTriangle(o, pq.CommittedInstanceID(), pq.CommittedPrimitiveIndex(), pq.CommittedTriangleBarycentrics(),
            pq.CommittedObjectToWorld3x4(), primary.Origin + primary.Direction * pq.CommittedRayT());
    TrapCrossed(o, primary, min(dist + 5.0f, primary.TMax));
    // 0.5.226: 1516 = the camera ray's first hit is see-through glass (mask 0x02 only): a solid-only ray (mask 0x01) goes
    // further. The soak sweep counted glass panes (the game draws them without depth) as objects IN FRONT of the visible
    // surface (material 862, a 4 m window panel, 71 samples in the 0.5.224 soak run).
    uint glassHit = 0u;
    if (pHit)
    {
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> gq;
        gq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x01, primary);
        gq.Proceed();
        glassHit = (gq.CommittedStatus() != COMMITTED_TRIANGLE_HIT || gq.CommittedRayT() > pq.CommittedRayT() + 0.01f) ? 1u : 0u;
    }
    Out.Store(o + 1516, glassHit);

    // 0.6.80: what water the RT water pass can see here. Owner at New Atlantis: RT on/off made no difference to the water;
    // the probes hit a 32 m standard-material mesh (type 0, material 76) at the water surface, not the family 12 material 38
    // tiles that get mask 0x40. Only the screen-centre sample (the grid doesn't need it).
    if (sample == 0)
    {
        RayDesc wr = primary;
        wr.TMin = 0.05f;
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> wq;
        wq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x40u, wr);
        wq.Proceed();
        const bool wHit = wq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
        Out.Store4(o + 1536, uint4(wHit ? 1u : 0u, asuint(wHit ? wq.CommittedRayT() : -1.0f),
                                   wHit ? wq.CommittedInstanceID() : 0xFFFFFFFFu, wHit ? Lods.Load(wq.CommittedInstanceID() * 80u) : 0u));
        RayDesc ar = primary;
        ar.TMin = 0.05f;
        ar.TMax = dist + 5.0f;
        RayQuery<RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> aq;
        aq.TraceRayInline(Scene, RAY_FLAG_NONE, 0xFFu, ar);
        uint n = 0u;
        while (aq.Proceed())
        {
            if (aq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
                continue;
            if (n < 8u)
            {
                const uint ci = aq.CandidateInstanceID();
                Out.Store3(o + 1556 + n * 12u, uint3(ci, asuint(aq.CandidateTriangleRayT()), ci < 0x80000u ? Lods.Load(ci * 80u) : 0u));
            }
            ++n;  // never committed: every candidate along the ray is listed
        }
        Out.Store(o + 1552, n);
    }

    // 0.37.0: the reflection ray a flat puddle at this pixel would trace (the probe has no normal: up = +z mirrors the view
    // ray), with the same mask the reflection pass uses (0x09), and a ray straight down from 3 m above the surface for the
    // RT ground there. Owner at Akila: puddle reflections flash and the visible ground is missing from the RT scene.
    if (sample == 0)
    {
        for (uint z = 0; z < 36; ++z)
            Out.Store(o + 1664 + z * 4, 0u);
        uint skip = 1u;
        if (depth > 0.0f)
        {
            float3 rd = primary.Direction;
            rd.z = -rd.z;
            const float3 ro = world + float3(0.0f, 0.0f, 0.03f);
            Out.Store3(o + 1692, asuint(rd));
            Out.Store3(o + 1704, asuint(ro));
            if (rd.z > 0.0f)
            {
                skip = 0u;
                RayDesc rr;
                rr.Origin = ro;
                rr.Direction = rd;
                rr.TMin = 0.0f;
                rr.TMax = 3000.0f;
                RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
                rq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x09u, rr);
                rq.Proceed();
                const bool rHit = rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
                Out.Store(o + 1664, rHit ? 1u : 0u);
                if (rHit)
                {
                    const uint ri = rq.CommittedInstanceID();
                    Out.Store(o + 1668, asuint(rq.CommittedRayT()));
                    Out.Store(o + 1672, ri);
                    Out.Store(o + 1676, rq.CommittedInstanceContributionToHitGroupIndex() | (rq.CommittedTriangleFrontFace() ? 0x100u : 0u));
                    Out.Store3(o + 1680, asuint(ro + rd * rq.CommittedRayT()));
                    uint rm;
                    DumpInstance(ri, o + 1792, rm);
                }
            }
            RayDesc dr;
            dr.Origin = world + float3(0.0f, 0.0f, 3.0f);
            dr.Direction = float3(0.0f, 0.0f, -1.0f);
            dr.TMin = 0.0f;
            dr.TMax = 200.0f;
            RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> dq;
            dq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x01u, dr);
            dq.Proceed();
            const bool dHit = dq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
            Out.Store(o + 1720, dHit ? 1u : 0u);
            if (dHit)
            {
                const uint di = dq.CommittedInstanceID();
                Out.Store(o + 1724, asuint(dq.CommittedRayT()));
                Out.Store(o + 1728, di);
                Out.Store(o + 1732, dq.CommittedInstanceContributionToHitGroupIndex() | (dq.CommittedTriangleFrontFace() ? 0x100u : 0u));
                uint dm;
                DumpInstance(di, o + 2020, dm);
            }
        }
        Out.Store(o + 1716, skip);
    }

    const float3 toSun = SunDirectionWorld();
    SunPassAnswer(o, ndc, depth, toSun);  // 0.6.70
    RayDesc sun;
    // 0.1.22: same origin rule as the shadow pass (start just in front of the TLAS surface).
    sun.Origin = (pHit && abs(pq.CommittedRayT() - dist) < max(0.15f, dist * 0.05f))
        ? PerSceneRows[0].xyz + primary.Direction * (pq.CommittedRayT() - 0.01f - pq.CommittedRayT() * 0.0005f) + toSun * 0.02f
        : world + toSun * (BiasBase + dist * BiasPerUnit);
    sun.Direction = toSun;
    sun.TMin = 0.0f;
    sun.TMax = 100000.0f;
    // 0.1.25: alpha-aware closest hit, logging the alpha-tested candidates along the way.
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> sq;
    sq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x83, sun);  // 0.6.29: + giant phantoms (sun keeps them)  // 0.5.60: as the sun shadow pass
    uint candidates = 0;
    while (sq.Proceed())
    {
        if (sq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        const uint inst = sq.CandidateInstanceID();
        AlphaMaterial m;
        float2 cuv;
        const float a = AlphaValue(inst, sq.CandidatePrimitiveIndex(), sq.CandidateTriangleBarycentrics(), m, cuv);
        const bool passed = a < 0.0f || a >= m.threshold;
        if (candidates == 0)
        {
            // 0.1.28: raw fetch values behind the first candidate's UV.
            const uint prim = sq.CandidatePrimitiveIndex();
            const uint meshIdx = RecordMesh(inst);
            const uint mb = meshIdx * 52;
            const uint first = Meshes.Load(mb + 36);
            const uint uvh = Meshes.Load(mb + 4);
            const uint dbg = o + 1440;
            Out.Store(dbg + 0, inst);
            Out.Store(dbg + 4, prim);
            Out.Store(dbg + 8, meshIdx);
            Out.Store(dbg + 12, first);
            uint vi[3];
            [unroll] for (uint k = 0; k < 3; ++k)
            {
                const uint byteAddr = (first + prim * 3 + k) * 2;
                vi[k] = LoadU16(IndexPool, byteAddr);
                Out.Store(dbg + 16 + k * 4, vi[k]);
                if (k == 0)
                {
                    Out.Store(dbg + 44, 0xFFFFFFFFu);  // 0.1.29: read from the pool root SRV, not a bindless window
                    Out.Store(dbg + 48, IndexPool.Load(byteAddr & ~3u));
                }
            }
            Out.Store(dbg + 28, uvh);
            ByteAddressBuffer uvBuf = ResourceDescriptorHeap[NonUniformResourceIndex(kBindlessBase + (uvh & 0x3FFFu))];
            [unroll] for (uint j = 0; j < 3; ++j)
                Out.Store(dbg + 32 + j * 4, uvBuf.Load(((uvh >> 6) & 0xFFFF00u) + vi[j] * 4));
            Out.Store(dbg + 52, Meshes.Load(mb + 44));
            Out.Store(dbg + 56, Meshes.Load(mb + 0));
        }
        if (candidates < 4)
        {
            const uint co = o + 560 + candidates * 32;
            const uint bucket = Lods.Load(inst * 80);
            Out.Store(co + 0, inst);
            Out.Store(co + 4, (bucket & 0x1Fu) | (((bucket >> 13) & 0x7FFFu) << 8) | (min(m.mode, 255u) << 24));
            Out.Store(co + 8, m.tex);
            Out.Store(co + 12, asuint(m.threshold));
            Out.Store(co + 16, asuint(cuv.x));
            Out.Store(co + 20, asuint(cuv.y));
            Out.Store(co + 24, asuint(a));
            Out.Store(co + 28, (passed ? 1u : 0u) | (asuint(sq.CandidateTriangleRayT()) & ~1u));
        }
        ++candidates;
        if (passed || candidates > 256)  // 0.2.12: bounded, like the shadow pass
        {
            sq.CommitNonOpaqueTriangleHit();
            if (candidates > 256)
                sq.Abort();
        }
    }
    Out.Store(o + 552, candidates);
    const bool sHit = sq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && depth > 0.0f;
    Out.Store(o + 32, sHit ? 1u : 0u);
    Out.Store(o + 36, asuint(sHit ? sq.CommittedRayT() : -1.0f));
    Out.Store(o + 40, sHit ? sq.CommittedInstanceID() : 0xFFFFFFFFu);
    Out.Store(o + 44, sHit ? sq.CommittedPrimitiveIndex() : 0xFFFFFFFFu);
    Out.Store(o + 316, (sHit && sq.CommittedTriangleFrontFace()) ? 1u : 0u);
    // 0.5.141: what the same sun ray meets among objects masked out as "not drawn" (phantom detector) or glowing cards
    // (mask 0x10), so a probe shows when the detector removed a real shadow. 1504 hit, 1508 instance, 1512 t.
    {
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> mq;
        mq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x10, sun);
        mq.Proceed();
        const bool mHit = mq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && depth > 0.0f;
        Out.Store(o + 1504, mHit ? 1u : 0u);
        Out.Store(o + 1508, mHit ? mq.CommittedInstanceID() : 0xFFFFFFFFu);
        Out.Store(o + 1512, asuint(mHit ? mq.CommittedRayT() : -1.0f));
    }
    if (sample == 0)
    {
        Out.Store3(o + 292, asuint(toSun));                            // 0.1.20: sun direction used
        Out.Store3(o + 304, asuint(normalize(PerSceneRows[16].xyz)));  // camera row 16 (forward)
    }
    uint sunMesh = 0xFFFFFFFFu;
    if (sHit)
    {
        DumpInstance(sq.CommittedInstanceID(), o + 320, sunMesh);
        DumpMaterial(sq.CommittedInstanceID(), o + 1072);
    }
    Out.Store(o + 48, sunMesh);
}
