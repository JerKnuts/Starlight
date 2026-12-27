// 0.2.32: skinned characters (NPCs, the player) for the ray-traced scene. One dispatch per skinning slot writes the
// instance's current object-space vertex positions (float3, 12 B) for a per-slot BLAS. Decoded from the game's
// StandardMaterial vertex shader (analysis/shaders/StandardMaterial_935_VS.txt):
//   position  = int16 xyz (6 B/vertex) at the LOD position handle (LOD entry +8: bits 0-13 bindless slot,
//               (h >> 6) & 0xFFFF00 byte offset, bit 30 = already skinned and scale x2) x mesh scale (mesh +48)
//   skinning  = sum over j < min(mesh +40, 8) of weight_j x bone_j (3x4 rows) applied to the position, where the
//               weight stream (mesh +28 handle) holds one dword per (vertex, j): low 16 bits bone index (clamped to
//               boneCount - 1), high 16 bits weight / 65535; bone_j = transforms[(instance +4 & 0xFFFFFF) + index]
//   The instance transform (quaternion, translation, uniform scale) is applied by the TLAS instance, as for rigid meshes.

ByteAddressBuffer   Instances  : register(t0);  // global table +2, 96 B
ByteAddressBuffer   Lods       : register(t1);  // +4, 20 B, 4 per instance
ByteAddressBuffer   Meshes     : register(t2);  // +5, 52 B
ByteAddressBuffer   Transforms : register(t3);  // +9, 48 B (3 x float4 rows)
ByteAddressBuffer   IndexPool  : register(t4);  // global table +7 (16-bit indices), 0.2.35
RWByteAddressBuffer Out        : register(u0);  // float3 per vertex
RWByteAddressBuffer OutIndices : register(u1);  // 0.2.35: uint32 per index, clamped to VertexCount - 1
// 0.5.50: per slot (32 B): float3 pose signature, frames frozen while others moved, instance id. The player has two
// bodies (first- and third-person); the game animates only the one in use, the other stays in its bind pose (T-pose) and
// cast a second, T-pose shadow in third person. 0.5.51: a body near the camera is collapsed once it has stayed frozen
// through kFrozenFrames frames in which some other character moved. When the whole game stops (pause, photo mode)
// nothing moves, so nothing new is collapsed; a body already collapsed comes back when its own pose changes.
// At kBank (8192 since 0.6.86): the last frame in which any character's pose changed.
RWByteAddressBuffer SlotState  : register(u2);

cbuffer Params : register(b0)
{
    uint Instance;
    uint Mesh;          // LOD 0 mesh of the instance
    uint VertexCount;
    uint TransformCount; // entries readable in Transforms
    uint IndexCount;     // 0.2.35
    uint FirstIndex;     // 0.2.35: first 16-bit index in IndexPool
    uint Slot;           // 0.5.50
    uint Frame;          // 0.5.51: frame number (low 32 bits, never 0)
    uint Dump;           // 0.5.53: 1 = copy this instance's records to SlotState kRecords + Slot * 176 (probe)
    // 0.5.215: shadow copy guard. GuardOn = 1: this copy's usual object-space box (learned on the CPU from earlier frames,
    // already widened by a margin). A skinned vertex outside it (a bone palette the game hasn't updated for a distant
    // character, a half-written mesh) is pulled onto the box, and a non-finite one to the box centre, so a 1.5 m character
    // can no longer cast a 30 m blob. The bounds below are still measured on the raw positions, so the soak monitor sees it.
    uint  GuardOn;
    float GuardMinX, GuardMinY, GuardMinZ, GuardMaxX, GuardMaxY, GuardMaxZ;
};
cbuffer PerScene : register(b1) { float4 PerSceneRows[1]; };  // row 0 = camera world position

static const uint  kFrozenFrames = 60;
// 0.5.208: soak monitor: each slot's object-space bounds (cm, int) in two banks by frame parity, 32 B per slot:
// stamp (Frame), min xyz, max xyz, count of non-finite positions. Thread 0 resets the other bank's entry for next frame.
// 0.6.86: 256 slots. Layout (Blas.cpp kSkin*): state A [0, kBank), last-move frame at kBank, probe records at kRecords
// (176 B per slot), state B, then two banks each of bounds, bind-pose bounds and posed-box centres.
static const uint  kBank = 256u * 32u;
static const uint  kRecords = kBank + 256u;
static const uint  kStateB = kRecords + 256u * 176u;
static const uint  kBoundsOff = kStateB + kBank;
// 0.5.272: each slot's bind-pose bounds (cm, int), after the two bounds banks, also two banks by frame parity, 32 B per slot:
// stamp, min xyz, max xyz, unused. CullStretched compares this frame's posed size with it (kBindOff in Blas.cpp).
static const uint  kBindOff = kBoundsOff + 2u * kBank;
// 0.5.282: each slot's posed-box centre of its last frame (CullStretched), two banks by frame parity, 32 B per slot:
// frame, instance, mesh, 0, centre xyz (m), 0.
static const uint  kJumpOff = kBindOff + 2u * kBank;
static const float kFrozenRadius = 6.0f;

static const uint kBindlessBase = 32768;

uint LoadU16(ByteAddressBuffer b, uint byteAddr)
{
    const uint w = b.Load(byteAddr & ~3u);
    return (byteAddr & 2u) ? (w >> 16) : (w & 0xFFFFu);
}

// 0.62.7: the game renumbers skinned parts' meshes (the player's alternated every frame), and the CPU's number (Mesh) is
// frames old: a copy then took another part's weights and positions and its shadow flickered. So use the number the record
// has now (entry 1 or entry 0 of the Lods table), accepted only if it has this copy's shape. Dump >> 8 = mesh count.
static uint g_mesh = 0u;
void ResolveMesh()
{
    g_mesh = Mesh;
    [unroll] for (uint k = 0; k < 2u; ++k)
    {
        const uint m = Lods.Load(Instance * 80 + (k == 0u ? 24 : 4));
        if (m < (Dump >> 8) && Meshes.Load(m * 52 + 32) == IndexCount && Meshes.Load(m * 52 + 36) == FirstIndex &&
            Meshes.Load(m * 52 + 44) == VertexCount)
        {
            g_mesh = m;
            return;
        }
    }
}
float3 SkinVertex(uint v);
float3 BindPosition(uint v, out bool preSkinned);
bool EmptySource();

[numthreads(64, 1, 1)]
void main(uint3 tid : SV_DispatchThreadID)
{
    ResolveMesh();
    const uint v = tid.x;
    if (Dump & 2u)  // 0.48.0: reset this frame's bounds bank only (a copy that was not updated for a frame or more)
    {
        if (v == 0)
        {
            const uint nb = kBoundsOff + (Frame & 1u) * kBank + Slot * 32u;
            const uint nbb = kBindOff + (Frame & 1u) * kBank + Slot * 32u;
            SlotState.Store4(nb, uint4(Frame, 0x7FFFFFFFu, 0x7FFFFFFFu, 0x7FFFFFFFu));
            SlotState.Store4(nb + 16u, uint4(0x80000000u, 0x80000000u, 0x80000000u, 0u));
            SlotState.Store4(nbb, uint4(Frame, 0x7FFFFFFFu, 0x7FFFFFFFu, 0x7FFFFFFFu));
            SlotState.Store4(nbb + 16u, uint4(0x80000000u, 0x80000000u, 0x80000000u, 0u));
        }
        return;
    }
    // 0.2.35: copy this slot's indices out of the shared pool, clamped to the vertex count. An index past the
    // vertices is undefined behaviour for a BLAS build and hung the GPU (the pool range can change under a
    // character whose mesh streams while it holds a slot).
    // 0.81.0 (P72): Dump 64 = this copy's structure is refitted this frame. A refit needs the same indices as the full
    // build it starts from (the pool can change while a mesh streams), so they are left as they are.
    if (v < IndexCount && (Dump & 64u) == 0u)
        OutIndices.Store(v * 4, min(LoadU16(IndexPool, (FirstIndex + v) * 2), VertexCount - 1));
    // 0.5.50: frozen-pose check. 0.5.200: double-buffered by frame parity (audit H2): every thread reads last frame's copy
    // and thread 0 writes the next one into the other copy. Before, thread 0 updated the state other thread groups were
    // still reading, so on a freeze transition one BLAS mixed live vertices with zeroed ones (collapsed to the
    // character's origin): stretched triangles, blob shadows. Copy B starts at kStateB (after the probe dumps).
    const uint so = ((Frame & 1u) != 0u ? kStateB : 0u) + Slot * 32;  // read: written last frame
    const uint sw = ((Frame & 1u) != 0u ? 0u : kStateB) + Slot * 32;  // write: read next frame
    const uint4 st = SlotState.Load4(so + 12);  // frames unchanged, instance id, 0.5.204: frame written
    // 0.5.204 (re-audit): the history counts only if it was written last frame for this instance. After a skipped update
    // (a skipped scene build, a slot not dispatched) the read bank is older: start over instead of carrying a stale count.
    const bool history = st.y == Instance && st.z + 1u == Frame;
    const float3 t = asfloat(Instances.Load3(Instance * 96 + 32));
    // 0.5.120: never a body the game skinned this frame (LOD +8 bit 30): the game only skins what it draws, and the
    // player's unused body never has the bit (RT_FINDINGS). Mannequins are drawn but never move, so while NPCs walked
    // around them they were collapsed after 60 frames: no mannequin in reflections or shadows (soak test, Neon).
    const bool gameSkinned = (Lods.Load(Instance * 80 + 8) & 0x40000000u) != 0;
    const bool frozen = (Dump & 8u) == 0u && !gameSkinned && history && st.x >= kFrozenFrames && length(t - PerSceneRows[0].xyz) < kFrozenRadius;
    if ((Dump & 1u) != 0u && v < 44)  // 0.5.53: instance record (24 dwords) then LOD record (20 dwords)
    {
        const uint src = v < 24 ? Instances.Load(Instance * 96 + v * 4) : Lods.Load(Instance * 80 + (v - 24) * 4);
        SlotState.Store(kRecords + Slot * 176 + v * 4, src);
    }
    if (v == 0)
    {
        float3 sig = 0;
        [unroll] for (uint k = 0; k < 4; ++k)
            sig += SkinVertex(min(VertexCount - 1, VertexCount * k / 4)) * float(k + 1);
        const float3 prev = asfloat(SlotState.Load3(so));
        const bool same = history && all(sig == prev);
        uint count = 0;
        if (same)
        {
            // frozen: count this frame only if some other character moved in this or the previous frame
            const uint lastMove = SlotState.Load(kBank);
            count = st.x + ((lastMove + 1u >= Frame && lastMove != 0u) ? 1u : 0u);
            count = min(count, 100000u);
        }
        else if ((Dump & 4u) == 0u)  // 0.48.0: a far copy has no last-frame history, so it says nothing about movement
        {
            uint dummy;
            SlotState.InterlockedMax(kBank, Frame, dummy);
        }
        SlotState.Store3(sw, asuint(sig));
        SlotState.Store3(sw + 12, uint3(count, Instance, Frame));  // 0.5.204: + frame written
    }
    if (v == 0)
    {
        const uint nb = kBoundsOff + ((Frame + 1u) & 1u) * kBank + Slot * 32u;
        SlotState.Store4(nb, uint4(Frame + 1u, 0x7FFFFFFFu, 0x7FFFFFFFu, 0x7FFFFFFFu));
        SlotState.Store4(nb + 16u, uint4(0x80000000u, 0x80000000u, 0x80000000u, 0u));
        const uint nbb = kBindOff + ((Frame + 1u) & 1u) * kBank + Slot * 32u;  // 0.5.272
        SlotState.Store4(nbb, uint4(Frame + 1u, 0x7FFFFFFFu, 0x7FFFFFFFu, 0x7FFFFFFFu));
        SlotState.Store4(nbb + 16u, uint4(0x80000000u, 0x80000000u, 0x80000000u, 0u));
    }
    if (v >= VertexCount)
        return;
    const float3 p = frozen ? 0.0f.xxx : SkinVertex(v);
    float3 o = p;
    bool guarded = false;
    if (!frozen && GuardOn != 0u)  // 0.5.215
    {
        // 0.5.217: the box is the mesh's own bind-pose extent (every bind position fits in +-scale * 32767), widened by half
        // plus 0.5 m, instead of a size learned on the CPU: that learning also took in frames where a copy had collapsed,
        // learned "usually 0.1 m" for whole bodies, and then squeezed normal characters into it (shadows missing limbs).
        const uint gh = Lods.Load(Instance * 80 + 4) == g_mesh ? Lods.Load(Instance * 80 + 8) : Meshes.Load(g_mesh * 52);  // 0.5.219: as SkinVertex
        float bs = abs(asfloat(Meshes.Load(g_mesh * 52 + 48))) * (((gh & 0x40000000u) != 0u) ? 2.0f : 1.0f) * 32767.0f;
        if (!isfinite(bs) || bs > 1.0e3f)
            bs = 1.0e3f;
        const float lim = bs * 1.5f + 0.5f;
        const float3 gmin = -lim.xxx, gmax = lim.xxx;
        if (any(!isfinite(p)))
            o = (gmin + gmax) * 0.5f;
        else
            o = clamp(p, gmin, gmax);
        guarded = any(o != p);
    }
    else if (!frozen && any(!isfinite(p)))
    {
        o = 0.0f.xxx;  // 0.5.215: never a NaN into a BLAS build
    }
    // 0.62.10 (test, Dump 16): keep the pose this buffer already holds. A body the game isn't skinning, upright right at
    // the camera, is the player's third-person body in first person: it stands in a T-pose there, so its last third-person
    // pose is kept for reflections. In third person the game skins it (or it is metres away), and it is written again.
    bool held = false;
    if ((Dump & 16u) != 0u && !gameSkinned)
    {
        const float4 bq = asfloat(Instances.Load4(Instance * 96 + 16));
        const float3 rel = PerSceneRows[0].xyz - t;
        held = abs(bq.x) + abs(bq.y) <= 0.03f && length(rel.xy) < 1.2f && rel.z > -0.6f && rel.z < 2.5f;
    }
    // 0.76.2: sometimes a mesh's source positions read as all zero for a moment (soak: "COLLAPSED ... bind-pose size 0.0 m"),
    // which squashed the copy to a point: the character dropped out of shadows and reflections. Then nothing is written and
    // the buffer keeps the last good pose (Dump 32: it holds this copy's pose).
    bool empty = false;
    if (!frozen)
    {
        bool preE;
        if (all(BindPosition(v, preE) == 0.0f) && !preE)
            empty = EmptySource();
        if (empty && v == 0u)  // 4 = kept the last pose, 8 = nothing to keep (the CPU counts both)
            SlotState.Store(kBindOff + (Frame & 1u) * kBank + Slot * 32u + 28u, (Dump & 32u) != 0u ? 4u : 8u);
        if (empty && (Dump & 32u) != 0u)
            return;
    }
    if (!held)
        Out.Store3(v * 12, asuint(o));
    if (!frozen && GuardOn != 0u && !empty)  // 0.5.272: bind-pose bounds (for the exploded-copy check in CullStretched)
    {
        bool pre;
        const float3 bp = BindPosition(v, pre);
        if (all(isfinite(bp)))
        {
            const uint bb = kBindOff + (Frame & 1u) * kBank + Slot * 32u;
            const int3 qb = int3(clamp(bp * 100.0f, -2.0e9f, 2.0e9f));
            SlotState.InterlockedMin(bb + 4u, qb.x);
            SlotState.InterlockedMin(bb + 8u, qb.y);
            SlotState.InterlockedMin(bb + 12u, qb.z);
            SlotState.InterlockedMax(bb + 16u, qb.x);
            SlotState.InterlockedMax(bb + 20u, qb.y);
            SlotState.InterlockedMax(bb + 24u, qb.z);
        }
    }
    if (!frozen)  // 0.5.208
    {
        const uint b = kBoundsOff + (Frame & 1u) * kBank + Slot * 32u;
        if (guarded)
            SlotState.InterlockedAdd(b + 28u, 0x10000u);  // 0.5.215: high half = vertices the guard pulled in
        if (any(!isfinite(p)))
        {
            SlotState.InterlockedAdd(b + 28u, 1u);
        }
        else
        {
            const int3 q = int3(clamp(p * 100.0f, -2.0e9f, 2.0e9f));
            SlotState.InterlockedMin(b + 4u, q.x);
            SlotState.InterlockedMin(b + 8u, q.y);
            SlotState.InterlockedMin(b + 12u, q.z);
            SlotState.InterlockedMax(b + 16u, q.x);
            SlotState.InterlockedMax(b + 20u, q.y);
            SlotState.InterlockedMax(b + 24u, q.z);
        }
    }
}

float3 SkinVertex(uint v)
{
    const uint mb = g_mesh * 52;
    // 0.5.219: positions from the same mesh as the triangles. Since 0.5.197 a copy uses LOD entry 1's mesh (its index list,
    // vertex count and weights), but the positions still came from entry 0's handle: the level the game draws, which up
    // close is a different, more detailed mesh. Far away both are the same level and the shadow looked right; up close the
    // body came apart (owner: shadows lose arms and legs as you get closer). Entry 0's handle is still used when the copy's
    // mesh is entry 0's (it may be the game's own skinned output, bit 30); otherwise the mesh record's own handle (bind
    // pose, skinned here; its bit 30 means scale x2 only).
    const bool fromLod = Lods.Load(Instance * 80 + 4) == g_mesh;
    const uint posHandle = fromLod ? Lods.Load(Instance * 80 + 8) : Meshes.Load(mb);
    const bool x2 = (posHandle & 0x40000000u) != 0;
    const bool preSkinned = fromLod && x2;
    float scale = asfloat(Meshes.Load(mb + 48)) * (x2 ? 2.0f : 1.0f);
    if (!isfinite(scale) || abs(scale) > 1.0e3f)
        scale = 0.0f;  // 0.2.35: garbage mesh record -> collapse to a point instead of NaN
    ByteAddressBuffer vb = ResourceDescriptorHeap[kBindlessBase + (posHandle & 0x3FFFu)];
    const uint a = ((posHandle >> 6) & 0xFFFF00u) + v * 6;
    const float3 p = float3(int(LoadU16(vb, a) << 16) >> 16, int(LoadU16(vb, a + 2) << 16) >> 16, int(LoadU16(vb, a + 4) << 16) >> 16) * scale;

    float3 o = p;
    const uint bpv = min(Meshes.Load(mb + 40), 8u);
    const uint weights = Meshes.Load(mb + 28);
    const uint ib = Instance * 96;
    const uint packed = Instances.Load(ib + 4);
    const uint first = packed & 0xFFFFFFu, bones = packed >> 24;
    if (!preSkinned && bpv != 0 && bones != 0 && (weights & 0x3FFFu) >= 8)
    {
        ByteAddressBuffer wb = ResourceDescriptorHeap[kBindlessBase + (weights & 0x3FFFu)];
        const uint wbase = (weights >> 6) & 0xFFFF00u;
        float4 r0 = 0, r1 = 0, r2 = 0;
        float wsum = 0;
        for (uint j = 0; j < bpv; ++j)
        {
            const uint d = wb.Load(wbase + (bpv * v + j) * 4);
            const float w = float(d >> 16) / 65535.0f;
            const uint bone = first + min(d & 0xFFFFu, bones - 1);
            if (bone >= TransformCount)
                continue;
            const uint tb = bone * 48;
            r0 += w * asfloat(Transforms.Load4(tb));
            r1 += w * asfloat(Transforms.Load4(tb + 16));
            r2 += w * asfloat(Transforms.Load4(tb + 32));
            wsum += w;
        }
        if (wsum > 0.0f)
            o = float3(dot(r0.xyz, p) + r0.w, dot(r1.xyz, p) + r1.w, dot(r2.xyz, p) + r2.w);
    }
    else if (!preSkinned && bones != 0 && first < TransformCount)
    {
        // 0.5.220: a rigid attachment (cups, briefcases, gear): bones but no weight list. The game moves it with its one bone;
        // here it stayed in its rest position at the character's feet, so its shadow (and its reflection) was missing
        // (probes: the camera ray passed through a carried cup and hit the wall behind; record with 1 bone, no weights).
        const uint tb = first * 48;
        const float4 r0 = asfloat(Transforms.Load4(tb)), r1 = asfloat(Transforms.Load4(tb + 16)), r2 = asfloat(Transforms.Load4(tb + 32));
        o = float3(dot(r0.xyz, p) + r0.w, dot(r1.xyz, p) + r1.w, dot(r2.xyz, p) + r2.w);
    }
    // Garbage guard (a degenerate triangle is harmless; NaN/huge positions are not). 0.3.2: was 10 km. Right after a load
    // the bone data can be garbage for a few frames; vertices skinned tens of metres away made triangles spanning the
    // scene, every ray then met thousands of them, and the GPU hung. No actor (big creatures included) is 50 m across.
    if (!all(isfinite(o)) || dot(o, o) > 50.0f * 50.0f)
        o = 0.0f;
    return o;
}

// 0.5.270: the same bind-pose position SkinVertex starts from (before the bones). preSkinned = the copy takes the game's own
// skinned output (nothing to compare against).
float3 BindPosition(uint v, out bool preSkinned)
{
    const uint mb = g_mesh * 52;
    const bool fromLod = Lods.Load(Instance * 80 + 4) == g_mesh;
    const uint posHandle = fromLod ? Lods.Load(Instance * 80 + 8) : Meshes.Load(mb);
    const bool x2 = (posHandle & 0x40000000u) != 0;
    preSkinned = fromLod && x2;
    float scale = asfloat(Meshes.Load(mb + 48)) * (x2 ? 2.0f : 1.0f);
    if (!isfinite(scale) || abs(scale) > 1.0e3f)
        scale = 0.0f;
    ByteAddressBuffer vb = ResourceDescriptorHeap[kBindlessBase + (posHandle & 0x3FFFu)];
    const uint a = ((posHandle >> 6) & 0xFFFF00u) + v * 6;
    return float3(int(LoadU16(vb, a) << 16) >> 16, int(LoadU16(vb, a + 2) << 16) >> 16, int(LoadU16(vb, a + 4) << 16) >> 16) * scale;
}

// 0.76.2: three vertices spread over the mesh all at the origin = no data, not a vertex that happens to sit there.
bool EmptySource()
{
    bool pre;
    const float3 a = BindPosition(0u, pre), b = BindPosition(VertexCount / 2u, pre), c = BindPosition(VertexCount - 1u, pre);
    return !pre && all(a == 0.0f) && all(b == 0.0f) && all(c == 0.0f);
}

// 0.5.270: stretched-triangle guard, one thread per triangle, run after main() for the same slot. In a firefight with robots
// the copies of their broken-off parts "exploded" (soak 2026-12-03 20.24: parts usually 0.2-0.7 m across spanning 4-24 m):
// some vertices followed bones the game no longer updates, so thousands of long thin triangles crossed the room. Every ray
// that passed near them (reflections, GI, lamps, even the one plain ray of the guides pass: 0.5 -> 33 ms) had to test them:
// RT went from 17 ms to 400 ms a frame. The vertex box guard didn't catch them (they stayed inside their mesh's bind-pose
// box). Bones move limbs but don't stretch them: a triangle with an edge more than twice its rest length plus 0.5 m is
// garbage, and is collapsed onto its first vertex (a degenerate triangle is skipped by the BLAS build and by rays).
static const float kMaxJump = 0.6f;  // 0.5.282: m a part's box centre may move per frame
static const float kMaxDisplace = 2.5f;  // 0.5.281: m a vertex may move from its bind-pose position
static const float kAwayMargin = 1.0f;  // 0.5.280: m a copy may reach outside its learned box before it's left out
// 0.81.1 (P72): take a triangle out of the structure. Normally by collapsing its indices. While copies are refitted
// (Dump 128) the triangle list must not change, so its vertices go to one point instead (a whole copy left out: all of
// them end up on the origin).
void Drop(uint tri)
{
    if ((Dump & 128u) == 0u)
    {
        OutIndices.Store3(tri * 12u, uint3(0u, 0u, 0u));
        return;
    }
    const uint3 i = OutIndices.Load3(tri * 12u);
    Out.Store3(i.x * 12u, uint3(0u, 0u, 0u));
    Out.Store3(i.y * 12u, uint3(0u, 0u, 0u));
    Out.Store3(i.z * 12u, uint3(0u, 0u, 0u));
}

[numthreads(64, 1, 1)]
void CullStretched(uint3 tid : SV_DispatchThreadID)
{
    ResolveMesh();
    const uint tri = tid.x;
    if (tri >= IndexCount / 3u || GuardOn == 0u)
        return;
    // 0.6.66: big flat sheets. CJ's room (owner screenshots 23:56, probe 23:57): skinned meshes of only 16-20 triangles,
    // 9-12 m across and under 1 m thick (meshes 4754, 4430), solid to our rays though the game draws nothing there (the
    // camera ray hit one 1.3 m away, the surface on screen was 7 m away). They shut off the ceiling lamps: a dark room
    // and slow lamp rays. No body part or banner (1,670 triangles) has so few triangles with 2 m edges.
    if (IndexCount / 3u <= 256u)
    {
        const uint3 s = OutIndices.Load3(tri * 12u);
        const float3 q0 = asfloat(Out.Load3(s.x * 12u)), q1 = asfloat(Out.Load3(s.y * 12u)), q2 = asfloat(Out.Load3(s.z * 12u));
        if (max(length(q1 - q0), max(length(q2 - q1), length(q0 - q2))) > 2.0f)
        {
            Drop(tri);
            return;
        }
    }
    // 0.6.56: not for big props with a few bones (the twisted flagpole banners: 5 bones, ~16 m). The tests below assume a
    // body, where a vertex stays within ~2.5 m of its bind pose; a banner's bones move it much farther, so almost every
    // triangle was collapsed and only the bare pole cast a shadow (owner, 0.6.55). Up close the game poses the banner itself
    // (preSkinned, never tested), which is why the shadow was right there.
    {
        const uint boneCount = Instances.Load(Instance * 96 + 4) >> 24;
        const float meshHalf = abs(asfloat(Meshes.Load(g_mesh * 52 + 48))) * 32767.0f;
        // 0.6.64: but not one-bone objects. A 16 m one-bone object in The Viewport cafe (mesh 10262, nothing the game draws
        // there) had garbage bone data, and without the tests its shards covered the floor in huge flickering dark shapes
        // (owner video 23:45; the camera ray hit it 0.84 m away, in front of the floor). The banners have 5 bones.
        // 0.6.76: only while it is still learning its normal size or has learned a big one (a banner: ~16 m), and not when
        // this frame is far over it. A broken robot or NPC part can have a few bones and a big mesh scale too; with the
        // exemption it skipped every test below, learned its exploded size as normal and kept it (0.6.75 fight: a copy
        // with a 19-21 m "normal" size, parts 4+ m off the body).
        bool bigOk = boneCount >= 2u && boneCount <= 8u && meshHalf > 4.0f && meshHalf < 100.0f && (GuardMinX <= 0.0f || GuardMinX > 4.0f) &&
                     GuardMinY <= 0.5f;  // 0.6.79: a held copy (caught lately) is not exempt
        const uint bq = kBoundsOff + (Frame & 1u) * kBank + Slot * 32u;
        const int4 qa = asint(SlotState.Load4(bq)), qb = asint(SlotState.Load4(bq + 16u));
        if (qa.x == int(Frame) && qa.y <= qb.x)
        {
            const float3 qmn = float3(qa.yzw) * 0.01f, qmx = float3(qb.xyz) * 0.01f, ext = qmx - qmn, mid = (qmn + qmx) * 0.5f;
            const float big = max(ext.x, max(ext.y, ext.z));
            if (bigOk && GuardMinX > 0.0f)
                bigOk = big <= GuardMinX * 2.0f + 0.75f;
            // 0.6.79: a cloud of broken data. 0.6.78 fight (probe 21:40:46): robot copy 144151 mesh 15160 posed as a 37 m
            // cube centred on the robot (-17..18 m on every axis); the camera ray hit it 0.94 m in front of the player and
            // four lamp rays were blocked by it. It had few bones and a big mesh scale, so the banner exemption above skipped
            // every test while it was "still learning". Characters and creatures stand on their origin (never centred
            // vertically) and a banner is thin; a box over 4 m, roughly cubic and centred on the origin on every axis is
            // random data. Left out (and held) like an exploded copy, exempt or not.
            const bool cloud = big > 4.0f && min(ext.x, min(ext.y, ext.z)) >= 0.5f * big &&
                               all(abs(mid) <= 0.3f * ext);
            if (cloud)
            {
                Drop(tri);
                if (tri == 0u)
                    SlotState.Store(kBindOff + (Frame & 1u) * kBank + Slot * 32u + 28u, 1u | (2u << 8));
                return;
            }
        }
        if (bigOk)
            return;
    }
    // 0.5.282: a part that jumps. The 0.5.281 log's far hits: robot parts 0.45-0.8 m big whose position, over 10 frames,
    // spread across a 4 x 4 x 4 m area around the body, so their learned "normal area" (0.5.280) was that whole area, and
    // they sat less than 2.5 m from their rest pose (0.5.281) at any moment. A body part's box can't move metres between
    // two frames in object space (the character walking or turning moves the instance, not the copy): its centre moving
    // more than kMaxJump per frame since the last one we saw means wrong bones. Left out like an exploded copy (and held).
    bool jumped = false;
    {
        const uint b = kBoundsOff + (Frame & 1u) * kBank + Slot * 32u;
        const int4 pa = asint(SlotState.Load4(b)), pb = asint(SlotState.Load4(b + 16u));
        if (pa.x == int(Frame) && pa.y <= pb.x)
        {
            const float3 c = (float3(pa.yzw) + float3(pb.xyz)) * 0.005f;
            const uint4 l0 = SlotState.Load4(kJumpOff + ((Frame + 1u) & 1u) * kBank + Slot * 32u);
            const float3 lc = asfloat(SlotState.Load3(kJumpOff + ((Frame + 1u) & 1u) * kBank + Slot * 32u + 16u));
            const uint gap = Frame - l0.x;  // frames since that record (copies aren't always rebuilt every frame)
            if (l0.y == Instance && l0.z == VertexCount && gap >= 1u && gap <= 3u && all(isfinite(lc)))
                jumped = length(c - lc) > kMaxJump * float(gap);
            if (tri == 0u)
            {
                SlotState.Store4(kJumpOff + (Frame & 1u) * kBank + Slot * 32u, uint4(Frame, Instance, VertexCount, jumped ? 1u : 0u));
                SlotState.Store4(kJumpOff + (Frame & 1u) * kBank + Slot * 32u + 16u, uint4(asuint(c), 0u));
            }
        }
    }
    const uint3 idx = OutIndices.Load3(tri * 12u);
    bool preSkinned;
    const float3 b0 = BindPosition(idx.x, preSkinned);
    if (preSkinned)
        return;
    if ((Dump & 32u) != 0u && all(b0 == 0.0f) && EmptySource())
        return;  // 0.76.2: main() kept the last pose; its triangles stay
    if (jumped)
    {
        Drop(tri);
        if (tri == 0u)
            SlotState.Store(kBindOff + (Frame & 1u) * kBank + Slot * 32u + 28u, 1u | (4u << 8));  // caught: the CPU holds it out
        return;
    }
    // 0.5.276: a copy caught in the last ~0.5 s stays out (GuardMinY = 1, set on the CPU): the owner's recording (one robot,
    // shot at) showed the broken shadow lasting several frames, and frames between catches that passed the tests showed it.
    if (GuardMinY > 0.5f)
    {
        Drop(tri);
        if (tri == 0u)  // 2 = held out: the CPU doesn't learn from it, and (unlike 1 = caught) it doesn't renew the hold
            SlotState.Store(kBindOff + (Frame & 1u) * kBank + Slot * 32u + 28u, 2u);
        return;
    }
    // 0.5.272: the whole copy, when its posed size this frame is far beyond its bind-pose size. 0.5.270/0.5.271 fights
    // (soak 20.46): robot copies "exploded" dozens of times a second, pieces usually 0.1-0.7 m spread over 2-10 m (once 48 m)
    // as scattered islands, with no single stretched edge for the check below to catch. Owner: the robots' shadows got huge
    // and freaked out while the game slowed down; with characters left out of RT (Alt+Numpad 6) the frame time stayed flat.
    // A posed copy more than 1.5x its bind-pose extent + 0.75 m (on its longest axis) is left out for this frame: every
    // triangle collapses. Bounds are complete here (UAV barrier after main()). A frozen copy writes no bounds: skipped.
    {
        const uint b = kBoundsOff + (Frame & 1u) * kBank + Slot * 32u;
        const uint bb = kBindOff + (Frame & 1u) * kBank + Slot * 32u;
        const int4 pa = asint(SlotState.Load4(b)), pb = asint(SlotState.Load4(b + 16u));
        const int4 ba = asint(SlotState.Load4(bb)), bz = asint(SlotState.Load4(bb + 16u));
        if (pa.x == int(Frame) && ba.x == int(Frame) && pa.y <= pb.x && ba.y <= bz.x)
        {
            const float posed = float(max(pb.x - pa.y, max(pb.y - pa.z, pb.z - pa.w))) * 0.01f;
            const float rest = float(max(bz.x - ba.y, max(bz.y - ba.z, bz.z - ba.w))) * 0.01f;
            // 0.5.273: garbage positions. The 0.5.272 fight (soak 21.05) showed the exploded robot copies' bind-pose boxes were
            // exactly 2, 4 or 8 m cubes for parts usually 0.1-0.8 m: every axis filled the whole int16 range (+-32767 x scale),
            // i.e. the position stream held random numbers (a buffer the game freed or reused once the robot broke apart).
            // Random positions make a cube of random triangles: the worst case for ray traversal, and the exploding shadow.
            // A real mesh reaches the end of the range on one axis at most, not on all six faces.
            const uint mbk = g_mesh * 52;
            const uint ph = Lods.Load(Instance * 80 + 4) == g_mesh ? Lods.Load(Instance * 80 + 8) : Meshes.Load(mbk);
            const float range = abs(asfloat(Meshes.Load(mbk + 48))) * (((ph & 0x40000000u) != 0u) ? 2.0f : 1.0f) * 32767.0f * 100.0f;  // cm
            // 0.5.274: 50% (was 85%). The 0.5.273 fight (soak 21.09): 44 garbage copies left out, but others with bind boxes of
            // 1.9-7.6 m (usual 0.1-1.3 m, posed the same size) were kept: their random data didn't reach 85% of the range on
            // every face. A real part sits away from its mesh's origin on at least one axis (a body stands on it; an arm
            // or a plate hangs off the torso), so half the range in all six directions is still never a real mesh.
            const float edge = range * 0.5f;
            const bool garbage = isfinite(range) && range > 1.0f &&
                float(ba.y) < -edge && float(ba.z) < -edge && float(ba.w) < -edge &&
                float(bz.x) > edge && float(bz.y) > edge && float(bz.z) > edge;
            // 0.5.275: + far over the copy's own normal size, learned on the CPU from its good frames (GuardMinX, 0 = not yet).
            // The 0.5.274 fight (soak 21.14) still let ~60 exploded copies through: parts usually 0.0-0.7 m posed at 2-17 m with
            // bind boxes the same size but not filling the range (wrong data rather than random), so neither test above saw them.
            const bool overNormal = GuardMinX > 0.0f && posed > GuardMinX * 2.0f + 0.75f;
            // 0.5.280: pieces thrown away from the body. The 0.5.279 log ([charshadow], fight at 22:05): while the robots were
            // shot, up to two thirds of the pixels their copies shadowed were hit 2-4+ m outside a 2 m column on the copy's
            // feet (samples 5.3 m sideways, 4.5 m up). A piece moved by a wrong bone keeps its size, so the size tests above
            // let it through. Object space has the character's feet at the origin.
            //  - learned: where this copy's parts normally sit (GuardMinZ..GuardMaxZ: its usual box, int16 cm pairs, learned on
            //    the CPU from good frames; asuint(GuardMaxZ) bit 0 = learned). More than kAwayMargin outside it: left out.
            //  - not learned yet, and a character-sized part (bind-pose size up to 2.5 m): outside a column 3 m to each side
            //    and from 1.5 m below the feet to 5 m above them: left out.
            const float3 pmn = float3(pa.yzw) * 0.01f, pmx = float3(pb.xyz) * 0.01f;
            bool away = false;
            if ((asuint(GuardMaxZ) & 1u) != 0u)
            {
                const uint u0 = asuint(GuardMinZ), u1 = asuint(GuardMaxX), u2 = asuint(GuardMaxY);
                const float3 lmn = float3(int(u0 << 16) >> 16, int(u0) >> 16, int(u1 << 16) >> 16) * 0.01f;
                const float3 lmx = float3(int(u1) >> 16, int(u2 << 16) >> 16, int(u2) >> 16) * 0.01f;
                const float margin = max(kAwayMargin, 0.5f * max(lmx.x - lmn.x, max(lmx.y - lmn.y, lmx.z - lmn.z)));
                away = any(pmn < lmn - margin) || any(pmx > lmx + margin);
            }
            else if (rest <= 2.5f)
            {
                away = max(max(abs(pmn.x), abs(pmx.x)), max(abs(pmn.y), abs(pmx.y))) > 3.0f || pmn.z < -1.5f || pmx.z > 5.0f;
            }
            // 0.6.77: far below the feet, whatever the bind pose says. 0.6.76 fight (21:28:10-20, ~20 M char-blocked
            // pixel-lamps/s, mostly 4+ m off a body): robot parts (meshes 13265, 12761) with bind-pose boxes over 2.5 m (so
            // the column test above was skipped) learned 22-26 m as their normal size in their first 10 frames and kept
            // it; their boxes reached 6-7.6 m below the robot's feet. Every character stands on its origin (lowest points
            // logged: 0 to -0.31 m), so a posed box 2.5 m below it is broken data.
            const bool below = pmn.z < -2.5f;
            if (garbage || overNormal || away || below || posed > rest * 1.5f + 0.75f)
            {
                Drop(tri);
                if (tri == 0u)
                    // "copy left out this frame", and which tests said so (0.80.2; named in Blas.cpp's [guard] line)
                    SlotState.Store(bb + 28u, 1u | (((garbage ? 8u : 0u) | (overNormal ? 16u : 0u) | (away ? 32u : 0u) |
                                                     (below ? 64u : 0u) | (posed > rest * 1.5f + 0.75f ? 128u : 0u)) << 8));
                return;
            }
        }
    }
    const float3 b1 = BindPosition(idx.y, preSkinned), b2 = BindPosition(idx.z, preSkinned);
    const float3 p0 = asfloat(Out.Load3(idx.x * 12u)), p1 = asfloat(Out.Load3(idx.y * 12u)), p2 = asfloat(Out.Load3(idx.z * 12u));
    const float3 rest = float3(length(b1 - b0), length(b2 - b1), length(b0 - b2));
    const float3 now = float3(length(p1 - p0), length(p2 - p1), length(p0 - p2));
    // 0.5.281: a vertex far from its own bind-pose position. The 0.5.280 fight still showed pieces 2-4 m off the body (up
    // to half the shadow): copies that joined mid-fight learned their usual box while already broken. No learning here:
    // in object space (feet at the origin) bones turn limbs about the body, so a vertex moves at most ~2 m from where the
    // bind pose has it (an arm swung all the way round); a piece thrown off the body moves further.
    const float disp = max(length(p0 - b0), max(length(p1 - b1), length(p2 - b2)));
    if (all(now <= rest * 2.0f + 0.5f) && !(disp > kMaxDisplace))
        return;
    if ((Dump & 128u) == 0u)
        OutIndices.Store2(tri * 12u + 4u, uint2(idx.x, idx.x));
    else
    {   // 0.81.1: a stretched or thrown vertex goes back to its bind pose (on the body) instead
        Out.Store3(idx.x * 12u, asuint(all(isfinite(b0)) ? b0 : 0.0f.xxx));
        Out.Store3(idx.y * 12u, asuint(all(isfinite(b1)) ? b1 : 0.0f.xxx));
        Out.Store3(idx.z * 12u, asuint(all(isfinite(b2)) ? b2 : 0.0f.xxx));
    }
    // counted with the vertex guard's (high half of the bounds entry's last dword): the soak monitor's "the guard acted"
    SlotState.InterlockedAdd(kBoundsOff + (Frame & 1u) * kBank + Slot * 32u + 28u, 0x10000u);
}
