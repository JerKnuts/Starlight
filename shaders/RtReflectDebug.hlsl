// 0.2.25 (R2): RT reflection debug views, written over the game's probe specular (Indirect#0 SV_Target1).
// 0.2.27 (R4): mode 5 is the real thing: RT reflections composited through the game's own split-sum weighting.
// 0.2.29 (R5): mode 5 is two passes. `main` traces one GGX-sampled (glossy) ray per pixel into Rad; `Resolve`
// filters Rad with an edge-aware kernel sized by roughness and composites into Out.
// Runs right after GatherIndirect's full-screen draw. Output goes to a plugin buffer laid out as an R11G11B10
// texture footprint; the C++ side copies it into the game's specular target (RT1).
//
// Inputs (RT_FINDINGS "R1 survey"): GatherIndirect root table 4 = space4 G-buffer table, offset = register.
//   t1 normal (R10G10B10A2, .xy encoded view-space normal), t2 (.x AO, .y roughness), t6 depth (reversed Z, sky 0).
// PerSceneConstants (same CBV as the shadow pass): row 0 camera position, rows 13..16 inverse view-projection
// (camera-relative), rows 17..19 view -> world rotation (Indirect#0 rotates its normal with these).

RaytracingAccelerationStructure Scene   : register(t0, space1);
static const uint kSolidMask = 0x01u;  // 0.2.44: instance mask of solid geometry (glass is 0x02)
// 0.5.121: reflection, GI and glass reflection rays also see family 7 screens (0x08); shadow and camera rays don't.
static const uint kReflectMask = 0x09u;
// 0.37.2: a hit on the underside (back face) of a coarse stand-in (hit group 3: ground tiles, giant blocks) at any
// distance. The game never draws them from that side, and sun rays have passed it since 0.5.132. Akila: a 64 m ground
// tile (record 17749) hung 2-4 m above a street, and puddles reflected its underside.
#define UNDERSIDE_OF_STANDIN(q) (q.CommittedInstanceContributionToHitGroupIndex() == 3u && !q.CommittedTriangleFrontFace())
Texture2D<float4>               GAlbedo : register(t0, space4);  // 0.2.27: albedo (sRGB view: reads linear)
Texture2D<float4>               GNormal : register(t1, space4);
Texture2D<float4>               GMat    : register(t2, space4);
Texture2D<uint>                 GType   : register(t4, space4);  // 0.2.27: material type (& 15)
Texture2D<float4>               GMatIdx : register(t5, space4);  // 0.2.65: .z x 255 = material table index (types 1/8), F8 dump only
Texture2D<float>                GDepth  : register(t6, space4);
Texture2D<float4>               BrdfLut : register(t13, space4); // 0.2.27: split-sum (A, B) at (N.V, roughness)
ByteAddressBuffer               GameSpec : register(t8, space1); // 0.2.27: copy of the game's probe specular (R11G11B10 footprint)
RWByteAddressBuffer             Out     : register(u0);
RWByteAddressBuffer             Rad     : register(u1);
RWByteAddressBuffer             GiCache : register(u2);  // 0.6.5: the GI light cache (root 20, bound at the cache's start)  // 0.2.29: 16 B/pixel: half rgb, half rough, f32 view dist, packed normal
// 0.2.26 (R3): scene records (global scene table) for hit shading. Bindless streams/textures via ResourceDescriptorHeap.
ByteAddressBuffer               Instances   : register(t1, space1);  // table +2, 96 B: +12 low 16 bits = tint index
ByteAddressBuffer               Lods        : register(t2, space1);  // table +4, 20 B, 4 per instance
ByteAddressBuffer               Meshes      : register(t3, space1);  // table +5, 52 B
ByteAddressBuffer               Tints       : register(t4, space1);  // table +6, 32 B: dword 0 = tint RGB (bytes 2,1,0)
ByteAddressBuffer               IndexPool   : register(t5, space1);  // table +7, uint16 indices
ByteAddressBuffer               Materials   : register(t6, space1);  // table +11, CommonMaterialEntry 288 B
ByteAddressBuffer               TextureSets : register(t7, space1);  // table +27, 40 B: +0 albedo texture heap index
ByteAddressBuffer               VegMaterials : register(t9, space1);  // 0.2.49: table +13, vegetation entries 368 B (alpha test)
ByteAddressBuffer               AlphaParams  : register(t10, space1); // 0.2.49: table +28, alpha params 32 B
SamplerState                    LinearWrap  : register(s0);
SamplerState                    LinearClamp : register(s1);

cbuffer ContactData : register(b2)
{
    float4 ContactRows[6];   // row 5 = direction toward the sun, camera space
};

// 0.2.58: the game's local lights (TiledDeferredLight cb2 space4, 64 KB = 512 lights x 8 rows, positions in camera space:
// x right, y up, z forward). LightCounts = its t0 space4 (48 B): [+0,+4) point, [+8,+12) box-bounded directional,
// [+16,+20) spot light index ranges. Layout decoded from PSO 11809 (see RT_FINDINGS.md "Local lights").
cbuffer LocalLightData : register(b3)
{
    float4 LightRows[4096];
};
ByteAddressBuffer LightCounts : register(t11, space1);
// 0.3.3: last frame's final lit image, 8 B per pixel: R11G11B10 colour (radiance x exposure), f32 view distance (1e9 = sky).
// Captured after the OIT composite (glass included); GI rays that hit something visible last frame take its real colour:
// neon signs, screens and lit walls light their surroundings (and it is a free extra bounce).
ByteAddressBuffer PrevFrame : register(t12, space1);

cbuffer PerScene : register(b0)
{
    float4 PerSceneRows[313];  // 0.2.27: rows 311..312 = exposure (Indirect#0 multiplies its specular by it)
};

// 0.6.21: the game draws the world into the viewport depth range 0..0.99 (the first-person view gets 0.99..1; confirmed by
// the 0.6.19 [depth] log), but rows 13-16 expect the full 0..1 range: every world position came out about 1% too far
// (probes: depth 156.39 m, ray hit 154.92 m). World depths are stretched back to 0..1; first-person pixels are kept.
// Not used by the glass and water passes: their margins were tuned with the offset (the 0.6.16-0.6.18 glass work).
static const float kWorldDepthMax = 0.99f;
float WorldDepth(float d) { return d < kWorldDepthMax ? d / kWorldDepthMax : d; }

cbuffer Params : register(b1)
{
    uint2 Size;          // output (RT1) size in pixels
    uint  Mode;          // 1 world normal, 2 mirror hit (instance colour, darker with distance), 3 roughness,
                         // 4 (0.2.26) RT reflection colour: albedo x tint x (sun x shadow + ambient) at the hit
    uint  PitchBytes;    // row pitch of the output footprint (256-aligned)
    float MaxDistance;   // mirror ray length, world units
    float Scale;         // output brightness
    uint  MaterialCountFire; // bits 0..15: entries readable in Materials (0 = no records: grey hits; 0.6.91: was 0..23);
                             // 0.6.91: bits 16..23 = a second, independent fire brightness x 64;
                             // 0.6.60: bits 24..31 = fire flicker brightness x 64 (0 = off; 0.6.61: was x 128)
    uint  Flags;         // bit 0 = sun direction valid; bit 1 (0.2.31) = replace the game's reflections everywhere;
                         // bit 2 (0.2.34) = no sun shadow rays at reflection hits (low quality)
    float SunIntensity;  // 0.2.26: placeholder lighting until R4 calibrates against the game's units
    float Ambient;
    float FadeStart;     // 0.2.27: roughness where RT starts fading back to the game's probe reflection
    float FadeEnd;       //         roughness where only the probe reflection is left
    float ProbeAmbient;  //         hit lighting: share of the probe radiance used as ambient
    float MinWeight;     // 0.2.28: skip the ray where the game's reflection weight W x k is below this (too faint to see)
    uint  Frame;         // 0.2.29: changes the glossy ray pattern every frame
    float BlurPx;        // 0.2.29: filter radius in pixels at roughness 1 (scaled by sqrt(roughness))
    uint  PackedCounts;  // 0.6.6: bits 0..15 VegMaterialCount, 16..28 AlphaParamsCount, 29..31 TraceScale (packed so the
                         //        root signature stays within 64 DWORDs; the C++ structs keep them apart, PushConstants packs)
    uint  SmoothTypes;   // 0.2.46: bit n set = G-buffer material type n is glass: its roughness is scaled by GlassRoughScale
    float GlassRoughScale;
    uint  GlassDepthIndex;   // 0.2.51 (G3): heap index of the full-res depth SRV (OIT composite table 3 +0)
    uint  GlassMomentIndex;  // 0.2.51: heap index of the half-res b0 moment SRV (R32_FLOAT, table 3 +2)
    float GlassStrength;     // 0.2.51: scales the glass reflection (1 = physical Fresnel)
    float GlassMinCoverage;  // 0.2.51: b0 (optical depth) below this = no see-through surface at the pixel
    float LocalLightScale;   // 0.2.58: brightness of the game's local lights at reflection hits (Flags bit 4 = lights bound)
    uint  LocalShadowMax;    // 0.2.58: shadow rays per hit for local lights (the first few that contribute get one)
                             // 0.3.6: bits 0..7 = that count (0.4.5: the RT lamp pass), bit 8 = emission model (0 adaptive,
                             //        1 luminous emittance), bits 9..12 (0.4.5) = shadow rays per hit for lamps at
                             //        reflection / GI hits,
                             //        bits 16..31 = emission scale (half float; 0 = material emission off)
};
// 0.2.34: TraceScale: 1 = a ray per pixel, 2 = a ray per 2x2 block (position rotates every frame)
// 0.2.49: VegMaterialCount / AlphaParamsCount: entries readable in VegMaterials / AlphaParams (alpha test)
#define MaterialCount    (MaterialCountFire & 0x3FFFu)
// 0.6.99: two test switches in bits 14-15 of the same word (the standard material table has 8192 entries).
#define FeatNoGameAmbient (MaterialCountFire & (1u << 14))  // Ctrl+Numpad *: no game ambient in bounce light
#define FeatNoFillLamps   (MaterialCountFire & (1u << 15))  // Ctrl+Numpad /: the game's fill lamps off
#define FeatKeepSpotFill  (PackedCounts & (1u << 15))       // 0.6.100: ...but the spot lamps among them stay
#define TraceScale       (PackedCounts >> 29)
#define VegMaterialCount (PackedCounts & 0x7FFu)
// 0.6.97: feature switches in bits 11-15 of the same word (set = changed from the default), see g_featureBits.
#define FeatNoWindowGlow   (PackedCounts & (1u << 11))  // P14 off (Numpad *)
#define FeatNoShortRays    (PackedCounts & (1u << 12))  // P10 off (Numpad /)
#define FeatNoRayReuse     (PackedCounts & (1u << 13))  // P11 off (Numpad +)
#define FeatNoHitLamps     (PackedCounts & (1u << 14))  // P12 measurement (Numpad -)
#define AlphaParamsCount ((PackedCounts >> 16) & 0x1FFFu)

// 0.5.71: view distance stored in PrevFrame for a reflection lookup. Pixels covered by smoke or glass are stored as
// -(dist + 10): with Flags bit 12 (smoke in reflections) they are used, smoke included; otherwise they never match.
float PrevDistance(uint bits)
{
    const float d = asfloat(bits);
    return ((Flags & 4096u) && d < -5.0f) ? -d - 10.0f : d;
}

// 0.5.104: fade-in after a load. Flags bits 24..31 = how far RT has faded in (0 = the game's image, 255 = full RT).
// Reflections, GI and thin glass blend from the game's result to RT over about 0.75 s instead of popping on.
float RtFade()
{
    return float((Flags >> 24) & 63u) / 63.0f;  // 0.50.0: bits 30 / 31 are the benchmark's "as before" switches
}

static const uint kBindlessBase = 32768;
// 0.3.7: material records can be half-written right after a load; a texture index past the descriptor heap (98304
// entries in this game) is undefined behaviour on the GPU, so such indices are treated as "no texture".
static const uint kMaxHeapIndex = 98304;

uint LoadU16(ByteAddressBuffer b, uint byteAddr)
{
    const uint w = b.Load(byteAddr & ~3u);
    return (byteAddr & 2u) ? (w >> 16) : (w & 0xFFFFu);
}

// 0.2.49: reflection rays run the shadow pass's alpha test. Without it, leaf cards (palms, plants, fences) were
// reflected as solid slabs: the smeared yellow-green streaks on the plaza doors.
#define RT_ALPHA_SHARED_DEFS
#define AlphaSampler LinearWrap
#define RT_RIGID_LOD1 ((Flags >> 21) & 1u)  // 0.5.184
#include "AlphaTest.hlsli"
// Traverses `q`, committing alpha-tested candidates only where they are solid (at most 32 per ray: past that the
// candidate counts as solid, as in the shadow pass, so a ray through dense foliage cannot run for long).
// 0.2.67: candidates on the player's own body (hit group 1) are skipped within 0.45 m of the camera (the head the game
// hides in first person) and otherwise count as solid.
// 0.5.12: characters (hit group 2) don't block rays within kCharSelfGap of the ray start (their own skinned copy).
static const float kCharSelfGap = 0.2f;
// 0.62.2: for on-screen lamp shadows on a character, other parts (a helmet over a face, a collar) block from kCharPartGap;
// before, nothing within 20 cm blocked and the helmet threw almost no shadow (owner).
// 0.62.4 limited that to kCharPartReach because blockers farther away flickered; 0.62.6 fixed the cause (copies built from
// old mesh numbers, Blas.cpp), so the limit is only a test mode now.
// g_partSelf = the lit pixel's instance, set by DlShade on character pixels only; off elsewhere (floors keep the old rule).
static const float kCharPartGap = 0.04f;
static const float kCharPartReach = 0.2f;
static uint g_partSelf = 0xFFFFFFFEu;
// 0.110.6: set on skin and hair pixels: other parts (helmet, collar) shade them only from kCharSelfGap, as before 0.62.2 (owner:
// faces in helmets dark; keep those shadows on clothes and suits). Hair's own short shadows on skin stay.
static bool g_faceNoGear = false;
// Dev test (Ctrl+Alt+Numpad 8), character pixels only: 0 normal, 1 with the 4-20 cm limit of 0.62.4, 2 no character shadows.
static uint g_charCasters = 0u;
static float g_charSelfGap = kCharSelfGap;  // 0.99.0 (P87): the lamp pass can shorten it on character pixels (test)
bool CharPastGap(uint inst, float t)
{
    if (g_charCasters == 3u)  // 0.62.8: test, every pixel: no character blocks at all
        return false;
    if (g_partSelf == 0xFFFFFFFEu)
        return t > g_charSelfGap;
    if (g_charCasters == 2u)
        return false;
    const bool other = inst != g_partSelf;
    if (g_charCasters == 1u)
        return other && t > kCharPartGap && t <= kCharPartReach;
    return t > g_charSelfGap || (other && t > (g_faceNoGear ? kCharSelfGap : kCharPartGap));
}
#define PROCEED_ALPHA(q) { uint cand_ = 0; while (q.Proceed()) { if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) { \
    if (++cand_ > 32) q.CommitNonOpaqueTriangleHit(); /* 0.3.2: player candidates count toward the cap too */ \
    else if (q.CandidateInstanceContributionToHitGroupIndex() == 2u) { \
        if (CharPastGap(q.CandidateInstanceID(), q.CandidateTriangleRayT()) && AlphaPasses(q.CandidateInstanceID(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics())) \
            q.CommitNonOpaqueTriangleHit(); \
    } else if (q.CandidateInstanceContributionToHitGroupIndex() == 1u) { \
        /* 0.5.49: the first-person player casts no shadow (our copy isn't animated in first person: a T-pose shadow) */ \
    } else if (AlphaPasses(q.CandidateInstanceID(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics())) \
        q.CommitNonOpaqueTriangleHit(); } } }
// 0.62.9: test (Ctrl+Alt+Numpad 4): the reflection pass alone lets rays hit the player body that BuildInstances left in
// (Flags bit 15 there; other passes use that bit for their own things and never set this).
static bool g_reflectPlayer = false;
// 0.4.4: reflection, GI and glass rays skip the first-person player body (hit group 1) entirely: the game doesn't
// animate it in first person, so our copy stood in a T-pose and showed up in windows and floors. Shadow rays keep it.
#define PROCEED_ALPHA_NOPLAYER(q) { uint cand_ = 0; while (q.Proceed()) { if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) { \
    if (++cand_ > 64) q.Abort(); /* safety cap, counts every candidate (0.3.2 hang) */ \
    else if (q.CandidateInstanceContributionToHitGroupIndex() == 1u && !g_reflectPlayer) { /* the player: not normally */ } \
    else if (q.CandidateInstanceContributionToHitGroupIndex() == 2u && q.CandidateTriangleRayT() <= kCharSelfGap) { /* 0.5.12 */ } \
    else if (cand_ > 32 || AlphaPasses(q.CandidateInstanceID(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics())) \
        q.CommitNonOpaqueTriangleHit(); } } }

// 0.5.137: a GI ray that hits the BACK face of a solid (not alpha-tested) object, not a character, passes through it. The
// game culls back faces, so from that side the object is drawn nowhere: what the ray "sees" is whatever lies behind it.
// Probe on a New Atlantis walkway at night: all 15 GI rays from the floor hit the underside (back faces) of a 16 m object
// above it (instance 8819, material 6) that the game never draws, and shaded it with its yellow material: a yellow band on
// the floor. Alpha-tested cards (leaves) keep their back faces: they are drawn two-sided.
bool GiPassesBackFace(uint inst, uint hitGroup)
{
    if (hitGroup == 2u)
        return false;
    AlphaMaterial m;
    return !LoadAlphaMaterial(inst, m);
}

// 0.5.44: RT lamp shadow ray. A layer lying right on the shaded surface (the cover sheet over posters, instance 1445 in
// the Jemison probe, hit at 0.00-0.01 m by every lamp) blocked all lamps, so posters went dark. A hit within
// kLampCoverGap of the start is looked past once; anything behind it still blocks. Returns the blocking distance, or -1.
// 0.5.45: also passes a back-face hit within 0.1 m + 2% of the view distance (as reflections do since 0.5.33): past the
// game's level-of-detail switch the drawn wall is a simpler mesh than our RT copy, the ray started inside our copy and
// hit its inner face, so lamps lit posters only inside a circle around the camera.
// 0.5.243: 0.03 m (was 0.1): objects standing on a floor (a chair's foot, 0.5.242 probe) were skipped within 10 cm of the
// floor point, so their lamp shadow started a couple of inches away from them. The cover sheet sat within 0.01 m.
static const float kLampCoverGap = 0.03f;
float3 GeometricNormal(uint instance, uint prim, float3x4 o2w, float3 dir);  // defined with the glass pass

// 0.5.78: surfN = the shaded surface's normal. A FRONT-face hit within the self-gap that lies parallel to it is the
// surface's own full-detail copy (past the game's LOD switch): passed, as reflections do since 0.5.76. Ryujin lobby probe:
// a wall 14.8 m away had two lamps blocked at 0.14-0.16 m, so the wall went dark beyond a circle around the camera.
// 0.5.80: the object drawn at a pixel (camera ray to posRel, camera-relative), for self-hit tests. 0xFFFFFFFF = none.
uint PixelInstance(float3 posRel)
{
    const float d = length(posRel);
    RayDesc cr;
    cr.Origin = PerSceneRows[0].xyz;
    cr.Direction = posRel / max(d, 1e-4f);
    cr.TMin = 0.0f;
    cr.TMax = d * 1.05f + 0.5f;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
    cq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, cr);
    uint c = 0;
    while (cq.Proceed())
    {
        if (cq.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
        {
            if (++c > 64) cq.Abort();
            else if (cq.CandidateInstanceContributionToHitGroupIndex() != 1u) cq.CommitNonOpaqueTriangleHit();
        }
    }
    return cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? cq.CommittedInstanceID() : 0xFFFFFFFFu;
}

// 0.6.5: PixelInstance, plus the flat triangle's own normal there (facing the camera), for the shadow terminator test.
uint PixelFacet(float3 posRel, out float3 facetN)
{
    const float d = length(posRel);
    const float3 dir = posRel / max(d, 1e-4f);
    facetN = -dir;
    RayDesc cr;
    cr.Origin = PerSceneRows[0].xyz;
    cr.Direction = dir;
    cr.TMin = 0.0f;
    cr.TMax = d * 1.05f + 0.5f;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
    cq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, cr);
    uint c = 0;
    while (cq.Proceed())
    {
        if (cq.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
        {
            if (++c > 64) cq.Abort();
            else if (cq.CandidateInstanceContributionToHitGroupIndex() != 1u) cq.CommitNonOpaqueTriangleHit();
        }
    }
    if (cq.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        return 0xFFFFFFFFu;
    facetN = GeometricNormal(cq.CommittedInstanceID(), cq.CommittedPrimitiveIndex(), cq.CommittedObjectToWorld3x4(), dir);
    return cq.CommittedInstanceID();
}

// 0.6.5: shadow terminator (Hanika 2021, Chiang et al. 2019). The game lights curved low-poly objects (pipes, tanks, round
// walls) with smoothed normals, but our copy is flat triangles: where a lamp grazes the surface, its shadow ray meets the
// object's own neighbouring facets and cuts a jagged, facet-shaped dark band across the lit side. Near the light's edge
// (N.L under kTermCos) and where the drawn normal bends away from the flat triangle under it, hits on the object itself are
// passed out to kTermReach (scaled by both): the game's own N.L falloff shades the edge instead. Flat walls (drawn normal =
// triangle normal) and lamps well in front of a surface are unchanged.
static const float kTermCos = 0.3f;
static const float kTermReach = 0.75f;
static bool g_termFix = true;

// 0.5.179: the object the lamp shadow ray starts inside: a camera ray searched only around the depth distance (no plain
// glass) that hits an object clearly in front of the depth point. A coarse distance shell the game doesn't draw up
// close (RT08: a 16 m shell 9-20 cm in front of a wall panel, swapping detail levels) blocked a spotlight from the
// panel 0.55 m out, just past the self-gap, in one of its versions: the panel flashed lit. 0xFFFFFFFF = none.
uint PixelShell(float3 posRel)
{
    const float d = length(posRel);
    const float tol = max(0.15f, d * 0.05f);
    RayDesc cr;
    cr.Origin = PerSceneRows[0].xyz;
    cr.Direction = posRel / max(d, 1e-4f);
    cr.TMin = max(d - tol, 0.0f);
    cr.TMax = d;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
    cq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x01u, cr);
    uint c = 0;
    while (cq.Proceed())
    {
        if (cq.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
        {
            if (++c > 64) cq.Abort();
            else if (cq.CandidateInstanceContributionToHitGroupIndex() != 1u) cq.CommitNonOpaqueTriangleHit();
        }
    }
    return cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && cq.CommittedRayT() < d - (0.02f + d * 0.002f)
               ? cq.CommittedInstanceID() : 0xFFFFFFFFu;
}

// 0.5.80: selfInst = the object drawn at the pixel (0xFFFFFFFE = not looked up yet; found lazily with a camera ray, only
// when a hit lands inside the self-gap). A hit inside the gap on that same object is passed too, whatever way it faces:
// a poster 10 m away had its lamps blocked at 0.13 m by its own frame (Ryujin lobby probe), which isn't parallel to it.
// 0.5.232: RAY_FLAG_CULL_NON_OPAQUE while the on-screen lamp pass traces (alpha-tested surfaces and characters are covered
// by LampAlphaBlocked there, aimed at the lamp centre: hard shadows for grates and fences along the whole way).
static uint g_lampRayFlags = RAY_FLAG_NONE;
// 0.6.52: the lamp's own fixture. A New Atlantis single-arm light pole (instances 26951 + 26941, ~8 m across) blocked its spot
// lamp 1.65-2.0 m from it, both in the opaque shadow ray and in the near-lamp stretch (owner probes 23:16-23:21 and 20:18),
// past 0.6.47's near-offset cutoff: a dark rectangle on the ground next to the pole that the game doesn't draw. A blocker within
// kFixtureReach of the lamp is the lamp's fixture when the lamp lies inside that object's own bounding box (the TLAS transform is
// rotation x k, so object space is the -1..1 cube) and the object is small (half extent up to kFixtureMaxHalf): a pole or a
// lamp post, not a building or a room shell. Set g_shadowLampDist (the lamp's distance along the ray) before LampShadowHit.
static const float kFixtureReach = 2.5f;
static const float kFixtureMaxHalf = 12.0f;  // 0.6.54: 6 -> 12 (a tall pole with its origin at the base has k = its height)
static float g_shadowLampDist = -1.0f;
// 0.6.54 probe: the blocker's half size k and the lamp's position in its object space (-1..1 = inside).
float4 FixtureInfo(float3x4 o2w, float3 lampW)
{
    const float3 c0 = float3(o2w[0][0], o2w[1][0], o2w[2][0]);
    const float3 c1 = float3(o2w[0][1], o2w[1][1], o2w[2][1]);
    const float3 c2 = float3(o2w[0][2], o2w[1][2], o2w[2][2]);
    const float k2 = max(dot(c0, c0), 1e-8f);
    const float3 d = lampW - float3(o2w[0][3], o2w[1][3], o2w[2][3]);
    return float4(sqrt(k2), float3(dot(c0, d), dot(c1, d), dot(c2, d)) / k2);
}
static float3x4 g_shadowHitXf = (float3x4)0;  // 0.6.54 probe: the transform and hit group of LampShadowHit's blocker
static uint g_shadowHitGroup = 0u;
bool LampInFixture(float3x4 o2w, float3 lampW)
{
    const float3 c0 = float3(o2w[0][0], o2w[1][0], o2w[2][0]);
    const float3 c1 = float3(o2w[0][1], o2w[1][1], o2w[2][1]);
    const float3 c2 = float3(o2w[0][2], o2w[1][2], o2w[2][2]);
    const float k2 = dot(c0, c0);
    const float k = sqrt(k2);
    if (!(k > 0.01f) || k > kFixtureMaxHalf)
        return false;
    const float3 d = lampW - float3(o2w[0][3], o2w[1][3], o2w[2][3]);
    const float3 obj = float3(dot(c0, d), dot(c1, d), dot(c2, d)) / k2;
    return all(abs(obj) <= 1.0f + 0.3f / k);
}
// 0.6.59: box lamps (type 1: parallel light inside a box) and the structure around them. A greenhouse's main light is a
// box lamp above its roof, and the 32 m roof object blocked every ray to it (floor probes 22:36: blocked at 7.95 m, the
// lamp inside that object's own bounds), leaving the room far darker than the game draws it. A blocker whose bounds
// contain the point where the ray reaches the lamp's start plane is the housing or roof the light shines through.
bool BoxLampShell(float3x4 o2w, float3 endW)
{
    const float4 info = FixtureInfo(o2w, endW);
    return info.x > 0.01f && all(abs(info.yzw) <= 1.0f);
}
// 0.29.0: lamp test views (Ctrl+Numpad 6), DlCull and DlShade Flags bits 16-17: 1 = no lamp shadows, 2 = no lamp light
// added, 3 = tiles holding more lamps than they can keep tinted red. Only DlShade sets this; other passes leave it false.
static bool g_dlNoShadow = false;
// 0.41.9: the flashlight sits at the camera, so whatever the screen shows we can see past can't be in its beam. Our
// scene holds rocks the game never draws (cave pieces seen from their open side, leftovers), and they put random shadows
// in the beam (owner, Deep Cave: flashlight blocked at 5-7 m by a 28 m rock the screen looks straight through).
static bool g_camLight = false;  // the shadow ray being traced is for the lamp at the camera
static uint g_camPast = 0u;      // 0.42.2 probe: hits that ray went through because the screen sees past them
bool CameraSeesPast(float3 q)    // q: camera-relative
{
    const float3 A = PerSceneRows[13].xyz, B = PerSceneRows[14].xyz, C = (PerSceneRows[15] + PerSceneRows[16]).xyz;
    const float det = dot(A, cross(B, C));
    if (!(abs(det) > 1e-20f))
        return false;
    const float a = dot(q, cross(B, C)) / det, b = dot(A, cross(q, C)) / det, c = dot(A, cross(B, q)) / det;
    if (!(c * (PerSceneRows[15].w + PerSceneRows[16].w) > 0.0f))
        return false;  // behind the camera
    const float2 ndc = float2(a, b) / c;
    if (!all(abs(ndc) < 1.0f))
        return false;  // off screen: can't tell
    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    const float depth = GDepth[min(uint2(float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f) * float2(gs)), gs - 1)];
    if (depth <= 0.0f)
        return false;
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(depth) * PerSceneRows[15] + PerSceneRows[16];
    return length(h.xyz / h.w) > length(q) * 1.03f + 0.15f;
}

float LampShadowHit(float3 origin, float3 dir, float range, float viewDist, float3 surfN, float3 posRel, inout uint selfInst,
                    out uint hitInst)
{
    hitInst = 0xFFFFFFFFu;
    if (g_dlNoShadow)
        return -1.0f;
    uint shellInst = 0xFFFFFFFEu;  // 0.5.179: found lazily, on the first back-face hit
    const float selfGap = 0.1f + viewDist * 0.02f;
    const float ndl = dot(dir, surfN);  // 0.6.5: shadow terminator
    float termReach = -1.0f;             // found lazily, on the first hit past the self-gap that could be the object itself
    RayDesc sray;
    sray.Origin = origin;
    sray.Direction = dir;
    sray.TMin = 0.0f;
    sray.TMax = range;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> sq;
    // 0.5.82: up to 8 tries (was 3): a poster is several layers of one object (cover, frame, backing), and after two
    // skips the third self-hit still counted as a shadow (probe: blocked at 0.20 m by the poster itself, 13 m away).
    // 0.5.173: the first trace accepts any hit, not the nearest; after the first self-hit to pass, the ray is traced again
    // from the start for the nearest hit (as the sun's TraceSun), so nothing between the start and that hit is skipped.
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> nq;
    bool nearest = false;
    // 0.42.2: a hit the screen sees past doesn't use one of the 8 tries. It did, and a stack of unseen cave rocks used them
    // all up, the last one then counting as a shadow. `steps` keeps the loop bounded; running out of steps means lit.
    [loop] for (uint steps = 0, tries = 0; steps < 40 && tries < 8; ++steps)
    {
        bool hit, front;
        float t;
        uint prim, group;  // 0.5.186: + hit group
        float3x4 o2w;
        if (nearest)
        {
            nq.TraceRayInline(Scene, g_lampRayFlags, kSolidMask, sray);
            PROCEED_ALPHA(nq)
            hit = nq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
            if (!hit)
                return -1.0f;  // 0.48.11 (audit S4): the reads below are only defined for a triangle hit
            t = nq.CommittedRayT();
            hitInst = nq.CommittedInstanceID();
            front = nq.CommittedTriangleFrontFace();
            group = nq.CommittedInstanceContributionToHitGroupIndex();
            prim = nq.CommittedPrimitiveIndex();
            o2w = nq.CommittedObjectToWorld3x4();
        }
        else
        {
            sq.TraceRayInline(Scene, g_lampRayFlags, kSolidMask, sray);
            PROCEED_ALPHA(sq)
            hit = sq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
            if (!hit)
                return -1.0f;  // 0.48.11 (audit S4): the reads below are only defined for a triangle hit
            t = sq.CommittedRayT();
            hitInst = sq.CommittedInstanceID();
            front = sq.CommittedTriangleFrontFace();
            group = sq.CommittedInstanceContributionToHitGroupIndex();
            prim = sq.CommittedPrimitiveIndex();
            o2w = sq.CommittedObjectToWorld3x4();
        }
        // 0.5.186: a back face of a giant block or a ground tile (hit group 3) never blocks lamp light, as for the sun.
        // 0.5.188: nor does its front face. Lamps are local, and these coarse stand-ins sit up to a metre off what the game
        // draws. Cydonia probes: a >150 m stand-in (instance 142625, family 6) ran 0.17-0.40 m above a floor and blocked a
        // spotlight there: a long curved shadow line.
        bool skip = t <= kLampCoverGap || group == 3u || (group == 2u && g_charCasters == 3u) || (group == 2u && g_partSelf != 0xFFFFFFFEu && !CharPastGap(hitInst, t)) || (!front && t < selfGap && !(group == 2u && g_partSelf != 0xFFFFFFFEu && hitInst != g_partSelf));
        if (!skip && g_camLight && CameraSeesPast(origin + dir * t - PerSceneRows[0].xyz))  // 0.41.9
        {
            ++g_camPast;
            if (nearest)
                sray.TMin = t + 0.05f;
            nearest = true;  // the first trace takes any hit: go on from the start with the nearest
            if (sray.TMin >= range)
                return -1.0f;
            continue;
        }
        if (!skip && group == 0u && g_shadowLampDist > 0.0f && g_shadowLampDist - t < kFixtureReach)  // 0.6.52: the lamp's fixture
            skip = LampInFixture(o2w, origin + dir * g_shadowLampDist);
        if (!skip && group == 0u && g_shadowLampDist >= 1.0e8f)  // 0.6.59: box lamp (DlAtten's marker distance)
            skip = BoxLampShell(o2w, origin + dir * range);
        // 0.5.243: and only if the hit lies (nearly) in the shaded surface's own plane: a duplicate of the surface is within a
        // few cm of it, while a chair's foot plate, parallel to the floor but standing on it, is not the floor.
        if (!skip && t < selfGap && abs(t * dot(dir, surfN)) < 0.01f + viewDist * 0.006f)
            skip = abs(dot(GeometricNormal(hitInst, prim, o2w, dir), surfN)) > 0.8f;
        if (!skip && t < selfGap)
        {
            if (selfInst == 0xFFFFFFFEu)
                selfInst = PixelInstance(posRel);
            skip = hitInst == selfInst;
        }
        else if (!skip && g_termFix && ndl < kTermCos && t < kTermReach)  // 0.6.5: shadow terminator
        {
            if (termReach < 0.0f)
            {
                float3 facetN;
                const uint fi = PixelFacet(posRel, facetN);
                if (selfInst == 0xFFFFFFFEu)
                    selfInst = fi;
                const float bend = 1.0f - saturate(dot(surfN, facetN));
                termReach = kTermReach * saturate(bend * 30.0f) * saturate(1.0f - ndl / kTermCos);
            }
            skip = t < termReach && hitInst == selfInst;
        }
        if (!skip && !front)
        {
            if (shellInst == 0xFFFFFFFEu)
                shellInst = PixelShell(posRel);  // 0.5.179
            skip = hitInst == shellInst;
        }
        if (!skip || tries == 7)
        {
            g_shadowHitXf = o2w;  // 0.6.54 probe (unused elsewhere, so the compiler drops it)
            g_shadowHitGroup = group;
            return t;
        }
        ++tries;
        if (!nearest)
        {
            nearest = true;  // same ray again, nearest hit first
            continue;
        }
        sray.TMin = t + 0.02f;
        if (sray.TMin >= range)
            return -1.0f;
    }
    return -1.0f;
}

// 0.5.47: GI probe (Numpad .): 15 GI rays from the centre surface, traced as GiTrace does. At dl: 'GIRY', raw N.V (the
// G-buffer normal against the direction to the camera; < 0 = facing away), view distance, flipped (1/0); then per ray
// (16 B): hit t (-1 = miss), front face | hit group << 1 | skipped self-hits << 4, instance, dot(direction, normal).
void DumpGiRays(uint dl, float3 posRel, float3 nRaw, float viewDist)
{
    const float3 toCam = -posRel / max(viewDist, 1e-4f);
    const float nv = dot(nRaw, toCam);
    const bool flip = nv < -0.25f;
    const float3 n = flip ? -nRaw : nRaw;
    Rad.Store4(dl, uint4(0x59524947u, asuint(nv), asuint(viewDist), flip ? 1u : 0u));
    const float3 up = abs(n.z) < 0.999f ? float3(0, 0, 1) : float3(1, 0, 0);
    const float3 tx = normalize(cross(up, n));
    const float3 ty = cross(n, tx);
    const float selfGap = 0.1f + viewDist * 0.02f;
    uint selfInst = 0xFFFFFFFFu;  // 0.5.48: as GiTrace finds it
    {
        RayDesc cr;
        cr.Origin = PerSceneRows[0].xyz;
        cr.Direction = posRel / max(viewDist, 1e-4f);
        cr.TMin = max(0.05f, viewDist - 0.5f);
        cr.TMax = viewDist + 0.3f;
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
        cq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, cr);
        cq.Proceed();
        if (cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
            selfInst = cq.CommittedInstanceID();
    }
    [loop] for (uint i = 0; i < 15; ++i)
    {
        const float2 u = frac(float2(0.5f, 0.5f) + float(i) * float2(0.6180340f, 0.7548777f));
        const float r = sqrt(u.x), phi = 2.0f * 3.14159265f * u.y;
        const float3 dir = normalize(tx * (r * cos(phi)) + ty * (r * sin(phi)) + n * sqrt(max(1.0f - u.x, 0.0f)));
        RayDesc ray;
        ray.Origin = PerSceneRows[0].xyz + posRel + n * (0.05f + viewDist * 0.002f);
        ray.Direction = dir;
        ray.TMin = 0.0f;
        ray.TMax = 100.0f;
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
        uint skipped = 0;
        [loop] for (uint tries = 0; tries < 4; ++tries)
        {
            rq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, ray);
            PROCEED_ALPHA_NOPLAYER(rq)
            if (tries < 3 && rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT &&
                ((rq.CommittedRayT() < selfGap && (!rq.CommittedTriangleFrontFace() || rq.CommittedInstanceID() == selfInst)) ||
                 (!rq.CommittedTriangleFrontFace() && GiPassesBackFace(rq.CommittedInstanceID(), rq.CommittedInstanceContributionToHitGroupIndex())) ||
                 (rq.CommittedInstanceContributionToHitGroupIndex() == 3u && rq.CommittedRayT() < 1.5f)))  // 0.5.188: near stand-in hits
            {
                ray.TMin = rq.CommittedRayT() + 0.01f;
                ++skipped;
                continue;
            }
            break;
        }
        const bool hit = rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
        Rad.Store4(dl + 16 + i * 16, uint4(asuint(hit ? rq.CommittedRayT() : -1.0f),
            hit ? ((rq.CommittedTriangleFrontFace() ? 1u : 0u) | (rq.CommittedInstanceContributionToHitGroupIndex() << 1) | (skipped << 4)) : (skipped << 4),
            hit ? rq.CommittedInstanceID() : 0xFFFFFFFFu, asuint(dot(dir, nRaw))));
    }
}

uint3 TriangleIndices(uint meshB, uint prim)
{
    const uint firstIndex = Meshes.Load(meshB + 36);
    return uint3(LoadU16(IndexPool, (firstIndex + prim * 3) * 2), LoadU16(IndexPool, (firstIndex + prim * 3 + 1) * 2),
                 LoadU16(IndexPool, (firstIndex + prim * 3 + 2) * 2));
}

float3 LoadPosition(ByteAddressBuffer vb, uint base, uint i)
{
    const uint a = base + i * 6;
    const uint x = LoadU16(vb, a), y = LoadU16(vb, a + 2), z = LoadU16(vb, a + 4);
    return float3(int(x << 16) >> 16, int(y << 16) >> 16, int(z << 16) >> 16);
}

float3 SunDirectionWorld()
{
    const float3 f = normalize(PerSceneRows[16].xyz);
    const float3 r = normalize(PerSceneRows[13].xyz - dot(PerSceneRows[13].xyz, f) * f);
    const float3 u = cross(r, f);
    const float3 v = ContactRows[5].xyz;
    return normalize(r * v.x + u * v.y + f * v.z);
}

// Albedo at a hit, the G-buffer shader's way (StandardMaterial PSO 12209): texture set (material +116) entry +0,
// UV set from material +112 bit 0, UV = uv * half2(+168) + half2(+172), times the per-instance tint.
// 0.2.32: texture level from a ray cone (Akenine-Moller et al. 2019): footprint width at the hit times the triangle's
// texel density (texels per world unit, from its UV area x texture size over its world area).
// 0.3.6: also returns the material's own light (emission, scene units = radiance) for family-0 materials. Emission block
// of CommonMaterialEntry (decoded from Neon F8 dumps): +0 luminous emittance (float), +4 exposure offset (EV), +8 max
// offset, +16 flags (0 = no emission), +28 tint (RGB = bytes 2,1,0). Emissive texture = texture set +24.
float3 HitAlbedo(uint instance, uint meshB, uint3 idx, float2 bary, float coneWidth, float worldArea, float invExposure,
                 out float3 emission)
{
    emission = 0.0f;
    const uint bucket = Lods.Load(instance * 80);  // 0.5.218: entry 0 again (see LoadAlphaMaterial)
    const uint material = (bucket >> 13) & 0x7FFFu, type = bucket & 0x1Fu;
    float3 albedo = (type == 3) ? float3(0.25f, 0.32f, 0.18f) : float3(0.5f, 0.5f, 0.5f);  // no material: grey / foliage green
    if (type == 0 && material < MaterialCount)
    {
        const uint b = material * 288;
        const uint texSet = Materials.Load(b + 116);
        const uint tex = TextureSets.Load(texSet * 40);
        const uint uvHandle = Meshes.Load(meshB + ((Materials.Load(b + 112) & 1u) ? 8 : 4));
        if (tex != 0 && tex < kMaxHeapIndex && (uvHandle & 0x3FFFu) >= 8)  // 0.3.7: bounds
        {
            ByteAddressBuffer uvBuf = ResourceDescriptorHeap[NonUniformResourceIndex(kBindlessBase + (uvHandle & 0x3FFFu))];
            const uint uvBase = (uvHandle >> 6) & 0xFFFF00u;
            const float w[3] = { 1.0f - bary.x - bary.y, bary.x, bary.y };
            float2 uv = 0, tuv[3];
            [unroll] for (uint j = 0; j < 3; ++j)
            {
                const uint h = uvBuf.Load(uvBase + idx[j] * 4);
                tuv[j] = float2(f16tof32(h), f16tof32(h >> 16));
                uv += w[j] * tuv[j];
            }
            const uint sc = Materials.Load(b + 168), of = Materials.Load(b + 172);
            const float2 scale = float2(f16tof32(sc >> 16), f16tof32(sc));
            uv = uv * scale + float2(f16tof32(of >> 16), f16tof32(of));
            Texture2D<float4> albedoTex = ResourceDescriptorHeap[NonUniformResourceIndex(tex)];
            uint tw, th, levels;
            albedoTex.GetDimensions(0, tw, th, levels);
            const float2 e1 = (tuv[1] - tuv[0]) * scale, e2 = (tuv[2] - tuv[0]) * scale;
            const float texelArea = abs(e1.x * e2.y - e1.y * e2.x) * float(tw) * float(th);
            float mip = 0.0f;
            if (worldArea > 1e-12f && texelArea > 0.0f)
                mip = log2(max(coneWidth * sqrt(texelArea / worldArea), 1e-6f));
            albedo = albedoTex.SampleLevel(LinearWrap, uv, clamp(mip, 0.0f, float(levels) - 1.0f)).rgb;
            const float emScale = f16tof32(LocalShadowMax >> 16);
            if (emScale > 0.0f && Materials.Load(b + 16) != 0u)
            {
                const uint tw2 = Materials.Load(b + 28);
                const float3 tint = float3((tw2 >> 16) & 0xFFu, (tw2 >> 8) & 0xFFu, tw2 & 0xFFu) / 255.0f;
                const uint emTex = TextureSets.Load(texSet * 40 + 24);
                float3 em = 1.0f.xxx;
                if (emTex >= 32u && emTex < kMaxHeapIndex)  // small indices are the engine's default (placeholder) textures
                {
                    Texture2D<float4> emT = ResourceDescriptorHeap[NonUniformResourceIndex(emTex)];
                    em = emT.SampleLevel(LinearWrap, uv, clamp(mip, 0.0f, float(levels) - 1.0f)).rgb;
                }
                const float lum = asfloat(Materials.Load(b + 0)), ev = asfloat(Materials.Load(b + 4));
                const float strength = (LocalShadowMax & 0x100u)
                    ? max(lum, 0.0f) * 0.0795775f                             // 0.5.122: luminous emittance / 4 pi (radiance; a probe:
                                                                               // lum 95.5 -> 7.6, the game showed 7.75)
                    : exp2(clamp(ev, -16.0f, 16.0f)) * invExposure;            // adaptive: fixed brightness on screen
                emission = tint * em * strength * emScale;
                if (!all(isfinite(emission))) emission = 0.0f;
            }
        }
    }
    const uint tint = Tints.Load((Instances.Load(instance * 96 + 12) & 0xFFFFu) * 32);
    return albedo * float3((tint >> 16) & 0xFFu, (tint >> 8) & 0xFFu, tint & 0xFFu) / 255.0f;
}

// Positive floats only (debug colours): float -> half bits -> drop low mantissa bits.
uint PackR11G11B10(float3 c)
{
    c = clamp(c, 0.0f, 65000.0f);
    const uint r = (f32tof16(c.r) >> 4) & 0x7FFu;
    const uint g = (f32tof16(c.g) >> 4) & 0x7FFu;
    const uint b = (f32tof16(c.b) >> 5) & 0x3FFu;
    return r | (g << 11) | (b << 22);
}

float3 HashColour(uint v)
{
    v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; v ^= v >> 16;
    return float3(v & 0xFFu, (v >> 8) & 0xFFu, (v >> 16) & 0xFFu) / 255.0f * 0.8f + 0.2f;
}

// Indirect#0's decode: v = xy*4-2, f = dot(v,v)/4, n = (v*sqrt(1-f), -(1-dot(v,v)/2)) in view space.
float3 DecodeNormalWorld(float2 xy)
{
    const float2 v = xy * 4.0f - 2.0f;
    const float d = dot(v, v);
    float3 n = float3(v * sqrt(max(1.0f - d * 0.25f, 0.0f)), -(1.0f - d * 0.5f));
    n = normalize(n);
    return normalize(n.x * PerSceneRows[17].xyz + n.y * PerSceneRows[18].xyz + n.z * PerSceneRows[19].xyz);
}

float3 UnpackR11G11B10(uint v)
{
    return float3(f16tof32((v & 0x7FFu) << 4), f16tof32(((v >> 11) & 0x7FFu) << 4), f16tof32(((v >> 22) & 0x3FFu) << 5));
}

// 0.2.32: angle one screen pixel covers. PerScene row 27.y = tan(vertical half FOV) (row 26.x = horizontal).
float PixelAngle()
{
    return 2.0f * PerSceneRows[27].y / float(Size.y);
}

// Indirect#0's exposure: row 311.y if set, else row 311.z / max(1.2 * row 311.x, eps); clamped to row 312 (.y, .z).
float Exposure()
{
    const float4 a = PerSceneRows[311], b = PerSceneRows[312];
    const float e = (a.y > 1e-10f) ? a.y : a.z / max(a.x * 1.2f, 1e-4f);
    return clamp(e, b.y, b.z);
}

// Radiance leaving a mirror-ray hit, toward the ray origin. `ambient` is the light that isn't the sun.
// `cone` = (width at the ray origin, spread angle): the ray's footprint for texture filtering (0.2.32).
// 0.4.4: pow(0, 0) is NaN on the GPU (exp2(log2(0) * 0)). The game's face lights are spots with a 0 cone exponent:
// every pixel outside their cone went NaN, and NaN turns a pixel black (16x16 black squares around heads).
float SafePow(float x, float y)
{
    return (x <= 0.0f) ? (y <= 0.0f ? 1.0f : 0.0f) : pow(x, y);
}

// 0.5.223: moved up from the RT lamp pass so reflection / GI hits use the same lamp maths.
// Decodes light i (camera-space record) into: position (camera space), axis, falloff parameters. Returns false if the
// record isn't a plausible light.
struct DlLight
{
    float3 pos, axis, colour;
    float  k, nearOff, pHi, pLo, r4x, r4y, coneEnd;
    bool   noInvSq;
    uint   channels;  // 0.4.4: row 0.y, light-channel mask (ANDed with the pixel's G-buffer type word bits 4..7)
    bool   gameShadow;  // 0.5.38: row 0.x bit 20 = the game casts shadows from this lamp (has shadow data in cb0)
    bool   placed;      // 0.6.75: row 0.x bits 29-30 both set = a lamp placed in the level (0x68.., 0x6a.., 0x61..). Shot,
                        // impact and robot lights (0x0c03....) and the flashlight (0x0c71....) have them clear.
};

static bool g_dlProbeAll = false;  // 0.6.101: the lamp probe lists switched-off lamps too
bool DlLoad(uint i, out DlLight l)
{
    const uint row = i * 8;
    const uint4 r0 = asuint(LightRows[row]);
    const float4 r1 = LightRows[row + 1], r2 = LightRows[row + 2], r3 = LightRows[row + 3], r4 = LightRows[row + 4];
    const uint r5w = asuint(LightRows[row + 5].w);
    l.pos = r2.xyz;
    l.axis = r1.xyz;
    l.nearOff = r1.w;
    l.colour = r3.xyz;
    l.k = asfloat(r0.z);
    l.pHi = f16tof32(r5w >> 16);
    l.pLo = f16tof32(r5w & 0xFFFFu);
    l.r4x = r4.x;
    l.r4y = r4.y;
    l.coneEnd = LightRows[row + 6].w;
    l.noInvSq = (r0.w & 1u) != 0;
    l.channels = r0.y;
    l.gameShadow = ((r0.x >> 20) & 1u) != 0;
    l.placed = (r0.x & 0x60000000u) == 0x60000000u;
    // 0.6.60: firelight flickers (the game holds it steady). A fire's lamps are orange with no blue at all (fireplace probe
    // 22:37: spot (4074, 799, 0) and two points (206, 40, 0)); the warm room lamps around them all have blue. The
    // brightness comes from the CPU clock, so it doesn't speed up or slow down with the frame rate.
    // 0.6.91: blue up to 10% of red (was 2%): the brazier lamps by "The Keep" (owner probes 02:02:29-30) are all green 39%,
    // blue 8.8% of red, so they never flickered; the only other warm lamp in the saved probes has 14% blue. Each fire mixes
    // two independent flicker signals by its own id (row 0.x low 16 bits: the same lamp keeps it while its list index
    // changes), so neighbouring fires no longer pulse in step.
    const uint fire = MaterialCountFire >> 24, fire2 = (MaterialCountFire >> 16) & 0xFFu;
    if (fire != 0u && l.colour.r > 0.0f && l.colour.b <= 0.10f * l.colour.r && l.colour.g >= 0.1f * l.colour.r &&
        l.colour.g <= 0.45f * l.colour.r)
    {
        uint fh = (r0.x & 0xFFFFu) * 0x9E3779B1u;
        fh ^= fh >> 15;
        fh *= 0x85EBCA77u;
        fh ^= fh >> 13;
        const float mixW = float(fh & 0xFFu) * (1.0f / 255.0f);
        l.colour *= lerp(float(fire), float(fire2 != 0u ? fire2 : fire), mixW) / 64.0f;
    }
    // 0.6.99: test switch: leave out the fill lamps (level-placed lamps the game does not shadow). The first-person
    // flashlight (a spot at the camera) always stays.
    // 0.6.100: spot lamps can stay: wall and ceiling fixtures with a visible cone are unshadowed "fill" too (owner,
    // 0.6.99: the planter wall lamps went out with the switch).
    // 0.6.101: this is the default now (owner). With spot lamps kept, fire-coloured lamps stay too (the same test as
    // the flicker above), so fireplaces and braziers don't go out.
    const bool fireColour = l.colour.r > 0.0f && l.colour.b <= 0.10f * l.colour.r && l.colour.g >= 0.1f * l.colour.r &&
                            l.colour.g <= 0.45f * l.colour.r;
    if (!g_dlProbeAll && FeatNoFillLamps && l.placed && !l.gameShadow && !(dot(l.pos, l.pos) < 1.44f && l.axis.z > 0.8f) &&
        !(FeatKeepSpotFill && (fireColour || (i >= LightCounts.Load(16) && i < LightCounts.Load(20)))))
        return false;
    return l.k >= 0.0f && l.k < 1.0e8f && all(l.colour >= 0.0f) && max(l.colour.r, max(l.colour.g, l.colour.b)) < 1.0e6f &&
           all(isfinite(l.pos));
}

// Irradiance-scale attenuation and direction (camera space) of light `l` of `type` at camera-space point P, as the game
// computes it. range = shadow-ray length.
// 0.5.229: where the 0.5.42 "last 30%" skip ends: the 0.5.39 stop short of the fixture (near offset + 0.1, at least 0.3 m).
// Between range and this, only alpha-tested surfaces (grates, fences, leaves) block (LampTailBlocked).
static float g_dlTailEnd = 0.0f;
static float g_dlLampDist = 1.0e9f;  // 0.5.278: the lamp's real distance from P (DlAtten; the shadow ray stops short of it)
static float FlashlightFade = 1.5f;  // 0.5.248: fade exponent for spots without distance falloff (the flashlight); 0 = off
static float FlashlightScale = 0.3f;  // 0.5.248: their brightness (owner's RT on/off shots: RT drew a saturated white disc,
                                      // the game a dim soft beam; it dims it with the projected pattern we don't apply)
// 0.5.247: the flashlight / helmet lamp: a spot lamp at the camera (within 1.2 m; lamp records are camera-relative) that
// points the way the camera looks. The game doesn't shadow it, so RT lamps passed it through walls and objects; it now
// gets shadow rays like the lamps the game shadows.
bool IsCameraLamp(uint type, float3 pos, float3 axis)
{
    return type == 2u && dot(pos, pos) < 1.44f && axis.z > 0.8f;
}
// 0.42.3: the player's own flashlight at twice that (owner: "barely does anything"); other such spots stay at 0.3.
static const float kCameraLampScale = 0.6f;
static const float3 kFlashlightOffset = float3(0.22f, -0.18f, 0.0f);  // 0.5.249: right, down (metres, camera space)
// 0.40.1: the lights inside helmets (spots 5-15 cm from the face: probe on 0.40.0, three of them) drew faces glowing with
// RT lamps on (owner's RT on/off shots; Numpad 2 fixed it). The game draws them far dimmer. 0.40.2: picked out by the
// light, not the surface (0.40.1 looked for skin / hair G-buffer types; the face is type 3 and was never dimmed): a spot
// that only reaches about 25 cm (k >= 16; these: 30.9 and 69.4) and was not placed in the level (helmet, suit, effects).
static const float kTinyLampK = 16.0f;
static const float kTinyLampScale = 0.5f;  // 0.41.1: 0.15 -> 0.1 (owner: a little less); 0.110.2: 0.3 (owner: helmets need brighter lights); 0.110.8: 0.5 (a little brighter)
float DlAtten(uint type, DlLight l, float3 P, out float3 L, out float range)
{
    g_dlTailEnd = 0.0f;
    g_dlLampDist = 1.0e9f;  // 0.5.278: box lamps (sun-like, no position along the ray)
    // 0.5.249: the first-person flashlight shines from the shoulder, not from the eye. At the camera (it sits ~0.15 m in front
    // of it) every shadow it casts falls straight behind its object, where the object hides it: RT shadows were there but
    // never visible (owner: "it does not cast shadows from things"). Camera space: x right, y up, z forward.
    const bool cameraLamp = IsCameraLamp(type, l.pos, l.axis);  // before the move
    if (cameraLamp)
        l.pos += kFlashlightOffset;
    const float3 d = l.pos - P;
    const float dist2 = dot(d, d);
    float att;
    if (type == 1)
    {
        const float along = dot(-d, l.axis);
        const float a = saturate((along - l.nearOff) * 2.0f);
        const float fall = saturate(1.0f - SafePow(max(l.k * along * along, 0.0f), l.pHi));
        const float rad = length(cross(l.axis, -d));
        const float t = saturate((rad - l.r4y) / (l.r4x - l.r4y));
        const float radial = SafePow(max(t * t * (3.0f - 2.0f * t), 0.0f), l.pLo);
        att = (l.noInvSq ? 1.0f : 1.0f / (along * along + 1.0f)) * (3.0f - 2.0f * a) * (a * fall) * (a * fall) * radial;
        L = -l.axis;
        range = max(along - l.nearOff, 0.1f);  // 0.6.59 (was 2000 m): nothing behind the box's start plane shadows it
        g_dlTailEnd = range;  // 0.5.232
    }
    else
    {
        const float dist = sqrt(dist2);
        L = d / max(dist, 1e-4f);
        const float fall = saturate(1.0f - SafePow(max(l.k * dist2, 0.0f), l.pHi));
        att = (l.noInvSq ? 1.0f : 1.0f / (dist2 + 1.0f)) * fall * fall;
        if (type == 2)
        {
            const float along = dot(-d, l.axis);
            const float a = saturate((along - l.nearOff) * 2.0f);
            const float cosA = saturate(dot(-L, l.axis));
            float cone = saturate(SafePow(saturate((cosA - l.r4y) / max(l.coneEnd - l.r4y, 1e-4f)), l.pLo));
            if (!l.placed && l.k >= kTinyLampK)
                att *= kTinyLampScale;  // 0.40.2
            // 0.5.248: the flashlight (a spot without distance falloff, noInvSq: probe 21:14, flags 0xc710000, cone 25 deg with
            // full strength out to 16.5 deg, exponent 0.33) drew a flat, hard-edged bright disc: the game softens it with a
            // projected pattern we don't apply. Such spots fade smoothly from the centre to the cone's edge instead.
            if (l.noInvSq && FlashlightFade > 0.0f)
            {
                const float tt = saturate((cosA - l.r4y) / max(1.0f - l.r4y, 1e-4f));
                // 0.5.257: multiplied into the game's cone instead of replacing it. Replacing it spread a red lamp of the same
                // kind (narrow inner cone, wide outer cone: a laser dot or a beacon) over its whole outer cone, which turned
                // glossy and metal surfaces red (probe 21:58: the flashlight's own terms neutral, +1.7 red from another lamp).
                cone *= lerp(1.0f, pow(tt * tt * (3.0f - 2.0f * tt), FlashlightFade), saturate(FlashlightFade));
                cone *= cameraLamp ? kCameraLampScale : FlashlightScale;
            }
            att *= (3.0f - 2.0f * a) * a * a * cone;
        }
        // 0.5.39: stop the shadow ray short of the lamp by its near offset (the game's shadows start there too), and by at
        // least 30 cm. Lamps sit inside their fixtures (strip lights above Jemison's posters): stopping 10 cm short, the
        // ray hit the lamp's own housing and the posters it lights went dark.
        // 0.5.42: and nothing in the last 30% of the way to the lamp. The 0.5.41 probe at a Jemison poster: its main lamp
        // (game-shadowed) was blocked by trim 1.8 m from the lamp, 25% of the way, while the game lit the poster. Shadow maps
        // lose such near-light occluders (near plane, bias, resolution); occluders nearer the surface still shadow.
        range = dist - max(max(0.3f, l.nearOff + 0.1f), 0.3f * dist);
        // 0.6.47: the near-lamp stretch stops at 1.3 x the near offset + 0.1 m (was near offset + 0.1). The New Atlantis T-pole
        // lamps are spots ~1 m above the arms with a 0.97 m near offset: the 0.6.46 probe found the arm (instance 27645) at 1.05 m
        // from the lamp, just past the old end (1.07 m), throwing a dark rectangle at both sides of every pole. The game's own
        // shadows start at the near offset and don't show the arm. Lamps with a small near offset (grates 0.4 m under a ceiling
        // lamp) are unchanged.
        g_dlTailEnd = dist - max(0.3f, l.nearOff * 1.3f + 0.1f);  // 0.5.229
        g_dlLampDist = dist;  // 0.5.278
    }
    return att;
}

// 0.5.229: the stretch of a lamp shadow ray the 0.5.42 rule skips (the last 30% to the lamp), traced for alpha-tested
// surfaces only (RAY_FLAG_CULL_OPAQUE). A grate ceiling just under its lamps (Va'ruun'kai interior probes, 21:19): the game
// throws the grid's shadow across the walls, but the grate was in the skipped stretch, so RT lamps lit the walls evenly.
// Solid trim near a fixture (the reason for the rule: shadow maps lose it) still doesn't block.
// 0.5.246: is the pixel a character (the camera ray, searched just around the depth, hits a character copy)? Only then do
// lamp shadow rays skip characters within kCharSelfGap: for the floor next to a shoe, that skip cut the shoe's lamp shadow
// away (owner probes 20:58: the copy sits exactly on the drawn foot, but the gap's lamp rays "reach the lamp").
bool PixelOnCharacter(float3 posRel)
{
    const float d = length(posRel);
    RayDesc cr;
    cr.Origin = PerSceneRows[0].xyz;
    cr.Direction = posRel / max(d, 1e-4f);
    cr.TMin = max(d - (0.08f + d * 0.02f), 0.0f);
    cr.TMax = d + 0.05f + d * 0.01f;
    RayQuery<RAY_FLAG_CULL_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
    cq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, cr);
    uint c = 0;
    while (cq.Proceed())
    {
        if (cq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE || cq.CandidateInstanceContributionToHitGroupIndex() != 2u)
            continue;
        if (++c > 8) { cq.Abort(); break; }
        cq.CommitNonOpaqueTriangleHit();
        cq.Abort();
    }
    return cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

static const float kCharOwnLightGap = 1.5f;  // 0.5.277: m from the lamp (0.5.278: from the lamp itself, not the ray's end)
static const float kCharCamLampDist = 2.0f;  // 0.5.278: lamps this close to the camera (muzzle flash, gun lights) skip characters
static const float kPlayerBodyGap = 1.2f;  // 0.5.283: m around the camera (or the flashlight) where characters never block lamps
// 0.5.278: set by the caller before LampTailBlocked: the lamp's real distance along the ray (< 0: use the ray's end) and its
// distance from the camera. Read back after it: the hit group of the blocker, and a character skipped by the own-light rules.
static float g_tailLampDist = -1.0f;
static float g_tailLampCamDist = 1.0e9f;
static uint  g_tailHitGroup = 0xFFFFFFFFu;
static uint  g_tailOnly = 0u;  // 0.90.3: 0 = every cutout blocker, 1 = all but characters, 2 = characters only
static uint  g_tailCharSkip = 0u;  // 1 = within kCharOwnLightGap of the lamp, 2 = the lamp is at the camera
static uint  g_tailCharSkipInst = 0xFFFFFFFFu;
static float g_tailCharSkipT = -1.0f;
static float3 g_tailObjHit = 0.0f;  // 0.5.279: the blocking hit in the blocker's object space (characters: feet at the origin)
static bool g_lampPixelOnChar = true;  // 0.5.246: set by DlShade per pixel; true keeps the old skip
// 0.6.45: the lamp's own housing. A New Atlantis light pole (T-shaped head, an alpha-tested model, material 1240) has its two
// spot lamps inside the arms: the near-lamp stretch, which looks for alpha-tested surfaces only, hit the arm around each lamp
// and threw a dark rectangle (the arm's shadow) on the ground at both sides of the pole (owner screenshot 22:41; Numpad 2
// removed them, the [lamps] probe said "near-lamp stretch 4.29-5.83 m: BLOCKED by an alpha-tested surface"). A blocker this
// close to the lamp is its housing when a short ray onward from the lamp, away from the pixel, meets the same object: the
// lamp sits inside it. A grate under a ceiling lamp still blocks (the ray past the lamp meets the ceiling, not the grate).
// 0.6.46: 0.6.45 didn't catch it (owner, same pole, rectangles still there; probes still "BLOCKED"). Now up to 2 m from the
// lamp (was 0.75), the onward ray reaches 1.5 m (was 1), and a part placed at the same spot as the blocker counts as the same
// object (the pole is two models at one placement: 34474 and 34467).
static const float kLampFixtureGap = 2.0f;  // m from the lamp
static float3 g_tailBlockerXfT = 0.0f;      // 0.6.46: the blocker's placement (object-to-world translation)
static float3x4 g_tailBlockerXf = (float3x4)0;  // 0.6.52: its whole transform (LampInFixture)
static uint   g_tailFixture = 0u;           // 0.6.46 probe: 0 not tested (too far / none), 1 tested: not its housing, 2 skipped as its housing
static uint   g_tailFirstInst = 0xFFFFFFFFu;
static float  g_tailFirstFromLamp = -1.0f;
bool LampInsideObject(float3 lampPos, float3 dir, uint inst, float3 placeT)
{
    RayDesc r;
    r.Origin = lampPos;
    r.Direction = dir;
    r.TMin = 0.0f;
    r.TMax = 1.5f;
    RayQuery<RAY_FLAG_FORCE_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, r);
    uint c = 0;
    bool found = false;
    while (q.Proceed())
    {
        const float3x4 xf = q.CandidateObjectToWorld3x4();
        const bool same = q.CandidateInstanceID() == inst || all(abs(float3(xf[0][3], xf[1][3], xf[2][3]) - placeT) < 0.05f);
        if (++c > 16 || same)
        {
            found = same;
            q.Abort();
        }
    }
    return found;
}
#ifdef HAIR_SHADOWS
// 0.102.0 (P90, test): hair close to the skin shades it. Only on skin pixels: the ray starts kHairStart off the skin (was 3 cm)
// and another part of the person blocks from kHairGap on (was 4 cm) if it is a cutout or of another material family (hair);
// solid parts keep the old rule, because the head's copy overlaps the neck's.
static const float kHairStart = 0.006f;
static const float kHairGap = 0.004f;
static uint g_hairClose = 0u;  // 0 off, 3 the short soft rays, 4 the normal ray (0.104.2: the sharp mode is gone)
// 0.102.3: soft: a shadow blurs by (lamp size x blocker distance / lamp distance), so hair 3 cm off the skin stayed sharp (2-3 mm) even
// with the 25 cm lamp disc. Hair within kHairReach gets short rays of its own, spread over a cone (3); the normal ray leaves it out (4).
static const float kHairReach = 0.2f;
static bool g_closeSolid = false;  // 0.104.0 (P91): solid parts (collars, clothes, gear) count like hair
static uint g_closeKind = 0u;  // 0.105.0: what stopped the last short ray (as in g_closeSeen)
static float g_hairSoft = 0.0f;  // the cone: sideways per metre
static uint g_closeSeen = 0u;  // what was met within 30 cm: 1 cutout, 2 other family (both block), 4 solid part up close (left out in mode 1)
static uint g_closeInst = 0xFFFFFFFFu, g_solidInst = 0xFFFFFFFFu;
// The part of the person drawn at this pixel: the copy's surface nearest to the drawn depth. PixelInstance takes the first thing
// on the camera ray, which for skin seen through a fringe is the hair itself, and hair would then not count.
// 0.104.2: one query does both lookups (skin first, then PixelInstance's rule if no part is found): a second query and a second
// copy of the shadow ray code made this the largest of all our shaders, the suspect for the GPU hangs after a first load.
uint PixelPart(float3 posRel, bool skin, out bool found)
{
    const float d = length(posRel);
    uint best = 0xFFFFFFFFu;
    found = false;
    [loop] for (uint pass = skin ? 0u : 1u; pass < 2u; ++pass)
    {
        const bool near = pass == 0u;
        RayDesc cr;
        cr.Origin = PerSceneRows[0].xyz;
        cr.Direction = posRel / max(d, 1e-4f);
        cr.TMin = near ? max(d - (0.05f + d * 0.01f), 0.0f) : 0.0f;
        cr.TMax = near ? d + 0.08f + d * 0.01f : d * 1.05f + 0.5f;
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
        cq.TraceRayInline(Scene, near ? RAY_FLAG_CULL_OPAQUE : RAY_FLAG_NONE, kSolidMask, cr);
        uint c = 0u;
        float bestGap = 1.0e9f;
        while (cq.Proceed())
        {
            if (cq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
                continue;
            if (++c > (near ? 24u : 64u)) { cq.Abort(); break; }
            const uint group = cq.CandidateInstanceContributionToHitGroupIndex();
            if (!near)
            {
                if (group != 1u) cq.CommitNonOpaqueTriangleHit();
                continue;
            }
            const float gap = abs(cq.CandidateTriangleRayT() - d);
            if (group == 2u && gap < bestGap && AlphaPasses(cq.CandidateInstanceID(), cq.CandidatePrimitiveIndex(), cq.CandidateTriangleBarycentrics()))
            {
                bestGap = gap;
                best = cq.CandidateInstanceID();
            }
        }
        if (near && best != 0xFFFFFFFFu) { found = true; break; }
        if (!near && cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT) best = cq.CommittedInstanceID();
    }
    return best;
}
#endif
bool LampTailQuery(float3 origin, float3 dir, float from, float to, float nearSelfGap, float nearOtherGap, float3 posRel,
                   inout uint selfInst, out uint blocker, out float hitT, out bool capped)
{
    blocker = 0xFFFFFFFFu;
    hitT = -1.0f;
    capped = false;
    g_tailHitGroup = 0xFFFFFFFFu;
    g_tailCharSkip = 0u;
    if (!(to > from + 0.05f))
        return false;
    RayDesc tr;
    tr.Origin = origin;
    tr.Direction = dir;
    tr.TMin = max(from, 0.0f);
    tr.TMax = to;
    // 0.5.232: the first solid alpha sample ends the search, and at most 16 candidates are tested (then: blocked). Was a
    // nearest-hit search: in a room of stacked grates every layer was alpha tested, up to 8 lamps per pixel; two GPU hangs
    // (TDR, one locking up the whole PC) in that room.
    RayQuery<RAY_FLAG_CULL_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> aq;
    aq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, tr);
    uint cands = 0;
    while (aq.Proceed())
    {
        if (aq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
            continue;
        const uint hg = aq.CandidateInstanceContributionToHitGroupIndex();
        if ((g_tailOnly == 1u && hg == 2u) || (g_tailOnly == 2u && hg != 2u))
            continue;  // 0.90.3
#ifdef HAIR_SHADOWS
        bool closePart = false;  // 0.102.0: see g_hairClose
        uint partKind = 0u;
        const float gapT = aq.CandidateTriangleRayT();
        if (g_hairClose != 0u)  // 0.102.3
        {
            const uint pi = aq.CandidateInstanceID();
            const bool other = hg == 2u && pi != g_partSelf;
            if (g_hairClose == 3u && (!other || gapT <= kHairGap))
                continue;
            if (other && (g_hairClose == 3u || gapT < kHairReach - (0.03f - kHairStart)))
            {
                AlphaMaterial am3;
                partKind = LoadAlphaMaterial(pi, am3) ? 1u : ((Lods.Load(pi * 80) & 0x1Fu) != 0u ? 2u : 4u);
                if ((partKind != 4u || g_closeSolid) != (g_hairClose == 3u))
                {
                    if (g_hairClose == 3u) { g_closeSeen |= 4u; g_solidInst = pi; }  // for the log and the view
                    continue;  // the short rays: solid parts out (unless g_closeSolid); the normal ray: what the short rays take out
                }
                closePart = g_hairClose == 3u;
            }
        }
        if (hg == 1u || (hg == 2u && g_charCasters == 3u) || (hg == 2u && !closePart && (g_lampPixelOnChar ? !CharPastGap(aq.CandidateInstanceID(), gapT) : gapT <= 0.02f)))
#else
        if (hg == 1u || (hg == 2u && g_charCasters == 3u) || (hg == 2u && (g_lampPixelOnChar ? !CharPastGap(aq.CandidateInstanceID(), aq.CandidateTriangleRayT()) : aq.CandidateTriangleRayT() <= 0.02f)))
#endif
            continue;  // the first-person player casts no shadow (0.5.49); characters skip their own copy (0.5.12; 0.5.246: only on them)
        // 0.5.277: a character right at the lamp's end of the ray doesn't block it: the light is on or in that character (a
        // robot's lamp, the flash where it is hit or fires). Owner: shooting a robot made its shadow "explode" over the walls
        // around it; Numpad 2 (RT lamps off) stopped it, the flashlight key didn't. The game doesn't shadow a character from
        // its own light either. Characters further from the lamp still cast their shadows.
        // 0.5.278: measured from the lamp itself (the ray stops max(0.3, near offset + 0.1) m short of it: 1.3 m for the
        // suspect lamp, so 0.5.277's 1.2 m never reached the robot), and lamps at the camera (the player's muzzle flash:
        // the robot in front of the gun threw a huge flickering shadow on the walls behind it) skip characters entirely.
        // 0.5.283: and never a character within kPlayerBodyGap of the camera (the player's own first-person arms and gun), for
        // any lamp, the flashlight included (its shadow rays end at the shoulder, right past the arms). The TLAS log showed the
        // "first-person player parts" tag (hit group 1) dropping to 0 in first person for seconds at a time: the arms and gun
        // then counted as a character, and raised to shoot they threw a huge flickering shadow over the robot and the walls.
        // Owner: it only happens in first person, and only while shooting.
        if (hg == 2u)
        {
            const float fromLamp = (g_tailLampDist > 0.0f ? g_tailLampDist : to) - aq.CandidateTriangleRayT();
            const float3 hitW = origin + dir * aq.CandidateTriangleRayT();
            // 0.5.284: the flashlight only. 0.5.283's "within 1.2 m of the camera, any lamp" let 0.1-0.9 M pixel-lamps a second
            // through in third person (the camera sits right behind the player: the player lost its lamp shadows), and none
            // in first person (the first-person tag held), so it fixed nothing.
            const bool playerBody = nearSelfGap > 0.0f && (fromLamp < kPlayerBodyGap || length(hitW - PerSceneRows[0].xyz) < kPlayerBodyGap);
            // 0.53.8: both own-light rules are for first person only (they were added for flicker while shooting there). In third
            // person and photo mode (Flags bit 9) lamps placed close to the player or the camera took every shadow off the
            // character (Nexus player).
            const uint why = playerBody ? 3u : (nearSelfGap > 0.0f || (Flags & (1u << 9)) != 0u) ? 0u :
                             (fromLamp < kCharOwnLightGap ? 1u : (g_tailLampCamDist < kCharCamLampDist ? 2u : 0u));
            if (why != 0u)
            {
                g_tailCharSkip = why;
                g_tailCharSkipInst = aq.CandidateInstanceID();
                g_tailCharSkipT = aq.CandidateTriangleRayT();
                continue;
            }
        }
        ++cands;
        const uint instance = aq.CandidateInstanceID();
        const float candidateT = aq.CandidateTriangleRayT();
        if (g_camLight && CameraSeesPast(origin + dir * candidateT - PerSceneRows[0].xyz))
            continue;  // 0.41.9
        // 0.5.267: the flashlight's alpha ray can hit its own rock surface a few cm from the depth-biased start.
        // Keep the candidate limit and only exempt the receiving instance within the short self-hit gap.
        if (cands <= 16 && hg == 0u && candidateT < nearSelfGap)
        {
            // 0.5.269: far away, neighbouring rock pieces overlap the lit one too (probe at 17.6 m: blocker 47175 at 0.107 m,
            // pixel on 47178). nearOtherGap is 0 up close, so grates and objects near the player keep their shadows.
            if (candidateT < nearOtherGap)
                continue;
            if (selfInst == 0xFFFFFFFEu)
                selfInst = PixelInstance(posRel);
            if (instance == selfInst)
                continue;
        }
        if (cands > 16 || AlphaPasses(instance, aq.CandidatePrimitiveIndex(), aq.CandidateTriangleBarycentrics()))
        {
            blocker = instance;
            hitT = candidateT;
            capped = cands > 16;
            g_tailHitGroup = hg;  // 0.5.278
#ifdef HAIR_SHADOWS
            if (closePart && candidateT < 0.3f)  // 0.102.0
            {
                g_closeSeen |= partKind;
                g_closeKind = partKind;
                g_closeInst = instance;
            }
#endif
            g_tailObjHit = aq.CandidateObjectRayOrigin() + aq.CandidateObjectRayDirection() * candidateT;  // 0.5.279
            {
                const float3x4 bx = aq.CandidateObjectToWorld3x4();  // 0.6.46
                g_tailBlockerXfT = float3(bx[0][3], bx[1][3], bx[2][3]);
                g_tailBlockerXf = bx;  // 0.6.52
            }
            aq.CommitNonOpaqueTriangleHit();
            aq.Abort();
        }
    }
    return aq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}

bool LampTailBlocked(float3 origin, float3 dir, float from, float to, float nearSelfGap, float nearOtherGap, float3 posRel,
                     inout uint selfInst, out uint blocker, out float hitT, out bool capped)
{
    g_tailFixture = 0u;
    g_tailFirstInst = 0xFFFFFFFFu;
    g_tailFirstFromLamp = -1.0f;
    if (g_dlNoShadow)
    {
        blocker = 0xFFFFFFFFu;
        hitT = -1.0f;
        capped = false;
        return false;
    }
    bool blocked = LampTailQuery(origin, dir, from, to, nearSelfGap, nearOtherGap, posRel, selfInst, blocker, hitT, capped);
    if (!blocked || capped || g_tailHitGroup != 0u)
        return blocked;
    const float lampT = g_tailLampDist > 0.0f ? g_tailLampDist : to + 0.3f;  // 0.6.45: the lamp's own housing (see above)
    g_tailFirstInst = blocker;
    g_tailFirstFromLamp = lampT - hitT;
    if (lampT - hitT < kFixtureReach && LampInFixture(g_tailBlockerXf, origin + dir * lampT))
        g_tailFixture = 3u;  // 0.6.52: the lamp lies inside the blocker's bounds (a pole's own lamp)
    else if (lampT - hitT >= kLampFixtureGap)
        return blocked;
    else
    {
        g_tailFixture = 1u;
        if (!LampInsideObject(origin + dir * lampT, dir, blocker, g_tailBlockerXfT))
            return blocked;
        g_tailFixture = 2u;
    }
    // Its housing: look again only on the way before it (the first trace stopped at the first hit found, not the nearest).
    return LampTailQuery(origin, dir, from, hitT - 0.02f, nearSelfGap, nearOtherGap, posRel, selfInst, blocker, hitT, capped);
}

bool LampTailBlocked(float3 origin, float3 dir, float from, float to)
{
    uint blocker, selfInst = 0xFFFFFFFEu;
    float hitT;
    bool capped;
    return LampTailBlocked(origin, dir, from, to, 0.0f, 0.0f, float3(0, 0, 0), selfInst, blocker, hitT, capped);
}

// 0.2.58: light from the game's local lights (point, spot, box-bounded directional) at world point `pw` with normal `nw`,
// following the falloff of the game's tiled lighting (PSO 11809). The first few that contribute get a shadow ray.
// 0.6.40: performance. Shadow-ray cap for LocalLights, set by the caller: reflection rays from rough surfaces (rough >= 0.3)
// use 0, since their reflection is faint and blurred and a lamp shadow at the hit can't be seen in it. Each shadowed lamp
// cost up to 3 rays per hit, on every pixel of a rough plaza floor (weight 0.04-0.06).
static uint g_llShadowCap = 4u;
// 0.76.0 (P75): lamp grid. A hit used to walk the whole lamp list to find the few in reach. LampGrid (run after each lamp
// copy) writes, for every 4 m cube of a 96 m box around the camera (lamp camera space), a bit per lamp that can reach it,
// by the same test as the early reject below, so the light is the same. Outside the box the whole list is walked. In the
// lamp slot: 16 B header (magic, bits set, lamps) at byte 131072 = LightCounts + 65536, then 64 B (512 bits) per cell.
static const uint kLampGridDim = 24u;
static const float kLampCell = 4.0f;
static const uint kLampGridAt = 65536u;
static const uint kLampGridMagic = 0x4452474Cu;
uint LampCellAt(float3 P)  // byte offset in LightCounts of the cell's bits, 0 = no grid for this point
{
    if (LightCounts.Load(kLampGridAt) != kLampGridMagic)
        return 0u;
    const int3 g = int3(floor(P / kLampCell)) + int(kLampGridDim / 2u);
    if (any(g < 0) || any(g >= int(kLampGridDim)))
        return 0u;
    return kLampGridAt + 16u + (uint(g.x) + kLampGridDim * (uint(g.y) + kLampGridDim * uint(g.z))) * 64u;
}
uint LampNext(uint cell, uint i, uint e)  // the first lamp index >= i listed in the cell (e = none)
{
    if (cell == 0u)
        return i;
    [loop] while (i < e)
    {
        const uint m = LightCounts.Load(cell + (i >> 5) * 4u) >> (i & 31u);
        if (m != 0u)
            return min(i + firstbitlow(m), e);
        i = (i | 31u) + 1u;
    }
    return e;
}

float3 LocalLights(float3 pw, float3 nw)
{
    if (FeatNoHitLamps)
        return 0.0f;  // 0.6.97 (P12): measurement only: what do lamps at ray hits cost?
    // 0.5.223: the same lamp maths as the on-screen RT lamp pass (DlShade): DlLoad / DlAtten, and the diffuse 1/pi of the
    // game's Lambert term. Before, hit lamps had no 1/pi (3.14x brighter than the same surface on screen), and the shadow
    // rays went to the first lamps found above a threshold, not the strongest ones the game shadows: Neon, a floor under
    // three game-shadowed spot lamps was lit to HDR 6 by "game lamps" in reflections while the screen showed ~0.5-1.6.
    // The shadow ray stops short of the lamp as on screen (DlAtten's range: past the fixture, and the last 30% of the way).
    if (!(Flags & 16u))
        return 0.0f;
    const float3 f = normalize(PerSceneRows[16].xyz);
    const float3 rr = normalize(PerSceneRows[13].xyz - dot(PerSceneRows[13].xyz, f) * f);
    const float3 uu = cross(rr, f);
    const float3 rel = pw - PerSceneRows[0].xyz;
    const float3 P = float3(dot(rel, rr), dot(rel, uu), dot(rel, f));
    const float3 N = float3(dot(nw, rr), dot(nw, uu), dot(nw, f));
    const float3 lw = float3(0.2126f, 0.7152f, 0.0722f);
    const uint shadowMax = min(min((LocalShadowMax >> 9) & 0xFu, 4u), g_llShadowCap);  // 0.4.5: hit-shading shadow rays (bits 9..12); 0.6.40: cap
    float3 topC[4], topL[4];
    float  topW[4], topR[4], topLD[4], topCD[4];  // 0.5.278: + the lamp's real distance and its distance from the camera
    [unroll] for (uint z = 0; z < 4; ++z) { topC[z] = 0.0f; topL[z] = 0.0f; topW[z] = 0.0f; topR[z] = 0.0f; topLD[z] = 0.0f; topCD[z] = 1.0e9f; }
    float3 sum = 0.0f;
    uint budget = 512;
    const uint cell = LampCellAt(P);  // 0.76.0
    [loop] for (uint type = 0; type < 3; ++type)
    {
        const uint b = min(LightCounts.Load(type * 8), 512u), e = min(LightCounts.Load(type * 8 + 4), 512u);
        [loop] for (uint i = LampNext(cell, b, e); i < e && budget > 0; i = LampNext(cell, i + 1u, e), --budget)
        {
            // 0.5.224: cheap reject first (2 of the record's 8 rows): a point or spot lamp is out of reach once k d^2 >= 1
            // (its falloff is 0 there), and it gives nothing to a surface facing away from it. Every reflection, glass and
            // GI hit walked the whole lamp list (up to 512) loading every record in full: most of GI's cost indoors.
            if (type != 1u)
            {
                const float kk = asfloat(asuint(LightRows[i * 8].z));
                const float3 dd = LightRows[i * 8 + 2].xyz - P;
                if ((kk > 0.0f && kk * dot(dd, dd) >= 1.0f) || dot(N, dd) <= 0.0f)
                    continue;
            }
            DlLight l;
            if (!DlLoad(i, l))
                continue;  // not a light record (stale or wrong buffer): skip
            float3 L;
            float range;
            const float att = DlAtten(type, l, P, L, range);
            const float ndl = saturate(dot(N, L));
            const float3 c = l.colour * (att * ndl * 0.31830989f);
            if (!(max(c.r, max(c.g, c.b)) > 1e-5f) || !all(isfinite(c)))
                continue;
            // the strongest shadowMax lamps the game shadows get a shadow ray (0.5.191: only game-shadowed ones; fill lamps
            // often sit inside their fixtures); a lamp pushed out of the list goes in unshadowed.
            if (shadowMax > 0 && (l.gameShadow || IsCameraLamp(type, l.pos, l.axis)) && range > 0.1f)  // 0.5.247: + the flashlight
            {
                const float w = dot(c, lw);
                uint weakest = 0;
                [unroll] for (uint t = 1; t < 4; ++t) if (t < shadowMax && topW[t] < topW[weakest]) weakest = t;
                if (w > topW[weakest])
                {
                    sum += topC[weakest];
                    topC[weakest] = c; topL[weakest] = L; topW[weakest] = w; topR[weakest] = range;
                    topLD[weakest] = g_dlLampDist; topCD[weakest] = length(l.pos);
                    continue;
                }
            }
            sum += c;
        }
    }
    // 0.5.224: a lamp giving under 3% of this hit's lamp light gets no shadow ray (its shadow can't be seen next to the rest)
    const float total = dot(sum + topC[0] + topC[1] + topC[2] + topC[3], lw);
    [unroll] for (uint t = 0; t < 4; ++t)
    {
        if (!(topW[t] > 0.0f))
            continue;
        if (topW[t] < 0.03f * total)
        {
            sum += topC[t];
            continue;
        }
        // Nearest hit, stepping past coarse stand-ins (hit group 3: giant blocks, ground tiles; 0.5.188) and, once, a layer
        // lying right on the surface (kLampCoverGap, as the on-screen pass).
        RayDesc sray;
        sray.Origin = pw + nw * 0.05f;
        sray.Direction = rr * topL[t].x + uu * topL[t].y + f * topL[t].z;
        sray.TMin = 0.0f;
        sray.TMax = topR[t];
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> sq;
        bool blocked = false, coverSkipped = false;
        [loop] for (uint tries = 0; tries < 3; ++tries)
        {
            sq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, sray);
            PROCEED_ALPHA(sq)
            if (sq.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
                break;
            const bool cover = !coverSkipped && sq.CommittedRayT() <= kLampCoverGap;
            // 0.5.277: as on screen (LampTailBlocked): a character within kCharOwnLightGap of the lamp doesn't block it.
            // 0.5.278: measured from the lamp itself; and lamps at the camera (muzzle flash) skip characters, the flashlight too
            // here (no flashlight exception off screen: its shadows at reflection hits can't be seen).
            const bool ownLight = sq.CommittedInstanceContributionToHitGroupIndex() == 2u &&
                                  (min(topLD[t], 1.0e6f) - sq.CommittedRayT() < kCharOwnLightGap || topCD[t] < kCharCamLampDist);  // 0.5.284: 0.5.283's camera rule removed
            const bool shell = topLD[t] >= 1.0e8f && sq.CommittedInstanceContributionToHitGroupIndex() == 0u &&
                               BoxLampShell(sq.CommittedObjectToWorld3x4(), sray.Origin + sray.Direction * topR[t]);  // 0.6.59
            if (sq.CommittedInstanceContributionToHitGroupIndex() == 3u || cover || ownLight || shell)
            {
                coverSkipped = coverSkipped || cover;
                sray.TMin = sq.CommittedRayT() + 0.01f;
                continue;
            }
            blocked = true;
            break;
        }
        if (!blocked)
            sum += topC[t];
    }
    return sum * LocalLightScale;
}

// 0.6.3 (0.7.0 step 2): GI light cache, a world-space hash grid in the GI buffer (after the sky map; SHaRC-style). GI
// screen cells with settled history write the light arriving at their surface into the cell of space they sit in;
// GI rays that hit something off screen read it there instead of the game's ambient at the pixel they started from, so
// light keeps bouncing (each bounce feeds the next frame's cache). Key: position in cubes of 0.25 m, doubling every
// distance band from the camera (8, 16, 32 m ...), plus which of 6 directions the surface faces (no light through walls
// from the other side). Entries (16 B): check key, half RGB, half sample count, GI frame + 1. Only in the GI pass
// (Mode = GiPrevOffset there, Rad = the GI buffer); g_shUseCache switches it on for ShadeHit.
uint GiHashU(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}
static const uint kGiCacheSlots = 1u << 18;
// 0.6.5: the cache is its own binding (u2, root 20: in the GI pass and, Flags bit 18, the main reflection pass), so reflection
// hits read it too. Counters after the entries: GI lookups tried / found, reflection lookups tried / found, cells written,
// -, -, the GI frame + 1 of the last write pass (the reflection pass's "now" for the age test).
static const uint kGiCacheCtr = kGiCacheSlots * 16u;
static bool g_shUseCache = false;
static float g_shCacheCov = 0.0f;  // 0.67.0: how much of the last hit's ambient the cache gave (source view)
// 0.6.28: leaf colours learned from the screen. Ray hits on vegetation (family 3) used one fixed light green (0.25, 0.32,
// 0.18) for every plant: we don't know where the vegetation material keeps its colour texture. Owner probes (0.6.23-0.6.25):
// our leaf shading was 1.2-65x brighter than the game's leaves on screen. GiTrace now averages the game's G-buffer albedo
// and baked AO per vegetation material from leaves the camera sees (1 cell in 16 per frame), and ShadeHit uses that.
// Entry (16 B, after the emitter list): half r | half g << 16, half b | half ao << 16, sample count, -.
static const uint kVegAlb = kGiCacheCtr + 45056u;
static const uint kVegAlbSlots = 1024u;
static bool g_vegAlbBound = false;  // the light cache (u2) is bound in this pass
void VegAlbLearn(uint inst, float3 albedo, float ao)
{
    const uint bucket = Lods.Load(inst * 80);
    const uint material = (bucket >> 13) & 0x7FFFu;
    if ((bucket & 0x1Fu) != 3u || material >= kVegAlbSlots || !all(isfinite(albedo)))
        return;
    const uint a = kVegAlb + material * 16u;
    const uint3 e = GiCache.Load3(a);
    const float n = float(min(e.z, 1000u));
    const float w = 1.0f / (n + 1.0f) > 0.01f ? 1.0f / (n + 1.0f) : 0.01f;
    float4 v = float4(f16tof32(e.x), f16tof32(e.x >> 16), f16tof32(e.y), f16tof32(e.y >> 16));
    v = e.z == 0u ? float4(albedo, ao) : lerp(v, float4(albedo, ao), w);
    v = saturate(v);
    GiCache.Store3(a, uint3(f32tof16(v.r) | (f32tof16(v.g) << 16), f32tof16(v.b) | (f32tof16(v.a) << 16), min(e.z + 1u, 1000u)));
}
// The learned colour and AO for a vegetation hit; false when not learned yet (fewer than 8 samples).
bool VegAlbLookup(uint inst, out float3 albedo, out float ao)
{
    albedo = 0.0f;
    ao = 1.0f;
    if (!g_vegAlbBound)
        return false;
    const uint bucket = Lods.Load(inst * 80);
    const uint material = (bucket >> 13) & 0x7FFFu;
    if ((bucket & 0x1Fu) != 3u || material >= kVegAlbSlots)
        return false;
    const uint3 e = GiCache.Load3(kVegAlb + material * 16u);
    if (e.z < 8u)
        return false;
    albedo = float3(f16tof32(e.x), f16tof32(e.x >> 16), f16tof32(e.y));
    ao = f16tof32(e.y >> 16);
    return all(isfinite(albedo)) && isfinite(ao);
}
// 0.6.97 (P14): glowing window panes light the room. Window panes (family 13, mask 0x20) are skipped by GI rays (they
// pass through to what is behind), so a backlit or sunlit pane added no light to the room it faces (greenhouse,
// 2026-12-06). GiTrace learns each pane's on-screen brightness (last frame's image where the camera looks through it),
// and a GI ray that crosses a pane takes that brightness when it is brighter than what the ray found. 256-slot hash by
// instance in the spare end of the cache's counter block (16 B): instance + 1, half r | half g, half b | count, frame.
static const uint kWinGlow = kGiCacheCtr + 61440u;
static const uint kWinGlowSlots = 256u;
void WinGlowLearn(uint inst, float3 c)
{
    if (!all(isfinite(c)))
        return;
    const uint a = kWinGlow + (GiHashU(inst * 2654435761u) & (kWinGlowSlots - 1u)) * 16u;
    const uint4 e = GiCache.Load4(a);
    const bool mine = e.x == inst + 1u;
    if (!mine && e.x != 0u && Frame - e.w < 600u)
        return;  // another pane, still in use
    const uint n = mine ? (e.z >> 16) : 0u;
    float3 v = mine ? float3(f16tof32(e.y), f16tof32(e.y >> 16), f16tof32(e.z)) : c;
    v = lerp(v, c, max(1.0f / float(n + 1u), 0.05f));
    v = clamp(v, 0.0f, 60000.0f);
    GiCache.Store4(a, uint4(inst + 1u, f32tof16(v.r) | (f32tof16(v.g) << 16), f32tof16(v.b) | (min(n + 1u, 1000u) << 16), Frame));
}
bool WinGlowLookup(uint inst, out float3 c)
{
    c = 0.0f;
    const uint4 e = GiCache.Load4(kWinGlow + (GiHashU(inst * 2654435761u) & (kWinGlowSlots - 1u)) * 16u);
    if (e.x != inst + 1u || (e.z >> 16) < 8u || Frame - e.w > 600u)
        return false;
    c = float3(f16tof32(e.y), f16tof32(e.y >> 16), f16tof32(e.z));
    return all(isfinite(c));
}
static uint g_shCacheCtr = 0u;   // 0: GI counters, 8: reflection counters
static bool g_shMixedCtr = false;  // 0.53.7: GiTrace: lanes shading together can count in different counters (20 apart)
static uint g_shCacheNow = 0u;   // GI frame + 1
uint GiCacheBase() { return 0u; }
void GiCacheKey(float3 world, float3 n, out uint slot, out uint check)
{
    const float dist = length(world - PerSceneRows[0].xyz);
    const uint lvl = (uint)clamp(floor(log2(max(dist, 1.0f) / 8.0f)) + 1.0f, 0.0f, 7.0f);
    const float size = 0.25f * float(1u << lvl);
    const int3 c = int3(floor(world / size));
    const float3 an = abs(n);
    const uint axis = an.x > an.y ? (an.x > an.z ? 0u : 2u) : (an.y > an.z ? 1u : 2u);
    const uint face = axis * 2u + ((axis == 0u ? n.x : axis == 1u ? n.y : n.z) < 0.0f ? 1u : 0u);
    const uint h1 = GiHashU(asuint(c.x) * 73856093u ^ asuint(c.y) * 19349663u ^ asuint(c.z) * 83492791u ^ (lvl << 3 | face) * 2654435761u);
    slot = h1 & (kGiCacheSlots - 1u);
    check = GiHashU(h1 ^ 0x9E3779B9u) | 1u;  // never 0 (empty)
}
// 0.6.9: entries older than the epoch (counter +32: the GI frame + 1 of the last debug toggle) count as empty, so
// Ctrl+Alt+Numpad 1 / 5 compare from a fresh cache instead of one still full of what the other setting learned.
// 0.53.3: how long a learned cell counts (GI frames) and over how many of its last frames it fades out. 0.6.x: 600 / 200. The owner saw black
// cell-shaped squares in the reflection of a desk's back that were never on screen from where he stood: its cells had run out after 600 frames
// (10 s at 60 fps) and the fallback is darker; going round and looking at it relearned them at once. Cells are rewritten whenever a ray lights them
// again, so a longer life only keeps what is not seen alive for longer (light that changed meanwhile is corrected the moment it is seen).
static const uint kCacheLife = 1800u;
static const uint kCacheFade = 300u;
uint GiCacheEpoch() { return GiCache.Load(kGiCacheCtr + 32u); }
bool GiCacheLookup(float3 world, float3 n, out float3 L)
{
    L = 0.0f;
    uint slot, check;
    GiCacheKey(world, n, slot, check);
    const uint epoch = GiCacheEpoch();
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        const uint4 v = GiCache.Load4(GiCacheBase() + ((slot + k) & (kGiCacheSlots - 1u)) * 16u);
        if (v.x == check)
        {
            L = float3(f16tof32(v.y), f16tof32(v.y >> 16), f16tof32(v.z));
            return f16tof32(v.z >> 16) >= 2.0f && g_shCacheNow - v.w < kCacheLife && v.w >= epoch && all(isfinite(L)) && all(L >= 0.0f);
        }
    }
    return false;
}
// 0.6.33: the cached light blended over the 4 nearest cells across the surface (bilinear in the two axes other than the
// face axis; the cell along the face axis is the hit's own). One cell per hit gave flat squares (0.5 m at 8-16 m from the
// camera) in reflections of off-screen walls, jumping as cells were rewritten (owner video 21:18, a polished copper
// panel, material 460, reflecting walls 4-11 m away). Cells not found are left out of the blend.
// 0.6.38 (P3): returns how much of the blend was found (0..1) instead of found / not found; the caller blends the cached
// light with its fallback by it. Cells fade out over their last 200 frames of life instead of vanishing, and a cell more
// than 6x brighter or darker than the others is left out (a hash collision or a bad sample). The switch between a cell and
// the fallback made reflected floors flip between black and ~10x too bright in cell-sized squares (owner video 21:38).
float GiCacheLookupSmooth(float3 world, float3 n, out float3 L)
{
    L = 0.0f;
    const float dist = length(world - PerSceneRows[0].xyz);
    const uint lvl = (uint)clamp(floor(log2(max(dist, 1.0f) / 8.0f)) + 1.0f, 0.0f, 7.0f);
    const float size = 0.25f * float(1u << lvl);
    const float3 an = abs(n);
    const uint axis = an.x > an.y ? (an.x > an.z ? 0u : 2u) : (an.y > an.z ? 1u : 2u);
    const uint face = axis * 2u + ((axis == 0u ? n.x : axis == 1u ? n.y : n.z) < 0.0f ? 1u : 0u);
    const float3 g = world / size - 0.5f;
    const int3 c0 = int3(floor(g));
    const float3 f = g - float3(c0);
    const int3 own = int3(floor(world / size));
    const uint epoch = GiCacheEpoch();
    float3 cl[4];
    float cw[4];
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        cl[k] = 0.0f;
        cw[k] = 0.0f;
        const int2 o = int2(k & 1u, k >> 1);
        int3 c;
        float w;
        if (axis == 0u)      { c = int3(own.x, c0.y + o.x, c0.z + o.y); w = (o.x ? f.y : 1.0f - f.y) * (o.y ? f.z : 1.0f - f.z); }
        else if (axis == 1u) { c = int3(c0.x + o.x, own.y, c0.z + o.y); w = (o.x ? f.x : 1.0f - f.x) * (o.y ? f.z : 1.0f - f.z); }
        else                 { c = int3(c0.x + o.x, c0.y + o.y, own.z); w = (o.x ? f.x : 1.0f - f.x) * (o.y ? f.y : 1.0f - f.y); }
        const uint h1 = GiHashU(asuint(c.x) * 73856093u ^ asuint(c.y) * 19349663u ^ asuint(c.z) * 83492791u ^ (lvl << 3 | face) * 2654435761u);
        const uint slot = h1 & (kGiCacheSlots - 1u), check = GiHashU(h1 ^ 0x9E3779B9u) | 1u;
        [unroll] for (uint j = 0; j < 4; ++j)
        {
            const uint4 v = GiCache.Load4(GiCacheBase() + ((slot + j) & (kGiCacheSlots - 1u)) * 16u);
            if (v.x == check)
            {
                const float3 Lc = float3(f16tof32(v.y), f16tof32(v.y >> 16), f16tof32(v.z));
                const uint age = g_shCacheNow - v.w;
                if (f16tof32(v.z >> 16) >= 2.0f && age < kCacheLife && v.w >= epoch && all(isfinite(Lc)) && all(Lc >= 0.0f))
                {
                    cl[k] = Lc;
                    cw[k] = w * saturate(float(kCacheLife - age) / float(kCacheFade));
                }
                break;
            }
        }
    }
    const float3 lw = float3(0.2126f, 0.7152f, 0.0722f);
    float lumW = 0.0f, wAll = 0.0f;
    [unroll] for (uint k2 = 0; k2 < 4; ++k2)
    {
        lumW += dot(cl[k2], lw) * cw[k2];
        wAll += cw[k2];
    }
    float3 sum = 0.0f;
    float wsum = 0.0f;
    [unroll] for (uint k3 = 0; k3 < 4; ++k3)
    {
        if (cw[k3] <= 0.0f)
            continue;
        const float wo = wAll - cw[k3];
        if (wo > 0.1f)
        {
            const float mo = (lumW - dot(cl[k3], lw) * cw[k3]) / wo, li = dot(cl[k3], lw);
            const float eps = 0.002f * max(mo, 1e-4f) + 1e-5f;
            if (li + eps < mo / 6.0f || li > mo * 6.0f + eps)
                continue;
        }
        sum += cl[k3] * cw[k3];
        wsum += cw[k3];
    }
    if (wsum < 0.02f)
        return 0.0f;
    L = sum / wsum;
    return saturate(wsum);
}
void GiCacheWrite(float3 world, float3 n, float3 L)
{
    uint slot, check;
    GiCacheKey(world, n, slot, check);
    const uint epoch = GiCacheEpoch();  // 0.6.9
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        const uint a = GiCacheBase() + ((slot + k) & (kGiCacheSlots - 1u)) * 16u;
        const uint4 v = GiCache.Load4(a);
        if (v.x == check)
        {
            const bool live = Frame + 1u - v.w < 600u && v.w >= epoch;  // 0.6.9: + epoch
            float cnt = live ? min(f16tof32(v.z >> 16) + 1.0f, 64.0f) : 1.0f;  // 0.37.36: was 32
            const float3 old = float3(f16tof32(v.y), f16tof32(v.y >> 16), f16tof32(v.z));
            // 0.37.36: 0.6.38 restarted the average at 4 samples whenever one sample was over 2x off the stored light. Each
            // sample is one random ray, so with bright lamps and dark walls nearly every one is: the probe recording showed
            // a spot swinging 0.00 - 0.88 from frame to frame, seen as blotches crawling on copper mirrors. A real lighting
            // change now takes a few seconds to reach the cache.
            const float3 nv = (live && all(isfinite(old))) ? lerp(old, L, 1.0f / cnt) : L;
            GiCache.Store3(a + 4u, uint3(f32tof16(nv.r) | (f32tof16(nv.g) << 16), f32tof16(nv.b) | (f32tof16(cnt) << 16), Frame + 1u));
            return;
        }
        if (v.x == 0u || Frame + 1u - v.w > 1200u || v.w < epoch)  // empty or stale (0.6.9: or before the epoch): claim it
        {
            uint orig;
            GiCache.InterlockedCompareExchange(a, v.x, check, orig);
            if (orig == v.x)
            {
                GiCache.Store3(a + 4u, uint3(f32tof16(L.r) | (f32tof16(L.g) << 16), f32tof16(L.b) | (f32tof16(1.0f) << 16), Frame + 1u));
                return;
            }
        }
    }
}

// 0.5.125: the parts of the last ShadeHit result (per thread), for the glass probe ring: albedo, emission, the game's
// lamps, and ambient + sun. All in the same units as the result.
static float3 g_shAlbedo = 0.0f, g_shEmission = 0.0f, g_shLamps = 0.0f, g_shOther = 0.0f;
// 0.6.142 (P30a): set = a real bounce ray measured the light arriving at the next ShadeHit's point; use it in place of
// the cache or the ambient stand-in.
static bool g_shHaveIncoming = false;
static float3 g_shIncoming = 0.0f;
static float3 g_shNormal = 0.0f;  // 0.6.8: the hit normal ShadeHit used (facing the ray), for the cache's off-screen learning
// 0.38.2 (P33/P34): a LAYERED material at a ray hit, blended as the game's LayeredMaterial pixel shader does it (read from
// its DXIL: Starfield - Shaders.ba2, 2026-12-13). Material entry: +108 & 15 = layers; per layer L: +116+4L texture set,
// +140+4L colour, +136 bit L = vertex colour instead, +112 bit L = UV stream, +168+8L UV scale / offset. Per blender L-1:
// +224+4(L-1) = record in the table bound as AlphaParams (+28: flags, mode, mask texture, intensity, +20 channels,
// +24 position, +28 contrast), +240+8(L-1) mask UV scale / offset, +216 bit = its UV stream. Texture set: +0 colour,
// +4 normal (xy), +8 metal, +12 roughness, +28 flags (bit 0: the layer colour is lerped by its alpha, not multiplied),
// +32 normal strength. Vertex colours are taken as white (not read at hits). Before this, hits read layer 0's colour only:
// the sculpture over the New Atlantis pool (4 layers) went flat in the water (owner). Set around a ShadeHit call; water
// reflections only for now.
static bool g_shBump = false;
// 0.38.4: texture-set entries and masks below this are the engine's placeholders and are never sampled (as for emission):
// 0.38.2 sampled them and hung the GPU on load.
static const uint kFirstRealTexture = 32u;
// 0.38.6: two of them stand for plain values (not sampled, taken as such): 20 = white, 19 = black. Probe: the sculpture's
// layer 1 (its facets' normal and roughness) has mask 20 and its base metal texture is 20 (on screen: metal 1.0).
static const uint kWhiteTexture = 20u, kBlackTexture = 19u;
// for the probe: (how metal-like, roughness, layer count, first mask value); -1 = not run
static float4 g_shBumpInfo = -1.0f;

float4 LayerTexture(uint tex, float2 uv, float uvArea, float cone, float worldArea)
{
    Texture2D<float4> t = ResourceDescriptorHeap[NonUniformResourceIndex(tex)];
    uint tw, th, levels;
    t.GetDimensions(0, tw, th, levels);
    float mip = 0.0f;
    if (worldArea > 1e-12f && uvArea > 0.0f)
        mip = log2(max(cone * sqrt(uvArea * float(tw) * float(th) / worldArea), 1e-6f));
    return t.SampleLevel(LinearWrap, uv, clamp(mip, 0.0f, float(levels) - 1.0f));
}

float4 LayerColour(uint c) { return float4((c >> 16) & 0xFFu, (c >> 8) & 0xFFu, c & 0xFFu, c >> 24) / 255.0f; }

float3 NormalFromXy(float2 xy) { return float3(xy, sqrt(saturate(1.0f - dot(xy, xy)))); }

// Blend mode 3 (position contrast): the mask moved by +24 and sharpened by +28.
float ContrastMask(float a, float position, float contrast)
{
    const float lo = min(max((position - 0.5f) * 2.0f, 0.0f), 0.999f);
    const float range = max(min(position * 2.0f, 1.0f) - lo, 0.001f);
    const float x = min(max(0.5f - lo, 0.0f), range) / range;
    const float v = saturate(a - 1.0f + 2.0f * x);
    const float mid = range * 0.5f + lo, half = contrast * 0.5f * range;
    const float e0 = min(max(mid - half, 0.0f), 0.999f);
    const float e1 = max(min(max(mid + half, 0.001f), 1.0f) - e0, 0.001f);
    return min(max(v - e0, 0.0f), e1) / e1;
}

// One value of the base (b) blended with a layer's (l) by the game's blend mode.
float3 BlendValue(uint mode, float3 b, float3 l, float a, float w3)
{
    if (mode == 1) return lerp(b, l, saturate(a));
    if (mode == 2) return b + l * a;
    if (mode == 3) return lerp(b, l, w3);
    if (mode == 4 || mode == 7) return saturate(2.0f * b * (a * (l - 0.5f) + 0.5f));
    if (mode == 6) return b * (a * (l - 1.0f) + 1.0f);
    if (mode == 8) return lerp(b, saturate(select(l < 0.5f, b - 1.0f, b) + l), a);
    return b;
}

// Reoriented normal mapping: the detail normal d on top of b.
float2 AddNormal(float2 b, float2 d, float a)
{
    const float3 n1 = NormalFromXy(b), n2 = NormalFromXy(d);
    const float3 tt = n1 + float3(0.0f, 0.0f, 1.0f), u = n2 * float3(-1.0f, -1.0f, 1.0f);
    const float3 r = normalize(tt * (dot(tt, u) / tt.z) - u);
    return normalize(lerp(n1, r, saturate(a))).xy;
}

// Replaces albedo (layered materials) and tilts n by the blended normal map; returns how metal-like the surface is.
float LayeredSurface(uint instance, uint meshB, uint3 idx, float2 bary, float3 w1, float3 w2, float cone, float worldArea,
                     inout float3 albedo, inout float3 n)
{
    const uint bucket = Lods.Load(instance * 80);
    const uint material = (bucket >> 13) & 0x7FFFu;
    if ((bucket & 0x1Fu) != 0u || material >= MaterialCount)
        return 0.0f;
    const uint b = material * 288;
    const uint layers = clamp(Materials.Load(b + 108) & 15u, 1u, 4u);

    // the two UV streams (mesh +4 and +8)
    float2 uvs[2] = { 0.0f.xx, 0.0f.xx };
    float2 e1[2] = { 0.0f.xx, 0.0f.xx }, e2[2] = { 0.0f.xx, 0.0f.xx };
    bool has[2] = { false, false };
    const float wb[3] = { 1.0f - bary.x - bary.y, bary.x, bary.y };
    [unroll] for (uint s = 0; s < 2; ++s)
    {
        const uint h = Meshes.Load(meshB + 4 + s * 4);
        if ((h & 0x3FFFu) < 8)
            continue;
        ByteAddressBuffer uvBuf = ResourceDescriptorHeap[NonUniformResourceIndex(kBindlessBase + (h & 0x3FFFu))];
        const uint base = (h >> 6) & 0xFFFF00u;
        float2 tuv[3];
        [unroll] for (uint j = 0; j < 3; ++j)
        {
            const uint v = uvBuf.Load(base + idx[j] * 4);
            tuv[j] = float2(f16tof32(v), f16tof32(v >> 16));
            uvs[s] += wb[j] * tuv[j];
        }
        e1[s] = tuv[1] - tuv[0];
        e2[s] = tuv[2] - tuv[0];
        has[s] = true;
    }

    const uint streams = Materials.Load(b + 112), vcol = Materials.Load(b + 136);
    float3 colour = 0.0f;
    float2 nxy = 0.0f;
    float rough = 0.0f, metal = 0.0f, mask1 = -1.0f;
    float3 tx = 0.0f, ty = 0.0f;
    bool anyMetal = false;
    [loop] for (uint L = 0; L < layers; ++L)
    {
        uint mode = 0, channels = 0x3Fu;
        float a = 1.0f, w3 = 1.0f;
        if (L > 0)
        {
            const uint rec = Materials.Load(b + 224 + (L - 1) * 4);
            if (rec >= AlphaParamsCount)
                continue;
            const uint r = rec * 32;
            mode = AlphaParams.Load(r + 4);
            channels = AlphaParams.Load(r + 20);
            if ((channels & 59u) == 0u)
                continue;
            const uint maskTex = AlphaParams.Load(r + 8);
            const uint s = (Materials.Load(b + 216) >> (L - 1)) & 1u;
            a = (maskTex == kWhiteTexture) ? asfloat(AlphaParams.Load(r + 12)) : 0.0f;
            if (maskTex >= kFirstRealTexture && maskTex < kMaxHeapIndex && has[s])
            {
                const uint sc = Materials.Load(b + 240 + (L - 1) * 8), of = Materials.Load(b + 244 + (L - 1) * 8);
                const float2 scale = float2(f16tof32(sc >> 16), f16tof32(sc));
                const float2 uv = uvs[s] * scale + float2(f16tof32(of >> 16), f16tof32(of));
                const float2 d1 = e1[s] * scale, d2 = e2[s] * scale;
                a = LayerTexture(maskTex, uv, abs(d1.x * d2.y - d2.x * d1.y), cone, worldArea).r *
                    asfloat(AlphaParams.Load(r + 12));
            }
            if (L == 1)
                mask1 = a;
            if (mode == 3)
                w3 = ContrastMask(a, asfloat(AlphaParams.Load(r + 24)), asfloat(AlphaParams.Load(r + 28)));
        }
        const uint s = (streams >> L) & 1u;
        const uint sc = Materials.Load(b + 168 + L * 8), of = Materials.Load(b + 172 + L * 8);
        const float2 scale = float2(f16tof32(sc >> 16), f16tof32(sc));
        const float2 uv = uvs[s] * scale + float2(f16tof32(of >> 16), f16tof32(of));
        const float2 d1 = e1[s] * scale, d2 = e2[s] * scale;
        const float det = d1.x * d2.y - d2.x * d1.y, area = abs(det);
        const uint set = Materials.Load(b + 116 + L * 4) * 40;
        const uint cTex = TextureSets.Load(set), nTex = TextureSets.Load(set + 4), mTex = TextureSets.Load(set + 8),
                   rTex = TextureSets.Load(set + 12), setFlags = TextureSets.Load(set + 28);
        if (L == 0 && has[s] && area > 1e-12f)
        {
            tx = (w1 * d2.y - w2 * d1.y) * sign(det);
            ty = (w2 * d1.x - w1 * d2.x) * sign(det);
        }
        float3 c = 1.0f;  // a missing colour texture leaves the layer colour
        float2 ln = 0.0f;
        float lr = 0.5f, lm = 0.0f;
        if (has[s])
        {
            if (cTex >= kFirstRealTexture && cTex < kMaxHeapIndex && layers > 1u)
                c = LayerTexture(cTex, uv, area, cone, worldArea).rgb;
            if (nTex >= kFirstRealTexture && nTex < kMaxHeapIndex)
                ln = LayerTexture(nTex, uv, area, cone, worldArea).rg * asfloat(TextureSets.Load(set + 32));
            if (mTex >= kFirstRealTexture && mTex < kMaxHeapIndex)
            {
                lm = LayerTexture(mTex, uv, area, cone, worldArea).r;
                anyMetal = true;
            }
            else if (mTex == kWhiteTexture || mTex == kBlackTexture)
            {
                lm = (mTex == kWhiteTexture) ? 1.0f : 0.0f;
                anyMetal = true;
            }
            if (rTex == kWhiteTexture || rTex == kBlackTexture)
                lr = (rTex == kWhiteTexture) ? 1.0f : 0.0f;
            else if (rTex >= kFirstRealTexture && rTex < kMaxHeapIndex)
                lr = LayerTexture(rTex, uv, area, cone, worldArea).r;
        }
        const float4 tint = (vcol & (1u << L)) ? float4(1.0f, 1.0f, 1.0f, 0.0f) : LayerColour(Materials.Load(b + 140 + L * 4));
        c = (setFlags & 1u) ? lerp(c, tint.rgb, tint.a) : c * tint.rgb;
        if (L == 0)
        {
            colour = c;
            nxy = ln;
            rough = lr;
            metal = lm;
            continue;
        }
        if (channels & 1u)
            colour = BlendValue(mode, colour, c, a, w3);
        if (channels & 2u)
        {
            const float aa = (mode == 3) ? w3 : a;
            if (mode == 2 || mode == 4 || mode == 5 || ((mode == 1 || mode == 3) && (channels & 4u)))
                nxy = AddNormal(nxy, ln, aa);
            else
                nxy = BlendValue(mode, float3(nxy, 0.0f), float3(ln, 0.0f), a, w3).xy;
        }
        if (channels & 8u)
            metal = BlendValue(mode, metal.xxx, lm.xxx, a, w3).x;
        if (channels & 16u)
            rough = BlendValue(mode, rough.xxx, lr.xxx, a, w3).x;
    }
    if (layers > 1u)
    {
        const uint tint = Tints.Load((Instances.Load(instance * 96 + 12) & 0xFFFFu) * 32);
        albedo = colour * float3((tint >> 16) & 0xFFu, (tint >> 8) & 0xFFu, tint & 0xFFu) / 255.0f;
    }
    if (!anyMetal)  // no real metal texture to read: a smooth, bright surface is taken as metal
        metal = saturate((dot(albedo, float3(0.2126f, 0.7152f, 0.0722f)) - 0.4f) / 0.4f);
    const float metalLike = saturate(metal) * saturate((0.6f - rough) / 0.3f);
    g_shBumpInfo = float4(metalLike, rough, float(layers), mask1);
    tx -= n * dot(tx, n);
    ty -= n * dot(ty, n);
    if (dot(tx, tx) > 0.0f && dot(ty, ty) > 0.0f)
        n = normalize(normalize(tx) * nxy.x + normalize(ty) * nxy.y + n * sqrt(saturate(1.0f - dot(nxy, nxy))));
    return metalLike;
}

// 0.38.5: the probe's look at the hit's layer records (buffer reads only), one row per frame of the crosshair ring.
uint4 LayerRecordRow(uint instance, uint row)
{
    const uint material = (Lods.Load(instance * 80) >> 13) & 0x7FFFu;
    if (material >= MaterialCount)
        return 0u.xxxx;
    const uint b = material * 288;
    uint4 v = 0u;
    if (row >= 1u && row <= 6u)  // blender 1..3: rows 1-3 flags, mode, mask texture, channels; rows 4-6 the rest
    {
        const uint i = (row - 1u) % 3u;
        const uint rec = Materials.Load(b + 224 + i * 4);
        if (rec < AlphaParamsCount)
        {
            const uint r = rec * 32;
            v = row <= 3u ? uint4(AlphaParams.Load(r), AlphaParams.Load(r + 4), AlphaParams.Load(r + 8), AlphaParams.Load(r + 20))
                          : uint4(AlphaParams.Load(r + 12), AlphaParams.Load(r + 24), AlphaParams.Load(r + 28), rec);
        }
    }
    else if (row >= 7u && row <= 10u)  // texture of layers 0..3: colour, normal, metal, roughness
    {
        [unroll] for (uint L = 0; L < 4; ++L)
            v[L] = TextureSets.Load(Materials.Load(b + 116 + L * 4) * 40 + (row - 7u) * 4);
    }
    else if (row == 11u)
        v = Materials.Load4(b + 140);
    else if (row == 12u)
        v = uint4(Materials.Load(b + 112), Materials.Load(b + 136), Materials.Load(b + 216), Materials.Load(b + 212));
    else if (row == 13u)
        v = Materials.Load4(b + 240);
    else if (row == 14u)
        v = Materials.Load4(b + 256);
    return v;
}

static const uint kScreenMemoryCells = 1u << 20;  // (address: ScreenMemoryBase, below)
// The memory cell of a spot: the object's triangle, cut into cells of about 4 cm by barycentrics (world positions are
// relative to the camera, so they can't be the key). x = cell number, y = the tag that says the cell holds this spot.
uint2 ScreenMemoryCell(uint instance, uint prim, float2 bary, float3x4 o2w)
{
    float area = 0.0f;
    const uint meshB = RecordMesh(instance) * 52;
    const uint posHandle = Meshes.Load(meshB + 0);
    if (MaterialCount != 0 && (posHandle & 0x3FFFu) >= 8)
    {
        const uint3 idx = TriangleIndices(meshB, prim);
        ByteAddressBuffer vb = ResourceDescriptorHeap[NonUniformResourceIndex(kBindlessBase + (posHandle & 0x3FFFu))];
        const uint vbase = (posHandle >> 6) & 0xFFFF00u;
        const float3 p0 = LoadPosition(vb, vbase, idx.x);
        const float3 w1 = mul((float3x3)o2w, LoadPosition(vb, vbase, idx.y) - p0);
        const float3 w2 = mul((float3x3)o2w, LoadPosition(vb, vbase, idx.z) - p0);
        area = 0.5f * length(cross(w1, w2)) / (32767.0f * 32767.0f);
    }
    const uint n = clamp(uint(sqrt(area * 2.0f) / 0.04f), 1u, 255u);
    const uint2 c = uint2(saturate(bary) * float(n));
    uint h = instance * 0x9E3779B1u;
    h = (h ^ (h >> 15) ^ prim) * 0x85EBCA6Bu;
    h = (h ^ (h >> 13) ^ (c.x | (c.y << 8) | (n << 16))) * 0xC2B2AE35u;
    h ^= h >> 16;
    const uint tag = ((h * 0x27D4EB2Fu) ^ instance ^ (prim << 7)) | 1u;
    return uint2(h & (kScreenMemoryCells - 1u), tag);
}

float3 ShadeHit(float3 origin, float3 r, float t, uint instance, uint prim, float2 bary, float3x4 o2w, float3 ambient,
                float sunScale, float2 cone)
{
    float3 albedo = float3(0.5f, 0.5f, 0.5f);
    float3 emission = 0.0f;  // 0.3.6
    float3 hn = -r;  // fallback: facing the ray
    float worldArea = 0.0f;
    float3 w1 = 0.0f, w2 = 0.0f;
    float metalLike = 0.0f;  // 0.38.0
    float3 nb = 0.0f;
    if (MaterialCount != 0)
    {
        const uint meshB = RecordMesh(instance) * 52;
        const uint3 idx = TriangleIndices(meshB, prim);
        const uint posHandle = Meshes.Load(meshB + 0);
        if ((posHandle & 0x3FFFu) >= 8)
        {
            ByteAddressBuffer vb = ResourceDescriptorHeap[NonUniformResourceIndex(kBindlessBase + (posHandle & 0x3FFFu))];
            const uint vbase = (posHandle >> 6) & 0xFFFF00u;
            const float3 p0 = LoadPosition(vb, vbase, idx.x), p1 = LoadPosition(vb, vbase, idx.y), p2 = LoadPosition(vb, vbase, idx.z);
            const float3 on = cross(p1 - p0, p2 - p0);
            if (dot(on, on) > 0.0f)
            {
                hn = normalize(mul((float3x3)o2w, on));
                if (dot(hn, r) > 0.0f) hn = -hn;  // face the incoming ray
            }
            // World-space triangle area: the transform maps SNORM units (int16 / 32767) to world units.
            w1 = mul((float3x3)o2w, p1 - p0);
            w2 = mul((float3x3)o2w, p2 - p0);
            worldArea = 0.5f * length(cross(w1, w2)) / (32767.0f * 32767.0f);
        }
        albedo = HitAlbedo(instance, meshB, idx, bary, cone.x + cone.y * t, worldArea, sunScale, emission);
        if (g_shBump)  // 0.38.0
        {
            nb = hn;
            metalLike = LayeredSurface(instance, meshB, idx, bary, w1, w2, cone.x + cone.y * t, worldArea, albedo, nb);
        }
    }
    float3 vegAlb;
    float vegAo = 1.0f;
    if (VegAlbLookup(instance, vegAlb, vegAo))  // 0.6.28: the leaves' colour as the game draws them
        albedo = vegAlb;
    else
        vegAo = 1.0f;
    float3 light = ambient;
    if (g_shHaveIncoming)
        light = g_shIncoming;
    else if (g_shUseCache)  // 0.6.3: GI hits (0.6.5: and off-screen reflection hits): the light cached at this spot, if any
    {
        float3 cached;
        const float cov = GiCacheLookupSmooth(origin + r * t, hn, cached);  // 0.6.33: was GiCacheLookup (one cell)
        const bool found = cov >= 0.05f;
        g_shCacheCov = saturate(cov);
        if (cov > 0.0f)
            light = lerp(light, cached, cov);  // 0.6.38: blended by how much was found (was: replaced when found)
        // 0.6.5: [gicache] log. 0.53.7: in the GI trace, the first hits (counter 0) and the other hits (20) are counted apart.
        const bool apart = g_shMixedCtr && g_shCacheCtr == 20u;
        const uint nT = WaveActiveCountBits(!apart), nF = WaveActiveCountBits(found && !apart);
        const uint ctr = g_shMixedCtr ? WaveActiveMin(g_shCacheCtr) : g_shCacheCtr;
        uint mT = 0u, mF = 0u;
        if (g_shMixedCtr)
        {
            mT = WaveActiveCountBits(apart);
            mF = WaveActiveCountBits(found && apart);
        }
        if (WaveIsFirstLane())
        {
            GiCache.InterlockedAdd(kGiCacheCtr + ctr, nT);
            GiCache.InterlockedAdd(kGiCacheCtr + ctr + 4u, nF);
            if (mT != 0u)
            {
                GiCache.InterlockedAdd(kGiCacheCtr + 20u, mT);
                GiCache.InterlockedAdd(kGiCacheCtr + 24u, mF);
            }
        }
    }
    light *= vegAo;  // 0.6.28: baked AO on leaves (inside a canopy), on the light that isn't the sun, as the game applies it
    const float3 ln = (g_shBump && any(nb != 0.0f)) ? nb : hn;  // 0.38.0: the lit normal (hn still places the rays)
    if ((Flags & 1u) && !(Flags & 4u))
    {
        const float3 L = SunDirectionWorld();
        const float ndl = saturate(dot(ln, L));
        if (ndl > 0.0f)
        {
            RayDesc sray;
            sray.Origin = origin + r * t + hn * 0.05f;
            sray.Direction = L;
            sray.TMin = 0.0f;
            sray.TMax = 2000.0f;
            RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> sq;
            sq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, sray);
            PROCEED_ALPHA(sq)
            if (sq.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
                light += SunIntensity * sunScale * ndl;
        }
    }
    const float3 lamps = LocalLights(origin + r * t, ln);  // 0.2.58
    g_shNormal = hn;
    g_shAlbedo = albedo;
    g_shEmission = emission;
    g_shLamps = albedo * lamps;
    g_shOther = albedo * light;
    light += lamps;
    // 0.38.0: a metal shows what its mirror direction sees, roughly bright sky above and dark below (average about 1, so
    // the per-object correction still sets the overall brightness); each facet of the normal map gets its own shade.
    if (metalLike > 0.0f)
        light *= lerp(1.0f, lerp(0.25f, 1.9f, smoothstep(-0.4f, 0.8f, reflect(r, nb).z)), metalLike);
    return albedo * light + emission;  // 0.3.6: + the material's own light
}

static const float kPi = 3.14159265f;

float Ign(float2 p)
{
    return frac(52.9829189f * frac(dot(p, float2(0.06711056f, 0.00583715f))));
}

// GGX visible-normal sample (Heitz 2018) in the tangent frame of `n`. `v` points from the surface to the camera.
float3 SampleGgxReflection(float3 n, float3 v, float alpha, float2 u)
{
    const float3 up = abs(n.z) < 0.999f ? float3(0, 0, 1) : float3(1, 0, 0);
    const float3 tx = normalize(cross(up, n));
    const float3 ty = cross(n, tx);
    const float3 ve = float3(dot(v, tx), dot(v, ty), dot(v, n));
    const float3 vh = normalize(float3(alpha * ve.x, alpha * ve.y, max(ve.z, 1e-4f)));
    const float lensq = vh.x * vh.x + vh.y * vh.y;
    const float3 t1 = lensq > 0.0f ? float3(-vh.y, vh.x, 0.0f) * rsqrt(lensq) : float3(1, 0, 0);
    const float3 t2 = cross(vh, t1);
    const float r = sqrt(u.x), phi = 2.0f * kPi * u.y;
    const float a = r * cos(phi);
    float b = r * sin(phi);
    const float sh = 0.5f * (1.0f + vh.z);
    b = (1.0f - sh) * sqrt(max(1.0f - a * a, 0.0f)) + sh * b;
    const float3 nh = a * t1 + b * t2 + sqrt(max(0.0f, 1.0f - a * a - b * b)) * vh;
    const float3 he = normalize(float3(alpha * nh.x, alpha * nh.y, max(0.0f, nh.z)));
    const float3 h = he.x * tx + he.y * ty + he.z * n;
    const float3 l = reflect(-v, h);
    return dot(l, n) > 1e-3f ? l : reflect(-v, n);
}

// 0.5.108: roughness and metalness for lighting. G-buffer types 1 and 8 (skin and hair) take their roughness from a
// material table the game's lighting shader indexes with t5.z (RT_FINDINGS "Indirect"); their t2.y is not a roughness
// (near 0 on NPC hair: mirror-sharp, very bright RT lamp highlights, the soak test's "NPC hair very shiny"). We don't
// bind that table, so they get a soft dielectric: roughness 0.5, metalness 0.
static const float kTableMaterialRough = 0.5f;
bool TableMaterial(uint2 g)
{
    const uint type = GType[g] & 15u;
    return type == 1u || type == 8u;
}
void GameRoughMetal(uint2 g, out float rough, out float metal)
{
    const float4 mat = GMat[g];
    const bool table = TableMaterial(g);
    rough = table ? kTableMaterialRough : saturate(mat.y);
    metal = table ? 0.0f : saturate(mat.z);
}

uint PackNormal(float3 n)
{
    const uint3 q = uint3(saturate(n * 0.5f + 0.5f) * 1023.0f + 0.5f);
    return q.x | (q.y << 10) | (q.z << 20);
}

float3 UnpackNormal(uint v)
{
    return float3(v & 1023u, (v >> 10) & 1023u, (v >> 20) & 1023u) / 1023.0f * 2.0f - 1.0f;
}

// 0.6.58: self-lit screens (the Reliant Medical hologram) write a G-buffer normal that has nothing to do with the
// surface: probes read N.V -0.10 and -0.19 on a disc seen head-on. Fresnel then went to its maximum (weight 0.7), the
// mirror ray hit the screen itself and GI gathered from the layer 4 cm away, so the screen glowed far brighter than the
// game draws it. A normal that is near edge-on while the depth buffer says the surface faces the camera is not usable:
// such pixels keep the game's own reflection and indirect light.
float3 DepthPosRel(int2 g, int2 gs, out float depth)
{
    g = clamp(g, int2(0, 0), gs - 1);
    depth = GDepth[g];
    const float2 uv = (float2(g) + 0.5f) / float2(gs);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(depth) * PerSceneRows[15] + PerSceneRows[16];
    return h.xyz / h.w;
}

bool JunkNormal(int2 g, float3 n)
{
    int2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    float d0, da, db;
    const float3 c = DepthPosRel(g, gs, d0);
    if (d0 <= 0.0f)
        return false;
    const float3 toCam = -c / max(length(c), 1e-4f);
    const float nv = dot(n, toCam);
    if (nv >= 0.3f)
        return false;
    // of each pair of neighbours, the one closer in depth (the other may lie past an edge)
    const float3 xa = DepthPosRel(g + int2(2, 0), gs, da) - c;
    const float3 xb = c - DepthPosRel(g - int2(2, 0), gs, db);
    const float3 tx = abs(da - d0) < abs(db - d0) ? xa : xb;
    const float3 ya = DepthPosRel(g + int2(0, 2), gs, da) - c;
    const float3 yb = c - DepthPosRel(g - int2(0, 2), gs, db);
    const float3 ty = abs(da - d0) < abs(db - d0) ? ya : yb;
    const float3 gn = cross(tx, ty);
    const float len = length(gn);
    if (len <= 1e-12f)
        return false;
    return abs(dot(gn / len, toCam)) - nv > 0.5f;
}

// Everything the composite needs about a pixel (shared by the trace and resolve passes).
struct Surface
{
    bool   valid;      // false: sky, or RT not used here (k = 0 or too faint)
    bool   keepGame;   // 0.2.31: when not valid, keep the game's value (else write no reflection)
    float3 n, view, game, w, probe;
    float  rough, k, e, viewDist, ao, ndv;
    float3 posRel;
    float  metal;      // 0.5.128: G-buffer metalness (for the probe floor on off-screen hits)
    bool   mirror;     // 0.42.7: a mirror panel the game draws dull (see LoadSurface)
};

void DumpLamps(uint dl, float3 posRel, float3 n, uint pixelChannels, float viewDist);  // 0.5.40, defined after DlAtten
Surface LoadSurface(uint2 p, uint addr)
{
    Surface sf = (Surface)0;
    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    const float2 uv = (float2(p) + 0.5f) / float2(Size);
    const uint2 g = min(uint2(uv * float2(gs)), gs - 1);
    const float depth = GDepth[g];
    sf.game = UnpackR11G11B10(GameSpec.Load(addr));
    sf.keepGame = true;
    if (depth <= 0.0f)
        return sf;
    sf.n = DecodeNormalWorld(GNormal[g].xy);
    const float4 mat = GMat[g];
    sf.rough = saturate(mat.y);
    sf.metal = saturate(mat.z);  // 0.5.128
    sf.ao = saturate(mat.x);
    const uint type = GType[g] & 15u;
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(depth) * PerSceneRows[15] + PerSceneRows[16];
    sf.posRel = h.xyz / h.w;
    bool veg = false;
    if ((SmoothTypes >> type) & 1u)
    {
        // 0.5.152: G-buffer type 2 isn't only glass: plant leaves are type 2 too (Jemison potted plant probes: family 3,
        // roughness 0.51-0.62 turned into 0, so the leaves were noisy mirrors). Ask the ray scene what is drawn here and
        // keep the game's roughness for vegetation. Only type-2 pixels pay for this camera ray.
        const uint pi = PixelInstance(sf.posRel);
        veg = pi != 0xFFFFFFFFu && (Lods.Load(pi * 80u) & 0x1Fu) == 3u;
        if (!veg)
            sf.rough *= GlassRoughScale;  // 0.2.46: thick glass (doors) reflects sharply instead of like a smudged mirror
    }
    sf.viewDist = length(sf.posRel);
    sf.view = sf.posRel / max(sf.viewDist, 1e-4f);
    const bool replaceAll = (Flags & 2u) != 0;
    // 0.5.24: art controls (replace-all mode, where the fade range is unused): FadeStart = roughness scale (lower = sharper,
    // glossier reflections), FadeEnd = strength. Starfield's floors are fairly rough dielectrics, so physically their
    // reflections are faint and blurry; the Cyberpunk-like look wants them glossier.
    // 0.5.154: not on leaves (see below).
    // 0.5.198: both boosts fade out on rough surfaces (original roughness 0.3 -> 0.5): a dark rug (roughness 0.49) was made
    // semi-gloss (0.27) and, being nearly black, showed the room as a sheen. Polished floors (0.1-0.25) keep the full boost.
    // 0.37.15: fades from 0.2 to 0.35 (was 0.3 to 0.5): MAST's satin floors (roughness 0.31-0.37) still got almost the full
    // boost and turned into mirrors of our off-screen shading (owner: "reflections are crazy bad", probes 22:54).
    // 0.43.16: menu Maximum (strength FadeEnd above 3.5, up to 8) lets the boost reach rough surfaces too: the fade-out range moves
    // from roughness 0.2-0.35 to 0.75-1.0 as the strength goes from 3.5 to 6.5. Low and Normal (3 and below) are unchanged.
    // 0.45.1: spread evenly over the 10 menu levels (strength 1.5 at level 1 to 8.0 at level 10); it started at 3.5, which made
    // level 4 -> 5 a big jump (rough surfaces joined all at once).
    const float wideBoost = replaceAll ? saturate((FadeEnd - 1.5f) / 6.5f) : 0.0f;
    const float boostFade = 1.0f - smoothstep(lerp(0.2f, 0.75f, wideBoost), lerp(0.35f, 1.0f, wideBoost), sf.rough);
    if (replaceAll && type != 1 && type != 8 && !veg)
        sf.rough *= lerp(1.0f, lerp(saturate(FadeStart), 1.0f, saturate(mat.z)), boostFade);  // 0.5.27: non-metals only (metals turned into dark, smeary mirrors)
    // 0.42.7: mirrors. A research station's washroom mirrors are metal 0.98, roughness 0.15 (probe 21:23): dull, smeared
    // panels (owner: "supposed to be mirrors"). Pure metal between 0.1 and 0.2 rough reflects sharply, and its off-screen
    // hits are no darker than on screen (TraceGlossy). Smoother metals (copper mirrors, 0.06) are left as they were.
    sf.mirror = replaceAll && type != 1 && type != 8 && !veg && sf.metal >= 0.95f && sf.rough >= 0.1f && sf.rough <= 0.2f;
    if (sf.mirror)
        sf.rough *= 0.3f;
    // 0.6.23: specular anti-aliasing. A polished panel with a fine bumpy normal map (owner probes: metal, roughness
    // 0.06-0.08, video 02:31) sparkled around the bright light strips it reflects: the bumps are smaller than a pixel, so
    // with the camera jitter each pixel's normal (and its mirror ray) changed every frame, hitting the strip or missing
    // it. The game hides this with blurry reflections. Where the normals of neighbouring pixels on the same surface
    // disagree, the roughness is widened by that spread (Kaplanyan-style: alpha^2 += 2 x variance, capped), so those
    // pixels get a soft, filtered reflection instead of a sharp, noisy one. Flat or gently curved surfaces keep theirs.
    if (type != 1 && type != 8 && !veg)
    {
        float3 nsum = sf.n;
        float cnt = 1.0f;
        const int2 offs[4] = { int2(1, 0), int2(-1, 0), int2(0, 1), int2(0, -1) };
        [unroll] for (uint i = 0; i < 4; ++i)
        {
            const uint2 gq = uint2(clamp(int2(g) + offs[i], int2(0, 0), int2(gs) - 1));
            const float dq = GDepth[gq];
            if (dq > 0.0f && abs(dq - depth) < 0.02f * depth)
            {
                nsum += DecodeNormalWorld(GNormal[gq].xy);
                cnt += 1.0f;
            }
        }
        if (cnt >= 3.0f)
        {
            const float variance = saturate(1.0f - length(nsum / cnt));  // 0 when they all agree
            const float a2 = sf.rough * sf.rough * sf.rough * sf.rough + min(2.0f * variance, 0.1f);
            sf.rough = max(sf.rough, sqrt(sqrt(a2)));
        }
    }
    if (type == 1 || type == 8 || JunkNormal(int2(g), sf.n))
        sf.k = 0.0f;  // 0.6.58: or an unusable normal (self-lit screens). skin/hair-like: the game's shader takes their roughness from a table; leave them to the game
    else
        sf.k = replaceAll ? 1.0f : 1.0f - smoothstep(FadeStart, max(FadeEnd, FadeStart + 1e-3f), sf.rough);
    if (sf.k <= 0.0f)
        return sf;
    sf.keepGame = !replaceAll;  // from here on, a skipped pixel gets no reflection in replace-all mode
    const float3 albedo = GAlbedo[g].rgb;
    const float3 f0 = lerp((type == 3 ? 0.028f : 0.04f).xxx, albedo, mat.z);
    sf.ndv = saturate(dot(sf.n, -sf.view));
    const float fres = pow(1.0f - sf.ndv, 5.0f);
    const float3 f0r = f0 + (max((1.0f - sf.rough).xxx, f0) - f0) * fres;
    const float2 ab = BrdfLut.SampleLevel(LinearClamp, float2(sf.ndv, clamp(sf.rough, 0.045f, 0.95f)), 0).xy;
    sf.w = max(f0r * ab.x + ab.y, 1e-4f);
    // 0.5.154: leaves get no gloss or strength boost, and a third of the weight. Jemison atrium at night: the trees
    // "glow" and Numpad 0 (reflections off) was the only toggle that darkened them. Probe: leaf roughness 0.71 was boosted
    // to 0.39, and the reflection added 16x the game's own leaf specular (0.04 vs 0.0025 HDR). A leaf card inside a canopy
    // sees mostly other leaves; the game's foliage shading keeps its specular faint.
    if (veg)
        sf.w *= 0.33f;
    else if (replaceAll)
        sf.w = min(sf.w * lerp(1.0f, lerp(max(FadeEnd, 0.0f), 1.0f, saturate(mat.z)), boostFade), 1.0f.xxx);  // 0.5.24 strength; 0.5.27: non-metals only; 0.5.198: faded on rough
    // 0.43.8: owner asked for one dark floor material (probe 19:56: material 99, family 0, texture set 210; G-buffer
    // roughness 0.318, metal 0, albedo 0.032) to reflect about 25% more. The camera ray that names the material runs
    // only for pixels that look like it.
    if (!veg && sf.metal < 0.1f && sf.rough > 0.25f && sf.rough < 0.4f && max(albedo.r, max(albedo.g, albedo.b)) < 0.06f)
    {
        const uint fi = PixelInstance(sf.posRel);
        if (fi != 0xFFFFFFFFu)
        {
            const uint fd = Lods.Load(fi * 80u);
            const uint fam = fd & 0x1Fu, fmat = (fd >> 13) & 0x7FFFu;
            // 0.43.9: x1.5 (owner: "even better, make it 50%"), and a second floor (probe 20:02, family 7, material 181,
            // roughness 0.329, albedo 0.05).
            // 0.43.10: the family 7 floor x2.0 (owner).
            if (fam == 0u && fmat == 99u)
                sf.w = min(sf.w * 1.5f, 1.0f.xxx);
            else if (fam == 7u && fmat == 181u)
                sf.w = min(sf.w * 2.0f, 1.0f.xxx);
            // 0.44.9-0.44.16: the Astral Lounge floor textures (probes: family 7, materials 117 and 125, roughness 0.30-0.32, albedo 0.05,
            // weight 0.055-0.123). 0.44.17 (owner: "half way between here and maximum"): both get weight x20 (cap 1.0) and roughness x0.3.
            else if (fam == 7u && (fmat == 117u || fmat == 125u))
            {
                sf.w = min(sf.w * 20.0f, 1.0f.xxx);
                sf.rough *= 0.3f;  // the trace and the blur both use sf.rough
            }
        }
    }
    // 0.2.34: fade (not cut) faint reflections: the weight follows the viewing angle, so on a flat wall a hard
    // threshold made a visible circle (RT inside, nothing outside). Faint pixels fade to the game's value.
    const float wmax = max(sf.w.r, max(sf.w.g, sf.w.b)) * sf.k;
    // 0.2.37: MinWeight 0 (replace-all default) traces every pixel: a faint cut-off still drew a ring near the
    // camera on floors (looking down = low Fresnel), with the game's reflection inside it.
    const float ramp = MinWeight > 0.0f ? smoothstep(0.5f * MinWeight, 1.5f * MinWeight, wmax) : 1.0f;
    if (ramp <= 0.0f)
    {
        sf.keepGame = true;
        return sf;
    }
    sf.k *= ramp;
    sf.e = Exposure();
    sf.probe = sf.game / (sf.w * sf.e);
    if (Flags & 8192u)
        sf.w = 1.0f.xxx;  // 0.5.72: reflection source view: full weight so the source colours show
    sf.valid = true;
    return sf;
}

// Lagarde & de Rousiers 2014 specular occlusion from AO (the game's own term is folded into `probe` on misses).
float SpecularOcclusion(float ndv, float ao, float rough)
{
    return saturate(pow(max(ndv + ao, 1e-4f), exp2(-16.0f * rough - 1.0f)) - 1.0f + ao);
}

// 0.2.34: `q` is the trace-grid position (TraceScale x TraceScale pixels per ray); the traced pixel inside the block
// rotates every frame so the upsample (and DLSS) sees every pixel over time.
uint2 TraceSize()
{
    return (Size + TraceScale - 1) / TraceScale;
}

// 0.5.92: the traced pixel inside a trace cell for a frame. 2x2: the 4 pixels in turn; 4x4 (Medium/Low GI): the 16 in
// a Bayer order so any 4 frames in a row spread across the cell.
uint2 TraceJitter(uint frame)
{
    if (TraceScale <= 1) return uint2(0, 0);
    if (TraceScale == 2)
    {
        // 0.74.1: half-rate reflections (SmoothTypes bit 31, only the reflection passes set it) trace the same pixel of the
        // block every frame: taking the 4 in turn made reflections visibly move (owner).
        if (SmoothTypes >> 31) return uint2(0, 0);
        const uint f = frame & 3u;
        return uint2(f & 1u, f >> 1);
    }
    static const uint kBayer[16] = { 0, 10, 2, 8, 5, 15, 7, 13, 1, 11, 3, 9, 4, 14, 6, 12 };
    const uint b = kBayer[frame & 15u];
    return min(uint2(b & 3u, b >> 2), (TraceScale - 1).xx);
}

// 0.5.75: per-object shading correction (after the reflection-ray dump: Size.x * Size.y * 48 + 1280, 16 B per instance
// record: RGB = the game's on-screen colour / our shading of the same point, A = 1 once learned). Our shading of a hit
// (sun, the game's lamps, ambient, glow) is duller than the game's lit image; hits that were on screen take the image's
// colour, so reflections switched from bright to dull at the edge of the screen's reach: a circle that moved with the
// camera. On-screen hits teach each object its correction; off-screen hits use it, so both sides match.
static const uint kShadeCacheCap = 1u << 19;
uint ShadeCacheAddr(uint inst) { return Size.x * Size.y * 48u + 1280u + inst * 16u; }
// 0.40.0: the glossy trace's screen memory, after the correction cache and glow memory (2^19 x 16 B each).
#define TraceMemoryBase (Size.x * Size.y * 48u + 1280u + (1u << 19) * 32u)

// 0.5.109: glow memory. Video screens (material family 7) read black in the G-buffer, so our shading of an off-screen hit
// on one is black: no screen in reflections or GI once it leaves the view. On-screen hits now also learn each object's
// glow: the part of its on-screen colour that our shading can't explain even with the largest correction (x8). Off-screen
// hits add it back. Entry: rgb glow (image / exposure), w = the object's LOD material dword (a reused record slot holding
// another object doesn't inherit the glow).
// 0.5.110: which trace cells learn the correction / glow this frame: whole 8x8 blocks (one thread group), 1 block in 16,
// rotating. 0.5.75-0.5.109 picked 1 cell in 16 inside every block, so every group waited for its few learners (GI went
// from about 3 to 4-7.5 ms with the 0.5.109 glow learning).
bool LearnThisFrame(uint2 q)
{
    const uint2 b = q >> 3;
    return ((b.x + b.y * 5u) & 15u) == (Frame & 15u);
}
// 0.5.116: family 7 screens play their video by switching material every frame (the 0.5.115 glass ring: instance 3398,
// materials 372, 408, 358, 434, ...), so for them the tag leaves the material bits (13+) out, or the entry never matched.
// 0.5.117: ...and every video frame is a separate instance record too (probes: instances 2977, 3111, 3072, 3146, same mesh
// 9049, same place). For family 7 the entry is keyed by the instance's world position (0.5 m cells) instead of its index,
// so all frames of one screen share one entry.
uint GlowPosHash(uint inst)
{
    const int3 c = int3(floor(asfloat(Instances.Load3(inst * 96u + 32u)) * 2.0f));
    uint h = asuint(c.x) * 73856093u ^ asuint(c.y) * 19349663u ^ asuint(c.z) * 83492791u;
    h ^= h >> 16; h *= 0x7feb352du; h ^= h >> 15; h *= 0x846ca68bu; h ^= h >> 16;
    return h;
}
bool GlowByPlace(uint inst) { return (Lods.Load(inst * 80u) & 0x1Fu) == 7u; }
uint GlowSlot(uint inst) { return GlowByPlace(inst) ? (GlowPosHash(inst) & (kShadeCacheCap - 1u)) : inst; }
uint GlowTag(uint inst)
{
    const uint lod = Lods.Load(inst * 80u);
    return ((lod & 0x1Fu) == 7u ? (GlowPosHash(inst) | 0x40000000u) : lod) | 0x80000000u;
}
// 0.5.146: only surfaces that can make light learn a glow: standard materials with emission flags (+16), the video-screen
// family 7, and families whose materials we can't read (shaded as a grey placeholder, so "brighter than ours" is all we
// know). Never vegetation (family 3) or a standard material without emission. Probes in Jemison: a tree under spotlights
// our lamps don't reach shaded at ~0.01 while the screen showed ~0.3, so it learned a "glow" and lit its surroundings
// yellow-green through GI; a gold metal lattice (no diffuse colour, so our shading is black) learned one too, and the
// gold trim reflecting it fizzed between that and the real on-screen colour.
bool GlowEligible(uint inst)
{
    const uint lod = Lods.Load(inst * 80u);
    const uint family = lod & 0x1Fu;
    if (family == 3u)
        return false;
    if (family == 0u)
    {
        const uint material = (lod >> 13) & 0x7FFFu;
        return material < MaterialCount && Materials.Load(material * 288u + 16u) != 0u;
    }
    return true;
}
void LearnGlow(uint addr, uint inst, float3 radiance, float3 ours, float k, float rate)
{
    if (!GlowEligible(inst))
        return;
    const uint tag = GlowTag(inst);
    // 0.5.112: families whose materials we can't read (not 0 standard, not 3 vegetation) are shaded as a grey placeholder,
    // so "8x our shading" could out-shine a bright screen (a family 12 screen at HDR 2.9 / 1.0 / 3.4 never learned a glow).
    // For them the glow is simply what our shading misses.
    const uint family = Lods.Load(inst * 80u) & 0x1Fu;  // 0.5.117: from the record (the tag may be a position key)
    const float maxCorr = (family == 0u || family == 3u) ? 8.0f : 1.0f;
    const float3 g = max(radiance - maxCorr * max(ours, 0.0f) - k, 0.0f);
    const uint4 old = Rad.Load4(addr);
    float3 nu;
    if (old.w == tag && all(isfinite(asfloat(old.xyz))))
        nu = lerp(asfloat(old.xyz), g, rate);
    else if (any(g > 0.0f))
        nu = g;
    else
        return;
    if (all(isfinite(nu)))
        Rad.Store4(addr, uint4(asuint(nu), tag));
}
float3 GlowOf(uint addr, uint inst)
{
    if (!GlowEligible(inst))
        return 0.0f;  // 0.5.146 (also drops glows learned before)
    const uint4 v = Rad.Load4(addr);
    const float3 g = asfloat(v.xyz);
    return (v.w == GlowTag(inst) && all(isfinite(g))) ? max(g, 0.0f) : 0.0f;
}
uint ReflGlowAddr(uint inst) { return ShadeCacheAddr(kShadeCacheCap) + GlowSlot(inst) * 16u; }  // after the correction cache
// 0.6.36: screen level. Objects that can't glow (GlowEligible false) never use their glow slot, so it holds their average
// colour on screen instead (same tag; GlowOf ignores it for them). Off-screen reflection hits on an object seen recently
// are kept near that level. Owner video 21:38, a copper wall (material 404) reflecting the floor behind the player
// (instance 35419, material 29, albedo 0.03): our shading was exactly 0 where the light cache had a dark cell and ~0.6
// (x8 correction) where it had none, so the reflected floor was black and flickered in cell-sized squares even with a
// still camera, while that floor shows ~0.05 HDR on screen.
void LearnLevel(uint addr, uint inst, float3 radiance)
{
    if (GlowEligible(inst) || !all(isfinite(radiance)))
        return;
    const uint tag = GlowTag(inst);
    const uint4 old = Rad.Load4(addr);
    const float3 nu = (old.w == tag && all(isfinite(asfloat(old.xyz)))) ? lerp(asfloat(old.xyz), radiance, 0.03f) : radiance;  // 0.37.42: one write a frame (0.6.36: 0.1)
    Rad.Store4(addr, uint4(asuint(max(nu, 0.0f)), tag));
}
bool LevelOf(uint addr, uint inst, out float3 level)
{
    level = 0.0f;
    if (GlowEligible(inst))
        return false;
    const uint4 v = Rad.Load4(addr);
    level = asfloat(v.xyz);
    return v.w == GlowTag(inst) && all(isfinite(level));
}

// 0.6.34: the game's reflection around a pixel (3x3 taps 8 px apart, same depth within 5%), as a probe value. With its
// cubemaps blanked, the game's own reflection is mostly its low-resolution screen-space pass: blocks several pixels wide.
// The per-pixel value fed the floor and cap of off-screen hits and their ambient, and pasted those blocks into ours: owner
// video 21:24, a polished copper panel (material 530) reflecting walls 8-10 m away showed moving squares; 3 of 5 probes
// used exactly the game's value.
float3 SmoothProbe(uint2 p, Surface sf)
{
    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    const float2 sc = float2(gs) / float2(Size);
    const float d0 = GDepth[min(uint2((float2(p) + 0.5f) * sc), gs - 1)];
    float3 sum = sf.game * 2.0f;
    float wsum = 2.0f;
    [unroll] for (int ty = -1; ty <= 1; ++ty)
    [unroll] for (int tx = -1; tx <= 1; ++tx)
    {
        if (tx == 0 && ty == 0)
            continue;
        const int2 q = clamp(int2(p) + int2(tx, ty) * 8, int2(0, 0), int2(Size) - 1);
        const float d = GDepth[min(uint2((float2(q) + 0.5f) * sc), gs - 1)];
        if (d <= 0.0f || abs(d - d0) > 0.05f * d0)
            continue;
        sum += UnpackR11G11B10(GameSpec.Load(uint(q.y) * PitchBytes + uint(q.x) * 4u));
        wsum += 1.0f;
    }
    return (sum / wsum) / (sf.w * sf.e);
}

// 0.6.102: video screens learn from the camera view. A screen's glow (what lights the room and what an off-screen
// reflection of it shows) was only learned when a reflection or GI ray happened to hit it while it was also visible, 1
// block in 16 per frame, so most screens learned slowly or never. Now a few cells a frame look straight at pixel p: if
// the nearest thing there is a screen (family 7) and last frame's image holds that distance (screens are drawn as a
// see-through layer, marked -(distance + 10)), its colour goes into the screen's glow. A small weight per sample
// averages the whole picture and follows the video within a fraction of a second.
// 0.6.106: in passes of their own (ScreenLearnRefl / ScreenLearnGi at the end of this file). Built into the reflection
// and GI shaders (0.6.102-0.6.105) every load hang had it there, also when switched off; 0.6.105's hang was in the
// reflection trace.
bool ScreenSeen(uint2 p, out uint inst, out float3 c)
{
    inst = 0u;
    c = 0.0f;
    const float2 uv = (float2(p) + 0.5f) / float2(Size);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + PerSceneRows[15] + PerSceneRows[16];
    RayDesc sr;
    sr.Origin = PerSceneRows[0].xyz;
    sr.Direction = normalize(h.xyz / h.w);
    sr.TMin = 0.2f;
    sr.TMax = 80.0f;
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> sq;
    sq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x09u, sr);
    sq.Proceed();
    if (sq.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        return false;
    inst = sq.CommittedInstanceID();
    if (inst >= kShadeCacheCap || !GlowByPlace(inst))
        return false;
    const uint2 d = PrevFrame.Load2((p.y * Size.x + p.x) * 8);
    float dist = asfloat(d.y);
    if (dist < -5.0f)
        dist = -dist - 10.0f;
    if (abs(dist - sq.CommittedRayT()) > 0.03f * sq.CommittedRayT() + 0.15f)
        return false;
    const float e = max(Exposure(), 1e-6f);
    c = max(UnpackR11G11B10(d.x) / e - 0.02f / e, 0.0f);
    return all(isfinite(c));
}
void ScreenGlowBlend(uint addr, uint inst, float3 c)
{
    const uint tag = GlowTag(inst);
    const uint4 old = Rad.Load4(addr);
    const float3 nu = (old.w == tag && all(isfinite(asfloat(old.xyz)))) ? lerp(asfloat(old.xyz), c, 0.04f) : c;
    Rad.Store4(addr, uint4(asuint(nu), tag));
}

// 0.49.3: how far (in pixels) this surface point has moved on screen since last frame. A reflection kept from last
// frame only belongs here while the view is still: the trace blend below is at the same screen spot, so on a floor
// (same distance while turning) old reflections stayed stuck to the screen as ghost copies. 1000 = no last camera.
float ReflScreenMotion(float3 posRel, uint2 p)
{
    if (!(Flags & 64u))
        return 1000.0f;
    const uint prev = asuint(GlassStrength);
    const float3 pr = PerSceneRows[0].xyz + posRel - asfloat(Rad.Load3(prev));
    const float4 clip = pr.x * asfloat(Rad.Load4(prev + 80)) + pr.y * asfloat(Rad.Load4(prev + 96)) +
                        pr.z * asfloat(Rad.Load4(prev + 112)) + asfloat(Rad.Load4(prev + 128));
    if (!(clip.w > 1e-4f))
        return 1000.0f;
    const float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
    return length(uvp * float2(Size) - (float2(p) + 0.5f));
}

// 0.49.4: a reflection cell keeps roughness (8 bits) and how far its ray travelled (8 bits, 0.1 m..1 km, 3.7% steps)
// in the high half of .y. The distance lets ReflTemporal follow the reflected image while the view moves.
uint ReflPackRoughHit(float rough, float hit)
{
    const uint r = uint(saturate(rough) * 255.0f + 0.5f);
    const uint h = uint(saturate(log2(max(hit, 0.1f) * 10.0f) / log2(10000.0f)) * 255.0f + 0.5f);
    return (r | (h << 8)) << 16;
}
float ReflRough(uint y) { return float((y >> 16) & 255u) / 255.0f; }
float ReflHit(uint y) { return 0.1f * exp2(float(y >> 24) / 255.0f * log2(10000.0f)); }

void TraceGlossy(uint2 q)
{
    const uint2 ts = TraceSize();
    if (q.x >= ts.x || q.y >= ts.y)
        return;
    const uint radAddr = (q.y * ts.x + q.x) * 16;
    const uint2 jitter = TraceJitter(Frame);  // 0.5.92
    const uint2 p = min(q * TraceScale + jitter, Size - 1);
    const uint addr = p.y * PitchBytes + p.x * 4;
    Surface sf = LoadSurface(p, addr);
    g_llShadowCap = sf.rough >= 0.3f ? 0u : 4u;  // 0.6.40
    if (!sf.valid)
    {
        Rad.Store4(radAddr, uint4(0, 0, 0, 0));  // view dist 0 = no sample here
        return;
    }
    // 0.6.97 (P11): a rough surface (roughness >= 0.4) traces every other frame in a checkerboard. In between, last
    // frame's sample for this cell stays in place, but only if it still fits: same distance (1%) and facing. Anything
    // that moved or came into view fails that test and traces as before. Not for the probe's crosshair cell.
    const float motion = ReflScreenMotion(sf.posRel, p);  // 0.49.3
    // 0.50.0 (P54): with the view still, very rough surfaces (>= 0.5) trace one frame in four, and fairly rough ones
    // (0.3 to 0.4) every other frame. (Flags bit 30 = as before, benchmark test step.)
    const bool still = (Flags & (1u << 30)) == 0u && motion < 0.25f;
    bool skipNow = motion < 2.0f && sf.rough >= 0.4f && ((q.x + q.y + Frame) & 1u);
    if (still && sf.rough >= 0.5f)
        skipNow = ((q.x + 2u * q.y + Frame) & 3u) != 0u;
    else if (still && sf.rough >= 0.3f)
        skipNow = ((q.x + q.y + Frame) & 1u) != 0u;
    // 0.55.1: ReflTemporal marks character cells (top bit of last frame's history normal). Both ways of keeping an old value
    // below judge movement from the camera alone, so a character moving under a still view trailed behind itself.
    const bool charCell = (Flags & 64u) && (Rad.Load(GlassDepthIndex + radAddr + 12u) >> 31) != 0u;
    if (!FeatNoRayReuse && !charCell && skipNow && !((Flags & 32u) && all(q == (Size / 2) / TraceScale)))
    {
        const uint4 last = Rad.Load4(radAddr);
        const float lastDist = asfloat(last.z);
        if (lastDist > 0.0f && abs(lastDist - sf.viewDist) < 0.01f * sf.viewDist &&
            dot(UnpackNormal(last.w), sf.n) > 0.97f && abs(ReflRough(last.y) - sf.rough) < 0.05f)
            return;
    }
    sf.probe = SmoothProbe(p, sf);  // 0.6.34: misses, the off-screen floor and cap, and hit ambient use the smoothed value
    const float alpha = max(sf.rough * sf.rough, 1e-3f);
    // 0.6.32: a hashed start per pixel plus an R2 step per frame. Was two interleaved-gradient-noise values: a fixed diagonal
    // screen pattern whose two numbers were correlated. On a polished counter (owner video and probes, material 482,
    // roughness 0.06-0.11, raw to DLSS-RR) reflecting a thin light strip, the pattern decided which pixels' rays caught the
    // strip: a regular halftone of dots, the same size near and far, that RR kept as detail and that swam as the camera
    // moved. Uncorrelated per pixel, it is noise RR can resolve; the R2 step still spreads each pixel's rays over time.
    const uint hp = GiHashU(p.x * 0x8da6b343u ^ p.y * 0xd8163841u ^ 0x5bd1e995u ^ (7u * 0x9E3779B1u));  // 0.46.10: the 7 keeps the old pattern
    const float2 u = frac(float2(float(hp >> 16), float(hp & 0xFFFFu)) * (1.0f / 65536.0f) +
                          float((Frame + 7u * 1009u) & 4095u) * float2(0.7548777f, 0.5698403f));
    const float3 r = sf.rough < 0.03f ? reflect(sf.view, sf.n) : SampleGgxReflection(sf.n, -sf.view, alpha, u);
    RayDesc ray;
    ray.Origin = PerSceneRows[0].xyz + sf.posRel + sf.n * (0.05f + sf.viewDist * 0.002f);
    ray.Direction = r;
    ray.TMin = 0.0f;
    // 0.6.97 (P10): rough surfaces blur what they reflect, so their rays need not reach as far. Full length up to
    // roughness 0.2, 40 m from 0.55 up; a ray that ends short uses the smoothed probe like any miss.
    ray.TMax = FeatNoShortRays ? MaxDistance : lerp(MaxDistance, min(MaxDistance, 40.0f), smoothstep(0.2f, 0.55f, sf.rough));
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
    // 0.5.33: skip self-hits. Past the game's level-of-detail switch the drawn surface is a simpler mesh than our RT copy,
    // centimetres apart on curved shapes, so the ray started inside our copy and hit its inner face: copper columns
    // reflected copper (deep red) beyond a circle around the camera. A back-face hit close to the start is passed through.
    // 0.5.76: ...and a FRONT-face hit close to the start that lies parallel to the surface (its own copy, in front of the
    // game's simpler distant model). Ryujin lobby probe: a wall 12 m away reflected itself (hit at 0.01 m, same object),
    // so beyond that distance the wall showed no reflection: the "circle" that grew as you walked in. Objects standing
    // on the surface face another way and still reflect.
    const float selfGap = 0.1f + sf.viewDist * 0.02f;
    [loop] for (uint tries = 0; tries < 4; ++tries)
    {
        rq.TraceRayInline(Scene, RAY_FLAG_NONE, kReflectMask, ray);  // 0.5.121
        PROCEED_ALPHA_NOPLAYER(rq)
        if (tries < 3 && rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && (rq.CommittedRayT() < selfGap || UNDERSIDE_OF_STANDIN(rq)))
        {
            bool skip = !rq.CommittedTriangleFrontFace();
            if (!skip)
            {
                const float3 hn = GeometricNormal(rq.CommittedInstanceID(), rq.CommittedPrimitiveIndex(),
                                                  rq.CommittedObjectToWorld3x4(), r);
                skip = abs(dot(hn, sf.n)) > 0.8f;
            }
            if (skip)
            {
                ray.TMin = rq.CommittedRayT() + 0.01f;
                continue;
            }
        }
        break;
    }
    float3 radiance = sf.probe;  // miss: what the game's probe sees in that direction
    bool onScreen = false;
    uint lookup = 0u;  // 0.5.73 (source view): 1 = off screen, 2 = on screen but unusable there, 3 = distance mismatch
    if (rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && (Flags & 320u) == 320u)
    {
        // 0.4.4: a hit that was visible last frame takes its real lit colour from last frame's image (the GI capture),
        // like screen-space reflections: no per-ray shadow tests, so room reflections stop crawling. Off-screen hits
        // (and those behind glass or smoke, marked unusable in the capture) are ray-traced as before.
        const uint prev = asuint(GlassStrength);
        const float3 pr = ray.Origin + r * rq.CommittedRayT() - asfloat(Rad.Load3(prev));
        const float4 clip = pr.x * asfloat(Rad.Load4(prev + 80)) + pr.y * asfloat(Rad.Load4(prev + 96)) +
                            pr.z * asfloat(Rad.Load4(prev + 112)) + asfloat(Rad.Load4(prev + 128));
        lookup = 1u;
        if (clip.w > 1e-4f)
        {
            const float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
            if (all(uvp >= 0.0f) && all(uvp < 1.0f))
            {
                const uint2 pp = min(uint2(uvp * float2(Size)), Size - 1);
                const uint2 d = PrevFrame.Load2((pp.y * Size.x + pp.x) * 8);
                const float expect = length(pr);
                lookup = PrevDistance(d.y) < 0.0f ? 2u : 3u;
                // 0.5.186: a coarse stand-in (hit group 3: ground tiles, giant blocks) sits up to a metre or more off what the game
                // draws, so the screen pixel never matched: an Akila puddle reflected the bare tile lit by our lamps (HDR 8.6 vs
                // the game's 0.1), a bright "cylinder". For those, the real ground on screen near that distance is used.
                const bool standIn = rq.CommittedInstanceContributionToHitGroupIndex() == 3u;
                if (abs(PrevDistance(d.y) - expect) < (standIn ? 0.1f * expect + 2.0f : 0.03f * expect + 0.1f))
                {
                    radiance = UnpackR11G11B10(d.x) / max(sf.e, 1e-6f);
                    // 0.41.6: not video screens (family 7): their picture moves, so a remembered spot is from another moment.
                    if (!standIn && asfloat(d.y) > 0.0f && (Lods.Load(rq.CommittedInstanceID() * 80) & 0x1Fu) != 7u)
                    // 0.40.0 (P35): remember how this spot looks on screen
                    {
                        const uint2 mem = ScreenMemoryCell(rq.CommittedInstanceID(), rq.CommittedPrimitiveIndex(),
                            rq.CommittedTriangleBarycentrics(), rq.CommittedObjectToWorld3x4());
                        const uint memAddr = TraceMemoryBase + mem.x * 8u;
                        const uint2 old = Rad.Load2(memAddr);
                        const float3 keep = (old.x == mem.y) ? lerp(UnpackR11G11B10(old.y), radiance, 0.25f) : radiance;
                        Rad.Store2(memAddr, uint2(mem.y, PackR11G11B10(keep)));
                    }
                    // 0.5.75: learn this object's correction on 1 pixel in 16 per frame (rotating), and not from smoke-
                    // covered pixels (their colour is the smoke's, not the object's).
                    const uint inst = rq.CommittedInstanceID();
                    if (inst < kShadeCacheCap && asfloat(d.y) > 0.0f && LearnThisFrame(q))
                    {
                        const float pix = PixelAngle() * float(TraceScale);
                        const float3 ours = ShadeHit(ray.Origin, r, rq.CommittedRayT(), inst, rq.CommittedPrimitiveIndex(),
                            rq.CommittedTriangleBarycentrics(), rq.CommittedObjectToWorld3x4(), sf.probe * ProbeAmbient,
                            1.0f / max(sf.e, 1e-6f), float2(sf.viewDist * pix, pix + 0.25f * alpha));
                        const float k = 0.02f / max(sf.e, 1e-6f);  // keeps the ratio sane on very dark points
                        // 0.5.189: floor 1/64 (was 1/4). Bar probes (Cydonia): objects under a bar shaded 7.6-16 HDR by us (lamps at
                        // hits are unshadowed) against 0.065 on screen; at 1/4 the off-screen colour stayed ~30x too bright, so the
                        // glossy panels flickered between the two as hits went on and off screen.
                        const float3 ratio = clamp((radiance + k) / (max(ours, 0.0f) + k), 1.0f / 64.0f, 8.0f);
                        // 0.37.43: video screens learn from every cell (hundreds a frame, so a small step is still a quick picture
                        // average; at 10% it was the last few spots and a light strip in a mirror flickered 100x); the rest
                        // learn in the winner's block below.
                        if (GlowByPlace(inst))
                            LearnGlow(ReflGlowAddr(inst), inst, radiance, ours, k, 0.003f);  // 0.5.109; 0.37.44: was 0.1
                        if (all(isfinite(ratio)))
                        {
                            const uint ca = ShadeCacheAddr(inst);
                            const float4 old = asfloat(Rad.Load4(ca));
                            // 0.6.35: .w = 1 + the frame it was last learned (low 16 bits), so the off-screen probe floor can tell a
                            // fresh match from one left by an instance id that has since been reused.
                            const float stamp = 1.0f + float(Frame & 0xFFFFu);
                            // 0.37.38: one write an object per frame (the first cell to claim the frame's stamp), 3% in log
                            // space. Thousands of cells cover one object, each frame other ones (rotating blocks): every
                            // one writing, the value was that frame's spots however small the step (probe recordings).
                            if (old.w != stamp)
                            {
                                uint orig;
                                Rad.InterlockedCompareExchange(ca + 12u, asuint(old.w), asuint(stamp), orig);
                                if (orig == asuint(old.w))
                                {
                                    const float3 nu = (old.w > 0.5f && all(isfinite(old)))
                                        ? exp(lerp(log(clamp(old.rgb, 1.0f / 64.0f, 8.0f)), log(ratio), 0.03f))
                                        : sqrt(ratio);
                                    Rad.Store3(ca, asuint(nu));
                                    // 0.37.42: the screen level too only from the winner: rays fully dark in our shading
                                    // take 0.5 x this, and written by every cell it swung 2-3x a frame (probe recording).
                                    LearnLevel(ReflGlowAddr(inst), inst, radiance);  // 0.6.36
                                    // 0.37.43: the glow too: one object's swung 100x a frame (a teal light strip in a copper
                                    // mirror, probe recording), written by every cell, each from another spot.
                                    if (!GlowByPlace(inst))
                                        LearnGlow(ReflGlowAddr(inst), inst, radiance, ours, k, 0.03f);
                                }
                            }
                        }
                    }
                    radiance *= SpecularOcclusion(sf.ndv, sf.ao, sf.rough);
                    onScreen = true;
                }
                // 0.5.118: family 7 screens draw their picture as a transparent layer over a black panel, so their pixels
                // are marked covered (-(dist + 10)) and never taught the glow. For them, a covered pixel at the right
                // distance teaches it (the colour is the picture, which is what should light the room).
                if (asfloat(d.y) < -5.0f && abs(-asfloat(d.y) - 10.0f - expect) < 0.03f * expect + 0.1f)
                {
                    const uint inst = rq.CommittedInstanceID();
                    if (inst < kShadeCacheCap && GlowByPlace(inst) && LearnThisFrame(q))
                    {
                        const float pix = PixelAngle() * float(TraceScale);
                        const float3 ours = ShadeHit(ray.Origin, r, rq.CommittedRayT(), inst, rq.CommittedPrimitiveIndex(),
                            rq.CommittedTriangleBarycentrics(), rq.CommittedObjectToWorld3x4(), sf.probe * ProbeAmbient,
                            1.0f / max(sf.e, 1e-6f), float2(sf.viewDist * pix, pix + 0.25f * alpha));
                        LearnGlow(ReflGlowAddr(inst), inst, UnpackR11G11B10(d.x) / max(sf.e, 1e-6f), ours, 0.02f / max(sf.e, 1e-6f), 0.003f);  // 0.37.44: was 0.1
                    }
                }
            }
        }
    }
    float probeAdd = 0.0f, probeCut = 0.0f;  // 0.67.0 (P66): brightness the probe floors added / the probe cap removed
    uint offSource = 0u;                    // 0 none of it, 1 floored, 2 capped, 3 ambient from the probe
    if (!onScreen && rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        // Sun scaled by 1 / exposure: a sunlit white surface comes out about as bright as the exposure maps to 1.
        // `probe` is the light leaving surfaces the probe saw, so it already holds their albedo; ProbeAmbient
        // (default 2.5) makes up for counting albedo twice.
        const float pix = PixelAngle() * float(TraceScale);
        g_shCacheCov = 0.0f;
        radiance = ShadeHit(ray.Origin, r, rq.CommittedRayT(), rq.CommittedInstanceID(), rq.CommittedPrimitiveIndex(),
            rq.CommittedTriangleBarycentrics(), rq.CommittedObjectToWorld3x4(), sf.probe * ProbeAmbient, 1.0f / max(sf.e, 1e-6f),
            float2(sf.viewDist * pix, pix + 0.25f * alpha));
        // 0.5.222: the hit's own light (material emission, glow memory) kept apart: the cap below is for our lamp-lit shading
        // only. It capped emitters too: a ceiling light reflected in a Neon floor vanished as soon as the light left the
        // screen (on screen the reflection takes its real brightness, HDR ~11.7; off screen our shading was cut to 4x the
        // game's dim probe).
        float3 own = g_shEmission;
        // 0.41.4: our guess of a material's glow can be far too high (a floor sign: 34-78 HDR, the game shows it as plain
        // white). Off-screen reflections keep at most HDR 4 of it.
        {
            const float ownHdr = dot(own, float3(0.2126f, 0.7152f, 0.0722f)) * sf.e;
            if (ownHdr > 4.0f)
            {
                const float keep = 4.0f / ownHdr;
                radiance -= own * (1.0f - keep);
                own *= keep;
            }
        }
        bool calibrated = false;  // 0.6.35
        if ((Flags & 16384u) && rq.CommittedInstanceID() < kShadeCacheCap)  // 0.5.75: the object's learned correction
        {
            const float4 corr = asfloat(Rad.Load4(ShadeCacheAddr(rq.CommittedInstanceID())));
            if (corr.w > 0.5f && all(isfinite(corr)))
            {
                calibrated = ((Frame - uint(corr.w - 1.0f)) & 0xFFFFu) < 1800u;  // learned within ~30 s
                radiance *= clamp(corr.rgb, 1.0f / 64.0f, 8.0f);  // 0.5.189: was 0.25
                own *= clamp(corr.rgb, 1.0f / 64.0f, 8.0f);
            }
            const float3 glow = GlowOf(ReflGlowAddr(rq.CommittedInstanceID()), rq.CommittedInstanceID());  // 0.5.109
            radiance += glow;
            own += glow;
        }
        // 0.6.36: a recently calibrated object stays within 0.5x-3x of its average colour on screen (see LearnLevel).
        float3 level;
        if (calibrated && LevelOf(ReflGlowAddr(rq.CommittedInstanceID()), rq.CommittedInstanceID(), level))
        {
            const float3 lw = float3(0.2126f, 0.7152f, 0.0722f);
            const float ll = dot(level, lw), lr = dot(radiance, lw);
            const float hi = 3.0f * ll + 0.02f / max(sf.e, 1e-6f);
            if (lr > hi)
                radiance *= hi / lr;
            radiance = max(radiance, (sf.mirror ? 1.0f : 0.5f) * level);  // 0.42.7
        }
        // 0.37.17: on non-metal surfaces, no off-screen hit darker than half the game's brightness in that direction, matched
        // or not. 0.37.15's floor below skipped matched objects, and MAST floors stayed covered in dark shapes (used 0.047
        // HDR where the game's probe said 0.72, probes 23:04). The missing part is filled from the probe, so the hit keeps
        // its own colour and detail. Metals keep 0.6.35's rule (a flat probe floor on a matched copper wall made edges).
        if ((Flags & 1024u) && sf.metal < 0.3f)
        {
            const float3 lw = float3(0.2126f, 0.7152f, 0.0722f);
            const float lp = dot(sf.probe, lw), lr = dot(radiance, lw);
            if (lp > 0.0f && lr < 0.5f * lp)
            {
                radiance += sf.probe * ((0.5f * lp - lr) / lp);
                probeAdd += 0.5f * lp - lr;
            }
        }
        own = min(own, radiance);
        // 0.5.32: an off-screen hit is lit only by the sun, the game's lamps and a weak ambient term, while the game's
        // probe saw that direction fully lit (bounce light, emissives). Metals show nothing but their reflection, so they
        // went near-black (copper columns, The Viewport's facade) and the dark samples smeared across frames. Never darker
        // than the probe: RT keeps lamp highlights and sunlit hits, the probe fills the rest. Flags bit 10 (Ctrl+Numpad 5).
        // 0.5.128: metals only. On a glossy dielectric (the Jemison sign boxes, metalness 0) the floor pasted the game's
        // cubemap over the real reflection wherever our shading was darker in any channel: a dark red wall behind the
        // player (0.48, 0.06, 0.07) came out as the cubemap's grey (0.54, 0.62, 0.52). Metals keep it, scaled by
        // metalness, since they show nothing but their reflection.
        // 0.6.35: not for an object whose shading has been matched to its colour on screen. A copper wall (metal 1, rough
        // 0.06) reflected a dark blue floor and wall: on screen 0.03-0.06 HDR, but the parts of the same objects that were
        // off screen were floored to the game's probe (1-2 HDR), 30x brighter. The edge between the two followed the
        // camera as a jagged dark "shadow" and flickered in blocks. The learned correction already scales our shading to
        // what the screen shows, so the probe is only needed for objects never seen on screen.
        if ((Flags & 1024u) && !calibrated)
        {
            const float before = dot(radiance, float3(0.2126f, 0.7152f, 0.0722f));
            radiance = max(radiance, sf.probe * saturate((sf.metal - 0.3f) / 0.4f));
            probeAdd += dot(radiance, float3(0.2126f, 0.7152f, 0.0722f)) - before;
        }
        // 0.5.193: and never brighter than 4x the game's probe in that direction (+ 0.05 HDR). Cydonia hangar: a ceiling made
        // glossy by fReflectionGloss reflected an object 24 m away that our lamps lit to 2.6 HDR (0.035 without lamps; the
        // game's probe 0.036), 70x the game: a bright spot on the ceiling. Only our own shading is capped: hits taken from
        // the screen keep their real colour.
        // 0.5.222: 2x (was 4x), and only the lamp-lit part: Neon, glossy walls reflected a floor our lamps lit to HDR 8-9 while
        // the game shows it at ~0.5; 4x the probe still left it 2-4x too bright.
        {
            const float3 lw = float3(0.2126f, 0.7152f, 0.0722f);
            float cap = 2.0f * dot(sf.probe, lw) + 0.05f / max(sf.e, 1e-6f);
            // 0.49.5: ...but an object the screen has shown may be as bright as it was there. Ryujin: a white wall off screen
            // was cut to the cap (0.08 HDR, our shading 0.6-1.0) and showed as black dashes between remembered spots.
            float3 seen;
            if ((Flags & 16384u) && rq.CommittedInstanceID() < kShadeCacheCap &&
                LevelOf(ReflGlowAddr(rq.CommittedInstanceID()), rq.CommittedInstanceID(), seen))
                cap = max(cap, 1.5f * dot(seen, lw));
            const float3 lit = max(radiance - own, 0.0f);
            const float lum = dot(lit, lw);
            radiance = (lum > cap ? lit * (cap / lum) : lit) + own;
            probeCut = max(lum - cap, 0.0f);
        }
        const float shown = dot(radiance, float3(0.2126f, 0.7152f, 0.0722f));
        offSource = probeAdd > 0.25f * shown ? 1u : probeCut > 0.1f * (shown + probeCut) ? 2u : g_shCacheCov < 0.5f ? 3u : 0u;
        radiance *= SpecularOcclusion(sf.ndv, sf.ao, sf.rough);  // 0.2.29: was the plain AO
    }
    // 0.40.0 (P35): a spot that has left the screen shows the colour it had there, not our estimate of it.
    // 0.41.6: mirror-like surfaces only. A rough floor's rays scatter over thousands of spots remembered at different
    // moments and lights, next to spots never seen: speckles that grew the longer you played (owner).
    if (!onScreen && (Flags & 256u) && sf.rough < 0.15f && rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        const uint2 mem = ScreenMemoryCell(rq.CommittedInstanceID(), rq.CommittedPrimitiveIndex(),
            rq.CommittedTriangleBarycentrics(), rq.CommittedObjectToWorld3x4());
        const uint2 old = Rad.Load2(TraceMemoryBase + mem.x * 8u);
        if (old.x == mem.y)
        {
            radiance = UnpackR11G11B10(old.y);
            lookup = 4u;
        }
    }
    // 0.5.74: Numpad . dump of the crosshair pixel's reflection ray (after the image region: Size.x * Size.y * 48 + 1024):
    // what it hit, where its colour came from, and our own shading of that hit next to it (both x exposure = HDR).
    if ((Flags & 32u) && all(q == (Size / 2) / TraceScale))
    {
        const uint db = Size.x * Size.y * 48u + 1024u;
        const bool hit = rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
        float3 rtRad = 0.0f;
        if (hit)
        {
            const float pix = PixelAngle() * float(TraceScale);
            rtRad = ShadeHit(ray.Origin, r, rq.CommittedRayT(), rq.CommittedInstanceID(), rq.CommittedPrimitiveIndex(),
                rq.CommittedTriangleBarycentrics(), rq.CommittedObjectToWorld3x4(), sf.probe * ProbeAmbient, 1.0f / max(sf.e, 1e-6f),
                float2(sf.viewDist * pix, pix + 0.25f * alpha));
        }
        Rad.Store4(db, uint4(0x444C4652u, hit ? 1u : 0u, hit ? rq.CommittedInstanceID() : 0xFFFFFFFFu, asuint(hit ? rq.CommittedRayT() : -1.0f)));
        Rad.Store4(db + 16, uint4(hit ? Lods.Load(rq.CommittedInstanceID() * 80) : 0u, lookup, onScreen ? 1u : 0u, asuint(sf.viewDist)));
        Rad.Store3(db + 32, asuint(radiance * sf.e));
        Rad.Store3(db + 48, asuint(rtRad * sf.e));
        Rad.Store3(db + 64, asuint(sf.probe * sf.e));
        Rad.Store3(db + 80, asuint(r));
        Rad.Store3(db + 96, asuint(sf.w));
        Rad.Store(db + 108, asuint(sf.rough));
        {   // 0.37.34: for the probe's 60-frame recording: the surface normal and what the light cache says at the hit
            float3 cl = 0.0f;
            float cov = 0.0f;
            if (hit && (Flags & 262144u))
                cov = GiCacheLookupSmooth(ray.Origin + r * rq.CommittedRayT(),
                    GeometricNormal(rq.CommittedInstanceID(), rq.CommittedPrimitiveIndex(), rq.CommittedObjectToWorld3x4(), r), cl);
            Rad.Store3(db + 144, asuint(sf.n));
            Rad.Store(db + 156, asuint(cov));
            Rad.Store3(db + 160, asuint(cl * sf.e));
            float3 corr = 0.0f, level = 0.0f;  // 0.37.38: the hit object's correction and screen level
            if (hit && rq.CommittedInstanceID() < kShadeCacheCap)
            {
                corr = asfloat(Rad.Load3(ShadeCacheAddr(rq.CommittedInstanceID())));
                if (!LevelOf(ReflGlowAddr(rq.CommittedInstanceID()), rq.CommittedInstanceID(), level))
                    level = 0.0f;
            }
            Rad.Store3(db + 176, asuint(corr));
            Rad.Store3(db + 192, asuint(level * sf.e));
        }
        // 0.5.195: the same ray against everything reflection rays leave out (mask 0xF6: glass, effects, glowing cards,
        // phantoms, windows), player skipped: what is hidden from reflections along this ray. Neon: a floor reflected a
        // screen straight through a big billboard standing in the way.
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> aq;
        aq.TraceRayInline(Scene, RAY_FLAG_NONE, 0xB6u, ray);
        PROCEED_ALPHA_NOPLAYER(aq)
        const bool ah = aq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
        const uint aInst = ah ? aq.CommittedInstanceID() : 0xFFFFFFFFu;
        const uint aLod = ah && aInst < 0x80000u ? Lods.Load(aInst * 80) : 0u;  // 0.65.0: terrain has no record
        const uint aMat = (aLod >> 13) & 0x7FFFu;
        const bool aStd = ah && (aLod & 0x1Fu) == 0u && aMat < MaterialCount;
        Rad.Store4(db + 112, uint4(ah ? 1u : 0u, aInst, asuint(ah ? aq.CommittedRayT() : -1.0f), aLod));
        Rad.Store4(db + 128, uint4(ah ? aq.CommittedInstanceContributionToHitGroupIndex() : 0u, ah && aq.CommittedTriangleFrontFace() ? 1u : 0u,
            aStd ? Materials.Load(aMat * 288 + 108) : 0u, aStd ? Materials.Load(aMat * 288 + 16) : 0u));
    }
    // 0.67.0 (P66): reflection source view (Alt+Numpad 0, dev copy): where each reflection's light came from.
    // green = last frame's image, yellow = remembered from the screen, blue = nothing hit (the whole reflection is the
    // game's probe). Off-screen hits we light ourselves: red = no probe in it, orange = its ambient comes from the probe
    // (the light cache has less than half there), white = the probe floor supplies over a quarter of the brightness,
    // cyan = the probe cap dimmed it by over a tenth.
    if (Flags & 8192u)
    {
        float3 src = float3(0.0f, 0.0f, 0.6f);
        if (onScreen)
            src = float3(0.0f, 0.6f, 0.0f);
        else if (lookup == 4u)
            src = float3(0.6f, 0.6f, 0.0f);
        else if (rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
            src = offSource == 1u ? float3(0.6f, 0.6f, 0.6f) : offSource == 2u ? float3(0.0f, 0.6f, 0.6f)
                : offSource == 3u ? float3(0.6f, 0.2f, 0.0f) : float3(0.6f, 0.0f, 0.0f);
        radiance = src / max(sf.e, 1e-6f);
    }
    radiance = min(radiance, 16.0f / max(sf.e, 1e-6f));  // firefly guard (0.4.3: 16x the exposure's white, was 64x)
    // 0.46.10: blend with last frame's sample of this cell (same distance, 1%), with the weight the 0.45.8 passes added up to
    // (flag bits 22-23 = the samples setting - 1; see Reflections.cpp). A mirror ray is not blended.
    if (sf.rough >= 0.03f)
    {
        const uint4 prevS = Rad.Load4(radAddr);
        const float prevDist = asfloat(prevS.z);
        if (prevDist > 0.0f && abs(prevDist - sf.viewDist) < 0.01f * sf.viewDist)
        {
            const float3 prevL = float3(f16tof32(prevS.x), f16tof32(prevS.x >> 16), f16tof32(prevS.y));
            if (all(isfinite(prevL)))
            {
                float keep = 1.0f;
                [loop] for (uint i = 0u; i <= ((Flags >> 22) & 3u); ++i)
                    keep *= 0.875f;
                keep *= 1.0f - smoothstep(0.5f, 2.0f, motion);  // 0.49.3: none of it once the view moves
                if (charCell)
                    keep = 0.0f;  // 0.55.1
                radiance = lerp(prevL, radiance, 1.0f - keep);
            }
        }
    }
    Rad.Store4(radAddr, uint4(f32tof16(radiance.r) | (f32tof16(radiance.g) << 16), f32tof16(radiance.b) | ReflPackRoughHit(sf.rough, rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? rq.CommittedRayT() : 1000.0f),
                              asuint(sf.viewDist), PackNormal(sf.n)));
}

// Weight of one trace sample for the full-resolution pixel `sf` (normal, distance and roughness must agree).
float SampleWeight(uint4 d, Surface sf, out float3 L)
{
    L = float3(f16tof32(d.x), f16tof32(d.x >> 16), f16tof32(d.y));
    const float vd = asfloat(d.z);
    if (vd <= 0.0f)
        return 0.0f;
    float wt = pow(saturate(dot(UnpackNormal(d.w), sf.n)), 16.0f);
    wt *= saturate(1.0f - abs(vd - sf.viewDist) / (0.03f * sf.viewDist + 0.05f));
    wt *= saturate(1.0f - abs(ReflRough(d.y) - sf.rough) * 4.0f);
    return wt / (1.0f + dot(L * sf.e, float3(0.2126f, 0.7152f, 0.0722f)));  // Karis: tames bright outliers
}

[numthreads(8, 8, 1)]
void Resolve(uint3 tid : SV_DispatchThreadID)
{
    const uint2 p = tid.xy;
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    const uint addr = p.y * PitchBytes + p.x * 4;
    const Surface sf = LoadSurface(p, addr);
    if ((Flags & 32u) && all(p == Size / 2))
    {
        // 0.2.65: F8 dump of the G-buffer and the reflection decision at the screen centre, into the unused tail of the
        // glossy-sample buffer (read back by RecordReflectionDebug): 0 'MDMP', 4 depth, 8 type word, 12..24 material
        // (ao, rough, metal, w), 28 flags (1 valid, 2 keep game), 32 k, 36 ndv, 40..48 weight, 52..60 game value,
        // 64..72 albedo, 76 material table index word (t5).
        uint2 gs;
        GDepth.GetDimensions(gs.x, gs.y);
        const uint2 g = min(uint2((float2(p) + 0.5f) / float2(Size) * float2(gs)), gs - 1);
        const uint d = Size.x * Size.y * 16 - 512;
        const float4 m = GMat[g];
        Rad.Store(d + 0, 0x504D444Du);
        // 0.5.40: and every lamp near the centre surface (Numpad . probe), 4096 bytes before the end of the buffer.
        if ((Flags & 16u) && sf.viewDist > 0.0f)
        {
            DumpLamps(Size.x * Size.y * 16 - 4096, sf.posRel, sf.n, (GType[g] >> 4) & 15u, sf.viewDist);
            DumpGiRays(Size.x * Size.y * 16 - 4096 + 3328, sf.posRel, DecodeNormalWorld(GNormal[g].xy), sf.viewDist);  // 0.5.47
        }
        else
            Rad.Store4(Size.x * Size.y * 16 - 4096, uint4(0x504D414Cu, 0u, (GType[g] >> 4) & 15u, asuint(sf.viewDist)));
        Rad.Store(d + 4, asuint(GDepth[g]));
        Rad.Store(d + 8, GType[g]);
        Rad.Store4(d + 12, asuint(m));
        Rad.Store(d + 28, (sf.valid ? 1u : 0u) | (sf.keepGame ? 2u : 0u));
        Rad.Store(d + 32, asuint(sf.k));
        Rad.Store(d + 36, asuint(sf.ndv));
        Rad.Store3(d + 40, asuint(sf.w));
        Rad.Store3(d + 52, asuint(sf.game));
        Rad.Store3(d + 64, asuint(GAlbedo[g].rgb));
        Rad.Store(d + 76, asuint(GMatIdx[g].z));
        // 0.3.5: what the crosshair ray hits: 96 instance (~0 = nothing), 100 LOD dword 0 (material | family), 104 distance,
        // 108 texture set index (material +116), 112 mesh, 128..415 standard material entry (family 0), 416..455 texture set.
        const float2 ndc = float2(((float2(p) + 0.5f) / float2(Size)).x * 2.0f - 1.0f, 1.0f - ((float2(p) + 0.5f) / float2(Size)).y * 2.0f);
        const float4 hn = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + PerSceneRows[15] + PerSceneRows[16];
        RayDesc cr;
        cr.Origin = PerSceneRows[0].xyz;
        cr.Direction = normalize(hn.xyz / hn.w);
        cr.TMin = 0.5f;
        cr.TMax = 1.0e5f;
        // 0.5.196: every instance mask, the player skipped (it stopped on the first-person weapon 0.6-1 m out, Neon probes).
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
        cq.TraceRayInline(Scene, RAY_FLAG_NONE, 0xFFu, cr);
        while (cq.Proceed())
        {
            if (cq.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE && cq.CandidateInstanceContributionToHitGroupIndex() != 1u)
                cq.CommitNonOpaqueTriangleHit();
        }
        Rad.Store(d + 96, 0xFFFFFFFFu);
        if (cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && cq.CommittedInstanceID() < 0x80000u && MaterialCount != 0)
        {
            const uint inst = cq.CommittedInstanceID();
            const uint bucket = Lods.Load(inst * 80);
            const uint mat = (bucket >> 13) & 0x7FFFu;
            Rad.Store(d + 96, inst);
            Rad.Store(d + 100, bucket);
            Rad.Store(d + 104, asuint(cq.CommittedRayT()));
            Rad.Store(d + 112, RecordMesh(inst));
            uint ts = 0xFFFFFFFFu;
            if ((bucket & 0x1Fu) == 0 && mat < MaterialCount)
            {
                for (uint b = 0; b < 288; b += 4) Rad.Store(d + 128 + b, Materials.Load(mat * 288 + b));
                ts = Materials.Load(mat * 288 + 116);
                if (ts < 8192)
                    for (uint t = 0; t < 40; t += 4) Rad.Store(d + 416 + t, TextureSets.Load(ts * 40 + t));
            }
            Rad.Store(d + 108, ts);
        }
    }
    if (!sf.valid)
    {
        // not traced: the game's value, or none (0.2.31); 0.5.104: the game's value fades out with the fade-in
        Out.Store(addr, sf.keepGame ? GameSpec.Load(addr) : PackR11G11B10(UnpackR11G11B10(GameSpec.Load(addr)) * (1.0f - RtFade())));
        if ((Flags & 8192u) && sf.keepGame)
            Out.Store(addr, PackR11G11B10(0.15f * Scale));  // 0.67.0: grey = not traced, the game's reflection
        return;
    }
    // 0.2.34: joint upsample + filter. Samples live on the trace grid; each is weighted against THIS pixel's own
    // normal, distance and roughness, so edges stay sharp at half resolution. The 2x2 trace cells around the
    // pixel are always gathered, plus a Vogel disk (radius ~ sqrt(roughness)) on rough surfaces.
    const uint2 ts = TraceSize();
    // 0.74.1: with the fixed sample pixel, trace cell q was traced at pixel 2q, so the four cells around are blended by
    // distance (equal weights gave 2x2 blocks).
    const bool steady = TraceScale == 2 && (SmoothTypes >> 31) != 0u;
    const float2 c = steady ? float2(p) * 0.5f : (float2(p) + 0.5f) / float(TraceScale) - 0.5f;
    const int2 base = int2(floor(c));
    const float2 fc = c - float2(base);
    float3 sum = 0;
    float wsum = 0;
    float3 L;
    [unroll] for (int k = 0; k < 4; ++k)
    {
        const int2 q = clamp(base + int2(k & 1, k >> 1), int2(0, 0), int2(ts) - 1);
        float wt = SampleWeight(Rad.Load4(GlassMomentIndex + (uint(q.y) * ts.x + uint(q.x)) * 16), sf, L);  // 0.3.4: accumulated
        if (steady)  // never 0: when no near cell fits this surface, a far one still beats the probe
            wt *= max(((k & 1) ? fc.x : 1.0f - fc.x) * ((k >> 1) ? fc.y : 1.0f - fc.y), 0.001f);
        sum += L * wt;
        wsum += wt;
    }
    // 0.5.149: mixed raw mode (Flags bit 17): polished surfaces go to Ray Reconstruction unblurred (fading in over roughness
    // 0.15..0.25, so there is no seam).
    // 0.45.5: window 0.04..0.09 (was 0.08..0.15). At level 5 the boosted floors sit at roughness 0.08-0.15, i.e. mostly in the
    // raw window: the spatial filter below was cut to a fraction of its radius and only Ray Reconstruction cleaned them up
    // (owner video 01:30: still noisy). Only true mirrors (below 0.04, levels 9-10) stay fully raw.
    // 0.74.2: not with steady half rate: its raw cells were too lively for Ray Reconstruction alone
    const float rawMix = (Flags & 131072u) && !steady ? 1.0f - smoothstep(0.04f, 0.09f, sf.rough) : 0.0f;  // 0.5.152: was 0.15..0.25
    // 0.45.4: level 5 (gloss 0.31, strength 2.9) was noisy: boosted floors land at roughness 0.08-0.25, where the rays scatter a
    // little but sqrt(roughness) gave only a 3-5 px filter. Up to 1.7x the radius there, fading to 1.0x by roughness 0.35, and
    // 20 taps from roughness 0.08 (was above 0.5).
    const float mildBoost = lerp(2.7f, 1.0f, smoothstep(0.1f, 0.45f, sf.rough));  // 0.45.5: 1.7 -> 2.0; 0.45.6: 2.7, out by 0.45
    const float radius = BlurPx * sqrt(sf.rough) * mildBoost / float(TraceScale) * (1.0f - rawMix);
    if (radius >= 0.75f)
    {
        const int taps = sf.rough > 0.5f ? 20 : sf.rough > 0.06f ? 28 : 12;  // 0.45.6: 28 taps in the mid band  // 0.2.31: more taps on rough surfaces
        const float rot = Ign(float2(p)) * 2.0f * kPi;
        [loop] for (int i = 0; i < taps; ++i)
        {
            const float rr = radius * sqrt((float(i) + 0.5f) / float(taps));
            const float th = float(i) * 2.39996323f + rot;
            const int2 q = clamp(int2(round(c + rr * float2(cos(th), sin(th)))), int2(0, 0), int2(ts) - 1);
            const float wt = SampleWeight(Rad.Load4(GlassMomentIndex + (uint(q.y) * ts.x + uint(q.x)) * 16), sf, L);
            sum += L * wt;
            wsum += wt;
        }
    }
    const float3 Lf = wsum > 0.0f ? sum / wsum : sf.probe;
    const float3 rt = sf.w * Lf * sf.e * Scale;
    // 0.67.0: the source view shows the plain colours, not weighted by how reflective the surface is
    Out.Store(addr, PackR11G11B10((Flags & 8192u) ? Lf * sf.e * Scale : lerp(sf.game, rt, sf.k * RtFade())));  // 0.5.104: x fade-in
}

// 0.37.22: leftovers the outdoor snapshot misses (written during the loading screen, ~5,000 in MAST): indoors, the camera
// finds them. As the sun pass's phantom detector (RtSunShadow.hlsl), which doesn't run indoors: one camera ray per 4x4
// pixels a frame; a rigid opaque object met clearly in front of what the game shows there, with nothing that near 3 px
// around, scores a phantom sample; 16 in a row set its bit and BuildInstances leaves it out. Seen where drawn, it comes
// back. Bound at u2: [0, 64 KB) bits, then a count per record.
// 0.37.25: the game hands record numbers out in runs, and after a walk-in the leftovers and the interior's objects sit in
// different runs (99% pure in three object lists). So each record the camera judges also votes for its run of 256 and of
// 1024; BuildInstances drops a voted-out run whole (glass, windows and what is behind the camera with it). Must match
// BuildInstances.hlsl and the buffer size in Blas.cpp.
static const uint kLeftSeen = 65536u + (1u << 21);      // bit per record: counted as drawn
static const uint kLeftGone = kLeftSeen + 65536u;       // bit per record: counted as not drawn
static const uint kLeftRun256 = kLeftGone + 65536u;     // 2048 x { drawn, not drawn }
static const uint kLeftRun1024 = kLeftRun256 + 16384u;  // 512 x { drawn, not drawn }

void ScanVote(uint inst, uint bits, uint field)  // once per record and kind
{
    const uint word = bits + (inst >> 5) * 4u, bit = 1u << (inst & 31u);
    uint had;
    GiCache.InterlockedOr(word, bit, had);
    if ((had & bit) != 0u)
        return;
    GiCache.InterlockedAdd(kLeftRun256 + (inst >> 8) * 8u + field, 1u);
    GiCache.InterlockedAdd(kLeftRun1024 + (inst >> 10) * 8u + field, 1u);
}

float ScanViewDist(int2 px, uint2 gs)
{
    px = clamp(px, int2(0, 0), int2(Size) - 1);
    const float2 uv = (float2(px) + 0.5f) / float2(Size);
    const float depth = GDepth[min(uint2(uv * float2(gs)), gs - 1)];
    if (depth <= 0.0f)
        return 1.0e9f;
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(depth) * PerSceneRows[15] + PerSceneRows[16];
    return length(h.xyz / h.w);
}

[numthreads(8, 8, 1)]
void PhantomScan(uint3 tid : SV_DispatchThreadID)
{
    const uint2 p = tid.xy * 4u + uint2(Frame & 3u, (Frame >> 2) & 3u);
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    const float viewDist = ScanViewDist(int2(p), gs);
    if (viewDist > 120.0f)
        return;
    const float2 uv = (float2(p) + 0.5f) / float2(Size);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float depth = GDepth[min(uint2(uv * float2(gs)), gs - 1)];
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(depth) * PerSceneRows[15] + PerSceneRows[16];
    RayDesc r;
    r.Origin = PerSceneRows[0].xyz;
    r.Direction = (h.xyz / h.w) / max(viewDist, 1e-4f);
    r.TMin = 0.05f;
    r.TMax = viewDist * 1.05f + 0.5f;
    // 0.37.23: screens too (0x08: ~1,000 leftover screens, reflections hit them), and cut-outs (foliage) by their alpha
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
    q.TraceRayInline(Scene, RAY_FLAG_NONE, 0x99u, r);
    uint cands = 0u;
    while (q.Proceed())
    {
        if (q.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE || q.CandidateInstanceContributionToHitGroupIndex() == 1u)
            continue;
        if (++cands > 64u)
            q.Abort();
        else if (AlphaPasses(q.CandidateInstanceID(), q.CandidatePrimitiveIndex(), q.CandidateTriangleBarycentrics()))
            q.CommitNonOpaqueTriangleHit();
    }
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        return;
    const uint hg = q.CommittedInstanceContributionToHitGroupIndex();
    const uint inst = q.CommittedInstanceID();
    if (hg == 1u || hg == 2u || inst >= (1u << 19))
        return;
    const float t = q.CommittedRayT();
    const bool seen = abs(t - viewDist) < max(0.15f, viewDist * 0.05f);
    if (!seen)
    {
        if (t >= viewDist * 0.9f - 0.25f)
            return;
        const int2 o[4] = { int2(3, 0), int2(-3, 0), int2(0, 3), int2(0, -3) };
        [unroll] for (uint k = 0; k < 4; ++k)
            if (ScanViewDist(int2(p) + o[k], gs) < (t + max(0.15f, t * 0.05f)) / 0.9f + 0.25f)
                return;
    }
    const uint word = (inst >> 5) * 4u, bit = 1u << (inst & 31u), ca = 65536u + inst * 4u;
    const uint stamp = ((Frame & 0xFFFFFFu) | 1u) << 8;  // one count per object per frame
    const uint cur = GiCache.Load(ca);
    if ((cur & 0xFFFFFF00u) == stamp)
        return;
    uint n = cur & 0xFFu;
    n = seen ? (n > 2u ? n - 2u : 0u) : min(n + 1u, 32u);
    uint orig;
    GiCache.InterlockedCompareExchange(ca, cur, stamp | n, orig);
    if (orig != cur)
        return;
    if (seen)
        ScanVote(inst, kLeftSeen, 0u);
    else if (n >= 4u && (GiCache.Load(kLeftSeen + (inst >> 5) * 4u) & (1u << (inst & 31u))) == 0u)
        ScanVote(inst, kLeftGone, 4u);
    if (n == 0u)
        GiCache.InterlockedAnd(word, ~bit);
    else if (n >= 16u)
        GiCache.InterlockedOr(word, bit);
}

// 0.37.41: the reflection trace as its own entry point, without main()'s debug views (a smaller shader, DXIL 287 -> 226 KB).
// Small edits to TraceGlossy inside main() hung the GPU three times (0.37.32, 0.37.35) with nothing in them that could;
// 0.6.102-0.6.105 did the same and stopped once code moved out of this shader. Same setup as main() up to Mode 5.
[numthreads(8, 8, 1)]
void TraceMain(uint3 tid : SV_DispatchThreadID)
{
    g_reflectPlayer = (Flags & 32768u) != 0u;
    g_shUseCache = (Flags & 262144u) != 0u;
    g_vegAlbBound = g_shUseCache;
    g_shCacheCtr = 8u;
    g_shCacheNow = g_shUseCache ? GiCache.Load(kGiCacheCtr + 28u) : 0u;
    TraceGlossy(tid.xy);
}

[numthreads(8, 8, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    g_reflectPlayer = (Flags & 32768u) != 0u;
    // 0.6.5: off-screen reflection hits take the GI light cache's light instead of the game probe stand-in (Flags bit 18:
    // the GI pass is running with its cache, bound at u2)
    g_shUseCache = (Flags & 262144u) != 0u;
    g_vegAlbBound = g_shUseCache;  // 0.6.28
    g_shCacheCtr = 8u;
    g_shCacheNow = g_shUseCache ? GiCache.Load(kGiCacheCtr + 28u) : 0u;
    if (Mode == 5)
    {
        TraceGlossy(tid.xy);  // 0.2.34: dispatched over the trace grid
        return;
    }
    const uint2 p = tid.xy;
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    const uint addr = p.y * PitchBytes + p.x * 4;
    if (Mode == 7)
    {
        // 0.2.46: G-buffer material type legend. 0 black, 1 red, 2 green, 3 blue, 4 yellow, 5 cyan, 6 magenta, 7 white,
        // 8 orange, 9 purple, 10 teal, 11 pink, 12 grey, 13 brown, 14 lime, 15 navy.
        static const float3 kLegend[16] = {
            float3(0, 0, 0), float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1), float3(1, 1, 0), float3(0, 1, 1), float3(1, 0, 1), float3(1, 1, 1),
            float3(1, 0.5f, 0), float3(0.5f, 0, 1), float3(0, 0.5f, 0.5f), float3(1, 0.5f, 0.75f), float3(0.5f, 0.5f, 0.5f), float3(0.5f, 0.25f, 0),
            float3(0.5f, 1, 0), float3(0, 0, 0.5f) };
        uint2 gs3;
        GDepth.GetDimensions(gs3.x, gs3.y);
        const uint2 g3 = min(uint2((float2(p) + 0.5f) / float2(Size) * float2(gs3)), gs3 - 1);
        const float3 c = GDepth[g3] <= 0.0f ? float3(0, 0, 0) : kLegend[GType[g3] & 15u];
        Out.Store(addr, PackR11G11B10(c * Scale * 4.0f));
        return;
    }
    if (Mode == 6)
    {
        // 0.2.45: coverage. What the RT reflection pass does with each pixel: green = RT replaces the reflection
        // (brightness = blend weight), red = left to the game (material type 1/8), yellow = left to the game for another
        // reason, grey = no surface. Blue adds the G-buffer material type (0..15 -> 0..1).
        uint2 gs2;
        GDepth.GetDimensions(gs2.x, gs2.y);
        const float2 uv2 = (float2(p) + 0.5f) / float2(Size);
        const uint2 g2 = min(uint2(uv2 * float2(gs2)), gs2 - 1);
        const uint type = GType[g2] & 15u;
        const Surface sf = LoadSurface(p, addr);
        float3 c;
        if (GDepth[g2] <= 0.0f)
            c = float3(0.15f, 0.15f, 0.15f);
        else if (type == 1 || type == 8)
            c = float3(1.0f, 0.0f, 0.0f);
        else if (sf.valid)
            c = float3(0.0f, 0.25f + 0.75f * sf.k, 0.0f);
        else
            c = float3(1.0f, 1.0f, 0.0f);
        c.b = float(type) / 15.0f;
        Out.Store(addr, PackR11G11B10(c * Scale));
        return;
    }

    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    const float2 uv = (float2(p) + 0.5f) / float2(Size);
    const uint2 g = min(uint2(uv * float2(gs)), gs - 1);
    const float depth = GDepth[g];
    if (depth <= 0.0f)
    {
        Out.Store(addr, 0u);
        return;
    }
    const float3 n = DecodeNormalWorld(GNormal[g].xy);
    const float rough = saturate(GMat[g].y);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(depth) * PerSceneRows[15] + PerSceneRows[16];
    const float3 posRel = h.xyz / h.w;
    const float viewDist = length(posRel);
    const float3 view = posRel / max(viewDist, 1e-4f);
    const float3 r = reflect(view, n);
    RayDesc ray;
    ray.Origin = PerSceneRows[0].xyz + posRel + n * (0.05f + viewDist * 0.002f);
    ray.Direction = r;
    ray.TMin = 0.0f;
    ray.TMax = MaxDistance;

    float3 colour;
    if (Mode == 1)
    {
        colour = n * 0.5f + 0.5f;
    }
    else if (Mode == 3)
    {
        colour = rough.xxx;
    }
    else
    {
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;
        q.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, ray);
        PROCEED_ALPHA_NOPLAYER(q)
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT && Mode == 4)
        {
            colour = ShadeHit(ray.Origin, r, q.CommittedRayT(), q.CommittedInstanceID(), q.CommittedPrimitiveIndex(),
                q.CommittedTriangleBarycentrics(), q.CommittedObjectToWorld3x4(), Ambient.xxx, 1.0f,
                float2(viewDist * PixelAngle(), PixelAngle()));
        }
        else if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
        {
            const float t = q.CommittedRayT();
            colour = HashColour(q.CommittedInstanceID()) * (1.0f / (1.0f + t * 0.01f));
        }
        else if (Mode == 4)
        {
            colour = float3(0.35f, 0.5f, 0.8f) * Ambient * 2.0f;
        }
        else
        {
            colour = float3(0.25f, 0.45f, 0.9f) * saturate(r.z * 0.5f + 0.5f);
        }
    }
    Out.Store(addr, PackR11G11B10(colour * Scale));
}

// ---------------------------------------------------------------- 0.2.51 (G3): RT reflections on thin glass
// Thin glass is not in the G-buffer: it is drawn after the opaque scene with moment-based OIT. This pass runs right after
// CompositeMomentBasedOIT, on a copy of the HDR scene target (Out). Per pixel:
//   1. Skip unless the OIT moments say a blended surface covers the pixel (b0 > GlassMinCoverage). Additive effects
//      (light beams, glows) don't write moments, so they never get a reflection.
//   2. Trace a camera ray against the see-through instances only (mask 0x02: material flags +108 bit 0 clear) up to just
//      before the opaque surface. A hit there is the glass surface (thick glass in the G-buffer sits at the opaque depth
//      and is excluded by the margin: it already has its RT reflection).
//   3. Mirror ray from the glass (Schlick Fresnel, F0 0.04), shaded like the main reflection pass, added on top.
float3 GeometricNormal(uint instance, uint prim, float3x4 o2w, float3 dir)
{
    float3 n = -dir;
    if (MaterialCount == 0)
        return n;
    const uint meshB = RecordMesh(instance) * 52;
    const uint posHandle = Meshes.Load(meshB + 0);
    if ((posHandle & 0x3FFFu) < 8)
        return n;
    const uint3 idx = TriangleIndices(meshB, prim);
    ByteAddressBuffer vb = ResourceDescriptorHeap[NonUniformResourceIndex(kBindlessBase + (posHandle & 0x3FFFu))];
    const uint vbase = (posHandle >> 6) & 0xFFFF00u;
    const float3 p0 = LoadPosition(vb, vbase, idx.x), p1 = LoadPosition(vb, vbase, idx.y), p2 = LoadPosition(vb, vbase, idx.z);
    const float3 on = cross(p1 - p0, p2 - p0);
    if (dot(on, on) <= 0.0f)
        return n;
    n = normalize(mul((float3x3)o2w, on));
    return dot(n, dir) > 0.0f ? -n : n;  // face the camera
}

// 0.5.61: smoke-proof thin glass. Until now the reflection was switched (and faded) per pixel by the game's transparency
// coverage b0, which drifting smoke changes every frame. Two things went wrong under smoke:
//   - objects tagged as see-through that the game never draws as glass (light beams, glow cards, other additive or
//     hidden meshes) got a mirror reflection exactly where smoke drifted over them, and lost it when it moved on;
//   - real glass with a faint coverage of its own got a strength that followed the smoke density.
// Now every tagged object earns a score: the share of its pixels where the game draws something see-through, sampled
// on a rotating 1-in-16 pixel pattern whether or not anything is drawn there (so the sample is unbiased), and averaged
// over frames by GlassScore (slow up, fast down). Real glass is always covered: score ~1. A mesh only revealed by smoke
// is covered only where the smoke is: low score, no reflection. The strength then depends on the object's score, not
// on the smoke over each pixel, so it cannot flicker with it.
// Stats live in Out after the image (Out = the glass buffer): GlassStatsBase + 8 i = (samples, covered) for record i,
// GlassStatsBase + 8 cap + 4 i = score (float). cap = GlassStatCap. Flags bit 10 = score gate off (0.5.60 behaviour).
#define GlassStatsBase asuint(FadeStart)
#define GlassStatCap   asuint(FadeEnd)
// 0.5.70: after the scores: this frame's glass reflection per pixel (8 B: R11G11B10 contribution, f32 glass distance,
// 0 = no glass), blurred and added by GlassComposite; then the camera rows (PerScene 0..16) of the frame whose image the
// GI capture holds, for the on-screen lookup (Flags bit 11).
// 0.5.96: then per record (standoff samples, samples clearly off the surface behind) at GlassStatsBase + 12 cap + 8 i and
// the standoff score at GlassStatsBase + 20 cap + 4 i (see GlassStandoff).
#define GlassStandBase      (GlassStatsBase + GlassStatCap * 12u)
#define GlassStandScoreBase (GlassStatsBase + GlassStatCap * 20u)
// 0.6.4: decal votes (samples lying a few cm in front of the drawn surface) at + 24 cap + 4 i, the decal score at
// + 28 cap + 4 i (see GlassScoreUpdate).
#define GlassDecalBase      (GlassStatsBase + GlassStatCap * 24u)
#define GlassDecalScoreBase (GlassStatsBase + GlassStatCap * 28u)
#define GlassReflBase  (GlassStatsBase + GlassStatCap * 32u)
#define GlassCamBase   (GlassReflBase + Size.x * Size.y * 8u)
// 0.5.98: 64-frame ring of what the glass pass decided at the screen-centre pixel (32 B per frame), read back by the
// Numpad . probe: frame, stage | bits, instance, glass distance, candidates (first | fallback << 16), standoff weight,
// final weight, reflection HDR luminance.
#define GlassRingBase  (GlassCamBase + 512u)
// 0.6.137: glass refraction (test). The glass pass is traced 1:1, so TraceScale carries the mode here: 1 = off,
// 2 = window pane, 3 = thick glass. 0.6.139: two areas after the ring, 4 B per pixel each: a copy of the scene before the
// glass passes touch it, and each glass pixel's shift in pixels (two half floats, 0 = none), applied by GlassComposite.
#define GlassRefrBase  (GlassRingBase + 4096u)
#define GlassShiftBase (GlassRefrBase + Size.x * Size.y * 4u)
#define GlassRefrMode  (TraceScale - 1u)
// 0.39.0 (P35): the water's screen memory, past everything else in the buffer (CPU: kScreenMemoryCells). Two words a cell:
// a tag and the colour (R11G11B10 radiance) the spot had when it was last both reflected and on screen.
#define ScreenMemoryBase (GlassRefrBase + (GlassRefrMode != 0u ? Size.x * Size.y * 8u : 0u))
static const uint kRefrStill = 0xFFFFFFFFu;  // 0.32.3: a pixel that must not bend, a sign's face (NaN shift = none)

// 0.32.5: how far (pixels) the view through a pane at distance t along dir shifts. The pane is a slab (index 1.5): the ray
// bends in and back out, so it leaves shifted sideways (more at a slant, none head-on), measured 1 m behind the glass.
float2 RefrShift(float3 origin, float3 dir, float t, float3 n, uint2 p)
{
    const float thick = GlassRefrMode == 1u ? 0.10f : 0.25f;  // 0.32.2: thin 3 -> 10 cm (owner: stronger warp)
    const float3 inside = refract(dir, n, 1.0f / 1.5f);
    const float3 leave = origin + dir * t + inside * (thick / max(dot(inside, -n), 0.2f));
    const float3 rel = leave + dir * 1.0f - origin;
    // project with this frame's camera: near(x, y) = P0 + x Px + y Py is the view direction of screen point (x, y)
    const float4 h0 = PerSceneRows[15] + PerSceneRows[16];
    const float4 hx = h0 + PerSceneRows[13], hy = h0 + PerSceneRows[14];
    const float3 P0 = h0.xyz / h0.w, Px = hx.xyz / hx.w - P0, Py = hy.xyz / hy.w - P0;
    const float det = dot(Px, cross(Py, -rel));
    if (!(abs(det) > 1e-20f && dot(Px, cross(Py, -P0)) / det > 0.0f))
        return float2(0.0f, 0.0f);
    const float2 xy = float2(dot(-P0, cross(Py, -rel)), dot(Px, cross(-P0, -rel))) / det;
    return float2(xy.x * 0.5f + 0.5f, 0.5f - xy.y * 0.5f) * float2(Size) - 0.5f - float2(p);
}

float GlassScore(uint inst)
{
    if (inst >= GlassStatCap)
        return 1.0f;  // not tracked: trust the tag
    const float s = asfloat(Out.Load(GlassStatsBase + GlassStatCap * 8u + inst * 4u));
    return (s >= 0.0f && s <= 1.0f) ? s : 0.0f;  // also catches NaN
}

// Max of the 2x2 half-res b0 texels around the pixel: the half-res mask is blocky, and a pane's edge pixels would
// otherwise read the texel next to the pane and count as uncovered.
float CoverageAt(uint2 p)
{
    Texture2D<float> moments = ResourceDescriptorHeap[GlassMomentIndex];
    uint2 ms;
    moments.GetDimensions(ms.x, ms.y);
    const float2 f = (float2(p) + 0.5f) * float2(ms) / float2(Size) - 0.5f;
    const int2 a = clamp(int2(floor(f)), int2(0, 0), int2(ms) - 1);
    const int2 b = min(a + 1, int2(ms) - 1);
    return max(max(moments.Load(int3(a, 0)), moments.Load(int3(b.x, a.y, 0))),
               max(moments.Load(int3(a.x, b.y, 0)), moments.Load(int3(b, 0))));
}

// 0.115.4 (P95): a pane nearer than this is not a window. The player's own helmet sits 0.1-0.2 m from the camera (probe:
// two layers at 0.11 and 0.17 m) and was bent and reflected as cockpit glass, in patches the shape of the helmet.
static const float kGlassNear = 0.35f;
[numthreads(8, 8, 1)]
void Glass(uint3 tid : SV_DispatchThreadID)
{
    const uint2 p = tid.xy;
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    // Flags bit 8 = stage debug view (see the debug colours below).
    const bool debugView = (Flags & 8u) != 0;
    const bool gated = GlassMinCoverage >= 0.0f;
    const bool scoreGate = gated && (Flags & 1024u) == 0u;
    const float b0 = CoverageAt(p);
    const bool covered = b0 > max(GlassMinCoverage, 1.0e-4f);
    // 0.5.61: the statistics pixel of this 4x4 block this frame (rotates through all 16 over 16 frames).
    const bool rotPixel = ((p.x & 3u) | ((p.y & 3u) << 2)) == (Frame & 15u);  // 0.5.96: also samples the standoff score
    const bool statPixel = scoreGate && rotPixel;
    const bool centre = (Flags & 32u) && all(p == Size / 2);
    const bool ringPixel = all(p == Size / 2);  // 0.5.98
    uint ringBits = 0u, ringInst = 0xFFFFFFFFu, gc_ = 0u, gcFirst = 0u, gcFall = 0u;
    float ringT = 0.0f, ringStand = -1.0f, ringValid = -1.0f, ringLum = -1.0f;
    // 0.5.115: 48 B per frame: + the reflection ray's hit instance, its LOD dword, the screen lookup result and the glow added
    uint ringHit = 0xFFFFFFFFu, ringHitLod = 0u, ringLookup = 0u;
    float ringGlow = 0.0f;
    // 0.5.125: + 16 B: the reflection hit's albedo, emission, lamp light and ambient + sun (HDR luminance, albedo plain)
    float4 ringParts = -1.0f;
    #define GLASS_RING(stage) { if (ringPixel) { const uint ra_ = GlassRingBase + (Frame & 63u) * 64u; Out.Store4(ra_ + 48u, asuint(ringParts)); Out.Store4(ra_, uint4(Frame, (stage) | ringBits, ringInst, asuint(ringT))); Out.Store4(ra_ + 16u, uint4(gcFirst | (gcFall << 16), asuint(ringStand), asuint(ringValid), asuint(ringLum))); Out.Store4(ra_ + 32u, uint4(ringHit, ringHitLod, ringLookup, asuint(ringGlow))); } }
    const uint addr = p.y * PitchBytes + p.x * 4;
    const uint reflAddr = GlassReflBase + (p.y * Size.x + p.x) * 8u;
    const uint2 glassPrev = Out.Load2(reflAddr);  // 0.6.57: last frame's glass reflection at this pixel (blended below)
    Out.Store2(reflAddr, uint2(0u, 0u));  // 0.5.70: no glass reflection here unless written below
    const uint refrIndex = (p.y * Size.x + p.x) * 4u;
    if (GlassRefrMode != 0u)
    {
        Out.Store(GlassRefrBase + refrIndex, Out.Load(addr));
        Out.Store(GlassShiftBase + refrIndex, 0u);
    }
    const float3 scene = UnpackR11G11B10(Out.Load(addr));
    const float sceneLum = dot(scene, float3(0.3f, 0.59f, 0.11f)) + 0.02f;
    if (centre)
    {
        // 0.3.6: the final HDR colour and exposure at the crosshair (calibrates material emission against the screen).
        Rad.Store3(416, asuint(scene));
        Rad.Store(428, asuint(Exposure()));
    }
    // 0.5.236: RT water reflections (prototype). The game draws water in its own forward pass, not in the G-buffer, so the
    // main reflection pass never sees it. Here, after the water is drawn: a camera ray against the water tiles only (mask
    // 0x40) up to the opaque surface; where it hits, the pixel is water. A mirror ray off the tile (water F0 0.02, a fixed
    // per-pixel GGX jitter of WaterRough, then GlassComposite's blur) is shaded like a glass reflection and added; the game's
    // own water colour is dimmed by Fresnel x WaterReplace first, so its cubemap reflection doesn't double the RT one.
    // No wave normals yet (the tile is flat): the game's waves stay in its own shading underneath.
    #define WaterRough    f16tof32(asuint(GlassRoughScale) & 0xFFFFu)  // 0.5.239: half floats: roughness | reflectivity << 16
    #define WaterBase     f16tof32(asuint(GlassRoughScale) >> 16)
    #define WaterReplace  MinWeight
    #define WaterStrength f16tof32(SmoothTypes & 0xFFFFu)  // 0.5.237: half floats: strength | wave slope << 16
    #define WaterWaves    f16tof32(SmoothTypes >> 16)
    if ((Flags & (1u << 22)) && !(Flags & 8u))
    {
        Texture2D<float> wDepthTex = ResourceDescriptorHeap[GlassDepthIndex];
        const float wDepth = wDepthTex.Load(int3(p, 0));
        const float2 wuv = (float2(p) + 0.5f) / float2(Size);
        const float2 wndc = float2(wuv.x * 2.0f - 1.0f, 1.0f - wuv.y * 2.0f);
        const float4 wNear = wndc.x * PerSceneRows[13] + wndc.y * PerSceneRows[14] + PerSceneRows[15] + PerSceneRows[16];
        const float3 wdir = normalize(wNear.xyz / wNear.w);
        float wOpaque = 1.0e5f;
        if (wDepth > 0.0f)
        {
            const float4 wh = wndc.x * PerSceneRows[13] + wndc.y * PerSceneRows[14] + wDepth * PerSceneRows[15] + PerSceneRows[16];
            wOpaque = length(wh.xyz / wh.w);
        }
        RayDesc wr;
        wr.Origin = PerSceneRows[0].xyz;
        wr.Direction = wdir;
        wr.TMin = 0.05f;
        // 0.5.240: up to just PAST the depth: the Water pass writes depth, so the depth here is often the water surface
        // itself, and stopping short of it (0.5.236-0.5.239) found no water at all.
        // 0.6.82: 0.15 m + 0.5% -> 0.03 m + 0.1%. Lily pads (family 3 material 17) float 7-9 cm above the pool's water
        // plane (New Atlantis probes 22:08): the old margin reached the water under a pad, so the pad got the reflection
        // laid over it. Water that writes its own depth is met within a few cm of it.
        wr.TMax = min(wOpaque + 0.03f + wOpaque * 0.001f, 3000.0f);
        if (wr.TMax > wr.TMin)
        {
            RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> wq;
            wq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x40u, wr);
            wq.Proceed();
            // 0.6.83: something floating on the water (lily pads, family 3 material 17, 7-9 cm above the plane) is not water,
            // whatever the depth says: 0.6.82's shorter reach past the depth didn't keep the reflection off the pads (owner).
            // A solid ray (alpha-tested leaves count only where opaque) over the last 0.5 m before the water; a hit there
            // means this pixel shows that object, and the glass pass carries on as for any non-water pixel.
            bool floating = false;
            if (wq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && wq.CommittedRayT() > 0.07f)
            {
                RayDesc fr = wr;
                // probes 22:14: pads of material 29 lie 1-7 cm above the plane (4.29 m vs water 4.31 m)
                fr.TMax = wq.CommittedRayT() - 0.005f;
                fr.TMin = max(0.05f, fr.TMax - 0.5f);
                RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> fq;
                fq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x03u, fr);
                PROCEED_ALPHA_NOPLAYER(fq)
                floating = fq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
            }
            // 0.37.7: water is a flat sheet, so a ray crosses it once. A tile-sized family 12 object that is a volume also
            // gets mask 0x40 (BuildInstances) and was reflected as a glassy dome over a New Atlantis path (probe 21:10:
            // instance 29694 at 2.76 m and again at 4.93 m). Met twice on the same ray = not water.
            if (wq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && !floating)
            {
                RayDesc again = wr;
                again.TMin = wq.CommittedRayT() + 0.02f;
                again.TMax = wq.CommittedRayT() + 120.0f;
                [loop] for (uint at = 0; at < 4; ++at)
                {
                    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> sq;
                    sq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x40u, again);
                    sq.Proceed();
                    if (sq.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
                        break;
                    if (sq.CommittedInstanceID() == wq.CommittedInstanceID())
                    {
                        floating = true;
                        break;
                    }
                    again.TMin = sq.CommittedRayT() + 0.02f;
                }
            }
            if (wq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && !floating)
            {
                const float tw = wq.CommittedRayT();
                float3 wn = GeometricNormal(wq.CommittedInstanceID(), wq.CommittedPrimitiveIndex(), wq.CommittedObjectToWorld3x4(), wdir);
                // 0.5.237: animated ripples (four directional waves, 0.6-6 m long, sum of slopes scaled to fWaterWaves) on an
                // up-facing surface, until the game's own wave normals are found (the water survey in the log).
                if (WaterWaves > 0.0f && wn.z > 0.7f)
                {
                    const float3 wp = wr.Origin + wdir * tw;
                    const float tsec = Scale;  // 0.48.12: seconds of real time (the glass pass sends its clock in Scale)
                    const float4 kW[4] = { float4(0.83f, 0.56f, 5.7f, 1.6f), float4(-0.45f, 0.89f, 2.9f, 1.1f),
                                           float4(0.97f, -0.24f, 1.3f, 0.75f), float4(-0.71f, -0.70f, 0.63f, 0.5f) };
                    const float kS[4] = { 0.40f, 0.30f, 0.20f, 0.10f };
                    float2 slope = 0.0f;
                    [unroll] for (uint i = 0; i < 4; ++i)
                    {
                        const float kk = 6.2831853f / kW[i].z;
                        slope += kW[i].xy * (kS[i] * cos(kk * (dot(kW[i].xy, wp.xy) - kW[i].w * tsec)));
                    }
                    wn = normalize(float3(-slope * WaterWaves, 1.0f));
                }
                const float ndvW = saturate(dot(wn, -wdir));
                const float fw = 0.02f + 0.98f * pow(1.0f - ndvW, 5.0f);
                float3 rw = reflect(wdir, wn);
                if (WaterRough > 0.0f)  // fixed per pixel (no frame-to-frame noise), smoothed by GlassComposite's blur
                {
                    const float2 u = float2(Ign(float2(p)), Ign(float2(p.yx) + 17.0f));
                    rw = SampleGgxReflection(wn, -wdir, WaterRough * WaterRough, u);
                }
                RayDesc wray;
                wray.Origin = wr.Origin + wdir * tw + wn * (0.02f + tw * 0.001f);
                wray.Direction = rw;
                wray.TMin = 0.0f;
                wray.TMax = MaxDistance;
                RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> wrq;
                [loop] for (uint wt = 0; wt < 4; ++wt)  // 0.37.2
                {
                    wrq.TraceRayInline(Scene, RAY_FLAG_NONE, kReflectMask, wray);
                    PROCEED_ALPHA_NOPLAYER(wrq)
                    // 0.43.18: the water's reflection of the held gun (untagged parts within 1 m of the camera) was the dark shape that
                    // followed the crosshair over the water. Step past it, as the sun ray does since 0.43.15.
                    const bool wNearCam = wrq.CommittedStatus() == COMMITTED_TRIANGLE_HIT &&
                        length(wray.Origin + wray.Direction * wrq.CommittedRayT() - PerSceneRows[0].xyz) < 1.0f;
                    if (wt == 3 || wrq.CommittedStatus() != COMMITTED_TRIANGLE_HIT || (!wNearCam && !UNDERSIDE_OF_STANDIN(wrq)))
                        break;
                    wray.TMin = wrq.CommittedRayT() + 0.01f;
                }
                const float we = max(Exposure(), 1e-6f);
                float3 wrad;
                if (wrq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
                {
                    const float pix = PixelAngle();
                    g_shBump = true;  // 0.38.0 (0.38.3: off after a load hang; 0.38.4: on again)
                    wrad = ShadeHit(wray.Origin, rw, wrq.CommittedRayT(), wrq.CommittedInstanceID(), wrq.CommittedPrimitiveIndex(),
                        wrq.CommittedTriangleBarycentrics(), wrq.CommittedObjectToWorld3x4(), Ambient.xxx * ProbeAmbient / we, 1.0f / we,
                        float2(tw * pix, pix));
                    g_shBump = false;
                    if (ringPixel)
                        ringParts = (Frame & 15u) ? asfloat(LayerRecordRow(wrq.CommittedInstanceID(), Frame & 15u)) : g_shBumpInfo;
                    if ((Flags & (1u << 20)) && wrq.CommittedInstanceID() < kShadeCacheCap)
                    {
                        const float4 corr = asfloat(Rad.Load4(ShadeCacheAddr(wrq.CommittedInstanceID())));
                        if (corr.w > 0.5f && all(isfinite(corr)))
                            wrad *= clamp(corr.rgb, 1.0f / 64.0f, 8.0f);
                        wrad += GlowOf(ReflGlowAddr(wrq.CommittedInstanceID()), wrq.CommittedInstanceID());
                    }
                    // 0.39.0: how this spot looked on screen beats our estimate once it has left the screen
                    const uint2 mem = ScreenMemoryCell(wrq.CommittedInstanceID(), wrq.CommittedPrimitiveIndex(),
                        wrq.CommittedTriangleBarycentrics(), wrq.CommittedObjectToWorld3x4());
                    const uint memAddr = ScreenMemoryBase + mem.x * 8u;
                    bool onScreen = false;
                    // last frame's lit image where the hit was on screen (as glass, 0.5.70)
                    if (Flags & 2048u)
                    {
                        const float3 prel = wray.Origin + rw * wrq.CommittedRayT() - asfloat(Out.Load3(GlassCamBase));
                        const float4 clip = prel.x * asfloat(Out.Load4(GlassCamBase + 80)) + prel.y * asfloat(Out.Load4(GlassCamBase + 96)) +
                                            prel.z * asfloat(Out.Load4(GlassCamBase + 112)) + asfloat(Out.Load4(GlassCamBase + 128));
                        if (clip.w > 1e-4f)
                        {
                            const float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
                            if (all(uvp >= 0.0f) && all(uvp < 1.0f))
                            {
                                const uint2 pp = min(uint2(uvp * float2(Size)), Size - 1);
                                const uint2 d = PrevFrame.Load2((pp.y * Size.x + pp.x) * 8);
                                const float expect = length(prel);
                                if (abs(PrevDistance(d.y) - expect) < 0.03f * expect + 0.1f)
                                {
                                    wrad = UnpackR11G11B10(d.x) / we;
                                    onScreen = true;
                                    const uint2 old = Out.Load2(memAddr);
                                    const float3 keep = (old.x == mem.y) ? lerp(UnpackR11G11B10(old.y), wrad, 0.25f) : wrad;
                                    Out.Store2(memAddr, uint2(mem.y, PackR11G11B10(keep)));
                                    if (ringPixel)
                                        ringLookup = 4u;
                                }
                            }
                        }
                    }
                    if (!onScreen)
                    {
                        const uint2 old = Out.Load2(memAddr);
                        if (old.x == mem.y)
                        {
                            wrad = UnpackR11G11B10(old.y);
                            if (ringPixel)
                                ringLookup = 5u;
                        }
                    }
                }
                else
                {
                    // sky: no RT result; leave the game's own (sky) reflection there
                    wrad = -1.0f;
                }
                // 0.5.239: crosshair ring (stage 6 = water): the water tile, its distance, what the reflection hit, the weight.
                ringInst = wq.CommittedInstanceID();
                ringT = tw;
                if (wrq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
                {
                    ringHit = wrq.CommittedInstanceID();
                    ringHitLod = Lods.Load(ringHit * 80u);
                    ringBits |= 128u;
                }
                // 0.37.28: the game's water takes its sun only from the game's shadow maps, which RT sun shadows leave
                // empty, so its glint showed through a bridge (owner; gone with Alt+Numpad 3 keeping the maps). Where the
                // water point can't see the sun and the pixel could hold a glint (mirror direction within 45 degrees of
                // the sun), cap it at the darkest water around it.
                float3 wscene = scene;
                const float3 sunL = (Flags & 1u) ? SunDirectionWorld() : float3(0.0f, 0.0f, -1.0f);
                // 0.43.13: the glint test was a hard cut at 0.7 (45 degrees), so the darkened water ended in a circle (owner,
                // Seaweed Farm: "the shadow comes in a circle", gone with Numpad 0 / 4). It now fades in from 0.5 to 0.85 and
                // the cap is blended by that fade.
                const float glintFade = smoothstep(0.5f, 0.85f, dot(reflect(wdir, float3(0.0f, 0.0f, 1.0f)), sunL));
                // 0.43.19: every shadow on the water came from this block, and it only ran inside the glint zone (a patch around the
                // sun's mirror direction that is fixed to the view direction), so the shadows showed only there and slid with the
                // crosshair (owner: "all shadows on the water do this", gone with Numpad 0 / 4). It now runs on all water; outside the glint
                // zone a shadowed pixel keeps kWaterShadowKeep of its light (the ambient share), inside it fades to the old glint cap.
                // 0.43.21: a test with this block off (`false &&`) was built and dropped: the owner parked the sliding water shadows
                // (OPEN ISSUES, "WATER SHADOWS SLIDE WITH THE CROSSHAIR"). Same behaviour as 0.43.20.
                if (sunL.z > 0.0f && glintFade > 0.0f)
                {
                    RayDesc ws;
                    ws.Origin = wr.Origin + wdir * tw + float3(0.0f, 0.0f, 0.05f + tw * 0.001f);
                    ws.Direction = sunL;
                    ws.TMin = 0.0f;
                    ws.TMax = 2000.0f;
                    bool blocked = false;
                    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> wsq;
                    [loop] for (uint st = 0; st < 4; ++st)  // past the undersides of stand-ins, as the reflection ray
                    {
                        wsq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, ws);
                        PROCEED_ALPHA_NOPLAYER(wsq)
                        blocked = wsq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
                        // 0.43.15: a blocker within 1 m of the camera is something held or worn (the gun, hands, helmet: not
                        // always tagged as the player, probe 21:02 primary ray hit instance 79316 at 0.41 m). The game casts no
                        // first-person shadows, and a black copy of it followed the crosshair over the water (owner).
                        const bool nearCamera = blocked && length(ws.Origin + ws.Direction * wsq.CommittedRayT() - PerSceneRows[0].xyz) < 1.0f;
                        if (st == 3 || !blocked || (!nearCamera && !UNDERSIDE_OF_STANDIN(wsq)))
                            break;
                        ws.TMin = wsq.CommittedRayT() + 0.01f;
                        blocked = false;
                    }
                    if (blocked)
                    {
                        // 0.43.14: no neighbour reads. 0.37.28 / 0.43.13 read the water pixels 3-8% of the screen to either
                        // side from Out while other threads of the same dispatch were writing them: the result depended on which
                        // thread group had run first, so the darkening came in boxes that flickered (owner, Seaweed Farm, with the
                        // circle gone in 0.43.13). The cap is now a fixed share of this pixel's own water colour.
                        // 0.43.20: only a GLINT is taken out. The old cap (8% of the pixel's own colour, 0.43.14) darkened every shadowed
                        // water pixel in the glint zone, a patch fixed to the view direction: that was the dark area sliding with
                        // the crosshair. Now only a pixel brighter than kGlintCap is brought down to it, so ordinary and already
                        // dark water (and the shadows the sun pass puts on it) are left exactly as they are.
                        const float lum = dot(wscene, float3(0.3f, 0.59f, 0.11f));
                        const float kGlintCap = 0.1f;
                        if (lum > kGlintCap)
                        {
                            wscene *= lerp(1.0f, kGlintCap / lum, glintFade);
                            ringBits |= 1024u;
                            Out.Store(addr, PackR11G11B10(wscene));
                        }
                    }
                }
                if (wrad.x >= 0.0f)
                {
                    wrad = min(wrad, 4.0f / we);
                    // 0.5.239: the game's water is far more reflective than real water (physical Fresnel: 2-5% at usual viewing
                    // angles), so the RT reflection was too faint to see (a companion on the bank didn't show). The weight now
                    // starts at WaterBase (fRTWaterReflectivity, 0.35) and rises to 1 at grazing angles.
                    const float k = saturate(lerp(saturate(WaterBase), 1.0f, fw) * max(WaterStrength, 0.0f));
                    ringValid = k;
                    ringLum = dot(wrad * we, float3(0.3f, 0.59f, 0.11f));
                    Out.Store(addr, PackR11G11B10(wscene * (1.0f - saturate(k) * saturate(WaterReplace))));
                    // 0.6.82: stored at MINUS the distance: GlassComposite gives water its own (smaller) blur radius.
                    Out.Store2(reflAddr, uint2(PackR11G11B10(wrad * we * k), asuint(-max(tw, 1e-3f))));
                }
                // 0.32.5: water seen through a window bends too (owner). The water keeps this pixel (no glass reflection
                // on it), but if the game drew see-through glass here and a pane stands in front of the water, record the
                // pane's shift; GlassComposite then bends the water and its reflection.
                if (GlassRefrMode != 0u)
                {
                    Out.Store(GlassRefrBase + refrIndex, Out.Load(addr));  // neighbours sample the water as drawn now
                    RayDesc gr = wr;
                    gr.TMin = kGlassNear;
                    gr.TMax = tw - 0.3f;
                    if (covered && gr.TMax > gr.TMin)
                    {
                        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_NON_OPAQUE> pq;
                        pq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x2Bu, gr);
                        uint tries = 0;
                        while (pq.Proceed())
                        {
                            if (pq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
                                continue;
                            if (++tries > 128u) { pq.Abort(); break; }
                            if (pq.CandidateInstanceContributionToHitGroupIndex() != 1u &&  // not the player
                                (Lods.Load(pq.CandidateInstanceID() * 80u) & 0x1Fu) != 7u)  // not screens / effects
                                pq.CommitNonOpaqueTriangleHit();
                        }
                        if (pq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
                        {
                            const uint pane = pq.CommittedInstanceID();
                            const float paneValid = scoreGate ? saturate((GlassScore(pane) - 0.7f) / 0.2f) : 1.0f;
                            if (paneValid > 0.0f)
                            {
                                const float3 pn = GeometricNormal(pane, pq.CommittedPrimitiveIndex(), pq.CommittedObjectToWorld3x4(), wdir);
                                const float2 shift = clamp(RefrShift(wr.Origin, wdir, pq.CommittedRayT(), pn, p) * paneValid, -256.0f, 256.0f);
                                Out.Store(GlassShiftBase + refrIndex, f32tof16(shift.x) | (f32tof16(shift.y) << 16));
                            }
                        }
                    }
                }
                GLASS_RING(6u)
                return;  // a water pixel (no glass reflection over water yet)
            }
        }
    }
    // Debug colours (0.2.56): blue = not covered by OIT glass; magenta = covered, camera ray found nothing; pure red =
    // covered, but the depth buffer leaves the ray no room; yellow = hit a glass-tagged instance; white = hit an
    // instance not tagged as glass (still reflected). 0.5.61: orange = hit an object the game doesn't draw as glass
    // (low score: only smoke covers it), so no reflection; green = a reflecting object still fading in.
    float3 dbg = float3(0.0f, 0.0f, 1.0f) + (covered ? float3(1.0f, 0.0f, 0.0f) : 0.0f);
    #define GLASS_DEBUG_OUT { if (debugView) Out.Store(addr, PackR11G11B10(lerp(scene, dbg * sceneLum * 2.0f, 0.6f))); }
    if (covered) ringBits |= 16u;
    if (gated && !covered && !statPixel)
    {
        GLASS_DEBUG_OUT
        GLASS_RING(1u)
        return;
    }

    Texture2D<float> depthTex = ResourceDescriptorHeap[GlassDepthIndex];
    const float depth = depthTex.Load(int3(p, 0));
    const float2 uv = (float2(p) + 0.5f) / float2(Size);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 hNear = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + PerSceneRows[15] + PerSceneRows[16];  // depth 1 = near plane
    const float3 dir = normalize(hNear.xyz / hNear.w);
    float opaque = 1.0e5f;  // sky: nothing behind
    if (depth > 0.0f)
    {
        const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + depth * PerSceneRows[15] + PerSceneRows[16];
        opaque = length(h.xyz / h.w);
    }
    RayDesc pr;
    pr.Origin = PerSceneRows[0].xyz;
    pr.Direction = dir;
    // 0.2.67: was 0.5 m, to get past the player's own head. 0.5.82: 0.05 m; the camera ray skips the player since 0.5.69,
    // and glass within 0.5 m of the camera got no reflection: a blank disc on a pane you stand close to.
    pr.TMin = kGlassNear;
    pr.TMax = opaque - (0.05f + opaque * 0.01f);
    if (pr.TMax <= pr.TMin)
    {
        if (covered) dbg = float3(1.0f, 0.0f, 0.0f);
        GLASS_DEBUG_OUT
        GLASS_RING(2u)
        return;
    }
    // 0.2.56: glass-tagged instances first; then (optional) anything else in front of the opaque surface, for window
    // panes whose material isn't tagged as see-through.
    // 0.5.69: the camera ray skips the player (hit group 1). It used to force everything opaque, so the player tag did
    // nothing here: the first-person gun's lens and sight parts are glass-tagged, and our copy of the gun (at its world
    // position, not where the game draws the first-person view) was taken for a window: a pale gun-shaped reflection
    // next to the real gun. Every other candidate is committed as before (no alpha test on the camera ray).
    // 0.5.97: the candidate cap was 64. Candidates don't arrive nearest first, so a ray toward the Neon smoke and truss
    // layers used up 64 far ones before reaching the storefront pane 0.4 m away: magenta (no pane) patches that changed
    // every frame = the flicker behind the glass. 512 still guards against a runaway loop (the 0.3.2 hang).
    #define GLASS_CAMERA_PROCEED(q) { gc_ = 0; while (q.Proceed()) { if (q.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE) {         if (++gc_ > 512) q.Abort();         else if (q.CandidateInstanceContributionToHitGroupIndex() != 1u) q.CommitNonOpaqueTriangleHit(); } } }
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> gq;
    gq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x02u, pr);
    GLASS_CAMERA_PROCEED(gq)
    gcFirst = min(gc_, 65535u);
    bool tagged = gq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    bool glassHit = tagged;
    // 0.3.8: the untagged-window search rejects ordinary solid materials (family 0 with the solid flag), the player body
    // (0.4.4) and family 7 (0.5.63: the effect / glowing-panel family: the Neon smoke plume; the glowing panels are solid
    // G-buffer surfaces that already get the main reflection).
    #define GLASS_FALLBACK_OK(q, ok) { ok = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT; if (ok) { if (q.CommittedInstanceContributionToHitGroupIndex() == 1u) ok = false; const uint fb_ = Lods.Load(q.CommittedInstanceID() * 80); const uint fm_ = (fb_ >> 13) & 0x7FFFu; if ((fb_ & 0x1Fu) == 0u && fm_ < MaterialCount && (Materials.Load(fm_ * 288 + 108) & 1u) != 0u) ok = false; if ((fb_ & 0x1Fu) == 7u) ok = false; } }
    // 0.5.99: the search also runs in front of a tagged hit (up to its distance). The Neon storefront pane is untagged;
    // every third frame the tagged ray found a tagged layer on the floor 18 m behind it, which skipped the search: the
    // pane 0.4 m in front lost its reflection that frame (crosshair ring: reflected, reflected, rejected, ...).
    RayDesc pf = pr;
    bool doFall = (covered || statPixel) && !(Flags & 512u);  // 0.4.10: Flags bit 9 = untagged-window fallback off
    if (tagged)
    {
        pf.TMax = gq.CommittedRayT() - 0.01f;
        doFall = doFall && pf.TMax > pf.TMin;
    }
    if (doFall)
    {
        bool useFall = !tagged;
        if (tagged)
        {
            RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> fq;
            fq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x2Bu, pf);
            GLASS_CAMERA_PROCEED(fq)
            GLASS_FALLBACK_OK(fq, useFall)
        }
        if (useFall)
        {
            gq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x2Bu, pf);  // 0.2.64: everything except effects (mask 0x04)
            GLASS_CAMERA_PROCEED(gq)
            gcFall = min(gc_, 65535u);
            ringBits |= 512u;  // fallback used
            tagged = false;
            GLASS_FALLBACK_OK(gq, glassHit)  // 0.5.64: the "clearly in front" tests below apply to tagged hits too
        }
    }    // 0.5.64: a pane stands clearly off the surface behind it (0.3.8 / 0.3.10 tests, until now only for the untagged
    // search). In the Neon video (debug view), tagged see-through layers lying on solid surfaces (the overhead truss,
    // the far walkway floor) flicked to "reflected" from frame to frame: their RT copy sits a few centimetres off the
    // drawn surface, so with the jittered depth it landed in front of the margin in some frames and not in others. In
    // dense smoke every pixel counts as covered, so the score couldn't reject them.
    // 0.5.96: decided per object, not per pixel. Where the floor or an object (the Neon storefront: the cart, the floor at
    // the pane's foot) sits just behind a real pane, the per-pixel test sat right on its margin and flipped with the
    // jittered depth every frame: the pane's reflection flickered on and off in patches. Each sampled pixel now votes and
    // the object's standoff score (share of its pixels clearly off the surface behind) decides for all its pixels: a pane
    // standing in the open scores high; a layer lying on a surface scores low.
    float standValid = 1.0f;
    if (glassHit)
    {
        bool standoff = true;
        bool decalVote = false;  // 0.6.4
        if (depth > 0.0f)
        {
            const float tHit = gq.CommittedRayT();
            // 0.6.4: a decal. Painted stripes and signs are see-through-flagged meshes (material flags 0x12, like a pane) a few
            // cm in front of the wall; the game paints them into the wall's own G-buffer pixels. They never show as see-through
            // glass, so the drawn-solid rule (0.5.126) gave them the solid mask and they cast lamp shadows on the wall (probe
            // 20:47: instance 126996, material 1682, 8 cm in front of the drawn wall). A drawn-solid panel IS the drawn surface
            // (gap ~0); a decal's copy sits clearly in front of it.
            decalVote = opaque - tHit > 0.03f + 0.002f * min(opaque, 1000.0f) && opaque - tHit <= 0.15f + 0.03f * min(opaque, 1000.0f);
            if (opaque - tHit <= 0.15f + 0.03f * min(opaque, 1000.0f))
                standoff = false;
            else
            {
                uint2 gs;
                GDepth.GetDimensions(gs.x, gs.y);
                const uint2 g = min(uint2(uv * float2(gs)), gs - 1);
                const float3 nb = DecodeNormalWorld(GNormal[g].xy);
                if (abs(dot(dir * (tHit - opaque), nb)) < 0.2f)
                    standoff = false;
            }
        }
        const uint si = gq.CommittedInstanceID();
        if (si < GlassStatCap && !(Flags & 65536u))
        {
            if (rotPixel)
            {
                Out.InterlockedAdd(GlassStandBase + si * 8u, 1u);
                if (standoff)
                    Out.InterlockedAdd(GlassStandBase + si * 8u + 4u, 1u);
                if (decalVote)
                    Out.InterlockedAdd(GlassDecalBase + si * 4u, 1u);  // 0.6.4
            }
            float ss = asfloat(Out.Load(GlassStandScoreBase + si * 4u));
            if (!(ss >= 0.0f && ss <= 1.0f)) ss = 0.0f;
            standValid = saturate((ss - 0.35f) / 0.2f);
        }
        else
            standValid = standoff ? 1.0f : 0.0f;  // untracked record, or the 0.5.95 per-pixel test (Flags bit 16)
        if (standValid <= 0.0f)
            glassHit = false;
    }
    const uint inst = glassHit ? gq.CommittedInstanceID() : 0xFFFFFFFFu;
    if (gq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        ringInst = gq.CommittedInstanceID();
        ringT = gq.CommittedRayT();
        ringBits |= tagged ? 32u : 0u;
        ringBits |= ((Lods.Load(ringInst * 80) & 0x1Fu) << 24);  // family
    }
    ringStand = standValid;
    if (glassHit) ringBits |= 64u;
    // 0.5.61: count the sample (unbiased: taken whether or not the pixel is covered).
    if (statPixel && glassHit && inst < GlassStatCap)
    {
        Out.InterlockedAdd(GlassStatsBase + inst * 8u, 1u);
        if (covered)
            Out.InterlockedAdd(GlassStatsBase + inst * 8u + 4u, 1u);
    }
    // 0.5.126: the camera ray above stops short of the visible surface, so a glass-tagged object the game draws as that
    // surface (a G-buffer panel with pane-like material flags) was never sampled. On statistics pixels not covered by OIT
    // glass, look for a glass-tagged object right at the visible surface: there, the game drew it solid (a sample that
    // isn't see-through). Real panes aren't in the depth buffer, so they aren't found here.
    if (statPixel && !glassHit && !covered && opaque > 0.2f && opaque < 1.0e4f)
    {
        RayDesc sr = pr;
        sr.TMin = max(opaque - (0.1f + opaque * 0.02f), 0.05f);
        sr.TMax = opaque + 0.1f + opaque * 0.02f;
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> sq;
        sq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x02u, sr);
        uint sc_ = 0;
        while (sq.Proceed())
        {
            if (sq.CandidateType() == CANDIDATE_NON_OPAQUE_TRIANGLE)
            {
                if (++sc_ > 64) sq.Abort();
                else if (sq.CandidateInstanceContributionToHitGroupIndex() != 1u) sq.CommitNonOpaqueTriangleHit();
            }
        }
        if (sq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && sq.CommittedInstanceID() < GlassStatCap)
            Out.InterlockedAdd(GlassStatsBase + sq.CommittedInstanceID() * 8u, 1u);
    }
    const float score = glassHit ? GlassScore(inst) : 0.0f;
    // Full strength from a score of 0.9, none below 0.7 (0.5.63: was 0.85 / 0.5; smoke that covers itself scored up to
    // 0.6, a real pane scores ~1 and loses only a little at its edges).
    const float valid = (scoreGate ? saturate((score - 0.7f) / 0.2f) : 1.0f) * standValid;  // 0.5.96: x standoff
    if (centre)
    {
        Rad.Store(0, 0x504D4447u);
        Rad.Store(4, covered ? 1u : 0u);
        Rad.Store(8, glassHit ? inst : 0xFFFFFFFFu);
        Rad.Store(28, asuint(scoreGate ? score : -1.0f));
        if (glassHit)
        {
            // 0.2.62: F8 dump of what the glass pass found at the screen centre (read back by RecordGlassReflections):
            // 0 'GDMP', 4 covered, 8 instance, 12 tagged, 16 distance, 20 LOD dword 0 (material | type), 24 primitive,
            // 28 score (0.5.61, -1 = no score gate), 32..127 instance record (96 B), 128..415 standard material entry.
            const uint bucket = Lods.Load(inst * 80);
            Rad.Store(12, tagged ? 1u : 0u);
            Rad.Store(16, asuint(gq.CommittedRayT()));
            Rad.Store(20, bucket);
            Rad.Store(24, gq.CommittedPrimitiveIndex());
            for (uint b = 0; b < 96; b += 4) Rad.Store(32 + b, Instances.Load(inst * 96 + b));
            const uint mat = (bucket >> 13) & 0x7FFFu;
            if ((bucket & 0x1Fu) == 0 && mat < MaterialCount)
                for (uint m = 0; m < 288; m += 4) Rad.Store(128 + m, Materials.Load(mat * 288 + m));
        }
    }
    if (!glassHit || (gated && !covered) || valid <= 0.0f)
    {
        if (glassHit && covered && valid <= 0.0f)
            dbg = float3(1.0f, 0.45f, 0.0f);  // orange: the game draws no glass on this object, only smoke over it
        ringValid = valid;
        GLASS_DEBUG_OUT
        GLASS_RING(3u)
        return;
    }
    dbg = valid < 1.0f ? float3(0.0f, 1.0f, 0.0f) : tagged ? float3(1.0f, 1.0f, 0.0f) : float3(1.0f, 1.0f, 1.0f);
    const float tg = gq.CommittedRayT();
    const float3 n = GeometricNormal(inst, gq.CommittedPrimitiveIndex(), gq.CommittedObjectToWorld3x4(), dir);
    const float ndv = saturate(dot(n, -dir));
    const float fresnel = 0.04f + 0.96f * pow(1.0f - ndv, 5.0f);
    const float3 r = reflect(dir, n);

    RayDesc ray;
    ray.Origin = pr.Origin + dir * tg + n * (0.02f + tg * 0.001f);
    ray.Direction = r;
    ray.TMin = 0.0f;
    ray.TMax = MaxDistance;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
    [loop] for (uint st = 0; st < 4; ++st)  // 0.37.2
    {
        rq.TraceRayInline(Scene, RAY_FLAG_NONE, kReflectMask, ray);  // 0.5.121
        PROCEED_ALPHA_NOPLAYER(rq)
        if (st == 3 || rq.CommittedStatus() != COMMITTED_TRIANGLE_HIT || !UNDERSIDE_OF_STANDIN(rq))
            break;
        ray.TMin = rq.CommittedRayT() + 0.01f;
    }

    const float e = max(Exposure(), 1e-6f);
    const float3 ambient = Ambient.xxx * ProbeAmbient / e;  // no probe here: a flat ambient (scene units)
    float3 radiance;
    if (rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        const float pix = PixelAngle();
        radiance = ShadeHit(ray.Origin, r, rq.CommittedRayT(), rq.CommittedInstanceID(), rq.CommittedPrimitiveIndex(),
            rq.CommittedTriangleBarycentrics(), rq.CommittedObjectToWorld3x4(), ambient, 1.0f / e, float2(tg * pix, pix));
        {
            const float3 lw = float3(0.3f, 0.59f, 0.11f);
            ringParts = float4(dot(g_shAlbedo, lw), dot(g_shEmission * e, lw), dot(g_shLamps * e, lw), dot(g_shOther * e, lw));
        }
        // 0.5.113: + the object's learned glow (video screens), from the main reflection pass's memory (Flags bit 20 = usable)
        if ((Flags & (1u << 20)) && rq.CommittedInstanceID() < kShadeCacheCap)
        {
            // 0.5.190: + the object's learned brightness correction (main pass, 0.5.75), as the main reflections apply it.
            // Cydonia glass railing: off-screen floor hits shaded ~10x brighter than the screen (lamps 4.3 HDR, unshadowed)
            // made a bright "square" in the glass whose edge (the screen border, reflected) moved with the camera.
            const float4 corr = asfloat(Rad.Load4(ShadeCacheAddr(rq.CommittedInstanceID())));
            if (corr.w > 0.5f && all(isfinite(corr)))
                radiance *= clamp(corr.rgb, 1.0f / 64.0f, 8.0f);
            const float3 glow = GlowOf(ReflGlowAddr(rq.CommittedInstanceID()), rq.CommittedInstanceID());
            radiance += glow;
            ringGlow = dot(glow * e, float3(0.3f, 0.59f, 0.11f));
        }
        else
            ringGlow = (Flags & (1u << 20)) ? -2.0f : -1.0f;  // -1 = glow memory not usable in this pass
        ringHit = rq.CommittedInstanceID();
        ringHitLod = Lods.Load(rq.CommittedInstanceID() * 80u);
    }
    else
    {
        // 0.5.70: a softer, less blue miss colour (the old sky blue tinted every window in interiors such as Neon).
        radiance = float3(0.55f, 0.6f, 0.7f) * Ambient * 1.6f * saturate(r.z * 0.5f + 0.5f) / e;
    }
    // 0.5.70: a hit that was visible last frame takes its real lit colour from last frame's image (the GI capture), as the
    // main reflections do since 0.4.4: people, signs and lit walls keep the game's own detail and colour instead of our
    // flat hit shading. Pixels behind smoke, glass and metal are marked unusable in that image and stay ray traced.
    if ((Flags & 2048u) && rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        ringLookup = 1u;  // 0.5.115: 1 off screen last frame
        const float3 prel = ray.Origin + r * rq.CommittedRayT() - asfloat(Out.Load3(GlassCamBase));
        const float4 clip = prel.x * asfloat(Out.Load4(GlassCamBase + 80)) + prel.y * asfloat(Out.Load4(GlassCamBase + 96)) +
                            prel.z * asfloat(Out.Load4(GlassCamBase + 112)) + asfloat(Out.Load4(GlassCamBase + 128));
        if (clip.w > 1e-4f)
        {
            const float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
            if (all(uvp >= 0.0f) && all(uvp < 1.0f))
            {
                const uint2 pp = min(uint2(uvp * float2(Size)), Size - 1);
                const uint2 d = PrevFrame.Load2((pp.y * Size.x + pp.x) * 8);
                const float expect = length(prel);
                ringLookup = PrevDistance(d.y) < 0.0f ? 2u : 3u;  // 2 under smoke/glass/metal, 3 distance mismatch
                if (abs(PrevDistance(d.y) - expect) < 0.03f * expect + 0.1f)
                {
                    ringLookup = 4u;  // used
                    radiance = UnpackR11G11B10(d.x) / e;
                    ringBits |= 256u;  // 0.5.98: colour from last frame's image
                }
            }
        }
    }
    // 0.5.143: was 64x the exposure's white. Spaceport roof pane, camera still: on 1 frame in 10 the reflection ray grazed
    // a light panel (instance 28174, emission ~43 HDR lum against ~0.35 for what it normally hits), so the glass flashed.
    // 4x, as GI (0.4.6): lamps still read bright in windows, but a stray hit can't light up the whole pane.
    radiance = min(radiance, 4.0f / e);
    ringValid = valid;
    ringLum = dot(radiance * e, float3(0.3f, 0.59f, 0.11f));
    if (rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ringBits |= 128u;
    if (debugView)
    {
        GLASS_DEBUG_OUT
        GLASS_RING(4u)
        return;
    }
    // 0.5.61: no per-pixel coverage fade any more (it followed the smoke density); the object's score sets the strength.
    // 0.5.70: written to the reflection layer; GlassComposite blurs it and adds it to the scene.
    float3 glassOut = radiance * e * fresnel * GlassStrength * valid;
    // 0.6.57: average over a few frames while the view is still. One reflection ray per pixel with the camera's sub-pixel
    // jitter lands on a thin light strip one frame and the beam beside it the next (owner videos of the New Atlantis roof
    // glass; probe: 0.75 / 0.42 alternating with a still camera). Still = this glass point sat within 1.5 pixels of here last
    // frame and at the same distance; while moving, only this frame's ray is used, so nothing smears.
    const float prevT = asfloat(glassPrev.y);
    if ((Flags & 2048u) && prevT > 0.0f && abs(prevT - tg) < 0.02f * tg + 0.05f)
    {
        const float3 grel = pr.Origin + dir * tg - asfloat(Out.Load3(GlassCamBase));
        const float4 gclip = grel.x * asfloat(Out.Load4(GlassCamBase + 80)) + grel.y * asfloat(Out.Load4(GlassCamBase + 96)) +
                             grel.z * asfloat(Out.Load4(GlassCamBase + 112)) + asfloat(Out.Load4(GlassCamBase + 128));
        if (gclip.w > 1e-4f)
        {
            const float2 gpx = float2(gclip.x / gclip.w * 0.5f + 0.5f, 0.5f - gclip.y / gclip.w * 0.5f) * float2(Size);
            if (length(gpx - (float2(p) + 0.5f)) < 1.5f)
                glassOut = lerp(UnpackR11G11B10(glassPrev.x), glassOut, 0.15f);
        }
    }
    Out.Store2(reflAddr, uint2(PackR11G11B10(glassOut), asuint(max(tg, 1e-3f))));
    // 0.6.137: refraction. The pane is treated as a slab: the view ray bends in at the front face, crosses the glass, and
    // bends back out at a parallel back face, so it leaves in its old direction but shifted sideways (more at a slant, none
    // head-on). That shift is applied to this frame's image.
    // 0.6.138: as one smooth warp, measured 1 m behind the glass, whatever is really there. 0.6.137 traced to the true
    // surface and kept the game's pixel wherever the image showed something else there: people showed twice, once shifted
    // and once in place.
    if (GlassRefrMode != 0u)
    {
        // 0.32.4: a sign never bends its own face (owner), but everything seen THROUGH glass does, signs and water included.
        // So no warp only where the "pane" is part of the sign: something within 0.3 m behind it (a cover or a layer on a
        // surface, nothing to look through), or a screen / hologram (mask 0x08) or glowing card (mask 0x10 with an emission
        // material; 0x10 also holds objects the game doesn't draw) in front of the pane or within 0.3 m behind it.
        RayDesc xr = pr;
        xr.TMax = tg + 0.3f;
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE> xq;
        xq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x08u, xr);
        xq.Proceed();
        bool still = opaque - tg < 0.3f || xq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
        if (!still)
        {
            RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_NON_OPAQUE> cq;
            cq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x10u, xr);
            uint cards = 0;
            while (cq.Proceed())
            {
                if (cq.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE)
                    continue;
                if (++cards > 32u) { cq.Abort(); break; }
                const uint bucket = Lods.Load(cq.CandidateInstanceID() * 80u);
                const uint mat = (bucket >> 13) & 0x7FFFu;
                if ((bucket & 0x1Fu) == 0u && mat < MaterialCount && Materials.Load(mat * 288 + 16) != 0u)
                    cq.CommitNonOpaqueTriangleHit();
            }
            still = cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
        }
        if (still)
            Out.Store(GlassShiftBase + refrIndex, kRefrStill);  // GlassComposite also tapers its neighbours toward it
        if (!still)
        {
            const float2 shift = clamp(RefrShift(pr.Origin, dir, tg, n, p) * saturate(valid), -256.0f, 256.0f);
            Out.Store(GlassShiftBase + refrIndex, f32tof16(shift.x) | (f32tof16(shift.y) << 16));
        }
    }
    GLASS_RING(5u)
}

// 0.41.5: "not this glass" at a pixel (1) or the same pane (0), and the same between pixels (bilinear), so the refraction's
// taper toward the pane's edge changes smoothly from pixel to pixel.
float GlassOffPixel(int2 q, float tc, float tol, bool waterPx)
{
    if (any(q < 0) || any(q >= int2(Size)))
        return 0.0f;  // the screen's border is not the pane's edge
    const uint qi = uint(q.y) * Size.x + uint(q.x);
    const float tq = asfloat(Out.Load(GlassReflBase + qi * 8u + 4u));
    const uint sq = Out.Load(GlassShiftBase + qi * 4u);
    return (sq == kRefrStill || (!waterPx && tq > 0.0f ? abs(tq - tc) > tol : sq == 0u)) ? 1.0f : 0.0f;
}
float GlassOffAt(float2 at, float tc, float tol, bool waterPx)
{
    const int2 a = int2(floor(at));
    const float2 f = at - float2(a);
    return lerp(lerp(GlassOffPixel(a, tc, tol, waterPx), GlassOffPixel(a + int2(1, 0), tc, tol, waterPx), f.x),
                lerp(GlassOffPixel(a + int2(0, 1), tc, tol, waterPx), GlassOffPixel(a + int2(1, 1), tc, tol, waterPx), f.x), f.y);
}
float3 GlassBehind(float2 sp)
{
    sp = clamp(sp, 0.0f, float2(Size) - 1.0f);
    const uint2 a = uint2(sp), b = min(a + 1u, Size - 1u);
    const float2 f2 = sp - float2(a);
    const float3 c00 = UnpackR11G11B10(Out.Load(GlassRefrBase + (a.y * Size.x + a.x) * 4u));
    const float3 c10 = UnpackR11G11B10(Out.Load(GlassRefrBase + (a.y * Size.x + b.x) * 4u));
    const float3 c01 = UnpackR11G11B10(Out.Load(GlassRefrBase + (b.y * Size.x + a.x) * 4u));
    const float3 c11 = UnpackR11G11B10(Out.Load(GlassRefrBase + (b.y * Size.x + b.x) * 4u));
    return lerp(lerp(c00, c10, f2.x), lerp(c01, c11, f2.x), f2.y);
}

// 0.5.70: blurs the glass reflection layer and adds it to the scene. BlurPx = radius in pixels (0 = sharp). Only glass
// pixels at a similar distance are mixed, so the blur never crosses a pane's edge or mixes two panes.
[numthreads(8, 8, 1)]
void GlassComposite(uint3 tid : SV_DispatchThreadID)
{
    const uint2 p = tid.xy;
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    uint2 c = Out.Load2(GlassReflBase + (p.y * Size.x + p.x) * 8u);
    const float tcs = asfloat(c.y);
    const uint packed = GlassRefrMode != 0u ? Out.Load(GlassShiftBase + (p.y * Size.x + p.x) * 4u) : 0u;
    const bool bends = packed != 0u && packed != kRefrStill;
    const bool view = (Flags & (1u << 23)) != 0u && GlassRefrMode != 0u;  // 0.115.0 (P95): the refraction view
    if (!(abs(tcs) > 0.0f) && !bends && !(view && packed == kRefrStill))
        return;
    // 0.6.82: water pixels are stored at minus the distance and have their own radius. BlurPx carries two half floats:
    // glass radius | water radius << 16. Owner: the pool reflections were very blurry (the glass radius, 8 px at 1440p).
    // 0.32.5: a bending pixel with nothing stored is water behind glass whose reflection ray met the sky.
    const bool waterPx = !(tcs > 0.0f);
    float tc = abs(tcs);
    const float radius = f16tof32(waterPx ? (asuint(BlurPx) >> 16) : (asuint(BlurPx) & 0xFFFFu));
    float2 bent = float2(0.0f, 0.0f);  // the shift actually applied here, in pixels
    float edge = 1.0f;                 // 0..1: how far this pixel is from the pane's edge, in units of the search reach
    const float2 shift = float2(f16tof32(packed & 0xFFFFu), f16tof32(packed >> 16));
    const float len = bends ? length(shift) : 0.0f;
    if (bends && len > 0.25f)
    {
        // 0.32.1: the 0.6.139 warp again (owner liked how it bends things; 0.6.140's even shift is gone). The shift tapers
        // to nothing at the pane's edge: find the nearest pixel that is not this glass (frame, wall, someone in front),
        // looking 2x the shift (+ 1) around; the shift grows from 0 there to full that far in. On narrow panes that
        // pinches and waves straight things behind the glass. Nothing can repeat. 0.32.5: water behind the pane counts as
        // the same glass (it records a shift), so the bend carries across the waterline.
        const float reach = 2.0f * len + 1.0f;
        const float tol = 0.1f * tc + 0.3f;
        [loop] for (uint k = 0u; k < 8u; ++k)
        {
            const float2 d = float2(cos(float(k) * 0.7853982f), sin(float(k) * 0.7853982f)) * reach;
            [loop] for (uint s = 1u; s <= 8u; ++s)
            {
                const float f = float(s) / 8.0f;
                if (f - 0.125f >= edge)
                    break;
                const int2 q = int2(round(float2(p) + d * f));
                if (any(q < 0) || any(q >= int2(Size)))
                    break;  // the screen's border is not the pane's edge
                if (GlassOffPixel(q, tc, tol, waterPx) > 0.5f)
                {
                    // 0.41.5: where between the last step and this one the pane ends (was: always the last step, so the
                    // taper jumped in eighths and lines seen through the pane came out saw-toothed near its edge).
                    const float o0 = GlassOffAt(float2(p) + d * (f - 0.125f), tc, tol, waterPx);
                    const float o1 = GlassOffAt(float2(p) + d * f, tc, tol, waterPx);
                    edge = min(edge, f - 0.125f + 0.125f * saturate((0.5f - o0) / max(o1 - o0, 1e-3f)));
                    break;
                }
            }
        }
        bent = shift * max(edge, 0.0f);
        // 0.115.3 (P95): and to nothing at the screen edge: past it there is no picture, and the last pixels smeared.
        const float2 rim = min(float2(p), float2(Size) - 1.0f - float2(p));
        bent *= saturate(min(rim.x, rim.y) / (len + 1.0f));
    }
    // Water's reflection bends with it: take it from where the bent view points (glass reflections stay where they are).
    int2 centre = int2(p);
    if (waterPx && any(bent != 0.0f))
    {
        const int2 q = clamp(int2(round(float2(p) + bent)), int2(0, 0), int2(Size) - 1);
        const uint2 there = Out.Load2(GlassReflBase + (uint(q.y) * Size.x + uint(q.x)) * 8u);
        if (asfloat(there.y) < 0.0f)
        {
            centre = q;
            c = there;
            tc = -asfloat(there.y);
        }
    }
    float3 sum = UnpackR11G11B10(c.x);
    float wsum = 1.0f;
    if (radius >= 0.5f && tc > 0.0f)
    {
        const float step = radius / 3.0f;
        const float tol = 0.03f * tc + 0.05f;
        [loop] for (int dy = -3; dy <= 3; ++dy)
        {
            [loop] for (int dx = -3; dx <= 3; ++dx)
            {
                if (dx == 0 && dy == 0)
                    continue;
                const int2 q = clamp(centre + int2(round(float2(dx, dy) * step)), int2(0, 0), int2(Size) - 1);
                const uint2 n = Out.Load2(GlassReflBase + (uint(q.y) * Size.x + uint(q.x)) * 8u);
                const float tns = asfloat(n.y);
                if (!(abs(tns) > 0.0f) || (tns < 0.0f) != waterPx)
                    continue;  // empty, or glass next to water (never mixed)
                const float tn = abs(tns);
                const float w = exp(-float(dx * dx + dy * dy) / 4.5f) * saturate(1.0f - abs(tn - tc) / tol);
                sum += UnpackR11G11B10(n.x) * w;
                wsum += w;
            }
        }
    }
    const uint addr = p.y * PitchBytes + p.x * 4;
    float3 behind = UnpackR11G11B10(Out.Load(addr));
    if (any(bent != 0.0f))  // 0.6.137: the bent view through the glass
    {
        const float2 sp = float2(p) + bent;
        float3 seen = GlassBehind(sp);
        if (edge < 1.0f)  // 0.41.5: where the warp is squeezing toward the edge, average around the point (less jagged)
            seen = 0.25f * (GlassBehind(sp + float2(-0.6f, -0.2f)) + GlassBehind(sp + float2(0.2f, -0.6f)) +
                            GlassBehind(sp + float2(0.6f, 0.2f)) + GlassBehind(sp + float2(-0.2f, 0.6f)));
        behind = lerp(behind, seen, RtFade());
    }
    if (view)  // 0.115.0 (P95): green = bent (brighter = further), yellow to red = bend cut toward the pane's edge,
    {          // blue = held still on purpose, magenta = glass with no bend worked out
        float3 c2 = float3(1.0f, 0.0f, 1.0f);
        if (packed == kRefrStill)
            c2 = float3(0.0f, 0.2f, 1.0f);
        else if (bends)
            c2 = float3(1.0f - saturate(edge), saturate(edge) * (0.25f + 0.75f * saturate(len / 20.0f)), 0.0f);
        const float lum = max(dot(behind, float3(0.2126f, 0.7152f, 0.0722f)), 0.05f);
        Out.Store(addr, PackR11G11B10(lerp(behind, c2 * lum * 2.0f, 0.6f)));
        return;
    }
    Out.Store(addr, PackR11G11B10(behind + sum / wsum * RtFade()));  // 0.5.104: x fade-in
}

// 0.5.61: per-object score update, one thread per instance record, after Glass. Rises slowly toward this frame's
// covered share (about 0.5 s to validate a new pane) and drops fast (smoke can't keep a phantom validated for long).
[numthreads(64, 1, 1)]
void GlassScoreUpdate(uint3 tid : SV_DispatchThreadID)
{
    const uint i = tid.x;
    if (i >= GlassStatCap)
        return;
    // 0.5.96: standoff score (see Glass): about 0.5 s to accept, 0.25 s to drop; always updated (Flags bit 10 only
    // skips the coverage score below).
    const uint2 st = Out.Load2(GlassStandBase + i * 8u);
    // 0.6.4: decal score (share of samples lying a few cm in front of the drawn surface), same pace as the standoff score
    const uint dsa = GlassDecalScoreBase + i * 4u;
    float ds = asfloat(Out.Load(dsa));
    if (!(ds >= 0.0f && ds <= 1.0f)) ds = 0.0f;
    float dr = 0.0f;
    if (st.x >= 2u)
    {
        dr = float(min(Out.Load(GlassDecalBase + i * 4u), st.x)) / float(st.x);
        ds += (dr - ds) * (dr > ds ? 0.12f : 0.06f) * min(float(st.x) / 16.0f, 1.0f);  // quick to call a decal, slow to undo
        Out.Store(dsa, asuint(saturate(ds)));
        Out.Store(GlassDecalBase + i * 4u, 0u);
        const uint ssa = GlassStandScoreBase + i * 4u;
        float ss = asfloat(Out.Load(ssa));
        if (!(ss >= 0.0f && ss <= 1.0f)) ss = 0.0f;
        const float sr = float(min(st.y, st.x)) / float(st.x);
        ss += (sr - ss) * (sr > ss ? 0.06f : 0.12f) * min(float(st.x) / 16.0f, 1.0f);
        Out.Store(ssa, asuint(saturate(ss)));
        Out.Store2(GlassStandBase + i * 8u, uint2(0u, 0u));
    }
    if (Flags & 1024u)
        return;  // coverage score gate off
    const uint2 c = Out.Load2(GlassStatsBase + i * 8u);
    if (c.x < 2u)
        return;  // too few samples: keep counting into next frame
    const float ratio = float(min(c.y, c.x)) / float(c.x);
    const uint sa = GlassStatsBase + GlassStatCap * 8u + i * 4u;
    float s = asfloat(Out.Load(sa));
    if (!(s >= 0.0f && s <= 1.0f)) s = 0.0f;
    const float w = min(float(c.x) / 16.0f, 1.0f);
    s += (ratio - s) * (ratio > s ? 0.04f : 0.25f) * w;
    Out.Store(sa, asuint(saturate(s)));
    Out.Store2(GlassStatsBase + i * 8u, uint2(0u, 0u));
    // 0.5.126: "drawn solid" bit per record (Rad is rebound to the bit array for this dispatch). A glass-tagged object the
    // game draws as an ordinary solid surface (never see-through where the glass ray finds it) gets the bit; the TLAS
    // build then gives it the solid mask too, so reflection rays stop passing through it. Set only when both the score and
    // this frame's samples say solid (a new pane starts at score 0 but samples near 1), cleared once either says see-through.
    // 0.5.225: cleared only by the score (was: either), so one frame of see-through samples no longer flips it (~0.2 s now);
    // and a second bit per material (family << 15 | material index, after the record bits): set with a record's bit,
    // cleared when a record of that material scores see-through. The TLAS build gives a new copy of a material known to be
    // drawn solid the solid mask from its first frame. The 0.5.224 soak run: 1,245 glass -> drawn-solid switches near the
    // camera (materials 672, 141, 261, 105), each a copy walked up to that started as glass (lamp light, reflections and
    // GI through it) and turned solid a moment later: lamp, GI and reflection pops.
    if ((Flags & 2u) && c.x >= 4u)
    {
        const uint word = (i >> 5) * 4u, bit = 1u << (i & 31u);
        const uint bucket = Lods.Load(i * 80);
        const uint mkey = ((bucket & 0x1Fu) << 15) | ((bucket >> 13) & 0x7FFFu);
        const uint mword = GlassStatCap / 8u + (mkey >> 5) * 4u, mbit = 1u << (mkey & 31u);
        // 0.5.227: + a "known see-through" bit per record (after the material bits). The material bit applies only to copies
        // not scored yet: a see-through copy of a material that also has solid copies (materials 76, 1545) followed the
        // material bit, which its own score kept clearing and the solid copies kept setting: ~2,400 flips each way per run.
        const uint gword = GlassStatCap / 8u + 131072u + word;
        // 0.6.4: never for a decal (it gets the see-through bit instead, so its material's solid bit doesn't apply to it)
        // 0.6.18: a record already masked solid turns decal only by its score, and never once it has flipped before (as in the
        // see-through branch below). This frame's raw decal share (dr) alone cleared the solid bit for one frame and the next
        // frame set it again: the 0.6.17 soak logged ~400 one-frame glass <-> drawn-solid switches, still camera (material 117,
        // ~7 m panels 8 m away: records 703 x166, 733 x97), behind most of its lamp, GI and reflection pops.
        const uint fword = GlassStatCap / 8u + 131072u + GlassStatCap / 8u + 131072u + word;  // 0.6.17: flipped before
        const bool solidNow = (Rad.Load(word) & bit) != 0u;
        const bool latched = solidNow && (Rad.Load(fword) & bit) != 0u;
        const bool decal = solidNow ? (ds > 0.5f && !latched) : (ds > 0.5f || dr > 0.5f);
        // 0.6.16: a "mixed" bit per material (after the see-through bits): set for good once a see-through copy finds the
        // material bit set by a solid copy. Solid and see-through copies of one material set and cleared the material bit
        // every frame in whatever order the threads ran, so every copy not scored yet (off screen, far) followed a bit that
        // flipped many times a second: the 0.6.13 soak counted 5,000-8,000 glass <-> drawn-solid switches per 5 s (material
        // 313: 209 objects, record 12612 16 times), each one a GI, reflection or lamp pop. The TLAS build ignores the material
        // bit of a mixed material, so such copies stay glass until their own score says solid.
        const uint xword = GlassStatCap / 8u + 131072u + GlassStatCap / 8u + (mkey >> 5) * 4u;
        // 0.6.152: the same two bits per shape (see BuildInstances): "a copy is drawn solid" and "a copy is see-through"
        const uint skey = 0x80000u | (((mkey * 0x9E3779B1u) ^ (Lods.Load(i * 80 + 4) * 0x85EBCA77u)) >> 13);
        const uint sword = GlassStatCap / 8u + (skey >> 5) * 4u, sbit = 1u << (skey & 31u);
        const uint sxword = GlassStatCap / 8u + 131072u + GlassStatCap / 8u + (skey >> 5) * 4u;
        if (decal || (s > 0.5f && !latched))
            Rad.InterlockedOr(sxword, sbit);
        else if (s < 0.15f && ratio < 0.15f)
            Rad.InterlockedOr(sword, sbit);
        if (decal)
        {
            if (solidNow)
                Rad.InterlockedOr(fword, bit);  // 0.6.18: a second flip back stays solid
            Rad.InterlockedAnd(word, ~bit);
            uint before;
            Rad.InterlockedAnd(mword, ~mbit, before);
            if (before & mbit)
                Rad.InterlockedOr(xword, mbit);
            Rad.InterlockedOr(gword, bit);
        }
        else if (s < 0.15f && ratio < 0.15f)
        {
            Rad.InterlockedOr(word, bit);
            Rad.InterlockedOr(mword, mbit);
            Rad.InterlockedAnd(gword, ~bit);
        }
        else if (s > 0.5f && !latched)
        {
            // 0.6.17: a record going from solid back to see-through notes it (5th array, per record); the second time it stays
            // solid (the condition above). 0.6.16 soak: a few glass panels still flipped by themselves, up to 25 times in 5 s
            // (material 251, 4-10 m away): being masked solid changes the very samples that score them.
            if (solidNow)
                Rad.InterlockedOr(fword, bit);
            Rad.InterlockedAnd(word, ~bit);
            uint before;
            Rad.InterlockedAnd(mword, ~mbit, before);
            if (before & mbit)
                Rad.InterlockedOr(xword, mbit);  // 0.6.16: this material has both kinds: mixed
            Rad.InterlockedOr(gword, bit);
        }
    }
}

// ---------------------------------------------------------------- 0.3.0: RT diffuse GI
// Replaces the game's indirect diffuse (GatherIndirect SV_Target0 = diffuse colour / pi x irradiance x exposure, with
// diffuse colour = albedo x (1 - metalness)) by ray-traced one-bounce light: one cosine-weighted ray per trace cell, hits
// shaded like reflection hits (sun with shadow, the game's local lights, plus a share of the game's own ambient as a
// multi-bounce stand-in), escaped rays see the game's ambient. Three passes over the same root signature:
//   GiTrace (trace grid) -> GiTemporal (trace grid, reprojected history) -> GiResolve (full res, edge-aware filter).
// Out = GI output footprint, GameSpec = copy of the game's indirect diffuse, Rad = GI scratch buffer.
// Constants the GI passes reuse (unused by them otherwise):
#define GiStrength    GlassStrength     // output scale (1 = physical)
#define GiBounce      GlassMinCoverage  // share of the game's ambient that lights ray hits (multi-bounce stand-in)
#define GiTraceOffset GlassDepthIndex   // byte offsets in Rad: this frame's ray results,
#define GiHistRead    GlassMomentIndex  //   last frame's history,
#define GiHistWrite   SmoothTypes       //   this frame's history,
#define GiPrevOffset  Mode              //   last frame's camera (PerScene rows 0..8)
#define GiRayLength   FadeStart
#define GiMaxHistory  FadeEnd
#define GiRadius      BlurPx            // spatial filter radius, trace cells
#define GiScreenLight GlassRoughScale   // 0.3.3: scale of light taken from last frame's image (1 = physical; >1 can run away)
#define GiGlowBoost MinWeight           // 0.5.144: extra scale for self-lit surfaces at GI hits (screens, signs; 1 = physical)
uint GiGlowAddr(uint inst) { return GiPrevOffset + 512u + GlowSlot(inst) * 16u; }  // 0.5.109: glow memory after the camera rows
// Flags: bit 6 (64) = history usable, bit 7 (128) = debug: show the GI light alone (grey surfaces),
//        bit 8 (256) = PrevFrame (last frame's lit image) usable.

struct GiPix
{
    bool   valid;
    float3 posRel, n, diffuse;
    float  viewDist;
    float  ao;  // 0.5.135: the material's baked ambient occlusion (G-buffer t2.x)
};

GiPix LoadGiPixel(uint2 p)
{
    GiPix s = (GiPix)0;
    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    const float2 uv = (float2(p) + 0.5f) / float2(Size);
    const uint2 g = min(uint2(uv * float2(gs)), gs - 1);
    const float depth = GDepth[g];
    if (depth <= 0.0f)
        return s;
    s.n = DecodeNormalWorld(GNormal[g].xy);
    float giRough_, giMetal_;
    GameRoughMetal(g, giRough_, giMetal_);  // 0.5.108: skin/hair are not metal
    s.diffuse = GAlbedo[g].rgb * (1.0f - giMetal_);
    s.ao = saturate(GMat[g].x);  // 0.5.135
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(depth) * PerSceneRows[15] + PerSceneRows[16];
    s.posRel = h.xyz / h.w;
    s.viewDist = length(s.posRel);
    s.valid = s.viewDist > 0.0f;
    // 0.5.47: a normal clearly facing away from the camera (two-sided thin surfaces such as the lobby chair backs) sent
    // the GI rays out of the back, into the chair frame: dark frame-shaped patterns on the chairs. Face it to the camera.
    if (s.valid && dot(s.n, s.posRel) > 0.25f * s.viewDist)
        s.n = -s.n;
    return s;
}

uint GiHash(uint x)
{
    x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
    return x;
}

// The game's own ambient at a pixel, as radiance (scene units): its indirect diffuse / (diffuse colour x exposure).
float3 GiGameRadiance(uint addr, float3 diffuse, float e)
{
    return UnpackR11G11B10(GameSpec.Load(addr)) / (max(diffuse, 0.04f.xxx) * e);
}

uint4 GiPackCell(float3 L, float count, float viewDist, float3 n)
{
    return uint4(f32tof16(L.r) | (f32tof16(L.g) << 16), f32tof16(L.b) | (f32tof16(count) << 16), asuint(viewDist), PackNormal(n));
}

void GiUnpackCell(uint4 d, out float3 L, out float count, out float viewDist, out float3 n)
{
    L = float3(f16tof32(d.x & 0xFFFFu), f16tof32(d.x >> 16), f16tof32(d.y & 0xFFFFu));
    count = f16tof32(d.y >> 16);
    viewDist = asfloat(d.z);
    n = UnpackNormal(d.w);
}

uint2 GiCellPixel(uint2 q)
{
    const uint2 jitter = TraceJitter(Frame);  // 0.5.92
    return min(q * TraceScale + jitter, Size - 1);
}

// 0.4.7: world position of last frame's sample in trace cell pq: last frame's camera (rows 0 and 13..16 stored at
// `prev`), the pixel last frame's jitter picked in that cell, and the view distance stored with it.
float3 PrevSampleWorld(uint prev, uint2 pq, float dist)
{
    const uint2 jitter = TraceJitter(Frame - 1u);  // 0.5.92
    const uint2 pp = min(pq * TraceScale + jitter, Size - 1);
    const float2 uv = (float2(pp) + 0.5f) / float2(Size);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * asfloat(Rad.Load4(prev + 208)) + ndc.y * asfloat(Rad.Load4(prev + 224)) +
                     asfloat(Rad.Load4(prev + 240)) + asfloat(Rad.Load4(prev + 256));  // depth 1 = near plane
    return asfloat(Rad.Load3(prev)) + normalize(h.xyz / h.w) * dist;
}

// 0.4.7: is last frame's sample on this surface? Same plane (distance along the normal), not the same distance from the
// camera: on walls and ceilings seen at a slant, neighbouring pixels differ by more than 5% in camera distance, so the
// old test kept throwing their history away while moving (raw noise, blurred wide: the "waving").
bool SameSurface(float3 prevWorld, float3 world, float3 n, float dist)
{
    const float3 d = prevWorld - world;
    return abs(dot(d, n)) < 0.03f + 0.01f * dist && dot(d, d) < (0.3f + 0.05f * dist) * (0.3f + 0.05f * dist);
}

// 0.6.1 (0.7.0 step 1): sky light. GI rays that escape used to take the game's ambient at the pixel, whatever their
// direction. The sky on screen now teaches a small world-space sky map (32 x 16 directions, longitude x latitude, Z up)
// plus its average, after the glow memory in Rad; each cell is (radiance, GI frame + 1). An escaping ray takes the sky in
// its direction (or the average, for parts not seen lately) when that is brighter than the game's ambient: it never
// darkens (a black sky in space or void behind a gap keeps the game's ambient). LocalShadowMax bit 13 (GI pass) = on.
static const uint kSkyW = 32u, kSkyH = 16u;
uint GiSkyBase() { return GiPrevOffset + 512u + (1u << 19) * 16u; }
uint GiSkyAddr(float3 d)
{
    const uint x = min(uint((atan2(d.y, d.x) / (2.0f * kPi) + 0.5f) * float(kSkyW)), kSkyW - 1u);
    const uint y = min(uint((asin(clamp(d.z, -1.0f, 1.0f)) / kPi + 0.5f) * float(kSkyH)), kSkyH - 1u);
    return GiSkyBase() + (y * kSkyW + x) * 16u;
}
bool GiSkyRecent(uint4 v, uint age)
{
    return v.w != 0u && Frame + 1u - v.w < age && all(isfinite(asfloat(v.xyz))) && all(asfloat(v.xyz) >= 0.0f);
}
// 0.6.97 (P14): if the camera looks at pixel p through a window pane (closer than maxT), learn the pane's brightness.
void WinGlowLearnAt(uint2 p, float3 dir, float maxT)
{
    RayDesc wr;
    wr.Origin = PerSceneRows[0].xyz;
    wr.Direction = dir;
    wr.TMin = 0.2f;
    wr.TMax = max(maxT, 0.21f);
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> wq;
    wq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x20u, wr);
    wq.Proceed();
    if (wq.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        return;
    const uint2 d = PrevFrame.Load2((p.y * Size.x + p.x) * 8);
    WinGlowLearn(wq.CommittedInstanceID(), UnpackR11G11B10(d.x) / max(Exposure(), 1e-6f));
}

void GiSkyLearn(uint2 p)
{
    const uint2 d = PrevFrame.Load2((p.y * Size.x + p.x) * 8);
    if (!(asfloat(d.y) > 1.0e8f))
        return;  // not sky last frame
    const float2 uv = (float2(p) + 0.5f) / float2(Size);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + PerSceneRows[15] + PerSceneRows[16];  // depth 1 = near plane
    const float3 dir = normalize(h.xyz / h.w);
    // 0.6.2: and nothing within 25 degrees of the sun. Its glow is bright and yellow-white over a wide patch of sky; capped
    // at the exposure's white it still went in, and since the sky only counts where it beats the game's ambient, those
    // cells won most often: the owner saw "stuff more yellow" in New Atlantis (0.6.1). The sun is lit directly anyway.
    if ((Flags & 1u) && dot(dir, SunDirectionWorld()) > 0.906f)
        return;
    // 0.6.93: and only open sky. Seen through water, glass or a window, the "sky" pixels carry what is drawn over them:
    // from an underwater window into a pond (0.6.92 probes 20:53:11-12) they were water-tinted, the map learned
    // yellow-green, and every escaping GI ray brought that back (a yellow window; Numpad 3, GI off, cleared it).
    {
        RayDesc cr;
        cr.Origin = PerSceneRows[0].xyz;
        cr.Direction = dir;
        cr.TMin = 0.5f;
        cr.TMax = 5000.0f;
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
        cq.TraceRayInline(Scene, RAY_FLAG_FORCE_NON_OPAQUE, 0x63u, cr);  // solid, glass, windows, water
        bool through = false;
        while (cq.Proceed())
        {
            if (cq.CandidateInstanceContributionToHitGroupIndex() != 1u)  // not the player
            {
                through = true;
                cq.Abort();
            }
        }
        if (through)
            return;
    }
    const float e = max(Exposure(), 1e-6f);
    float3 c = UnpackR11G11B10(d.x) / e;
    const float lum = dot(c, float3(0.3f, 0.59f, 0.11f));
    if (lum > 0.5f / e)
        c *= (0.5f / e) / lum;  // 0.6.2: half the exposure's white (was 1): bright haze and clouds near the sun
    const uint a = GiSkyAddr(dir);
    const uint4 old = Rad.Load4(a);
    Rad.Store4(a, uint4(asuint(GiSkyRecent(old, 600u) ? lerp(asfloat(old.xyz), c, 0.05f) : c), Frame + 1u));
    const uint am = GiSkyBase() + kSkyW * kSkyH * 16u;
    const uint4 oldM = Rad.Load4(am);
    Rad.Store4(am, uint4(asuint(GiSkyRecent(oldM, 600u) ? lerp(asfloat(oldM.xyz), c, 0.01f) : c), Frame + 1u));
}
bool GiSkyLookup(float3 d, out float3 L)
{
    const uint4 v = Rad.Load4(GiSkyAddr(d));
    if (GiSkyRecent(v, 300u))
    {
        L = asfloat(v.xyz);
        return true;
    }
    const uint4 m = Rad.Load4(GiSkyBase() + kSkyW * kSkyH * 16u);
    L = asfloat(m.xyz);
    return d.z > 0.0f && GiSkyRecent(m, 300u);
}
// 0.6.93: an escaping GI ray that crosses a water surface on its way out (the point is under water) gets no sky light:
// the pond bed seen through an underwater window took full sky light, then the game's water colour over it (yellow).
// Water planes have their own mask (0x40), so this ray is cheap; it only runs when the sky would win.
bool GiSkyUnderWater(float3 origin, float3 dir)
{
    RayDesc wr;
    wr.Origin = origin;
    wr.Direction = dir;
    wr.TMin = 0.0f;
    wr.TMax = 2000.0f;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> wq;
    wq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x40u, wr);
    wq.Proceed();
    return wq.CommittedStatus() != COMMITTED_NOTHING;
}

// 0.6.11 (screens and signs as lights; research item 2): glowing objects light their surroundings directly, with shadows.
// Until now a screen or neon sign only lit things when a GI ray happened to hit it (noisy, and unshadowed in effect).
//  1. GI rays note what they hit (ray 0, 1 cell in 4 per frame): objects that can glow (GlowEligible) go into a 1024-slot
//     table after the light cache's counters (EmNote).
//  2. EmitterUpdate (one group, GI pass) works out each one's light: its learned glow (video screens, 0.5.109) plus its
//     material emission at the top mip (neon, light strips), times fScreenGlowBoost as GI does. Those brighter than
//     kEmMinRadiance, seen in the last 300 GI frames, go into a list of up to kEmMax.
//  3. DlShade picks one per pixel (weighted by what it could add: brightness x size^2 / distance^2), a random point on a
//     random triangle of it, and traces a shadow ray there (EmPick). Diffuse only: RT reflections already show screens.
//  4. GI rays that hit a listed emitter take its own light back out (LocalShadowMax bit 5), so it isn't counted twice.
// GI pass: LocalShadowMax bit 6 = build the list, bit 5 = subtract. Lamp pass: Flags bit 18 = the list is bound (root 20).
// Table entry (32 B): tag, instance, GI frame + 1 last seen, listed, light rgb (floats), -. List: count, -, -, -, then
// kEmMax x 32 B: origin xyz + size bound k, light rgb + instance. Counter +36 = emitters that qualified (log).
static const uint kEmSlots = 1024u;
static const uint kEmTable = kGiCacheCtr + 256u;
static const uint kEmList = kEmTable + kEmSlots * 32u;
static const uint kEmMax = 256u;
// 0.6.12: the list keeps only the kEmUse that can light the most around the camera (brightness x size^2 / distance^2,
// within kEmRange). 0.6.11 kept the first 256 of up to 700 found, nearby or not, so a screen next to you was often missing.
// 0.6.86: Ultra (range over 100 m) keeps 128 (the 0.6.85 log: 64 of up to 200 within 200 m).
#define kEmUse (kEmRange > 100.0f ? 256u : 128u)  // 0.6.151: twice as many (owner: more sign lights)
// 0.6.85: the range comes from the quality level (BlurPx slot in this dispatch): 60 m, Ultra 200 m.
#define kEmRange BlurPx
groupshared float gsEmKey[1024];
groupshared uint gsEmIdx[1024];
static const float kEmMinRadiance = 0.1f;  // 0.6.151: was 0.2
uint EmTag(uint inst)
{
    return (GlowByPlace(inst) ? ((GlowPosHash(inst) & 0x3FFFFFFFu) | 0x40000000u) : inst) | 0x80000000u;
}
uint EmSlotOf(uint tag) { return GiHashU(tag ^ 0x2545F491u) & (kEmSlots - 1u); }
void EmNote(uint inst)
{
    if (inst >= kShadeCacheCap || !GlowEligible(inst))
        return;
    const uint tag = EmTag(inst), s0 = EmSlotOf(tag), now = Frame + 1u;
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        const uint a = kEmTable + ((s0 + k) & (kEmSlots - 1u)) * 32u;
        const uint3 v = GiCache.Load3(a);
        if (v.x == tag)
        {
            if (v.z != now)
                GiCache.Store2(a + 4u, uint2(inst, now));
            return;
        }
        if (v.x == 0u || now - v.z > 600u)
        {
            uint orig;
            GiCache.InterlockedCompareExchange(a, v.x, tag, orig);
            if (orig == v.x)
            {
                GiCache.Store4(a + 4u, uint4(inst, now, 0u, 0u));
                GiCache.Store2(a + 20u, uint2(0u, 0u));
                return;
            }
        }
    }
}
bool EmFind(uint inst, out float3 Le)
{
    Le = 0.0f;
    if (inst >= kShadeCacheCap)
        return false;
    const uint tag = EmTag(inst), s0 = EmSlotOf(tag);
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        const uint a = kEmTable + ((s0 + k) & (kEmSlots - 1u)) * 32u;
        const uint4 v = GiCache.Load4(a);
        if (v.x == tag)
        {
            if (v.w == 0u)
                return false;
            Le = asfloat(GiCache.Load3(a + 16u));
            return all(isfinite(Le));
        }
    }
    return false;
}

groupshared uint gsEmCount;
[numthreads(1024, 1, 1)]
void EmitterUpdate(uint3 tid : SV_DispatchThreadID)
{
    const uint i = tid.x;
    if (i == 0u)
        gsEmCount = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint a = kEmTable + i * 32u;
    const uint4 v = GiCache.Load4(a);
    const uint now = Frame + 1u;
    bool ok = (LocalShadowMax & 0x40u) != 0u && v.x != 0u && now - v.z < 300u && v.y < kShadeCacheCap && EmTag(v.y) == v.x;
    float3 Le = 0.0f;
    float4 geo = 0.0f;
    if (ok)
    {
        const uint inst = v.y;
        const uint meshB = RecordMesh(inst) * 52u;
        const uint triCount = Meshes.Load(meshB + 32u) / 3u;
        const uint posHandle = Meshes.Load(meshB);
        ok = triCount > 0u && (posHandle & 0x3FFFu) >= 8u;
        if (ok)
        {
            Le = GlowOf(GiGlowAddr(inst), inst);
            float3 em = 0.0f;
            if (MaterialCount != 0u)  // the material's emission, averaged (a huge cone = the texture's last mip)
                HitAlbedo(inst, meshB, TriangleIndices(meshB, 0u), float2(0.3333f, 0.3333f), 1.0e6f, 1.0f,
                          1.0f / max(Exposure(), 1e-6f), em);
            Le = (Le + max(em, 0.0f)) * max(GiGlowBoost, 1.0f);
            const float sc = asfloat(Instances.Load(inst * 96u + 44u)), ms = asfloat(Meshes.Load(meshB + 48u));
            const float kk = sc * ms * 32767.0f * (((posHandle >> 30) & 1u) ? 2.0f : 1.0f);
            geo = float4(asfloat(Instances.Load3(inst * 96u + 32u)), kk);
            ok = all(isfinite(Le)) && all(isfinite(geo)) && dot(Le, float3(0.3f, 0.59f, 0.11f)) > kEmMinRadiance &&
                 kk > 0.0f && kk < 50.0f;
        }
    }
    // 0.6.12: rank by what each could light near the camera; sort (bitonic, descending) and keep the best kEmUse.
    float score = -1.0f;
    float camDist = 0.0f;
    if (ok)
    {
        const float3 v = geo.xyz - PerSceneRows[0].xyz;
        camDist = length(v);
        if (camDist - geo.w * 1.7320508f < kEmRange)
            score = dot(Le, float3(0.3f, 0.59f, 0.11f)) * geo.w * geo.w / max(dot(v, v), geo.w * geo.w);
        ok = score > 0.0f;
        if (ok)
            InterlockedAdd(gsEmCount, 1u);
    }
    gsEmKey[i] = score;
    gsEmIdx[i] = i;
    GroupMemoryBarrierWithGroupSync();
    for (uint kb = 2u; kb <= 1024u; kb <<= 1)
    {
        for (uint jb = kb >> 1; jb > 0u; jb >>= 1)
        {
            const uint o = i ^ jb;
            if (o > i)
            {
                const float ka = gsEmKey[i], kc = gsEmKey[o];
                if ((i & kb) == 0u ? (ka < kc) : (ka > kc))
                {
                    gsEmKey[i] = kc;
                    gsEmKey[o] = ka;
                    const uint t = gsEmIdx[i];
                    gsEmIdx[i] = gsEmIdx[o];
                    gsEmIdx[o] = t;
                }
            }
            GroupMemoryBarrierWithGroupSync();
        }
    }
    const uint rankOf = gsEmIdx[i];  // slot at rank i
    GroupMemoryBarrierWithGroupSync();
    gsEmIdx[rankOf] = i;             // now: rank of slot i
    GroupMemoryBarrierWithGroupSync();
    const uint idx = gsEmIdx[i];
    const bool listed = ok && idx < kEmUse;
    if (listed && idx == 0u)  // the log: the strongest one's brightness and distance
        GiCache.Store2(kGiCacheCtr + 40u, uint2(asuint(dot(Le, float3(0.3f, 0.59f, 0.11f))), asuint(camDist)));
    if (v.x != 0u)
    {
        GiCache.Store(a + 12u, listed ? 1u : 0u);
        GiCache.Store3(a + 16u, asuint(listed ? Le : float3(0.0f, 0.0f, 0.0f)));
    }
    if (listed)
    {
        const uint b = kEmList + 16u + idx * 32u;
        GiCache.Store4(b, asuint(geo));
        GiCache.Store4(b + 16u, uint4(asuint(Le), v.y));
    }
    GroupMemoryBarrierWithGroupSync();
    if (i == 0u)
    {
        GiCache.Store(kEmList, min(gsEmCount, kEmUse));
        GiCache.Store(kGiCacheCtr + 36u, gsEmCount);
        if (gsEmCount == 0u)
            GiCache.Store2(kGiCacheCtr + 40u, uint2(0u, 0u));
    }
}

// 0.6.8 (0.7.0 step 1b): the light cache learns off screen too. Until now only GI cells on screen wrote it, so places
// never seen (behind the camera, around corners) had no entry and their GI hits fell back to the game's ambient at the
// pixel the ray started from (the cache answered 30-50% in 0.6.6). Now, for some GI rays that hit something off screen
// (first ray, 1 cell in 4 per frame, rotating), one more cosine-weighted ray leaves that hit point. What it finds (last
// frame's image if it was on screen, else ShadeHit, which reads the cache there in turn) is the light arriving at the
// hit, written into the cache at the hit's cell and facing. Bounce after bounce over frames: real multi-bounce at one
// extra ray per learning cell. LocalShadowMax bit 15 (bGICacheOffscreen, Ctrl+Alt+Numpad 5). Counters +20 / +24: learning
// rays that hit something / of those, how many found the cache there.
bool GiPrevScreenLight(float3 hitPos, bool standIn, float e, out float3 L)
{
    L = 0.0f;
    if ((Flags & 320u) != 320u)  // last frame's image and camera both usable
        return false;
    const float3 prevCam = asfloat(Rad.Load3(GiPrevOffset));
    const float3 pr = hitPos - prevCam;
    const float4 r5 = asfloat(Rad.Load4(GiPrevOffset + 5 * 16)), r6 = asfloat(Rad.Load4(GiPrevOffset + 6 * 16));
    const float4 r7 = asfloat(Rad.Load4(GiPrevOffset + 7 * 16)), r8 = asfloat(Rad.Load4(GiPrevOffset + 8 * 16));
    const float4 clip = pr.x * r5 + pr.y * r6 + pr.z * r7 + r8;
    if (!(clip.w > 1e-4f))
        return false;
    const float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
    if (any(uvp < 0.0f) || any(uvp >= 1.0f))
        return false;
    const uint2 pp = min(uint2(uvp * float2(Size)), Size - 1);
    const uint2 d = PrevFrame.Load2((pp.y * Size.x + pp.x) * 8);
    const float expect = length(pr);
    if (!(abs(asfloat(d.y) - expect) < (standIn ? 0.1f * expect + 2.0f : 0.03f * expect + 0.1f)))
        return false;
    L = UnpackR11G11B10(d.x) / (e * max(GiStrength, 1e-3f)) * GiScreenLight;
    return true;
}

// 0.53.7: one surface to be shaded: what a ray hit, as ShadeHit takes it.
struct GiVertex
{
    float3x4 o2w;
    float3 origin, dir;
    float t;
    uint inst, prim;
    float2 bary;
};
#define GI_VERTEX(v, q_, origin_, dir_) { v.o2w = q_.CommittedObjectToWorld3x4(); v.origin = origin_; v.dir = dir_; v.t = q_.CommittedRayT(); \
    v.inst = q_.CommittedInstanceID(); v.prim = q_.CommittedPrimitiveIndex(); v.bary = q_.CommittedTriangleBarycentrics(); }

// Traces the learning ray. True: shade v, then GiCacheLearnStore the result. False: L is already the light.
bool GiCacheLearnTrace(float3 hitPos, float3 hn, uint hitInst, float3 gameL, float e, uint2 q, out GiVertex v, out float3 L)
{
    const uint h = GiHash(q.x * 7919u ^ (q.y << 16) ^ GiHash(Frame * 40503u + 0x51EDu));
    const float2 u = float2(float(h & 0xFFFFu), float(h >> 16)) * (1.0f / 65536.0f);
    const float3 up = abs(hn.z) < 0.999f ? float3(0, 0, 1) : float3(1, 0, 0);
    const float3 tx = normalize(cross(up, hn));
    const float3 ty = cross(hn, tx);
    const float r = sqrt(u.x), phi = 2.0f * kPi * u.y;
    const float3 dir = normalize(tx * (r * cos(phi)) + ty * (r * sin(phi)) + hn * sqrt(max(1.0f - u.x, 0.0f)));

    RayDesc ray;
    ray.Origin = hitPos + hn * (0.05f + length(hitPos - PerSceneRows[0].xyz) * 0.002f);
    ray.Direction = dir;
    ray.TMin = 0.0f;
    ray.TMax = GiRayLength;
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
    [loop] for (uint tries = 0; tries < 3; ++tries)  // the same skips as GiTrace
    {
        rq.TraceRayInline(Scene, RAY_FLAG_NONE, kReflectMask, ray);
        PROCEED_ALPHA_NOPLAYER(rq)
        if (tries < 2 && rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT &&
            ((rq.CommittedRayT() < 0.1f && rq.CommittedInstanceID() == hitInst) ||
             (!rq.CommittedTriangleFrontFace() && GiPassesBackFace(rq.CommittedInstanceID(), rq.CommittedInstanceContributionToHitGroupIndex())) ||
             (rq.CommittedInstanceContributionToHitGroupIndex() == 3u && rq.CommittedRayT() < 1.5f)))
        {
            ray.TMin = rq.CommittedRayT() + 0.01f;
            continue;
        }
        break;
    }
    v = (GiVertex)0;
    L = 0.0f;
    if (rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        const float3 p2 = ray.Origin + dir * rq.CommittedRayT();
        if (!GiPrevScreenLight(p2, rq.CommittedInstanceContributionToHitGroupIndex() == 3u, e, L))
        {
            GI_VERTEX(v, rq, ray.Origin, dir);
            return true;
        }
    }
    else
    {
        L = gameL;
        float3 sky;
        if ((LocalShadowMax & 0x2000u) && GiSkyLookup(dir, sky))
        {
            sky /= max(GiStrength, 1e-3f);
            if (dot(sky, float3(0.3f, 0.59f, 0.11f)) > dot(gameL, float3(0.3f, 0.59f, 0.11f)) && !GiSkyUnderWater(ray.Origin, dir))
                L = sky;
        }
    }
    return false;
}

void GiCacheLearnStore(float3 hitPos, float3 hn, float3 L, float e)
{
    L = min(max(L, 0.0f), 4.0f / e);
    const bool ok = all(isfinite(L));
    if (ok)
        GiCacheWrite(hitPos, hn, L);
    const uint nW = WaveActiveCountBits(ok);  // counted with the screen cells' writes
    if (WaveIsFirstLane())
        GiCache.InterlockedAdd(kGiCacheCtr + 16u, nW);
}

// 0.6.13 (P2, ReSTIR GI; Ouyang et al. 2021): GI rays reuse each other's samples. Each trace cell keeps a reservoir: one
// chosen ray hit (where it hit, the hit normal, the light it brought back) plus its weight. GiTrace picks one of its own
// rays (weighted by brightness); GiRestirTemporal merges in the cell's reservoir from last frame (reprojected, up to
// kResMaxM samples); GiRestirSpatial merges kResTaps neighbours' reservoirs (same surface; the sample is moved to this
// cell with the solid-angle Jacobian) and checks the chosen one with a shadow ray. The cell's light is then the chosen
// sample's light x cos x W / pi, instead of the average of 1-2 raw rays: much less noise, and small bright things light a
// room evenly. Escaped rays are samples too (a direction, flag 2). GI pass LocalShadowMax bit 0 = on, bit 1 = no reuse of
// last frame's reservoirs this frame (just switched on). Reservoirs (32 B per cell, two halves swapped each frame) follow
// the emitter list: pos xyz (or direction) + packed normal, light rgb (half) + M (half), W, flags (1 valid, 2 sky).
static const float kResMaxM = 20.0f;
// 0.6.15: the cap on what one GI ray brings back, in units of the exposure's white. 4 since 0.4.6 (bright small lamps made
// rare spikes that smeared into moving blobs). ReSTIR GI spreads such samples evenly over the neighbourhood, so while it
// runs the cap is 4 << (LocalShadowMax bits 2..4) (fGIRestirMaxBright): screens, lamp panels and sunlit patches bounce more.
float GiRayCap() { return (LocalShadowMax & 1u) ? float(4u << ((LocalShadowMax >> 2) & 7u)) : 4.0f; }
static const uint kResTaps = 4u;
static const uint kResScreen = 8u;  // 0.50.0 (P52): spots looked at to find kResTaps usable ones
static const float kResRadius = 10.0f;  // trace cells
static const float3 kLumW = float3(0.3f, 0.59f, 0.11f);
struct GiRes
{
    float3 pos, n, L;
    float W, M;
    uint flags;
};
uint GiResAddr(uint2 q, bool prev)
{
    const uint2 ts = TraceSize();
    const uint hb = (Frame & 1u) ^ (prev ? 1u : 0u);
    return GiPrevOffset + 512u + (1u << 19) * 16u + 16384u + (1u << 18) * 16u + 65536u + (hb * ts.x * ts.y + q.y * ts.x + q.x) * 32u;
}
GiRes GiResLoad(uint a)
{
    GiRes r;
    const uint4 d0 = Rad.Load4(a), d1 = Rad.Load4(a + 16u);
    r.pos = asfloat(d0.xyz);
    r.n = UnpackNormal(d0.w);
    r.L = float3(f16tof32(d1.x & 0xFFFFu), f16tof32(d1.x >> 16), f16tof32(d1.y & 0xFFFFu));
    r.M = f16tof32(d1.y >> 16);
    r.W = asfloat(d1.z);
    r.flags = d1.w;
    if (!all(isfinite(r.L)) || !all(isfinite(r.pos)) || !(r.W >= 0.0f) || !isfinite(r.W) || !(r.M > 0.0f))
        r.flags = 0u;
    return r;
}
void GiResStore(uint a, GiRes r)
{
    const float3 L = min(max(r.L, 0.0f), 65000.0f);
    Rad.Store4(a, uint4(asuint(r.pos), PackNormal(r.n)));
    Rad.Store4(a + 16u, uint4(f32tof16(L.r) | (f32tof16(L.g) << 16), f32tof16(L.b) | (f32tof16(min(r.M, 60000.0f)) << 16), asuint(r.W), r.flags));
}
// What the sample would bring to a surface at x, normal n (the target: brightness x cos); 0 if it can't reach it.
float GiResPHat(GiRes r, float3 x, float3 n, out float cosx)
{
    cosx = 0.0f;
    if (!(r.flags & 1u))
        return 0.0f;
    if (r.flags & 2u)
        cosx = dot(n, r.pos);
    else
    {
        float3 d = r.pos - x;
        const float l = length(d);
        if (l < 1e-3f)
            return 0.0f;
        d /= l;
        if (dot(r.n, d) >= 0.0f)  // the sample's surface faces away from x
            return 0.0f;
        cosx = dot(n, d);
    }
    cosx = max(cosx, 0.0f);
    return cosx * dot(r.L, kLumW);
}
// The hit triangle's normal, facing the ray (as ShadeHit finds it), for hits that took their light from the screen.
float3 GiTriNormal(uint inst, uint prim, float3x4 o2w, float3 dir)
{
    float3 hn = -dir;
    if (MaterialCount != 0)
    {
        const uint meshB = RecordMesh(inst) * 52;
        const uint3 idx = TriangleIndices(meshB, prim);
        const uint posHandle = Meshes.Load(meshB + 0);
        if ((posHandle & 0x3FFFu) >= 8)
        {
            ByteAddressBuffer vb = ResourceDescriptorHeap[NonUniformResourceIndex(kBindlessBase + (posHandle & 0x3FFFu))];
            const uint vbase = (posHandle >> 6) & 0xFFFF00u;
            const float3 p0 = LoadPosition(vb, vbase, idx.x), p1 = LoadPosition(vb, vbase, idx.y), p2 = LoadPosition(vb, vbase, idx.z);
            const float3 on = cross(p1 - p0, p2 - p0);
            if (dot(on, on) > 0.0f)
            {
                hn = normalize(mul((float3x3)o2w, on));
                if (dot(hn, dir) > 0.0f) hn = -hn;
            }
        }
    }
    return hn;
}
float GiRand(uint2 q, uint salt)
{
    return float(GiHash(q.x * 9277u ^ (q.y << 15) ^ GiHash(Frame * 3331u + salt)) >> 8) * (1.0f / 16777216.0f);
}

// 0.6.142 (P30a): real extra bounces. A bounce-light ray that lands off screen used to be lit there by the lamps and sun
// plus the cache's guess for everything else. With extra bounces, a path goes on from that point: up to `extra` more
// cosine-weighted rays, ending early on a surface visible last frame (its image already holds bounced light) or in the
// open. The last hit still reads the cache. Returns the light arriving at (pos, n). Flags bits 22..23 = extra (0 = off).
void GiBounceTrace(float3 pos, float3 n, uint inst, uint extra, float3 rayAmb, float e, uint2 q, uint ri,
    out GiVertex v[2], out uint count, out float3 tail, out bool haveTail)
{
    v[0] = (GiVertex)0;
    v[1] = (GiVertex)0;
    count = 0u;
    tail = 0.0f;
    haveTail = false;
    const float3 up0 = float3(0, 0, 1), up1 = float3(1, 0, 0);
    [loop] for (uint d = 0u; d < min(extra, 2u); ++d)
    {
        const uint h = GiHash(q.x * 7919u ^ (q.y << 16) ^ GiHash(Frame * 40503u + ri * 7907u + d * 5701u + 0x2B0Cu));
        const float2 u = float2(float(h & 0xFFFFu), float(h >> 16)) * (1.0f / 65536.0f);
        const float3 tx = normalize(cross(abs(n.z) < 0.999f ? up0 : up1, n));
        const float3 ty = cross(n, tx);
        const float r = sqrt(u.x), phi = 2.0f * kPi * u.y;
        const float3 dir = normalize(tx * (r * cos(phi)) + ty * (r * sin(phi)) + n * sqrt(max(1.0f - u.x, 0.0f)));

        RayDesc ray;
        ray.Origin = pos + n * (0.05f + length(pos - PerSceneRows[0].xyz) * 0.002f);
        ray.Direction = dir;
        ray.TMin = 0.0f;
        ray.TMax = GiRayLength;
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
        [loop] for (uint tries = 0; tries < 3; ++tries)  // the same skips as GiTrace
        {
            rq.TraceRayInline(Scene, RAY_FLAG_NONE, kReflectMask, ray);
            PROCEED_ALPHA_NOPLAYER(rq)
            if (tries < 2 && rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT &&
                ((rq.CommittedRayT() < 0.1f && rq.CommittedInstanceID() == inst) ||
                 (!rq.CommittedTriangleFrontFace() && GiPassesBackFace(rq.CommittedInstanceID(), rq.CommittedInstanceContributionToHitGroupIndex())) ||
                 (rq.CommittedInstanceContributionToHitGroupIndex() == 3u && rq.CommittedRayT() < 1.5f)))
            {
                ray.TMin = rq.CommittedRayT() + 0.01f;
                continue;
            }
            break;
        }
        if (rq.CommittedStatus() != COMMITTED_TRIANGLE_HIT)
        {
            tail = rayAmb;
            float3 sky;
            if ((LocalShadowMax & 0x2000u) && GiSkyLookup(dir, sky))
            {
                sky /= max(GiStrength, 1e-3f);
                if (dot(sky, float3(0.3f, 0.59f, 0.11f)) > dot(rayAmb, float3(0.3f, 0.59f, 0.11f)) && !GiSkyUnderWater(ray.Origin, dir))
                    tail = sky;
            }
            haveTail = true;
            break;
        }
        const float3 p2 = ray.Origin + dir * rq.CommittedRayT();
        if (GiPrevScreenLight(p2, rq.CommittedInstanceContributionToHitGroupIndex() == 3u, e, tail))
        {
            haveTail = true;
            break;
        }
        GI_VERTEX(v[count], rq, ray.Origin, dir);
        ++count;
        if (d + 1u < min(extra, 2u))
        {
            pos = p2;
            inst = rq.CommittedInstanceID();
            n = GiTriNormal(inst, rq.CommittedPrimitiveIndex(), rq.CommittedObjectToWorld3x4(), dir);
        }
    }
}

// 0.83.0 (P76): the bounce cache (GI pass, Flags bit 10, off by default). What an off-screen bounce hit sends back, kept per
// world cell (the light cache's cells: 0.25 m near the camera, one per face direction) for kBounceLife frames, so a ray that
// lands in a known cell skips the hit's sun ray, lamp rays and shading. One 8 x 8 ray tile in 8 relights everything it hits
// each frame and writes it back; so does any ray whose cell is unknown or too old. The store sits after the ReSTIR GI
// reservoirs at the end of the GI buffer (Rad). Cells: check, rg, b, frame written.
static const uint kBounceSlots = 1u << 18;
static const uint kBounceLife = 32u;
uint BounceBase()
{
    const uint2 ts = TraceSize();
    return GiPrevOffset + 512u + (1u << 19) * 16u + 16384u + (1u << 18) * 16u + 65536u + ts.x * ts.y * 64u;
}
bool BounceCacheRead(uint slot, uint check, out float3 L)
{
    L = 0.0f;
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        const uint4 v = Rad.Load4(BounceBase() + ((slot + k) & (kBounceSlots - 1u)) * 16u);
        if (v.x == check)
        {
            L = float3(f16tof32(v.y), f16tof32(v.y >> 16), f16tof32(v.z));
            return Frame + 1u - v.w < kBounceLife && all(isfinite(L)) && all(L >= 0.0f);
        }
    }
    return false;
}
void BounceCacheWrite(uint slot, uint check, float3 L)
{
    if (!all(isfinite(L)))
        return;
    L = clamp(L, 0.0f, 65000.0f);
    [unroll] for (uint k = 0; k < 4; ++k)
    {
        const uint a = BounceBase() + ((slot + k) & (kBounceSlots - 1u)) * 16u;
        const uint4 v = Rad.Load4(a);
        const bool live = Frame + 1u - v.w < kBounceLife;
        bool mine = v.x == check;
        if (!mine && (v.x == 0u || !live))
        {
            uint orig;
            Rad.InterlockedCompareExchange(a, v.x, check, orig);
            if (orig != v.x)
                continue;
            mine = true;
        }
        if (mine)
        {
            const float3 old = float3(f16tof32(v.y), f16tof32(v.y >> 16), f16tof32(v.z));
            const float3 nv = (v.x == check && live && all(isfinite(old))) ? lerp(old, L, 0.25f) : L;
            Rad.Store3(a + 4u, uint3(f32tof16(nv.r) | (f32tof16(nv.g) << 16), f32tof16(nv.b), Frame + 1u));
            return;
        }
    }
}

[numthreads(8, 8, 1)]
void GiTrace(uint3 tid : SV_DispatchThreadID)
{
    // 0.6.41: performance. GI hits shadow only the strongest lamp at the hit (iGILampShadowRays was 2, each up to 3 tries).
    // GI averages over many frames and rays; the strongest lamp is the one whose leak through a wall would show. 0.6.40
    // plaza run: GI 7.2-8.5 ms, the largest pass once the sun pass was cut to ~2 ms.
    g_llShadowCap = 1u;
    const uint2 q = tid.xy;
    const uint2 ts = TraceSize();
    if (q.x >= ts.x || q.y >= ts.y)
        return;
    const uint cell = GiTraceOffset + (q.y * ts.x + q.x) * 16;
    const uint2 p = GiCellPixel(q);
    const GiPix s = LoadGiPixel(p);
    if (!s.valid)
    {
        Rad.Store4(cell, uint4(0, 0, asuint(-1.0f), 0));
        if (LocalShadowMax & 1u)
            Rad.Store(GiResAddr(q, false) + 28u, 0u);  // 0.6.13: no reservoir
        if ((LocalShadowMax & 0x2000u) && (Flags & 256u) && ((q.x + q.y * 5u + Frame) & 7u) == 0u)
            GiSkyLearn(p);  // 0.6.1
        if ((LocalShadowMax & 0x2000u) && !FeatNoWindowGlow && (Flags & 256u) && ((q.x + q.y * 5u + Frame) & 7u) == 4u)
        {
            const float2 uv = (float2(p) + 0.5f) / float2(Size);
            const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
            const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + PerSceneRows[15] + PerSceneRows[16];
            WinGlowLearnAt(p, normalize(h.xyz / h.w), 50.0f);  // 0.6.97 (P14): sky seen through a pane
        }
        return;
    }
    const float e = max(Exposure(), 1e-6f);
    const float3 gameL = GiGameRadiance(p.y * PitchBytes + p.x * 4, s.diffuse, e);
    if ((LocalShadowMax & 0x2000u) && !FeatNoWindowGlow && (Flags & 256u) && ((q.x + q.y * 3u + Frame) & 7u) == 4u)  // 0.6.97 (P14)
        WinGlowLearnAt(p, s.posRel / max(s.viewDist, 1e-4f), min(s.viewDist * 0.98f - 0.1f, 50.0f));
    g_shUseCache = (LocalShadowMax & 0x4000u) != 0u;  // 0.6.3: hits read the GI light cache
    g_vegAlbBound = true;  // 0.6.28: the cache is always bound in the GI pass
    g_shCacheCtr = 0u;
    g_shMixedCtr = true;
    g_shCacheNow = Frame + 1u;

    // 0.5.15: characters keep the game's own indirect light. Faces and hair animate every frame, so our GI history never
    // builds up there and the raw ray noise showed as a dot grid on faces (gone with GI off in the tester's check). One
    // camera ray: if the surface this pixel shows is a character (hit group 2), store the game's value instead of tracing.
    uint selfInst = 0xFFFFFFFFu;  // 0.5.48: the object this pixel shows, as found by the camera ray
    bool fixedRays = false;       // 0.55.0: a character cell
    {
        RayDesc cr;
        cr.Origin = PerSceneRows[0].xyz;
        cr.Direction = s.posRel / max(length(s.posRel), 1e-4f);
        // 0.5.19: start just in front of the surface. From the camera, the ray first hit the player's own first-person body
        // copy (hit group 1, around the camera) at some angles, so the NPC behind it wasn't recognised: blotchy faces
        // "depending on where they stood".
        cr.TMin = max(0.05f, s.viewDist - 0.5f);
        cr.TMax = s.viewDist + 0.3f;
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
        cq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, cr);
        cq.Proceed();
        if (cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
        {
            selfInst = cq.CommittedInstanceID();
            // 0.6.28: learn this vegetation material's colour from what the game drew here (the hit lies on the drawn surface)
            if (((q.x + q.y * 3u + Frame) & 15u) == 0u && abs(cq.CommittedRayT() - s.viewDist) < 0.1f + 0.02f * s.viewDist &&
                cq.CommittedInstanceContributionToHitGroupIndex() == 0u)
                VegAlbLearn(selfInst, s.diffuse, s.ao);
        }
        bool character = cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && cq.CommittedInstanceContributionToHitGroupIndex() == 2u &&
                         cq.CommittedRayT() > s.viewDist - 0.3f;
        if (!character)
        {
            // 0.5.21: and a short ray back into the surface along its normal. On the side of a face turning away from the
            // camera, the camera ray grazes the face and slipped past our (morph-less) copy to the background: dots on
            // the shadowed side of faces. The normal ray hits the copy whatever the view angle.
            RayDesc nr;
            nr.Origin = PerSceneRows[0].xyz + s.posRel + s.n * 0.12f;
            nr.Direction = -s.n;
            nr.TMin = 0.0f;
            nr.TMax = 0.3f;
            RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> nq;
            nq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, nr);
            nq.Proceed();
            character = nq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && nq.CommittedInstanceContributionToHitGroupIndex() == 2u;
        }
        // 0.57.4: and by the drawn material (skin 1, face 3, eyes and clothes 4, hair 8). Our copy of a walking person lags
        // behind the drawn one; those pixels were traced with random rays and no history: bright dots on people.
        if (!character)
        {
            uint2 gst;
            GDepth.GetDimensions(gst.x, gst.y);
            const uint ct = GType[min(uint2((float2(p) + 0.5f) / float2(Size) * float2(gst)), gst - 1)] & 15u;
            character = ct == 1u || ct == 3u || ct == 4u || ct == 8u;
        }
        // 0.55.0 (P61, Flags bit 14): characters get bounce light too, from a fixed set of rays (below) instead of random ones.
        fixedRays = character && (Flags & (1u << 14)) != 0u;
        if (fixedRays)
            GiCache.InterlockedAdd(kGiCacheCtr + 48u, 1u);
        if (character && !fixedRays)
        {
            Rad.Store4(cell, GiPackCell(gameL / max(GiStrength, 1e-3f), 1.0f, s.viewDist, s.n));  // resolve scales by GiStrength
            if (LocalShadowMax & 1u)
                Rad.Store(GiResAddr(q, false) + 28u, 0u);  // 0.6.13: characters take no part in ReSTIR GI
            return;
        }
    }
    // 0.6.99: the game's ambient as the rays use it (escaped rays, and the fill light at hits); the test switch zeroes it.
    // Characters (above) and the resolve's fallback keep the game's own value.
    const float3 rayAmb = FeatNoGameAmbient ? float3(0.0f, 0.0f, 0.0f) : gameL;

    // Cosine-weighted direction around the normal.
    // 0.4.8: Scale = rays per cell (Ultra: 2). Each extra ray walks the same sequence from a shifted start.
    const uint nRays = fixedRays ? 8u : clamp(uint(Scale + 0.5f), 1u, 8u);  // 0.55.0: 8 fixed rays on characters
    float3 Lsum = 0.0f;
    GiRes res = (GiRes)0;  // 0.6.13: ReSTIR GI: one of this cell's rays, picked by brightness
    float resWsum = 0.0f, resCos = 0.0f;
    [loop] for (uint ri = 0; ri < nRays; ++ri)
    {
        // 0.3.4: low-discrepancy over time (each pixel walks a golden-ratio sequence from its own offset): the 16-32 frames
        // the temporal pass blends cover the hemisphere evenly instead of clumping, so the result settles with less noise.
        // 0.55.0: on characters the same directions every frame and for every pixel: no noise to average out where the history
        // never builds up (the reason they were left out in 0.5.15).
        const float2 u = fixedRays ? float2((float(ri) + 0.5f) / float(nRays), frac(float(ri) * 0.6180340f + 0.25f))
            : frac(float2(Ign(float2(p)), Ign(float2(p.yx) + 37.0f)) + (float(Frame & 1023u) * float(nRays) + float(ri)) * float2(0.6180340f, 0.7548777f));
        const float3 up = abs(s.n.z) < 0.999f ? float3(0, 0, 1) : float3(1, 0, 0);
        const float3 tx = normalize(cross(up, s.n));
        const float3 ty = cross(s.n, tx);
        const float r = sqrt(u.x), phi = 2.0f * kPi * u.y;
        const float3 dir = normalize(tx * (r * cos(phi)) + ty * (r * sin(phi)) + s.n * sqrt(max(1.0f - u.x, 0.0f)));
        float3 candPos = dir, candN = -dir;  // 0.6.13: this ray as a ReSTIR sample (escaped: the direction)
        bool candHit = false, candOnScreen = false;

        RayDesc ray;
        ray.Origin = PerSceneRows[0].xyz + s.posRel + s.n * (0.05f + s.viewDist * 0.002f);
        ray.Direction = dir;
        ray.TMin = 0.0f;
        ray.TMax = GiRayLength;
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
        // 0.5.46: skip self-hits, as reflections (0.5.33) and lamp shadows (0.5.45) do. Past the game's level-of-detail
        // switch the drawn surface is a simpler mesh than our RT copy, the ray started inside our copy and hit its inner
        // face, so surfaces went dark beyond a ring around the camera (stepped shadows on the lobby ceiling).
        // 0.5.48: and any hit on the pixel's own object within that gap, front face too. Probe on a lobby chair at 5.3 m:
        // our RT chair sat 7 cm in front of the chair the game draws at that distance, so all 15 GI rays hit the chair's own
        // front face 1-6 cm out: dark spots on the chair backs that grew with distance.
        const float selfGap = 0.1f + s.viewDist * 0.02f;
        [loop] for (uint tries = 0; tries < 4; ++tries)
        {
            rq.TraceRayInline(Scene, RAY_FLAG_NONE, kReflectMask, ray);  // 0.5.121
            PROCEED_ALPHA_NOPLAYER(rq)
            if (tries < 3 && rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT &&
                ((rq.CommittedRayT() < selfGap && (!rq.CommittedTriangleFrontFace() || rq.CommittedInstanceID() == selfInst)) ||
                 (!rq.CommittedTriangleFrontFace() && GiPassesBackFace(rq.CommittedInstanceID(), rq.CommittedInstanceContributionToHitGroupIndex())) ||  // 0.5.137
                 // 0.5.188: a coarse stand-in (hit group 3) within 1.5 m is the stand-in's offset, not a real occluder (Cydonia:
                 // 8 of 15 GI rays hit one 0.08-0.33 m above a floor).
                 (rq.CommittedInstanceContributionToHitGroupIndex() == 3u && rq.CommittedRayT() < 1.5f)))
            {
                ray.TMin = rq.CommittedRayT() + 0.01f;
                continue;
            }
            break;
        }
        float3 L = 0.0f;
        if (rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
        {
            const float3 hitPos = ray.Origin + dir * rq.CommittedRayT();
            bool onScreen = false;
            bool boost = false, learn = false;  // 0.53.7: what the screen image asks of this hit's shading
            float3 seen = 0.0f;                 // the colour it has there, for learning its glow
            candHit = true;
            candPos = hitPos;
            if ((Flags & 320u) == 320u)  // last frame's image and camera both usable
            {
                // 0.3.3: was the hit visible last frame? Project it with last frame's camera and compare distances.
                const float3 prevCam = asfloat(Rad.Load3(GiPrevOffset));
                const float3 pr = hitPos - prevCam;
                const float4 r5 = asfloat(Rad.Load4(GiPrevOffset + 5 * 16)), r6 = asfloat(Rad.Load4(GiPrevOffset + 6 * 16));
                const float4 r7 = asfloat(Rad.Load4(GiPrevOffset + 7 * 16)), r8 = asfloat(Rad.Load4(GiPrevOffset + 8 * 16));
                const float4 clip = pr.x * r5 + pr.y * r6 + pr.z * r7 + r8;
                if (clip.w > 1e-4f)
                {
                    const float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
                    if (all(uvp >= 0.0f) && all(uvp < 1.0f))
                    {
                        const uint2 pp = min(uint2(uvp * float2(Size)), Size - 1);
                        const uint2 d = PrevFrame.Load2((pp.y * Size.x + pp.x) * 8);
                        const float expect = length(pr);
                        // 0.5.186: wider for coarse stand-ins (ground tiles, giant blocks), as for reflections.
                        const bool standIn = rq.CommittedInstanceContributionToHitGroupIndex() == 3u;
                        if (abs(asfloat(d.y) - expect) < (standIn ? 0.1f * expect + 2.0f : 0.03f * expect + 0.1f))
                        {
                            L = UnpackR11G11B10(d.x) / (e * max(GiStrength, 1e-3f)) * GiScreenLight;
                            onScreen = true;
                            // 0.5.144: screens and lit signs spill more of their colour (tester: "screens should give off
                            // stronger color"). Only the light the surface makes itself is boosted: its material emission,
                            // or the glow learned for video screens. Lit walls stay physical, so light can't feed on itself.
                            // Checked only for bright hits (over half the exposure's white), where a screen can be.
                            boost = GiGlowBoost > 1.0f && dot(L * e, float3(0.3f, 0.59f, 0.11f)) > 0.5f;
                            // 0.5.109: learn the hit object's glow on 1 cell in 16 per frame (rotating), not under smoke.
                            const uint inst = rq.CommittedInstanceID();
                            if (inst < kShadeCacheCap && asfloat(d.y) > 0.0f && LearnThisFrame(q))
                            {
                                learn = true;
                                seen = UnpackR11G11B10(d.x) / e;
                            }
                        }
                        else if (asfloat(d.y) < -5.0f && abs(-asfloat(d.y) - 10.0f - expect) < 0.03f * expect + 0.1f)
                        {
                            // 0.5.118: family 7 screens: covered pixels teach the glow (see TraceGlossy)
                            const uint inst = rq.CommittedInstanceID();
                            if (inst < kShadeCacheCap && GlowByPlace(inst) && LearnThisFrame(q))
                            {
                                learn = true;
                                seen = UnpackR11G11B10(d.x) / e;
                            }
                        }
                    }
                }
            }
            // 0.53.7: everything this hit needs lit goes through the one ShadeHit below. ShadeHit holds six ray queries, and
            // each copy the compiler made of it pushed an RX 7700 XT further out of registers (15.6 KB of scratch a thread).
            GiVertex hit, path[2], learnV;
            GI_VERTEX(hit, rq, ray.Origin, dir);
            learnV = (GiVertex)0;
            uint pathN = 0u;
            float3 tail = 0.0f;
            bool haveTail = false;
            const uint extra = onScreen ? 0u : (Flags >> 22) & 3u;  // 0.6.142 (P30a)
            if (extra != 0u)
            {
                const float3 n1 = GiTriNormal(hit.inst, hit.prim, hit.o2w, dir);
                GiBounceTrace(hitPos, n1, hit.inst, extra, rayAmb, e, q, ri, path, pathN, tail, haveTail);
            }
            else
            {
                path[0] = (GiVertex)0;
                path[1] = (GiVertex)0;
            }
            float3 hitN = 0.0f;  // 0.6.8
            // 0: nothing left, 1: an extra bounce (farthest first), 2: the off-screen hit, 3: the cache's learning ray,
            // 4: the on-screen hit (only when the image asks for it)
            uint job = onScreen ? ((boost || learn) ? 4u : 0u) : (pathN != 0u ? 1u : 2u);
            // 0.82.0 (P76), benchmark only (Flags bit 9, GI pass): leave the off-screen hit unlit, as if a cache read gave its
            // light for nothing. The time saved is the most a sparse cache pass could save here. The picture is wrong.
            if ((Flags & 512u) && job == 2u)
            {
                job = 0u;
                L = rayAmb * GiBounce;
                hitN = GiTriNormal(hit.inst, hit.prim, hit.o2w, dir);
                candN = hitN;
            }
            // 0.83.0 (P76): the bounce cache (see BounceCacheRead). Not for screens being learned, nor with extra bounces.
            uint bcSlot = 0u, bcCheck = 0u;
            if ((Flags & 1024u) && job == 2u && extra == 0u && !learn)
            {
                const float3 bn = GiTriNormal(hit.inst, hit.prim, hit.o2w, dir);
                GiCacheKey(hitPos, bn, bcSlot, bcCheck);
                const bool relight = (GiHashU(((q.x >> 3) | ((q.y >> 3) << 12)) ^ (Frame * 0x9E3779B9u)) & 7u) == 0u;
                float3 kept;
                const bool used = !relight && BounceCacheRead(bcSlot, bcCheck, kept);
                if (used)
                {
                    L = kept;
                    hitN = bn;
                    candN = bn;
                    job = 0u;
                }
                const uint nUsed = WaveActiveCountBits(used), nLit = WaveActiveCountBits(!used);
                if (WaveIsFirstLane())
                {
                    GiCache.InterlockedAdd(kGiCacheCtr + 52u, nUsed);
                    GiCache.InterlockedAdd(kGiCacheCtr + 56u, nLit);
                }
            }
            [loop] for (uint step = 0u; step < 5u && job != 0u; ++step)
            {
                GiVertex sv = hit;
                if (job == 1u)
                    sv = path[pathN - 1u];
                else if (job == 3u)
                    sv = learnV;
                if (job == 2u && extra != 0u && (!haveTail || !all(isfinite(tail))))
                {
                    tail = rayAmb * GiBounce;
                    haveTail = true;
                }
                // the last hit of a path reads the cache; the ones before it get what the one beyond sends
                g_shHaveIncoming = (job == 1u && haveTail) || (job == 2u && extra != 0u);
                g_shIncoming = tail;
                g_shCacheCtr = (job == 1u || job == 3u) ? 20u : 0u;  // count these lookups apart from the first hits'
                float3 c = ShadeHit(sv.origin, sv.dir, sv.t, sv.inst, sv.prim, sv.bary, sv.o2w, rayAmb * GiBounce, 1.0f / e,
                    float2(0.0f, 0.02f));
                g_shHaveIncoming = false;
                g_shCacheCtr = 0u;
                if ((job == 1u || job == 3u) && sv.inst < kShadeCacheCap)  // learned glow (video screens)
                    c += GlowOf(GiGlowAddr(sv.inst), sv.inst) * GiScreenLight;
                if (job == 1u)
                {
                    tail = min(max(c, 0.0f), 4.0f / e);
                    haveTail = true;
                    --pathN;
                    job = pathN != 0u ? 1u : 2u;
                }
                else if (job == 3u)
                {
                    GiCacheLearnStore(hitPos, hitN, c, e);
                    job = 0u;
                }
                else if (job == 4u)
                {
                    job = 0u;
                    if (boost)
                    {
                        float3 self = g_shEmission;
                        // 0.5.145: learned glow only for the video-screen family (7). Any object brighter on screen than
                        // our shading (a tree under spotlights we don't fully match) learns a "glow" too, and doubling
                        // that made a tree in Jemison glow at night.
                        if (hit.inst < kShadeCacheCap && GlowByPlace(hit.inst))
                            self += GlowOf(GiGlowAddr(hit.inst), hit.inst);
                        L += min(self, L) * (GiGlowBoost - 1.0f);
                    }
                    if (learn)
                        LearnGlow(GiGlowAddr(hit.inst), hit.inst, seen, c, 0.02f / e, 0.1f);
                }
                else
                {
                    job = 0u;
                    if (learn)  // 0.5.118: a screen the image covered: learn before reading the glow back below
                        LearnGlow(GiGlowAddr(hit.inst), hit.inst, seen, c, 0.02f / e, 0.1f);
                    L = c;
                    hitN = g_shNormal;
                    candN = hitN;  // 0.6.13
                    float3 self = g_shEmission;  // 0.5.144
                    if (hit.inst < kShadeCacheCap)  // 0.5.109: the object's learned glow (video screens)
                    {
                        const float3 glow = GlowOf(GiGlowAddr(hit.inst), hit.inst);
                        L += glow * GiScreenLight;
                        if (GlowByPlace(hit.inst))  // 0.5.145: boost video screens' learned glow only
                            self += glow;
                    }
                    if (GiGlowBoost > 1.0f)
                        L += self * (GiGlowBoost - 1.0f);
                    if (bcCheck != 0u)
                        BounceCacheWrite(bcSlot, bcCheck, L);  // 0.83.0 (P76)
                    // 0.6.8: teach the cache what arrives at this off-screen hit (see GiCacheLearnTrace)
                    if (ri == 0u && (LocalShadowMax & 0xC000u) == 0xC000u && ((q.x * 3u + q.y + Frame) & 3u) == 0u)
                    {
                        float3 learned;
                        if (GiCacheLearnTrace(hitPos, hitN, hit.inst, rayAmb, e, q, learnV, learned))
                            job = 3u;
                        else
                            GiCacheLearnStore(hitPos, hitN, learned, e);
                    }
                }
            }
            // 0.6.11: screens and signs as lights (see EmitterUpdate): note what this ray hit; a listed emitter's own light
            // comes from the lamp pass now, so take it out here.
            if ((LocalShadowMax & 0x40u) && ri == 0u && ((q.x + q.y * 7u + Frame) & 3u) == 0u)
                EmNote(rq.CommittedInstanceID());
            float3 emLe;
            if ((LocalShadowMax & 0x20u) && EmFind(rq.CommittedInstanceID(), emLe))
                L = max(L - emLe * (onScreen ? GiScreenLight / max(GiStrength, 1e-3f) : 1.0f), 0.0f);
            candOnScreen = onScreen;
        }
        else
        {
            L = rayAmb;  // escaped: the game's ambient (sky / probe light)
            float3 sky;
            if ((LocalShadowMax & 0x2000u) && GiSkyLookup(dir, sky))  // 0.6.1: or the sky that way, if brighter
            {
                sky /= max(GiStrength, 1e-3f);  // like light from the screen: physical whatever fGIStrength is
                if (dot(sky, float3(0.3f, 0.59f, 0.11f)) > dot(rayAmb, float3(0.3f, 0.59f, 0.11f)) &&
                    !GiSkyUnderWater(ray.Origin, dir))  // 0.6.93
                    L = sky;
            }
        }
        // 0.4.6: was 32x the exposure's white. A GI ray that hits a small bright lamp panel brings back a huge value and its
        // neighbour misses it: after blurring and blending, the spikes became slowly moving blobs ("waving" walls). 4x keeps
        // lamps lighting the room evenly instead of in rare spikes.
        // 0.6.97 (P14): a pane this ray passed through, if it glows brighter than what lies beyond it.
        if ((LocalShadowMax & 0x2000u) && !FeatNoWindowGlow)
        {
            RayDesc wr = ray;
            wr.TMin = 0.0f;
            wr.TMax = rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? rq.CommittedRayT() : ray.TMax;
            RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> wq;
            wq.TraceRayInline(Scene, RAY_FLAG_NONE, 0x20u, wr);
            wq.Proceed();
            float3 pane;
            if (wq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && WinGlowLookup(wq.CommittedInstanceID(), pane))
            {
                pane /= max(GiStrength, 1e-3f);  // like light from the screen (see the sky light)
                if (dot(pane, float3(0.3f, 0.59f, 0.11f)) > dot(L, float3(0.3f, 0.59f, 0.11f)))
                    L = pane;
            }
        }
        L = min(max(L, 0.0f), GiRayCap() / e);  // 0.6.15: was 4 / e
        Lsum += L;
        if ((LocalShadowMax & 1u) && !fixedRays)  // 0.6.13: weight = target / source pdf = (lum x cos) / (cos / pi)
        {
            const float lw = kPi * dot(L, kLumW);
            resWsum += lw;
            if (lw > 0.0f && GiRand(q, 0x31u + ri * 977u) * resWsum < lw)
            {
                res.pos = candPos;
                res.n = (candHit && candOnScreen) ? GiTriNormal(rq.CommittedInstanceID(), rq.CommittedPrimitiveIndex(), rq.CommittedObjectToWorld3x4(), dir)
                                                  : candN;
                res.L = L;
                res.flags = candHit ? 1u : 3u;
                resCos = max(dot(s.n, dir), 1e-3f);
            }
        }
    }
    const float3 Lavg = Lsum / float(nRays);
    Rad.Store4(cell, GiPackCell(Lavg, 1.0f, s.viewDist, s.n));
    if ((LocalShadowMax & 1u) && fixedRays)
        Rad.Store(GiResAddr(q, false) + 28u, 0u);  // characters take no part in ReSTIR GI
    else if (LocalShadowMax & 1u)
    {
        const float pHat = resCos * dot(res.L, kLumW);
        res.M = float(nRays);
        res.W = pHat > 0.0f ? resWsum / (res.M * pHat) : 0.0f;
        if (res.flags == 0u)
            res.flags = 1u;  // every ray black: a valid, empty reservoir (W = 0)
        GiResStore(GiResAddr(q, false), res);
    }
}

[numthreads(8, 8, 1)]
void GiTemporal(uint3 tid : SV_DispatchThreadID)
{
    const uint2 q = tid.xy;
    if (q.x == 0u && q.y == 0u && (LocalShadowMax & 0x4000u))
        GiCache.Store(kGiCacheCtr + 28u, Frame + 1u);  // 0.6.5: "now" for the reflection pass's age test
    if (q.x == 0u && q.y == 0u && (LocalShadowMax & 0x80u))
        GiCache.Store(kGiCacheCtr + 32u, Frame + 1u);  // 0.6.9: a debug toggle: start the cache over (the epoch)
    const uint2 ts = TraceSize();
    if (q.x >= ts.x || q.y >= ts.y)
        return;
    const uint idx = (q.y * ts.x + q.x) * 16;
    float3 L, n;
    float count, dist;
    GiUnpackCell(Rad.Load4(GiTraceOffset + idx), L, count, dist, n);
    if (dist < 0.0f)
    {
        Rad.Store4(GiHistWrite + idx, uint4(0, 0, asuint(-1.0f), 0));
        return;
    }
    count = 1.0f;
    // 0.57.4: firefly cap. A cell has 1-2 rays; one that catches a small bright lamp is many times brighter than the rest,
    // and where there is no history yet (behind someone walking) it showed as a bright dot. This frame's result is held to
    // a multiple of what the cells 3 away on the same surface show (their brightest left out): 2x for a new cell, 8x once
    // the history is 8 frames long (applied below).
    float nearSum = 0.0f, nearMax = 0.0f, nearN = 0.0f;
    {
        static const int2 kFar[8] = { int2(3, 0), int2(-3, 0), int2(0, 3), int2(0, -3), int2(2, 2), int2(-2, 2), int2(2, -2), int2(-2, -2) };
        [unroll] for (int i = 0; i < 8; ++i)
        {
            const int2 qq = clamp(int2(q) + kFar[i], int2(0, 0), int2(ts) - 1);
            float3 cL, cn;
            float cc, cd;
            GiUnpackCell(Rad.Load4(GiTraceOffset + (uint(qq.y) * ts.x + uint(qq.x)) * 16), cL, cc, cd, cn);
            if (cd > 0.0f && abs(cd - dist) < 0.1f * dist + 0.2f && all(isfinite(cL)))
            {
                const float l = dot(cL, float3(0.3f, 0.59f, 0.11f));
                nearSum += l;
                nearMax = max(nearMax, l);
                nearN += 1.0f;
            }
        }
    }
    const float nearMean = nearN > 1.5f ? (nearSum - nearMax) / (nearN - 1.0f) : -1.0f;  // -1: too few to judge by
    const float3 rawL = L;
    const float rawLum = dot(rawL, float3(0.3f, 0.59f, 0.11f));
    const float lowest = 0.05f / max(Exposure(), 1e-6f);  // never capped below this (5% of the exposure's white)
    if (nearMean >= 0.0f)
        L = rawL * min(1.0f, max(2.0f * nearMean, lowest) / max(rawLum, 1e-6f));
    if (Flags & 64u)
    {
        // Reproject this cell's surface into last frame's view (rows 0 = camera, 5..8 = camera-relative view-projection).
        const GiPix s = LoadGiPixel(GiCellPixel(q));
        const float3 world = PerSceneRows[0].xyz + s.posRel;
        const float3 prevCam = asfloat(Rad.Load3(GiPrevOffset));
        const float3 pr = world - prevCam;
        const float4 r5 = asfloat(Rad.Load4(GiPrevOffset + 5 * 16)), r6 = asfloat(Rad.Load4(GiPrevOffset + 6 * 16));
        const float4 r7 = asfloat(Rad.Load4(GiPrevOffset + 7 * 16)), r8 = asfloat(Rad.Load4(GiPrevOffset + 8 * 16));
        const float4 clip = pr.x * r5 + pr.y * r6 + pr.z * r7 + r8;
        if (s.valid && clip.w > 1e-4f)
        {
            const float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
            if (all(uvp >= 0.0f) && all(uvp < 1.0f))
            {
                // 0.6.25: the history cell under the reprojected spot first, then the 8 around it. On distant foliage a
                // cell flips between leaf and background from frame to frame (sub-pixel leaves, DLSS jitter), so the
                // cell under it was often the other kind, the history was dropped and the cell started over from its
                // 1-2 rays each time: GI flicker on trees. A neighbour of the same surface now carries the history.
                const int2 pc = int2(min(uint2(uvp * float2(Size) / float(TraceScale)), ts - 1));
                float3 hL = 0.0f, hn = 0.0f;
                float hc = 0.0f, hd = -1.0f;
                bool found = false;
                [loop] for (uint k = 0; k < 9u && !found; ++k)
                {
                    const uint j = k == 0u ? 4u : (k <= 4u ? k - 1u : k);
                    const uint2 pq = uint2(clamp(pc + int2(int(j % 3u) - 1, int(j / 3u) - 1), int2(0, 0), int2(ts) - 1));
                    GiUnpackCell(Rad.Load4(GiHistRead + (pq.y * ts.x + pq.x) * 16), hL, hc, hd, hn);
                    found = hd > 0.0f && SameSurface(PrevSampleWorld(GiPrevOffset, pq, hd), world, n, dist) && dot(hn, n) > 0.8f &&
                            all(isfinite(hL));
                }
                if (found)
                {
                    // 0.3.4: clamp the history to what this frame's neighbourhood allows (mean +- 3 sigma of the 3x3 ray
                    // results): stops lights that moved or switched off from lingering, without making it noisier.
                    float3 m1 = 0.0f, m2 = 0.0f;
                    float nn = 0.0f;
                    [unroll] for (int y = -1; y <= 1; ++y)
                    [unroll] for (int x = -1; x <= 1; ++x)
                    {
                        const int2 qq = clamp(int2(q) + int2(x, y), int2(0, 0), int2(ts) - 1);
                        float3 cL, cn;
                        float cc, cd;
                        GiUnpackCell(Rad.Load4(GiTraceOffset + (uint(qq.y) * ts.x + uint(qq.x)) * 16), cL, cc, cd, cn);
                        if (cd > 0.0f && abs(cd - dist) < 0.1f * dist + 0.2f)
                        {
                            m1 += cL;
                            m2 += cL * cL;
                            nn += 1.0f;
                        }
                    }
                    if (nn > 0.0f)
                    {
                        const float3 mean = m1 / nn, sigma = sqrt(max(m2 / nn - mean * mean, 0.0f));
                        hL = clamp(hL, mean - 3.0f * sigma, mean + 3.0f * sigma);
                    }
                    count = min(hc + 1.0f, max(GiMaxHistory, 1.0f));
                    if (nearMean >= 0.0f)  // 0.57.4: with history, the cap on this frame's result loosens (see above)
                        L = rawL * min(1.0f, max(lerp(2.0f, 8.0f, saturate((count - 1.0f) / 7.0f)) * nearMean, lowest) / max(rawLum, 1e-6f));
                    L = lerp(hL, L, 1.0f / count);
                }
            }
        }
    }
    Rad.Store4(GiHistWrite + idx, GiPackCell(L, count, dist, n));
    // 0.6.3: settled cells teach the GI light cache (1 cell in 4 per frame, rotating)
    if ((LocalShadowMax & 0x4000u) && count >= 4.0f && ((q.x + q.y * 2u + Frame) & 3u) == 0u && all(isfinite(L)))
    {
        const GiPix sc = LoadGiPixel(GiCellPixel(q));
        if (sc.valid)
        {
            g_shCacheNow = Frame + 1u;
            GiCacheWrite(PerSceneRows[0].xyz + sc.posRel, sc.n, L);
        }
        const uint nW = WaveActiveCountBits(sc.valid);  // 0.6.5: [gicache] log
        if (WaveIsFirstLane())
            GiCache.InterlockedAdd(kGiCacheCtr + 16u, nW);
    }
}

// 0.6.13: ReSTIR GI, temporal step: merge last frame's reservoir of the same surface into this frame's (see GiResAddr).
[numthreads(8, 8, 1)]
void GiRestirTemporal(uint3 tid : SV_DispatchThreadID)
{
    const uint2 q = tid.xy;
    const uint2 ts = TraceSize();
    if (q.x >= ts.x || q.y >= ts.y || !(Flags & 64u) || (LocalShadowMax & 2u))
        return;
    const uint ra = GiResAddr(q, false);
    GiRes r = GiResLoad(ra);
    if (!(r.flags & 1u))
        return;
    const GiPix s = LoadGiPixel(GiCellPixel(q));
    if (!s.valid)
        return;
    const float3 world = PerSceneRows[0].xyz + s.posRel;
    const float3 pr = world - asfloat(Rad.Load3(GiPrevOffset));
    const float4 r5 = asfloat(Rad.Load4(GiPrevOffset + 5 * 16)), r6 = asfloat(Rad.Load4(GiPrevOffset + 6 * 16));
    const float4 r7 = asfloat(Rad.Load4(GiPrevOffset + 7 * 16)), r8 = asfloat(Rad.Load4(GiPrevOffset + 8 * 16));
    const float4 clip = pr.x * r5 + pr.y * r6 + pr.z * r7 + r8;
    if (!(clip.w > 1e-4f))
        return;
    const float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
    if (any(uvp < 0.0f) || any(uvp >= 1.0f))
        return;
    const uint2 pq = min(uint2(uvp * float2(Size) / float(TraceScale)), ts - 1);
    float3 hL, hn;
    float hc, hd;
    GiUnpackCell(Rad.Load4(GiHistRead + (pq.y * ts.x + pq.x) * 16), hL, hc, hd, hn);
    if (!(hd > 0.0f) || !SameSurface(PrevSampleWorld(GiPrevOffset, pq, hd), world, s.n, s.viewDist) || dot(hn, s.n) < 0.8f)
        return;
    GiRes h = GiResLoad(GiResAddr(pq, true));
    if (!(h.flags & 1u))
        return;
    h.M = min(h.M, max(kResMaxM - r.M, 1.0f));
    float c0, c1;
    const float p0 = GiResPHat(r, world, s.n, c0), p1 = GiResPHat(h, world, s.n, c1);
    const float w0 = p0 * r.W * r.M, w1 = p1 * h.W * h.M;
    const float wsum = w0 + w1;
    const float M = r.M + h.M;
    if (w1 > 0.0f && GiRand(q, 0x7E5u) * wsum < w1)
    {
        r = h;
        r.W = wsum / (M * p1);
    }
    else
        r.W = p0 > 0.0f ? wsum / (M * p0) : 0.0f;
    r.M = M;
    GiResStore(ra, r);
}

// 0.6.13: ReSTIR GI, spatial step: merge a few neighbours' reservoirs, check the chosen sample is visible from here, and
// write the cell's light (replaces GiTrace's raw ray average; GiTemporal and GiResolve then work as before).
[numthreads(8, 8, 1)]
void GiRestirSpatial(uint3 tid : SV_DispatchThreadID)
{
    const uint2 q = tid.xy;
    const uint2 ts = TraceSize();
    if (q.x >= ts.x || q.y >= ts.y)
        return;
    const GiRes r = GiResLoad(GiResAddr(q, false));
    if (!(r.flags & 1u))
        return;  // characters and empty cells keep what GiTrace stored
    const GiPix s = LoadGiPixel(GiCellPixel(q));
    if (!s.valid)
        return;
    const float3 x = PerSceneRows[0].xyz + s.posRel;
    float cs;
    const float ps = GiResPHat(r, x, s.n, cs);
    float wsum = ps * r.W * r.M, M = r.M, pSel = ps;
    GiRes sel = r;
    bool moved = false;
    const float rot = GiRand(q, 0x5A1u) * 2.0f * kPi;
    // 0.50.0 (P52): a spot on another surface (an edge, a corner) used to waste its turn. Now up to 8 are looked at by
    // normal and plane until 4 can be used, in an order spread over near and far. (Flags bit 31 = as before.)
    const bool oldShare = (Flags & (1u << 31)) != 0u;
    const uint spots = oldShare ? kResTaps : kResScreen;
    uint used = 0u;
    [loop] for (uint k = 0; k < spots && used < kResTaps; ++k)
    {
        const uint ring = oldShare ? k : (k * 5u) % kResScreen;
        const float rr = kResRadius * sqrt((float(ring) + GiRand(q, 0x100u + k)) / float(spots));
        const float th = rot + float(k) * 2.39996323f;
        const int2 qi = clamp(int2(q) + int2(round(rr * float2(cos(th), sin(th)))), int2(0, 0), int2(ts) - 1);
        const uint2 qn = uint2(qi);
        if (all(qn == q))
            continue;
        const GiPix sn = LoadGiPixel(GiCellPixel(qn));
        if (!sn.valid || dot(sn.n, s.n) < 0.9f)
            continue;
        const float3 xn = PerSceneRows[0].xyz + sn.posRel;
        if (abs(dot(xn - x, s.n)) > 0.05f + 0.01f * s.viewDist)
            continue;  // not the same plane
        GiRes h = GiResLoad(GiResAddr(qn, false));
        if (!(h.flags & 1u))
            continue;
        ++used;
        float ch;
        float ph = GiResPHat(h, x, s.n, ch);
        float jac = 1.0f;
        if (ph > 0.0f && !(h.flags & 2u))
        {
            // 0.49.12 (R2): the sample's weight is per solid angle at the neighbour; here it is per solid angle from x:
            // W_here = W_n * (cos towards x / d^2) / (cos towards xn / d_n^2). Up to 0.49.11 this was upside down
            // (flag bit 30 = the old weight, for the benchmark's comparison step).
            const float3 d1 = xn - h.pos, d2 = x - h.pos;
            const float l1 = dot(d1, d1), l2 = dot(d2, d2);
            const float c1 = dot(h.n, d1 * rsqrt(max(l1, 1e-8f))), c2 = dot(h.n, d2 * rsqrt(max(l2, 1e-8f)));
            const float fixedJac = c2 * l1 / max(c1 * l2, 1e-9f), oldJac = c1 * l2 / (c2 * max(l1, 1e-6f));
            jac = (c1 > 0.0f && c2 > 0.0f) ? min((Flags & (1u << 30)) != 0u ? oldJac : fixedJac, 10.0f) : 0.0f;
        }
        const float w = ph * h.W * h.M * jac;
        wsum += w;
        M += h.M;
        if (w > 0.0f && GiRand(q, 0x200u + k) * wsum < w)
        {
            sel = h;
            pSel = ph;
            moved = true;
        }
    }
    float W = pSel > 0.0f ? wsum / (M * pSel) : 0.0f;
    if (moved)
    {
        // Is the borrowed sample visible from here? If not, keep this cell's own reservoir.
        RayDesc vr;
        vr.Origin = x + s.n * (0.05f + s.viewDist * 0.002f);
        float3 dir;
        float len;
        if (sel.flags & 2u)
        {
            dir = sel.pos;
            len = GiRayLength;
        }
        else
        {
            dir = sel.pos - vr.Origin;
            len = length(dir);
            dir /= max(len, 1e-4f);
            len = len - 0.05f;
        }
        vr.Direction = dir;
        vr.TMin = 0.1f + s.viewDist * 0.02f;
        vr.TMax = max(len, vr.TMin + 0.01f);
        RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> vq;
        vq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, vr);
        PROCEED_ALPHA(vq)
        if (vq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
        {
            sel = r;
            pSel = ps;
            W = r.W;
        }
    }
    float cx;
    GiResPHat(sel, x, s.n, cx);
    const float e = max(Exposure(), 1e-6f);
    const float3 L = min(sel.L * (cx * W / kPi), GiRayCap() / e);  // 0.6.15
    const uint cell = GiTraceOffset + (q.y * ts.x + q.x) * 16;
    const uint2 keep = Rad.Load2(cell + 8u);
    Rad.Store4(cell, uint4(f32tof16(L.r) | (f32tof16(L.g) << 16), f32tof16(L.b) | (f32tof16(1.0f) << 16), keep.x, keep.y));
}

[numthreads(8, 8, 1)]
void GiResolve(uint3 tid : SV_DispatchThreadID)
{
    const uint2 p = tid.xy;
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    const uint addr = p.y * PitchBytes + p.x * 4;
    const GiPix s = LoadGiPixel(p);
    if (!s.valid)
    {
        Out.Store(addr, GameSpec.Load(addr));  // sky: the game's value
        return;
    }
    bool charPix = false;  // 0.55.0
    {
        uint2 gsj;
        GDepth.GetDimensions(gsj.x, gsj.y);
        const uint2 gj = min(uint2((float2(p) + 0.5f) / float2(Size) * float2(gsj)), gsj - 1);
        if (JunkNormal(int2(gj), DecodeNormalWorld(GNormal[gj].xy)))
        {
            Out.Store(addr, GameSpec.Load(addr));  // 0.6.58: self-lit screens keep the game's value
            return;
        }
        // 0.53.9: characters keep the game's own indirect light exactly (skin 1, face 3, eyes and clothes 4, hair 8).
        // Rebuilding it here as albedo x light x baked AO turned eyes black: their AO is near zero (probe: 0.024, type 4),
        // which the game's own lighting does not apply to them, and it dimmed faces and suits.
        const uint mt = GType[gj] & 15u;
        // 0.55.0: with bounce light on characters (Flags bit 14) only the eyes (type 4) keep the game's value.
        charPix = mt == 1u || mt == 3u || mt == 8u;
        if (mt == 4u || (charPix && !(Flags & (1u << 14))))
        {
            Out.Store(addr, GameSpec.Load(addr));
            return;
        }
    }
    const float e = max(Exposure(), 1e-6f);
    const uint2 ts = TraceSize();
    const float2 c = (float2(p) + 0.5f) / float(TraceScale) - 0.5f;
    float3 sum = 0.0f;
    float wsum = 0.0f;
    const float rot = Ign(float2(p)) * 2.0f * kPi;
    const int taps = Scale < 1.5f ? 28 : 16;  // 0.57.5: 1 ray per cell (Low, Medium): more taps over a wider area
    // 0.3.4: little history here (just revealed or fast motion) -> blur wider to hide the raw noise.
    float centreCount;
    {
        float3 cL, cn;
        float cd;
        const int2 cq = clamp(int2(round(c)), int2(0, 0), int2(ts) - 1);
        GiUnpackCell(Rad.Load4(GiHistWrite + (uint(cq.y) * ts.x + uint(cq.x)) * 16), cL, centreCount, cd, cn);
    }
    const float radius = GiRadius * lerp(2.5f, 1.0f, saturate((centreCount - 1.0f) / 7.0f));
    [loop] for (int i = 0; i < taps + 4; ++i)
    {
        int2 q;
        if (i < 4)
        {
            q = int2(floor(c)) + int2(i & 1, i >> 1);  // the 2x2 cells around the pixel
        }
        else
        {
            const float rr = radius * sqrt((float(i - 4) + 0.5f) / float(taps));
            const float th = float(i) * 2.39996323f + rot;
            q = int2(round(c + rr * float2(cos(th), sin(th))));
        }
        q = clamp(q, int2(0, 0), int2(ts) - 1);
        float3 L, n;
        float count, dist;
        GiUnpackCell(Rad.Load4(GiHistWrite + (uint(q.y) * ts.x + uint(q.x)) * 16), L, count, dist, n);
        if (dist <= 0.0f || !all(isfinite(L)))
            continue;
        const float wd = saturate(1.0f - abs(dist - s.viewDist) / (0.05f * s.viewDist + 0.05f));
        const float wn = pow(saturate(dot(n, s.n)), 8.0f);
        const float w = wd * wn * (i < 4 ? 2.0f : 1.0f) * min(count, 8.0f);
        sum += L * w;
        wsum += w;
    }
    const float3 gameL = GiGameRadiance(addr, s.diffuse, e);
    // 0.5.135: our GI light x the material's baked AO, as the game's own indirect light is (RT_FINDINGS: its SV_Target0
    // carries the AO terms; Composite then adds the screen-space AO on top, for ours too). Without it creases, gaps and the
    // ground behind objects were lit as brightly as open surfaces ("nothing dark anymore"). The game's light (fade-in
    // blend) already has it.
    // 0.55.0: baked AO on characters is near zero in places the game does not darken: not below half.
    const float3 rtL = wsum > 1e-4f ? sum / wsum * (charPix ? max(s.ao, 0.5f) : s.ao) : gameL;
    const float3 L = lerp(gameL / max(GiStrength, 1e-3f), rtL, RtFade());  // 0.5.104: fade-in from the game's light (x GiStrength below)
    const float3 diffuse = (Flags & 128u) ? float3(0.5f, 0.5f, 0.5f) : s.diffuse;
    Out.Store(addr, PackR11G11B10(diffuse * L * e * GiStrength));
}

// ---- 0.57.0 (P60): ray-traced ambient occlusion -------------------------------------------------------------------
// AoTrace (one cell per TraceScale block: Scale short rays) -> AoTemporal (reprojected history) -> AoApply (full res,
// edge-aware blur, darkens RT0: bounce light and the RT lamps' diffuse). Out = a copy of RT0, Rad = the AO buffer:
// cells as GiPackCell (L.r = openness, 1 = nothing near), then last frame's camera rows, then 3 counters.
#define AoRadius      GiRayLength   // metres
#define AoStrength    GiGlowBoost
#define AoCounters    (GiPrevOffset + 512u)
#define AoDebugView   (Flags & 128u)

// 0.57.2: which pixels get no AO: skin and faces (types 1 and 3; our copy has no facial morphs) and eyes. Clothes (type 4)
// and hair (type 8) get it. Eyes are type 4 too: a type 4 pixel is taken for an eye when its baked AO is near zero (probe:
// 0.024) or there is skin within 3 cm of it on screen. A rim of clothing next to skin goes without AO as well.
uint AoType(uint2 p)
{
    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    return GType[min(uint2((float2(p) + 0.5f) / float2(Size) * float2(gs)), gs - 1)] & 15u;
}

bool AoSkip(uint2 p, GiPix s)
{
    const uint mt = AoType(p);
    if (mt == 1u || mt == 3u)
        return true;
    if ((Flags & (1u << 14)) != 0u && (mt == 4u || mt == 8u))  // 0.106.0: people as in 0.53.4 (developer key)
        return true;
    if (mt != 4u)
        return false;
    if (s.ao < 0.1f)
        return true;
    // pixels per metre from the projection (last frame's rows, after the history in Rad; none yet = skip)
    const float3 xr = float3(asfloat(Rad.Load(GiPrevOffset + 5 * 16)), asfloat(Rad.Load(GiPrevOffset + 6 * 16)), asfloat(Rad.Load(GiPrevOffset + 7 * 16)));
    const float perMetre = length(xr) * 0.5f * float(Size.x) / max(s.viewDist, 0.05f);
    if (!(perMetre > 0.0f))
        return true;
    static const float2 kDir[8] = { float2(1, 0), float2(-1, 0), float2(0, 1), float2(0, -1),
                                    float2(0.7f, 0.7f), float2(-0.7f, 0.7f), float2(0.7f, -0.7f), float2(-0.7f, -0.7f) };
    static const float kRing[3] = { 0.008f, 0.016f, 0.03f };
    [unroll] for (uint ring = 0; ring < 3; ++ring)
    {
        const float rad = clamp(kRing[ring] * perMetre, 1.0f + float(ring), 160.0f);
        [unroll] for (uint i = 0; i < 8; ++i)
        {
            const int2 q = clamp(int2(float2(p) + 0.5f + kDir[i] * rad), int2(0, 0), int2(Size) - 1);
            const uint t = AoType(uint2(q));
            if (t == 1u || t == 3u)
                return true;
        }
    }
    return false;
}

[numthreads(8, 8, 1)]
void AoTrace(uint3 tid : SV_DispatchThreadID)
{
    const uint2 q = tid.xy;
    const uint2 ts = TraceSize();
    if (q.x >= ts.x || q.y >= ts.y)
        return;
    const uint cell = GiTraceOffset + (q.y * ts.x + q.x) * 16;
    const uint2 p = GiCellPixel(q);
    const GiPix s = LoadGiPixel(p);
    if (!s.valid)
    {
        Rad.Store4(cell, GiPackCell(float3(1.0f, 0.0f, 0.0f), 1.0f, -1.0f, float3(0.0f, 0.0f, 1.0f)));
        return;
    }
    if (AoSkip(p, s))
    {
        Rad.Store4(cell, GiPackCell(float3(1.0f, 0.0f, 0.0f), 1.0f, s.viewDist, s.n));
        return;
    }
    // Which object this pixel shows: our copy of it can stand a few cm off the drawn one (level of detail).
    uint selfInst = 0xFFFFFFFFu;
    {
        RayDesc cr;
        cr.Origin = PerSceneRows[0].xyz;
        cr.Direction = s.posRel / max(s.viewDist, 1e-4f);
        cr.TMin = max(0.05f, s.viewDist - 0.5f);
        cr.TMax = s.viewDist + 0.3f;
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
        cq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, cr);
        cq.Proceed();
        if (cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
            selfInst = cq.CommittedInstanceID();
    }
    const uint nRays = clamp(uint(Scale + 0.5f), 1u, 8u);
    const uint mtype = AoType(p);
    const bool onChar = mtype == 4u || mtype == 8u;  // clothes and hair: our skinned copy sits a few cm off the drawn one
    const float selfGap = 0.1f + s.viewDist * 0.02f;
    const float3 up = abs(s.n.z) < 0.999f ? float3(0, 0, 1) : float3(1, 0, 0);
    const float3 tx = normalize(cross(up, s.n));
    const float3 ty = cross(s.n, tx);
    float blocked = 0.0f;
    uint hits = 0u;
    [loop] for (uint ri = 0; ri < nRays; ++ri)
    {
        const float2 u = frac(float2(Ign(float2(p)), Ign(float2(p.yx) + 37.0f)) + (float(Frame & 1023u) * float(nRays) + float(ri)) * float2(0.6180340f, 0.7548777f));
        const float r = sqrt(u.x), phi = 2.0f * kPi * u.y;
        RayDesc ray;
        ray.Origin = PerSceneRows[0].xyz + s.posRel + s.n * (0.01f + s.viewDist * 0.002f);
        ray.Direction = normalize(tx * (r * cos(phi)) + ty * (r * sin(phi)) + s.n * sqrt(max(1.0f - u.x, 0.0f)));
        ray.TMin = 0.0f;
        ray.TMax = AoRadius;
        RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
        [loop] for (uint tries = 0; tries < 4; ++tries)  // the same skips as GiTrace
        {
            rq.TraceRayInline(Scene, RAY_FLAG_NONE, kReflectMask, ray);
            PROCEED_ALPHA_NOPLAYER(rq)
            if (tries < 3 && rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT &&
                ((rq.CommittedRayT() < selfGap && (!rq.CommittedTriangleFrontFace() || rq.CommittedInstanceID() == selfInst)) ||
                 (!rq.CommittedTriangleFrontFace() && GiPassesBackFace(rq.CommittedInstanceID(), rq.CommittedInstanceContributionToHitGroupIndex())) ||
                 (rq.CommittedInstanceContributionToHitGroupIndex() == 3u && rq.CommittedRayT() < 1.5f) ||
                 (onChar && rq.CommittedInstanceContributionToHitGroupIndex() == 2u && rq.CommittedRayT() < 0.08f)))
            {
                ray.TMin = rq.CommittedRayT() + 0.01f;
                continue;
            }
            break;
        }
        if (rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
        {
            const float x = saturate(rq.CommittedRayT() / max(AoRadius, 0.05f));
            blocked += 1.0f - x * x;  // near blockers count in full, ones at the radius not at all
            ++hits;
        }
    }
    Rad.Store4(cell, GiPackCell(float3(1.0f - blocked / float(nRays), 0.0f, 0.0f), 1.0f, s.viewDist, s.n));
    // Counted for the log: cells traced, rays sent, rays that hit something.
    const uint nCells = WaveActiveCountBits(true), nHit = WaveActiveSum(hits);
    if (WaveIsFirstLane())
    {
        Rad.InterlockedAdd(AoCounters, nCells);
        Rad.InterlockedAdd(AoCounters + 4u, nCells * nRays);
        Rad.InterlockedAdd(AoCounters + 8u, nHit);
    }
}

[numthreads(8, 8, 1)]
void AoTemporal(uint3 tid : SV_DispatchThreadID)
{
    const uint2 q = tid.xy;
    const uint2 ts = TraceSize();
    if (q.x >= ts.x || q.y >= ts.y)
        return;
    const uint idx = (q.y * ts.x + q.x) * 16;
    float3 v, n;
    float count, dist;
    GiUnpackCell(Rad.Load4(GiTraceOffset + idx), v, count, dist, n);
    float ao = v.x;
    count = 1.0f;
    const GiPix s = LoadGiPixel(GiCellPixel(q));
    if (s.valid && dist > 0.0f && (Flags & 64u))
    {
        const float3 world = PerSceneRows[0].xyz + s.posRel;
        const float3 pr = world - asfloat(Rad.Load3(GiPrevOffset));
        const float4 r5 = asfloat(Rad.Load4(GiPrevOffset + 5 * 16)), r6 = asfloat(Rad.Load4(GiPrevOffset + 6 * 16));
        const float4 r7 = asfloat(Rad.Load4(GiPrevOffset + 7 * 16)), r8 = asfloat(Rad.Load4(GiPrevOffset + 8 * 16));
        const float4 clip = pr.x * r5 + pr.y * r6 + pr.z * r7 + r8;
        const float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
        if (clip.w > 1e-4f && all(uvp >= 0.0f) && all(uvp < 1.0f))
        {
            const uint2 pq = min(uint2(uvp * float2(Size) / float(TraceScale)), ts - 1);
            float3 hv, hn;
            float hc, hd;
            GiUnpackCell(Rad.Load4(GiHistRead + (pq.y * ts.x + pq.x) * 16), hv, hc, hd, hn);
            if (hd > 0.0f && SameSurface(PrevSampleWorld(GiPrevOffset, pq, hd), world, n, dist) && dot(hn, n) > 0.8f && isfinite(hv.x))
            {
                // Keep the history near what the 3x3 around this cell shows now: no trails behind moving things.
                float m1 = 0.0f, m2 = 0.0f, nn = 0.0f;
                [unroll] for (int y = -1; y <= 1; ++y)
                [unroll] for (int x = -1; x <= 1; ++x)
                {
                    const int2 qq = clamp(int2(q) + int2(x, y), int2(0, 0), int2(ts) - 1);
                    float3 cv, cn;
                    float cc, cd;
                    GiUnpackCell(Rad.Load4(GiTraceOffset + (uint(qq.y) * ts.x + uint(qq.x)) * 16), cv, cc, cd, cn);
                    if (cd > 0.0f && abs(cd - dist) < 0.1f * dist + 0.2f)
                    {
                        m1 += cv.x;
                        m2 += cv.x * cv.x;
                        nn += 1.0f;
                    }
                }
                float h = hv.x;
                if (nn > 0.0f)
                {
                    const float mean = m1 / nn, sigma = sqrt(max(m2 / nn - mean * mean, 0.0f));
                    h = clamp(h, mean - 2.0f * sigma, mean + 2.0f * sigma);
                }
                const uint ct = AoType(GiCellPixel(q));
                const float longest = (ct == 4u || ct == 8u) ? 4.0f : max(GiMaxHistory, 1.0f);  // they move
                count = min(hc + 1.0f, longest);
                ao = lerp(h, ao, 1.0f / count);
            }
        }
    }
    Rad.Store4(GiHistWrite + idx, GiPackCell(float3(ao, 0.0f, 0.0f), count, dist, n));
}

[numthreads(8, 8, 1)]
void AoApply(uint3 tid : SV_DispatchThreadID)
{
    const uint2 p = tid.xy;
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    const uint addr = p.y * PitchBytes + p.x * 4;
    const GiPix s = LoadGiPixel(p);
    if (!s.valid || AoSkip(p, s))
        return;
    const uint2 ts = TraceSize();
    const float2 c = (float2(p) + 0.5f) / float(TraceScale) - 0.5f;
    const int2 mid = int2(round(c));
    float sum = 0.0f, wsum = 0.0f;
    [unroll] for (int y = -2; y <= 2; ++y)
    [unroll] for (int x = -2; x <= 2; ++x)
    {
        const int2 q = clamp(mid + int2(x, y), int2(0, 0), int2(ts) - 1);
        float3 v, n;
        float count, dist;
        GiUnpackCell(Rad.Load4(GiHistWrite + (uint(q.y) * ts.x + uint(q.x)) * 16), v, count, dist, n);
        if (dist <= 0.0f || !isfinite(v.x))
            continue;
        const float2 d = float2(q) - c;
        const float w = exp(-dot(d, d) * 0.4f) * saturate(1.0f - abs(dist - s.viewDist) / (0.03f * s.viewDist + 0.03f)) *
                        pow(saturate(dot(n, s.n)), 8.0f);
        sum += v.x * w;
        wsum += w;
    }
    const float open = wsum > 1e-4f ? saturate(sum / wsum) : 1.0f;
    const float ao = saturate(1.0f - AoStrength * (1.0f - open) * RtFade());
    if (AoDebugView)
    {
        Out.Store(addr, PackR11G11B10((0.5f * ao).xxx));  // the occlusion alone, on grey (the game adds direct light on top)
        return;
    }
    if (ao < 0.999f)
        Out.Store(addr, PackR11G11B10(UnpackR11G11B10(Out.Load(addr)) * ao));
}

// 0.3.3: after the OIT composite: last frame's lit image for GI. GameSpec = copy of the HDR target (footprint), the depth
// SRV is at heap index GlassDepthIndex; Out = PrevFrame buffer (8 B per pixel).
[numthreads(8, 8, 1)]
void GiCapture(uint3 tid : SV_DispatchThreadID)
{
    const uint2 p = tid.xy;
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    Texture2D<float> depthTex = ResourceDescriptorHeap[GlassDepthIndex];
    const float depth = depthTex.Load(int3(p, 0));
    float dist = 1.0e9f;
    if (depth > 0.0f)
    {
        const float2 uv = (float2(p) + 0.5f) / float2(Size);
        const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
        const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(depth) * PerSceneRows[15] + PerSceneRows[16];
        dist = length(h.xyz / h.w);
    }
    // 0.3.9: pixels covered by transparency (smoke, glass, effects) hold their colour, not the surface's: a GI ray hitting
    // the floor behind drifting smoke read the smoke and the GI flickered with it. Mark them unusable (ray falls back to
    // normal hit shading). GlassMomentIndex = the OIT optical-depth texture (half res), like the glass pass.
    // 0.5.71: stored as -(dist + 10) instead of -1: GI still rejects them (negative), but reflections may opt in
    // (Flags bit 12) and decode the distance, so smoke in front of a reflected surface shows in the reflection.
    bool covered = false;
    if (GlassMomentIndex != 0u)
    {
        Texture2D<float> moments = ResourceDescriptorHeap[GlassMomentIndex];
        uint2 ms;
        moments.GetDimensions(ms.x, ms.y);
        covered = moments.Load(int3(min(p * ms / Size, ms - 1), 0)) > 0.001f;
    }
    // 0.5.29: metal pixels are mostly their own reflection. A reflection ray that took a metal surface's colour from this
    // image reflected its reflection, frame after frame: copper columns facing each other darkened to a deep red, like an
    // endless mirror tunnel. Metal hits are shaded directly instead (one bounce).
    bool metal = false;
    if (depth > 0.0f)
    {
        uint2 gs;
        GDepth.GetDimensions(gs.x, gs.y);
        const uint2 g = min(uint2((float2(p) + 0.5f) / float2(Size) * float2(gs)), gs - 1);
        // 0.6.108: not a black metal. An advert panel (Neon probes: albedo 0-0.009, metal 1) has its picture on top of it and
        // nothing of its own to reflect, so no mirror tunnel; marked unusable, reflections of it came out black.
        const float3 al = GAlbedo[g].rgb;
        metal = !TableMaterial(g) && saturate(GMat[g].z) > 0.5f && max(al.r, max(al.g, al.b)) > 0.03f;  // 0.5.108
    }
    if (metal)
        dist = -1.0f;  // always unusable (0.5.29)
    else if (covered)
        dist = -(min(dist, 1.0e6f) + 10.0f);  // 0.5.71: unusable for GI, usable by reflections that want smoke
    Out.Store2((p.y * Size.x + p.x) * 8, uint2(GameSpec.Load(p.y * PitchBytes + p.x * 4), asuint(dist)));
}

// 0.55.1: whether this cell shows a character. Skin, face, eyes and hair by material type; suits by a short ray at the drawn
// surface that finds a skinned copy (hit group 2), only close up, where trailing can be seen.
bool ReflCharacterCell(uint2 q)
{
    const uint2 p = GiCellPixel(q);
    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    const uint mt = GType[min(uint2((float2(p) + 0.5f) / float2(Size) * float2(gs)), gs - 1)] & 15u;
    if (mt == 1u || mt == 3u || mt == 4u || mt == 8u)
        return true;
    const GiPix s = LoadGiPixel(p);
    if (!s.valid || s.viewDist > 12.0f)
        return false;
    RayDesc r;
    r.Origin = PerSceneRows[0].xyz + s.posRel + s.n * 0.12f;
    r.Direction = -s.n;
    r.TMin = 0.0f;
    r.TMax = 0.3f;
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> cq;
    cq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, r);
    cq.Proceed();
    return cq.CommittedStatus() == COMMITTED_TRIANGLE_HIT && cq.CommittedInstanceContributionToHitGroupIndex() == 2u;
}

// 0.3.4: temporal accumulation for RT reflections (trace grid). Reprojects each cell's surface into last frame's view,
// clamps last frame's value to this frame's 3x3 neighbourhood (mean +- 2.5 sigma) and blends: rough surfaces keep more
// history (they are the noisy ones), mirror-like ones less (their reflection moves with the view). Same 16-byte cell
// format as TraceGlossy. GlassDepthIndex = last frame's history, GlassMomentIndex = this frame's, GlassStrength (as
// uint) = last frame's camera rows; Flags bit 6 = history usable.
[numthreads(8, 8, 1)]
void ReflTemporal(uint3 tid : SV_DispatchThreadID)
{
    const uint2 q = tid.xy;
    const uint2 ts = TraceSize();
    if (q.x >= ts.x || q.y >= ts.y)
        return;
    const uint idx = (q.y * ts.x + q.x) * 16;
    const uint4 cur = Rad.Load4(idx);
    const float dist = asfloat(cur.z);
    if (dist <= 0.0f)
    {
        Rad.Store4(GlassMomentIndex + idx, cur);
        return;
    }
    float3 L = float3(f16tof32(cur.x), f16tof32(cur.x >> 16), f16tof32(cur.y));
    const float rough = ReflRough(cur.y);
    const float3 n = UnpackNormal(cur.w);
    const bool isChar = ReflCharacterCell(q);  // 0.55.1
    // 0.6.22: polished surfaces in mixed raw mode (Flags bit 17) went to Ray Reconstruction as one raw ray per pixel. A ray
    // that hit something bright (a lamp, a screen, a sunlit patch) made a single-pixel sparkle that RR left in: the owner's
    // "reflective but noisy" panel (video 02:25), and the soak caught tiles doubling for 1-3 frames with a still camera
    // and no scene change. Clamp such a cell to its 8 neighbours on the same surface (mean + 2 sigma, the cell itself left
    // out so a sparkle can't widen its own limit).
    const float rawW = (Flags & 131072u) ? 1.0f - smoothstep(0.08f, 0.15f, rough) : 0.0f;
    if (rawW > 0.0f)
    {
        float3 f1 = 0.0f, f2 = 0.0f;
        float fn = 0.0f;
        [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            if (x == 0 && y == 0)
                continue;
            const int2 qq = clamp(int2(q) + int2(x, y), int2(0, 0), int2(ts) - 1);
            const uint4 c = Rad.Load4((uint(qq.y) * ts.x + uint(qq.x)) * 16);
            const float cd = asfloat(c.z);
            if (cd > 0.0f && abs(cd - dist) < 0.05f * dist + 0.1f)
            {
                const float3 cL = float3(f16tof32(c.x), f16tof32(c.x >> 16), f16tof32(c.y));
                if (all(isfinite(cL)))
                {
                    f1 += cL;
                    f2 += cL * cL;
                    fn += 1.0f;
                }
            }
        }
        if (fn >= 3.0f)
        {
            const float3 mean = f1 / fn, sigma = sqrt(max(f2 / fn - mean * mean, 0.0f));
            const float3 hi = mean * 1.25f + 2.0f * sigma + 1e-4f;
            L = lerp(L, min(L, hi), rawW);
        }
    }
    if (Flags & 64u)
    {
        const GiPix s = LoadGiPixel(GiCellPixel(q));
        const uint prev = asuint(GlassStrength);
        const float3 pr = PerSceneRows[0].xyz + s.posRel - asfloat(Rad.Load3(prev));
        const float4 clip = pr.x * asfloat(Rad.Load4(prev + 80)) + pr.y * asfloat(Rad.Load4(prev + 96)) +
                            pr.z * asfloat(Rad.Load4(prev + 112)) + asfloat(Rad.Load4(prev + 128));
        if (s.valid && clip.w > 1e-4f)
        {
            float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
            const float motion = length(uvp * float2(Size) - (float2(GiCellPixel(q)) + 0.5f));  // of the surface
            // 0.49.4: a reflection sits behind a smooth surface, as far again as its ray travelled. Find where that
            // point was last frame and take the history there. Rough surfaces stay with the surface (blurred anyway).
            const float behind = ReflHit(cur.y) * (1.0f - smoothstep(0.15f, 0.4f, rough));
            bool image = false;
            if (behind > 0.01f && motion > 0.5f)
            {
                const float3 pv = pr + normalize(s.posRel) * behind;
                const float4 cv = pv.x * asfloat(Rad.Load4(prev + 80)) + pv.y * asfloat(Rad.Load4(prev + 96)) +
                                  pv.z * asfloat(Rad.Load4(prev + 112)) + asfloat(Rad.Load4(prev + 128));
                if (cv.w > 1e-4f)
                {
                    const float2 uvv = float2(cv.x / cv.w * 0.5f + 0.5f, 0.5f - cv.y / cv.w * 0.5f);
                    if (all(uvv >= 0.0f) && all(uvv < 1.0f))
                    {
                        uvp = uvv;
                        image = true;
                    }
                }
            }
            if (all(uvp >= 0.0f) && all(uvp < 1.0f))
            {
                // 0.6.25: centre history cell first, then the 8 around it (see GiTemporal: foliage)
                const int2 pc = int2(min(uint2(uvp * float2(Size) / float(TraceScale)), ts - 1));
                float3 hL = 0.0f;
                bool found = false;
                [loop] for (uint k = 0; k < 9u && !found; ++k)
                {
                    const uint j = k == 0u ? 4u : (k <= 4u ? k - 1u : k);
                    const uint2 pq = uint2(clamp(pc + int2(int(j % 3u) - 1, int(j / 3u) - 1), int2(0, 0), int2(ts) - 1));
                    const uint4 h = Rad.Load4(GlassDepthIndex + (pq.y * ts.x + pq.x) * 16);
                    const float hd = asfloat(h.z);
                    hL = float3(f16tof32(h.x), f16tof32(h.x >> 16), f16tof32(h.y));
                    // 0.49.4: following the image, the history is elsewhere on the same surface: the plane must match,
                    // not the spot.
                    const float3 hw = PrevSampleWorld(prev, pq, hd), world = PerSceneRows[0].xyz + s.posRel;
                    const bool same = image ? abs(dot(hw - world, n)) < 0.03f + 0.01f * dist : SameSurface(hw, world, n, dist);
                    found = hd > 0.0f && same &&
                            dot(UnpackNormal(h.w), n) > 0.9f && abs(ReflRough(h.y) - rough) < 0.1f && all(isfinite(hL));
                }
                if (found)
                {
                    float3 m1 = 0.0f, m2 = 0.0f;
                    float nn = 0.0f;
                    [unroll] for (int y = -1; y <= 1; ++y)
                    [unroll] for (int x = -1; x <= 1; ++x)
                    {
                        const int2 qq = clamp(int2(q) + int2(x, y), int2(0, 0), int2(ts) - 1);
                        const uint4 c = Rad.Load4((uint(qq.y) * ts.x + uint(qq.x)) * 16);
                        const float cd = asfloat(c.z);
                        if (cd > 0.0f && abs(cd - dist) < 0.05f * dist + 0.1f)
                        {
                            const float3 cL = float3(f16tof32(c.x), f16tof32(c.x >> 16), f16tof32(c.y));
                            m1 += cL;
                            m2 += cL * cL;
                            nn += 1.0f;
                        }
                    }
                    if (nn > 0.0f)
                    {
                        const float3 mean = m1 / nn, sigma = sqrt(max(m2 / nn - mean * mean, 0.0f));
                        // 0.5.147: tighter for mirror-like surfaces (1.5 sigma), which now keep more history (below)
                        // 0.74.2: steady half rate has a quarter of the rays, so its neighbourhood swings more from frame to
                        // frame; a wider clamp stops that dragging the history about.
                        const bool halfSteady = TraceScale == 2 && (SmoothTypes >> 31) != 0u;
                        const float kSig = lerp(1.5f, 2.5f, saturate(rough * 2.5f)) + (halfSteady ? 1.0f : 0.0f);
                        hL = clamp(hL, mean - kSig * sigma, mean + kSig * sigma);
                    }
                    // weight of this frame. 0.5.147: mirror end 0.5 -> 0.25. Polished gold and similar metals (roughness ~0.07)
                    // kept only ~2 frames of history, so per-frame noise (lamp shadow samples at the hit, pixels switching
                    // between the screen's colour and our shading) showed almost raw: "very noisy" gold trim.
                    float a = lerp(0.25f, 0.08f, saturate(rough * 2.5f));
                    // 0.5.149: mixed raw mode: polished surfaces keep no history of ours (RR accumulates them itself).
                    // 0.6.22: half of last frame's (still clamped above), which halves the per-frame noise RR gets; one
                    // frame of lag at most on a mirror while moving.
                    a = lerp(a, 0.5f, rawW);
                    // 0.74.2: steady half rate averages over twice as many frames, polished surfaces included (owner:
                    // still too active). Moving surfaces take the value below as before.
                    if (TraceScale == 2 && (SmoothTypes >> 31) != 0u)
                        a = 0.5f * lerp(0.25f, 0.08f, saturate(rough * 2.5f));
                    // 0.49.4: while moving, 80% history: more than a polished surface keeps at rest (the trace blend is off
                    // then, see ReflScreenMotion), less than a rough one, whose history does not follow the image.
                    a = lerp(a, 0.2f, smoothstep(0.5f, 6.0f, motion));
                    if (isChar)
                        a = max(a, 0.7f);  // 0.55.1: little history on characters (see TraceGlossy)
                    L = lerp(hL, L, a);
                }
            }
        }
    }
    Rad.Store4(GlassMomentIndex + idx, uint4(f32tof16(L.r) | (f32tof16(L.g) << 16), f32tof16(L.b) | (cur.y & 0xFFFF0000u), cur.z,
                                             cur.w | (isChar ? 0x80000000u : 0u)));  // 0.55.1: the mark TraceGlossy reads next frame
}

// ---------------------------------------------------------------- 0.4.0: RT direct lighting from the game's lamps
// The game's tiled lighting no longer draws its local lights (their index ranges are zeroed, see CaptureLocalLights);
// instead, every lamp's direct light is computed here with the game's own falloff and BRDF conventions (Lambert with
// 1/pi, GGX specular, F0 = lerp(0.04, albedo, metal), as in TiledDeferredLight PSO 11809) and ray-traced shadows for the
// strongest few lamps per pixel. Diffuse goes into the indirect-diffuse target (RT0) and specular into the specular
// target (RT1) of GatherIndirect, which the game's composite adds to its own (sun) direct light.
// Pass 1, DlCull: lamp lists per 16x16-pixel tile (Out = tile buffer, 260 B per tile: count + 64 indices).
// Pass 2, DlShade: Out = RT0 copy (read-modify-write), Rad = RT1 copy, GameSpec = tile buffer.
#define DlScale   GlassStrength      // brightness of RT lamp light (1 = the game's)
#define DlTilesX  GlassDepthIndex    // tiles per row
static const uint kDlTile = 16;
#define DL_MAX_PER_TILE 512
static const uint kDlMaxPerTile = DL_MAX_PER_TILE;  // 0.29.3: = kDlMaxCand, every candidate kept (64 and 256 showed dark squares)


// 0.5.40: lamp probe. Every lamp within 8 m of the centre surface (box lights at any distance), as our RT lamp pass sees
// it, for comparing with the game's lighting. Header: 'LAMP', count, pixel light channels, view distance. Then 64 bytes
// per lamp: index | type << 16, flags (row 0.x), channels, k / near offset, pHi, pLo, r4x / r4y, cone end, distance,
// attenuation / N.L, luminance, cos(axis, lamp->surface), noInvSq | gameShadow << 1.
void DumpLamps(uint dl, float3 posRel, float3 n, uint pixelChannels, float viewDist)
{
    uint probeSelf = 0xFFFFFFFEu;  // 0.5.80: same self-object test as the lamp pass
    g_lampPixelOnChar = PixelOnCharacter(posRel);  // 0.62.3: and the same character-part rule
    if (g_lampPixelOnChar)
        g_partSelf = PixelInstance(posRel);
    const float3 f = normalize(PerSceneRows[16].xyz);
    const float3 rr = normalize(PerSceneRows[13].xyz - dot(PerSceneRows[13].xyz, f) * f);
    const float3 uu = cross(rr, f);
    const float3 P = float3(dot(posRel, rr), dot(posRel, uu), dot(posRel, f));
    const float3 N = float3(dot(n, rr), dot(n, uu), dot(n, f));
    uint nL = 0;
    g_dlProbeAll = true;
    [loop] for (uint type = 0; type < 3; ++type)
    {
        const uint b = min(LightCounts.Load(type * 8), 512u), e = min(LightCounts.Load(type * 8 + 4), 512u);
        [loop] for (uint i = b; i < e && nL < 22; ++i)  // 0.5.252: 32 lamps at 96 B (was 40 at 80); 0.6.54: 22 at 144 B
        {
            DlLight l;
            if (!DlLoad(i, l))
                continue;
            const float dist = length(l.pos - P);
            if (dist > 8.0f && type != 1)
                continue;
            float3 L;
            float range;
            const float att = DlAtten(type, l, P, L, range);
            const uint o = dl + 64 + nL * 144;  // 0.5.41: 80 bytes per lamp (+ shadow ray result); 0.5.252: 96 (+ colour)
            Rad.Store4(o, uint4(i | (type << 16), asuint(LightRows[i * 8].x), l.channels, asuint(l.k)));
            Rad.Store4(o + 16, asuint(float4(l.nearOff, l.pHi, l.pLo, l.r4x)));
            Rad.Store4(o + 32, asuint(float4(l.r4y, l.coneEnd, dist, att)));
            const float tailEnd = g_dlTailEnd;  // 0.5.230: the near-lamp stretch (LampTailBlocked), +4 = exists, +8 = blocked
            bool tailBlocked = false;
            g_tailFirstInst = 0xFFFFFFFFu;  // 0.6.46
            if (att > 0.0f && range > 0.1f && tailEnd > range + 0.05f)
            {
                g_tailLampDist = g_dlLampDist < 1.0e8f ? g_dlLampDist : -1.0f;  // 0.6.45: for the lamp-housing test
                tailBlocked = LampTailBlocked(PerSceneRows[0].xyz + posRel + n * (0.03f + viewDist * 0.001f), rr * L.x + uu * L.y + f * L.z,
                                              range, tailEnd);
                g_tailLampDist = -1.0f;
            }
            Rad.Store4(o + 48, asuint(float4(saturate(dot(N, L)), dot(l.colour, float3(0.2126f, 0.7152f, 0.0722f)),
                dot(normalize(P - l.pos), l.axis), (l.noInvSq ? 1.0f : 0.0f) + (l.gameShadow ? 2.0f : 0.0f) + (IsCameraLamp(type, l.pos, l.axis) ? 16.0f : 0.0f) +
                (tailEnd > range + 0.05f ? 4.0f : 0.0f) + (tailBlocked ? 8.0f : 0.0f))));
            // 0.5.41: the shadow ray our RT lamp pass would trace (same origin, direction and length): hit distance (-1 =
            // reached the lamp), the instance and the LOD dword of what blocked it, and the ray length.
            float hitT = -1.0f;
            uint hitInst = 0xFFFFFFFFu, hitBucket = 0;
            if (att > 0.0f && range > 0.1f)
            {
                g_shadowLampDist = g_dlLampDist;  // 0.6.52 (DlAtten was called above for this lamp); 0.6.59: 1e9 = box lamp
                hitT = LampShadowHit(PerSceneRows[0].xyz + posRel + n * (0.03f + viewDist * 0.001f),
                                     rr * L.x + uu * L.y + f * L.z, range, viewDist, n, posRel, probeSelf, hitInst);
                g_shadowLampDist = -1.0f;
                if (hitT >= 0.0f)
                    hitBucket = Lods.Load(hitInst * 80);
                else
                    hitInst = 0xFFFFFFFFu;
            }
            Rad.Store4(o + 64, uint4(asuint(hitT), hitInst, hitBucket, asuint(range)));
            // 0.5.252: the lamp's colour (RGB, as recorded); 0.6.46: .w = the near-lamp stretch's first blocker (instance, 18 bits),
            // its distance from the lamp (5 cm steps, 8 bits) and the housing test (0 not tested, 1 not housing, 2 skipped as housing)
            const uint tailInfo = g_tailFirstInst == 0xFFFFFFFFu ? 0xFFFFFFFFu :
                (g_tailFirstInst & 0x3FFFFu) | (min(uint(max(g_tailFirstFromLamp, 0.0f) * 20.0f), 255u) << 18) | (g_tailFixture << 26);
            Rad.Store4(o + 80, uint4(asuint(l.colour), tailInfo));
            // 0.6.54: fixture test inputs for the shadow-ray blocker and the near-lamp stretch's first blocker
            const float3 lampW = PerSceneRows[0].xyz + posRel + (rr * L.x + uu * L.y + f * L.z) * dist;
            Rad.Store4(o + 96, asuint(hitT >= 0.0f ? FixtureInfo(g_shadowHitXf, lampW) : float4(-1.0f, 0.0f, 0.0f, 0.0f)));
            Rad.Store4(o + 112, asuint(g_tailFirstInst != 0xFFFFFFFFu ? FixtureInfo(g_tailBlockerXf, lampW) : float4(-1.0f, 0.0f, 0.0f, 0.0f)));
            Rad.Store4(o + 128, uint4(hitT >= 0.0f ? g_shadowHitGroup : 0xFFFFFFFFu, 0u, 0u, 0u));
            ++nL;
        }
    }
    g_dlProbeAll = false;
    Rad.Store4(dl, uint4(0x504D414Cu, nL, pixelChannels, asuint(viewDist)));
}

uint DlType(uint i)
{
    // index ranges: [0,1) point, [2,3) box-directional, [4,5) spot (dwords of LightCounts)
    if (i >= LightCounts.Load(16) && i < LightCounts.Load(20)) return 2u;
    if (i >= LightCounts.Load(8) && i < LightCounts.Load(12)) return 1u;
    return 0u;
}

// 0.5.18: each tile keeps two lamp lists, one for its near pixels and one for its far pixels, split at the middle of its
// depth range. A tile across a silhouette (hair or a face against the street) used one box spanning both, ranked its
// lamps for that box and dropped lamps that only mattered for the near surface: squares along hair and profiles.
// Tile record (kDlTileStride bytes): [0] split depth, then the near and the far list (kDlListBytes each: count, entries).
// The CPU sizes the buffer with the same stride (Reflections.cpp, tilesNeed).
static const uint kDlListBytes = 4u + kDlMaxPerTile * 4u;
static const uint kDlTileStride = 4u + 2u * kDlListBytes;  // 4 + 2 x (4 + 512 x 4) = 4108
// 0.49.9 (P47): as many candidates as list entries, so every candidate is written and none needs a score. The ranking
// that was here (strongest first) never ran; bring it back (git history) before making the two numbers differ.
#define DL_MAX_CAND 512
#if DL_MAX_CAND > DL_MAX_PER_TILE
#error lamp candidates over the per-tile limit need ranking
#endif
static const uint kDlMaxCand = DL_MAX_CAND;
groupshared uint  gsDepthMin, gsDepthMax;
groupshared uint  gsBMin[2], gsBMax[2], gsCount[2];
groupshared uint  gsCand[2][kDlMaxCand];

// 0.77.0: the tile lists only tested how far a lamp reaches. A spot gives nothing behind its near offset or outside its
// cone, a box lamp nothing outside its cylinder (DlAtten is exactly 0 there), so such lamps are left out of a tile whose
// whole bounding sphere (mid, R) is in that dark part. Same picture, fewer lamps per pixel. apex / u: camera-relative world.
groupshared uint gsShapeCulled;
bool LampShapeMisses(uint type, DlLight l, float3 apex, float3 u, float3 mid, float R)
{
    if (type == 0u || IsCameraLamp(type, l.pos, l.axis))
        return false;
    const float3 v = mid - apex;
    const float along = dot(v, u);
    if (along + R <= l.nearOff)
        return true;
    const float perp = sqrt(max(dot(v, v) - along * along, 0.0f));
    if (type == 2u)  // cone: nothing where cos(angle) <= r4y (with a positive exponent; 0^0 counts as 1)
        return l.pLo > 0.0f && l.r4y > 0.0f && l.r4y < 1.0f && l.r4y * perp - sqrt(1.0f - l.r4y * l.r4y) * along > R;
    if (l.k > 0.0f && l.pHi > 0.0f && (along - R >= rsqrt(l.k) || along + R <= -rsqrt(l.k)))
        return true;
    return l.pLo > 0.0f && l.r4y > l.r4x && perp - R >= l.r4y;
}

[numthreads(16, 16, 1)]
void DlCull(uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
    if (gi == 0)
    {
        gsDepthMin = 0x7F7FFFFFu;
        gsDepthMax = 0u;
        gsBMin[0] = gsBMin[1] = 0x7F7FFFFFu;
        gsBMax[0] = gsBMax[1] = 0u;
        gsCount[0] = gsCount[1] = 0u;
        gsShapeCulled = 0u;
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 p = gid.xy * kDlTile + gtid.xy;
    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    float depth = 0.0f;
    if (p.x < Size.x && p.y < Size.y)
    {
        const uint2 g = min(uint2((float2(p) + 0.5f) / float2(Size) * float2(gs)), gs - 1);
        depth = GDepth[g];
        if (depth > 0.0f)
        {
            InterlockedMin(gsDepthMin, asuint(depth));  // positive floats order like uints
            InterlockedMax(gsDepthMax, asuint(depth));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    const bool any = gsDepthMax != 0u;
    const float split = any ? 0.5f * (asfloat(gsDepthMin) + asfloat(gsDepthMax)) : 0.0f;
    if (depth > 0.0f)
    {
        const uint b = depth >= split ? 0u : 1u;  // reversed Z: larger = nearer; 0 = near bucket
        InterlockedMin(gsBMin[b], asuint(depth));
        InterlockedMax(gsBMax[b], asuint(depth));
    }
    GroupMemoryBarrierWithGroupSync();

    // Each bucket's box in camera-relative world space from the tile's 4 corners at its nearest and farthest depth.
    float3 bmin[2], bmax[2];
    bool has[2];
    [unroll] for (uint bk = 0; bk < 2; ++bk)
    {
        has[bk] = gsBMax[bk] != 0u;
        bmin[bk] = 1e30f;
        bmax[bk] = -1e30f;
        if (has[bk])
        {
            const float dn = asfloat(gsBMax[bk]), df = asfloat(gsBMin[bk]);
            [unroll] for (uint c = 0; c < 8; ++c)
            {
                const float2 px = float2(gid.xy * kDlTile + uint2((c & 1u) ? kDlTile : 0u, (c & 2u) ? kDlTile : 0u));
                const float2 uv = px / float2(Size);
                const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
                const float dd = (c & 4u) ? df : dn;
                const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(dd) * PerSceneRows[15] + PerSceneRows[16];
                const float3 w = h.xyz / h.w;
                bmin[bk] = min(bmin[bk], w);
                bmax[bk] = max(bmax[bk], w);
            }
        }
    }
    const float3 f = normalize(PerSceneRows[16].xyz);
    const float3 rr = normalize(PerSceneRows[13].xyz - dot(PerSceneRows[13].xyz, f) * f);
    const float3 uu = cross(rr, f);
    if (any && (Flags & 16u))
    {
        [loop] for (uint type = 0; type < 3; ++type)
        {
            const uint b = min(LightCounts.Load(type * 8), 512u), e = min(LightCounts.Load(type * 8 + 4), 512u);
            [loop] for (uint i = b + gi; i < e; i += 256)
            {
                DlLight l;
                if (!DlLoad(i, l))
                    continue;
                const float3 c = rr * l.pos.x + uu * l.pos.y + f * l.pos.z;  // camera-relative world
                [unroll] for (uint bk = 0; bk < 2; ++bk)
                {
                    if (!has[bk])
                        continue;
                    bool hit = true;
                    if (type != 1 && l.k > 0.0f)
                    {
                        const float radius = rsqrt(l.k) * 1.05f;  // falloff reaches 0 at k d^2 = 1
                        const float3 q = clamp(c, bmin[bk], bmax[bk]);
                        const float d2 = dot(q - c, q - c);
                        hit = d2 <= radius * radius;
                    }
                    if (hit && Mode == 1u &&  // 0.77.0
                        LampShapeMisses(type, l, c, rr * l.axis.x + uu * l.axis.y + f * l.axis.z, 0.5f * (bmin[bk] + bmax[bk]),
                                        0.505f * length(bmax[bk] - bmin[bk]) + 0.02f))
                    {
                        hit = false;
                        InterlockedAdd(gsShapeCulled, 1u);
                    }
                    if (hit)
                    {
                        uint slot;
                        InterlockedAdd(gsCount[bk], 1u, slot);
                        if (slot < kDlMaxCand)
                            gsCand[bk][slot] = i;
                    }
                }
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    const uint tile = gid.y * DlTilesX + gid.x;
    const uint base = tile * kDlTileStride;
    if (gi == 0)
        Out.Store(base, asuint(split));
    if (gi == 0)  // 0.77.0: running totals after the tiles (listed, left out by shape), read back now and then
    {
        const uint statsAt = DlTilesX * ((Size.y + kDlTile - 1u) / kDlTile) * kDlTileStride;
        Out.InterlockedAdd(statsAt, gsCount[0] + gsCount[1]);
        Out.InterlockedAdd(statsAt + 4u, gsShapeCulled);
    }
    [unroll] for (uint bk = 0; bk < 2; ++bk)
    {
        const uint nAll = min(gsCount[bk], kDlMaxCand);
        const uint n = nAll;
        const uint lb = base + 4 + bk * kDlListBytes;
        if (gi == 0)
            Out.Store(lb, n | (((Flags >> 16) & 3u) == 3u && gsCount[bk] > kDlMaxPerTile ? 0x10000u : 0u));  // 0.29.0
        [loop] for (uint c = gi; c < nAll; c += 256)
            Out.Store(lb + 4 + c * 4, gsCand[bk][c]);
    }
}

// 0.5.286 (0.6.0 step 1): one sampled shadow ray for the lamps outside the top list. Every lamp the game shadows that ends
// up unshadowed (too weak for the top list, or pushed out of it) is a candidate; one is picked in proportion to what it
// adds (weighted reservoir sampling), traced, and its blocked share is taken back out, scaled by 1 / its pick chance.
// On average that is the same as tracing all of them, so lamps behind walls stop leaking; Ray Reconstruction
// averages the noise.
struct LampPick
{
    float3 d, s, L;
    float  w, range, tail, rad, dist, camD;
    uint   idx;
};

// 0.5.287: temporal reuse. Each pixel keeps last frame's pick in a reservoir (8 B, two planes in the lamp pass's RT1 copy
// after the image, swapped every frame; each plane starts with that frame's camera rows 0 and 5..8):
//   x = lamp index (bits 0..11) | M, frames it stands for (12..15; 0 = empty) | lamp position hash (16..31)
//   y = half W, its weight (0 = it wasn't blocked: no correction) | half view distance (the surface check)
// Last frame's pick joins this frame's candidates (if it is one here again), so lamps found blocked keep being tested.
static const uint kLampResMaxM = 6u;

// 0.50.0 (P49): the type is part of it, and the grid is shifted off round numbers: level lamps sit on round positions,
// where the last bit of precision moved them between two cells as the camera moved and dropped their history.
// (Flags bit 31 = as before, benchmark test step.)
uint DlLampHash(float3 pos, uint type, float3 rr, float3 uu, float3 f)  // a lamp's identity: its world position, 0.5 m cells
{
    const bool old = (Flags & (1u << 31)) != 0u;
    const float3 w = PerSceneRows[0].xyz + rr * pos.x + uu * pos.y + f * pos.z;
    const int3 q = int3(floor(w * 2.0f + (old ? 0.0f : 0.37f)));
    return GiHash(asuint(q.x) * 73856093u ^ asuint(q.y) * 19349663u ^ asuint(q.z) * 83492791u ^ (old ? 0u : type * 2654435761u)) & 0xFFFFu;
}
static const uint kLampHist = 3u;  // last frame's own pick and two neighbours (0.50.0's two farther ones cost time, 0.50.1)

void LampPickFeed(inout LampPick r, inout float wsum, LampPick c, uint2 p, uint idx)
{
    if (!(c.w > 0.0f))
        return;
    wsum += c.w;
    const uint h = GiHash(p.x ^ (p.y << 16) ^ GiHash(Frame * 9781u + idx * 6271u + 0x9E37u));
    if (float(h >> 8) * (1.0f / 16777216.0f) * wsum < c.w)
        r = c;
}

// 0.6.11: one emitter for this pixel (see EmitterUpdate): weighted pick among 8 random list entries, then a random point
// on a random triangle of it. E = its irradiance at the pixel (unshadowed), already divided by the pick's chance.
// 0.6.88: the list is sorted by what each can light around the camera, so its head holds the signs and screens next to
// the player. Those kEmHead are now always candidates; the rest are sampled at random as before (weight x their share).
// Before, with 128 listed, a sign next to you was a candidate on only ~25% of pixels and its spill onto the nearby wall
// came out as sparse dots that the denoiser smoothed away (weak coloured spill, P20).
static const uint kEmHead = 8u;
static const uint kEmTris = 4u;  // 0.49.13: see EmPick
static const float kEmFaint = 0.1f;  // 0.25.4: see DlShade
// 0.37.3: the most one screen / sign sample may add to a pixel (exposed luminance): kEmClampOfHave x what the pixel
// already has, but at least kEmClampFloor. A bright emitter that is blocked inflates the pick's weight, and the rare
// visible pick came out many times too bright: white dots all over the Lodge (soak 20.51.07: gone with screen lights off,
// worse at x4).
static const float kEmClampOfHave = 0.5f;
static const float kEmClampFloor = 0.15f;
// 0.28.1: DlShade (EmPick's only caller) copies the list into group memory once per 8x8 group; the candidate loop reads
// that copy. Same picture, about 0.3 ms less on a sign-lit street (benchmark 2026-12-10 21.08).
groupshared float4 gsEm[256u * 2u];
bool EmPick(uint2 p, float3 Pw, float3 n, out float3 E, out float3 X)
{
    E = 0.0f;
    X = 0.0f;
    const uint count = min(GiCache.Load(kEmList), kEmMax);
    if (count == 0u)
        return false;
    // 0.6.12: 8 -> 16 random candidates; 0.6.86: 32 for a list of 128. 0.6.88: the head always, plus 12 / 24 random from the rest.
    const uint H = min(count, kEmHead), nTail = count - H;
    const uint Mt = min(nTail, count > 64u ? 24u : 12u);
    const uint M = H + Mt;
    const float tailW = Mt > 0u ? float(nTail) / float(Mt) : 0.0f;
    float wsum = 0.0f, pSel = 0.0f;
    uint sel = 0xFFFFFFFFu;
    float3 LeSel = 0.0f;
    [loop] for (uint m = 0; m < M; ++m)
    {
        const uint h = GiHash(p.x * 73u ^ (p.y << 13) ^ GiHash(Frame * 7919u + m * 131u + 0xE11u));
        const uint j = m < H ? m : H + (h >> 8) % nTail;
        const float4 geo = gsEm[j * 2u];
        const float3 Le = gsEm[j * 2u + 1u].xyz;
        const float3 v = geo.xyz - Pw;
        const float d2 = dot(v, v), dist = max(sqrt(d2), 1e-3f);
        const float cosr = saturate(dot(n, v / dist) + geo.w / dist);  // part of a big emitter may be above the horizon
        const float pHat = dot(Le, float3(0.3f, 0.59f, 0.11f)) * cosr * min(geo.w * geo.w / max(d2, 1e-4f), 4.0f);
        if (!(pHat > 0.0f))
            continue;
        const float w = pHat * (m < H ? 1.0f : tailW);  // 0.6.88: each head entry counts once; a random one stands for its share
        wsum += w;
        const float u = float(GiHash(h ^ 0x5BD1E995u) >> 8) * (1.0f / 16777216.0f);
        if (u * wsum < w)
        {
            sel = j;
            pSel = pHat;
            LeSel = Le;
        }
    }
    if (sel == 0xFFFFFFFFu || MaterialCount == 0u)  // 0.48.15: the sign triangle below is a game buffer read
        return false;
    const uint inst = GiCache.Load(kEmList + 16u + sel * 32u + 28u);
    const uint meshB = RecordMesh(inst) * 52u;
    const uint triCount = Meshes.Load(meshB + 32u) / 3u;
    const uint posHandle = Meshes.Load(meshB);
    if (triCount == 0u || (posHandle & 0x3FFFu) < 8u)
        return false;
    const uint h2 = GiHash(p.x * 1597u ^ (p.y << 11) ^ GiHash(Frame * 3571u + 0xA5u));
    ByteAddressBuffer vb = ResourceDescriptorHeap[NonUniformResourceIndex(kBindlessBase + (posHandle & 0x3FFFu))];
    const uint vbase = (posHandle >> 6) & 0xFFFF00u;
    // 0.49.13 (R3, P51): kEmTris random triangles, one of them picked by its area, and the sign's area estimated from
    // all of them. One triangle picked evenly (up to 0.49.12; Flags bit 30, benchmark step) made a model with a few big
    // and many small triangles lose light to the cap below: 41% on a test panel, 2% with 4.
    const uint tries = (Flags & (1u << 30)) != 0u ? 1u : kEmTris;
    float areaSum = 0.0f;
    float3 p0 = 0.0f, p1 = 0.0f, p2 = 0.0f;
    [loop] for (uint k = 0; k < tries; ++k)
    {
        const uint hk = k == 0u ? h2 : GiHash(h2 ^ (k * 0x9E3779B9u));
        const uint3 ix = TriangleIndices(meshB, hk % triCount);
        const float3 a0 = LoadPosition(vb, vbase, ix.x), a1 = LoadPosition(vb, vbase, ix.y), a2 = LoadPosition(vb, vbase, ix.z);
        const float a = length(cross(a1 - a0, a2 - a0));
        if (!(a > 0.0f))
            continue;
        areaSum += a;
        if (float(GiHash(hk ^ 0x2C1B3C6Du) >> 8) * (1.0f / 16777216.0f) * areaSum < a)
        {
            p0 = a0;
            p1 = a1;
            p2 = a2;
        }
    }
    if (!(areaSum > 0.0f))
        return false;
    // the instance's transform, as BuildInstances builds it (raw int16 positions x scale x mesh scale)
    const float4 q = normalize(asfloat(Instances.Load4(inst * 96u + 16u)));
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    const float3 r0 = float3(1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w));
    const float3 r1 = float3(2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w));
    const float3 r2 = float3(2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y));
    const float sc = asfloat(Instances.Load(inst * 96u + 44u)) * asfloat(Meshes.Load(meshB + 48u)) *
                     (((posHandle >> 30) & 1u) ? 2.0f : 1.0f);
    const float3 t = asfloat(Instances.Load3(inst * 96u + 32u));
    const uint h3 = tries == 1u ? h2 : GiHash(h2 ^ 0x7F4A7C15u);  // 0.49.13: the point's place must not follow the pick
    const float u1 = float(h3 >> 16) * (1.0f / 65536.0f), u2 = float(GiHash(h3) >> 16) * (1.0f / 65536.0f);
    const float su = sqrt(u1), b0 = 1.0f - su, b1 = u2 * su;
    const float3 pr = p0 * b0 + p1 * b1 + p2 * (1.0f - b0 - b1);
    X = float3(dot(r0, pr), dot(r1, pr), dot(r2, pr)) * sc + t;
    const float3 d1 = (p1 - p0) * sc, d2v = (p2 - p0) * sc;
    const float3 e1 = float3(dot(r0, d1), dot(r1, d1), dot(r2, d1)), e2 = float3(dot(r0, d2v), dot(r1, d2v), dot(r2, d2v));
    const float3 cr = cross(e1, e2);
    const float area2 = length(cr);
    if (!(area2 > 0.0f))
        return false;
    const float3 L = X - Pw;
    const float dd = dot(L, L);
    const float3 Ld = L * rsqrt(max(dd, 1e-8f));
    const float cosr = dot(n, Ld);
    if (!(cosr > 0.0f))
        return false;
    const float cose = abs(dot(cr / area2, Ld));
    // 0.6.12: cap the geometry (a near point can spike) at a full hemisphere of it (pi), THEN divide by the pick's chance.
    // 0.6.11 capped after, which threw away the weight of the few pixels that picked a near screen: almost no light.
    const float meanArea2 = areaSum / float(tries) * sc * sc;  // 0.49.13: (one try: area2 itself, as before)
    const float G = min(cose * cosr * 0.5f * meanArea2 * float(triCount) / max(dd, 0.01f), kPi);
    E = LeSel * G * (wsum / pSel);  // 0.6.88: the weights already carry the sampling share (was wsum / (M x pSel) with w = pHat x count)
    if (!all(isfinite(E)))
        E = 0.0f;  // 0.25.4: the caller tests E
    return any(E > 0.0f);
}

// 0.49.11 (P48): how many lamps the arrays hold with their own shadow rays. The slot after them is the sampled lamp.
// Built twice: 8 (every preset) and 4 (used while the preset asks for 4 or fewer: less per-thread memory).
#ifndef DL_EXACT
#define DL_EXACT 8
#endif
#define DL_SLOTS (DL_EXACT + 1)

// 0.95.0 (P83): hair (types 1 / 8) lit as the game's lamp shader lights it (RT_FINDINGS "Hair in the game's lamp shader"):
// a Marschner / Karis strand model, read from the DXIL. T = the strand direction, V and L unit vectors, all in one space.
// Settings per hair type: the game's table (stride 44). Lobes R (surface), TT (through) and TRT (inside and back).
struct HairRec
{
    float scaleR, backR, scaleTT, rough;
    float4 other;
    float backStrength, backStart, last;
};
float HairSchlick(float c) { const float x = 1.0f - c; return 0.0465f + 0.9535f * x * x * x * x * x; }
float HairGauss(float x, float B) { const float u = x / B; return exp(-0.5f * u * u) * 0.39894f / B; }
float3 HairSpec(HairRec h, float3 C, float3 T, float3 V, float3 L)
{
    const float sinL = clamp(dot(T, L), -1.0f, 1.0f), sinV = clamp(dot(T, V), -1.0f, 1.0f);
    const float3 Lp = L - sinL * T, Vp = V - sinV * T;
    const float cosPhi = dot(Lp, Vp) / sqrt(dot(Lp, Lp) * dot(Vp, Vp) + 1e-4f);
    const float cosHalfPhi = sqrt(saturate(0.5f + 0.5f * cosPhi));
    const float cosD = max(cos(0.5f * (acos(sinV) - acos(sinL))), 1e-3f);
    const float a = 1.0f / (1.19f / cosD + 0.36f * cosD);
    const float r = clamp(h.rough, 1.0f / 255.0f, 1.0f), r2 = r * r;
    // R
    const float shift = 0.1399f * (cosHalfPhi * 0.99755f * sqrt(saturate(1.0f - sinV * sinV)) - 0.0699f * sinV);
    const float Fr = HairSchlick(sqrt(saturate(0.5f + 0.5f * dot(V, L))));
    const float R = h.scaleR * 0.25f * cosHalfPhi * HairGauss(sinL + sinV + shift, max(1.4142f * r2 * cosHalfPhi, 1e-4f)) * Fr *
        lerp(1.0f, h.backR, saturate(-dot(V, L)));
    // TT
    const float hh = cosHalfPhi * (1.0f + a * (0.6f - 0.8f * cosPhi));
    const float Ftt = HairSchlick(cosD * sqrt(saturate(1.0f - hh * hh)));
    const float3 Ttt = pow(max(C, 1e-5f), sqrt(saturate(1.0f - a * a * hh * hh)) / (2.0f * cosD));
    const float3 TT = HairGauss(sinL + sinV - 0.035f, max(0.5f * r2, 1e-4f)) * h.scaleTT * Ttt * exp(-3.65f * cosPhi - 3.98f) *
        (1.0f - Ftt) * (1.0f - Ftt);
    // TRT
    const float Ft = HairSchlick(cosD * 0.5f);
    const float3 TRT = HairGauss(sinL + sinV - 0.14f, max(2.0f * r2, 1e-4f)) * (1.0f - Ft) * (1.0f - Ft) * Ft * h.scaleR *
        pow(max(C, 1e-5f), 0.8f / cosD) * exp(17.0f * cosPhi - 16.78f);
    return max(R + TT + TRT, 0.0f);
}

[numthreads(8, 8, 1)]
#define DlScreenStrength ProbeAmbient  // 0.6.151: how bright screens and signs light (no probe in the lamp pass)
#define DlLampRadius SunIntensity  // 0.5.79: lamp size for soft shadows, metres (the lamp pass has no sun term)
#define DlAlphaRadius Ambient     // 0.5.234: the same for alpha-tested blockers (fRTLampGrateSoftness; no ambient term here)
#define DlSkinShare GlassMinCoverage  // 0.106.2: share of the lamp light that skin gets (fRTSkinSoftness; SkinMerge scales the diffuse half)
#define DlSkinColour (float(GlassMomentIndex) * 0.01f)  // 0.107.0: richer skin colour (fRTSkinColor), 0 = as the game's
#define DlSkinDeepen GlassRoughScale  // 0.106.2: the game's own setting: how much deeper skin's colour gets in creases (0 = not read)
void DlShade(uint3 tid : SV_DispatchThreadID, uint gIndex : SV_GroupIndex)
{
    if (Flags & (1u << 18))  // 0.28.1: before any early return (every thread must reach the barrier)
    {
        const uint live = min(GiCache.Load(kEmList), kEmMax);  // 0.48.15 (P46): only the entries EmPick can reach
        [loop] for (uint i = gIndex; i < live; i += 64u)
        {
            gsEm[i * 2u] = asfloat(GiCache.Load4(kEmList + 16u + i * 32u));
            gsEm[i * 2u + 1u] = asfloat(GiCache.Load4(kEmList + 32u + i * 32u));
        }
        GroupMemoryBarrierWithGroupSync();
    }
    const uint2 p = tid.xy;
    if (p.x >= Size.x || p.y >= Size.y || !(Flags & 16u))
        return;
    g_termFix = !(Flags & (1u << 19));  // 0.6.5
    // 0.5.287: the reservoir planes (see kLampResMaxM)
    const bool resOn = (LocalShadowMax & 0x2000u) != 0u;
    const uint resBase = PitchBytes * Size.y;
    const uint resPlane = 256u + Size.x * Size.y * 8u;  // 0.5.289: 256 B of camera rows (+ rows 13..16)
    const uint resW = resBase + (Frame & 1u) * resPlane, resR = resBase + ((Frame & 1u) ^ 1u) * resPlane;
    const uint resPix = 256u + (p.y * Size.x + p.x) * 8u;
    if (resOn && all(p == uint2(0, 0)))
    {
        Rad.Store4(resW, asuint(PerSceneRows[0]));
        [unroll] for (uint r9 = 0; r9 < 4; ++r9)
        {
            Rad.Store4(resW + 16u + r9 * 16u, asuint(PerSceneRows[5 + r9]));
            Rad.Store4(resW + 80u + r9 * 16u, asuint(PerSceneRows[13 + r9]));  // 0.5.289: for the neighbours' positions
        }
    }
    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    const float2 uv = (float2(p) + 0.5f) / float2(Size);
    const uint2 g = min(uint2(uv * float2(gs)), gs - 1);
    const float depth = GDepth[g];
    if (depth <= 0.0f)
    {
        if (resOn) Rad.Store2(resW + resPix, uint2(0u, 0u));  // sky: no reservoir
        return;
    }
    const float3 n = DecodeNormalWorld(GNormal[g].xy);
    float rough, metal;
    GameRoughMetal(g, rough, metal);  // 0.5.108: skin/hair from the fallback
    rough = clamp(rough, 0.03f, 1.0f);
    const float3 albedo = GAlbedo[g].rgb;
    // 0.106.2: skin's colour is deeper in creases (its baked AO), as in the game's lamp shader (RT_FINDINGS "Skin and eyes")
    const bool skin = (GType[g] & 15u) == 3u && !(Flags & (1u << 10));
    const float3 diffuseColour = (skin && DlSkinDeepen > 0.0f ? pow(max(albedo, 1e-5f), 1.0f + DlSkinDeepen * (1.0f - saturate(GMat[g].x))) : albedo) * (1.0f - metal);
    // 0.5.252: tinted again (0.5.251 made it untinted for a red desk panel, but that panel's albedo is grey: not the cause).
    // 0.54.0: skin (material type 3) as the game's lamp shader lights it (RT_FINDINGS "Skin and eyes"): reflectance 0.028 and
    // two highlights, their roughness scaled by the two halves of the albedo's alpha (each 0..15 -> 0..2). Flags bit 10 = off.
    const float3 f0 = lerp(skin ? 0.028f.xxx : 0.04f.xxx, albedo, metal);
    const uint skinPacked = uint(saturate(GAlbedo[g].a) * 255.0f + 0.5f);
    const float skinR1 = clamp(float(skinPacked >> 4) * (2.0f / 15.0f) * rough, 0.03f, 1.0f);
    const float skinR2 = clamp(float(skinPacked & 15u) * (2.0f / 15.0f) * rough, 0.03f, 1.0f);
    const float skinA1 = skinR1 * skinR1 * skinR1 * skinR1, skinA2 = skinR2 * skinR2 * skinR2 * skinR2;
    const uint pixelChannels = (GType[g] >> 4) & 15u;  // 0.4.4: which light channels light this pixel (as the game does)
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(depth) * PerSceneRows[15] + PerSceneRows[16];
    const float3 posRel = h.xyz / h.w;
    const float viewDist = length(posRel);
    const float3 f = normalize(PerSceneRows[16].xyz);
    const float3 rr = normalize(PerSceneRows[13].xyz - dot(PerSceneRows[13].xyz, f) * f);
    const float3 uu = cross(rr, f);
    const float3 P = float3(dot(posRel, rr), dot(posRel, uu), dot(posRel, f));
    const float3 N = float3(dot(n, rr), dot(n, uu), dot(n, f));
    const float3 V = -normalize(P);
    const float ndv = max(dot(N, V), 1e-4f);
    const float a = rough * rough, a2 = a * a;
    // 0.95.0 (P83): MinWeight = heap index + 1 of the game's 4th G-buffer (hair: strand direction; leaves: light through),
    // 0 = not available; the hair table is 8 on. 0.98.0: was FadeStart, which also carries the character shadow test mode.
    const uint drawnType = GType[g] & 15u;
    const bool fourthOn = MinWeight > 0.5f;
    const uint fourthAt = uint(max(MinWeight - 1.0f, 0.0f) + 0.5f);
    const uint surfTest = uint(BlurPx + 0.5f);  // 0.98.0: bits 8 = cloth and leaf lighting, 16 = mark the types, 32 = no hair,
                                                // 64 = characters shadow themselves from close up (0.99.0),
                                                // 128 = less bounce light on their shadowed side (0.99.1), 256 = show where,
                                                // 512 = count for the [chardark] log (0.100.0)
    // 0.100.0: 64 and 128 are on by default (bRTCharacterCloseShadows, bRTCharacterShadowSide)
    // 0.99.1 (P87, test): the strongest lamps at a character pixel, whichever way it faces: whether its own body shades it from
    // them decides how much of the bounce light it keeps (below). 0.99.2: four, strongest first (was two).
    // 0.99.3: skin, face, eyes and hair by their surface type too: the person may have no copy in the RT scene (too many people
    // near, or taken for the player's own body), and then nothing happened (owner). Such a spot is only shaded by its facing.
    // 0.100.0: asked once, for everything below (0.5.246: which lamp shadow rays skip characters)
    const bool onCopy = PixelOnCharacter(posRel);
    const bool sideCopy = (surfTest & 128u) != 0u && onCopy;
    const bool sideOn = sideCopy || ((surfTest & 128u) != 0u && (drawnType == 1u || drawnType == 3u || drawnType == 4u || drawnType == 8u));
    float sideE[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, sideRange[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float sideDist[4] = { 0.0f, 0.0f, 0.0f, 0.0f }, sideLit[4] = { -1.0f, -1.0f, -1.0f, -1.0f };  // -1 = no shadow result
    float3 sideL[4] = { float3(0, 0, 1), float3(0, 0, 1), float3(0, 0, 1), float3(0, 0, 1) };
    uint sideIdx[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
    const bool hairOn = fourthOn && (surfTest & 32u) == 0u && (drawnType == 1u || drawnType == 8u);
    // 0.105.1: hair in a frame without the strand picture: the same wrapped diffuse, no highlights. The plain surface highlight that was
    // used then flashed.
    const bool hairBare = !fourthOn && (surfTest & 32u) == 0u && (drawnType == 1u || drawnType == 8u);
    // 0.98.0 (test): two more branches of the game's lamp shader. Type 5 (likely cloth): a wrapped diffuse, its two settings in
    // the albedo's alpha. Type 2 (leaves; also glass): light from behind shines through, strength .w and evenness .z.
    const bool clothOn = drawnType == 5u && (surfTest & 8u) != 0u;
    const bool leafOn = drawnType == 2u && (surfTest & 8u) != 0u && fourthOn;
    float2 leafZW = 0.0f;
    if (leafOn)
    {
        Texture2D<float4> fourth = ResourceDescriptorHeap[NonUniformResourceIndex(fourthAt)];
        leafZW = fourth[g].zw;
    }
    // 0.115.0 (P93): the game's light through skin (RT_FINDINGS "Skin and eyes"): red where skin turns away from a lamp and is
    // shadowed, by the thickness map in the 4th G-buffer .w. Only lamps the game shadows. Flags: surfTest bit 19.
    float skinThick = 0.0f;
    if (skin && fourthOn && (surfTest & 524288u) != 0u)
    {
        Texture2D<float4> fourthSkin = ResourceDescriptorHeap[NonUniformResourceIndex(fourthAt)];
        skinThick = saturate(fourthSkin[g].w);
    }
    float3 topT[DL_SLOTS];
    [unroll] for (uint z8 = 0; z8 < DL_SLOTS; ++z8) topT[z8] = 0.0f;
    bool glowed = false;
    HairRec hairRec = (HairRec)0;
    float3 hairT = float3(0.0f, 1.0f, 0.0f);
    float hairAo = 0.0f;
    if (hairOn)
    {
        const uint strandAt = fourthAt;
        Texture2D<float4> strandTex = ResourceDescriptorHeap[NonUniformResourceIndex(strandAt)];
        StructuredBuffer<HairRec> hairTable = ResourceDescriptorHeap[NonUniformResourceIndex(strandAt + 8u)];
        hairRec = hairTable[uint(saturate(GMatIdx[g].z) * 255.0f + 0.5f)];
        const float3 tw = DecodeNormalWorld(strandTex[g].xy);
        hairT = float3(dot(tw, rr), dot(tw, uu), dot(tw, f));
        hairAo = saturate(2.0f * GMat[g].x * (0.5f + 0.5f * saturate(GMat[g].y)));
    }

    // Strongest few lamps get a shadow ray; the rest are added unshadowed.
    const uint shadowMax = min(LocalShadowMax & 0xFFu, (uint)DL_EXACT);  // 0.4.8: up to 8 (Ultra)
    // 0.5.286: slot 8 = the sampled lamp (LocalShadowMax bit 13)
    const bool sampleOthers = (LocalShadowMax & 0x2000u) != 0u && shadowMax > 0u;
    LampPick pick = (LampPick)0;
    float pickWsum = 0.0f;
    float3 topD[DL_SLOTS], topS[DL_SLOTS], topL[DL_SLOTS];
    float topW[DL_SLOTS], topRange[DL_SLOTS], topTail[DL_SLOTS], topRad[DL_SLOTS];  // 0.5.229: + tail end (LampTailBlocked); 0.5.250: + soft-shadow radius
    uint topIdx[DL_SLOTS];  // 0.5.278: lamp index, its real distance and its distance from the camera (character-shadow log)
    float topDist[DL_SLOTS], topCamD[DL_SLOTS];
    [unroll] for (uint z4 = 0; z4 < DL_SLOTS; ++z4) { topIdx[z4] = 0xFFFFFFFFu; topDist[z4] = -1.0f; topCamD[z4] = 1.0e9f; }
    uint flashlightSlot = 0xFFu;  // 0.5.286: none (was 8: slot 8 is the sampled lamp now)
    float3 flashS = 0.0f;  // 0.6.57: the flashlight's share of the highlights
    const bool centre = all(p == Size / 2);
    const uint shadowDebug = PitchBytes * Size.y + 480;
    if (centre)
        Out.Store4(shadowDebug, uint4(0x46534844u, 0u, 0xFFFFFFFFu, asuint(-1.0f)));
    [unroll] for (uint z = 0; z < DL_SLOTS; ++z) { topD[z] = 0; topS[z] = 0; topL[z] = 0; topW[z] = 0; topRange[z] = 0; topTail[z] = 0; topRad[z] = 0; }
    float3 sumD = 0.0f, sumS = 0.0f;
    // 0.6.73 (P18): the strongest lamp the game leaves unshadowed (a fill lamp), for a plants-only shadow ray below.
    float3 fillD = 0.0f, fillS = 0.0f, fillL = 0.0f;
    float fillW = 0.0f, fillRange = 0.0f, fillDist = -1.0f;
    uint fillIdx = 0xFFFFu;
    const uint tile = (p.y / kDlTile) * DlTilesX + (p.x / kDlTile);
    // 0.5.18: the near or far list of this tile, by this pixel's depth against the tile's split (same test as DlCull)
    const uint tileBase = tile * kDlTileStride;
    const uint lb = tileBase + 4 + (depth >= asfloat(GameSpec.Load(tileBase)) ? 0u : kDlListBytes);
    const uint count = min(GameSpec.Load(lb), kDlMaxPerTile);
    const uint testView = (Flags >> 16) & 3u;  // 0.29.0
    // 0.74.0: the benchmark's lamp tests (ReflectionSettings::lampCut, in BlurPx): 1 = no second soft-shadow ray,
    // 2 = no grate ray, 4 = no lamp shadow rays at all.
    const uint lampCut = uint(BlurPx + 0.5f);
    g_dlNoShadow = testView == 1u || (lampCut & 4u) != 0u;
    const bool overTile = testView == 3u && GameSpec.Load(lb) > 0xFFFFu;
    uint nDbg = 0;  // 0.5.258
    // 0.5.287: last frame's pick at this surface: reproject, check the surface's distance, read its reservoir.
    // 0.5.289: entries 1 and 2 = two random neighbours of it within ~1% of the screen height (spatial reuse), kept if they
    // lie on this pixel's surface (same plane, close by).
    uint hIdx[kLampHist], hHash[kLampHist], hM[kLampHist], hWas[kLampHist], hHits[kLampHist];
    float hW[kLampHist];
    bool hSeen[kLampHist];  // its lamp is in this frame's list (position matches)
    bool hExact[kLampHist];  // 0.50.0 (P49): found at the index it was stored with
    LampPick hPick[kLampHist];
    [unroll] for (uint z5 = 0; z5 < kLampHist; ++z5)
    {
        hIdx[z5] = 0xFFFFFFFFu; hHash[z5] = 0u; hM[z5] = 0u; hW[z5] = 0.0f; hSeen[z5] = false; hPick[z5] = (LampPick)0; hWas[z5] = 0xFFFFFFFFu; hHits[z5] = 0u; hExact[z5] = false;
    }
    const bool resDbg = (Flags & 1u) != 0u && ((p.x + p.y * 3u + Frame) & 15u) == 0u;  // 0.48.15: verbose log only  // counters on 1 pixel in 16 (+448: pixels, found, merged, dropped, unblocked, new index, neighbours, neighbours merged)
    const uint resCd = PitchBytes * Size.y + 512 + 448;
    if (sampleOthers && (LocalShadowMax & 0x4000u))
    {
        const float3 prevCam = asfloat(Rad.Load3(resR));
        const float3 world = posRel + PerSceneRows[0].xyz;
        const float3 pr = world - prevCam;
        const float4 clip = pr.x * asfloat(Rad.Load4(resR + 16u)) + pr.y * asfloat(Rad.Load4(resR + 32u)) +
                            pr.z * asfloat(Rad.Load4(resR + 48u)) + asfloat(Rad.Load4(resR + 64u));
        if (clip.w > 1e-4f)
        {
            const float2 uvp = float2(clip.x / clip.w * 0.5f + 0.5f, 0.5f - clip.y / clip.w * 0.5f);
            if (all(uvp >= 0.0f) && all(uvp < 1.0f))
            {
                const uint2 pq = min(uint2(uvp * float2(Size)), Size - 1);
                const uint2 hr = Rad.Load2(resR + 256u + (pq.y * Size.x + pq.x) * 8u);
                const float hDist = f16tof32(hr.y >> 16), want = length(pr);
                if (((hr.x >> 12) & 15u) != 0u && abs(hDist - want) < 0.05f * want + 0.1f)
                {
                    hM[0] = (hr.x >> 12) & 15u;
                    hIdx[0] = hr.x & 0xFFFu;
                    hHash[0] = hr.x >> 16;
                    hW[0] = f16tof32(hr.y & 0xFFFFu);
                }
                if (LocalShadowMax & 0x8000u)  // 0.5.289: spatial
                {
                    const float radius = max(float(Size.y) / 90.0f, 4.0f);
                    const float tol = 0.5f + 0.05f * viewDist;
                    [unroll] for (uint k = 1; k < kLampHist; ++k)
                    {
                        const uint hs = GiHash(p.x * 92821u ^ (p.y << 15) ^ GiHash(Frame * 6151u + k * 977u));
                        const float ang = float(hs & 0xFFFFu) * (6.2831853f / 65536.0f);
                        const float rad = radius * sqrt(max(float(hs >> 16) * (1.0f / 65536.0f), 0.06f));
                        const int2 qq = int2(pq) + int2(round(float2(cos(ang), sin(ang)) * rad));
                        if (any(qq < 0) || any(qq >= int2(Size)))
                            continue;
                        const uint2 nr = Rad.Load2(resR + 256u + (uint(qq.y) * Size.x + uint(qq.x)) * 8u);
                        if (((nr.x >> 12) & 15u) == 0u)
                            continue;
                        const float2 nuv = (float2(qq) + 0.5f) / float2(Size);
                        const float2 nndc = float2(nuv.x * 2.0f - 1.0f, 1.0f - nuv.y * 2.0f);
                        const float4 nh = nndc.x * asfloat(Rad.Load4(resR + 80u)) + nndc.y * asfloat(Rad.Load4(resR + 96u)) +
                                          asfloat(Rad.Load4(resR + 112u)) + asfloat(Rad.Load4(resR + 128u));  // depth 1 = near plane
                        const float3 dw = prevCam + normalize(nh.xyz / nh.w) * f16tof32(nr.y >> 16) - world;
                        if (abs(dot(dw, n)) < 0.03f + 0.01f * viewDist && dot(dw, dw) < tol * tol)
                        {
                            hM[k] = (nr.x >> 12) & 15u;
                            hIdx[k] = nr.x & 0xFFFu;
                            hHash[k] = nr.x >> 16;
                            hW[k] = f16tof32(nr.y & 0xFFFFu);
                        }
                    }
                }
            }
        }
        if (resDbg)
        {
            Out.InterlockedAdd(resCd, 1u);
            if (hM[0] != 0u) Out.InterlockedAdd(resCd + 4u, 1u);
            const uint nn = (hM[1] != 0u ? 1u : 0u) + (hM[2] != 0u ? 1u : 0u);
            if (nn) Out.InterlockedAdd(resCd + 24u, nn);
        }
    }
    bool anyBlockedHist = false;
    [unroll] for (uint z6 = 0; z6 < kLampHist; ++z6) { anyBlockedHist = anyBlockedHist || hW[z6] > 0.0f; hWas[z6] = hIdx[z6]; }
    if (all(p == Size / 2))
        [unroll] for (uint z3 = 0; z3 < 6; ++z3) Out.Store4(PitchBytes * Size.y + 192 + z3 * 48, uint4(0u, 0u, 0u, 0u));
    [loop] for (uint j = 0; j < count; ++j)
    {
        const uint i = GameSpec.Load(lb + 4 + j * 4);
        DlLight l;
        if (!DlLoad(i, l) || (l.channels & pixelChannels) == 0u)
            continue;  // 0.4.4: e.g. dialogue face lights only light characters
        if ((Flags & (1u << 23)) && l.noInvSq && DlType(i) == 2u)
            continue;  // 0.5.254: debug (Alt+Numpad 2): the flashlight left out
        // 0.5.288: matched by position, not index: the game reorders its lamp list between frames (0.5.287 log: 9 in 10
        // blocked picks were lost when matched by index).
        if (anyBlockedHist)
        {
            const uint lh = DlLampHash(l.pos, DlType(i), rr, uu, f);
            [unroll] for (uint k2 = 0; k2 < kLampHist; ++k2)
            {
                if (hW[k2] > 0.0f && lh == hHash[k2])
                {
                    // 0.50.0 (P49): the lamp at the stored index wins; before, the first one in the list did
                    const bool exact = i == hWas[k2];
                    const bool take = !hSeen[k2] || (exact && (Flags & (1u << 31)) == 0u);
                    ++hHits[k2];
                    hExact[k2] = hExact[k2] || exact;
                    if (!take)
                        continue;
                    hSeen[k2] = true;
                    if (resDbg && k2 == 0u && !exact) Out.InterlockedAdd(resCd + 20u, 1u);  // found at another index
                    hIdx[k2] = i;
                }
            }
        }
        float3 L;
        float range;
        const float att = DlAtten(DlType(i), l, P, L, range);
        const float ndl = saturate(dot(N, L));
        if (sideOn && att > 0.0f && !IsCameraLamp(DlType(i), l.pos, l.axis))  // 0.99.1
        {
            const float eLamp = dot(l.colour, kLumW) * att;
            bool placed = false;
            [unroll] for (int k7 = 3; k7 >= 0; --k7)  // sorted insert
            {
                if (placed || !(eLamp > sideE[k7]))
                    continue;
                if (k7 < 3)
                {
                    sideE[k7 + 1] = sideE[k7]; sideRange[k7 + 1] = sideRange[k7]; sideDist[k7 + 1] = sideDist[k7];
                    sideL[k7 + 1] = sideL[k7]; sideIdx[k7 + 1] = sideIdx[k7];
                }
                if (k7 == 0 || !(eLamp > sideE[max(k7 - 1, 0)]))
                {
                    sideE[k7] = eLamp; sideRange[k7] = range; sideDist[k7] = g_dlLampDist; sideL[k7] = L; sideIdx[k7] = i;
                    placed = true;
                }
            }
        }
        float3 through = 0.0f;  // 0.115.0 (P93)
        if (skinThick > 0.001f && att > 0.0f && l.gameShadow)
        {
            through = l.colour * att * float3(0.667f, 0.0133f, 0.0033f) * (skinThick * 6.0f * saturate(0.3f - dot(N, L)) / kPi);
            if (dot(N, L) <= 0.0f)  // facing away: the head itself shades it (the game's shadow maps give 0), no ray needed
            {
                sumD += through * RtFade();
                glowed = glowed || through.r > 0.0f;
            }
        }
        if (!(att * (hairOn || hairBare || clothOn || leafOn ? 1.0f : ndl) > 1e-6f))  // 0.95.0: hair is lit from behind too; 0.98.0: cloth, leaves
            continue;
        const float3 E = l.colour * att * ndl;  // irradiance
        const float3 H = normalize(L + V);
        const float ndh = saturate(dot(N, H)), vdh = saturate(dot(V, H));
        const float dd = ndh * ndh * (a2 - 1.0f) + 1.0f;
        float D = a2 / (kPi * dd * dd);
        if (skin)
        {
            const float d1 = ndh * ndh * (skinA1 - 1.0f) + 1.0f, d2 = ndh * ndh * (skinA2 - 1.0f) + 1.0f;
            D = lerp(skinA1 / (kPi * d1 * d1), skinA2 / (kPi * d2 * d2), 0.65f);
        }
        const float vis = 0.5f / (ndl * sqrt(ndv * ndv * (1.0f - a2) + a2) + ndv * sqrt(ndl * ndl * (1.0f - a2) + a2) + 1e-5f);
        const float3 F = f0 + (1.0f - f0) * pow(1.0f - vdh, 5.0f);
        float3 d = E / kPi;            // x diffuse colour later
        float3 s = E * D * vis * F;
        if (hairOn)  // 0.95.0 (P83): the game's hair lighting: strand highlights, and a wrapped diffuse
        {
            d = l.colour * att * (saturate(dot(N, L) + 0.5f) * 0.2122f);  // 2 / (3 pi)
            s = l.colour * att * hairAo * HairSpec(hairRec, albedo, hairT, V, L);
        }
        else if (hairBare)
        {
            d = l.colour * att * (saturate(dot(N, L) + 0.5f) * 0.2122f);
            s = 0.0f;
        }
        else if (clothOn)  // 0.98.0
        {
            const float w = float(skinPacked >> 4) / 15.0f, e = float(skinPacked & 15u) * 0.4f;
            const float t5 = saturate((dot(N, L) + w) / (1.0f + w));
            d = l.colour * att * (t5 > 0.0f ? pow(t5, e) * (e + 1.0f) / (2.0f + 2.0f * w) : 0.0f) / kPi;
        }
        else if (leafOn)
        {
            const float vl = dot(V, L), through = -vl * vl * dot(N, L);
            d = l.colour * att * (ndl + max(lerp(through, 0.5f, leafZW.x), 0.0f) * 2.0f * leafZW.y) / kPi;
        }
        if (!(max(d.r, max(d.g, d.b)) + max(s.r, max(s.g, s.b)) > 0.0f))
            continue;  // 0.98.0: nothing from this lamp after all
        if (all(p == Size / 2))  // 0.5.258: the lamps lighting the screen centre, in the order the pass meets them (first 6)
        {
            const uint dbg3 = PitchBytes * Size.y + 192 + min(nDbg, 5u) * 48;  // 6 x 48 B
            if (nDbg++ < 6u)
            {
                const uint4 r0 = asuint(LightRows[i * 8]);
                Out.Store4(dbg3, uint4(i | (DlType(i) << 16), r0.x, asuint(att), asuint(ndl)));
                Out.Store4(dbg3 + 16, asuint(float4(l.colour, length(l.pos - P))));
                Out.Store4(dbg3 + 32, asuint(float4(s + d, l.r4y)));
            }
        }
        if (all(p == Size / 2) && l.noInvSq)  // 0.5.256: debug: the flashlight's terms at the screen centre
        {
            const uint dbg2 = PitchBytes * Size.y + 128;
            Out.Store4(dbg2, asuint(float4(E, D)));
            Out.Store4(dbg2 + 16, asuint(float4(F, vis)));
            Out.Store4(dbg2 + 32, asuint(float4(s, att)));
            Out.Store4(dbg2 + 48, asuint(float4(d, ndl)));
        }
        if (!all(isfinite(d)) || !all(isfinite(s)))
            continue;  // 0.4.4
        // 0.5.259: weighed by what the lamp adds to this pixel (strongest channel, shine included), not the grey brightness of
        // its light: a pure red lamp 19 m away in another room counted 21% and no shine, fell under the 3% cut once the
        // flashlight was on, got no shadow ray and lit glossy desks red through the walls (owner probes 22:11).
        const float3 addW = d * diffuseColour + s;
        const float w = max(addW.r, max(addW.g, addW.b));
        // insert into the top list if stronger than its weakest entry
        uint weakest = 0;
        // 0.4.9: only the first shadowMax slots are used, so the list always holds the strongest shadowMax lamps. 0.4.8 kept
        // 8 and shadow-tested slots 0..3 at High: unsorted, so which lamps got shadows depended on the tile's list order,
        // which differs per 16x16 tile (built in parallel): blocky squares.
        [unroll] for (uint t = 1; t < DL_EXACT; ++t) if (t < shadowMax && topW[t] < topW[weakest]) weakest = t;
        // 0.5.38: only lamps the game itself shadows get a shadow ray. The others are fill lamps (poster light boxes, room
        // fill) the level designers left unshadowed, often placed inside or behind geometry: shadow-testing them blocked
        // them, and posters and whole rooms went dark with RT lamps on.
        const bool cameraLamp = IsCameraLamp(DlType(i), l.pos, l.axis);
        // 0.6.74: Flags bit 15 (bRTAllLampShadows, Ctrl+Numpad 2) = every lamp gets shadows, the game's fill lamps too. The
        // 0.5.38 problem (fill lamps inside walls and fixtures blocked by them) is now covered by the fixture tests
        // (LampInFixture, the near-lamp stretch, BoxLampShell); owner asked for shadows from every lamp (2026-12-08).
        // 0.6.75: only lamps placed in the level. Shot and impact lights in a fight (robot fight 2026-12-08: an unshadowed
        // point lamp #0, flags 0x0c030016, orange one probe and blue the next, sitting on the robots) cast sweeping,
        // flashing shadows of everything around them ("shadows were exploding").
        const bool shadowed = l.gameShadow || cameraLamp || ((Flags & 32768u) != 0u && l.placed);
        if (shadowMax > 0 && shadowed && w > topW[weakest])  // 0.5.247: + the flashlight
        {
            if (sampleOthers && topW[weakest] > 0.0f && flashlightSlot != weakest)  // 0.5.286: pushed out: a candidate
            {
                LampPick c;
                c.d = topD[weakest]; c.s = topS[weakest]; c.L = topL[weakest]; c.w = topW[weakest]; c.range = topRange[weakest];
                c.tail = topTail[weakest]; c.rad = topRad[weakest]; c.dist = topDist[weakest]; c.camD = topCamD[weakest];
                c.idx = topIdx[weakest];
                LampPickFeed(pick, pickWsum, c, p, c.idx);
                [unroll] for (uint k3 = 0; k3 < kLampHist; ++k3) if (hSeen[k3] && c.idx == hIdx[k3]) hPick[k3] = c;  // 0.5.287
            }
            if (flashlightSlot == weakest) flashlightSlot = 0xFFu;
            if (cameraLamp) flashlightSlot = weakest;
            sumD += topD[weakest];  // the entry it replaces goes in unshadowed
            sumS += topS[weakest];
            topD[weakest] = d; topS[weakest] = s; topW[weakest] = w; topL[weakest] = L; topRange[weakest] = range;
            topT[weakest] = through;
            topTail[weakest] = g_dlTailEnd;
            topIdx[weakest] = i;
            topDist[weakest] = g_dlLampDist;
            topCamD[weakest] = length(l.pos);
            // 0.5.250: the flashlight is a small light: grate-sized softness (fRTLampGrateSoftness), not the 0.25 m lamp disc,
            // which blurred a shelf's thin bars out of its shadow (owner probe 21:23).
            topRad[weakest] = (l.noInvSq && DlType(i) == 2u) ? DlAlphaRadius : DlLampRadius;
        }
        else
        {
            sumD += d;
            sumS += s;
            if (!shadowed && DlType(i) != 1u && w > fillW)  // 0.6.73 (P18): not box lamps; 0.6.74: only while fill lamps get no full shadow
            {
                fillD = d; fillS = s; fillW = w; fillL = L; fillRange = range; fillDist = g_dlLampDist; fillIdx = i;
            }
            if (sampleOthers && shadowed && !cameraLamp)  // 0.5.286: too weak for the top list: a candidate (0.6.74: any lamp with the key)
            {
                LampPick c;
                c.d = d; c.s = s; c.L = L; c.w = w; c.range = range; c.tail = g_dlTailEnd; c.rad = DlLampRadius;
                c.dist = g_dlLampDist; c.camD = length(l.pos); c.idx = i;
                LampPickFeed(pick, pickWsum, c, p, i);
                [unroll] for (uint k3 = 0; k3 < kLampHist; ++k3) if (hSeen[k3] && i == hIdx[k3]) hPick[k3] = c;  // 0.5.287
            }
        }
    }
    // 0.5.287: merge last frame's reservoir. A pick that was blocked comes back in with weight (its light here) x W x M; one
    // that wasn't (W = 0) still counts its frames, which averages the correction over up to kLampResMaxM frames.
    // 0.5.289: the same for the two neighbours (spatial reuse).
    float pickM = 1.0f;
    if (pickWsum > 0.0f)
    {
        [unroll] for (uint k4 = 0; k4 < kLampHist; ++k4)
        {
            // 0.50.0 (P49): two lamps in one cell and neither at the stored index: no telling which it was
            if (hM[k4] == 0u || ((Flags & (1u << 31)) == 0u && hHits[k4] > 1u && !hExact[k4]))
                continue;
            const float mq = float(min(hM[k4], kLampResMaxM));
            if (!(hW[k4] > 0.0f))
                pickM += mq;
            else if (hPick[k4].w > 0.0f)
            {
                const float wh = hPick[k4].w * hW[k4] * mq;
                pickWsum += wh;
                const uint hh = GiHash(p.x * 7919u ^ (p.y << 16) ^ GiHash(Frame * 31337u + 17u + k4 * 101u));
                if (float(hh >> 8) * (1.0f / 16777216.0f) * pickWsum < wh)
                    pick = hPick[k4];
                pickM += mq;
                if (resDbg && k4 > 0u) Out.InterlockedAdd(resCd + 28u, 1u);
            }
            if (resDbg && k4 == 0u) Out.InterlockedAdd(resCd + (hW[0] > 0.0f ? (hPick[0].w > 0.0f ? 8u : 12u) : 16u), 1u);
        }
    }
    float pickK = 0.0f;
    bool pickBlocked = false;
    if (pickWsum > 0.0f && pick.w > 0.0f)  // 0.5.286: slot 8 holds the picked lamp, its light scaled by 1 / its pick chance
    {
        const float k = pickWsum / (pickM * pick.w);  // 0.5.287: / M
        pickK = k;
        topD[DL_EXACT] = pick.d * k; topS[DL_EXACT] = pick.s * k; topL[DL_EXACT] = pick.L; topW[DL_EXACT] = pickWsum; topRange[DL_EXACT] = pick.range;
        topTail[DL_EXACT] = pick.tail; topRad[DL_EXACT] = pick.rad; topIdx[DL_EXACT] = pick.idx; topDist[DL_EXACT] = pick.dist; topCamD[DL_EXACT] = pick.camD;
    }
    const float3 origin = PerSceneRows[0].xyz + posRel + n * (0.03f + viewDist * 0.001f);
    uint selfInst = 0xFFFFFFFEu;  // 0.5.80: looked up only if a shadow ray is blocked right at the surface
    g_lampPixelOnChar = onCopy;  // 0.5.246
    if (uint(FadeStart + 0.5f) == 3u)  // 0.62.8: test mode 3 ignores whether the pixel was recognised as a character
        g_charCasters = 3u;
#ifdef HAIR_SHADOWS
    // 0.102.0 (P90): surfTest 1024 = hair close to the skin shades it, 2048 = show what does, 4096 + 8192 = softness 1..3 (0.102.3),
    // 16384 = count for the log, 32768 = clothing too (0.104.0), 65536 = its shadows darker (0.105.0)
    const bool hairTest = (surfTest & 1024u) != 0u && drawnType == 3u;
#endif
    if (g_lampPixelOnChar && (surfTest & 131072u) == 0u)  // 0.62.2; 0.106.0: 131072 = people as in 0.53.4 (developer key)
    {
        g_faceNoGear = drawnType == 1u || drawnType == 3u || drawnType == 8u;  // 0.110.6: skin and hair
#ifdef HAIR_SHADOWS
        bool ownFound;
        selfInst = PixelPart(posRel, hairTest, ownFound);
        if (ownFound)
        {
            const uint softStep = (surfTest >> 12) & 3u;
            g_hairSoft = softStep == 1u ? 0.2f : softStep == 3u ? 0.7f : 0.4f;
            g_hairClose = 4u;
            g_closeSolid = (surfTest & 32768u) != 0u && !g_faceNoGear;  // 0.104.0; 0.110.6
        }
#else
        selfInst = PixelInstance(posRel);
#endif
        const uint casters = uint(FadeStart + 0.5f);  // 0.62.3: the lamp pass sends its test mode here (see g_charCasters)
        g_partSelf = selfInst;
        g_charCasters = casters;
        // 0.99.0 (P87, test): a character's own body shadows itself from a few cm instead of 20 (chin, collar, arms). Our copy
        // has no facial movement and lags a little, so not from zero, and farther out with distance.
        if ((surfTest & 64u) != 0u)
            g_charSelfGap = min(0.05f + 0.01f * viewDist, kCharSelfGap);
    }
#ifdef HAIR_SHADOWS
    float clothW = 0.0f, clothAll = 0.0f;  // 0.105.0: the lamps' weight that close clothing stops, and all of it
    const float3 hairOrigin = PerSceneRows[0].xyz + posRel + n * (kHairStart + viewDist * 0.001f);
#endif
    // 0.5.224: a lamp giving under 3% of this pixel's lamp light gets no shadow ray. Ultra traced up to 8 shadow rays per pixel
    // at full resolution, most for faint lamps whose shadow can't be seen next to the bright ones (lamp pass up to 12 ms).
    const float3 unW = sumD * diffuseColour + sumS;  // 0.5.259: same measure as w
    float wTotal = max(unW.r, max(unW.g, unW.b));
    [unroll] for (uint z2 = 0; z2 < DL_EXACT; ++z2) wTotal += topW[z2];
    // 0.6.90: [loop], not [unroll]. Unrolled, the 9 slots x 3 trace calls (two soft-shadow rays and the grate test) put 138
    // inline ray queries in this shader, and the driver took 56 s to compile it cold (0.6.88 log; every other RT shader
    // under 0.5 s), so the RT lamps came on a minute after the first start of every update. The body only reads the top*
    // arrays, so a real loop is the same work at run time.
    [loop] for (uint t = 0; t < DL_SLOTS; ++t)
    {
        const uint noiseT = t == DL_EXACT ? 8u : t;  // 0.49.11: the sampled lamp keeps its noise pattern
        if (!(topW[t] > 0.0f))
            continue;
        // 0.98.0: light through a leaf comes from its other side: start the shadow rays there, or the leaf blocks its own light
        const bool fromBehind = leafOn && dot(N, topL[t]) < 0.0f;
        const float3 nT = fromBehind ? -n : n;
        const float3 originT = PerSceneRows[0].xyz + posRel + nT * (0.03f + viewDist * 0.001f);
        bool lit = true;
        float vis = 1.0f;  // 0.6.17: share of the lamp that gets through (two rays for a dominant lamp)
        uint shadowResult = 1u;  // selected, but below the shadow-ray cutoff or too close
        uint blocker = 0xFFFFFFFFu;
        float hitT = -1.0f;
        if ((t < shadowMax || t == DL_EXACT) && topRange[t] > 0.1f && topW[t] >= 0.03f * wTotal)  // slot 8: the group's total
        {
            // 0.5.79: soft lamp shadows. The ray aims at a random point on a disc of radius DlLampRadius around the lamp,
            // facing the pixel, different every frame (Frame) and per lamp; Ray Reconstruction averages it into a
            // penumbra. Radius 0 = the old hard shadow at the lamp's centre.
            float3 dirW = rr * topL[t].x + uu * topL[t].y + f * topL[t].z;
            // 0.5.285: the flashlight's shadow rays stop kPlayerBodyGap short of it. It shines from the shoulder, and aiming down
            // the sights puts the gun and the arms right in that path: owner's recording 22:32 (ADS the whole fight), with
            // Alt+Numpad 2 (RT flashlight off) the "exploding shadow" was gone. Every shot's recoil threw the gun's huge
            // shadow over the robot and the walls. The alpha ray reached to 0.3 m from the shoulder (the tail rule), the
            // opaque one to 30% of the way. Our [charshadow] log counted characters only, so it never saw the gun.
            const float flashCut = t == flashlightSlot ? topDist[t] - kPlayerBodyGap : 1.0e9f;
            float len = min(topRange[t], flashCut);
            // 0.6.17: a lamp giving at least 35% of this pixel's lamp light gets a second soft-shadow ray, aimed at the opposite
            // point of its disc, and the two are averaged. Owner probes 01:16 (0.6.16): one lamp gave 53-58 of ~70 units on a
            // spot at the edge of a nearby object's shadow; its single random ray hit about half the frames, so the spot's lamp
            // light went 0.48 -> 0.013 -> 0.48 between frames and Ray Reconstruction couldn't smooth such a big swing.
            const bool twoRays = t < DL_EXACT && t != flashlightSlot && topW[t] >= 0.35f * wTotal && (lampCut & 1u) == 0u;
            float3 dir2 = 0.0f;
            float len2 = 0.0f;
            if (topRad[t] > 0.0f)
            {
                const float3 tb = normalize(abs(dirW.z) < 0.9f ? cross(dirW, float3(0.0f, 0.0f, 1.0f)) : cross(dirW, float3(1.0f, 0.0f, 0.0f)));
                const float3 bb = cross(dirW, tb);
                const float fr = float(Frame & 63u);
                const float u1 = Ign(float2(p) + 5.588238f * fr + 13.7f * float(noiseT));
                const float u2 = Ign(float2(p.yx) + 3.1754f * fr + 29.3f * float(noiseT) + 7.0f);
                const float rad = topRad[t] * sqrt(u1), phi = 6.2831853f * u2;
                const float3 toLamp = dirW * (len + 0.1f) + (tb * cos(phi) + bb * sin(phi)) * rad;  // range = distance - 0.1
                const float3 toLamp2 = dirW * (len + 0.1f) - (tb * cos(phi) + bb * sin(phi)) * rad;  // 0.6.17: the opposite point
                len2 = length(toLamp2) - 0.1f;
                dir2 = toLamp2 / max(length(toLamp2), 1e-4f);
                len = length(toLamp) - 0.1f;
                dirW = toLamp / max(length(toLamp), 1e-4f);
            }
            g_lampRayFlags = RAY_FLAG_CULL_NON_OPAQUE;  // 0.5.232: opaque blockers only (soft); alpha-tested below (hard)
            g_shadowLampDist = t == flashlightSlot ? -1.0f : topDist[t];  // 0.6.52: fixture test (not the flashlight)
            g_camLight = t == flashlightSlot;  // 0.41.9
            g_camPast = 0u;
            hitT = len > 0.1f ? LampShadowHit(originT, dirW, len, viewDist, nT, posRel, selfInst, blocker) : -1.0f;
            lit = hitT < 0.0f;
            vis = lit ? 1.0f : 0.0f;
            if (twoRays && len2 > 0.1f)  // 0.6.17
            {
                uint blk2 = 0xFFFFFFFFu;
                const float h2 = LampShadowHit(originT, dir2, len2, viewDist, nT, posRel, selfInst, blk2);
                g_shadowLampDist = -1.0f;
                vis = (vis + (h2 < 0.0f ? 1.0f : 0.0f)) * 0.5f;
                if (!lit && h2 < 0.0f)
                {
                    lit = true;  // half lit: the grate test below still runs
                    hitT = -1.0f;
                }
            }
            shadowResult = lit ? 2u : 3u;
            g_shadowLampDist = -1.0f;  // 0.6.52
            g_lampRayFlags = RAY_FLAG_NONE;
            // 0.5.229: grates and fences near the lamp. 0.5.231: aimed at the lamp's centre, not the soft-shadow disc: a grate
            // 0.4 m from its lamp, with the 0.25 m disc, threw a ~1 m penumbra on a wall 2 m away, so its 10 cm grid averaged
            // out to even light (probe: the stretch was BLOCKED for one lamp, yet no grid showed). The game's shadow is sharp.
            // 0.5.232: the whole way (from kLampCoverGap), not only the last stretch: near the ceiling the light crosses the grate
            // further from the lamp, in the soft part of the ray, so the grid's shadow stopped partway up the wall.
            // 0.5.234: a small disc of its own (fRTLampGrateSoftness, 4 cm), so grate shadows are a little soft, not razor sharp.
            if (lit && topRange[t] > 0.1f && (lampCut & 2u) == 0u)
            {
              // 0.90.3 (developer test): characters are cutout geometry, so their lamp shadows came from this ray and its
              // small grate disc (1.2 cm): razor sharp on faces and floors. With FadeEnd > 0 (a disc radius in metres), a
              // lamp that matters here gets two rays: grates and leaves as before, then characters alone with the wide disc.
              bool capped = false;
              const bool splitChar = FadeEnd > 0.0f && t != flashlightSlot && topW[t] >= 0.15f * wTotal;
#ifdef HAIR_SHADOWS
              // 0.102.3: the soft hair shadow: four short rays over a cone towards the lamp, after the normal ones. 0.104.2: in the
              // same loop, so the shadow ray code is in the shader once.
              const uint normalRays = splitChar ? 2u : 1u;
              const uint hairRays = g_hairClose == 4u ? 4u : 0u;
              float hairOpen = 0.0f, clothHit = 0.0f;
              [loop] for (uint a9 = 0u; a9 < normalRays + hairRays; ++a9)
#else
              [loop] for (uint a9 = 0u; a9 < (splitChar ? 2u : 1u); ++a9)
#endif
              {
                if (!lit)
                    break;
                g_tailOnly = splitChar ? a9 + 1u : 0u;
                float3 dirA = rr * topL[t].x + uu * topL[t].y + f * topL[t].z;
                const float lenA = min(max(topTail[t], topRange[t]), flashCut);  // 0.5.285: + the flashlight's own holder
                const float discA = a9 == 0u ? DlAlphaRadius : min(FadeEnd, 0.75f * lenA);
                if (discA > 0.0f)
                {
                    const float3 ta = normalize(abs(dirA.z) < 0.9f ? cross(dirA, float3(0.0f, 0.0f, 1.0f)) : cross(dirA, float3(1.0f, 0.0f, 0.0f)));
                    const float3 ba = cross(dirA, ta);
                    const float fa = float(Frame & 63u);
                    const float a1 = Ign(float2(p) + 7.31f * fa + 41.3f * float(noiseT) + 3.0f + 19.1f * float(a9));
                    const float a2 = Ign(float2(p.yx) + 2.17f * fa + 17.9f * float(noiseT) + 11.0f);
                    const float ra = discA * sqrt(a1), pa = 6.2831853f * a2;
                    const float3 toA = dirA * (lenA + 0.35f) + (ta * cos(pa) + ba * sin(pa)) * ra;  // a point near the lamp
                    dirA = toA / max(length(toA), 1e-4f);
                }
                // 0.5.268: grows with distance. Far away the game draws a lower-detail rock than our LOD0 copy, so the surface the
                // pixel sits on and the one the ray starts near drift apart: a probe at 16 m hit its own rock at 0.110 m.
                const float nearSelfGap = t == flashlightSlot ? 0.10f + 0.012f * viewDist : 0.0f;
                const float nearOtherGap = t == flashlightSlot ? 0.015f * max(viewDist - 4.0f, 0.0f) : 0.0f;  // 0.5.269
                g_tailLampDist = topDist[t];  // 0.5.278
                g_tailLampCamDist = topCamD[t];
#ifdef HAIR_SHADOWS
                float3 rayO = originT;
                float rayFrom = kLampCoverGap, rayTo = lenA;
                const bool hairRay = a9 >= normalRays;
                if (hairRay)
                {
                    g_tailOnly = 0u;
                    g_hairClose = 3u;
                    const float3 dirH = rr * topL[t].x + uu * topL[t].y + f * topL[t].z;
                    const float3 th = normalize(abs(dirH.z) < 0.9f ? cross(dirH, float3(0.0f, 0.0f, 1.0f)) : cross(dirH, float3(1.0f, 0.0f, 0.0f)));
                    const float3 bh = cross(dirH, th);
                    const float fh = float(Frame & 63u), h9 = float(a9 - normalRays);
                    const float h1 = Ign(float2(p) + 6.13f * fh + 23.9f * float(noiseT) + 5.0f);
                    const float h2 = Ign(float2(p.yx) + 4.57f * fh + 31.7f * float(noiseT) + 9.0f);
                    const float rh = g_hairSoft * sqrt((h9 + h1) * 0.25f), ph = 6.2831853f * h2 + 2.39996323f * h9;
                    dirA = normalize(dirH + (th * cos(ph) + bh * sin(ph)) * rh);
                    const float up = dot(dirA, n);
                    if (up < 0.05f)
                        dirA = normalize(dirA + n * (0.05f - up));  // not into the skin
                    rayO = hairOrigin;
                    rayFrom = kHairGap;
                    rayTo = min(kHairReach, topRange[t]);
                }
                g_closeKind = 0u;
                const bool rayOpen = !LampTailBlocked(rayO, dirA, rayFrom, rayTo, hairRay ? 0.0f : nearSelfGap, hairRay ? 0.0f : nearOtherGap, posRel, selfInst, blocker, hitT, capped);
                if (hairRay)
                {
                    hairOpen += rayOpen ? 0.25f : 0.0f;
                    clothHit += !rayOpen && g_closeKind == 4u ? 0.25f : 0.0f;
                }
                else lit = rayOpen;
#else
                lit = !LampTailBlocked(originT, dirA, kLampCoverGap, lenA, nearSelfGap, nearOtherGap, posRel, selfInst, blocker, hitT, capped);
#endif
                g_tailLampDist = -1.0f;
                g_tailLampCamDist = 1.0e9f;
              }
              g_tailOnly = 0u;
                if (!lit) shadowResult = capped ? 5u : 4u;
                if (!lit) vis = 0.0f;  // 0.6.17
#ifdef HAIR_SHADOWS
                if (lit && hairRays != 0u) vis *= hairOpen;
                if (hairRays != 0u && (surfTest & 65536u) != 0u)  // 0.105.0 (P91): clothing shadows darker (owner), and only those
                {
                    if (lit) vis *= 1.0f - clothHit;  // a tighter, deeper edge
                    clothAll += topW[t];
                    clothW += topW[t] * clothHit;
                }
                if (hairRays != 0u) g_hairClose = 4u;
#endif
                // 0.5.278: character-shadow log (owner: "anything else we can add to the log?"). Every pixel where a character
                // blocks a lamp, or is let through by the own-light rules, is counted (whole screen, running totals), per lamp
                // (index mod 64), with a sample of the lamp and the hit. Logged when the counts jump (LogCharacterShadows).
                const bool charBlocked = !lit && g_tailHitGroup == 2u;
                if ((Flags & 1u) != 0u && (charBlocked || (lit && g_tailCharSkip != 0u)))  // 0.48.15: verbose log only
                {
                    const uint cd = PitchBytes * Size.y + 512;
                    const uint kind = charBlocked ? (t == flashlightSlot ? 1u : 0u) : 1u + min(g_tailCharSkip, 2u);  // 0..3 (3: at the camera)
                    Out.InterlockedAdd(cd + kind * 4, 1u);
                    Out.InterlockedAdd(cd + 16 + (topIdx[t] & 63u) * 4, 1u);
                    // 0.5.279: where on the copy the ray hit, from its origin (the feet): sideways and height. Part of a copy flung
                    // metres away from the body (a wrong bone) keeps its size, so the size checks can't catch it.
                    const float reachXY = length(g_tailObjHit.xy), reachZ = g_tailObjHit.z;
                    if (charBlocked)
                    {
                        const float reach = max(reachXY, max(reachZ - 2.0f, -reachZ));  // 0 inside a 2 m tall column
                        Out.InterlockedAdd(cd + 400 + (reach < 1.0f ? 0u : (reach < 2.0f ? 4u : (reach < 4.0f ? 8u : 12u))), 1u);
                        if (reach >= 2.0f && ((p.x * 5u + p.y * 11u + Frame) & 15u) == 0u)  // 0.5.281: a sample of a far hit
                            Out.Store4(cd + 416, uint4(blocker, asuint(g_tailObjHit.x), asuint(g_tailObjHit.y), asuint(g_tailObjHit.z)));
                    }
                    if (kind != 1u && ((p.x * 7u + p.y * 13u + Frame) & 31u) == 0u)  // a sample (racy across pixels: one wins)
                    {
                        const uint sd = cd + 272 + (charBlocked ? 0u : 64u);  // 0.5.279: 64 B each
                        Out.Store4(sd + 48, asuint(float4(charBlocked ? g_tailObjHit : float3(0, 0, 0), reachXY)));
                        const float hT = charBlocked ? hitT : g_tailCharSkipT;
                        DlLight ld;
                        const bool okL = DlLoad(topIdx[t], ld);
                        const float3 posW = posRel + (rr * topL[t].x + uu * topL[t].y + f * topL[t].z) * topDist[t];  // lamp, camera-relative world
                        Out.Store4(sd, uint4(topIdx[t] | (DlType(topIdx[t]) << 16) | (kind << 24), asuint(LightRows[topIdx[t] * 8]).x,
                                             asuint(topDist[t]), asuint(topDist[t] - hT)));
                        Out.Store4(sd + 16, uint4(charBlocked ? blocker : g_tailCharSkipInst, asuint(topCamD[t]),
                                                  asuint(okL ? max(ld.colour.r, max(ld.colour.g, ld.colour.b)) : -1.0f), Frame));
                        Out.Store4(sd + 32, asuint(float4(posW, okL ? ld.nearOff : -1.0f)));
                    }
                }
            }
        }
        if ((surfTest & 576u) == 576u && g_lampPixelOnChar && ((p.x | p.y) & 3u) == 0u)  // 0.99.2: [chardark] log, close shadows
        {
            Out.InterlockedAdd(PitchBytes * Size.y + 992 + 24u, 1u);
            if (!lit && blocker == selfInst && hitT <= kCharSelfGap) Out.InterlockedAdd(PitchBytes * Size.y + 992 + 28u, 1u);
        }
        // 0.5.106: lamp shadows fade in after a load (unshadowed light fades out).
        const float wl = lerp(1.0f - RtFade(), 1.0f, lit ? vis : 0.0f);  // 0.6.17: vis (was lit ? 1 : 1 - fade)
        if (sideOn)  // 0.99.1
        {
            [unroll] for (uint k8 = 0u; k8 < 4u; ++k8)
                if (topIdx[t] == sideIdx[k8]) sideLit[k8] = wl;
        }
        if (centre && t == flashlightSlot)
        {
            Out.Store4(shadowDebug, uint4(0x46534844u, shadowResult | (g_camPast << 8), blocker, asuint(hitT)));  // 0.42.2
            Out.Store4(shadowDebug + 16, uint4(asuint(wl), asuint(topRange[t]), Frame, 0u));
        }
        if (t == DL_EXACT)
        {
            pickBlocked = !lit;  // 0.5.287
            // 0.5.286: the picked lamp's light is already in sumD/sumS (unshadowed): take out its blocked share
            sumD -= topD[t] * (1.0f - wl);
            sumS -= topS[t] * (1.0f - wl);
        }
        else
        {
            sumD += topD[t] * wl;
            sumS += topS[t] * wl;
            const float3 glow = topT[t] * ((1.0f - sqrt(saturate(lit ? vis : 0.0f))) * RtFade());  // 0.115.0 (P93)
            sumD += glow;
            glowed = glowed || glow.r > 0.0f;
            if (t == flashlightSlot)
                flashS = topS[t] * wl;  // 0.6.57: kept at full strength below
        }
    }
    if (glowed && ((p.x | p.y) & 3u) == 0u)  // 0.115.0: [skinglow] log, 1 pixel in 16, running total
        Out.InterlockedAdd(PitchBytes * Size.y + 1056u, 1u);
#ifdef HAIR_SHADOWS
    if (hairTest && (surfTest & 16384u) != 0u && ((p.x | p.y) & 3u) == 0u)  // 0.102.0: [hairshadow] log (0.103.0: on counted frames): 1 pixel in 16, running totals (1024..1055 of the debug tail)
    {
        const uint hc = PitchBytes * Size.y + 1024u;
        Out.InterlockedAdd(hc, 1u);
        if (g_hairClose == 0u) Out.InterlockedAdd(hc + 4u, 1u);
        if ((g_closeSeen & 1u) != 0u) Out.InterlockedAdd(hc + 8u, 1u);
        if ((g_closeSeen & 2u) != 0u) Out.InterlockedAdd(hc + 12u, 1u);
        if ((g_closeSeen & 4u) != 0u) Out.InterlockedAdd(hc + 16u, 1u);
        if (g_closeInst != 0xFFFFFFFFu) Out.Store(hc + 20u, Lods.Load(g_closeInst * 80u));  // a sample: material family and number
        if (g_solidInst != 0xFFFFFFFFu) Out.Store(hc + 24u, Lods.Load(g_solidInst * 80u));
        if (g_hairClose != 0u) Out.Store(hc + 28u, Lods.Load(g_partSelf * 80u));
    }
    g_hairClose = 0u;
#endif
    // 0.6.73 (P18): plants shadow lamps the game leaves unshadowed. Those fill lamps get no shadow ray (0.5.38: placed
    // inside or behind walls, they darkened whole rooms once shadowed), so the New Atlantis spaceport ferns cast no shadow
    // from the wall spots right above them (owner probes 20:48:42-52, lamp flags 0x6a210011), while a plant under a
    // game-shadowed spot did. One ray, for the strongest fill lamp at this pixel, that only vegetation cutouts (family 3)
    // can block: walls and other solid objects never do, so no room can go dark from it.
    uint fillResult = 0u;  // probe: 0 none, 1 clear, 2 blocked by a plant
    if (fillW > 0.0f && fillW >= 0.03f * wTotal && fillRange > 0.1f && shadowMax > 0 && !g_dlNoShadow)
    {
        RayDesc fr;
        fr.Origin = origin;
        fr.Direction = rr * fillL.x + uu * fillL.y + f * fillL.z;
        fr.TMin = kLampCoverGap;
        fr.TMax = fillDist > 0.0f && fillDist < 1.0e8f ? min(fillRange, fillDist - 0.3f) : fillRange;
        bool plant = false;
        if (fr.TMax > fr.TMin + 0.05f)
        {
            RayQuery<RAY_FLAG_CULL_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> pq2;
            pq2.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, fr);
            uint pc = 0;
            while (pq2.Proceed())
            {
                if (pq2.CandidateType() != CANDIDATE_NON_OPAQUE_TRIANGLE ||
                    pq2.CandidateInstanceContributionToHitGroupIndex() != 0u)
                    continue;
                const uint pinst = pq2.CandidateInstanceID();
                if ((Lods.Load(pinst * 80) & 0x1Fu) != 3u)
                    continue;  // vegetation only
                if (++pc > 16)
                {
                    pq2.Abort();  // a dense bush: no answer, stay lit (never darker than before)
                    break;
                }
                if (AlphaPasses(pinst, pq2.CandidatePrimitiveIndex(), pq2.CandidateTriangleBarycentrics()))
                {
                    plant = true;
                    pq2.Abort();
                }
            }
        }
        if (plant)
        {
            const float wl = 1.0f - RtFade();
            sumD -= fillD * (1.0f - wl);
            sumS -= fillS * (1.0f - wl);
        }
        fillResult = plant ? 2u : 1u;
    }
    if (centre)
        Out.Store(shadowDebug + 28, fillResult | (fillIdx << 16));
    sumD = max(sumD, 0.0f);  // 0.5.286: the sampled correction can overshoot on one pixel
    sumS = max(sumS, 0.0f);
    if (resOn)  // 0.5.287: this frame's reservoir (W only if the pick was blocked)
    {
        uint rx = 0u, ry = f32tof16(viewDist) << 16;
        if (sampleOthers && pickK > 0.0f)
        {
            DlLight lp;
            const uint ph = DlLoad(pick.idx, lp) ? DlLampHash(lp.pos, DlType(pick.idx), rr, uu, f) : 0u;
            rx = (pick.idx & 0xFFFu) | (min(uint(pickM + 0.5f), kLampResMaxM) << 12) | (ph << 16);
            ry |= f32tof16(pickBlocked ? min(pickK, 60000.0f) : 0.0f);
        }
        Rad.Store2(resW + resPix, uint2(rx, ry));
    }
    // 0.6.11: one screen or sign (Flags bit 18: the emitter list is bound at root 20), shadowed
    float3 emD = 0.0f;
    // 0.25.4 (Flags bit 20): where this light would add less than kEmFaint of what the pixel already has, its shadow ray is
    // traced only some of the time and counted for more when it is, so the average is unchanged. Bare metal shows none of
    // it (no diffuse colour), so nothing is picked or traced there.
    const bool emFast = (Flags & (1u << 20)) != 0u;
    if ((Flags & (1u << 18)) && !(emFast && !any(diffuseColour > 0.0f)))
    {
        float3 Eem, X;
        float keep = 1.0f;  // the chance this ray is traced
        if (EmPick(p, PerSceneRows[0].xyz + posRel, n, Eem, X) && emFast)
        {
            const float3 lum = float3(0.3f, 0.59f, 0.11f);
            const float eNow = max(Exposure(), 1e-6f) * DlScale;
            const float gain = dot(diffuseColour * Eem, lum) / kPi * RtFade() * DlScreenStrength * eNow;
            const float have = dot(UnpackR11G11B10(Out.Load(p.y * PitchBytes + p.x * 4)) + diffuseColour * sumD * LocalLightScale * eNow, lum);
            keep = saturate(gain / max(kEmFaint * have, 1e-6f));
            const uint hk = GiHash(p.x * 2531u ^ (p.y << 12) ^ GiHash(Frame * 6949u + 0x5C11u));
            if (!(float(hk >> 8) * (1.0f / 16777216.0f) < keep))
                keep = 0.0f;
        }
        if (any(Eem > 0.0f) && keep > 0.0f)
        {
            const float3 toX = X - origin;
            const float lenX = length(toX) - 0.05f;  // stop short of the emitter itself
            uint blk = 0xFFFFFFFFu;
            g_lampRayFlags = RAY_FLAG_NONE;
            const float hitX = lenX > 0.1f ? LampShadowHit(origin, toX / max(length(toX), 1e-4f), lenX, viewDist, n, posRel, selfInst, blk) : -1.0f;
            if (hitX < 0.0f)
            {
                emD = Eem / kPi * RtFade() * DlScreenStrength / keep;  // 0.6.151: fScreenLightStrength
                const float3 lum = float3(0.3f, 0.59f, 0.11f);  // 0.37.3: see kEmClampOfHave
                const float eNow = max(Exposure(), 1e-6f) * DlScale;
                const float add = dot(diffuseColour * emD, lum) * eNow;
                const float have = dot(UnpackR11G11B10(Out.Load(p.y * PitchBytes + p.x * 4)) + diffuseColour * sumD * LocalLightScale * eNow, lum);
                const float cap = max(kEmClampOfHave * have, kEmClampFloor);
                if (add > cap)
                    emD *= cap / add;
            }
        }
    }
    const float e = max(Exposure(), 1e-6f);
    float3 addD = diffuseColour * (sumD * LocalLightScale + emD) * e * DlScale;  // 0.6.11: + emD (not scaled as lamps)
    // 0.6.57: with RT reflections on (Flags bit 22), a mirror-like surface already reflects the lamp fixtures themselves. The
    // lamps' own highlights sit where the game put each light point, not on the fixture, so a polished floor showed every
    // lamp twice (owner, Centaurian Arsenal). Fade the highlights out below roughness 0.35 (gone at 0.1); not the flashlight.
    if (Flags & (1u << 22))
        sumS = flashS + max(sumS - flashS, 0.0f) * smoothstep(0.1f, 0.35f, rough);
    float3 addS = sumS * e * DlScale * LocalLightScale;
    // 0.5.257: 0.5.253's move of the highlights to the diffuse target is undone: the red came from another lamp (see DlAtten).
    const uint addr = p.y * PitchBytes + p.x * 4;
    float3 rt0Before = UnpackR11G11B10(Out.Load(addr));
    float3 rt1Before = UnpackR11G11B10(Rad.Load(addr));
    // 0.107.0 (owner: "amp up the color a little"): skin's own colour made richer, albedo ^ (1 + x), at the same brightness. On
    // the lamps' light and the bounce light, which the game's skin blur adds up; every skin pixel comes through here.
    if (skin && GlassMomentIndex != 0u)
    {
        const float3 a0 = max(albedo, 1e-3f), a1 = pow(a0, 1.0f + DlSkinColour * RtFade());
        const float3 richer = a1 / a0 * (dot(a0, kLumW) / dot(a1, kLumW));
        addD *= richer;
        rt0Before *= richer;
        Out.Store(addr, PackR11G11B10(rt0Before));
    }
    // 0.99.1 (P87, test): bounce light fills the dark side of people. Take most of it away where a strong lamp reaches the
    // person (one ray that only walls and objects stop: characters are cutout geometry) but this spot faces away from it or
    // their own body is in the way. The lit side keeps it all, and so does everyone no strong lamp shines on.
    // 0.99.2: the shaded share is of the lamps that reach the person. Of all lamps in range (also those behind walls), the
    // two strongest were a small part in a room full of lamps, and nothing could be seen (owner).
    float sideDark = 0.0f;
    if (sideOn)
    {
        float reachE = 0.0f, shadedE = 0.0f, reached = 0.0f;
        [loop] for (uint k9 = 0u; k9 < 4u; ++k9)
        {
            if (!(sideE[k9] > 0.05f * sideE[0]) || !(sideRange[k9] > 0.1f))
                continue;
            const float facing = smoothstep(0.0f, 0.5f, dot(N, sideL[k9]));
            bool reach = sideLit[k9] > 0.0f && facing > 0.0f;  // seen from here: no ray needed
            if (!reach)
            {
                const float3 toLamp = rr * sideL[k9].x + uu * sideL[k9].y + f * sideL[k9].z;
                uint wall = 0xFFFFFFFFu;
                g_lampRayFlags = RAY_FLAG_CULL_NON_OPAQUE;
                g_shadowLampDist = sideDist[k9];
                reach = LampShadowHit(origin, toLamp, sideRange[k9], viewDist, toLamp, posRel, selfInst, wall) < 0.0f;
                g_shadowLampDist = -1.0f;
                g_lampRayFlags = RAY_FLAG_NONE;
            }
            if (!reach)
                continue;
            reached += 1.0f;
            reachE += sideE[k9];
            shadedE += sideE[k9] * (1.0f - (sideLit[k9] < 0.0f ? 1.0f : sideLit[k9]) * facing);
        }
        const float shaded = reachE > 0.0f ? shadedE / reachE : 0.0f;
        // only as far as those lamps matter next to the bounce light (not in daylight or far from any lamp)
        const float lamps = reachE / kPi * dot(diffuseColour, kLumW) * e * DlScale * LocalLightScale;
        const float matters = saturate(3.0f * lamps / max(dot(rt0Before, kLumW), 1e-6f));
        sideDark = shaded * matters * RtFade();
        // 0.106.2: skin lost its colour here (owner's pictures: red / green in the shadowed parts 9.0 -> 5.2 in a red lobby, where
        // nearly all the bounce light taken away was red). Shaded skin keeps more of its red, by the rule the game's skin blur
        // uses for its own occlusion: share / (1 - (1 - share) x albedo). The colourless shine there goes down by the same share.
        float shareKept = 1.0f - 0.8f * sideDark;
#ifdef HAIR_SHADOWS
        if (clothAll > 0.0f)  // 0.105.0 (P91): and the bounce light that fills a shadow cast by clothing
            shareKept *= 1.0f - 0.7f * (clothW / clothAll) * matters * RtFade();
#endif
        rt0Before *= skin ? shareKept / max(1.0f - (1.0f - shareKept) * albedo, 1e-3f) : shareKept.xxx;
        Out.Store(addr, PackR11G11B10(rt0Before));
        if (skin)
        {
            rt1Before *= shareKept;
            Rad.Store(addr, PackR11G11B10(rt1Before));
        }
        if ((surfTest & 512u) != 0u && ((p.x | p.y) & 3u) == 0u)  // [chardark] log: 1 pixel in 16, running totals (992..1023 of the debug tail)
        {
            const uint sc = PitchBytes * Size.y + 992;
            Out.InterlockedAdd(sc, 1u);
            Out.InterlockedAdd(sc + 4u, uint(shaded * 255.0f));
            if (!sideCopy) Out.InterlockedAdd(sc + 8u, 1u);  // 0.99.3: people without a copy (was: how much the lamps matter)
            Out.InterlockedAdd(sc + 12u, uint(sideDark * 255.0f));
            Out.InterlockedAdd(sc + 16u, uint(reached));
            if (sideDark > 0.5f) Out.InterlockedAdd(sc + 20u, 1u);
        }
    }
    // 0.53.10: on characters (material types 1 skin, 3 face, 4 eyes and clothes, 8 hair) the diffuse light goes into RT1 too.
    // Composite multiplies RT0 (indirect diffuse) by an ambient occlusion term, which the game's own direct lamp light never
    // gets: eye pixels (AO near zero) lost most of their lamp light and skin came out darker and redder.
    const uint mt = GType[g] & 15u;
    const bool onChar = (mt == 1u || mt == 3u || mt == 4u || mt == 8u) && (surfTest & 262144u) == 0u;  // 0.110.7: own bit
    // 0.89.0 (P79, Flags bit 21): skin's diffuse light is set aside in a plane after the reservoirs, stamped with this
    // frame; SkinMerge adds it into the game's direct diffuse so the game's skin blur softens it.
    // 0.110.7: never together with the old route (bit 18): it put skin's lamp light in twice.
    const bool toBlur = (Flags & (1u << 21)) != 0u && mt == 3u && (surfTest & 262144u) == 0u;
    if (toBlur)
#ifdef HAIR_SHADOWS
        Rad.Store2(resBase + 2u * resPlane + 16u + (p.y * Size.x + p.x) * 8u, uint2(testView != 2u && (surfTest & 2048u) == 0u ? PackR11G11B10(addD) : 0u, Frame + 1u));
#else
        Rad.Store2(resBase + 2u * resPlane + 16u + (p.y * Size.x + p.x) * 8u, uint2(testView != 2u ? PackR11G11B10(addD) : 0u, Frame + 1u));
#endif
    if (toBlur && skin)
        addS *= DlSkinShare;  // 0.106.2: the shine by the same share as the light under it, or skin turns grey
    const float3 add0 = onChar ? float3(0.0f, 0.0f, 0.0f) : addD;
    const float3 add1 = onChar ? addS + (toBlur ? float3(0.0f, 0.0f, 0.0f) : addD) : addS;
    if (any(add0 > 0.0f) && testView != 2u)
        Out.Store(addr, PackR11G11B10(rt0Before + add0));
    if (any(add1 > 0.0f) && testView != 2u)
        Rad.Store(addr, PackR11G11B10(rt1Before + add1));
    if (overTile)
        Out.Store(addr, PackR11G11B10((rt0Before + addD) * float3(1.0f, 0.2f, 0.2f) + float3(0.15f, 0.0f, 0.0f)));
    // 0.98.0 (developer view): the surface types the lamp shader tells apart, in flat colours; plain surfaces (0) dimmed
    if ((surfTest & 16u) != 0u)
    {
        const float3 kMark = drawnType == 5u ? float3(0.0f, 0.6f, 0.6f) : drawnType == 2u ? float3(0.0f, 0.6f, 0.0f)
            : drawnType == 4u ? float3(0.6f, 0.0f, 0.6f) : drawnType == 3u ? float3(0.6f, 0.0f, 0.0f)
            : (drawnType == 1u || drawnType == 8u) ? float3(0.6f, 0.6f, 0.0f) : float3(0.6f, 0.6f, 0.6f);
        const float3 lumBefore = drawnType == 0u ? 0.25f : 0.1f;
        Out.Store(addr, PackR11G11B10(UnpackR11G11B10(Out.Load(addr)) * lumBefore));
        Rad.Store(addr, PackR11G11B10(UnpackR11G11B10(Rad.Load(addr)) * lumBefore + (drawnType == 0u ? 0.0f.xxx : kMark)));
    }
    if ((surfTest & 256u) != 0u && sideOn)  // 0.99.2 (developer view): red = how much of the bounce light is taken away, grey = none
    {
        Out.Store(addr, PackR11G11B10(UnpackR11G11B10(Out.Load(addr)) * 0.1f));
        Rad.Store(addr, PackR11G11B10(UnpackR11G11B10(Rad.Load(addr)) * 0.1f + (sideCopy ? lerp(float3(0.12f, 0.12f, 0.12f), float3(0.8f, 0.0f, 0.0f), sideDark)
            : lerp(float3(0.0f, 0.05f, 0.25f), float3(0.0f, 0.1f, 0.9f), sideDark))));  // 0.99.3: blue = no copy in the RT scene
    }
#ifdef HAIR_SHADOWS
    // 0.102.0 (developer view): what shades skin from within 30 cm. Green = a cutout part (each part its own shade), yellow = a part
    // of another material family, red = a solid part up close that is left out, blue = no copy found here, grey = nothing.
    if ((surfTest & 2048u) != 0u)
    {
        Out.Store(addr, PackR11G11B10(UnpackR11G11B10(Out.Load(addr)) * (drawnType == 3u ? 0.05f : 0.3f)));
        float3 mark = 0.0f;
        if (hairTest)
        {
            const float tone = float((g_closeInst * 2654435769u) >> 30) / 3.0f;
            mark = (g_closeSeen & 1u) != 0u ? float3(0.0f, 0.6f, 0.45f * tone) : (g_closeSeen & 2u) != 0u ? float3(0.6f, 0.5f, 0.0f)
                 : (g_closeSeen & 4u) != 0u ? float3(0.6f, 0.0f, 0.0f) : g_partSelf == 0xFFFFFFFEu ? float3(0.0f, 0.05f, 0.5f) : float3(0.12f, 0.12f, 0.12f);
        }
        Rad.Store(addr, PackR11G11B10(UnpackR11G11B10(Rad.Load(addr)) * (drawnType == 3u ? 0.05f : 0.3f) + mark));
    }
#endif
    if (FadeEnd < 0.0f && g_lampPixelOnChar)  // 0.90.2: into RT1, which Composite adds on skin too
        Rad.Store(addr, PackR11G11B10(UnpackR11G11B10(Rad.Load(addr)) + float3(0.0f, 0.25f, 0.0f)));
    // 0.5.255: debug record at the screen centre, after the image in Out (read back, logged with the Numpad . probe)
    if (all(p == Size / 2))
    {
        const uint dbg = PitchBytes * Size.y;
        Out.Store4(dbg, uint4(0x4C415044u, asuint(addD)));
        Out.Store4(dbg + 16, asuint(float4(addS, rt0Before.x)));
        Out.Store4(dbg + 32, asuint(float4(rt0Before.yz, UnpackR11G11B10(Out.Load(addr)).xy)));
        Out.Store4(dbg + 48, asuint(float4(UnpackR11G11B10(Out.Load(addr)).z, rt1Before)));
        Out.Store4(dbg + 64, asuint(float4(UnpackR11G11B10(Rad.Load(addr)), albedo.x)));
        Out.Store4(dbg + 80, asuint(float4(albedo.yz, f0.xy)));
        Out.Store4(dbg + 96, asuint(float4(f0.z, rough, metal, float(GType[g] & 15u))));
        Out.Store4(dbg + 112, asuint(float4(skin ? 1.0f : 0.0f, float(skinPacked), skinR1, skinR2)));  // 0.54.0
    }
}

// 0.4.3: copies the game's lamp list on the GPU, at the moment its lighting table is bound (the buffers are not
// CPU-reachable): LightRows (b3) and LightCounts (t11 space1) are bound straight at the game's addresses. Out = our slot:
// [0, 65536) lamp records, [65536, 65584) index ranges, [65760, 65808) the same ranges with point/box/spot emptied (the
// game's lighting table is pointed there while RT lamps run; 65760 = 48 x 1370, a whole structure element).
[numthreads(256, 1, 1)]
void LightCopy(uint3 tid : SV_DispatchThreadID)
{
    const uint i = tid.x;
    if (i < 4096)
        Out.Store4(i * 16, asuint(LightRows[i]));
    if (i < 12)
    {
        const uint v = LightCounts.Load(i * 4);
        Out.Store(65536 + i * 4, v);
        Out.Store(65760 + i * 4, i < 6 ? 0u : v);
    }
}

// 0.76.0 (P75): builds the lamp grid (see LampCellAt) from the copy LightCopy just wrote, all inside Out. Mode 0 = no
// grid this frame (clears the header), 1 = header, 2 = the cells (6x6x6 groups of 4x4x4).
groupshared uint gsGridLamps[16];
bool LampReaches(uint i, float3 lo, float3 hi)
{
    if (i >= Out.Load(65536 + 8) && i < Out.Load(65536 + 12))
        return true;  // box lamps: everywhere
    const float kk = asfloat(Out.Load(i * 128 + 8));
    const float3 pos = asfloat(Out.Load3(i * 128 + 32));
    const float3 d = pos - clamp(pos, lo, hi);
    return !(kk > 0.0f && kk * dot(d, d) >= 1.001f);
}

[numthreads(4, 4, 4)]
void LampGrid(uint3 gid : SV_GroupID, uint3 gtid : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
    const uint hdr = 65536u + kLampGridAt;
    if (Mode < 2u)
    {
        if (gi == 0u)
        {
            uint n = 0u;
            for (uint t = 0; t < 3; ++t)
            {
                const uint b = min(Out.Load(65536 + t * 8), 512u), e = min(Out.Load(65536 + t * 8 + 4), 512u);
                n += e > b ? e - b : 0u;
            }
            Out.Store4(hdr, uint4(Mode == 1u ? kLampGridMagic : 0u, 0u, n, 0u));
        }
        return;
    }
    if (gi < 16u)
        gsGridLamps[gi] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const float3 glo = (float3(gid * 4u) - float(kLampGridDim / 2u)) * kLampCell;
    for (uint i = gi * 8u; i < gi * 8u + 8u; ++i)
    {
        bool listed = false;
        for (uint t = 0; t < 3; ++t)
            listed = listed || (i >= Out.Load(65536 + t * 8) && i < Out.Load(65536 + t * 8 + 4));
        if (listed && LampReaches(i, glo, glo + 4.0f * kLampCell))
            InterlockedOr(gsGridLamps[i >> 5], 1u << (i & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint3 c = gid * 4u + gtid;
    const float3 lo = (float3(c) - float(kLampGridDim / 2u)) * kLampCell;
    const uint at = hdr + 16u + (c.x + kLampGridDim * (c.y + kLampGridDim * c.z)) * 64u;
    uint total = 0u;
    [loop] for (uint w = 0; w < 16; ++w)
    {
        uint m = gsGridLamps[w], bits = 0u;
        [loop] while (m != 0u)
        {
            const uint b = firstbitlow(m);
            m &= m - 1u;
            if (LampReaches(w * 32u + b, lo, lo + kLampCell))
                bits |= 1u << b;
        }
        Out.Store(at + w * 4u, bits);
        total += countbits(bits);
    }
    if (total != 0u)
        Out.InterlockedAdd(hdr + 4u, total);
}

// ---------------------------------------------------------------- 0.5.0: guide images for DLSS Ray Reconstruction
// Writes, per pixel at the DLSS input size, into Out as four texture footprints (copied into textures by the host):
//   region 0: diffuse albedo, RGBA8 (pitch = PitchBytes)           = albedo x (1 - metalness), linear
//   region 1: specular albedo, RGBA8 (pitch = PitchBytes)          = F0 x A + B from the game's split-sum LUT
//   region 2: normal + roughness, RGBA16F (pitch = RrPitch8)       = world normal xyz, linear roughness w
//   region 3: specular hit distance, R32F (pitch = PitchBytes)     = world distance of a mirror ray (1000 if it escapes)
// Region offsets: RrOffset1..3 (bytes, 512-aligned), passed in reused constant fields.
#define RrPitch8  GlassDepthIndex
#define RrOffset1 GlassMomentIndex
#define RrOffset2 SmoothTypes
#define RrOffset3 Mode

uint PackUnorm4(float4 v)
{
    const uint4 q = uint4(saturate(v) * 255.0f + 0.5f);
    return q.x | (q.y << 8) | (q.z << 16) | (q.w << 24);
}

// 0.24.13: is there a roof over the camera? Nine rays up, 60 m, in a pass of its own, run only once ray tracing has faded
// in. 0.6.153 had these rays inside DlShade and the GPU hung on its first frame. The answer goes into the lamp pass's debug
// tail at +944 (PitchBytes and Size as in the lamp pass).
[numthreads(1, 1, 1)]
void CoverCheck(uint3 tid : SV_DispatchThreadID)
{
    uint hits = 0u;
    [loop] for (uint k = 0; k < 9; ++k)
    {
        const float ang = float(k) * 0.7853982f;
        RayDesc sky;
        sky.Origin = PerSceneRows[0].xyz;
        sky.Direction = k == 8u ? float3(0.0f, 0.0f, 1.0f) : normalize(float3(cos(ang) * 0.5f, sin(ang) * 0.5f, 1.0f));
        sky.TMin = 0.3f;
        sky.TMax = 60.0f;
        RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
        q.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, sky);
        q.Proceed();
        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
            ++hits;
    }
    Out.Store4(PitchBytes * Size.y + 944u, uint4(0x524F4F46u, Frame, hits, 0u));
}

[numthreads(8, 8, 1)]
void RrGuides(uint3 tid : SV_DispatchThreadID)
{
    const uint2 p = tid.xy;
    if (p.x >= Size.x || p.y >= Size.y)
        return;
    const uint a4 = p.y * PitchBytes + p.x * 4;
    const uint a8 = RrOffset2 + p.y * RrPitch8 + p.x * 8;
    uint2 gs;
    GDepth.GetDimensions(gs.x, gs.y);
    const float2 uv = (float2(p) + 0.5f) / float2(Size);
    const uint2 g = min(uint2(uv * float2(gs)), gs - 1);
    const float depth = GDepth[g];
    if (depth <= 0.0f)
    {
        Out.Store(a4, 0u);
        Out.Store(RrOffset1 + a4, 0u);
        Out.Store2(a8, uint2(0u, f32tof16(1.0f) << 16));
        Out.Store(RrOffset3 + a4, asuint(1000.0f));
        return;
    }
    const float3 n = DecodeNormalWorld(GNormal[g].xy);
    float rough, metal;
    GameRoughMetal(g, rough, metal);  // 0.5.108
    const float3 albedo = GAlbedo[g].rgb;
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + WorldDepth(depth) * PerSceneRows[15] + PerSceneRows[16];
    const float3 posRel = h.xyz / h.w;
    const float viewDist = length(posRel);
    const float3 v = -posRel / max(viewDist, 1e-4f);
    const float ndv = saturate(dot(n, v));
    const float3 f0 = lerp(0.04f.xxx, albedo, metal);
    const float2 ab = BrdfLut.SampleLevel(LinearClamp, float2(ndv, clamp(rough, 0.045f, 0.95f)), 0).xy;

    Out.Store(a4, PackUnorm4(float4(albedo * (1.0f - metal), 1.0f)));
    Out.Store(RrOffset1 + a4, PackUnorm4(float4(f0 * ab.x + ab.y, 1.0f)));
    Out.Store2(a8, uint2(f32tof16(n.x) | (f32tof16(n.y) << 16), f32tof16(n.z) | (f32tof16(rough) << 16)));

    // Specular hit distance: one mirror ray (solid geometry, no alpha test: a guide, not an image).
    RayDesc ray;
    ray.Origin = PerSceneRows[0].xyz + posRel + n * (0.05f + viewDist * 0.002f);
    ray.Direction = reflect(-v, n);
    ray.TMin = 0.0f;
    ray.TMax = 1000.0f;
    // 0.49.8: no FORCE_OPAQUE here. Direct3D does not allow it together with CULL_NON_OPAQUE; this ray is solid-only.
    RayQuery<RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE> q;
    q.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, ray);
    q.Proceed();
    const float hit = q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? q.CommittedRayT() : 1000.0f;
    Out.Store(RrOffset3 + a4, asuint(hit));
}

// 0.6.106: one thread per 8x8 pixel block, a different pixel of it each frame (all 64 in 64 frames). Dispatched only with
// last frame's image bound (Flags bit 8). Rad is the reflection buffer in one and the GI buffer in the other.
bool ScreenLearnPixel(uint2 block, out uint2 p)
{
    const uint k = (GiHashU(block.x * 0x9E3779B1u ^ block.y * 0x85EBCA77u) + Frame) % 64u;
    p = block * 8u + uint2(k & 7u, k >> 3);
    return all(p < Size) && (Flags & 256u) != 0u;
}

[numthreads(8, 8, 1)]
void ScreenLearnRefl(uint3 tid : SV_DispatchThreadID)
{
    uint2 p;
    uint inst;
    float3 c;
    if (ScreenLearnPixel(tid.xy, p) && ScreenSeen(p, inst, c))
        ScreenGlowBlend(ReflGlowAddr(inst), inst, c);
}

[numthreads(8, 8, 1)]
void ScreenLearnGi(uint3 tid : SV_DispatchThreadID)
{
    uint2 p;
    uint inst;
    float3 c;
    if (ScreenLearnPixel(tid.xy, p) && ScreenSeen(p, inst, c))
    {
        ScreenGlowBlend(GiGlowAddr(inst), inst, c);
        EmNote(inst);  // into the screens-as-lights list
    }
}

// 0.6.109/0.6.110 (P7): RT lamp shadows in the game's fog. Runs right after the game's fog lamp pass
// (VolumetricLightingProcessLights) on the volume it just wrote. Has its own root signature (Reflections.cpp,
// RecordFogShadow). The fog constants are the game's own 256-byte block; the froxel position follows that shader.
cbuffer FogData : register(b4)
{
    uint4  FogDim;    // xyz = volume size (256 x 192 x 96)
    float4 FogZ;      // x = slice exponent, y = nearest, z = farthest, w = camera near
    float4 FogCamFar; // x = camera far
};
RWTexture3D<float4> FogVol : register(u3);

// Mode 2 (test view): blocked light turns red.
float3 AirShadowed(float3 c, float vis)
{
    const float3 shadowed = c * lerp(1.0f, vis, 0.85f);
    if (Mode != 2u)
        return shadowed;
    const float lum = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
    return lerp(float3(max(1.0f, 4.0f * lum), 0.0f, 0.0f), c, vis);
}

float FogRand(inout uint st)
{
    st = st * 747796405u + 2891336453u;
    uint w = ((st >> ((st >> 28) + 4u)) ^ st) * 277803737u;
    w = (w >> 22) ^ w;
    return float(w >> 8) * (1.0f / 16777216.0f);
}

[numthreads(8, 8, 4)]
void FogShadow(uint3 id : SV_DispatchThreadID)
{
    if (any(id >= FogDim.xyz))
        return;
    const float4 v = FogVol[id];
    if (!(max(v.r, max(v.g, v.b)) > 1e-6f))
        return;
    const float2 uv = (float2(id.xy) + 0.5f) / float2(FogDim.xy);
    const float w = (float(id.z) + 0.5f) / float(FogDim.z);
    const float viewZ = FogZ.y + (FogZ.z - FogZ.y) * pow(w, FogZ.x);
    if (!(viewZ > 0.0f) || viewZ > 60.0f)  // cells grow with distance: beyond this a shadow can't be seen in them
        return;
    const float depth = (FogCamFar.x * FogZ.w / viewZ - FogZ.w) / (FogCamFar.x - FogZ.w);
    const float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    const float4 h = ndc.x * PerSceneRows[13] + ndc.y * PerSceneRows[14] + depth * PerSceneRows[15] + PerSceneRows[16];
    const float3 posRel = h.xyz / h.w;
    const float3 f = normalize(PerSceneRows[16].xyz);
    const float3 rr = normalize(PerSceneRows[13].xyz - dot(PerSceneRows[13].xyz, f) * f);
    const float3 uu = cross(rr, f);
    const float3 P = float3(dot(posRel, rr), dot(posRel, uu), dot(posRel, f));

    // Two lamps picked in proportion to the light they give this cell (two independent weighted reservoirs).
    uint rng = id.x * 1973u + id.y * 9277u + id.z * 26699u + Frame * 104729u;
    const float3 lw = float3(0.2126f, 0.7152f, 0.0722f);
    float total = 0.0f;
    float3 pickL[2] = { float3(0, 0, 1), float3(0, 0, 1) };
    float pickR[2] = { 0.0f, 0.0f };
    [loop] for (uint type = 0; type < 3; ++type)
    {
        const uint b = min(LightCounts.Load(type * 8), 512u), e = min(LightCounts.Load(type * 8 + 4), 512u);
        [loop] for (uint i = b; i < e; ++i)
        {
            if (type != 1u)
            {
                const float kk = asfloat(asuint(LightRows[i * 8].z));
                const float3 dd = LightRows[i * 8 + 2].xyz - P;
                if (kk > 0.0f && kk * dot(dd, dd) >= 1.0f)
                    continue;
            }
            DlLight l;
            if (!DlLoad(i, l) || IsCameraLamp(type, l.pos, l.axis))
                continue;
            float3 L;
            float range;
            const float weight = dot(l.colour, lw) * DlAtten(type, l, P, L, range);
            if (!(weight > 0.0f) || !isfinite(weight) || !all(isfinite(L)))
                continue;
            total += weight;
            [unroll] for (uint k = 0; k < 2; ++k)
                if (FogRand(rng) * total < weight)
                {
                    pickL[k] = L;
                    pickR[k] = range;
                }
        }
    }
    if (!(total > 1e-3f))
        return;
    float vis = 0.0f;
    [unroll] for (uint k = 0; k < 2; ++k)
    {
        float seen = 1.0f;
        if (pickR[k] > 0.1f)
        {
            RayDesc ray;
            ray.Origin = PerSceneRows[0].xyz + posRel;
            ray.Direction = rr * pickL[k].x + uu * pickL[k].y + f * pickL[k].z;
            ray.TMin = 0.05f;
            ray.TMax = min(pickR[k], 100.0f);
            RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
            rq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, ray);
            rq.Proceed();
            if (rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
                seen = 0.0f;
        }
        vis += 0.5f * seen;
    }
    // The volume also holds sun and ambient light, which this can't separate, so a fully blocked cell keeps 15%.
    FogVol[id] = float4(AirShadowed(v.rgb, vis), v.a);
}

// 0.6.114 (P7): RT lamp shadows on steam and dust. The game lights particles into a texture (one square tile per puff,
// ParticleComputeLightingLevel0-3: 8, 16, 32, 64 px). Run right after each of those passes with its own indirect
// arguments, so the same puffs are visited: trace from the puff's centre and dim its tile. Position as that shader does it.
cbuffer SteamData : register(b5)
{
    uint4 SteamC;     // the game's first four constants: tiles per row and the y offsets
    uint  SteamLevel; // 0..3
};
StructuredBuffer<uint> SteamList      : register(t0, space3);  // group -> entry
StructuredBuffer<uint> SteamIndex     : register(t1, space3);  // entry -> particle
ByteAddressBuffer      SteamParticles : register(t2, space3);  // 80 B: +0 position, +64 emitter
ByteAddressBuffer      SteamEmitters  : register(t3, space3);  // 112 B: +0 position, +16 flags, +20 transform
ByteAddressBuffer      SteamXforms    : register(t4, space3);  // 32 B: quaternion, +16 translation, +28 scale
RWTexture2D<float4>    SteamLight     : register(u4);
groupshared float g_steamVis;

float SteamVisibility(float3 W)
{
    const float3 posRel = W - PerSceneRows[0].xyz;
    if (!(dot(posRel, posRel) < 80.0f * 80.0f))
        return 1.0f;
    const float3 f = normalize(PerSceneRows[16].xyz);
    const float3 rr = normalize(PerSceneRows[13].xyz - dot(PerSceneRows[13].xyz, f) * f);
    const float3 uu = cross(rr, f);
    const float3 P = float3(dot(posRel, rr), dot(posRel, uu), dot(posRel, f));
    // The four strongest lamps at the puff get rays (no random picks: particles have no smoothing, noise would flicker).
    const float3 lw = float3(0.2126f, 0.7152f, 0.0722f);
    float total = 0.0f;
    float topW[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float topR[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    float3 topL[4] = { float3(0, 0, 1), float3(0, 0, 1), float3(0, 0, 1), float3(0, 0, 1) };
    [loop] for (uint type = 0; type < 3; ++type)
    {
        const uint b = min(LightCounts.Load(type * 8), 512u), e = min(LightCounts.Load(type * 8 + 4), 512u);
        [loop] for (uint i = b; i < e; ++i)
        {
            if (type != 1u)
            {
                const float kk = asfloat(asuint(LightRows[i * 8].z));
                const float3 dd = LightRows[i * 8 + 2].xyz - P;
                if (kk > 0.0f && kk * dot(dd, dd) >= 1.0f)
                    continue;
            }
            DlLight l;
            if (!DlLoad(i, l) || IsCameraLamp(type, l.pos, l.axis))
                continue;
            float3 L;
            float range;
            const float weight = dot(l.colour, lw) * DlAtten(type, l, P, L, range);
            if (!(weight > 0.0f) || !isfinite(weight) || !all(isfinite(L)))
                continue;
            total += weight;
            uint weakest = 0;
            [unroll] for (uint t = 1; t < 4; ++t) if (topW[t] < topW[weakest]) weakest = t;
            if (weight > topW[weakest])
            {
                topW[weakest] = weight;
                topL[weakest] = L;
                topR[weakest] = range;
            }
        }
    }
    if (!(total > 1e-3f))
        return 1.0f;
    static const float3 kSpread[3] = { float3(0.0f, 0.0f, 0.0f), float3(0.3f, 0.2f, -0.1f), float3(-0.3f, -0.2f, 0.1f) };
    float blocked = 0.0f;
    [loop] for (uint t = 0; t < 4; ++t)
    {
        if (!(topW[t] > 0.03f * total) || topR[t] <= 0.4f)
            continue;
        float hit = 0.0f;
        [unroll] for (uint k = 0; k < 3; ++k)
        {
            RayDesc ray;
            ray.Origin = W + kSpread[k];
            ray.Direction = rr * topL[t].x + uu * topL[t].y + f * topL[t].z;
            ray.TMin = 0.05f;
            ray.TMax = min(topR[t], 100.0f);
            RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> rq;
            rq.TraceRayInline(Scene, RAY_FLAG_NONE, kSolidMask, ray);
            rq.Proceed();
            if (rq.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
                hit += 1.0f / 3.0f;
        }
        blocked += topW[t] * hit;
    }
    return saturate(1.0f - blocked / total);
}

void SteamTile(uint group, uint local, uint2 tid)
{
    const uint level = SteamLevel;
    const uint shift = 3u + level;                       // tile size 8, 16, 32, 64
    const uint particle = level < 2u ? group : group >> (level == 2u ? 2u : 4u);
    if (local == 0u)
    {
        const uint idx = SteamIndex[SteamList[particle]];
        const uint at = idx * 80u;
        const uint em = SteamParticles.Load(at + 64u) * 112u;
        float3 W = asfloat(SteamParticles.Load3(at)) + asfloat(SteamEmitters.Load3(em));
        if (SteamEmitters.Load(em + 16u) & 512u)
        {
            const uint x = SteamEmitters.Load(em + 20u) * 32u;
            const float4 q = asfloat(SteamXforms.Load4(x));
            const float3 v = W * asfloat(SteamXforms.Load(x + 28u));
            W = v + 2.0f * cross(q.xyz, cross(q.xyz, v) + q.w * v) + asfloat(SteamXforms.Load3(x + 16u));
        }
        g_steamVis = all(isfinite(W)) ? SteamVisibility(W) : 1.0f;
    }
    GroupMemoryBarrierWithGroupSync();
    if (!(g_steamVis < 0.999f))
        return;
    const uint perRow = (SteamC.x >> shift) & ((1u << (16u - shift)) - 1u);
    if (perRow == 0u)
        return;
    const uint y = level < 2u ? SteamC.y : SteamC.z;
    const uint y0 = (level & 1u) ? (y >> 16) : (y & 0xFFFFu);
    uint2 px = uint2((particle % perRow) << shift, ((particle / perRow) << shift) + y0) + tid;
    if (level == 2u)
        px += uint2((group << 4) & 16u, (group << 3) & 16u);
    else if (level == 3u)
        px += uint2((group << 4) & 48u, (group << 2) & 48u);
    const float4 c = SteamLight[px];
    SteamLight[px] = float4(AirShadowed(c.rgb, g_steamVis), c.a);
}

[numthreads(8, 8, 1)]
void SteamShadow8(uint3 g : SV_GroupID, uint local : SV_GroupIndex, uint3 tid : SV_GroupThreadID) { SteamTile(g.x, local, tid.xy); }

[numthreads(16, 16, 1)]
void SteamShadow16(uint3 g : SV_GroupID, uint local : SV_GroupIndex, uint3 tid : SV_GroupThreadID) { SteamTile(g.x, local, tid.xy); }

