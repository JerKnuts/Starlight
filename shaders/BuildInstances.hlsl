// Turns Starfield's instance records into D3D12_RAYTRACING_INSTANCE_DESCs for the TLAS.
// Layouts (RT_FINDINGS.md "Record layouts"):
//   instance record (96 B): +4 firstTransform | bones << 24, +16 quaternion xyzw, +32 translation xyz, +44 uniform scale
//   LOD entry (20 B, 4 per instance): +0 draw bucket (bits 13..27 = material index), +4 mesh index
//     and bits 0..4 = material type (0 = standard -> CommonMaterialEntry, 3 = vegetation)
//   CommonMaterialEntry (288 B): +276 opacity texture heap index (0 = none); vegetation entry (368 B): +272
//   mesh record (52 B): +0 position handle (bit 30 = scale x2), +48 position scale
// BLAS vertices are R16G16B16A16_SNORM (int16 / 32767), so the instance transform re-applies 32767.

ByteAddressBuffer   Instances : register(t0);
ByteAddressBuffer   Lods      : register(t1);
ByteAddressBuffer   Meshes    : register(t2);
ByteAddressBuffer   BlasAddr  : register(t3);  // uint64 BLAS GPU address per mesh index, 0 = none
ByteAddressBuffer   Materials : register(t4);  // 0.1.23: CommonMaterialEntry[MaterialCount]
ByteAddressBuffer   VegMaterials : register(t5);  // 0.1.23: vegetation material entries [VegMaterialCount]
RWByteAddressBuffer Out       : register(u0);  // D3D12_RAYTRACING_INSTANCE_DESC[Limit]
RWByteAddressBuffer Counter   : register(u1);  // 0.2.2: active instance count (compaction)
// 0.2.32: skinned characters. SkinSlots: [slot * 4] = instance record index (0xFFFFFFFF = free),
// [1024 + slot * 8] (0.6.86; was 512, 256 slots) = uint64 BLAS address (that slot's skinned BLAS, built this frame). SkinCands: skinned instances
// near the camera, for the CPU to assign slots: [0] = count, entries at 16 + i * 16 = (instance, mesh, distance, 0).
ByteAddressBuffer   SkinSlots : register(t6);
// 0.37.24: the game's per-instance bounds (scene table +3, 32 B: centre, flags at +12, extents, radius), read by its own
// GPU culling next to the instance record.
ByteAddressBuffer   GameBounds : register(t7);
RWByteAddressBuffer SkinCands : register(u2);
static const uint kSkinCandidates = 4096;  // 0.42.8: was 2048, full at a research station (must match Blas.cpp)

cbuffer Params : register(b0)
{
    uint InstanceCount;  // descriptors to write (= TLAS NumDescs)
    uint InstanceRecords;  // instance records readable in Instances
    uint LodRecords;     // LOD entries readable in Lods
    uint MeshCount;      // mesh records readable in Meshes (and entries in BlasAddr)
    float MaxExtent;     // instances whose max half-extent (world units) exceeds this are left out (sky/planet shells)
    uint MaterialCount;  // 0.1.23: material entries readable in Materials (0 = treat everything as opaque)
    uint AlphaTest;      // 0.1.23: bit 0 = mark instances with an opacity texture non-opaque (alpha tested in the shadow pass)
                         // 0.2.44: bit 1 = glass separation (glass gets InstanceMask 0x02, everything else 0x01)
    uint VegMaterialCount;
    uint Pass;           // 0.2.2: 0 = reset the counter, 1 = compact active instances, 2 = null the unused tail
    uint Limit;          // 0.2.2: TLAS NumDescs (descriptors [0, Limit) are read by the build)
    float CullDistance;  // 0.2.3: leave out instances whose nearest point is farther than this from the camera (0 = off)
    float SkinRadius;    // 0.2.32: skinned instances within this distance become candidates (0 = no skinned instances)
    uint  SkinSlotCount; // 0.2.32: slots in SkinSlots
    float MinAngle;      // 0.6.0 work (0.5.100): leave out rigid objects whose bounding radius / distance is below this (0 = off)
    uint  UseSolidBits;  // 0.5.126: bit 0 = SolidBits is bound; 0.5.172: bits 1+ = watched record + 1 (0 = none)
    uint  UsePhantomBits;  // 0.5.134: 1 = PhantomBits is bound
    // 0.33.0: the automatic slowdown test (soak monitor). Records [LeaveFrom, LeaveTo) are left out, or only listed
    // (LeaveKinds bit 4). LeaveKinds: bit 0 = big objects near the camera, bit 1 = alpha-tested, bit 2 = kinds the main
    // rays don't trace, bit 3 = list the big objects near the camera, bit 4 = list the records of the range.
    uint  LeaveFrom;
    uint  LeaveTo;
    uint  LeaveKinds;
    uint  Spare19;       // 0.104.3: was OwnBodyRadius (0.99.4)
};
// 0.5.134: 1 bit per record: objects the game doesn't draw (phantom detector in the sun pass).
RWByteAddressBuffer PhantomBits : register(u4);
// 0.5.126: 1 bit per record: glass-tagged objects the game draws as solid surfaces (from the glass pass's scores).
RWByteAddressBuffer SolidBits : register(u3);

cbuffer PerScene : register(b1) { float4 PerSceneRows[1]; };  // 0.2.3: row 0 = camera world position

static const uint kTriangleCullDisable = 0x1;  // D3D12_RAYTRACING_INSTANCE_FLAG_TRIANGLE_CULL_DISABLE
static const uint kForceNonOpaque = 0x8;       // D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE

// 0.5.102: duplicate check. Two hash tables after the near-camera dump in Counter: one keyed on place (position and
// rotation), one on place + BLAS. Counts at kDupCounts: same mesh at the same place, and any mesh at a place already taken.
static const uint kHashOff = 4096;
static const uint kHashSlots = 1u << 19;  // per table
static const uint kDupCounts = 4088;
static const uint kStandInOff = 4072;  // 0.107.4: big stand-ins left out at once, counted since start; the last one's record
static const uint kWatchOff = 3200;  // 0.5.172: 64 B about one watched record (diagnostic)
// 0.5.183: detail-swap census. Counts at kLodSwapOff: [kind * 16 + family], kind 0 = LOD entry 0 switched down to one of
// entries 1-3, 1 = back up to a mesh that isn't one of them, 2 = another mesh at the same level (re-streamed into a new
// slot). Rigid records within 150 m of the camera, families 0-15. LodPrev: 8 B per record (entry 0 + 1, entry 1 + 1).
static const uint kLodSwapOff = 3264;
// 0.5.227: meshes wanted near the camera that have no BLAS yet: count at kWantOff, then up to kWantMax mesh indices. Read
// back (Blas.cpp kWantOff) so the CPU checks and queues those meshes first, instead of waiting for the 10-frame scan.
static const uint kWantOff = 3456;
static const uint kWantMax = 150;
static const uint kLodRecords = 1u << 19;
// 0.5.205: 16 B per record: +0 census (entry 0 + 1, entry 1 + 1), +8 soak journal state (mesh in the scene + 1 or 0, info).
RWByteAddressBuffer LodPrev : register(u5);
RWByteAddressBuffer Outdoor : register(u6);  // 0.37.20: 8 B per record: newest and settled hash of its transform while outdoors
// 0.5.216: LodPrev is 32 B per record; +16: the scene hold (AlphaTest bit 6): last traced mesh + 1, sticky kind (bit 0 effect,
// bit 1 set, bits 8-15 frames the new kind has lasted), place hash, frames held on the old mesh.
static const uint kHoldFrames = 120;   // keep the old mesh at most 2 s while the new one's BLAS is built
// 0.5.244: a switch to another mesh that HAS a BLAS waits until the game has asked for it this many frames in a row.
static const uint kSwapDwell = 30;
static const uint kScaleHoldFrames = 30;  // 0.6.26: keep the last scale this many frames when a record's scale reads 0. 0.6.30: 8 -> 30 (0.6.29 soak: 19 objects of material 692 ~43 m away read scale 0 for longer during a detail swap and left the scene, shadows and all)
// 0.37.14: size settle, 16 B per record after the 32 B records: accepted size k, pending size, frames the pending size has held.
static const uint kSettleOff = 32u * kLodRecords;
static const uint kBigSettleFrames = 12;
// 0.87.3: size jump. +12 of the settle slot: 16 bits saying which mesh and place the accepted size belongs to, 16 bits of
// frames that size has been accepted.
static const uint kGrewAfterFrames = 600;  // the size must have held about 10 s before a jump counts against the object
static const float kGrewFactor = 4.0f;
static const uint kStickyFrames = 30;  // a change of kind (effect or not) must last 0.5 s

// 0.5.205: soak monitor scene journal (AlphaTest bit 5). Per record (rigid, first 2^19) the last frame's state is kept in
// LodPrev +8: the mesh in the scene + 1 (0 = left out) and info = mask | hit group << 8 | reason left out << 16 | bit 31 seen.
// A change for an object whose nearest point is within 60 m of the camera is counted at kJournalOff + kind * 4 and the
// first kJournalMax are listed: 48 B each at kJournalOff + 32: record, kind, LOD dword, old mesh + 1 | new mesh + 1, old info,
// new info, distance | radius, camera-relative position. Kinds: 1 joined the scene, 2 left it, 3 switched mesh, 4 ray mask
// changed, 5 hit group changed. Reasons: 1 bad record, 3 no BLAS yet, 4 too big, 5 past the cull distance, 6 too small on screen,
// 7 size jumped (0.87.3).
static const uint kJournalOff = 4096u + 2u * kHashSlots * 4u;
static const uint kJournalMax = 128u;
// 0.33.0: the suspect list in Counter: count at kListOff, then kListMax entries of 48 B at kListOff + 16.
static const uint kListOff = kJournalOff + 8192u;
static const uint kListMax = 192u;
// 0.34.3: always on: how many big objects (>= 27 m across) sit within 60 m of the camera, and their lowest and highest record
// (4 dwords: count, min, max). Read back every frame, so it works when the list does not.
static const uint kBigOff = kListOff + 16u + kListMax * 48u;
// 0.37.18: object dump (probe key): 112 B per compacted slot from kDumpOff + 16. Must match Blas.cpp.
static const uint kDumpOff = 4096u + 2u * kHashSlots * 4u + 8192u + 16384u;
static const uint kDumpMax = 120000u;

void JournalNote(uint id, float3 t, float k, uint cur, uint info)
{
    if (id >= kLodRecords)
        return;
    const uint2 prev = LodPrev.Load2(id * 32u + 8u);  // 0.5.216: 32 B per record
    const uint nowInfo = info | 0x80000000u;
    LodPrev.Store2(id * 32u + 8u, uint2(cur, nowInfo));
    if ((prev.y & 0x80000000u) == 0u)
        return;  // first sighting
    uint kind = 0u;
    if (prev.x == 0u && cur != 0u)
        kind = 1u;
    else if (prev.x != 0u && cur == 0u)
        kind = 2u;
    else if (prev.x != 0u && prev.x != cur)
        kind = 3u;
    else if (prev.x != 0u && (prev.y & 0xFFu) != (info & 0xFFu))
        kind = 4u;
    else if (prev.x != 0u && ((prev.y >> 8) & 0xFFu) != ((info >> 8) & 0xFFu))
        kind = 5u;
    if (kind == 0u || !all(isfinite(t)))
        return;
    const float3 rel = t - PerSceneRows[0].xyz;
    const float dist = length(rel);
    const float radius = k * 1.7320508f;
    if (dist - radius > 60.0f)
        return;
    Counter.InterlockedAdd(kJournalOff + kind * 4u, 1u);
    // 0.5.210: a fixed slot per record (record & 127) instead of a slot from a counter: the 0.5.208/209 logs showed the counter
    // word read back as 0 while the totals next to it counted, and the list stayed empty. Two records that share a slot in
    // the same frame keep the later one; the slots are cleared in pass 0 (kind 0 = empty).
    const uint o = kJournalOff + 32u + (id & (kJournalMax - 1u)) * 48u;
    const uint jb0 = Lods.Load(id * 80u);  // 0.5.213: the traced mesh's bucket, as the classification uses
    const uint jb = jb0;  // 0.5.221: the material the classification uses (entry 0)
    Counter.Store4(o, uint4(id, kind, jb, prev.x));
    Counter.Store4(o + 16u, uint4(cur, prev.y, nowInfo, asuint(dist)));
    Counter.Store4(o + 32u, uint4(asuint(radius), asuint(rel)));
}

uint Pcg(uint v)
{
    const uint s = v * 747796405u + 2891336453u;
    const uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}

// Returns true when the key was already in the table.
bool HashInsert(uint table, uint h)
{
    const uint key = Pcg(h ^ 0x9E3779B9u) | 1u;  // never 0 (empty)
    uint i = h & (kHashSlots - 1u);
    [loop] for (uint n = 0; n < 16u; ++n)
    {
        uint prev;
        Counter.InterlockedCompareExchange(kHashOff + (table * kHashSlots + i) * 4u, 0u, key, prev);
        if (prev == 0u)
            return false;
        if (prev == key)
            return true;
        i = (i + 1u) & (kHashSlots - 1u);
    }
    return false;
}

void WriteNull(uint slot)
{
    const uint o = slot * 64;
    Out.Store4(o + 0, uint4(0, 0, 0, 0));
    Out.Store4(o + 16, uint4(0, 0, 0, 0));
    Out.Store4(o + 32, uint4(0, 0, 0, 0));
    Out.Store4(o + 48, uint4(0, 0, 0, 0));  // mask 0, null BLAS = inactive
}

// 0.37.25: the leftover buffer at u4 (RtReflectDebug.hlsl PhantomScan; must match): votes per run of record numbers.
static const uint kLeftSeen = 65536u + (1u << 21);      // bit per record: counted as drawn
static const uint kLeftGone = kLeftSeen + 65536u;       // bit per record: counted as not drawn
static const uint kLeftRun256 = kLeftGone + 65536u;     // 2048 x { drawn, not drawn }
static const uint kLeftRun1024 = kLeftRun256 + 16384u;  // 512 x { drawn, not drawn }

// A run of 256 is out when more of its records were judged not drawn than drawn (4 at least); one with no drawn record at
// all also goes when its run of 1024 is clearly out.
bool LeftoverRun(uint id)
{
    const uint2 a = PhantomBits.Load2(kLeftRun256 + (id >> 8) * 8u), b = PhantomBits.Load2(kLeftRun1024 + (id >> 10) * 8u);
    return (a.y >= 4u && a.y > a.x) || (a.x == 0u && b.y >= 12u && b.y > 2u * b.x);
}

// 0.49.1: an actor standing on its feet turns only about the vertical (yaw).
bool Upright(float4 q) { return abs(q.x) + abs(q.y) <= 0.03f; }
// The first-person rig follows the view: yaw, then pitch, never a sideways roll (y w = x z). A ragdoll rolls.
bool NoRoll(float4 q) { return abs(q.y * q.w - q.x * q.z) < 0.05f; }
// 0.104.3 (P88): is this skinned part the player's own (third-person) body? `rel` = camera - part. It sits within 0.3 m of the camera
// (sideways) and trails up to about 1.2 m behind at a run; other people get as close as 0.55 m. A radius alone can't tell them apart:
// 1.2 m for everyone took people looked at from close up for the player, and 0.99.4's radius that grew with the speed did so while
// walking up to them (their shadows went out and came back; owner's video). So a part that was right at the camera is remembered
// (LodPrev +20 bit 15) and stays the player's out to 1.3 m; anything else only within 0.5 m.
// 0.105.0: people come as close as 0.4 m when the player bumps into them. In first person the game never draws the player's own body and
// does draw the people in view ([chardark] parts lists, 0.99.3), so there a part it draws is somebody else. Third person as before.
static const float kOwnSet = 0.35f, kOwnNear = 0.5f, kOwnKeep = 1.3f;
bool OwnCan(uint id, float3 rel, float4 q)
{
    return rel.z > -0.6f && rel.z < 2.5f && Upright(q) && ((AlphaTest & 0x80000000u) != 0u || (Lods.Load(id * 80u + 8u) & 0x40000000u) == 0u);
}
bool OwnKeep(uint id, float3 rel, float4 q)
{
    if (!OwnCan(id, rel, q))
        return false;
    const float d = length(rel.xy);
    return d < kOwnSet || (d < kOwnKeep && (AlphaTest & 64u) != 0u && id < kLodRecords && (LodPrev.Load(id * 32u + 20u) & 0x8000u) != 0u);
}
bool OwnPart(uint id, float3 rel, float4 q)
{
    return OwnKeep(id, rel, q) || (length(rel.xy) < kOwnNear && OwnCan(id, rel, q));
}

[numthreads(64, 1, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    const uint id = tid.x;
    // 0.64.0: near-first mesh building after a load. u0 is here a uint per mesh: the distance (float bits) from the camera
    // to the nearest rigid record that uses the mesh. Pass 3 clears it, pass 4 fills it. No other binding is touched.
    if (Pass == 3)
    {
        if (id < MeshCount)
            Out.Store(id * 4u, 0xFFFFFFFFu);
        return;
    }
    if (Pass == 4)
    {
        if (id >= InstanceRecords || id * 4u >= LodRecords || (Instances.Load(id * 96 + 4) >> 24) != 0u)
            return;
        const float3 p = asfloat(Instances.Load3(id * 96 + 32));
        if (!all(isfinite(p)))
            return;
        const uint lb = id * 80;
        const bool entry1 = (Lods.Load(lb) & 0x1Fu) == 3u || (AlphaTest & 4u) != 0u;  // the mesh the scene will trace
        const uint mesh = Lods.Load(lb + (entry1 ? 24u : 4u));
        if (mesh >= MeshCount)
            return;
        float radius = 0.0f;
        if ((AlphaTest & 0x2000u) != 0u)
        {
            const float r = asfloat(GameBounds.Load(id * 32 + 28));
            if (isfinite(r))
                radius = clamp(r, 0.0f, 200.0f);
        }
        const float d = max(length(p - PerSceneRows[0].xyz) - radius, 0.0f);
        if (isfinite(d))
            Out.InterlockedMin(mesh * 4u, asuint(d));
        return;
    }
    if (Pass == 0)
    {
        if ((AlphaTest & 8u) != 0u && id < 2u * kHashSlots)  // 0.5.201: diagnostics only (audit M3)
            Counter.Store(kHashOff + id * 4u, 0u);  // 0.5.102
        if ((AlphaTest & 0x1000u) != 0u && id < 16384u)  // 0.37.25: and its votes per record and per run
        {
            PhantomBits.Store(kLeftSeen + id * 4u, 0u);
            PhantomBits.Store(kLeftGone + id * 4u, 0u);
            if (id < 4096u)
                PhantomBits.Store(kLeftRun256 + id * 4u, 0u);
            if (id < 1024u)
                PhantomBits.Store(kLeftRun1024 + id * 4u, 0u);
        }
        if ((AlphaTest & 0x1000u) != 0u && id < (1u << 19))  // 0.37.22: just walked in: the indoor detector starts clean
        {
            PhantomBits.Store(65536u + id * 4u, 0u);
            if (id < 16384u)
                PhantomBits.Store(id * 4u, 0u);
        }
        if ((AlphaTest & 32u) != 0u && id < kJournalMax / 2u)  // 0.5.210: empty the journal slots (two per thread)
        {
            Counter.Store(kJournalOff + 32u + (id * 2u) * 48u + 4u, 0u);
            Counter.Store(kJournalOff + 32u + (id * 2u + 1u) * 48u + 4u, 0u);
        }
        if (id == 0)
        {
            Counter.Store4(0, uint4(0u, 0u, 0u, 0u));  // active count, glass count (0.2.44), player instances (0.2.67), size-culled (0.5.100)
            Counter.Store(16, 0u);                  // 0.5.66: near-camera dump count
            Counter.Store3(20, uint3(0u, 0u, 0u));  // 0.5.101: breakdown counters 20..63
            Counter.Store4(32, uint4(0u, 0u, 0u, 0u));
            Counter.Store4(48, uint4(0u, 0u, 0u, 0u));
            Counter.Store2(kDupCounts, uint2(0u, 0u));
            Counter.Store(kWantOff, 0u);  // 0.5.227
            Counter.Store4(kWatchOff, uint4(0u, 0u, 0u, 0u));  // 0.5.172
            Counter.Store4(kWatchOff + 48, uint4(0u, 0u, 0u, 0u));
            [unroll] for (uint z = 0; z < 12u; ++z)
                Counter.Store4(kLodSwapOff + z * 16u, uint4(0u, 0u, 0u, 0u));  // 0.5.183
            if ((AlphaTest & 32u) != 0u)
            {
                Counter.Store4(kJournalOff, uint4(0u, 0u, 0u, 0u));  // 0.5.205: soak journal header
                Counter.Store4(kJournalOff + 16u, uint4(0u, 0u, 0u, 0u));
            }
            SkinCands.Store(0, 0u);
            Counter.Store(kListOff, 0u);  // 0.33.0; 0.37.0: every frame (the list is always on, like the big-object counter next to it)
            Counter.Store4(kBigOff, uint4(0u, 0xFFFFFFFFu, 0u, 0u));  // 0.34.3
        }
        return;
    }
    if (Pass == 2)
    {
        // Null every descriptor past the compacted ones.
        if (id < Limit && id >= Counter.Load(0))
            WriteNull(id);
        return;
    }
    // 0.37.20: leftovers. Entering MAST from the city, ~87,000 of the city's records stayed in the game's table, unchanged and
    // never drawn (owner's two object lists, 10,700 vs 98,500), and reflections showed them: dark shapes on floors, blobs in
    // windows. While outdoors, remember what each slot holds (bit 10, every 30 builds;
    // the last two are kept); indoors (bit 11) a record that still holds exactly that is left out.
    if (id < InstanceCount && id < (1u << 19) && (AlphaTest & 0xC00u) != 0u)
    {
        const uint4 a = Instances.Load4(id * 96 + 16), c = Instances.Load4(id * 96 + 32);
        uint h = 2166136261u;
        [unroll] for (uint k0 = 0u; k0 < 4u; ++k0) h = (h ^ a[k0]) * 16777619u;
        [unroll] for (uint k1 = 0u; k1 < 4u; ++k1) h = (h ^ c[k1]) * 16777619u;
        h |= 1u;
        if ((AlphaTest & 0x400u) != 0u)
            Outdoor.Store2(id * 8u, uint2(h, Outdoor.Load(id * 8u)));
        else if (any(Outdoor.Load2(id * 8u) == h.xx))  // 0.37.21: either of the two newest, not only the older
            return;
    }
    if (id >= InstanceCount)
        return;
    // 0.37.24: the two "never drawn" rules from the game's own culling (GPUCulling CS): record bit 24, and bounds flag bit 1
    // without bit 0. Indoors with leftovers dropped (0x800) and the bounds bound (0x2000); rigid records only.
    if ((AlphaTest & 0x2800u) == 0x2800u && (Instances.Load(id * 96 + 4) >> 24) == 0u &&
        ((Instances.Load(id * 96) & 0x1000000u) != 0u || (GameBounds.Load(id * 32 + 12) & 3u) == 2u))
        return;

    // 0.5.183: detail-swap census (see kLodSwapOff). 0.5.201: only with diagnostics on (AlphaTest bit 3, bVerboseLog; audit M3).
    if ((AlphaTest & 8u) != 0u && id < kLodRecords && id < InstanceRecords && id * 4 < LodRecords)
    {
        const uint lb = id * 80;
        const uint m0 = Lods.Load(lb + 4), e1 = Lods.Load(lb + 24), e2 = Lods.Load(lb + 44), e3 = Lods.Load(lb + 64);
        const uint2 prev = LodPrev.Load2(id * 32);  // 0.5.205: 16 B per record; 0.5.216: 32 B
        if (prev.x != 0u && prev.y == e1 + 1u && prev.x != m0 + 1u && (Instances.Load(id * 96 + 4) >> 24) == 0u)
        {
            const float3 tp = asfloat(Instances.Load3(id * 96 + 32));
            const uint fam = Lods.Load(lb) & 0x1Fu;
            if (fam < 16u && all(isfinite(tp)) && length(tp - PerSceneRows[0].xyz) < 150.0f)
            {
                const uint pm = prev.x - 1u;
                const bool nowLow = m0 == e1 || m0 == e2 || m0 == e3;
                const bool wasLow = pm == e1 || pm == e2 || pm == e3;
                const uint kind = (nowLow && !wasLow) ? 0u : ((!nowLow && wasLow) ? 1u : 2u);
                Counter.InterlockedAdd(kLodSwapOff + (kind * 16u + fam) * 4u, 1u);
            }
        }
        LodPrev.Store2(id * 32, uint2(m0 + 1u, e1 + 1u));
    }

    bool valid = id < InstanceRecords && id * 4 < LodRecords;
    uint watchMesh = 0xFFFFFFFFu;  // 0.5.172
    float4 q = 0;
    float3 t = 0;
    float s = 0;
    uint2 blas = 0;
    float k = 0;
    bool glass = false;   // 0.2.44
    bool effect = false;  // 0.2.64
    bool glowCard = false, screen = false;  // 0.5.121
    bool window = false;  // 0.5.142
    bool fam12 = false;   // 0.5.153: family 12 (phantom detector mode 2)
    bool fam6 = false;    // 0.6.39: family 6 (stand-ins and occluder quads; phantom detector mode 2)
    bool water = false;   // 0.5.236: water tiles get mask 0x40 (RT water reflections find the surface with it)
    uint flags = kTriangleCullDisable;
    bool terrain = false;  // 0.5.186
    bool beam = false;     // 0.24.15: a laser beam (see below)
    bool litPanel = false;  // 0.41.4: a solid glowing sign or panel
    uint hitGroup = 0;  // 0.2.67: 1 = the player's own (first-person) body: rays ignore it within kHeadRadius of the camera
    bool ownKeep = false;    // 0.104.3: a skinned part remembered as the player's own body
    bool rigidRec = false;   // 0.5.205: soak journal: a rigid record
    uint jMesh = 0u;         // 0.5.205: the mesh it uses
    uint why = 1u;           // 0.5.205: why it is left out (see JournalNote)
    if (valid)
    {
        const uint ib = id * 96;
        q = asfloat(Instances.Load4(ib + 16));
        t = asfloat(Instances.Load3(ib + 32));
        s = asfloat(Instances.Load(ib + 44));
        const uint bones = Instances.Load(ib + 4) >> 24;
        rigidRec = bones == 0u;
        // 0.6.26: scale hold. The game sets a record's scale to 0 for a frame or two now and then while the object stays put
        // (0.6.25 soak: ~60 such drops within 60 m in 4 minutes, trees ~60 m away among them, "left the RT scene (bad
        // record)", ~0 m across, then back). Each drop took the object out of the RT scene for that frame, so its shadow
        // VANISHED and came back (45 of the 58 sun pops were vanishings, many with a still camera). LodPrev +20 bits 16-31
        // keep the last good scale (half), bits 2-7 count the frames it has been held; the place hash at +24 must match.
        if ((AlphaTest & 64u) != 0u && id < kLodRecords && rigidRec && all(isfinite(t)) && all(abs(t) < 1.0e6f))
        {
            const uint2 sh = LodPrev.Load2(id * 32u + 20u);
            const uint held = (sh.x >> 2) & 63u;
            if (s > 0.0f && s < 1000.0f)
            {
                const uint s16 = f32tof16(s);
                if ((sh.x >> 16) != s16 || held != 0u)
                    LodPrev.Store(id * 32u + 20u, (sh.x & 0xFF03u) | (s16 << 16));
            }
            else if (!(s > 0.0f) && (sh.x >> 16) != 0u && held < kScaleHoldFrames)  // 0.6.44: also negative / NaN (was == 0)
            {
                const uint place = Pcg(asuint(int(round(t.x * 4.0f))) ^ Pcg(asuint(int(round(t.y * 4.0f))) ^ Pcg(asuint(int(round(t.z * 4.0f))))));
                if (sh.y == place)
                {
                    s = f16tof32(sh.x >> 16);
                    LodPrev.Store(id * 32u + 20u, (sh.x & 0xFFFFFF03u) | ((held + 1u) << 2));
                }
            }
        }
        const uint mesh = Lods.Load(id * 4 * 20 + 4);
        watchMesh = mesh;
        const float qq = dot(q, q);
        // 0.2.12: also reject absurd positions (half-written records during loads): |t| over 1e6 units.
        // 0.6.44: a rigid object that traces LOD entry 1 (vegetation, or every rigid object with stable detail on) no longer
        // needs entry 0's mesh to be valid: the rigid branch checks the mesh it uses, and its scene hold keeps the last traced
        // mesh when that one is bad. The 0.6.43 soak: 49 of 198 sun pops were objects leaving / rejoining as "bad record"
        // while the game swapped their detail level (record 35677: mesh 13672 -> 20652 -> 13672, out for 3 frames, a
        // 13-tile shadow vanishing next to a light pole the owner probed).
        const bool usesEntry1 = bones == 0u && ((Lods.Load(id * 80) & 0x1Fu) == 3u || (AlphaTest & 4u) != 0u);
        valid = (mesh < MeshCount || usesEntry1) && abs(qq - 1.0f) < 0.01f && s > 0.0f && s < 1000.0f && all(isfinite(t)) &&
                all(abs(t) < 1.0e6f);
        // 0.41.8: a character standing exactly on the cell's zero point is the game's hidden copy of the player (the menu
        // character; same body mesh as the player, never drawn). In a ship it stands inside the rooms and cast a head
        // and shoulders shadow on a wall from the flashlight (owner; probes: record 1280 at (0, 0, 1.3)).
        if (valid && bones != 0 && abs(t.x) < 0.02f && abs(t.y) < 0.02f)
            valid = false;
        if (valid && bones != 0)
        {
            // 0.2.32: skinned instance. Near the camera it is a candidate for a skinning slot; if it has one, it uses
            // that slot's BLAS (positions already in object units: the transform carries only the instance scale).
            valid = false;
            if (SkinRadius > 0.0f)
            {
                const float dist = length(t - PerSceneRows[0].xyz);
                const bool ownPart = OwnPart(id, PerSceneRows[0].xyz - t, q);  // 0.104.3
                ownKeep = OwnKeep(id, PerSceneRows[0].xyz - t, q);
                // 0.6.54: big skinned props (a 16 m cloth banner around a flagpole, 5 bones) rank by distance / (half size / 2 m):
                // their shadow is far bigger than a character part's, but nearer NPC parts took all 128 slots, so from ~20 m on
                // the banner left the RT scene and its pole cast only a thin line (owner screenshots 21:25). Objects up to 2 m half
                // size (characters and their gear) rank by plain distance as before.
                float rank = dist;
                {
                    const uint sm = (AlphaTest & 4u) != 0u ? Lods.Load(id * 80 + 24) : mesh;
                    if (sm < MeshCount)
                    {
                        const uint sh0 = Meshes.Load(sm * 52);
                        const float half = s * asfloat(Meshes.Load(sm * 52 + 48)) * 32767.0f * (((sh0 >> 30) & 1u) ? 2.0f : 1.0f);
                        if (half > 2.0f && half < 50.0f)
                            rank = dist * 2.0f / half;
                    }
                }
                if (rank < SkinRadius && dist < 150.0f)
                {
                    // 0.64.6: copies no ray can meet go to the back of the queue. The player's body under the camera (hit
                    // group 1) and the hidden first-person rig (dropped below) ranked first by distance and filled all 32
                    // slots on Medium, so a ship's loading ramp (2 bones) had no copy and lamp light went through it (owner
                    // probes on New Atlantis). Same tests as in the slot loop below. Not while the body test (bits 29-30)
                    // needs the player's copies.
                    uint seen = 0u;  // 0.99.3: for the log: sideways distance (cm), 1 << 16 = own body by the 1.2 m rule, 17 = by
                                     // OwnPart, 18 = drawn, 19 = upright, 20 = sorted behind everyone
                    {
                        const float3 o9 = PerSceneRows[0].xyz - t;
                        const bool body = o9.z > -0.6f && o9.z < 2.5f && Upright(q);
                        seen = min(uint(length(o9.xy) * 100.0f), 0xFFFFu) | (body && length(o9.xy) < 1.2f ? 1u << 16 : 0u) |
                               (ownPart ? 1u << 17 : 0u) |
                               ((Lods.Load(id * 80 + 8) & 0x40000000u) != 0u ? 1u << 18 : 0u) | (Upright(q) ? 1u << 19 : 0u);
                    }
                    if (((AlphaTest >> 29) & 3u) == 0u)
                    {
                        const float3 own = PerSceneRows[0].xyz - t;
                        const bool under = ownPart;
                        const bool drawn = (Lods.Load(id * 80 + 8) & 0x40000000u) != 0;
                        const bool rig = !Upright(q) && NoRoll(q) &&
                                         length(own) < ((drawn && (AlphaTest & 0x80000000u) == 0u) ? 1.5f : 6.0f);
                        if (under || rig)
                        {
                            rank = 1.0e6f;  // still a candidate: it takes a slot only if one is spare
                            seen |= 1u << 20;
                        }
                    }
                    uint c;
                    SkinCands.InterlockedAdd(0, 1u, c);
                    // 0.5.197: with stable detail on (AlphaTest bit 2), LOD entry 1's mesh. Entry 0 switched up to 20 times a frame
                    // in a Neon crowd ([chars]: 1,200-13,900 mesh changes per 600 frames), and the CPU reads these candidates
                    // kRing frames late: it posed the old mesh with the new frame's skeleton, and garbled characters cast
                    // dark blobs on empty floors. The ray shaders' RecordMesh already uses entry 1 then.
                    const uint skinMesh = (AlphaTest & 4u) != 0u ? Lods.Load(id * 80 + 24) : mesh;
                    if (c < kSkinCandidates && skinMesh < MeshCount)
                        {
                        SkinCands.Store4(16 + c * 32, uint4(id, skinMesh, asuint(rank), asuint(dist)));  // 0.6.54: rank (CPU sorts and keeps slots by it), true distance
                        // 0.62.7: the part's shape (index count, first index, vertex count), read in the same frame as its mesh
                        // number: the CPU reads this list frames later, when the number can point at another part.
                        const uint3 shape = uint3(Meshes.Load(skinMesh * 52 + 32), Meshes.Load(skinMesh * 52 + 36), Meshes.Load(skinMesh * 52 + 44));
                        SkinCands.Store4(32 + c * 32, uint4(shape, seen));
                    }
                }
                for (uint i = 0; i < SkinSlotCount; ++i)
                {
                    if (SkinSlots.Load(i * 4) == id)
                    {
                        blas = SkinSlots.Load2(1024 + i * 8);  // 0.5.11: slots, addresses after the ids (0.6.86: 256 slots)
                        valid = (blas.x | blas.y) != 0;
                        k = s;
                        // 0.5.12: characters (hit group 2) come back as candidates, so rays can ignore them right next to
                        // the ray start. Our skinned copy sits a little off the drawn face (no facial morphs), and rays
                        // leaving a face hit their own copy: splotchy faces and hair.
                        flags |= kForceNonOpaque;
                        hitGroup = 2;
                        // 0.110.4: a helmet's visor (252 indices, 70 vertices; 0.41 notes) is glass, but our rays met it as a solid
                        // shell a few cm before the face and it blocked the lamps and sun there (owner: faces in helmets dark).
                        const uint vm = Lods.Load(id * 80 + 4);
                        if (vm < MeshCount && Meshes.Load(vm * 52 + 32) == 252u && Meshes.Load(vm * 52 + 44) == 70u)
                            valid = false;
                        // 0.2.67: the player in first person: an actor standing right under the camera (feet within
                        // 0.75 m sideways, 0.3..2.5 m below). The game hides its head in first person, but the RT copy
                        // has it: it showed up in every reflection. Non-opaque + tag, so rays can skip the head.
                        const float3 rel = PerSceneRows[0].xyz - t;
                        // 0.4.5: 1.5 m sideways (was 0.75): running, the body lags or leans and dropped out of the tag
                        // 0.4.6: parts anchored near head height (helmet, head, pack) sit level with the camera: rel.z
                        // down to -0.6 (0.4.5 started at 0.5 and missed them; they showed in windows). 1.2 m sideways.
                        if (ownPart)  // 0.49.1: not a body on the floor; 0.104.3: see OwnPart
                        {
                            flags |= kForceNonOpaque;
                            hitGroup = 1;
                        }
                        // 0.5.54: the player's unused first-person body in third person (the T-pose arms in shadows
                        // while moving). Characters stand upright (root rotation is yaw only); the first-person rig is
                        // tilted (quaternion y about -0.17 in both views). The game GPU-skins only what it draws
                        // (LOD position handle bit 30); in third person the first-person body isn't drawn, and our own
                        // skinning of its half-animated skeleton gave the T-pose. Tilted + not drawn + near = dropped.
                        const bool drawnSkinned = (Lods.Load(id * 80 + 8) & 0x40000000u) != 0;
                        if (!drawnSkinned && !Upright(q) && NoRoll(q) && length(rel) < 6.0f)
                            valid = false;
                        // 0.5.65: ...and in first person that tilted rig IS drawn: the arms you see. It is anchored away
                        // from "right under the camera", so the 0.2.67 test missed it and the arms showed in reflections.
                        // NPCs stand upright (yaw only), so a drawn tilted rig this close is the player's.
                        // 0.49.1: no sideways roll, and 1.5 m (was 2.5; the rig's parts sit 0.3 to 0.65 m from the camera).
                        // Dead bodies lie tilted, so every one within 2.5 m was taken for the rig and lost its shadow.
                        if (drawnSkinned && !Upright(q) && NoRoll(q) && length(rel) < 1.5f)
                        {
                            flags |= kForceNonOpaque;
                            hitGroup = 1;
                        }
                        // 0.62.5: in third person (AlphaTest bit 31) the rig is farther than that, and the game can mark it
                        // skinned: its arms then cast shadows on the ground now and then (owner; gone with RT off). Nothing
                        // tilted this close to the camera belongs in the scene from outside.
                        else if ((AlphaTest & 0x80000000u) != 0u && !Upright(q) && NoRoll(q) && length(rel) < 6.0f)
                            valid = false;
                        // 0.62.9: test (first person, reflections may hit the player): keep one of the two bodies.
                        // 1 = the first-person rig (tilted), 2 = the third-person body (upright, at the camera).
                        const uint bodyTest = (AlphaTest >> 29) & 3u;
                        if (hitGroup == 1u && ((bodyTest == 1u && Upright(q)) || (bodyTest == 2u && !Upright(q))))
                            valid = false;
                        break;
                    }
                }
            }
        }
        else if (valid)
        {
            // 0.5.182: vegetation (family 3) uses LOD entry 1, whose mesh doesn't change while the game streams the full
            // mesh in and out (RecordMesh in AlphaTest.hlsli: the ray shaders use the same rule).
            // 0.5.184: AlphaTest bit 2 = every rigid object (RT_RIGID_LOD1 in the ray shaders).
            uint useMesh = ((Lods.Load(id * 80) & 0x1Fu) == 3u || (AlphaTest & 4u) != 0u) ? Lods.Load(id * 80 + 24) : mesh;
            valid = useMesh < MeshCount;
            jMesh = useMesh;
            blas = valid ? BlasAddr.Load2(useMesh * 8) : uint2(0u, 0u);
            // 0.5.216: scene hold. When the object's mesh changed and the new mesh has no BLAS yet, keep tracing the last mesh
            // that had one (at most kHoldFrames, and only while the object hasn't moved: the place hash) instead of dropping the
            // object out of the RT scene. The 0.5.215 soak journal showed objects leaving ("no BLAS yet") and joining again a
            // moment later, each time taking their shadow with them: a pop out and a pop back in.
            if ((AlphaTest & 64u) != 0u && id < kLodRecords)
            {
                const uint4 hs = LodPrev.Load4(id * 32u + 16u);
                const uint place = Pcg(asuint(int(round(t.x * 4.0f))) ^ Pcg(asuint(int(round(t.y * 4.0f))) ^ Pcg(asuint(int(round(t.z * 4.0f))))));
                const bool same = hs.z == place;
                // 0.5.244: detail-swap dwell. An object ~3 m away whose mesh the game swapped back and forth (record 62791,
                // 1019 <-> 614) made a lamp shadow jump between two shapes ("freaking out", probes 20:53). The traced mesh
                // now changes only after the game has asked for the other one kSwapDwell frames in a row (hs.w counts them;
                // a request for the traced mesh again resets it), while the object stays at the same place.
                const bool swapWait = same && hs.x != 0u && hs.x - 1u != useMesh && hs.x - 1u < MeshCount && hs.w + 1u < kSwapDwell;
                const uint2 heldBlas = swapWait ? BlasAddr.Load2((hs.x - 1u) * 8) : uint2(0u, 0u);
                if (valid && (blas.x | blas.y) != 0u && swapWait && (heldBlas.x | heldBlas.y) != 0u)
                {
                    useMesh = hs.x - 1u;
                    blas = heldBlas;
                    jMesh = useMesh;
                    LodPrev.Store4(id * 32u + 16u, uint4(hs.x, hs.y, place, hs.w + 1u));
                }
                else if (valid && (blas.x | blas.y) != 0u)
                {
                    // 0.6.38: an object that moved but kept its mesh keeps the +20 state (sticky kind, material verdict, scale
                    // hold). Clearing it on every move left moving objects without the sticky kind: the 0.6.36 soak, record
                    // 53043 (family 12, a 3.5 m moving object cycling materials 21, 155, 22, 110, 94) switched effect <-> solid
                    // every 6-8 frames (19 + 21 times), a lamp and GI pop each time. A new object in the slot has another mesh.
                    LodPrev.Store4(id * 32u + 16u, uint4(useMesh + 1u, (same || hs.x == useMesh + 1u) ? hs.y : 0u, place, 0u));
                }
                else if (same && hs.x != 0u && hs.x - 1u < MeshCount && hs.w < kHoldFrames)
                {
                    const uint2 pb = BlasAddr.Load2((hs.x - 1u) * 8);
                    if ((pb.x | pb.y) != 0u)
                    {
                        useMesh = hs.x - 1u;
                        blas = pb;
                        valid = true;
                        jMesh = useMesh;
                    }
                    LodPrev.Store4(id * 32u + 16u, uint4(hs.x, hs.y, place, hs.w + 1u));
                }
                else if (!same)
                {
                    LodPrev.Store4(id * 32u + 16u, uint4(0u, 0u, place, 0u));
                }
            }
            // 0.5.226: still no BLAS (a new object, or one that moved): trace the record's other detail level (entry 0 or 1)
            // if that one has a BLAS. A new mesh waits ~10 frames to settle and build (kSettleFramesQuiet + the scan); the
            // 0.5.224 soak run had 182 objects joining late ("was out: no BLAS yet", median 19 m away), each a shadow,
            // lamp-shadow and GI pop-in. The transform below follows the chosen mesh's own scale, as for the hold.
            if ((AlphaTest & 64u) != 0u && !(valid && (blas.x | blas.y) != 0u))
            {
                [unroll] for (uint le = 0; le < 2; ++le)
                {
                    const uint alt = Lods.Load(id * 80 + le * 20 + 4);
                    if (alt == useMesh || alt >= MeshCount)
                        continue;
                    const uint2 ab = BlasAddr.Load2(alt * 8);
                    if ((ab.x | ab.y) != 0u)
                    {
                        useMesh = alt;
                        blas = ab;
                        valid = true;
                        jMesh = alt;
                        break;
                    }
                }
            }
            // 0.5.227: still none within 60 m: ask the CPU to build this mesh first.
            if ((blas.x | blas.y) == 0u && useMesh < MeshCount && length(t - PerSceneRows[0].xyz) < 60.0f)
            {
                uint ws;
                Counter.InterlockedAdd(kWantOff, 1u, ws);
                if (ws < kWantMax)
                    Counter.Store(kWantOff + 4u + ws * 4u, useMesh);
            }
            const uint mb = (valid ? useMesh : 0u) * 52;
            const uint handle = Meshes.Load(mb);
            const float meshScale = asfloat(Meshes.Load(mb + 48));
            k = s * meshScale * 32767.0f * (((handle >> 30) & 1u) ? 2.0f : 1.0f);
            // |SNORM| <= 1, so k bounds the instance's half-extent in world units.
            valid = (blas.x | blas.y) != 0 && k > 0.0f && k <= MaxExtent;
            if (!valid)
                why = (blas.x | blas.y) == 0 ? 3u : (k > MaxExtent ? 4u : 1u);
            // 0.37.14: size settle. The game rewrites a record in pieces while streaming, and for a few frames a slot holds one
            // object's mesh with another's scale: a 5 m plant at 170 m across, a shadow over half the screen for 0.25 s (owner;
            // sun watch 22:42-22:44, soak "joined (was out: bad record)" on the same frames). A size over 8 m half-extent that
            // is also 1.5x the slot's last accepted size is left out until it has held for kBigSettleFrames frames.
            if (valid && (AlphaTest & 64u) != 0u && id < kLodRecords)
            {
                const uint so = kSettleOff + id * 16u;
                const uint4 st = LodPrev.Load4(so);
                const float have = asfloat(st.x);
                const uint who = Pcg(useMesh ^ Pcg(asuint(int(round(t.x * 4.0f))) ^ Pcg(asuint(int(round(t.y * 4.0f))) ^ Pcg(asuint(int(round(t.z * 4.0f))))))) >> 16;
                const bool sameWho = (st.w >> 16) == who;
                const uint held = sameWho ? min((st.w & 0xFFFFu) + 1u, 0xFFFFu) : 1u;
                uint4 now = uint4(asuint(k), 0u, 0u, (who << 16) | held);
                // 0.87.3: the slowdown the trap caught (New Atlantis, 2026-12-26 21:04:59): records 68981 and 68982, about 7 m
                // across for minutes, read 55 m (8x), same mesh, same place, and stayed so long enough to pass the settle
                // below. The game did not draw them; every ray waded through them (RT 10 -> 111 ms). Such a jump keeps the
                // object out for as long as it reads big.
                if (k > 8.0f && sameWho && have > 0.0f && (st.w & 0xFFFFu) >= kGrewAfterFrames && k >= have * kGrewFactor)
                {
                    now = st;
                    valid = false;
                    why = 7u;
                }
                else if (k > 8.0f && !(have > 0.0f && k <= have * 1.5f))
                {
                    const uint n = abs(k - asfloat(st.y)) <= k * 0.01f ? st.z + 1u : 1u;
                    if (n < kBigSettleFrames)
                    {
                        now = uint4(st.x, asuint(k), n, st.w);
                        valid = false;
                        why = 4u;
                    }
                }
                LodPrev.Store4(so, now);
            }
            // 0.5.186: a coarse ground tile: the 288-triangle, 146-vertex landscape grid (16 or 32 m, unrotated). The game draws
            // the near ground through another path (no record matches it), and these tiles sit up to ~1.3 m off it. Akila: one
            // floated above a path, and the sun ray from the path left it through its underside 1.4 m up: a big angular
            // shadow. Tagged hit group 3 below (like giant blocks): sun and lamp shadow rays pass their back faces.
            // 0.24.15: turret laser beams: one 104-triangle, 66-vertex family 12 mesh, scaled evenly to the beam's length (our
            // copy came out metres thick; the game draws a thin line). Left to the game: no ray traces it. Water showed it as a
            // wide bright band (Abbas Seaweed Farm probes 18:57, record 126084), and it blocked sun rays near the turret.
            beam = valid && rigidRec && Meshes.Load(mb + 32) == 312u && Meshes.Load(mb + 44) == 66u;
            terrain = valid && Meshes.Load(mb + 32) == 864u && Meshes.Load(mb + 44) == 146u && abs(q.x) + abs(q.y) + abs(q.z) < 1e-4f;
            // 0.5.65: the first-person weapon (rigid, not skinned) showed in reflections. 0.5.68: the near-camera probe
            // showed it is ~50 records (63136..63185 in Neon) right next to the player's own skinned records
            // (63159..63165), and that some parts have a size bound of 2 or 10 m (the bound is loose), so 0.5.65's
            // "under 1.5 m" rule missed them. Now: a rigid object within 1.5 m of the camera whose record index is
            // within 64 of a skinned copy that stands where the player does (same test as 0.2.67). Walls and props are
            // thousands of records away from the player. In third person the camera is metres behind the character,
            // so the test fails and the weapon stays in. Tagged as the player (hit group 1): reflection, GI and glass
            // rays skip it, as do sun and lamp shadows (no first-person shadows, 0.5.49).
            // 0.5.241: 3 m (was 1.5). Va'ruun'kai soak runs: the gun's parts (records 68913-68917) swung out to 1.7-1.9 m in
            // animations, lost the player tag and cast shadows / showed in reflections for a moment: "hit group 0 -> 1" and back
            // next to pops, 10-12 times a run. Still needs a player copy standing at the camera, so third person is unaffected.
            // 0.6.39: hysteresis. In third person the player's gear (records 52813-52822, material 1645) stood right at 3.0 m
            // from the camera and switched hit group 0 <-> 1 104 times in the 0.6.37 soak, its shadow popping each time. A
            // record tagged last frame (LodPrev +20 bit 15) keeps the tag out to 3.6 m.
            const bool hasPrev = (AlphaTest & 64u) != 0u && id < kLodRecords;
            const uint pst = hasPrev ? LodPrev.Load(id * 32u + 20u) : 0u;
            const float playerReach = (pst & 0x8000u) != 0u ? 3.6f : 3.0f;
            if (valid && SkinRadius > 0.0f && length(t - PerSceneRows[0].xyz) < playerReach)  // SkinRadius > 0: camera bound
            {
                for (uint i = 0; i < SkinSlotCount; ++i)
                {
                    const uint sid = SkinSlots.Load(i * 4);
                    if (sid >= InstanceRecords || (sid > id ? sid - id : id - sid) > 64u)
                        continue;
                    const float3 srel = PerSceneRows[0].xyz - asfloat(Instances.Load3(sid * 96 + 32));
                    if (OwnPart(sid, srel, asfloat(Instances.Load4(sid * 96 + 16))))
                    {
                        flags |= kForceNonOpaque;
                        hitGroup = 1;
                        break;
                    }
                }
            }
            const bool ownBit = rigidRec ? hitGroup == 1u : ownKeep;  // 0.104.3: skinned parts keep it with or without a copy
            if (hasPrev && ((pst & 0x8000u) != 0u) != ownBit)
                LodPrev.Store(id * 32u + 20u, (pst & ~0x8000u) | (ownBit ? 0x8000u : 0u));
            // 0.2.3: distance culling (k bounds the half-extent; sqrt(3) k covers the box corners).
            if (valid && CullDistance > 0.0f && length(t - PerSceneRows[0].xyz) - k * 1.7320508f > CullDistance)
            {
                valid = false;
                why = 5u;
            }
            // 0.5.100: size on screen. Outside on the Neon walkways the scene went from 65k to 275k objects (4 km range),
            // most of them small clutter far away covering a pixel or two: the frame time went from 17 to 61 ms. An
            // object whose bounding radius / distance is below MinAngle (about 3-8 px at 1440p) is left out. Buildings
            // and large props stay in to the full range.
            if (valid && MinAngle > 0.0f && hitGroup == 0u && k * 1.7320508f < MinAngle * length(t - PerSceneRows[0].xyz))
            {
                valid = false;
                why = 6u;
                Counter.InterlockedAdd(12, 1u);
            }
            // 0.1.23: alpha-tested materials (leaves, grass, fences) go through the any-hit path.
            // 0.5.213: the bucket of the entry whose mesh is traced (RecordBucket in AlphaTest.hlsli): entry 1's when the mesh is
            // entry 1's and entry 0 points elsewhere. The kind decided below (glass, effect, screen, window, alpha) no longer
            // flips with the game's detail swaps.
            const uint bucket0 = Lods.Load(id * 80);
            const bool entry1 = (bucket0 & 0x1Fu) == 3u || (AlphaTest & 4u) != 0u;
            // 0.5.221: entry 0 again. 0.5.214's entry-1 material hid plain floors from reflection rays and shadows (Neon: floor
            // pieces 32669/32681, material 628, flags 0x11 solid, "hidden from reflection rays": reflections showed the game's
            // bright probe or the room 19 m away through the floor). The flip-flopping 0.5.213-0.5.214 were for is held down by
            // the sticky kind (0.5.216) below.
            const uint bucket = bucket0;
            (void)entry1;
            const uint material = (bucket >> 13) & 0x7FFFu, type = bucket & 0x1Fu;
            const bool alpha = (type == 0 && material < MaterialCount && Materials.Load(material * 288 + 276) != 0) ||
                               (type == 3 && material < VegMaterialCount && VegMaterials.Load(material * 368 + 272) != 0);
            if ((AlphaTest & 1u) && alpha)
                flags |= kForceNonOpaque;
            // 0.2.44: glass. Standard materials whose flags (+108) have bit 0 clear are not drawn as solid surfaces
            // (window panes 0x12, solid geometry 0x11 in the probe data). Shadow and reflection rays skip mask 0x02.
            // 0.5.150: ...or with bit 1 set (0x13: see-through though bit 0 is set). Jemison probe: an odd bright angular shape
            // on a polished floor was the reflection of instance 59917, a moving 46-triangle object ~8 m across just above
            // the floor (material flags 0x13, never drawn: likely a hologram), lit brightly by our lamps. Solid materials in
            // the probes read 0x11, window glass 0x12.
            glass = (AlphaTest & 2u) && type == 0 && material < MaterialCount && ((Materials.Load(material * 288 + 108) & 3u) != 1u);
            // 0.42.1: +108 & 15 is the material's LAYER COUNT (the game's shader code), so the test above called every
            // 2-, 3- and 4-layer material glass. Four-layer ones are blended rock: a cave ceiling counted as glass, water
            // reflections went through it and showed a "building" 25 m beyond (owner). Not glass, unless it also glows
            // (light cards stay as they were).
            if (glass && (Materials.Load(material * 288 + 108) & 15u) == 4u && Materials.Load(material * 288 + 16) == 0u)
                glass = false;
            // 0.2.64: LOD dword 0 = material 0, the game's blank default entry: smoke sheets, haze volumes and other effect
            // meshes (F8 dump in Neon). Not glass: they get their own mask 0x04, which no reflection or glass ray traces.
            effect = (AlphaTest & 2u) && bucket == 0u;
            // 0.5.138: the game's other built-in standard materials (indices 1..15, made at startup before any content). New
            // Atlantis probes at night: 288-triangle half-spheres 16-32 m across, centred on the floor (instances 5, 6 and
            // 8819, materials 5 and 6, never drawn) cast big curved sun shadows over the spaceport plaza and, seen from below,
            // lit a walkway yellow through GI. Effects too: no ray traces them.
            // 0.5.151: family 12 too. Jemison night window probe: instances 29417/29418 (family 12, materials 10 and 11,
            // 20/48 triangles, never drawn) stand in front of the big window; the floor reflected them lit by our lamps
            // (HDR 1.8) instead of the dark window. Family 12's real screens use content materials (72).
            effect = effect || ((AlphaTest & 2u) && (type == 0u || type == 12u) && material >= 1u && material < 16u);
            // 0.5.199: family 12 up to built-in material 31. The Eye (space station): an invisible 8 m family-12 box (material
            // 17, 1496 tris) around a room. Every reflection ray hit it 0.2-0.4 m out (a noisy ceiling), and it cast sun
            // shadows 0.26 m above the floor. Family 12's real screens use content materials (72 and up).
            effect = effect || ((AlphaTest & 2u) && type == 12u && material >= 1u && material < 32u);
            // 0.6.41: family 6 is traced by nothing. Every family 6 record in the soak logs is a never-drawn stand-in: quads
            // 27-100 m across (materials 3, 4, 5) met in front of the real ground (43 and 201 sweep samples), sun pops, and
            // a >150 m stand-in at Cydonia. 0.6.39's phantom route left the ones that partly lie on the ground.
            // 0.6.81: except material 5: that one is water (see `water` below).
            // 0.6.93: and material 7 (pond water, see `water` below).
            effect = effect || ((AlphaTest & 2u) && type == 6u && material != 5u && material != 7u && !(material == 3u && k < 30.0f));  // 0.37.11
            // 0.5.216: sticky kind. A few family-12 objects' stable detail level itself switches material (7 <-> 84) every few
            // frames; a new kind (effect or not) now has to last kStickyFrames before it counts.
            if ((AlphaTest & 64u) != 0u && id < kLodRecords)
            {
                const uint st = LodPrev.Load(id * 32u + 20u);
                bool keep = (st & 2u) != 0u ? (st & 1u) != 0u : effect;
                uint run = (st >> 8) & 0x1Fu;  // 0.6.27: 5 bits (bits 13-14: material verdict at entry)
                if (effect != keep)
                {
                    run = run + 1u;
                    // 0.107.4: a big family 0 stand-in goes out at once; only the way back waits. The slowdown caught in the
                    // starting mine (2026-12-29 00:26:14): record 32911, material 7, 12952 triangles, ~32 m, 391 triangles
                    // crossed per camera ray, every ray pass 5-30x slower for 10 frames (3 s at 3 fps). The slot is rewritten in
                    // pieces, so the first frame read as solid and the 30 frames below kept it in.
                    const bool bigStandIn = effect && type == 0u && k > 8.0f;
                    if (bigStandIn)  // also before its mesh is built: that is when it is caught
                    {
                        Counter.InterlockedAdd(kStandInOff, 1u);
                        Counter.Store(kStandInOff + 4u, id);
                    }
                    if (run >= kStickyFrames || bigStandIn) { keep = effect; run = 0u; }
                }
                else
                {
                    run = 0u;
                }
                LodPrev.Store(id * 32u + 20u, (st & 0xFFFFE0FCu) | (keep ? 1u : 0u) | 2u | (run << 8));  // 0.6.26: keep the scale hold bits; 0.6.27: and 13-15
                effect = keep;
            }
            // 0.5.121: glowing cards and screens. Probe on the Jemison/MAST walkway: a long hard sun shadow came from two
            // invisible 16 m panels 0.4 m above the floor: instance 180 (standard material with emission, not drawn as a
            // solid surface: a light-shaft / hologram card) and instance 173 (family 7, the screen/hologram family).
            glowCard = glass && Materials.Load(material * 288 + 16) != 0u;  // emission flags set
            litPanel = !glass && (AlphaTest & 2u) && type == 0u && material < MaterialCount && Materials.Load(material * 288 + 16) != 0u;
            screen = (AlphaTest & 2u) && type == 7u;
            fam12 = (AlphaTest & 2u) && type == 12u;
            effect = effect || (fam12 && beam);  // 0.24.15
            fam6 = (AlphaTest & 2u) && type == 6u;
            // 0.6.41: a family 12 record at the camera (origin within 1.5 m) with a size over 30 m is garbage: records 53213
            // (material 103) and 62660 (material 185), 0.8 m from the camera, read 30 m to 9.8 km across, changing every
            // frame, and dropped in and out of the scene every 50-100 ms ("too big"): a giant object around the camera
            // whenever it was in. Left out like an oversized instance.
            if (fam12 && valid && length(t - PerSceneRows[0].xyz) < 1.5f && k * 1.7320508f > 30.0f)
            {
                valid = false;
                why = 4u;
            }
            // 0.37.12: tree parts with a bound over 200 m across are garbage sizes (New Atlantis, 2026-12-12 22:28: mesh 7166,
            // normally ~11 m, joined at 36 to 763 m, and a hexagon of shadow with nothing above it appeared on the plaza
            // within 0.2 s of that). Family 3 and the leaf materials 313 / 314 only; left out like an oversized instance.
            if (valid && k > 100.0f && (type == 3u || (type == 0u && (material == 313u || material == 314u))))
            {
                valid = false;
                why = 4u;
            }
            // 0.42.4: see-through shells over half a kilometre across are never panes (ship, soak 20.49.17: a dozen 1.7-2 km
            // ones, mesh 971 / 1006, material 1315, the camera inside them and the game not drawing them). Sun and glass rays
            // waded through every one: 5 ms -> 150-200 ms. Left out like an oversized instance.
            if (valid && glass && k > 300.0f)
            {
                valid = false;
                why = 4u;
            }
            // 0.5.228: water surfaces (family 12 built-in material 38: the 41.6 m water tiles, mesh 1928, on every soak log).
            // The game draws water in its own forward pass (no shadow, not in the G-buffer); as a solid RT object it shadowed
            // and darkened the lake bed's GI and reflections, and the phantom detector kept flipping it in and out (GI pops
            // at Va'ruun'kai, 21:07). Traced by nothing now, like a glow card.
            water = fam12 && material == 38u;  // 0.5.236: own mask 0x40 (was a glow card, 0x10)
            // 0.34.5: the water tiles come in 41.6, 50.7 and 55.4 m sizes (k 12 to 16) and the game gives one tile several
            // material numbers over a few frames (soak 20.58.48 and 21.35.05: material 38 and 14, 82, 78, 53, 67, 43, 44, 19,
            // 37, 46... at the same place, the same mesh, 1 to 3 frames apart). Only 38 was water, so the tile was a solid 55 m
            // slab on the other frames: about 250 of 352 detailed shadow pops. Every family 12 sheet of tile size is water.
            water = water || (fam12 && k >= 11.5f && k <= 16.5f);
            // 0.6.81: and family 6 material 5: the water planes of pools and fountains (New Atlantis, 0.6.80 probes 22:02:
            // a 2-triangle plane 1.2 m above the pool floor on every camera ray at the water, the same height in all three).
            // The game draws water in its own pass, not the G-buffer, so these quads were the "never-drawn stand-ins met in
            // front of the real ground" that 0.6.39/0.6.41 hid. With mask 0x40 nothing but the RT water pass traces them.
            // 0.6.93: and material 7: a pond's water (0.6.92 probes 20:53-20:54, instance 18514, 2 m under a walkway): a plane
            // 1.06 m above the pond bed on the camera ray, seen from behind through an underwater window. As an effect (0x04)
            // the RT water pass never found it, so the pond did not reflect.
            water = water || ((AlphaTest & 2u) && type == 6u && (material == 5u || material == 7u));
            // 0.37.11: and material 3 under 52 m across (k < 30): New Atlantis pools (probes 22:25, records 45081 and 53020:
            // a plane 0.8-1 m above the pool bed, "water is no longer reflecting"). The 85-100 m material 3 stand-ins stay out.
            water = water || ((AlphaTest & 2u) && type == 6u && material == 3u && k < 30.0f);
            // 0.5.142: material family 13 is window glass (Neon storefront panes, the spaceport's glass roof: 16-triangle
            // panes in the lattice). Not tagged as glass before (the glass rule only reads family 0), so the roof panes
            // cast solid moon shadows and the phantom detector had to remove them, flickering, and taking thin real beams
            // with them. Mask 0x20: no shadow, GI or reflection ray hits a window; the glass pass still finds it with its
            // "anything in front" search (mask 0xEB).
            window = (AlphaTest & 2u) && type == 13u;
        }
    }

    // Rotation matrix of unit quaternion (x, y, z, w), same convention as the game's vertex shader.
    const float x = q.x, y = q.y, z = q.z, w = q.w;
    const float3 r0 = float3(1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w));
    const float3 r1 = float3(2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w));
    const float3 r2 = float3(2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y));

    // 0.2.2: only active instances get a descriptor, packed to the front. InstanceID keeps the record
    // index (the shadow and probe shaders read the game's records through it).
    // 0.5.66: every record whose origin is within 1.5 m of the camera (0.5.67: was 3 m, which filled the list with walls), for the Numpad . probe (the first-person gun still
    // showed in reflections in 0.5.65). 64 B at Counter + 64 + 64 i, at most 48: record, bones, mesh, packed
    // (flags | hit group << 8 | valid << 16 | drawn-skinned << 17 | glass << 18 | effect << 19), k, distance,
    // camera - origin (xyz), quaternion (xyzw).
    if (id < InstanceRecords && SkinRadius > 0.0f && all(isfinite(t)) && length(t - PerSceneRows[0].xyz) < 1.5f)
    {
        uint n;
        Counter.InterlockedAdd(16, 1u, n);
        if (n < 48u)
        {
            const uint o = 64 + n * 64;
            const uint drawnBit = (Lods.Load(id * 80 + 8) & 0x40000000u) != 0 ? 1u : 0u;
            Counter.Store4(o, uint4(id, Instances.Load(id * 96 + 4) >> 24, Lods.Load(id * 80 + 4),
                (flags & 0xFFu) | (hitGroup << 8) | ((valid ? 1u : 0u) << 16) | (drawnBit << 17) | ((glass ? 1u : 0u) << 18) |
                ((effect ? 1u : 0u) << 19)));
            const float3 rel = PerSceneRows[0].xyz - t;
            Counter.Store4(o + 16, asuint(float4(k, length(rel), rel.x, rel.y)));
            Counter.Store4(o + 32, asuint(float4(rel.z, q.x, q.y, q.z)));
            Counter.Store(o + 48, asuint(q.w));
        }
    }
    // 0.5.172 diagnostic: the watched record (the probe's last sun blocker): seen, accepted, mesh, hit group, BLAS,
    // size, flags, position and scale. The final ray mask is added below for accepted instances.
    const bool watched = (UseSolidBits >> 1) != 0u && id == (UseSolidBits >> 1) - 1u;
    if (watched)
    {
        Counter.Store4(kWatchOff, uint4(1u, valid ? 1u : 0u, watchMesh, hitGroup));
        Counter.Store4(kWatchOff + 16, uint4(blas.x, blas.y, asuint(k), flags));
        Counter.Store4(kWatchOff + 32, asuint(float4(t, s)));
    }
    if (!valid)
    {
        if ((AlphaTest & 32u) != 0u && rigidRec)
            JournalNote(id, t, k, 0u, why << 16);  // 0.5.205
        return;
    }
    // 0.5.132: hit group 3 = a giant rigid object (over 150 m across): the city's distant-detail blocks (a 512 m block
    // at round coordinates under Jemison, never drawn up close). Sun rays pass their back faces at any distance: up
    // close, our copy of such a block sits up to 0.4 m off the real floor and shadowed it in big curved patches.
    if (hitGroup == 0u && (k * 1.7320508f > 150.0f || terrain))  // 0.5.186: + ground tiles
        hitGroup = 3u;
    // 0.5.121: 0x10 = glowing card (traced by nothing: invisible in the game), 0x08 = family 7 screen (reflections, GI and
    // glass reflections only: no sun or lamp shadows).
    // 0.5.126: a glass-tagged object the game draws solid (Jemison Mercantile wall panel, material flags 0x12 like a window
    // pane) also gets the solid mask: reflection rays went through it and picked up the far hall or the game's cubemap.
    // It keeps the glass bit, so the glass pass goes on scoring it.
    // 0.5.225: or its material is known to be drawn solid (bit per family << 15 | material index after the record bits,
    // kept by GlassScoreUpdate): a new copy is solid from its first frame instead of turning solid a moment later.
    const uint mb = glass ? Lods.Load(id * 80) : 0u;  // entry 0's bucket, as the classification (0.5.221)
    const uint mkey = ((mb & 0x1Fu) << 15) | ((mb >> 13) & 0x7FFFu);
    const bool solidBound = glass && (UseSolidBits & 1u) != 0u && id < (1u << 19);
    const bool recSolid = solidBound && ((SolidBits.Load((id >> 5) * 4u) >> (id & 31u)) & 1u) != 0u;
    const bool knownSeeThrough = solidBound && ((SolidBits.Load((1u << 19) / 8u + 131072u + (id >> 5) * 4u) >> (id & 31u)) & 1u) != 0u;  // 0.5.227
    bool matSolid = solidBound &&
        ((SolidBits.Load((1u << 19) / 8u + (mkey >> 5) * 4u) >> (mkey & 31u)) & 1u) != 0u &&
        ((SolidBits.Load((1u << 19) / 8u + 131072u + (1u << 19) / 8u + (mkey >> 5) * 4u) >> (mkey & 31u)) & 1u) == 0u;  // 0.6.16: not mixed
    // 0.6.152: the same memory per shape (material + the object's mesh), kept in the upper half of the two arrays (material
    // keys use only the lower half). What a shape has shown wins over its material: copies of a shape drawn solid start
    // solid even when the material also has glass copies, and a shape seen to be see-through doesn't start solid because
    // another shape of its material is. The soaks of 2026-12-10: ~1000 glass <-> solid switches per 6 min, one per object.
    if (solidBound)
    {
        const uint skey = 0x80000u | (((mkey * 0x9E3779B1u) ^ (Lods.Load(id * 80 + 4) * 0x85EBCA77u)) >> 13);  // as GlassScoreUpdate
        const bool shapeThrough = ((SolidBits.Load((1u << 19) / 8u + 131072u + (1u << 19) / 8u + (skey >> 5) * 4u) >> (skey & 31u)) & 1u) != 0u;
        const bool shapeSolid = ((SolidBits.Load((1u << 19) / 8u + (skey >> 5) * 4u) >> (skey & 31u)) & 1u) != 0u;
        matSolid = !shapeThrough && (shapeSolid || matSolid);
    }
    // 0.6.27: the material's verdict is taken once, when the copy enters the scene (LodPrev +20 bit 13 = taken, bit 14 = solid),
    // and only the copy's own score changes it after that. The 0.6.25 soak: copies not scored yet (far or off screen) all
    // followed their material's bit, so when it changed they switched together, e.g. 11 copies of material 162 34-312 m away
    // turning solid in one frame, 8 of material 116 turning glass in another: ~110 such switches in 4 minutes, each moving
    // GI, lamp light and reflections around those buildings. The bits clear when the object moves (the scene hold's place).
    if (solidBound && (AlphaTest & 64u) != 0u && id < kLodRecords)
    {
        const uint st = LodPrev.Load(id * 32u + 20u);
        if ((st & 0x2000u) == 0u)
            LodPrev.Store(id * 32u + 20u, st | 0x2000u | (matSolid ? 0x4000u : 0u));
        else
            matSolid = (st & 0x4000u) != 0u;
    }
    // 0.41.7: not the huge ones (half-size 12 m and up) of a material that also has see-through copies. A cave's 28 m mist
    // sheets (material 2979) met the rock at the sampled pixels, turned solid and back, and a puddle reflected them as a
    // "building" that isn't there (owner).
    const bool bigMixed = solidBound && k >= 12.0f &&
        ((SolidBits.Load((1u << 19) / 8u + 131072u + (1u << 19) / 8u + (mkey >> 5) * 4u) >> (mkey & 31u)) & 1u) != 0u;
    const bool drawnSolid = !bigMixed && (recSolid || (matSolid && !knownSeeThrough));
    // 0.5.134: an object the game doesn't draw (phantom bit) gets mask 0x10: no shadow, reflection or GI ray traces it,
    // only the sun pass's phantom detector (mask 0x11), which clears the bit once the game draws it again.
    // 0.5.153: UsePhantomBits 2 = only family 12 objects (never-drawn panes in front of the Jemison window, materials 10,
    // 11 and 22: the floor reflected them lit white). Family 12 screens are drawn, so they keep their mask.
    // 0.5.227: and coarse ground tiles (terrain, 0.5.186). In a sunken plaza (Akila-like pillars, probes 20:47) a 32 m tile
    // ran up to 2.8 m above the real floor, which the game draws through another path: the camera met it in front of the
    // floor everywhere (visible 0, blocking 57-69 sun samples per probe grid), its front faces shadowed the floor in big
    // angular patches, and the floor's reflection rays hit it (HDR 0.08-0.10 vs the game's 0.6-0.7). The detector marks a
    // tile only where the camera keeps seeing it in front of what the game draws; tiles lying on the real ground stay.
    // 0.6.27: and giant blocks (hit group 3). 0.6.25 probes (lower New Atlantis area near (-700, 1700)): a 256 m distant-detail
    // block (record 88920, mesh 19962, material 2428) lay 1.3-1.5 m above the ground the game draws, over most of the view.
    // Sun rays already pass its back faces, but GI and reflection rays hit its top (the floor reflected it, GI bounced off
    // it). Where the camera keeps meeting it in front of what the game draws, it is now taken out like a ground tile.
    // 0.6.39: and family 6. Every family 6 record in the soak logs is a never-drawn stand-in: 2- and 4-triangle quads 27 and
    // 98 m across met in front of what the game draws (201 sweep samples, 3 sun pops in the 0.6.37 soak), and a >150 m
    // stand-in at Cydonia (0.5.188). A drawn one would be met at its drawn depth and stay.
    // 0.6.37: and glass-tagged objects (material flags not plain solid). Two never-drawn ~16 m objects of material 314 (flags
    // 0x13; instances 52920 and 54271, meshes 14917 and 871) floated 1-2.7 m above a New Atlantis floor. Having no glass
    // coverage anywhere, they had scored "drawn solid" (mask 0x03): a big angular sun shadow around the player, lamp shadows,
    // and a dark patch in the polished floor's reflection. The detector already counted them (visible 0, blocking 30-40
    // samples per probe grid) but mode 2 couldn't take them out. A glass pane the game draws is met at its drawn depth.
    // 0.35.1: and big rigid objects (k >= 8: 28 m and up). The big lag (soak 22.30.56, test 1): leaving out ONE 32-55 m object
    // (record 29767, mesh 4893, material 845, 16,956 triangles, camera 9 m from it) took the ray passes from 535 ms to 14 ms;
    // the sweep probe saw it in front of what the game draws on 65-68 of 144 rays, in every sweep. In soak 21.35.05 the same:
    // meshes 1428, 1373, 1420 (32 m, 10-17k triangles) were the "in front" hits and the slowdown group. An object the game
    // doesn't draw but we trace as a solid 32 m shell around the camera costs every ray of every pass (all passes were 50-100x
    // slower at once) and casts the big wrong shadows and light. The detector (every object is counted) now takes them out
    // like the other never-drawn kinds; a big object the game draws is met at its drawn depth and stays.
    const bool bigRigid = rigidRec && k >= 8.0f;
    const bool phantom = (UsePhantomBits == 1u || (UsePhantomBits == 2u && (fam12 || fam6 || terrain || hitGroup == 3u || glass || bigRigid))) && (hitGroup == 0u || hitGroup == 3u) && id < (1u << 19) &&
                         ((PhantomBits.Load((id >> 5) * 4u) >> (id & 31u)) & 1u) != 0u;
    if (phantom && (AlphaTest & 0x4000u) != 0u)
        Counter.InterlockedAdd(kBigOff + 12u, 1u);  // 0.37.26: for the log (Blas.cpp)
    // 0.37.25: indoors after a walk-in (0x4000): a voted-out run goes whole, rigid records only
    if ((AlphaTest & 0x4000u) != 0u && id < (1u << 19) && (Instances.Load(id * 96 + 4) >> 24) == 0u && LeftoverRun(id))
    {
        Counter.InterlockedAdd(kBigOff + 12u, 0x10000u);
        return;
    }
    // 0.6.29: a giant block (not a ground tile or family 12) taken out this way gets mask 0x80 instead: GI, reflection and
    // lamp rays still skip it, but sun rays (mask 0x83) keep it as before 0.6.27. The 0.6.28 soak near (-710, 1690): sun
    // pops 425 in 20 s vs 55 in 10 s on 0.6.25 with the camera still; probes showed 128 m blocks (records 32485, 32525,
    // never drawn) shadowing the ground 3-11 m away. Each covers so much of the screen that the detector met it thousands
    // of times a frame, so its bit flipped several times a frame and its shadow patches blinked.
    const uint giantPhantom = (hitGroup == 3u && !terrain && !fam12) ? 0x80u : 0x10u;
    const uint mask = (AlphaTest & 2u) ? (effect ? 0x04u : water ? 0x40u : glowCard ? 0x10u : phantom ? giantPhantom : window ? 0x20u : drawnSolid ? 0x03u : glass ? 0x02u : screen ? 0x08u : 0x01u) : 0xFFu;  // 0.2.44, 0.2.64 effects
    if ((AlphaTest & 32u) != 0u && rigidRec)
        JournalNote(id, t, k, jMesh + 1u, mask | (hitGroup << 8));  // 0.5.205: soak journal
    // 0.5.271: firefight diagnostics. Robots in a fight slowed every ray pass 10-30x (soak 20.24 / 20.35); these leave a
    // suspect out of the RT scene so the owner can watch the frame time change. Bit 7 (Alt+Numpad 6): every skinned copy
    // (characters). Bit 8 (Alt+Numpad 9): every rigid object whose record sits within 64 records of a character copy
    // (weapons, robot parts, and maybe the shots they spawn), at any distance.
    if ((AlphaTest & 128u) != 0u && (hitGroup == 2u || (hitGroup == 1u && !rigidRec)))
        return;
    // 0.26.0: bit 9 (the slow-frame test): family 7 screens and holograms (mask 0x08, met by reflection and bounce rays).
    if ((AlphaTest & 512u) != 0u && mask == 0x08u)
        return;
    if ((AlphaTest & 256u) != 0u && rigidRec && hitGroup != 2u)
    {
        [loop] for (uint i = 0; i < SkinSlotCount; ++i)
        {
            const uint sid = SkinSlots.Load(i * 4);
            if (sid < InstanceRecords && (sid > id ? sid - id : id - sid) <= 64u)
                return;
        }
    }
    // 0.33.0: the slowdown test: list suspects, then leave out what this step asks for.
    {
        const float camDist = length(t - PerSceneRows[0].xyz);
        const bool bigNear = rigidRec && k >= 8.0f && camDist < 60.0f;
        const bool inRange = id >= LeaveFrom && id < LeaveTo;
        const bool sel = ((LeaveKinds & 32u) != 0u) ? (inRange && bigNear) : inRange;  // 0.34.3: bit 32 = only big objects in the range
        if (bigNear)
        {
            Counter.InterlockedAdd(kBigOff, 1u);
            Counter.InterlockedMin(kBigOff + 4u, id);
            Counter.InterlockedMax(kBigOff + 8u, id);
        }
        // 0.37.0: the big-object list is always filled (the suspect list printed "0 objects" in every run since 0.33.0 while the
        // always-on counter next to it worked); bit 16 (the records of the test's range) still replaces it while a test asks.
        if (((LeaveKinds & 16u) == 0u && bigNear) || ((LeaveKinds & 16u) != 0u && sel))
        {
            uint n;
            Counter.InterlockedAdd(kListOff, 1u, n);
            if (n < kListMax)
            {
                const uint o = kListOff + 16u + n * 48u;
                const uint md = (rigidRec ? jMesh : Lods.Load(id * 80 + 4)) * 52u;
                const bool haveMesh = md / 52u < MeshCount;
                Counter.Store4(o, uint4(id, md / 52u, Lods.Load(id * 80), haveMesh ? Meshes.Load(md + 32) : 0u));
                Counter.Store4(o + 16u, uint4(haveMesh ? Meshes.Load(md + 44) : 0u, mask | (hitGroup << 8) | (flags << 16), asuint(k), asuint(camDist)));
                Counter.Store4(o + 32u, uint4(asuint(t), rigidRec ? 0u : 1u));
            }
        }
        if (sel && (LeaveKinds & 16u) == 0u)
            return;
        if ((LeaveKinds & 1u) != 0u && bigNear)
            return;
        if ((LeaveKinds & 2u) != 0u && rigidRec && (flags & kForceNonOpaque) != 0u && hitGroup == 0u)
            return;
        if ((LeaveKinds & 4u) != 0u && (mask == 0x04u || mask == 0x10u || mask == 0x40u || mask == 0x80u))
            return;
    }
    uint slot;
    Counter.InterlockedAdd(0, 1u, slot);
    if (slot >= Limit)
        return;  // over this frame's limit; the CPU raises it from the read-back count
    // 0.37.18: list this record, with its whole 96 B as the game has it. 0.37.19: always while the soak monitor is on
    // (bit 5), at the record's own compacted slot: 0.37.18's own flag and counter came back empty in game.
    if ((AlphaTest & 32u) != 0u && slot < kDumpMax)
    {
        const uint d = kDumpOff + 16u + slot * 112u;
        Counter.Store4(d, uint4(id, rigidRec ? jMesh : Lods.Load(id * 80 + 4), Lods.Load(id * 80), mask | (hitGroup << 8) |
            ((AlphaTest & 0x2000u) != 0u ? GameBounds.Load(id * 32 + 12) << 16 : 0u)));  // 0.37.24: the game's bounds flags
        [loop] for (uint w = 0u; w < 6u; ++w)
            Counter.Store4(d + 16u + w * 16u, Instances.Load4(id * 96 + w * 16u));
    }
    // 0.41.4: glowing signs lie exactly on the floor or wall behind them ("BODY SCAN AHEAD" on a New Atlantis ramp), and
    // reflection rays hit one or the other at random: flickering speckles. Our copy sits 2 cm toward the camera.
    float3 tp = t;
    if (litPanel)
    {
        const float3 toCam = PerSceneRows[0].xyz - t;
        const float dc = length(toCam);
        if (dc > 0.1f)
            tp += toCam * (0.02f / dc);
    }
    const uint o = slot * 64;
    Out.Store4(o + 0, asuint(float4(r0 * k, tp.x)));
    Out.Store4(o + 16, asuint(float4(r1 * k, tp.y)));
    Out.Store4(o + 32, asuint(float4(r2 * k, tp.z)));
    if (glass && !effect && !glowCard)
        Counter.InterlockedAdd(4, 1u);
    // 0.5.101: breakdown of what stays in (the 0.5.100 size cut left 265k of 269k on the Neon walkways). Distance from
    // the camera to the origin (m): < 50, < 200, < 1000, more. Bounding radius k (m): < 0.5, < 2, < 10, more. Then
    // alpha-tested (any-hit), effect meshes and characters.
    {
        const float d = length(t - PerSceneRows[0].xyz);
        Counter.InterlockedAdd(d < 50.0f ? 20 : d < 200.0f ? 24 : d < 1000.0f ? 28 : 32, 1u);
        Counter.InterlockedAdd(k < 0.5f ? 36 : k < 2.0f ? 40 : k < 10.0f ? 44 : 48, 1u);
        if (flags & kForceNonOpaque)
            Counter.InterlockedAdd(52, 1u);
        if (effect || glowCard)
            Counter.InterlockedAdd(56, 1u);  // 0.5.121: + glowing cards
        if (hitGroup == 2u)
            Counter.InterlockedAdd(60, 1u);
        // 0.5.102: position to 1 cm, rotation to 1/1000. 0.5.201: diagnostics only (two hash inserts per instance).
        if ((AlphaTest & 8u) != 0u)
        {
        const int3 tp = int3(round(t * 100.0f));
        const int4 qp = int4(round(q * 1000.0f));
        uint h = Pcg(asuint(tp.x));
        h = Pcg(h ^ asuint(tp.y)); h = Pcg(h ^ asuint(tp.z));
        h = Pcg(h ^ asuint(qp.x)); h = Pcg(h ^ asuint(qp.y)); h = Pcg(h ^ asuint(qp.z)); h = Pcg(h ^ asuint(qp.w));
        h = Pcg(h ^ asuint(int(round(k * 1000.0f))));
        const bool samePlace = HashInsert(0u, h);
        const bool sameMesh = HashInsert(1u, Pcg(Pcg(h ^ blas.x) ^ blas.y));
        if (sameMesh)
            Counter.InterlockedAdd(kDupCounts, 1u);
        if (samePlace)
            Counter.InterlockedAdd(kDupCounts + 4u, 1u);
        }
    }
    if (hitGroup == 1u)
        Counter.InterlockedAdd(8, 1u);
    Out.Store(o + 48, (id & 0xFFFFFFu) | (mask << 24));  // InstanceID = record index | InstanceMask
    if (watched)
        Counter.Store4(kWatchOff + 48, uint4(mask, slot, hitGroup, 1u));  // 0.5.172
    Out.Store(o + 52, hitGroup | (flags << 24));          // hit group offset (0.2.67: 1 = player) | flags
    Out.Store2(o + 56, blas);
}
